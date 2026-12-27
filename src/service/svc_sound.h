// What the service tool sounds like: short chimes made on the spot plus recorded
// Thai phrases. Pure code - Mixer::render() fills samples, svc_audio.h sends them
// to the speaker and test/svc_test.cpp writes them to WAV files.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#ifdef BATTLAB_ES3C40
#include "svc_voice.h"
#endif

namespace svc {
enum Snd : uint8_t { SND_NONE, SND_TICK, SND_NO, SND_READY, SND_LINKED, SND_LOST, SND_SAVED, SND_FAILED, SND_CELL, SND_PARAM, SND_OFF, SND_FINE, SND_LOAD, SND_DONE, SND_COUNT };

#ifdef BATTLAB_ES3C40
class Mixer {
public:
  static const int RATE = 24000;
  bool talk = true;
  int gain = 0; // 0..256
  // a phrase that is already waiting is not added again; news about a write or the link comes first
  void play(uint8_t id) {
    if (id == SND_TICK) { bell_[3].strike(1900, 900, .40f); return; }
    if (id <= SND_NONE || id >= SND_COUNT) return;
    if (id == SND_LOST || id == SND_SAVED || id == SND_FAILED) n_ = 0;
    if (id == SND_NO && (now_ || n_)) return; // something is being said already
    for (int i = 0; i < n_; i++) if (q_[i] == id) return;
    if (n_ < 4) q_[n_++] = id;
  }
  void stop() { n_ = 0; now_ = 0; for (Bell &b : bell_) b.left = 0; }
  bool busy() const { return now_ || n_ || bell_[3].left; }
  void render(int16_t *o, int n) {
    for (int i = 0; i < n; i++) {
      if (!now_ && n_) { now_ = q_[0]; memmove(q_, q_ + 1, --n_); at_ = 0; v_ = Voice(); clip_ = talk ? clipOf(now_) : -1; }
      float s = 0;
      if (now_) {
        const Chime &c = CHIME[now_]; int end = 0;
        for (int k = 0; k < 3 && c.f[k]; k++) { if (at_ == k * c.gap * (RATE / 1000)) bell_[k].strike(c.f[k], c.fall, c.a); end = (k + 1) * c.gap * (RATE / 1000); }
        const int say = end + RATE / 12;
        if (clip_ >= 0 && at_ >= say) { s += voice(); if (v_.n >= VOICE[clip_].n) clip_ = -1; }
        else if (clip_ < 0 && at_ >= end + RATE / 2 && at_ >= quiet_) now_ = 0;
        if (clip_ >= 0) quiet_ = at_ + RATE / 5; // a breath between two phrases
        at_++; if (!now_) quiet_ = 0;
      }
      for (Bell &b : bell_) if (b.left) s += b.next();
      s = s * gain * (32767 / 256.f);
      o[i] = s > 32767 ? 32767 : s < -32768 ? -32768 : int16_t(s);
    }
  }

private:
  struct Chime { uint16_t f[3]; uint8_t gap; uint16_t fall; float a; };
  struct Voice { uint32_t n = 0; int p = 0, i = 0; } v_;
  // Struck bell: a sine and its octave that die away, stepped by recurrence (two multiplications a
  // sample; calling sin() here took longer than real time on the board). fall in 0.1/s
  struct Bell {
    int left = 0, age = 0; float a1, a2, b1, b2, p0, p1, q0, q1;
    void strike(float f, int fall, float a) {
      const float w = 6.2831853f * f / RATE, r = std::exp(-fall * .1f / RATE);
      a1 = 2 * r * std::cos(w); a2 = -r * r; p1 = 0; p0 = -std::sin(w) / r * a * .8f;
      b1 = 2 * r * std::cos(2 * w); b2 = a2; q1 = 0; q0 = -std::sin(2 * w) / r * a * .2f;
      left = int(62.f * RATE / fall); age = 0; // down to 1/500
    }
    float next() {
      const float p = p1, q = q1;
      p1 = a1 * p + a2 * p0; p0 = p; q1 = b1 * q + b2 * q0; q0 = q; left--;
      return age < 48 ? (p + q) * (age++ / 48.f) : p + q;
    }
  } bell_[4];
  static const Chime CHIME[SND_COUNT];
  uint8_t q_[4] = {0}, now_ = 0; int n_ = 0, at_ = 0, clip_ = -1, quiet_ = 0;
  static int clipOf(uint8_t id) {
    switch (id) {
      case SND_READY: return VC_READY; case SND_LINKED: return VC_LINKED; case SND_LOST: return VC_LOST;
      case SND_SAVED: return VC_SAVED; case SND_FAILED: return VC_FAILED; case SND_CELL: return VC_CELL;
      case SND_PARAM: return VC_PARAM; case SND_OFF: return VC_OFF; case SND_FINE: return VC_FINE;
      case SND_LOAD: return VC_LOAD; case SND_DONE: return VC_DONE;
    }
    return -1;
  }
  float voice() { // IMA ADPCM, one sample
    static const int16_t STEP[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
    static const int8_t IDX[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
    if (v_.n >= VOICE[clip_].n) return 0;
    const uint32_t b = VOICE[clip_].at + (v_.n >> 1);
    const uint8_t two = VOICE_DATA[b >> 2] >> (b & 3) * 8, c = v_.n & 1 ? two >> 4 : two & 15;
    v_.n++;
    int st = STEP[v_.i], d = st >> 3;
    if (c & 4) d += st; if (c & 2) d += st >> 1; if (c & 1) d += st >> 2;
    v_.p += c & 8 ? -d : d; v_.p = v_.p > 32767 ? 32767 : v_.p < -32768 ? -32768 : v_.p;
    v_.i += IDX[c & 7]; v_.i = v_.i < 0 ? 0 : v_.i > 88 ? 88 : v_.i;
    return v_.p / 32768.f;
  }
};
// rising = good, falling = bad, the same note twice = look at this
const Mixer::Chime Mixer::CHIME[SND_COUNT] = {
    {{0, 0, 0}, 0, 0, 0}, {{0, 0, 0}, 0, 0, 0}, {{440, 330, 0}, 90, 160, .45f}, {{784, 988, 1319}, 95, 80, .36f}, {{880, 1319, 0}, 95, 80, .40f}, {{784, 523, 0}, 130, 80, .45f},
    {{1047, 1568, 0}, 90, 80, .40f}, {{494, 370, 0}, 150, 80, .50f}, {{1175, 1175, 1175}, 120, 170, .50f}, {{1175, 1175, 0}, 120, 170, .45f}, {{1175, 1175, 0}, 120, 170, .45f},
    {{1319, 0, 0}, 110, 80, .36f}, {{784, 1047, 0}, 95, 80, .40f}, {{1047, 784, 0}, 95, 80, .40f}};
#endif
} // namespace svc
