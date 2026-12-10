#pragma once
// BATTLAB Session Recorder - storage manager over an abstract file system, so the same
// logic runs on LittleFS (ESP32) and on a plain folder (host tests incl. power-loss tests).
#include "rec_core.h"
#include <stdio.h>
#include <string.h>

namespace rec {

struct IFile {
  virtual ~IFile() {}
  virtual int64_t size() = 0;
  virtual bool seek(int64_t pos) = 0;
  virtual size_t read(void *p, size_t n) = 0;
  virtual size_t write(const void *p, size_t n) = 0;
  virtual void flush() = 0;
};
struct IFs {
  virtual ~IFs() {}
  // mode: 'r' read, 'w' create/truncate, 'a' append (create), 'u' read+write existing
  virtual IFile *open(const char *path, char mode) = 0;
  virtual bool remove(const char *path) = 0;
  virtual bool exists(const char *path) = 0;
  // base names (no directory) of root files that start with prefix
  virtual int list(const char *prefix, char names[][24], int maxn) = 0;
  virtual uint64_t total() = 0;
  virtual uint64_t used() = 0;
};

struct SessInfo {
  uint16_t id;
  bool active;
  uint64_t fileSize;
  Header h;
};

constexpr uint32_t MIN_START_FREE = 400u * 1024u; // refuse START below this
constexpr uint32_t MIN_RUN_FREE = 120u * 1024u;   // stop gracefully below this
constexpr uint32_t BG_CAP_RECS = 5040;            // 3.5 days per file at 1/min (two files)
constexpr uint32_t HDR_EVERY_S = 300;
constexpr int MAX_FILES = 1000; // directory scan limit (sessions are numbered 1..9999)

class Store {
public:
  explicit Store(IFs &f) : fs(f) {}
  ~Store() { if (cur) delete cur; }

  // scan existing files, recover sessions that were open when power was lost
  void begin() {
    nextId = 1;
    char (*names)[24] = new char[MAX_FILES][24];
    int n = fs.list("s", names, MAX_FILES);
    for (int i = 0; i < n; i++) {
      unsigned id = 0;
      if (!parseName(names[i], id)) continue;
      if (id >= nextId) nextId = uint16_t(id + 1);
      recoverOne(uint16_t(id));
    }
    delete[] names;
    bgInit();
  }

  bool recording() const { return cur != nullptr; }
  uint16_t activeId() const { return curId; }
  uint32_t count() const { return ch.count; }
  uint32_t rateMs() const { return ch.rateMs; }
  uint8_t cells() const { return ch.cells; }
  const char *name() const { return ch.name; }
  const Acc &acc() const { return acc_; }
  uint32_t startEpoch() const { return ch.startEpoch; }
  // set when a session was stopped because flash got full (cleared by start())
  bool stoppedFull() const { return full_; }

  uint64_t freeBytes() {
    uint64_t t = fs.total(), u = fs.used();
    return t > u ? t - u : 0;
  }

  // 0 = ok, 1 = already recording, 2 = not enough space, 3 = open failed
  int start(const char *name, uint32_t rateMs, uint8_t cells, uint32_t epoch) {
    if (cur) return 1;
    if (freeBytes() < MIN_START_FREE) return 2;
    if (cells < 1) cells = 1;
    if (cells > MAXC) cells = MAXC;
    if (rateMs < 100) rateMs = 100;
    uint16_t id = nextId;
    char path[24];
    pathFor(path, sizeof path, id);
    while (fs.exists(path) && id < 9999) { id++; pathFor(path, sizeof path, id); } // never overwrite a session
    if (fs.exists(path)) return 3;
    IFile *f = fs.open(path, 'w');
    if (!f) return 3;
    initHeader(ch, name, cells, rateMs, epoch);
    if (!ch.name[0]) snprintf(ch.name, sizeof ch.name, "Session %u", unsigned(id));
    if (f->write(&ch, sizeof ch) != sizeof ch) { delete f; fs.remove(path); return 3; }
    f->flush();
    cur = f; curId = id; nextId = uint16_t(id + 1);
    acc_.reset(); bufLen = 0; bufN = 0; sinceHdr = 0; full_ = false;
    writeMeta(id, ch);
    uint32_t per = 10000u / rateMs; // flush about every 10 s of data
    flushEvery = per < 1 ? 1 : (per > 60 ? 60 : per);
    return 0;
  }

  // append one sample; returns false when the session had to be closed (flash full)
  bool add(const Point &p) {
    if (!cur) return false;
    uint32_t rs = recSize(ch.cells);
    if (bufLen + rs > sizeof buf) flushBuf();
    if (!cur) return false;
    encode(buf + bufLen, p, ch.cells);
    bufLen = uint16_t(bufLen + rs);
    bufN++;
    ch.count++;
    acc_.add(p, ch.rateMs / 1000.f);
    sinceHdr += ch.rateMs;
    if (bufN >= flushEvery) flushBuf();
    if (cur && sinceHdr >= HDR_EVERY_S * 1000u) { writeHeader(ST_OPEN); sinceHdr = 0; }
    return cur != nullptr;
  }

  // mark the last queued record (pin / event)
  void markLast() {
    if (!cur || bufLen < recSize(ch.cells)) return;
    buf[bufLen - recSize(ch.cells) + 12] |= F_MARK;
  }

  void stop() {
    if (!cur) return;
    flushBuf();
    if (cur) { writeHeader(ST_CLOSED); delete cur; cur = nullptr; }
    if (ch.count < 2) { // nothing worth keeping
      char path[24];
      pathFor(path, sizeof path, curId);
      fs.remove(path);
      metaPath(path, sizeof path, curId);
      fs.remove(path);
    }
  }

  void endRead() {}
  int sessionCount() {
    char (*names)[24] = new char[MAX_FILES][24];
    int n = fs.list("s", names, MAX_FILES), c = 0;
    for (int i = 0; i < n; i++) { unsigned id; if (parseName(names[i], id)) c++; }
    delete[] names;
    return c;
  }
  uint32_t flushEveryN() const { return flushEvery; }
  // write buffered records to flash (before the web UI reads the live file)
  void flushNow() {
    if (cur) flushBuf();
  }

  int list(SessInfo *out, int maxn) {
    char (*names)[24] = new char[MAX_FILES][24];
    int n = fs.list("s", names, MAX_FILES), m = 0, k = 0;
    uint16_t *ids = new uint16_t[n > 0 ? n : 1];
    for (int i = 0; i < n; i++) { unsigned id = 0; if (parseName(names[i], id) && id > 0 && id < 65535) ids[m++] = uint16_t(id); }
    delete[] names;
    for (int i = 1; i < m; i++) { uint16_t t = ids[i]; int j = i - 1; while (j >= 0 && ids[j] < t) { ids[j + 1] = ids[j]; j--; } ids[j + 1] = t; } // newest first
    for (int i = 0; i < m && k < maxn; i++) {
      unsigned id = ids[i];
      char path[24];
      pathFor(path, sizeof path, uint16_t(id));
      IFile *f = fs.open(path, 'r');
      if (!f) continue;
      SessInfo si;
      memset(&si, 0, sizeof si);
      si.id = uint16_t(id);
      si.fileSize = uint64_t(f->size());
      bool ok = f->read(&si.h, sizeof si.h) == sizeof si.h && headerOk(si.h);
      delete f;
      if (!ok) continue;
      Header mh;
      if (readMeta(uint16_t(id), mh)) si.h = mh;
      else si.h.count = countFromSize(si.h, si.fileSize);
      si.active = cur && curId == id;
      if (si.active) { si.h.count = ch.count; si.h.durS = uint32_t((uint64_t(ch.count) * ch.rateMs) / 1000); acc_.toHeader(si.h); }
      out[k++] = si;
    }
    delete[] ids;
    return k;
  }

  // open a session file for reading (caller deletes). Flushes the live file first.
  IFile *openData(uint16_t id) {
    if (cur && curId == id) flushBuf();
    char path[24];
    pathFor(path, sizeof path, id);
    return fs.open(path, 'r');
  }
  // current header of a session (live values for the active one)
  bool readHeader(uint16_t id, Header &h) {
    if (cur && curId == id) {
      h = ch; h.durS = uint32_t((uint64_t(ch.count) * ch.rateMs) / 1000); acc_.toHeader(h);
      return true;
    }
    if (readMeta(id, h)) return true;
    char path[24];
    pathFor(path, sizeof path, id);
    IFile *f = fs.open(path, 'r');
    if (!f) return false;
    bool ok = f->read(&h, sizeof h) == sizeof h && headerOk(h);
    if (ok) h.count = countFromSize(h, uint64_t(f->size()));
    delete f;
    return ok;
  }

  bool rename(uint16_t id, const char *name) {
    Header h;
    if (!readHeader(id, h)) return false;
    Header t;
    initHeader(t, name, h.cells, h.rateMs, h.startEpoch); // UTF-8 safe copy of the name
    memcpy(h.name, t.name, sizeof h.name);
    if (cur && curId == id) { memcpy(ch.name, h.name, sizeof ch.name); return writeMeta(id, h); }
    return writeMeta(id, h);
  }
  bool remove(uint16_t id) {
    if (cur && curId == id) return false;
    char path[24];
    pathFor(path, sizeof path, id);
    bool ok = fs.remove(path);
    metaPath(path, sizeof path, id);
    fs.remove(path);
    return ok;
  }

  // ---------- background history: two rotating files, one record per minute ----------
  void bgAdd(const BgRec &r) {
    if (freeBytes() < MIN_RUN_FREE / 2) return;
    char path[16];
    bgPath(path, sizeof path, bgCur);
    IFile *f = fs.open(path, 'a');
    if (!f) return;
    int64_t sz = f->size();
    if (sz >= int64_t(BG_HDR + BG_CAP_RECS * BG_REC)) { // rotate: drop the older file
      delete f;
      uint8_t other = bgCur ^ 1;
      bgPath(path, sizeof path, other);
      fs.remove(path);
      IFile *g = fs.open(path, 'w');
      if (!g) return;
      BgHead hd = {BG_MAGIC, ++bgSeq, 0, 0};
      g->write(&hd, sizeof hd);
      g->write(&r, sizeof r);
      g->flush();
      delete g;
      bgCur = other;
      return;
    }
    if (sz == 0) { BgHead hd = {BG_MAGIC, bgSeq, 0, 0}; f->write(&hd, sizeof hd); }
    f->write(&r, sizeof r);
    f->flush();
    delete f;
  }
  // total background records and the two files in time order (older first)
  uint32_t bgCount() {
    uint32_t n = 0;
    for (int k = 0; k < 2; k++) n += bgFileRecs(bgOrder(k));
    return n;
  }
  // read records [from, from+cnt) in time order; returns number copied
  uint32_t bgRead(uint32_t from, uint32_t cnt, BgRec *out) {
    uint32_t got = 0, base = 0;
    for (int k = 0; k < 2 && got < cnt; k++) {
      uint8_t fi = bgOrder(k);
      uint32_t nr = bgFileRecs(fi);
      if (from < base + nr) {
        char path[16];
        bgPath(path, sizeof path, fi);
        IFile *f = fs.open(path, 'r');
        if (f) {
          uint32_t first = from > base ? from - base : 0;
          f->seek(int64_t(BG_HDR) + int64_t(first) * BG_REC);
          uint32_t want = nr - first;
          if (want > cnt - got) want = cnt - got;
          size_t rd = f->read(out + got, size_t(want) * BG_REC);
          got += uint32_t(rd / BG_REC);
          delete f;
        }
      }
      base += nr;
    }
    return got;
  }

private:
  IFs &fs;
  IFile *cur = nullptr;
  uint16_t curId = 0, nextId = 1;
  Header ch;
  Acc acc_;
  uint8_t buf[2200];
  uint16_t bufLen = 0, bufN = 0;
  uint32_t sinceHdr = 0, flushEvery = 10;
  bool full_ = false;
  uint8_t bgCur = 0;
  uint32_t bgSeq = 1;

  static void pathFor(char *o, size_t cap, uint16_t id) { snprintf(o, cap, "/s%04u.bin", unsigned(id)); }
  static void bgPath(char *o, size_t cap, uint8_t i) { snprintf(o, cap, "/bg%u.bin", unsigned(i)); }
  static bool parseName(const char *n, unsigned &id) {
    if (n[0] != 's') return false;
    unsigned v = 0, d = 0;
    const char *p = n + 1;
    while (*p >= '0' && *p <= '9') { v = v * 10 + unsigned(*p - '0'); p++; d++; }
    if (d == 0 || strcmp(p, ".bin") != 0) return false;
    id = v;
    return true;
  }

  static void metaPath(char *o, size_t cap, uint16_t id) { snprintf(o, cap, "/m%04u.bin", unsigned(id)); }
  // small side file with the current header; the big data file is append-only (littlefs
  // rewrites everything after a changed block, so the header is never rewritten in place)
  bool writeMeta(uint16_t id, const Header &h) {
    char path[24];
    metaPath(path, sizeof path, id);
    IFile *f = fs.open(path, 'w');
    if (!f) return false;
    bool ok = f->write(&h, sizeof h) == sizeof h;
    f->flush();
    delete f;
    return ok;
  }
  bool readMeta(uint16_t id, Header &h) {
    char path[24];
    metaPath(path, sizeof path, id);
    IFile *f = fs.open(path, 'r');
    if (!f) return false;
    bool ok = f->read(&h, sizeof h) == sizeof h && headerOk(h);
    delete f;
    return ok;
  }
  void writeHeader(uint8_t state) {
    if (!cur) return;
    ch.state = state;
    ch.durS = uint32_t((uint64_t(ch.count) * ch.rateMs) / 1000);
    acc_.toHeader(ch);
    cur->flush();
    writeMeta(curId, ch);
  }
  void flushBuf() {
    if (!cur || bufLen == 0) return;
    if (freeBytes() < MIN_RUN_FREE) { // flash is full: close cleanly, keep what we have
      cur->write(buf, bufLen);
      bufLen = 0; bufN = 0;
      full_ = true;
      writeHeader(ST_CLOSED);
      delete cur; cur = nullptr;
      return;
    }
    cur->write(buf, bufLen);
    cur->flush();
    bufLen = 0; bufN = 0;
  }

  void recoverOne(uint16_t id) {
    char path[24];
    pathFor(path, sizeof path, id);
    IFile *f = fs.open(path, 'r');
    if (!f) return;
    Header h;
    int64_t sz = f->size();
    bool ok = f->read(&h, sizeof h) == sizeof h && headerOk(h);
    if (!ok) { delete f; fs.remove(path); metaPath(path, sizeof path, id); fs.remove(path); return; }
    Header m;
    if (readMeta(id, m) && m.state != ST_OPEN) { delete f; return; } // closed properly
    uint32_t n = countFromSize(h, uint64_t(sz));
    if (n < 2) { // empty stub
      delete f;
      fs.remove(path);
      metaPath(path, sizeof path, id);
      fs.remove(path);
      return;
    }
    // keep the name from the last meta write if there is one
    if (readMeta(id, m)) memcpy(h.name, m.name, sizeof h.name);
    Acc a;
    f->seek(HDR);
    uint8_t rec[FIX + 2 * MAXC];
    for (uint32_t i = 0; i < n; i++) {
      if (f->read(rec, h.recSize) != h.recSize) { n = i; break; }
      Point p;
      decode(rec, h.cells, p);
      a.add(p, h.rateMs / 1000.f);
    }
    delete f;
    h.count = n;
    h.durS = uint32_t((uint64_t(n) * h.rateMs) / 1000);
    h.state = ST_RECOVERED;
    a.toHeader(h);
    writeMeta(id, h);
  }

  bool bgHead(uint8_t i, BgHead &hd, int64_t &sz) {
    char path[16];
    bgPath(path, sizeof path, i);
    IFile *f = fs.open(path, 'r');
    if (!f) return false;
    sz = f->size();
    bool ok = f->read(&hd, sizeof hd) == sizeof hd && hd.magic == BG_MAGIC;
    delete f;
    return ok;
  }
  uint32_t bgFileRecs(uint8_t i) {
    BgHead hd;
    int64_t sz;
    if (!bgHead(i, hd, sz) || sz <= int64_t(BG_HDR)) return 0;
    return uint32_t((sz - BG_HDR) / BG_REC);
  }
  // k = 0 older file, k = 1 newer file
  uint8_t bgOrder(int k) { return k == 0 ? uint8_t(bgCur ^ 1) : bgCur; }
  void bgInit() {
    BgHead h0, h1;
    int64_t s0 = 0, s1 = 0;
    bool o0 = bgHead(0, h0, s0), o1 = bgHead(1, h1, s1);
    if (o0 && o1) { bgCur = h1.seq > h0.seq ? 1 : 0; bgSeq = h1.seq > h0.seq ? h1.seq : h0.seq; }
    else if (o0) { bgCur = 0; bgSeq = h0.seq; }
    else if (o1) { bgCur = 1; bgSeq = h1.seq; }
    else { bgCur = 0; bgSeq = 1; }
  }
};

} // namespace rec
