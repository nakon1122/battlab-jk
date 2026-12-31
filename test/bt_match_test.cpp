// Finding the packs of a bank among many Bluetooth devices and telling them apart.
#include "../include/bt_match.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>
#include <random>
using namespace btm;
struct Adv { std::string mac; uint8_t type; std::string name; int rssi; bool svc, conn; };
static jk::Sample mk(float full, uint32_t cyc, float soc, float cap, float v, uint32_t rt) {
  jk::Sample s; s.count = 16; s.full = full; s.cycles = cyc; s.soc = soc; s.capacity = cap; s.runtime = rt;
  for (int i = 0; i < 16; i++) s.cells[i] = v + (i % 5) * .001f;
  return s;
}
static std::string clean(const char *s, size_t cap = 20) { char b[40]; cleanName(s, strlen(s), b, cap); return b; }
int main() {
  // names
  assert(nameSuffix("41112491676-04") == 4 && nameSuffix("PACK_12") == 12 && nameSuffix("A-99") == -1 && nameSuffix("iPhone") == -1 && nameSuffix("05") == -1 && nameSuffix("") == -1);
  assert(clean("a|b;c,d\"e\\f") == "a b c d e f" && clean("ok\xff\xc3") == "ok" && clean("") == "");
  assert(clean("\xe0\xb9\x81\xe0\xb8\x9a\xe0\xb8\x95\xe0\xb9\x80\xe0\xb8\x95\xe0\xb8\xad\xe0\xb8\xa3\xe0\xb8\xb5") == "\xe0\xb9\x81\xe0\xb8\x9a\xe0\xb8\x95\xe0\xb9\x80\xe0\xb8\x95\xe0\xb8\xad"); // Thai, cut between letters
  // who can be a BMS
  assert(priority("JK_PB2A16S20P", 0, false, true) == 3);
  assert(priority("41112491676-04", 0, false, true) == 3);
  assert(priority("JK48v330-1-01-03", 0, false, true) == 3 && priority("ANT-BLE32BHUB", 1, true, true) == -1 && priority("DG61306304", 0, false, true) == -1 && priority("DG6130630x", 0, false, true) == 2 && priority("[TV] UA40", 0, false, true) == -1);
  assert(priority("solar1", 0, false, true) == 2);
  assert(priority("", 0, false, true) == 1);
  assert(priority("", 1, false, true) == -1 && priority("Buds", 1, false, true) == 0);
  assert(priority("x", 1, true, true) == 3 && priority("JK", 0, true, false) == -1);

  // the real bank (31 Dec), 70 other devices around, the packs heard last
  Pack P[16]; static jk::Sample S[16], TS[16];
  struct { int a; float full; uint32_t cyc; float soc, cap, v; uint32_t rt; } B[6] = {
    {1, 330, 52, 99, 326.7f, 3.373f, 10057018}, {2, 330, 24, 99, 326.7f, 3.367f, 5057018}, {3, 320, 79, 80, 254.6f, 3.374f, 10053600},
    {4, 280, 0, 94, 263.3f, 3.362f, 757018}, {5, 280, 73, 77, 216.4f, 3.367f, 9057018}, {15, 330, 49, 98, 323.5f, 3.377f, 9957018}};
  for (auto &b : B) { S[b.a] = mk(b.full, b.cyc, b.soc, b.cap, b.v, b.rt); P[b.a].s = &S[b.a]; P[b.a].ageMs = 4000; }
  std::mt19937 rng(7);
  std::vector<Adv> air;
  char m[18];
  for (int i = 0; i < 70; i++) {
    int k = i % 7;
    snprintf(m, 18, "%02x:%02x:%02x:11:22:%02x", k < 4 ? 0x40 + i % 60 : k == 4 ? 0xD0 : 0x10, i, i * 3 % 256, i);
    air.push_back({m, uint8_t(k < 5), k == 4 ? "Mi Band" : k == 5 ? "TV" : k == 1 ? "Buds" : "", -50 - i % 40, false, k != 6});
  }
  const char *NM[6] = {"41112491676-01", "solar two", "41112491676-03", "41112491676-04", "", "JK_PB2A16S20P"};
  for (int i = 0; i < 6; i++) { snprintf(m, 18, "98:da:20:07:79:%02x", 0xf0 + i); air.push_back({m, 0, NM[i], -70 - i * 4, false, true}); }
  for (int round = 0; round < 200; round++) {
    auto a = air;
    if (round) std::shuffle(a.begin(), a.end(), rng); // round 0: packs heard last, the old firmware's worst case
    SeenList L; L.clear();
    for (int rep = 0; rep < 2; rep++) for (auto &x : a) L.add(x.mac.c_str(), x.type, x.name.c_str(), x.name.size(), x.rssi, x.svc, x.conn);
    L.sort();
    assert(L.heard() == 76 && L.n <= MAX_SEEN);
    for (int i = 0; i < 6; i++) { snprintf(m, 18, "98:da:20:07:79:%02x", 0xf0 + i); assert(L.find(m)); }
    assert(L.d[0].pri == 3);
  }
  // every pack is recognised by its own numbers, name or not, also a minute after RS485 heard it and under changing load
  for (int i = 0; i < 6; i++)
    for (int late = 0; late <= 60; late += 20) {
      auto s = S[B[i].a];
      Pack Q[16]; for (int k = 0; k < 16; k++) { Q[k] = P[k]; Q[k].ageMs = 4000 + late * 1000; }
      s.runtime += 4 + late; for (int k = 0; k < 16; k++) s.cells[k] += (late ? .012f : .002f); s.capacity += late * .01f; s.soc += late > 30;
      auto r = pickPack(Q, 16, "", true, s, "");
      assert(r.pack == B[i].a && !r.unsure);
    }
  // a BMS that is not in this bank is never taken
  assert(pickPack(P, 16, "", true, mk(280, 12, 94, 263, 3.362f, 5555), "41112491676-04").pack == -1);
  auto o = mk(280, 0, 94, 263.3f, 3.362f, 757018); o.count = 20; assert(pickPack(P, 16, "", true, o, "").pack == -1);
  // two new, identical packs: the run time tells them apart; without it the pack number in the name, else "not sure"
  Pack T[16]; for (int a : {1, 2}) { TS[a] = mk(280, 0, 50, 140, 3.300f, a == 1 ? 1000 : 1200); T[a].s = &TS[a]; }
  assert(pickPack(T, 16, "", true, mk(280, 0, 50, 140, 3.300f, 1200), "").pack == 2 && pickPack(T, 16, "", true, mk(280, 0, 50, 140, 3.300f, 1001), "x-02").pack == 1);
  TS[1].runtime = TS[2].runtime = 0;
  auto q = pickPack(T, 16, "", true, mk(280, 0, 50, 140, 3.300f, 0), "x"); assert(q.pack == -1 && q.unsure);
  assert(pickPack(T, 16, "", true, mk(280, 0, 50, 140, 3.300f, 0), "x-02").pack == 2);
  // serial number wins
  T[1].serial = "41112491676"; assert(pickPack(T, 16, "41112491676", false, jk::Sample(), "x-02").pack == 1);
  // writing check: the right pack passes, another one does not
  assert(score(P[4], S[4]) < 60 && score(P[4], S[5]) >= NEVER && score(P[1], S[2]) >= NEVER);
  puts("bt_match OK");
}
