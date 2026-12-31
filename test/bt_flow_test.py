# Runs the real search / match / write code of src/main.cpp on a PC against a made-up room:
# 6 JK packs on RS485, 70 other Bluetooth devices, packs that refuse the first connections.
import re, subprocess, sys
from pathlib import Path
R = Path(__file__).resolve().parents[1]
s = (R / 'src/main.cpp').read_text(encoding='utf-8')
def cut(a, b):
    i = s.index(a); return s[i:s.index(b, i)]
glob = cut('struct BtLink {', 'struct PackJob')
glob += cut('struct PackJob', '#endif')
body = cut('  auto setBtm = [&]', '#endif\n  for (;;) {')
serial = cut('static void serialOf(', '#endif')
H = r'''
#include "../include/bt_match.h"
#include "../include/bms_params.h"
#include <array>
#include <cassert>
#include <functional>
#include <map>
#include <string>
#include <vector>
#undef NDEBUG
#include <cassert>
#include <functional>
static std::function<void()> tick; static uint32_t T = 1000000; uint32_t millis() { return T; } void delay(int n) { T += n; } void vTaskDelay(int n) { T += n; if (tick) tick(); } int pdMS_TO_TICKS(int n) { return n; }
struct String { std::string v; String(const char *c = "") : v(c) {} String(std::string c) : v(c) {} String(int n) : v(std::to_string(n)) {} String(unsigned n) : v(std::to_string(n)) {} String(float f, int d) { char b[32]; snprintf(b, 32, "%.*f", d, f); v = b; }
  size_t length() const { return v.size(); } const char *c_str() const { return v.c_str(); } void reserve(int) {} };
template <class X> String operator+(const String &a, const X &b) { return String(a.v + String(b).v); }
template <class X> String &operator+=(String &a, const X &b) { a.v += String(b).v; return a; }
typedef int SemaphoreHandle_t; int depth = 0; int xSemaphoreCreateMutex() { return 0; } const int portMAX_DELAY = 0;
void xSemaphoreTake(int, int) { assert(!depth); depth++; } void xSemaphoreGive(int) { depth--; }
int gd = 0; struct Guard { Guard() { assert(!gd); gd++; } ~Guard() { gd--; } };
struct NimBLEUUID { uint16_t u; NimBLEUUID(uint16_t x) : u(x) {} };
struct NimBLEAddress { std::string m; std::string toString() const { return m; } };
struct NimBLEAdvertisedDevice { std::string mac, name; uint8_t type, adv; int rssi; bool svc;
  bool haveServiceUUID() { return svc; } bool isAdvertisingService(NimBLEUUID u) { return svc && u.u == 0xffe0; } NimBLEAddress getAddress() { return {mac}; } std::string getName() { return name; } uint8_t getAdvType() { return adv; } uint8_t getAddressType() { return type; } int getRSSI() { return rssi; } };
struct NimBLEAdvertisedDeviceCallbacks { virtual void onResult(NimBLEAdvertisedDevice *) {} virtual ~NimBLEAdvertisedDeviceCallbacks() {} };
static std::vector<NimBLEAdvertisedDevice> air; static int scans = 0, lateFrom = 0;
struct Scan { NimBLEAdvertisedDeviceCallbacks *cb = nullptr; int mr = 24; void setAdvertisedDeviceCallbacks(NimBLEAdvertisedDeviceCallbacks *c, bool) { cb = c; } void setMaxResults(int n) { mr = n; } void clearResults() {} void start(int s, bool) { scans++; T += s * 1000; assert(cb && mr == 0); for (auto &d : air) cb->onResult(&d); } } scanObj, *scan = &scanObj;
struct Client { int to = 8; void setConnectTimeout(int n) { to = n; } void disconnect() {} bool isConnected() { return true; } } clientObj, *client = &clientObj;
static bool otaBusy = false, bleOtaBusy = false; typedef int QueueHandle_t; static int queue = 0; void xQueueReset(int) {}
static int saves = 0; static void btSave() { saves++; }
namespace bmsw { struct JkSettings { float v[JK_PARAM_COUNT]{}; bool sw[SW_COUNT]{}; bool valid = false; }; }
struct Sh { struct Pack { jk::Sample s; uint32_t stamp = 0; bmsw::JkSettings js; uint32_t setStamp = 0; char serial[12] = {0}; } packs[16]; String lastWrite; } shared;
'''
print('assembling')
P = (R / 'include/bms_params.h').read_text(encoding='utf-8')
hasSettings = 'struct JkSettings' in P
if hasSettings: H = re.sub(r'namespace bmsw \{ struct JkSettings.*\n', '', H)
MAIN = r'''
struct Dev { jk::Sample s; char serial[12]; int refuse; bool jk; };
static std::map<std::string, Dev> room; static std::string now_; static int conns = 0, wrote = 0; static std::string wroteTo;
struct NimBLERemoteCharacteristic { void writeValue(const uint8_t *, size_t, bool) { wrote++; wroteTo = now_; } bool canWriteNoResponse() { return true; } } chr;
static void put(uint8_t *b, unsigned i, uint32_t n, unsigned len = 4) { while (len--) { b[i++] = n; n >>= 8; } }
static void cellsOf(const jk::Sample &s, uint8_t *b) { memset(b, 0, 300); b[0] = 0x55; b[1] = 0xAA; b[2] = 0xEB; b[3] = 0x90; b[4] = 2; float t = 0; for (int i = 0; i < 16; i++) { put(b, 6 + 2 * i, uint32_t(s.cells[i] * 1000 + .5f), 2); t += s.cells[i]; } put(b, 70, 0xFFFF); put(b, 150, uint32_t(t * 1000)); b[173] = uint8_t(s.soc); put(b, 174, uint32_t(s.capacity * 1000)); put(b, 178, uint32_t(s.full * 1000)); put(b, 182, s.cycles); put(b, 194, s.runtime + (T - 1000000) / 1000); b[299] = jk::sum(b, 299); }
int main() {
  static uint8_t pjBuf[300], pjBuf2[300]; int pjWhy = 0; uint8_t lastCmd = 0;
  auto pjConnect = [&](const char *mac, uint8_t, NimBLERemoteCharacteristic *&w) -> bool { conns++; now_ = mac; auto it = room.find(mac); if (it == room.end() || it->second.refuse-- > 0) { pjWhy = 1; T += client->to * 1000; return false; } T += 1200; if (!it->second.jk) { pjWhy = 2; return false; } pjWhy = 0; w = &chr; return true; };
  auto pjSend = [&](NimBLERemoteCharacteristic *, uint8_t c) { lastCmd = c; };
  auto pjWait = [&](jk::Parser &, uint8_t want, uint32_t ms, uint8_t *out) -> bool { auto &d = room[now_]; if (want == 3 && lastCmd == 0x97) { memset(out, 0, 300); memcpy(out + 86, d.serial, 11); T += 300; return true; } if (want == 2 && lastCmd == 0x96) { cellsOf(d.s, out); T += 700; return true; } T += ms; return false; };
#include "/tmp/bt_body.inc"
  int A[6] = {1, 2, 3, 4, 5, 15}; float F[6] = {330, 330, 320, 280, 280, 330}, Q[6] = {326.7f, 326.7f, 254.6f, 263.3f, 216.4f, 323.5f}; int C[6] = {52, 24, 79, 0, 73, 49}, S[6] = {99, 99, 80, 94, 77, 98}; uint32_t RT[6] = {10057018, 5057018, 10053600, 757018, 9057018, 9957018};
  const char *NM[6] = {"41112491676-01", "solar two", "41112491676-03", "41112491676-04", "", "JK_PB2A16S20P"};
  char m[18];
  auto fresh = [&]() { for (int i = 0; i < 6; i++) { auto &p = shared.packs[A[i]]; p.s = jk::Sample(); p.s.count = 16; p.s.full = F[i]; p.s.capacity = Q[i]; p.s.cycles = C[i]; p.s.soc = S[i]; p.s.runtime = RT[i] + (T - 1000000) / 1000; for (int k = 0; k < 16; k++) p.s.cells[k] = 3.365f + i * .002f + (k % 5) * .001f; p.stamp = T; } };
  for (int i = 0; i < 70; i++) { int k = i % 7; snprintf(m, 18, "%02x:%02x:%02x:11:22:%02x", k < 4 ? 0x40 + i % 60 : k == 4 ? 0xD0 : 0x10, i, i * 3 % 256, i); air.push_back({m, k == 5 ? "TV|x" : k == 1 ? "Buds" : "", uint8_t(k < 5), uint8_t(k == 6 ? 3 : 0), -50 - i % 40, false}); room[m] = {jk::Sample(), {0}, 0, false}; }
  fresh();
  for (int i = 0; i < 6; i++) { snprintf(m, 18, "98:da:20:07:79:%02x", 0xf0 + i); air.push_back({m, NM[i], 0, 0, -60 - i * 6, false}); Dev d; d.s = shared.packs[A[i]].s; d.s.runtime = RT[i]; snprintf(d.serial, 12, "SN%d", i); d.refuse = i % 3; d.jk = true; room[m] = d; }
  // a customer's JK on the bench next door: must not be taken
  { Dev d = room["98:da:20:07:79:f3"]; d.s.cycles = 11; d.refuse = 0; room["c8:47:80:00:00:01"] = d; air.push_back({"c8:47:80:00:00:01", "41112491676-04", 0, 0, -45, false}); }
  // RS485 keeps running while Bluetooth works
  tick = fresh; setvbuf(stdout, nullptr, _IONBF, 0);
  uint32_t t0 = T; fresh(); runMatch();
  printf("%s in %u s, %d connections, %d scans\n%s\n", btmStatus.c_str(), (T - t0) / 1000, conns, scans, btListText().c_str());
  for (int i = 0; i < 6; i++) { snprintf(m, 18, "98:da:20:07:79:%02x", 0xf0 + i); assert(!strcmp(btMap[A[i]].mac, m)); }
  assert(btmStatus.v == "done:77:7:6:6"); assert(client->to == 8 && scan->mr == 24);
  // writing goes to the right pack ...
  auto job = [&](uint8_t a) { fresh(); pjQ[0] = {a, true, 0, 0, true, 1}; pjN = 1; pwLog[0].id = 1; wrote = 0; packJobs(); };
  job(3); assert(wrote >= 1 && wroteTo == "98:da:20:07:79:f2");
  // ... and is refused when the Bluetooth link belongs to another pack
  strcpy(btMap[3].mac, "98:da:20:07:79:f0"); job(3); assert(wrote == 0 && pwLog[0].st == 3 && pwLog[0].what.v.find("another pack") != std::string::npos);
  // clear one pack, then only that one is looked for
  btClearOne = 3; btClearWanted = true; packJobs(); assert(!btMap[3].mac[0] && btMap[1].mac[0] && btClearOne == -1);
  conns = 0; fresh(); btMatchWanted = true; packJobs(); printf("%s, %d connections\n", btmStatus.c_str(), conns); assert(!strcmp(btMap[3].mac, "98:da:20:07:79:f2") && btmStatus.v.find(":6:6") != std::string::npos);
  // picked by hand: wrong one refused, right one kept, phone refused, unknown address reported
  auto set = [&](uint8_t a, const char *mac) { fresh(); btSetPack = a; btSetMac = mac; btSetWanted = true; packJobs(); return btmStatus.v; };
  assert(set(2, "98:da:20:07:79:f0") == "set:bad:2"); assert(set(2, "98:da:20:07:79:f1") == "set:ok:2"); assert(set(7, "98:da:20:07:79:f1") == "set:nodata:7"); assert(set(2, "00:00:00:00:00:09") == "set:nobt:2");
  // everything matched: a new search checks all of them again
  conns = 0; fresh(); btMatchWanted = true; packJobs(); printf("recheck %s, %d connections\n", btmStatus.c_str(), conns); assert(conns >= 6 && btmStatus.v.find(":6:6") != std::string::npos);
  // a pack out of reach: the others are matched, the search ends by itself
  btClearOne = -1; btClearWanted = true; packJobs(); room["98:da:20:07:79:f4"].refuse = 999; t0 = T; fresh(); btMatchWanted = true; packJobs(); printf("%s in %u s\n", btmStatus.c_str(), (T - t0) / 1000); assert(btmStatus.v.find(":5:6") != std::string::npos && T - t0 < 270000);
  puts("bt_flow OK");
}
'''
Path('/tmp/bt_body.inc').write_text(body, encoding='utf-8')
src = H + 'struct NimBLERemoteCharacteristic;\n' + glob + 'static void pwSet(uint32_t id, uint8_t a, const String &what, uint8_t st) { (void)a; for (auto &e : pwLog) if (e.id == id) { e.st = st; if (what.length()) e.what = what; } }\n' + serial + MAIN
Path('/tmp/bt_flow.cpp').write_text(src.replace('"../include/', f'"{R}/include/'), encoding='utf-8')
subprocess.run(['g++', '-std=c++17', '-fsanitize=address,undefined', '-g', '-o', '/tmp/bt_flow', '/tmp/bt_flow.cpp'], check=True)
subprocess.run(['/tmp/bt_flow'], check=True)
