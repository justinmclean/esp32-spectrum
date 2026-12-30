// SPDX-License-Identifier: GPL-3.0-or-later
#include "zigbee.h"
#include <algorithm>
#include <cmath>

static const int SLICES = 4;   // FFTs averaged, 51 us: a packet fills them, a flicker of noise doesn't
static const int MAX_FFTS = 64;

void ZigbeeActivity::begin() {
  for (auto &n : noise_) std::fill(n, n + PARTS, 0.0f);
  std::fill(busy_, busy_ + CHANNELS, 0.0f);
  std::fill(wifi_, wifi_ + CHANNELS, 0.0f);
  std::fill(looks_, looks_ + CHANNELS, 0);
  std::fill(heardCount_, heardCount_ + CHANNELS, 0);
  std::fill(finds_, finds_ + CHANNELS, 0);
  std::fill(best_, best_ + CHANNELS, 0.0f);
  std::fill(lastHeard_, lastHeard_ + CHANNELS, 0u);
}

void ZigbeeActivity::heard(int i, uint32_t now, float score) {
  if (!now) now = 1;   // 0 means never
  if (!heardLately(i, now)) finds_[i] = 0, best_[i] = 0;   // green again after going out: start afresh
  lastHeard_[i] = now;
  heardCount_[i]++;
  finds_[i]++;
  best_[i] = score > best_[i] ? score : best_[i];
}

bool ZigbeeActivity::learning() const {
  for (int i = 0; i < CHANNELS; i++)
    if (looks_[i] < LEARN) return true;
  return false;
}

void ZigbeeActivity::add(int t, const float *db, int ffts) {
  if (t < 0 || t >= TUNES || ffts < SLICES + 2 || ffts > MAX_FFTS) return;
  const int windows = ffts - SLICES + 1;
  for (int k = 0; k < PER_TUNE; k++) {
    const int i = t * PER_TUNE + k;
    // Each part's level over SLICES FFTs at a time.
    float level[MAX_FFTS][PARTS];
    for (int w = 0; w < windows; w++)
      for (int p = 0; p < PARTS; p++) {
        float sum = 0;
        for (int s = 0; s < SLICES; s++) sum += powf(10, db[((w + s) * PER_TUNE + k) * PARTS + p] / 10);
        level[w][p] = 10 * log10f(sum / SLICES);
      }

    // The noise: the quietest stretch of each snapshot, coming down quickly and going up slowly. A
    // packet can fill a whole snapshot, so this is learnt over many of them.
    for (int p = 0; p < PARTS; p++) {
      float low = 1e9f;
      for (int w = 0; w < windows; w++) if (std::isfinite(level[w][p])) low = std::min(low, level[w][p]);
      if (low > 1e8f) continue;
      float &n = noise_[i][p];
      if (!looks_[i]) n = low;
      else if (low < n) n += 0.3f * (low - n);
      else n += 0.02f * (low - n);
    }
    looks_[i]++;
    if (looks_[i] <= LEARN) continue;

    // Narrow: the middle is up and neither gap is. Wide: the middle is up and a gap is too.
    bool narrow = false, wide = false;
    for (int w = 0; w < windows; w++) {
      if (!std::isfinite(level[w][MIDDLE]) || level[w][MIDDLE] < noise_[i][MIDDLE] + BURST_DB) continue;
      const bool gaps = level[w][BELOW] > noise_[i][BELOW] + GAP_DB || level[w][ABOVE] > noise_[i][ABOVE] + GAP_DB;
      (gaps ? wide : narrow) = true;
    }
    busy_[i] += RECENT * ((narrow ? 1.0f : 0.0f) - busy_[i]);
    wifi_[i] += RECENT * ((wide ? 1.0f : 0.0f) - wifi_[i]);
  }
}
