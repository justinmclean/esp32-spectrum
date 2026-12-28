// Presets, and the noise floor of a spectrum. No hardware here.
#pragma once
#include <algorithm>
#include <cmath>
#include "screen.h"

static const Preset PRESETS[] = {
  {1845, "Band 3 lower"}, {1860, "Band 3 upper"}, {2140, "Band 1 tower"}, {2437, "Wi-Fi ch 6"},
  {2450, "Microwave oven"}, {2480, "Bluetooth"}, {2625, "Starlink try"}, {2660, "Band 7 tower"},
};
static const int PRESET_COUNT = sizeof PRESETS / sizeof PRESETS[0];

static inline const char *presetName(unsigned mhz) {
  for (const Preset &p : PRESETS) if (p.mhz == mhz) return p.label;
  return "";
}

// The noise floor: the level a fifth of the bins within VIEW_MHZ / 2 of the tuned frequency sit
// under. db is the whole 40 MHz, lowest first, with the tuned frequency at bin bins / 2.
static inline float noiseFloor(const float *db, int bins) {
  static float sorted[1280];   // 2048 bins * 24 / 40, and a little over
  const int half = (int)(bins * VIEW_MHZ / 80), from = bins / 2 - half, n = 2 * half;
  std::copy(db + from, db + from + n, sorted);
  std::nth_element(sorted, sorted + n / 5, sorted + n);
  return sorted[n / 5];
}
