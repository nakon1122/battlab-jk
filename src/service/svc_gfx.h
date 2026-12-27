// Small software painter for the service tool: gradients, glow, soft edges and
// smooth fonts, painted in horizontal strips of 24-bit colour and dithered down
// to the 16-bit panel (no visible colour steps).
// Pass 1 ("measure") only records which 80x40 tiles every call touches; pass 2
// paints the tiles whose content changed. So a page can animate a small part
// without repainting - or flickering - the rest, on a board with little RAM.
#pragma once
#include <LovyanGFX.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include "svc_logo.h"

namespace svc {
typedef uint32_t Col; // 0xRRGGBB
inline Col mix(Col a, Col b, float t) {
  int k = t <= 0 ? 0 : t >= 1 ? 256 : int(t * 256);
  auto f = [&](int s) { int x = a >> s & 255, y = b >> s & 255; return Col(x + ((y - x) * k >> 8)) << s; };
  return f(16) | f(8) | f(0);
}
inline std::string thai(const std::string &);
enum Al { LEFT, CENTER, RIGHT };

class Gfx {
public:
  static const int W = 480, H = 320, TW = 80, TH = 40, NX = W / TW, NY = H / TH;
  uint32_t hash[NY][NX];
#ifdef BATTLAB_SIM
  void (*spy)(const lgfx::IFont *, const char *) = nullptr; // tests look at every text drawn
#endif

  void measure() { on_ = false; for (auto &r : hash) for (auto &h : r) h = 2166136261u; }
  // buf: W*h*3 bytes holding screen rows y..y+h-1; only columns x0..x1-1 are painted
  void paint(uint8_t *buf, int y, int h, int x0 = 0, int x1 = W) {
    on_ = true; b_ = buf; y0_ = y; y1_ = y + h; x0_ = x0; x1_ = x1;
    if (sp_.getBuffer() != buf || sp_.height() != h) { sp_.setColorDepth(24); sp_.setBuffer(buf, W, h, 24); }
    sp_.setClipRect(x0, 0, x1 - x0, h);
  }
  // group offset and opacity (page entrances)
  void group(float dy = 0, float a = 1, float dx = 0) { gy_ = int(std::lround(dy)); gx_ = int(std::lround(dx)); ga_ = a; }

  // ---- text ---- `over` is the colour behind it, used for fading only
  void font(const lgfx::IFont *f) { f_ = f; }
  int tw(const std::string &t) { sp_.setFont(f_); return sp_.textWidth(thai(t).c_str()); }
  void text(const std::string &s, int x, int y, Col c, Al al = LEFT, float a = 1) { // y = middle
    if (s.empty()) return;
    x += gx_; y += gy_; a *= ga_;
    if (a < .03f || (on_ && (y + 40 < y0_ || y - 40 > y1_))) return;
    std::string t = thai(s);
#ifdef BATTLAB_SIM
    if (spy) spy(f_, t.c_str());
#endif
    uint32_t th = 2166136261u;
    for (char q : t) th = (th ^ uint8_t(q)) * 16777619u;
    sp_.setFont(f_);
    int w = sp_.textWidth(t.c_str()), fh = sp_.fontHeight(), l = al == LEFT ? x : al == CENTER ? x - w / 2 : x - w;
    if (!go(l - 3, y - fh, l + w + 4, y + fh, {1, int(th), x, y, al, int(c), sn(a, 32), int(uintptr_t(f_))})) return;
    sp_.setTextDatum(al == LEFT ? lgfx::textdatum_t::middle_left : al == CENTER ? lgfx::textdatum_t::middle_center : lgfx::textdatum_t::middle_right);
    Col f = a >= 1 ? c : mix(0x0C1723, c, a);
    sp_.setTextColor(lgfx::color888(f >> 16, f >> 8 & 255, f & 255)); // blends with what is behind
    sp_.drawString(t.c_str(), x, y - y0_);
  }

  // ---- fills ----
  // page background: vertical gradient with one soft light
  void backdrop(Col top, Col bot, int lx, int ly, float lr, Col light, float la) {
    int q = int(la * 40);
    if (!go(0, 0, W, H, {2, int(top), int(bot), lx, ly, int(lr), int(light), q})) return;
    la = q / 40.f;
    float ir = 1 / (lr * lr);
    int R = light >> 16, G = light >> 8 & 255, B = light & 255;
    for (int y = y0_; y < y1_; y++) {
      Col c = mix(top, bot, y / float(H - 1));
      float fy = float(y - ly) * (y - ly) * ir;
      uint8_t *p = at(x0_, y);
      int r = c >> 16, g = c >> 8 & 255, b = c & 255;
      for (int x = x0_; x < x1_; x++, p += 3) {
        float d = 1 - fy - float(x - lx) * (x - lx) * ir;
        if (d > 0) { int k = int(d * d * la * 256); p[0] = r + ((R - r) * k >> 8); p[1] = g + ((G - g) * k >> 8); p[2] = b + ((B - b) * k >> 8); }
        else { p[0] = r; p[1] = g; p[2] = b; }
      }
    }
  }
  void dim(float a) { // darken everything (behind a dialog)
    if (!go(0, 0, W, H, {3, sn(a, 32)})) return;
    int k = 256 - int(a * 256);
    for (int y = y0_; y < y1_; y++) { uint8_t *p = at(x0_, y); for (int i = (x1_ - x0_) * 3; i--; p++) *p = *p * k >> 8; }
  }
  // rounded box, top colour -> bottom colour (or left -> right)
  void box(float x, float y, float w, float h, float r, Col c0, Col c1, float a = 1, bool across = false) {
    x += gx_; y += gy_; a *= ga_;
    if (w < 1 || h < 1 || a < .02f || !go(int(x) - 1, int(y) - 1, int(x + w) + 2, int(y + h) + 2, {4, sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), sn(r, 2), int(c0), int(c1), sn(a, 64), across})) return;
    r = std::min(r, std::min(w, h) / 2);
    each(x - 1, y - 1, x + w + 1, y + h + 1, [&](int px, int py, uint8_t *p) {
      float k = a * boxCov(px + .5f, py + .5f, x, y, w, h, r);
      if (k > 0) put(p, mix(c0, c1, across ? (px - x) / w : (py - y) / h), k);
    });
  }
  // outline, brighter at the top edge like light falling on glass
  void rim(float x, float y, float w, float h, float r, Col c, float a = 1, float t = 1) {
    x += gx_; y += gy_; a *= ga_;
    if (a < .02f || !go(int(x) - 1, int(y) - 1, int(x + w) + 2, int(y + h) + 2, {5, sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), sn(r, 2), int(c), sn(a, 64), sn(t, 8)})) return;
    r = std::min(r, std::min(w, h) / 2);
    each(x - 1, y - 1, x + w + 1, y + h + 1, [&](int px, int py, uint8_t *p) {
      if (px > x + r + t && px < x + w - r - t - 1 && py > y + t + 1 && py < y + h - t - 2) return;
      float k = boxCov(px + .5f, py + .5f, x, y, w, h, r) - boxCov(px + .5f, py + .5f, x + t, y + t, w - 2 * t, h - 2 * t, std::max(0.f, r - t));
      if (k > 0) put(p, c, k * a * (1 - .62f * (py - y) / h));
    });
  }
  // light spilling out around a rounded box
  void aura(float x, float y, float w, float h, float r, float s, Col c, float a) {
    x += gx_; y += gy_; a *= ga_;
    if (a < .02f || !go(int(x - s), int(y - s), int(x + w + s) + 1, int(y + h + s) + 1, {6, sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), sn(s, 1), int(c), sn(a, 48)})) return;
    each(x - s, y - s, x + w + s, y + h + s, [&](int px, int py, uint8_t *p) {
      float d = sd(px + .5f, py + .5f, x, y, w, h, r);
      if (d <= -1 || d >= s) return;
      float k = 1 - std::max(d, 0.f) / s;
      put(p, c, k * k * a);
    });
  }
  void disc(float cx, float cy, float r, Col c, float a = 1) {
    cx += gx_; cy += gy_; a *= ga_;
    if (a < .02f || !go(int(cx - r) - 1, int(cy - r) - 1, int(cx + r) + 2, int(cy + r) + 2, {7, sn(cx, 8), sn(cy, 8), sn(r, 8), int(c), sn(a, 64)})) return;
    each(cx - r - 1, cy - r - 1, cx + r + 1, cy + r + 1, [&](int px, int py, uint8_t *p) {
      float dx = px + .5f - cx, dy = py + .5f - cy, k = r + .5f - std::sqrt(dx * dx + dy * dy);
      if (k > 0) put(p, c, std::min(k, 1.f) * a);
    });
  }
  void glow(float cx, float cy, float r, Col c, float a) {
    cx += gx_; cy += gy_; a *= ga_;
    if (a < .02f || r < 2 || !go(int(cx - r), int(cy - r), int(cx + r) + 1, int(cy + r) + 1, {8, sn(cx, 8), sn(cy, 8), sn(r, 1), int(c), sn(a, 48)})) return;
    float ir = 1 / (r * r);
    each(cx - r, cy - r, cx + r, cy + r, [&](int px, int py, uint8_t *p) {
      float dx = px + .5f - cx, dy = py + .5f - cy, k = 1 - (dx * dx + dy * dy) * ir;
      if (k > 0) put(p, c, k * k * a);
    });
  }
  // arc, angles in turns from 12 o'clock clockwise, colour runs c0 -> c1 along it
  void ring(float cx, float cy, float r, float th, float t0, float t1, Col c0, Col c1, float a = 1) {
    cx += gx_; cy += gy_; a *= ga_;
    float R = r + th / 2, L = t1 - t0;
    if (a < .02f || L <= 0 || !go(int(cx - R) - 1, int(cy - R) - 1, int(cx + R) + 2, int(cy + R) + 2, {9, sn(cx, 8), sn(cy, 8), sn(r, 8), sn(th, 8), sn(t0, 2048), sn(t1, 2048), int(c0), int(c1), sn(a, 64)})) return;
    const float P2 = 6.2831853f;
    float ax = cx + r * std::sin(t0 * P2), ay = cy - r * std::cos(t0 * P2), bx = cx + r * std::sin(t1 * P2), by = cy - r * std::cos(t1 * P2);
    float in2 = std::max(0.f, r - th / 2 - 1) * std::max(0.f, r - th / 2 - 1), out2 = (R + 1) * (R + 1);
    each(cx - R - 1, cy - R - 1, cx + R + 1, cy + R + 1, [&](int px, int py, uint8_t *p) {
      float x = px + .5f - cx, y = py + .5f - cy, d2 = x * x + y * y;
      if (d2 < in2 || d2 > out2) return;
      float t = turn(x, -y) - t0; t -= std::floor(t);
      float d, u;
      if (t <= L) { d = std::fabs(std::sqrt(d2) - r); u = t / L; }
      else { // round ends
        float d0 = std::hypot(px + .5f - ax, py + .5f - ay), d1 = std::hypot(px + .5f - bx, py + .5f - by);
        d = std::min(d0, d1); u = d0 < d1 ? 0 : 1;
      }
      float k = th / 2 + .5f - d;
      if (k > 0) put(p, mix(c0, c1, u), std::min(k, 1.f) * a);
    });
  }
  void line(float xa, float ya, float xb, float yb, float w, Col c, float a = 1) {
    xa += gx_; xb += gx_; ya += gy_; yb += gy_; a *= ga_;
    float m = w / 2 + 1, l = std::min(xa, xb) - m, r = std::max(xa, xb) + m, t = std::min(ya, yb) - m, b = std::max(ya, yb) + m;
    if (a < .02f || !go(int(l), int(t), int(r) + 1, int(b) + 1, {10, sn(xa, 8), sn(ya, 8), sn(xb, 8), sn(yb, 8), sn(w, 8), int(c), sn(a, 64)})) return;
    float dx = xb - xa, dy = yb - ya, q = dx * dx + dy * dy; q = q > 0 ? 1 / q : 0;
    each(l, t, r, b, [&](int px, int py, uint8_t *p) {
      float x = px + .5f - xa, y = py + .5f - ya, u = std::min(1.f, std::max(0.f, (x * dx + y * dy) * q));
      x -= u * dx; y -= u * dy;
      float k = w / 2 + .5f - std::sqrt(x * x + y * y);
      if (k > 0) put(p, c, std::min(k, 1.f) * a);
    });
  }
  // glass tube with moving liquid; level 0..1, ph = wave phase in turns
  void tube(float x, float y, float w, float h, float r, float lv, float ph, Col c0, Col c1, float a = 1) {
    x += gx_; y += gy_; a *= ga_;
    if (a < .02f || !go(int(x) - 1, int(y) - 1, int(x + w) + 2, int(y + h) + 2, {11, sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), sn(lv, 512), sn(ph, 48), int(c0), int(c1), sn(a, 64)})) return;
    float sy = y + h - 2 - lv * (h - 6), s[64];
    for (int i = 0; i < 64; i++) s[i] = i < w ? sy + 1.5f * std::sin((i / w + ph) * 6.2831853f) : 0;
    each(x - 1, y - 1, x + w + 1, y + h + 1, [&](int px, int py, uint8_t *p) {
      float k = boxCov(px + .5f, py + .5f, x, y, w, h, r);
      if (k <= 0) return;
      float u = (px + .5f - x) / w, edge = boxCov(px + .5f, py + .5f, x + 1, y + 1, w - 2, h - 2, r - 1);
      put(p, mix(0x20364C, 0x0B1622, 1 - std::fabs(u - .5f) * 1.7f), k * a);
      int ix = std::min(63, std::max(0, px - int(x)));
      float f = std::min(1.f, std::max(0.f, py + .5f - s[ix]));
      if (f > 0) {
        float v = (py - sy) / (y + h - sy);
        Col c = mix(c0, c1, v);
        c = mix(c, 0x02060C, std::max(0.f, std::fabs(u - .45f) * 1.9f - .45f)); // round body
        put(p, c, f * edge * a);
        float top = 1.6f - std::fabs(py + .5f - s[ix] - 1); if (top > 0) put(p, 0xFFFFFF, std::min(top, 1.f) * .45f * a * edge);
      }
      float g = 1 - std::fabs(u - .22f) * 11; // reflection down the glass
      if (g > 0 && py > y + r * .6f && py < y + h - r * .8f) put(p, 0xFFFFFF, g * .30f * a);
      if (edge < 1) put(p, 0x86A9C8, (k - edge) * .55f * a);
    });
  }
  // filled curve; v[] in 0..1, n points across the width
  void area(float x, float y, float w, float h, const float *v, int n, Col c, float a = 1, float fill = .38f, float lw = 2) {
    if (n < 2) return;
    x += gx_; y += gy_; a *= ga_;
    uint32_t hv = 2166136261u; for (int i = 0; i < n; i++) hv = (hv ^ uint32_t(int(v[i] * 400))) * 16777619u;
    if (a < .02f || !go(int(x) - 2, int(y) - 3, int(x + w) + 3, int(y + h) + 3, {12, sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), n, int(hv), int(c), sn(a, 64)})) return;
    float sc = (n - 1) / w;
    auto yy = [&](float px) { float u = std::min(float(n - 1), std::max(0.f, (px - x) * sc)); int i = std::min(n - 2, int(u)); u -= i; u = u * u * (3 - 2 * u); return y + h - (v[i] + (v[i + 1] - v[i]) * u) * h; };
    // column by column values are the same on every row, so keep them
    static float cv[W], cs[W];
    for (int px = std::max(x0_, int(x)); px < std::min(x1_, int(x + w) + 1); px++) { cv[px] = yy(px + .5f); float q = yy(px + 1.f) - yy(float(px)); cs[px] = 1 / std::sqrt(1 + q * q); }
    each(x, y - 3, x + w, y + h + 1, [&](int px, int py, uint8_t *p) {
      float d = py + .5f - cv[px];
      if (d > 0 && py < y + h) { float k = 1 - (py - y) / h * .95f; put(p, c, fill * k * std::min(d, 1.f) * a); }
      float k = lw / 2 + .5f - std::fabs(d) * cs[px];
      if (k > 0) put(p, c, std::min(k, 1.f) * a);
    });
  }
  // logo coverage mask. sweep: x of a passing light (-1000 = none); cut: visible half width around cx (>= 9999 = all)
  void mask(const LogoMask &m, float fx, float fy, Col c0, Col c1, float a = 1, float sweep = -1000, float cx = 0, float cut = 9999) {
    int x = int(std::lround(fx)) + gx_, y = int(std::lround(fy)) + gy_; a *= ga_;
    if (a < .02f || !go(x, y, x + m.w, y + m.h, {13, int(uintptr_t(m.a4)), x, y, int(c0), int(c1), sn(a, 64), sn(sweep, 1), sn(cut, 1)})) return;
    int st = m.w / 2;
    each(float(x), float(y), float(x + m.w), float(y + m.h), [&](int px, int py, uint8_t *p) {
      int i = px - x, j = py - y;
      if (i < 0 || j < 0 || i >= m.w || j >= m.h) return;
      int v = m.a4[j * st + i / 2]; v = i & 1 ? v & 15 : v >> 4;
      if (!v) return;
      float k = v / 15.f * a, e = (cut - std::fabs(px - cx)) / 14;
      if (e < 1) { if (e <= 0) return; k *= e; }
      Col c = mix(c0, c1, j / float(m.h));
      float s = 1 - std::fabs(px + (py - y) * .5f - sweep) / 22; // slanted like the lettering
      if (s > 0) c = mix(c, 0xFFFFFF, s);
      put(p, c, k);
    });
  }

  // finished rows -> panel colours (big-endian 565), dithered
  static void to565(const uint8_t *src, uint16_t *dst, int x, int y, int n) {
    static const uint8_t B[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const uint8_t *b = B[y & 3];
    for (int i = 0; i < n; i++, src += 3) {
      int t = b[(x + i) & 3], r = src[0] + (t >> 1), g = src[1] + (t >> 2), bl = src[2] + (t >> 1);
      if (r > 255) r = 255; if (g > 255) g = 255; if (bl > 255) bl = 255;
      uint16_t c = (r >> 3) << 11 | (g >> 2) << 5 | bl >> 3;
      dst[i] = c >> 8 | c << 8;
    }
  }

private:
  bool on_ = false;
  uint8_t *b_ = nullptr;
  int y0_ = 0, y1_ = 0, x0_ = 0, x1_ = W, gx_ = 0, gy_ = 0;
  float ga_ = 1;
  const lgfx::IFont *f_ = &fonts::Font0;
  LGFX_Sprite sp_;
  // snaps v to steps of 1/s and returns the step: what is painted is exactly what was hashed
  static int sn(float &v, float s) { int q = int(std::floor(v * s + .5f)); v = q / s; return q; }
  uint8_t *at(int x, int y) { return b_ + ((y - y0_) * W + x) * 3; }
  static void put(uint8_t *p, Col c, float a) {
    int k = a >= 1 ? 256 : int(a * 256);
    p[0] += ((int(c >> 16) - p[0]) * k) >> 8; p[1] += ((int(c >> 8 & 255) - p[1]) * k) >> 8; p[2] += ((int(c & 255) - p[2]) * k) >> 8;
  }
  template <class F> void each(float xa, float ya, float xb, float yb, F f) {
    int l = std::max(x0_, int(std::floor(xa))), r = std::min(x1_, int(std::ceil(xb))), t = std::max(y0_, int(std::floor(ya))), b = std::min(y1_, int(std::ceil(yb)));
    for (int y = t; y < b; y++) { uint8_t *p = at(l, y); for (int x = l; x < r; x++, p += 3) f(x, y, p); }
  }
  static float sd(float px, float py, float x, float y, float w, float h, float r) {
    float dx = std::fabs(px - x - w / 2) - w / 2 + r, dy = std::fabs(py - y - h / 2) - h / 2 + r;
    if (dx <= 0) return dy - r;
    if (dy <= 0) return dx - r;
    return std::sqrt(dx * dx + dy * dy) - r;
  }
  static float boxCov(float px, float py, float x, float y, float w, float h, float r) { float k = .5f - sd(px, py, x, y, w, h, r); return k < 0 ? 0 : k > 1 ? 1 : k; }
  static float turn(float s, float c) { // clockwise from 12 o'clock, 0..1 (error < 0.0008)
    float as = std::fabs(s), ac = std::fabs(c), q = as < ac ? as / ac : ac > 0 || as > 0 ? ac / as : 0, z = q * q;
float t = q * (.159134f + z * (-.052569f + z * (.02867f + z * (-.013549f + z * .003316f))));
    if (as > ac) t = .25f - t;
    if (c < 0) t = .5f - t;
    return s < 0 ? 1 - t : t;
  }
  bool go(int xa, int ya, int xb, int yb, std::initializer_list<int> v) { // true = paint now
    if (on_) return yb > y0_ && ya < y1_ && xb > x0_ && xa < x1_;
    int i0 = std::max(0, xa) / TW, i1 = std::min(W, xb), j0 = std::max(0, ya) / TH, j1 = std::min(H, yb);
    for (int j = j0; j * TH < j1; j++) for (int i = i0; i * TW < i1; i++) for (int q : v) hash[j][i] = (hash[j][i] ^ uint32_t(q)) * 16777619u;
    return false;
  }
};
} // namespace svc
