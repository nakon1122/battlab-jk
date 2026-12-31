#pragma once
// Which Bluetooth device is which pack of an RS485 bank.
//  * SeenList keeps the devices most likely to be a JK BMS, however many others are around
//    (the library's own list stops at a fixed count and silently drops the rest).
//  * score() / pickPack() compare what a BMS says over Bluetooth with what RS485 says about every pack.
// Plain C++ so it is tested on a PC (test/bt_match_test.cpp).
#include "jk_protocol.h"
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
namespace btm {
constexpr int MAX_SEEN = 20;
enum Status : uint8_t { WAITING = 0, NO_LINK = 1, NOT_JK = 2, NO_DATA = 3, OTHER_JK = 4, UNSURE = 5, MATCHED = 6, WRONG_PACK = 7 };

// Keeps whole UTF-8 characters, and nothing that would break JSON or the "a|b;" lists.
inline void cleanName(const char *in, size_t n, char *out, size_t cap) {
  size_t o = 0, i = 0;
  while (i < n && in[i]) {
    uint8_t c = uint8_t(in[i]);
    int len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
    bool ok = len > 0 && i + len <= n;
    for (int k = 1; ok && k < len; k++) ok = (uint8_t(in[i + k]) & 0xC0) == 0x80;
    if (ok && len == 3 && ((c == 0xE0 && uint8_t(in[i + 1]) < 0xA0) || (c == 0xED && uint8_t(in[i + 1]) > 0x9F))) ok = false;
    if (ok && len == 4 && ((c == 0xF0 && uint8_t(in[i + 1]) < 0x90) || (c == 0xF4 && uint8_t(in[i + 1]) > 0x8F))) ok = false;
    if (!ok) { i++; continue; }
    if (o + len >= cap) break;
    if (len == 1 && (c < 32 || c == 127 || c == '|' || c == ';' || c == ',' || c == '"' || c == '\\')) out[o++] = ' ';
    else for (int k = 0; k < len; k++) out[o++] = in[i + k];
    i += len;
  }
  while (o && out[o - 1] == ' ') o--;
  out[o] = 0;
}
// "41112491676-04" -> 4; -1 when the name does not end in a pack number
inline int nameSuffix(const char *name) {
  int n = int(strlen(name)), d = 0;
  while (d < n && name[n - 1 - d] >= '0' && name[n - 1 - d] <= '9') d++;
  if (d < 1 || d > 2 || d >= n) return -1;
  char sep = name[n - 1 - d];
  if (sep != '-' && sep != '_' && sep != '#' && sep != ' ') return -1;
  int v = atoi(name + n - d);
  return v <= 15 ? v : -1;
}
inline bool isDongle(const char *n) { // LuxPower Wi-Fi dongle: DG + 8 digits
  if ((n[0] | 32) != 'd' || (n[1] | 32) != 'g' || strlen(n) != 10) return false;
  for (int i = 2; i < 10; i++) if (n[i] < '0' || n[i] > '9') return false;
  return true;
}
// 3 = says it is a BMS, 2 = named, fixed address, 1 = fixed address, 0 = named with a random address,
// -1 = not worth a try: phones, earbuds and tags (random address, no name) and beacons (cannot be connected).
inline int priority(const char *name, uint8_t type, bool jkService, bool connectable) {
  if (!connectable) return -1;
  char up[5] = {0};
  for (int i = 0; i < 4 && name[i]; i++) up[i] = name[i] >= 'a' && name[i] <= 'z' ? name[i] - 32 : name[i];
  if (!strncmp(up, "JK", 2)) return 3;
  if (!strncmp(up, "ANT-", 4) || !strncmp(up, "DALY", 4) || !strncmp(up, "DL-", 3) || !strncmp(up, "[TV]", 4) || isDongle(name)) return -1; // another make, a TV, an inverter dongle
  if (jkService) return 3;
  if (nameSuffix(name) >= 0 && strlen(name) >= 10) return 3; // renamed pack: serial + pack number
  bool random = type & 1;
  if (!random) return name[0] ? 2 : 1;
  return name[0] ? 0 : -1;
}
struct Seen {
  char mac[18] = {0};
  char name[20] = {0};
  uint8_t type = 0;
  int8_t rssi = -127, pri = 0;
  uint8_t st = WAITING, tries = 0;
  int8_t pack = -1;
  char diag[16] = {0}; // write types + bytes received, to find out why a BMS stays silent
};
class SeenList {
  uint16_t ids[160]; // short hashes: only used to count
  int idn = 0;
  static uint16_t hash(const char *s) { uint32_t h = 2166136261u; while (*s) { h ^= uint8_t(*s++); h *= 16777619u; } return uint16_t(h ^ (h >> 16)); }
  static bool better(const Seen &a, const Seen &b) { return a.pri != b.pri ? a.pri > b.pri : a.rssi > b.rssi; }
public:
  Seen d[MAX_SEEN];
  int n = 0;
  int heard() const { return idn; } // different devices heard, the useless ones too
  void clear() { n = 0; idn = 0; }
  Seen *find(const char *mac) { for (int i = 0; i < n; i++) if (!strcmp(d[i].mac, mac)) return &d[i]; return nullptr; }
  void add(const char *mac, uint8_t type, const char *name, size_t nameLen, int rssi, bool jkService, bool connectable) {
    uint16_t h = hash(mac);
    bool known = false;
    for (int i = 0; i < idn && !known; i++) known = ids[i] == h;
    if (!known && idn < 160) ids[idn++] = h;
    Seen s;
    strncpy(s.mac, mac, 17);
    s.type = type;
    cleanName(name, nameLen, s.name, sizeof s.name);
    s.rssi = int8_t(rssi < -127 ? -127 : rssi > 20 ? 20 : rssi);
    if (Seen *o = find(mac)) { // heard again: keep the best of both
      if (s.name[0]) memcpy(o->name, s.name, sizeof s.name);
      int p = priority(o->name, type, jkService, connectable);
      if (p > o->pri) o->pri = int8_t(p);
      if (s.rssi > o->rssi) o->rssi = s.rssi;
      return;
    }
    int p = priority(s.name, type, jkService, connectable);
    if (p < 0) return;
    s.pri = int8_t(p);
    if (n < MAX_SEEN) { d[n++] = s; return; }
    int w = -1;
    for (int i = 0; i < n; i++) if (d[i].st == WAITING && (w < 0 || better(d[w], d[i]))) w = i; // the least likely one
    if (w >= 0 && better(s, d[w])) d[w] = s;
  }
  void sort() { for (int i = 1; i < n; i++) for (int j = i; j > 0 && better(d[j], d[j - 1]); j--) { Seen t = d[j]; d[j] = d[j - 1]; d[j - 1] = t; } }
};

// ---- same pack? ----
// what RS485 knows about one pack; points at the live data (no copies: the board has little memory left)
struct Pack { const jk::Sample *s = nullptr; const char *serial = nullptr; uint32_t ageMs = 0; };
constexpr float NEVER = 1e9f;
// 0 = identical, NEVER = certainly another pack. ageMs = how long before the Bluetooth sample RS485 heard the pack.
inline float score(const Pack &p, const jk::Sample &b) {
  if (!p.s) return NEVER;
  const jk::Sample &a = *p.s;
  if (!a.count || a.count != b.count) return NEVER;
  if (a.full > 0 && b.full > 0 && std::fabs(a.full - b.full) > .6f) return NEVER;
  float dc = std::fabs(float(a.cycles) - float(b.cycles)), ds = std::fabs(a.soc - b.soc), dq = std::fabs(a.capacity - b.capacity);
  if (dc > 1 || ds > 4) return NEVER;
  if (a.full > 0 && dq > a.full * .04f + 1) return NEVER;
  float cells = 0;
  for (unsigned i = 0; i < 32; i++) cells += std::fabs(a.cells[i] - b.cells[i]) * 1000;
  cells /= a.count;
  if (cells > 60) return NEVER;
  float r = cells + dc * 25 + ds * 5 + dq * 3;
  if (a.runtime && b.runtime) { // the BMS counts its own seconds: no two packs show the same number
    float skew = std::fabs(float(int64_t(b.runtime) - int64_t(a.runtime)) - p.ageMs / 1000.f);
    if (skew > 600) return NEVER;
    r += skew > 6 ? (skew - 6 > 60 ? 60 : skew - 6) : 0;
  }
  return r;
}
struct Pick { int pack = -1; float cost = NEVER; bool unsure = false; };
inline Pick pickPack(const Pack *p, int n, const char *serial, bool haveSample, const jk::Sample &b, const char *name) {
  Pick r;
  if (serial && serial[0])
    for (int k = 0; k < n; k++) if (p[k].s && p[k].serial && p[k].serial[0] && !strcmp(p[k].serial, serial)) { r.pack = k; r.cost = 0; return r; }
  if (!haveSample) return r;
  float c[16], second = NEVER;
  int best = -1;
  for (int k = 0; k < n && k < 16; k++) {
    c[k] = score(p[k], b);
    if (c[k] >= NEVER) continue;
    if (best < 0 || c[k] < c[best]) { if (best >= 0) second = c[best]; best = k; }
    else if (c[k] < second) second = c[k];
  }
  if (best < 0 || c[best] > 60) return r;
  r.cost = c[best];
  if (second - c[best] > 8) { r.pack = best; return r; }
  int sfx = nameSuffix(name); // twins: only then the name may decide
  if (sfx >= 0 && sfx < n && c[sfx] < NEVER && c[sfx] - c[best] <= 8) { r.pack = sfx; r.cost = c[sfx]; return r; }
  r.unsure = true;
  return r;
}
} // namespace btm
