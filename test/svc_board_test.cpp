// Runs the real display task of the service build (src/service/svc.cpp) against a
// memory panel with a simulated clock, finger and BMS, and checks what reached the panel.
#include "../src/service/svc.cpp"
#include <cassert>
SerialT Serial; EspT ESP;
static uint32_t clk = 0; static int pushes = 0, perPoll = 1; static long sent = 0;
unsigned long millis() { return clk; }
void delay(unsigned long n) { clk += n; }
uint32_t esp_random() { return 4; }
struct Stop {};
static std::function<void()> script; static uint32_t endAt = 0;
void vTaskDelay(int ms) { clk += ms; if (script) script(); if (clk >= endAt) throw Stop(); }
static bool linked = false; static int scans = 0, writes = 0; static String mac; static bmsw::JkSettings jkS; static float amps = -.2f; static uint32_t applyAt = 0; static int wi; static float wv;
const char *bmsWriteParam(int i, float v, int) { writes++; wi = i; wv = v; applyAt = clk + 900; return nullptr; }
const char *bmsSetSwitch(int, bool, int) { return nullptr; }
void bmsScan() { scans++; } bool bmsConnect(const String &m, uint8_t, const String &) { mac = m; linked = true; return true; }
void bmsAuto() {} void bmsDisconnect() { linked = false; } void bmsRead() {} int otaProgress() { return -1; }
void takeDisplaySnapshot(DisplaySnap &o) {
  if (applyAt && clk > applyAt) { jkS.v[wi] = wv; applyAt = 0; }
  o = DisplaySnap(); o.linked = o.live = linked; o.mac = mac; o.model = "JK-BD6A24S20P"; o.firmware = "S1.7"; o.family = linked ? 1 : 0; o.jk = jkS; o.jkFresh = linked;
  if (scans) o.devices = "[{\"name\":\"JK-BD6A24S20P\",\"mac\":\"C8:47:80:11:22:33\",\"rssi\":-50,\"type\":0,\"candidate\":true}]";
  o.sample.count = 20; for (int i = 0; i < 20; i++) { o.sample.cells[i] = 3.87f + i % 3 * .002f; o.sample.voltage += o.sample.cells[i]; }
  o.sample.current = amps; o.sample.soc = 68; o.sample.full = 40; o.sample.capacity = 27.2; o.sample.mos = 31; o.sample.charge = o.sample.discharge = true;
}
static int n = 0;
#define CHECK(x) do { n++; if (!(x)) { printf("FAIL line %d: %s (t=%u)\n", __LINE__, #x, clk); exit(1); } } while (0)
static void panelIsRight() { // the panel must hold exactly the picture of the last frame
  static std::vector<uint8_t> px(480 * 320 * 3); static svc::Gfx g; uint16_t r[480]; int bad = 0;
  g.paint(px.data(), 0, 320); svc::render(g, app.d, app.page);
  for (int y = 0; y < 320; y++) { svc::Gfx::to565(&px[y * 1440], r, 0, y, 480); for (int x = 0; x < 480; x++) bad += tft.readPixel(x, y) != uint16_t(r[x] >> 8 | r[x] << 8); }
  if (bad) printf("page %d: %d px wrong\n", app.page, bad);
  CHECK(bad == 0);
}
static void go(uint32_t ms) { endAt = clk + ms; }
int main(int argc, char **argv) {
  perPoll = argc > 1 ? atoi(argv[1]) : 1; // ms a frame costs on this imaginary board
  float ok[15] = {4.20, 4.10, 3.00, 3.20, 2.80, 3.90, .010, 2.0, 20, 60, 60, 65, 0, 80, 40};
  for (int i = 0; i < 15; i++) jkS.v[i] = ok[i]; jkS.sw[0] = jkS.sw[1] = jkS.sw[2] = true; jkS.valid = true;
  displayStart(); CHECK(tft.rot == 1); tft.onFrame = [] { clk += perPoll; }; tft.onPush = [](int px) { sent += px; pushes++; if (perPoll > 1 && pushes % 4 == 0) clk++; };
  struct Ev { uint32_t at; int x, y; uint32_t len; std::function<void()> chk; }; std::vector<Ev> ev; size_t k = 0; bool downNow = false; uint32_t upAt = 0;
  auto tap = [&](uint32_t at, svc::Rect r, std::function<void()> c, uint32_t len = 90) { len = std::max<uint32_t>(len, 90); ev.push_back({at, r.x + r.w / 2, r.y + r.h / 2, len, c}); };
  auto tab = [&](uint32_t at, int i, std::function<void()> c) { ev.push_back({at, 8 + i * 77 + 38, 295, 90, c}); };
  tap(6000, svc::rDev(0), [&] { CHECK(app.page == svc::PG_HOME && app.d.live); });
  tab(11000, 1, [&] { CHECK(app.page == svc::PG_CELLS); }); tab(14000, 2, [&] { CHECK(app.page == svc::PG_LOAD); amps = -20; });
  tab(17000, 3, [&] { CHECK(app.page == svc::PG_PARAM); }); tap(20000, svc::R_PNEXT, [&] { CHECK(app.d.paramPage == 1); }); tap(22000, svc::R_PNEXT, [&] { CHECK(app.d.paramPage == 2); });
  tap(24000, svc::rPlus(0), [&] { CHECK(app.d.pset[8] && app.d.pend[8] >= 22); }, 1600); // held down: runs up
  tap(27000, svc::rSet(0), [&] { CHECK(app.d.dlg.active && !writes); }); tap(29000, svc::R_YES, [&] { CHECK(writes == 1 && app.d.toastKind == 1 && app.d.params[8].cur == wv); });
  tab(33000, 5, [&] { CHECK(app.page == svc::PG_SETUP); }); tap(36000, svc::R_LANG, [&] { CHECK(uiLang == 1); }); tab(38000, 0, [&] { CHECK(app.page == svc::PG_HOME); });
  bool checked = true; uint32_t chkAt = 0;
  script = [&] {
    if (tft.tx >= 0 && clk >= upAt) tft.tx = -1;
    if (!checked && clk >= chkAt) { panelIsRight(); ev[k - 1].chk(); checked = true; }
    if (k < ev.size() && clk >= ev[k].at) { tft.tx = ev[k].x; tft.ty = ev[k].y; upAt = clk + ev[k].len; checked = false; chkAt = ev[k].at + (k + 1 < ev.size() ? ev[k + 1].at - ev[k].at : 3000) - 300; k++; }
  };
  go(42000);
  try { task(nullptr); } catch (Stop &) {}
#ifdef BATTLAB_ES3C40
  { std::string h; for (uint8_t i : svc::heard) if (i > svc::SND_TICK) h += std::to_string(i) + " "; CHECK(app.d.canSnd && h == "3 4 11 6 "); } // ready, linked, nothing unusual, saved
#endif
  CHECK(k == ev.size() && checked && scans == 1);
  int slow = 0; for (bool b : pace.slow) slow += b;
  printf("svc_board_test (%d ms a frame): %d checks OK, calm pages %d, last speed %.0f ms\n", perPoll, n, slow, pace.shown);
  if (perPoll < 50) CHECK(!slow); if (perPoll > 200) CHECK(slow >= 3);
}
