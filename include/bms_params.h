#pragma once
// Writable BMS settings. Register numbers, scaling and settings-frame offsets
// follow syssi/esphome-jk-bms (jk_bms_ble number/switch) and
// syssi/esphome-ant-bms / esphome-jbd-bms (switches). Only JK exposes
// protection parameters here; ANT and JBD expose MOSFET switches only.
#include <array>
#include <cmath>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace bmsw {

enum : uint8_t {
  P_OVP, P_OVPR, P_UVP, P_UVPR, P_POWER_OFF, P_BAL_START, P_BAL_TRIGGER,
  P_MAX_BAL, P_MAX_CHG, P_MAX_DSG, P_CHG_OTP, P_DSG_OTP, P_CHG_UTP, P_MOS_OTP,
  P_CAPACITY, JK_PARAM_COUNT, // the first 15: shown on the board's screen
  // the rest is set on the website (bms_set): most exist on JK02_32S / JK-PB only
  P_SLEEP_V = JK_PARAM_COUNT, P_SOC100, P_SOC0, P_RCV, P_RFV, P_COC_DELAY, P_COC_REC, P_DOC_DELAY, P_DOC_REC,
  P_SC_DELAY, P_SC_REC, P_CHG_OTPR, P_DSG_OTPR, P_CHG_UTPR, P_MOS_OTPR, P_DSG_UTP, P_DSG_UTPR, P_PRECHARGE,
  P_HEAT_ON, P_HEAT_OFF, P_SLEEP_H, P_RCV_H, P_RFV_H, P_REBULK, P_SOC_CAL, JK_ALL_COUNT
};

struct JkParam {
  const char *name;  // short label for the screen
  const char *unit;
  uint8_t reg24;     // JK02_24S holding register
  uint8_t reg32;     // JK02_32S holding register
  uint16_t offset;   // byte offset in the 0x01 settings frame (or the frame named by "from")
  float factor;      // raw = value * factor
  bool isSigned;
  float step, min, max;
  uint8_t decimals;
  uint8_t len;       // bytes: 4 or 1
  uint8_t from;      // frame it is read from: 1 settings, 3 device info, 2 only seen as the SoC of the cell frame
};

// Bounds are deliberately conservative; anything outside is refused.
static const JkParam JK_PARAMS[JK_ALL_COUNT] = {
    {"Cell OVP", "V", 0x04, 0x04, 18, 1000.f, false, .01f, 2.80f, 4.30f, 3, 4, 1},
    {"OVP recovery", "V", 0x05, 0x05, 22, 1000.f, false, .01f, 2.70f, 4.25f, 3, 4, 1},
    {"Cell UVP", "V", 0x02, 0x02, 10, 1000.f, false, .01f, 2.00f, 3.40f, 3, 4, 1},
    {"UVP recovery", "V", 0x03, 0x03, 14, 1000.f, false, .01f, 2.10f, 3.60f, 3, 4, 1},
    {"Power off", "V", 0x0B, 0x0B, 46, 1000.f, false, .01f, 2.00f, 3.30f, 3, 4, 1},
    {"Balance start", "V", 0x26, 0x22, 138, 1000.f, false, .01f, 2.80f, 4.20f, 3, 4, 1},
    {"Balance trigger", "V", 0x06, 0x06, 26, 1000.f, false, .001f, .003f, .100f, 3, 4, 1},
    {"Max balance I", "A", 0x13, 0x13, 78, 1000.f, false, .1f, .3f, 4.0f, 1, 4, 1},
    {"Max charge I", "A", 0x0C, 0x0C, 50, 1000.f, false, 1.f, 1.f, 300.f, 0, 4, 1},
    {"Max discharge I", "A", 0x0F, 0x0F, 62, 1000.f, false, 1.f, 1.f, 400.f, 0, 4, 1},
    {"Charge OTP", "C", 0x14, 0x14, 82, 10.f, false, 1.f, 30.f, 70.f, 0, 4, 1},
    {"Discharge OTP", "C", 0x16, 0x16, 90, 10.f, false, 1.f, 30.f, 80.f, 0, 4, 1},
    {"Charge UTP", "C", 0x18, 0x18, 98, 10.f, true, 1.f, -30.f, 15.f, 0, 4, 1},
    {"MOS OTP", "C", 0x1A, 0x1A, 106, 10.f, false, 1.f, 50.f, 100.f, 0, 4, 1},
    {"Capacity", "Ah", 0x20, 0x20, 130, 1000.f, false, 1.f, 1.f, 2000.f, 0, 4, 1},
    {"Smart sleep V", "V", 0, 0x01, 6, 1000.f, false, .001f, .003f, 4.20f, 3, 4, 1},
    {"SOC 100% volt", "V", 0, 0x07, 30, 1000.f, false, .001f, 2.80f, 4.25f, 3, 4, 1},
    {"SOC 0% volt", "V", 0, 0x08, 34, 1000.f, false, .001f, 2.00f, 3.60f, 3, 4, 1},
    {"Request chg V", "V", 0, 0x09, 38, 1000.f, false, .001f, 2.80f, 4.25f, 3, 4, 1},
    {"Request float V", "V", 0, 0x0A, 42, 1000.f, false, .001f, 2.80f, 4.25f, 3, 4, 1},
    {"Charge OC delay", "s", 0x0D, 0x0D, 54, 1.f, false, 1.f, 2.f, 600.f, 0, 4, 1},
    {"Charge OC rel", "s", 0x0E, 0x0E, 58, 1.f, false, 1.f, 2.f, 600.f, 0, 4, 1},
    {"Dsg OC delay", "s", 0x10, 0x10, 66, 1.f, false, 1.f, 2.f, 600.f, 0, 4, 1},
    {"Dsg OC rel", "s", 0x11, 0x11, 70, 1.f, false, 1.f, 2.f, 600.f, 0, 4, 1},
    {"Short c. delay", "us", 0x25, 0x21, 134, 1.f, false, 10.f, 100.f, 3000.f, 0, 4, 1},
    {"Short c. rel", "s", 0x12, 0x12, 74, 1.f, false, 1.f, 2.f, 600.f, 0, 4, 1},
    {"Charge OTP rel", "C", 0x15, 0x15, 86, 10.f, false, 1.f, 25.f, 70.f, 0, 4, 1},
    {"Dsg OTP rel", "C", 0x17, 0x17, 94, 10.f, false, 1.f, 25.f, 80.f, 0, 4, 1},
    {"Charge UTP rel", "C", 0x19, 0x19, 102, 10.f, true, 1.f, -30.f, 20.f, 0, 4, 1},
    {"MOS OTP rel", "C", 0x1B, 0x1B, 110, 10.f, false, 1.f, 45.f, 100.f, 0, 4, 1},
    {"Discharge UTP", "C", 0, 0x3A, 296, 1.f, true, 1.f, -40.f, 15.f, 0, 1, 1},
    {"Dsg UTP rel", "C", 0, 0x3B, 297, 1.f, true, 1.f, -40.f, 20.f, 0, 1, 1},
    {"Precharge time", "s", 0, 0x25, 274, 1.f, false, 1.f, 0.f, 255.f, 0, 4, 1},
    {"Heater on", "C", 0, 0x37, 284, 1.f, true, 1.f, -40.f, 20.f, 0, 1, 1},
    {"Heater off", "C", 0, 0x38, 285, 1.f, true, 1.f, -35.f, 30.f, 0, 1, 1},
    {"Smart sleep", "h", 0, 0x39, 286, 1.f, false, 1.f, 1.f, 100.f, 0, 1, 1},
    {"Request chg time", "h", 0, 0xB3, 266, 10.f, false, .1f, 0.f, 18.f, 1, 1, 3},
    {"Req. float time", "h", 0, 0xB4, 267, 10.f, false, .1f, 0.f, 18.f, 1, 1, 3},
    {"Re-bulk SOC", "%", 0, 0xB7, 278, 1.f, false, 1.f, 0.f, 50.f, 0, 1, 3},
    {"SOC now", "%", 0, 0x6E, 0, 1.f, false, 1.f, 0.f, 100.f, 0, 1, 2},
};

// JK switch registers (value 1 = on, 0 = off, 4 bytes) and their offsets in
// the settings frame.
enum : uint8_t { SW_CHARGE, SW_DISCHARGE, SW_BALANCER, SW_COUNT };
static const uint8_t JK_SW_REG[SW_COUNT] = {0x1D, 0x1E, 0x1F};
static const uint8_t JK_SW_OFFSET[SW_COUNT] = {118, 122, 126};

// More switches, one bit each in the 16 control bits at offset 282 (JK02_32S / JK-PB only). Website numbers go on
// from SW_COUNT; the GPS, port and special-charger bits are left alone.
struct JkCtl { uint8_t reg, bit; };
static const JkCtl JK_CTL[] = {{0x27, 0}, {0x28, 1}, {0x2B, 4}, {0x2D, 6}, {0x2E, 7}, {0x2F, 8},
                               {0x30, 9}, {0x31, 10}, {0x32, 11}, {0x33, 12}, {0x34, 13}};
static const int SW_ALL = SW_COUNT + int(sizeof(JK_CTL) / sizeof(JK_CTL[0]));

struct JkSettings {
  float v[JK_ALL_COUNT]{};
  bool sw[SW_COUNT]{};
  bool valid = false;
  bool ext = false;      // v[] holds the settings after the first 15 as well
  bool info = false;     // ... and those of the device-info frame
  bool is32 = true;
  uint8_t cells = 0;     // number of cells it is set to
  uint16_t ctl = 0;      // control bits
  uint64_t can = 0;      // what the BMS says it can write: bit = parameter, 40 + k = JK_CTL[k]; 0 = it did not say
};

inline uint32_t le32(const uint8_t *p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
inline float jkRead(const uint8_t *b, const JkParam &p) {
  if (p.len == 1) return (p.isSigned ? float(int8_t(b[p.offset])) : float(b[p.offset])) / p.factor;
  uint32_t raw = le32(b + p.offset);
  return (p.isSigned ? float(int32_t(raw)) : float(raw)) / p.factor;
}

// Parse a 300-byte JK 0x01 settings frame. What came from the device-info frame stays in "out".
inline bool parseJkSettings(const uint8_t *b, JkSettings &out, bool is32 = true) {
  if (b[4] != 1) return false;
  JkSettings s = out;
  s.is32 = is32;
  for (int i = 0; i < JK_ALL_COUNT; i++) {
    const JkParam &p = JK_PARAMS[i];
    if (p.from == 1 && (is32 || p.reg24)) s.v[i] = jkRead(b, p);
  }
  for (int i = 0; i < SW_COUNT; i++) s.sw[i] = le32(b + JK_SW_OFFSET[i]) != 0;
  s.cells = b[114];
  s.ctl = is32 ? uint16_t(b[282] | b[283] << 8) : 0;
  // sanity: a real settings frame has OVP above UVP and plausible values
  if (s.v[P_OVP] < 2.f || s.v[P_OVP] > 5.f || s.v[P_UVP] < 1.f ||
      s.v[P_UVP] >= s.v[P_OVP])
    return false;
  s.valid = s.ext = true;
  out = s;
  return true;
}
// Device-info frame (0x03): request times and the list of registers this BMS can write.
inline bool parseJkInfo(const uint8_t *b, JkSettings &out) {
  if (b[4] != 3) return false;
  const uint8_t *m = b + 150; // bit n = register n
  auto has = [&](uint8_t r) { return bool(m[r / 8] >> (r % 8) & 1); };
  bool any = false;
  for (int i = 0; i < 32; i++) any |= m[i] != 0;
  out.can = 0;
  if (!any || !has(JK_PARAMS[P_OVP].reg32)) { out.info = false; return true; } // older BMS: no such list, no request times
  for (int i = 0; i < JK_ALL_COUNT; i++) {
    if (has(JK_PARAMS[i].reg32)) out.can |= uint64_t(1) << i;
    if (JK_PARAMS[i].from == 3) out.v[i] = jkRead(b, JK_PARAMS[i]);
  }
  for (int k = 0; k < SW_ALL - SW_COUNT; k++) if (has(JK_CTL[k].reg)) out.can |= uint64_t(1) << (40 + k);
  out.info = true;
  return true;
}
static_assert(JK_ALL_COUNT == 40, "bits 40.. of JkSettings::can are switches");

inline int32_t jkRaw(int idx, float v) { return int32_t(std::lround(v * JK_PARAMS[idx].factor)); }
inline bool jkSame(int idx, float a, float b) { return jkRaw(idx, a) == jkRaw(idx, b); }
inline bool jkSwitch(const JkSettings &s, int k) { return k < SW_COUNT ? s.sw[k] : bool(s.ctl >> JK_CTL[k - SW_COUNT].bit & 1); }
inline bool jkHas(const JkSettings &s, int idx) { // does this BMS have the setting?
  const JkParam &p = JK_PARAMS[idx];
  if (!s.is32) return p.reg24 != 0;
  if (idx < JK_PARAM_COUNT) return true;
  return s.can ? bool(s.can >> idx & 1) : p.from == 1 && p.len == 4 && p.reg24; // no list: only what every JK has
}
inline bool jkHasSwitch(const JkSettings &s, int k) { return k < SW_COUNT || (s.is32 && (s.can >> (40 + k - SW_COUNT) & 1)); }

// Check a new value against limits and the other current settings.
// Returns nullptr when OK, otherwise a short reason for the screen.
// "related" is set when only another setting is in the way (it may change in the same batch).
struct JkPair { uint8_t hi, lo; float gap; const char *why; };
static const JkPair JK_PAIRS[] = {
    {P_OVP, P_OVPR, .0045f, "OVP must be above OVP recovery"},
    {P_UVPR, P_UVP, .0045f, "UVP recovery must be above UVP"},
    {P_OVPR, P_UVPR, .0045f, "OVP recovery must be above UVP recovery"},
    {P_UVP, P_POWER_OFF, .0045f, "UVP must be above power off"},
    {P_OVP, P_BAL_START, -.0005f, "balance start above OVP"},
    {P_OVP, P_RCV, .0045f, "request charge V must be below OVP"},
    {P_RCV, P_RFV, -.0005f, "float V must not be above request charge V"},
    {P_OVP, P_SOC100, .0045f, "SOC 100% V must be below OVP"},
    {P_SOC100, P_SOC0, .0045f, "SOC 100% V must be above SOC 0% V"},
    {P_CHG_OTP, P_CHG_OTPR, .95f, "charge OTP must be above its recovery"},
    {P_DSG_OTP, P_DSG_OTPR, .95f, "discharge OTP must be above its recovery"},
    {P_MOS_OTP, P_MOS_OTPR, .95f, "MOS OTP must be above its recovery"},
    {P_CHG_UTPR, P_CHG_UTP, .95f, "charge UTP recovery must be above charge UTP"},
    {P_DSG_UTPR, P_DSG_UTP, .95f, "discharge UTP recovery must be above discharge UTP"},
    {P_HEAT_OFF, P_HEAT_ON, .95f, "heater off must be above heater on"},
};
inline const char *checkJkValue(const JkSettings &cur, int idx, float v, bool *related = nullptr) {
  if (related) *related = false;
  if (idx < 0 || idx >= JK_ALL_COUNT) return "unknown setting";
  if (!cur.valid) return "settings not read yet";
  const JkParam &p = JK_PARAMS[idx];
  if (std::isnan(v) || v < p.min - 1e-6f || v > p.max + 1e-5f) return "out of safe range";
  // Some models count this delay in another unit (they report 5 where others report 1500): never mix the two.
  if (idx == P_SC_DELAY && cur.ext && cur.v[idx] < 100.f) return "this BMS counts the short-circuit delay in another unit";
  for (const JkPair &q : JK_PAIRS) { // only the relations of this setting: what is already odd elsewhere must not block it
    if (q.hi != idx && q.lo != idx) continue;
    if ((q.hi >= JK_PARAM_COUNT || q.lo >= JK_PARAM_COUNT) && (!cur.ext || !jkHas(cur, q.hi) || !jkHas(cur, q.lo))) continue;
    float hi = q.hi == idx ? v : cur.v[q.hi], lo = q.lo == idx ? v : cur.v[q.lo];
    if (hi < lo + q.gap) { if (related) *related = true; return q.why; }
  }
  return nullptr;
}

// Several settings for one BMS in one go ("i:raw,..." and switches "k:0|1,..."), written in an order in which no
// step breaks a relation, and compared with what the BMS reports afterwards.
struct JkBatch {
  enum St : uint8_t { WAIT, OK, KEPT, REFUSED, MISSING, SENT, NOANSWER };
  struct Item { uint8_t idx; bool isSwitch; uint8_t st; int32_t raw; } it[JK_ALL_COUNT + 11];
  uint8_t n = 0;
  JkSettings sim; // the BMS as it is after the writes so far
  bool add(int idx, bool sw, long raw) {
    if (n >= sizeof it / sizeof it[0] || idx < 0 || idx >= (sw ? SW_ALL : int(JK_ALL_COUNT)) || (sw && idx < SW_BALANCER)) return false;
    for (int i = 0; i < n; i++) if (it[i].idx == idx && it[i].isSwitch == sw) return false;
    it[n++] = {uint8_t(idx), sw, WAIT, int32_t(raw)};
    return true;
  }
  bool parse(const char *s, bool sw) { // false = not a valid list
    while (s && *s) {
      char *e;
      long i = strtol(s, &e, 10);
      if (e == s || *e != ':') return false;
      s = e + 1;
      long r = strtol(s, &e, 10);
      if (e == s || (*e && *e != ',')) return false;
      if (!add(int(i), sw, r)) return false;
      s = *e ? e + 1 : e;
    }
    return true;
  }
  bool needs(uint8_t from) const {
    for (int i = 0; i < n; i++) if (!it[i].isSwitch && JK_PARAMS[it[i].idx].from == from && it[i].st != MISSING && it[i].st != REFUSED) return true;
    return false;
  }
  // next write, or nullptr when there is nothing left. wire: writes over RS485 reach only 4-byte settings
  Item *next(bool wire = false) {
    bool moved = true;
    while (moved) {
      moved = false;
      for (int i = 0; i < n; i++) {
        Item &x = it[i];
        if (x.st != WAIT) continue;
        if (x.isSwitch) {
          if (!jkHasSwitch(sim, x.idx) || (wire && x.idx >= SW_COUNT)) { x.st = MISSING; continue; }
          if (jkSwitch(sim, x.idx) == (x.raw != 0)) { x.st = OK; continue; }
          x.st = SENT;
          return &x;
        }
        const JkParam &p = JK_PARAMS[x.idx];
        if (!jkHas(sim, x.idx) || (wire && (p.len != 4 || p.from != 1))) { x.st = MISSING; continue; }
        float v = x.raw / p.factor;
        if (p.from != 2 && jkRaw(x.idx, sim.v[x.idx]) == x.raw) { x.st = OK; moved = true; continue; }
        bool rel;
        if (checkJkValue(sim, x.idx, v, &rel)) { if (!rel) x.st = REFUSED; continue; }
        sim.v[x.idx] = v;
        x.st = SENT;
        return &x;
      }
    }
    for (int i = 0; i < n; i++) if (it[i].st == WAIT) it[i].st = REFUSED; // still against another setting
    return nullptr;
  }
  // from: frame that arrived (1 settings, 3 info, 2 cells with its SoC)
  void compare(const JkSettings &now, uint8_t from, float soc = -1) {
    for (int i = 0; i < n; i++) {
      Item &x = it[i];
      if (x.st != SENT && x.st != KEPT) continue;
      if (x.isSwitch) { if (from == 1) x.st = jkSwitch(now, x.idx) == (x.raw != 0) ? OK : KEPT; continue; }
      if (JK_PARAMS[x.idx].from != from) continue;
      bool same = from == 2 ? std::fabs(soc - x.raw) < 1.6f : jkRaw(x.idx, now.v[x.idx]) == x.raw;
      x.st = same ? OK : KEPT;
    }
  }
  int count(uint8_t st) const { int k = 0; for (int i = 0; i < n; i++) k += it[i].st == st; return k; }
  void finish() { for (int i = 0; i < n; i++) if (it[i].st == SENT) it[i].st = NOANSWER; else if (it[i].st == WAIT) it[i].st = NOANSWER; }
  int text(char *out, int cap) const { // "16:1,17:2,s3:1"
    int k = 0;
    out[0] = 0;
    for (int i = 0; i < n && k < cap - 8; i++)
      k += snprintf(out + k, size_t(cap - k), "%s%s%u:%u", i ? "," : "", it[i].isSwitch ? "s" : "", unsigned(it[i].idx), unsigned(it[i].st));
    return k;
  }
};
// Settings after the first 15 for the website: "raw,raw,...;control bits;cells;can" (empty = this BMS has no such value)
inline int jkExtText(const JkSettings &s, char *out, int cap) {
  int k = 0;
  for (int i = JK_PARAM_COUNT; i < JK_ALL_COUNT && k < cap - 40; i++) {
    const JkParam &p = JK_PARAMS[i];
    // no list of settings from this BMS yet: show what the settings frame holds, writing finds out first
    bool have = p.from == 1 ? (s.can || !s.is32 ? jkHas(s, i) : true) : p.from == 3 && s.info && jkHas(s, i);
    k += have ? snprintf(out + k, size_t(cap - k), "%s%ld", i > JK_PARAM_COUNT ? "," : "", long(jkRaw(i, s.v[i])))
              : snprintf(out + k, size_t(cap - k), "%s", i > JK_PARAM_COUNT ? "," : "");
  }
  k += snprintf(out + k, size_t(cap - k), ";%u;%u;%lx%08lx", unsigned(s.ctl), unsigned(s.cells), (unsigned long)(s.can >> 32),
                (unsigned long)(s.can & 0xFFFFFFFFu));
  return k;
}

// JK write frame: AA 55 90 EB reg len value(LE 4) 0.. crc(sum of 0..18)
inline std::array<uint8_t, 20> jkWriteFrame(uint8_t reg, uint32_t value, uint8_t len = 4) {
  std::array<uint8_t, 20> f{};
  f[0] = 0xAA; f[1] = 0x55; f[2] = 0x90; f[3] = 0xEB;
  f[4] = reg;
  f[5] = len;
  f[6] = value; f[7] = value >> 8; f[8] = value >> 16; f[9] = value >> 24;
  uint8_t s = 0;
  for (int i = 0; i < 19; i++) s += f[i];
  f[19] = s;
  return f;
}
// the write for one batch item / one value
inline std::array<uint8_t, 20> jkWriteParam(int idx, int32_t raw, bool is32) {
  const JkParam &p = JK_PARAMS[idx];
  return jkWriteFrame(is32 ? p.reg32 : p.reg24, p.len == 1 ? uint32_t(raw) & 0xFF : uint32_t(raw), p.len);
}
inline std::array<uint8_t, 20> jkWriteSwitch(int k, bool on) {
  return jkWriteFrame(k < SW_COUNT ? JK_SW_REG[k] : JK_CTL[k - SW_COUNT].reg, on ? 1 : 0);
}

// ---- ANT: authenticate, then write a switch register (value 0) ----
inline uint16_t crc16(const uint8_t *p, size_t n) {
  uint16_t crc = 0xFFFF;
  while (n--) {
    crc ^= *p++;
    for (int i = 0; i < 8; i++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}
inline std::array<uint8_t, 22> antAuthFrame() {
  std::array<uint8_t, 22> f{0x7E, 0xA1, 0x23, 0x6A, 0x01, 0x0C, '1', '2', '3', '4',
                            '5', '6', '7', '8', '9', 'a', 'b', 'c'};
  uint16_t c = crc16(f.data() + 1, 17);
  f[18] = c; f[19] = c >> 8; f[20] = 0xAA; f[21] = 0x55;
  return f;
}
inline std::array<uint8_t, 10> antWriteFrame(uint16_t addr, uint8_t value) {
  std::array<uint8_t, 10> f{0x7E, 0xA1, 0x51, uint8_t(addr), uint8_t(addr >> 8), value};
  uint16_t c = crc16(f.data() + 1, 5);
  f[6] = c; f[7] = c >> 8; f[8] = 0xAA; f[9] = 0x55;
  return f;
}
// on / off registers: charge, discharge, balancer
static const uint16_t ANT_SW_ON[SW_COUNT] = {0x0006, 0x0003, 0x000D};
static const uint16_t ANT_SW_OFF[SW_COUNT] = {0x0004, 0x0001, 0x000E};

// ---- JBD: register 0xE1, bit0 charge / bit1 discharge, 1 = OFF ----
inline std::array<uint8_t, 9> jbdMosFrame(bool chargeOn, bool dischargeOn) {
  uint8_t v = (chargeOn ? 0 : 1) | (dischargeOn ? 0 : 2);
  std::array<uint8_t, 9> f{0xDD, 0x5A, 0xE1, 0x02, 0x00, v};
  uint16_t c = 0;
  for (int i = 2; i < 6; i++) c -= f[i];
  f[6] = c >> 8; f[7] = c; f[8] = 0x77;
  return f;
}

} // namespace bmsw
