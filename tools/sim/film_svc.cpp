// Films a walk through the service tool with the real drawing and button code.
// Writes raw rgb24 480x320 frames, 20 a second, to stdout.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "../../src/service/svc_app.h"
#include <cstdio>
#include <functional>
using namespace svc;
struct B : Backend {
  App *a; bmsw::JkSettings jk; uint32_t due = 0; int qi = -1; float qv = 0; bool on = false, scan_ = false;
  void scan() override { scan_ = true; } void autoFind() override {} void disconnect() override {} bool connect(const Dev &d) override { on = true; return true; }
  void read() override {} const char *check(int i, float v) override { return bmsw::checkJkValue(jk, i, v); }
  const char *write(int i, float v) override { qi = i; qv = v; due = a->d.t + 1300; return nullptr; } const char *setSwitch(int, bool) override { return nullptr; }
  void save() override {} void restart() override {} void calibrate() override {}
};
int main() {
  fontsInit(); Gfx g; std::vector<uint8_t> px(480 * 320 * 3), out(480 * 320 * 3); uint16_t row[480];
  auto flush = [&] { for (int y = 0; y < 320; y++) { Gfx::to565(&px[y * 1440], row, 0, y, 480); for (int x = 0; x < 480; x++) { uint16_t c = row[x] >> 8 | row[x] << 8; uint8_t *o = &out[(y * 480 + x) * 3]; o[0] = (c >> 11) * 255 / 31; o[1] = (c >> 5 & 63) * 255 / 63; o[2] = (c & 31) * 255 / 31; } } fwrite(out.data(), 1, out.size(), stdout); };
  for (uint32_t t = 0; t < SPLASH_MS; t += 50) { g.paint(px.data(), 0, 320); splash(g, t); flush(); }
  B b; App a(b); b.a = &a; SvcData &d = a.d; float ok[15] = {4.20, 4.10, 3.00, 3.20, 2.80, 3.90, .010, 2.0, 20, 60, 60, 65, -20, 80, 40};
  for (int i = 0; i < 15; i++) b.jk.v[i] = ok[i]; b.jk.sw[0] = b.jk.sw[1] = b.jk.sw[2] = true; b.jk.valid = true;
  float c[20] = {3.872,3.874,3.871,3.873,3.870,3.872,3.852,3.874,3.871,3.872,3.873,3.875,3.870,3.872,3.866,3.873,3.871,3.872,3.874,3.872};
  float load = 0, cur = -.2f; uint32_t t = 10000, t0 = t; d.pageAt = t; bool link = false; uint32_t linkAt = 0;
  auto tick = [&] {
    if (b.on && !linkAt) linkAt = t; link = linkAt && t - linkAt > 1700;
    if (b.scan_ && t - t0 > 3200 && d.devs.empty()) { const char *N[4] = {"JK-BD6A24S20P", "JK-B2A8S20P", "", "TV-Bedroom"}; for (int i = 0; i < 4; i++) { Dev v; v.name = N[i]; v.mac = "C8:47:80:1A:2B:" + std::to_string(31 + i); v.rssi = -48 - i * 11; v.candidate = i < 2; d.devs.push_back(v); } }
    cur += (load - .2f - cur) * .25f; float w = .06f * std::sin(t * .004f) + .04f * std::sin(t * .0113f);
    d.scanning = b.scan_ && d.devs.empty(); d.connected = d.live = link; d.family = link ? 1 : 0; d.mac = b.on ? "C8:47:80:1A:2B:31" : ""; d.model = "JK-BD6A24S20P"; d.firmware = "S1.2";
    d.current = cur + w * std::fabs(cur) * .5f; d.soc = 68; d.capacity = 27.2; d.full = 40; d.tMos = 31 + std::fabs(cur) * .3f; d.t1 = 30; d.t2 = 29; d.cellCount = 20; d.voltage = 0;
    for (int i = 0; i < 20; i++) { d.cells[i] = c[i] - std::fabs(cur) * (i == 6 ? .0052f : .0028f) + .0006f * std::sin(t * .002f + i); d.voltage += d.cells[i]; }
    for (int i = 0; i < 3; i++) { d.sw[i] = b.jk.sw[i]; d.swHave[i] = link; }
    if (b.qi >= 0 && t > b.due) { b.jk.v[b.qi] = b.qv; b.qi = -1; }
    if (link) loadParams(d.params, 1, b.jk, true, nullptr, 0); else d.params.clear();
    a.update(t);
  };
  auto run = [&](int ms) { for (int i = 0; i < ms; i += 50, t += 50) { if (i % 500 == 0) tick(); a.tick(t); g.paint(px.data(), 0, 320); render(g, d, a.page); flush(); } };
  auto tap = [&](Rect r) { a.tick(t); a.tap(r.x + r.w / 2, r.y + r.h / 2); tick(); };
  auto tab = [&](int i) { a.tick(t); a.tap(8 + i * 77 + 38, 295); tick(); };
  run(1300); tap(R_BANNER); run(3400); tap(rDev(0)); run(3900);
  load = -18; run(3500); load = 0;
  tab(PG_CELLS); run(1200); load = -18; run(3600); load = 0; tab(PG_LOAD); run(1600); tap(R_START); run(1200); load = -24; run(3600); load = 0; run(900); tap(R_START); run(1000);
  tab(PG_HOME); run(2000); a.tick(t); tap({232, 233, 200, 26}); run(1500);
  for (int i = 0; i < 20; i++) { a.tick(t); a.tap(rPlus(0).x + 20, rPlus(0).y + 20); run(i < 3 ? 300 : 50); }
  run(500); tap(rSet(0)); run(1800); tap(R_YES); run(4200); tab(PG_SETUP); run(1600); a.tick(t); a.tap(446, 20); run(1500); tab(PG_HOME); run(2600);
}
