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
glob += cut('enum BsState', 'static volatile bool linkRs485')
bsend = cut('static void bsEnd(uint8_t st) {', 'static const char *bmsBatch')
body = cut('  static uint8_t pjBuf[300];', '#endif\n  for (;;) {')
serial = cut('static void serialOf(', '#endif')
H = r'''
#include "../include/bt_match.h"
#include "../include/bms_params.h"
#include "../include/ble_channels.h"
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
struct NimBLEUUID { uint16_t u; NimBLEUUID(uint16_t x) : u(x) {} bool operator==(const NimBLEUUID &o) const { return u == o.u; } };
struct NimBLEAddrR { std::string m; std::string toString() const { return m; } };
struct NimBLEAdvertisedDevice { std::string mac, name; uint8_t type, adv; int rssi; bool svc;
  bool haveServiceUUID() { return svc; } bool isAdvertisingService(NimBLEUUID u) { return svc && u.u == 0xffe0; } NimBLEAddrR getAddress() { return {mac}; } std::string getName() { return name; } uint8_t getAdvType() { return adv; } uint8_t getAddressType() { return type; } int getRSSI() { return rssi; } };
struct NimBLEAdvertisedDeviceCallbacks { virtual void onResult(NimBLEAdvertisedDevice *) {} virtual ~NimBLEAdvertisedDeviceCallbacks() {} };
static std::vector<NimBLEAdvertisedDevice> air; static int scans = 0, lateFrom = 0;
struct Scan { NimBLEAdvertisedDeviceCallbacks *cb = nullptr; int mr = 24; void setAdvertisedDeviceCallbacks(NimBLEAdvertisedDeviceCallbacks *c, bool) { cb = c; } void setMaxResults(int n) { mr = n; } void clearResults() {} void start(int s, bool) { scans++; T += s * 1000; assert(cb && mr == 0); for (auto &d : air) cb->onResult(&d); } } scanObj, *scan = &scanObj;
struct Chunk { uint16_t n; uint8_t data[512]; }; static std::vector<Chunk> q_; static uint32_t notifyBytes = 0; enum { pdTRUE = 1 };
int xQueueReceive(int, Chunk *c, int ms) { if (q_.empty()) { T += ms; return 0; } *c = q_.front(); q_.erase(q_.begin()); T += 5; notifyBytes += c->n; return 1; }
typedef int NotifyFn; static int notify = 0;
struct NimBLERemoteCharacteristic { int id; bool wn, wr, nt; NimBLEUUID getUUID() { return uint16_t(0xffe1); } bool canWriteNoResponse() { return wn; } bool canWrite() { return wr; } bool canNotify() { return nt; } bool subscribe(bool, int, bool) { return true; } void writeValue(const uint8_t *, size_t, bool); };
struct NimBLERemoteService { std::vector<NimBLERemoteCharacteristic *> v; std::vector<NimBLERemoteCharacteristic *> *getCharacteristics(bool) { return &v; } } theService;
struct NimBLEAddr2 { std::string m; };
#define NimBLEAddress(m, t) NimBLEAddr2{m}
struct Client { int to = 8; bool up = false; void setConnectTimeout(int n) { to = n; } void disconnect() { up = false; q_.clear(); } bool isConnected() { return up; } bool connect(NimBLEAddr2); NimBLERemoteService *getService(NimBLEUUID); } clientObj, *client = &clientObj;
static bool otaBusy = false, bleOtaBusy = false; typedef int QueueHandle_t; static int queue = 0; void xQueueReset(int) { q_.clear(); }
static int saves = 0; static void btSave() { saves++; } static void btCanSave() { saves++; }
namespace bmsw { struct JkSettings { float v[JK_PARAM_COUNT]{}; bool sw[SW_COUNT]{}; bool valid = false; }; }
struct Sh { struct Pack { jk::Sample s; uint32_t stamp = 0; bmsw::JkSettings js; uint32_t setStamp = 0; char serial[12] = {0}; } packs[16]; String lastWrite; uint8_t busMode = 1; } shared;
'''
print('assembling')
P = (R / 'include/bms_params.h').read_text(encoding='utf-8')
hasSettings = 'struct JkSettings' in P
if hasSettings: H = re.sub(r'namespace bmsw \{ struct JkSettings.*\n', '', H)
MAIN = r'''
// how a module behaves: mute = ms after connecting in which it ignores everything; type 0 answers any write, 1 only write commands, 2 only write requests
struct Dev { jk::Sample s; char serial[12]; int refuse; bool jk; int mute = 0, type = 0; bool split = false; bool sw = true; std::vector<uint8_t> f, info; int deaf = 0; };
static std::map<std::string, Dev> room; static std::string now_; static int conns = 0, wrote = 0; static std::string wroteTo; static uint32_t upAt = 0;
static void put(uint8_t *b, unsigned i, uint32_t n, unsigned len = 4) { while (len--) { b[i++] = n; n >>= 8; } }
static void cellsOf(const jk::Sample &s, uint8_t *b) { memset(b, 0, 300); b[0] = 0x55; b[1] = 0xAA; b[2] = 0xEB; b[3] = 0x90; b[4] = 2; float t = 0; for (int i = 0; i < 16; i++) { put(b, 6 + 2 * i, uint32_t(s.cells[i] * 1000 + .5f), 2); t += s.cells[i]; } put(b, 70, 0xFFFF); put(b, 150, uint32_t(t * 1000)); b[173] = uint8_t(s.soc); put(b, 174, uint32_t(s.capacity * 1000)); put(b, 178, uint32_t(s.full * 1000)); put(b, 182, s.cycles); put(b, 194, s.runtime + (T - 1000000) / 1000); b[299] = jk::sum(b, 299); }
static NimBLERemoteCharacteristic both{0, true, true, true}, txOnly{1, true, true, false}, rxOnly{2, false, false, true};
bool Client::connect(NimBLEAddr2 a) { conns++; now_ = a.m; auto it = room.find(now_); if (it == room.end() || it->second.refuse-- > 0) { T += to * 1000; return false; } T += 1200; up = true; upAt = T; return true; }
NimBLERemoteService *Client::getService(NimBLEUUID) { auto &d = room[now_]; if (!d.jk) return nullptr; if (d.split) theService.v = {&rxOnly, &txOnly}; else theService.v = {&both}; return &theService; }
static void push(const uint8_t *b) { for (int i = 0; i < 300; i += 128) { Chunk c; c.n = uint16_t(std::min(128, 300 - i)); memcpy(c.data, b + i, c.n); q_.push_back(c); } }
void NimBLERemoteCharacteristic::writeValue(const uint8_t *p, size_t n, bool resp) {
  assert(n == 20 && (resp ? wr : wn)); auto &d = room[now_]; T += resp ? 60 : 5;
  if (T - upAt < uint32_t(d.mute) || (d.type == 1 && resp) || (d.type == 2 && !resp)) return;
  uint8_t b[300]; memset(b, 0, 300); b[0] = 0x55; b[1] = 0xAA; b[2] = 0xEB; b[3] = 0x90;
  if (p[4] == 0x97) { if (d.info.size()) memcpy(b, d.info.data(), 300); b[4] = 3; memcpy(b + 86, d.serial, 11); b[299] = jk::sum(b, 299); push(b); }
  else if (p[4] == 0x96) { b[4] = 1; for (int i = 0; i < 40; i++) put(b, 6 + 4 * i, 3400); put(b, 118, 1); put(b, 122, d.sw); put(b, 126, 1); put(b, 114, 16); if (d.f.size()) memcpy(b, d.f.data(), 300); b[299] = jk::sum(b, 299); push(b); cellsOf(d.s, b); push(b); }
  else {
    wrote++; wroteTo = now_;
    if (d.f.size() && p[4] != d.deaf) // a BMS that takes the value (d.deaf: register it ignores)
      for (int i = 0; i < bmsw::JK_ALL_COUNT; i++) {
        const auto &q = bmsw::JK_PARAMS[i];
        if (q.reg32 != p[4]) continue;
        assert(p[5] == q.len);
        if (q.from == 2) d.s.soc = p[6];
        else put((q.from == 3 ? d.info : d.f).data(), q.offset, p[6] | p[7] << 8 | p[8] << 16 | uint32_t(p[9]) << 24, q.len);
      }
    if (d.f.size()) for (auto &c : bmsw::JK_CTL) if (c.reg == p[4]) { uint16_t v = uint16_t(d.f[282] | d.f[283] << 8); v = uint16_t((v & ~(1 << c.bit)) | (p[6] << c.bit)); put(d.f.data(), 282, v, 2); }
  }
}
int main() {
#include "/tmp/bt_body.inc"
  int A[6] = {1, 2, 3, 4, 5, 15}; float F[6] = {330, 330, 320, 280, 280, 330}, Q[6] = {326.7f, 326.7f, 254.6f, 263.3f, 216.4f, 323.5f}; int C[6] = {52, 24, 79, 0, 73, 49}, S[6] = {99, 99, 80, 94, 77, 98}; uint32_t RT[6] = {10057018, 5057018, 10053600, 757018, 9057018, 9957018};
  const char *NM[6] = {"41112491676-01", "solar two", "41112491676-03", "41112491676-04", "", "JK_PB2A16S20P"};
  char m[18];
  auto fresh = [&]() { for (int i = 0; i < 6; i++) { auto &p = shared.packs[A[i]]; p.s = jk::Sample(); p.s.count = 16; p.s.full = F[i]; p.s.capacity = Q[i]; p.s.cycles = C[i]; p.s.soc = S[i]; p.s.runtime = RT[i] + (T - 1000000) / 1000; for (int k = 0; k < 16; k++) p.s.cells[k] = 3.365f + i * .002f + (k % 5) * .001f; p.stamp = T; } };
  for (int i = 0; i < 70; i++) { int k = i % 7; snprintf(m, 18, "%02x:%02x:%02x:11:22:%02x", k < 4 ? 0x40 + i % 60 : k == 4 ? 0xD0 : 0x10, i, i * 3 % 256, i); air.push_back({m, k == 5 ? "TV|x" : k == 1 ? "Buds" : "", uint8_t(k < 5), uint8_t(k == 6 ? 3 : 0), -50 - i % 40, false}); room[m] = Dev{jk::Sample(), {0}, 0, false}; }
  fresh();
  for (int i = 0; i < 6; i++) { snprintf(m, 18, "98:da:20:07:79:%02x", 0xf0 + i); air.push_back({m, NM[i], 0, 0, -60 - i * 6, false}); Dev d; d.s = shared.packs[A[i]].s; d.s.runtime = RT[i]; snprintf(d.serial, 12, "SN%d", i); d.refuse = i % 3; d.jk = true; if (i < 4) { d.mute = 1000; d.type = i % 3; d.split = i == 3; } room[m] = d; }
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
  room["98:da:20:07:79:f1"].type = 3; room["98:da:20:07:79:f1"].mute = 1 << 30; assert(set(2, "98:da:20:07:79:f1") == "set:silent:2"); job(2); assert(wrote == 0 && pwLog[0].st == 4); room["98:da:20:07:79:f1"].type = 2; room["98:da:20:07:79:f1"].mute = 1000; job(2); assert(wrote >= 1 && wroteTo == "98:da:20:07:79:f1");
  // everything matched: a new search checks all of them again
  conns = 0; fresh(); btMatchWanted = true; packJobs(); printf("recheck %s, %d connections\n", btmStatus.c_str(), conns); assert(conns >= 6 && btmStatus.v.find(":6:6") != std::string::npos);
  // a pack out of reach: the others are matched, the search ends by itself
  btClearOne = -1; btClearWanted = true; packJobs(); room["98:da:20:07:79:f4"].refuse = 999; t0 = T; fresh(); btMatchWanted = true; packJobs(); printf("%s in %u s\n", btmStatus.c_str(), (T - t0) / 1000); assert(btmStatus.v.find(":5:6") != std::string::npos && T - t0 < 270000);
  // ---- several settings for one pack in one link
  fresh(); room["98:da:20:07:79:f4"].refuse = 0; btMatchWanted = true; packJobs(); assert(btmStatus.v.find(":6:6") != std::string::npos);
  auto setup = [&](const char *mac, bool list) { // settings like the owner's packs
    auto &d = room[mac]; d.f.assign(300, 0); d.info.assign(300, 0); uint8_t *b = d.f.data(); b[0] = 0x55; b[1] = 0xAA; b[2] = 0xEB; b[3] = 0x90; b[4] = 1; memcpy(d.info.data(), b, 4); d.info[4] = 3;
    const int at[] = {6, 10, 14, 18, 22, 26, 30, 34, 38, 42, 46, 50, 54, 58, 62, 66, 70, 74, 78, 82, 86, 90, 94, 98, 102, 106, 110, 114, 118, 122, 126, 130, 134, 138};
    const int va[] = {3350, 2500, 2900, 3650, 3400, 3, 3445, 2510, 3450, 3350, 2490, 200000, 30, 60, 200000, 300, 60, 60, 2000, 700, 600, 700, 600, -100, 0, 800, 700, 16, 1, 1, 1, 330000, 1500, 3450};
    for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) put(b, at[i], uint32_t(va[i]));
    if (list) memset(d.info.data() + 150, 0xFF, 32); d.info[266] = 10; d.info[267] = 60; };
  for (int i = 0; i < 6; i++) { snprintf(m, 18, "98:da:20:07:79:%02x", 0xf0 + i); setup(m, i != 4); }
  btClearOne = -1; btClearWanted = true; packJobs(); fresh(); btMatchWanted = true; packJobs(); assert(btmStatus.v.find(":6:6") != std::string::npos);
  for (int i = 0; i < 6; i++) { auto &j = shared.packs[A[i]].js; printf("pack %d: info %d can %llx\n", A[i], j.info, (unsigned long long)j.can); assert(j.info == (i != 4) && (i == 4) == !j.can); } // the search also learns what each BMS can write
  auto many = [&](uint8_t a, const char *s_, const char *w_) { fresh(); bsB = new bmsw::JkBatch; assert(bsB->parse(s_, false) && bsB->parse(w_, true)); bsAddr = a; bsSt = BS_WAIT; wrote = conns = 0; uint32_t t1 = T; packJobs(); assert(!bsB); printf("pack %d: state %d, %s  (%d writes, %d links, %u ms)\n", a, int(bsSt), bsText.c_str(), wrote, conns, T - t1); return bsText.v; };
  const char *S1 = "4:2800,2:2900,3:3200,1:3400,0:3600,18:3500,16:3480,30:-15,36:20,39:80,8:150000";
  assert(many(1, S1, "6:0,3:1") == "4:1,2:1,3:1,1:1,0:1,18:1,16:1,30:1,36:1,39:1,8:1,s6:1,s3:1" && bsSt == BS_DONE && wroteTo == "98:da:20:07:79:f0");
  { auto &j = shared.packs[1].js; assert(j.valid && j.info && fabs(j.v[bmsw::P_RCV] - 3.5f) < 1e-4 && fabs(j.v[bmsw::P_RCV_H] - 2) < 1e-4 && shared.packs[1].setStamp); char x[300]; bmsw::jkExtText(j, x, 300); puts(x); }
  S[0] = 80; // RS485 shows the corrected SoC too
  assert(many(1, S1, "6:0,3:1") != "" && wrote == 1); // the same again: only the SoC is written
  many(2, S1, "6:0"); assert(bsSt == BS_DONE); many(4, S1, "6:0"); assert(bsSt == BS_DONE && bsB == nullptr); // modules that answer one write type / split FFE1
  assert(many(5, "18:3500,20:40", "3:1") == "18:4,20:1,s3:4"); // no list of registers: only what every JK has
  room["98:da:20:07:79:f2"].deaf = 0x0C; assert(many(3, "8:150000,9:150000", "") == "8:2,9:1" && bsSt == BS_DONE); // one value not taken
  strcpy(btMap[3].mac, "98:da:20:07:79:f1"); many(3, "8:100000", ""); assert(bsSt == BS_OTHER && wrote == 0); // wrong pack: nothing written
  room["98:da:20:07:79:f0"].refuse = 99; many(1, "8:100000", ""); assert(bsSt == BS_NOBT && wrote == 0); room["98:da:20:07:79:f0"].refuse = 0;
  room["98:da:20:07:79:f0"].mute = 1 << 30; many(1, "8:100000", ""); assert(bsSt == BS_SILENT && wrote == 0);
  puts("bt_flow OK");
}
'''
Path('/tmp/bt_body.inc').write_text(body, encoding='utf-8')
src = H + glob + 'static void pwSet(uint32_t id, uint8_t a, const String &what, uint8_t st) { (void)a; for (auto &e : pwLog) if (e.id == id) { e.st = st; if (what.length()) e.what = what; } }\n' + bsend + serial + MAIN
Path('/tmp/bt_flow.cpp').write_text(src.replace('"../include/', f'"{R}/include/'), encoding='utf-8')
subprocess.run(['g++', '-std=c++17', '-fsanitize=address,undefined', '-g', '-o', '/tmp/bt_flow', '/tmp/bt_flow.cpp'], check=True)
subprocess.run(['/tmp/bt_flow'], check=True)
