#include "../include/bms_params.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <string>
// Real JK02_24S settings frame (0x01) quoted in syssi/esphome-jk-bms.
static const uint8_t FRAME[] = {0x55,0xAA,0xEB,0x90,0x01,0x4F,0x58,0x02,0x00,0x00,0x54,0x0B,0x00,0x00,0x80,0x0C,0x00,0x00,0xCC,0x10,0x00,0x00,0x68,0x10,0x00,0x00,0x0A,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xF0,0x0A,0x00,0x00,0xA8,0x61,0x00,0x00,0x1E,0x00,0x00,0x00,0x3C,0x00,0x00,0x00,0xF0,0x49,0x02,0x00,0x2C,0x01,0x00,0x00,0x3C,0x00,0x00,0x00,0x3C,0x00,0x00,0x00,0xD0,0x07,0x00,0x00,0xBC,0x02,0x00,0x00,0x58,0x02,0x00,0x00,0xBC,0x02,0x00,0x00,0x58,0x02,0x00,0x00,0x38,0xFF,0xFF,0xFF,0x9C,0xFF,0xFF,0xFF,0x84,0x03,0x00,0x00,0xBC,0x02,0x00,0x00,0x0D,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x01,0x00,0x00,0x00,0x88,0x13,0x00,0x00,0xDC,0x05,0x00,0x00,0xE4,0x0C,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x40};
static bool near(float a, float b) { return std::fabs(a - b) < 1e-3f; }
static void le(uint8_t *b, int at, uint32_t v) { for (int i = 0; i < 4; i++) b[at + i] = uint8_t(v >> 8 * i); }
static void batch() {
  using namespace bmsw;
  // one of the owner's packs as the board reads it: UVP 2.500 with power off at 2.490
  uint8_t f[300] = {0x55, 0xAA, 0xEB, 0x90, 1}, d[300] = {0x55, 0xAA, 0xEB, 0x90, 3};
  const int at[] = {6, 10, 14, 18, 22, 26, 30, 34, 38, 42, 46, 50, 54, 58, 62, 66, 70, 74, 78, 82, 86, 90, 94, 98, 102, 106, 110, 114, 118, 122, 126, 130, 134, 138, 274};
  const int va[] = {3350, 2500, 2900, 3650, 3400, 3, 3445, 2510, 3450, 3350, 2490, 200000, 30, 60, 200000, 300, 60, 60, 2000, 700, 600, 700, 600, -100, 0, 800, 700, 16, 1, 1, 1, 330000, 1500, 3450, 5};
  for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) le(f, at[i], uint32_t(va[i]));
  f[282] = 0x50; f[283] = 0x03; f[284] = 0; f[285] = 5; f[286] = 24; f[296] = uint8_t(-20); f[297] = uint8_t(-10);
  JkSettings s;
  assert(parseJkSettings(f, s) && s.cells == 16 && s.ctl == 0x0350);
  assert(near(s.v[P_SLEEP_V], 3.35f) && near(s.v[P_RCV], 3.45f) && near(s.v[P_DSG_UTP], -20) && near(s.v[P_HEAT_OFF], 5) && near(s.v[P_SLEEP_H], 24) && near(s.v[P_PRECHARGE], 5) && near(s.v[P_CHG_UTPR], 0));
  { char q[300]; jkExtText(s, q, sizeof q); puts(q); assert(std::string(q) == "3350,3445,2510,3450,3350,30,60,300,60,1500,60,600,600,0,700,-20,-10,5,0,5,24,,,,;848;16;000000000"); } // shown anyway
  { JkSettings z = s; z.v[P_SC_DELAY] = 5; assert(checkJkValue(z, P_SC_DELAY, 1500) && !checkJkValue(s, P_SC_DELAY, 1000)); }
  assert(!jkHas(s, P_RCV) && jkHas(s, P_COC_DELAY) && !jkHasSwitch(s, 3)); // the BMS has not said what it can write yet
  for (int r : {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 37, 0x27, 0x28, 0x2B, 0x2D, 0x2E, 0x2F, 0x30, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x6E, 0xB3, 0xB4}) d[150 + r / 8] |= uint8_t(1 << r % 8);
  d[266] = 10; d[267] = 60; d[278] = 0;
  assert(parseJkInfo(d, s) && s.info && near(s.v[P_RCV_H], 1) && near(s.v[P_RFV_H], 6));
  assert(jkHas(s, P_RCV) && jkHas(s, P_DSG_UTP) && !jkHas(s, P_REBULK) && jkHasSwitch(s, SW_COUNT) && !jkHasSwitch(s, SW_ALL - 1));
  assert(parseJkSettings(f, s) && s.info && near(s.v[P_RFV_H], 6)); // a new settings frame keeps the info part
  // values that sit close together on the BMS must not block other settings (they did before)
  assert(!checkJkValue(s, P_MAX_CHG, 150) && !checkJkValue(s, P_OVP, 3.6f) && !checkJkValue(s, P_UVP, 2.6f));
  bool rel;
  assert(checkJkValue(s, P_RCV, 3.65f, &rel) && rel && checkJkValue(s, P_RCV, 5.f, &rel) && !rel);
  assert(checkJkValue(s, P_CHG_OTPR, 70, &rel) && rel && checkJkValue(s, P_DSG_UTPR, -20) && checkJkValue(s, P_SOC100, 2.5f));
  char t[400];
  assert(jkExtText(s, t, sizeof t) > 0);
  printf("%s\n", t);
  assert(std::string(t).rfind("3350,3445,2510,3450,3350,30,60,300,60,1500,60,600,600,0,700,-20,-10,5,0,5,24,10,60,,;848;16;", 0) == 0);
  // move the whole voltage window up, given in the worst order: every step has to be allowed by itself
  JkBatch B;
  assert(B.parse("4:3300,2:3200,1:3900,0:4200,18:4100,16:4050,9:120,11:900,0:1", false) == false); // OVP twice
  JkBatch C;
  assert(C.parse("4:2800,2:2900,3:3200,1:3900,0:4200,18:4100,16:4050,11:900,33:200,36:20,39:80,38:10,8:200000", false) && C.parse("6:0,3:1,13:1", true) && C.n == 16);
  C.sim = s;
  JkSettings bms = s;
  int writes = 0;
  while (auto *x = C.next()) {
    writes++;
    if (x->isSwitch) { int b = JK_CTL[x->idx - SW_COUNT].bit; bms.ctl = uint16_t((bms.ctl & ~(1 << b)) | (x->raw ? 1 << b : 0)); continue; }
    assert(!checkJkValue(bms, x->idx, x->raw / JK_PARAMS[x->idx].factor)); // the real BMS never sees a wrong order
    bms.v[x->idx] = x->raw / JK_PARAMS[x->idx].factor;
  }
  assert(writes == 11);
  C.compare(bms, 1); C.compare(bms, 3); C.compare(bms, 2, 80);
  C.text(t, sizeof t);
  printf("%s\n", t);
  assert(std::string(t) == "4:1,2:1,3:1,1:1,0:1,18:1,16:1,11:3,33:3,36:1,39:1,38:4,8:1,s6:1,s3:1,s13:4");
  // against each other for good: refused, nothing written
  JkBatch D; assert(D.parse("0:3600,1:3620", false)); D.sim = s; // recovery above protection
  int k = 0; while (D.next()) k++;
  D.text(t, sizeof t); assert(k == 1 && std::string(t) == "0:5,1:3");
  // the BMS kept an old value / gave no answer
  JkBatch E; assert(E.parse("8:150000,20:40", false)); E.sim = s; while (E.next()) {}
  JkSettings half = s; half.v[P_MAX_CHG] = 150; E.compare(half, 1); assert(E.it[0].st == JkBatch::OK && E.it[1].st == JkBatch::KEPT);
  half.v[P_COC_DELAY] = 40; E.compare(half, 1); E.finish(); assert(E.it[1].st == JkBatch::OK);
  // over the cable: one-byte settings are left out
  JkBatch F; assert(F.parse("20:40,30:-15,36:20", false) && F.parse("3:1,2:0", true)); F.sim = s; k = 0; while (F.next(true)) k++;
  F.text(t, sizeof t); assert(k == 2 && std::string(t) == "20:5,30:4,36:4,s3:4,s2:5");
  // junk and MOS switches are not accepted
  for (const char *b : {"x", "1", "1:", "1:2;", "99:1", "-1:1", "1:2,,"}) { JkBatch G; assert(!G.parse(b, false)); }
  JkBatch G; assert(!G.parse("0:0", true) && !G.parse("14:1", true));
  // frames: one byte, negative value in one byte only
  auto w = jkWriteParam(P_DSG_UTP, -15, true); assert(w[4] == 0x3A && w[5] == 1 && w[6] == 0xF1 && w[7] == 0);
  auto q = jkWriteParam(P_BAL_START, 3400, false); assert(q[4] == 0x26 && q[5] == 4);
  auto h = jkWriteSwitch(6, true); assert(h[4] == 0x2D && h[6] == 1);
  // 24S: no extended values
  JkSettings o; assert(parseJkSettings(FRAME, o, false)); assert(!jkHas(o, P_RCV) && jkHas(o, P_COC_DELAY) && near(o.v[P_COC_DELAY], 30) && near(o.v[P_SC_DELAY], 1500) && !jkHasSwitch(o, 3));
}
int main() {
  static_assert(sizeof(FRAME) == 300, "frame size");
  using namespace bmsw;
  JkSettings s;
  assert(parseJkSettings(FRAME, s) && s.valid);
  assert(near(s.v[P_UVP], 2.9f) && near(s.v[P_UVPR], 3.2f));
  assert(near(s.v[P_OVP], 4.3f) && near(s.v[P_OVPR], 4.2f));
  assert(near(s.v[P_BAL_TRIGGER], .010f) && near(s.v[P_POWER_OFF], 2.8f));
  assert(near(s.v[P_MAX_CHG], 25.f) && near(s.v[P_MAX_DSG], 150.f) && near(s.v[P_MAX_BAL], 2.f));
  assert(near(s.v[P_CHG_OTP], 70.f) && near(s.v[P_DSG_OTP], 70.f) && near(s.v[P_CHG_UTP], -20.f));
  assert(near(s.v[P_MOS_OTP], 90.f) && near(s.v[P_CAPACITY], 5.f) && near(s.v[P_BAL_START], 3.3f));
  assert(s.sw[SW_CHARGE] && s.sw[SW_DISCHARGE] && s.sw[SW_BALANCER]);
  // validation
  assert(!checkJkValue(s, P_OVP, 4.25f));
  assert(!checkJkValue(s, P_OVP, 4.21f) && checkJkValue(s, P_OVP, 4.2f)); // must be above OVPR 4.2
  assert(checkJkValue(s, P_OVP, 4.5f));           // above safe max
  assert(!checkJkValue(s, P_UVP, 3.19f) && checkJkValue(s, P_UVP, 3.2f));  // must be below UVPR 3.2
  assert(checkJkValue(s, P_POWER_OFF, 2.9f));     // must stay below UVP 2.9
  assert(!checkJkValue(s, P_MAX_CHG, 30.f));
  assert(!checkJkValue(s, P_CHG_UTP, -12.f) && checkJkValue(s, P_CHG_UTP, -10.f)); // recovery is -10
  JkSettings none; assert(checkJkValue(none, P_OVP, 4.2f));
  // frames
  auto w = jkWriteFrame(JK_PARAMS[P_OVP].reg24, jkRaw(P_OVP, 4.25f));
  assert(w[0]==0xAA && w[4]==0x04 && w[5]==4 && w[6]==(4250&255) && w[7]==(4250>>8));
  uint8_t sum=0; for(int i=0;i<19;i++) sum+=w[i]; assert(w[19]==sum);
  auto u = jkWriteFrame(JK_PARAMS[P_CHG_UTP].reg24, jkRaw(P_CHG_UTP, -10.f));
  assert(u[6]==0x9C && u[7]==0xFF && u[8]==0xFF && u[9]==0xFF); // -100 LE
  auto a = antWriteFrame(0x0003, 0); // reference: discharge on
  assert(a[0]==0x7E && a[2]==0x51 && a[3]==0x03 && a[8]==0xAA);
  auto au = antAuthFrame(); assert(au[5]==0x0C && au[6]=='1' && au[21]==0x55);
  auto j = jbdMosFrame(true, false);   // charge on, discharge off -> 0x02
  assert(j[1]==0x5A && j[2]==0xE1 && j[5]==0x02 && j[8]==0x77);
  uint16_t c=0; for(int i=2;i<6;i++) c-=j[i]; assert(j[6]==(c>>8) && j[7]==(c&255));
  batch();
  puts("params_test PASS");
}
