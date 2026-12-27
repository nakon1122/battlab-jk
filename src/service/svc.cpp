// BATTLAB Service — on-board display glue for the technician tool.
// Compiled ONLY in the service builds (es3c40-service / cyd35-service); the
// build filter drops display.cpp and compiles this instead. It provides the
// same symbols main.cpp calls (displayStart / gfxHold / gfxRelease /
// displayCfgGet / displayCfgSet) and draws the screens from svc_ui.h using the
// live BMS snapshot (takeDisplaySnapshot) and the shared BMS actions.
// Only the 40x20 tiles whose content changed are painted and sent.
#include "display.h"

#ifndef BATTLAB_SERVICE
// not a service build: this file contributes nothing (display.cpp is used)
#else
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <Preferences.h>
#include <WiFi.h>
#include <algorithm>
#include <esp_heap_caps.h>
#pragma GCC optimize("O2") // the painter runs for every pixel
#include "svc_app.h"

#ifdef BATTLAB_SIM // PC test (test/svc_board_test.cpp)
#include "sim_lgfx.h"
#elif defined(BATTLAB_ES3C40)
#include "lgfx_es3c40.h"
#else
// ESP32-3248S035 ("CYD" 3.5"): ST7796 over SPI + XPT2046 resistive touch.
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796 panel_;
  lgfx::Bus_SPI bus_;
  lgfx::Light_PWM light_;
  lgfx::Touch_XPT2046 touch_;
public:
  void configure(bool invert, bool rgbOrder) {
    { auto cfg = bus_.config();
      cfg.spi_host = HSPI_HOST; cfg.spi_mode = 0; cfg.freq_write = 27000000; cfg.freq_read = 16000000;
      cfg.spi_3wire = false; cfg.use_lock = true; cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = 14; cfg.pin_mosi = 13; cfg.pin_miso = 12; cfg.pin_dc = 2;
      bus_.config(cfg); panel_.setBus(&bus_); }
    { auto cfg = panel_.config();
      cfg.pin_cs = 15; cfg.pin_rst = -1; cfg.pin_busy = -1;
      cfg.panel_width = 320; cfg.panel_height = 480; cfg.offset_x = 0; cfg.offset_y = 0;
      cfg.offset_rotation = 0; cfg.readable = true; cfg.invert = invert; cfg.rgb_order = rgbOrder;
      cfg.dlen_16bit = false; cfg.bus_shared = true; panel_.config(cfg); }
    { auto cfg = light_.config();
      cfg.pin_bl = 27; cfg.invert = false; cfg.freq = 12000; cfg.pwm_channel = 7;
      light_.config(cfg); panel_.setLight(&light_); }
    { auto cfg = touch_.config();
      cfg.x_min = 300; cfg.x_max = 3900; cfg.y_min = 200; cfg.y_max = 3900;
      cfg.pin_int = 36; cfg.bus_shared = true; cfg.offset_rotation = 0; cfg.spi_host = HSPI_HOST;
      cfg.freq = 1000000; cfg.pin_sclk = 14; cfg.pin_mosi = 13; cfg.pin_miso = 12; cfg.pin_cs = 33;
      touch_.config(cfg); panel_.setTouch(&touch_); }
    setPanel(&panel_);
  }
};
#endif
#if defined(BATTLAB_ES3C40) && !defined(BATTLAB_SIM)
#include "svc_audio.h"
#elif defined(BATTLAB_ES3C40) // PC test: only notes what would be heard
namespace svc { static std::vector<uint8_t> heard; static volatile uint8_t audioVol = 3; static volatile bool audioTalk = true; static bool audioStart() { return true; } static void audioPlay(uint8_t id) { heard.push_back(id); } }
#endif
#ifndef BATTLAB_SCREEN_INV_DEFAULT
#define BATTLAB_SCREEN_INV_DEFAULT false
#endif

static LGFX tft;
static const uint8_t BL_LEVEL[6] = {0, 40, 90, 140, 200, 255};

// ---- persisted settings ----
static uint8_t cfgBl = 4, cfgRot = 1, cfgVol = 3, cfgTalk = 1; // brightness 1..5, rotation, volume 0..5, Thai phrases
static volatile bool wantApply = false;
static void cfgLoad() {
  Preferences p; p.begin("battlab-svc", true);
  cfgBl = p.getUChar("bl", 4); cfgRot = p.getUChar("rot", 1) & 7;
  uiLang = p.getUChar("lang", 0) & 1; cfgVol = p.getUChar("vol", 3); cfgTalk = p.getUChar("talk", 1) & 1;
  p.end();
  if (cfgVol > 5) cfgVol = 3;
  if (cfgBl < 1 || cfgBl > 5) cfgBl = 4;
  if (cfgRot != 1 && cfgRot != 3) cfgRot = 1;
}
static void cfgSave() {
  Preferences p; p.begin("battlab-svc", false);
  p.putUChar("bl", cfgBl); p.putUChar("rot", cfgRot); p.putUChar("lang", uiLang); p.putUChar("vol", cfgVol); p.putUChar("talk", cfgTalk);
  p.end();
}

void displayCfgGet(JsonObject o) {
  o["bl"] = cfgBl; o["rot"] = cfgRot; o["lang"] = uiLang; o["vol"] = cfgVol; o["talk"] = cfgTalk;
}
const char *displayCfgSet(JsonObjectConst a) {
  if (a.containsKey("bl")) { int v = a["bl"]; if (v < 1 || v > 5) return "brightness 1-5"; cfgBl = v; }
  if (a.containsKey("vol")) { int v = a["vol"]; if (v < 0 || v > 5) return "volume 0-5"; cfgVol = v; }
  if (a.containsKey("talk")) cfgTalk = (int)a["talk"] & 1;
  if (a.containsKey("lang")) uiLang = (int)a["lang"] & 1;
  if (a.containsKey("rot")) { int v = a["rot"]; if (v != 1 && v != 3) return "rot 1 or 3"; cfgRot = v; }
  cfgSave();
  wantApply = true;
  return nullptr;
}

// ---- gfx mutex shared with the cloud TLS task (same contract as display.cpp) ----
static SemaphoreHandle_t gfxMutex = nullptr;
bool gfxHold(uint32_t waitMs) { return !gfxMutex || xSemaphoreTake(gfxMutex, pdMS_TO_TICKS(waitMs)) == pdTRUE; }
void gfxRelease() { if (gfxMutex) xSemaphoreGive(gfxMutex); }

// ---- buttons -> shared BMS code in main.cpp ----
static DisplaySnap snap; // last snapshot (display task only)
static volatile bool wantCal = false, wantRestart = false;
struct DeviceBackend : svc::Backend {
  void scan() override { bmsScan(); }
  void autoFind() override { bmsAuto(); }
  void disconnect() override { bmsDisconnect(); }
  bool connect(const svc::Dev &d) override { return bmsConnect(String(d.mac.c_str()), d.type, "AUTO"); }
  void read() override { bmsRead(); }
  const char *check(int i, float v) override {
    if (snap.family == 1) return snap.jkFresh ? bmsw::checkJkValue(snap.jk, i, v) : "settings not read yet";
    return bset::check(snap.family, snap.pv, snap.pvHave, i, v);
  }
  const char *write(int i, float v) override { return bmsWriteParam(i, v); }
  const char *setSwitch(int w, bool on) override { return bmsSetSwitch(w, on); }
  void save() override;
  void restart() override { wantRestart = true; }
  void calibrate() override { wantCal = true; }
#ifdef BATTLAB_ES3C40
  void sound(uint8_t id) override { svc::audioPlay(id); }
#endif
};
static DeviceBackend backend;
static svc::App app(backend);
static svc::Pace pace;
static void applySound() {
#ifdef BATTLAB_ES3C40
  svc::audioVol = cfgVol; svc::audioTalk = cfgTalk;
#endif
}
void DeviceBackend::save() { cfgVol = app.d.vol; cfgTalk = app.d.talk; applySound(); cfgBl = app.d.bright; cfgRot = app.d.flip ? 3 : 1; cfgSave(); wantApply = true; }

// ---- map the BMS snapshot to the UI data ----
static String devsJson;
static void fill() {
  svc::SvcData &s = app.d;
  takeDisplaySnapshot(snap);
  const DisplaySnap &d = snap;
  const jk::Sample &m = d.sample;
  s.connected = d.linked; s.live = d.live; s.scanning = d.scanning;
  s.model = d.model.length() ? d.model.c_str() : d.detected.length() ? d.detected.c_str() : "BMS";
  s.mac = d.mac.c_str(); s.firmware = d.firmware.c_str();
  if (pace.shown > 0) s.firmware += " · " + std::to_string(int(1000 / pace.shown + .5f)) + " fps"; // measured on this board
  s.firmware += " · " + std::to_string(d.freeHeap / 1024) + "/" + std::to_string(d.maxBlock / 1024) + "k"; // free RAM / largest piece
  s.link = d.linked ? 2 : d.state == "CONNECT_FAILED" ? 3 : d.state == "GATT_UNSUPPORTED" ? 4 : 1; s.linkErr = d.bleErr;
  s.cellCount = m.count <= 32 ? (int)m.count : 0;
  for (int i = 0; i < 32; i++) s.cells[i] = m.cells[i];
  s.voltage = m.voltage; s.current = m.current; s.soc = m.soc;
  s.capacity = m.capacity; s.full = m.full;
  s.tMos = m.mos; s.t1 = m.temp1; s.t2 = m.temp2;
  s.rssi = d.rssi; s.bright = cfgBl; s.flip = cfgRot == 3; s.vol = cfgVol; s.talk = cfgTalk;
  s.codeBt = d.codeBt.c_str(); s.codeSet = d.codeSet.c_str();
  s.family = d.linked ? d.family : 0;
  bool jk = s.family == 1 && d.jkFresh;
  s.swHave[0] = s.swHave[1] = s.live && s.family; s.swHave[2] = s.live && jk;
  s.sw[0] = jk ? d.jk.sw[0] : m.charge; s.sw[1] = jk ? d.jk.sw[1] : m.discharge; s.sw[2] = jk && d.jk.sw[2];
  if (s.live) svc::loadParams(s.params, s.family, d.jk, d.jkFresh, d.pv, d.pvHave);
  else s.params.clear();
  if (d.devices != devsJson) {
    devsJson = d.devices;
    s.devs.clear();
    DynamicJsonDocument doc(6144);
    if (!deserializeJson(doc, d.devices))
      for (JsonObject o : doc.as<JsonArray>()) {
        svc::Dev v; v.name = o["name"] | ""; v.mac = o["mac"] | ""; v.rssi = o["rssi"] | 0;
        v.type = o["type"] | 0; v.candidate = o["candidate"] | false;
        if (v.mac.size() == 17) s.devs.push_back(v);
      }
    std::sort(s.devs.begin(), s.devs.end(), [](const svc::Dev &a, const svc::Dev &b) {
      return a.candidate != b.candidate ? a.candidate : a.rssi > b.rssi; });
  }
}

// ---- touch ---- read between strips too, so a short tap during a long repaint is not lost
static struct { bool was = false, pending = false; int x = 0, y = 0; uint32_t last = 0, downAt = 0, rep = 0; } tc;
static bool pollTouch() { // true = a new tap is waiting
  lgfx::touch_point_t tp;
  uint32_t now = millis();
  bool down = tft.getTouch(&tp) > 0;
  if (down && !tc.was && now - tc.last > 220) {
    tc.last = tc.downAt = tc.rep = now; tc.x = tp.x; tc.y = tp.y; tc.pending = true;
  } else if (down && tc.downAt && (abs(tp.x - tc.x) > 24 || abs(tp.y - tc.y) > 24)) tc.downAt = 0; // slid away: no repeat
  if (!down) tc.downAt = 0;
  tc.was = down;
  return tc.pending;
}

// ---- frames ----
static svc::Gfx gfx;
static uint32_t shownHash[svc::Gfx::NY][svc::Gfx::NX];
// Rows are painted into a 24-bit strip, turned into panel colours in one of two buffers and sent
// by the SPI hardware on its own (DMA) while the next rows are being painted.
static const int SH = svc::Gfx::TH;
#ifdef BATTLAB_ES3C40
// Bluetooth and Wi-Fi need the chip's internal RAM too, and take it after the screen has started: keep
// this small (34 KB; S1.2 used 65, S1.4 used 83 and no BMS would connect). The list can live in PSRAM.
static const int LINES = SH / 2;
static uint8_t *stripBuf(int &sh) {
  static uint8_t *b = nullptr;
  if (!b) b = (uint8_t *)heap_caps_malloc(480 * LINES * 3, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  sh = LINES;
  return b;
}
static void stripDone(uint8_t *) {}
static uint16_t *secondBuf() { static uint16_t *o = nullptr; if (!o) o = (uint16_t *)heap_caps_malloc(480 * LINES * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL); return o; }
static void secondDone(uint16_t *) {}
static const size_t LIST = 16384;
static void *listBuf() { static void *l = nullptr; if (!l) l = heap_caps_malloc(LIST, MALLOC_CAP_SPIRAM); return l; }
static void listDone(void *) {}
#else
static const int LINES = SH / 2;
static uint8_t *stripBuf(int &sh) { // little RAM: borrow it for this frame only
  sh = LINES;
  return (uint8_t *)malloc(480 * LINES * 3);
}
static void stripDone(uint8_t *b) { free(b); }
static uint16_t *secondBuf() { return nullptr; } // no room to spare: paint, wait, send
static void secondDone(uint16_t *) {}
static const size_t LIST = 12288;
static void *listBuf() { return malloc(LIST); }
static void listDone(void *l) { free(l); }
#endif
// Paints what changed. draw() is called once to measure and once per strip, the rows under the finger first.
// Returns false when it stopped early for a new tap (the rest follows next time).
template <class F> static bool frame(bool force, bool touch, F draw) {
  typedef svc::Gfx G;
  int sh = 0, use = 0;
  uint8_t *b = stripBuf(sh);
  static uint16_t *first = nullptr;
  if (!first) first = (uint16_t *)heap_caps_malloc(480 * LINES * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
  if (!b || !first) { if (b) stripDone(b); return true; } // no memory this moment: keep the old picture
  uint16_t *out[2] = {first, secondBuf()};
  void *list = listBuf();
  gfx.room(list, LIST);
  gfx.measure();
  draw(gfx);
  uint32_t h[G::NY][G::NX];
  memcpy(h, gfx.hash, sizeof h);
  bool done = true;
  uint32_t looked = millis();
  const int top = touch && app.d.tapAt && app.d.t - app.d.tapAt < 400 ? std::min(G::NY - 1, std::max(0, app.d.tapY / G::TH - 1)) : 0;
  tft.startWrite();
  for (int q = 0; q < G::NY && done; q++) {
    int j = (top + q) % G::NY;
    for (int l = 0; l < G::NX;) {
      if (!force && h[j][l] == shownHash[j][l]) { l++; continue; }
      int r = l; // last changed tile of this piece; a gap of three or more starts a new one
      for (int i = l + 1; i < G::NX && i - r < 4; i++) if (force || h[j][i] != shownHash[j][i]) r = i;
      const int x0 = l * G::TW, x1 = (r + 1) * G::TW, w = x1 - x0;
      for (int y = j * G::TH; y < (j + 1) * G::TH; y += sh) {
        gfx.paint(b, y, sh, x0, x1);
        if (gfx.listed()) gfx.replay(); else draw(gfx);
        for (int k = 0; k < sh; k += LINES) {
          int n = std::min(LINES, sh - k);
          uint16_t *o = out[use];
          if (!out[1]) tft.waitDMA(); // only one buffer: it has to be free again
          for (int i = 0; i < n; i++) G::to565(b + ((k + i) * 480 + x0) * 3, o + i * w, x0, y + k + i, w);
          tft.pushImageDMA(x0, y + k, w, n, (const lgfx::swap565_t *)o); // waits for the buffer before it
          if (out[1]) use ^= 1;
        }
      }
      memcpy(&shownHash[j][l], &h[j][l], (r - l + 1) * sizeof h[0][0]);
      l = r + 1;
    }
    if (touch && !force && millis() - looked >= 12) { looked = millis(); if (pollTouch()) done = false; }
  }
  tft.waitDMA();
  tft.endWrite();
  listDone(list); secondDone(out[1]); stripDone(b);
  return done;
}

static void applyBacklight() { tft.setBrightness(BL_LEVEL[cfgBl]); }

static void splash() {
  uint32_t t0 = millis(), t = 0;
  bool first = true;
  while ((t = millis() - t0) < svc::SPLASH_MS) {
    xSemaphoreTake(gfxMutex, portMAX_DELAY);
    frame(first, false, [&](svc::Gfx &g) { svc::splash(g, t); });
    xSemaphoreGive(gfxMutex);
    if (first) { first = false; applyBacklight(); t0 = millis(); }
    vTaskDelay(pdMS_TO_TICKS(8));
  }
}

static const uint32_t C_BG = 0x08111C, C_LINE = 0x22384F, C_MINT = 0x2BE8C2, C_INK = 0xF1F7FD, C_SOFT = 0xA3B8CC;
static uint16_t c16(uint32_t c) { return tft.color565(c >> 16, c >> 8 & 255, c & 255); }
static void say(const lgfx::IFont *f, uint32_t c, const char *t, int y) {
  tft.setFont(f); tft.setTextDatum(lgfx::textdatum_t::middle_center); tft.setTextColor(c16(c), c16(C_BG));
  tft.drawString(svc::thai(t).c_str(), 240, y);
}
// simple progress screen during an update (needs no extra RAM)
static void otaScreen(int pct, int &shown) {
  if (shown == -2) {
    applyBacklight(); tft.fillScreen(c16(C_BG));
    say(svc::F18, C_INK, svc::tr("กำลังอัปเดตเฟิร์มแวร์", "Updating firmware"), 120);
    say(svc::F13, C_SOFT, svc::tr("ห้ามปิดเครื่อง เดี๋ยวรีสตาร์ทเอง", "Do not switch off"), 214);
    tft.fillRoundRect(60, 156, 360, 18, 9, c16(C_LINE));
  }
  if (pct != shown) {
    shown = pct;
    if (pct > 0) tft.fillRoundRect(60, 156, 360 * pct / 100, 18, 9, c16(C_MINT));
    tft.fillRect(200, 178, 80, 22, c16(C_BG));
    say(svc::F18, C_INK, (std::to_string(pct) + "%").c_str(), 189);
  }
}

static void calibrateTouch(bool ask) {
#ifdef BATTLAB_TOUCH_CAPACITIVE
  (void)ask;
#else
  uint16_t cal[8];
  Preferences p;
  p.begin("battlab-disp", true); // same place as the customer firmware
  bool have = p.getBytes("cal", cal, sizeof cal) == sizeof cal;
  p.end();
  if (have && !ask) { tft.setTouchCalibrate(cal); return; }
  tft.fillScreen(c16(C_BG));
  say(svc::F18, C_INK, svc::tr("แตะที่ปลายลูกศรทีละมุม", "Touch the tip of each corner arrow"), 150);
  tft.calibrateTouch(cal, c16(C_MINT), c16(C_BG), 24);
  tft.setTouchCalibrate(cal);
  p.begin("battlab-disp", false); p.putBytes("cal", cal, sizeof cal); p.end();
#endif
}

static void task(void *) {
#ifdef BATTLAB_ES3C40
  applySound();
  app.d.canSnd = svc::audioStart(); // the codec shares the touch bus, which belongs to this task
#endif
  splash();
  backend.sound(svc::SND_READY);
#ifndef BATTLAB_TOUCH_CAPACITIVE
  app.d.canCal = app.d.lite = true;
#endif
  calibrateTouch(false);
  uint32_t lastData = 0;
  bool force = true;
  int otaShown = -2;
  fill();
  if (!app.d.mac.size() && !snap.automatic) { app.page = svc::PG_CONNECT; bmsScan(); } // first start: choose a BMS
  app.tick(millis()); app.d.pageAt = millis(); app.d.prevTab = app.page == svc::PG_CONNECT ? svc::PG_SETUP : app.page;
  for (;;) {
    int ota = otaProgress();
    if (ota >= 0) { otaScreen(ota, otaShown); vTaskDelay(pdMS_TO_TICKS(200)); continue; }
    if (otaShown != -2) { otaShown = -2; force = true; }

    xSemaphoreTake(gfxMutex, portMAX_DELAY);
    uint32_t now = millis();
    if (wantApply) { wantApply = false; applySound(); applyBacklight(); if (cfgRot != (uint8_t)tft.getRotation()) { tft.setRotation(cfgRot); force = true; } }
    if (wantCal) { wantCal = false; calibrateTouch(true); force = true; tc.was = true; }

    pollTouch();
    bool act = false;
    app.tick(now);
    if (tc.pending) { tc.pending = false; app.tap(tc.x, tc.y); act = true; }
    else if (tc.downAt && now - tc.rep > 130) { tc.rep = now; app.hold(tc.x, tc.y, now - tc.downAt); act = now - tc.downAt > 500; }
    if (act || now - lastData >= 500) { fill(); app.update(now); lastData = now; }

    app.d.calm = pace.slow[app.page];
    bool whole = frame(force, true, [&](svc::Gfx &g) { svc::render(g, app.d, app.page); });
    uint32_t cost = millis() - now;
    if (whole && !force && !app.d.calm) pace.add(app.page, now - app.d.pageAt, std::max<uint32_t>(33, cost + 5));
    force = false;
    xSemaphoreGive(gfxMutex);
    if (wantRestart) { vTaskDelay(pdMS_TO_TICKS(200)); ESP.restart(); }
    vTaskDelay(pdMS_TO_TICKS(tc.pending ? 1 : cost < 28 ? 33 - cost : 5)); // at most 30 frames a second, always leave time for the rest
  }
}

void displayStart() {
  cfgLoad();
  Preferences p; p.begin("battlab-svc", true);
  bool invert = p.getBool("inv", BATTLAB_SCREEN_INV_DEFAULT);
  bool rgb = p.getBool("rgb", false);
  p.end();
  tft.configure(invert, rgb);
  tft.init();
  tft.setRotation(cfgRot);
  svc::fontsInit();
  tft.setBrightness(0);
  tft.fillScreen(TFT_BLACK);
  gfxMutex = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(task, "svc", 14336, nullptr, 1, nullptr, 1);
}
#endif
