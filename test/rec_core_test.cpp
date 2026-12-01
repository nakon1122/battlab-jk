// Host tests for the Session Recorder core: g++ -std=gnu++11 -Iinclude test/rec_core_test.cpp
#include "../include/rec_store.h"
#include <dirent.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <unistd.h>
#include <string>
#include <vector>
#include <assert.h>
using namespace rec;

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

struct PFile : IFile {
  FILE *f;
  explicit PFile(FILE *x) : f(x) {}
  ~PFile() { fclose(f); }
  int64_t size() override { long p = ftell(f); fseek(f, 0, SEEK_END); long e = ftell(f); fseek(f, p, SEEK_SET); return e; }
  bool seek(int64_t pos) override { return fseek(f, long(pos), SEEK_SET) == 0; }
  size_t read(void *p, size_t n) override { return fread(p, 1, n, f); }
  size_t write(const void *p, size_t n) override { return fwrite(p, 1, n, f); }
  void flush() override { fflush(f); }
};
struct PFs : IFs {
  std::string dir; uint64_t cap;
  PFs(const std::string &d, uint64_t c) : dir(d), cap(c) { mkdir(d.c_str(), 0755); }
  std::string P(const char *p) { return dir + p; }
  IFile *open(const char *path, char mode) override {
    const char *m = mode == 'r' ? "rb" : mode == 'w' ? "wb" : mode == 'a' ? "ab" : "r+b";
    FILE *f = fopen(P(path).c_str(), m);
    return f ? new PFile(f) : nullptr;
  }
  bool remove(const char *path) override { return ::remove(P(path).c_str()) == 0; }
  bool exists(const char *path) override { return access(P(path).c_str(), F_OK) == 0; }
  int list(const char *prefix, char names[][24], int maxn) override {
    DIR *d = opendir(dir.c_str()); int n = 0;
    if (!d) return 0;
    while (dirent *e = readdir(d)) {
      if (strncmp(e->d_name, prefix, strlen(prefix)) == 0 && n < maxn) { strncpy(names[n], e->d_name, 23); names[n][23] = 0; n++; }
    }
    closedir(d);
    return n;
  }
  uint64_t total() override { return cap; }
  uint64_t used() override {
    DIR *d = opendir(dir.c_str()); uint64_t u = 0;
    while (dirent *e = readdir(d)) { struct stat st; if (stat(P((std::string("/") + e->d_name).c_str()).c_str(), &st) == 0 && S_ISREG(st.st_mode)) u += uint64_t(st.st_size); }
    closedir(d);
    return u;
  }
};
static std::string tmpdir() { char t[] = "/tmp/rectestXXXXXX"; CHECK(mkdtemp(t)); return t; }

static Point mk(int i, int cells, uint8_t flags = F_DSG) {
  Point p; memset(&p, 0, sizeof p);
  p.v = 79.4f - i * 0.001f; p.a = 30.f + 20.f * sinf(i * .1f); p.soc = 80.f - i * .002f;
  p.t1 = 31.2f; p.t2 = 29.8f; p.mos = 38.5f; p.flags = flags; p.n = uint8_t(cells);
  for (int c = 0; c < cells; c++) p.cells[c] = 3.97f + c * 0.0005f;
  return p;
}

int main() {
  // ---- encode / decode ----
  { Point p = mk(5, 20); uint8_t b[FIX + 64]; encode(b, p, 20); Point q; decode(b, 20, q);
    CHECK(fabsf(q.v - p.v) < .006f); CHECK(fabsf(q.a - p.a) < .06f); CHECK(fabsf(q.cells[19] - p.cells[19]) < .0006f);
    CHECK(q.flags == F_DSG); CHECK(recSize(20) == 54);
    p.a = -3000.f; p.v = 70000.f; encode(b, p, 20); decode(b, 20, q); CHECK(q.a == -3000.f); CHECK(q.v == 655.35f); // clamps, no wrap
    CHECK(fabsf(deltaMv(mk(0, 20)) - 9.5f) < .2f); }
  // ---- stats ----
  { Acc a; for (int i = 0; i < 3600; i++) { Point p = mk(i, 20); p.a = 36.f; p.v = 80.f; a.add(p, 1.f); }
    CHECK(fabs(a.ah - 36.0) < 0.01); CHECK(fabs(a.wh - 2880.0) < 0.5); CHECK(a.maxD == 10 || a.maxD == 9);
    Point st = mk(0, 20, F_STALE); st.a = 1000; a.add(st, 1.f); CHECK(a.peakA < 100); } // stale ignored
  // ---- csv ----
  { Header h; initHeader(h, "ทดสอบ", 20, 1000, 1796083200); char b[512]; Point p = mk(0, 20);
    size_t n = csvHeader(b, sizeof b, 20); CHECK(n > 40 && strstr(b, "cell20_v"));
    n = csvRow(b, sizeof b, h, 90, p); CHECK(strncmp(b, "2026-12-01 07:", 14) == 0 || strncmp(b, "2026-12-01 0", 12) == 0); CHECK(strstr(b, ",90.0,")); }
  // ---- UTF-8 name cut ----
  { Header h; initHeader(h, "ทดสอบมอเตอร์ไซค์รอบหนึ่งสองสามสี่ห้าหกเจ็ดแปดเก้าสิบเอ็ดสิบสองสิบสามสิบสี่", 20, 1000, 0); size_t L = strlen(h.name); CHECK(L <= 75);
    CHECK((uint8_t(h.name[L]) == 0)); // ends cleanly
    for (size_t i = 0; i < L;) { uint8_t c = uint8_t(h.name[i]); size_t k = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4; CHECK(i + k <= L); i += k; } }

  // ---- normal session ----
  { std::string d = tmpdir(); PFs fs(d, 10ull * 1024 * 1024);
    { Store s(fs); s.begin(); CHECK(s.start("run one", 1000, 20, 1796083200) == 0); CHECK(s.start("x", 1000, 20, 0) == 1);
      for (int i = 0; i < 2538; i++) CHECK(s.add(mk(i, 20)));
      CHECK(s.count() == 2538); s.stop(); CHECK(!s.recording());
      SessInfo li[8]; int n = s.list(li, 8); CHECK(n == 1); CHECK(li[0].h.count == 2538); CHECK(li[0].h.state == ST_CLOSED);
      CHECK(li[0].fileSize == HDR + 2538ull * 54); CHECK(strcmp(li[0].h.name, "run one") == 0); CHECK(li[0].h.durS == 2538); CHECK(li[0].h.socStart == 80);
      // read back random record
      IFile *f = s.openData(li[0].id); f->seek(HDR + 1000ull * 54); uint8_t b[54]; CHECK(f->read(b, 54) == 54); Point q; decode(b, 20, q); CHECK(fabsf(q.v - (79.4f - 1.0f)) < .02f); delete f;
      CHECK(s.rename(li[0].id, "ทดสอบมอเตอร์ไซค์ รอบ 1")); s.list(li, 8); CHECK(strstr(li[0].h.name, "รอบ 1")); CHECK(li[0].h.count == 2538);
      CHECK(s.freeBytes() > 9ull * 1024 * 1024); }
    // new boot: still there, not recovered (was closed)
    { Store s(fs); s.begin(); SessInfo li[8]; CHECK(s.list(li, 8) == 1); CHECK(li[0].h.state == ST_CLOSED); CHECK(s.remove(li[0].id)); CHECK(s.list(li, 8) == 0); } }

  // ---- power loss in the middle of a session ----
  { std::string d = tmpdir(); PFs fs(d, 10ull * 1024 * 1024); uint32_t flushed;
    { Store s(fs); s.begin(); CHECK(s.start("bike", 1000, 20, 1796083200) == 0);
      for (int i = 0; i < 537; i++) s.add(mk(i, 20));
      // no stop(): power is cut. RAM buffer (<=10 s) is lost, flash keeps the rest
      SessInfo li[4]; s.list(li, 4); CHECK(li[0].active); CHECK(li[0].h.count == 537); }
    { Store s(fs); s.begin(); SessInfo li[4]; int n = s.list(li, 4); CHECK(n == 1);
      flushed = li[0].h.count; CHECK(li[0].h.state == ST_RECOVERED); CHECK(flushed >= 530 && flushed <= 537); CHECK(strcmp(li[0].h.name, "bike") == 0);
      CHECK(li[0].h.ah > 0.f && li[0].h.peakA > 40.f && li[0].h.durS == flushed);
      CHECK(!s.recording());
      CHECK(s.start("after", 1000, 20, 0) == 0); CHECK(s.activeId() == 2); s.stop(); } // new id, no clash
    // a torn last record (power lost while writing)
    uint16_t tid = 0;
    { Store s(fs); s.begin();
      CHECK(s.start("torn", 1000, 20, 0) == 0); for (int i = 0; i < 100; i++) s.add(mk(i, 20)); s.flushNow(); tid = s.activeId(); }
    { char p[200]; snprintf(p, sizeof p, "%s/s%04u.bin", d.c_str(), unsigned(tid)); FILE *f = fopen(p, "ab"); const char junk[20] = "partial-record-----"; fwrite(junk, 1, 20, f); fclose(f);
      Store s(fs); s.begin(); SessInfo li[4]; int n = s.list(li, 4); bool found = false;
      for (int i = 0; i < n; i++) if (li[i].id == tid) { found = true; CHECK(li[i].h.count == 100); CHECK(li[i].h.state == ST_RECOVERED); } if(!found){printf("n=%d\n",n);for(int i=0;i<n;i++)printf(" id=%u cnt=%u st=%u\n",li[i].id,li[i].h.count,li[i].h.state);} CHECK(found); }
    // an empty stub (power lost right after START) is dropped
    { Store s(fs); s.begin(); CHECK(s.start("empty", 1000, 20, 0) == 0); }
    { Store s(fs); s.begin(); SessInfo li[8]; int n = s.list(li, 8); for (int i = 0; i < n; i++) CHECK(strcmp(li[i].h.name, "empty") != 0); } }

  // ---- storage full ----
  { std::string d = tmpdir(); PFs fs(d, 700 * 1024); Store s(fs); s.begin(); CHECK(s.start("big", 500, 20, 0) == 0);
    int i = 0; for (; i < 100000 && s.add(mk(i, 20)); i++) {}
    CHECK(i < 100000); CHECK(!s.recording()); CHECK(s.stoppedFull()); SessInfo li[2]; CHECK(s.list(li, 2) == 1); CHECK(li[0].h.state == ST_CLOSED); CHECK(li[0].h.count > 3000);
    CHECK(s.freeBytes() >= 100 * 1024); CHECK(s.start("again", 1000, 20, 0) == 2); } // refuses to start when nearly full

  // ---- background history ring ----
  { std::string d = tmpdir(); PFs fs(d, 10ull * 1024 * 1024); uint32_t t = 1796083200;
    { Store s(fs); s.begin(); for (int i = 0; i < 6000; i++) s.bgAdd(makeBg(t + i * 60, mk(i, 20))); CHECK(s.bgCount() == 6000); }
    { Store s(fs); s.begin(); CHECK(s.bgCount() == 6000); for (int i = 6000; i < 13000; i++) s.bgAdd(makeBg(t + i * 60, mk(i, 20)));
      uint32_t n = s.bgCount(); CHECK(n >= 5040 && n <= 2 * 5040); std::vector<BgRec> v(n); CHECK(s.bgRead(0, n, v.data()) == n);
      for (uint32_t i = 1; i < n; i++) CHECK(v[i].t == v[i - 1].t + 60); CHECK(v[n - 1].t == t + 12999 * 60); } // contiguous, newest kept
    { Store s(fs); s.begin(); uint32_t n = s.bgCount(); BgRec r[3]; CHECK(s.bgRead(n - 3, 3, r) == 3); CHECK(r[2].t == t + 12999 * 60); } }
  printf("rec_core_test: all passed\n");
  return 0;
}
