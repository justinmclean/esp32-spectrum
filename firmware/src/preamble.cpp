// SPDX-License-Identifier: GPL-3.0-or-later
#include "preamble.h"
#include <cmath>

static const int DECIMATE = 10;          // 40 MSPS down to 4
static const int LAG = 64, HALF = 32;    // 16 us and 8 us at 4 MSPS
static const int WINDOW = 256;           // 64 us: four repeats
static const int MOST = 16380 / DECIMATE + 1;
static const int TURN = 400;             // the mixing table's length: whole turns for any 0.1 MHz

static inline int sampleI(uint32_t w) { return (int32_t)(w << 12) >> 22; }
static inline int sampleQ(uint32_t w) { return (int32_t)(w << 22) >> 22; }

// Plain floats throughout: std::complex multiplies through a slow library call on the ESP32.
PreambleResult findPreamble(const uint32_t *samples, int n, float offsetMhz) {
  PreambleResult r = {0, 0, 0, false};
  static float dr[MOST], di[MOST], cosT[TURN], sinT[TURN];
  static float tableMhz = 1e9f;
  if (n > 16380) n = 16380;

  // The mixer, which moves the channel to the middle: a table of whole turns, so no drift.
  if (offsetMhz != tableMhz) {
    tableMhz = offsetMhz;
    for (int k = 0; k < TURN; k++) {
      const float a = -2 * (float)M_PI * offsetMhz * k / 40;
      cosT[k] = cosf(a), sinT[k] = sinf(a);
    }
  }

  // Take out the receiver's own DC, mix, and filter down to about +-1.5 MHz with two running sums
  // of 10 (the second takes neighbouring channels down about 30 dB).
  int32_t ti = 0, tq = 0;
  for (int k = 0; k < n; k++) ti += sampleI(samples[k]), tq += sampleQ(samples[k]);
  const float mi = (float)ti / n, mq = (float)tq / n;
  float r1r[DECIMATE] = {}, r1i[DECIMATE] = {}, r2r[DECIMATE] = {}, r2i[DECIMATE] = {};
  float s1r = 0, s1i = 0, s2r = 0, s2i = 0;
  int m = 0;
  for (int k = 0, j = 0, t = 0; k < n; k++) {
    const float xi = sampleI(samples[k]) - mi, xq = sampleQ(samples[k]) - mq;
    const float yr = xi * cosT[t] - xq * sinT[t], yi = xi * sinT[t] + xq * cosT[t];
    if (++t == TURN) t = 0;
    s1r += yr - r1r[j], s1i += yi - r1i[j];
    r1r[j] = yr, r1i[j] = yi;
    s2r += s1r - r2r[j], s2i += s1i - r2i[j];
    r2r[j] = s1r, r2i[j] = s1i;
    if (++j == DECIMATE) {
      j = 0;
      if (k >= 2 * DECIMATE && m < MOST) dr[m] = s2r, di[m] = s2i, m++;
    }
  }
  if (m < LAG + WINDOW) return r;

  // The match with itself LAG and HALF back, over WINDOW at a time.
  float total = 0;
  for (int k = 0; k < m; k++) total += dr[k] * dr[k] + di[k] * di[k];
  r.power = total / m;
  float a16r = 0, a16i = 0, a8r = 0, a8i = 0, e = 0, e16 = 0, e8 = 0;
  auto add = [&](int k, float sign) {
    const int p = k - LAG, h = k - HALF;
    a16r += sign * (dr[k] * dr[p] + di[k] * di[p]), a16i += sign * (di[k] * dr[p] - dr[k] * di[p]);
    a8r += sign * (dr[k] * dr[h] + di[k] * di[h]), a8i += sign * (di[k] * dr[h] - dr[k] * di[h]);
    e += sign * (dr[k] * dr[k] + di[k] * di[k]);
    e16 += sign * (dr[p] * dr[p] + di[p] * di[p]);
    e8 += sign * (dr[h] * dr[h] + di[h] * di[h]);
  };
  for (int k = LAG; k < m; k++) {
    add(k, 1);
    if (k < LAG + WINDOW) continue;
    add(k - WINDOW, -1);
    const float repeat2 = (a16r * a16r + a16i * a16i) / (e * e16 + 1e-9f);
    const float half2 = (a8r * a8r + a8i * a8i) / (e * e8 + 1e-9f);
    if (half2 < PREAMBLE_HALF * PREAMBLE_HALF && repeat2 > r.repeat * r.repeat) r.repeat = sqrtf(repeat2), r.half = sqrtf(half2);
  }
  r.found = r.repeat > PREAMBLE_REPEAT;
  return r;
}
