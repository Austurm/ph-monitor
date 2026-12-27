/*
  Freshwater pH Monitor - ESP32 firmware

  - Reads the PH-4502C on GPIO 34 (through the 10k/20k divider)
  - Reads water temperature from a DS18B20 on GPIO 4 (4.7k pull-up to 3.3V), if one is connected
  - Makes its own WiFi hotspot "pH-Monitor" (password via USB) so a phone can connect at the river:
    join it, then open http://192.168.4.1/  - also joins your home/school WiFi if you fill it in
  - Three-point calibration (pH 4.01, 6.86, 9.18), saved on the ESP32
  - Keeps the last 24 h of readings (one per minute), saved in flash so a power cut doesn't lose them
  - Saves calibration on the ESP32 so it survives power cuts
  - Streams MON= JSON over USB. Only explicit buffer captures and resets change calibration.
  Build with firmware/build.py using the versions in README.md.
*/

#include <sys/stat.h>
#include <errno.h>
// ======================= YOUR SETTINGS =======================
// The install files are public. build.py refuses to package them with your own WiFi filled in.
const char* WIFI_SSID = "YOUR_WIFI_NAME";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";   // leave as-is in the field: the hotspot below still works
const char* AP_SSID   = "pH-Monitor";             // the ESP32's own hotspot
String hotspotPass;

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

#include <esp_crc.h>
enum Quality : uint32_t {
  UNCHECKED=1, BUFFER=2, SETTLING=4, TEMP_FAULT=8, FLAT=16,
  NO_CLOCK=32, OUTSIDE_CAL=64, LEGACY=128, ATC_ON=256, CLOCK_STEP=512
};
struct Rec {
  uint32_t t; float ph,v,temp;
  uint32_t boot,seq,revision,flags,segment,uptime,check,crc;
};
Rec *hist = nullptr;
Rec measurement{};
uint32_t bootId, calRevision=0, checkedAt=0, segment=0, unchanged=0;
bool preferencesOK=false, recovery=false, rolling=false;
String deviceId;
float draftAcidTemp=NAN;
uint32_t requestedTempAt=0;
uint32_t crcOf(const Rec& r) {
  return esp_crc32_le(0,(const uint8_t*)&r,offsetof(Rec,crc));
}
int histHead = 0, histCount = 0;

// Calibration voltages (defaults until you calibrate). v918 = NAN until the pH 9.18 buffer is captured.
float v686 = 2.50f, v400 = 3.05f, v918 = NAN;
const float BUF4 = 4.01f;               // standard pH 4 buffer (potassium hydrogen phthalate, 4.005 at 25 °C)
struct Calibration { float points[4]; uint32_t savedAt; uint32_t captured; };
uint32_t calSavedAt = 0, captured = 0, sampleId = 0;
float calTemp = NAN;  // Legacy calibration has no recorded reference temperature.
float curV = NAN, curPh = NAN, curT = NAN;
int vcomp = 0;                          // manual voltage compensation in 0.1 V steps, included in curV
uint32_t lastSample = 0, lastLog = 0;

WebServer server(80);
String editKey;
float draftMid = NAN, draftAcid = NAN, draftTemp = NAN;
uint32_t referenceAt=0;
bool referenceReady(){
  return referenceAt && millis()-referenceAt<600000UL;
}
uint32_t draftStart = 0;
uint32_t revision = 0, measuredAt = 0;
const unsigned SETTLE = 30;               // samples compared before a buffer capture (60 s)
float voltageWindow[SETTLE];
unsigned windowCount = 0;
// A stalled loop (slow WiFi download) only skips samples. It says nothing about the probe, so the window stays.
void observeVoltage() {
  measuredAt = millis();
  if (windowCount == SETTLE) {
    for (unsigned i = 1; i < SETTLE; ++i) voltageWindow[i-1] = voltageWindow[i];
    --windowCount;
  }
  unchanged = windowCount && voltageWindow[windowCount-1] == curV ? unchanged+1 : 1;
  voltageWindow[windowCount++] = curV;
}
String captureToken() { return String(sampleId) + ":" + String(revision); }
// The dashboard polls every 2 s, so its token is often one sample old. Any calibration step changes the revision.
bool recentToken(const String& token) {
  const int sep = token.indexOf(':');
  return sep > 0 && token.substring(sep+1) == String(revision) &&
    sampleId - uint32_t(strtoull(token.c_str(), nullptr, 10)) <= 5;
}
bool stableSample() {
  if (windowCount < 6 || millis() - measuredAt > 3000) return false;
  auto limits = std::minmax_element(voltageWindow + windowCount - 6, voltageWindow + windowCount);
  return *limits.second - *limits.first <= 0.02001f;
}
// A slow probe looks stable for 10 s while it still drifts. Averages keep ADC noise from blocking a capture.
bool settledSample() {
  if (windowCount < SETTLE || !stableSample()) return false;
  float drift = 0;
  for (unsigned i = 0; i < 6; ++i) drift += voltageWindow[SETTLE-6+i] - voltageWindow[i];
  return fabsf(drift / 6) <= 0.01f;
}
void clearDraft() {
  ++revision;
  draftMid = draftAcid = draftTemp = draftAcidTemp = NAN;
}
bool authorizeEdit() {
  if (editKey.length() == 16 && server.header("X-Monitor-Key") == editKey) return true;
  server.send(403, "application/json", "{}");
  return false;
}
String secret() {
  char value[17];
  snprintf(value,sizeof value,"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
  return String(value);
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
  // The dashboard rejects voltages outside 0 to 10 V.
  return fminf(10, fmaxf(0, (sum / 21.0f) / 1000.0f * DIVIDER + vcomp * 0.1f));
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
bool validTemp(float t) { return isfinite(t) && t >= -50 && t <= 100 && t!=85.0f; }
bool atcActive() { return validTemp(calTemp) && validTemp(curT); }
float toPh(float v) {
  float ph = rawPh(v);
  if (!atcActive()) return ph;
  return 7.0f + (ph - 7.0f) * (calTemp + 273.15f) / (curT + 273.15f);
}

// Reads the DS18B20 without waiting: the previous request's result, then starts the next conversion
float readTemp() {
  const uint32_t age = millis()-requestedTempAt;
  if (age < 750) return NAN; // DS18B20 maximum 12-bit conversion interval
  float t = tempSensor.getTempCByIndex(0);
  if (!tempSensor.getDeviceCount()) tempSensor.begin();   // the library only looks for probes here
  tempSensor.requestTemperatures();
  requestedTempAt=millis();
  return age<=3500 && validTemp(t) ? t : NAN;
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

static_assert(sizeof(Rec)==48, "v1.6 fixed record");
const char* HIST_FILE = "/history16.bin";
bool historyMounted=false, historyOK=false;
bool readFailed=false;
int pendingThisBoot=0;
int lostRecords=0;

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
  if(!hist)return;
  if(histCount>=HIST-1)rolling=true;
  hist[histHead]=r;
  histHead=(histHead+1)%HIST;
  if(histCount<HIST)++histCount;
}
bool validRecord(const Rec& r,bool legacy) {
  return (legacy || r.crc==crcOf(r)) && isfinite(r.ph) &&
    isfinite(r.v) && r.v>=0 && r.v<=10 && (isnan(r.temp)||validTemp(r.temp));
}
// Never change a v1.5 file during migration. Keep damaged originals for recovery.
bool loadFile(const char* name,bool legacy) {
  File f=LittleFS.open(name,"r");
  if(!f)return false;
  size_t stride=legacy?16:sizeof(Rec);
  size_t remaining=f.size();
  while(remaining>=stride) {
    Rec r{};
    if(f.read((uint8_t*)&r,stride)!=stride)return false;
    remaining-=stride;
    if(!validRecord(r,legacy)){++lostRecords;continue;}
    if(legacy)r.flags=LEGACY;
    pushHist(r);
  }
  if(remaining)++lostRecords;
  return true;
}
bool saveAllHistory() {
  if(!historyMounted || !hist || readFailed)return false;
  File f=LittleFS.open("/next16","w");
  if(!f)return false;
  const int start=(histHead-histCount+HIST)%HIST;
  for(int i=0;i<histCount;++i){
    Rec &r=hist[(start+i)%HIST];
    r.crc=crcOf(r);
    if(f.write((const uint8_t*)&r,sizeof r)!=sizeof r)return false;
  }
  f.close();
  File check=LittleFS.open("/next16","r");
  if(!check || check.size()!=histCount*sizeof(Rec))return false;
  for(int i=0;i<histCount;++i){
    Rec copy;
    if(check.read((uint8_t*)&copy,sizeof copy)!=sizeof copy ||
       memcmp(&copy,&hist[(start+i)%HIST],sizeof copy))return false;
  }
  check.close();
  return LittleFS.rename("/next16",HIST_FILE);
}
bool loadHistory(){
  if(!hist || !historyMounted)return false;
  if(LittleFS.exists("/bad16") || LittleFS.exists("/hist.bad"))recovery=true;
  // exists() conflates a failed read-open with absence. Only ENOENT allows fallback.
  // "/next16" may be half written. Try the complete old files first.
  const char* candidates[]={HIST_FILE,"/hist.bin","/hist.tmp","/next16"};
  const char* name=nullptr;
  size_t fileSize=0;
  for(const char* path:candidates){
    struct stat info{};
    char full[48];
    snprintf(full,sizeof full,"/littlefs%s",path);
    errno=0;
    if(stat(full,&info)==0){name=path;fileSize=info.st_size;break;}
    if(errno!=ENOENT || LittleFS.exists(path)){readFailed=true;return false;}
  }
  if(!name)return true;
  const bool modern=name==HIST_FILE;
  bool legacy=strncmp(name,"/hist.",6)==0;
  File probe=LittleFS.open(name,"r");
  if(!probe || probe.size()!=fileSize){readFailed=true;return false;}
  probe.close();
  if(!loadFile(name,legacy) || (!modern && LittleFS.exists(HIST_FILE))){readFailed=true;return false;}
  if(lostRecords)recovery=true;
  if(modern && !lostRecords)return true;
  if(strcmp(name,"/next16")==0){
    if(!LittleFS.rename(name,HIST_FILE)){readFailed=true;return false;}
  }
  if(lostRecords && (modern || !legacy)){
    File src=LittleFS.open(HIST_FILE,"r");
    String backup="/bad16";
    if(LittleFS.exists(backup))backup+=String(bootId,HEX);
    if(!src || LittleFS.exists(backup)){readFailed=true;return false;}
    File dst=LittleFS.open(backup,"w");
    uint8_t buf[256];
    size_t left=src.size();
    if(!dst){readFailed=true;return false;}
    while(left){
      size_t n=std::min(left,sizeof buf);
      if(src.read(buf,n)!=n||dst.write(buf,n)!=n){readFailed=true;return false;}
      left-=n;
    }
    dst.close();
    File copy=LittleFS.open(backup,"r");
    if(!copy||copy.size()!=src.size()||!src.seek(0)){readFailed=true;return false;}
    uint8_t verify[256];
    left=src.size();
    while(left){
      size_t n=std::min(left,sizeof buf);
      if(src.read(buf,n)!=n||copy.read(verify,n)!=n||memcmp(buf,verify,n)){readFailed=true;return false;}
      left-=n;
    }
  }
  return saveAllHistory();
}
void resolveTime(){
  uint32_t now=nowUnix();
  if(!pendingThisBoot||!now||!hist)return;
  for(int i=1;i<=pendingThisBoot;++i){
    Rec& r=hist[(histHead-i+HIST)%HIST];
    if(!r.t && r.boot==bootId)r.t=now-(uptimeSeconds()-r.uptime);
  }
  pendingThisBoot=0;
  historyOK=saveAllHistory();
}
void addHistory(){
  if(!hist)return;
  resolveTime();
  Rec r=measurement;
  if(!r.t && pendingThisBoot<HIST)++pendingThisBoot;
  r.crc=crcOf(r);
  pushHist(r);
  if(!historyMounted)return;
  if(!historyOK){historyOK=saveAllHistory();return;}
  File f=LittleFS.open(HIST_FILE,"a");
  if(!f){historyOK=false;return;}
  size_t n=f.size();
  historyOK=f.write((const uint8_t*)&r,sizeof r)==sizeof r;
  f.close();
  File check=LittleFS.open(HIST_FILE,"r");
  Rec copy{};
  historyOK=historyOK && check && check.size()==n+sizeof r &&
    check.seek(n) && check.read((uint8_t*)&copy,sizeof copy)==sizeof copy &&
    !memcmp(&copy,&r,sizeof r);
  check.close();
  if(historyOK && n>=2*HIST*sizeof r)historyOK=saveAllHistory();
}
void recordSample(){
  static uint32_t prevTime=0,prevUptime=0;
  const uint32_t t=nowUnix(),up=uptimeSeconds();
  uint32_t flags=0;
  if(!referenceReady())referenceAt=0;
  if(prevTime && (!t || llabs(int64_t(t)-prevTime-(up-prevUptime))>3)){
    referenceAt=0;++segment;flags|=CLOCK_STEP;checkedAt=0;
  }
  prevTime=t;prevUptime=up;
  // One failed or late temperature read is not a lost probe. Five in a row (10 s) is.
  static uint8_t tempMisses=0;
  if(validTemp(curT))tempMisses=0;else if(tempMisses<5)++tempMisses;
  if(tempMisses>=5||unchanged>=16||!t){checkedAt=0;referenceAt=0;}
  if(!checkedAt || captured!=7 || !preferencesOK)flags|=UNCHECKED;
  if(isfinite(draftMid))flags|=BUFFER;
  if(!stableSample())flags|=SETTLING;
  if(!validTemp(curT)||!atcActive())flags|=TEMP_FAULT;
  if(unchanged>=16)flags|=FLAT;
  if(!t)flags|=NO_CLOCK;
  if(curPh<BUF4 || curPh>9.18f)flags|=OUTSIDE_CAL;
  if(atcActive())flags|=ATC_ON;
  measurement={t,curPh,curV,curT,bootId,sampleId,calRevision,flags,segment,up,checkedAt,0};
}

// ---------- Web handlers ----------
// JSON number, or null when there's no value (no DS18B20, no 9.18 point yet)
String num(float x, int dp) { return !isfinite(x) ? String("null") : String(x, dp); }

String stateJson() {
  return String("{\"firmware\":\"1.6.4\",\"sample\":") + sampleId +
    ",\"device\":\"" + deviceId + "\",\"boot\":" + bootId +
    ",\"acquired\":" + timestamp(measurement.t) +
    ",\"uptime\":" + measurement.uptime + ",\"segment\":" + segment +
    ",\"flags\":" + measurement.flags + ",\"revision\":" + measurement.revision +
    ",\"check\":" + timestamp(measurement.check) +
    ",\"referenceReady\":" + (referenceReady()?"true":"false") +
    ",\"captureReady\":" + (settledSample()?"true":"false") +
    ",\"verified\":" + (checkedAt?"true":"false") +
    ",\"nvs\":" + (preferencesOK?"true":"false") +
    ",\"recovery\":" + (recovery?"true":"false") +
    ",\"rolling\":" + (rolling?"true":"false") +
    ",\"lost\":" + lostRecords + ",\"draftTemp\":" + num(draftTemp,2) +
    ",\"acidTemp\":" + num(draftAcidTemp,2) +
         ",\"token\":\"" + captureToken() + "\"" +
         ",\"draftMid\":" + num(draftMid,5) + ",\"draftAcid\":" + num(draftAcid,5) +
         ",\"comp\":" + vcomp + ",\"calMask\":" + captured + ",\"calAt\":" + timestamp(calSavedAt) +
         ",\"t\":" + timestamp(nowUnix()) + ",\"ph\":" + num(curPh, 3) + ",\"v\":" + num(curV, 5) +
         ",\"temp\":" + num(curT, 2) + ",\"v686\":" + num(v686, 5) + ",\"v400\":" + num(v400, 5) +
         ",\"v918\":" + num(v918,5) + ",\"calTemp\":" + num(calTemp,2) +
         ",\"atc\":" + ((measurement.flags&ATC_ON)?"true":"false") +
         ",\"storage\":" + (historyOK?"true":"false") + "}";
}
void sendNow() { server.sendHeader("Cache-Control","no-store");server.send(200, "application/json", stateJson()); }

void sendHistory() {
  server.sendHeader("Cache-Control","no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json", "");
  String chunk = "[";
  int start = (histHead - histCount + HIST) % HIST;
  for (int i = 0; i < histCount; i++) {
    const Rec& r = hist[(start + i) % HIST];
    chunk += String(i?",":"")+"["+timestamp(r.t)+","+num(r.ph,3)+","+num(r.v,5)+","+
      num(r.temp,2)+",\""+deviceId+"\","+r.boot+","+r.seq+","+r.revision+","+
      r.flags+","+r.segment+","+r.uptime+","+timestamp(r.check)+"]";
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
    calRevision=esp_crc32_le(0,(const uint8_t*)&current,sizeof current);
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
  const bool buffer=key=="v686" || key=="v400" || key=="v918";
  const bool comp=!strncmp(key.c_str(),"comp",4);
  if(!preferencesOK || !recentToken(token) ||
     (key!="reset" && key!="pause" && !comp && (!(buffer?settledSample():stableSample()) || unchanged>=16)))return false;
  if(key=="acidCheck" || key=="baseCheck"){
    // Gross polarity screen only. The operator must apply their own tighter limits.
    const float target=key=="acidCheck"?BUF4:9.18f;
    referenceAt=0;
    if(checkedAt || !calSavedAt || calSavedAt>nowUnix() || captured!=7 || !isfinite(v918) || !atcActive() || !nowUnix() ||
       isfinite(draftMid) || !isfinite(curPh) || fabsf(curPh-target)>0.2f)return false;
    referenceAt=millis();++revision;windowCount=0;
    return true;
  }
  if(key=="verify"){
    if(!referenceReady() || !isfinite(curPh))return false;
    if(captured!=7 || !atcActive() || !nowUnix() || isfinite(draftMid) ||
       curPh<BUF4 || curPh>9.18f)return false;
    referenceAt=0;checkedAt=nowUnix();++revision;windowCount=0;
    return true;
  }
  if(key=="pause"){referenceAt=0;checkedAt=0;++revision;return true;}
  if(comp){  // "comp-5" sets -0.5 V. Refused during a calibration, so no captured buffer is lost.
    char* end;
    const long next=strtol(key.c_str()+4,&end,10);
    if(end==key.c_str()+4 || *end || next<-20 || next>20 || isfinite(draftMid) || prefs.putInt("vcomp",next)!=4)return false;
    calRevision+=next-vcomp;vcomp=next;   // history rows show that the pH basis changed
    referenceAt=0;checkedAt=0;++revision;windowCount=0;
    return true;
  }
  // Keep the working calibration intact until the entire set is saved.
  float a[] = {2.50f, 3.05f, NAN, NAN};
  uint32_t mask = 0;
  if (key != "reset") {
    if(!isfinite(curV)||curV<0.5f||curV>4.5f||!validTemp(curT))return false;
    if (key == "v686") {
      referenceAt=0;clearDraft();
      checkedAt=0;
      draftStart = millis();
      draftMid = curV;
      draftTemp = curT;
      return true;
    }
    if (!isfinite(draftMid) || millis() - draftStart > 1800000UL) return false;
    float acid = key == "v400" ? curV : draftAcid;
    float slope = (acid - draftMid) / 2.85f;
    if (!isfinite(slope) || fabsf(slope) < 0.03f || fabsf(slope) > 0.45f) return false;
    // A 1 C span is twice the DS18B20 nominal +/-0.5 C accuracy near 25 C.
    // This is a consistency screen, not a certified buffer tolerance.
    if(fabsf(curT-draftTemp)>1.0f)return false;
    if(key=="v400"){draftAcid=curV;draftAcidTemp=curT;++revision;return true;}
    if(!validTemp(draftAcidTemp)||fabsf(curT-draftAcidTemp)>1.0f)return false;
    float ratio = (draftMid - curV) / 2.32f / slope;
    if (key != "v918" || ratio < 0.5f || ratio > 2.0f || !nowUnix()) return false;
    a[0] = draftMid; a[1] = acid; a[2] = curV; a[3] = draftTemp;
    mask = 7;
  }
  if (!validCal(a[0], a[1], a[2], a[3])) return false;
  Calibration next = {{a[0], a[1], a[2], a[3]}, mask ? nowUnix() : 0, mask};
  if(prefs.putBytes("cal4",&next,sizeof next)!=sizeof next)return false;
  Calibration saved{};
  if(prefs.getBytes("cal4",&saved,sizeof saved)!=sizeof saved || memcmp(&next,&saved,sizeof next)){
    preferencesOK=false;checkedAt=0;return false;
  }
  referenceAt=0;
  calRevision=esp_crc32_le(0,(const uint8_t*)&next,sizeof next)+vcomp;
  checkedAt=0;windowCount=0;
  clearDraft();
  calSavedAt = next.savedAt;
  captured = mask;
  useCal(a);
  // The next acquisition uses the new calibration. Never rewrite this sample.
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
    if(line=="EDITKEY")Serial.println("KEY="+editKey);
    if(line=="APKEY")Serial.println("APKEY="+hotspotPass);
    if(line=="RESET_AP_PASSWORD_CONFIRM"){
      // Replaces the hotspot password and the WiFi edit key.
      const String key=secret(),pass=secret();
      if(prefs.putString("wifiEdit",key)==16)editKey=key;
      if(editKey==key && prefs.putString("ap16",pass)==16){
        hotspotPass=pass;
        WiFi.softAPdisconnect(true);
        WiFi.softAP(AP_SSID,hotspotPass.c_str());
        Serial.println("AP_RESET_OK");
      }else Serial.println("AP_RESET_FAILED");
    }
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
  // Storage that does not work is erased only when the operator asks for exactly that.
  if(hist && !historyOK && server.arg("format")=="1"){
    historyMounted=LittleFS.format() && LittleFS.begin(false);
    if(historyMounted){readFailed=recovery=false;lostRecords=0;}
  }
  if(!hist||!historyMounted||readFailed){server.send(503,"application/json","{}");return;}
  // A committed empty modern file prevents legacy import on the next boot.
  int count=histCount;
  histCount=0;
  if(!saveAllHistory()){
    histCount=count;server.send(500,"application/json","{}");return;
  }
  histHead=pendingThisBoot=0;
  rolling=false;historyOK=true;
  server.send(200, "application/json", "{}");
}

// ---------- Setup / loop ----------
void setup() {
  Serial.begin(115200);
  analogSetAttenuation(ADC_11db);

  preferencesOK=prefs.begin("ph",false);
  if(preferencesOK)loadCal();
  vcomp=constrain(prefs.getInt("vcomp",0),-20,20);calRevision+=vcomp;
  hist=(Rec*)calloc(HIST,sizeof(Rec));
  WiFi.mode(WIFI_STA);
  bootId=esp_random();
  historyMounted=mountHistory();
  historyOK=loadHistory();
  if (!historyOK) Serial.println("History unavailable. Export immediately.");

  tempSensor.begin();
  tempSensor.setWaitForConversion(false);
  tempSensor.requestTemperatures();
  requestedTempAt=millis();
  // Own hotspot always on (for the field); also join normal WiFi if it's been filled in
  hotspotPass=prefs.getString("ap16","");
  if(!hotspotPass.length() && preferencesOK && !prefs.isKey("ap16")){
    hotspotPass=secret();
    if(prefs.putString("ap16",hotspotPass)!=16)preferencesOK=false;
  }
  deviceId=prefs.getString("id16","");
  if(deviceId.length()!=16){
    deviceId=secret();
    if(prefs.putString("id16",deviceId)!=16)preferencesOK=false;
  }
  if(hotspotPass.length()==16 && preferencesOK)WiFi.softAP(AP_SSID,hotspotPass.c_str());
  revision=esp_random();
  editKey=prefs.getString("wifiEdit","");
  if (editKey.length() != 16) {
    const String key = secret();
    if (prefs.putString("wifiEdit", key) == 16) editKey = key;
  }
  const char* headers[] = {"X-Monitor-Key"};
  server.collectHeaders(headers, 1);
  Serial.println("Hotspot pH-Monitor. Request credentials over USB.");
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

  server.on("/", []() {
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/html", (const char*)INDEX_GZ, sizeof INDEX_GZ);
  });
  server.on("/api/now", sendNow);
  server.on("/api/history", sendHistory);
  server.on("/api/cal", HTTP_POST, handleCal);
  server.on("/api/clear", HTTP_POST, handleClear);
  server.on("/api/time", HTTP_POST, handleTime);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();

  delay(800);                                   // first DS18B20 conversion
  curV=readVolts();curT=readTemp();curPh=toPh(curV);
  recordSample();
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
    recordSample();
    Serial.println("MON="+stateJson());
  }
  if (ms - lastLog >= LOG_MS) {
    lastLog += ((ms - lastLog) / LOG_MS) * LOG_MS;
    addHistory();
  }

}
