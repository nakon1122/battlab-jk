// BATTLAB Service UI — self-contained dark/bilingual screen renderer.
// Pure drawing: it takes an LGFX canvas + a SvcData snapshot and paints one
// page. The device build (svc.cpp) and the PC renderer (tools/sim/sim_svc.cpp)
// share this file, so what the PC renders is exactly what the board shows.
#pragma once
#include <LovyanGFX.hpp>
#include <vector>
#include <string>
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cmath>
#include "ui_fonts.h"
#include "ui_i18n.h"
#include "svc_check.h"

namespace svc {

// --- Kanit smooth fonts (Latin + Thai), loaded from flash. Same set as the cloud screen.
static const lgfx::IFont *F_R15 = &fonts::Font0, *F_S15 = &fonts::Font0, *F_S12 = &fonts::Font0,
                         *F_R19 = &fonts::Font0, *F_B19 = &fonts::Font0, *F_B27 = &fonts::Font0,
                         *F_B36 = &fonts::Font0, *F_B84 = &fonts::Font0;
inline void fontsInit() {
  static lgfx::PointerWrapper w[8];
  static lgfx::VLWfont v[8];
  const uint8_t *src[8] = {VLW_R15, VLW_S15, VLW_S12, VLW_R19, VLW_B19, VLW_B27, VLW_B36, VLW_B84};
  const size_t len[8] = {sizeof VLW_R15, sizeof VLW_S15, sizeof VLW_S12, sizeof VLW_R19,
                         sizeof VLW_B19, sizeof VLW_B27, sizeof VLW_B36, sizeof VLW_B84};
  const lgfx::IFont **dst[8] = {&F_R15, &F_S15, &F_S12, &F_R19, &F_B19, &F_B27, &F_B36, &F_B84};
  for (int i = 0; i < 8; i++) { w[i].set(src[i], len[i]); if (v[i].loadFont(&w[i])) *dst[i] = &v[i]; }
}

// Thai combining-mark fixup (tone over upper vowel, marks after a tall letter).
inline std::string thai(const std::string &t) {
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
template <class G> void ds(G &g, const std::string &t, int x, int y) { g.drawString(thai(t).c_str(), x, y); }
template <class G> int tw(G &g, const std::string &t) { return g.textWidth(thai(t).c_str()); }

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
  std::string codeBt, codeSet;
  uint8_t family = 0; // 1 JK, 2 ANT, 3 JBD, 4 DALY
  bool sw[3] = {false, false, false}, swHave[3] = {false, false, false}; // charge, discharge, balancer
  std::vector<Param> params;
  std::vector<Issue> issues;
  std::vector<Dev> devs;
  // screen state (owned by svc_app.h)
  float pend[bset::MAX_N] = {0}; bool pset[bset::MAX_N] = {false};
  int paramPage = 0, devPage = 0, bright = 4;
  bool canCal = false;
  LoadTest lt;
  Dialog dlg;
  std::string toast; int toastKind = 0; // 0 info, 1 good, 2 bad
};
struct Rect { int x, y, w, h; bool hit(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; } };

// --- dark theme palette (same tones as the existing board, premium-dark) ---
struct Theme { uint16_t bg, card, card2, line, text, muted, accent, good, warn, bad, blue; };
template <class G> Theme mk(G &g) {
  return {g.color565(9, 16, 26),  g.color565(19, 37, 57),  g.color565(11, 22, 36),
          g.color565(36, 64, 92), g.color565(238, 246, 255), g.color565(127, 149, 171),
          g.color565(63, 217, 189), g.color565(64, 200, 120), g.color565(255, 171, 61),
          g.color565(232, 84, 88), g.color565(84, 148, 232)};
}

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
    case PG_PARAM: return tr("ค่า BMS", "BMS SET");
    case PG_CODES: return L(T_UNLOCK);
    case PG_HOME: return L(T_HOME);
    case PG_CELLS: return L(T_CELLS);
    case PG_LOAD: return tr("เทสต์", "LOAD");
    default: return L(T_SETTINGS);
  }
}
static const int TAB_Y = 278;
static const Rect R_LANG = {420, 0, 60, 40}, R_BANNER = {214, 202, 252, 66},
                  R_SCAN = {12, 42, 148, 44}, R_AUTO = {166, 42, 148, 44}, R_STOP = {320, 42, 148, 44},
                  R_PPREV = {348, 42, 40, 36}, R_PNEXT = {428, 42, 40, 36}, R_READ = {140, 180, 200, 50},
                  R_START = {16, 222, 218, 48}, R_CLEAR = {246, 222, 218, 48},
                  R_NO = {56, 192, 176, 50}, R_YES = {248, 192, 176, 50};
inline Rect rSwitch(int i) { return {12 + i * 111, 42, 105, 36}; }
inline Rect rRow(int i) { return {12, 82 + i * 49, 456, 45}; }
inline Rect rMinus(int i) { return {218, 82 + i * 49, 46, 45}; }
inline Rect rPlus(int i) { return {346, 82 + i * 49, 46, 45}; }
inline Rect rSet(int i) { return {396, 82 + i * 49, 72, 45}; }
inline Rect rDev(int i) { return {12, 92 + i * 46, 400, 42}; }
static const Rect R_DUP = {418, 92, 50, 88}, R_DDOWN = {418, 184, 50, 88};
inline Rect rSetup(int i) { return {16, 44 + i * 46, 448, 42}; }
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

// ---- small helpers ----
template <class G> void chip(G &g, int x, int y, int w, int h, const std::string &t, uint16_t bg, uint16_t fg, const lgfx::IFont *f) {
  g.fillRoundRect(x, y, w, h, h / 2 > 14 ? 10 : h / 2, bg);
  g.setFont(f); g.setTextColor(fg, bg); g.setTextDatum(lgfx::textdatum_t::middle_center);
  ds(g, t, x + w / 2, y + h / 2 + 1);
}

// ---- header: BattLab wordmark + status dot + language button (right 54px) ----
template <class G> void header(G &g, const Theme &c, const SvcData &d) {
  g.setFont(F_B19); g.setTextDatum(lgfx::textdatum_t::middle_left);
  g.setTextColor(c.text, c.bg); ds(g, "Batt", 14, 21);
  int bw = g.textWidth("Batt");
  g.setTextColor(c.accent, c.bg); ds(g, "Lab", 14 + bw + 2, 21);
  // status
  bool live = d.live;
  uint16_t sc = live ? c.good : d.scanning ? c.warn : c.muted;
  std::string st = live ? L(T_CONNECTED) : d.scanning ? L(T_SCANNING)
                   : d.connected ? L(T_WAITING) : L(T_NOT_CONNECTED);
  g.fillCircle(300, 20, 4, sc);
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_left);
  ds(g, st, 310, 21);
  // language button top-right
  chip(g, 428, 7, 44, 26, L(T_LANG_BTN), c.card, c.text, F_S12);
}

// ---- bottom tab bar ----
template <class G> void tabs(G &g, const Theme &c, int page) {
  const int Y = TAB_Y, H = 42, n = PG_TABS, w = 480 / n;
  g.fillRect(0, Y, 480, H, c.card2);
  for (int i = 0; i < n; i++) {
    bool on = i == page;
    if (on) g.fillRect(i * w, Y, w, 3, c.accent);
    g.setFont(F_S12); g.setTextColor(on ? c.text : c.muted, c.card2);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    ds(g, tabName(i), i * w + w / 2, Y + H / 2 + 2);
  }
}

// ---- HOME: SOC ring (left) + stat cards (right) + status/warning banner ----
template <class G> void pageHome(G &g, const Theme &c, const SvcData &d) {
  float mn, mx, avg; int imn, imx; cellStats(d, mn, mx, imn, imx, avg);
  int diffMv = (mx > 0) ? int((mx - mn) * 1000 + .5f) : 0;
  bool live = d.live;
  // SOC ring
  const int cx = 112, cy = 150, r1 = 84, r0 = 68;
  int soc = live ? int(d.soc + .5f) : -1;
  uint16_t ring = soc < 0 ? c.line : soc <= 15 ? c.bad : soc <= 35 ? c.warn : c.accent;
  g.fillArc(cx, cy, r0, r1, 130, 410, c.line);
  if (soc > 0) g.fillArc(cx, cy, r0, r1, 130, 130 + 280.f * std::min(soc, 100) / 100.f, ring);
  g.setFont(F_B36); g.setTextColor(c.text, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_center);
  ds(g, soc < 0 ? "--" : (std::to_string(soc) + "%"), cx, cy - 6);
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg);
  ds(g, live ? fmt(d.capacity, 1) + " / " + fmt(d.full > 0 ? d.full : d.capacity, 0) + " Ah" : std::string("SOC"), cx, cy + 24);

  // right stat cards
  struct Row { I18n k; std::string v; uint16_t col; };
  Row rows[3] = {
    {T_TOTAL_V, live ? fmt(d.voltage, 2) + " V" : "--", c.text},
    {T_CURRENT, live ? fmt(d.current, 1) + " A" : "--", d.current < 0 ? c.warn : c.good},
    {T_CELL_DIFF, live ? std::to_string(diffMv) + " mV" : "--", diffMv > 50 ? c.warn : c.text},
  };
  for (int i = 0; i < 3; i++) {
    int x = 214, y = 46 + i * 50, w = 252, h = 44;
    g.fillRoundRect(x, y, w, h, 12, c.card);
    g.setFont(F_S12); g.setTextColor(c.muted, c.card); g.setTextDatum(lgfx::textdatum_t::middle_left);
    ds(g, L(rows[i].k), x + 14, y + h / 2);
    g.setFont(F_B19); g.setTextColor(rows[i].col, c.card); g.setTextDatum(lgfx::textdatum_t::middle_right);
    ds(g, rows[i].v, x + w - 14, y + h / 2);
  }

  // banner: what needs attention (tap opens the right page)
  int y = 206, x = 214, w = 252, h = 58;
  auto al = alerts(d);
  uint16_t dark = g.color565(26, 16, 2);
  if (!d.connected) {
    g.fillRoundRect(x, y, w, h, 12, c.accent);
    g.setFont(F_B19); g.setTextColor(c.bg, c.accent); g.setTextDatum(lgfx::textdatum_t::middle_center);
    ds(g, tr("แตะเพื่อเลือก BMS", "Tap to choose a BMS"), x + w / 2, y + h / 2);
  } else if (al.size() == 1) {
    uint16_t bgc = al[0].bad ? c.bad : c.warn, ink = al[0].bad ? c.text : dark;
    g.fillRoundRect(x, y, w, h, 12, bgc);
    g.setTextColor(ink, bgc); g.setTextDatum(lgfx::textdatum_t::middle_left);
    g.setFont(F_S15); if (tw(g, al[0].text) > w - 24) g.setFont(F_S12);
    ds(g, al[0].text, x + 12, y + 20);
    g.setFont(F_S12); ds(g, tr("แตะเพื่อดู", "Tap to open"), x + 12, y + 43);
  } else if (al.size() > 1) {
    for (int i = 0; i < 2; i++) {
      uint16_t bgc = al[i].bad ? c.bad : c.warn, ink = al[i].bad ? c.text : dark;
      int yy = y - 2 + i * 32;
      g.fillRoundRect(x, yy, w, 29, 9, bgc);
      g.setFont(F_S12); g.setTextColor(ink, bgc); g.setTextDatum(lgfx::textdatum_t::middle_left);
      ds(g, al[i].text, x + 10, yy + 15);
      if (i == 1 && al.size() > 2) {
        g.setTextDatum(lgfx::textdatum_t::middle_right);
        std::string more = "+" + std::to_string(al.size() - 2);
        g.fillRect(x + w - 34, yy + 2, 26, 25, bgc); ds(g, more, x + w - 9, yy + 15);
      }
    }
  } else {
    g.fillRoundRect(x, y, w, h, 12, c.card);
    int ccx = x + 26, ccy = y + h / 2;
    bool all = live && !d.params.empty();
    g.fillCircle(ccx, ccy, 12, all ? c.good : c.muted);
    if (all) {
      uint16_t ink = g.color565(6, 26, 14);
      for (int k = 0; k < 2; k++) { g.drawLine(ccx - 5 - k, ccy, ccx - 1 - k, ccy + 4, ink); g.drawLine(ccx - 1 - k, ccy + 4, ccx + 6 - k, ccy - 4, ink); }
    }
    g.setFont(F_S15); g.setTextColor(c.text, c.card); g.setTextDatum(lgfx::textdatum_t::middle_left);
    ds(g, !live ? L(T_WAITING) : all ? tr("ไม่พบสิ่งผิดปกติ", "Nothing unusual found") : tr("เซลล์ปกติ", "Cells look fine"), x + 46, all || !live ? y + h / 2 : y + 20);
    if (live && !all) {
      g.setFont(F_S12); g.setTextColor(c.muted, c.card);
      ds(g, d.family == 4 ? tr("DALY: ตรวจค่าตั้งไม่ได้", "DALY: settings not checked") : tr("ยังไม่ได้อ่านค่าตั้ง BMS", "Settings not read yet"), x + 46, y + 41);
    }
  }

  // temps footer under the ring
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_center);
  if (live) ds(g, "MOS " + fmt(d.tMos, 0) + "°  T1 " + fmt(d.t1, 0) + "°  T2 " + fmt(d.t2, 0) + "°", cx, 258);
}

// ---- CELLS: vertical bars, lowest highlighted (Liquid direction, reliable) ----
template <class G> void noData(G &g, const Theme &c, const SvcData &d) {
  g.setFont(F_S15); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_center);
  ds(g, d.connected ? L(T_WAITING) : tr("ยังไม่ได้ต่อ BMS  ไปที่ ตั้งค่า > เลือก BMS", "No BMS. Go to SETUP > Choose BMS"), 240, 150);
}
template <class G> void pageCells(G &g, const Theme &c, const SvcData &d) {
  if (!d.live || !d.cellCount) { noData(g, c, d); return; }
  float mn, mx, avg; int imn, imx; cellStats(d, mn, mx, imn, imx, avg);
  // top stats
  struct S { I18n k; std::string v; uint16_t col; };
  int diffMv = (mx > 0) ? int((mx - mn) * 1000 + .5f) : 0;
  S top[4] = {{T_TOTAL_V, fmt(d.voltage, 2), c.text}, {T_CURRENT, fmt(d.current, 1), c.text},
              {T_AVG_LINE, fmt(avg, 3), c.text}, {T_CELL_DIFF, std::to_string(diffMv) + "mV", diffMv > 50 ? c.warn : c.text}};
  for (int i = 0; i < 4; i++) {
    int x = 12 + i * 118;
    g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::top_left);
    ds(g, L(top[i].k), x, 38);
    g.setFont(F_B19); g.setTextColor(top[i].col, c.bg); ds(g, top[i].v, x, 53);
  }
  // bars
  int n = d.cellCount < 1 ? 1 : d.cellCount, x0 = 14, x1 = 466, top0 = 100, bot = 250;
  float gapf = (x1 - x0) / float(n);
  int bw = int(gapf) - 4; if (bw < 4) bw = 4;
  for (int i = 0; i < n && i < 32; i++) {
    float v = d.cells[i];
    int x = x0 + int(i * gapf);
    float frac = (mx > mn) ? (v - (mn - .010f)) / ((mx - mn) + .020f) : 0.5f;
    if (frac < .08f) frac = .08f; if (frac > 1) frac = 1;
    int h = int((bot - top0) * frac);
    bool low = (i == imn && diffMv > 40);
    uint16_t col = low ? c.warn : (i == imx ? c.text : c.accent);
    g.fillRoundRect(x, bot - h, bw, h, 2, col);
    g.setFont(F_S12); g.setTextColor(low ? c.warn : c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::top_center);
    if (n <= 20) ds(g, std::to_string(i + 1), x + bw / 2, bot + 3);
  }
  // avg line label
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::top_left);
  ds(g, L(T_MIN) + std::string(" ") + std::to_string(imn + 1) + " · " + fmt(mn, 3) + " V", 14, 84);
  g.setTextDatum(lgfx::textdatum_t::top_right);
  ds(g, L(T_MAX) + std::string(" ") + std::to_string(imx + 1) + " · " + fmt(mx, 3) + " V", 466, 84);
}

// ---- CODES: JK passcode recovery (dark) ----
template <class G> void pageCodes(G &g, const Theme &c, const SvcData &d) {
  g.setFont(F_B19); g.setTextColor(c.text, c.bg); g.setTextDatum(lgfx::textdatum_t::top_center);
  ds(g, L(T_RECOVER_TITLE), 240, 48);
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg);
  ds(g, d.connected ? d.model + " · " + L(T_CONNECTED) : std::string(L(T_NOT_CONNECTED)), 240, 74);

  bool have = !d.codeBt.empty() || !d.codeSet.empty();
  struct C { I18n k; std::string v; std::string hint; };
  C cards[2] = {{T_BT_CODE, d.codeBt.empty() ? "----" : d.codeBt, L(T_SHOW_IN_JK)},
                {T_PARAM_CODE, d.codeSet.empty() ? "------" : d.codeSet, L(T_SHOW_IN_JK)}};
  for (int i = 0; i < 2; i++) {
    int x = 16, y = 96 + i * 82, w = 448, h = 72;
    g.fillRoundRect(x, y, w, h, 14, c.card);
    g.fillRoundRect(x, y + 12, 4, h - 24, 2, c.accent);
    g.setFont(F_S12); g.setTextColor(c.muted, c.card); g.setTextDatum(lgfx::textdatum_t::top_left);
    ds(g, L(cards[i].k), x + 16, y + 12);
    g.setFont(F_B27); g.setTextColor(c.text, c.card);
    ds(g, cards[i].v, x + 16, y + 30);
    g.setFont(F_S12); g.setTextColor(c.muted, c.card);
    ds(g, cards[i].hint, x + 16, y + 56);
  }
  g.setFont(F_S12); g.setTextDatum(lgfx::textdatum_t::top_center);
  g.setTextColor(have ? c.muted : c.warn, c.bg);
  ds(g, have ? L(T_RECOVER_HINT) : L(T_NO_CODE_YET), 240, 250);
}

// ---- LOAD test: readings before the load against the worst ones under it ----
template <class G> void pageLoad(G &g, const Theme &c, const SvcData &d) {
  const LoadTest &t = d.lt;
  if (!d.live && !t.have) { noData(g, c, d); return; }
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::top_left);
  ds(g, L(T_CURRENT), 16, 46); ds(g, L(T_TOTAL_V), 16, 122);
  g.setFont(F_B36); g.setTextColor(d.current < 0 ? c.warn : c.good, c.bg); ds(g, d.live ? fmt(d.current, 1) + " A" : "--", 16, 64);
  g.setFont(F_B27); g.setTextColor(c.text, c.bg); ds(g, d.live ? fmt(d.voltage, 2) + " V" : "--", 16, 140);
  g.setFont(F_S12); g.setTextColor(t.running ? c.accent : c.muted, c.bg);
  std::string st = t.running ? std::string(tr("กำลังจับค่า ", "Recording ")) + std::to_string(t.dur / 1000) + tr(" วิ  เปิดโหลดได้เลย", " s, switch the load on")
                   : t.have ? std::string(tr("จบแล้ว ใช้เวลา ", "Done, ")) + std::to_string(t.dur / 1000) + tr(" วิ", " s")
                            : tr("กดเริ่มก่อน แล้วค่อยเปิดโหลด", "Press Start, then switch the load on");
  ds(g, st, 16, 190);
  struct R { const char *n; std::string a, b; bool hot; };
  float dI = std::fabs(t.iAtMin - t.i0), sag = t.v0 - t.vMin;
  bool h = t.have || t.running;
  R r[5] = {{L(T_TOTAL_V), h ? fmt(t.v0, 2) : "-", h ? fmt(t.vMin, 2) : "-", false},
            {tr("ต่างเซลล์ mV", "Cell diff mV"), h ? std::to_string(t.diff0) : "-", h ? std::to_string(t.diffMax) : "-", h && t.diffMax > 50},
            {tr("เซลล์อ่อนสุด", "Weakest cell"), "", h && t.weak >= 0 ? std::to_string(t.weak + 1) : "-", false},
            {"MOS °C", h ? fmt(t.mos0, 0) : "-", h ? fmt(t.mosMax, 0) : "-", h && t.mosMax > 80},
            {tr("ความต้านทาน mOhm", "Resistance mOhm"), "", h && dI >= 3 && sag > 0 ? fmt(sag / dI * 1000, 0) : "-", false}};
  g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::top_right);
  ds(g, L(T_BEFORE), 384, 46); ds(g, tr("แย่สุด", "Worst"), 464, 46);
  for (int i = 0; i < 5; i++) {
    int y = 70 + i * 29;
    g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_left); ds(g, r[i].n, 216, y + 10);
    g.setFont(F_S15); g.setTextDatum(lgfx::textdatum_t::middle_right); ds(g, r[i].a, 384, y + 10);
    g.setTextColor(r[i].hot ? c.warn : c.text, c.bg); ds(g, r[i].b, 464, y + 10);
  }
  chip(g, R_START.x, R_START.y, R_START.w, R_START.h, t.running ? L(T_STOP) : L(T_START), t.running ? c.bad : c.accent, t.running ? c.text : c.bg, F_B19);
  chip(g, R_CLEAR.x, R_CLEAR.y, R_CLEAR.w, R_CLEAR.h, tr("ล้างผล", "Clear"), c.card, h ? c.text : c.muted, F_S15);
}

// ---- BMS SETTINGS: switches on top, four values a page ----
template <class G> void pageParam(G &g, const Theme &c, const SvcData &d) {
  if (!d.connected) { noData(g, c, d); return; }
  static const char *const TH[3] = {"ชาร์จ", "จ่าย", "บาลานซ์"}, *const EN[3] = {"Charge", "Dischg", "Balance"};
  for (int i = 0; i < 3; i++) {
    Rect r = rSwitch(i); bool on = d.sw[i];
    uint16_t bg = !d.swHave[i] ? c.card2 : on ? c.good : c.bad;
    chip(g, r.x, r.y, r.w, r.h, std::string(tr(TH[i], EN[i])) + " " + (!d.swHave[i] ? "-" : on ? L(T_ON) : L(T_OFF)), bg, !d.swHave[i] ? c.muted : on ? c.bg : c.text, F_S15);
  }
  if (d.params.empty()) {
    g.setFont(F_S15); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_center);
    ds(g, d.family == 4 ? tr("DALY แก้ได้เฉพาะสวิตช์ด้านบน", "DALY: only the switches above") : tr("ยังไม่ได้อ่านค่าจาก BMS", "Settings not read yet"), 240, 140);
    if (d.family != 4) chip(g, R_READ.x, R_READ.y, R_READ.w, R_READ.h, tr("อ่านค่า", "Read"), c.accent, c.bg, F_B19);
    return;
  }
  int pages = ((int)d.params.size() + PROWS - 1) / PROWS;
  chip(g, R_PPREV.x, R_PPREV.y, R_PPREV.w, R_PPREV.h, "<", c.card, d.paramPage ? c.text : c.muted, F_B19);
  chip(g, R_PNEXT.x, R_PNEXT.y, R_PNEXT.w, R_PNEXT.h, ">", c.card, d.paramPage < pages - 1 ? c.text : c.muted, F_B19);
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_center);
  ds(g, std::to_string(d.paramPage + 1) + "/" + std::to_string(pages), 408, 61);
  for (int k = 0; k < PROWS; k++) {
    int i = d.paramPage * PROWS + k;
    if (i >= (int)d.params.size()) break;
    const Param &p = d.params[i]; Rect r = rRow(k);
    const Issue *is = nullptr;
    for (auto &q : d.issues) if (q.idx == i && (!is || (q.bad && !is->bad))) is = &q;
    uint16_t ic = is ? (is->bad ? c.bad : c.warn) : c.card;
    g.fillRoundRect(r.x, r.y, r.w, r.h, 10, c.card);
    if (is) g.fillRoundRect(r.x, r.y, 6, r.h, 3, ic);
    g.setFont(F_S15); g.setTextColor(is ? (is->bad ? g.color565(255, 138, 140) : c.warn) : c.text, c.card); g.setTextDatum(lgfx::textdatum_t::middle_left);
    if (tw(g, tr(p.th, p.en)) > 192) g.setFont(F_S12);
    ds(g, tr(p.th, p.en), r.x + 13, r.y + 15);
    g.setFont(F_S12); g.setTextColor(c.muted, c.card);
    ds(g, p.have ? std::string(tr("ตอนนี้ ", "Now ")) + fmt(p.cur, p.dec) + " " + p.unit : tr("ยังไม่ได้อ่าน", "Not read"), r.x + 13, r.y + 34);
    if (!p.have) continue;
    bool ch = d.pset[i];
    Rect m = rMinus(k), q = rPlus(k), z = rSet(k);
    chip(g, m.x, m.y + 4, m.w, m.h - 8, "-", c.line, c.text, F_B19);
    chip(g, q.x, q.y + 4, q.w, q.h - 8, "+", c.line, c.text, F_B19);
    g.setFont(F_B19); g.setTextColor(ch ? c.accent : c.text, c.card); g.setTextDatum(lgfx::textdatum_t::middle_center);
    ds(g, fmt(ch ? d.pend[i] : p.cur, p.dec), 305, r.y + r.h / 2 + 1);
    chip(g, z.x + 2, z.y + 4, z.w - 7, z.h - 8, L(T_WRITE), ch ? c.accent : c.card2, ch ? c.bg : c.muted, F_S15);
  }
}

// ---- CONNECT: Bluetooth scan result ----
template <class G> void pageConnect(G &g, const Theme &c, const SvcData &d) {
  chip(g, R_SCAN.x, R_SCAN.y, R_SCAN.w, R_SCAN.h, d.scanning ? tr("กำลังค้นหา...", "Scanning...") : tr("ค้นหา", "Scan"), d.scanning ? c.card : c.accent, d.scanning ? c.text : c.bg, F_S15);
  chip(g, R_AUTO.x, R_AUTO.y, R_AUTO.w, R_AUTO.h, tr("หาอัตโนมัติ", "Auto find"), c.card, c.text, F_S15);
  chip(g, R_STOP.x, R_STOP.y, R_STOP.w, R_STOP.h, tr("ตัดการต่อ", "Disconnect"), c.card, d.mac.empty() ? c.muted : c.text, F_S15);
  if (d.devs.empty()) {
    g.setFont(F_S15); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_center);
    ds(g, d.scanning ? tr("กำลังค้นหาบลูทูธ ใช้เวลาสักครู่", "Looking for Bluetooth devices") : tr("กด ค้นหา เพื่อหา BMS ใกล้ตัว", "Press Scan to find a BMS nearby"), 240, 150);
    g.setFont(F_S12); ds(g, tr("ปิดแอป BMS ในมือถือก่อน ไม่งั้นจะต่อไม่ได้", "Close the BMS app on your phone first"), 240, 182);
    return;
  }
  for (int k = 0; k < DROWS; k++) {
    int i = d.devPage * DROWS + k;
    if (i >= (int)d.devs.size()) break;
    const Dev &v = d.devs[i]; Rect r = rDev(k);
    bool cur = v.mac == d.mac;
    g.fillRoundRect(r.x, r.y, r.w, r.h, 10, cur ? c.line : c.card);
    if (v.candidate) g.fillRoundRect(r.x, r.y, 6, r.h, 3, c.accent);
    g.setFont(F_S15); g.setTextColor(v.candidate ? c.text : c.muted, cur ? c.line : c.card); g.setTextDatum(lgfx::textdatum_t::middle_left);
    ds(g, v.name.empty() ? tr("(ไม่มีชื่อ)", "(no name)") : v.name.size() > 24 ? v.name.substr(0, 24) : v.name, r.x + 14, r.y + 14);
    g.setFont(F_S12); g.setTextColor(c.muted, cur ? c.line : c.card); ds(g, v.mac, r.x + 14, r.y + 31);
    g.setTextDatum(lgfx::textdatum_t::middle_right);
    ds(g, cur ? (d.live ? L(T_CONNECTED) : tr("กำลังต่อ...", "Connecting...")) : std::to_string(v.rssi) + " dBm", r.x + r.w - 12, r.y + r.h / 2);
  }
  if (d.devs.size() > DROWS) {
    chip(g, R_DUP.x, R_DUP.y, R_DUP.w, R_DUP.h, "<", c.card, d.devPage ? c.text : c.muted, F_B19);
    chip(g, R_DDOWN.x, R_DDOWN.y, R_DDOWN.w, R_DDOWN.h, ">", c.card, (d.devPage + 1) * DROWS < (int)d.devs.size() ? c.text : c.muted, F_B19);
  }
}

template <class G> void pageSetup(G &g, const Theme &c, const SvcData &d) {
  struct Row { const char *k; std::string v; };
  Row rows[5] = {{L(T_SELECT_BMS), d.connected ? d.model : L(T_NOT_CONNECTED)}, {L(T_LANGUAGE), uiLang ? "English" : "ไทย"},
                 {L(T_BRIGHTNESS), std::to_string(d.bright) + " / 5"}, {L(T_RESTART), d.firmware}, {tr("ตั้งความแม่นจอสัมผัส", "Calibrate touch"), ""}};
  for (int i = 0; i < (d.canCal ? 5 : 4); i++) {
    Rect r = rSetup(i);
    g.fillRoundRect(r.x, r.y, r.w, r.h, 12, c.card);
    g.setFont(F_S15); g.setTextColor(c.text, c.card); g.setTextDatum(lgfx::textdatum_t::middle_left);
    ds(g, rows[i].k, r.x + 16, r.y + r.h / 2);
    g.setTextColor(i == 3 ? c.muted : c.accent, c.card); g.setTextDatum(lgfx::textdatum_t::middle_right);
    ds(g, rows[i].v + (i == 3 ? "" : "  >"), r.x + r.w - 16, r.y + r.h / 2);
  }
}

template <class G> void overlay(G &g, const Theme &c, const SvcData &d) {
  if (d.dlg.active) {
    g.fillRoundRect(36, 60, 408, 196, 18, c.accent);
    g.fillRoundRect(38, 62, 404, 192, 16, c.card2);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    g.setFont(F_S15); g.setTextColor(c.muted, c.card2); ds(g, d.dlg.title, 240, 86);
    g.setFont(d.dlg.kind == 0 ? F_B27 : F_B19); // the 27 px font has no Thai
    if (tw(g, d.dlg.line) > 380) g.setFont(F_B19);
    g.setTextColor(c.text, c.card2); ds(g, d.dlg.line, 240, 122);
    g.setFont(F_S12); g.setTextColor(c.warn, c.card2); ds(g, d.dlg.note, 240, 160);
    chip(g, R_NO.x, R_NO.y, R_NO.w, R_NO.h, L(T_CANCEL), c.card, c.text, F_B19);
    chip(g, R_YES.x, R_YES.y, R_YES.w, R_YES.h, L(T_CONFIRM), c.accent, c.bg, F_B19);
  } else if (!d.toast.empty()) {
    uint16_t bg = d.toastKind == 1 ? c.good : d.toastKind == 2 ? c.bad : c.line;
    g.fillRoundRect(12, 236, 456, 38, 12, bg);
    g.setFont(F_S15); g.setTextColor(d.toastKind == 1 ? c.bg : c.text, bg); g.setTextDatum(lgfx::textdatum_t::middle_center);
    if (tw(g, d.toast) > 436) g.setFont(F_S12);
    ds(g, d.toast, 240, 256);
  }
}

template <class G> void render(G &g, const Theme &c, const SvcData &d, int page) {
  g.fillScreen(c.bg);
  header(g, c, d);
  switch (page) {
    case PG_HOME: pageHome(g, c, d); break;
    case PG_CELLS: pageCells(g, c, d); break;
    case PG_LOAD: pageLoad(g, c, d); break;
    case PG_PARAM: pageParam(g, c, d); break;
    case PG_CODES: pageCodes(g, c, d); break;
    case PG_SETUP: pageSetup(g, c, d); break;
    case PG_CONNECT: pageConnect(g, c, d); break;
  }
  tabs(g, c, page == PG_CONNECT ? PG_SETUP : page);
  overlay(g, c, d);
}

} // namespace svc
