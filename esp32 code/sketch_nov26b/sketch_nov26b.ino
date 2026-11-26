/* -------------------------------------------------------------
   ESP32 – Automatic fingerprint enrollment via MQTT
   ------------------------------------------------------------- */
#include <HardwareSerial.h>
#include <Adafruit_Fingerprint.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <EEPROM.h>

/* -------------------------------------------------------------
   USER SETTINGS
   ------------------------------------------------------------- */
const char* WIFI_SSID     = "Suhas's M5";      // <-- your Wi‑Fi SSID
const char* WIFI_PASSWORD = "9901112896";     // <-- your Wi‑Fi password

// MQTT broker (public HiveMQ, WebSocket port)
const char* MQTT_BROKER   = "broker.hivemq.com";
const uint16_t MQTT_PORT  = 1883;
const char* ENROLL_CMD_TOPIC   = "biometric/fingerprint/command";
const char* ENROLL_RESULT_TOPIC = "biometric/fingerprint/enrolled";

/* -------------------------------------------------------------
   FINGERPRINT UART SETTINGS (adjust if your wiring is different)
   ------------------------------------------------------------- */
constexpr int FP_RX_PIN = 22;          // sensor TX -> ESP32 RX
constexpr int FP_TX_PIN = 21;          // sensor RX -> ESP32 TX
constexpr uint32_t FP_BAUD = 57600;    // most modules default to 57600 (try 9600 if needed)

/* -------------------------------------------------------------
   GLOBAL OBJECTS
   ------------------------------------------------------------- */
HardwareSerial fpSerial(2);                     // UART2
Adafruit_Fingerprint finger(&fpSerial);         // fingerprint driver

WiFiClient   wifiClient;
PubSubClient mqttClient(wifiClient);

/* EEPROM layout: each slot (0‑199) stores a 16‑bit student ID.
   We also store a 1‑byte flag that indicates the slot is used.
   Total size = 200 * 3 = 600 bytes (well below the 512 KB ESP32 EEPROM). */
constexpr uint16_t EEPROM_SIZE = 200 * 3;   // 3 bytes per slot: flag + uint16_t ID
constexpr uint8_t  FLAG_USED   = 0xA5;     // arbitrary non‑zero marker

/* -------------------------------------------------------------
   FUNCTION PROTOTYPES
   ------------------------------------------------------------- */
void connectWiFi();
void ensureMqtt();
void mqttCallback(char* topic, byte* payload, unsigned int length);
bool enrollFingerprint(const char* name, const char* sid, const char* email);
void storeStudent(uint8_t slot, uint16_t studentId);
uint16_t readStudentId(uint8_t slot, bool& used);
void publishEnrollResult(bool success, const char* name, const char* sid,
                         const char* email, int8_t slot, const char* errMsg = nullptr);

/* -------------------------------------------------------------
   SETUP
   ------------------------------------------------------------- */
void setup() {
  Serial.begin(115200);
  delay(1000);

  // ----- UART for fingerprint sensor -----
  fpSerial.begin(FP_BAUD, SERIAL_8N1, FP_RX_PIN, FP_TX_PIN);
  finger.begin(FP_BAUD);                 // void return
  if (!finger.verifyPassword()) {
    Serial.println(F("\n❌ Fingerprint sensor not responding – check wiring/baud."));
    while (true) delay(100);
  }
  Serial.println(F("\n✔ Fingerprint sensor ready"));

  // ----- EEPROM -----
  EEPROM.begin(EEPROM_SIZE);
  Serial.println(F("🔧 EEPROM initialised"));

  // ----- Wi‑Fi -----
  connectWiFi();

  // ----- MQTT -----
  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
}

/* -------------------------------------------------------------
   MAIN LOOP
   ------------------------------------------------------------- */
void loop() {
  // keep MQTT alive
  if (!mqttClient.connected()) {
    ensureMqtt();
  } else {
    mqttClient.loop();
  }
}

/* -------------------------------------------------------------
   Wi‑Fi helper
   ------------------------------------------------------------- */
void connectWiFi() {
  Serial.printf("\nConnecting to Wi‑Fi %s …", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  uint8_t attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print('.');
    attempts++;
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n📶 Wi‑Fi connected, IP: " + WiFi.localIP().toString());
  } else {
    Serial.println("\n⚠ Wi‑Fi connection failed – MQTT will be unavailable.");
  }
}

/* -------------------------------------------------------------
   MQTT reconnection helper
   ------------------------------------------------------------- */
void ensureMqtt() {
  Serial.print("\n🔌 MQTT connecting…");
  while (!mqttClient.connected()) {
    String clientId = "esp32_fp_" + String(random(0xffff), HEX);
    if (mqttClient.connect(clientId.c_str())) {
      Serial.println(" ✅");
      // subscribe to the command topic
      mqttClient.subscribe(ENROLL_CMD_TOPIC);
    } else {
      Serial.print(" ❌ (rc=");
      Serial.print(mqttClient.state());
      Serial.println(") retry in 3 s");
      delay(3000);
    }
  }
}

/* -------------------------------------------------------------
   MQTT callback – handles enrollment command
   ------------------------------------------------------------- */
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  // We only expect messages on ENROLL_CMD_TOPIC
  if (strcmp(topic, ENROLL_CMD_TOPIC) != 0) return;

  StaticJsonDocument<256> doc;
  DeserializationError err = deserializeJson(doc, payload, length);
  if (err) {
    Serial.println(F("❌ MQTT payload not valid JSON"));
    publishEnrollResult(false, nullptr, nullptr, nullptr, -1,
                        "invalid JSON");
    return;
  }

  const char* cmd = doc["cmd"];
  if (!cmd || strcmp(cmd, "enroll") != 0) {
    // ignore unknown commands
    return;
  }

  const char* name  = doc["name"];
  const char* sid   = doc["sid"];
  const char* email = doc["email"];

  if (!name || !sid || !email) {
    publishEnrollResult(false, nullptr, nullptr, nullptr, -1,
                        "missing fields");
    return;
  }

  Serial.printf("\n📩 Enroll command received for %s (ID %s)\n", name, sid);
  bool ok = enrollFingerprint(name, sid, email);
  // `enrollFingerprint` will call `publishEnrollResult` itself,
  // so we don’t need to do anything else here.
}

/* -------------------------------------------------------------
   ENROLLMENT ROUTINE (runs automatically, no Serial prompts)
   ------------------------------------------------------------- */
bool enrollFingerprint(const char* name, const char* sid, const char* email) {
  // -------------------------------------------------
  // 1. Capture first image
  // -------------------------------------------------
  unsigned long start = millis();
  while (finger.getImage() != FINGERPRINT_OK) {
    if (millis() - start > 10000) {   // timeout after 10 s
      publishEnrollResult(false, name, sid, email, -1,
                          "timeout waiting for first finger");
      return false;
    }
    delay(100);
  }
  if (finger.image2Tz(1) != FINGERPRINT_OK) {
    publishEnrollResult(false, name, sid, email, -1,
                        "first image conversion failed");
    return false;
  }

  // -------------------------------------------------
  // 2. Prompt user (via status LEDs on the board, or just pause)
  // -------------------------------------------------
  delay(1500);   // give user a moment to lift finger

  // -------------------------------------------------
  // 3. Capture second image (same finger)
  // -------------------------------------------------
  start = millis();
  while (finger.getImage() != FINGERPRINT_OK) {
    if (millis() - start > 10000) {
      publishEnrollResult(false, name, sid, email, -1,
                          "timeout waiting for second finger");
      return false;
    }
    delay(100);
  }
  if (finger.image2Tz(2) != FINGERPRINT_OK) {
    publishEnrollResult(false, name, sid, email, -1,
                        "second image conversion failed");
    return false;
  }

  // -------------------------------------------------
  // 4. Create combined model
  // -------------------------------------------------
  if (finger.createModel() != FINGERPRINT_OK) {
    publishEnrollResult(false, name, sid, email, -1,
                        "templates did not match");
    return false;
  }

  // -------------------------------------------------
  // 5. Find a free slot (0‑199) – very simple linear search
  // -------------------------------------------------
  uint8_t slot;
  for (slot = 0; slot < 200; slot++) {
    bool used;
    readStudentId(slot, used);   // we only need the flag to know if occupied
    if (!used) break;
  }
  if (slot == 200) {
    publishEnrollResult(false, name, sid, email, -1,
                        "no free slot available");
    return false;
  }

  // -------------------------------------------------
  // 6. Store the model
  // -------------------------------------------------
  if (finger.storeModel(slot) != FINGERPRINT_OK) {
    publishEnrollResult(false, name, sid, email, -1,
                        "failed to store fingerprint");
    return false;
  }

  // -------------------------------------------------
  // 7. Persist student ID (uint16_t) in EEPROM
  // -------------------------------------------------
  uint16_t studentId = (uint16_t)atoi(sid);   // simple conversion; adapt if IDs > 65535
  storeStudent(slot, studentId);

  // -------------------------------------------------
  // 8. Publish success
  // -------------------------------------------------
  publishEnrollResult(true, name, sid, email, slot);
  return true;
}

/* -------------------------------------------------------------
   EEPROM helpers
   ------------------------------------------------------------- */
void storeStudent(uint8_t slot, uint16_t studentId) {
  uint16_t base = slot * 3;               // 3 bytes per slot
  EEPROM.write(base,     FLAG_USED);      // flag = used
  EEPROM.write(base + 1, (studentId >> 8) & 0xFF); // high byte
  EEPROM.write(base + 2, studentId & 0xFF);        // low byte
  EEPROM.commit();
  Serial.printf("💾 Stored student %u at slot %d\n", studentId, slot);
}

uint16_t readStudentId(uint8_t slot, bool& used) {
  uint16_t base = slot * 3;
  uint8_t flag = EEPROM.read(base);
  used = (flag == FLAG_USED);
  if (!used) return 0xFFFF;
  uint8_t hi = EEPROM.read(base + 1);
  uint8_t lo = EEPROM.read(base + 2);
  return (hi << 8) | lo;
}

/* -------------------------------------------------------------
   Publish enrollment result (JSON) to MQTT
   ------------------------------------------------------------- */
void publishEnrollResult(bool success, const char* name, const char* sid,
                         const char* email, int8_t slot, const char* errMsg) {
  StaticJsonDocument<256> doc;
  doc["success"] = success;
  if (success) {
    doc["name"] = name;
    doc["sid"]  = sid;
    doc["email"] = email;
    doc["slot"] = slot;
  } else {
    doc["error"] = errMsg ? errMsg : "unknown";
  }

  char buffer[256];
  serializeJson(doc, buffer);
  mqttClient.publish(ENROLL_RESULT_TOPIC, buffer);
  Serial.printf("📡 Enrollment result published: %s\n", buffer);
}