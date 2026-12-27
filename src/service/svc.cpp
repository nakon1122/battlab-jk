// BATTLAB Service — on-board display glue for the technician tool.
// Compiled ONLY in the service builds (es3c40-service / cyd35-service); the
// build filter drops display.cpp and compiles this instead. It provides the
// same symbols main.cpp calls (displayStart / gfxHold / gfxRelease /
// displayCfgGet / displayCfgSet) and draws the screens from svc_ui.h using the
// live BMS snapshot (takeDisplaySnapshot) and the shared BMS actions.
#include "display.h"

#ifndef BATTLAB_SERVICE
// not a service build: this file contributes nothing (display.cpp is used)
#else
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <Preferences.h>
#include <WiFi.h>
#include <algorithm>
#include "svc_app.h"
#include "svc_strip.h"

#ifdef BATTLAB_ES3C40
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
#ifndef BATTLAB_SCREEN_INV_DEFAULT
#define BATTLAB_SCREEN_INV_DEFAULT false
#endif

static LGFX tft;
static svc::Theme TH;
static const uint8_t BL_LEVEL[6] = {0, 40, 90, 140, 200, 255};

// ---- persisted settings ----
static uint8_t cfgBl = 4, cfgRot = 1;        // brightness 1..5, rotation
static volatile bool wantApply = false;
static void cfgLoad() {
  Preferences p; p.begin("battlab-svc", true);
  cfgBl = p.getUChar("bl", 4); cfgRot = p.getUChar("rot", 1) & 7;
  uiLang = p.getUChar("lang", 0) & 1;
  p.end();
  if (cfgBl < 1 || cfgBl > 5) cfgBl = 4;
}
static void cfgSave() {
  Preferences p; p.begin("battlab-svc", false);
  p.putUChar("bl", cfgBl); p.putUChar("rot", cfgRot); p.putUChar("lang", uiLang);
  p.end();
}

void displayCfgGet(JsonObject o) {
  o["bl"] = cfgBl; o["rot"] = cfgRot; o["lang"] = uiLang;
}
const char *displayCfgSet(JsonObjectConst a) {
  if (a.containsKey("bl")) { int v = a["bl"]; if (v < 1 || v > 5) return "brightness 1-5"; cfgBl = v; }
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
};
static DeviceBackend backend;
static svc::App app(backend);
void DeviceBackend::save() { cfgBl = app.d.bright; cfgSave(); wantApply = true; }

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
  s.cellCount = m.count <= 32 ? (int)m.count : 0;
  for (int i = 0; i < 32; i++) s.cells[i] = m.cells[i];
  s.voltage = m.voltage; s.current = m.current; s.soc = m.soc;
  s.capacity = m.capacity; s.full = m.full;
  s.tMos = m.mos; s.t1 = m.temp1; s.t2 = m.temp2;
  s.rssi = d.rssi; s.bright = cfgBl;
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

// Draw only the strips that changed; the strip buffer lives just for this frame.
static uint32_t lastH[svc::StripG<LGFX>::MAXN];
static void drawFrame(bool force) {
  static const int HS[3] = {40, 20, 10};
  for (int sh : HS) {
    LGFX_Sprite sp(&tft);
    sp.setColorDepth(16);
    if (!sp.createSprite(480, sh)) continue; // not enough RAM in one piece: thinner strips
    static int lastSh = 0;
    if (sh != lastSh) { force = true; lastSh = sh; }
    svc::StripG<LGFX> g(tft, sh);
    svc::render(g, TH, app.d, app.page);
    uint32_t h[svc::StripG<LGFX>::MAXN];
    memcpy(h, g.H, sizeof h);
    for (int i = 0; i * sh < 320; i++) {
      if (!force && h[i] == lastH[i]) continue;
      g.target(&sp, i * sh);
      svc::render(g, TH, app.d, app.page);
      sp.pushSprite(0, i * sh);
      lastH[i] = h[i];
    }
    return;
  }
  if (force) svc::render(tft, TH, app.d, app.page);
}

static void applyBacklight() { tft.setBrightness(BL_LEVEL[cfgBl]); }

static void splash() {
  tft.setBrightness(0);
  tft.fillScreen(TH.bg);
  tft.setFont(svc::F_B36);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setTextColor(TH.text, TH.bg);
  tft.drawString("Batt", 240 - 24, 150);
  int bw = tft.textWidth("Batt");
  tft.setTextColor(TH.accent, TH.bg);
  tft.drawString("Lab", 240 - 24 + bw, 150);
  tft.setFont(svc::F_S15); tft.setTextColor(TH.muted, TH.bg);
  tft.drawString("Service", 240, 192);
  for (uint32_t t = 0; t <= 600; t += 30) { tft.setBrightness(BL_LEVEL[cfgBl] * t / 600); vTaskDelay(pdMS_TO_TICKS(30)); }
  vTaskDelay(pdMS_TO_TICKS(400));
}

// simple progress screen during OTA (no sprites)
static void otaScreen(int pct, int &shown) {
  if (shown == -2) {
    applyBacklight(); tft.fillScreen(TH.bg);
    tft.setFont(svc::F_B19); tft.setTextDatum(lgfx::textdatum_t::middle_center);
    tft.setTextColor(TH.text, TH.bg);
    svc::ds(tft, uiLang ? "Updating firmware" : "กำลังอัปเดตเฟิร์มแวร์", 240, 120);
    tft.setFont(svc::F_S12); tft.setTextColor(TH.muted, TH.bg);
    svc::ds(tft, uiLang ? "Do not switch off" : "ห้ามปิดเครื่อง เดี๋ยวรีสตาร์ทเอง", 240, 210);
    tft.fillRoundRect(60, 156, 360, 18, 9, TH.line);
  }
  if (pct != shown) {
    shown = pct;
    if (pct > 0) tft.fillRoundRect(60, 156, 360 * pct / 100, 18, 9, TH.accent);
    tft.fillRect(200, 178, 80, 22, TH.bg);
    tft.setFont(svc::F_B19); tft.setTextColor(TH.text, TH.bg); tft.setTextDatum(lgfx::textdatum_t::middle_center);
    tft.drawString((std::to_string(pct) + "%").c_str(), 240, 189);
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
  tft.fillScreen(TH.bg);
  tft.setTextDatum(lgfx::textdatum_t::middle_center);
  tft.setFont(svc::F_B19); tft.setTextColor(TH.text, TH.bg);
  svc::ds(tft, svc::tr("แตะที่ปลายลูกศรทีละมุม", "Touch the tip of each corner arrow"), 240, 150);
  tft.calibrateTouch(cal, TH.accent, TH.bg, 24);
  tft.setTouchCalibrate(cal);
  p.begin("battlab-disp", false); p.putBytes("cal", cal, sizeof cal); p.end();
#endif
}

static void task(void *) {
  splash();
#ifndef BATTLAB_TOUCH_CAPACITIVE
  app.d.canCal = true;
#endif
  calibrateTouch(false);
  uint32_t lastDraw = 0, lastTouch = 0, downAt = 0, lastRep = 0;
  bool wasDown = false, force = true;
  int otaShown = -2, dx = 0, dy = 0;
  fill();
  if (!app.d.mac.size() && !snap.automatic) { app.page = svc::PG_CONNECT; bmsScan(); } // first start: choose a BMS
  for (;;) {
    int ota = otaProgress();
    if (ota >= 0) { otaScreen(ota, otaShown); vTaskDelay(pdMS_TO_TICKS(200)); continue; }
    if (otaShown != -2) { otaShown = -2; force = true; }

    xSemaphoreTake(gfxMutex, portMAX_DELAY);
    uint32_t now = millis();
    if (wantApply) { wantApply = false; applyBacklight(); if (cfgRot != (uint8_t)tft.getRotation()) { tft.setRotation(cfgRot); force = true; } }
    if (wantCal) { wantCal = false; calibrateTouch(true); force = true; wasDown = true; }

    bool act = false;
    lgfx::touch_point_t tp;
    bool down = tft.getTouch(&tp) > 0;
    if (down && !wasDown && now - lastTouch > 220) {
      lastTouch = downAt = lastRep = now; dx = tp.x; dy = tp.y;
      app.tap(dx, dy); act = true;
    } else if (down && wasDown && downAt && now - lastRep > 130) {
      lastRep = now;
      if (abs(tp.x - dx) < 24 && abs(tp.y - dy) < 24) { app.hold(dx, dy, now - downAt); act = now - downAt > 500; }
    }
    if (!down) downAt = 0;
    wasDown = down;

    if (act || force || now - lastDraw > 500) {
      fill();
      app.update(now);
      drawFrame(force);
      force = false; lastDraw = now;
    }
    xSemaphoreGive(gfxMutex);
    if (wantRestart) { vTaskDelay(pdMS_TO_TICKS(200)); ESP.restart(); }
    vTaskDelay(pdMS_TO_TICKS(30));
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
  TH = svc::mk(tft);
  tft.setBrightness(0);
  tft.fillScreen(TFT_BLACK);
  gfxMutex = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(task, "svc", 12288, nullptr, 1, nullptr, 1);
}
#endif
