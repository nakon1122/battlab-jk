// Suspicious-setting checks for the service tool. Pure logic, tested natively
// (test/svc_test.cpp). Limits are typical cell-datasheet values: a hint for the
// technician, never a block - the hard write limits stay in bms_params.h.
#pragma once
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "bms_params.h"
#include "bms_settings.h"

namespace svc {
struct Param {
  const char *th = "", *en = "", *unit = "";
  float cur = 0, step = 1, min = 0, max = 0;
  int dec = 0;
  bool have = false;
};
struct Issue {
  int idx;   // parameter the note belongs to
  bool bad;  // true = danger, false = worth a look
  std::string th, en;
};
static const char *const JK_TH[bmsw::JK_PARAM_COUNT] = {
    "ตัดไฟเกิน (OVP)", "คืนค่าไฟเกิน", "ตัดไฟต่ำ (UVP)", "คืนค่าไฟต่ำ", "ปิดเครื่องที่แรงดัน",
    "เริ่มบาลานซ์ที่", "ต่างเซลล์ที่เริ่มบาลานซ์", "กระแสบาลานซ์สูงสุด", "กระแสชาร์จสูงสุด", "กระแสจ่ายสูงสุด",
    "ร้อนตัดชาร์จ", "ร้อนตัดจ่าย", "เย็นตัดชาร์จ", "MOS ร้อนตัด", "ความจุ"};

inline void loadParams(std::vector<Param> &out, uint8_t fam, const bmsw::JkSettings &jk, bool jkFresh,
                       const float *pv, uint64_t have) {
  out.clear();
  if (fam == 1) {
    if (!jkFresh || !jk.valid) return;
    for (int i = 0; i < bmsw::JK_PARAM_COUNT; i++) {
      const auto &p = bmsw::JK_PARAMS[i];
      Param r; r.th = JK_TH[i]; r.en = p.name; r.unit = p.unit; r.cur = jk.v[i];
      r.step = p.step; r.min = p.min; r.max = p.max; r.dec = p.decimals; r.have = true;
      out.push_back(r);
    }
  } else if (fam == 2 || fam == 3) {
    int n; const bset::Def *t = bset::table(fam, n);
    if (!have) return;
    for (int i = 0; i < n; i++) {
      Param r; r.th = r.en = t[i].name; r.unit = t[i].unit; r.cur = pv[i];
      r.step = t[i].step; r.min = t[i].min; r.max = t[i].max; r.dec = t[i].dec; r.have = have >> i & 1;
      out.push_back(r);
    }
  }
}

enum { K_OVP, K_UVP, K_BAL, K_CHG, K_DSG, K_COTP, K_DOTP, K_CUTP, K_CAP, K_N };
static const int8_t KEY[5][K_N] = {{-1, -1, -1, -1, -1, -1, -1, -1, -1},
                                   {0, 2, 6, 8, 9, 10, 11, 12, 14},      // JK
                                   {0, 4, 40, 24, 26, -1, -1, -1, 46},   // ANT
                                   {0, 2, 19, 8, 9, 10, 14, 12, 20},     // JBD
                                   {-1, -1, -1, -1, -1, -1, -1, -1, -1}};

// avgCell / soc from the live sample (avgCell 0 = unknown)
inline std::vector<Issue> checkParams(const std::vector<Param> &p, uint8_t fam, float avgCell, float soc) {
  std::vector<Issue> r;
  if (fam < 1 || fam > 3 || p.empty()) return r;
  auto id = [&](int k) { int i = KEY[fam][k]; return i >= 0 && i < (int)p.size() && p[i].have ? i : -1; };
  auto add = [&](int k, bool bad, const std::string &th, const std::string &en) { r.push_back({id(k), bad, th, en}); };
  const float e = .0005f;
  int o = id(K_OVP);
  if (o >= 0) {
    float ovp = p[o].cur;
    bool lfp = ovp >= 3.0f && ovp <= 3.75f, nmc = ovp >= 4.0f;
    if (lfp && ovp > 3.65f + e) add(K_OVP, false, "OVP สูงกว่าปกติของ LFP (3.65 V)", "OVP above usual LFP 3.65 V");
    if (nmc && ovp > 4.25f + e) add(K_OVP, true, "OVP สูงเกินสำหรับ NMC (4.25 V)", "OVP too high for NMC (4.25 V)");
    if (ovp > 3.75f && ovp < 4.0f) add(K_OVP, true, "OVP ไม่ตรงทั้ง LFP และ NMC", "OVP fits neither LFP nor NMC");
    if (nmc && soc >= 50 && avgCell > 3.1f && avgCell < 3.45f)
      add(K_OVP, true, "เซลล์เหมือน LFP แต่ OVP เป็นของ NMC", "Cells look LFP but OVP is NMC");
    if (lfp && avgCell > 3.70f) add(K_OVP, false, "เซลล์เหมือน NMC แต่ OVP เป็นของ LFP", "Cells look NMC but OVP is LFP");
    int u = id(K_UVP);
    if (u >= 0) {
      float uvp = p[u].cur;
      if (lfp && uvp < 2.5f - e) add(K_UVP, true, "UVP ต่ำเกินสำหรับ LFP (2.50 V)", "UVP too low for LFP (2.50 V)");
      if (lfp && uvp > 3.1f + e) add(K_UVP, false, "UVP สูงสำหรับ LFP ใช้ไฟได้ไม่เต็ม", "UVP high for LFP, less usable");
      if (nmc && uvp < 2.7f - e) add(K_UVP, true, "UVP ต่ำเกินสำหรับ NMC (2.70 V)", "UVP too low for NMC (2.70 V)");
    }
  }
  int c = id(K_CAP);
  float cap = c >= 0 ? p[c].cur : 0;
  int i = id(K_CHG);
  if (cap > 0 && i >= 0 && p[i].cur > cap * 1.0f + .5f)
    add(K_CHG, false, "กระแสชาร์จเกิน 1C ของความจุที่ตั้ง", "Charge current over 1C of set capacity");
  i = id(K_DSG);
  if (cap > 0 && i >= 0 && p[i].cur > cap * 3.0f + .5f)
    add(K_DSG, false, "กระแสจ่ายเกิน 3C ของความจุที่ตั้ง", "Discharge over 3C of set capacity");
  i = id(K_BAL);
  if (i >= 0 && p[i].cur > .030f + e) add(K_BAL, false, "เริ่มบาลานซ์ช้า (เกิน 30 mV)", "Balancer starts late (over 30 mV)");
  i = id(K_COTP);
  if (i >= 0 && p[i].cur > 60.5f) add(K_COTP, true, "ตัดชาร์จร้อนช้าไป (เกิน 60 °C)", "Charge cut-off over 60 °C");
  i = id(K_DOTP);
  if (i >= 0 && p[i].cur > 70.5f) add(K_DOTP, true, "ตัดจ่ายร้อนช้าไป (เกิน 70 °C)", "Discharge cut-off over 70 °C");
  i = id(K_CUTP);
  if (i >= 0 && p[i].cur < -.5f) add(K_CUTP, true, "ยอมให้ชาร์จตอนต่ำกว่า 0 °C", "Charging allowed below 0 °C");
  return r;
}
} // namespace svc
