// Presses every button of the service tool against a simulated BMS, checks the
// setting rules, and checks the strip renderer paints exactly what a full draw does.
// Build: tools/sim/run_svc.sh   (needs LovyanGFX, see there). Writes PPM screens.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "../tools/sim/sim_lgfx.h"
#include "../src/service/svc_app.h"
#include <cstdio>
#include <cstdlib>
using namespace svc;
static LGFX tft;
static Gfx G; // full pictures
static Gfx S; // strips, like the board
static std::vector<uint8_t> full(480 * 320 * 3), part(480 * 40 * 3);
static int n = 0, wide = 0;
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
  std::vector<uint8_t> snd; void sound(uint8_t id) override { if (id) snd.push_back(id); }
  std::string took() { static const char *const N[] = {"", "", "no", "ready", "linked", "lost", "saved", "failed", "cell", "param", "off", "fine", "load", "done"}; std::string s; for (uint8_t i : snd) if (i != SND_TICK) s += std::string(s.empty() ? "" : " ") + N[i]; snd.clear(); return s; }
  void bms() { if (!refuse) { if (qi >= 0) jk.v[qi] = qv; if (qs >= 0) jk.sw[qs] = qon; } qi = qs = -1; }
  void push(uint32_t t) {
    SvcData &d = a->d;
    d.connected = d.live = linked; d.family = linked ? 1 : 0; d.mac = "C8:47:80:11:22:33"; d.model = "JK-BD6A24S20P"; d.firmware = "S1.6-es3c40 · 30 fps · 104/61k";
    for (int i = 0; i < 3; i++) { d.sw[i] = jk.sw[i]; d.swHave[i] = linked; }
    if (linked) loadParams(d.params, 1, jk, fresh, nullptr, 0); else d.params.clear();
    a->update(t);
  }
};
static void save(const std::string &f) { // what the 16-bit panel shows
  FILE *o = fopen(f.c_str(), "wb"); fprintf(o, "P6 480 320 255\n"); uint16_t r[480];
  for (int y = 0; y < 320; y++) { Gfx::to565(&full[y * 1440], r, 0, y, 480); for (int x = 0; x < 480; x++) { uint16_t c = r[x] >> 8 | r[x] << 8; uint8_t b[3] = {uint8_t((c >> 11) * 255 / 31), uint8_t((c >> 5 & 63) * 255 / 63), uint8_t((c & 31) * 255 / 31)}; fwrite(b, 3, 1, o); } }
  fclose(o);
}
// every character on screen must exist in the font it is drawn with
static void glyphs(const lgfx::IFont *ff, const char *t) {
  auto f = static_cast<const lgfx::VLWfont *>(ff);
  for (const uint8_t *p = (const uint8_t *)t; *p;) {
    uint16_t u = *p < 0x80 ? *p : *p < 0xE0 ? (*p & 31) << 6 | (p[1] & 63) : (*p & 15) << 12 | (p[1] & 63) << 6 | (p[2] & 63), ix;
    p += *p < 0x80 ? 1 : *p < 0xE0 ? 2 : 3;
    if (u == ' ') continue;
    n++; if (!f->getUnicodeIndex(u, &ix)) { printf("FAIL no glyph U+%04X in \"%s\"\n", u, t); exit(1); }
  }
}
static std::string dir;
static size_t most = 0;
static void strips(App &a, const char *name) { // strips of any height and column cut give the same picture, also when painted from the list
  static Gfx Q; static uint32_t mem[16384 / 4]; Q.room(mem, sizeof mem); Q.measure(); render(Q, a.d, a.page); CHECK(Q.listed()); most = std::max(most, Q.used());
  for (int i = 0; i * 20 < 320; i++) { Q.paint(part.data(), i * 20, 20); Q.replay(); if (memcmp(part.data(), &full[i * 20 * 1440], 20 * 1440)) printf("%s: list strip %d differs\n", name, i); CHECK(!memcmp(part.data(), &full[i * 20 * 1440], 20 * 1440)); }
  for (int sh : {40, 20}) for (int i = 0; i * sh < 320; i++) for (int cut : {0, 1}) {
    int x0 = cut ? 80 * (1 + i % 3) : 0, x1 = cut ? x0 + 160 : 480;
    std::fill(part.begin(), part.end(), 7);
    S.paint(part.data(), i * sh, sh, x0, x1); render(S, a.d, a.page);
    int bad = 0, spill = 0;
    for (int y = 0; y < sh; y++) for (int x = 0; x < 480; x++) for (int c = 0; c < 3; c++) {
      uint8_t v = part[(y * 480 + x) * 3 + c];
      if (x >= x0 && x < x1) bad += v != full[((i * sh + y) * 480 + x) * 3 + c]; else spill += v != 7;
    }
    if (bad || spill) printf("%s strip %d/%d cut %d: %d differ, %d spilled\n", name, i, sh, cut, bad, spill);
    CHECK(!bad && !spill);
  }
}
static void shot(App &a, const char *name) {
  int keep = uiLang; uint32_t t0 = a.d.t;
  a.d.t += 2300; // motion has come to rest
  for (int l = 0; l < 2; l++) {
    if (l != keep && (a.d.dlg.active || !a.d.toast.empty())) continue;
    uiLang = l; G.spy = glyphs; G.paint(full.data(), 0, 320); render(G, a.d, a.page); G.spy = nullptr;
    save(dir + "/" + name + (l ? "_en" : "_th") + ".ppm");
    strips(a, name);
  }
  uiLang = keep; a.d.t = t0;
}
static uint32_t hashOf(App &a, int row, int col) { S.measure(); render(S, a.d, a.page); return S.hash[row][col]; }
static void at(App &a, Rect r) { a.tap(r.x + r.w / 2, r.y + r.h / 2); }
static void tab(App &a, int i) { a.tap(8 + i * 77 + 38, 300); }

int main(int argc, char **argv) {
  dir = argc > 1 ? argv[1] : "/tmp/svcout";
  fontsInit();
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
  { auto m0 = d.mac; d.mac = d.devs[0].mac; d.link = 3; d.linkErr = 13; shot(a, "03b_connect_fail"); d.link = 2; shot(a, "03c_connect_wait"); d.link = 1; d.mac = m0; }
  at(a, rDev(1)); CHECK(f.mac == "C8:47:80:11:22:34"); f.push(t); CHECK(a.page == PG_CONNECT);
  f.linked = true; f.push(t += 500); CHECK(a.page == PG_HOME && d.toast.empty()); // connected -> back to the result page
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
  tab(a, PG_SETUP); d.canSnd = true; f.push(t); shot(a, "19_setup"); // volume 3 -> 5 -> silent -> 1; the switch brings the sound back
  d.vol = 5; f.took(); at(a, rSetup(S_VOL, false, true)); CHECK(d.vol == 0 && f.snd.size() == 1 && f.snd[0] == SND_TICK); shot(a, "19c_setup_mute"); at(a, rSetup(S_TALK, false, true)); CHECK(d.vol == 3 && d.talk && f.took() == "ready");
  at(a, rSetup(S_TALK, false, true)); CHECK(!d.talk && d.vol == 3 && f.took() == ""); at(a, rSetup(S_TALK, false, true)); CHECK(d.talk); at(a, rSetup(S_VOL, false, true)); CHECK(d.vol == 4); d.canSnd = false;
  int sv = f.saves; at(a, rSetup(S_LANG, false, false)); CHECK(uiLang == 1 && f.saves == sv + 1); at(a, R_LANG); CHECK(uiLang == 0);
  d.bright = 5; at(a, rSetup(S_BRIGHT, false, false)); CHECK(d.bright == 1); d.bright = 4; at(a, rSetup(S_FLIP, false, false)); CHECK(d.flip && f.saves == sv + 4); shot(a, "19b_setup_flip"); at(a, rSetup(S_FLIP, false, false)); CHECK(!d.flip); at(a, rSetup(S_RESTART, false, false)); CHECK(d.dlg.active && !f.restarts); shot(a, "22_restart"); at(a, R_YES); CHECK(f.restarts == 1);
  at(a, rSetup(S_CAL, true, false)); CHECK(!f.cals && d.dlg.active); at(a, R_NO); /* no such button here: the wide restart row */ d.canCal = true; f.push(t); shot(a, "20_setup_cyd"); at(a, rSetup(S_CAL, true, false)); CHECK(f.cals == 1 && !d.dlg.active); at(a, rSetup(S_RESTART, true, false)); CHECK(d.dlg.active); at(a, R_NO); at(a, rSetup(S_BMS, true, false)); CHECK(a.page == PG_CONNECT);
  // DALY
  tab(a, PG_PARAM); d.family = 4; d.params.clear(); shot(a, "21_param_daly");
  // every note and refusal text can be drawn, in both languages
  { auto all = checkParams(P({{0, 4.28f}, {2, 2.5f}, {4, 2.3f}, {6, .05f}, {8, 60}, {9, 150}, {10, 65}, {11, 75}, {12, -20}}), 1, 3.3f, 80);
    for (auto v : {all, checkParams(P({{0, 3.7f}, {2, 3.2f}}), 1, 3.8f, 60), checkParams(P({{0, 3.7f}, {2, 2.4f}}), 1, 3.3f, 60), checkParams(P({{0, 3.9f}}), 1, 3.3f, 60)})
      for (auto &i : v) for (auto &s : {i.th, i.en}) { G.font(F13); glyphs(F13, thai(s).c_str()); if (G.tw(s) >= 205) printf("WIDE %d %s\n", G.tw(s), s.c_str()); wide += G.tw(s) >= 205; }
    for (auto e : {"out of safe range", "OVP must be above OVP recovery", "UVP must be above power off", "balance start above OVP", "BMS not connected", "busy, try again"}) { std::string s = reason(e); CHECK(s != e); glyphs(F15, thai(s).c_str()); } }
  uiLang = 1; tab(a, PG_PARAM); d.family = 1; f.push(t); at(a, rSwitch(0)); shot(a, "23_switch"); at(a, R_NO); at(a, rPlus(1)); at(a, rSet(1)); shot(a, "24_confirm"); at(a, R_NO); uiLang = 0;
  // only the changed strips are redrawn
  tab(a, PG_HOME); f.push(t); d.calm = true; d.t += 5000; uint32_t h0 = hashOf(a, 0, 0), h2 = hashOf(a, 6, 6), h3 = hashOf(a, 15, 11); d.current = -5; CHECK(hashOf(a, 0, 0) == h0 && hashOf(a, 15, 11) == h3 && hashOf(a, 6, 6) != h2); d.calm = false;
  // a picture in the middle of every movement still paints the same in strips
  for (int p = 0; p < PG_COUNT; p++) { a.page = p; for (int q : {0, 90, 210, 400, 777, 2900}) { d.t = d.pageAt + q; G.paint(full.data(), 0, 320); render(G, d, p); strips(a, "motion"); } }
  // calm pages (slow board): stand still until a reading changes, and still paint right in strips
  d.calm = true;
  for (int p = 0; p < PG_COUNT; p++) { a.page = p; d.t = d.pageAt + 9000; S.measure(); render(S, d, p); uint32_t h1[Gfx::NY][Gfx::NX]; memcpy(h1, S.hash, sizeof h1);
    d.t += 3777; S.measure(); render(S, d, p); CHECK(!memcmp(h1, S.hash, sizeof h1)); G.paint(full.data(), 0, 320); render(G, d, p); strips(a, "calm"); }
  d.calm = false;
  { Pace q; for (int i = 0; i < 40; i++) q.add(0, 5000, 60); CHECK(!q.slow[0] && int(q.shown) == 60); for (int i = 0; i < 40; i++) q.add(0, 200, 400); CHECK(!q.slow[0]);
    for (int i = 0; i < 40; i++) q.add(2, 5000, 220); CHECK(q.slow[2] && !q.slow[0]); q.add(1, 5000, 900); CHECK(!q.slow[1]); }
  // the power-on picture, in strips
  for (uint32_t q = 0; q < SPLASH_MS; q += 90) { G.paint(full.data(), 0, 320); splash(G, q); for (int i = 0; i < 16; i++) { S.paint(part.data(), i * 20, 20); splash(S, q); CHECK(!memcmp(part.data(), &full[i * 20 * 1440], 20 * 1440)); } if (q == 1530) save(dir + "/00_boot_th.ppm"); }
  // what moves is found by the measuring pass: painting only the changed tiles gives the right picture
  a.page = PG_HOME; f.push(t += 20000); d.t = d.pageAt + 9000; std::vector<uint8_t> scr(480 * 320 * 3); uint32_t old[Gfx::NY][Gfx::NX];
  G.paint(scr.data(), 0, 320); render(G, d, a.page); S.measure(); render(S, d, a.page); memcpy(old, S.hash, sizeof old);
  long painted = 0, frames = 0;
  for (int k = 1; k <= 60; k++) { d.t += 41; frames++; S.measure(); render(S, d, a.page); uint32_t now[Gfx::NY][Gfx::NX]; memcpy(now, S.hash, sizeof now);
    for (int j = 0; j < Gfx::NY; j++) for (int i = 0; i < Gfx::NX; i++) if (now[j][i] != old[j][i]) { painted++; G.paint(scr.data() + j * Gfx::TH * 1440, j * Gfx::TH, Gfx::TH, i * Gfx::TW, (i + 1) * Gfx::TW); render(G, d, a.page); }
    memcpy(old, now, sizeof old); G.paint(full.data(), 0, 320); render(G, d, a.page); CHECK(full == scr); }
  printf("home repaints %.1f of 192 tiles a frame\n", painted / double(frames));
  { // what is said, and when
    Fake g; App b(g); g.a = &b; g.jk = f.jk; g.jk.v[12] = 0; g.jk.sw[0] = g.jk.sw[1] = true; g.jk.valid = true; uint32_t u = 100000; SvcData &e = b.d;
    auto fillCells = [&](bool weak) { e.cellCount = 20; e.voltage = 0; for (int i = 0; i < 20; i++) { e.cells[i] = weak ? c[i] : 3.870f + i % 3 * .001f; e.voltage += e.cells[i]; } e.soc = 68; };
    auto run = [&](int ms) { for (int q = 0; q < ms; q += 500) g.push(u += 500); };
    fillCells(false); g.linked = false; run(2000); CHECK(g.took() == ""); g.linked = true; run(5000); CHECK(g.took() == "linked"); run(5000); CHECK(g.took() == "fine"); run(120000); CHECK(g.took() == "");
    fillCells(true); run(1500); CHECK(g.took() == ""); fillCells(false); run(5000); CHECK(g.took() == ""); // a blip is not worth a word
    fillCells(true); run(9000); CHECK(g.took() == "cell"); fillCells(false); run(20000); fillCells(true); run(9000); CHECK(g.took() == ""); fillCells(false); run(63000); fillCells(true); run(9000); CHECK(g.took() == "cell");
    g.jk.v[12] = -20; g.jk.sw[1] = false; run(4000); CHECK(g.took() == "off param"); // each kind once
    g.linked = false; run(1000); CHECK(g.took() == "lost"); g.linked = true; run(9000); CHECK(g.took() == "linked cell off param");
    b.page = PG_CONNECT; at(b, R_STOP); run(2000); CHECK(g.took() == ""); // switched off by hand: no alarm
    fillCells(false); g.jk.v[12] = 0; g.jk.sw[1] = true; g.linked = true; run(9000); CHECK(g.took() == "linked fine");
    b.page = PG_LOAD; at(b, R_START); run(3000); at(b, R_START); CHECK(g.took() == "load done");
    b.page = PG_PARAM; e.paramPage = 2; at(b, rPlus(0)); at(b, rSet(0)); CHECK(e.dlg.active); at(b, R_YES); g.bms(); run(1500); CHECK(g.took() == "saved");
    g.refuse = true; at(b, rPlus(0)); at(b, rSet(0)); at(b, R_YES); g.bms(); run(16000); CHECK(g.took() == "failed");
  }
  { // the speaker's samples: every sound ends, nothing clips, no jump at the end; written out for listening
    size_t longest = 0;
    for (int id = 1; id < SND_COUNT; id++) for (int talk = 0; talk < 2; talk++) {
      Mixer m; m.talk = talk; m.gain = 256; m.play(id); std::vector<int16_t> w; int16_t x[240]; int peak = 0;
      while (m.busy()) { m.render(x, 240); w.insert(w.end(), x, x + 240); CHECK(w.size() < 24000 * 6); }
      for (int16_t v : w) peak = std::max(peak, std::abs(int(v))); int jump = 0; for (size_t i = w.size() - 480; i < w.size(); i++) jump = std::max(jump, std::abs(int(w[i])));
      CHECK(peak > 4000 && peak < 32700); CHECK(jump < 400); longest = std::max(longest, w.size());
      char fn[200]; snprintf(fn, sizeof fn, "%s/snd_%02d%s.wav", dir.c_str(), id, talk ? "" : "_beep"); FILE *o = fopen(fn, "wb"); uint32_t by = w.size() * 2, h[11] = {0x46464952, by + 36, 0x45564157, 0x20746d66, 16, 0x00010001, 24000, 48000, 0x00100002, 0x61746164, by}; fwrite(h, 4, 11, o); fwrite(w.data(), 2, w.size(), o); fclose(o);
    }
    Mixer m; m.gain = 256; for (int k = 0; k < 3; k++) { m.play(SND_CELL); m.play(SND_OFF); } m.play(SND_TICK); size_t n1 = 0; int16_t x[240]; int hi = 0; while (m.busy()) { m.render(x, 240); n1 += 240; for (int16_t v : x) hi = std::max(hi, std::abs(int(v))); if (n1 % 24000 == 0) m.play(SND_TICK); CHECK(n1 < 24000 * 12); } CHECK(hi <= 32767 && n1 > 24000 * 4); // two phrases, once each
    m.play(SND_CELL); m.play(SND_LOST); m.render(x, 240); m.stop(); CHECK(!m.busy());
    printf("sounds: longest %.1f s\n", longest / 24000.);
  }
  CHECK(wide == 0);
  printf("svc_test: %d checks OK, longest list %u bytes\n", n, unsigned(most)); CHECK(most < 14336);
}
