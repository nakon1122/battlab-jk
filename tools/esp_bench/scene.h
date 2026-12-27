#pragma once
static const int SCENES = 14;
static const char *const SCENE[SCENES] = {"HOME","HOME alerts","HOME charging","CELLS","CELLS weak","LOAD idle","LOAD run","PARAM","PARAM flag","CODES","SETUP","CONNECT list","CONNECT scan","DIALOG"};
static int scene(svc::SvcData &d, int s) {
  using namespace svc;
  static const float c[20] = {3.872,3.874,3.871,3.873,3.870,3.872,3.812,3.874,3.871,3.872,3.873,3.875,3.870,3.872,3.861,3.873,3.871,3.872,3.874,3.872};
  bool weak = s == 1 || s == 4 || s == 8, run = s == 2 || s == 6;
  d.connected = d.live = s != 12; d.family = 1; d.model = "JK-BD6A24S20P"; d.mac = s == 12 ? "" : "C8:47:80:11:22:33"; d.firmware = "S1.4-es3c40 · 20 fps"; d.soc = 68; d.capacity = 27.2; d.full = 40; d.tMos = 31; d.t1 = 30; d.t2 = 29; d.codeBt = "****"; d.codeSet = "******";
  d.cellCount = 20; d.voltage = 0; for (int i = 0; i < 20; i++) { d.cells[i] = weak ? c[i] : 3.870f + i % 3 * .001f; d.voltage += d.cells[i]; }
  d.current = s == 2 ? 12.5 : run ? -18.4 : -.2; d.hn = SvcData::HN;
  for (int i = 0; i < d.hn; i++) { d.hv[i] = run && i > 40 ? 75.8 : 77.4; d.hi[i] = run && i > 40 ? d.current : -.2; d.hd[i] = 2 + i % 3; }
  bmsw::JkSettings jk; static const float ok[15] = {4.20,4.10,3.00,3.20,2.80,3.90,.010,2.0,20,60,60,65,0,80,40}; for (int i = 0; i < 15; i++) jk.v[i] = ok[i];
  if (weak) jk.v[12] = -20; jk.valid = true; for (int i = 0; i < 3; i++) d.sw[i] = d.swHave[i] = true;
  loadParams(d.params, 1, jk, true, nullptr, 0); if (weak) { d.issues = checkParams(d.params, 1, 3.87f, 68); d.paramPage = 3; }
  if (s == 11) for (int i = 0; i < 6; i++) { Dev v; v.name = "JK-BD6A24S20P"; v.mac = "C8:47:80:11:22:3" + std::to_string(i); v.rssi = -50 - i * 8; v.candidate = i < 2; d.devs.push_back(v); }
  d.scanning = s == 12; d.lt.have = d.lt.running = run; d.lt.dur = 5000; d.lt.v0 = 77.4; d.lt.vMin = 75.8; d.lt.i0 = -.2; d.lt.iAtMin = -18; d.lt.mos0 = 30; d.lt.mosMax = 38; d.lt.diff0 = 2; d.lt.diffMax = 63; d.lt.weak = 6;
  if (s == 13) { d.dlg.active = true; d.dlg.kind = 0; d.dlg.title = "Max charge current"; d.dlg.line = "20  >  36 A"; d.dlg.note = "Check the cell datasheet"; }
  d.t = 20000; d.pageAt = 5000; d.dlgAt = 5000;
  static const int P[SCENES] = {PG_HOME,PG_HOME,PG_HOME,PG_CELLS,PG_CELLS,PG_LOAD,PG_LOAD,PG_PARAM,PG_PARAM,PG_CODES,PG_SETUP,PG_CONNECT,PG_CONNECT,PG_PARAM};
  return d.prevTab = P[s], P[s];
}
