#pragma once
#include "Arduino.h"
#define WL_CONNECTED 3
enum wifi_mode_t { WIFI_OFF, WIFI_STA, WIFI_AP, WIFI_AP_STA };
#define WIFI_POWER_19_5dBm 78
#define WIFI_AUTH_OPEN 0
#define WIFI_SCAN_RUNNING (-1)
#define WIFI_SCAN_FAILED (-2)
struct IPAddress { String toString() const { return "192.168.1.64"; } };
struct WiFiT {
  int st = WL_CONNECTED, nets = 5;
  int status() { return st; } void persistent(bool) {} void mode(int) {} wifi_mode_t getMode() { return WIFI_STA; } void setAutoReconnect(bool) {} void begin(const char *, const char *) {}
  void setTxPower(int) {} void disconnect(bool) {} int scanNetworks(bool, bool) { return nets; } int scanComplete() { return nets; } void scanDelete() {}
  String SSID(int i) { static const char *N[5] = {"MyHome_5G", "MyHome_2.4G", "ร้านแบต BattLab", "Office", "Neighbor"}; return N[i]; }
  int RSSI(int i = 0) { return -48 - i * 8; } int encryptionType(int i) { return i == 3 ? 0 : 3; } IPAddress localIP() { return {}; }
};
extern WiFiT WiFi;
struct WiFiClientSecure { void setCACertBundle(const uint8_t *) {} void setTimeout(int) {} void stop() {} int lastError(char *, size_t) { return 0; } };
struct HTTPClient { void setReuse(bool) {} bool begin(WiFiClientSecure &, const String &) { return false; } void addHeader(const char *, const String &) {} int POST(const String &) { return -1; } int GET() { return -1; } String getString() { return ""; } void end() {} };
#define HTTPC_STRICT_FOLLOW_REDIRECTS 1
enum t_httpUpdate_return { HTTP_UPDATE_FAILED, HTTP_UPDATE_OK };
struct HttpUpT { void rebootOnUpdate(bool) {} void setFollowRedirects(int) {} void onProgress(std::function<void(int, int)>) {} t_httpUpdate_return update(WiFiClientSecure &, const String &) { return HTTP_UPDATE_FAILED; } String getLastErrorString() { return "x"; } };
extern HttpUpT httpUpdate;
struct Preferences {
  bool begin(const char *, bool) { return true; } void end() {}
  uint8_t getUChar(const char *, uint8_t d) { return d; } bool getBool(const char *, bool d) { return d; } String getString(const char *k, const char *d) { return !strcmp(k, "pair") ? "Q7MX-4KTD" : !strcmp(k, "ssid") ? "MyHome_5G" : d; }
  size_t getBytes(const char *, void *, size_t n) { return n; } void putBytes(const char *, const void *, size_t) {} void putUChar(const char *, uint8_t) {} void putBool(const char *, bool) {} void putString(const char *, const String &) {}
};
enum esp_reset_reason_t { ESP_RST_POWERON, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_WDT };
inline esp_reset_reason_t esp_reset_reason() { return ESP_RST_POWERON; }
struct esp_partition_t {}; struct esp_app_desc_t {};
#define ESP_OK 0
inline const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *) { return nullptr; }
inline int esp_ota_get_partition_description(const esp_partition_t *, esp_app_desc_t *) { return 1; }
inline int esp_ota_set_boot_partition(const esp_partition_t *) { return 1; }
