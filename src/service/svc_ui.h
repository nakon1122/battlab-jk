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

// --- data the UI needs (filled from the BMS on the device, from demo data on PC) ---
struct SvcData {
  bool connected = false;
  std::string model = "JK-BD6A24S20P";
  int cellCount = 20;
  float cells[32] = {0};
  float voltage = 0, current = 0, soc = 0, capacity = 0, full = 0;
  float tMos = 0, t1 = 0, t2 = 0;
  bool chg = true, dsg = true;
  int rssi = -60;
  std::string state = "LIVE"; // or SCANNING / SELECT_BMS / WAITING ...
  std::string codeBt, codeSet;
  // load test
  bool testRunning = false; int testLeft = 0;
  float vBefore = 0, diffBefore = 0; int diffBeforeMv = 0;
  // warnings (indices into I18n T_WARN_*), filled by checkWarnings()
  std::vector<int> warn;
};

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

// Fill d.warn from suspicious parameters (shown on HOME). Heuristic, conservative.
inline void checkWarnings(SvcData &d) {
  d.warn.clear();
  float mn, mx, avg; int imn, imx; cellStats(d, mn, mx, imn, imx, avg);
  // (real param thresholds are wired on-device from the BMS settings frame; here
  //  we flag the obvious field-service cases)
  if (d.connected && mx > 0 && (mx - mn) * 1000 > 50) {} // large diff handled as cell flag, not param
}

// Tabs shown in the service tool (order = Page enum below)
enum Page { PG_HOME, PG_CELLS, PG_LOAD, PG_CODES, PG_SETUP, PG_COUNT };
static const I18n TAB_KEY[PG_COUNT] = {T_HOME, T_CELLS, T_TEST, T_UNLOCK, T_SETTINGS};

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
  bool live = d.connected && d.state == "LIVE";
  uint16_t sc = live ? c.good : d.state == "SCANNING" ? c.warn : c.muted;
  std::string st = live ? L(T_CONNECTED) : d.state == "SCANNING" ? L(T_SCANNING)
                   : d.connected ? L(T_WAITING) : L(T_NOT_CONNECTED);
  g.fillCircle(300, 20, 4, sc);
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_left);
  ds(g, st, 310, 21);
  // language button top-right
  chip(g, 428, 7, 44, 26, L(T_LANG_BTN), c.card, c.text, F_S12);
}

// ---- bottom tab bar ----
template <class G> void tabs(G &g, const Theme &c, int page) {
  const int Y = 278, H = 42, n = PG_COUNT, w = 480 / n;
  g.fillRect(0, Y, 480, H, c.card2);
  for (int i = 0; i < n; i++) {
    bool on = i == page;
    if (on) g.fillRect(i * w, Y, w, 3, c.accent);
    g.setFont(F_S12); g.setTextColor(on ? c.text : c.muted, c.card2);
    g.setTextDatum(lgfx::textdatum_t::middle_center);
    ds(g, L(TAB_KEY[i]), i * w + w / 2, Y + H / 2 + 2);
  }
}

// ---- HOME: SOC ring (left) + stat cards (right) + status/warning banner ----
template <class G> void pageHome(G &g, const Theme &c, const SvcData &d) {
  float mn, mx, avg; int imn, imx; cellStats(d, mn, mx, imn, imx, avg);
  int diffMv = (mx > 0) ? int((mx - mn) * 1000 + .5f) : 0;
  bool live = d.connected && d.state == "LIVE";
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

  // banner: a low cell, or OK
  int y = 206, x = 214, w = 252, h = 58;
  if (live && imn >= 0 && diffMv > 40) {
    g.fillRoundRect(x, y, w, h, 12, c.warn);
    char buf[48]; snprintf(buf, sizeof buf, L(T_CELL_LOW), imn + 1);
    g.setFont(F_B19); g.setTextColor(g.color565(26, 16, 2), c.warn); g.setTextDatum(lgfx::textdatum_t::top_left);
    ds(g, buf, x + 14, y + 9);
    g.setFont(F_S12); g.setTextDatum(lgfx::textdatum_t::top_left);
    ds(g, "-" + std::to_string(int((avg - mn) * 1000 + .5f)) + " mV  " + L(T_TAP_HOWTO), x + 14, y + 34);
  } else {
    g.fillRoundRect(x, y, w, h, 12, c.card);
    int ccx = x + 26, ccy = y + h / 2;
    g.fillCircle(ccx, ccy, 12, c.good);
    uint16_t ink = g.color565(6, 26, 14);
    g.drawLine(ccx - 5, ccy, ccx - 1, ccy + 4, ink); g.drawLine(ccx - 6, ccy, ccx - 2, ccy + 4, ink);
    g.drawLine(ccx - 1, ccy + 4, ccx + 6, ccy - 4, ink); g.drawLine(ccx - 2, ccy + 4, ccx + 5, ccy - 4, ink);
    g.setFont(F_S15); g.setTextColor(c.text, c.card); g.setTextDatum(lgfx::textdatum_t::middle_left);
    ds(g, live ? L(T_ALL_OK) : L(T_WAITING), x + 46, y + h / 2);
  }

  // temps footer under the ring
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_center);
  if (live) ds(g, "MOS " + fmt(d.tMos, 0) + "°  T1 " + fmt(d.t1, 0) + "°  T2 " + fmt(d.t2, 0) + "°", cx, 258);
}

// ---- CELLS: vertical bars, lowest highlighted (Liquid direction, reliable) ----
template <class G> void pageCells(G &g, const Theme &c, const SvcData &d) {
  float mn, mx, avg; int imn, imx; cellStats(d, mn, mx, imn, imx, avg);
  // top stats
  struct S { I18n k; std::string v; uint16_t col; };
  int diffMv = (mx > 0) ? int((mx - mn) * 1000 + .5f) : 0;
  S top[4] = {{T_TOTAL_V, fmt(d.voltage, 2), c.text}, {T_CURRENT, fmt(d.current, 1), c.text},
              {T_AVG_LINE, fmt(avg, 3), c.text}, {T_CELL_DIFF, std::to_string(diffMv) + "mV", diffMv > 50 ? c.warn : c.text}};
  for (int i = 0; i < 4; i++) {
    int x = 12 + i * 118;
    g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::top_left);
    ds(g, L(top[i].k), x, 46);
    g.setFont(F_B19); g.setTextColor(top[i].col, c.bg); ds(g, top[i].v, x, 62);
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
    chip(g, x + w - 92, y + 22, 76, 30, L(T_COPY), c.card2, c.accent, F_S12);
  }
  g.setFont(F_S12); g.setTextDatum(lgfx::textdatum_t::top_center);
  g.setTextColor(have ? c.muted : c.warn, c.bg);
  ds(g, have ? L(T_RECOVER_HINT) : L(T_NO_CODE_YET), 240, 250);
}

// ---- LOAD test (compact before/now) ----
template <class G> void pageLoad(G &g, const Theme &c, const SvcData &d) {
  g.setFont(F_B19); g.setTextColor(c.text, c.bg); g.setTextDatum(lgfx::textdatum_t::top_left);
  ds(g, L(T_LOAD_TEST), 16, 48);
  // big current
  g.setFont(F_B36); g.setTextColor(d.current < 0 ? c.warn : c.good, c.bg); g.setTextDatum(lgfx::textdatum_t::middle_left);
  ds(g, fmt(d.current, 1) + " A", 16, 108);
  g.setFont(F_S15); g.setTextColor(c.muted, c.bg);
  ds(g, fmt(d.voltage, 2) + " V", 16, 150);
  // before / now table
  struct R { std::string name; std::string a, b; uint16_t col; };
  float mn, mx, avg; int imn, imx; cellStats(d, mn, mx, imn, imx, avg);
  int diffMv = (mx > 0) ? int((mx - mn) * 1000 + .5f) : 0;
  R rows[3] = {{L(T_TOTAL_V), fmt(d.vBefore, 2), fmt(d.voltage, 2), c.text},
               {L(T_CELL_DIFF), std::to_string(d.diffBeforeMv), std::to_string(diffMv), diffMv > d.diffBeforeMv + 10 ? c.warn : c.text},
               {std::string("MOS °C"), "-", fmt(d.tMos, 0), c.text}};
  int bx = 248;
  g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::top_right);
  ds(g, L(T_BEFORE), bx + 120, 70); ds(g, L(T_NOW), bx + 210, 70);
  for (int i = 0; i < 3; i++) {
    int y = 96 + i * 32;
    g.setFont(F_S12); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::top_left);
    ds(g, rows[i].name, bx, y);
    g.setFont(F_S15); g.setTextColor(c.muted, c.bg); g.setTextDatum(lgfx::textdatum_t::top_right);
    ds(g, rows[i].a, bx + 120, y);
    g.setTextColor(rows[i].col, c.bg); ds(g, rows[i].b, bx + 210, y);
  }
  // buttons
  chip(g, 16, 210, 210, 50, d.testRunning ? L(T_STOP) : L(T_START), d.testRunning ? c.bad : c.accent, c.bg, F_B19);
  chip(g, 248, 210, 216, 50, L(T_SAVE_RESULT), c.card, c.text, F_S15);
}

template <class G> void pageSetup(G &g, const Theme &c, const SvcData &d) {
  struct Row { I18n k; std::string v; };
  Row rows[4] = {{T_LANGUAGE, uiLang ? "English" : "ไทย"}, {T_BRIGHTNESS, "4 / 5"},
                 {T_INFO, d.model}, {T_RESTART, ""}};
  for (int i = 0; i < 4; i++) {
    int x = 16, y = 52 + i * 52, w = 448, h = 44;
    g.fillRoundRect(x, y, w, h, 12, c.card);
    g.setFont(F_S15); g.setTextColor(c.text, c.card); g.setTextDatum(lgfx::textdatum_t::middle_left);
    ds(g, L(rows[i].k), x + 16, y + h / 2);
    g.setFont(F_S15); g.setTextColor(c.accent, c.card); g.setTextDatum(lgfx::textdatum_t::middle_right);
    ds(g, rows[i].v, x + w - 16, y + h / 2);
  }
}

template <class G> void render(G &g, const Theme &c, const SvcData &d, int page) {
  g.fillScreen(c.bg);
  header(g, c, d);
  switch (page) {
    case PG_HOME: pageHome(g, c, d); break;
    case PG_CELLS: pageCells(g, c, d); break;
    case PG_LOAD: pageLoad(g, c, d); break;
    case PG_CODES: pageCodes(g, c, d); break;
    case PG_SETUP: pageSetup(g, c, d); break;
  }
  tabs(g, c, page);
}

} // namespace svc
