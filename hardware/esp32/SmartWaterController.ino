
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ---------------- USER CONFIGURATION ----------------
const char* WIFI_SSID     = "YOUR_WIFI_NAME";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
const char* ALERT_PHONE   = "+91XXXXXXXXXX";

// Tank calibration: distance from sensor face to water surface.
const float GROUND_EMPTY_DISTANCE_CM = 100.0f;
const float GROUND_FULL_DISTANCE_CM  = 15.0f;
const float UPPER_EMPTY_DISTANCE_CM  = 100.0f;
const float UPPER_FULL_DISTANCE_CM   = 15.0f;

const float AUTO_START_PERCENT = 22.0f;
const float AUTO_STOP_PERCENT  = 90.0f;
const float PUMP_MAX_RUN_MINUTES = 30.0f;
const unsigned long SENSOR_INTERVAL_MS = 1000;
const unsigned long WIFI_RETRY_INTERVAL_MS = 10000;

// ---------------- PIN MAP: ESP32 DEVKIT V1 ----------------
// Ground tank HC-SR04
constexpr int GROUND_TRIG_PIN = 25;
constexpr int GROUND_ECHO_PIN = 34; // input-only; ECHO requires voltage divider

// Overhead tank HC-SR04
constexpr int UPPER_TRIG_PIN = 26;
constexpr int UPPER_ECHO_PIN = 35;  // input-only; ECHO requires voltage divider

// Relay, buzzer, I2C LCD, SIM800L UART2
constexpr int PUMP_RELAY_PIN = 27;  // assumed active-LOW relay
constexpr int BUZZER_PIN     = 14;
constexpr int LCD_SDA_PIN    = 21;
constexpr int LCD_SCL_PIN    = 22;
constexpr int GSM_RX_PIN     = 16;  // ESP32 RX2 <- GSM TX
constexpr int GSM_TX_PIN     = 17;  // ESP32 TX2 -> GSM RX (use suitable level interface)

// ---------------- SYSTEM ----------------
LiquidCrystal_I2C lcd(0x27, 16, 2);
WebServer server(80);
HardwareSerial gsm(2);

enum OperatingMode { MODE_AUTOMATIC, MODE_MANUAL };
OperatingMode operatingMode = MODE_AUTOMATIC;

struct Tank {
  float distanceCm = -1;
  float percent = 0;
  bool valid = false;
};

Tank groundTank, upperTank;
bool pumpOn = false;
bool wifiConnected = false;
bool gsmReady = false;
bool lowGroundAlertSent = false;
bool upperFullAlertSent = false;
bool sensorFaultAlertSent = false;
unsigned long lastSensorRead = 0;
unsigned long pumpStartedAt = 0;
unsigned long lastWifiAttempt = 0;
unsigned long lastLcdUpdate = 0;
String lastAlert = "System started";
String lastEvent = "Controller booted";
String gsmBuffer;

// ---------------- SENSOR FUNCTIONS ----------------
float readDistanceCm(int trigPin, int echoPin) {
  digitalWrite(trigPin, LOW);
  delayMicroseconds(3);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);

  // 30 ms timeout ~ 5 m maximum; invalid values fail safe.
  unsigned long duration = pulseIn(echoPin, HIGH, 30000UL);
  if (duration == 0) return -1.0f;
  float distance = duration * 0.0343f / 2.0f;
  if (distance < 2.0f || distance > 450.0f) return -1.0f;
  return distance;
}

float distanceToPercent(float distance, float emptyDistance, float fullDistance) {
  if (distance < 0 || emptyDistance <= fullDistance) return -1;
  float pct = (emptyDistance - distance) * 100.0f /
              (emptyDistance - fullDistance);
  return constrain(pct, 0.0f, 100.0f);
}

Tank readTank(int trigPin, int echoPin, float emptyDistance, float fullDistance) {
  Tank t;
  t.distanceCm = readDistanceCm(trigPin, echoPin);
  t.percent = distanceToPercent(t.distanceCm, emptyDistance, fullDistance);
  t.valid = t.percent >= 0 && t.percent <= 100;
  return t;
}

void readBothTanks() {
  groundTank = readTank(GROUND_TRIG_PIN, GROUND_ECHO_PIN,
                        GROUND_EMPTY_DISTANCE_CM, GROUND_FULL_DISTANCE_CM);
  delay(60); // reduce ultrasonic cross-talk
  upperTank = readTank(UPPER_TRIG_PIN, UPPER_ECHO_PIN,
                       UPPER_EMPTY_DISTANCE_CM, UPPER_FULL_DISTANCE_CM);
}

// ---------------- GSM (SIM800L AT COMMANDS) ----------------
String readGsmResponse(unsigned long waitMs = 500) {
  String response;
  unsigned long start = millis();
  while (millis() - start < waitMs) {
    while (gsm.available()) response += char(gsm.read());
    delay(2);
  }
  return response;
}

bool sendGsmCommand(const String& command, const String& expected,
                    unsigned long timeoutMs = 1500) {
  while (gsm.available()) gsm.read();
  gsm.println(command);
  String response = readGsmResponse(timeoutMs);
  return response.indexOf(expected) >= 0;
}

void initializeGsm() {
  gsm.begin(9600, SERIAL_8N1, GSM_RX_PIN, GSM_TX_PIN);
  delay(1200);
  gsmReady = sendGsmCommand("AT", "OK", 2000);
  if (gsmReady) {
    sendGsmCommand("ATE0", "OK");
    sendGsmCommand("AT+CMGF=1", "OK");
  }
}

void sendSms(const String& message) {
  if (!gsmReady || String(ALERT_PHONE).indexOf("XXXXXXXXXX") >= 0) return;
  if (!sendGsmCommand("AT+CMGF=1", "OK")) return;

  gsm.print("AT+CMGS=\"");
  gsm.print(ALERT_PHONE);
  gsm.println("\"");
  if (readGsmResponse(1500).indexOf(">") < 0) return;
  gsm.print(message);
  gsm.write(26); // Ctrl+Z
  String response = readGsmResponse(8000);
  if (response.indexOf("OK") >= 0) {
    lastAlert = message;
  }
}

// ---------------- PUMP SAFETY ----------------
void stopPump(const String& reason) {
  digitalWrite(PUMP_RELAY_PIN, HIGH); // active-LOW relay OFF
  if (pumpOn) {
    pumpOn = false;
    lastEvent = "Pump stopped: " + reason;
    tone(BUZZER_PIN, 1800, 180);
  }
}

bool safeToRunPump() {
  if (!groundTank.valid || !upperTank.valid) return false;
  if (groundTank.percent <= 2.0f) return false;
  if (upperTank.percent >= 98.0f) return false;
  if (pumpOn && millis() - pumpStartedAt > (unsigned long)(PUMP_MAX_RUN_MINUTES * 60000.0f)) {
    return false;
  }
  return true;
}

void startPump() {
  if (!safeToRunPump()) {
    stopPump("safety condition");
    return;
  }
  if (!pumpOn) {
    digitalWrite(PUMP_RELAY_PIN, LOW); // active-LOW relay ON
    pumpOn = true;
    pumpStartedAt = millis();
    lastEvent = "Pump started";
    tone(BUZZER_PIN, 1400, 120);
  }
}

void evaluateAutomation() {
  if (!groundTank.valid || !upperTank.valid) {
    stopPump("invalid tank sensor reading");
    if (!sensorFaultAlertSent) {
      sendSms("Water system alert: tank sensor reading invalid. Pump stopped.");
      sensorFaultAlertSent = true;
    }
    return;
  }
  sensorFaultAlertSent = false;

  if (groundTank.percent <= 2.0f) {
    stopPump("ground tank empty");
    if (!lowGroundAlertSent) {
      sendSms("Water system alert: ground tank is empty. Water filling stopped.");
      lowGroundAlertSent = true;
    }
    return;
  } else {
    lowGroundAlertSent = false;
  }

  if (upperTank.percent >= AUTO_STOP_PERCENT) {
    stopPump("upper tank target reached");
    if (!upperFullAlertSent) {
      sendSms("Water system update: overhead tank reached its target level.");
      upperFullAlertSent = true;
    }
  } else {
    upperFullAlertSent = false;
  }

  if (operatingMode == MODE_AUTOMATIC) {
    if (!pumpOn && upperTank.percent <= AUTO_START_PERCENT) startPump();
    if (pumpOn && upperTank.percent >= AUTO_STOP_PERCENT) stopPump("upper tank target reached");
  }

  if (pumpOn && !safeToRunPump()) stopPump("safety limit");
  if (pumpOn && millis() - pumpStartedAt >
      (unsigned long)(PUMP_MAX_RUN_MINUTES * 60000.0f)) {
    stopPump("maximum run-time reached");
    sendSms("Water system alert: pump stopped after maximum run-time safety limit.");
  }
}

// ---------------- LCD / BUZZER ----------------
void updateLcd() {
  if (millis() - lastLcdUpdate < 1000) return;
  lastLcdUpdate = millis();

  lcd.clear();
  lcd.setCursor(0, 0);
  if (groundTank.valid && upperTank.valid) {
    lcd.print("G:");
    lcd.print((int)groundTank.percent);
    lcd.print("% U:");
    lcd.print((int)upperTank.percent);
    lcd.print("%");
  } else {
    lcd.print("Tank sensor error");
  }

  lcd.setCursor(0, 1);
  lcd.print(operatingMode == MODE_AUTOMATIC ? "AUTO " : "MANUAL ");
  lcd.print("PUMP:");
  lcd.print(pumpOn ? "ON " : "OFF");
}

// ---------------- WIFI / LOCAL HTTP API ----------------
String makeStateJson() {
  String json = "{";
  json += "\"controller\":\"ESP32-DevKit-V1\",";
  json += "\"mode\":\"" + String(operatingMode == MODE_AUTOMATIC ? "automatic" : "manual") + "\",";
  json += "\"groundPercent\":" + String(groundTank.valid ? groundTank.percent : -1, 1) + ",";
  json += "\"upperPercent\":" + String(upperTank.valid ? upperTank.percent : -1, 1) + ",";
  json += "\"groundHealthy\":" + String(groundTank.valid ? "true" : "false") + ",";
  json += "\"upperHealthy\":" + String(upperTank.valid ? "true" : "false") + ",";
  json += "\"pump\":" + String(pumpOn ? "true" : "false") + ",";
  json += "\"wifiConnected\":" + String(WiFi.status() == WL_CONNECTED ? "true" : "false") + ",";
  json += "\"gsmReady\":" + String(gsmReady ? "true" : "false") + ",";
  json += "\"lastEvent\":\"" + lastEvent + "\",";
  json += "\"lastAlert\":\"" + lastAlert + "\"";
  json += "}";
  return json;
}

void handleState() {
  server.send(200, "application/json", makeStateJson());
}

void handleControl() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"error\":\"Missing JSON body\"}");
    return;
  }
  String body = server.arg("plain");
  if (body.indexOf("\"mode\":\"automatic\"") >= 0) {
    operatingMode = MODE_AUTOMATIC;
    stopPump("mode changed to automatic");
  } else if (body.indexOf("\"mode\":\"manual\"") >= 0) {
    operatingMode = MODE_MANUAL;
    stopPump("mode changed to manual; awaiting manual command");
  }

  if (operatingMode == MODE_MANUAL) {
    if (body.indexOf("\"pump\":true") >= 0) {
      if (!safeToRunPump()) {
        server.send(409, "application/json", "{\"error\":\"Pump blocked by tank safety conditions\"}");
        return;
      }
      startPump();
    } else if (body.indexOf("\"pump\":false") >= 0) {
      stopPump("manual stop command");
    }
  } else if (body.indexOf("\"pump\":true") >= 0) {
    server.send(409, "application/json", "{\"error\":\"Switch to manual mode before manual pump control\"}");
    return;
  }
  server.send(200, "application/json", makeStateJson());
}

void connectWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 12000) delay(250);
  wifiConnected = WiFi.status() == WL_CONNECTED;
}

void setupHttpServer() {
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/control", HTTP_POST, handleControl);
  server.on("/", HTTP_GET, []() {
    server.send(200, "text/plain",
      "ESP32 Water Controller is running. Use GET /api/state and POST /api/control.");
  });
  server.begin();
}

// ---------------- SETUP / LOOP ----------------
void setup() {
  Serial.begin(115200);

  pinMode(GROUND_TRIG_PIN, OUTPUT);
  pinMode(GROUND_ECHO_PIN, INPUT);
  pinMode(UPPER_TRIG_PIN, OUTPUT);
  pinMode(UPPER_ECHO_PIN, INPUT);

  pinMode(PUMP_RELAY_PIN, OUTPUT);
  digitalWrite(PUMP_RELAY_PIN, HIGH); // relay OFF at boot
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  Wire.begin(LCD_SDA_PIN, LCD_SCL_PIN);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Water Controller");
  lcd.setCursor(0, 1);
  lcd.print("Starting...");

  initializeGsm();
  connectWifi();
  setupHttpServer();

  readBothTanks();
  updateLcd();

  Serial.println();
  Serial.println("ESP32 Water Controller ready.");
  Serial.print("Wi-Fi IP: ");
  Serial.println(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "Not connected");
  Serial.println("GET /api/state | POST /api/control");
}

void loop() {
  server.handleClient();

  if (millis() - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = millis();
    readBothTanks();
    evaluateAutomation();
    updateLcd();

    Serial.println(makeStateJson());
  }

  if (WiFi.status() != WL_CONNECTED &&
      millis() - lastWifiAttempt >= WIFI_RETRY_INTERVAL_MS) {
    lastWifiAttempt = millis();
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}