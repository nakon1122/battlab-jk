// Presses every button of the service tool against a simulated BMS, checks the
// setting rules, and checks the strip renderer paints exactly what a full draw does.
// Build: tools/sim/run_svc.sh   (needs LovyanGFX, see there). Writes PPM screens.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "../tools/sim/sim_lgfx.h"
#include "../src/service/svc_app.h"
#include "../src/service/svc_strip.h"
#include <cstdio>
#include <cstdlib>
using namespace svc;
static LGFX tft;
static Theme TH;
static int n = 0;
#define CHECK(x) do { n++; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

struct Fake : Backend {
  App *a = nullptr;
  bmsw::JkSettings jk; bool refuse = false, linked = true;
  int scans = 0, autos = 0, stops = 0, reads = 0, saves = 0, restarts = 0, cals = 0, writes = 0, sws = 0; std::string mac;
  bool fresh = true; float qv = 0; int qi = -1, qs = -1; bool qon = false;
  void scan() override { scans++; } void autoFind() override { autos++; } void disconnect() override { stops++; linked = false; }
  bool connect(const Dev &d) override { mac = d.mac; return true; }
  void read() override { reads++; fresh = true; }
  const char *check(int i, float v) override { return bmsw::checkJkValue(jk, i, v); }
  const char *write(int i, float v) override { writes++; qi = i; qv = v; return nullptr; }
  const char *setSwitch(int w, bool on) override { sws++; qs = w; qon = on; return nullptr; }
  void save() override { saves++; } void restart() override { restarts++; } void calibrate() override { cals++; }
  void bms() { if (!refuse) { if (qi >= 0) jk.v[qi] = qv; if (qs >= 0) jk.sw[qs] = qon; } qi = qs = -1; }
  void push(uint32_t t) {
    SvcData &d = a->d;
    d.connected = d.live = linked; d.family = linked ? 1 : 0; d.mac = "C8:47:80:11:22:33"; d.model = "JK-BD6A24S20P"; d.firmware = "S1.1";
    for (int i = 0; i < 3; i++) { d.sw[i] = jk.sw[i]; d.swHave[i] = linked; }
    if (linked) loadParams(d.params, 1, jk, fresh, nullptr, 0); else d.params.clear();
    a->update(t);
  }
};
static void save(const std::string &f) {
  FILE *o = fopen(f.c_str(), "wb"); fprintf(o, "P6 480 320 255\n");
  for (int y = 0; y < 320; y++) for (int x = 0; x < 480; x++) { auto c = tft.readPixelRGB(x, y); uint8_t b[3] = {c.r, c.g, c.b}; fwrite(b, 3, 1, o); }
  fclose(o);
}
// every character on screen must exist in the font it is drawn with
struct GlyphG : StripG<LGFX> {
  const lgfx::VLWfont *f = nullptr;
  GlyphG() : StripG<LGFX>(tft, 40) {}
  void setFont(const lgfx::IFont *x) { f = static_cast<const lgfx::VLWfont *>(x); StripG<LGFX>::setFont(x); }
  void drawString(const char *t, int, int) {
    for (const uint8_t *p = (const uint8_t *)t; *p;) {
      uint16_t u = *p < 0x80 ? *p : *p < 0xE0 ? (*p & 31) << 6 | (p[1] & 63) : (*p & 15) << 12 | (p[1] & 63) << 6 | (p[2] & 63), ix;
      p += *p < 0x80 ? 1 : *p < 0xE0 ? 2 : 3;
      if (u == ' ') continue;
      n++; if (!f->getUnicodeIndex(u, &ix)) { printf("FAIL no glyph U+%04X in \"%s\"\n", u, t); exit(1); }
    }
  }
};
static std::string dir;
static void shot(App &a, const char *name) {
  int keep = uiLang;
  for (int l = 0; l < 2; l++) {
    // dialogs/toasts hold text made in one language: only draw that one
    if (l != keep && (a.d.dlg.active || !a.d.toast.empty())) continue;
    uiLang = l; { GlyphG q; render(q, TH, a.d, a.page); }
    render(tft, TH, a.d, a.page);
    save(dir + "/" + name + (l ? "_en" : "_th") + ".ppm");
    // same page through the strips, at every strip height, must be identical
    std::vector<uint16_t> full(480 * 320);
    for (int y = 0; y < 320; y++) for (int x = 0; x < 480; x++) full[y * 480 + x] = tft.readPixel(x, y);
    for (int sh : {40, 20, 10}) {
      LGFX_Sprite sp(&tft); sp.setColorDepth(16); CHECK(sp.createSprite(480, sh));
      StripG<LGFX> g(tft, sh);
      for (int i = 0; i * sh < 320; i++) {
        g.target(&sp, i * sh); render(g, TH, a.d, a.page);
        int bad = 0;
        for (int y = 0; y < sh; y++) for (int x = 0; x < 480; x++) bad += sp.readPixel(x, y) != full[(i * sh + y) * 480 + x];
        if (bad) printf("%s strip %d/%d: %d px differ\n", name, i, sh, bad);
        CHECK(bad == 0);
      }
    }
  }
  uiLang = keep;
}
static uint32_t hashOf(App &a, int strip) { StripG<LGFX> g(tft, 40); render(g, TH, a.d, a.page); return g.H[strip]; }
static void at(App &a, Rect r) { a.tap(r.x + r.w / 2, r.y + r.h / 2); }
static void tab(App &a, int i) { a.tap(i * 80 + 40, 300); }

int main(int argc, char **argv) {
  dir = argc > 1 ? argv[1] : "/tmp/svcout";
  tft.init(); fontsInit(); TH = mk(tft);
  Fake f; App a(f); f.a = &a; uint32_t t = 1000;
  float ok[15] = {4.20, 4.10, 3.00, 3.20, 2.80, 3.90, .010, 2.0, 20, 60, 60, 65, 0, 80, 40};
  for (int i = 0; i < 15; i++) f.jk.v[i] = ok[i];
  f.jk.sw[0] = f.jk.sw[1] = f.jk.sw[2] = true; f.jk.valid = true;
  SvcData &d = a.d;
  float c[20] = {3.872,3.874,3.871,3.873,3.870,3.872,3.812,3.874,3.871,3.872,3.873,3.875,3.870,3.872,3.861,3.873,3.871,3.872,3.874,3.872};
  auto cells = [&](bool weak) { d.cellCount = 20; d.voltage = 0; for (int i = 0; i < 20; i++) { d.cells[i] = weak ? c[i] : 3.870f + i % 3 * .001f; d.voltage += d.cells[i]; } };
  cells(false); d.current = -.2; d.soc = 68; d.capacity = 27.2; d.full = 40; d.tMos = 31; d.t1 = 30; d.t2 = 29; d.codeBt = "****"; d.codeSet = "******";

  // --- rules
  auto P = [&](std::initializer_list<std::pair<int, float>> ch) { auto j = f.jk; for (auto &q : ch) j.v[q.first] = q.second; std::vector<Param> p; loadParams(p, 1, j, true, nullptr, 0); return p; };
  auto has = [](const std::vector<Issue> &v, int i) { for (auto &q : v) if (q.idx == i) return true; return false; };
  CHECK(checkParams(P({}), 1, 3.87f, 68).empty());
  auto lfp = P({{0, 3.65f}, {1, 3.55f}, {2, 2.6f}, {3, 2.8f}, {4, 2.5f}});
  CHECK(checkParams(lfp, 1, 3.30f, 60).empty());
  CHECK(has(checkParams(P({{0, 4.28f}}), 1, 3.87f, 68), 0)); CHECK(has(checkParams(P({{0, 3.85f}}), 1, 3.6f, 50), 0));
  CHECK(has(checkParams(P({}), 1, 3.30f, 80), 0));           // LFP cells on NMC settings
  CHECK(!has(checkParams(P({}), 1, 3.30f, 10), 0));          // an empty NMC pack is not LFP
  CHECK(has(checkParams(P({{2, 2.5f}, {4, 2.3f}}), 1, 3.87f, 68), 2)); CHECK(has(checkParams(P({{8, 60}}), 1, 3.87f, 68), 8));
  CHECK(has(checkParams(P({{9, 150}}), 1, 3.87f, 68), 9)); CHECK(!has(checkParams(P({{9, 120}}), 1, 3.87f, 68), 9));
  CHECK(has(checkParams(P({{12, -20}}), 1, 3.87f, 68), 12)); CHECK(has(checkParams(P({{10, 65}}), 1, 3.87f, 68), 10)); CHECK(has(checkParams(P({{6, .05f}}), 1, 3.87f, 68), 6));
  { // ANT and JBD: the mapped rows are the right settings
    int q; const bset::Def *J = bset::table(3, q); CHECK(!strcmp(J[KEY[3][K_CUTP]].name, "Charge low temp")); CHECK(!strcmp(J[KEY[3][K_CAP]].name, "Design capacity")); CHECK(!strcmp(J[KEY[3][K_BAL]].name, "Balance delta")); CHECK(!strcmp(J[KEY[3][K_DOTP]].name, "Dsg high temp")); CHECK(!strcmp(J[KEY[3][K_DSG]].name, "Discharge OC"));
    const bset::Def *A = bset::table(2, q); CHECK(!strcmp(A[KEY[2][K_UVP]].name, "Cell UVP")); CHECK(!strcmp(A[KEY[2][K_BAL]].name, "Balance diff on")); CHECK(!strcmp(A[KEY[2][K_CHG]].name, "Charge OC")); CHECK(!strcmp(A[KEY[2][K_DSG]].name, "Discharge OC")); CHECK(!strcmp(A[KEY[2][K_CAP]].name, "Nominal capacity")); CHECK(A[KEY[2][K_CAP]].width == 4);
  }

  // --- not connected: banner opens the BMS list and scans
  f.linked = false; f.push(t); shot(a, "01_home_none");
  at(a, R_BANNER); CHECK(a.page == PG_CONNECT && f.scans == 1); f.push(t); shot(a, "02_connect_empty");
  for (int i = 0; i < 6; i++) { Dev v; v.name = i < 2 ? "JK-BD6A24S20P" : i == 2 ? "" : "Device " + std::to_string(i); v.mac = "C8:47:80:11:22:3" + std::to_string(i + 3); v.rssi = -50 - i * 7; v.candidate = i < 2; d.devs.push_back(v); }
  f.push(t); at(a, R_DDOWN); CHECK(d.devPage == 1); at(a, R_DDOWN); CHECK(d.devPage == 1); at(a, R_DUP); CHECK(d.devPage == 0);
  at(a, R_AUTO); CHECK(f.autos == 1); at(a, R_STOP); CHECK(f.stops == 1); at(a, R_SCAN); CHECK(f.scans == 2);
  d.toast.clear(); f.push(t); shot(a, "03_connect_list");
  at(a, rDev(1)); CHECK(f.mac == "C8:47:80:11:22:34"); f.push(t); CHECK(a.page == PG_CONNECT);
  f.linked = true; f.push(t += 500); CHECK(a.page == PG_HOME); // connected -> back to the result page
  f.push(t += 6000); shot(a, "04_home_ok"); CHECK(alerts(d).empty());

  // --- tabs
  for (int i = 0; i < PG_TABS; i++) { tab(a, i); CHECK(a.page == i); }
  // --- alerts lead to the right page
  tab(a, PG_HOME); cells(true); f.jk.v[12] = -20; f.push(t); CHECK(alerts(d).size() == 2); shot(a, "05_home_alerts");
  a.tap(300, 250); CHECK(a.page == PG_PARAM && d.paramPage == 3); f.push(t); shot(a, "06_param_flag");
  tab(a, PG_HOME); a.tap(300, 215); CHECK(a.page == PG_CELLS); shot(a, "07_cells"); f.jk.v[12] = 0;
  tab(a, PG_HOME); f.push(t); shot(a, "05b_home_one");

  // --- edit a value: confirm, write, read back
  tab(a, PG_PARAM); d.paramPage = 2; f.push(t); // charge I = row 0
  at(a, rSet(0)); CHECK(!d.dlg.active);         // nothing changed: nothing to write
  at(a, rPlus(0)); CHECK(d.pset[8] && std::fabs(d.pend[8] - 21) < .01f); at(a, rMinus(0)); CHECK(!d.pset[8]);
  for (int i = 0; i < 5; i++) at(a, rPlus(0));
  a.hold(rPlus(0).x + 5, rPlus(0).y + 5, 400); CHECK(d.pend[8] == 25); a.hold(rPlus(0).x + 5, rPlus(0).y + 5, 600); CHECK(d.pend[8] == 26);
  a.hold(rPlus(0).x + 5, rPlus(0).y + 5, 3000); CHECK(d.pend[8] == 36); f.push(t); shot(a, "08_param_edit");
  at(a, rSet(0)); CHECK(d.dlg.active && f.writes == 0); f.push(t); shot(a, "09_param_confirm");
  at(a, R_NO); CHECK(!d.dlg.active && f.writes == 0 && d.pset[8]);
  at(a, rSet(0)); at(a, R_YES); CHECK(f.writes == 1 && f.qi == 8 && f.qv == 36); CHECK(d.toastKind == 0);
  at(a, rPlus(1)); at(a, rSet(1)); CHECK(!d.dlg.active); // one write at a time
  f.push(t += 500); CHECK(d.toastKind == 0); f.bms(); f.push(t += 500); CHECK(d.toastKind == 1 && d.params[8].cur == 36); shot(a, "10_param_done");
  // refused by the BMS: must not be reported as done
  f.push(t += 6000); f.refuse = true; at(a, rSet(1)); CHECK(d.dlg.active); at(a, R_YES); f.bms(); int rd = f.reads;
  f.push(t += 5500); CHECK(f.reads == rd + 1 && d.toastKind == 0); f.push(t += 9000); CHECK(d.toastKind == 2 && d.params[9].cur == 60); shot(a, "11_param_failed"); f.refuse = false;
  // a value that breaks the rules never reaches the confirm box
  f.push(t += 9000); d.paramPage = 0; f.push(t); for (int i = 0; i < 30; i++) at(a, rMinus(0)); at(a, rSet(0)); CHECK(!d.dlg.active && d.toastKind == 2 && f.writes == 2);
  // limits hold
  for (int i = 0; i < 400; i++) at(a, rPlus(0)); CHECK(d.pend[0] <= 4.3001f);
  at(a, rSet(0)); CHECK(d.dlg.active); f.push(t); shot(a, "12_param_warn"); // 4.30 V: allowed, but warned about
  // link lost with the box open: cancelled, and typed values are gone
  f.linked = false; f.push(t += 500); CHECK(!d.dlg.active && !d.pset[0]); at(a, R_YES); CHECK(f.writes == 2);
  f.linked = true; f.push(t += 500); f.push(t += 9000);
  // link lost while waiting for the answer
  at(a, rMinus(0)); at(a, rMinus(0)); f.push(t); at(a, rSet(0)); CHECK(d.dlg.active); at(a, R_YES); CHECK(f.writes == 3); f.linked = false; f.push(t += 500); CHECK(d.toastKind == 2); f.qi = -1; f.linked = true; f.push(t += 500); f.push(t += 9000);
  // switches
  at(a, rSwitch(1)); CHECK(d.dlg.active && !d.dlg.on); f.push(t); shot(a, "13_switch_confirm"); at(a, R_YES); CHECK(f.sws == 1); f.bms(); f.push(t += 600); CHECK(d.toastKind == 1 && !d.sw[1]);
  f.push(t += 9000); tab(a, PG_HOME); f.push(t); CHECK(alerts(d).size() >= 1); tab(a, PG_PARAM); at(a, rSwitch(1)); CHECK(d.dlg.on); at(a, R_YES); f.bms(); f.push(t += 600); f.push(t += 9000);
  // settings not read
  f.fresh = false; f.push(t); shot(a, "14_param_unread"); tab(a, PG_HOME); cells(false); f.push(t); shot(a, "15_home_unread"); tab(a, PG_PARAM); at(a, R_READ); CHECK(f.fresh); f.push(t += 6000);

  // --- load test
  tab(a, PG_LOAD); f.push(t); shot(a, "16_load_idle"); at(a, R_START); CHECK(d.lt.running);
  cells(true); d.current = -18.4f; d.voltage -= 1.6f; d.tMos = 38; f.push(t += 3000); CHECK(d.lt.diffMax == 63 && d.lt.weak == 6); shot(a, "17_load_run");
  cells(false); d.current = -.2f; f.push(t += 3000); at(a, R_START); CHECK(!d.lt.running && d.lt.diffMax == 63 && d.lt.mosMax == 38 && d.lt.dur == 6000); f.push(t += 9000); CHECK(d.lt.dur == 6000);
  at(a, R_CLEAR); CHECK(!d.lt.have);

  // --- setup
  tab(a, PG_CODES); f.push(t); shot(a, "18_codes");
  tab(a, PG_SETUP); f.push(t); shot(a, "19_setup"); int sv = f.saves; at(a, rSetup(1)); CHECK(uiLang == 1 && f.saves == sv + 1); at(a, R_LANG); CHECK(uiLang == 0);
  d.bright = 5; at(a, rSetup(2)); CHECK(d.bright == 1); at(a, rSetup(3)); CHECK(d.dlg.active && !f.restarts); shot(a, "22_restart"); at(a, R_YES); CHECK(f.restarts == 1);
  at(a, rSetup(4)); CHECK(!f.cals); d.canCal = true; f.push(t); shot(a, "20_setup_cyd"); at(a, rSetup(4)); CHECK(f.cals == 1); at(a, rSetup(0)); CHECK(a.page == PG_CONNECT);
  // DALY
  tab(a, PG_PARAM); d.family = 4; d.params.clear(); shot(a, "21_param_daly");
  // every note and refusal text can be drawn, in both languages
  { GlyphG q; q.setFont(F_S12); auto all = checkParams(P({{0, 4.28f}, {2, 2.5f}, {4, 2.3f}, {6, .05f}, {8, 60}, {9, 150}, {10, 65}, {11, 75}, {12, -20}}), 1, 3.3f, 80);
    for (auto v : {all, checkParams(P({{0, 3.7f}, {2, 3.2f}}), 1, 3.8f, 60), checkParams(P({{0, 3.7f}, {2, 2.4f}}), 1, 3.3f, 60), checkParams(P({{0, 3.9f}}), 1, 3.3f, 60)})
      for (auto &i : v) for (auto &s : {i.th, i.en}) { ds(q, s, 0, 0); tft.setFont(F_S12); CHECK(tw(tft, s) < 245); }
    q.setFont(F_S15); for (auto e : {"out of safe range", "OVP must be above OVP recovery", "UVP must be above power off", "balance start above OVP", "BMS not connected", "busy, try again"}) { std::string s = reason(e); CHECK(s != e); ds(q, s, 0, 0); } }
  uiLang = 1; tab(a, PG_PARAM); d.family = 1; f.push(t); at(a, rSwitch(0)); shot(a, "23_switch"); at(a, R_NO); at(a, rPlus(1)); at(a, rSet(1)); shot(a, "24_confirm"); at(a, R_NO); uiLang = 0;
  // only the changed strips are redrawn
  tab(a, PG_HOME); f.push(t); uint32_t h0 = hashOf(a, 0), h1 = hashOf(a, 1), h2 = hashOf(a, 2); d.current = -5; CHECK(hashOf(a, 0) == h0); CHECK(hashOf(a, 2) != h2); (void)h1;
  printf("svc_test: %d checks OK\n", n);
}
