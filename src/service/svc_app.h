// Touch logic of the service tool: what every button does. No hardware calls -
// they go through Backend, so test/svc_test.cpp can press the buttons on a PC.
#pragma once
#include "svc_sound.h"
#include "svc_ui.h"
#include <cstring>

namespace svc {
struct Backend {
  virtual ~Backend() {}
  virtual void scan() = 0;
  virtual void autoFind() = 0;
  virtual void disconnect() = 0;
  virtual bool connect(const Dev &d) = 0;
  virtual void read() = 0;
  virtual const char *check(int idx, float v) = 0;         // nullptr = allowed
  virtual const char *write(int idx, float v) = 0;         // nullptr = queued
  virtual const char *setSwitch(int which, bool on) = 0;   // nullptr = queued
  virtual void save() = 0;                                 // language / brightness / flip / sound
  virtual void restart() = 0;
  virtual void calibrate() = 0;
  virtual void sound(uint8_t) {} // one of Snd; boards without a speaker ignore it
};

// Refusals come from the shared BMS code in English
inline std::string reason(const char *e) {
  static const char *const T[][2] = {
      {"out of safe range", "เกินช่วงที่อนุญาต"}, {"outside the safe range", "เกินช่วงที่อนุญาต"},
      {"OVP must be above OVP recovery", "OVP ต้องสูงกว่าค่าคืนไฟเกิน"},
      {"UVP recovery must be above UVP", "ค่าคืนไฟต่ำต้องสูงกว่า UVP"},
      {"OVP recovery must be above UVP recovery", "ค่าคืนไฟเกินต้องสูงกว่าค่าคืนไฟต่ำ"},
      {"UVP must be above power off", "UVP ต้องสูงกว่าแรงดันปิดเครื่อง"},
      {"balance start above OVP", "แรงดันเริ่มบาลานซ์สูงกว่า OVP"},
      {"must be below its protection value", "ค่าคืนต้องต่ำกว่าค่าตัด"},
      {"must be above its protection value", "ค่าคืนต้องสูงกว่าค่าตัด"},
      {"must be above its release value", "ค่าตัดต้องสูงกว่าค่าคืน"},
      {"must be below its release value", "ค่าตัดต้องต่ำกว่าค่าคืน"},
      {"settings not read yet", "ยังไม่ได้อ่านค่า กดอ่านค่าก่อน"}, {"BMS not connected", "BMS ไม่ได้ต่ออยู่"},
      {"busy, try again", "กำลังทำงานอยู่ ลองใหม่"}, {"not available on JBD", "JBD ไม่มีสวิตช์นี้"},
      {"BMS type not identified yet", "ยังไม่รู้รุ่น BMS รอสักครู่"}};
  if (!(uiLang & 1)) for (auto &t : T) if (!strcmp(t[0], e)) return t[1];
  return e;
}

// Watches how long the endless motion takes on this board. A page that cannot keep
// up goes calm (still, only new readings are painted) so buttons stay quick.
struct Pace {
  float ms[PG_COUNT] = {0}; int n[PG_COUNT] = {0}; bool slow[PG_COUNT] = {false}; float shown = 0;
  void add(int page, uint32_t sincePage, float cost) {
    if (slow[page] || sincePage < 1300 || cost <= 0) return; // page entrances repaint a lot, not typical
    ms[page] = n[page] ? ms[page] * .85f + cost * .15f : cost;
    if (++n[page] >= 12) { shown = ms[page]; if (ms[page] > 70) slow[page] = true; }
  }
};

class App {
public:
  SvcData d;
  int page = PG_HOME;
  explicit App(Backend &b) : be(b) {}

  void toast(const std::string &t, int kind, uint32_t ms = 3500, int snd = -1) {
    if (snd >= 0) be.sound(snd); else if (kind == 2) be.sound(SND_NO);
    d.toast = t; d.toastKind = kind; d.toastAt = now; toastUntil = now + ms;
  }

  // call after filling the live part of d
  void update(uint32_t t) {
    now = d.t = t;
    if (!d.toast.empty() && int32_t(now - toastUntil) >= 0) d.toast.clear();
    float mn, mx, avg; int a, b; cellStats(d, mn, mx, a, b, avg);
    d.issues = d.live ? checkParams(d.params, d.family, avg, d.soc) : std::vector<Issue>();
    // another battery, or the link dropped: nothing typed for the old one may survive
    std::string who = d.connected ? d.mac + "/" + std::to_string(d.family) : "";
    if (who != owner) {
      owner = who; d.hn = 0; d.pageAt = now;
      for (auto &p : d.pset) p = false;
      if (d.dlg.active && d.dlg.kind != 2) { d.dlg.active = false; toast(tr("การเชื่อมต่อเปลี่ยน ยกเลิกคำสั่งแล้ว", "Link changed, cancelled"), 2, 3500, SND_NONE); }
      if (watch.on) { watch.on = false; toast(tr("หลุดก่อนยืนยันผล ต่อใหม่แล้วเช็กค่าอีกครั้ง", "Link lost, check the value again"), 2, 6000, SND_NONE); }
      d.paramPage = 0;
      if (d.lt.running) { d.lt.running = false; }
    }
    int pages = std::max(1, ((int)d.params.size() + PROWS - 1) / PROWS);
    if (d.paramPage >= pages) d.paramPage = pages - 1;
    if (d.devPage * DROWS >= (int)d.devs.size()) d.devPage = 0;
    if (page == PG_CONNECT && d.live && waitLive) { waitLive = false; d.toast.clear(); int p0 = page; page = PG_HOME; moved(p0); }
    checkWatch();
    speak();
    if (d.lt.running && d.live) sample();
    if (d.live && now - histAt >= 450) { // history behind the small graphs
      histAt = now;
      if (d.hn == SvcData::HN) { d.hn--; for (float *h : {d.hv, d.hi, d.hd}) memmove(h, h + 1, d.hn * sizeof(float)); }
      d.hv[d.hn] = d.voltage; d.hi[d.hn] = d.current; d.hd[d.hn++] = mx > 0 ? (mx - mn) * 1000 : 0;
    }
    for (int i = 0; i < 3; i++) if (d.sw[i] != swWas[i]) { swWas[i] = d.sw[i]; if (swSeen) d.swAt[i] = now; }
    swSeen = d.live;
  }

  // Motion bookkeeping wraps the button logic, so no button has to think about it.
  void tick(uint32_t t) { now = d.t = t; }
  void tap(int x, int y) {
    int p0 = page, q0 = d.paramPage, v0 = d.devPage; bool dl = d.dlg.active;
    d.tapAt = now ? now : 1; d.tapX = x; d.tapY = y;
    press(x, y);
    be.sound(SND_TICK); // after the button did its work, so that a new volume is heard at once
    if (page != p0) moved(p0); else if (q0 != d.paramPage || v0 != d.devPage) d.pageAt = now - 60;
    if (d.dlg.active && !dl) d.dlgAt = now;
  }
  void press(int x, int y) {
    if (d.dlg.active) { dialogTap(x, y); return; }
    if (y >= TAB_Y) { page = tabAt(x); return; }
    if (R_LANG.hit(x, y)) { uiLang ^= 1; d.toast.clear(); be.save(); return; }
    switch (page) {
      case PG_HOME: homeTap(x, y); break;
      case PG_LOAD: loadTap(x, y); break;
      case PG_PARAM: paramTap(x, y); break;
      case PG_SETUP: setupTap(x, y); break;
      case PG_CONNECT: connectTap(x, y); break;
    }
  }
  // finger kept down: run - and + quickly
  void hold(int x, int y, uint32_t heldMs) {
    if (page == PG_PARAM && !d.dlg.active && heldMs > 500 && stepAt(x, y, heldMs > 2500 ? 10 : 1)) be.sound(SND_TICK);
  }

private:
  Backend &be;
  uint32_t now = 0, toastUntil = 0;
  std::string owner;
  bool waitLive = false, swWas[3] = {false, false, false}, swSeen = false;
  uint32_t histAt = 0;
  static int tabOf(int p) { return p == PG_CONNECT ? PG_SETUP : p; }
  void moved(int from) { d.prevTab = tabOf(from); d.pageAt = now; }
  struct { bool on = false, isSw = false, state = false, asked = false; int idx = 0; float v = 0; uint32_t at = 0; } watch;

  // Says what a technician would otherwise have to look for: link up or down, and each kind of
  // warning once. A warning must stay for a moment first, and is said again only after it was gone a while.
  bool up = false, byHand = false, fineSaid = false, said[3] = {false, false, false};
  uint32_t upAt = 0, seenAt[3] = {0, 0, 0}, goneAt[3] = {0, 0, 0};
  void speak() {
    if (!d.connected) { if (up && !byHand) be.sound(SND_LOST); up = byHand = false; return; }
    if (!d.live) return;
    if (!up) { up = true; byHand = fineSaid = false; upAt = now; for (int i = 0; i < 3; i++) { said[i] = false; seenAt[i] = goneAt[i] = 0; } be.sound(SND_LINKED); }
    if (now - upAt < 3000) return; // let the first readings settle
    bool has[3] = {false, false, false}, any = false;
    for (auto &q : alerts(d)) { any = true; has[q.page == PG_CELLS ? 0 : q.idx < 0 ? 1 : 2] = true; }
    static const uint8_t S[3] = {SND_CELL, SND_OFF, SND_PARAM};
    for (int i = 0; i < 3; i++) {
      if (has[i]) { goneAt[i] = 0; if (!seenAt[i]) seenAt[i] = now; if (!said[i] && now - seenAt[i] >= 2000) { said[i] = true; be.sound(S[i]); } }
      else { seenAt[i] = 0; if (!goneAt[i]) goneAt[i] = now; if (said[i] && now - goneAt[i] > 60000) said[i] = false; }
    }
    if (!fineSaid && !any && !d.params.empty() && now - upAt > 6000) { fineSaid = true; if (!said[0] && !said[1] && !said[2]) be.sound(SND_FINE); }
  }

  void checkWatch() {
    if (!watch.on) return;
    bool ok = watch.isSw ? d.swHave[watch.idx] && d.sw[watch.idx] == watch.state
                         : watch.idx < (int)d.params.size() && std::fabs(d.params[watch.idx].cur - watch.v) < d.params[watch.idx].step * .4f;
    uint32_t age = now - watch.at;
    if (ok && age > 300) { watch.on = false; toast(tr("เขียนแล้ว อ่านกลับมาตรงกัน", "Written and read back OK"), 1, 3500, SND_SAVED); return; }
    if (age > 5000 && !watch.asked) { watch.asked = true; be.read(); }
    if (age > 14000) { watch.on = false; toast(tr("ไม่สำเร็จ BMS ยังเป็นค่าเดิม", "Not changed, BMS kept the old value"), 2, 6000, SND_FAILED); }
  }
  void sample() {
    LoadTest &t = d.lt;
    float mn, mx, avg; int a, b; cellStats(d, mn, mx, a, b, avg);
    int diff = mx > 0 ? int((mx - mn) * 1000 + .5f) : 0;
    t.dur = now - t.start;
    if (d.voltage < t.vMin) { t.vMin = d.voltage; t.iAtMin = d.current; }
    if (diff > t.diffMax || t.weak < 0) { t.diffMax = std::max(diff, t.diffMax); t.weak = a; }
    if (std::fabs(d.current) > std::fabs(t.iMax)) t.iMax = d.current;
    if (d.tMos > t.mosMax) t.mosMax = d.tMos;
  }
  void homeTap(int x, int y) {
    if (!R_BANNER.hit(x, y)) return;
    if (!d.connected) { page = PG_CONNECT; if (d.devs.empty() && !d.scanning) be.scan(); return; }
    auto al = alerts(d);
    if (al.empty()) return;
    const Alert &q = al[al.size() > 1 && y >= 231 ? 1 : 0];
    page = q.page;
    if (q.idx >= 0) d.paramPage = q.idx / PROWS;
  }
  void loadTap(int x, int y) {
    LoadTest &t = d.lt;
    if (R_START.hit(x, y)) {
      if (t.running) { t.running = false; t.have = true; be.sound(SND_DONE); return; }
      if (!d.live) { toast(tr("ต้องต่อ BMS ก่อน", "Connect a BMS first"), 2); return; }
      float mn, mx, avg; int a, b; cellStats(d, mn, mx, a, b, avg);
      t = LoadTest(); t.running = t.have = true; t.start = now;
      t.v0 = t.vMin = d.voltage; t.i0 = t.iAtMin = t.iMax = d.current; t.mos0 = t.mosMax = d.tMos;
      t.diff0 = t.diffMax = mx > 0 ? int((mx - mn) * 1000 + .5f) : 0; t.weak = a;
      be.sound(SND_LOAD);
    } else if (R_CLEAR.hit(x, y)) t = LoadTest();
  }
  bool stepAt(int x, int y, int mult) {
    for (int k = 0; k < PROWS; k++) {
      int i = d.paramPage * PROWS + k;
      if (i >= (int)d.params.size() || i >= bset::MAX_N || !d.params[i].have) continue;
      int s = rPlus(k).hit(x, y) ? 1 : rMinus(k).hit(x, y) ? -1 : 0;
      if (!s) continue;
      const Param &p = d.params[i];
      float v = (d.pset[i] ? d.pend[i] : p.cur) + s * mult * p.step;
      v = std::round(v / p.step) * p.step;
      v = std::min(std::max(v, p.min), p.max);
      d.pend[i] = v;
      d.pset[i] = std::fabs(v - p.cur) > p.step * .4f;
      return true;
    }
    return false;
  }
  void paramTap(int x, int y) {
    if (!d.connected) return;
    for (int i = 0; i < 3; i++)
      if (rSwitch(i).hit(x, y) && d.swHave[i]) {
        if (watch.on) { toast(tr("รอผลคำสั่งก่อนหน้าก่อน", "Wait for the last write"), 0); return; }
        static const char *const TH[3] = {"สวิตช์ชาร์จ", "สวิตช์จ่ายไฟ", "สวิตช์บาลานซ์"}, *const EN[3] = {"Charge switch", "Discharge switch", "Balancer switch"};
        Dialog q; q.active = true; q.kind = 1; q.idx = i; q.on = !d.sw[i];
        q.title = std::string(tr(TH[i], EN[i])) + " · " + d.model;
        q.line = std::string(d.sw[i] ? L(T_ON) : L(T_OFF)) + "  >  " + (q.on ? L(T_ON) : L(T_OFF));
        q.note = i == 1 && !q.on ? tr("ไฟที่จ่ายอยู่จะดับทันที", "The load loses power at once") : "";
        d.dlg = q; return;
      }
    if (d.params.empty()) {
      if (d.family != 4 && R_READ.hit(x, y)) { be.read(); toast(tr("กำลังอ่านค่าจาก BMS", "Reading the BMS"), 0); }
      return;
    }
    int pages = ((int)d.params.size() + PROWS - 1) / PROWS;
    if (R_PPREV.hit(x, y)) { if (d.paramPage) d.paramPage--; return; }
    if (R_PNEXT.hit(x, y)) { if (d.paramPage < pages - 1) d.paramPage++; return; }
    if (stepAt(x, y, 1)) return;
    for (int k = 0; k < PROWS; k++) {
      int i = d.paramPage * PROWS + k;
      if (i >= (int)d.params.size() || !rSet(k).hit(x, y) || !d.pset[i]) continue;
      if (watch.on) { toast(tr("รอผลคำสั่งก่อนหน้าก่อน", "Wait for the last write"), 0); return; }
      if (const char *e = be.check(i, d.pend[i])) { toast(reason(e), 2, 5000); return; }
      const Param &p = d.params[i];
      Dialog q; q.active = true; q.idx = i; q.value = d.pend[i];
      q.title = std::string(tr(p.th, p.en)) + " · " + d.model;
      q.line = fmt(p.cur, p.dec) + "  >  " + fmt(d.pend[i], p.dec) + " " + p.unit;
      q.note = tr("เช็กว่าค่านี้ถูกกับชนิดเซลล์", "Check it is right for your cells");
      auto np = d.params; np[i].cur = d.pend[i]; // would the new value itself look wrong?
      float mn, mx, avg; int a, b; cellStats(d, mn, mx, a, b, avg);
      for (auto &s : checkParams(np, d.family, avg, d.soc)) if (s.idx == i) { q.note = tr(s.th.c_str(), s.en.c_str()); break; }
      d.dlg = q; return;
    }
  }
  void dialogTap(int x, int y) {
    if (R_NO.hit(x, y)) { d.dlg.active = false; return; }
    if (!R_YES.hit(x, y)) return;
    Dialog q = d.dlg; d.dlg.active = false;
    if (q.kind == 2) { be.restart(); return; }
    const char *e = q.kind == 1 ? be.setSwitch(q.idx, q.on) : be.write(q.idx, q.value);
    if (e) { toast(reason(e), 2, 5000); return; }
    watch.on = true; watch.isSw = q.kind == 1; watch.idx = q.idx; watch.v = q.value; watch.state = q.on; watch.at = now; watch.asked = false;
    if (q.kind == 0) d.pset[q.idx] = false;
    toast(tr("กำลังเขียน แล้วจะอ่านกลับมาตรวจ", "Writing, then reading it back"), 0, 14000);
  }
  void setupTap(int x, int y) {
    auto on = [&](int i) { return hasSetup(i, d.canCal, d.canSnd) && rSetup(i, d.canCal, d.canSnd).hit(x, y); };
    if (on(S_BMS)) { page = PG_CONNECT; if (d.devs.empty() && !d.scanning) be.scan(); }
    else if (on(S_LANG)) { uiLang ^= 1; be.save(); }
    else if (on(S_FLIP)) { d.flip = !d.flip; be.save(); }
    else if (on(S_BRIGHT)) { d.bright = d.bright % 5 + 1; be.save(); }
    else if (on(S_VOL)) { d.vol = (d.vol + 1) % 6; be.save(); }
    else if (on(S_TALK)) { d.talk = !(d.talk && d.vol); if (d.talk && !d.vol) d.vol = 3; be.save(); if (d.talk) be.sound(SND_READY); }
    else if (on(S_CAL)) be.calibrate();
    else if (on(S_RESTART)) {
      Dialog q; q.active = true; q.kind = 2; q.title = L(T_RESTART); q.line = tr("รีสตาร์ทเครื่องนี้", "Restart this unit");
      q.note = tr("ไม่มีผลกับ BMS", "The BMS is not affected"); d.dlg = q;
    }
  }
  void connectTap(int x, int y) {
    if (R_SCAN.hit(x, y)) { if (!d.scanning) be.scan(); }
    else if (R_AUTO.hit(x, y)) { waitLive = byHand = true; be.autoFind(); toast(tr("กำลังหา BMS ที่อยู่ใกล้", "Looking for a BMS nearby"), 0); }
    else if (R_STOP.hit(x, y)) { waitLive = false; byHand = true; be.disconnect(); toast(tr("ตัดการเชื่อมต่อแล้ว", "Disconnected"), 0); }
    else if (d.devs.size() > DROWS && R_DUP.hit(x, y)) { if (d.devPage) d.devPage--; }
    else if (d.devs.size() > DROWS && R_DDOWN.hit(x, y)) { if ((d.devPage + 1) * DROWS < (int)d.devs.size()) d.devPage++; }
    else for (int k = 0; k < DROWS; k++) {
      int i = d.devPage * DROWS + k;
      if (i < (int)d.devs.size() && rDev(k).hit(x, y)) {
        Dev v = d.devs[i];
        if (be.connect(v)) { waitLive = byHand = true; toast(std::string(tr("กำลังต่อ ", "Connecting ")) + (v.name.empty() ? v.mac : v.name), 0, 5000); }
        return;
      }
    }
  }
};
} // namespace svc
