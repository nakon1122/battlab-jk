// PC stand-ins for the Arduino core: just enough to run src/viewer/viewer.cpp and draw its pages (tools/sim/run.sh)
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>
#include <functional>
#include <algorithm>
class String {
  std::string s;
public:
  String() {}
  String(const char *c) : s(c ? c : "") {}
  String(const char *c, unsigned n) : s(c, n) {}
  String(const std::string &x) : s(x) {}
  explicit String(char c) : s(1, c) {}
  explicit String(int v) : s(std::to_string(v)) {}
  explicit String(unsigned v) : s(std::to_string(v)) {}
  explicit String(long v) : s(std::to_string(v)) {}
  explicit String(unsigned long v) : s(std::to_string(v)) {}
  explicit String(unsigned char v) : s(std::to_string(int(v))) {}
  explicit String(float v, int d = 2) { char b[40]; snprintf(b, sizeof b, "%.*f", d, v); s = b; }
  const char *c_str() const { return s.c_str(); }
  size_t length() const { return s.size(); }
  bool reserve(unsigned) { return true; }
  bool concat(const char *c) { s += c; return true; }
  bool concat(const char *c, unsigned n) { s.append(c, n); return true; }
  bool concat(char c) { s += c; return true; }
  bool concat(const String &c) { s += c.s; return true; }
  template <class T> String &operator+=(const T &v) { s += String(v).s; return *this; }
  String &operator+=(const String &v) { s += v.s; return *this; }
  String &operator+=(const char *v) { s += v; return *this; }
  String &operator=(const char *c) { s = c ? c : ""; return *this; }
  char operator[](unsigned i) const { return i < s.size() ? s[i] : 0; }
  char &operator[](unsigned i) { return s[i]; }
  bool operator==(const String &o) const { return s == o.s; }
  bool operator==(const char *o) const { return s == o; }
  bool operator!=(const String &o) const { return s != o.s; }
  bool operator!=(const char *o) const { return s != o; }
  bool operator<(const String &o) const { return s < o.s; }
  bool startsWith(const String &p) const { return s.rfind(p.s, 0) == 0; }
  bool endsWith(const String &p) const { return s.size() >= p.s.size() && s.compare(s.size() - p.s.size(), p.s.size(), p.s) == 0; }
  bool equalsIgnoreCase(const String &o) const { return !strcasecmp(c_str(), o.c_str()); }
  int indexOf(char c, unsigned f = 0) const { auto p = s.find(c, f); return p == std::string::npos ? -1 : int(p); }
  int indexOf(const String &c, unsigned f = 0) const { auto p = s.find(c.s, f); return p == std::string::npos ? -1 : int(p); }
  String substring(unsigned a) const { return a < s.size() ? String(s.substr(a)) : String(); }
  String substring(unsigned a, unsigned b) const { return a < s.size() && b > a ? String(s.substr(a, b - a)) : String(); }
  void remove(unsigned i) { if (i < s.size()) s.erase(i); }
  void remove(unsigned i, unsigned n) { if (i < s.size()) s.erase(i, n); }
};
struct StringSumHelper : String { using String::String; };
inline String operator+(const String &a, const String &b) { String r(a); r += b; return r; }
inline String operator+(const String &a, const char *b) { String r(a); r += b; return r; }
inline String operator+(const char *a, const String &b) { String r(a); r += b; return r; }
template <class T, class = typename std::enable_if<std::is_arithmetic<T>::value>::type> inline String operator+(const String &a, T b) { String r(a); r += String(b); return r; }
struct SerialT { void begin(int) {} int available() { return 0; } int read() { return -1; } size_t write(const uint8_t *, size_t n) { return n; } size_t write(char) { return 1; } void flush() {} template <class... A> void printf(A...) {} };
extern SerialT Serial;
struct EspT { uint64_t getEfuseMac() { return 0x563412C4847Cull; } uint32_t getFreeHeap() { return 151 * 1024; } void restart() {} };
extern EspT ESP;
unsigned long millis();
void delay(unsigned long);
uint32_t esp_random();
inline void configTime(long, int, const char *, const char *) {}
inline void ledcSetup(int, int, int) {}
inline void ledcAttachPin(int, int) {}
inline void ledcWriteTone(int, int) {}
typedef void *SemaphoreHandle_t;
#define portMAX_DELAY 0
#define pdMS_TO_TICKS(x) (x)
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return nullptr; }
#define pdTRUE 1
inline int xSemaphoreTake(SemaphoreHandle_t, int) { return pdTRUE; }
inline void xSemaphoreGive(SemaphoreHandle_t) {}
void vTaskDelay(int ms);
inline void xTaskCreatePinnedToCore(void (*)(void *), const char *, int, void *, int, void *, int) {}
