#ifdef BATTLAB_RECORDER
// BATTLAB Session Recorder - ESP32 glue: LittleFS adapter, sampling loop, BOOT button,
// web API, captive portal. All storage logic lives in rec_store.h (host tested).
#include "recorder.h"
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <sys/time.h>
#include <time.h>
#include "rec_store.h"
#include "rec_ui.h"

namespace recorder {
volatile uint8_t ledState = 0;

static const char *DEF_SSID = "Battlab recorder";
String apSsid() {
  Preferences p;
  p.begin("battlab-rec", true);
  String v = p.getString("ap_ssid", DEF_SSID);
  p.end();
  return v.length() ? v : String(DEF_SSID);
}
String apPass() {
  Preferences p;
  p.begin("battlab-rec", true);
  String v = p.getString("ap_pass", "");
  p.end();
  return v.length() >= 8 ? v : String("");
}

namespace {
uint32_t restartAt = 0;

// ---------- LittleFS adapter ----------
struct LfsFile : rec::IFile {
  fs::File f;
  explicit LfsFile(fs::File x) : f(x) {}
  ~LfsFile() override { f.close(); }
  int64_t size() override { return int64_t(f.size()); }
  bool seek(int64_t pos) override { return f.seek(uint32_t(pos), SeekSet); }
  size_t read(void *p, size_t n) override { return f.read(static_cast<uint8_t *>(p), n); }
  size_t write(const void *p, size_t n) override { return f.write(static_cast<const uint8_t *>(p), n); }
  void flush() override { f.flush(); }
};
struct LfsFs : rec::IFs {
  rec::IFile *open(const char *path, char mode) override {
    const char *m = mode == 'r' ? "r" : mode == 'w' ? "w" : mode == 'a' ? "a" : "r+";
    fs::File f = LittleFS.open(path, m);
    if (!f) return nullptr;
    return new LfsFile(f);
  }
  bool remove(const char *path) override { return LittleFS.remove(path); }
  bool exists(const char *path) override { return LittleFS.exists(path); }
  int list(const char *prefix, char names[][24], int maxn) override {
    int n = 0;
    fs::File root = LittleFS.open("/");
    if (!root) return 0;
    size_t pl = strlen(prefix);
    for (fs::File e = root.openNextFile(); e && n < maxn; e = root.openNextFile()) {
      const char *nm = e.name();
      const char *sl = strrchr(nm, '/');
      if (sl) nm = sl + 1;
      if (strncmp(nm, prefix, pl) == 0 && strlen(nm) < 24) strcpy(names[n++], nm);
      e.close();
    }
    root.close();
    return n;
  }
  // LittleFS.usedBytes() walks the whole file system (slow with MBs of data): cache it
  uint64_t tot = 0, use = 0;
  uint32_t useAt = 0;
  uint64_t total() override { if (!tot) tot = LittleFS.totalBytes(); return tot; }
  uint64_t used() override {
    if (!useAt || millis() - useAt > 15000) { use = LittleFS.usedBytes(); useAt = millis(); if (!useAt) useAt = 1; }
    return use;
  }
  void dirty() { useAt = 0; }
};

LfsFs gfs;
rec::Store *store = nullptr;
WebServer *W = nullptr;
SnapFn snapFn = nullptr;
bool (*guardFn)() = nullptr;
DNSServer dns;

struct Cfg { uint32_t rate = 1000; bool bg = true; } cfg;
uint32_t nextTick = 0, lastBgMs = 0;
bool pendingMark = false, haveLast = false;
rec::Point lastGood;
bool fsOk = false;
uint32_t gBootMs = 0;

// static buffers: the loop task has a small stack
rec::SessInfo gList[200];
uint8_t gBuf[2048];
char gLine[600];

uint32_t epochNow() {
  time_t t = time(nullptr);
  return t > 1700000000 ? uint32_t(t) : 0;
}
bool guard() { return guardFn ? guardFn() : true; }

void sendJson(int code, JsonDocument &d) {
  String s;
  serializeJson(d, s);
  W->sendHeader("Cache-Control", "no-store");
  W->send(code, "application/json", s);
}
void sendErr(int code, const char *msg) {
  String s = String("{\"error\":\"") + msg + "\"}";
  W->sendHeader("Cache-Control", "no-store");
  W->send(code, "application/json", s);
}
void cfgSave() {
  Preferences p;
  p.begin("battlab-rec", false);
  p.putUInt("rate", cfg.rate);
  p.putBool("bg", cfg.bg);
  p.end();
}
void cfgLoad() {
  Preferences p;
  p.begin("battlab-rec", true);
  cfg.rate = p.getUInt("rate", 1000);
  cfg.bg = p.getBool("bg", true);
  p.end();
  if (cfg.rate != 500 && cfg.rate != 1000 && cfg.rate != 2000 && cfg.rate != 5000) cfg.rate = 1000;
}

// ---------- sampling ----------
void fillPoint(const Live &L, uint8_t cells, rec::Point &p) {
  memset(&p, 0, sizeof p);
  p.v = L.s.voltage; p.a = -L.s.current; p.soc = L.s.soc; // BMS: + = charging; stored: + = discharging
  p.t1 = L.s.temp1; p.t2 = L.s.temp2; p.mos = L.s.mos;
  p.flags = (L.s.charge ? rec::F_CHG : 0) | (L.s.discharge ? rec::F_DSG : 0);
  for (int i = 0; i < 32 && i < cells; i++) p.cells[i] = L.s.cells[i] > 0.05f ? L.s.cells[i] : 0.f;
  p.n = cells;
}
bool liveOk(const Live &L) { return L.linked && L.have && L.ageMs < 5000; }

// record one sample if due; also called while a long download is streaming
void serviceRec() {
  if (!store || !store->recording()) return;
  uint32_t now = millis();
  if (int32_t(now - nextTick) < 0) return;
  Live L;
  snapFn(L);
  rec::Point p;
  uint8_t cells = store->cells();
  if (L.have) {
    fillPoint(L, cells, p);
    lastGood = p;
    haveLast = true;
    if (!L.linked || L.ageMs > 3000) p.flags |= rec::F_STALE;
  } else if (haveLast) {
    p = lastGood;
    p.flags |= rec::F_STALE;
  } else {
    memset(&p, 0, sizeof p);
    p.n = cells;
    p.flags = rec::F_STALE;
  }
  if (pendingMark) { p.flags |= rec::F_MARK; pendingMark = false; }
  bool ok = store->add(p);
  uint32_t rate = store->rateMs();
  nextTick += rate;
  if (int32_t(now - nextTick) > int32_t(5 * rate)) nextTick = now + rate; // we were stalled: resync
  if (!ok) ledState = 0;
}

void bgSample() {
  Live L;
  snapFn(L);
  if (!liveOk(L)) return;
  rec::Point p;
  fillPoint(L, uint8_t(L.s.count > 32 ? 32 : L.s.count), p);
  uint32_t e = epochNow();
  store->bgAdd(rec::makeBg(e ? e : (0x80000000u | (millis() / 1000)), p));
}

// result: 0 ok, 1 busy, 2 no BMS, 3 storage full, 4 storage error
int startRec(const char *nameIn, uint32_t rate) {
  if (store->recording()) return 1;
  Live L;
  snapFn(L);
  if (!liveOk(L)) return 2;
  char name[80];
  String nm = nameIn ? String(nameIn) : String("");
  nm.trim();
  if (nm.length() == 0) {
    uint32_t e = epochNow();
    if (e) {
      char t[24];
      rec::fmtTime(t, sizeof t, e);
      t[16] = 0; // minutes
      snprintf(name, sizeof name, "Session %s", t);
    } else name[0] = 0; // the store numbers it
  } else {
    strncpy(name, nm.c_str(), sizeof name - 1);
    name[sizeof name - 1] = 0;
  }
  int live = 0;
  for (int i = 0; i < 32; i++) if (L.s.cells[i] > 0.05f) live = i + 1; // highest cell that reports a voltage
  int want = L.s.count > live ? L.s.count : live;
  uint8_t cells = uint8_t(want < 1 ? 1 : (want > 32 ? 32 : want));
  int r = store->start(name, rate, cells, epochNow());
  if (r == 2) return 3;
  if (r != 0) return 4;
  nextTick = millis();
  pendingMark = false;
  haveLast = false;
  ledState = 1;
  serviceRec(); // first sample right away
  return 0;
}
void stopRec() {
  if (!store->recording()) return;
  gfs.dirty();
  store->stop();
  ledState = 0;
}

// BOOT button (GPIO0): short press = START / STOP
void button() {
  static bool down = false;
  static uint32_t t0 = 0;
  bool pressed = digitalRead(0) == LOW;
  uint32_t now = millis();
  if (pressed && !down) { down = true; t0 = now; }
  else if (!pressed && down) {
    down = false;
    uint32_t d = now - t0;
    if (d >= 60 && d < 1500) {
      if (store->recording()) stopRec();
      else startRec("", cfg.rate);
    }
  }
}

// ---------- web ----------
void hUi() {
  W->sendHeader("Content-Encoding", "gzip");
  W->sendHeader("Cache-Control", "no-cache");
  W->send_P(200, "text/html; charset=utf-8", reinterpret_cast<PGM_P>(REC_UI_GZ), REC_UI_GZ_LEN);
}
void hWelcome() {
  W->sendHeader("Cache-Control", "no-cache");
  W->send_P(200, "text/html; charset=utf-8", REC_WELCOME_HTML);
}
void hPortal() {
  W->sendHeader("Location", "http://192.168.4.1/welcome");
  W->sendHeader("Cache-Control", "no-store");
  W->send(302, "text/plain", "");
}
void hManifest() {
  W->sendHeader("Cache-Control", "max-age=3600");
  W->send_P(200, "application/manifest+json", REC_MANIFEST);
}
void hIcon() {
  W->sendHeader("Cache-Control", "max-age=86400");
  W->send_P(200, "image/png", reinterpret_cast<PGM_P>(REC_ICON_PNG), REC_ICON_PNG_LEN);
}
void hNotFound() {
  String h = W->hostHeader();
  String lan = WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("-");
  bool mine = h == "192.168.4.1" || h == "192.168.4.1:80" || h == lan || h == lan + ":80";
  if (!mine && h.length()) { hPortal(); return; } // any other name (captive-portal probes) -> welcome page
  sendErr(404, "not found");
}

void jsonLive(JsonDocument &d) {
  Live L;
  snapFn(L);
  d["linked"] = L.linked;
  d["live"] = liveOk(L);
  d["model"] = L.model;
  d["board"] = L.board;
  d["fw"] = L.fw;
  d["rssi"] = L.rssi;
  if (L.have) {
    d["age"] = L.ageMs;
    d["v"] = L.s.voltage;
    d["a"] = -L.s.current; // + = discharging (same as stored sessions)
    d["w"] = -L.s.voltage * L.s.current;
    d["soc"] = L.s.soc;
    d["t1"] = L.s.temp1;
    d["t2"] = L.s.temp2;
    d["mos"] = L.s.mos;
    d["chg"] = L.s.charge;
    d["dsg"] = L.s.discharge;
    d["cap"] = L.s.capacity;
    d["full"] = L.s.full;
    JsonArray c = d.createNestedArray("cells");
    for (int i = 0; i < 32; i++)
      if (L.s.cells[i] > 0.05f) c.add(int(L.s.cells[i] * 1000.f + .5f));
  }
}
void hState() {
  if (!guard()) return;
  DynamicJsonDocument d(4096);
  jsonLive(d);
  d["t"] = epochNow();
  d["rec"] = store->recording();
  d["fsok"] = fsOk;
  if (store->recording()) {
    d["id"] = store->activeId();
    d["name"] = store->name();
    d["n"] = store->count();
    d["rate"] = store->rateMs();
    d["cellsn"] = store->cells();
    d["elapsed"] = uint32_t((uint64_t(store->count()) * store->rateMs()) / 1000);
    const rec::Acc &a = store->acc();
    JsonObject o = d.createNestedObject("acc");
    o["ah"] = a.ah; o["wh"] = a.wh; o["peakW"] = a.peakW; o["peakA"] = a.peakA;
    o["minV"] = a.minV > 1e8f ? 0.f : a.minV; o["maxD"] = a.maxD;
  }
  d["stoppedFull"] = store->stoppedFull();
  JsonObject ap = d.createNestedObject("ap");
  ap["ssid"] = apSsid();
  ap["secured"] = apPass().length() > 0;
  JsonObject c = d.createNestedObject("cfg");
  c["rate"] = cfg.rate;
  c["bg"] = cfg.bg;
  uint64_t tot = gfs.total(), use = gfs.used();
  JsonObject f = d.createNestedObject("fs");
  f["total"] = uint32_t(tot);
  f["used"] = uint32_t(use);
  uint64_t fr = tot > use ? tot - use : 0;
  f["free"] = uint32_t(fr);
  uint32_t rs = rec::recSize(store->recording() ? store->cells() : 20);
  uint32_t rate = store->recording() ? store->rateMs() : cfg.rate;
  uint64_t usable = fr > rec::MIN_RUN_FREE ? fr - rec::MIN_RUN_FREE : 0;
  f["secs"] = uint32_t((usable / rs) * rate / 1000); // how long we can still record at this rate
  d["up"] = millis() / 1000;
  sendJson(200, d);
}
// JSON-escape a session name (UTF-8 passes through)
void jsonStr(String &o, const char *t) {
  o += '"';
  for (const char *p = t; *p; p++) {
    char c = *p;
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (uint8_t(c) < 0x20) o += ' ';
    else o += c;
  }
  o += '"';
}
// streamed (no big JSON buffer): up to 200 newest sessions
void hList() {
  if (!guard()) return;
  int n = store->list(gList, 200);
  W->setContentLength(CONTENT_LENGTH_UNKNOWN);
  W->sendHeader("Cache-Control", "no-store");
  W->send(200, "application/json", "");
  String o;
  o.reserve(1400);
  o = "{\"sessions\":[";
  char t[360];
  for (int i = 0; i < n; i++) {
    const rec::SessInfo &x = gList[i];
    if (i) o += ',';
    o += "{\"name\":";
    jsonStr(o, x.h.name);
    snprintf(t, sizeof t,
             ",\"id\":%u,\"t\":%lu,\"rate\":%lu,\"n\":%lu,\"dur\":%lu,\"cells\":%u,\"size\":%lu,\"st\":%u,"
             "\"ah\":%.3f,\"wh\":%.1f,\"pw\":%.1f,\"pa\":%.2f,\"minv\":%.2f,\"maxt\":%.1f,\"dmv\":%u,\"s0\":%u,\"s1\":%u}",
             unsigned(x.id), (unsigned long)x.h.startEpoch, (unsigned long)x.h.rateMs, (unsigned long)x.h.count,
             (unsigned long)x.h.durS, unsigned(x.h.cells), (unsigned long)x.fileSize, unsigned(x.active ? 3 : x.h.state),
             double(x.h.ah), double(x.h.wh), double(x.h.peakW), double(x.h.peakA),
             double(x.h.minV > 1e6f ? 0.f : x.h.minV), double(x.h.maxT < -1e6f ? 0.f : x.h.maxT),
             unsigned(x.h.maxDmv), unsigned(x.h.socStart), unsigned(x.h.socEnd));
    o += t;
    if (o.length() > 1100) { W->sendContent(o); o = ""; serviceRec(); }
  }
  snprintf(t, sizeof t, "],\"total\":%d,\"bg\":{\"n\":%lu}}", store->sessionCount(), (unsigned long)store->bgCount());
  o += t;
  W->sendContent(o);
  W->sendContent("");
}

bool idArg(uint16_t &id) {
  if (!W->hasArg("id")) return false;
  long v = W->arg("id").toInt();
  if (v < 1 || v > 9999) return false;
  id = uint16_t(v);
  return true;
}
// raw bytes: 128-byte header + records [from, from+n)
void hData() {
  if (!guard()) return;
  uint16_t id;
  if (!idArg(id)) { sendErr(400, "id"); return; }
  rec::IFile *f = store->openData(id);
  if (!f) { sendErr(404, "no session"); return; }
  rec::Header h;
  if (f->read(&h, sizeof h) != sizeof h || !rec::headerOk(h)) { delete f; sendErr(500, "bad file"); return; }
  uint64_t sz = uint64_t(f->size());
  uint32_t total = rec::countFromSize(h, sz);
  uint32_t from = W->hasArg("from") ? uint32_t(W->arg("from").toInt()) : 0;
  if (from > total) from = total;
  uint32_t cnt = total - from;
  if (W->hasArg("n")) { uint32_t q = uint32_t(W->arg("n").toInt()); if (q < cnt) cnt = q; }
  uint32_t rs = h.recSize;
  W->setContentLength(rec::HDR + uint32_t(uint64_t(cnt) * rs));
  W->sendHeader("Cache-Control", "no-store");
  W->sendHeader("X-Total", String(total));
  W->send(200, "application/octet-stream", "");
  WiFiClient c = W->client();
  c.write(reinterpret_cast<const uint8_t *>(&h), sizeof h);
  f->seek(int64_t(rec::HDR) + int64_t(from) * rs);
  uint64_t left = uint64_t(cnt) * rs;
  while (left > 0 && c.connected()) {
    size_t want = left > sizeof gBuf ? sizeof gBuf : size_t(left);
    size_t r = f->read(gBuf, want);
    if (r == 0) break;
    size_t off = 0;
    while (off < r && c.connected()) {
      size_t w = c.write(gBuf + off, r - off);
      if (w == 0) { delay(1); serviceRec(); } else off += w;
    }
    left -= r;
    serviceRec();
  }
  delete f;
}
void hBg() {
  if (!guard()) return;
  uint32_t total = store->bgCount();
  W->setContentLength(uint32_t(uint64_t(total) * rec::BG_REC));
  W->sendHeader("Cache-Control", "no-store");
  W->send(200, "application/octet-stream", "");
  WiFiClient c = W->client();
  static rec::BgRec chunk[64];
  uint32_t pos = 0;
  while (pos < total && c.connected()) {
    uint32_t got = store->bgRead(pos, 64, chunk);
    if (got == 0) break;
    const uint8_t *p = reinterpret_cast<const uint8_t *>(chunk);
    size_t len = size_t(got) * rec::BG_REC, off = 0;
    while (off < len && c.connected()) {
      size_t w = c.write(p + off, len - off);
      if (w == 0) { delay(1); serviceRec(); } else off += w;
    }
    pos += got;
    serviceRec();
  }
}
void hCsv() {
  if (!guard()) return;
  uint16_t id;
  if (!idArg(id)) { sendErr(400, "id"); return; }
  rec::IFile *f = store->openData(id);
  if (!f) { sendErr(404, "no session"); return; }
  rec::Header h;
  if (f->read(&h, sizeof h) != sizeof h || !rec::headerOk(h)) { delete f; sendErr(500, "bad file"); return; }
  uint32_t total = rec::countFromSize(h, uint64_t(f->size()));
  char fn[64], ts[24];
  if (h.startEpoch) {
    rec::fmtTime(ts, sizeof ts, h.startEpoch); // "YYYY-MM-DD HH:MM:SS" (Thai time)
    ts[10] = '_'; ts[13] = '-'; ts[16] = 0;    // -> YYYY-MM-DD_HH-MM
    snprintf(fn, sizeof fn, "attachment; filename=\"battlab_%s.csv\"", ts);
  } else snprintf(fn, sizeof fn, "attachment; filename=\"battlab_session_%u.csv\"", unsigned(id));
  W->setContentLength(CONTENT_LENGTH_UNKNOWN);
  W->sendHeader("Content-Disposition", fn);
  W->sendHeader("Cache-Control", "no-store");
  W->send(200, "text/csv", "");
  size_t n = rec::csvHeader(gLine, sizeof gLine, h.cells);
  W->sendContent(gLine, n);
  uint8_t rbuf[rec::FIX + 2 * rec::MAXC];
  String chunk;
  chunk.reserve(1400);
  for (uint32_t i = 0; i < total; i++) {
    if (f->read(rbuf, h.recSize) != h.recSize) break;
    rec::Point p;
    rec::decode(rbuf, h.cells, p);
    n = rec::csvRow(gLine, sizeof gLine, h, i, p);
    chunk.concat(gLine, n);
    if (chunk.length() > 1200) {
      W->sendContent(chunk);
      chunk = "";
      serviceRec();
      if (!W->client().connected()) break;
    }
  }
  if (chunk.length()) W->sendContent(chunk);
  W->sendContent("");
  delete f;
}
bool bodyJson(JsonDocument &d) {
  String b = W->arg("plain");
  if (b.length() == 0 || b.length() > 400) return false;
  return !deserializeJson(d, b);
}
void hStart() {
  if (!guard()) return;
  StaticJsonDocument<512> d;
  if (!bodyJson(d)) { sendErr(400, "json"); return; }
  uint32_t rate = d["rate"] | cfg.rate;
  if (rate != 500 && rate != 1000 && rate != 2000 && rate != 5000) { sendErr(400, "rate"); return; }
  if (rate != cfg.rate) { cfg.rate = rate; cfgSave(); }
  int r = startRec(d["name"] | "", rate);
  if (r == 0) {
    StaticJsonDocument<96> o;
    o["ok"] = true;
    o["id"] = store->activeId();
    sendJson(200, o);
    return;
  }
  static const char *const E[] = {"", "busy", "no_bms", "full", "storage"};
  sendErr(409, E[r]);
}
void hStop() {
  if (!guard()) return;
  stopRec();
  W->send(200, "application/json", "{\"ok\":true}");
}
void hMark() {
  if (!guard()) return;
  if (!store->recording()) { sendErr(409, "not_recording"); return; }
  pendingMark = true;
  W->send(200, "application/json", "{\"ok\":true}");
}
void hRename() {
  if (!guard()) return;
  StaticJsonDocument<512> d;
  if (!bodyJson(d) || !d["id"].is<int>()) { sendErr(400, "json"); return; }
  String nm = d["name"] | "";
  nm.trim();
  if (!nm.length()) { sendErr(400, "name"); return; }
  if (!store->rename(uint16_t(d["id"].as<int>()), nm.c_str())) { sendErr(404, "no session"); return; }
  W->send(200, "application/json", "{\"ok\":true}");
}
void hDelete() {
  if (!guard()) return;
  StaticJsonDocument<128> d;
  if (!bodyJson(d) || !d["id"].is<int>()) { sendErr(400, "json"); return; }
  if (!store->remove(uint16_t(d["id"].as<int>()))) { sendErr(409, "busy_or_missing"); return; }
  gfs.dirty();
  W->send(200, "application/json", "{\"ok\":true}");
}
void hCfg() {
  if (!guard()) return;
  StaticJsonDocument<256> d;
  if (!bodyJson(d)) { sendErr(400, "json"); return; }
  if (d.containsKey("rate")) {
    uint32_t r = d["rate"];
    if (r != 500 && r != 1000 && r != 2000 && r != 5000) { sendErr(400, "rate"); return; }
    cfg.rate = r;
  }
  if (d.containsKey("bg")) cfg.bg = d["bg"].as<bool>();
  cfgSave();
  W->send(200, "application/json", "{\"ok\":true}");
}
void hWifi() {
  if (!guard()) return;
  StaticJsonDocument<384> d;
  if (!bodyJson(d)) { sendErr(400, "json"); return; }
  if (store->recording()) { sendErr(409, "recording"); return; }
  String ssid = d["ssid"] | "", pass = d["pass"] | "";
  if (d["reset"] | false) { ssid = DEF_SSID; pass = ""; }
  ssid.trim();
  if (ssid.length() < 1 || ssid.length() > 32) { sendErr(400, "ssid_len"); return; }
  if (pass.length() && (pass.length() < 8 || pass.length() > 63)) { sendErr(400, "pass_len"); return; }
  for (size_t i = 0; i < pass.length(); i++)
    if (pass[i] < 32 || pass[i] > 126) { sendErr(400, "pass_chars"); return; }
  Preferences p;
  p.begin("battlab-rec", false);
  p.putString("ap_ssid", ssid);
  p.putString("ap_pass", pass);
  p.end();
  W->send(200, "application/json", "{\"ok\":true,\"restart\":true}");
  restartAt = millis() + 1500; // the hotspot restarts with the new name; the phone must rejoin
  if (restartAt == 0) restartAt = 1;
}
void hTime() {
  if (!guard()) return;
  StaticJsonDocument<128> d;
  if (!bodyJson(d)) { sendErr(400, "json"); return; }
  double e = d["epoch"] | 0.0;
  if (e < 1700000000.0 || e > 4100000000.0) { sendErr(400, "epoch"); return; }
  uint32_t cur = epochNow();
  if (cur == 0 || (cur > uint32_t(e) ? cur - uint32_t(e) : uint32_t(e) - cur) > 3) {
    struct timeval tv;
    tv.tv_sec = time_t(e);
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);
  }
  W->send(200, "application/json", "{\"ok\":true}");
}

} // namespace

void begin(WebServer &web, SnapFn snap, bool (*guardF)()) {
  W = &web;
  snapFn = snap;
  guardFn = guardF;
  pinMode(0, INPUT_PULLUP);
  fsOk = LittleFS.begin(true, "/littlefs", 10, "spiffs");
  cfgLoad();
  store = new rec::Store(gfs);
  if (fsOk) store->begin();
  gBootMs = millis();
  web.on("/", HTTP_GET, hUi);
  web.on("/index.html", HTTP_GET, hUi);
  web.on("/welcome", HTTP_GET, hWelcome);
  web.on("/manifest.webmanifest", HTTP_GET, hManifest);
  web.on("/icon-192.png", HTTP_GET, hIcon);
  web.on("/apple-touch-icon.png", HTTP_GET, hIcon);
  web.on("/apple-touch-icon-precomposed.png", HTTP_GET, hIcon);
  web.on("/favicon.ico", HTTP_GET, hIcon);
  // captive-portal probes (Android / iOS / Windows): send the phone to the welcome page
  static const char *const probes[] = {"/generate_204", "/gen_204", "/hotspot-detect.html", "/library/test/success.html",
                                        "/connecttest.txt", "/ncsi.txt", "/redirect", "/fwlink", "/canonical.html", "/success.txt"};
  for (size_t i = 0; i < sizeof probes / sizeof probes[0]; i++) web.on(probes[i], HTTP_GET, hPortal);
  web.on("/api/rec/state", HTTP_GET, hState);
  web.on("/api/rec/list", HTTP_GET, hList);
  web.on("/api/rec/data", HTTP_GET, hData);
  web.on("/api/rec/bg", HTTP_GET, hBg);
  web.on("/api/rec/csv", HTTP_GET, hCsv);
  web.on("/api/rec/start", HTTP_POST, hStart);
  web.on("/api/rec/stop", HTTP_POST, hStop);
  web.on("/api/rec/mark", HTTP_POST, hMark);
  web.on("/api/rec/rename", HTTP_POST, hRename);
  web.on("/api/rec/delete", HTTP_POST, hDelete);
  web.on("/api/rec/cfg", HTTP_POST, hCfg);
  web.on("/api/rec/time", HTTP_POST, hTime);
  web.on("/api/rec/wifi", HTTP_POST, hWifi);
  web.onNotFound(hNotFound);
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", IPAddress(192, 168, 4, 1));
}

void tick() {
  if (!store) return;
  if (restartAt && int32_t(millis() - restartAt) >= 0) { store->flushNow(); delay(100); ESP.restart(); }
  dns.processNextRequest();
  button();
  serviceRec();
  uint32_t now = millis();
  if (cfg.bg && fsOk && now - gBootMs > 20000 && now - lastBgMs >= 60000) {
    lastBgMs = now;
    bgSample();
  }
}

} // namespace recorder
#endif
