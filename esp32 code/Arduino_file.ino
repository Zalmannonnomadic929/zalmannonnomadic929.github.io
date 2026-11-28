/* -------------------------------------------------------------
   ESP32 – Fingerprint enrol / delete / verify via MQTT
   + OLED (U8g2) + Supabase (cloud “SuperBase”) for student data
   ------------------------------------------------------------- */
#include <HardwareSerial.h>
#include <Adafruit_Fingerprint.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <U8g2lib.h>
#include <HTTPClient.h>               // <-- NEW

/* -------------------- USER SETTINGS -------------------- */
const char* WIFI_SSID     = "Suhas's M5";
const char* WIFI_PASSWORD = "9901112896";

/* MQTT – HiveMQ public broker (plain TCP for ESP32) */
const char* MQTT_BROKER   = "broker.hivemq.com";
const uint16_t MQTT_PORT  = 1883;
const char* CMD_TOPIC    = "biometric/fingerprint/command";
const char* ENROLL_TOPIC = "biometric/fingerprint/enrolled";
const char* DELETE_TOPIC = "biometric/fingerprint/deleted";
const char* VERIFY_TOPIC = "biometric/fingerprint/verified";

// -------------------- SUPABASE SETTINGS --------------------
// Host only – no https:// and no port
const char* SUPABASE_HOST     = "https://xxjkujrihaguooycpevx.supabase.co/rest/v1/student_fingerprints?select=*&apikey=eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJzdXBhYmFzZSIsInJlZiI6Inh4amt1anJpaGFndW9veWNwZXZ4Iiwicm9sZSI6InNlcnZpY2Vfcm9sZSIsImlhdCI6MTc5NTc2MTQ4MCwiZXhwIjoyMTExMzM3NDgwfQ.3m3ohT3f4lvIBxly-tVNy6FLbguI9bJekswwgS6vkoA";
const char* SUPABASE_ANON_KEY = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJzdXBhYmFzZSIsInJlZiI6Inh4amt1anJpaGFndW9veWNwZXZ4Iiwicm9sZSI6ImFub24iLCJpYXQiOjE3OTU3NjE0ODAsImV4cCI6MjExMTMzNzQ4MH0.dgpCWnsAoI4YpxnNp2Hy0kW5MfM6klbRRFOpiAmWU2g";                 // <-- replace
const char* SUPABASE_SVC_KEY  = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJzdXBhYmFzZSIsInJlZiI6Inh4amt1anJpaGFndW9veWNwZXZ4Iiwicm9sZSI6InNlcnZpY2Vfcm9sZSIsImlhdCI6MTc5NTc2MTQ4MCwiZXhwIjoyMTExMzM3NDgwfQ.3m3ohT3f4lvIBxly-tVNy6FLbguI9bJekswwgS6vkoA";        // <-- optional for debugging

/* -------------------- FINGERPRINT UART -------------------- */
constexpr int FP_RX_PIN = 22;          // sensor TX → ESP32 RX
constexpr int FP_TX_PIN = 21;          // sensor RX → ESP32 TX
constexpr uint32_t FP_BAUD = 57600;

/* -------------------- OLED (software I2C) -------------------- */
const uint8_t OLED_SDA = 4;
const uint8_t OLED_SCL = 5;
U8G2_SSD1306_128X64_NONAME_F_SW_I2C u8g2(
    U8G2_R0, OLED_SCL, OLED_SDA, U8X8_PIN_NONE);

/* -------------------- GLOBAL OBJECTS -------------------- */
HardwareSerial fpSerial(2);                     // UART2 for fingerprint sensor
Adafruit_Fingerprint finger(&fpSerial);         // driver
WiFiClient wifiClient;                         // plain TCP for MQTT
PubSubClient mqttClient(wifiClient);

/* -------------------- STATE -------------------- */
enum Command { NONE, ENROLL, VERIFY, DELETE, DISPLAY_MSG };
Command pendingCmd = NONE;
uint16_t targetSlot = 0;          // slot supplied by UI (0‑299)
bool slotProvided   = false;
String pendingLabel = "";         // name from UI (enroll)
String pendingID    = "";         // student ID from UI (enroll)
String pendingEmail = "";         // email from UI (enroll)

/* -------------------------------------------------------------
   Forward declaration of the OLED helper (required before setup)
   ------------------------------------------------------------- */
void showMessage(const String& line1, const String& line2 = "");

/* ------------------------------------------------------------- */
void setup() {
  Serial.begin(115200);
  while (!Serial) delay(10);
  u8g2.begin();
  showMessage("Booting…");

   /* ---- Wi‑Fi (unchanged) ---- */
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print('.');
  }
  Serial.println("\nWiFi connected");
  showMessage("Wi‑Fi OK");

  /* ---- Fingerprint sensor ---- */
  // Initialise the hardware serial on the pins you actually use
  fpSerial.begin(FP_BAUD, SERIAL_8N1, FP_RX_PIN, FP_TX_PIN);
  // Tell the Adafruit driver which serial to use (baud is required)
  finger.begin(FP_BAUD);

  if (finger.verifyPassword()) {
    Serial.println("Fingerprint sensor detected");
  } else {
    Serial.println("Fingerprint sensor not found");
    showMessage("Finger sensor err");
  }

  /* ‑‑‑ MQTT ‑‑‑ */
  mqttClient.setKeepAlive(60);
  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  connectMqtt();
}

/* ------------------------------------------------------------- */
void loop() {
  if (!mqttClient.connected()) connectMqtt();
  mqttClient.loop();

  if (pendingCmd != NONE) {
    handleCommand();
    pendingCmd = NONE;               // reset after handling
  }
}

/* ------------------------------------------------------------- */
void connectMqtt() {
  while (!mqttClient.connected()) {
    Serial.print("Connecting to MQTT…");
    String clientId = "ESP32Bio_" + String((uint32_t)ESP.getEfuseMac(), HEX);
    if (mqttClient.connect(clientId.c_str())) {
      Serial.println(" connected");
      mqttClient.subscribe(CMD_TOPIC);
    } else {
      Serial.print(" failed, rc=");
      Serial.print(mqttClient.state());
      Serial.println(" retry in 3s");
      delay(3000);
    }
  }
}

/* ------------------------------------------------------------- */
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String msg;
  for (unsigned int i = 0; i < length; ++i) msg += (char)payload[i];
  Serial.printf("🔎 MQTT %s – %s\n", topic, msg.c_str());

  // Expected JSON:
  // { "cmd":"enroll|verify|delete", "slot":0, "name":"John", "sid":"123", "email":".." }
  DynamicJsonDocument doc(256);
  DeserializationError err = deserializeJson(doc, msg);
  if (err) {
    Serial.println("❌ JSON parse error");
    return;
  }
  const char* cmd = doc["cmd"];
  if (!cmd) {
    Serial.println("❌ Missing cmd");
    return;
  }
  slotProvided = doc.containsKey("slot");
  targetSlot   = doc["slot"] | 0;                         // defaults to 0
  pendingLabel = doc["label"] | doc["name"] | "";         // name / label
  pendingID    = doc["id"]   | doc["sid"]  | "";          // student id
  pendingEmail = doc["email"] | "";                       // student email

  if (strcmp(cmd, "enroll") == 0)  pendingCmd = ENROLL;
  else if (strcmp(cmd, "verify") == 0) pendingCmd = VERIFY;
  else if (strcmp(cmd, "delete") == 0) pendingCmd = DELETE;
  else if (strcmp(cmd, "display") == 0) pendingCmd = DISPLAY_MSG;
  else Serial.println("❌ Unknown cmd");
}

/* ------------------------------------------------------------- */
void handleCommand() {
  switch (pendingCmd) {
    case ENROLL:      enrollFinger(); break;
    case VERIFY:      verifyFinger(); break;
    case DELETE:      deleteFinger(); break;
    case DISPLAY_MSG: showMessage(pendingLabel, pendingID); break;
    default: break;
  }
}

/* -------------------- HELPERS -------------------- */
int findFreeSlot() {
  for (uint16_t s = 0; s < 300; ++s) {
    if (finger.loadModel(s) != FINGERPRINT_OK) {
      return s;
    }
  }
  return -1;
}

bool waitForFinger(uint32_t timeoutMs) {
  uint32_t start = millis();
  while (millis() - start < timeoutMs) {
    int p = finger.getImage();
    if (p == FINGERPRINT_OK) return true;
    mqttClient.loop();
    delay(50);
  }
  return false;
}

/* -------------------- ENROLL -------------------- */
void enrollFinger() {
  if (!slotProvided) {
    int freeSlot = findFreeSlot();
    if (freeSlot < 0) {
      showMessage("Memory full (300)");
      mqttClient.publish(ENROLL_TOPIC, "{\"success\":false}");
      return;
    }
    targetSlot = (uint16_t)freeSlot;
  }

  if (targetSlot >= 300) {               // limit to 300 templates
    showMessage("Slot > 299");
    mqttClient.publish(ENROLL_TOPIC, "{\"success\":false}");
    return;
  }

  showMessage("Place finger (1/2)");
  if (!waitForFinger(15000)) {
    Serial.println("❌ Timeout waiting for finger 1");
    showMessage("Enroll timeout");
    mqttClient.publish(ENROLL_TOPIC, "{\"success\":false}");
    return;
  }
  if (finger.image2Tz(1) != FINGERPRINT_OK) {
    Serial.println("❌ image2Tz(1) failed");
    showMessage("Scan 1 err");
    mqttClient.publish(ENROLL_TOPIC, "{\"success\":false}");
    return;
  }

  showMessage("Remove finger...");
  uint32_t rmStart = millis();
  while (millis() - rmStart < 5000) {
    if (finger.getImage() == FINGERPRINT_NOFINGER) break;
    delay(50);
  }
  delay(300);

  showMessage("Place same (2/2)");
  if (!waitForFinger(15000)) {
    Serial.println("❌ Timeout waiting for finger 2");
    showMessage("Enroll timeout");
    mqttClient.publish(ENROLL_TOPIC, "{\"success\":false}");
    return;
  }
  if (finger.image2Tz(2) != FINGERPRINT_OK) {
    Serial.println("❌ image2Tz(2) failed");
    showMessage("Scan 2 err");
    mqttClient.publish(ENROLL_TOPIC, "{\"success\":false}");
    return;
  }

  if (finger.createModel() != FINGERPRINT_OK) {
    Serial.println("❌ createModel failed");
    showMessage("Prints mismatch");
    mqttClient.publish(ENROLL_TOPIC, "{\"success\":false}");
    return;
  }
  if (finger.storeModel(targetSlot) != FINGERPRINT_OK) {
    Serial.println("❌ storeModel failed");
    showMessage("Store failed");
    mqttClient.publish(ENROLL_TOPIC, "{\"success\":false}");
    return;
  }

  Serial.println("✅ Enrolled slot=" + String(targetSlot));
  String enrollPayload = String("{\"success\":true,\"slot\":") + targetSlot +
                         ",\"name\":\"" + pendingLabel +
                         "\",\"sid\":\"" + pendingID +
                         "\",\"email\":\"" + pendingEmail + "\"}";
  mqttClient.publish(ENROLL_TOPIC, enrollPayload.c_str());
  showMessage("Enrolled:", pendingLabel);
}

/* -------------------- VERIFY -------------------- */
void verifyFinger() {
  showMessage("Scan finger…");
  if (!waitForFinger(10000)) {
    Serial.println("❌ no image");
    mqttClient.publish(VERIFY_TOPIC, "{\"success\":false}");
    showMessage("No finger");
    return;
  }
  int p = finger.image2Tz(1);
  if (p != FINGERPRINT_OK) {
    Serial.println("❌ image2Tz failed");
    mqttClient.publish(VERIFY_TOPIC, "{\"success\":false}");
    showMessage("Scan err");
    return;
  }
  p = finger.fingerFastSearch();
  if (p == FINGERPRINT_OK) {
    uint16_t foundSlot = finger.fingerID;
    Serial.println("✅ Match! slot=" + String(foundSlot));
    String verifyPayload = String("{\"success\":true,\"slot\":") + foundSlot + ",\"needLookup\":true}";
    mqttClient.publish(VERIFY_TOPIC, verifyPayload.c_str());
    showMessage("Matched slot " + String(foundSlot), "Loading...");
  } else {
    Serial.println("❌ No match");
    String verifyPayload = String("{\"success\":false}");
    mqttClient.publish(VERIFY_TOPIC, verifyPayload.c_str());
    showMessage("No match");
  }
}

/* -------------------- DELETE -------------------- */
void deleteFinger() {
  if (targetSlot >= 300) {
    showMessage("Slot > 299");
    return;
  }
  int p = finger.deleteModel(targetSlot);
  if (p == FINGERPRINT_OK) {
    Serial.println("✅ Deleted slot=" + String(targetSlot));
    String delPayload = String("{\"success\":true,\"slot\":") + targetSlot + "}";
    mqttClient.publish(DELETE_TOPIC, delPayload.c_str());
    showMessage("Deleted slot " + String(targetSlot));
  } else {
    Serial.println("❌ Delete failed");
    String delPayload = String("{\"success\":false,\"slot\":") + targetSlot + "}";
    mqttClient.publish(DELETE_TOPIC, delPayload.c_str());
    showMessage("Delete err");
  }
}

/* -------------------------------------------------------------
   OLED helper – now declared before any use
   ------------------------------------------------------------- */
void showMessage(const String& line1, const String& line2) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tr);
  u8g2.drawStr(0, 12, line1.c_str());
  if (line2.length()) u8g2.drawStr(0, 24, line2.c_str());
  u8g2.sendBuffer();
}

/* -------------------- SUPABASE HELPERS -------------------- */
bool beginSupabaseHttp(WiFiClientSecure& client, HTTPClient& http, const String& url) {
  client.setInsecure();                     // dev only – ignore cert validation
  client.setTimeout(15000);                 // 15,000 ms (Core 3.x uses milliseconds)
  client.setHandshakeTimeout(15);           // 15 s TLS handshake timeout
  http.setConnectTimeout(15000);
  http.setTimeout(15000);
  if (!http.begin(client, url)) {
    Serial.println("❌ http.begin failed");
    return false;
  }
  http.addHeader("apikey", SUPABASE_ANON_KEY);
  http.addHeader("Authorization", String("Bearer ") + SUPABASE_ANON_KEY);
  return true;
}

void logTlsError(WiFiClientSecure& client, int httpCode) {
  if (httpCode < 0) {
    char errBuf[128] = {0};
    client.lastError(errBuf, sizeof(errBuf));
    Serial.printf("TLS lastError: %s\n", errBuf);
  }
}

bool postSupabase(uint16_t slot, const String& name, const String& sid, const String& email) {
  String url = String("https://") + SUPABASE_HOST + "/rest/v1/student_fingerprints";
  DynamicJsonDocument doc(384);
  doc["slot"]  = slot;
  doc["name"]  = name;
  doc["sid"]   = sid;
  doc["email"] = email;
  String payload; serializeJson(doc, payload);

  WiFiClientSecure client;
  HTTPClient http;
  if (!beginSupabaseHttp(client, http, url)) return false;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Prefer", "return=minimal,resolution=merge-duplicates");
  int httpCode = http.POST(payload);
  Serial.printf("POST status: %d (%s)\n", httpCode, http.errorToString(httpCode).c_str());
  logTlsError(client, httpCode);
  if (httpCode >= 400) {
    Serial.println("POST body: " + http.getString());
  }
  http.end();
  return httpCode >= 200 && httpCode < 300;
}

bool getSupabase(uint16_t slot, String& outName, String& outSID) {
  String url = String("https://") + SUPABASE_HOST +
               "/rest/v1/student_fingerprints?slot=eq." + slot + "&select=name,sid";
  WiFiClientSecure client;
  HTTPClient http;
  if (!beginSupabaseHttp(client, http, url)) return false;
  int httpCode = http.GET();
  Serial.printf("GET status: %d (%s)\n", httpCode, http.errorToString(httpCode).c_str());
  logTlsError(client, httpCode);
  if (httpCode != 200) { http.end(); return false; }

  String body = http.getString();
  http.end();

  DynamicJsonDocument resp(512);
  DeserializationError err = deserializeJson(resp, body);
  if (err || resp.size() == 0) return false;
  outName = resp[0]["name"].as<String>();
  outSID  = resp[0]["sid"].as<String>();
  return true;
}

bool deleteSupabase(uint16_t slot) {
  String url = String("https://") + SUPABASE_HOST +
               "/rest/v1/student_fingerprints?slot=eq." + slot;
  WiFiClientSecure client;
  HTTPClient http;
  if (!beginSupabaseHttp(client, http, url)) return false;
  int httpCode = http.sendRequest("DELETE", "");
  Serial.printf("DELETE status: %d (%s)\n", httpCode, http.errorToString(httpCode).c_str());
  logTlsError(client, httpCode);
  http.end();
  return httpCode >= 200 && httpCode < 300;
}
