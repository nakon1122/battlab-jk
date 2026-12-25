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
#include "svc_ui.h"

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
static LGFX_Sprite canvas(&tft);
static bool haveCanvas = false;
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

// ---- map the BMS snapshot to the UI data ----
static void fill(svc::SvcData &s, const DisplaySnap &d) {
  const jk::Sample &m = d.sample;
  s.live = d.live;
  s.connected = d.linked;
  s.model = d.model.length() ? std::string(d.model.c_str()) : std::string("BMS");
  s.state = d.live ? "LIVE" : d.scanning ? "SCANNING" : d.linked ? "WAIT" : "NONE";
  s.cellCount = m.count > 0 && m.count <= 32 ? (int)m.count : 0;
  for (int i = 0; i < 32; i++) s.cells[i] = m.cells[i];
  s.voltage = m.voltage; s.current = m.current; s.soc = m.soc;
  s.capacity = m.capacity; s.full = m.full;
  s.tMos = m.mos; s.t1 = m.temp1; s.t2 = m.temp2;
  s.chg = m.charge; s.dsg = m.discharge;
  s.rssi = d.rssi;
  s.codeBt = d.codeBt.length() ? std::string(d.codeBt.c_str()) : std::string();
  s.codeSet = d.codeSet.length() ? std::string(d.codeSet.c_str()) : std::string();
}

static void drawFrame(const svc::SvcData &s, int page) {
  if (haveCanvas) { svc::render(canvas, TH, s, page); canvas.pushSprite(0, 0); }
  else svc::render(tft, TH, s, page);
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

static void task(void *) {
  splash();
  int page = svc::PG_HOME, drawn = -1;
  uint32_t lastDraw = 0, lastTouch = 0;
  bool wasDown = false;
  int otaShown = -2;
  svc::SvcData s;
  for (;;) {
    int ota = otaProgress();
    if (ota >= 0) { otaScreen(ota, otaShown); vTaskDelay(pdMS_TO_TICKS(200)); continue; }
    if (otaShown != -2) { otaShown = -2; drawn = -1; }

    xSemaphoreTake(gfxMutex, portMAX_DELAY);
    uint32_t now = millis();
    if (wantApply) { wantApply = false; applyBacklight(); if (cfgRot != (uint8_t)tft.getRotation()) tft.setRotation(cfgRot); drawn = -1; }

    lgfx::touch_point_t tp;
    bool down = tft.getTouch(&tp) > 0;
    if (down && !wasDown && now - lastTouch > 220) {
      lastTouch = now;
      if (tp.y >= 278) {                           // tab bar
        int t = tp.x / (480 / svc::PG_COUNT);
        if (t >= svc::PG_COUNT) t = svc::PG_COUNT - 1;
        if (t >= 0) { page = t; drawn = -1; }
      } else if (tp.x >= 424 && tp.y <= 36) {      // language button
        uiLang ^= 1; cfgSave(); drawn = -1;
      } else if (page == svc::PG_HOME && tp.x > 210 && tp.y > 200 && tp.y < 268) {
        page = svc::PG_CELLS; drawn = -1;          // tap the home banner -> cells
      } else if (page == svc::PG_LOAD && tp.y > 200) {
        if (tp.x < 232) {                          // start / stop load capture
          float mn = 9, mx = 0; int a, b; float avg; svc::cellStats(s, mn, mx, a, b, avg);
          if (!s.testRunning) { s.vBefore = s.voltage; s.diffBeforeMv = (mx > 0) ? int((mx - mn) * 1000 + .5f) : 0; }
          s.testRunning = !s.testRunning; drawn = -1;
        }
      }
    }
    wasDown = down;

    if (page != drawn || now - lastDraw > 700) {
      DisplaySnap d; takeDisplaySnapshot(d);
      bool run = s.testRunning; float vb = s.vBefore; int db = s.diffBeforeMv;
      fill(s, d);
      s.testRunning = run; s.vBefore = vb; s.diffBeforeMv = db;
      svc::checkWarnings(s);
      drawFrame(s, page);
      drawn = page; lastDraw = now;
    }
    xSemaphoreGive(gfxMutex);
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
  // full-screen back buffer in PSRAM for flicker-free drawing (ES3C40 has PSRAM);
  // on a board without PSRAM the sprite fails to allocate and we draw direct.
  canvas.setColorDepth(16);
  canvas.setPsram(true);
  haveCanvas = canvas.createSprite(480, 320) != nullptr;
  tft.setBrightness(0);
  tft.fillScreen(TFT_BLACK);
  gfxMutex = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(task, "svc", 10240, nullptr, 1, nullptr, 1);
}
#endif
