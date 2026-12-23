// Studio look of the Cloud Screen: rendered pictures (include/studio_img.h) decoded row by row,
// light lines and text mixed in while decoding, then sent to the panel with a fine dither pattern.
// Needs no frame buffer: one row of blocks (192 x 16 pixels) is enough, so the CYD (no PSRAM) can do it.
#pragma once
#include <lgfx/utility/lgfx_tjpgd.h>
#include "studio_img.h"

// ------------------------------------------------------------ pictures ----
static inline uint16_t dith565(int r, int g, int b, int x, int y) {
  static const uint8_t M[4][4] = {{0, 4, 1, 5}, {6, 2, 7, 3}, {1, 5, 0, 4}, {7, 3, 6, 2}}; // 0..7
  const uint32_t t = M[y & 3][x & 3] * 32 + 16; // the page colours come out without any pattern
  return uint16_t((r * 31u + t) / 255 << 11 | (g * 63u + t) / 255 << 5 | (b * 31u + t) / 255);
}
static inline uint16_t mix565(uint16_t a, uint16_t b, uint32_t k) { // k 0..32
  uint32_t A = (a | uint32_t(a) << 16) & 0x07E0F81F, B = (b | uint32_t(b) << 16) & 0x07E0F81F;
  A = ((A * (32 - k) + B * k) >> 5) & 0x07E0F81F;
  return uint16_t(A | A >> 16);
}
typedef void (*RowFn)(void *ctx, uint8_t *rgb, int w, int y, int h);
struct JpgRun { const uint8_t *d; uint32_t n, pos; uint8_t *row; int w, y, h; RowFn fn; void *ctx; };
static uint32_t jpgIn(void *dev, uint8_t *buf, uint32_t len) {
  JpgRun *j = static_cast<JpgRun *>(dev);
  len = std::min(len, j->n - j->pos);
  if (buf) memcpy(buf, j->d + j->pos, len);
  j->pos += len;
  return len;
}
static uint32_t jpgOut(void *dev, void *bmp, JRECT *r) {
  JpgRun *j = static_cast<JpgRun *>(dev);
  if (int(r->top) != j->y) { if (j->h) j->fn(j->ctx, j->row, j->w, j->y, j->h); j->y = r->top; }
  j->h = r->bottom - r->top + 1;
  int w = r->right - r->left + 1;
  const uint8_t *s = static_cast<const uint8_t *>(bmp);
  for (int y = 0; y < j->h; y++) memcpy(j->row + (y * j->w + r->left) * 3, s + y * w * 3, w * 3);
  return 1;
}
static bool jpgRows(const Jpg &g, int w, uint8_t *row, RowFn fn, void *ctx) {
  static const size_t POOL = 3900;
  void *pool = malloc(POOL);
  if (!pool) return false;
  lgfxJdec *jd = static_cast<lgfxJdec *>(malloc(sizeof(lgfxJdec)));
  JpgRun j = {g.d, g.n, 0, row, w, 0, 0, fn, ctx};
  bool ok = jd && lgfx_jd_prepare(jd, jpgIn, pool, POOL, &j) == JDR_OK && lgfx_jd_decomp(jd, jpgOut, 0) == JDR_OK;
  if (ok && j.h) fn(ctx, row, w, j.y, j.h);
  free(jd);
  free(pool);
  return ok;
}
struct PicAt { lgfx::LGFXBase *g; int x, y; };
static void picRow(void *ctx, uint8_t *rgb, int w, int y, int h) {
  PicAt *p = static_cast<PicAt *>(ctx);
  static uint16_t line[S_PW];
  for (int r = 0; r < h; r++, rgb += w * 3) {
    for (int x = 0; x < w; x++) line[x] = dith565(rgb[x * 3], rgb[x * 3 + 1], rgb[x * 3 + 2], p->x + x, p->y + y + r);
    p->g->pushImage(p->x, p->y + y + r, w, 1, reinterpret_cast<lgfx::rgb565_t *>(line));
  }
}
static bool picDraw(lgfx::LGFXBase &g, const Jpg &j, int x, int y, int w) {
  uint8_t *row = static_cast<uint8_t *>(malloc(w * 16 * 3));
  if (!row) return false;
  PicAt p = {&g, x, y};
  g.startWrite();
  bool ok = jpgRows(j, w, row, picRow, &p);
  g.endWrite();
  free(row);
  return ok;
}
// LED bar on the dark glass of a picture (a slightly sloping line, 2 px)
static uint16_t ledColor(float pct) { return pct <= 15 ? tft.color565(255, 107, 94) : tft.color565(255, 205, 20); }
static void ledBar(lgfx::LGFXBase &g, float x0, float y0, float x1, float y1, float pct, int th = 2) {
  if (std::isnan(pct)) pct = 0;
  uint16_t off = tft.color565(74, 74, 78), on = ledColor(pct);
  float e = x0 + (x1 - x0) * std::max(0.f, std::min(100.f, pct)) / 100;
  for (int x = int(x0 + .5f); x <= int(x1 + .5f); x++) {
    int y = int(y0 + (y1 - y0) * (x - x0) / (x1 - x0) + .5f) - th / 2;
    g.fillRect(x, y, 1, th, pct > 0 && x <= e ? on : off);
  }
}

// --------------------------------------------------------------- scene ----
struct Scene {
  int ni = 2, nb = 4;
  bool dark = false;             // no sun: house lit, softer light
  bool on[5] = {};               // solar, solar 2, house, battery, grid carry energy
  bool rev[5] = {};              // battery discharging / selling to the grid
  float w[5] = {};               // watts, for the speed of the light
  float inv[2] = {NAN, NAN}, soc = NAN;
  String title, eta, label[4], value[4], unit[4];
  int hi = -1;                   // row shown in the accent colour
} SC;
static uint16_t *pvCache = nullptr; // the panels without light on them
static uint8_t pvK[8];              // light on each step of the wave, 0..32
static const int SG = 12;           // glow radius
static const int16_t *scLine(int i) { return SC.ni >= 2 ? S_LINE2[i] : S_LINE1[i]; }
static bool scOn(int i) { return i == 5 ? SC.ni >= 2 && (SC.on[2] || SC.on[3] || SC.on[4]) : SC.on[i]; }
static uint16_t scCore(bool grid) {
  return grid ? (nightNow ? tft.color565(150, 150, 156) : tft.color565(79, 111, 148)) : nightNow ? tft.color565(255, 216, 74) : tft.color565(242, 169, 0);
}
static uint8_t pvIdx(int x, int y) { int i = y * S_PV.w + x; return S_PVM[i >> 1] >> (i & 1 ? 4 : 0) & 15; }
static void pvWave(uint32_t ms) {
  float per = SC.w[0] > 4000 ? 2400 : SC.w[0] > 1500 ? 3200 : 4400;
  for (int i = 1; i < 8; i++) {
    float t = SC.on[0] ? fmodf((ms + 100000 - i * 160) / per, 1.f) : 1;
    float k = t < .22f ? t / .22f : t < .55f ? 1 - (t - .22f) / .33f : 0;
    pvK[i] = uint8_t(k * k * (3 - 2 * k) * 21);
  }
}
struct SceneRow { int x0; };
static void sceneRow(void *ctx, uint8_t *rgb, int w, int y0, int h) {
  const int x0 = static_cast<SceneRow *>(ctx)->x0;
  y0 += S_Y;
  static uint8_t k[(S_XB - S_XA) * 16];
  static uint8_t lut[SG * SG];
  if (!lut[0]) for (int i = 0; i < SG * SG; i++) { float d = 1 - sqrtf(i) / SG; lut[i] = uint8_t(255 * d * d); }
  for (int pass = 0; pass < 2 && w <= S_XB - S_XA; pass++) { // warm light, then the grid line
    bool any = false;
    for (int i = 0; i < 6; i++) {
      if ((i == 4) != (pass == 1) || !scOn(i)) continue;
      const int16_t *p = scLine(i);
      for (; p[0] >= 0 && p[2] >= 0; p += 2) {
        int ax = std::min(p[0], p[2]), bx = std::max(p[0], p[2]), ay = std::min(p[1], p[3]), by = std::max(p[1], p[3]);
        int xs = std::max(x0, ax - SG + 1), xe = std::min(x0 + w - 1, bx + SG - 1), ys = std::max(y0, ay - SG + 1), ye = std::min(y0 + h - 1, by + SG - 1);
        if (xs > xe || ys > ye) continue;
        if (!any) { memset(k, 0, w * h); any = true; }
        for (int y = ys; y <= ye; y++) {
          int dy = y < ay ? ay - y : y > by ? y - by : 0;
          for (int x = xs; x <= xe; x++) {
            int dx = x < ax ? ax - x : x > bx ? x - bx : 0, d2 = dx * dx + dy * dy;
            if (d2 >= SG * SG) continue;
            uint8_t v = dx <= 1 && dy <= 1 ? 255 : std::min<uint8_t>(254, lut[d2]);
            uint8_t &q = k[(y - y0) * w + x - x0];
            if (v > q) q = v;
          }
        }
      }
    }
    if (!any) continue;
    static const uint8_t ADD[2][3] = {{255, 150, 12}, {190, 190, 200}}, SUB[2][3] = {{0, 50, 180}, {80, 55, 14}};
    uint16_t cc = scCore(pass);
    uint8_t core[3] = {uint8_t(cc >> 8 & 0xF8), uint8_t(cc >> 3 & 0xFC), uint8_t(cc << 3)};
    uint8_t *c = rgb;
    for (int i = 0; i < w * h; i++, c += 3) {
      int v = k[i];
      if (!v) continue;
      for (int q = 0; q < 3; q++) {
        if (v == 255) c[q] = core[q];
        else if (nightNow) c[q] += (255 - c[q]) * ADD[pass][q] / 255 * v / 460;
        else c[q] -= c[q] * SUB[pass][q] / 255 * v / 300;
      }
    }
  }
  static uint16_t line[S_XA];
  const uint16_t sun = tft.color565(255, 207, 74);
  for (int r = 0; r < h; r++, rgb += w * 3) {
    int y = y0 + r, py = y - S_PV.y;
    for (int x = 0; x < w; x++) {
      uint16_t c = dith565(rgb[x * 3], rgb[x * 3 + 1], rgb[x * 3 + 2], x0 + x, y);
      int px = x0 + x - S_PV.x;
      if (pvCache && py >= 0 && py < S_PV.h && px >= 0 && px < S_PV.w) {
        pvCache[py * S_PV.w + px] = c;
        uint8_t i = pvIdx(px, py);
        if (i && pvK[i]) c = mix565(c, sun, pvK[i]);
      }
      line[x] = c;
    }
    tft.pushImage(x0, y, w, 1, reinterpret_cast<lgfx::rgb565_t *>(line));
  }
}
// left part: wall + numbers, written into the row before it is shown (no flicker, no box around the text)
static LGFX_Sprite *txS = nullptr;
static void sceneTextRow(void *ctx, uint8_t *rgb, int w, int y0, int h) {
  LGFX_Sprite &s = *txS;
  const int oy = -(y0 + S_Y);
  s.setTextDatum(textdatum_t::middle_left);
  s.setFont(F_R15);
  s.setTextColor(C_TEXT);
  ds(s, SC.title, 13, 56 + oy);
  s.setFont(F_B84);
  String v = std::isnan(SC.soc) ? String("--") : String(int(SC.soc + .5f));
  ds(s, v, 10, 100 + oy);
  int vw = tw(s, v);
  s.setFont(F_B27);
  s.setTextColor(C_MUTED);
  ds(s, "%", 14 + vw, 119 + oy);
  s.setFont(F_S12);
  ds(s, SC.eta, 13, 142 + oy);
  for (int i = 0; i < 4; i++) {
    int y = 171 + i * 25 + oy;
    if (y < -20 || y > h + 20) continue;
    s.setFont(F_R15);
    s.setTextColor(C_MUTED);
    ds(s, SC.label[i], 13, y);
    s.setFont(F_B19);
    s.setTextColor(SC.hi == i ? C_ATXT : C_TEXT);
    ds(s, SC.value[i], 84, y);
    int uw = tw(s, SC.value[i]);
    s.setFont(F_S12);
    s.setTextColor(C_MUTED);
    ds(s, SC.unit[i], 88 + uw, y + 2);
  }
  sceneRow(ctx, rgb, w, y0, h);
}
static void sceneText() {
  LGFX_Sprite s(&tft);
  s.setColorDepth(24);
  if (!s.createSprite(S_XA, 16)) return;
  txS = &s;
  SceneRow c = {0};
  tft.startWrite();
  jpgRows(S_A[nightNow ? 0 : 1][SC.dark][0], S_XA, static_cast<uint8_t *>(s.getBuffer()), sceneTextRow, &c);
  tft.endWrite();
  txS = nullptr;
}
static void sceneArt() { // panels, inverters, house, battery + light lines
  if (!pvCache) pvCache = static_cast<uint16_t *>(malloc(S_PV.w * S_PV.h * 2));
  uint8_t *row = static_cast<uint8_t *>(malloc((S_XB - S_XA) * 16 * 3));
  if (!row) return;
  pvWave(millis());
  SceneRow a = {S_XA}, b = {S_XB};
  tft.startWrite();
  jpgRows(S_M[nightNow ? 0 : 1][SC.dark][SC.ni >= 2], S_XB - S_XA, row, sceneRow, &a);
  jpgRows(S_B[nightNow ? 0 : 1][SC.dark][SC.nb - 1], 480 - S_XB, row, sceneRow, &b);
  tft.endWrite();
  free(row);
}
static void sceneLive() { // numbers and bars on the glass of the inverters and batteries
  const uint8_t(*g)[3] = S_GLASS[nightNow ? 0 : 1][SC.dark];
  uint16_t gi = tft.color565(g[0][0], g[0][1], g[0][2]), gb = tft.color565(g[1][0], g[1][1], g[1][2]), wht = tft.color565(243, 242, 239);
  tft.startWrite();
  tft.setTextDatum(textdatum_t::middle_center);
  for (int i = 0; i < (SC.ni >= 2 ? 2 : 1); i++) {
    const SRect &r = S_INV[SC.ni >= 2][i];
    LGFX_Sprite s(&tft);
    s.setColorDepth(16);
    if (!s.createSprite(r.w - 2, r.h - 2)) break;
    s.fillSprite(gi);
    s.setFont(F_S12);
    s.setTextDatum(textdatum_t::middle_center);
    s.setTextColor(wht, gi);
    float w = SC.inv[i];
    ds(s, std::isnan(w) ? String("--") : fmt(std::fabs(w) / 1000, 1), (r.w - 2) / 2, 5);
    s.fillRect(2, r.h - 5, r.w - 6, 2, !std::isnan(w) && std::fabs(w) > 10 ? ledColor(100) : tft.color565(74, 74, 78));
    s.pushSprite(r.x + 1, r.y + 1);
  }
  tft.fillRect(S_METER.x + 3, S_METER.y + S_METER.h / 2 - 1, S_METER.w - 6, 2, SC.on[4] ? (SC.rev[4] ? ledColor(100) : tft.color565(120, 180, 255)) : tft.color565(74, 74, 78));
  const SRect &c = S_CAP[SC.nb - 1];
  tft.setFont(&fonts::Font0);
  tft.setTextDatum(textdatum_t::middle_right);
  tft.setTextColor(wht, gb);
  tft.drawString(std::isnan(SC.soc) ? String("  --") : String(SC.soc < 10 ? "  " : SC.soc < 100 ? " " : "") + int(SC.soc + .5f) + "%", c.x + c.w - 5, c.y + c.h / 2 + 1);
  for (int i = 0; i < SC.nb; i++) {
    const SRect &m = S_MOD[SC.nb - 1][i];
    float y = m.y + m.h / 2.f;
    ledBar(tft, m.x + 5, y, m.x + m.w - 5, y, SC.soc);
  }
  tft.endWrite();
}
// ---- motion: light running along the lines, sun moving over the solar cells
static void linePart(const int16_t *p, float a, float b, uint16_t c) {
  float at = 0;
  for (; p[0] >= 0 && p[2] >= 0; p += 2) {
    int dx = p[2] - p[0], dy = p[3] - p[1], len = std::abs(dx) + std::abs(dy);
    float s = std::max(a, at) - at, e = std::min(b, at + len) - at;
    if (e > s && len) {
      int s0 = int(s), e0 = int(e + .5f);
      if (dx) tft.fillRect(dx > 0 ? p[0] + s0 : p[0] - e0, p[1] - 1, e0 - s0, 3, c);
      else tft.fillRect(p[0] - 1, dy > 0 ? p[1] + s0 : p[1] - e0, 3, e0 - s0, c);
    }
    at += len;
  }
}
static int lineLen(const int16_t *p) {
  int n = 0;
  for (; p[0] >= 0 && p[2] >= 0; p += 2) n += std::abs(p[2] - p[0]) + std::abs(p[3] - p[1]);
  return n;
}
static void sceneTick() {
  static uint32_t last = 0;
  static float pos[5] = {};
  uint32_t now = millis();
  if (now - last < 40) return;
  float dt = std::min<uint32_t>(now - last, 100) / 1000.f;
  last = now;
  tft.startWrite();
  for (int i = 0; i < 5; i++) {
    if (!SC.on[i] || (i == 1 && SC.ni < 2)) continue;
    const int16_t *p = scLine(i);
    float w = std::fabs(SC.w[i]), v = w < 500 ? 26 : w < 1500 ? 36 : w < 4000 ? 50 : 68, step = v * dt;
    const int gap = 58, dash = 10;
    int len = lineLen(p);
    uint16_t core = scCore(i == 4), hot = i == 4 ? (nightNow ? 0xFFFF : tft.color565(219, 232, 246)) : nightNow ? tft.color565(255, 250, 225) : tft.color565(255, 246, 208);
    pos[i] = fmodf(pos[i] + step, gap);
    for (float a = pos[i] - gap; a < len; a += gap) {
      float s = SC.rev[i] ? len - a - dash : a;
      if (SC.rev[i]) linePart(p, s + dash, s + dash + step + 2, core);
      else linePart(p, s - step - 2, s, core);
      linePart(p, s, s + dash, hot);
    }
  }
  if (pvCache && SC.on[0]) {
    pvWave(now);
    static uint16_t line[160];
    const uint16_t sun = tft.color565(255, 207, 74);
    const uint16_t *s = pvCache;
    for (int y = 0; y < S_PV.h; y++, s += S_PV.w) {
      for (int x = 0; x < S_PV.w; x++) { uint8_t i = pvIdx(x, y); line[x] = i && pvK[i] ? mix565(s[x], sun, pvK[i]) : s[x]; }
      tft.pushImage(S_PV.x, S_PV.y + y, S_PV.w, 1, reinterpret_cast<lgfx::rgb565_t *>(line));
    }
  }
  tft.endWrite();
}
