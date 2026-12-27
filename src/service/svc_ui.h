// BATTLAB Service UI - every screen of the technician tool.
// Pure drawing from a SvcData snapshot and its clock, with the painter in
// svc_gfx.h. The board and the PC test (test/svc_test.cpp) share this file, so
// the preview pictures are what the panel gets.
#pragma once
#include "svc_gfx.h"
#include <cstdint>
#include <cstdio>
#include <vector>
#include "svc_fonts.h"
#include "ui_i18n.h"
#include "svc_check.h"

namespace svc {
static const lgfx::IFont *F13 = &fonts::Font0, *F15 = &fonts::Font0, *F18 = &fonts::Font0, *F26 = &fonts::Font0, *F54 = &fonts::Font0;
inline void fontsInit() {
  static lgfx::PointerWrapper w[5];
  static lgfx::VLWfont v[5];
  const uint8_t *src[5] = {SVLW_T13, SVLW_T15, SVLW_T18, SVLW_N26, SVLW_N54};
  const size_t len[5] = {sizeof SVLW_T13, sizeof SVLW_T15, sizeof SVLW_T18, sizeof SVLW_N26, sizeof SVLW_N54};
  const lgfx::IFont **dst[5] = {&F13, &F15, &F18, &F26, &F54};
  for (int i = 0; i < 5; i++) { w[i].set(src[i], len[i]); if (v[i].loadFont(&w[i])) *dst[i] = &v[i]; }
}

// Thai combining-mark fixup (tone over upper vowel, marks after a tall letter).
inline std::string thaiImpl(const std::string &t) {
  bool any = false;
  for (unsigned i = 0; i < t.size() && !any; i++) any = (uint8_t)t[i] == 0xE0;
  if (!any) return t;
  std::vector<uint16_t> c;
  for (unsigned i = 0; i < t.size();) {
    uint8_t b = t[i];
    if (b < 0x80) { c.push_back(b); i++; }
    else if (b < 0xE0) { c.push_back((b & 31) << 6 | (t[i + 1] & 63)); i += 2; }
    else if (b < 0xF0) { c.push_back((b & 15) << 12 | (t[i + 1] & 63) << 6 | (t[i + 2] & 63)); i += 3; }
    else { c.push_back('?'); i += 4; }
  }
  static const uint16_t UP[7] = {0xE34, 0xE35, 0xE36, 0xE37, 0xE31, 0xE47, 0xE4D};
  auto up = [&](uint16_t u) { for (int k = 0; k < 7; k++) if (UP[k] == u) return k; return -1; };
  std::string o;
  uint16_t base = 0; int last = -1;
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
    if ((u == 0xE0D || u == 0xE10) && i + 1 < c.size() && (c[i + 1] == 0xE38 || c[i + 1] == 0xE39)) {
      put(0xF724 + (u == 0xE10 ? 2 : 0) + (c[i + 1] - 0xE38)); i++; base = u; last = -1; continue;
    }
    put(u); base = u; last = -1;
  }
  return o;
}
inline std::string thai(const std::string &t) { return thaiImpl(t); }

// Text in the chosen language.
inline const char *tr(const char *th, const char *en) { return uiLang & 1 ? en : th; }

// --- data the UI needs (filled from the BMS on the device, from demo data on PC) ---
struct Dev { std::string name, mac; int rssi = 0; uint8_t type = 0; bool candidate = false; };
struct LoadTest {
  bool running = false, have = false;
  float v0 = 0, i0 = 0, mos0 = 0, vMin = 0, iMax = 0, mosMax = 0, iAtMin = 0;
  int diff0 = 0, diffMax = 0, weak = -1;
  uint32_t start = 0, dur = 0; // ms
};
struct Dialog { bool active = false; int kind = 0, idx = 0; float value = 0; bool on = false; std::string title, line, note; };
struct SvcData {
  bool connected = false; // Bluetooth link up
  bool live = false;      // fresh readings
  bool scanning = false;
  std::string model, mac, firmware;
  int cellCount = 0;
  float cells[32] = {0};
  float voltage = 0, current = 0, soc = 0, capacity = 0, full = 0;
  float tMos = 0, t1 = 0, t2 = 0;
  int rssi = 0;
  int link = 1, linkErr = 0; // chosen BMS: 1 connecting, 2 linked and waiting for data, 3 connect failed, 4 no BMS channel
  std::string codeBt, codeSet;
  uint8_t family = 0; // 1 JK, 2 ANT, 3 JBD, 4 DALY
  bool sw[3] = {false, false, false}, swHave[3] = {false, false, false}; // charge, discharge, balancer
  std::vector<Param> params;
  std::vector<Issue> issues;
  std::vector<Dev> devs;
  // screen state (owned by svc_app.h)
  float pend[bset::MAX_N] = {0}; bool pset[bset::MAX_N] = {false};
  int paramPage = 0, devPage = 0, bright = 4, vol = 3; // vol 0 = silent .. 5
  bool canSnd = false, talk = true;  // this board has a speaker; Thai phrases on
  bool canCal = false, flip = false; // flip: picture turned 180 degrees
  LoadTest lt;
  Dialog dlg;
  std::string toast; int toastKind = 0; // 0 info, 1 good, 2 bad
  // motion clock (ms). Numbers are never animated: what is shown is what was read.
  uint32_t t = 0, pageAt = 0, dlgAt = 0, toastAt = 0, tapAt = 0, swAt[3] = {0, 0, 0};
  int prevTab = 0, tapX = 0, tapY = 0;
  bool calm = false; // slow board: no endless motion
  bool lite = false; // slower panel (CYD): only small things move
  static const int HN = 72;
  float hv[HN] = {0}, hi[HN] = {0}, hd[HN] = {0}; int hn = 0; // last readings, twice a second
};
struct Rect { int x, y, w, h; bool hit(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; } };

inline void cellStats(const SvcData &d, float &mn, float &mx, int &imn, int &imx, float &avg) {
  mn = 9; mx = 0; imn = imx = -1; float sum = 0; int n = 0;
  for (int i = 0; i < d.cellCount && i < 32; i++) {
    float v = d.cells[i]; if (v <= 0) continue;
    if (v < mn) { mn = v; imn = i; }
    if (v > mx) { mx = v; imx = i; }
    sum += v; n++;
  }
  avg = n ? sum / n : 0;
}

inline std::string fmt(float v, int dp) { char b[24]; snprintf(b, sizeof b, "%.*f", dp, v); return b; }

// Tabs in the bottom bar, then the pages opened from a button
enum Page { PG_HOME, PG_CELLS, PG_LOAD, PG_PARAM, PG_CODES, PG_SETUP, PG_TABS, PG_CONNECT = PG_TABS, PG_COUNT };
inline const char *tabName(int i) {
  switch (i) {
    case PG_PARAM: return tr("ค่า BMS", "BMS set");
    case PG_CODES: return tr("กู้รหัส", "Codes");
    case PG_HOME: return tr("หน้าหลัก", "Home");
    case PG_CELLS: return tr("เซลล์", "Cells");
    case PG_LOAD: return tr("เทสต์", "Load");
    default: return tr("ตั้งค่า", "Setup");
  }
}
static const int TAB_Y = 266;
inline int tabAt(int x) { return std::min(PG_TABS - 1, std::max(0, (x - 8) * PG_TABS / 464)); }
static const Rect R_LANG = {416, 0, 64, 40}, R_BANNER = {222, 200, 246, 62},
                  R_SCAN = {12, 44, 148, 42}, R_AUTO = {166, 44, 148, 42}, R_STOP = {320, 44, 148, 42},
                  R_PPREV = {352, 42, 38, 34}, R_PNEXT = {430, 42, 38, 34}, R_READ = {140, 176, 200, 48},
                  R_START = {12, 219, 226, 43}, R_CLEAR = {246, 219, 222, 43},
                  R_NO = {56, 188, 176, 50}, R_YES = {248, 188, 176, 50};
inline Rect rSwitch(int i) { return {12 + i * 112, 42, 107, 34}; }
inline Rect rRow(int i) { return {12, 81 + i * 46, 456, 43}; }
inline Rect rMinus(int i) { return {222, 81 + i * 46, 46, 43}; }
inline Rect rPlus(int i) { return {344, 81 + i * 46, 46, 43}; }
inline Rect rSet(int i) { return {394, 81 + i * 46, 74, 43}; }
inline Rect rDev(int i) { return {12, 92 + i * 43, 400, 40}; }
static const Rect R_DUP = {418, 92, 50, 83}, R_DDOWN = {418, 178, 50, 83};
enum { S_BMS, S_LANG, S_FLIP, S_BRIGHT, S_VOL, S_RESTART, S_CAL, S_TALK, S_COUNT };
// cal: this board can calibrate its touch panel, snd: it has a speaker (a board has one or the other)
inline bool hasSetup(int i, bool cal, bool snd) { return i == S_CAL ? cal : i == S_VOL || i == S_TALK ? snd : true; }
inline Rect rSetup(int i, bool cal, bool snd) {
  static const uint8_t ROW[S_COUNT] = {0, 1, 1, 2, 2, 3, 3, 3};
  bool right = i == S_FLIP || i == S_CAL || i == S_VOL || i == S_TALK, half = i == S_LANG || right || (i == S_RESTART && (cal || snd)) || (i == S_BRIGHT && snd);
  return {right ? 243 : 12, 44 + ROW[i] * 55, half ? 225 : 456, 51};
}
static const int PROWS = 4, DROWS = 4;

struct Alert { std::string text; int page, idx; bool bad; };
inline std::vector<Alert> alerts(const SvcData &d) {
  std::vector<Alert> r;
  if (!d.live) return r;
  float mn, mx, avg; int imn, imx; cellStats(d, mn, mx, imn, imx, avg);
  int diff = mx > 0 ? int((mx - mn) * 1000 + .5f) : 0;
  if (imn >= 0 && diff > 40) {
    char b[80]; snprintf(b, sizeof b, L(T_CELL_LOW), imn + 1);
    r.push_back({std::string(b) + " -" + std::to_string(int((avg - mn) * 1000 + .5f)) + " mV", PG_CELLS, -1, diff > 100});
  }
  static const char *const TH[3] = {"ชาร์จถูกปิดอยู่", "จ่ายไฟถูกปิดอยู่", ""}, *const EN[3] = {"Charging is switched off", "Discharge is switched off", ""};
  for (int i = 0; i < 2; i++) if (d.swHave[i] && !d.sw[i]) r.push_back({tr(TH[i], EN[i]), PG_PARAM, -1, true});
  for (int k = 0; k < 2; k++)
    for (auto &i : d.issues) if (i.bad == (k == 0)) r.push_back({tr(i.th.c_str(), i.en.c_str()), PG_PARAM, i.idx, i.bad});
  return r;
}

// --- palette ---
static const Col INK = 0xF1F7FD, SOFT = 0xA3B8CC, FAINT = 0x5E7389, MINT = 0x2BE8C2, SKY = 0x2E9BFF, GOLD = 0xFFC928,
                 AMBER = 0xFFB03A, FIRE = 0xFF6A1F, RED = 0xFF5A62, REDD = 0xC4283F, OKG = 0x3EDC8A, CARD0 = 0x182B40, CARD1 = 0x0D1826,
                 EDGE = 0x6FA3CF, DARK = 0x03201F;

// --- motion helpers ---
inline float unit(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline float out3(float v) { v = 1 - unit(v); return 1 - v * v * v; }                        // fast then gentle
inline float back(float v) { v = unit(v) - 1; return 1 + v * v * (2.3f * v + 1.3f); }        // small overshoot
inline float since(uint32_t t, uint32_t at, int delay, int dur) { return unit((float(int32_t(t - at)) - delay) / dur); }
inline float loop(const SvcData &d, int period) { return d.calm ? .25f : float(d.t % period) / period; }
inline float beat(const SvcData &d, int period) { return .5f + .5f * std::sin(loop(d, period) * 6.2831853f); }
// Pages appear at once: repainting a whole page again and again is what makes a small board feel slow.
// Motion is kept for small things: a pressed button, the tab marker, a level, a warning.

inline void card(Gfx &g, float x, float y, float w, float h, float r = 12, Col c0 = CARD0, Col c1 = CARD1) {
  g.box(x, y, w, h, r, c0, c1); g.rim(x, y, w, h, r, EDGE, .42f);
}
enum Look { PRIMARY, PLAIN, DANGER, OFF };
inline void btn(Gfx &g, const SvcData &d, const Rect &r, const std::string &t, Look k, const lgfx::IFont *f = nullptr, int in = 0) {
  float x = r.x + in, y = r.y + in, w = r.w - 2 * in, h = r.h - 2 * in, rr = std::min(12.f, h / 2);
  float p = d.tapAt && r.hit(d.tapX, d.tapY) ? 1 - since(d.t, d.tapAt, 0, 260) : 0; // pressed: sinks and lights up
  if (p > 0) { x += p * 2; y += p * 2; w -= p * 4; h -= p * 4; }
  if (k == PRIMARY) { g.aura(x, y, w, h, rr, 11, MINT, .20f); g.box(x, y, w, h, rr, 0x4DF5D2, 0x17B9A6); g.rim(x, y, w, h, rr, 0xFFFFFF, .55f); }
  else if (k == DANGER) { g.aura(x, y, w, h, rr, 11, RED, .20f); g.box(x, y, w, h, rr, 0xFF6B72, REDD); g.rim(x, y, w, h, rr, 0xFFFFFF, .45f); }
  else if (k == PLAIN) { g.box(x, y, w, h, rr, 0x2A435E, 0x182A3E); g.rim(x, y, w, h, rr, 0x9CC6EA, .50f); }
  else { g.box(x, y, w, h, rr, 0x152536, 0x0E1A28); g.rim(x, y, w, h, rr, EDGE, .18f); }
  if (p > 0) g.box(x, y, w, h, rr, 0xFFFFFF, 0xFFFFFF, p * .35f);
  g.font(f ? f : F15);
  g.text(t, r.x + r.w / 2, r.y + r.h / 2 + 1, k == PRIMARY ? DARK : k == OFF ? 0x7D92A7 : INK, CENTER);
}

// --- icons, drawn 18 px around cx,cy ---
inline void icon(Gfx &g, int k, float x, float y, Col c, float a = 1) {
  switch (k) {
    case PG_HOME: g.ring(x, y + 1, 7.5f, 2, .64f, 1.36f, c, c, a); g.line(x, y + 2, x + 3.6f, y - 2.6f, 2, c, a); g.disc(x, y + 2, 1.8f, c, a); break;
    case PG_CELLS: for (int i = 0; i < 4; i++) { static const float H[4] = {6, 2, 5, 7}; g.line(x - 7.5f + i * 5, y + 7, x - 7.5f + i * 5, y - H[i], 2.6f, c, a); } break;
    case PG_LOAD: g.line(x + 2, y - 8, x - 4.5f, y + 1, 2.2f, c, a); g.line(x - 4.5f, y + 1, x + 4.5f, y - .5f, 2.2f, c, a); g.line(x + 4.5f, y - .5f, x - 2, y + 8, 2.2f, c, a); break;
    case PG_PARAM: for (int i = 0; i < 3; i++) { static const float K[3] = {3, -4, 1}; float yy = y - 6 + i * 6; g.line(x - 8, yy, x + 8, yy, 1.6f, c, a * .75f); g.disc(x + K[i], yy, 2.7f, c, a); } break;
    case PG_CODES: g.ring(x - 4, y, 4, 2.2f, 0, 1, c, c, a); g.line(x, y, x + 8.5f, y, 2.2f, c, a); g.line(x + 8, y, x + 8, y + 4, 2.2f, c, a); g.line(x + 4.5f, y, x + 4.5f, y + 3, 2.2f, c, a); break;
    case PG_SETUP: g.ring(x, y, 4.6f, 2.2f, 0, 1, c, c, a); for (int i = 0; i < 8; i++) { float q = i * .7853982f, s = std::sin(q), o = std::cos(q); g.line(x + s * 6.6f, y + o * 6.6f, x + s * 8, y + o * 8, 2.4f, c, a); } break;
  }
}

// --- the owner's logo: white metal lettering, gold bolt ---
inline void logoSmall(Gfx &g, const SvcData &d, int x, int y) {
  uint32_t c = d.t % 7000; // a light passes over it now and then
  float sw = d.calm || c > 900 ? -1000 : x - 30 + c * .2f, hit = d.calm ? 0 : unit(1 - std::fabs(float(c) - 420) / 260);
  g.glow(x + LOGO_S_BX + 14, y + 15, 26, GOLD, .20f + .35f * hit);
  g.mask(LOGO_S_LET, x, y + LOGO_S_LY, 0xFFFFFF, 0xB9CBDC, 1, sw);
  g.mask(LOGO_S_BOLT, x + LOGO_S_BX, y + LOGO_S_BY, mix(0xFFE169, 0xFFFFFF, hit * .7f), 0xFFAE00);
}

inline void header(Gfx &g, const SvcData &d) {
  logoSmall(g, d, 12, 5);
  g.line(138, 13, 138, 28, 1, EDGE, .5f);
  g.font(F13); g.text("SERVICE", 147, 21, SOFT);
  Col sc = d.live ? OKG : d.scanning || d.connected ? AMBER : FAINT;
  std::string st = d.live ? L(T_CONNECTED) : d.scanning ? L(T_SCANNING) : d.connected ? L(T_WAITING) : L(T_NOT_CONNECTED);
  int w = g.tw(st), x = 408 - w;
  if (d.live || d.scanning) g.glow(x - 12, 20, 11, sc, .25f + .45f * beat(d, 2200));
  g.disc(x - 12, 20, 3.6f, sc); g.text(st, x, 21, INK);
  btn(g, d, {424, 7, 44, 26}, L(T_LANG_BTN), PLAIN, F13);
}

inline void tabs(Gfx &g, const SvcData &d, int page) {
  card(g, 8, 267, 464, 47, 15, 0x1A2E44, 0x0C1623);
  const float w = 464 / float(PG_TABS);
  auto mid = [&](float i) { return 8 + w * (i + .5f); };
  float e = out3(since(d.t, d.pageAt, -60, 240)), px = mid(d.prevTab + (page - d.prevTab) * e);
  g.aura(px - 34, 271, 68, 39, 12, 10, MINT, .16f);
  g.box(px - 34, 271, 68, 39, 12, 0x1F6F74, 0x123B48, .95f); g.rim(px - 34, 271, 68, 39, 12, MINT, .85f);
  for (int i = 0; i < PG_TABS; i++) {
    float on = unit(1 - std::fabs(px - mid(i)) / (w * .6f));
    icon(g, i, mid(i), 282, mix(0x86A0B8, 0x7DFFE2, on));
    g.font(F13); g.text(tabName(i), int(mid(i)), 302, mix(0xA3B8CC, 0xFFFFFF, on), CENTER);
  }
}

// scale a history to 0..1 with a minimum span so noise stays flat
inline int spark(const float *h, int n, float span, float *o) {
  if (n < 2) return 0;
  float a = h[0], b = h[0];
  for (int i = 1; i < n; i++) { a = std::min(a, h[i]); b = std::max(b, h[i]); }
  float m = (a + b) / 2, s = std::max(span, (b - a) * 1.15f);
  for (int i = 0; i < n; i++) o[i] = unit((h[i] - m) / s + .5f);
  return n;
}

// ---- HOME ----
inline void pageHome(Gfx &g, const SvcData &d) {
  float mn, mx, avg; int imn, imx; cellStats(d, mn, mx, imn, imx, avg);
  int diff = mx > 0 ? int((mx - mn) * 1000 + .5f) : 0;
  bool live = d.live;
  const float cx = 112, cy = 143;
  float e = d.lite || d.calm ? 1 : out3(since(d.t, d.pageAt, 0, 520));
  int soc = live ? int(d.soc + .5f) : -1;
  Col c0 = soc >= 0 && soc <= 15 ? REDD : soc >= 0 && soc <= 35 ? FIRE : SKY, c1 = soc >= 0 && soc <= 15 ? RED : soc >= 0 && soc <= 35 ? AMBER : MINT;
  g.group();
  if (live) g.glow(cx, cy, 116, c1, .18f);
  // one segment per cell around the ring, the weak one stands out
  int n = live && d.cellCount ? d.cellCount : 20;
  bool weak = live && diff > 40;
  for (int i = 0; i < n; i++) {
    float gap = 5.f / 580;
    bool low = weak && i == imn;
    float lv = live && mx > mn ? (d.cells[i] - mn) / (mx - mn) : .5f, r = 93 + (low ? 2 * beat(d, 1100) : 0);
    if (low) g.ring(cx, cy, r, 13, i / float(n) + gap, (i + 1) / float(n) - gap, FIRE, FIRE, .25f + .30f * beat(d, 1100));
    g.ring(cx, cy, r, low ? 8 : 5, i / float(n) + gap, (i + 1) / float(n) - gap, low ? AMBER : live ? mix(0x1F6F86, 0x3FD6C4, lv) : 0x22384F, low ? FIRE : live ? mix(0x1F6F86, 0x3FD6C4, lv) : 0x22384F);
  }
  g.ring(cx, cy, 76, 13, 0, 1, 0x101F30, 0x101F30);
  g.ring(cx, cy, 82.5f, 1, 0, 1, EDGE, EDGE, .22f);
  if (soc > 0) {
    float s = std::min(soc, 100) / 100.f * e * .9999f, q = s * 6.2831853f;
    g.ring(cx, cy, 76, 11, 0, s, c0, c1);
    g.glow(cx + 76 * std::sin(q), cy - 76 * std::cos(q), 20, c1, .55f); g.disc(cx + 76 * std::sin(q), cy - 76 * std::cos(q), 3.2f, 0xFFFFFF, .95f);
  }
  // energy running round the inside: clockwise = charging, faster = more current
  float amp = std::fabs(d.current);
  if (live && amp > .3f && !d.calm) {
    int per = int(4200 - std::min(3000.f, amp * 60)); float p = float(d.t % per) / per; if (d.current < 0) p = 1 - p;
    for (int k = 0; k < 3; k++) { float a0 = p + k / 3.f, l = .10f; g.ring(cx, cy, 63, 2.6f, a0, a0 + l, d.current < 0 ? AMBER : c0, d.current < 0 ? 0x3A2A12 : MINT, .85f); }
  }
  g.font(F54); std::string s = soc < 0 ? "--" : std::to_string(soc); int w = g.tw(s);
  g.text(s, cx - (soc < 0 ? 0 : 7), cy - 3, INK, CENTER);
  if (soc >= 0) { g.font(F18); g.text("%", int(cx - 7 + w / 2 + 3), cy + 8, SOFT); }
  g.font(F13);
  if (live) {
    g.text(fmt(d.capacity, 1) + " / " + fmt(d.full > 0 ? d.full : d.capacity, 0) + " Ah", cx, cy + 32, SOFT, CENTER);
    g.text("MOS " + fmt(d.tMos, 0) + "°   T1 " + fmt(d.t1, 0) + "°   T2 " + fmt(d.t2, 0) + "°", cx, 254, d.tMos > 80 ? AMBER : SOFT, CENTER);
  }
  // readings with their last half minute
  float o[SvcData::HN];
  struct Row { const char *k; std::string v; const char *u; Col c; const float *h; float span; };
  Row rows[3] = {{L(T_TOTAL_V), live ? fmt(d.voltage, 2) : "--", "V", INK, d.hv, .4f}, {d.current > .3f ? tr("กำลังชาร์จ", "Charging") : d.current < -.3f ? tr("กำลังจ่ายไฟ", "Discharging") : L(T_CURRENT), live ? fmt(d.current, 1) : "--", "A", live && d.current < -.3f ? AMBER : live && d.current > .3f ? OKG : INK, d.hi, 3},
                 {L(T_CELL_DIFF), live ? std::to_string(diff) : "--", "mV", diff > 40 ? AMBER : INK, d.hd, 12}};
  for (int i = 0; i < 3; i++) {
    int x = 222, y = 44 + i * 52;
    card(g, x, y, 246, 48);
    int m = live ? spark(rows[i].h, d.hn, rows[i].span, o) : 0;
    Col lc = i == 1 ? (d.current < -.3f ? AMBER : MINT) : i == 2 && diff > 40 ? AMBER : i ? MINT : SKY;
    if (m) g.area(x + 136, y + 9, 98, 30, o, m, lc, .95f, .34f, 1.8f);
    g.font(F13); g.text(rows[i].k, x + 14, y + 11, SOFT);
    g.font(F26); int vw = g.tw(rows[i].v); g.text(rows[i].v, x + 14, y + 33, rows[i].c);
    if (live) { g.font(F13); g.text(rows[i].u, x + 14 + vw + 5, y + 37, SOFT); }
  }
  // what needs attention (tap opens the right page)
  int x = 222, y = 202, bw = 246, h = 58;
  auto al = alerts(d);
  if (!d.connected) btn(g, d, {x, y, bw, h}, tr("แตะเพื่อเลือก BMS", "Tap to choose a BMS"), PRIMARY, F18);
  else if (!al.empty()) {
    int m = al.size() > 1 ? 2 : 1;
    for (int i = 0; i < m; i++) {
      float hh = m == 1 ? h : 28, yy = y + i * 30;
      const Alert &q = al[i];
      g.aura(x, yy, bw, hh, 10, 9, q.bad ? RED : AMBER, .12f + .20f * beat(d, 1600));
      g.box(x, yy, bw, hh, 10, q.bad ? 0xF2505A : 0xFFC457, q.bad ? 0xAE2238 : 0xF08A1C); g.rim(x, yy, bw, hh, 10, 0xFFFFFF, .55f);
      Col ink = q.bad ? 0xFFFFFF : 0x241300;
      g.font(m == 1 ? F15 : F13); if (g.tw(q.text) > bw - 44) g.font(F13);
      g.text(q.text, x + 12, int(yy + (m == 1 ? 21 : 15)), ink);
      if (m == 1) { g.font(F13); g.text(tr("แตะเพื่อดู", "Tap to open"), x + 12, int(yy + 42), ink); }
      if (i == 1 && al.size() > 2) g.text("+" + std::to_string(al.size() - 2), x + bw - 11, int(yy + 15), ink, RIGHT);
      else { float ax = x + bw - 16, ay = yy + hh / 2; g.line(ax - 3, ay - 4, ax + 1, ay, 2, ink); g.line(ax + 1, ay, ax - 3, ay + 4, 2, ink); }
    }
  } else {
    bool all = live && !d.params.empty();
    card(g, x, y, bw, h);
    float bx = x + 30, by = y + h / 2;
    if (all) {
      float k = back(since(d.t, d.pageAt, 420, 420)), q = out3(since(d.t, d.pageAt, 600, 300));
      g.glow(bx, by, 30, OKG, .35f); g.disc(bx, by, 14 * k, OKG);
      if (q > 0) { g.line(bx - 6, by, bx - 6 + 4.5f * std::min(1.f, q * 2), by + 4.5f * std::min(1.f, q * 2), 2.8f, 0x04250F); if (q > .5f) g.line(bx - 1.5f, by + 4.5f, bx - 1.5f + 8 * (q * 2 - 1), by + 4.5f - 9 * (q * 2 - 1), 2.8f, 0x04250F); }
    } else g.ring(bx, by, 11, 3, loop(d, 1200), loop(d, 1200) + .7f, 0x1B3147, SOFT);
    g.font(F15); g.text(!live ? L(T_WAITING) : all ? tr("ไม่พบสิ่งผิดปกติ", "Nothing unusual found") : tr("เซลล์ปกติ", "Cells look fine"), x + 56, all || !live ? int(by) : y + 20, INK);
    if (live && !all) { g.font(F13); g.text(d.family == 4 ? tr("DALY: ตรวจค่าตั้งไม่ได้", "DALY: settings not checked") : tr("ยังไม่ได้อ่านค่าตั้ง BMS", "Settings not read yet"), x + 56, y + 41, SOFT); }
  }
  g.group();
}

inline void noData(Gfx &g, const SvcData &d) {
  g.ring(240, 128, 24, 4, 0, 1, 0x182A3D, 0x182A3D); if (d.connected) g.ring(240, 128, 24, 4, loop(d, 1300), loop(d, 1300) + .35f, SKY, MINT);
  else icon(g, PG_LOAD, 240, 128, SOFT);
  g.font(F15); g.text(d.connected ? L(T_WAITING) : tr("ยังไม่ได้ต่อ BMS", "No BMS connected"), 240, 176, INK, CENTER);
  if (!d.connected) { g.font(F13); g.text(tr("ไปที่ ตั้งค่า แล้วแตะ เลือก BMS", "Open Setup, then Select BMS"), 240, 200, SOFT, CENTER); }
  g.group();
}

// ---- CELLS: one glass tube per cell ----
inline void pageCells(Gfx &g, const SvcData &d) {
  if (!d.live || !d.cellCount) { noData(g, d); return; }
  float mn, mx, avg; int imn, imx; cellStats(d, mn, mx, imn, imx, avg);
  int diff = mx > 0 ? int((mx - mn) * 1000 + .5f) : 0;
  card(g, 12, 42, 456, 40);
  struct S { std::string k, v; Col c; } top[4] = {{std::string(L(T_MIN)) + " #" + std::to_string(imn + 1), fmt(mn, 3) + " V", diff > 40 ? AMBER : INK}, {std::string(L(T_MAX)) + " #" + std::to_string(imx + 1), fmt(mx, 3) + " V", INK}, {L(T_AVG_LINE), fmt(avg, 3) + " V", INK}, {L(T_CELL_DIFF), std::to_string(diff) + " mV", diff > 40 ? AMBER : INK}};
  for (int i = 0; i < 4; i++) {
    int x = 12 + i * 114;
    if (i) g.line(x, 51, x, 73, 1, EDGE, .3f);
    g.font(F13); g.text(top[i].k, x + 14, 53, SOFT); g.font(F15); g.text(top[i].v, x + 14, 70, top[i].c);
  }
  int n = std::min(32, d.cellCount), rows = n > 10 ? 2 : 1, per = (n + rows - 1) / rows;
  float pitch = 456.f / per, w = std::min(34.f, pitch - 8), h = rows == 2 ? 62 : 138;
  bool vals = pitch >= 37;
  for (int i = 0; i < n; i++) {
    int r = i / per, k = i % per;
    float x = 12 + pitch * (k + .5f) - w / 2, y = 91 + r * 87;
    bool low = i == imn && diff > 40;
    float lv = mx - mn > .0005f ? .20f + .66f * (d.cells[i] - mn) / std::max(.012f, mx - mn) : .7f;
    if (mx - mn < .012f) lv += .14f;
    if (d.cells[i] <= 0) lv = 0;
    g.group(low && !d.calm ? -1.5f * beat(d, 1400) : 0);
    if (low) g.aura(x, y, w, h, 9, 11, FIRE, .20f + .35f * beat(d, 1400));
    g.tube(x, y, w, h, 9, std::min(.92f, lv), (d.lite ? .25f : loop(d, 2600)) + i * .13f, low ? 0xFFC24A : i == imx ? 0x8DF7FF : 0x3FD8F0, low ? 0xE2470C : i == imx ? 0x1C8DF2 : 0x1558D6);
    g.group();
    g.font(F13); g.text(std::to_string(i + 1), int(x + w / 2), int(y + h - 11), 0xFFFFFF, CENTER);
    if (vals) g.text(fmt(d.cells[i], 3), int(x + w / 2), int(y + h + 10), low ? AMBER : i == imx ? 0x9CF3FF : 0xC3D3E2, CENTER);
  }
}

// ---- CODES ----
inline void pageCodes(Gfx &g, const SvcData &d) {
  g.font(F18); g.text(L(T_RECOVER_TITLE), 240, 54, INK, CENTER);
  g.font(F13); g.text(d.connected ? d.model + " · " + L(T_CONNECTED) : std::string(L(T_NOT_CONNECTED)), 240, 75, SOFT, CENTER);
  bool have = !d.codeBt.empty() || !d.codeSet.empty();
  for (int i = 0; i < 2; i++) {
    int y = 90 + i * 74;
    card(g, 12, y, 456, 67, 14);
    g.disc(46, y + 33, 19, 0x14455A); g.ring(46, y + 33, 19, 1.2f, 0, 1, MINT, MINT, .5f); icon(g, i ? PG_PARAM : PG_CODES, 46, y + 33, 0x7DFFE2);
    const std::string &v = i ? d.codeSet : d.codeBt;
    g.font(F13); g.text(L(i ? T_PARAM_CODE : T_BT_CODE), 80, y + 17, SOFT);
    g.font(F26); g.text(v.empty() ? "- - - -" : v, 80, y + 43, v.empty() ? FAINT : INK);
  }
  g.font(F13); g.text(have ? L(T_RECOVER_HINT) : L(T_NO_CODE_YET), 240, 250, have ? SOFT : AMBER, CENTER);
  g.group();
}

// ---- LOAD test: readings before the load against the worst ones under it ----
inline void pageLoad(Gfx &g, const SvcData &d) {
  const LoadTest &t = d.lt;
  if (!d.live && !t.have) { noData(g, d); return; }
  card(g, 12, 44, 104, 70, 16); card(g, 364, 44, 104, 70, 16);
  float amp = std::fabs(d.current); bool run = d.live && amp > .3f, chg = d.current > 0;
  Col fc = chg ? OKG : AMBER;
  g.tube(26, 54, 26, 50, 7, unit(d.soc / 100) * .92f, d.lite ? .25f : loop(d, 2600), 0x3FD8F0, 0x1558D6); g.box(34, 50, 10, 4, 1, 0x86A9C8, 0x5B7C99);
  g.font(F18); g.text(std::to_string(int(d.soc + .5f)) + "%", 62, 71, INK); g.font(F13); g.text(tr("แบต", "Pack"), 62, 92, SOFT);
  if (run) g.aura(364, 44, 104, 70, 16, 10, fc, .10f + .16f * beat(d, 1500));
  g.font(F26); g.text(d.live ? fmt(d.voltage * amp / 1000, 2) : "--", 416, 70, run ? fc : INK, CENTER); g.font(F13); g.text(chg && run ? tr("kW เข้าแบต", "kW in") : tr("kW ที่โหลด", "kW to load"), 416, 96, SOFT, CENTER);
  g.line(124, 79, 356, 79, 9, 0x101F30); g.line(124, 79, 356, 79, 2, run ? fc : 0x2A4058, run ? .35f : 1);
  if (run) for (int k = 0; k < 5; k++) { // charge moving along the cable
    int per = int(2600 - std::min(1700.f, amp * 30)); float p = d.calm ? k / 5.f + .1f : float((d.t + k * per / 5) % per) / per; if (chg) p = 1 - p;
    float x = 126 + p * 228, a = unit(std::min(p, 1 - p) * 8);
    g.line(x - (chg ? -16 : 16), 79, x, 79, 3, fc, .55f * a); g.glow(x, 79, 11, fc, .6f * a); g.disc(x, 79, 2.8f, 0xFFFFFF, a);
  }
  g.font(F26); g.text(d.live ? fmt(d.current, 1) + " A" : "--", 240, 57, run ? fc : INK, CENTER);
  g.font(F15); g.text(d.live ? fmt(d.voltage, 2) + " V" : "--", 240, 102, INK, CENTER);
  card(g, 12, 120, 226, 93);
  float o[SvcData::HN]; int m = spark(d.hv, d.hn, .6f, o);
  if (m) g.area(20, 146, 210, 58, o, m, t.running ? MINT : SKY, 1, .36f, 2.2f);
  g.font(F13);
  if (t.running) { g.disc(25, 134, 4, RED, .4f + .6f * beat(d, 900)); g.text(std::to_string(t.dur / 1000) + tr(" วิ  เปิดโหลดได้เลย", " s  add the load"), 36, 134, INK); }
  else g.text(t.have ? std::string(tr("จบแล้ว ใช้เวลา ", "Done, ")) + std::to_string(t.dur / 1000) + tr(" วิ", " s") : tr("กดเริ่มก่อน แล้วเปิดโหลด", "Press Start, then add load"), 22, 134, t.have ? OKG : SOFT);
  card(g, 246, 120, 222, 93);
  bool h = t.have || t.running; float dI = std::fabs(t.iAtMin - t.i0), sag = t.v0 - t.vMin;
  struct R { const char *n; std::string a, b; bool hot; } r[5] = {{L(T_TOTAL_V), h ? fmt(t.v0, 2) : "-", h ? fmt(t.vMin, 2) : "-", false},
      {tr("ต่างเซลล์ mV", "Cell diff mV"), h ? std::to_string(t.diff0) : "-", h ? std::to_string(t.diffMax) : "-", h && t.diffMax > 50},
      {"MOS °C", h ? fmt(t.mos0, 0) : "-", h ? fmt(t.mosMax, 0) : "-", h && t.mosMax > 80},
      {tr("เซลล์อ่อนสุด", "Weakest cell"), "", h && t.weak >= 0 ? "#" + std::to_string(t.weak + 1) : "-", false},
      {tr("ต้านทาน mOhm", "Resist. mOhm"), "", h && dI >= 3 && sag > 0 ? fmt(sag / dI * 1000, 0) : "-", false}};
  g.text(L(T_BEFORE), 406, 129, SOFT, RIGHT); g.text(tr("แย่สุด", "Worst"), 458, 129, SOFT, RIGHT);
  for (int i = 0; i < 5; i++) { int y = 144 + i * 15; g.text(r[i].n, 257, y, SOFT); g.text(r[i].a, 406, y, SOFT, RIGHT); g.text(r[i].b, 458, y, r[i].hot ? AMBER : INK, RIGHT); }
  btn(g, d, R_START, t.running ? L(T_STOP) : L(T_START), t.running ? DANGER : PRIMARY, F18, 1);
  btn(g, d, R_CLEAR, tr("ล้างผล", "Clear"), h ? PLAIN : OFF, F15, 1);
  g.group();
}

// ---- BMS SETTINGS: switches on top, four values a page ----
inline void pageParam(Gfx &g, const SvcData &d) {
  if (!d.connected) { noData(g, d); return; }
  static const char *const TH[3] = {"ชาร์จ", "จ่าย", "บาลานซ์"}, *const EN[3] = {"Charge", "Dischg", "Balance"};
  for (int i = 0; i < 3; i++) {
    Rect r = rSwitch(i); float on = d.sw[i] ? 1 : 0, q = out3(since(d.t, d.swAt[i], 0, 260)); if (d.swAt[i]) on = d.sw[i] ? q : 1 - q;
    card(g, r.x, r.y, r.w, r.h, 11);
    g.font(F15); if (g.tw(tr(TH[i], EN[i])) > 54) g.font(F13);
    g.text(tr(TH[i], EN[i]), r.x + 10, r.y + 18, d.swHave[i] ? INK : FAINT);
    float x = r.x + r.w - 41, y = r.y + 9;
    if (!d.swHave[i]) { g.box(x, y, 32, 17, 8.5f, 0x1B2C3F, 0x1B2C3F); continue; }
    g.box(x, y, 32, 17, 8.5f, mix(0xD23B4B, 0x36E08C, on), mix(0x94213A, 0x15A968, on)); g.rim(x, y, 32, 17, 8.5f, 0xFFFFFF, .4f);
    g.disc(x + 8.5f + 15 * on, y + 8.5f, 6.4f, 0xFFFFFF);
  }
  if (d.params.empty()) {
    g.font(F15); g.text(d.family == 4 ? tr("DALY แก้ได้เฉพาะสวิตช์ด้านบน", "DALY: only the switches above") : tr("ยังไม่ได้อ่านค่าจาก BMS", "Settings not read yet"), 240, 140, SOFT, CENTER);
    if (d.family != 4) btn(g, d, R_READ, tr("อ่านค่า", "Read"), PRIMARY, F18);
    g.group(); return;
  }
  int pages = ((int)d.params.size() + PROWS - 1) / PROWS;
  btn(g, d, R_PPREV, "<", d.paramPage ? PLAIN : OFF, F18); btn(g, d, R_PNEXT, ">", d.paramPage < pages - 1 ? PLAIN : OFF, F18);
  g.font(F13); g.text(std::to_string(d.paramPage + 1) + "/" + std::to_string(pages), 410, 60, SOFT, CENTER);
  for (int k = 0; k < PROWS; k++) {
    int i = d.paramPage * PROWS + k;
    if (i >= (int)d.params.size()) break;
    const Param &p = d.params[i]; Rect r = rRow(k);
    const Issue *is = nullptr;
    for (auto &q : d.issues) if (q.idx == i && (!is || (q.bad && !is->bad))) is = &q;
    Col ic = is ? (is->bad ? RED : AMBER) : INK;
    if (is) g.aura(r.x, r.y, r.w, r.h, 11, 6, ic, .10f + .16f * beat(d, 1700));
    card(g, r.x, r.y, r.w, r.h, 11, is ? mix(CARD0, ic, .20f) : CARD0, is ? mix(CARD1, ic, .10f) : CARD1);
    if (is) g.rim(r.x, r.y, r.w, r.h, 11, ic, .8f);
    g.font(F15); if (g.tw(tr(p.th, p.en)) > 196) g.font(F13);
    g.text(tr(p.th, p.en), r.x + 13, r.y + 14, is ? mix(ic, 0xFFFFFF, .35f) : INK);
    g.font(F13); g.text(p.have ? std::string(tr("ตอนนี้ ", "Now ")) + fmt(p.cur, p.dec) + " " + p.unit : tr("ยังไม่ได้อ่าน", "Not read"), r.x + 13, r.y + 32, SOFT);
    if (!p.have) continue;
    bool ch = d.pset[i];
    btn(g, d, rMinus(k), "-", PLAIN, F18, 5); btn(g, d, rPlus(k), "+", PLAIN, F18, 5);
    g.font(F18); g.text(fmt(ch ? d.pend[i] : p.cur, p.dec), 306, r.y + r.h / 2 + 1, ch ? MINT : INK, CENTER);
    btn(g, d, rSet(k), L(T_WRITE), ch ? PRIMARY : OFF, F15, 5);
  }
  g.group();
}

// ---- CONNECT: Bluetooth scan result ----
inline void pageConnect(Gfx &g, const SvcData &d) {
  btn(g, d, R_SCAN, d.scanning ? tr("กำลังค้นหา...", "Scanning...") : tr("ค้นหา", "Scan"), d.scanning ? PLAIN : PRIMARY);
  btn(g, d, R_AUTO, tr("หาอัตโนมัติ", "Auto find"), PLAIN); btn(g, d, R_STOP, tr("ตัดการต่อ", "Disconnect"), d.mac.empty() ? OFF : PLAIN);
  if (d.devs.empty()) {
    const float cx = 240, cy = 158;
    for (int k = 0; k < 3; k++) { float p = d.scanning ? loop(d, 2400) + k / 3.f : k / 3.f + .2f; p -= std::floor(p); g.ring(cx, cy, 16 + 44 * p, 1.8f, 0, 1, MINT, SKY, (1 - p) * (d.scanning ? .9f : .3f)); }
    g.glow(cx, cy, 34, SKY, .5f); g.disc(cx, cy, 15, 0x1D6FD1);
    g.line(cx, cy - 8, cx, cy + 8, 2, INK); g.line(cx, cy - 8, cx + 4.5f, cy - 4, 2, INK); g.line(cx + 4.5f, cy - 4, cx - 4.5f, cy + 4, 2, INK); g.line(cx, cy + 8, cx + 4.5f, cy + 4, 2, INK); g.line(cx + 4.5f, cy + 4, cx - 4.5f, cy - 4, 2, INK);
    g.font(F15); g.text(d.scanning ? tr("กำลังค้นหา BMS ใกล้ตัว", "Looking for a BMS nearby") : tr("กด ค้นหา เพื่อหา BMS ใกล้ตัว", "Press Scan to find a BMS nearby"), 240, 232, INK, CENTER);
    g.font(F13); g.text(tr("ปิดแอป BMS ในมือถือก่อน ไม่งั้นจะต่อไม่ได้", "Close the BMS app on your phone first"), 240, 252, SOFT, CENTER);
    g.group(); return;
  }
  for (int k = 0; k < DROWS; k++) {
    int i = d.devPage * DROWS + k;
    if (i >= (int)d.devs.size()) break;
    const Dev &v = d.devs[i]; Rect r = rDev(k); bool cur = v.mac == d.mac;
    card(g, r.x, r.y, r.w, r.h, 11, cur ? 0x1C5560 : CARD0, cur ? 0x103040 : CARD1);
    if (cur) g.rim(r.x, r.y, r.w, r.h, 11, MINT, .9f);
    for (int b = 0; b < 4; b++) { bool on = v.rssi > -92 + b * 12; g.line(r.x + 16 + b * 6, r.y + 28, r.x + 16 + b * 6, r.y + 24 - b * 4, 3.2f, on ? (v.candidate ? MINT : SOFT) : 0x2B4058); }
    g.font(F15); g.text(v.name.empty() ? tr("(ไม่มีชื่อ)", "(no name)") : v.name.size() > 24 ? v.name.substr(0, 24) : v.name, r.x + 50, r.y + 13, v.candidate ? INK : SOFT);
    std::string low = v.mac; Col lc = SOFT;
    if (cur && !d.live && d.link >= 3) { lc = AMBER; low = d.link == 4 ? tr("ต่อได้ แต่ไม่พบช่องข้อมูล BMS", "Linked, but no BMS data channel") : std::string(tr("ต่อไม่ติด กำลังลองใหม่ รหัส ", "No connection, trying again. Code ")) + std::to_string(d.linkErr); }
    else if (cur && !d.live && d.link == 2) low = tr("ต่อติดแล้ว รอข้อมูลจาก BMS", "Linked, waiting for BMS data");
    g.font(F13); g.text(low, r.x + 50, r.y + 30, lc);
    if (cur && !d.live) { g.ring(r.x + r.w - 20, r.y + 20, 8, 2.4f, loop(d, 1000), loop(d, 1000) + .6f, 0x1B3147, MINT); g.text(tr("กำลังต่อ", "Connecting"), r.x + r.w - 38, r.y + 21, INK, RIGHT); }
    else g.text(cur ? L(T_CONNECTED) : v.candidate ? tr("แตะเพื่อต่อ", "Tap to connect") : std::to_string(v.rssi) + " dBm", r.x + r.w - 14, r.y + 21, cur ? OKG : v.candidate ? 0x7DFFE2 : SOFT, RIGHT);
  }
  if (d.devs.size() > DROWS) { btn(g, d, R_DUP, "<", d.devPage ? PLAIN : OFF, F18); btn(g, d, R_DDOWN, ">", (d.devPage + 1) * DROWS < (int)d.devs.size() ? PLAIN : OFF, F18); }
  g.group();
}

inline void pageSetup(Gfx &g, const SvcData &d) {
  const char *const K[S_COUNT] = {L(T_SELECT_BMS), L(T_LANGUAGE), tr("กลับด้านจอ", "Flip screen"), L(T_BRIGHTNESS), tr("เสียง", "Volume"), L(T_RESTART), tr("ตั้งจอสัมผัส", "Calibrate touch"), tr("เสียงพูด", "Thai voice")};
  for (int i = 0; i < S_COUNT; i++) {
    if (!hasSetup(i, d.canCal, d.canSnd)) continue;
    Rect r = rSetup(i, d.canCal, d.canSnd); int my = r.y + r.h / 2, e = r.x + r.w;
    card(g, r.x, r.y, r.w, r.h, 13);
    if (d.tapAt && r.hit(d.tapX, d.tapY)) { float p = 1 - since(d.t, d.tapAt, 0, 260); if (p > 0) g.box(r.x, r.y, r.w, r.h, 13, MINT, MINT, p * .25f); }
    bool two = i == S_RESTART && r.w < 300; // half width: version goes underneath
    g.font(F15); g.text(K[i], r.x + 16, two ? my - 9 : my + 1, INK);
    if (i == S_BMS) g.text(d.connected ? d.model : L(T_NOT_CONNECTED), e - 32, my + 1, 0x7DFFE2, RIGHT);
    if (i == S_LANG) g.text(uiLang ? "English" : "ไทย", e - 32, my + 1, 0x7DFFE2, RIGHT);
    if (i == S_RESTART) { g.font(F13); g.text(d.firmware, two ? r.x + 16 : e - 16, two ? my + 12 : my + 1, SOFT, two ? LEFT : RIGHT); }
    if (i == S_BRIGHT || i == S_VOL) for (int b = 0, wide = r.w > 300; b < 5; b++) { bool on = b < (i == S_VOL ? d.vol : d.bright); g.box(wide ? e - 176 + b * 29 : e - 118 + b * 18, my - (wide ? 8 : 7), wide ? 24 : 14, wide ? 16 : 14, wide ? 5 : 4, on ? 0x4DF5D2 : 0x22374D, on ? 0x17B9A6 : 0x192A3C); }
    if (i == S_FLIP || i == S_TALK) {
      float on = (i == S_FLIP ? d.flip : d.talk && d.vol) ? 1 : 0, x = e - 60, y = my - 12;
      g.box(x, y, 44, 24, 12, mix(0x2A3F55, 0x4DF5D2, on), mix(0x1B2C3F, 0x17B9A6, on)); g.rim(x, y, 44, 24, 12, 0xFFFFFF, .4f); g.disc(x + 12 + 20 * on, my, 9, 0xFFFFFF);
    } else if (i != S_RESTART) { float x = e - 17, y = my; g.line(x - 2, y - 5, x + 3, y, 2, SOFT); g.line(x + 3, y, x - 2, y + 5, 2, SOFT); }
  }
  g.group();
}

inline void overlay(Gfx &g, const SvcData &d) {
  if (d.dlg.active) {
    g.group(); g.dim(.62f);
    g.aura(40, 58, 400, 196, 20, 16, SKY, .22f); g.box(40, 58, 400, 196, 20, 0x223A54, 0x0E1A29); g.rim(40, 58, 400, 196, 20, 0xB5DCFF, .75f, 1.2f);
    g.font(F15); g.text(d.dlg.title, 240, 82, SOFT, CENTER);
    size_t k = d.dlg.line.find("  >  ");
    g.font(F26); bool big = d.dlg.kind == 0 && g.tw(d.dlg.line) < 350; g.font(big ? F26 : F18);
    if (k == std::string::npos) g.text(d.dlg.line, 240, 120, INK, CENTER);
    else { // old value, arrow, new value
      std::string a = d.dlg.line.substr(0, k), b = d.dlg.line.substr(k + 5); int wa = g.tw(a), wb = g.tw(b), x = 240 - (wa + wb + 54) / 2;
      g.text(a, x, 120, SOFT); g.text(b, x + wa + 54, 120, 0x7DFFE2);
      float ax = x + wa + 16; g.line(ax, 120, ax + 20, 120, 2.4f, SOFT); g.line(ax + 14, 114, ax + 20, 120, 2.4f, SOFT); g.line(ax + 14, 126, ax + 20, 120, 2.4f, SOFT);
    }
    g.font(F13); g.text(d.dlg.note, 240, 158, AMBER, CENTER);
    btn(g, d, R_NO, L(T_CANCEL), PLAIN, F18); btn(g, d, R_YES, L(T_CONFIRM), PRIMARY, F18);
    g.group();
  } else if (!d.toast.empty()) {
    Col c0 = d.toastKind == 1 ? 0x45E896 : d.toastKind == 2 ? 0xF2505A : 0x35536F, c1 = d.toastKind == 1 ? 0x17A864 : d.toastKind == 2 ? 0xAE2238 : 0x1D3247, ink = d.toastKind == 1 ? 0x03240F : 0xFFFFFF;
    g.group();
    g.aura(20, 222, 440, 38, 14, 10, c0, .28f); g.box(20, 222, 440, 38, 14, c0, c1); g.rim(20, 222, 440, 38, 14, 0xFFFFFF, .5f);
    if (d.toastKind == 0) g.ring(42, 241, 8, 2.4f, loop(d, 1000), loop(d, 1000) + .6f, c1, 0xFFFFFF);
    else if (d.toastKind == 1) { g.line(36, 241, 40, 245, 2.6f, ink); g.line(40, 245, 48, 236, 2.6f, ink); }
    else { g.line(37, 236, 47, 246, 2.6f, ink); g.line(47, 236, 37, 246, 2.6f, ink); }
    g.font(F15); if (g.tw(d.toast) > 390) g.font(F13);
    g.text(d.toast, 60, 242, ink); g.group();
  }
  if (d.tapAt) { float p = since(d.t, d.tapAt, 0, 340); if (p < 1) g.glow(d.tapX, d.tapY, 12 + 34 * out3(p), 0xBFFFF2, .34f * (1 - p)); }
}

inline void render(Gfx &g, const SvcData &d, int page) {
  g.group();
  g.backdrop(0x101E2F, 0x04080E, 112, 130, 330, 0x1D6C8C, .42f);
  header(g, d);
  switch (page) {
    case PG_HOME: pageHome(g, d); break;
    case PG_CELLS: pageCells(g, d); break;
    case PG_LOAD: pageLoad(g, d); break;
    case PG_PARAM: pageParam(g, d); break;
    case PG_CODES: pageCodes(g, d); break;
    case PG_SETUP: pageSetup(g, d); break;
    case PG_CONNECT: pageConnect(g, d); break;
  }
  g.group();
  tabs(g, d, page == PG_CONNECT ? PG_SETUP : page);
  overlay(g, d);
}

// ---- power-on: the bolt strikes, the name opens out from it ----
static const uint32_t SPLASH_MS = 2300;
inline void splash(Gfx &g, uint32_t t) {
  auto s = [&](int a, int n) { return unit((float(t) - a) / n); };
  float fl = s(330, 60) * (1 - out3(s(390, 620)));
  const int X = 66, Y = 98; const float bx = X + LOGO_L_BX + 39, by = Y + LOGO_L_BY + 44;
  g.group();
  g.backdrop(0x0B1522, 0x030509, int(bx), int(by), 360, 0x2A6FA0, .32f); // stands still: only what is near the bolt is repainted
  g.glow(bx, by, 92, GOLD, .20f * s(330, 200) + .55f * fl);
  for (int k = 0; k < 2; k++) { float p = out3(s(350 + k * 110, 900)); if (p > 0 && p < 1) g.ring(bx, by, 26 + 74 * p, 2.5f - k, 0, 1, GOLD, 0xFFF3C0, (1 - p) * .75f); }
  if (t >= 370) {
    float cut = 24 + 210 * out3(s(370, 620)), sw = t < 1150 || t > 1900 ? -1000 : X - 60 + (t - 1150) * .62f;
    g.mask(LOGO_L_LET, X, Y + LOGO_L_LY, 0xFFFFFF, 0xA9BED2, 1, sw, bx, cut);
  }
  float in = s(120, 220); in = in * in; // falls along its own slant
  if (t > 100) {
    float ox = (1 - in) * 120, oy = -(1 - in) * 190;
    if (in < 1) g.line(bx + ox, by + oy, bx + ox + 70, by + oy - 110, 7, GOLD, .35f * in);
    g.mask(LOGO_L_BOLT, X + LOGO_L_BX + ox, Y + LOGO_L_BY + oy, mix(0xFFE672, 0xFFFFFF, fl), mix(0xFFA900, 0xFFFFFF, fl), 1, t < 1150 || t > 1900 ? -1000 : X - 60 + (t - 1150) * .62f);
  }
  float a = s(850, 400); g.group((1 - out3(a)) * 10, a);
  g.font(F15); static const char *const W = "SERVICE"; for (int i = 0; i < 7; i++) g.text(std::string(1, W[i]), 240 + (i - 3) * 24, 214, 0xC9D8E6, CENTER);
  g.line(150, 246, 330, 246, 3, 0x1B2C3F); float p = out3(s(900, 1250)); if (p > 0) { g.line(150, 246, 150 + 180 * p, 246, 3, MINT); g.glow(150 + 180 * p, 246, 12, MINT, .7f); }
  g.group();
}
} // namespace svc
