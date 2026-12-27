// Flicker-free drawing with little RAM (the CYD 3.5" has no PSRAM): the page is
// drawn in horizontal strips, and only the strips whose content changed are sent.
// Pass 1 hashes every drawing call per strip, pass 2 draws the changed strips.
#pragma once
#include <LovyanGFX.hpp>
#include <cstring>

namespace svc {
template <class D> class StripG {
public:
  static const int MAXN = 32;
  uint32_t H[MAXN];
  StripG(D &dev, int stripH) : dev_(dev), sh_(stripH) { reset(); }
  void reset() { for (auto &h : H) h = 2166136261u; }
  void target(LGFX_Sprite *s, int y0) { sp_ = s; y0_ = y0; } // nullptr = hash pass
  uint16_t color565(uint8_t r, uint8_t g, uint8_t b) { return dev_.color565(r, g, b); }
  int textWidth(const char *t) { dev_.setFont(f_); return dev_.textWidth(t); }
  void setFont(const lgfx::IFont *f) { f_ = f; }
  void setTextColor(uint16_t fg, uint16_t bg) { fg_ = fg; bg_ = bg; }
  void setTextDatum(lgfx::textdatum_t d) { dt_ = d; }
  void fillScreen(uint16_t c) { if (go(0, 320, {1, c})) sp_->fillScreen(c); }
  void fillRect(int x, int y, int w, int h, uint16_t c) { if (go(y, y + h, {2, x, y, w, h, c})) sp_->fillRect(x, y - y0_, w, h, c); }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) { if (go(y, y + h, {3, x, y, w, h, r, c})) sp_->fillRoundRect(x, y - y0_, w, h, r, c); }
  void fillCircle(int x, int y, int r, uint16_t c) { if (go(y - r - 1, y + r + 2, {4, x, y, r, c})) sp_->fillCircle(x, y - y0_, r, c); }
  void fillArc(int x, int y, int r0, int r1, float a, float b, uint16_t c) {
    int r = r0 > r1 ? r0 : r1;
    if (go(y - r - 1, y + r + 2, {5, x, y, r0, r1, int(a * 100), int(b * 100), c})) sp_->fillArc(x, y - y0_, r0, r1, a, b, c);
  }
  void drawLine(int x0, int y0, int x1, int y1, uint16_t c) {
    if (go(y0 < y1 ? y0 : y1, (y0 > y1 ? y0 : y1) + 1, {6, x0, y0, x1, y1, c})) sp_->drawLine(x0, y0 - y0_, x1, y1 - y0_, c);
  }
  void drawString(const char *t, int x, int y) {
    dev_.setFont(f_);
    int fh = dev_.fontHeight() + 8;
    uint32_t th = 2166136261u;
    for (const char *p = t; *p; p++) th = (th ^ uint8_t(*p)) * 16777619u;
    if (!go(y - fh, y + fh, {7, int(th), x, y, int(uintptr_t(f_)), int(dt_), fg_, bg_})) return;
    sp_->setFont(f_); sp_->setTextDatum(dt_); sp_->setTextColor(fg_, bg_);
    sp_->drawString(t, x, y - y0_);
  }

private:
  D &dev_;
  LGFX_Sprite *sp_ = nullptr;
  int sh_, y0_ = 0;
  const lgfx::IFont *f_ = nullptr;
  uint16_t fg_ = 0, bg_ = 0;
  lgfx::textdatum_t dt_ = lgfx::textdatum_t::top_left;
  bool go(int a, int b, std::initializer_list<int> v) { // true = draw now
    if (sp_) return b > y0_ && a < y0_ + sh_;
    for (int i = 0; i * sh_ < 320 && i < MAXN; i++)
      if (b > i * sh_ && a < (i + 1) * sh_)
        for (int q : v) H[i] = (H[i] ^ uint32_t(q)) * 16777619u;
    return false;
  }
};
} // namespace svc
