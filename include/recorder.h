#pragma once
// BATTLAB Session Recorder (ESP32-S3 standalone): START/STOP sessions, history in flash,
// web UI, captive portal. Built only for the esp32-s3-rec environment (-DBATTLAB_RECORDER).
#include <Arduino.h>
#include <WebServer.h>
#include "jk_protocol.h"

namespace recorder {
struct Live {
  bool linked = false, have = false;
  uint32_t ageMs = 0;      // age of the newest BMS frame
  jk::Sample s;
  int rssi = 0;
  char model[40] = {0};
  char board[32] = {0};    // hotspot / Bluetooth name
  char fw[32] = {0};
};
typedef void (*SnapFn)(Live &);
// call once after the web routes are registered (before web.begin())
void begin(WebServer &web, SnapFn snap, bool (*guard)());
// call from loop() as often as possible
void tick();
// hotspot name / password (NVS "battlab-rec"); empty password = open network
String apSsid();
String apPass();
extern volatile uint8_t ledState; // 0 idle, 1 recording
}
