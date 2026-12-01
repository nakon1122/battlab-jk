#pragma once
// BATTLAB Session Recorder - portable core (no Arduino): file formats, record
// encode/decode, session statistics, CSV rows. Host-testable (test/rec_core_test.cpp).
// Keep C++11 (the ESP32 toolchain builds gnu++11).
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace rec {

constexpr uint32_t MAGIC = 0x31435242; // "BRC1"
constexpr uint32_t HDR = 128;          // session header size
constexpr uint8_t MAXC = 32;           // max cells per record
constexpr uint32_t FIX = 14;           // fixed part of a record
constexpr uint32_t BG_REC = 16;        // background-history record size
constexpr uint32_t BG_HDR = 16;        // background file header
constexpr uint32_t BG_MAGIC = 0x31474742; // "BGG1"

enum : uint8_t { F_CHG = 1, F_DSG = 2, F_STALE = 4, F_MARK = 8 };
enum : uint8_t { ST_OPEN = 0, ST_CLOSED = 1, ST_RECOVERED = 2 };

#pragma pack(push, 1)
struct Header {
  uint32_t magic;                      // 0
  uint8_t ver, state, cells, recSize;  // 4
  uint32_t startEpoch;                 // 8  (0 = clock was not set)
  uint32_t rateMs;                     // 12
  uint32_t count;                      // 16 records
  uint32_t durS;                       // 20
  float peakW, peakA, minV, maxT;      // 24
  float ah, wh;                        // 40  (net discharge, + = used)
  uint16_t maxDmv;                     // 48
  uint8_t socStart, socEnd;            // 50
  char name[76];                       // 52 (UTF-8, about 25 Thai letters)
};
struct BgRec {                         // 16 bytes
  uint32_t t;                          // epoch, or 0x80000000|uptime seconds
  uint16_t v10;                        // 0.01 V
  int16_t a;                           // 0.1 A
  uint16_t soc10;                      // 0.1 %
  int16_t tmax;                        // 0.1 C
  uint16_t dmv;                        // cell delta, mV
  uint8_t flags, pad;
};
struct BgHead { uint32_t magic, seq, r1, r2; };
#pragma pack(pop)
static_assert(sizeof(Header) == 128, "Header must be 128 bytes");
static_assert(sizeof(BgRec) == 16, "BgRec must be 16 bytes");
static_assert(sizeof(BgHead) == 16, "BgHead must be 16 bytes");

inline uint32_t recSize(uint8_t cells) { return FIX + 2u * cells; }

struct Point {
  float v, a, soc, t1, t2, mos;
  uint8_t flags;
  uint8_t n;          // number of valid entries in cells[]
  float cells[MAXC];  // volts
};

inline void put16(uint8_t *p, uint16_t x) { p[0] = uint8_t(x); p[1] = uint8_t(x >> 8); }
inline uint16_t get16(const uint8_t *p) { return uint16_t(p[0]) | uint16_t(p[1]) << 8; }
inline uint16_t clampU16(float x) { return x < 0 ? 0 : (x > 65535.f ? 65535 : uint16_t(lroundf(x))); }
inline int16_t clampI16(float x) {
  return x < -32768.f ? int16_t(-32768) : (x > 32767.f ? int16_t(32767) : int16_t(lroundf(x)));
}

inline void encode(uint8_t *o, const Point &p, uint8_t cells) {
  put16(o + 0, clampU16(p.v * 100.f));
  put16(o + 2, uint16_t(clampI16(p.a * 10.f)));
  put16(o + 4, clampU16(p.soc * 10.f));
  put16(o + 6, uint16_t(clampI16(p.t1 * 10.f)));
  put16(o + 8, uint16_t(clampI16(p.t2 * 10.f)));
  put16(o + 10, uint16_t(clampI16(p.mos * 10.f)));
  o[12] = p.flags;
  o[13] = 0;
  for (uint8_t i = 0; i < cells; i++) put16(o + FIX + 2 * i, i < p.n ? clampU16(p.cells[i] * 1000.f) : 0);
}
inline void decode(const uint8_t *i, uint8_t cells, Point &p) {
  p.v = get16(i + 0) * 0.01f;
  p.a = int16_t(get16(i + 2)) * 0.1f;
  p.soc = get16(i + 4) * 0.1f;
  p.t1 = int16_t(get16(i + 6)) * 0.1f;
  p.t2 = int16_t(get16(i + 8)) * 0.1f;
  p.mos = int16_t(get16(i + 10)) * 0.1f;
  p.flags = i[12];
  p.n = cells;
  for (uint8_t c = 0; c < cells && c < MAXC; c++) p.cells[c] = get16(i + FIX + 2 * c) * 0.001f;
}
// cell spread in mV (ignores empty cells)
inline float deltaMv(const Point &p) {
  float mn = 1e9f, mx = -1e9f;
  for (uint8_t c = 0; c < p.n; c++) {
    if (p.cells[c] <= 0.05f) continue;
    if (p.cells[c] < mn) mn = p.cells[c];
    if (p.cells[c] > mx) mx = p.cells[c];
  }
  return mx >= mn ? (mx - mn) * 1000.f : 0.f;
}

// running statistics of one session
struct Acc {
  double ah, wh;
  float peakW, peakA, minV, maxT;
  uint16_t maxD;
  uint8_t s0, s1;
  uint32_t n, used;
  Acc() { reset(); }
  void reset() {
    ah = wh = 0; peakW = 0; peakA = 0; minV = 1e9f; maxT = -1e9f; maxD = 0; s0 = s1 = 0; n = used = 0;
  }
  void add(const Point &p, float dtS) {
    if (n == 0) s0 = uint8_t(p.soc + .5f);
    n++;
    if (p.flags & F_STALE) return;
    s1 = uint8_t(p.soc + .5f);
    used++;
    ah += double(p.a) * dtS / 3600.0;
    wh += double(p.v) * double(p.a) * dtS / 3600.0;
    float w = p.v * p.a;
    if (w > peakW) peakW = w;
    if (p.a > peakA) peakA = p.a;
    if (p.v > 1.f && p.v < minV) minV = p.v;
    float t = p.t1 > p.t2 ? p.t1 : p.t2;
    if (p.mos > t) t = p.mos;
    if (t > maxT) maxT = t;
    float d = deltaMv(p);
    if (d > maxD) maxD = uint16_t(d + .5f);
  }
  void toHeader(Header &h) const {
    h.peakW = peakW; h.peakA = peakA; h.minV = minV > 1e8f ? 0.f : minV; h.maxT = maxT < -1e8f ? 0.f : maxT;
    h.ah = float(ah); h.wh = float(wh); h.maxDmv = maxD; h.socStart = s0; h.socEnd = s1;
  }
};

inline void initHeader(Header &h, const char *name, uint8_t cells, uint32_t rateMs, uint32_t epoch) {
  memset(&h, 0, sizeof h);
  h.magic = MAGIC; h.ver = 1; h.state = ST_OPEN; h.cells = cells; h.recSize = uint8_t(recSize(cells));
  h.startEpoch = epoch; h.rateMs = rateMs;
  // copy name, cut on a UTF-8 character boundary
  size_t n = name ? strlen(name) : 0;
  if (n > sizeof h.name - 1) {
    n = sizeof h.name - 1;
    while (n > 0 && (uint8_t(name[n]) & 0xC0) == 0x80) n--;
  }
  if (n) memcpy(h.name, name, n);
}
inline bool headerOk(const Header &h) {
  return h.magic == MAGIC && h.ver == 1 && h.cells >= 1 && h.cells <= MAXC && h.recSize == recSize(h.cells) && h.rateMs >= 100;
}
inline uint32_t countFromSize(const Header &h, uint64_t size) {
  return size <= HDR ? 0 : uint32_t((size - HDR) / h.recSize);
}

// "YYYY-MM-DD HH:MM:SS" in UTC+7 (Thailand)
inline void fmtTime(char *o, size_t cap, uint32_t epoch) {
  time_t t = time_t(epoch) + 7 * 3600;
  struct tm tmv;
  gmtime_r(&t, &tmv);
  snprintf(o, cap, "%04d-%02d-%02d %02d:%02d:%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour,
           tmv.tm_min, tmv.tm_sec);
}
inline size_t csvHeader(char *o, size_t cap, uint8_t cells) {
  size_t n = uint32_t(snprintf(o, cap, "time,elapsed_s,voltage_v,current_a,power_w,soc_pct,temp1_c,temp2_c,mos_c,cell_delta_mv,charge,discharge,stale,marker"));
  for (uint8_t c = 0; c < cells && n + 12 < cap; c++) n += uint32_t(snprintf(o + n, cap - n, ",cell%u_v", unsigned(c + 1)));
  if (n + 3 < cap) { o[n++] = '\r'; o[n++] = '\n'; o[n] = 0; }
  return n;
}
inline size_t csvRow(char *o, size_t cap, const Header &h, uint32_t idx, const Point &p) {
  char tm[24] = "";
  double el = double(idx) * h.rateMs / 1000.0;
  if (h.startEpoch) fmtTime(tm, sizeof tm, h.startEpoch + uint32_t(el));
  size_t n = uint32_t(snprintf(o, cap, "%s,%.1f,%.2f,%.1f,%.0f,%.1f,%.1f,%.1f,%.1f,%.0f,%d,%d,%d,%d", tm, el, p.v, p.a,
                               p.v * p.a, p.soc, p.t1, p.t2, p.mos, deltaMv(p), (p.flags & F_CHG) ? 1 : 0,
                               (p.flags & F_DSG) ? 1 : 0, (p.flags & F_STALE) ? 1 : 0, (p.flags & F_MARK) ? 1 : 0));
  for (uint8_t c = 0; c < h.cells && n + 10 < cap; c++) n += uint32_t(snprintf(o + n, cap - n, ",%.3f", p.cells[c]));
  if (n + 3 < cap) { o[n++] = '\r'; o[n++] = '\n'; o[n] = 0; }
  return n;
}

inline BgRec makeBg(uint32_t t, const Point &p) {
  BgRec r;
  memset(&r, 0, sizeof r);
  r.t = t;
  r.v10 = clampU16(p.v * 100.f);
  r.a = clampI16(p.a * 10.f);
  r.soc10 = clampU16(p.soc * 10.f);
  float tm = p.t1 > p.t2 ? p.t1 : p.t2;
  if (p.mos > tm) tm = p.mos;
  r.tmax = clampI16(tm * 10.f);
  r.dmv = clampU16(deltaMv(p));
  r.flags = p.flags;
  return r;
}

} // namespace rec
