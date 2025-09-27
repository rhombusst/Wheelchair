#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClient.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// WiFi credentials
const char* ssid = "H-417";
const char* password = "air@1308";

// Motor pins
#define IN1 D5 //blue
#define IN2 D6 //purple
#define IN3 D7 //white
#define IN4 D8 //white 2

#define BUZZER D0 
#define EMERGENCY_BUTTON D1

// Ultrasonic sensor pins
#define TRIG_PIN D2
#define ECHO_PIN D4

// Pulse sensor pin
#define PULSE_PIN A0

// LCD setup (I2C on RX/TX)
LiquidCrystal_I2C lcd(0x27, 16, 2); // address 0x27, 16x2 LCD

// Button state variables
bool lastEmergencyButtonState = HIGH;
bool emergencyButtonPressed = false;
unsigned long lastEmergencyButtonTime = 0;
const unsigned long DEBOUNCE_DELAY = 50;
bool obstacleAlertActive = false;
const int OBSTACLE_ON_CM = 20;
const int OBSTACLE_OFF_CM = 25;
int motorSpeed = 255;
const int MIN_SPEED = 100;
const int MAX_SPEED = 255;

// Configuration
const char* emailApiUrl = "http://192.168.1.7:3000/api/send-email";
const char* emergencyEmail = "aarin@kmrb.tech";
const char* locationApiUrl = "http://192.168.1.7:3000/api/location/latest";

WiFiServer server(80);
WiFiClient httpClient;
HTTPClient http;

IPAddress local_IP(192,168,1,184);
IPAddress gateway(192,168,1,1);
IPAddress subnet(255,255,255,0);

void setup() {
  Serial.begin(9600);

  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  pinMode(EMERGENCY_BUTTON, INPUT_PULLUP);
  
  // Ultrasonic sensor
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  // Pulse sensor
  pinMode(PULSE_PIN, INPUT);

  // Software I2C on RX/TX pins
  Wire.begin(3, 1); // SDA=RX, SCL=TX
  lcd.init();
  lcd.backlight();
  lcd.print("Wheelchair Ready");

  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected!");
  Serial.println(WiFi.localIP());

  server.begin();
}

void loop() {
  // --- ULTRASONIC SENSOR ---
  long distance = getDistance();
  if (distance > 0) {
    if (!obstacleAlertActive && distance < OBSTACLE_ON_CM) {
      obstacleAlertActive = true;
      digitalWrite(BUZZER, HIGH);
    } else if (obstacleAlertActive && distance > OBSTACLE_OFF_CM) {
      obstacleAlertActive = false;
      digitalWrite(BUZZER, LOW);
    }
  }

  // --- EMERGENCY BUTTON ---
  bool currentEmergencyButtonState = digitalRead(EMERGENCY_BUTTON);
  if (currentEmergencyButtonState != lastEmergencyButtonState) {
    lastEmergencyButtonTime = millis();
  }
  if ((millis() - lastEmergencyButtonTime) > DEBOUNCE_DELAY) {
    if (currentEmergencyButtonState == LOW && !emergencyButtonPressed) {
      emergencyButtonPressed = true;
      emergency();
    } else if (currentEmergencyButtonState == HIGH) {
      emergencyButtonPressed = false;
    }
  }
  lastEmergencyButtonState = currentEmergencyButtonState;

  // --- SERVER HANDLER ---
  WiFiClient incomingClient = server.available();
  if (incomingClient) {
    unsigned long timeout = millis() + 3000;
    while (!incomingClient.available() && millis() < timeout) { delay(1); }

    if (incomingClient.available()) {
      String request = incomingClient.readStringUntil('\r');
      incomingClient.flush();
      Serial.println(request);

      String headers =
        "HTTP/1.1 200 OK\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type\r\n"
        "Content-Type: text/plain\r\n"
        "Connection: close\r\n"
        "Content-Length: ";

      String response = "";

      if (request.indexOf("OPTIONS") >= 0) {
        response = "OK";
      } else if (request.indexOf("/forward") != -1) { forward(); response = "Moving Forward"; }
      else if (request.indexOf("/back") != -1) { backward(); response = "Moving Backward"; }
      else if (request.indexOf("/left") != -1) { left(); response = "Turning Left"; }
      else if (request.indexOf("/right") != -1) { right(); response = "Turning Right"; }
      else if (request.indexOf("/stop") != -1) { stopMotor(); response = "Stopped"; }
      else if (request.indexOf("/speed_up") != -1) { motorSpeed = min(motorSpeed + 25, MAX_SPEED); response = "Speed: "+String(motorSpeed); }
      else if (request.indexOf("/speed_down") != -1) { motorSpeed = max(motorSpeed - 25, MIN_SPEED); response = "Speed: "+String(motorSpeed); }
      else if (request.indexOf("/emergency") != -1) { emergency(); response = "Emergency Alert Activated"; }
      else if (request.indexOf("/buzzer") != -1) { buzzer(); response = "Buzzer Activated"; }
      else { response = "Unknown Command"; }

      incomingClient.print(headers + String(response.length()) + "\r\n\r\n" + response);
      incomingClient.stop();
    }
  }

  // --- PULSE SENSOR ---
  int pulseValue = analogRead(PULSE_PIN);
  int bpm = map(pulseValue, 0, 1023, 60, 120); // rough mapping

  // --- LCD DISPLAY ---
  lcd.setCursor(0,0);
  lcd.print("Pulse: ");
  lcd.print(bpm);
  lcd.print("    "); // clear extra digits

  lcd.setCursor(0,1);
  lcd.print("Dist: ");
  lcd.print(distance);
  lcd.print(" cm  ");

  Serial.print("Pulse: "); Serial.print(bpm);
  Serial.print(" | Distance: "); Serial.println(distance);
}

// --- MOTOR FUNCTIONS ---
void forward() { analogWrite(IN1,motorSpeed); digitalWrite(IN2,LOW); analogWrite(IN3,motorSpeed); digitalWrite(IN4,LOW); }
void backward() { digitalWrite(IN1,LOW); analogWrite(IN2,motorSpeed); digitalWrite(IN3,LOW); analogWrite(IN4,motorSpeed); }
void left() { analogWrite(IN1,motorSpeed); digitalWrite(IN2,LOW); digitalWrite(IN3,LOW); analogWrite(IN4,motorSpeed); }
void right() { digitalWrite(IN1,LOW); analogWrite(IN2,motorSpeed); analogWrite(IN3,motorSpeed); digitalWrite(IN4,LOW); }
void stopMotor() { digitalWrite(IN1,LOW); digitalWrite(IN2,LOW); digitalWrite(IN3,LOW); digitalWrite(IN4,LOW); }

// --- EMERGENCY ---
void emergency() {
  Serial.println("EMERGENCY BUTTON PRESSED!");
  stopMotor();
  digitalWrite(BUZZER,HIGH);
  sendEmergencyEmail();

  while(digitalRead(EMERGENCY_BUTTON)==LOW){
    digitalWrite(BUZZER,HIGH); delay(100);
    digitalWrite(BUZZER,LOW); delay(100);
  }
}

void buzzer() { for(int i=0;i<10;i++){ digitalWrite(BUZZER,HIGH); delay(100); digitalWrite(BUZZER,LOW); delay(100); } }

// --- ULTRASONIC ---
long getDistance() {
  digitalWrite(TRIG_PIN,LOW); delayMicroseconds(2);
  digitalWrite(TRIG_PIN,HIGH); delayMicroseconds(10);
  digitalWrite(TRIG_PIN,LOW);
  long duration = pulseIn(ECHO_PIN,HIGH,30000);
  return duration*0.034/2;
}

// --- EMAIL FUNCTIONS ---
void sendEmergencyEmail() {
  if(WiFi.status()!=WL_CONNECTED){ Serial.println("WiFi not connected"); return; }

  String locationInfo = getLatestLocationFromDatabase();
  http.begin(httpClient,emailApiUrl);
  http.setTimeout(7000);
  http.addHeader("Content-Type","application/json");

  String currentTime = String(millis());
  String emailSubject = "EMERGENCY ALERT - Wheelchair User Needs Help";
  String emailText = "EMERGENCY ALERT\nA wheelchair user triggered emergency.\nTime: "+currentTime+"ms\n";
  if(locationInfo.length()>0) emailText+="Location: "+locationInfo+"\n";

  String jsonPayload = "{\"to\":\""+String(emergencyEmail)+"\",\"subject\":\""+emailSubject+"\",\"text\":\""+emailText+"\"}";
  int httpResponseCode = http.POST(jsonPayload);

  if(httpResponseCode>0) Serial.println("Email sent. Response: "+http.getString());
  else Serial.println("Error sending email. HTTP code: "+String(httpResponseCode));

  http.end();
}

String getLatestLocationFromDatabase() {
  http.begin(httpClient,locationApiUrl); http.setTimeout(7000);
  int httpResponseCode = http.GET();
  if(httpResponseCode>0){
    String response = http.getString();
    int latIndex = response.indexOf("\"latitude\":");
    int lonIndex = response.indexOf("\"longitude\":");
    if(latIndex>0 && lonIndex>0){
      int latStart=response.indexOf(":",latIndex)+1; int latEnd=response.indexOf(",",latStart);
      int lonStart=response.indexOf(":",lonIndex)+1; int lonEnd=response.indexOf(",",lonStart);
      return response.substring(latStart,latEnd)+", "+response.substring(lonStart,lonEnd);
    }
  }
  http.end();
  return "";
}