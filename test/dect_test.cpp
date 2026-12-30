// SPDX-License-Identifier: GPL-3.0-or-later
// From the repository: c++ -std=c++17 -Wall -Ifirmware/src test/dect_test.cpp firmware/src/dect.cpp -o /tmp/dect_test && /tmp/dect_test
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <random>
#include "dect.h"

static std::mt19937 rng(1);
static const int FFTS = 31;             // 512-point FFTs in a 0.4 ms snapshot
static const double FFT_MS = 0.0128;
static float db[FFTS * DectActivity::CHANNELS];

// A burst of 0.368 ms in a slot that starts at offset ms into every 10 ms frame.
struct Burst { int ch; double offset; float db; };

// Something wide, over every channel at once, from FFT `from` for `count` FFTs, as the board sees
// now and then. -1 for none.
static int wideFrom = -1, wideCount = 0;
static float wideDb = 0;

// One snapshot taken at time t ms: each channel's power per FFT, noise near -60 dB. A channel's
// power is the mean of about 12 bins, of which about 6 are independent after the window, so it
// swings as much as the board's does: one FFT alone can be 10 dB over the quietest.
static void snap(double t, const Burst *bursts, int n) {
  std::exponential_distribution<float> noise(1);
  for (int f = 0; f < FFTS; f++)
    for (int ch = 0; ch < DectActivity::CHANNELS; ch++) {
      float sum = 0;
      for (int k = 0; k < 6; k++) sum += noise(rng);
      float p = powf(10, -6.0f) * sum / 6;
      const double at = fmod(t + f * FFT_MS, 10);
      for (int i = 0; i < n; i++)
        if (bursts[i].ch == ch && at >= bursts[i].offset && at < bursts[i].offset + 0.368) p += powf(10, (-60 + bursts[i].db) / 10);
      if (wideFrom >= 0 && f >= wideFrom && f < wideFrom + wideCount) p += powf(10, (-60 + wideDb) / 10);
      db[f * DectActivity::CHANNELS + ch] = 10 * log10f(p);
    }
}

int main() {
  DectActivity d;
  d.begin();
  std::uniform_real_distribution<double> jitter(0, 5);
  double t = 0;
  auto run = [&](double seconds, const Burst *b, int n) {
    for (double end = t + seconds * 1000; t < end; t += 75 + jitter(rng)) {   // about 13 snapshots a second
      snap(t, b, n);
      d.add(db, FFTS, (uint32_t)t);
    }
  };
  // Quiet: nothing in use.
  run(10, nullptr, 0);
  assert(!d.learning());
  assert(d.channelsInUse((uint32_t)t) == 0);

  // One idle base: a beacon on channel 3, 25 dB up.
  Burst base[] = {{3, 1.2, 25}};
  run(10, base, 1);
  printf("one base: %d in use, channel 3 at %.1f dB\n", d.channelsInUse((uint32_t)t), d.strength(3));
  assert(d.channelsInUse((uint32_t)t) == 1 && d.inUse(3, (uint32_t)t));
  assert(d.strength(3) > 20 && d.strength(3) < 30);
  // A steady base is caught by several snapshots in 5 s, about one in 13.
  printf("one base: %d bursts in the last 5 s\n", d.bursts(3, (uint32_t)t));
  assert(d.bursts(3, (uint32_t)t) >= 2);
  for (int ch = 0; ch < DectActivity::CHANNELS; ch++) if (ch != 3) assert(d.bursts(ch, (uint32_t)t) == 0);

  // A call on another base: down and up slots 5 ms apart on channel 7, weaker.
  Burst call[] = {{3, 1.2, 25}, {7, 2.5, 15}, {7, 7.5, 15}};
  run(10, call, 3);
  printf("with a call: %d in use, channel 7 at %.1f dB\n", d.channelsInUse((uint32_t)t), d.strength(7));
  assert(d.channelsInUse((uint32_t)t) == 2 && d.inUse(7, (uint32_t)t));

  // The call ends: channel 7 goes quiet within RECENT_MS, the base stays.
  run(6, base, 1);
  assert(d.channelsInUse((uint32_t)t) == 1 && !d.inUse(7, (uint32_t)t) && d.inUse(3, (uint32_t)t));

  // Something wide now and then, over all channels: part of a snapshot, or all of it. It isn't DECT,
  // and the base on channel 3 is still seen.
  {
    DectActivity w;
    w.begin();
    std::uniform_int_distribution<int> start(0, FFTS - 1), length(4, FFTS), loud(10, 27);
    t = 0;
    for (int k = 0; t < 30000; k++, t += 77) {
      wideFrom = k % 3 == 0 ? start(rng) : -1;
      if (k % 9 == 0) wideFrom = 0, wideCount = FFTS;   // the whole snapshot
      else wideCount = length(rng);
      wideDb = loud(rng);
      snap(t, base, 1);
      w.add(db, FFTS, (uint32_t)t);
    }
    wideFrom = -1;
    printf("with something wide: %d in use\n", w.channelsInUse((uint32_t)t));
    assert(w.channelsInUse((uint32_t)t) == 1 && w.inUse(3, (uint32_t)t));
  }

  // One stray burst makes a channel in use for 5 s, but its count says it was one.
  {
    DectActivity s;
    s.begin();
    t = 0;
    for (; t < 3000; t += 77) { snap(t, nullptr, 0); s.add(db, FFTS, (uint32_t)t); }
    Burst once[] = {{5, fmod(t, 10), 25}};   // lined up with this snapshot
    snap(t, once, 1);
    s.add(db, FFTS, (uint32_t)t);
    for (double end = t + 2000; t < end;) { t += 77; snap(t, nullptr, 0); s.add(db, FFTS, (uint32_t)t); }
    printf("one stray burst: in use %d, %d burst\n", s.inUse(5, (uint32_t)t), s.bursts(5, (uint32_t)t));
    assert(s.inUse(5, (uint32_t)t) && s.bursts(5, (uint32_t)t) == 1);
    t += 4000;
    assert(!s.inUse(5, (uint32_t)t) && s.bursts(5, (uint32_t)t) == 0);
  }

  // Nothing is invented over a long quiet spell.
  DectActivity q;
  q.begin();
  t = 0;
  for (; t < 600000; t += 77) { snap(t, nullptr, 0); q.add(db, FFTS, (uint32_t)t); assert(q.channelsInUse((uint32_t)t) == 0); }
  printf("all passed\n");
}
