// SPDX-License-Identifier: GPL-3.0-or-later
#include "dect.h"
#include <algorithm>
#include <cmath>
#include <math.h>

static const int SLICES = 4;     // FFTs averaged, 51 us: a burst fills them, a flicker of noise doesn't
static const int MAX_FFTS = 64;
static const float WIDE_DB = 6;  // this far up on this many channels at once is something wide, not DECT
static const int WIDE_CHANNELS = 4;

void DectActivity::begin() {
  std::fill(noise_, noise_ + CHANNELS, 0.0f);
  std::fill(strength_, strength_ + CHANNELS, 0.0f);
  std::fill(seen_, seen_ + CHANNELS, 0u);
  for (auto &t : times_) std::fill(t, t + MOST_BURSTS, 0u);
  std::fill(next_, next_ + CHANNELS, 0);
  snapshots_ = 0;
}

void DectActivity::add(const float *db, int ffts, uint32_t now) {
  if (ffts < SLICES + 2 || ffts > MAX_FFTS) return;
  if (!now) now = 1;   // 0 means never
  const int windows = ffts - SLICES + 1;

  // Each channel's level over SLICES FFTs at a time, and its quietest single FFT.
  float level[MAX_FFTS][CHANNELS], quietest[CHANNELS];
  for (int ch = 0; ch < CHANNELS; ch++) {
    quietest[ch] = 1e9f;
    for (int f = 0; f < ffts; f++)
      if (std::isfinite(db[f * CHANNELS + ch])) quietest[ch] = std::min(quietest[ch], db[f * CHANNELS + ch]);
    for (int w = 0; w < windows; w++) {
      float sum = 0;
      for (int k = 0; k < SLICES; k++) sum += powf(10, db[(w + k) * CHANNELS + ch] / 10);
      level[w][ch] = 10 * log10f(sum / SLICES);   // not finite if a value wasn't: skipped below
    }
  }

  // The noise: the quietest stretch of each snapshot, coming down quickly and going up slowly.
  for (int ch = 0; ch < CHANNELS; ch++) {
    float low = 1e9f;
    for (int w = 0; w < windows; w++) if (std::isfinite(level[w][ch])) low = std::min(low, level[w][ch]);
    if (low > 1e8f) continue;
    float &n = noise_[ch];
    if (!snapshots_) n = low;
    else if (low < n) n += 0.3f * (low - n);
    else n += 0.02f * (low - n);
  }
  snapshots_++;
  if (learning()) return;

  // A DECT burst is on one channel. A stretch where many go up together is something wider, so it
  // doesn't count for any of them.
  bool wide[MAX_FFTS];
  for (int w = 0; w < windows; w++) {
    int up = 0;
    for (int ch = 0; ch < CHANNELS; ch++) up += level[w][ch] > noise_[ch] + WIDE_DB;
    wide[w] = up >= WIDE_CHANNELS;
  }
  for (int ch = 0; ch < CHANNELS; ch++) {
    float high = -1e9f;
    for (int w = 0; w < windows; w++)
      if (!wide[w] && std::isfinite(level[w][ch])) high = std::max(high, level[w][ch]);
    // It has to stand out from the noise, and from the quietest part of its own snapshot, as a burst
    // never fills a whole one.
    const float n = noise_[ch];
    if (high > n + BURST_DB && high > quietest[ch] + BURST_DB) {
      // The strongest lately: it eases down 1 dB a burst, so one loud burst doesn't stay for ever.
      strength_[ch] = inUse(ch, now) ? std::max(high - n, strength_[ch] - 1) : high - n;
      seen_[ch] = now;
      times_[ch][next_[ch]] = now;
      next_[ch] = (next_[ch] + 1) % MOST_BURSTS;
    }
  }
}

bool DectActivity::inUse(int ch, uint32_t now) const { return seen_[ch] && now - seen_[ch] < RECENT_MS; }

int DectActivity::bursts(int ch, uint32_t now) const {
  int n = 0;
  for (uint32_t t : times_[ch]) n += t && now - t < RECENT_MS;
  return n;
}

int DectActivity::channelsInUse(uint32_t now) const {
  int n = 0;
  for (int ch = 0; ch < CHANNELS; ch++) n += inUse(ch, now);
  return n;
}
