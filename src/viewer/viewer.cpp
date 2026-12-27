// BattLab Cloud Screen - firmware for the ESP32-3248S035 (CYD 3.5").
// It has no Bluetooth link of its own: it signs in to BattLab Cloud with a
// pair code, shows every battery of the account and controls them (MOSFETs,
// JK parameters, LED, BMS connection) through the cloud command queue.
#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <esp_ota_ops.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <esp_system.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include "logo.h"
#include "bms_params.h"
#include "bms_settings.h"
#include "cloud_config.h"
#include "cloud_ca_bundle.h"
#include "improv_serial.h"
#include <string>

#ifdef BATTLAB_ES3C40
#define BATTLAB_FW "2.12.1-cloudscreen-es3c40"
#define VIEWER_OTA_KEY "cloudscreen_es3c40"
#define VIEWER_CHIP "ESP32-S3"
#else
#define BATTLAB_FW "2.12.1-cloudscreen"
#define VIEWER_OTA_KEY "cloudscreen"
#define VIEWER_CHIP "ESP32"
#endif

// ------------------------------------------------------------ display ----
#if defined BATTLAB_SIM
#include "sim_lgfx.h" // tools/sim: the same code drawing into a picture on a PC
#elif defined BATTLAB_ES3C40
#include "lgfx_es3c40.h"
#else
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796 panel_;
  lgfx::Bus_SPI bus_;
  lgfx::Light_PWM light_;
  lgfx::Touch_XPT2046 touch_;

public:
  void configure(bool invert, bool rgbOrder) {
    {
      auto cfg = bus_.config();
      cfg.spi_host = HSPI_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 27000000;
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = 14;
      cfg.pin_mosi = 13;
      cfg.pin_miso = 12;
      cfg.pin_dc = 2;
      bus_.config(cfg);
      panel_.setBus(&bus_);
    }
    {
      auto cfg = panel_.config();
      cfg.pin_cs = 15;
      cfg.pin_rst = -1;
      cfg.pin_busy = -1;
      cfg.panel_width = 320;
      cfg.panel_height = 480;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 0;
      cfg.readable = true;
      cfg.invert = invert;
      cfg.rgb_order = rgbOrder;
      cfg.dlen_16bit = false;
      cfg.bus_shared = true;
      panel_.config(cfg);
    }
    {
      auto cfg = light_.config();
      cfg.pin_bl = 27;
      cfg.invert = false;
      cfg.freq = 12000;
      cfg.pwm_channel = 7;
      light_.config(cfg);
      panel_.setLight(&light_);
    }
    {
      auto cfg = touch_.config();
      cfg.x_min = 300;
      cfg.x_max = 3900;
      cfg.y_min = 200;
      cfg.y_max = 3900;
      cfg.pin_int = 36;
      cfg.bus_shared = true;
      cfg.offset_rotation = 0;
      cfg.spi_host = HSPI_HOST;
      cfg.freq = 1000000;
      cfg.pin_sclk = 14;
      cfg.pin_mosi = 13;
      cfg.pin_miso = 12;
      cfg.pin_cs = 33;
      touch_.config(cfg);
      panel_.setTouch(&touch_);
    }
    setPanel(&panel_);
  }
};
#endif
#ifndef BATTLAB_SCREEN_INV_DEFAULT
#define BATTLAB_SCREEN_INV_DEFAULT false
#endif

static LGFX tft;
static uint16_t C_BG, C_CARD, C_LINE, C_TEXT, C_MUTED, C_ACCENT, C_GOOD, C_WARN, C_BAD, C_BLUE;
// extra theme colours (shadow, selected, status pills, graph fill, battery outline, text on accent)
static uint16_t C_SH, C_SEL, C_OKP, C_OFFP, C_FILL, C_BATT, C_ONACC, C_ATXT; // C_ATXT = the accent as text colour

// ---- Kanit smooth fonts, Latin + Thai (anti-aliased VLW in flash, tools/make_vlw.py)
#include "ui_fonts.h"
static const lgfx::IFont *F_R15 = &fonts::Font0, *F_S15 = &fonts::Font0, *F_S12 = &fonts::Font0, *F_R19 = &fonts::Font0,
                         *F_B19 = &fonts::Font0, *F_B27 = &fonts::Font0, *F_B36 = &fonts::Font0, *F_B84 = &fonts::Font0;
static void fontsInit() {
  static lgfx::PointerWrapper w[8];
  static lgfx::VLWfont v[8];
  const uint8_t *src[8] = {VLW_R15, VLW_S15, VLW_S12, VLW_R19, VLW_B19, VLW_B27, VLW_B36, VLW_B84};
  const size_t len[8] = {sizeof VLW_R15, sizeof VLW_S15, sizeof VLW_S12, sizeof VLW_R19, sizeof VLW_B19, sizeof VLW_B27, sizeof VLW_B36, sizeof VLW_B84};
  const lgfx::IFont **dst[8] = {&F_R15, &F_S15, &F_S12, &F_R19, &F_B19, &F_B27, &F_B36, &F_B84};
  for (int i = 0; i < 8; i++) {
    w[i].set(src[i], len[i]);
    if (v[i].loadFont(&w[i])) *dst[i] = &v[i];
  }
}

// Thai marks: the font has extra shapes (U+F700..) for a tone above an upper vowel and for marks
// after a tall letter; pick them here, so any Thai text (labels, battery names) reads right.
static String thai(const String &t) {
  bool any = false;
  for (unsigned i = 0; i < t.length() && !any; i++) any = (uint8_t)t[i] == 0xE0;
  if (!any) return t;
  std::vector<uint16_t> c;
  for (unsigned i = 0; i < t.length();) {
    uint8_t b = t[i];
    if (b < 0x80) { c.push_back(b); i++; }
    else if (b < 0xE0) { c.push_back((b & 31) << 6 | (t[i + 1] & 63)); i += 2; }
    else if (b < 0xF0) { c.push_back((b & 15) << 12 | (t[i + 1] & 63) << 6 | (t[i + 2] & 63)); i += 3; }
    else { c.push_back('?'); i += 4; } // emoji: not in the font
  }
  static const uint16_t UP[7] = {0xE34, 0xE35, 0xE36, 0xE37, 0xE31, 0xE47, 0xE4D};
  auto up = [&](uint16_t u) { for (int k = 0; k < 7; k++) if (UP[k] == u) return k; return -1; };
  String o;
  uint16_t base = 0;
  int last = -1; // upper vowel just before
  auto put = [&](uint16_t u) {
    if (u < 0x80) o += char(u);
    else if (u < 0x800) { o += char(0xC0 | u >> 6); o += char(0x80 | (u & 63)); }
    else { o += char(0xE0 | u >> 12); o += char(0x80 | (u >> 6 & 63)); o += char(0x80 | (u & 63)); }
  };
  for (size_t i = 0; i < c.size(); i++) {
    uint16_t u = c[i];
    bool tall = base == 0xE1B || base == 0xE1D || base == 0xE1F;
    int k = up(u);
    if (k >= 0) { put(tall ? 0xF718 + k : u); last = k; continue; }
    if (u >= 0xE48 && u <= 0xE4C) {
      bool high = last >= 0 || (i + 1 < c.size() && c[i + 1] == 0xE33);
      put(high ? (tall ? 0xF710 : 0xF700) + (u - 0xE48) : tall ? 0xF708 + (u - 0xE48) : u);
      continue;
    }
    if (u == 0xE38 || u == 0xE39) { put(base == 0xE0E || base == 0xE0F ? 0xF720 + (u - 0xE38) : u); continue; }
    if ((u == 0xE0D || u == 0xE10) && i + 1 < c.size() && (c[i + 1] == 0xE38 || c[i + 1] == 0xE39)) { // letter without its tail
      put(0xF724 + (u == 0xE10 ? 2 : 0) + (c[i + 1] - 0xE38));
      i++; base = u; last = -1;
      continue;
    }
    put(u);
    base = u;
    last = -1;
  }
  return o;
}
template <class G> static void ds(G &g, const String &t, int x, int y) { g.drawString(thai(t).c_str(), x, y); }
template <class G> static int tw(G &g, const String &t) { return g.textWidth(thai(t).c_str()); }
static void chop(String &t) { // drop the last character (UTF-8), with any Thai marks left hanging before it
  while (t.length() && ((uint8_t)t[t.length() - 1] & 0xC0) == 0x80) t.remove(t.length() - 1);
  if (t.length()) t.remove(t.length() - 1);
}
template <class G> static void fitW(G &g, String &t, int w) { while (t.length() && tw(g, t) > w) chop(t); }

static const int TAB_Y = 278, TAB_H = 42, TABS = 6, TAB_W = 80;
enum Page { P_ALL, P_HOME, P_CELLS, P_GRAPH, P_CTRL, P_SETUP };

// ----------------------------------------------------------- settings ----
struct DispCfg {
  uint8_t bl = 4, sleep = 0, rot = 1, lowSoc = 15, hiTemp = 55;
  bool beep = true, offAlarm = true, show = false;
  uint8_t eco = 1; // data saver: 0 normal, 1 eco, 2 max (less internet / Supabase egress)
  uint8_t lang = 0;               // 0 Thai, 1 English
  uint8_t theme = 0, dayFrom = 6; // 0 auto (day dayFrom..dayFrom+12 h), 1 day, 2 night
} dcfg;
static const char *T(const char *en, const char *th) { return dcfg.lang ? en : th; }
static bool nightNow = true;
static const uint8_t SLEEP_MIN[4] = {0, 1, 5, 10};
static const uint8_t BL_LEVEL[6] = {0, 40, 90, 140, 200, 255};
static void dcfgLoad() {
  Preferences p;
  p.begin("battlab-disp", true);
  dcfg.bl = p.getUChar("bl", 4);
  dcfg.sleep = p.getUChar("sleep", 0);
  dcfg.rot = p.getUChar("rot", 1) & 7;
  dcfg.lowSoc = p.getUChar("lowsoc", 15);
  dcfg.hiTemp = p.getUChar("hitemp", 55);
  dcfg.beep = p.getBool("beep", true);
  dcfg.offAlarm = p.getBool("offalarm", true);
  dcfg.show = p.getBool("show", false);
  dcfg.eco = p.getUChar("eco", 1);
  dcfg.theme = p.getUChar("theme", 0);
  dcfg.dayFrom = p.getUChar("dayf", 6);
  dcfg.lang = p.getUChar("lang", 0) ? 1 : 0;
  p.end();
  if (dcfg.theme > 2) dcfg.theme = 0;
  if (dcfg.dayFrom < 4 || dcfg.dayFrom > 9) dcfg.dayFrom = 6;
  if (dcfg.eco > 2) dcfg.eco = 1;
  if (dcfg.bl < 1 || dcfg.bl > 5) dcfg.bl = 4;
  if (dcfg.sleep > 3) dcfg.sleep = 0;
}
static void dcfgSave() {
  Preferences p;
  p.begin("battlab-disp", false);
  p.putUChar("bl", dcfg.bl);
  p.putUChar("sleep", dcfg.sleep);
  p.putUChar("rot", dcfg.rot);
  p.putUChar("lowsoc", dcfg.lowSoc);
  p.putUChar("hitemp", dcfg.hiTemp);
  p.putBool("beep", dcfg.beep);
  p.putBool("offalarm", dcfg.offAlarm);
  p.putBool("show", dcfg.show);
  p.putUChar("eco", dcfg.eco);
  p.putUChar("theme", dcfg.theme);
  p.putUChar("dayf", dcfg.dayFrom);
  p.putUChar("lang", dcfg.lang);
  p.end();
}
// ---- day / night colours: graphite or white studio with one yellow accent, as on BattLab Cloud
static void themeApply(bool night) {
  nightNow = night;
  auto c = [](uint8_t r, uint8_t g, uint8_t b) { return tft.color565(r, g, b); };
  C_ACCENT = c(255, 205, 20); C_ONACC = c(23, 21, 12);
  if (night) {
    C_BG = c(16, 16, 16); C_CARD = c(26, 26, 29); C_SH = C_BG; C_LINE = c(52, 52, 57);
    C_TEXT = c(243, 242, 239); C_MUTED = c(169, 167, 162); C_ATXT = C_ACCENT;
    C_GOOD = c(123, 216, 143); C_WARN = c(255, 180, 84); C_BAD = c(255, 107, 94); C_BLUE = c(110, 175, 255);
    C_SEL = c(40, 38, 28); C_OKP = c(24, 44, 31); C_OFFP = c(62, 27, 25); C_FILL = c(58, 48, 14); C_BATT = c(90, 90, 96);
  } else {
    C_BG = c(247, 243, 239); C_CARD = c(255, 255, 255); C_SH = c(228, 226, 221); C_LINE = c(222, 220, 215);
    C_TEXT = c(23, 23, 26); C_MUTED = c(100, 98, 92); C_ATXT = c(140, 96, 0);
    C_GOOD = c(27, 127, 69); C_WARN = c(176, 96, 0); C_BAD = c(200, 50, 40); C_BLUE = c(40, 105, 190);
    C_SEL = c(255, 246, 214); C_OKP = c(222, 240, 228); C_OFFP = c(252, 228, 226); C_FILL = c(255, 240, 190); C_BATT = c(170, 168, 162);
  }
}
static uint16_t onCol(uint16_t bg) { // readable text colour on a filled button
  int l = (bg >> 11) * 8 * 3 + (bg >> 5 & 63) * 4 * 6 + (bg & 31) * 8;
  return l > 1250 ? tft.color565(23, 21, 12) : tft.color565(255, 255, 255);
}
static bool themeWantNight() {
  if (dcfg.theme == 1) return false;
  if (dcfg.theme == 2) return true;
  time_t now = time(nullptr);
  if (now < 1700000000) return true; // no clock yet
  struct tm t;
  localtime_r(&now, &t);
  return !(t.tm_hour >= dcfg.dayFrom && t.tm_hour < dcfg.dayFrom + 12);
}

// ------------------------------------------------------------- model ----
// Filled by the network task, read by the screen task (copied under lock).
struct DevSum {
  String id, name, state, bms, fw;
  float soc = NAN, v = NAN, i = NAN, p = NAN, t1 = NAN, t2 = NAN, mos = NAN, cmin = NAN, cmax = NAN, cap = NAN;
  int cyc = -1, bank = 0; // bank = packs on the RS485 bus of this board
  String group;            // group set on the website ("" = none)
  float ein = NAN, eout = NAN; // energy today kWh, counted on the board
  uint8_t pf = 0;          // usage profile from the website: 0 solar, 1 EV bike, 2 EV car, 3 UPS, 4 camp
  int whkm = 0, rangeAlarm = 10;
  long age = -1;
  bool chg = false, dsg = false;
  // inverters: solar, house, grid (+ buying) in W; par = units working in parallel; part = one unit of such a system
  bool inv = false, part = false;
  float ppv = NAN, pload = NAN, pgrid = NAN;
  int par = 0;
  bool online() const { return age >= 0 && age < 150; }
  bool live() const { return online() && !std::isnan(v); }
};
struct BleDev {
  String name, mac;
  int rssi = 0;
  uint8_t type = 0;
  bool cand = false;
};
struct CmdInfo {
  long id = 0;
  String c, s, r;
};
struct PackSum { // one JK pack of an RS485 bank (focused board only)
  int a = 0, n = 0;
  long age = 0;
  float soc = NAN, v = NAN, i = NAN, t = NAN, mos = NAN;
  bool chg = false, dsg = false;
  float cells[32];
  bool jkValid = false, sw[3] = {false, false, false}, bt = false; // its settings, and whether the board has its Bluetooth
  float jk[bmsw::JK_PARAM_COUNT];
  String btName;
  bool master = false; // the parallel master (talks CAN to the inverter)
  String tag() const { return master ? String("Master") : String("#") + a; }
  String tagS() const { return master ? String("M") : String("#") + a; }
};
struct Focus {
  String id;
  std::vector<PackSum> packs;
  uint8_t busm = 0;
  String btm; // Bluetooth auto-match progress
  float cells[32];
  int n = 0;
  bool jkValid = false;
  float jk[bmsw::JK_PARAM_COUNT];
  float pv[bset::MAX_N]; // ANT / JBD settings ("pa")
  uint64_t pvHave = 0;
  bool sw[3] = {false, false, false};
  bool remote = false, autoc = false, ledOn = false, ap = false, tx = false, scanning = false;
  uint8_t fam = 0, ledMode = 0, ledColor = 0, ledLevel = 2;
  String lw, board, note, mac, proto;
  std::vector<BleDev> devs;
  std::vector<CmdInfo> cmds;
  int mem = 0;                                  // inverters of a parallel system
  float mpv[2] = {NAN, NAN}, mld[2] = {NAN, NAN};
};
struct Hist {
  String id, err;
  int hours = 0;
  long bucket = 0;
  std::vector<float> soc, v, i, p, tp, dm;
  uint32_t at = 0;
  bool loading = false;
};
struct Model {
  float ein = 0, eout = 0; // kWh today of the focused battery
  bool paired = false, synced = false;
  String status = "starting", name;
  std::vector<DevSum> devs;
  Focus f;
  Hist h;
  uint32_t okAt = 0;
};
static Model M;
static SemaphoreHandle_t mx;
struct Lock {
  Lock() { xSemaphoreTake(mx, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mx); }
};
// requests from the screen to the network task
struct OutCmd {
  String dev, cmd, args, label;
};
static std::vector<OutCmd> outQ;
static String focusId, histWantId, netToast;
static int histWantHours = 24;
static bool fastWanted = false, histWanted = false, syncNow = false;
// data saver: how often to sync, by what the screen shows (set by the display task)
static volatile int uiPage = 0;
static volatile bool uiAsleep = false;
static volatile bool ecoPending = false; // changed on the screen: tell the cloud
static volatile int ecoFromCloud = -1;   // changed on the website: apply on the screen
static volatile uint32_t dataBytes = 0;  // downloaded + sent today (approx., incl. HTTP/TLS overhead)
static int dataDay = -1;
static String fmt(float v, int d);
static void dataAdd(uint32_t n) {
  time_t t = time(nullptr);
  if (t > 1700000000) {
    struct tm tm;
    localtime_r(&t, &tm);
    if (tm.tm_yday != dataDay) { dataDay = tm.tm_yday; dataBytes = 0; }
  }
  dataBytes += n;
}
static volatile int otaPct = -1;
static bool checkUpdate = false;
static int verNum(const char *v) { // "2.4.0-..." -> 20400
  int a = 0, b = 0, c = 0;
  sscanf(v, "%d.%d.%d", &a, &b, &c);
  return a * 10000 + b * 100 + c;
}

// ------------------------------------------------------------ network ----
static String staSsid, staPass, token, pairCode;
static void netLoad() {
  Preferences p;
  p.begin("battlab-net", true); // home Wi-Fi shared with the monitor firmware
  staSsid = p.getString("ssid", "");
  staPass = p.getString("pass", "");
  p.end();
  p.begin("battlab-view", false); // this screen's own cloud identity
  token = p.getString("token", "");
  pairCode = p.getString("pair", "");
  focusId = p.getString("focus", "");
  if (!p.getBool("studio", false)) { p.putBool("studio", true); focusId = ""; } // first start of the studio look: open the inverter
  if (token.length() != 64) {
    char hx[65];
    for (int i = 0; i < 32; i++) snprintf(hx + i * 2, 3, "%02x", uint8_t(esp_random()));
    token = hx;
    p.putString("token", token);
  }
  if (pairCode.length() != 9) {
    static const char A[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // no I O 0 1
    String c;
    for (int i = 0; i < 8; i++) {
      if (i == 4) c += '-';
      c += A[esp_random() % 32];
    }
    pairCode = c;
    p.putString("pair", pairCode);
  }
  p.end();
}
static void saveFocus(const String &id) {
  Preferences p;
  p.begin("battlab-view", false);
  p.putString("focus", id);
  p.end();
}
static void wifiApply() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (staSsid.length()) WiFi.begin(staSsid.c_str(), staPass.c_str());
  WiFi.setTxPower(WIFI_POWER_19_5dBm);
}
static void netSetHomeWifi(const String &ssid, const String &pass) {
  staSsid = ssid;
  staPass = pass;
  Preferences p;
  p.begin("battlab-net", false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
  WiFi.disconnect(false);
  wifiApply();
}
// Improv Wi-Fi over USB serial: the website's USB installer asks for the home
// Wi-Fi right after flashing (no phone needed), then opens the website with the
// pair code so the screen is added to the account in one click.
static String hwMac() {
  uint64_t mac = ESP.getEfuseMac();
  char hm[18];
  snprintf(hm, sizeof hm, "%02X:%02X:%02X:%02X:%02X:%02X", unsigned(mac & 0xff), unsigned(mac >> 8 & 0xff), unsigned(mac >> 16 & 0xff),
           unsigned(mac >> 24 & 0xff), unsigned(mac >> 32 & 0xff), unsigned(mac >> 40 & 0xff));
  return hm;
}
static void improvSend(uint8_t type, const std::vector<uint8_t> &d) {
  auto p = improv::packet(type, d);
  Serial.write(p.data(), p.size());
  Serial.write('\n');
  Serial.flush();
}
static void improvTask(void *) {
  improv::Parser ip;
  String hw = hwMac();
  std::string name = std::string("BATTLAB-SCREEN-") + (hw.substring(9, 11) + hw.substring(12, 14) + hw.substring(15, 17)).c_str();
  auto url = [&]() { return std::string("https://") + CLOUD_SITE + "/#claimv/" + pairCode.c_str(); };
  for (;;) {
    while (Serial.available()) {
      uint8_t type;
      std::vector<uint8_t> d;
      if (!ip.feed(Serial.read(), type, d) || type != improv::T_RPC || d.empty()) continue;
      bool conn = WiFi.status() == WL_CONNECTED;
      if (d[0] == improv::C_STATE) {
        improvSend(improv::T_STATE, {uint8_t(conn ? improv::S_PROVISIONED : improv::S_AUTHORIZED)});
        if (conn) improvSend(improv::T_RESULT, improv::result(improv::C_STATE, {url()}));
      } else if (d[0] == improv::C_INFO) {
        improvSend(improv::T_RESULT, improv::result(improv::C_INFO, {"BATTLAB Cloud Screen", BATTLAB_FW, VIEWER_CHIP, name}));
      } else if (d[0] == improv::C_SCAN) {
        int n = -1;
        for (int k = 0; k < 3 && n < 0; k++) { n = WiFi.scanNetworks(false, false); if (n < 0) vTaskDelay(pdMS_TO_TICKS(800)); }
        for (int i = 0; i < n && i < 20; i++)
          improvSend(improv::T_RESULT, improv::result(improv::C_SCAN, {WiFi.SSID(i).c_str(), std::to_string(WiFi.RSSI(i)), WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "NO" : "YES"}));
        if (n >= 0) WiFi.scanDelete();
        improvSend(improv::T_RESULT, improv::result(improv::C_SCAN, {}));
      } else if (d[0] == improv::C_WIFI) {
        std::string ss, pw;
        if (!improv::wifiSettings(d, ss, pw) || ss.size() > 32 || pw.size() > 64) { improvSend(improv::T_ERROR, {improv::E_INVALID}); continue; }
        improvSend(improv::T_STATE, {improv::S_PROVISIONING});
        netSetHomeWifi(String(ss.c_str()), String(pw.c_str()));
        uint32_t t0 = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) vTaskDelay(pdMS_TO_TICKS(250));
        if (WiFi.status() == WL_CONNECTED) {
          improvSend(improv::T_STATE, {improv::S_PROVISIONED});
          improvSend(improv::T_RESULT, improv::result(improv::C_WIFI, {url()}));
        } else {
          improvSend(improv::T_ERROR, {improv::E_CONNECT});
          improvSend(improv::T_STATE, {improv::S_AUTHORIZED});
        }
      } else improvSend(improv::T_ERROR, {improv::E_UNKNOWN_RPC});
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}
// A scan fails while the station keeps retrying a network that is not there
// (ESP_ERR_WIFI_STATE -> "no networks"). Pause the retries, scan, resume.
static bool scanResume = false;
static uint8_t scanTries = 0;
static void netScanStart() {
  wifi_mode_t m = WiFi.getMode();
  if (m == WIFI_OFF) WiFi.mode(WIFI_STA);
  else if (m == WIFI_AP) WiFi.mode(WIFI_AP_STA); // keep the hotspot running
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false);
    scanResume = true;
    delay(150);
  }
  WiFi.scanDelete();
  WiFi.scanNetworks(true, true); // async, include hidden networks
}
static void scanFinished() {
  if (!scanResume) return;
  scanResume = false;
  if (staSsid.length()) {
    WiFi.setAutoReconnect(true);
    WiFi.begin(staSsid.c_str(), staPass.c_str());
  }
}
static String netScanJson() {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return "";
  if (n == WIFI_SCAN_FAILED && scanResume && scanTries < 2) { // failed: try again once
    scanTries++;
    WiFi.scanNetworks(true, true);
    return "";
  }
  scanTries = 0;
  scanFinished();
  if (n < 0) return "[]";
  DynamicJsonDocument d(4096);
  auto a = d.to<JsonArray>();
  for (int i = 0; i < n && i < 20; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (JsonObject o : a) if (s == (const char *)o["ssid"]) dup = true;
    if (dup) continue;
    auto o = a.createNestedObject();
    o["ssid"] = s;
    o["rssi"] = WiFi.RSSI(i);
    o["lock"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
  }
  String out;
  serializeJson(d, out);
  return out;
}
static float jf(JsonVariantConst v) { return v.is<float>() || v.is<int>() ? v.as<float>() : NAN; }
static void setStatus(const String &s) { Lock l; M.status = s; }
static String errText(const String &resp, int code) {
  if (code < 0) return String("no connection (") + code + ")";
  StaticJsonDocument<512> d;
  if (!deserializeJson(d, resp) && d["message"].is<const char *>()) return d["message"].as<String>();
  return String("server error ") + code;
}

static void parseSync(JsonDocument &d) {
  std::vector<DevSum> devs;
  for (JsonObjectConst o : d["devs"].as<JsonArrayConst>()) {
    DevSum s;
    s.id = o["id"] | "";
    s.name = o["n"] | "";
    s.age = o["age"] | -1L;
    JsonObjectConst x = o["d"].as<JsonObjectConst>();
    s.state = x["state"] | "";
    s.bms = x["bms"] | "";
    s.fw = x["fw"] | "";
    s.soc = jf(x["soc"]);
    s.v = jf(x["v"]);
    s.i = jf(x["i"]);
    s.p = jf(x["p"]);
    s.t1 = jf(x["t1"]);
    s.t2 = jf(x["t2"]);
    s.mos = jf(x["mos"]);
    s.cmin = jf(x["cmin"]);
    s.cmax = jf(x["cmax"]);
    s.cap = jf(x["cap"]);
    s.cyc = x["cyc"] | -1;
    s.chg = x["chg"] | false;
    s.dsg = x["dsg"] | false;
    s.bank = x["bank"] | 0;
    s.inv = !x["inv"].isNull() || !x["ppv"].isNull();
    if (s.inv) {
      s.ppv = jf(x["ppv"]);
      s.pload = jf(x["pload"]);
      s.pgrid = jf(x["pgrid"]);
      s.par = x["par"] | 0;
      s.part = !x["pgroup"].isNull() && s.par < 2;
    }
    s.group = o["g"] | "";
    s.ein = jf(x["ein"]);
    s.eout = jf(x["eout"]);
    JsonObjectConst pf = o["pf"].as<JsonObjectConst>();
    if (!pf.isNull()) {
      String t = pf["type"] | "solar";
      s.pf = t == "ev" ? 1 : t == "car" ? 2 : t == "ups" ? 3 : t == "camp" ? 4 : 0;
      s.whkm = pf["whkm"] | 0;
      s.rangeAlarm = pf["rangeAlarm"] | 10;
    }
    devs.push_back(s);
  }
  { // units of a parallel system are shown inside it, not as extra cards
    bool sys = false;
    for (auto &q : devs) sys |= q.par > 1;
    if (!sys) for (auto &q : devs) q.part = false;
  }
  Focus f;
  f.id = d["focus"] | "";
  JsonObjectConst x = d["f"].as<JsonObjectConst>();
  for (float v : x["cells"].as<JsonArrayConst>())
    if (f.n < 32) f.cells[f.n++] = v;
  for (JsonObjectConst o : x["members"].as<JsonArrayConst>()) {
    if (f.mem < 2) { f.mpv[f.mem] = jf(o["ppv"]); f.mld[f.mem] = jf(o["pload"]); }
    f.mem++;
  }
  f.busm = x["busm"] | 0;
  f.btm = x["cfg"]["btm"] | "";
  for (JsonObjectConst o : x["packs"].as<JsonArrayConst>()) {
    if (f.packs.size() >= 16) break;
    PackSum k;
    k.a = o["a"] | 0;
    k.age = o["age"] | 0L;
    k.soc = jf(o["soc"]);
    k.v = jf(o["v"]);
    k.i = jf(o["i"]);
    k.t = jf(o["t1"]);
    k.mos = jf(o["mos"]);
    k.chg = o["chg"] | false;
    k.dsg = o["dsg"] | false;
    for (float v : o["cells"].as<JsonArrayConst>())
      if (k.n < 32) k.cells[k.n++] = v;
    JsonObjectConst pj = o["jk"].as<JsonObjectConst>();
    if (!pj.isNull()) {
      int q = 0;
      for (float v : pj["v"].as<JsonArrayConst>()) if (q < bmsw::JK_PARAM_COUNT) k.jk[q++] = v;
      k.jkValid = q == bmsw::JK_PARAM_COUNT;
      q = 0;
      for (bool b : pj["sw"].as<JsonArrayConst>()) if (q < 3) k.sw[q++] = b;
    } else { k.sw[0] = k.chg; k.sw[1] = k.dsg; }
    JsonObjectConst bt = x["cfg"]["bt"][String(k.a)].as<JsonObjectConst>();
    if (!bt.isNull()) { k.bt = true; k.btName = bt["name"] | ""; }
    f.packs.push_back(k);
  }
  // The parallel master (DIP 0) sends its own data right after it has asked address 15, so listening boards file it
  // under 15. Show it as the master, first in the list. Commands keep using the address the board knows.
  if (f.busm == 1) {
    bool zero = false;
    for (auto &k : f.packs) zero |= k.a == 0 && k.age <= 90;
    for (auto &k : f.packs) k.master = k.a == 0 || (k.a == 15 && !zero);
    std::stable_sort(f.packs.begin(), f.packs.end(), [](const PackSum &a, const PackSum &b) { return a.master > b.master; });
  }
  JsonObjectConst jk = x["jk"].as<JsonObjectConst>();
  if (!jk.isNull()) {
    int k = 0;
    for (float v : jk["v"].as<JsonArrayConst>())
      if (k < bmsw::JK_PARAM_COUNT) f.jk[k++] = v;
    f.jkValid = k == bmsw::JK_PARAM_COUNT;
    k = 0;
    for (bool b : jk["sw"].as<JsonArrayConst>())
      if (k < 3) f.sw[k++] = b;
  }
  JsonObjectConst pa = x["pa"].as<JsonObjectConst>();
  if (!pa.isNull()) {
    int k = 0;
    for (JsonVariantConst v : pa["v"].as<JsonArrayConst>()) {
      if (k >= bset::MAX_N) break;
      if (!v.isNull()) { f.pv[k] = v.as<float>(); f.pvHave |= uint64_t(1) << k; }
      k++;
    }
  }
  JsonObjectConst c = x["cfg"].as<JsonObjectConst>();
  if (!c.isNull()) {
    f.remote = true;
    f.fam = c["fam"] | 0;
    f.lw = c["lw"] | "";
    f.board = c["board"] | "";
    f.note = c["note"] | "";
    f.mac = c["mac"] | "";
    f.proto = c["proto"] | "";
    f.autoc = c["auto"] | false;
    f.ap = c["ap"] | false;
    f.tx = c["tx"] | false;
    f.scanning = c["scanning"] | false;
    JsonObjectConst led = c["led"].as<JsonObjectConst>();
    f.ledOn = led["on"] | false;
    f.ledMode = led["mode"] | 0;
    f.ledColor = led["color"] | 0;
    f.ledLevel = led["level"] | 2;
  }
  if (!f.jkValid) { // ANT / JBD: charge + discharge come with the live data
    f.sw[0] = x["chg"] | false;
    f.sw[1] = x["dsg"] | false;
  }
  for (JsonObjectConst o : x["devs"].as<JsonArrayConst>()) {
    BleDev b;
    b.name = o["name"] | "";
    b.mac = o["mac"] | "";
    b.rssi = o["rssi"] | 0;
    b.type = o["type"] | 0;
    b.cand = o["candidate"] | false;
    if (b.mac.length() == 17) f.devs.push_back(b);
  }
  std::sort(f.devs.begin(), f.devs.end(), [](const BleDev &a, const BleDev &b) {
    if (a.cand != b.cand) return a.cand;
    return a.rssi > b.rssi;
  });
  for (JsonObjectConst o : d["cmds"].as<JsonArrayConst>()) {
    CmdInfo ci;
    ci.id = o["id"] | 0L;
    ci.c = o["c"] | "";
    ci.s = o["s"] | "";
    ci.r = o["r"] | "";
    f.cmds.push_back(ci);
  }
  Lock l;
  M.paired = String(d["status"] | "") == "ok";
  M.name = d["name"] | "";
  M.devs.swap(devs);
  M.f = f;
  M.ein = d["ein"] | 0.f;
  M.eout = d["eout"] | 0.f;
  M.synced = true;
  M.okAt = millis();
  M.status = M.paired ? String("online") : String("waiting for pairing");
}

static void parseHist(JsonDocument &d, const String &id, int hours) {
  Hist h;
  h.id = id;
  h.hours = hours;
  h.bucket = d["b"] | 0L;
  auto take = [&](const char *k, std::vector<float> &out) {
    for (JsonVariantConst v : d[k].as<JsonArrayConst>()) out.push_back(jf(v));
  };
  take("soc", h.soc);
  take("v", h.v);
  take("i", h.i);
  take("p", h.p);
  take("tp", h.tp);
  take("dm", h.dm);
  h.at = millis();
  Lock l;
  M.h = h;
}

static void runOta(WiFiClientSecure &tls, const String &url) {
  if (!CLOUD_FW_URL_OK(url)) {
    Lock l;
    netToast = T("Update URL not allowed", "ลิงก์อัปเดตไม่ถูกต้อง");
    return;
  }
  otaPct = 0;
  tls.stop();
  httpUpdate.rebootOnUpdate(false);
  httpUpdate.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  httpUpdate.onProgress([](int cur, int total) {
    if (total > 0) otaPct = int(int64_t(cur) * 100 / total);
  });
  t_httpUpdate_return r = httpUpdate.update(tls, url);
  if (r == HTTP_UPDATE_OK) {
    otaPct = 100;
    delay(800);
    ESP.restart();
  }
  otaPct = -1;
  Lock l;
  netToast = T("Update failed: ", "อัปเดตไม่สำเร็จ: ") + httpUpdate.getLastErrorString();
}

static void netTask(void *) {
  WiFiClientSecure tls;
  tls.setCACertBundle(CLOUD_CA_BUNDLE);
  tls.setTimeout(10);
  HTTPClient http;
  http.setReuse(true);
  uint32_t next = 0;
  auto post = [&](const char *fn, const String &body, int &code) -> String {
    String resp;
    code = -1;
    if (http.begin(tls, String(CLOUD_URL) + "/rest/v1/rpc/" + fn)) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("apikey", CLOUD_ANON_KEY);
      http.addHeader("Authorization", String("Bearer ") + CLOUD_ANON_KEY);
      code = http.POST(body);
      if (code > 0) resp = http.getString();
      http.end();
      dataAdd(body.length() + resp.length() + 900); // + headers / TLS records
    }
    if (code < 0) {
      char why[96] = {0};
      if (tls.lastError(why, sizeof why)) setStatus(String("TLS: ") + why);
      tls.stop();
    }
    return resp;
  };
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(100));
    if (!staSsid.length()) { setStatus("set up Wi-Fi in SETUP"); continue; }
    if (WiFi.status() != WL_CONNECTED) { setStatus("Wi-Fi connecting"); continue; }
    // 0. firmware update check (SETUP > PAIRING > CHECK UPDATE)
    bool chk;
    {
      Lock l;
      chk = checkUpdate;
      checkUpdate = false;
    }
    if (chk) {
      HTTPClient g;
      String url, ver;
      if (g.begin(tls, String("https://") + CLOUD_SITE + "/fw/manifest.json")) {
        int code = g.GET();
        if (code == 200) {
          // the manifest lists every board (~7 KB): keep only this screen's entry
          StaticJsonDocument<192> flt;
          flt["boards"][VIEWER_OTA_KEY]["version"] = true;
          flt["boards"][VIEWER_OTA_KEY]["url"] = true;
          DynamicJsonDocument d(1024);
          if (!deserializeJson(d, g.getString(), DeserializationOption::Filter(flt))) {
            ver = d["boards"][VIEWER_OTA_KEY]["version"] | "";
            String rel = d["boards"][VIEWER_OTA_KEY]["url"] | "";
            if (rel.length()) url = String("https://") + CLOUD_SITE + "/" + rel;
          }
        }
        g.end();
      }
      tls.stop();
      if (!ver.length()) { Lock l; netToast = T("Could not read the update list", "อ่านรายการอัปเดตไม่ได้"); }
      else if (verNum(ver.c_str()) <= verNum(BATTLAB_FW)) { Lock l; netToast = T("Up to date (", "เป็นรุ่นล่าสุดแล้ว (") + ver + ")"; }
      else runOta(tls, url);
      continue;
    }
    // 1. commands typed on the screen
    OutCmd o;
    bool haveCmd = false;
    {
      Lock l;
      if (!outQ.empty()) { o = outQ.front(); outQ.erase(outQ.begin()); haveCmd = true; }
    }
    if (haveCmd) {
      String body = String("{\"p_token\":\"") + token + "\",\"p_device\":\"" + o.dev +
                    "\",\"p_cmd\":\"" + o.cmd + "\",\"p_args\":" + (o.args.length() ? o.args : String("{}")) + "}";
      int code;
      String r = post("viewer_command", body, code);
      {
        Lock l;
        netToast = code == 200 ? T("Sent: ", "ส่งแล้ว: ") + o.label : T("Not sent: ", "ส่งไม่ได้: ") + errText(r, code);
      }
      next = millis() + 800;
      continue;
    }
    // 2. history for the GRAPH page
    String hid;
    int hh = 24;
    bool wantH;
    {
      Lock l;
      wantH = histWanted;
      hid = histWantId;
      hh = histWantHours;
      histWanted = false;
    }
    if (wantH && hid.length()) {
      { Lock l; M.h.loading = true; }
      String body = String("{\"p_token\":\"") + token + "\",\"p_device\":\"" + hid + "\",\"p_hours\":" + hh + "}";
      int code;
      String r = post("viewer_history", body, code);
      DynamicJsonDocument d(24576);
      if (code == 200 && !deserializeJson(d, r)) parseHist(d, hid, hh);
      else { Lock l; M.h.loading = false; M.h.err = errText(r, code); M.h.id = hid; M.h.hours = hh; M.h.at = millis(); }
      continue;
    }
    // 3. regular sync
    bool fast, now;
    String fid;
    {
      Lock l;
      fast = fastWanted;
      now = syncNow;
      syncNow = false;
      fid = focusId;
      for (auto &c : M.f.cmds)
        if (c.s == "pending" || c.s == "sent") fast = true;
    }
    if (!now && next && int32_t(millis() - next) < 0) continue;
    String body = String("{\"p_token\":\"") + token + "\",\"p_pair\":\"" + pairCode + "\",\"p_focus\":" +
                  (fid.length() == 36 ? "\"" + fid + "\"" : String("null")) + ",\"p_fast\":" +
                  (fast ? "true" : "false") + ",\"p_fw\":\"" BATTLAB_FW "|m" + fmt(dataBytes / 1048576.f, 1) +
                  (ecoPending ? String("|e") + int(dcfg.eco) : String("")) + "|h" + hwMac() + "\"}"; // fw|m<MB today>|e<eco set here>|h<hardware id: one screen = one account>
    bool ecoSent = ecoPending;
    int code;
    String r = post("viewer_sync", body, code);
    if (code == 200) {
      DynamicJsonDocument d(32768);
      if (!deserializeJson(d, r)) {
        parseSync(d);
        // data saver mode: the website can change it; the screen tells the cloud when changed here
        int se = d["eco"].isNull() ? -1 : d["eco"].as<int>();
        if (ecoSent) ecoPending = false;
        else if (se < 0) ecoPending = true; // cloud does not know it yet
        else if (se <= 2 && se != dcfg.eco && !ecoPending) ecoFromCloud = se;
        String ota = d["ota"] | "";
        if (ota.length()) { runOta(tls, ota); continue; } // started from the website
      } else setStatus("bad reply");
      // how long until the next sync (see SETUP > ECO)
      uint32_t every = 5000;
      bool focusPage = uiPage == P_HOME || uiPage == P_CELLS || uiPage == P_GRAPH || uiPage == P_CTRL;
      if (dcfg.eco == 1) every = uiAsleep ? 60000 : focusPage ? 5000 : 15000;
      else if (dcfg.eco == 2) every = uiAsleep ? 300000 : focusPage ? 15000 : 30000;
      next = millis() + (fast ? 2500 : every);
    } else {
      if (code > 0) setStatus(errText(r, code));
      else {
        bool tlsMsg;
        { Lock l; tlsMsg = M.status.startsWith("TLS"); }
        if (!tlsMsg) setStatus(String("no connection (") + code + ")");
      }
      next = millis() + 8000;
    }
  }
}

// ------------------------------------------------------------ helpers ----
static const char *B(bool b) { return b ? "1" : "0"; }
static String fmt(float v, int d) {
  if (std::isnan(v)) return "--";
  char b[16];
  snprintf(b, sizeof b, "%.*f", d, v);
  return b;
}
static String ageText(long s) {
  if (s < 0) return T("never", "ยังไม่เคย");
  if (s < 90) return String(s) + T("s", " วิ");
  if (s < 5400) return String(s / 60) + T("m", " นาที");
  if (s < 172800) return String(s / 3600) + T("h", " ชม.");
  return String(s / 86400) + T("d", " วัน");
}
static String hm(float h) {
  if (std::isnan(h) || h < 0 || h > 999) return "--";
  int m = int(h * 60 + .5f);
  if (!dcfg.lang) return m < 60 ? String(m) + " นาที" : String(m / 60) + " ชม. " + (m % 60) + " นาที";
  return m < 60 ? String(m) + " min" : String(m / 60) + "h " + (m % 60 < 10 ? "0" : "") + String(m % 60) + "m";
}
static String watts(float w, String &unit) { // 85 W, 1.85 kW, 12.4 kW
  if (std::isnan(w)) { unit = "W"; return "--"; }
  float a = std::fabs(w);
  unit = a >= 1000 ? "kW" : "W";
  return a >= 1000 ? fmt(a / 1000, a >= 9950 ? 1 : 2) : fmt(a, 0);
}
struct Btn {
  int x, y, w, h;
};
static bool hit(const Btn &b, int x, int y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }
static void button(const Btn &b, const String &label, bool selected, uint16_t accent = 0,
                   const lgfx::IFont *font = nullptr, bool enabled = true) {
  uint16_t bg = selected ? (accent ? accent : C_ACCENT) : C_CARD;
  int r = std::min(b.h / 2, 14);
  tft.fillRoundRect(b.x, b.y + 2, b.w, b.h, r, C_SH);
  tft.fillRoundRect(b.x, b.y, b.w, b.h, r, bg);
  if (!selected) tft.drawRoundRect(b.x, b.y, b.w, b.h, r, C_LINE);
  tft.setFont(font ? font : F_S15);
  tft.setTextDatum(textdatum_t::middle_center);
  tft.setTextColor(!enabled ? C_MUTED : selected ? onCol(bg) : C_TEXT, bg);
  ds(tft, label, b.x + b.w / 2, b.y + b.h / 2 + 1);
}
static void label(int x, int y, const String &t, uint16_t c = 0) {
  tft.setFont(F_R15);
  tft.setTextDatum(textdatum_t::middle_left);
  tft.setTextColor(c ? c : C_MUTED, C_BG);
  ds(tft, t, x, y);
}
static void clearContent() { tft.fillRect(0, 41, 480, TAB_Y - 41, C_BG); }
static String toast;
static uint32_t toastUntil = 0;
static void showToast(const String &t, uint32_t ms = 3000) {
  toast = t;
  toastUntil = millis() + ms;
}
static void beep(int times) {
#ifdef BATTLAB_ES3C40
  (void)times;
  return; // speaker on this board is an I2S codec (ES8311): no buzzer pin
#endif
  for (int i = 0; i < times; i++) {
    ledcWriteTone(3, 2300);
    vTaskDelay(pdMS_TO_TICKS(110));
    ledcWriteTone(3, 0);
    vTaskDelay(pdMS_TO_TICKS(90));
  }
}
static uint16_t socColor(float soc) {
  if (std::isnan(soc)) return C_LINE;
  return soc <= 15 ? C_BAD : C_ACCENT;
}
static float maxTemp(const DevSum &d) {
  float t = -99;
  if (!std::isnan(d.t1)) t = std::max(t, d.t1);
  if (!std::isnan(d.t2)) t = std::max(t, d.t2);
  return t;
}
static String devState(const DevSum &d) {
  if (d.age < 0) return T("Never seen", "ยังไม่เคยเชื่อมต่อ");
  if (!d.online()) return String(T("Offline ", "ออฟไลน์ ")) + ageText(d.age);
  if (!d.live()) return T("No BMS", "ไม่พบ BMS");
  return d.i > 0.3f ? T("Charging", "กำลังชาร์จ") : d.i < -0.3f ? T("Discharging", "กำลังจ่ายไฟ") : T("Idle", "พร้อมใช้งาน");
}
static String statusText(const String &st) { // cloud status in the chosen language (M.status stays English: it is tested)
  if (dcfg.lang) return st;
  if (st == "online") return "ออนไลน์";
  if (st == "waiting for pairing") return "รอจับคู่กับบัญชี";
  if (st == "starting") return "กำลังเริ่ม";
  if (st == "Wi-Fi connecting") return "กำลังต่อ Wi-Fi";
  if (st.startsWith("set up Wi-Fi")) return "ตั้ง Wi-Fi ในหน้าตั้งค่าก่อน";
  if (st.startsWith("no connection")) return "ต่อคลาวด์ไม่ได้ " + st.substring(14);
  return st;
}

// ------------------------------------------------------------ alarms ----
static String alarmText;
static void evalAlarm(const Model &m) {
  alarmText = "";
  for (auto &d : m.devs) {
    if (d.part) continue;
    String nm = d.name;
    int nc = 0;
    for (unsigned k = 0; k < nm.length(); k++) nc += ((uint8_t)nm[k] & 0xC0) != 0x80;
    while (nc-- > 12) chop(nm);
    if (d.live()) {
      if ((d.pf == 1 || d.pf == 2) && d.whkm > 0 && !std::isnan(d.cap) && d.rangeAlarm > 0) {
        float rk = d.cap * d.v / d.whkm;
        if (rk < d.rangeAlarm) { alarmText = nm + T(" RANGE ", " เหลือวิ่งได้ ") + int(rk + .5f) + T(" km", " กม."); return; }
      }
      if (dcfg.lowSoc && d.soc < dcfg.lowSoc) { alarmText = nm + T(" LOW ", " แบตต่ำ ") + int(d.soc + .5f) + "%"; return; }
      float t = maxTemp(d);
      if (dcfg.hiTemp && t > dcfg.hiTemp) { alarmText = nm + T(" HOT ", " ร้อน ") + int(t + .5f) + "\xC2\xB0" "C"; return; }
    } else if (dcfg.offAlarm && d.age >= 300 && d.age < 86400) {
      alarmText = nm + T(" OFFLINE", " ออฟไลน์");
      return;
    }
  }
}

// ------------------------------------------------------ header + tabs ----
static const Btn B_PREV = {372, 4, 50, 32}, B_NEXT = {426, 4, 50, 32};
static int allPage = 0;
static void allView(const Model &m, std::vector<int> &idx, bool &grouped, int &per);
static const Btn B_THEME = {290, 6, 40, 28};
static void themeIcon(LGFX_Sprite &s, int cx, int cy, uint16_t bg) {
  if (nightNow) { s.fillCircle(cx, cy, 7, C_WARN); s.fillCircle(cx + 4, cy - 3, 6, bg); }
  else {
    s.fillCircle(cx, cy, 4, C_WARN);
    for (int k = 0; k < 8; k++) {
      float a = k * 0.785398f;
      s.drawLine(cx + 6 * cosf(a), cy + 6 * sinf(a), cx + 8 * cosf(a), cy + 8 * sinf(a), C_WARN);
    }
  }
}
static void header(const Model &m, int page) {
  LGFX_Sprite s(&tft);
  s.setColorDepth(16);
  if (!s.createSprite(480, 40)) return;
  s.fillSprite(C_BG);
  bool ok = m.status == "online";
  bool nav = page != P_ALL && page != P_SETUP && m.devs.size() > 1;
  std::vector<int> vidx;
  bool vgrp;
  int vper;
  allView(m, vidx, vgrp, vper);
  bool pager = page == P_ALL && (int)vidx.size() > vper;
  int right = B_THEME.x - 8;
  // title: page name or the battery shown
  String txt;
  if (millis() < toastUntil) txt = toast;
  else if (page == P_ALL) txt = m.paired ? T("All devices", "อุปกรณ์ทั้งหมด") : "BattLab Cloud";
  else if (page == P_SETUP) txt = T("Setup", "ตั้งค่า");
  else {
    for (auto &d : m.devs)
      if (d.id == m.f.id) txt = d.name;
    if (!txt.length()) txt = "BattLab";
  }
  extern uint32_t regenUntil;
  extern float regenKw;
  s.setTextDatum(textdatum_t::middle_left);
  if (millis() < regenUntil && !alarmText.length()) { // EV braking puts energy back
    s.setFont(F_S15);
    String r = String(T("REGEN +", "ชาร์จคืน +")) + fmt(regenKw, 1) + " kW";
    int w = std::min(right - 12, int(tw(s, r)) + 26);
    s.fillRoundRect(10, 7, w, 26, 13, C_GOOD);
    s.setTextColor(onCol(C_GOOD), C_GOOD);
    ds(s, r, 23, 21);
  } else if (alarmText.length() && millis() >= toastUntil) {
    s.setFont(F_S15);
    int w = std::min(right - 12, int(tw(s, alarmText)) + 26);
    s.fillRoundRect(10, 7, w, 26, 13, C_BAD);
    s.setTextColor(onCol(C_BAD), C_BAD);
    ds(s, alarmText, 23, 21);
  } else {
    s.setFont(millis() < toastUntil ? F_S15 : F_B19);
    fitW(s, txt, right - 14);
    s.setTextColor(C_TEXT, C_BG);
    ds(s, txt, 12, 21);
  }
  // day / night chip (tap to switch)
  s.fillRoundRect(B_THEME.x, B_THEME.y + 1, B_THEME.w, B_THEME.h, 14, C_SH);
  s.fillRoundRect(B_THEME.x, B_THEME.y, B_THEME.w, B_THEME.h, 14, C_CARD);
  s.drawRoundRect(B_THEME.x, B_THEME.y, B_THEME.w, B_THEME.h, 14, C_LINE);
  themeIcon(s, B_THEME.x + B_THEME.w / 2, B_THEME.y + B_THEME.h / 2, C_CARD);
  uint16_t dot = ok ? C_GOOD : m.status.startsWith("waiting") || m.status.startsWith("Wi-Fi") ? C_WARN : C_BAD;
  if (nav || pager) {
    s.fillCircle(350, 20, 6, dot);
    if (dcfg.eco) { s.fillTriangle(344, 14, 350, 14, 344, 20, C_BG); s.drawLine(345, 25, 354, 16, C_BG); }
    for (int k = 0; k < 2; k++) {
      Btn b = k ? B_NEXT : B_PREV;
      s.fillRoundRect(b.x, b.y + 2, b.w, b.h, 14, C_SH);
      s.fillRoundRect(b.x, b.y, b.w, b.h, 14, C_CARD);
      s.drawRoundRect(b.x, b.y, b.w, b.h, 14, C_LINE);
      int cx = b.x + b.w / 2, cy = b.y + b.h / 2;
      for (int q = 0; q < 2; q++) { // thin arrow
        int d = k ? 1 : -1;
        s.drawLine(cx - 3 * d + q, cy - 6, cx + 3 * d + q, cy, C_TEXT);
        s.drawLine(cx + 3 * d + q, cy, cx - 3 * d + q, cy + 6, C_TEXT);
      }
    }
  } else {
    // status pill: Online / Offline (leaf = data saver on)
    uint16_t pbg = ok ? C_OKP : C_OFFP;
    s.fillRoundRect(338, 9, 76, 22, 11, pbg);
    s.fillCircle(351, 20, 5, dot);
    if (dcfg.eco) { s.fillTriangle(346, 15, 351, 15, 346, 20, pbg); s.drawLine(347, 24, 355, 16, pbg); }
    s.setFont(F_S12);
    s.setTextColor(ok ? C_GOOD : C_BAD, pbg);
    ds(s, ok ? T("Online", "ออนไลน์") : T("Offline", "ออฟไลน์"), 361, 20);
    time_t now = time(nullptr);
    if (now > 1700000000) { // clock (Thailand time from NTP)
      struct tm tmv;
      localtime_r(&now, &tmv);
      char hhmm[8];
      snprintf(hhmm, sizeof hhmm, "%02d:%02d", tmv.tm_hour, tmv.tm_min);
      s.setFont(F_S15);
      s.setTextDatum(textdatum_t::middle_right);
      s.setTextColor(C_TEXT, C_BG);
      ds(s, hhmm, 472, 20);
    }
  }
  s.pushSprite(0, 0);
  s.deleteSprite();
}
// bottom dock: icon + name, the open page sits in a highlighted pill
static void tabIcon(int i, int x, int y, uint16_t c, uint16_t bg) { // 17 x 17, line icons
  switch (i) {
    case P_ALL: for (int a = 0; a < 2; a++) for (int b = 0; b < 2; b++) { tft.drawRoundRect(x + a * 9, y + b * 9, 8, 8, 2, c); } break;
    case P_HOME:
      for (int d = 0; d < 2; d++) { tft.drawLine(x, y + 8 + d, x + 8, y + d, c); tft.drawLine(x + 8, y + d, x + 16, y + 8 + d, c); }
      tft.drawFastVLine(x + 3, y + 7, 10, c); tft.drawFastVLine(x + 13, y + 7, 10, c); tft.drawFastHLine(x + 3, y + 16, 11, c); tft.drawRect(x + 7, y + 11, 3, 6, c);
      break;
    case P_CELLS: for (int k = 0; k < 3; k++) tft.drawRoundRect(x + k * 6, y + 2, 5, 13, 1, c); break;
    case P_GRAPH:
      for (int d = 0; d < 2; d++) { tft.drawLine(x, y + 11 + d, x + 5, y + 5 + d, c); tft.drawLine(x + 5, y + 5 + d, x + 9, y + 8 + d, c); tft.drawLine(x + 9, y + 8 + d, x + 16, y + d, c); }
      tft.drawFastHLine(x, y + 16, 17, c);
      break;
    case P_CTRL:
      for (int k = 0; k < 2; k++) { int ky = y + 4 + k * 9, kx = x + (k ? 5 : 11); tft.drawFastHLine(x, ky, 17, c); tft.fillCircle(kx, ky, 3, c); tft.fillCircle(kx, ky, 1, bg); }
      break;
    default:
      tft.drawCircle(x + 8, y + 8, 3, c);
      for (int k = 0; k < 8; k++) { float a = k * 0.785398f; tft.drawLine(x + 8 + 6 * cosf(a), y + 8 + 6 * sinf(a), x + 8 + 8 * cosf(a), y + 8 + 8 * sinf(a), c); }
  }
}
static void tabs(int page) {
  const char *NM[TABS] = {T("All", "ทั้งหมด"), T("Home", "หน้าหลัก"), T("Cells", "เซลล์"), T("Graph", "กราฟ"), T("Control", "ควบคุม"), T("Setup", "ตั้งค่า")};
  tft.fillRect(0, TAB_Y, 480, TAB_H, C_CARD);
  tft.drawFastHLine(0, TAB_Y, 480, C_LINE);
  tft.setFont(F_S12);
  tft.setTextDatum(textdatum_t::middle_center);
  for (int i = 0; i < TABS; i++) {
    uint16_t c = i == page ? C_ATXT : C_MUTED;
    int cx = i * TAB_W + TAB_W / 2;
    tabIcon(i, cx - 8, TAB_Y + 5, c, C_CARD);
    tft.setTextColor(c, C_CARD);
    ds(tft, NM[i], cx, TAB_Y + 32);
  }
}

// --------------------------------------------------------- ALL page ----
static String allKey;
static Btn cardBtn(int k) { return {8 + (k % 2) * 236, 44 + (k / 2) * 116, 228, 108}; }
// ---- groups (set on the website): chips on top, totals line, 4 cards per page
static int gSel = -1; // -1 = every battery
static std::vector<String> groupsOf(const Model &m) {
  std::vector<String> g;
  for (auto &d : m.devs)
    if (!d.part && d.group.length() && std::find(g.begin(), g.end(), d.group) == g.end()) g.push_back(d.group);
  return g;
}
static String groupLabel(const String &g, int w) {
  String t = g;
  tft.setFont(F_S12);
  fitW(tft, t, w - 10);
  return t;
}
static void allView(const Model &m, std::vector<int> &idx, bool &grouped, int &per) {
  auto G = groupsOf(m);
  grouped = !G.empty();
  if (gSel >= int(G.size())) gSel = -1;
  idx.clear();
  for (size_t i = 0; i < m.devs.size(); i++)
    if (!m.devs[i].part && (!grouped || gSel < 0 || m.devs[i].group == G[gSel])) idx.push_back(i);
  per = 4;
}
static Btn cardBtnG(int k, bool grouped) { return grouped ? Btn{8 + (k % 2) * 236, 104 + (k / 2) * 86, 228, 80} : cardBtn(k); }
// battery outline with a fill for the charge level
static void battIcon(lgfx::LGFXBase &s, int x, int y, int w, int h, float soc, uint16_t bg) {
  s.fillRoundRect(x, y, w, h, 7, C_BATT);
  s.fillRoundRect(x + 2, y + 2, w - 4, h - 4, 5, bg);
  s.fillRoundRect(x + w, y + h / 2 - 6, 5, 12, 2, C_BATT);
  if (!std::isnan(soc)) { int fw = std::max(6, int((w - 8) * std::max(0.f, std::min(100.f, soc)) / 100)); s.fillRoundRect(x + 4, y + 4, fw, h - 8, 4, socColor(soc)); }
}
static Btn gChip(int i, int n) { int w = std::min(116, 464 / (n + 1)); return {8 + i * w, 44, w - 4, 28}; }
#include "studio.h"
static int picKind(const DevSum &d) { // picture of a device: 0-3 = 1-4 packs, 4 case, 5 / 6 one / two inverters
  if (d.inv) return d.par > 1 ? 6 : 5;
  if (d.pf == 1 || d.pf == 2 || d.pf == 3 || d.pf == 4 || (!std::isnan(d.v) && d.v > 62)) return 4;
  return std::max(1, std::min(4, d.bank)) - 1;
}
static void corners(LGFX_Sprite &s, int w, int h, int r, uint16_t bg) { // cut the picture's corners round
  for (int y = 0; y < r; y++) {
    int x = r - int(sqrtf(r * r - (r - y - .5f) * (r - y - .5f)) + .5f);
    if (x <= 0) continue;
    s.fillRect(0, y, x, 1, bg);
    s.fillRect(0, h - 1 - y, x, 1, bg);
  }
}
static void card(const Btn &b, const DevSum &d, bool sel) {
  LGFX_Sprite s(&tft);
  s.setColorDepth(16);
  if (!s.createSprite(b.w, b.h + 2)) return;
  s.fillSprite(C_BG);
  bool alarm = d.live() && ((dcfg.lowSoc && d.soc < dcfg.lowSoc) || (dcfg.hiTemp && maxTemp(d) > dcfg.hiTemp));
  bool big = b.h >= 100;
  s.fillRoundRect(0, 2, b.w, b.h, 14, C_SH);
  s.fillRoundRect(0, 0, b.w, b.h, 14, C_CARD);
  // the device itself, with its charge on the LED bars
  const int k = picKind(d), py = big ? 0 : -(S_TH - b.h) / 2;
  s.setClipRect(0, 0, b.w, b.h);
  picDraw(s, S_T[nightNow ? 0 : 1][k], 0, py, S_TW);
  if (k < 5) for (int i = 0; i < 4 && S_TBAR[k][i][2] > 0; i++) { const float *q = S_TBAR[k][i]; ledBar(s, q[0], q[1] + py, q[2], q[3] + py, d.live() ? d.soc : 0); }
  s.clearClipRect();
  corners(s, b.w, b.h, 14, C_BG);
  if (sel || alarm) { s.drawRoundRect(0, 0, b.w, b.h, 14, alarm ? C_BAD : C_ACCENT); s.drawRoundRect(1, 1, b.w - 2, b.h - 2, 13, alarm ? C_BAD : C_ACCENT); }
  else if (!nightNow) s.drawRoundRect(0, 0, b.w, b.h, 14, C_LINE);
  const int x = S_TW + 9, w = b.w - x - 7;
  s.setFont(F_S15);
  s.setTextDatum(textdatum_t::middle_left);
  s.setTextColor(d.live() ? C_TEXT : C_MUTED, C_CARD);
  String l1 = d.name, l2;
  if (big && tw(s, l1) > w) { // two lines, broken at a space
    int cutAt = -1;
    for (int q = 1; q < (int)l1.length(); q++) if (l1[q] == ' ' && tw(s, l1.substring(0, q)) <= w) cutAt = q;
    if (cutAt > 0) { l2 = l1.substring(cutAt + 1); l1 = l1.substring(0, cutAt); }
  }
  fitW(s, l1, w);
  fitW(s, l2, w);
  ds(s, l1, x, big ? 17 : 15);
  if (l2.length()) ds(s, l2, x, 35);
  s.setFont(F_S12);
  if (!d.live()) {
    bool on = d.online();
    String st = on ? T("No BMS", "ไม่พบ BMS") : d.age < 0 ? T("Never seen", "ยังไม่เคยต่อ") : T("Offline", "ออฟไลน์");
    int pw = tw(s, st) + 20, y = big ? 52 : 28;
    s.fillRoundRect(x, y, pw, 22, 11, on ? C_OKP : C_OFFP);
    s.setTextDatum(textdatum_t::middle_center);
    s.setTextColor(on ? C_WARN : C_BAD, on ? C_OKP : C_OFFP);
    ds(s, st, x + pw / 2, y + 11);
    s.setTextDatum(textdatum_t::middle_left);
    s.setTextColor(C_MUTED, C_CARD);
    String q = on ? String(T("Board online", "บอร์ดออนไลน์")) : d.age < 0 ? String("") : ageText(d.age) + T(" ago", "ที่แล้ว");
    fitW(s, q, w);
    ds(s, q, x, b.h - 15);
  } else {
    s.setTextColor(alarm && dcfg.lowSoc && d.soc < dcfg.lowSoc ? C_BAD : C_TEXT, C_CARD);
    s.setFont(big ? F_B36 : F_B27);
    String v = std::isnan(d.soc) ? String("--") : String(int(d.soc + .5f));
    int y = big ? 66 : 41;
    ds(s, v, x - 1, y);
    int vw = tw(s, v);
    s.setFont(F_R19);
    s.setTextColor(C_MUTED, C_CARD);
    ds(s, "%", x + vw + 2, y + (big ? 6 : 3));
    s.setFont(F_S12);
    String u, t;
    if (d.inv) {
      bool sun = d.ppv > 30;
      t = watts(sun ? d.ppv : d.pload, u);
      t = String(sun ? T("Solar ", "โซลาร์ ") : T("Home ", "บ้านใช้ ")) + t + " " + u;
    } else {
      t = watts(d.p, u);
      t = String(d.i > .3f ? T("In ", "ชาร์จ ") : d.i < -.3f ? T("Out ", "จ่าย ") : "") + t + " " + u;
    }
    s.setTextColor(C_TEXT, C_CARD);
    fitW(s, t, w);
    if (big) ds(s, t, x, b.h - 14);
    else {
      ds(s, t, x, b.h - 15);
    }
    if (big && !l2.length()) { // volts and temperature when the name leaves room
      String q = fmt(d.v, 1) + " V  " + fmt(d.t1, 0) + "\xC2\xB0" "C";
      s.setTextColor(C_MUTED, C_CARD);
      ds(s, q, x, 37);
    }
  }
  s.pushSprite(b.x, b.y);
  s.deleteSprite();
}
static void pairScreen(const Model &m) {
  clearContent();
  tft.setFont(F_R15);
  tft.setTextDatum(textdatum_t::top_left);
  tft.setTextColor(C_MUTED, C_BG);
  ds(tft, T("PAIR CODE FOR THIS SCREEN", "รหัสจับคู่ของจอนี้"), 12, 50);
  tft.setFont(F_B36);
  tft.setTextColor(C_ATXT, C_BG);
  tft.setTextDatum(textdatum_t::middle_left);
  ds(tft, pairCode, 12, 100);
  tft.setFont(F_R15);
  tft.setTextColor(C_TEXT, C_BG);
  ds(tft, String(T("1. On your phone open  ", "1. เปิดเว็บในมือถือ  ")) + CLOUD_SITE, 12, 148);
  ds(tft, T("2. Sign in, tap  Add device  and enter the code", "2. เข้าสู่ระบบ กด เพิ่มอุปกรณ์ แล้วใส่รหัสนี้"), 12, 174);
  ds(tft, T("3. Every battery of that account appears here", "3. อุปกรณ์ทุกตัวในบัญชีจะขึ้นที่จอนี้"), 12, 200);
  tft.fillCircle(18, 240, 6, m.status == "waiting for pairing" ? C_WARN : C_BAD);
  ds(tft, String(T("Cloud: ", "คลาวด์: ")) + statusText(m.status), 32, 241);
}
static void allPageDraw(const Model &m, bool force) {
  String key = String(B(m.paired)) + m.status + allPage + focusId + int(dcfg.lowSoc) + int(dcfg.hiTemp) + gSel;
  for (auto &d : m.devs) key += d.id + d.name + d.group + d.age / 30 + fmt(d.soc, 0) + fmt(d.v, 1) + fmt(d.i, 1) + fmt(d.t1, 0) + d.state + fmt(d.ein, 1) + fmt(d.eout, 1) + fmt(d.ppv / 100, 0) + fmt(d.pload / 100, 0);
  if (!force && key == allKey) return;
  allKey = key;
  if (!m.paired) {
    if (m.synced || m.status != "starting") pairScreen(m);
    return;
  }
  clearContent();
  if (m.devs.empty()) {
    label(16, 90, T("No devices in this account yet.", "ยังไม่มีอุปกรณ์ในบัญชีนี้"), C_TEXT);
    label(16, 118, T("Add a BattLab board on the website with its pair code.", "เพิ่มบอร์ด BattLab ในเว็บด้วยรหัสจับคู่"));
    return;
  }
  std::vector<int> idx;
  bool grouped;
  int per;
  allView(m, idx, grouped, per);
  if (grouped) {
    auto G = groupsOf(m);
    int n = std::min<int>(G.size(), 6);
    button(gChip(0, n), T("All", "ทั้งหมด"), gSel < 0, 0, F_S12);
    for (int i = 0; i < n; i++) button(gChip(i + 1, n), groupLabel(G[i], gChip(i + 1, n).w), gSel == i, 0, F_S12);
    // totals of the shown group
    float pw = 0, kwh = 0, ei = 0, eo = 0;
    int live = 0, nb = 0;
    bool haveE = false;
    for (int i : idx) {
      const DevSum &d = m.devs[i];
      if (d.inv) continue; // the battery board counts this energy already
      nb++;
      if (!d.live()) continue;
      live++;
      if (!std::isnan(d.p)) pw += d.p;
      if (!std::isnan(d.cap) && !std::isnan(d.v)) kwh += d.cap * d.v / 1000;
      if (!std::isnan(d.ein)) { ei += d.ein; eo += d.eout; haveE = true; }
    }
    tft.fillRoundRect(8, 76, 464, 24, 12, C_CARD);
    tft.setFont(F_R15);
    tft.setTextDatum(textdatum_t::middle_left);
    tft.setTextColor(C_TEXT, C_CARD);
    String t = String(nb) + T(" bat  ", " แบต  ") + (pw > 0 ? "+" : "") + fmt(pw / 1000, 2) + " kW   " + T("left ", "เหลือ ") + fmt(kwh, 1) + " kWh";
    if (haveE) t += String(T("   today +", "   วันนี้ +")) + fmt(ei, 1) + " / -" + fmt(eo, 1);
    fitW(tft, t, 446);
    ds(tft, t, 16, 89);
  }
  int pages = std::max<int>(1, (idx.size() + per - 1) / per);
  if (allPage >= pages) allPage = pages - 1;
  for (int k = 0; k < per; k++) {
    size_t j = allPage * per + k;
    if (j >= idx.size()) break;
    card(cardBtnG(k, grouped), m.devs[idx[j]], m.devs[idx[j]].id == focusId);
  }
}

// --------------------------------------------------------- HOME page ----
static const DevSum *focusDev(const Model &m) {
  for (auto &d : m.devs)
    if (d.id == m.f.id) return &d;
  return nullptr;
}
static void tileDraw(int x, int y, int w, int h, const char *lbl, const String &value, const char *unit, uint16_t accent,
                     const String &old, int roll);
static void tile(int x, int y, int w, int h, const char *lbl, const String &value, const char *unit, uint16_t accent) {
  static int keys[12];
  static String vals[12];
  static int nk = 0;
  int key = x * 1000 + y, slot = -1;
  for (int i = 0; i < nk; i++) if (keys[i] == key) slot = i;
  if (slot < 0 && nk < 12) { slot = nk++; keys[slot] = key; vals[slot] = ""; }
  String old = slot >= 0 ? vals[slot] : String("");
  if (slot >= 0) vals[slot] = value;
  if (old.length() && old != value && value != "--" && old != "--")
    for (int r = 1; r <= 4; r++) tileDraw(x, y, w, h, lbl, value, unit, accent, old, r);
  else tileDraw(x, y, w, h, lbl, value, unit, accent, "", 0);
}
static void tileDraw(int x, int y, int w, int h, const char *lbl, const String &value, const char *unit, uint16_t accent,
                     const String &old, int roll) {
  (void)accent;
  LGFX_Sprite s(&tft);
  s.setColorDepth(16);
  if (!s.createSprite(w, h + 2)) return;
  s.fillSprite(C_BG);
  s.fillRoundRect(0, 2, w, h, 12, C_SH);
  s.fillRoundRect(0, 0, w, h, 12, C_CARD);
  if (!nightNow) s.drawRoundRect(0, 0, w, h, 12, C_LINE);
  s.setTextColor(C_MUTED, C_CARD);
  s.setFont(F_S12);
  s.setTextDatum(textdatum_t::middle_left);
  ds(s, lbl, 8, 15);
  s.setTextColor(C_TEXT, C_CARD);
  s.setFont(F_B19);
  s.setTextDatum(textdatum_t::baseline_left);
  if (roll > 0) { // old value slides up and out, new one comes in from below
    int step = (h - 24) / 4;
    s.setClipRect(4, 26, w - 6, h - 28);
    ds(s, old, 8, h - 11 - roll * step);
    ds(s, value, 8, h - 11 + (4 - roll) * step);
    s.clearClipRect();
  } else ds(s, value, 8, h - 11);
  int vw = tw(s, value);
  s.setFont(F_S12);
  s.setTextColor(C_MUTED, C_CARD);
  if (10 + vw + tw(s, unit) < w - 2) ds(s, unit, 11 + vw, h - 11);
  s.pushSprite(x, y);
  s.deleteSprite();
}
static void pill(lgfx::LGFXBase &s, int x, int y, const char *t, bool on, int w = 66) {
  uint16_t bg = on ? C_OKP : C_LINE;
  s.fillRoundRect(x, y, w, 26, 13, bg);
  s.fillCircle(x + 13, y + 13, 4, on ? C_GOOD : C_MUTED);
  s.setTextColor(on ? C_GOOD : C_MUTED, bg);
  s.setFont(F_S15);
  s.setTextDatum(textdatum_t::middle_center);
  ds(s, t, x + w / 2 + 6, y + 13);
}
static String homeKey;
// draws a block without flicker in 16 bit colour using little memory: f(sprite, dy) runs once per strip
template <class F> static void strips(int x, int y, int w, int h, F f, int step = 40) {
  LGFX_Sprite s(&tft);
  s.setColorDepth(16);
  if (!s.createSprite(w, std::min(h, step))) return;
  for (int o = 0; o < h; o += step) {
    s.fillSprite(C_BG);
    f(s, -o);
    if (h - o < step) tft.setClipRect(x, y + o, w, h - o);
    s.pushSprite(x, y + o);
    tft.clearClipRect();
  }
  s.deleteSprite();
}
static bool bigMode = false;
static void bigHome(const DevSum &d) {
  bool ok = d.live();
  int soc = ok ? int(d.soc + .5f) : -1;
  strips(0, 41, 480, 236, [&](LGFX_Sprite &b, int o) {
    b.setTextDatum(textdatum_t::middle_center);
    b.setFont(F_B84);
    b.setTextColor(C_TEXT, C_BG);
    String n = soc < 0 ? String("--") : String(soc);
    int w = tw(b, n);
    ds(b, n, 226, 74 + o);
    b.setFont(F_B36);
    b.setTextColor(C_MUTED, C_BG);
    b.setTextDatum(textdatum_t::bottom_left);
    ds(b, "%", 226 + w / 2 + 10, 116 + o);
    b.setTextDatum(textdatum_t::middle_center);
    b.fillRoundRect(40, 136 + o, 400, 10, 5, C_LINE);
    if (soc > 0) b.fillRoundRect(40, 136 + o, 4 * std::min(soc, 100), 10, 5, socColor(d.soc));
    b.setFont(F_B27);
    b.setTextColor(C_ATXT, C_BG);
    ds(b, ok ? fmt(d.inv && d.ppv > 30 ? d.ppv : d.inv ? d.pload : d.p, 0) + " W" : String("--"), 130, 182 + o);
    b.setTextColor(C_TEXT, C_BG);
    ds(b, ok ? fmt(d.v, 1) + " V" : String("--"), 350, 182 + o);
    b.setFont(F_R15);
    b.setTextColor(C_MUTED, C_BG);
    ds(b, ok ? d.name + "   " + fmt(d.i, 1) + " A   " + fmt(d.t1, 0) + "\xC2\xB0" "C" : d.name + "  " + devState(d), 240, 218 + o);
  });
}
static bool sceneOn = false, batOn = false;
static void batTick(const DevSum *d) { // battery HOME: a light runs over the LED bars while charging / discharging
  static uint32_t last = 0;
  if (bigMode || !batOn || !d || !d->live() || std::fabs(d->i) < .3f || millis() - last < 45) return;
  last = millis();
  const int k = picKind(*d);
  if (k > 4) return;
  const float pct = std::max(0.f, std::min(100.f, d->soc)), t = fmodf(millis() / 1900.f, 1.f);
  tft.startWrite();
  for (int i = 0; i < 4 && S_PBAR[k][i][2] > 0; i++) {
    const float *q = S_PBAR[k][i];
    float x0 = q[0] + 480 - S_PW, len = (q[2] - q[0]) * pct / 100, u = fmodf(t + i * .12f, 1.f), at = x0 + (len + 24) * (d->i > 0 ? u : 1 - u) - 12;
    for (int x = int(x0 + .5f); x <= int(x0 + len + .5f); x++) {
      float g = std::max(0.f, 1 - std::fabs(x - at) / 12);
      int y = int(q[1] + (q[3] - q[1]) * (x - x0) / (q[2] - q[0]) + .5f) + S_Y - 1;
      tft.fillRect(x, y, 1, 3, mix565(ledColor(d->soc), 0xFFFF, uint32_t(g * 28)));
    }
  }
  tft.endWrite();
}
// ----------------------------------------------------------- EV HOME ----
uint32_t regenUntil = 0;
float regenKw = 0;
static float evShown = 0, evPeak = 3000, evTarget = 0;
static bool evOn = false;
static void evMeter(float p) {
  const int cx = 150, cy = 214, r1 = 126, r0 = 108;
  float z = 180 + 180 * .2f;
  tft.fillArc(cx, cy, r0, r1, 180, 360, C_LINE);
  if (p > 1) tft.fillArc(cx, cy, r0, r1, z, z + (360 - z) * std::min(1.f, p / evPeak), C_WARN);
  else if (p < -1) tft.fillArc(cx, cy, r0, r1, z - (z - 180) * std::min(1.f, -p / (evPeak * .3f)), z, C_GOOD);
  LGFX_Sprite t(&tft);
  t.setColorDepth(16);
  if (!t.createSprite(146, 70)) return;
  t.fillSprite(C_BG);
  t.setTextDatum(textdatum_t::middle_center);
  t.setFont(F_B36);
  t.setTextColor(p < -1 ? C_GOOD : C_TEXT, C_BG);
  ds(t, fmt(p / 1000.f, 1), 73, 30);
  t.setFont(F_R15);
  t.setTextColor(C_MUTED, C_BG);
  ds(t, p < -1 ? T("kW regen", "kW ชาร์จคืน") : "kW", 73, 58);
  t.pushSprite(cx - 73, cy - 76);
  t.deleteSprite();
}
static void evHome(const DevSum &d, bool force) {
  bool ok = d.live();
  evTarget = ok ? -d.p : 0;
  evPeak = std::max(evPeak, std::fabs(evTarget));
  if (force) {
    clearContent();
    evShown = 0;
    evMeter(0);
    tft.setFont(F_R15);
    tft.setTextDatum(textdatum_t::middle_center);
    tft.setTextColor(C_MUTED, C_BG);
    ds(tft, T("REGEN", "คืนไฟ"), 30, 226);
    ds(tft, String(int(evPeak / 1000 + .5f)) + " kW", 268, 226);
  }
  float rk = (ok && d.whkm > 0 && !std::isnan(d.cap)) ? d.cap * d.v / d.whkm : -1;
  bool low = rk >= 0 && d.rangeAlarm && rk < d.rangeAlarm;
  int soc = ok ? int(d.soc + .5f) : 0;
  strips(302, 46, 170, 186, [&](LGFX_Sprite &b, int o) {
    b.fillRoundRect(0, o, 170, 186, 16, C_CARD);
    b.drawRoundRect(0, o, 170, 186, 16, C_LINE);
    b.setFont(F_R15);
    b.setTextDatum(textdatum_t::top_left);
    b.setTextColor(C_MUTED, C_CARD);
    ds(b, T("Range left", "วิ่งได้อีก"), 12, 10 + o);
    b.setFont(F_B36);
    b.setTextColor(low ? C_WARN : C_TEXT, C_CARD);
    ds(b, rk < 0 ? String("--") : String(int(rk + .5f)), 12, 32 + o);
    b.setFont(F_R15);
    b.setTextColor(C_MUTED, C_CARD);
    ds(b, rk < 0 ? (d.whkm ? T("km (no capacity)", "กม. (ไม่ทราบความจุ)") : T("set Wh/km on web", "ตั้ง Wh/km ในเว็บ")) : (d.whkm ? String(T("km  ", "กม.  ")) + d.whkm + " Wh/km" : String("km")), 12, 76 + o);
    ds(b, String(T("SOC ", "แบต ")) + (ok ? String(soc) + "%" : String("--")), 12, 100 + o);
    b.fillRoundRect(12, 124 + o, 146, 6, 3, C_LINE);
    if (soc > 0) b.fillRoundRect(12, 124 + o, 146 * std::min(soc, 100) / 100, 6, 3, socColor(d.soc));
    ds(b, T("Voltage", "แรงดัน"), 12, 140 + o);
    b.setFont(F_B19);
    b.setTextColor(C_TEXT, C_CARD);
    ds(b, ok ? fmt(d.v, 1) + " V" : String("--"), 12, 158 + o);
  }, 62);
  LGFX_Sprite st(&tft);
  st.setColorDepth(16);
  if (!st.createSprite(464, 40)) return;
  st.fillSprite(C_BG);
  st.fillRoundRect(0, 0, 464, 40, 14, C_CARD);
  st.drawRoundRect(0, 0, 464, 40, 14, C_LINE);
  st.setFont(F_R15);
  st.setTextDatum(textdatum_t::middle_left);
  st.setTextColor(C_TEXT, C_CARD);
  ds(st, ok ? d.name + "  " + fmt(d.t1, 0) + "\xC2\xB0" "C  " + fmt(d.i, 1) + " A" : d.name + "  " + devState(d), 12, 20);
  pill(st, 296, 7, T("CHG", "ชาร์จ"), ok && d.chg, 78);
  pill(st, 378, 7, T("DSG", "จ่าย"), ok && d.dsg, 76);
  st.pushSprite(8, 236);
  st.deleteSprite();
  static uint32_t lastDrive = 0;
  if (ok && d.i < -1) lastDrive = millis();
  if (ok && d.i > .5f && millis() - lastDrive < 8000) { regenUntil = millis() + 1500; regenKw = d.p / 1000; }
}
static void evTick() {
  static uint32_t last = 0;
  if (!evOn || millis() - last < 60) return;
  last = millis();
  float n = evShown + (evTarget - evShown) * .35f;
  if (std::fabs(n - evShown) < 5) return;
  evShown = n;
  evMeter(evShown);
}
static void pageWipe(int dir) {
  for (int k = 1; k <= 4; k++) {
    int x = dir > 0 ? 480 - k * 120 : (k - 1) * 120;
    tft.fillRect(x, 41, 120, TAB_Y - 41, C_BG);
    tft.fillRect(dir > 0 ? x : x + 117, 41, 3, TAB_Y - 41, C_ACCENT);
    vTaskDelay(pdMS_TO_TICKS(16));
  }
  clearContent();
}
static void alarmFlash() {
  tft.setFont(F_S15);
  int w = std::min(270, int(tw(tft, alarmText)) + 26);
  for (int k = 0; k <= 4; k++) {
    int y = -28 + k * 9;
    tft.fillRect(10, 0, w, 40, C_BG);
    tft.fillRoundRect(10, y, w, 26, 13, C_BAD);
    tft.setTextColor(onCol(C_BAD), C_BAD);
    tft.setTextDatum(textdatum_t::middle_left);
    ds(tft, alarmText, 23, y + 14);
    vTaskDelay(pdMS_TO_TICKS(20));
  }
  for (int i = 0; i < 6; i++) {
    uint16_t c = i % 2 ? C_BG : C_BAD;
    for (int k = 0; k < 4; k++) tft.drawRect(k, k, 480 - 2 * k, 320 - 2 * k, c);
    vTaskDelay(pdMS_TO_TICKS(110));
  }
}
static void noFocus(const Model &m) {
  clearContent();
  label(16, 90, m.paired ? T("Pick a device on the All tab.", "เลือกอุปกรณ์ที่หน้า ทั้งหมด") : T("Pair this screen first (All tab).", "จับคู่จอนี้ก่อน ที่หน้า ทั้งหมด"), C_TEXT);
}
// ---- HOME of an inverter: the studio scene (sun, inverters, house, battery bank, grid meter)
static const DevSum *homeBank(const Model &m, float v, float soc) { // the battery behind the inverter: the biggest live board on the same voltage
  const DevSum *b = nullptr;
  for (auto &d : m.devs)
    if (!d.inv && d.live() && d.pf != 1 && d.pf != 2 && d.v > 40 && d.v < 62 && (std::isnan(v) || v < 40 || std::fabs(d.v - v) < 2) && (std::isnan(soc) || std::fabs(d.soc - soc) < 30) && (!b || (std::isnan(b->cap) ? 0 : b->cap) < (std::isnan(d.cap) ? 0 : d.cap))) b = &d;
  return b;
}
static String etaText(const DevSum &d) { // "Full in ..." / "Lasts ..."
  if (std::isnan(d.cap) || std::isnan(d.i)) return "";
  if (d.i > .3f && d.soc > 3 && d.soc < 99.5f) return String(T("Full in ", "เต็มใน ")) + hm((d.cap / (d.soc / 100) - d.cap) / d.i);
  if (d.i < -.3f && d.cap / -d.i >= 100) return T("Lasts over 4 days", "ใช้ได้อีกเกิน 4 วัน");
  if (d.i < -.3f) return String(T("Lasts ", "ใช้ได้อีก ")) + hm(d.cap / -d.i);
  return "";
}
static void invHome(const Model &m, const DevSum &d, bool force) {
  static String artKey, txtKey, liveKey;
  if (force) artKey = txtKey = liveKey = "";
  const bool ok = d.live() || (d.online() && !std::isnan(d.pload));
  auto val = [&](float v) { return ok && !std::isnan(v) ? v : 0.f; };
  const float pv = val(d.ppv), ld = val(d.pload), gr = val(d.pgrid), bt = val(d.p);
  const DevSum *bank = homeBank(m, d.v, d.soc);
  SC.ni = d.par > 1 ? 2 : 1;
  SC.nb = bank ? std::max(1, std::min(4, bank->bank)) : 2;
  SC.dark = pv <= 30;
  SC.soc = ok ? d.soc : NAN;
  const float w[5] = {pv, pv, ld, bt, gr};
  for (int i = 0; i < 5; i++) { SC.w[i] = w[i]; SC.on[i] = std::fabs(w[i]) > 10; SC.rev[i] = i > 2 && w[i] < 0; }
  for (int i = 0; i < 2; i++) {
    float u = m.f.mem > 1 ? (pv > 30 ? m.f.mpv[i] : m.f.mld[i]) : (pv > 30 ? pv : ld) / SC.ni;
    SC.inv[i] = ok ? u : NAN;
  }
  SC.title = !ok ? devState(d) : bt < -10 ? T("Battery feeds the home", "แบตจ่ายไฟให้บ้าน") : bt > 10 && pv > 10 ? T("Charging from the sun", "กำลังชาร์จจากแดด")
             : pv > 10 ? T("Home runs on solar", "บ้านใช้ไฟโซลาร์") : bt > 10 ? T("Charging from the grid", "ชาร์จจากการไฟฟ้า")
             : gr > 10 ? T("Home runs on the grid", "ใช้ไฟจากการไฟฟ้า") : T("System ready", "ระบบพร้อมใช้งาน");
  if (gr > 10 && gr > -bt && bt < -10) SC.title = T("Home runs on the grid", "ใช้ไฟจากการไฟฟ้า");
  SC.eta = ok && bank && std::fabs(bt) > 50 && bank->i * bt > 0 ? etaText(*bank) : String("");
  if (!SC.eta.length()) SC.eta = !ok ? String("") : bank && !std::isnan(bank->cap) ? String(T("Left ", "เหลือ ")) + fmt(bank->cap * bank->v / 1000, 1) + " kWh" : fmt(d.v, 1) + " V";
  SC.label[0] = T("Solar", "โซลาร์");
  SC.label[1] = bt < -10 ? T("Batt out", "แบตจ่าย") : bt > 10 ? T("Batt in", "เข้าแบต") : T("Battery", "แบตเตอรี่");
  SC.label[2] = T("Home", "บ้านใช้");
  SC.label[3] = gr < -10 ? T("Sell", "ขายไฟ") : T("Grid", "ซื้อไฟ");
  const float q[4] = {pv, bt, ld, gr};
  for (int i = 0; i < 4; i++) { SC.value[i] = watts(ok ? std::fabs(q[i]) : NAN, SC.unit[i]); if (SC.unit[i] == "kW" && std::fabs(q[i]) < 9950) SC.value[i] = fmt(std::fabs(q[i]) / 1000, 1); }
  SC.hi = pv > 10 ? 0 : bt < -10 ? 1 : -1;
  String ak = String(B(nightNow)) + SC.ni + SC.nb + B(SC.dark) + B(SC.on[0]) + B(SC.on[2]) + B(SC.on[3]) + B(SC.on[4]);
  String tk = String(B(nightNow)) + B(SC.dark) + SC.title + SC.eta + fmt(SC.soc, 0) + SC.hi;
  for (int i = 0; i < 4; i++) tk += SC.label[i] + SC.value[i] + SC.unit[i];
  String lk = ak + fmt(SC.inv[0] / 100, 0) + fmt(SC.inv[1] / 100, 0) + fmt(SC.soc, 0) + B(SC.rev[4]);
  if (tk != txtKey) { txtKey = tk; sceneText(); }
  if (ak != artKey) { artKey = ak; sceneArt(); }
  if (lk != liveKey) { liveKey = lk; sceneLive(); }
}
static void homePage(const Model &m, bool force) {
  const DevSum *dp = focusDev(m);
  String key = dp ? dp->id + dp->age / 10 + fmt(dp->soc, 0) + fmt(dp->v, 2) + fmt(dp->i, 1) + fmt(dp->t1, 0) + fmt(dp->mos, 0) +
                        fmt(dp->cap, 1) + B(dp->chg) + B(dp->dsg) + m.f.n + fmt(dp->cmin, 3) + fmt(dp->cmax, 3) + fmt(dp->ppv, 0) + fmt(dp->pload, 0) + fmt(dp->pgrid, 0) + fmt(dp->p, 0)
                  : String("none") + B(m.paired);
  key += fmt(m.ein, 2) + fmt(m.eout, 2) + String(m.h.at) + B(bigMode);
  if (!force && key == homeKey) return;
  homeKey = key;
  sceneOn = batOn = false;
  if (!dp) { evOn = false; noFocus(m); return; }
  const DevSum &d = *dp;
  if (bigMode) { evOn = false; bigHome(d); return; }
  static String shown; // what the page shows now: a change of device redraws all of it
  if (shown != d.id) force = true;
  shown = d.id;
  if (d.inv) { evOn = false; invHome(m, d, force); sceneOn = true; return; }
  static String evFor;
  if (d.pf == 1 || d.pf == 2) { // motorbike / car profile
    bool f = force || !evOn || evFor != d.id;
    evOn = true;
    evFor = d.id;
    evHome(d, f);
    return;
  }
  if (evOn) { evOn = false; force = true; clearContent(); }
  const bool ok = d.live(), chg = ok && d.i > .3f, dsg = ok && d.i < -.3f;
  const int k = picKind(d), px = 480 - S_PW;
  if (force) {
    clearContent();
    picDraw(tft, S_P[nightNow ? 0 : 1][k], px, S_Y, S_PW);
  }
  for (int i = 0; i < 4 && S_PBAR[k][i][2] > 0; i++) { const float *q = S_PBAR[k][i]; ledBar(tft, q[0] + px, q[1] + S_Y, q[2] + px, q[3] + S_Y, ok ? d.soc : 0, 3); }
  strips(8, 42, 206, 172, [&](LGFX_Sprite &n, int o) {
    n.setTextDatum(textdatum_t::middle_left);
    n.setFont(F_R15);
    n.setTextColor(!ok ? C_WARN : C_TEXT, C_BG);
    ds(n, devState(d), 5, 14 + o);
    n.setFont(F_B84);
    n.setTextColor(C_TEXT, C_BG);
    String sv = ok ? String(int(d.soc + .5f)) : String("--");
    ds(n, sv, 2, 58 + o);
    int nw = tw(n, sv);
    n.setFont(F_B27);
    n.setTextColor(C_MUTED, C_BG);
    ds(n, "%", 6 + nw, 77 + o);
    n.setFont(F_S12);
    String l1 = ok ? etaText(d) : d.online() ? String(T("Connect a BMS", "ต่อ BMS ที่บอร์ดก่อน")) : String("");
    if (ok && !l1.length()) l1 = m.f.n ? String(m.f.n) + T("S pack, standby", " เซลล์ พักอยู่") : String(T("Standby", "พักอยู่"));
    n.setTextColor(C_TEXT, C_BG);
    ds(n, l1, 5, 103 + o);
    n.setTextColor(C_MUTED, C_BG);
    if (ok && !std::isnan(d.cap)) ds(n, String(T("Left ", "เหลือ ")) + fmt(d.cap, 0) + " Ah  " + fmt(d.cap * d.v / 1000, 1) + " kWh", 5, 121 + o);
    if (ok) {
      ds(n, String(T("Today +", "วันนี้ +")) + fmt(m.ein, 1) + " / -" + fmt(m.eout, 1) + " kWh", 5, 139 + o);
      for (int i = 0; i < 2; i++) { // charge / discharge switch state
        bool on = i ? d.dsg : d.chg;
        int x = i ? 82 : 9;
        n.fillCircle(x, 158 + o, 4, on ? C_GOOD : C_BAD);
        n.setTextColor(on ? C_TEXT : C_MUTED, C_BG);
        ds(n, i ? T("Discharge", "จ่ายไฟ") : T("Charge", "ชาร์จ"), x + 9, 158 + o);
      }
    }
  }, 43); // small pieces: the CYD has no room for one big block next to a TLS connection
  batOn = ok;
  String dmv = ok && !std::isnan(d.cmax) && !std::isnan(d.cmin) ? String(int((d.cmax - d.cmin) * 1000 + .5f)) : String("--"), pu, pw = watts(ok ? d.p : NAN, pu);
  if (ok && d.p < 0) pw = "-" + pw;
  const int w = 74, h = 56, y = 217;
  auto X = [](int i) { return 8 + i * 78; };
  tile(X(0), y, w, h, T("Voltage", "แรงดัน"), ok ? fmt(d.v, 2) : "--", "V", 0);
  tile(X(1), y, w, h, T("Current", "กระแส"), ok ? fmt(d.i, 1) : "--", "A", 0);
  tile(X(2), y, w, h, T("Power", "กำลังไฟ"), pw, pu.c_str(), 0);
  tile(X(3), y, w, h, T("Temp", "อุณหภูมิ"), ok ? fmt(d.t1, 0) : "--", "\xC2\xB0" "C", 0);
  tile(X(4), y, w, h, T("Cell diff", "เซลล์ต่าง"), dmv, "mV", 0);
  tile(X(5), y, w, h, "MOS", ok ? fmt(d.mos, 0) : "--", "\xC2\xB0" "C", 0);
}

// -------------------------------------------------------- CELLS page ----
static String cellsKey;
static int packSel = -1; // RS485 bank: address of the pack shown on CELLS
static Btn packBtn(int k, int np) { int w = 462 / np; return {9 + k * w, 46, w - 4, 34}; }
static void cellsPage(const Model &m, bool force) {
  const DevSum *dp = focusDev(m);
  const auto &PK = m.f.packs;
  int np = std::min<int>(PK.size(), 8), ps = -1;
  if (np) {
    for (int k = 0; k < np; k++) if (PK[k].a == packSel) ps = k;
    if (ps < 0) { ps = 0; packSel = PK[0].a; }
  }
  const float *cells = np ? PK[ps].cells : m.f.cells;
  int n = dp && dp->live() ? (np ? PK[ps].n : m.f.n) : 0;
  String key = String(dp ? dp->id : "") + n + "p" + packSel;
  for (int k = 0; k < np; k++) key += int(PK[k].soc);
  for (int i = 0; i < n; i++) key += fmt(cells[i], 3);
  if (!force && key == cellsKey) return;
  cellsKey = key;
  clearContent();
  if (!dp) { noFocus(m); return; }
  if (np) { // pack selector: "#a 52%"
    for (int k = 0; k < np; k++) {
      Btn b = packBtn(k, np);
      bool sel = k == ps, stale = PK[k].age > 90;
      String t = (np <= 4 ? PK[k].tag() : PK[k].tagS()) + (np <= 6 ? " " : "") + (std::isnan(PK[k].soc) ? String("--") : String(int(PK[k].soc + .5f)) + "%");
      button(b, t, sel, 0, np > 6 ? F_R15 : nullptr, !stale);
      if (!sel) tft.fillRoundRect(b.x + 6, b.y + b.h - 5, std::max(2, int((b.w - 12) * std::max(0.f, std::min(100.f, std::isnan(PK[k].soc) ? 0.f : PK[k].soc)) / 100)), 3, 1, socColor(PK[k].soc));
    }
  }
  if (!n) { label(16, np ? 120 : 90, dp->inv ? T("An inverter has no cells.", "อินเวอร์เตอร์ไม่มีข้อมูลเซลล์") : T("No cell data: the battery is offline or has no BMS.", "ไม่มีข้อมูลเซลล์ แบตออฟไลน์หรือยังไม่ต่อ BMS"), C_TEXT);
    if (dp->inv) label(16, 116, T("Pick a battery with the arrows at the top.", "กดลูกศรด้านบนเพื่อเลือกแบตเตอรี่"));
    return; }
  float mn = 9, mx = 0;
  int imn = 0, imx = 0;
  for (int i = 0; i < n; i++) {
    if (cells[i] < mn) mn = cells[i], imn = i;
    if (cells[i] > mx) mx = cells[i], imx = i;
  }
  bool dense = n > 24 || (np && n > 16);
  int cols = n <= 8 && !np ? 2 : 4, rows = (n + cols - 1) / cols;
  int gap = dense ? 3 : 4, gridH = np ? (dense ? 166 : 140) : dense ? 204 : 178, gy = np ? 86 : 46;
  int cw = 462 / cols - 6, ch = std::min(44, gridH / rows - gap), barH = ch < 28 ? 3 : 6;
  bool roomy = ch >= 38; // name + value on one line, bar under it
  float lo = mx < 3.7f ? 2.5f : 2.8f, hi = mx < 3.7f ? 3.65f : 4.25f;
  LGFX_Sprite c(&tft);
  c.setColorDepth(16);
  if (!c.createSprite(cw, ch)) return;
  for (int fr = force ? 1 : 6; fr <= 6; fr++) // bars grow one after another when the page opens
  for (int i = 0; i < n; i++) {
    float v = cells[i];
    float grow = std::min(1.f, std::max(0.f, fr / 6.f * 1.5f - i * .5f / n));
    c.fillSprite(C_BG);
    c.fillRoundRect(0, 0, cw, ch, 10, C_CARD);
    float f = std::max(0.f, std::min(1.f, (v - lo) / (hi - lo))) * grow;
    uint16_t bc = i == imx ? C_BAD : i == imn ? C_BLUE : C_ACCENT;
    char num[4];
    snprintf(num, sizeof num, "%02d", i + 1);
    if (roomy) {
      c.fillRoundRect(10, ch - 13, cw - 20, barH, 3, C_LINE);
      if (f > 0) c.fillRoundRect(10, ch - 13, std::max(barH, int((cw - 20) * f)), barH, 3, bc);
      c.setFont(F_S12);
      c.setTextDatum(textdatum_t::middle_left);
      c.setTextColor(C_MUTED, C_CARD);
      ds(c, num, 10, 15);
      c.setFont(F_B19);
      c.setTextDatum(textdatum_t::middle_right);
      c.setTextColor(i == imx ? C_BAD : i == imn ? C_BLUE : C_TEXT, C_CARD);
      ds(c, fmt(v, 3), cw - 10, 15);
    } else {
      c.setFont(F_R15);
      c.setTextDatum(textdatum_t::middle_left);
      c.setTextColor(C_MUTED, C_CARD);
      ds(c, num, 8, ch / 2 - (barH > 3 ? 2 : 1));
      c.setTextDatum(textdatum_t::middle_right);
      c.setTextColor(i == imx ? C_BAD : i == imn ? C_BLUE : C_TEXT, C_CARD);
      ds(c, fmt(v, 3), cw - 8, ch / 2 - (barH > 3 ? 2 : 1));
      const int bh = barH > 3 ? 4 : 3;
      c.fillRoundRect(10, ch - bh - 2, cw - 20, bh, 1, C_LINE);
      if (f > 0) c.fillRoundRect(10, ch - bh - 2, int((cw - 20) * f), bh, 1, bc);
    }
    c.pushSprite(12 + (i % cols) * (cw + 6), gy + (i / cols) * (ch + gap));
  }
  c.deleteSprite();
  int sh = dense ? 24 : 42, sy = dense ? 252 : 230;
  tft.fillRoundRect(9, sy + 2, 462, sh, dense ? 10 : 14, C_SH);
  tft.fillRoundRect(9, sy, 462, sh, dense ? 10 : 14, C_CARD);
  tft.setFont(F_R15);
  tft.setTextDatum(textdatum_t::middle_left);
  tft.setTextColor(C_TEXT, C_CARD);
  if (np) {
    const auto &k = PK[ps];
    ds(tft, k.tag() + "  " + fmt(k.v, 2) + "V " + fmt(k.i, 1) +
                       "A  " + fmt(k.t, 0) + "\xC2\xB0" "C  " + T(k.chg ? "CHG on " : "CHG off ", k.chg ? "ชาร์จเปิด " : "ชาร์จปิด ") + T(k.dsg ? "DSG on" : "DSG off", k.dsg ? "จ่ายเปิด" : "จ่ายปิด") + "  \xCE\x94" +
                       int((mx - mn) * 1000 + .5f) + "mV",
                   21, sy + sh / 2);
    return;
  }
  ds(tft, String(T("Lowest ", "ต่ำสุด ")) + fmt(mn, 3) + " (#" + (imn + 1) + T(")   Highest ", ")   สูงสุด ") + fmt(mx, 3) + " (#" + (imx + 1) +
                     T(")   Diff ", ")   ต่างกัน ") + int((mx - mn) * 1000 + .5f) + " mV",
                 21, sy + sh / 2);
}

// -------------------------------------------------------- GRAPH page ----
static int gMetric = 0, gRange = 1;
static const int G_HOURS[3] = {6, 24, 168};
static const char *gRangeName(int i) { return i == 0 ? T("6 h", "6 ชม.") : i == 1 ? T("24 h", "24 ชม.") : T("7 d", "7 วัน"); }
static const char *gName(int i) {
  static const char *const E[5] = {"SOC", "Volt", "Amp", "Watt", "Temp"}, *const H[5] = {"แบต %", "แรงดัน", "กระแส", "กำลังไฟ", "อุณหภูมิ"};
  return T(E[i], H[i]);
}
static const char *const G_UNITS[5] = {"%", "V", "A", "W", "\xC2\xB0" "C"};
static Btn gBtn(int i) { return {8 + i * 77, 46, 73, 34}; }
static const Btn G_RANGE_B = {398, 46, 74, 34};
static String graphKey;
static void graphPage(const Model &m, bool force) {
  const DevSum *dp = focusDev(m);
  if (dp && (m.h.id != dp->id || m.h.hours != G_HOURS[gRange] || millis() - m.h.at > 120000) && !m.h.loading) {
    Lock l;
    if (!histWanted) {
      histWanted = true;
      histWantId = dp->id;
      histWantHours = G_HOURS[gRange];
      M.h.loading = true;
    }
  }
  String key = String(dp ? dp->id : "") + gMetric + gRange + m.h.at + B(m.h.loading) + m.h.id + m.h.hours;
  if (!force && key == graphKey) return;
  graphKey = key;
  clearContent();
  if (!dp) { noFocus(m); return; }
  for (int i = 0; i < 5; i++) button(gBtn(i), gName(i), gMetric == i, 0, F_S12);
  button(G_RANGE_B, gRangeName(gRange), false, 0, F_S12);
  const std::vector<float> *pv[5] = {&m.h.soc, &m.h.v, &m.h.i, &m.h.p, &m.h.tp};
  const std::vector<float> &v = *pv[gMetric];
  tft.fillRoundRect(8, 88, 464, 184, 14, C_SH);
  tft.fillRoundRect(8, 86, 464, 184, 14, C_CARD);
  tft.setFont(F_R15);
  tft.setTextDatum(textdatum_t::middle_left);
  tft.setTextColor(C_MUTED, C_CARD);
  bool fresh = m.h.id == dp->id && m.h.hours == G_HOURS[gRange];
  if (!fresh || (m.h.loading && v.empty())) { ds(tft, T("Loading history...", "กำลังโหลดประวัติ..."), 22, 150); return; }
  if (m.h.err.length() && v.empty()) { ds(tft, m.h.err, 22, 150); return; }
  float lo = 1e9, hi = -1e9, last = NAN;
  int cnt = 0;
  for (float x : v)
    if (!std::isnan(x)) { lo = std::min(lo, x); hi = std::max(hi, x); last = x; cnt++; }
  if (cnt < 2) { ds(tft, T("Not enough history yet (1 point per minute while live)", "ประวัติยังไม่พอ (เก็บนาทีละ 1 จุดเมื่อออนไลน์)"), 22, 150); return; }
  if (gMetric == 0) { lo = 0; hi = 100; }
  if (hi - lo < 1e-3f) { hi += 1; lo -= 1; }
  float pad = (hi - lo) * 0.08f;
  if (gMetric) { lo -= pad; hi += pad; }
  int dec = gMetric == 1 ? 2 : gMetric == 2 || gMetric == 4 ? 1 : 0;
  tft.setTextColor(C_TEXT, C_CARD);
  ds(tft, String(gName(gMetric)) + T("  now ", "  ตอนนี้ ") + fmt(last, dec) + " " + G_UNITS[gMetric], 20, 100);
  const int px = 58, py = 120, pw = 400, ph = 126;
  tft.setTextDatum(textdatum_t::middle_right);
  tft.setTextColor(C_MUTED, C_CARD);
  for (int k = 0; k <= 2; k++) {
    int y = py + ph * k / 2;
    tft.drawFastHLine(px, y, pw, C_LINE);
    ds(tft, fmt(hi - (hi - lo) * k / 2, dec > 1 ? 1 : dec), px - 6, y);
  }
  // time axis: buckets end "now"
  int n = v.size();
  long b = m.h.bucket > 0 ? m.h.bucket : 60;
  float spanH = G_HOURS[gRange];
  auto X = [&](int i) { return px + int(pw - (float)(n - 1 - i) * b / 3600.f / spanH * pw); };
  if (lo < 0 && hi > 0 && gMetric >= 2) {
    int y0 = py + int(ph * (hi / (hi - lo)));
    tft.drawFastHLine(px, y0, pw, C_MUTED);
  }
  int lx = -1, ly = -1;
  int base = py + ph;
  if (lo < 0 && hi > 0) base = py + int(ph * (hi / (hi - lo)));
  for (int i = 0; i < n; i++) { // soft area under the line
    if (std::isnan(v[i])) { lx = -1; continue; }
    int x = X(i), y = py + int(ph * (hi - v[i]) / (hi - lo));
    if (x < px) { lx = -1; continue; }
    if (lx >= 0) { tft.fillTriangle(lx, ly, x, y, x, base, C_FILL); tft.fillTriangle(lx, ly, lx, base, x, base, C_FILL); }
    lx = x;
    ly = y;
  }
  lx = -1;
  for (int i = 0; i < n; i++) {
    if (std::isnan(v[i])) { lx = -1; continue; }
    int x = X(i), y = py + int(ph * (hi - v[i]) / (hi - lo));
    if (x < px) { lx = -1; continue; }
    if (lx >= 0) {
      uint16_t lc = nightNow ? C_ACCENT : tft.color565(214, 150, 0);
      tft.drawLine(lx, ly, x, y, lc);
      tft.drawLine(lx, ly + 1, x, y + 1, lc);
    }
    lx = x;
    ly = y;
  }
  if (lx >= 0) { tft.fillCircle(lx, ly, 5, C_ACCENT); tft.fillCircle(lx, ly, 2, C_CARD); }
  tft.setTextColor(C_MUTED, C_CARD);
  tft.setFont(F_S12);
  const char *ticks[3][3] = {{"-6h", "-3h", ""}, {"-24h", "-12h", ""}, {"-7d", "-3.5d", ""}}, *const thTicks[3][3] = {{"-6 ชม.", "-3 ชม.", ""}, {"-24 ชม.", "-12 ชม.", ""}, {"-7 วัน", "-3.5 วัน", ""}};
  for (int k = 0; k < 3; k++) {
    tft.setTextDatum(k == 0 ? textdatum_t::top_left : k == 1 ? textdatum_t::top_center : textdatum_t::top_right);
    ds(tft, k == 2 ? T("now", "ตอนนี้") : T(ticks[gRange][k], thTicks[gRange][k]), px + pw * k / 2, py + ph + 3);
  }
  tft.setFont(F_R15);
  tft.setTextDatum(textdatum_t::middle_right);
  ds(tft, String(T("min ", "ต่ำสุด ")) + fmt(gMetric ? lo + pad : lo, dec) + T("  max ", "  สูงสุด ") + fmt(gMetric ? hi - pad : hi, dec), 460, 100);
}

// ------------------------------------------------------ CONTROL page ----
static int ctlSub = 0; // 0 MOS, 1 PARAMS, 2 LED, 3 BOARD
static const char *ctlSubName(int i) { return i == 0 ? T("Switches", "สวิตช์") : i == 1 ? T("Settings", "ค่า BMS") : i == 2 ? "LED" : T("Board", "บอร์ด"); }
static Btn subBtn(int i) { return {8 + i * 117, 46, 113, 34}; }
static const Btn STATUS_AREA = {196, 240, 276, 34};
static String ctlKey;
// parameters
static const int PROWS = 4;
static int pPage = 0;
static float pend[bset::MAX_N];
static bool pendSet[bset::MAX_N];
// one parameter view for JK (bms_params.h) and ANT / JBD (bms_settings.h)
struct PInfo { const char *name, *unit; float step, min, max; uint8_t dec; };
static int pCount(const Focus &f) {
  if (f.fam == 1) return bmsw::JK_PARAM_COUNT;
  int n;
  bset::table(f.fam, n);
  return n;
}
static int pRows = PROWS, pY0 = 88; // a bank adds a row of pack buttons above
static bool bankUi = false;
static int pPages(const Focus &f) { return std::max(1, (pCount(f) + pRows - 1) / pRows); }
// names of the JK settings in Thai (same words as the website); ANT / JBD keep the names of their own apps
static const char *const JK_TH[] = {"แรงดันเซลล์สูงสุด", "คืนค่าแรงดันสูง", "แรงดันเซลล์ต่ำสุด", "คืนค่าแรงดันต่ำ", "แรงดันตัดระบบ", "เริ่มบาลานซ์ที่",
                                    "บาลานซ์เมื่อต่าง", "กระแสบาลานซ์", "กระแสชาร์จสูงสุด", "กระแสจ่ายสูงสุด", "ร้อนสุดตอนชาร์จ", "ร้อนสุดตอนจ่าย",
                                    "เย็นสุดตอนชาร์จ", "MOS ร้อนสุด", "ความจุแบต"};
static_assert(sizeof JK_TH / sizeof JK_TH[0] == bmsw::JK_PARAM_COUNT, "one Thai name per JK setting");
static PInfo pInfo(const Focus &f, int i) {
  if (f.fam == 1) { const auto &p = bmsw::JK_PARAMS[i]; return {T(p.name, JK_TH[i]), p.unit, p.step, p.min, p.max, p.decimals}; }
  int n;
  const bset::Def &p = bset::table(f.fam, n)[i];
  return {p.name, p.unit, p.step, p.min, p.max, p.dec};
}
static bool pReady(const Focus &f) { return f.fam == 1 ? f.jkValid : (f.fam == 2 || f.fam == 3) && f.pvHave; }
static bool pHas(const Focus &f, int i) { return f.fam == 1 || (f.pvHave >> i & 1); }
static float pVal(const Focus &f, int i) { return f.fam == 1 ? f.jk[i] : f.pv[i]; }
static Btn pMinus(int r) { return {282, pY0 + r * 38, 52, 34}; }
static Btn pPlus(int r) { return {338, pY0 + r * 38, 52, 34}; }
static Btn pSet(int r) { return {394, pY0 + r * 38, 78, 34}; }
static const Btn PP_PREV = {8, 240, 56, 34}, PP_NEXT = {128, 240, 56, 34};
// MOS
static Btn mosBtn(int i) { return bankUi ? Btn{8 + i * 156, 122, 150, 62} : Btn{8 + i * 156, 92, 150, 78}; }
static Btn mRead() { return bankUi ? Btn{8, 192, 130, 40} : Btn{8, 180, 150, 44}; }
// RS485 bank: one button per pack (shared selection with CELLS)
static Btn pkBtn(int k, int np) { int w = 464 / np; return {8 + k * w, 84, w - 4, 30}; }
static const Btn D_MATCH = {8, 88, 160, 38}, D_CLEAR = {172, 88, 100, 38};
// LED
static const Btn L_ON = {8, 88, 120, 40}, L_MINUS = {296, 88, 52, 40}, L_PLUS = {420, 88, 52, 40};
static Btn lMode(int i) { return {8 + i * 117, 134, 113, 38}; }
static Btn lColor(int i) { return {10 + i * 58, 180, 50, 50}; }
static const char *ledMode(int i) { return i == 0 ? T("Rainbow", "สายรุ้ง") : i == 1 ? T("Solid", "สีเดียว") : i == 2 ? T("Breathe", "หายใจ") : T("Status", "ตามสถานะ"); }
static const uint8_t LED_PAL[8][3] = {{255, 0, 0}, {255, 80, 0}, {255, 190, 0}, {0, 255, 40},
                                      {0, 220, 255}, {0, 50, 255}, {170, 0, 255}, {255, 255, 255}};
// BOARD
static const Btn D_SCAN = {8, 88, 112, 38}, D_AUTO = {124, 88, 112, 38}, D_DISC = {240, 88, 124, 38},
                 D_RST = {368, 88, 104, 38}, D_TX = {8, 132, 150, 34}, D_AP = {164, 132, 170, 34};
static Btn dRow(int i) { return {8, 172 + i * 33, 464, 30}; }
static int devPage = 0;

struct Confirm {
  bool active = false;
  String line1, line2, cmd, args, label;
  bool warn = false;
} dlg;
static const Btn C_CANCEL = {70, 196, 160, 46}, C_OK = {250, 196, 160, 46};
static void drawConfirm() {
  tft.fillRoundRect(40, 62, 400, 196, 18, C_CARD);
  tft.drawRoundRect(40, 62, 400, 196, 18, dlg.warn ? C_BAD : C_LINE);
  tft.setFont(F_B19);
  tft.setTextDatum(textdatum_t::middle_center);
  tft.setTextColor(C_TEXT, C_CARD);
  ds(tft, T("Send to battery?", "ส่งคำสั่งไปที่แบต?"), 240, 90);
  tft.setFont(F_R15);
  tft.setTextColor(C_TEXT, C_CARD);
  ds(tft, dlg.line1, 240, 130);
  tft.setTextColor(dlg.warn ? C_BAD : C_MUTED, C_CARD);
  ds(tft, dlg.line2, 240, 160);
  button(C_CANCEL, T("Cancel", "ยกเลิก"), false);
  button(C_OK, T("Send", "ส่ง"), true, dlg.warn ? C_BAD : C_ACCENT);
}
static void ask(const String &l1, const String &l2, const String &cmd, const String &args, const String &lbl, bool warn = false) {
  dlg = Confirm();
  dlg.active = true;
  dlg.line1 = l1;
  dlg.line2 = l2;
  dlg.cmd = cmd;
  dlg.args = args;
  dlg.label = lbl;
  dlg.warn = warn;
  drawConfirm();
}
static void sendCmd(const String &cmd, const String &args, const String &lbl) {
  Lock l;
  if (!focusId.length()) return;
  if (outQ.size() >= 6) { netToast = T("Too many commands waiting", "คำสั่งรอส่งเยอะเกินไป"); return; }
  outQ.push_back({focusId, cmd, args, lbl});
}
static String cmdLabel(const String &c) {
  if (c == "bms_switch") return T("MOSFET", "สวิตช์");
  if (c == "bms_param") return T("Parameter", "ค่า BMS");
  if (c == "led") return "LED";
  if (c == "bms_scan") return T("Scan", "ค้นหา");
  if (c == "bms_connect") return T("Connect", "เชื่อมต่อ");
  if (c == "bms_auto") return T("Auto connect", "ต่ออัตโนมัติ");
  if (c == "bms_disconnect") return T("Disconnect", "ตัดการต่อ");
  if (c == "bms_read") return T("Read BMS", "อ่านค่า BMS");
  if (c == "radio_max") return T("TX power", "กำลังส่ง");
  if (c == "wifi_ap") return T("Hotspot", "ฮอตสปอต");
  if (c == "restart") return T("Restart", "เริ่มใหม่");
  if (c == "bt_match") return T("Auto match", "จับคู่บลูทูธ");
  if (c == "bt_clear") return T("Clear matches", "ล้างการจับคู่");
  return c;
}
static void statusLine(const Model &m) {
  tft.fillRect(STATUS_AREA.x, STATUS_AREA.y, STATUS_AREA.w, STATUS_AREA.h, C_BG);
  if (m.f.cmds.empty()) return;
  const CmdInfo &c = m.f.cmds.front();
  uint16_t col = c.s == "done" ? C_GOOD : c.s == "error" || c.s == "expired" ? C_BAD : C_WARN;
  String st = c.s == "pending" ? String(T("waiting", "รอส่ง")) : c.s == "sent" ? String(T("received", "บอร์ดรับแล้ว")) : c.s == "done" ? String(T("done", "สำเร็จ")) : c.s == "error" ? String(T("error", "ผิดพลาด")) : c.s == "expired" ? String(T("expired", "หมดเวลา")) : c.s;
  String t = cmdLabel(c.c) + ": " + st + (c.r.length() && c.s != "done" ? " - " + c.r : String(""));
  tft.setFont(F_R15);
  tft.setTextDatum(textdatum_t::middle_right);
  tft.setTextColor(col, C_BG);
  fitW(tft, t, STATUS_AREA.w);
  ds(tft, t, STATUS_AREA.x + STATUS_AREA.w, STATUS_AREA.y + STATUS_AREA.h / 2);
}
static String fmtParam(const Focus &f, int i, float v) { PInfo p = pInfo(f, i); return fmt(v, p.dec) + " " + p.unit; }
// the selected pack of a bank seen as one battery (settings, switches)
static int bankIdx(const Focus &f) {
  int np = std::min<int>(f.packs.size(), 8);
  for (int k = 0; k < np; k++) if (f.packs[k].a == packSel) return k;
  if (np) packSel = f.packs[0].a;
  return 0;
}
static Focus packView(const Focus &f, int k) {
  Focus v = f;
  const PackSum &p = f.packs[k];
  v.fam = 1;
  v.jkValid = p.jkValid;
  for (int i = 0; i < bmsw::JK_PARAM_COUNT; i++) v.jk[i] = p.jk[i];
  for (int i = 0; i < 3; i++) v.sw[i] = p.sw[i];
  if (!p.jkValid) { v.sw[0] = p.chg; v.sw[1] = p.dsg; }
  return v;
}
static bool packWritable(const Focus &f, int k) { return f.busm != 1 || f.packs[k].bt; }
static void packRow(const Focus &f, int ps) {
  int np = std::min<int>(f.packs.size(), 8);
  for (int k = 0; k < np; k++) {
    Btn b = pkBtn(k, np);
    const PackSum &p = f.packs[k];
    String t = (np <= 4 ? p.tag() : p.tagS()) + (np <= 6 ? String(" ") + (std::isnan(p.soc) ? String("--") : String(int(p.soc + .5f)) + "%") : String(""));
    button(b, t, k == ps, 0, F_S15);
    if (p.bt) tft.fillCircle(b.x + b.w - 9, b.y + 8, 3, C_BLUE);
  }
}
static void ctlPage(const Model &m, bool force) {
  const DevSum *dp = focusDev(m);
  const Focus &f = m.f;
  String key = String(dp ? dp->id : "") + ctlSub + pPage + devPage + B(f.remote) + int(f.fam) + B(f.jkValid) + B(f.sw[0]) + B(f.sw[1]) + B(f.sw[2]) +
               B(f.ledOn) + int(f.ledMode) + int(f.ledColor) + int(f.ledLevel) + B(f.ap) + B(f.tx) + B(f.scanning) + int(f.devs.size()) + f.mac +
               B(dp && dp->live()) + B(dp && dp->online());
  if (pReady(f))
    for (int i = 0; i < pCount(f); i++) key += (pHas(f, i) ? fmt(pVal(f, i), 3) : String("?")) + (pendSet[i] ? fmt(pend[i], 3) : String("-"));
  for (auto &c : f.cmds) key += String(c.id) + c.s;
  bankUi = !f.packs.empty() && ctlSub < 2;
  int ps = bankUi ? bankIdx(f) : 0;
  pRows = bankUi ? 3 : PROWS;
  pY0 = bankUi ? 120 : 88;
  if (!f.packs.empty()) {
    key += String("b") + packSel + f.btm + f.lw + int(f.busm);
    for (auto &p : f.packs) { key += String(p.a) + B(p.bt) + B(p.sw[0]) + B(p.sw[1]) + B(p.sw[2]) + B(p.jkValid); if (p.jkValid) for (float v : p.jk) key += fmt(v, 3); }
  }
  if (!force && key == ctlKey) return;
  ctlKey = key;
  clearContent();
  if (!dp) { noFocus(m); return; }
  Focus pv;
  bool canW = true;
  if (bankUi) { pv = packView(f, ps); canW = packWritable(f, ps); }
  const Focus &f2 = bankUi ? pv : f;
  for (int i = 0; i < 4; i++) button(subBtn(i), ctlSubName(i), ctlSub == i);
  if (!f.remote) {
    label(16, 110, dp->inv ? T("The screen shows inverters, it does not control them.", "จอนี้ดูอินเวอร์เตอร์ได้อย่างเดียว สั่งงานไม่ได้") : T("This board needs firmware 2.1.0 or newer for control.", "บอร์ดต้องใช้เฟิร์มแวร์ 2.1.0 ขึ้นไปจึงจะสั่งงานได้"), C_TEXT);
    label(16, 136, dp->inv ? String(T("Pick a battery with the arrows at the top.", "กดลูกศรด้านบนเพื่อเลือกแบตเตอรี่")) : String(T("Board firmware: ", "เฟิร์มแวร์บอร์ด: ")) + (dp->fw.length() ? dp->fw : String("?")));
    return;
  }
  if (!dp->online()) label(16, 262, T("Board offline - commands wait 5 min", "บอร์ดออฟไลน์ คำสั่งจะรอ 5 นาที"), C_WARN);
  bool live = dp->live();
  if (bankUi) { packRow(f, ps); live = live && f.packs[ps].age < 120; }
  if (ctlSub == 0) {
    const char *nm[3] = {T("Charge", "ชาร์จ"), T("Discharge", "จ่ายไฟ"), T("Balance", "บาลานซ์")};
    for (int i = 0; i < 3; i++) {
      Btn b = mosBtn(i);
      bool avail = live && f2.fam && !(f2.fam == 3 && i == 2) && canW;
      bool on = f2.sw[i];
      bool known = f2.jkValid || i < 2;
      uint16_t bg = !avail ? C_CARD : on && known ? C_ACCENT : C_CARD;
      tft.fillRoundRect(b.x, b.y, b.w, b.h, 12, bg);
      tft.drawRoundRect(b.x, b.y, b.w, b.h, 12, avail && on ? C_ACCENT : C_LINE);
      tft.setTextDatum(textdatum_t::middle_center);
      tft.setFont(F_R15);
      tft.setTextColor(on && avail && known ? C_ONACC : C_MUTED, bg);
      ds(tft, nm[i], b.x + b.w / 2, b.y + (b.h > 70 ? 24 : 18));
      tft.setFont(F_B19);
      tft.setTextColor(!avail ? C_LINE : on && known ? C_ONACC : C_TEXT, bg);
      ds(tft, !known ? "?" : on ? T("ON", "เปิด") : T("OFF", "ปิด"), b.x + b.w / 2, b.y + (b.h > 70 ? 52 : 42));
    }
    button(mRead(), bankUi ? String(T("Read ", "อ่านค่า ")) + f.packs[ps].tag() : String(T("Read BMS", "อ่านค่า BMS")), false, 0, nullptr, live && canW);
    tft.setFont(F_R15);
    tft.setTextDatum(textdatum_t::middle_left);
    tft.setTextColor(C_MUTED, C_BG);
    if (bankUi && !canW) {
      tft.fillRoundRect(8, 192, 464, 44, 10, C_CARD);
      tft.drawRoundRect(8, 192, 464, 44, 10, C_WARN);
      tft.setTextColor(C_WARN, C_CARD);
      ds(tft, f.packs[ps].tag() + T(" has no Bluetooth match yet: view only.", " ยังไม่จับคู่บลูทูธ ดูได้อย่างเดียว"), 20, 206);
      ds(tft, T("CONTROL > BOARD > AUTO MATCH", "ไปที่ ควบคุม > บอร์ด > จับคู่บลูทูธ"), 20, 226);
    } else if (bankUi) {
      const PackSum &p = f.packs[ps];
      tft.setTextColor(f.busm == 1 ? C_BLUE : C_MUTED, C_BG);
      ds(tft, p.tag() + (f.busm == 1 ? "  BT: " + (p.btName.length() ? p.btName : String(T("matched", "จับคู่แล้ว"))) : String(T("  via RS485", "  ผ่าน RS485"))), 148, 204);
      tft.setTextColor(C_MUTED, C_BG);
      ds(tft, f.busm == 1 ? T("Settings go by Bluetooth, read back", "ตั้งค่าผ่านบลูทูธ แล้วอ่านกลับมาตรวจ") : T("Tap a switch to change it", "แตะสวิตช์เพื่อเปลี่ยน"), 148, 224);
    } else {
      const char *fam[5] = {T("BMS not identified", "ยังไม่รู้รุ่น BMS"), "JK BMS", "ANT BMS", "JBD BMS", "DALY BMS"};
      ds(tft, String(fam[f2.fam < 5 ? f2.fam : 0]) + (f.mac.length() ? "  " + f.mac : String("")), 168, 194);
      ds(tft, live ? T("Tap a switch to change it", "แตะสวิตช์เพื่อเปลี่ยน") : T("Battery is not live", "แบตไม่ออนไลน์"), 168, 214);
    }
  } else if (ctlSub == 1) {
    if (!pReady(f2)) {
      label(16, bankUi ? 140 : 110, bankUi ? f.packs[ps].tag() + T(": settings not received yet", ": ยังไม่ได้รับค่า") : String(f2.fam ? T("Reading the BMS settings... (Switches > Read BMS)", "กำลังอ่านค่า BMS... (สวิตช์ > อ่านค่า BMS)") : T("Connect a BMS on the board first.", "ต่อ BMS ที่บอร์ดก่อน")), C_TEXT);
      if (!bankUi) label(16, 136, f2.fam == 2 ? T("ANT: all settings are read; writing is experimental", "ANT: อ่านได้ทุกค่า การเขียนยังเป็นรุ่นทดลอง") : T("Board firmware 2.5.0+ reads ANT / JBD settings.", "บอร์ดเฟิร์มแวร์ 2.5.0 ขึ้นไปอ่านค่า ANT / JBD ได้"));
    } else {
      if (pPage >= pPages(f2)) pPage = 0;
      for (int r = 0; r < pRows; r++) {
        int i = pPage * pRows + r;
        if (i >= pCount(f2)) break;
        PInfo p = pInfo(f2, i);
        int y = pY0 + r * 38;
        tft.fillRoundRect(8, y, 270, 34, 12, C_CARD);
        if (!nightNow) tft.drawRoundRect(8, y, 270, 34, 12, C_LINE);
        tft.setFont(F_R15);
        tft.setTextDatum(textdatum_t::middle_left);
        tft.setTextColor(C_MUTED, C_CARD);
        String nm = p.name;
        fitW(tft, nm, 140);
        ds(tft, nm, 18, y + 17);
        bool have = pHas(f2, i);
        bool edited = have && pendSet[i] && std::fabs(pend[i] - pVal(f2, i)) > p.step / 2;
        tft.setFont(F_S15);
        tft.setTextDatum(textdatum_t::middle_right);
        tft.setTextColor(edited ? C_WARN : have ? C_TEXT : C_MUTED, C_CARD);
        ds(tft, have ? fmtParam(f2, i, edited ? pend[i] : pVal(f2, i)) : String(T("not read", "ยังไม่อ่าน")), 270, y + 17);
        button(pMinus(r), "-", false, 0, F_B19);
        button(pPlus(r), "+", false, 0, F_B19);
        button(pSet(r), T("Set", "ตั้ง"), edited);
      }
      button(PP_PREV, "<", false, 0, F_B19);
      button(PP_NEXT, ">", false, 0, F_B19);
      tft.setFont(F_R15);
      tft.setTextDatum(textdatum_t::middle_center);
      tft.setTextColor(C_MUTED, C_BG);
      ds(tft, String(pPage + 1) + "/" + pPages(f2), 96, 258);
    }
  } else if (ctlSub == 2) {
    button(L_ON, f.ledOn ? T("LED on", "ไฟเปิด") : T("LED off", "ไฟปิด"), f.ledOn);
    button(L_MINUS, "-", false, 0, F_B19);
    button(L_PLUS, "+", false, 0, F_B19);
    for (int i = 0; i < 4; i++) {
      int hgt = 10 + i * 6;
      tft.fillRoundRect(362 + i * 13, 120 - hgt, 9, hgt, 3, i < f.ledLevel ? C_ACCENT : C_LINE);
    }
    label(146, 108, T("Brightness", "ความสว่าง"));
    for (int i = 0; i < 4; i++) button(lMode(i), ledMode(i), f.ledMode == i);
    for (int i = 0; i < 8; i++) {
      Btn b = lColor(i);
      uint16_t c = tft.color565(LED_PAL[i][0], LED_PAL[i][1], LED_PAL[i][2]);
      tft.fillCircle(b.x + 25, b.y + 25, 21, c);
      if (f.ledColor == i) tft.drawCircle(b.x + 25, b.y + 25, 24, C_TEXT);
      else if (i == 7 && !nightNow) tft.drawCircle(b.x + 25, b.y + 25, 21, C_LINE);
    }
  } else if (!f.packs.empty()) { // RS485 bank: Bluetooth link of each pack
    button(D_MATCH, f.btm.startsWith("check") || f.btm == "scan" || f.btm == "queued" ? T("Matching...", "กำลังจับคู่...") : T("Auto match", "จับคู่บลูทูธ"), true);
    button(D_CLEAR, T("Clear", "ล้าง"), false);
    button(D_RST, T("Restart", "เริ่มใหม่"), false);
    tft.setFont(F_S15);
    tft.setTextDatum(textdatum_t::middle_left);
    tft.setTextColor(C_TEXT, C_BG);
    ds(tft, T("Bluetooth of each pack (for settings)", "บลูทูธของแต่ละลูก (ใช้ตั้งค่า)"), 12, 142);
    int np = std::min<int>(f.packs.size(), 4);
    for (int k = 0; k < np; k++) {
      const PackSum &p = f.packs[k];
      int y = 153 + k * 22;
      tft.fillRoundRect(8, y, 464, 20, 8, C_CARD);
      tft.setFont(F_S12);
      tft.setTextColor(C_TEXT, C_CARD);
      ds(tft, p.tag(), 18, y + 10);
      
      tft.setTextColor(p.bt ? C_MUTED : C_WARN, C_CARD);
      ds(tft, p.bt ? (p.btName.length() ? p.btName : String("JK")) : String(T("not found yet", "ยังไม่พบ")), 76, y + 10);
      tft.setTextDatum(textdatum_t::middle_right);
      tft.setTextColor(p.bt ? C_GOOD : C_MUTED, C_CARD);
      ds(tft, p.bt ? T("matched", "จับคู่แล้ว") : "-", 462, y + 10);
      tft.setTextDatum(textdatum_t::middle_left);
    }
    if ((int)f.packs.size() > np) label(16, 268, String("+") + (f.packs.size() - np) + T(" more on the website", " ลูก ดูต่อในเว็บ"));
    if (f.btm.length()) { // "scan", "check:2/5", "done:4/5:6"
      String t = f.btm;
      if (t.startsWith("done:")) { t = t.substring(5); int c = t.indexOf(':'); t = T("matched ", "จับคู่แล้ว ") + (c > 0 ? t.substring(0, c) : t); }
      else if (t.startsWith("check:")) t = T("checking ", "กำลังตรวจ ") + t.substring(6);
      else if (t == "scan" || t == "queued") t = T("scanning...", "กำลังค้นหา...");
      tft.setFont(F_R15);
      tft.setTextDatum(textdatum_t::middle_right);
      tft.setTextColor(C_MUTED, C_BG);
      ds(tft, t, 468, 142);
      tft.setTextDatum(textdatum_t::middle_left);
    }
  } else {
    button(D_SCAN, f.scanning ? T("Scanning", "กำลังหา") : T("Scan BMS", "ค้นหา BMS"), f.scanning);
    button(D_AUTO, T("Auto", "อัตโนมัติ"), f.autoc);
    button(D_DISC, T("Disconnect", "ตัดการต่อ"), false);
    button(D_RST, T("Restart", "เริ่มใหม่"), false);
    button(D_TX, f.tx ? T("TX max", "ส่งแรงสุด") : T("TX low", "ส่งเบา"), f.tx);
    button(D_AP, f.ap ? T("Hotspot on", "ฮอตสปอตเปิด") : T("Hotspot off", "ฮอตสปอตปิด"), f.ap);
    label(342, 149, f.board == "s3" ? "ESP32-S3" : f.board == "cyd35" ? "CYD 3.5" : f.board);
    if (f.devs.empty()) {
      label(16, 190, T("Tap SCAN BMS, then pick a battery below.", "กด ค้นหา BMS แล้วเลือกแบตด้านล่าง"));
      label(16, 214, String(T("Now: ", "ตอนนี้: ")) + (f.mac.length() ? f.mac + " " + f.proto : String(T("none", "ยังไม่ต่อ"))));
    } else {
      int pages = (f.devs.size() + 1) / 2;
      if (devPage >= pages) devPage = 0;
      for (int i = 0; i < 2; i++) {
        size_t k = devPage * 2 + i;
        if (k >= f.devs.size()) break;
        Btn r = dRow(i);
        bool cur = f.devs[k].mac.equalsIgnoreCase(f.mac);
        tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, C_CARD);
        if (cur) tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, C_GOOD);
        tft.setFont(F_S15);
        tft.setTextDatum(textdatum_t::middle_left);
        tft.setTextColor(f.devs[k].cand ? C_TEXT : C_MUTED, C_CARD);
        String nm = f.devs[k].name.length() ? f.devs[k].name : String(T("(no name)", "(ไม่มีชื่อ)"));
        fitW(tft, nm, 230);
        ds(tft, nm, r.x + 10, r.y + 16);
        tft.setFont(F_R15);
        tft.setTextDatum(textdatum_t::middle_right);
        tft.setTextColor(C_MUTED, C_CARD);
        ds(tft, f.devs[k].mac + "  " + f.devs[k].rssi, r.x + r.w - 10, r.y + 16);
      }
      if (pages > 1) button(PP_PREV, ">", false, 0, F_B19);
    }
  }
  statusLine(m);
}
static String whyNot(const char *e) {
  if (dcfg.lang) return e;
  static const char *const W[][2] = {{"settings not read yet", "ยังไม่ได้อ่านค่าจาก BMS"}, {"out of safe range", "อยู่นอกช่วงที่ปลอดภัย"}, {"outside the safe range", "อยู่นอกช่วงที่ปลอดภัย"},
      {"OVP must be above OVP recovery", "แรงดันสูงสุดต้องมากกว่าค่าคืน"}, {"UVP recovery must be above UVP", "ค่าคืนต้องมากกว่าแรงดันต่ำสุด"},
      {"OVP recovery must be above UVP recovery", "ค่าคืนแรงดันสูงต้องมากกว่าค่าคืนแรงดันต่ำ"}, {"UVP must be above power off", "แรงดันต่ำสุดต้องมากกว่าแรงดันตัดระบบ"},
      {"balance start above OVP", "จุดเริ่มบาลานซ์สูงกว่าแรงดันสูงสุด"}, {"must be below its protection value", "ต้องน้อยกว่าค่าป้องกัน"}, {"must be above its protection value", "ต้องมากกว่าค่าป้องกัน"},
      {"must be above its release value", "ต้องมากกว่าค่าคืน"}, {"must be below its release value", "ต้องน้อยกว่าค่าคืน"}};
  for (auto &w : W) if (!strcmp(e, w[0])) return w[1];
  return e;
}
static void ctlTouch(const Model &m, int x, int y) {
  for (int i = 0; i < 4; i++)
    if (hit(subBtn(i), x, y)) { ctlSub = i; return; }
  const Focus &f = m.f;
  const DevSum *dp = focusDev(m);
  if (!dp || !f.remote) return;
  bool live = dp->live();
  bankUi = !f.packs.empty() && ctlSub < 2;
  int ps = bankUi ? bankIdx(f) : 0;
  pRows = bankUi ? 3 : PROWS;
  pY0 = bankUi ? 120 : 88;
  Focus pv;
  bool canW = true;
  String pa = "";
  if (bankUi) {
    int np = std::min<int>(f.packs.size(), 8);
    for (int k = 0; k < np; k++)
      if (hit(pkBtn(k, np), x, y)) { packSel = f.packs[k].a; for (auto &q : pendSet) q = false; ctlKey = ""; cellsKey = ""; return; }
    pv = packView(f, ps);
    canW = packWritable(f, ps);
    pa = String(",\"a\":") + f.packs[ps].a;
    if (!canW && y > 118 && y < 238) { showToast(f.packs[ps].tag() + T(" view only: Board > Auto match first", " ดูได้อย่างเดียว ไปที่ บอร์ด > จับคู่บลูทูธ ก่อน"), 3500); return; }
  }
  const Focus &f0 = f;
  const Focus &fz = bankUi ? pv : f0;
  if (ctlSub == 0) {
    for (int i = 0; i < 3; i++)
      if (hit(mosBtn(i), x, y) && live && fz.fam && !(fz.fam == 3 && i == 2)) {
        bool on = !(fz.sw[i] && (fz.jkValid || i < 2));
        const char *what[3] = {T("Charge", "การชาร์จ"), T("Discharge", "การจ่ายไฟ"), T("Balancer", "บาลานซ์")};
        ask(String(what[i]) + (on ? T("  >  ON", "  >  เปิด") : T("  >  OFF", "  >  ปิด")),
            i == 1 && !on ? String(T("Discharge OFF cuts power to the load!", "ปิดแล้วไฟที่ใช้อยู่จะดับทันที!")) : dp->name,
            "bms_switch", String("{\"which\":") + i + ",\"on\":" + (on ? "true" : "false") + pa + "}",
            String(what[i]) + (on ? T(" ON", " เปิด") : T(" OFF", " ปิด")), i == 1 && !on);
        return;
      }
    if (hit(mRead(), x, y) && live) { sendCmd("bms_read", "{}", T("Read BMS", "อ่านค่า BMS")); showToast(T("Reading settings...", "กำลังอ่านค่า...")); }
  } else if (ctlSub == 1 && pReady(fz)) {
    int pages = pPages(fz);
    if (hit(PP_PREV, x, y)) { pPage = (pPage + pages - 1) % pages; return; }
    if (hit(PP_NEXT, x, y)) { pPage = (pPage + 1) % pages; return; }
    for (int r = 0; r < pRows; r++) {
      int i = pPage * pRows + r;
      if (i >= pCount(fz)) break;
      if (!pHas(fz, i)) continue;
      PInfo p = pInfo(fz, i);
      float cur = pendSet[i] ? pend[i] : pVal(fz, i);
      if (hit(pMinus(r), x, y) || hit(pPlus(r), x, y)) {
        float v = cur + (hit(pPlus(r), x, y) ? p.step : -p.step);
        v = std::round(v / p.step) * p.step;
        pend[i] = std::max(p.min, std::min(p.max, v));
        pendSet[i] = true;
        return;
      }
      if (hit(pSet(r), x, y) && pendSet[i] && std::fabs(pend[i] - pVal(fz, i)) > p.step / 2) {
        const char *e;
        if (fz.fam == 1) {
          bmsw::JkSettings js;
          js.valid = true;
          for (int k = 0; k < bmsw::JK_PARAM_COUNT; k++) js.v[k] = fz.jk[k];
          e = bmsw::checkJkValue(js, i, pend[i]);
        } else e = bset::check(fz.fam, fz.pv, fz.pvHave, i, pend[i]);
        if (e) { showToast(String(T("Not allowed: ", "ตั้งไม่ได้: ")) + whyNot(e), 4000); return; }
        char a[64];
        snprintf(a, sizeof a, "{\"index\":%d,\"value\":%.4f%s}", i, pend[i], pa.c_str());
        ask(String(p.name) + ":  " + fmtParam(fz, i, pVal(fz, i)) + "  >  " + fmtParam(fz, i, pend[i]),
            bankUi ? String(T("Pack ", "ลูก ")) + f.packs[ps].tag() + (f.busm == 1 ? T(": sent by Bluetooth, read back", ": ส่งผ่านบลูทูธ แล้วอ่านกลับ") : T(": sent over RS485", ": ส่งผ่าน RS485")) : String(fz.fam == 2 ? T("ANT write is experimental: it is read back", "การเขียน ANT ยังเป็นรุ่นทดลอง จะอ่านกลับมาตรวจ") : T("Check the value is right for your cells", "ตรวจให้แน่ใจว่าเหมาะกับเซลล์ของคุณ")),
            "bms_param", a, String(p.name));
        return;
      }
    }
  } else if (ctlSub == 2) {
    if (hit(L_ON, x, y)) sendCmd("led", f.ledOn ? "{\"on\":false}" : "{\"on\":true}", "LED");
    else if (hit(L_MINUS, x, y) && f.ledLevel > 1) sendCmd("led", String("{\"level\":") + (f.ledLevel - 1) + "}", T("LED level", "ความสว่าง LED"));
    else if (hit(L_PLUS, x, y) && f.ledLevel < 4) sendCmd("led", String("{\"level\":") + (f.ledLevel + 1) + "}", T("LED level", "ความสว่าง LED"));
    else {
      for (int i = 0; i < 4; i++)
        if (hit(lMode(i), x, y)) { sendCmd("led", String("{\"on\":true,\"mode\":") + i + "}", T("LED mode", "โหมด LED")); return; }
      for (int i = 0; i < 8; i++)
        if (hit(lColor(i), x, y)) { sendCmd("led", String("{\"on\":true,\"color\":") + i + "}", T("LED colour", "สี LED")); return; }
      return;
    }
  } else if (ctlSub == 3 && !f.packs.empty()) {
    if (hit(D_MATCH, x, y)) ask(T("Match Bluetooth to each pack?", "จับคู่บลูทูธกับแต่ละลูก?"), T("Close the JK app first, takes about 1 minute", "ปิดแอป JK ก่อน ใช้เวลาประมาณ 1 นาที"), "bt_match", "{}", T("Auto match", "จับคู่บลูทูธ"));
    else if (hit(D_CLEAR, x, y)) ask(T("Forget the Bluetooth matches?", "ล้างการจับคู่บลูทูธ?"), T("Settings become view-only until matched again", "จะตั้งค่าไม่ได้จนกว่าจะจับคู่ใหม่"), "bt_clear", "{}", T("Clear matches", "ล้างการจับคู่"));
    else if (hit(D_RST, x, y)) ask(T("Restart the board?", "เริ่มบอร์ดใหม่?"), T("Back online in about 20 s", "กลับมาออนไลน์ในประมาณ 20 วินาที"), "restart", "{}", T("Restart", "เริ่มใหม่"));
    else return;
  } else if (ctlSub == 3) {
    if (hit(D_SCAN, x, y)) sendCmd("bms_scan", "{}", T("Scan BMS", "ค้นหา BMS"));
    else if (hit(D_AUTO, x, y)) sendCmd("bms_auto", "{}", T("Auto connect", "ต่ออัตโนมัติ"));
    else if (hit(D_DISC, x, y)) ask(T("Disconnect the BMS?", "ตัดการเชื่อมต่อ BMS?"), dp->name, "bms_disconnect", "{}", T("Disconnect", "ตัดการต่อ"));
    else if (hit(D_RST, x, y)) ask(T("Restart the board?", "เริ่มบอร์ดใหม่?"), T("Back online in about 20 s", "กลับมาออนไลน์ในประมาณ 20 วินาที"), "restart", "{}", T("Restart", "เริ่มใหม่"));
    else if (hit(D_TX, x, y)) sendCmd("radio_max", f.tx ? "{\"on\":false}" : "{\"on\":true}", T("TX power", "กำลังส่ง"));
    else if (hit(D_AP, x, y)) sendCmd("wifi_ap", f.ap ? "{\"on\":false}" : "{\"on\":true}", T("Hotspot", "ฮอตสปอต"));
    else if (f.devs.size() > 2 && hit(PP_PREV, x, y)) devPage++;
    else {
      for (int i = 0; i < 2; i++) {
        size_t k = devPage * 2 + i;
        if (k < f.devs.size() && hit(dRow(i), x, y)) {
          const BleDev &b = f.devs[k];
          ask(String(T("Connect to ", "เชื่อมต่อ ")) + (b.name.length() ? b.name : b.mac), b.mac + T("  protocol AUTO", "  โปรโตคอลอัตโนมัติ"), "bms_connect",
              String("{\"mac\":\"") + b.mac + "\",\"type\":" + b.type + ",\"protocol\":\"AUTO\"}", T("Connect", "เชื่อมต่อ"));
          return;
        }
      }
      return;
    }
  } else {
    return;
  }
  { Lock l; syncNow = true; }
}

// -------------------------------------------------------- SETUP page ----
static const Btn S_BL_MINUS = {150, 44, 52, 34}, S_BL_PLUS = {300, 44, 52, 34}, S_ROTATE = {370, 44, 104, 34},
                 S_SOC_MINUS = {150, 158, 52, 34}, S_SOC_PLUS = {270, 158, 52, 34}, S_BEEP = {340, 158, 134, 34},
                 S_T_MINUS = {150, 196, 52, 34}, S_T_PLUS = {270, 196, 52, 34}, S_OFF = {340, 196, 134, 34},
                 
#ifdef BATTLAB_TOUCH_CAPACITIVE
                 S_WIFI = {8, 236, 88, 36}, S_PAIR = {102, 236, 88, 36}, S_SHOW = {196, 236, 92, 36},
                 S_CAL = {-9, -9, 1, 1}, S_ECO = {294, 236, 92, 36}, S_LANG = {392, 236, 82, 36},
#else
                 S_WIFI = {8, 236, 68, 36}, S_PAIR = {80, 236, 74, 36}, S_SHOW = {158, 236, 82, 36},
                 S_CAL = {244, 236, 74, 36}, S_ECO = {322, 236, 80, 36}, S_LANG = {406, 236, 68, 36},
#endif
                 S_DAYF = {360, 82, 114, 34};
static const char *ecoName(int i) { return i == 0 ? T("Normal", "ปกติ") : i == 1 ? T("Eco", "ประหยัด") : T("Eco max", "ประหยัดสุด"); }
static Btn sleepBtn(int i) { return {150 + i * 82, 120, 76, 34}; }
static Btn themeBtn(int i) { return {150 + i * 68, 82, 64, 34}; } // DAY, NIGHT, AUTO
static String setupKey;
static void valueBox(int x, int y, const String &v) {
  tft.fillRect(x, y, 64, 34, C_BG);
  tft.setFont(F_B19);
  tft.setTextDatum(textdatum_t::middle_center);
  tft.setTextColor(C_TEXT, C_BG);
  ds(tft, v, x + 32, y + 17);
}
static void applyBacklight() { tft.setBrightness(BL_LEVEL[dcfg.bl]); }
static bool langChanged = false;
static bool wantCalibrate = false, wantRotate = false;
static void setupPage(bool force) {
  String key = String(int(dcfg.lang)) + int(dcfg.theme) + int(dcfg.dayFrom) + B(nightNow) + int(dcfg.eco) + int(dcfg.bl) + int(dcfg.sleep) + int(dcfg.rot) + int(dcfg.lowSoc) + "/" + int(dcfg.hiTemp) + B(dcfg.beep) + B(dcfg.offAlarm) + B(dcfg.show) +
               B(WiFi.status() == WL_CONNECTED);
  if (!force && key == setupKey) return;
  setupKey = key;
  clearContent();
  label(12, 61, T("Screen", "ความสว่างจอ"));
  button(S_BL_MINUS, "-", false, 0, F_B19);
  button(S_BL_PLUS, "+", false, 0, F_B19);
  for (int i = 0; i < 5; i++) {
    int h = 8 + i * 5;
    tft.fillRoundRect(210 + i * 17, 74 - h, 12, h, 3, i < dcfg.bl ? C_ACCENT : C_LINE);
  }
  button(S_ROTATE, T("Rotate", "กลับจอ"), false);
  label(12, 99, T("Theme", "สีหน้าจอ"));
  const char *TH[3] = {T("Day", "สว่าง"), T("Night", "มืด"), T("Auto", "อัตโนมัติ")};
  static const uint8_t TV[3] = {1, 2, 0};
  for (int i = 0; i < 3; i++) button(themeBtn(i), TH[i], dcfg.theme == TV[i], 0, F_S12);
  char dw[16];
  snprintf(dw, sizeof dw, "%02d:00-%02d:00", dcfg.dayFrom, dcfg.dayFrom + 12);
  button(S_DAYF, dw, false, 0, F_S12, dcfg.theme == 0);
  label(12, 137, T("Sleep", "พักหน้าจอ"));
  const char *sl[4] = {T("Off", "ไม่พัก"), T("1 min", "1 นาที"), T("5 min", "5 นาที"), T("10 min", "10 นาที")};
  for (int i = 0; i < 4; i++) button(sleepBtn(i), sl[i], dcfg.sleep == i, 0, F_S12);
  label(12, 175, T("Low SOC alarm", "เตือนแบตต่ำ"));
  button(S_SOC_MINUS, "-", false, 0, F_B19);
  valueBox(204, 158, dcfg.lowSoc ? String(dcfg.lowSoc) + "%" : String(T("off", "ปิด")));
  button(S_SOC_PLUS, "+", false, 0, F_B19);
  button(S_BEEP, dcfg.beep ? T("Beep on", "เสียงเตือน เปิด") : T("Beep off", "เสียงเตือน ปิด"), dcfg.beep, 0, F_S12);
  label(12, 213, T("High temp", "เตือนร้อน"));
  button(S_T_MINUS, "-", false, 0, F_B19);
  valueBox(204, 196, dcfg.hiTemp ? String(dcfg.hiTemp) + "\xC2\xB0" "C" : String(T("off", "ปิด")));
  button(S_T_PLUS, "+", false, 0, F_B19);
  button(S_OFF, dcfg.offAlarm ? T("Offline alert on", "เตือนออฟไลน์ เปิด") : T("Offline alert off", "เตือนออฟไลน์ ปิด"), dcfg.offAlarm, 0, F_S12);
  button(S_WIFI, "Wi-Fi", WiFi.status() == WL_CONNECTED, 0, F_S12);
  button(S_PAIR, T("Pairing", "จับคู่"), false, 0, F_S12);
  button(S_SHOW, dcfg.show ? T("Tour on", "วนหน้า เปิด") : T("Tour off", "วนหน้า ปิด"), dcfg.show, 0, F_S12);
#ifndef BATTLAB_TOUCH_CAPACITIVE
  button(S_CAL, T("Calib.", "ตั้งจุดแตะ"), false, 0, F_S12);
#endif
  button(S_ECO, ecoName(dcfg.eco), dcfg.eco > 0, 0, F_S12);
  button(S_LANG, "ไทย / EN", false, 0, F_S12);
}

// --------------------------------------------- overlays: Wi-Fi + pairing ----
enum Overlay { OV_NONE, OV_WIFI, OV_KB, OV_PAIR };
static Overlay overlay = OV_NONE;
static String ovKey;
struct Net {
  String ssid;
  int rssi;
  bool lock;
};
static std::vector<Net> nets;
static int netPage = 0;
static String kbSsid, kbText;
static uint8_t kbLayer = 0;
static const char *const KB_ROWS[4][4] = {{"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"},
                                          {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"},
                                          {"1234567890", "!@#$%^&*()", "-_=+[]{};", ":'\".,?/"},
                                          {"1234567890", "~`|\\<>!@#$", "%^&*()-_=", "+;:'\",."}};
static const Btn U_CHECK = {302, 46, 84, 40}, U_RESTART = {390, 92, 84, 40};
static const Btn W_SCAN = {302, 46, 84, 40}, W_BACK = {390, 46, 84, 40}, W_UP = {430, 94, 44, 68}, W_DOWN = {430, 168, 44, 68};
static Btn netRow(int i) { return {12, 94 + i * 36, 412, 32}; }
static Btn kbKey(int row, int i) {
  static const int x0[4] = {6, 6, 29, 78};
  return {x0[row] + i * 47, 108 + row * 42, 43, 38};
}
static const Btn K_SHIFT = {6, 234, 66, 38}, K_DEL = {410, 234, 64, 38}, K_SYM = {6, 278, 72, 38},
                 K_SPACE = {82, 278, 184, 38}, K_CANCEL = {270, 278, 92, 38}, K_OK = {366, 278, 108, 38};
static void parseNets(const String &json) {
  nets.clear();
  DynamicJsonDocument d(4096);
  if (deserializeJson(d, json)) return;
  for (JsonObject o : d.as<JsonArray>()) nets.push_back({o["ssid"] | "", o["rssi"] | 0, o["lock"] | true});
  std::sort(nets.begin(), nets.end(), [](const Net &a, const Net &b) { return a.rssi > b.rssi; });
  netPage = 0;
}
static void kbDrawText() {
  tft.fillRoundRect(6, 64, 468, 36, 8, C_CARD);
  tft.setFont(F_R19);
  tft.setTextDatum(textdatum_t::middle_left);
  tft.setTextColor(C_TEXT, C_CARD);
  String t = kbText;
  while (t.length() && tw(tft, t) > 440) t = t.substring(1);
  ds(tft, t + "_", 16, 83);
}
static void kbDraw() {
  tft.fillRect(0, 41, 480, 320 - 41, C_BG);
  label(8, 52, String(T("Password for  ", "รหัสผ่านของ  ")) + kbSsid);
  kbDrawText();
  for (int r = 0; r < 4; r++) {
    const char *row = KB_ROWS[kbLayer][r];
    for (int i = 0; row[i]; i++) button(kbKey(r, i), String(row[i]), false, 0, F_R19);
  }
  button(K_SHIFT, kbLayer >= 2 ? "#+=" : (kbLayer ? "abc" : "ABC"), kbLayer == 1 || kbLayer == 3);
  button(K_DEL, T("Del", "ลบ"), false);
  button(K_SYM, kbLayer >= 2 ? "abc" : "?123", false);
  button(K_SPACE, T("space", "เว้นวรรค"), false);
  button(K_CANCEL, T("Cancel", "ยกเลิก"), false);
  button(K_OK, T("Connect", "เชื่อมต่อ"), true);
}
static void wifiOverlayDraw(bool force) {
  bool conn = WiFi.status() == WL_CONNECTED;
  String scan = netScanJson();
  String key = scan + staSsid + B(conn) + netPage;
  if (!force && key == ovKey) return;
  ovKey = key;
  if (scan.length()) parseNets(scan);
  clearContent();
  tft.setFont(F_S15);
  tft.setTextDatum(textdatum_t::top_left);
  tft.setTextColor(conn ? C_GOOD : C_TEXT, C_BG);
  ds(tft, conn ? T("Connected: ", "ต่อแล้ว: ") + staSsid : staSsid.length() ? T("Connecting: ", "กำลังต่อ: ") + staSsid : String(T("Pick your Wi-Fi", "เลือก Wi-Fi ที่บ้าน")), 12, 48);
  tft.setFont(F_R15);
  tft.setTextColor(C_MUTED, C_BG);
  ds(tft, conn ? WiFi.localIP().toString() + "   " + WiFi.RSSI() + " dBm" : String(T("This screen needs internet", "จอนี้ต้องใช้อินเทอร์เน็ต")), 12, 68);
  button(W_SCAN, scan.length() ? T("Scan", "ค้นหา") : "...", !scan.length());
  button(W_BACK, T("Back", "กลับ"), false);
  if (!scan.length()) { label(20, 140, T("Scanning for Wi-Fi networks...", "กำลังค้นหา Wi-Fi...")); return; }
  if (nets.empty()) { label(20, 140, T("No networks found. Tap SCAN.", "ไม่พบ Wi-Fi กด ค้นหา อีกครั้ง")); return; }
  int pages = (nets.size() + 3) / 4;
  if (netPage >= pages) netPage = pages - 1;
  for (int i = 0; i < 4; i++) {
    size_t k = netPage * 4 + i;
    if (k >= nets.size()) break;
    Btn r = netRow(i);
    tft.fillRoundRect(r.x, r.y, r.w, r.h, 8, C_CARD);
    if (nets[k].ssid == staSsid) tft.drawRoundRect(r.x, r.y, r.w, r.h, 8, conn ? C_GOOD : C_WARN);
    tft.setFont(F_S15);
    tft.setTextDatum(textdatum_t::middle_left);
    tft.setTextColor(C_TEXT, C_CARD);
    String nm = nets[k].ssid;
    fitW(tft, nm, 270);
    ds(tft, nm, r.x + 12, r.y + 17);
    tft.setFont(F_R15);
    tft.setTextDatum(textdatum_t::middle_right);
    tft.setTextColor(C_MUTED, C_CARD);
    ds(tft, String(nets[k].lock ? T("lock  ", "มีรหัส  ") : T("open  ", "ไม่มีรหัส  ")) + nets[k].rssi, r.x + r.w - 10, r.y + 17);
  }
  if (pages > 1) {
    button(W_UP, "<", false, 0, F_B19);
    button(W_DOWN, ">", false, 0, F_B19);
  }
}
static void pairOverlayDraw(const Model &m, bool force) {
  String key = m.status + B(m.paired) + m.name + B(WiFi.status() == WL_CONNECTED) + int(dataBytes / 104858) + int(dcfg.eco);
  if (!force && key == ovKey) return;
  ovKey = key;
  clearContent();
  button(W_BACK, T("Back", "กลับ"), false);
  button(U_CHECK, T("Update", "อัปเดต"), false);
  button(U_RESTART, T("Restart", "เริ่มใหม่"), false);
  tft.setFont(F_R15);
  tft.setTextDatum(textdatum_t::top_left);
  tft.setTextColor(C_MUTED, C_BG);
  ds(tft, m.paired ? T("Paired as  ", "จับคู่แล้ว ชื่อ  ") + m.name : String(T("Pair code", "รหัสจับคู่")), 12, 52);
  tft.setFont(F_B36);
  tft.setTextColor(m.paired ? C_GOOD : C_ATXT, C_BG);
  tft.setTextDatum(textdatum_t::middle_left);
  ds(tft, pairCode, 12, 104);
  tft.setFont(F_R15);
  tft.setTextColor(C_TEXT, C_BG);
  ds(tft, String(T("Website: ", "เว็บ: ")) + CLOUD_SITE, 12, 150);
  ds(tft, m.paired ? String(T("Remove it on the website to pair with another account.", "ถ้าจะย้ายบัญชี ให้ลบจอนี้ในเว็บก่อน"))
                          : String(T("Sign in there, tap Add device, enter the code.", "เข้าสู่ระบบ กด เพิ่มอุปกรณ์ แล้วใส่รหัส")), 12, 174);
  tft.setTextColor(C_MUTED, C_BG);
  ds(tft, String(T("Cloud: ", "คลาวด์: ")) + statusText(m.status) + T("   Data today ", "   ใช้เน็ตวันนี้ ") + fmt(dataBytes / 1048576.f, 1) + " MB (" + ecoName(dcfg.eco) + ")", 12, 206);
  ds(tft, String(T("Firmware ", "เฟิร์มแวร์ ")) + BATTLAB_FW + "   IP " + WiFi.localIP().toString() + "   RAM " +
                     (ESP.getFreeHeap() / 1024) + "k",
                 12, 232);
  ds(tft, String(T("Hardware ID ", "รหัสเครื่อง ")) + hwMac(), 12, 254);
}
static bool overlayTouch(int x, int y) {
  if (overlay == OV_PAIR) {
    if (hit(W_BACK, x, y)) { overlay = OV_NONE; return true; }
    if (hit(U_CHECK, x, y)) { Lock l; checkUpdate = true; netToast = T("Checking for a new firmware...", "กำลังเช็กเฟิร์มแวร์ใหม่..."); }
    if (hit(U_RESTART, x, y)) { showToast(T("Restarting...", "กำลังเริ่มใหม่...")); delay(300); ESP.restart(); }
    return false;
  }
  if (overlay == OV_WIFI) {
    if (hit(W_BACK, x, y)) { overlay = OV_NONE; return true; }
    if (hit(W_SCAN, x, y)) { netScanStart(); ovKey = ""; return false; }
    if (nets.size() > 4 && hit(W_UP, x, y)) { if (netPage > 0) netPage--; ovKey = ""; return false; }
    if (nets.size() > 4 && hit(W_DOWN, x, y)) { if ((netPage + 1) * 4 < (int)nets.size()) netPage++; ovKey = ""; return false; }
    for (int i = 0; i < 4; i++) {
      size_t k = netPage * 4 + i;
      if (k < nets.size() && hit(netRow(i), x, y)) {
        if (nets[k].lock) {
          kbSsid = nets[k].ssid;
          kbText = "";
          kbLayer = 0;
          overlay = OV_KB;
          kbDraw();
        } else {
          netSetHomeWifi(nets[k].ssid, "");
          showToast(T("Connecting to ", "กำลังต่อ ") + nets[k].ssid);
          ovKey = "";
        }
        return false;
      }
    }
    return false;
  }
  if (overlay == OV_KB) {
    for (int r = 0; r < 4; r++) {
      const char *row = KB_ROWS[kbLayer][r];
      for (int i = 0; row[i]; i++)
        if (hit(kbKey(r, i), x, y)) {
          if (kbText.length() < 64) kbText += row[i];
          if (kbLayer == 1) { kbLayer = 0; kbDraw(); } else kbDrawText();
          return false;
        }
    }
    if (hit(K_DEL, x, y)) { if (kbText.length()) kbText.remove(kbText.length() - 1); kbDrawText(); }
    else if (hit(K_SPACE, x, y)) { if (kbText.length() < 64) kbText += ' '; kbDrawText(); }
    else if (hit(K_SHIFT, x, y)) { kbLayer = kbLayer == 0 ? 1 : kbLayer == 1 ? 0 : kbLayer == 2 ? 3 : 2; kbDraw(); }
    else if (hit(K_SYM, x, y)) { kbLayer = kbLayer >= 2 ? 0 : 2; kbDraw(); }
    else if (hit(K_CANCEL, x, y)) { overlay = OV_WIFI; ovKey = ""; return true; }
    else if (hit(K_OK, x, y)) {
      netSetHomeWifi(kbSsid, kbText);
      kbText = "";
      showToast(T("Connecting to ", "กำลังต่อ ") + kbSsid, 4000);
      overlay = OV_WIFI;
      ovKey = "";
      return true;
    }
    return false;
  }
  return false;
}
static void setupTouch(int x, int y) {
  bool changed = true;
  if (hit(S_BL_MINUS, x, y)) { if (dcfg.bl > 1) dcfg.bl--; applyBacklight(); }
  else if (hit(S_BL_PLUS, x, y)) { if (dcfg.bl < 5) dcfg.bl++; applyBacklight(); }
  else if (hit(S_ROTATE, x, y)) { wantRotate = true; changed = false; }
  else if (hit(S_SOC_MINUS, x, y)) dcfg.lowSoc = dcfg.lowSoc >= 5 ? dcfg.lowSoc - 5 : 0;
  else if (hit(S_SOC_PLUS, x, y)) dcfg.lowSoc = dcfg.lowSoc <= 45 ? dcfg.lowSoc + 5 : 50;
  else if (hit(S_T_MINUS, x, y)) dcfg.hiTemp = dcfg.hiTemp > 30 ? dcfg.hiTemp - 5 : 0;
  else if (hit(S_T_PLUS, x, y)) dcfg.hiTemp = dcfg.hiTemp == 0 ? 30 : dcfg.hiTemp < 90 ? dcfg.hiTemp + 5 : 90;
  else if (hit(S_BEEP, x, y)) { dcfg.beep = !dcfg.beep; if (dcfg.beep) beep(1); }
  else if (hit(S_OFF, x, y)) dcfg.offAlarm = !dcfg.offAlarm;
  else if (hit(S_SHOW, x, y)) { dcfg.show = !dcfg.show; showToast(dcfg.show ? T("Home steps through every device", "หน้าหลักจะวนดูทุกอุปกรณ์") : T("Tour off", "ปิดการวนหน้าแล้ว")); }
  else if (hit(S_WIFI, x, y)) { overlay = OV_WIFI; ovKey = ""; if (!netScanJson().length() || nets.empty()) netScanStart(); changed = false; }
  else if (hit(S_PAIR, x, y)) { overlay = OV_PAIR; ovKey = ""; changed = false; }
  else if (hit(themeBtn(0), x, y)) { dcfg.theme = 1; showToast(T("Light screen", "ใช้โทนสว่าง")); }
  else if (hit(themeBtn(1), x, y)) { dcfg.theme = 2; showToast(T("Dark screen", "ใช้โทนมืด")); }
  else if (hit(themeBtn(2), x, y)) { dcfg.theme = 0; showToast(String(T("Light from ", "สว่างตั้งแต่ ")) + dcfg.dayFrom + ":00 - " + String(dcfg.dayFrom + 12) + ":00"); }
  else if (hit(S_DAYF, x, y)) {
    if (dcfg.theme != 0) changed = false;
    else { dcfg.dayFrom = dcfg.dayFrom >= 8 ? 5 : dcfg.dayFrom + 1; showToast(String(T("Light from ", "สว่างตั้งแต่ ")) + dcfg.dayFrom + ":00 - " + String(dcfg.dayFrom + 12) + ":00"); }
  }
  
#ifndef BATTLAB_TOUCH_CAPACITIVE
  else if (hit(S_CAL, x, y)) { wantCalibrate = true; changed = false; }
#endif
  else if (hit(S_LANG, x, y)) { dcfg.lang = !dcfg.lang; langChanged = true; showToast(T("English", "ภาษาไทย")); }
  else if (hit(S_ECO, x, y)) {
    dcfg.eco = (dcfg.eco + 1) % 3;
    ecoPending = true;
    { Lock l; syncNow = true; }
    showToast(dcfg.eco == 0 ? T("Normal: new data every 5 s", "ปกติ: รับข้อมูลทุก 5 วินาที") : dcfg.eco == 1 ? T("Eco: 5 to 15 s, 1 min asleep", "ประหยัดเน็ต: ทุก 5-15 วินาที")
                                                                                              : T("Eco max: 15 to 30 s", "ประหยัดสุด: ทุก 15-30 วินาที"), 4000);
  }
  else {
    changed = false;
    for (int i = 0; i < 4; i++)
      if (hit(sleepBtn(i), x, y)) { dcfg.sleep = i; changed = true; }
  }
  if (changed) dcfgSave();
}

// ------------------------------------------------- calibrate + splash ----
static void calibrate() {
#ifdef BATTLAB_TOUCH_CAPACITIVE
  return; // capacitive touch is factory-calibrated
#endif
  uint16_t cal[8];
  tft.fillScreen(C_BG);
  tft.setFont(F_B19);
  tft.setTextColor(C_TEXT, C_BG);
  tft.setTextDatum(textdatum_t::middle_center);
  ds(tft, T("Touch calibration", "ตั้งจุดแตะหน้าจอ"), 240, 130);
  tft.setFont(F_R15);
  tft.setTextColor(C_MUTED, C_BG);
  ds(tft, T("Touch the tip of each corner arrow, one by one", "แตะปลายลูกศรที่มุมจอทีละมุม"), 240, 170);
  tft.calibrateTouch(cal, C_ACCENT, C_BG, 24);
  tft.setTouchCalibrate(cal);
  Preferences p;
  p.begin("battlab-disp", false);
  p.putBytes("cal", cal, sizeof cal);
  p.end();
  tft.fillScreen(C_BG);
}
static void splash() {
  const uint32_t SPLASH_MS = 3500;
  tft.setBrightness(0);
  tft.fillScreen(TFT_BLACK);
  const int lx = (480 - LOGO_W) / 2, ly = 86;
  static lgfx::rgb565_t line[LOGO_W];
  for (int y = 0; y < LOGO_H; y++) {
    const uint8_t *row = LOGO_GRAY + size_t(y) * LOGO_W;
    for (int x = 0; x < LOGO_W; x++) line[x] = lgfx::rgb565_t(row[x], row[x], row[x]);
    tft.pushImage(lx, ly + y, LOGO_W, 1, line);
  }
  tft.setFont(F_S15);
  tft.setTextDatum(textdatum_t::middle_center);
  tft.setTextColor(C_ACCENT, TFT_BLACK);
  ds(tft, "CLOUD SCREEN", 240, 238);
  const uint16_t barBg = tft.color565(40, 40, 40);
  const int bx = 140, by = 262, bw = 200;
  tft.fillRoundRect(bx, by, bw, 4, 2, barBg);
  uint32_t t0 = millis();
  int drawn = 0, shineWas = -1000;
  auto logoCols = [&](int x0, int x1, int shine) { // logo columns with a light band at "shine"
    x0 = std::max(0, x0); x1 = std::min(LOGO_W - 1, x1);
    if (x1 < x0) return;
    for (int y = 0; y < LOGO_H; y++) {
      const uint8_t *row = LOGO_GRAY + size_t(y) * LOGO_W;
      for (int x = x0; x <= x1; x++) {
        int d = std::abs(x - shine + (y - LOGO_H / 2) / 3);
        int boost = d < 18 ? (18 - d) * 7 : 0;
        int v = std::min(255, row[x] + (row[x] > 40 ? boost : boost / 3));
        line[x - x0] = lgfx::rgb565_t(v, v, v);
      }
      tft.pushImage(lx + x0, ly + y, x1 - x0 + 1, 1, line);
    }
  };
  for (;;) {
    uint32_t t = std::min<uint32_t>(millis() - t0, SPLASH_MS);
    uint32_t level = BL_LEVEL[dcfg.bl];
    tft.setBrightness(t < 700 ? level * t / 700 : level);
    int w = bw * t / SPLASH_MS;
    if (w > drawn) { tft.fillRoundRect(bx, by, w, 4, 2, C_ACCENT); drawn = w; }
    int ph = int(t % 1750);
    int shine = ph < 1200 ? -30 + (LOGO_W + 60) * ph / 1200 : -1000;
    if (shine != shineWas) {
      if (shineWas > -1000) logoCols(shineWas - 30, shineWas + 30, shine);
      if (shine > -1000) logoCols(shine - 30, shine + 30, shine);
      shineWas = shine;
    }
    if (t >= SPLASH_MS) break;
    vTaskDelay(pdMS_TO_TICKS(25));
  }
  tft.fillScreen(C_BG);
}

// --------------------------------------------------------- screen task ----
static void moveFocus(const Model &m, int dir) {
  if (m.devs.empty()) return;
  std::vector<int> L;
  bool grouped;
  int per;
  allView(m, L, grouped, per); // the group picked on ALL (or every battery)
  if (L.empty()) for (size_t i = 0; i < m.devs.size(); i++) L.push_back(i);
  int pos = 0;
  for (size_t k = 0; k < L.size(); k++)
    if (m.devs[L[k]].id == focusId) pos = k;
  int idx = L[(pos + dir + L.size()) % L.size()];
  {
    Lock l;
    focusId = m.devs[idx].id;
    syncNow = true;
  }
  saveFocus(focusId);
  for (auto &p : pendSet) p = false;
  showToast(m.devs[idx].name, 1500);
}
static void uiTask(void *) {
  splash();
  {
    uint16_t cal[8];
    Preferences p;
    p.begin("battlab-disp", true);
    bool have = p.getBytes("cal", cal, sizeof cal) == sizeof cal;
    p.end();
    #ifndef BATTLAB_TOUCH_CAPACITIVE
    if (have) tft.setTouchCalibrate(cal);
    else calibrate();
    #else
    (void)have;
    #endif
  }
#ifndef BATTLAB_ES3C40 // GPIO26 is a flash pin on the ESP32-S3
  ledcSetup(3, 2000, 8);
  ledcAttachPin(26, 3);
  ledcWriteTone(3, 0);
#endif
  int page = P_ALL, drawnPage = -1;
  uint32_t lastDraw = 0, lastTouch = 0, lastActivity = millis();
  bool wasDown = false, asleep = false;
  String alarmWas;
  Model m;
  uint32_t lastCopy = 0;
  if (!staSsid.length()) {
    overlay = OV_WIFI;
    netScanStart();
  }
  int otaShown = -2;
  for (;;) {
    if (otaPct >= 0) {
      int pct = otaPct;
      if (otaShown == -2) {
        tft.setBrightness(BL_LEVEL[dcfg.bl]);
        tft.fillScreen(C_BG);
        tft.setFont(F_B19);
        tft.setTextDatum(textdatum_t::middle_center);
        tft.setTextColor(C_TEXT, C_BG);
        ds(tft, T("Updating firmware", "กำลังอัปเดตเฟิร์มแวร์"), 240, 120);
        tft.setFont(F_R15);
        tft.setTextColor(C_MUTED, C_BG);
        ds(tft, T("Do not switch off - restarts by itself", "ห้ามปิดเครื่อง จะเริ่มใหม่เองเมื่อเสร็จ"), 240, 210);
        tft.fillRoundRect(60, 156, 360, 18, 9, C_LINE);
      }
      if (pct != otaShown) {
        otaShown = pct;
        if (pct > 0) tft.fillRoundRect(60, 156, 360 * pct / 100, 18, 9, C_ACCENT);
        tft.fillRect(200, 178, 80, 22, C_BG);
        tft.setFont(F_S15);
        tft.setTextColor(C_TEXT, C_BG);
        ds(tft, String(pct) + "%", 240, 189);
      }
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }
    if (otaShown != -2) { otaShown = -2; drawnPage = -1; }
    uint32_t now = millis();
    { // day / night colours: by the SETUP choice or the clock (AUTO)
      static uint32_t lastTheme = 0;
      bool tapped = dcfg.theme != 0 && (dcfg.theme == 2) != nightNow;
      if (tapped || now - lastTheme > 1000) {
        lastTheme = now;
        bool want = themeWantNight();
        if (want != nightNow) {
          themeApply(want);
          tft.fillScreen(C_BG);
          drawnPage = -1;
        }
      }
    }
    if (now - lastCopy > 250) {
      lastCopy = now;
      Lock l;
      m = M;
      if (netToast.length()) { showToast(netToast, 3500); netToast = ""; }
      fastWanted = page == P_CTRL;
      if (ecoFromCloud >= 0) { // set on the website
        dcfg.eco = ecoFromCloud;
        ecoFromCloud = -1;
        dcfgSave();
        setupKey = "";
        showToast(String(T("Data saver: ", "โหมดเน็ต: ")) + ecoName(dcfg.eco) + T(" (from the website)", " (ตั้งจากเว็บ)"));
      }
      // first battery becomes the focus
      if (M.paired && !M.devs.empty()) {
        bool found = false;
        for (auto &d : M.devs) found |= d.id == focusId;
        if (!found) { // nothing picked yet: the inverter system, else the first battery
          const DevSum *g = nullptr;
          for (auto &d : M.devs) if (!d.part && (!g || (d.inv && !g->inv))) g = &d;
          focusId = (g ? *g : M.devs[0]).id;
          syncNow = true;
        }
      }
    }
    { // the home scene is the first thing to see once the data is there
      static bool first = true;
      if (first && (lastTouch || overlay != OV_NONE)) first = false;
      if (first && m.paired) {
        const DevSum *f = nullptr;
        for (auto &d : m.devs) if (d.id == focusId) f = &d;
        if (f) { first = false; if (f->inv) page = P_HOME; }
      }
    }
    lgfx::touch_point_t tp;
    bool down = tft.getTouch(&tp) > 0;
    if (down && !wasDown && now - lastTouch > 220) {
      lastTouch = now;
      lastActivity = now;
      if (asleep) {
        asleep = false;
        applyBacklight();
        { Lock l; syncNow = true; } // fresh data right after waking up
      } else if (overlay == OV_KB) {
        if (overlayTouch(tp.x, tp.y)) drawnPage = -1;
      } else if (dlg.active) {
        if (hit(C_CANCEL, tp.x, tp.y)) { dlg.active = false; showToast(T("Cancelled", "ยกเลิกแล้ว")); drawnPage = -1; }
        else if (hit(C_OK, tp.x, tp.y)) {
          dlg.active = false;
          sendCmd(dlg.cmd, dlg.args, dlg.label);
          if (dlg.cmd == "bms_param") for (auto &p : pendSet) p = false;
          showToast(T("Sending: ", "กำลังส่ง: ") + dlg.label);
          drawnPage = -1;
        }
      } else if (overlay != OV_NONE && tp.y > 42 && tp.y < TAB_Y) {
        if (overlayTouch(tp.x, tp.y)) drawnPage = -1;
        lastDraw = 0;
      } else if (tp.y >= TAB_Y) {
        int t = tp.x / TAB_W;
        if (t >= TABS) t = TABS - 1;
        if (t >= 0) page = t;
        if (overlay != OV_NONE) { overlay = OV_NONE; drawnPage = -1; }
      } else if (tp.y < 40) {
        bool nav = page != P_ALL && page != P_SETUP && m.devs.size() > 1;
        std::vector<int> idx;
        bool grouped;
        int per;
        allView(m, idx, grouped, per);
        bool pager = page == P_ALL && (int)idx.size() > per;
        if (hit(B_THEME, tp.x, tp.y)) { // quick day / night switch (SETUP > Theme AUTO brings the clock back)
          dcfg.theme = nightNow ? 1 : 2;
          dcfgSave();
          setupKey = "";
        } else if (hit(B_PREV, tp.x, tp.y) || hit(B_NEXT, tp.x, tp.y)) {
          int dir = hit(B_NEXT, tp.x, tp.y) ? 1 : -1;
          if (nav) { moveFocus(m, dir); drawnPage = -1; }
          else if (pager) {
            int pages = (idx.size() + per - 1) / per;
            allPage = (allPage + dir + pages) % pages;
            drawnPage = -1;
          }
        }
      } else {
        if (page == P_ALL && m.paired) {
          std::vector<int> idx;
          bool grouped;
          int per;
          allView(m, idx, grouped, per);
          if (grouped) {
            int n = std::min<int>(groupsOf(m).size(), 6);
            for (int c = 0; c <= n; c++)
              if (hit(gChip(c, n), tp.x, tp.y)) { gSel = c - 1; allPage = 0; allKey = ""; }
          }
          for (int k = 0; k < per; k++) {
            size_t j = allPage * per + k;
            size_t i = j < idx.size() ? idx[j] : m.devs.size();
            if (i < m.devs.size() && hit(cardBtnG(k, grouped), tp.x, tp.y)) {
              {
                Lock l;
                focusId = m.devs[i].id;
                syncNow = true;
              }
              saveFocus(focusId);
              for (auto &p : pendSet) p = false;
              page = P_HOME;
            }
          }
        } else if (page == P_HOME && (bigMode || (tp.x < 210 && tp.y < 228))) {
          bigMode = !bigMode;
          drawnPage = -1;
        } else if (page == P_CELLS && !m.f.packs.empty()) {
          int np = std::min<int>(m.f.packs.size(), 8);
          for (int k = 0; k < np; k++)
            if (hit(packBtn(k, np), tp.x, tp.y)) { packSel = m.f.packs[k].a; cellsKey = ""; }
        } else if (page == P_GRAPH) {
          for (int i = 0; i < 5; i++)
            if (hit(gBtn(i), tp.x, tp.y)) gMetric = i;
          if (hit(G_RANGE_B, tp.x, tp.y)) gRange = (gRange + 1) % 3;
        } else if (page == P_CTRL) ctlTouch(m, tp.x, tp.y);
        else if (page == P_SETUP) {
          setupTouch(tp.x, tp.y);
          if (overlay != OV_NONE) drawnPage = -1;
        }
        lastDraw = 0;
      }
    }
    // hold -/+ on parameters to repeat
    static uint32_t pressStart = 0, lastRepeat = 0;
    if (down && !wasDown) pressStart = now;
    if (down && wasDown && !asleep && !dlg.active && page == P_CTRL && ctlSub == 1 && now - pressStart > 500 &&
        now - lastRepeat > 110) {
      for (int r = 0; r < pRows; r++)
        if (hit(pMinus(r), tp.x, tp.y) || hit(pPlus(r), tp.x, tp.y)) {
          lastRepeat = now;
          ctlTouch(m, tp.x, tp.y);
          lastDraw = 0;
        }
    }
    wasDown = down;
    // show mode: HOME steps through every battery (wall display)
    static uint32_t showAt = 0;
    if (dcfg.show && page == P_HOME && !dlg.active && overlay == OV_NONE && m.devs.size() > 1 && now - lastTouch > 15000 &&
        now - showAt > 8000) {
      showAt = now;
      moveFocus(m, 1);
      drawnPage = -1;
    }
    if (page == P_HOME && drawnPage == P_HOME && !asleep && overlay == OV_NONE && !dlg.active) {
      if (evOn) evTick();
      else if (sceneOn) sceneTick();
      else batTick(focusDev(m));
    }
    if (wantCalibrate || wantRotate) {
      if (wantRotate) {
        dcfg.rot = dcfg.rot == 1 ? 3 : 1;
        dcfgSave();
        tft.setRotation(dcfg.rot);
      }
      calibrate();
      wantCalibrate = wantRotate = false;
      drawnPage = -1;
    }
    {
      static int lastUiPage = -1;
      if (page != lastUiPage) { // opening one battery: fetch it now instead of waiting a slow ECO round
        bool focus = page == P_HOME || page == P_CELLS || page == P_GRAPH || page == P_CTRL;
        bool was = lastUiPage == P_HOME || lastUiPage == P_CELLS || lastUiPage == P_GRAPH || lastUiPage == P_CTRL;
        if (focus && !was && lastUiPage >= 0 && dcfg.eco) { Lock l; syncNow = true; }
        lastUiPage = page;
      }
      uiPage = page;
      uiAsleep = asleep;
    }
    uint32_t sleepMs = uint32_t(SLEEP_MIN[dcfg.sleep]) * 60000u;
    if (!asleep && sleepMs && now - lastActivity > sleepMs && !alarmText.length()) {
      asleep = true;
      tft.setBrightness(0);
    }
    if (!dlg.active && overlay != OV_KB && (page != drawnPage || now - lastDraw > 500)) {
      bool force = page != drawnPage;
      if (langChanged) { langChanged = false; drawnPage = -1; force = true; }
      evalAlarm(m);
      if (alarmText.length() && alarmText != alarmWas) {
        lastActivity = now;
        if (asleep) { asleep = false; applyBacklight(); }
        alarmFlash();
        if (dcfg.beep) beep(3);
        force = true;
      }
      alarmWas = alarmText;
      if (force) {
        if (drawnPage >= 0 && drawnPage != page) pageWipe(page > drawnPage ? 1 : -1);
        else clearContent();
        tabs(page);
        allKey = homeKey = cellsKey = graphKey = ctlKey = setupKey = ovKey = "";
      }
      if (!asleep) {
        header(m, page);
        if (overlay == OV_WIFI) wifiOverlayDraw(force);
        else if (overlay == OV_PAIR) pairOverlayDraw(m, force);
        else switch (page) {
            case P_ALL: allPageDraw(m, force); break;
            case P_HOME: homePage(m, force); break;
            case P_CELLS: cellsPage(m, force); break;
            case P_GRAPH: graphPage(m, force); break;
            case P_CTRL: ctlPage(m, force); break;
            default: setupPage(force); break;
          }
      }
      drawnPage = page;
      lastDraw = millis();
    }
    vTaskDelay(pdMS_TO_TICKS(30));
  }
}

void setup() {
  Serial.begin(115200);
  {
    esp_reset_reason_t rr = esp_reset_reason();
    bool crash = rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT || rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT;
    Preferences b;
    b.begin("battlab-boot", false);
    uint8_t fails = crash ? b.getUChar("fails", 0) + 1 : 0;
    b.putUChar("fails", fails);
    b.end();
    const esp_partition_t *other = esp_ota_get_next_update_partition(nullptr);
    esp_app_desc_t desc;
    if (fails >= 3 && other && esp_ota_get_partition_description(other, &desc) == ESP_OK &&
        esp_ota_set_boot_partition(other) == ESP_OK) {
      Preferences c;
      c.begin("battlab-boot", false);
      c.putUChar("fails", 0);
      c.end();
      ESP.restart();
    }
  }
  mx = xSemaphoreCreateMutex();
  dcfgLoad();
  netLoad();
  xTaskCreatePinnedToCore(improvTask, "improv", 6144, nullptr, 1, nullptr, 1);
  Preferences p;
  p.begin("battlab-disp", true);
  bool invert = p.getBool("inv", BATTLAB_SCREEN_INV_DEFAULT), rgb = p.getBool("rgb", false);
  p.end();
  tft.configure(invert, rgb);
  tft.init();
  tft.setRotation(dcfg.rot);
  fontsInit();
  themeApply(true);
  tft.setBrightness(0);
  tft.fillScreen(TFT_BLACK);
  wifiApply();
  configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com");
  Serial.printf("\nBATTLAB " BATTLAB_FW "\nPair code %s\n", pairCode.c_str());
  xTaskCreatePinnedToCore(netTask, "net", 12288, nullptr, 1, nullptr, 0);
  xTaskCreatePinnedToCore(uiTask, "ui", 12288, nullptr, 1, nullptr, 1);
}
void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
  static bool bootOk = false;
  if (!bootOk && millis() > 60000) {
    bootOk = true;
    Preferences b;
    b.begin("battlab-boot", false);
    b.putUChar("fails", 0);
    b.end();
  }
}
