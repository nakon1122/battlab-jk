#pragma once
class LGFX : public LGFX_Sprite {
public:
  int tx = -1, ty = -1;
  void (*onTouch)() = nullptr; // tests: time passes while a frame is painted
  void configure(bool, bool) {}
  void init() { setColorDepth(16); createSprite(480, 320); }
  uint8_t rot = 0;
  void setRotation(int r) { rot = r; }
  uint8_t getRotation() const { return rot; }
  void setBrightness(uint8_t) {}
  uint8_t getTouch(lgfx::touch_point_t *p) { if (onTouch) onTouch(); if (tx < 0) return 0; p->x = tx; p->y = ty; return 1; }
  void setTouchCalibrate(uint16_t *) {}
  template <class T> void calibrateTouch(uint16_t *, const T &, const T &, uint8_t) {}
};
