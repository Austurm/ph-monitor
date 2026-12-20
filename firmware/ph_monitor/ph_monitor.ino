/*
  Freshwater pH Monitor - ESP32 firmware

  - Reads the PH-4502C on GPIO 34 (through the 10k/20k divider)
  - Reads water temperature from a DS18B20 on GPIO 4 (4.7k pull-up to 3.3V), if one is connected
  - Makes its own WiFi hotspot "pH-Monitor" (password below) so a phone can connect at the river:
    join it, then open http://192.168.4.1/  - also joins your home/school WiFi if you fill it in
  - Three-point calibration (pH 4.01, 6.86, 9.18), saved on the ESP32
  - Keeps the last 24 h of readings (one per minute), saved in flash so a power cut doesn't lose them
  - Saves calibration on the ESP32 so it survives power cuts
  - Streams MON= JSON over USB. Only explicit buffer captures and resets change calibration.
  Build with firmware/build.py using the versions in README.md.
*/

// ======================= YOUR SETTINGS =======================
const char* WIFI_SSID = "YOUR_WIFI_NAME";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";   // leave as-is in the field: the hotspot below still works
const char* AP_SSID   = "pH-Monitor";             // the ESP32's own hotspot
const char* AP_PASS   = "phmonitor";              // at least 8 characters

// =============================================================

#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <esp_partition.h>
#include <esp_timer.h>
#include <time.h>
#include <sys/time.h>
#include <algorithm>
#include <OneWire.h>
#include <DallasTemperature.h>
#include "page.h"

const int      PH_PIN     = 34;
const float    DIVIDER    = 3.0f;      // 20k from PO to GPIO34, 10k from GPIO34 to ground
const int      TEMP_PIN   = 4;         // DS18B20 data pin
const uint32_t SAMPLE_MS  = 2000;      // live reading
const uint32_t LOG_MS     = 60000;     // history point every minute
const int      HIST       = 1440;      // 24 h of 1-minute points

struct Rec { uint32_t t; float ph; float v; float temp; };   // t = unix seconds
Rec hist[HIST];
int histHead = 0, histCount = 0;

// Calibration voltages (defaults until you calibrate). v918 = NAN until the pH 9.18 buffer is captured.
float v686 = 2.50f, v400 = 3.05f, v918 = NAN;
const float BUF4 = 4.01f;               // standard pH 4 buffer (potassium hydrogen phthalate, 4.005 at 25 °C)
struct Calibration { float points[4]; uint32_t savedAt; uint32_t captured; };
uint32_t calSavedAt = 0, captured = 0, sampleId = 0;
float calTemp = NAN;  // Legacy calibration has no recorded reference temperature.
float curV = NAN, curPh = NAN, curT = NAN;
uint32_t lastSample = 0, lastLog = 0;

WebServer server(80);
String editKey;
float draftMid = NAN, draftAcid = NAN, draftTemp = NAN;
uint32_t draftStart = 0;
uint32_t revision = 0, measuredAt = 0;
float voltageWindow[6];
unsigned windowCount = 0;
void observeVoltage() {
  if (millis() - measuredAt > 3500) windowCount = 0;
  measuredAt = millis();
  if (windowCount == 6) {
    for (int i = 1; i < 6; ++i) voltageWindow[i-1] = voltageWindow[i];
    --windowCount;
  }
  voltageWindow[windowCount++] = curV;
}
String captureToken() { return String(sampleId) + ":" + String(revision); }
bool stableSample() {
  if (windowCount != 6 || millis() - measuredAt > 3000) return false;
  auto limits = std::minmax_element(voltageWindow, voltageWindow + 6);
  return *limits.second - *limits.first <= 0.02001f;
}
void clearDraft() { ++revision; draftMid = draftAcid = draftTemp = NAN; }
bool authorizeEdit() {
  if (editKey.length() == 16 && server.header("X-Monitor-Key") == editKey) return true;
  server.send(403, "application/json", "{}");
  return false;
}
Preferences prefs;
OneWire oneWire(TEMP_PIN);
DallasTemperature tempSensor(&oneWire);

// ---------- Sensor ----------
float readVolts() {
  const int N = 41;
  uint32_t s[N];
  for (int i = 0; i < N; i++) { s[i] = analogReadMilliVolts(PH_PIN); delay(2); }
  std::sort(s, s + N);
  uint32_t sum = 0;
  for (int i = 10; i < N - 10; i++) sum += s[i];          // average the middle 21: drops spikes
  return (sum / 21.0f) / 1000.0f * DIVIDER;
}

// Two straight lines that meet at 6.86: acid side uses the 4 buffer, basic side uses 9.18 once it's captured.
// Without a 9.18 point the acid line is extended into the basic range, like the old two-point version.
float rawPh(float v) {
  bool basicSide = !isnan(v918) && ((v - v686) * (v918 - v686) > 0);
  if (basicSide) return 6.86f + (v - v686) * (9.18f - 6.86f) / (v918 - v686);
  return 6.86f + (v - v686) * (6.86f - BUF4) / (v686 - v400);
}

// Ideal Nernst slope scales with absolute temperature. Assumes pH 7 isopotential.
// This corrects the electrode response, not the sample's chemistry.
bool validTemp(float t) { return isfinite(t) && t >= -50 && t <= 100; }
bool atcActive() { return validTemp(calTemp) && validTemp(curT); }
float toPh(float v) {
  float ph = rawPh(v);
  if (!atcActive()) return ph;
  return 7.0f + (ph - 7.0f) * (calTemp + 273.15f) / (curT + 273.15f);
}

// Reads the DS18B20 without waiting: the previous request's result, then starts the next conversion
float readTemp() {
  float t = tempSensor.getTempCByIndex(0);
  tempSensor.requestTemperatures();
  return validTemp(t) ? t : NAN;
}

constexpr uint32_t MIN_EPOCH = 1600000000;
uint32_t uptimeSeconds() { return esp_timer_get_time() / 1000000ULL; }
uint32_t nowUnix() {
  time_t t = time(nullptr);
  return t >= MIN_EPOCH && t <= UINT32_MAX ? uint32_t(t) : 0;
}
String timestamp(uint32_t seconds) {
  return seconds >= MIN_EPOCH ? String((unsigned long)seconds) + "000" : String("null");
}

static_assert(sizeof(Rec) == 16, "Preserve the original history format");
const char* HIST_FILE = "/hist.bin";
bool historyMounted = false, historyOK = false;
int pendingThisBoot = 0;

// Never infer that a failed mount means the partition is empty.
bool mountHistory() {
  if (LittleFS.begin(false)) return true;
  const esp_partition_t* part = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
  if (!part || part->address != 0x290000 || part->size != 0x160000) return false;
  uint8_t block[512];
  for (size_t pos = 0; pos < part->size; pos += sizeof(block)) {
    if (esp_partition_read(part, pos, block, sizeof(block)) != ESP_OK) return false;
    for (uint8_t b : block) if (b != 0xff) return false;
  }
  return LittleFS.format() && LittleFS.begin(false);
}

void pushHist(const Rec& r) {
  hist[histHead] = r;
  histHead = (histHead + 1) % HIST;
  if (histCount < HIST) histCount++;
}
bool saveAllHistory() {
  if (!historyMounted) return false;
  File f = LittleFS.open("/hist.tmp", "w");
  if (!f) return false;
  int start = (histHead - histCount + HIST) % HIST;
  for (int i = 0; i < histCount; i++) {
    if (f.write((const uint8_t*)&hist[(start + i) % HIST], sizeof(Rec)) != sizeof(Rec)) {
      f.close();
      return false;
    }
  }
  f.close();
  File check = LittleFS.open("/hist.tmp", "r");
  if (!check || check.size() != histCount * sizeof(Rec)) return false;
  for (int i=0; i<histCount; ++i) {
    Rec copy;
    if (check.read((uint8_t*)&copy, sizeof(copy)) != sizeof(copy) ||
        memcmp(&copy, &hist[(start+i)%HIST], sizeof(copy)) != 0) return false;
  }
  check.close();
  return LittleFS.rename("/hist.tmp", HIST_FILE); // Atomic replacement on LittleFS
}
bool loadHistory() {
  if (!LittleFS.exists(HIST_FILE)) {
    if (!LittleFS.exists("/hist.tmp")) return true;
    if (!LittleFS.rename("/hist.tmp", HIST_FILE)) return false;
  }
  File f = LittleFS.open(HIST_FILE, "r");
  if (!f) return false;
  const size_t bytes = f.size();
  Rec r;
  const size_t complete = bytes - bytes % sizeof(Rec);
  for (size_t n = 0; n < complete; n += sizeof(Rec)) {
    if (f.read((uint8_t*)&r, sizeof(Rec)) != sizeof(Rec)) return false;
    if (!isfinite(r.ph) || !isfinite(r.v) || r.v < 0 || r.v > 10 ||
        (!isnan(r.temp) && !validTemp(r.temp))) return false;
    pushHist(r);
  }
  if (bytes == complete) return true;

  // A short read of a complete record is an I/O error. Only repair a known
  // trailing fragment after preserving and comparing the original byte for byte.
  if (!f.seek(0)) return false;
  File backup = LittleFS.open("/hist.bad", "w");
  if (!backup) return false;
  uint8_t block[256], copy[256];
  for (size_t n=0; n<bytes; n+=sizeof(block)) {
    size_t len = std::min(sizeof(block), bytes-n);
    if (f.read(block,len)!=len || backup.write(block,len)!=len) return false;
  }
  backup.close();
  File saved = LittleFS.open("/hist.bad","r");
  if (!saved || saved.size()!=bytes || !f.seek(0)) return false;
  for (size_t n=0; n<bytes; n+=sizeof(block)) {
    size_t len = std::min(sizeof(block), bytes-n);
    if (f.read(block,len)!=len || saved.read(copy,len)!=len || memcmp(block,copy,len)) return false;
  }
  saved.close();
  f.close();
  historyMounted = true;
  return saveAllHistory();
}

void resolveTime() {
  if (!pendingThisBoot) return;
  uint32_t now = nowUnix();
  if (!now) return;
  const uint32_t boot = now - uptimeSeconds();
  for (int i = 1; i <= pendingThisBoot; ++i) {
    Rec& r = hist[(histHead - i + HIST) % HIST];
    if (r.t < MIN_EPOCH) r.t += boot;
  }
  pendingThisBoot = 0;
  historyOK = saveAllHistory();
}
void addHistory() {
  uint32_t now = nowUnix();
  if (now) resolveTime();
  else if (pendingThisBoot < HIST) pendingThisBoot++;
  Rec r = { now ? now : uptimeSeconds(), curPh, curV, curT };
  pushHist(r);
  if (!historyMounted) return;
  if (!historyOK) { historyOK = saveAllHistory(); return; }
  File f = LittleFS.open(HIST_FILE, "a");
  if (!f) { historyOK = false; return; }
  size_t n = f.size();
  historyOK = f.write((const uint8_t*)&r, sizeof(Rec)) == sizeof(Rec);
  f.close();
  if (historyOK && n >= 2 * HIST * sizeof(Rec)) historyOK = saveAllHistory();
}

// ---------- Web handlers ----------
// JSON number, or null when there's no value (no DS18B20, no 9.18 point yet)
String num(float x, int dp) { return !isfinite(x) ? String("null") : String(x, dp); }

String stateJson() {
  return String("{\"firmware\":\"1.5\",\"sample\":") + sampleId +
         ",\"token\":\"" + captureToken() + "\"" +
         ",\"draftMid\":" + num(draftMid,5) + ",\"draftAcid\":" + num(draftAcid,5) +
         ",\"calMask\":" + captured + ",\"calAt\":" + timestamp(calSavedAt) +
         ",\"t\":" + timestamp(nowUnix()) + ",\"ph\":" + num(curPh, 3) + ",\"v\":" + num(curV, 5) +
         ",\"temp\":" + num(curT, 2) + ",\"v686\":" + num(v686, 5) + ",\"v400\":" + num(v400, 5) +
         ",\"v918\":" + num(v918, 5) + ",\"calTemp\":" + num(calTemp, 2) +
         ",\"atc\":" + (atcActive() ? "true" : "false") + ",\"storage\":" + (historyOK ? "true" : "false") + "}";
}
void sendNow() { server.send(200, "application/json", stateJson()); }

void sendHistory() {
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json", "");
  String chunk = "[";
  int start = (histHead - histCount + HIST) % HIST;
  for (int i = 0; i < histCount; i++) {
    const Rec& r = hist[(start + i) % HIST];
    chunk += String(i ? "," : "") + "[" + timestamp(r.t) + "," + num(r.ph, 3) + "," + num(r.v, 4) +
             "," + num(r.temp, 1) + "]";
    if (chunk.length() > 1000) { server.sendContent(chunk); chunk = ""; }
  }
  chunk += "]";
  server.sendContent(chunk);
  server.sendContent("");   // end of response
}

// Commit one consistent set in NVS. Fall back to the original keys on upgrade.
bool validCal(float mid, float acid, float base, float ref) {
  if (!isfinite(mid) || !isfinite(acid) || mid <= 0 || acid <= 0 || mid > 5.5f || acid > 5.5f ||
      fabsf(mid - acid) < 0.05f || (!isnan(ref) && !validTemp(ref))) return false;
  return isnan(base) || (isfinite(base) && base > 0 && base <= 5.5f &&
          fabsf(base - mid) >= 0.05f && (base - mid) * (acid - mid) < 0);
}
void useCal(const float* a) {
  v686 = a[0]; v400 = a[1]; v918 = a[2]; calTemp = a[3];
}
void loadCal() {
  Calibration current;
  // Only a complete, ordered v1.3 run can certify all three points.
  if (prefs.getBytesLength("cal4") == sizeof(current) &&
      prefs.getBytes("cal4", &current, sizeof(current)) == sizeof(current) &&
      validCal(current.points[0], current.points[1], current.points[2], current.points[3])) {
    useCal(current.points);
    calSavedAt = current.savedAt;
    captured = current.captured;
    return;
  }
  if (prefs.getBytesLength("cal3") == sizeof(current) &&
      prefs.getBytes("cal3", &current, sizeof(current)) == sizeof(current) &&
      validCal(current.points[0], current.points[1], current.points[2], current.points[3])) {
    useCal(current.points);
    calSavedAt = current.savedAt;
    return;
  }
  float a[4];
  if (prefs.getBytesLength("cal2") != sizeof(a) || prefs.getBytes("cal2", a, sizeof(a)) != sizeof(a)) {
    a[0] = prefs.getFloat("v686", v686);
    a[1] = prefs.getFloat("v400", v400);
    a[2] = prefs.getFloat("v918", v918);
    a[3] = NAN;
  }
  if (validCal(a[0], a[1], a[2], a[3])) useCal(a);
}
bool changeCal(String key, String token) {
  if (token != captureToken() || (key != "reset" && !stableSample())) return false;
  // Keep the working calibration intact until the entire set is saved.
  float a[] = {2.50f, 3.05f, NAN, NAN};
  uint32_t mask = 0;
  if (key != "reset") {
    if (!isfinite(curV) || curV < 0.5f || curV > 4.5f) return false;
    if (key == "v686") {
      clearDraft();
      draftStart = millis();
      draftMid = curV;
      draftTemp = curT;
      return true;
    }
    if (!isfinite(draftMid) || millis() - draftStart > 1800000UL) return false;
    float acid = key == "v400" ? curV : draftAcid;
    float slope = (acid - draftMid) / 2.85f;
    if (!isfinite(slope) || fabsf(slope) < 0.03f || fabsf(slope) > 0.45f) return false;
    if (key == "v400") { draftAcid = curV; ++revision; return true; }
    float ratio = (draftMid - curV) / 2.32f / slope;
    if (key != "v918" || ratio < 0.5f || ratio > 2.0f || !nowUnix()) return false;
    a[0] = draftMid; a[1] = acid; a[2] = curV; a[3] = draftTemp;
    mask = 7;
  }
  if (!validCal(a[0], a[1], a[2], a[3])) return false;
  Calibration next = {{a[0], a[1], a[2], a[3]}, mask ? nowUnix() : 0, mask};
  if (prefs.putBytes("cal4", &next, sizeof(next)) != sizeof(next)) return false;
  clearDraft();
  calSavedAt = next.savedAt;
  captured = mask;
  useCal(a);
  curPh = toPh(curV);
  return true;
}
void handleCal() {
  if (!authorizeEdit()) return;
  if (!changeCal(server.arg("capture"), server.arg("token"))) { server.send(400, "application/json", "{}"); return; }
  sendNow();
}
bool syncClock(String ms, bool explicitChange) {
  uint32_t before = nowUnix();
  if (before && !explicitChange) return false;
  if (ms.length() != 13) return false;
  for (int i = 0; i < 13; ++i) if (ms[i] < '0' || ms[i] > '9') return false;
  uint64_t val = strtoull(ms.c_str(), nullptr, 10);
  if (val / 1000 < MIN_EPOCH || val / 1000 > UINT32_MAX) return false;
  struct timeval tv = {};
  tv.tv_sec = val / 1000;
  tv.tv_usec = (val % 1000) * 1000;
  if (settimeofday(&tv, nullptr) != 0) return false;
  Serial.printf("CLOCK=%lu->%lu\n", (unsigned long)before, (unsigned long)tv.tv_sec);
  if (explicitChange) prefs.putULong64("lastClock", (uint64_t(before)<<32) | uint32_t(tv.tv_sec));
  resolveTime();
  return true;
}
void readSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n') { if (line.length() < 64) line += c; continue; }
    line.trim();
    if (line == "EDITKEY") Serial.println("KEY=" + editKey);
    if (line.startsWith("TIME=")) syncClock(line.substring(5), false);
    if (line.startsWith("SETTIME=")) Serial.println(syncClock(line.substring(8), true) ? "CLOCK_OK" : "CLOCK_ERROR");
    // Ignore legacy CAL= messages sent automatically by old dashboards.
    if (line.startsWith("CAPTURE=")) {
      int sep = line.indexOf(',', 8);
      Serial.println(sep > 8 && changeCal(line.substring(8, sep), line.substring(sep+1)) ? "CAL_OK" : "CAL_ERROR");
      Serial.println("MON=" + stateJson());
    }
    line = "";
  }
}
void handleTime() {
  bool correction = server.arg("correct") == "1";
  if (correction && !authorizeEdit()) return;
  server.send(syncClock(server.arg("t"), correction) ? 200 : 400, "application/json", "{}");
}
void handleClear() {
  if (!authorizeEdit()) return;
  if (!historyMounted) { server.send(503, "application/json", "{}"); return; }
  if ((LittleFS.exists("/hist.bad") && !LittleFS.remove("/hist.bad")) ||
      ((LittleFS.exists("/hist.tmp") && !LittleFS.remove("/hist.tmp")) ||
       (LittleFS.exists(HIST_FILE) && !LittleFS.remove(HIST_FILE)))) {
    server.send(500, "application/json", "{}"); return;
  }
  histHead = histCount = pendingThisBoot = 0;
  historyOK = historyMounted;
  server.send(200, "application/json", "{}");
}

// ---------- Setup / loop ----------
void setup() {
  Serial.begin(115200);
  analogSetAttenuation(ADC_11db);

  prefs.begin("ph", false);
  loadCal();
  historyMounted = mountHistory() && loadHistory();
  historyOK = historyMounted;
  if (!historyOK) Serial.println("History unavailable, using RAM only. Flash left intact.");

  tempSensor.begin();
  tempSensor.setWaitForConversion(false);
  tempSensor.requestTemperatures();

  // Own hotspot always on (for the field); also join normal WiFi if it's been filled in
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASS);
  revision = esp_random();
  editKey = prefs.getString("wifiEdit", "");
  if (editKey.length() != 16) {
    char key[17];
    snprintf(key, sizeof(key), "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
    if (prefs.putString("wifiEdit", key) == 16) editKey = key;
  }
  const char* headers[] = {"X-Monitor-Key"};
  server.collectHeaders(headers, 1);
  Serial.printf("Hotspot \"%s\" (password %s): open http://%s/\n", AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str());
  if (strcmp(WIFI_SSID, "YOUR_WIFI_NAME") != 0) {
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.print("Connecting to WiFi");
    for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print("."); }
    Serial.println();
    if (WiFi.status() == WL_CONNECTED) {
      Serial.print("Dashboard on your WiFi: http://"); Serial.println(WiFi.localIP());
      if (MDNS.begin("phmonitor")) Serial.println("Also try:  http://phmonitor.local");
    } else Serial.println("Couldn't join your WiFi - the hotspot still works.");
  }

  configTime(0, 0, "pool.ntp.org", "time.google.com");   // real timestamps for the chart/CSV

  server.on("/", []() { server.send_P(200, "text/html", INDEX_HTML); });
  server.on("/api/now", sendNow);
  server.on("/api/history", sendHistory);
  server.on("/api/cal", HTTP_POST, handleCal);
  server.on("/api/clear", HTTP_POST, handleClear);
  server.on("/api/time", HTTP_POST, handleTime);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();

  delay(800);                                   // first DS18B20 conversion
  curV = readVolts(); curT = readTemp(); curPh = toPh(curV);
  if (!histCount) addHistory();
  lastLog = millis();
}

void loop() {
  if (isfinite(draftMid) && millis() - draftStart > 1800000UL) clearDraft();
  server.handleClient();
  readSerial();
  resolveTime();

  uint32_t ms = millis();
  if (ms - lastSample >= SAMPLE_MS) {
    // Advance on the original cadence. Skip missed ticks without backfilling.
    lastSample += ((ms - lastSample) / SAMPLE_MS) * SAMPLE_MS;
    ++sampleId;
    curV = readVolts();
    observeVoltage();
    curT = readTemp();
    curPh = toPh(curV);
    Serial.println("MON=" + stateJson());
  }
  if (ms - lastLog >= LOG_MS) {
    lastLog += ((ms - lastLog) / LOG_MS) * LOG_MS;
    addHistory();
  }

}
