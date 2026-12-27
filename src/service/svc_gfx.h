// Small software painter for the service tool: gradients, glow, soft edges and
// smooth fonts, painted in horizontal strips of 24-bit colour and dithered down
// to the 16-bit panel (no visible colour steps).
// Pass 1 ("measure") only records which 40x20 tiles every call touches; pass 2
// paints the tiles whose content changed. So a page can animate a small part
// without repainting - or flickering - the rest, on a board with little RAM.
// Speed: every shape works out per row which pixels are solid (written four at a
// time) and which few lie on an edge; only those need real geometry. Measured on
// the emulated chip with tools/esp_bench - run it after touching this file.
#pragma once
#include <LovyanGFX.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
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
inline Col mixk(Col a, Col b, int k) { // k 0..256
  const uint32_t M = 0xFF00FF; uint32_t i = 256 - k;
  return (((a & M) * i + (b & M) * k) >> 8 & M) | (((a >> 8 & 255) * i + (b >> 8 & 255) * k) & 0xFF00);
}
inline std::string thai(const std::string &);
enum Al { LEFT, CENTER, RIGHT };

class Gfx {
public:
  static const int W = 480, H = 320, TW = 40, TH = 20, NX = W / TW, NY = H / TH;
  uint32_t hash[NY][NX];
#ifdef BATTLAB_SIM
  void (*spy)(const lgfx::IFont *, const char *) = nullptr; // tests look at every text drawn
#endif

  // The measuring pass also writes down every shape, so that the strips are painted from that list and
  // the page (texts, numbers, positions) is worked out once a frame. Without room it is worked out per strip.
  struct Op { uint8_t k; int16_t l, t, r, b; float f[8]; Col c0, c1; const void *p; };
  void room(void *mem, size_t bytes) { ops_ = static_cast<Op *>(mem); cap_ = mem ? bytes : 0; }
  bool listed() const { return cap_ && !full_; }
  size_t used() const { return nop_ * sizeof(Op) + pool_; }
  void replay() {
    group();
    for (int i = 0; i < nop_; i++) {
      const Op &o = ops_[i]; const float *f = o.f;
      if (o.b <= y0_ || o.t >= y1_ || o.r <= x0_ || o.l >= x1_) continue;
      switch (o.k) {
        case 1: f_ = static_cast<const lgfx::IFont *>(o.p); glyphs(str(o), int(f[0]), int(f[1]), o.c0, f[2]); break;
        case 2: backdrop(o.c0, o.c1, int(f[0]), int(f[1]), f[2], Col(f[4]), f[3]); break;
        case 3: dim(f[0]); break;
        case 4: box(f[0], f[1], f[2], f[3], f[4], o.c0, o.c1, f[5]); break;
        case 5: rim(f[0], f[1], f[2], f[3], f[4], o.c0, f[5], f[6]); break;
        case 6: aura(f[0], f[1], f[2], f[3], f[4], f[5], o.c0, f[6]); break;
        case 7: disc(f[0], f[1], f[2], o.c0, f[3]); break;
        case 8: glow(f[0], f[1], f[2], o.c0, f[3]); break;
        case 9: ring(f[0], f[1], f[2], f[3], f[4], f[5], o.c0, o.c1, f[6]); break;
        case 10: line(f[0], f[1], f[2], f[3], f[4], o.c0, f[5]); break;
        case 11: tube(f[0], f[1], f[2], f[3], f[4], f[5], f[6], o.c0, o.c1, f[7]); break;
        case 12: area(f[0], f[1], f[2], f[3], reinterpret_cast<const float *>(str(o)), int(o.c1), o.c0, f[4], f[5], f[6]); break;
        case 13: mask(*static_cast<const LogoMask *>(o.p), f[0], f[1], o.c0, o.c1, f[2], f[3], f[4], f[5]); break;
      }
    }
  }

  void measure() { on_ = full_ = false; nop_ = 0; pool_ = 0; for (auto &r : hash) for (auto &h : r) h = 2166136261u; }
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
    if (!go(l - 3, y - fh, l + w + 4, y + fh, {1, int(th), l, y, int(c), sn(a, 32), int(uintptr_t(f_))})) { rec(1, {float(l), float(y), a}, c, 0, f_, t.c_str(), t.size() + 1); return; }
    glyphs(t.c_str(), l, y, c, a);
  }

  // ---- fills ----
  // page background: vertical gradient with one soft light. Exact every 16 px, straight in between
  void backdrop(Col top, Col bot, int lx, int ly, float lr, Col light, float la) {
    int q = int(la * 40);
    if (!go(0, 0, W, H, {2, int(top), int(bot), lx, ly, int(lr), int(light), q})) { rec(2, {float(lx), float(ly), lr, q / 40.f, float(light)}, top, bot); return; }
    la = q / 40.f;
    float ir = 1 / (lr * lr);
    const int L[3] = {int(light >> 16), int(light >> 8 & 255), int(light & 255)};
    for (int y = y0_; y < y1_; y++) {
      Col c = mix(top, bot, y / float(H - 1));
      const int C[3] = {int(c >> 16), int(c >> 8 & 255), int(c & 255)};
      float e = 1 - float(y - ly) * (y - ly) * ir;
      auto lit = [&](int x) { float d = e - float(x - lx) * (x - lx) * ir; return d > 0 ? int(d * d * la * 65536) : 0; };
      uint8_t *p = at(x0_, y);
      int xs = x0_ & ~15, k0 = lit(xs);
      for (int x = xs; x < x1_; x += 16) {
        int k1 = lit(x + 16), cut = std::max(0, x0_ - x), n = std::min(16, x1_ - x) - cut;
        if (!k0 && !k1) { run(p, n, c); p += n * 3; }
        else {
          int r = (C[0] << 16) + (L[0] - C[0]) * k0, g = (C[1] << 16) + (L[1] - C[1]) * k0, b = (C[2] << 16) + (L[2] - C[2]) * k0, dk = (k1 - k0) >> 4;
          int dr = (L[0] - C[0]) * dk, dg = (L[1] - C[1]) * dk, db = (L[2] - C[2]) * dk;
          r += dr * cut; g += dg * cut; b += db * cut;
          for (; n--; p += 3) { p[0] = r >> 16; p[1] = g >> 16; p[2] = b >> 16; r += dr; g += dg; b += db; }
        }
        k0 = k1;
      }
    }
  }
  void dim(float a) { // darken everything (behind a dialog)
    if (!go(0, 0, W, H, {3, sn(a, 32)})) { rec(3, {a}, 0); return; }
    for (int y = y0_; y < y1_; y++) runA(at(x0_, y), x1_ - x0_, 0, k256(a));
  }
  // rounded box, top colour -> bottom colour
  void box(float x, float y, float w, float h, float r, Col c0, Col c1, float a = 1) {
    x += gx_; y += gy_; a *= ga_;
    if (w < 1 || h < 1 || a < .02f) return;
    if (!go(int(x) - 1, int(y) - 1, int(x + w) + 2, int(y + h) + 2, {4, sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), sn(r, 2), int(c0), int(c1), sn(a, 64)})) { rec(4, {x, y, w, h, r, a}, c0, c1); return; }
    r = std::min(r, std::min(w, h) / 2);
    const float ih = 256 / h; const int A = k256(a);
    rows(y, h, [&](int py) {
      Col c = c0 == c1 ? c0 : mixk(c0, c1, std::min(256, std::max(0, int((py - y) * ih))));
      Edge e(x, y, w, h, r, py);
      auto side = [&](int l, int q) { for (l = std::max(l, x0_), q = std::min(q, x1_); l < q; l++) { float k = boxCov(l + .5f, py + .5f, x, y, w, h, r); if (k > 0) put(at(l, py), c, int(k * A)); } };
      side(e.l0, e.l); side(e.r, e.r0);
      span(e.l, e.r, py, c, int(e.v * A));
    });
  }
  // outline, brighter at the top edge like light falling on glass
  void rim(float x, float y, float w, float h, float r, Col c, float a = 1, float t = 1) {
    x += gx_; y += gy_; a *= ga_;
    if (a < .02f) return;
    if (!go(int(x) - 1, int(y) - 1, int(x + w) + 2, int(y + h) + 2, {5, sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), sn(r, 2), int(c), sn(a, 64), sn(t, 8)})) { rec(5, {x, y, w, h, r, a, t}, c); return; }
    outline(x, y, w, h, std::min(r, std::min(w, h) / 2), c, a, t, .62f);
  }
  // light spilling out around a rounded box
  void aura(float x, float y, float w, float h, float r, float s, Col c, float a) {
    x += gx_; y += gy_; a *= ga_;
    if (a < .02f) return;
    if (!go(int(x - s), int(y - s), int(x + w + s) + 1, int(y + h + s) + 1, {6, sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), sn(s, 1), int(c), sn(a, 48)})) { rec(6, {x, y, w, h, r, s, a}, c); return; }
    const float is = 1 / s, A = a * 256;
    auto fall = [&](float d) { float k = 1 - std::max(d, 0.f) * is; return k > 0 ? int(k * k * A) : 0; };
    int sl[24], sr[24], n = std::min(24, int(s) + 2); // straight sides: the same on every row
    const float fx = x - std::floor(x), fr = x + w - std::floor(x + w);
    for (int i = 0; i < n; i++) { sl[i] = fall(i + fx - .5f); sr[i] = fall(i + .5f - fr); } // i pixels out from the edge
    const float ax = x + r, bx = x + w - r, ay = y + r, by = y + h - r, R2 = (r + s) * (r + s), in = std::max(0.f, r - 1), I2 = in * in;
    rows(y - s, h + 2 * s, [&](int py) {
      float yc = py + .5f, dy = yc < ay ? ay - yc : yc > by ? yc - by : 0;
      if (dy <= 0) {
        int l = int(std::floor(x)), q = int(std::floor(x + w));
        for (int i = 0; i < n; i++) { if (l - i >= x0_ && l - i < x1_) put(at(l - i, py), c, sl[i]); if (q + i >= x0_ && q + i < x1_) put(at(q + i, py), c, sr[i]); }
        return;
      }
      float o = R2 - dy * dy; if (o <= 0) return;
      o = std::sqrt(o); float q = I2 - dy * dy, i = q > 0 ? std::sqrt(q) : 0;
      auto arc = [&](float cx, int l, int e) { for (l = std::max(l, x0_), e = std::min(e, x1_); l < e; l++) { float dx = l + .5f - cx, d = std::sqrt(dx * dx + dy * dy) - r; if (d > -1) put(at(l, py), c, fall(d)); } };
      int ml = int(std::ceil(ax - .5f)), mr = int(std::ceil(bx - .5f));
      arc(ax, int(ax - o), std::min(ml, int(ax - i) + 1)); arc(bx, std::max(mr, int(bx + i) - 1), int(bx + o) + 1);
      if (dy - r > -1) span(ml, mr, py, c, fall(dy - r));
    });
  }
  void disc(float cx, float cy, float r, Col c, float a = 1) {
    cx += gx_; cy += gy_; a *= ga_;
    if (a < .02f) return;
    if (!go(int(cx - r) - 1, int(cy - r) - 1, int(cx + r) + 2, int(cy + r) + 2, {7, sn(cx, 8), sn(cy, 8), sn(r, 8), int(c), sn(a, 64)})) { rec(7, {cx, cy, r, a}, c); return; }
    const int A = k256(a); const float o2 = (r + .5f) * (r + .5f), i2 = r > .5f ? (r - .5f) * (r - .5f) : 0;
    rows(cy - r - .5f, 2 * r + 1, [&](int py) {
      float dy = py + .5f - cy, q = o2 - dy * dy; if (q <= 0) return;
      float o = std::sqrt(q), i = i2 - dy * dy; i = i > 0 ? std::sqrt(i) : 0;
      int l = int(std::ceil(cx - i - .5f)), e = std::max(l, int(std::floor(cx + i - .5f)) + 1);
      auto edge = [&](int f, int t) { for (f = std::max(f, x0_), t = std::min(t, x1_); f < t; f++) { float dx = f + .5f - cx, k = r + .5f - std::sqrt(dx * dx + dy * dy); if (k > 0) put(at(f, py), c, int(std::min(k, 1.f) * A)); } };
      edge(int(cx - o - .5f), l); span(l, e, py, c, A); edge(e, int(cx + o + .5f) + 1);
    });
  }
  void glow(float cx, float cy, float r, Col c, float a) {
    cx += gx_; cy += gy_; a *= ga_;
    if (a < .02f || r < 2) return;
    if (!go(int(cx - r), int(cy - r), int(cx + r) + 1, int(cy + r) + 1, {8, sn(cx, 8), sn(cy, 8), sn(r, 1), int(c), sn(a, 48)})) { rec(8, {cx, cy, r, a}, c); return; }
    const float ir = 1 / (r * r), S = 1 << 20; const int A = k256(a), d2 = -int(2 * ir * S);
    rows(cy - r, 2 * r, [&](int py) {
      float dy = py + .5f - cy, q = r * r - dy * dy; if (q <= 0) return;
      float o = std::sqrt(q); int l = int(std::ceil(cx - o - .5f)), e = std::min(x1_, int(std::floor(cx + o - .5f)) + 1);
      if (std::max(l, x0_) >= e) return;
      float dx = l + .5f - cx; int v = int((q - dx * dx) * ir * S), d1 = -int((2 * dx + 1) * ir * S); // the parabola, step by step
      if (l < x0_) { int m = x0_ - l; v += m * d1 + m * (m - 1) / 2 * d2; d1 += m * d2; l = x0_; } // same steps wherever the strip is cut
      const int R = c >> 16, G = c >> 8 & 255, B = c & 255;
      for (uint8_t *p = at(l, py); l < e; l++, p += 3) {
        int u = v > 0 ? v >> 8 : 0, k = (u * u >> 8) * A >> 16; // u 0..4096
        p[0] += (R - p[0]) * k >> 8; p[1] += (G - p[1]) * k >> 8; p[2] += (B - p[2]) * k >> 8;
        v += d1; d1 += d2;
      }
    });
  }
  // arc, angles in turns from 12 o'clock clockwise, colour runs c0 -> c1 along it
  void ring(float cx, float cy, float r, float th, float t0, float t1, Col c0, Col c1, float a = 1) {
    cx += gx_; cy += gy_; a *= ga_;
    if (a < .02f || t1 <= t0) return;
    int q[7] = {sn(cx, 8), sn(cy, 8), sn(r, 8), sn(th, 8), sn(t0, 2048), sn(t1, 2048), sn(a, 64)};
    const float P2 = 6.2831853f, R = r + th / 2 + 1, L = t1 - t0; const bool whole = L >= .9995f;
    float sx = std::sin(t0 * P2), sy = -std::cos(t0 * P2), ex = std::sin(t1 * P2), ey = -std::cos(t1 * P2);
    float l = cx - R, t = cy - R, rr = cx + R, b = cy + R;
    if (!whole) { // only as large as this piece of the circle
      float m = th / 2 + 1; l = cx + r * std::min(sx, ex) - m; rr = cx + r * std::max(sx, ex) + m; t = cy + r * std::min(sy, ey) - m; b = cy + r * std::max(sy, ey) + m;
      for (int k = int(std::ceil(t0 * 4)); k <= t1 * 4; k++) switch (k & 3) { case 0: t = cy - R; break; case 1: rr = cx + R; break; case 2: b = cy + R; break; case 3: l = cx - R; break; }
    }
    if (!go(int(std::floor(l)), int(std::floor(t)), int(std::ceil(rr)), int(std::ceil(b)), {9, q[0], q[1], q[2], q[3], q[4], q[5], int(c0), int(c1), q[6]})) { rec(9, {cx, cy, r, th, t0, t1, a}, c0, c1); return; }
    const int A = k256(a);
    const float ax = r * sx, ay = r * sy, bx = r * ex, by = r * ey, h = th / 2 + .5f, iL = 1 / L;
    const float o2 = (r + h) * (r + h), i1 = std::max(0.f, r - h), i2 = i1 * i1, fo = std::max(0.f, r + h - 1), fi = r - h + 1, fo2 = fo * fo, fi2 = fi > 0 ? fi * fi : -1;
    const int xl = std::max(x0_, int(std::floor(l))), xr = std::min(x1_, int(std::ceil(rr)));
    rows(t, b - t, [&](int py) {
      float y = py + .5f - cy, y2 = y * y, o = o2 - y2; if (o <= 0) return;
      o = std::sqrt(o); float in = i2 - y2; in = in > 0 ? std::sqrt(in) : 0;
      int f0 = int(std::floor(cx - o - .5f)), e0 = int(std::ceil(cx - in + .5f)), f1 = int(std::floor(cx + in - .5f)), e1 = int(std::ceil(cx + o + .5f));
      if (in <= 0) { e0 = e1; f1 = e1; }
      auto each = [&](int f, int e) {
        f = std::max(f, xl); e = std::min(e, xr);
        if (f >= e) return;
        uint8_t *p = at(f, py);
        for (float x = f + .5f - cx; f < e; f++, x += 1, p += 3) {
          float d2 = x * x + y2;
          if (d2 <= i2 || d2 >= o2) continue;
          int k = A; float u = 0; bool on = true;
          if (!whole) { bool pa = sx * y - sy * x >= 0, pb = x * ey - y * ex >= 0; on = L <= .5f ? pa && pb : pa || pb; }
          if (on) {
            if (d2 > fo2 || d2 < fi2) k = int((h - std::fabs(std::sqrt(d2) - r)) * A);
            if (c0 != c1) { u = turn(x, -y) - t0; u -= std::floor(u); u = std::min(1.f, u * iL); }
          } else { // round ends
            float p0 = (x - ax) * (x - ax) + (y - ay) * (y - ay), p1 = (x - bx) * (x - bx) + (y - by) * (y - by), m = std::min(p0, p1);
            if (m >= h * h) continue;
            u = p0 < p1 ? 0 : 1; k = int(std::min(1.f, h - std::sqrt(m)) * A);
          }
          if (k > 0) put(p, c0 == c1 ? c0 : mixk(c0, c1, int(u * 256)), std::min(k, A));
        }
      };
      if (whole && c0 == c1 && fo2 > y2) { // solid middles in one go
        float s = std::sqrt(fo2 - y2), z = fi2 > y2 ? std::sqrt(fi2 - y2) : 0;
        int a0 = int(std::ceil(cx - s - .5f)), b1 = int(std::floor(cx + s - .5f)) + 1;
        if (z <= 0) { each(f0, a0); span(a0, b1, py, c0, A); each(b1, e1); }
        else { int a1 = int(std::floor(cx - z - .5f)) + 1, b0 = int(std::ceil(cx + z - .5f)); each(f0, a0); span(a0, a1, py, c0, A); if (in <= 0) each(a1, b0); else { each(a1, e0); each(f1, b0); } span(b0, b1, py, c0, A); each(b1, e1); }
      } else { each(f0, e0); each(f1, e1); }
    });
  }
  void line(float xa, float ya, float xb, float yb, float w, Col c, float a = 1) {
    if (w >= 1.5f && (xa == xb || ya == yb)) { box(std::min(xa, xb) - w / 2, std::min(ya, yb) - w / 2, std::fabs(xb - xa) + w, std::fabs(yb - ya) + w, w / 2, c, c, a); return; }
    xa += gx_; xb += gx_; ya += gy_; yb += gy_; a *= ga_;
    float m = w / 2 + 1, l = std::min(xa, xb) - m, r = std::max(xa, xb) + m, t = std::min(ya, yb) - m, b = std::max(ya, yb) + m;
    if (a < .02f) return;
    if (!go(int(l), int(t), int(r) + 1, int(b) + 1, {10, sn(xa, 8), sn(ya, 8), sn(xb, 8), sn(yb, 8), sn(w, 8), int(c), sn(a, 64)})) { rec(10, {xa, ya, xb, yb, w, a}, c); return; }
    float dx = xb - xa, dy = yb - ya, q = dx * dx + dy * dy, h = w / 2 + .5f; q = q > 0 ? 1 / q : 0;
    const int A = k256(a);
    each(l, t, r, b, [&](int px, int py, uint8_t *p) {
      float x = px + .5f - xa, y = py + .5f - ya, u = std::min(1.f, std::max(0.f, (x * dx + y * dy) * q));
      x -= u * dx; y -= u * dy;
      float d = x * x + y * y; if (d >= h * h) return;
      put(p, c, int(std::min(h - std::sqrt(d), 1.f) * A));
    });
  }
  // glass tube with moving liquid; level 0..1, ph = wave phase in turns
  void tube(float x, float y, float w, float h, float r, float lv, float ph, Col c0, Col c1, float a = 1) {
    x += gx_; y += gy_; a *= ga_;
    int wv = sn(ph, 64);
    // the wave only touches the rows around the surface; the rest of the tube stands still
    int q[6] = {sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), sn(lv, 512), sn(a, 64)};
    if (a < .02f) return;
    const float sy = y + h - 2 - lv * (h - 6);
    bool hit = go(int(x) - 1, int(y) - 1, int(x + w) + 2, int(y + h) + 2, {11, q[0], q[1], q[2], q[3], q[4], q[5], int(c0), int(c1)});
    if (!on_) { rec(11, {x, y, w, h, r, lv, ph, a}, c0, c1); go(int(x), int(sy) - 3, int(x + w) + 1, int(sy) + 5, {14, wv}); return; }
    if (!hit) return;
    const int A = k256(a), xi = int(std::floor(x)), n = std::min(64, int(std::ceil(x + w)) - xi);
    static int surf[64]; static uint16_t shade[64], shine[64]; static Col glass[64]; // by column
    const float iw = 1 / w;
    for (int i = 0; i < n; i++) {
      float u = (xi + i + .5f - x) * iw, g = 1 - std::fabs(u - .22f) * 11;
      surf[i] = int((sy + 1.5f * std::sin((u + ph) * 6.2831853f)) * 256);
      glass[i] = mix(0x20364C, 0x0B1622, 1 - std::fabs(u - .5f) * 1.7f);
      shade[i] = k256(unit(std::fabs(u - .45f) * 1.9f - .45f)); // round body
      shine[i] = g > 0 ? int(g * .30f * 256) : 0;               // reflection down the glass
    }
    int p0 = 0, p1 = 0; // the longest run of columns without shade or reflection: solid below the surface
    for (int i = 0, f = 0; i <= n; i++) if (i == n || shade[i] || shine[i]) { if (i - f > p1 - p0) { p0 = f; p1 = i; } f = i + 1; }
    p0 += xi; p1 += xi;
    const float il = 256 / (y + h - sy);
    rows(y, h, [&](int py) {
      Edge e(x, y, w, h, r, py);
      int v = std::min(256, std::max(0, int((py - sy) * il))), yy = py * 256 + 128;
      Col liq = mixk(c0, c1, v); bool below = py > sy + 4, above = py < sy - 3, sh = py > y + r * .6f && py < y + h - r * .8f;
      const bool solid = below && p0 >= e.l && p1 <= e.r && p1 > p0;
      if (solid) span(p0, p1, py, liq, int(e.v * A));
      for (int px = std::max(x0_, e.l0), end = std::min(x1_, e.r0); px < end; px++) {
        if (solid && px == p0) { px = p1 - 1; continue; }
        int i = std::min(n - 1, std::max(0, px - xi)), top = 0; Col c;
        if (above) c = glass[i];
        else {
          c = shade[i] ? mixk(liq, 0x02060C, shade[i]) : liq;
          if (!below) {
            int d = yy - surf[i]; c = d <= 0 ? glass[i] : d < 256 ? mixk(glass[i], c, d) : c;
            top = 410 - std::abs(d - 256); top = d <= 0 || top <= 0 ? 0 : std::min(top, 256) * 115 >> 8;
          }
        }
        if (top) c = mixk(c, 0xFFFFFF, top);
        if (sh && shine[i]) c = mixk(c, 0xFFFFFF, shine[i]);
        int k = px >= e.l && px < e.r ? int(e.v * A) : int(boxCov(px + .5f, py + .5f, x, y, w, h, r) * A);
        if (k > 255) { uint8_t *p = at(px, py); p[0] = c >> 16; p[1] = c >> 8; p[2] = c; } else if (k > 0) put(at(px, py), c, k);
      }
    });
    outline(x, y, w, h, r, 0x86A9C8, .55f * a, 1, 0);
  }
  // filled curve; v[] in 0..1, n points across the width
  void area(float x, float y, float w, float h, const float *v, int n, Col c, float a = 1, float fill = .38f, float lw = 2) {
    if (n < 2) return;
    x += gx_; y += gy_; a *= ga_;
    uint32_t hv = 2166136261u; for (int i = 0; i < n; i++) hv = (hv ^ uint32_t(int(v[i] * 400))) * 16777619u;
    if (a < .02f) return;
    if (!go(int(x) - 2, int(y) - 3, int(x + w) + 3, int(y + h) + 3, {12, sn(x, 8), sn(y, 8), sn(w, 8), sn(h, 8), n, int(hv), int(c), sn(a, 64)})) { rec(12, {x, y, w, h, a, fill, lw}, c, n, nullptr, v, n * sizeof(float)); return; }
    float sc = (n - 1) / w;
    auto yy = [&](float px) { float u = std::min(float(n - 1), std::max(0.f, (px - x) * sc)); int i = std::min(n - 2, int(u)); u -= i; u = u * u * (3 - 2 * u); return y + h - (v[i] + (v[i + 1] - v[i]) * u) * h; };
    // the curve and its slope are the same on every row, so work them out once a strip
    static int16_t cv[W]; static uint16_t cs[W];
    const int l = std::max(x0_, int(std::floor(x))), e = std::min(x1_, int(std::ceil(x + w)));
    for (int px = l; px < e; px++) { cv[px] = int(yy(px + .5f) * 64); float q = yy(px + 1.f) - yy(float(px)); cs[px] = q > -.02f && q < .02f ? 256 : int(256 / std::sqrt(1 + q * q)); }
    const int A = k256(a), half = int((lw / 2 + .5f) * 256);
    rows(y - 3, h + 4, [&](int py) {
      const int yq = py * 64 + 32; const int F = py < y + h ? int(fill * a * 256 * std::min(1.f, 1 - (py - y) / h * .95f)) : 0;
      uint8_t *p = at(l, py);
      for (int px = l; px < e; px++, p += 3) {
        int d = yq - cv[px]; // 1/64 px
        if (d < -256) continue;
        if (d > 0 && F > 0) put(p, c, d >= 64 ? F : F * d >> 6);
        int k = half - (std::abs(d) * cs[px] >> 6);
        if (k > 0) put(p, c, std::min(k, 256) * A >> 8);
      }
    });
  }
  // logo coverage mask. sweep: x of a passing light (-1000 = none); cut: visible half width around cx (>= 9999 = all)
  void mask(const LogoMask &m, float fx, float fy, Col c0, Col c1, float a = 1, float sweep = -1000, float cx = 0, float cut = 9999) {
    int x = int(std::lround(fx)) + gx_, y = int(std::lround(fy)) + gy_; a *= ga_;
    if (a < .02f) return;
    if (!go(x, y, x + m.w, y + m.h, {13, int(uintptr_t(m.a4)), x, y, int(c0), int(c1), sn(a, 64), sn(sweep, 1), sn(cut, 1)})) { rec(13, {float(x), float(y), a, sweep, cx, cut}, c0, c1, &m); return; }
    const int st = m.w / 2, A = k256(a), l = std::max(x0_, x), e = std::min(x1_, x + m.w);
    rows(float(y), float(m.h), [&](int py) {
      int j = py - y; if (j < 0 || j >= m.h) return;
      Col c = mixk(c0, c1, j * 256 / m.h);
      const uint8_t *src = m.a4 + j * st;
      const bool lit = sweep > x - 60 && sweep < x + m.w + 60; const float mid = sweep - j * .5f;
      uint8_t *p = at(l, py);
      for (int px = l; px < e; px++, p += 3) {
        int i = px - x, v = src[i >> 1]; v = i & 1 ? v & 15 : v >> 4;
        if (!v) continue;
        int k = v * A * 4370 >> 16; // v / 15
        if (cut < 9999) { float q = (cut - std::fabs(px - cx)) / 14; if (q <= 0) continue; if (q < 1) k = int(k * q); }
        Col o = c;
        if (lit) { float s = 1 - std::fabs(px - mid) / 22; if (s > 0) o = mix(c, 0xFFFFFF, s); } // slanted like the lettering
        put(p, o, k);
      }
    });
  }

  // finished rows -> panel colours (big-endian 565), dithered. v - v/32 keeps white white without a limit check
  static void to565(const uint8_t *src, uint16_t *dst, int x, int y, int n) {
    static const uint8_t B[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const uint8_t *b = B[y & 3];
    for (int f = 0; f < 4; f++) { // every fourth pixel has the same dither step: one short loop each
      const int t = b[(x + f) & 3], q = t >> 1, q6 = t >> 2;
      const uint8_t *s = src + f * 3; uint16_t *d = dst + f;
      for (int m = (n - f + 3) >> 2; m > 0; m--, s += 12, d += 4) {
        int r = s[0], g = s[1], l = s[2];
        r += q - (r >> 5); l += q - (l >> 5); g += q6 - (g >> 6);
        *d = (r & 0xF8) | g >> 5 | (g & 0x1C) << 11 | (l & 0xF8) << 5;
      }
    }
  }

private:
  bool on_ = false;
  uint8_t *b_ = nullptr;
  int y0_ = 0, y1_ = 0, x0_ = 0, x1_ = W, gx_ = 0, gy_ = 0;
  float ga_ = 1;
  const lgfx::IFont *f_ = &fonts::Font0;
  LGFX_Sprite sp_;
  Op *ops_ = nullptr; size_t cap_ = 0, pool_ = 0; int nop_ = 0; bool full_ = false; int box_[4];
  // shapes grow from the start of the list, texts and curves from its end
  void rec(uint8_t k, std::initializer_list<float> f, Col c0, Col c1 = 0, const void *p = nullptr, const void *data = nullptr, size_t n = 0) {
    if (on_ || !cap_ || full_) return;
    const size_t len = n; n = (n + 3) & ~size_t(3);
    if ((nop_ + 1) * sizeof(Op) + pool_ + n > cap_) { full_ = true; return; }
    Op &o = ops_[nop_++]; o.k = k; o.c0 = c0; o.c1 = c1; o.p = p;
    o.l = box_[0]; o.t = box_[1]; o.r = box_[2]; o.b = box_[3]; std::copy(f.begin(), f.end(), o.f);
    if (n) { pool_ += n; memcpy(end() - pool_, data, len); o.f[7] = float(pool_); } // f[7]: where the text or curve is
  }
  char *end() const { return reinterpret_cast<char *>(ops_) + (cap_ & ~size_t(3)); }
  const char *str(const Op &o) const { return end() - size_t(o.f[7]); }
  void glyphs(const char *t, int l, int y, Col c, float a) {
    sp_.setFont(f_);
    sp_.setTextDatum(lgfx::textdatum_t::middle_left);
    Col f = a >= 1 ? c : mix(0x0C1723, c, a);
    sp_.setTextColor(lgfx::color888(f >> 16, f >> 8 & 255, f & 255)); // blends with what is behind
    sp_.drawString(t, l, y - y0_);
  }
  // snaps v to steps of 1/s and returns the step: what is painted is exactly what was hashed
  static int sn(float &v, float s) { int q = int(std::floor(v * s + .5f)); v = q / s; return q; }
  static float unit(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
  static int k256(float a) { return a >= 1 ? 256 : a <= 0 ? 0 : int(a * 256); }
  uint8_t *at(int x, int y) { return b_ + ((y - y0_) * W + x) * 3; }
  static inline __attribute__((always_inline)) void put(uint8_t *p, Col c, int k) { // k 0..256
    p[0] += (int(c >> 16) - p[0]) * k >> 8; p[1] += (int(c >> 8 & 255) - p[1]) * k >> 8; p[2] += (int(c & 255) - p[2]) * k >> 8;
  }
  static void run(uint8_t *p, int n, Col c) { // n solid pixels, four at a time
    const uint8_t r = c >> 16, g = c >> 8, b = c;
    for (; n > 0 && (uintptr_t(p) & 3); n--, p += 3) { p[0] = r; p[1] = g; p[2] = b; }
    const uint32_t w0 = r | g << 8 | b << 16 | uint32_t(r) << 24, w1 = g | b << 8 | r << 16 | uint32_t(g) << 24, w2 = b | r << 8 | g << 16 | uint32_t(b) << 24;
    uint32_t *q = reinterpret_cast<uint32_t *>(p);
    for (; n >= 4; n -= 4, q += 3) { q[0] = w0; q[1] = w1; q[2] = w2; }
    for (p = reinterpret_cast<uint8_t *>(q); n > 0; n--, p += 3) { p[0] = r; p[1] = g; p[2] = b; }
  }
  static void runA(uint8_t *p, int n, Col c, int k) { // n pixels blended by k/256
    if (k <= 0) return;
    if (k >= 256) { run(p, n, c); return; }
    const uint32_t r = (c >> 16) * k + 128, g = (c >> 8 & 255) * k + 128, b = (c & 255) * k + 128, i = 256 - k;
    auto one = [&](uint8_t *p) { p[0] = (p[0] * i + r) >> 8; p[1] = (p[1] * i + g) >> 8; p[2] = (p[2] * i + b) >> 8; }; // same rounding as below
    for (; n > 0 && (uintptr_t(p) & 3); n--, p += 3) one(p);
    const uint32_t e0 = r | b << 16, o0 = g | r << 16, e1 = g | r << 16, o1 = b | g << 16, e2 = b | g << 16, o2 = r | b << 16, M = 0x00FF00FF;
    uint32_t *q = reinterpret_cast<uint32_t *>(p);
    auto f = [&](uint32_t w, uint32_t e, uint32_t o) { return (((w & M) * i + e) >> 8 & M) | (((w >> 8 & M) * i + o) & ~M); };
    for (; n >= 4; n -= 4, q += 3) { q[0] = f(q[0], e0, o0); q[1] = f(q[1], e1, o1); q[2] = f(q[2], e2, o2); }
    for (p = reinterpret_cast<uint8_t *>(q); n > 0; n--, p += 3) one(p);
  }
  void span(int l, int r, int y, Col c, int k) { l = std::max(l, x0_); r = std::min(r, x1_); if (l < r) runA(at(l, y), r - l, c, k); }
  template <class F> void rows(float y, float h, F f) { for (int t = std::max(y0_, int(std::floor(y))), b = std::min(y1_, int(std::ceil(y + h))); t < b; t++) f(t); }
  // one row of a rounded box: l0..l and r..r0 are edge pixels, l..r is evenly covered by v
  struct Edge {
    int l0, l, r, r0; float v;
    Edge(float x, float y, float w, float h, float rd, int py) {
      float yc = py + .5f, dy = yc < y + rd ? y + rd - yc : yc > y + h - rd ? yc - (y + h - rd) : 0, in = .5f, out = -.5f;
      v = unit(std::min(yc - y, y + h - yc) + .5f);
      if (dy > 0 && rd > .5f) {
        float q = (rd - .5f) * (rd - .5f) - dy * dy, o = (rd + .5f) * (rd + .5f) - dy * dy;
        in = q > 0 ? rd - std::sqrt(q) : rd; out = o > 0 ? rd - std::sqrt(o) : rd;
      }
      l0 = int(std::floor(x + out - .5f)); l = std::max(l0, int(std::ceil(x + in - .5f)));
      r0 = int(std::ceil(x + w - out + .5f)); r = std::min(r0, std::max(l, int(std::floor(x + w - in - .5f)) + 1));
    }
  };
  void outline(float x, float y, float w, float h, float r, Col c, float a, float t, float fade) {
    const float r1 = std::max(0.f, r - t), ih = 1 / h;
    const int ym = int(y + h / 2), il = int(std::floor(x)) - 1, ir = int(std::floor(x + w - t)) - 1; // the straight sides are the same on every row
    int cl[5], cr[5];
    auto cov = [&](int l, float yc) { return boxCov(l + .5f, yc, x, y, w, h, r) - boxCov(l + .5f, yc, x + t, y + t, w - 2 * t, h - 2 * t, r1); };
    const bool same = t <= 2 && h > 2 * r + 4;
    if (same) for (int i = 0; i < 5; i++) { cl[i] = std::max(0, int(cov(il + i, ym + .5f) * 256)); cr[i] = std::max(0, int(cov(ir + i, ym + .5f) * 256)); }
    rows(y - 1, h + 2, [&](int py) {
      const float A = a * (1 - fade * std::max(0.f, (py - y) * ih)) * 256;
      if (same && py > y + r + 1 && py < y + h - r - 2) {
        const int K = int(A);
        for (int q = 0; q < 5; q++) { if (cl[q] && il + q >= x0_ && il + q < x1_) put(at(il + q, py), c, cl[q] * K >> 8); if (cr[q] && ir + q >= x0_ && ir + q < x1_) put(at(ir + q, py), c, cr[q] * K >> 8); }
        return;
      }
      Edge o(x, y, w, h, r, py), i(x + t, y + t, w - 2 * t, h - 2 * t, r1, py);
      auto side = [&](int l, int q) { for (l = std::max(l, x0_), q = std::min(q, x1_); l < q; l++) {
        float k = boxCov(l + .5f, py + .5f, x, y, w, h, r) - boxCov(l + .5f, py + .5f, x + t, y + t, w - 2 * t, h - 2 * t, r1); if (k > 0) put(at(l, py), c, int(k * A)); } };
      float inner = py + .5f < y + t - .5f || py + .5f > y + h - t + .5f ? 0 : i.v;
      if (inner >= 1) { side(o.l0, i.l); side(i.r, o.r0); } // left and right only
      else { int l = std::max(o.l, int(std::ceil(x + r))), q = std::max(l, std::min(o.r, int(std::floor(x + w - r)))); side(o.l0, l); span(l, q, py, c, int((o.v - inner) * A)); side(q, o.r0); }
    });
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
    box_[0] = xa; box_[1] = ya; box_[2] = xb; box_[3] = yb;
    int i0 = std::max(0, xa) / TW, i1 = std::min(+W, xb), j0 = std::max(0, ya) / TH, j1 = std::min(+H, yb);
    for (int j = j0; j * TH < j1; j++) for (int i = i0; i * TW < i1; i++) for (int q : v) hash[j][i] = (hash[j][i] ^ uint32_t(q)) * 16777619u;
    return false;
  }
};
} // namespace svc
