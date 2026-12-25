// PC renderer for the BATTLAB Service UI. Draws the real svc_ui.h screens into a
// 480x320 canvas with the actual LovyanGFX + Kanit fonts, and writes PPM files.
// usage: sim_svc <outdir>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "sim_lgfx.h"
#include "../../src/service/svc_ui.h"
#include <cstdio>
#include <string>

static LGFX tft;

static void save(const std::string &fn) {
  FILE *f = fopen(fn.c_str(), "wb");
  fprintf(f, "P6 480 320 255\n");
  for (int y = 0; y < 320; y++)
    for (int x = 0; x < 480; x++) {
      auto c = tft.readPixelRGB(x, y);
      uint8_t b[3] = {c.r, c.g, c.b};
      fwrite(b, 3, 1, f);
    }
  fclose(f);
}

int main(int argc, char **argv) {
  std::string out = argc > 1 ? argv[1] : "/tmp/svcout";
  tft.init();
  svc::fontsInit();
  svc::Theme c = svc::mk(tft);

  // demo battery: 20S, one low cell (#7)
  svc::SvcData d;
  d.connected = true;
  d.state = "LIVE";
  d.cellCount = 20;
  float v[20] = {3.872,3.874,3.871,3.873,3.870,3.872,3.812,3.874,3.871,3.872,
                 3.873,3.875,3.870,3.872,3.861,3.873,3.871,3.872,3.874,3.872};
  float sum = 0;
  for (int i = 0; i < 20; i++) { d.cells[i] = v[i]; sum += v[i]; }
  d.voltage = sum; d.current = -18.4f; d.soc = 68; d.capacity = 27.2f; d.full = 40;
  d.tMos = 36; d.t1 = 31; d.t2 = 30; d.rssi = -58;
  d.codeBt = "1234"; d.codeSet = "000000";
  d.vBefore = 79.02f; d.diffBeforeMv = 21;
  svc::checkWarnings(d);

  const char *names[svc::PG_COUNT] = {"home", "cells", "load", "codes", "setup"};
  for (int lang = 0; lang < 2; lang++) {
    uiLang = lang;
    for (int p = 0; p < svc::PG_COUNT; p++) {
      svc::render(tft, c, d, p);
      save(out + "/" + names[p] + "_" + (lang ? "en" : "th") + ".ppm");
    }
  }
  // a "not connected yet" codes page (Thai)
  uiLang = 0;
  svc::SvcData e;
  e.connected = false; e.state = "SELECT_BMS"; e.model = "—";
  svc::render(tft, c, e, svc::PG_CODES);
  save(out + "/codes_empty_th.ppm");

  // a healthy pack: HOME shows the green OK banner
  svc::SvcData ok;
  ok.connected = true; ok.state = "LIVE"; ok.cellCount = 20;
  float s2 = 0;
  for (int i = 0; i < 20; i++) { ok.cells[i] = 3.286f + (i % 3) * 0.002f; s2 += ok.cells[i]; }
  ok.voltage = s2; ok.current = 12.6f; ok.soc = 82; ok.capacity = 32.8f; ok.full = 40;
  ok.tMos = 29; ok.t1 = 28; ok.t2 = 28;
  svc::render(tft, c, ok, svc::PG_HOME);
  save(out + "/home_ok_th.ppm");
  printf("rendered to %s\n", out.c_str());
  return 0;
}
