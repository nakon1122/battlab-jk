// Recorder storage on REAL littlefs (same library as the ESP32 core) with a RAM flash and
// simulated power cuts at every kind of moment. Build: see tools/run_lfs_test.sh
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include <string>
extern "C" {
#include "lfs.h"
}
#include "rec_store.h"
using namespace rec;

static const int BS = 4096;
static int BC = 640; // 2.5 MB
static std::vector<uint8_t> img, snap;
static long progs = 0, cutAt = -1;
static bool cut = false;
static int rd(const struct lfs_config *, lfs_block_t b, lfs_off_t o, void *buf, lfs_size_t sz) { memcpy(buf, &img[size_t(b) * BS + o], sz); return 0; }
static int pg(const struct lfs_config *, lfs_block_t b, lfs_off_t o, const void *buf, lfs_size_t sz) {
  if (++progs == cutAt && !cut) { snap = img; cut = true; }
  memcpy(&img[size_t(b) * BS + o], buf, sz); return 0;
}
static int er(const struct lfs_config *, lfs_block_t b) {
  if (++progs == cutAt && !cut) { snap = img; cut = true; }
  memset(&img[size_t(b) * BS], 0xff, BS); return 0;
}
static int sy(const struct lfs_config *) { return 0; }
static lfs_t L;
static lfs_config C;
static void cfgInit() {
  memset(&C, 0, sizeof C);
  C.read = rd; C.prog = pg; C.erase = er; C.sync = sy;
  C.read_size = 128; C.prog_size = 128; C.block_size = BS; C.block_count = BC; C.cache_size = 512; C.lookahead_size = 128; C.block_cycles = 512;
}
static void freshFs() { img.assign(size_t(BS) * BC, 0xff); cfgInit(); if (lfs_format(&L, &C)) { puts("format fail"); exit(1); } if (lfs_mount(&L, &C)) { puts("mount fail"); exit(1); } }
static void remountFrom(const std::vector<uint8_t> &im) { lfs_unmount(&L); img = im; cfgInit(); if (lfs_mount(&L, &C)) { puts("REMOUNT FAILED (fs corrupted)"); exit(1); } }

struct LF : IFile {
  lfs_file_t f; bool ok = false;
  ~LF() override { if (ok) lfs_file_close(&L, &f); }
  int64_t size() override { return lfs_file_size(&L, &f); }
  bool seek(int64_t p) override { return lfs_file_seek(&L, &f, lfs_soff_t(p), LFS_SEEK_SET) >= 0; }
  size_t read(void *p, size_t n) override { lfs_ssize_t r = lfs_file_read(&L, &f, p, n); return r < 0 ? 0 : size_t(r); }
  size_t write(const void *p, size_t n) override { lfs_ssize_t r = lfs_file_write(&L, &f, p, n); return r < 0 ? 0 : size_t(r); }
  void flush() override { lfs_file_sync(&L, &f); }
};
struct LFS : IFs {
  IFile *open(const char *path, char m) override {
    int fl = m == 'r' ? LFS_O_RDONLY : m == 'w' ? (LFS_O_WRONLY | LFS_O_CREAT | LFS_O_TRUNC) : m == 'a' ? (LFS_O_WRONLY | LFS_O_CREAT | LFS_O_APPEND) : LFS_O_RDWR;
    LF *x = new LF;
    if (lfs_file_open(&L, &x->f, path, fl) < 0) { delete x; return nullptr; }
    x->ok = true; return x;
  }
  bool remove(const char *p) override { return lfs_remove(&L, p) >= 0; }
  bool exists(const char *p) override { lfs_info i; return lfs_stat(&L, p, &i) >= 0; }
  int list(const char *prefix, char names[][24], int maxn) override {
    lfs_dir_t d; lfs_info i; int n = 0;
    if (lfs_dir_open(&L, &d, "/") < 0) return 0;
    while (n < maxn && lfs_dir_read(&L, &d, &i) > 0)
      if (i.type == LFS_TYPE_REG && strncmp(i.name, prefix, strlen(prefix)) == 0 && strlen(i.name) < 24) strcpy(names[n++], i.name);
    lfs_dir_close(&L, &d); return n;
  }
  uint64_t total() override { return uint64_t(BS) * BC; }
  uint64_t used() override { lfs_ssize_t s = lfs_fs_size(&L); return s < 0 ? 0 : uint64_t(s) * BS; }
} FS;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static Point mk(uint32_t i, int cells) {
  Point p; memset(&p, 0, sizeof p);
  p.v = 50 + (i % 3000) * 0.01f; p.a = 10; p.soc = 50; p.t1 = 25; p.t2 = 25; p.mos = 30; p.flags = F_DSG; p.n = uint8_t(cells);
  for (int c = 0; c < cells; c++) p.cells[c] = 3.0f + ((i + c) % 1000) * 0.001f;
  return p;
}
// verify the data file of a session holds records 0..count-1 in order
static uint32_t verify(Store &s, uint16_t id, const char *tag) {
  IFile *f = s.openData(id);
  if (!f) { CHECK(false, "%s: no data file", tag); return 0; }
  Header h; f->read(&h, sizeof h);
  CHECK(headerOk(h), "%s: bad header", tag);
  uint32_t n = countFromSize(h, uint64_t(f->size()));
  uint8_t r[FIX + 2 * MAXC];
  for (uint32_t i = 0; i < n; i++) {
    if (f->read(r, h.recSize) != h.recSize) { CHECK(false, "%s: short read at %u", tag, i); break; }
    Point p; decode(r, h.cells, p);
    int want = int(5000 + (i % 3000));
    if (int(p.v * 100 + .5f) != want || int(p.cells[0] * 1000 + .5f) != int(3000 + i % 1000)) { CHECK(false, "%s: record %u wrong (v=%.2f)", tag, i, p.v); break; }
  }
  delete f; if (s.recording() && s.activeId() == id) s.endRead();
  return n;
}

// 1) normal long session while the web page polls the live file and the list
static void tNormal() {
  freshFs(); Store s(FS); s.begin();
  CHECK(s.start("live", 1000, 20, 1764500000) == 0, "start");
  uint16_t id = s.activeId();
  for (uint32_t i = 0; i < 3600; i++) {
    s.add(mk(i, 20));
    if (i % 3 == 0) { IFile *f = s.openData(id); if (f) { Header h; f->read(&h, sizeof h); f->seek(int64_t(HDR) + int64_t(i / 2) * 54); uint8_t b[540]; f->read(b, sizeof b); delete f; s.endRead(); } }
    if (i % 31 == 0) { SessInfo li[8]; int n = s.list(li, 8); CHECK(n == 1 && li[0].active, "list during rec n=%d", n); }
  }
  s.stop();
  uint32_t n = verify(s, id, "normal");
  CHECK(n == 3600, "normal count %u", n);
  SessInfo li[8]; int k = s.list(li, 8);
  CHECK(k == 1 && li[0].h.count == 3600 && li[0].h.state == ST_CLOSED, "list after stop k=%d count=%u", k, k ? li[0].h.count : 0);
  // reboot
  remountFrom(img); Store s2(FS); s2.begin(); k = s2.list(li, 8);
  CHECK(k == 1 && li[0].h.count == 3600, "after reboot k=%d", k);
  printf("normal session + live polling: %s\n", fails ? "problems" : "ok");
}

// 2) power cut at every n-th flash operation while recording with live polling
static void tCuts() {
  int f0 = fails, runs = 0, lostAll = 0;
  freshFs();
  { Store s(FS); s.begin(); s.start("old", 1000, 16, 1764400000); for (uint32_t i = 0; i < 500; i++) s.add(mk(i, 16)); s.stop(); }
  std::vector<uint8_t> base = img;
  long p0 = progs;
  // measure how many flash ops one run takes
  { Store s(FS); s.begin(); s.start("cut", 1000, 20, 1764500000); for (uint32_t i = 0; i < 900; i++) { s.add(mk(i, 20)); if (i % 4 == 0) { IFile *f = s.openData(s.activeId()); if (f) { delete f; s.endRead(); } } } s.stop(); }
  long total = progs - p0;
  for (long k = 1; k < total; k += (total / 150) + 1) {
    remountFrom(base); progs = 0; cutAt = k; cut = false;
    uint32_t synced = 0; // records known to be on flash (flushed) before the cut
    { Store s(FS); s.begin(); s.start("cut", 1000, 20, 1764500000);
      for (uint32_t i = 0; i < 900 && !cut; i++) { s.add(mk(i, 20)); if (!cut && (i + 1) % s.flushEveryN() == 0) synced = i + 1; if (i % 4 == 0) { IFile *f = s.openData(s.activeId()); if (f) { delete f; s.endRead(); } } }
      if (!cut) s.stop(); }
    if (!cut) continue;
    runs++;
    remountFrom(snap); cutAt = -1;
    Store r(FS); r.begin();
    SessInfo li[8]; int n = r.list(li, 8);
    bool oldOk = false; uint32_t got = 0; bool found = false;
    for (int i = 0; i < n; i++) {
      if (!strcmp(li[i].h.name, "old")) { oldOk = verify(r, li[i].id, "old-after-cut") == 500; }
      if (!strcmp(li[i].h.name, "cut")) { found = true; got = verify(r, li[i].id, "cut-session"); CHECK(li[i].h.count == got, "meta count %u vs data %u", li[i].h.count, got); }
    }
    CHECK(oldOk, "older session damaged by a power cut at op %ld", k);
    if (synced >= 20 && (!found || got + 20 < synced)) { lostAll++; CHECK(false, "cut at op %ld: had %u synced records, recovered %u", k, synced, found ? got : 0); }
    // board keeps working after the cut
    CHECK(r.start("next", 1000, 20, 1764600000) == 0, "start after cut");
    for (uint32_t i = 0; i < 30; i++) r.add(mk(i, 20));
    r.stop();
  }
  printf("power cuts: %d cut points tested, %s\n", runs, fails == f0 ? "all recovered" : "PROBLEMS");
}

// 3) many sessions: ids must never collide with an existing file
static void tMany() {
  int f0 = fails; BC = 2048; freshFs();
  for (int k = 0; k < 70; k++) { Store s(FS); s.begin(); char nm[16]; snprintf(nm, sizeof nm, "n%d", k); CHECK(s.start(nm, 1000, 4, 1764500000 + k) == 0, "start %d", k); for (uint32_t i = 0; i < 20; i++) s.add(mk(i, 4)); s.stop(); }
  Store s(FS); s.begin();
  static SessInfo li[200]; int n = s.list(li, 200); CHECK(s.sessionCount()==70, "count %d", s.sessionCount());
  CHECK(n == 70, "expected 70 sessions, list shows %d", n);
  int bad = 0; for (int i = 0; i < n; i++) if (verify(s, li[i].id, "many") != 20) bad++;
  CHECK(bad == 0, "%d sessions damaged", bad);
  // delete a middle and the newest one, start again: no overwrite
  s.remove(li[0].id); s.remove(li[10].id);
  s.start("after-del", 1000, 4, 1764600000); for (uint32_t i = 0; i < 20; i++) s.add(mk(i, 4)); s.stop();
  n = s.list(li, 200); CHECK(n == 69, "after delete+start: %d", n);
  BC = 640;
  printf("70 sessions / delete / restart: %s\n", fails == f0 ? "ok" : "PROBLEMS");
}

// 4) rename while recording, stop very early, flash full
static void tEdge() {
  int f0 = fails; freshFs(); Store s(FS); s.begin();
  s.start("a", 1000, 20, 1); s.add(mk(0, 20)); s.stop();
  SessInfo li[8]; CHECK(s.list(li, 8) == 0, "1-sample session should be dropped");
  s.start("b", 1000, 20, 1); for (uint32_t i = 0; i < 100; i++) { s.add(mk(i, 20)); if (i == 50) CHECK(s.rename(s.activeId(), "renamed"), "rename live"); } s.stop();
  int n = s.list(li, 8); CHECK(n == 1 && !strcmp(li[0].h.name, "renamed") && li[0].h.count == 100, "rename live kept");
  // fill the flash
  s.start("big", 500, 32, 1); uint32_t i = 0; while (s.recording() && i < 200000) s.add(mk(i++, 32));
  CHECK(s.stoppedFull(), "should stop when full");
  n = s.list(li, 8); bool ok = false; for (int k = 0; k < n; k++) if (!strcmp(li[k].h.name, "big")) ok = verify(s, li[k].id, "full") == li[k].h.count && li[k].h.count > 1000;
  CHECK(ok, "full session kept");
  CHECK(s.start("x", 1000, 20, 1) == 2, "start refused when full");
  printf("edge cases: %s\n", fails == f0 ? "ok" : "PROBLEMS");
}

int main() { tNormal(); tCuts(); tMany(); tEdge(); printf("rec_lfs_test: %s (%d)\n", fails ? "FAILED" : "all passed", fails); return fails ? 1 : 0; }
