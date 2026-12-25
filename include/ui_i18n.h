// BATTLAB Service UI — Thai / English string table.
// Used only by the service build (-DBATTLAB_SERVICE). Latin strings render with
// the built-in FreeSans fonts; Thai strings render with the bundled Kanit VLW
// fonts (ui_fonts.h). Keep both columns in sync, same order as enum I18n.
#pragma once

enum I18n {
  T_HOME, T_CELLS, T_TEST, T_UNLOCK, T_SETTINGS, T_INFO,
  T_TOTAL_V, T_CURRENT, T_CELL_DIFF, T_CAPACITY, T_MOS_TEMP, T_CHG_DIS,
  T_ON, T_OFF, T_CELL_LOW, T_TAP_HOWTO, T_AVG_LINE, T_MAX, T_MIN,
  T_LOAD_TEST, T_START, T_STOP, T_BEFORE, T_NOW, T_SAVE_RESULT, T_RETEST,
  T_RECOVER_TITLE, T_BT_CODE, T_PARAM_CODE, T_COPY, T_COPIED,
  T_RECOVER_HINT, T_SHOW_IN_JK, T_NO_CODE_YET,
  T_CONNECTED, T_NOT_CONNECTED, T_SCANNING, T_SELECT_BMS, T_WAITING,
  T_EDIT, T_READ_FIRST, T_WRITE, T_CONFIRM, T_CANCEL, T_WRITING, T_DONE,
  T_WARN_OVP, T_WARN_UVP, T_WARN_CAP, T_WARN_CHG_I, T_WARN_DIS_I, T_ALL_OK,
  T_LANG_BTN, T_BACK, T_BRIGHTNESS, T_LANGUAGE, T_RESTART,
  I18N_COUNT
};

// [0] = Thai, [1] = English
static const char *const I18N[I18N_COUNT][2] = {
  /* T_HOME        */ {"หน้าหลัก", "HOME"},
  /* T_CELLS       */ {"เซลล์", "CELLS"},
  /* T_TEST        */ {"เทสต์โหลด", "LOAD"},
  /* T_UNLOCK      */ {"กู้รหัส", "CODES"},
  /* T_SETTINGS    */ {"ตั้งค่า", "SETUP"},
  /* T_INFO        */ {"ข้อมูล", "INFO"},
  /* T_TOTAL_V     */ {"แรงดันรวม", "Total voltage"},
  /* T_CURRENT     */ {"กระแส", "Current"},
  /* T_CELL_DIFF   */ {"ต่างเซลล์", "Cell diff"},
  /* T_CAPACITY    */ {"ความจุ", "Capacity"},
  /* T_MOS_TEMP    */ {"อุณหภูมิ MOS", "MOS temp"},
  /* T_CHG_DIS     */ {"ชาร์จ / จ่าย", "Charge / Discharge"},
  /* T_ON          */ {"เปิด", "On"},
  /* T_OFF         */ {"ปิด", "Off"},
  /* T_CELL_LOW    */ {"เซลล์ %02d ไฟต่ำ", "Cell %02d low"},
  /* T_TAP_HOWTO   */ {"แตะเพื่อดูวิธีตรวจ", "Tap for how to check"},
  /* T_AVG_LINE    */ {"ค่าเฉลี่ย", "Average"},
  /* T_MAX         */ {"สูงสุด", "Max"},
  /* T_MIN         */ {"ต่ำสุด", "Min"},
  /* T_LOAD_TEST   */ {"ทดสอบโหลด", "Load test"},
  /* T_START       */ {"เริ่ม", "Start"},
  /* T_STOP        */ {"หยุด", "Stop"},
  /* T_BEFORE      */ {"ก่อน", "Before"},
  /* T_NOW         */ {"ตอนนี้", "Now"},
  /* T_SAVE_RESULT */ {"บันทึกผล", "Save result"},
  /* T_RETEST      */ {"เทสต์ใหม่", "Retest"},
  /* T_RECOVER_TITLE*/ {"กู้รหัส JK BMS", "Recover JK BMS codes"},
  /* T_BT_CODE     */ {"รหัสเชื่อมต่อบลูทูธ", "Bluetooth code"},
  /* T_PARAM_CODE  */ {"รหัสตั้งค่าพารามิเตอร์", "Parameter code"},
  /* T_COPY        */ {"คัดลอก", "Copy"},
  /* T_COPIED      */ {"คัดลอกแล้ว", "Copied"},
  /* T_RECOVER_HINT*/ {"อ่านจากข้อมูลที่ BMS เคยส่งให้เครื่องนี้เท่านั้น", "Read from data this BMS already sent this unit"},
  /* T_SHOW_IN_JK  */ {"ใช้ตั้งรหัสใหม่ในแอป JK", "Use to set a new code in the JK app"},
  /* T_NO_CODE_YET */ {"ยังไม่มีรหัส ต้องเชื่อมต่อ BMS ก่อน", "No code yet — connect the BMS first"},
  /* T_CONNECTED   */ {"เชื่อมต่ออยู่", "Connected"},
  /* T_NOT_CONNECTED*/ {"ยังไม่เชื่อมต่อ", "Not connected"},
  /* T_SCANNING    */ {"กำลังค้นหา", "Scanning"},
  /* T_SELECT_BMS  */ {"เลือก BMS", "Select BMS"},
  /* T_WAITING     */ {"รอข้อมูล BMS", "Waiting for BMS"},
  /* T_EDIT        */ {"แก้ไข", "Edit"},
  /* T_READ_FIRST  */ {"อ่านค่าเดิมแล้ว", "Current value read"},
  /* T_WRITE       */ {"เขียนค่า", "Write"},
  /* T_CONFIRM     */ {"ยืนยัน", "Confirm"},
  /* T_CANCEL      */ {"ยกเลิก", "Cancel"},
  /* T_WRITING     */ {"กำลังเขียน", "Writing"},
  /* T_DONE        */ {"เสร็จ", "Done"},
  /* T_WARN_OVP    */ {"แรงดันตัดสูง (OVP) ผิดช่วง", "OVP out of range"},
  /* T_WARN_UVP    */ {"แรงดันตัดต่ำ (UVP) ผิดช่วง", "UVP out of range"},
  /* T_WARN_CAP    */ {"ความจุไม่ตรงกับแพ็ก", "Capacity mismatch"},
  /* T_WARN_CHG_I  */ {"กระแสชาร์จเกินสเปก", "Charge current over spec"},
  /* T_WARN_DIS_I  */ {"กระแสจ่ายเกินสเปก", "Discharge current over spec"},
  /* T_ALL_OK      */ {"ค่าพารามิเตอร์ปกติ", "Parameters OK"},
  /* T_LANG_BTN    */ {"EN", "ไทย"},
  /* T_BACK        */ {"กลับ", "Back"},
  /* T_BRIGHTNESS  */ {"ความสว่าง", "Brightness"},
  /* T_LANGUAGE    */ {"ภาษา", "Language"},
  /* T_RESTART     */ {"รีสตาร์ท", "Restart"},
};

// set by the display: 0 = Thai (default), 1 = English
static int uiLang = 0;
static inline const char *L(I18n k) { return I18N[k][uiLang & 1]; }
