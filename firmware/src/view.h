// Presets, tuning steps, and turning a spectrum into screen columns. No hardware here.
#pragma once
#include <algorithm>
#include <cmath>
#include "receiver.h"
#include "screen.h"
#include "spectrum.h"

static const Preset PRESETS[] = {
  {1845, "Band 3 tower"}, {1855, "Band 3 traffic"}, {2140, "Band 1 tower"}, {2437, "Wi-Fi ch 6"},
  {2450, "Microwave oven"}, {2480, "Bluetooth"}, {2625, "Starlink try"}, {2650, "Band 7 tower"},
};
static const int PRESET_COUNT = sizeof PRESETS / sizeof PRESETS[0];

static inline const char *labelFor(unsigned mhz) {
  for (const Preset &p : PRESETS) if (p.mhz == mhz) return p.label;
  return "";
}

// The next preset above mhz, or below it, going round at the ends.
static inline unsigned nextPreset(unsigned mhz) {
  for (const Preset &p : PRESETS) if (p.mhz > mhz) return p.mhz;
  return PRESETS[0].mhz;
}
static inline unsigned previousPreset(unsigned mhz) {
  for (int i = PRESET_COUNT - 1; i >= 0; i--) if (PRESETS[i].mhz < mhz) return PRESETS[i].mhz;
  return PRESETS[PRESET_COUNT - 1].mhz;
}

static inline unsigned stepped(unsigned mhz, int by) {
  return std::clamp((int)mhz + by, (int)RECEIVER_MIN_MHZ, (int)RECEIVER_MAX_MHZ);
}

// The middle VIEW_MHZ of a 40 MHz power spectrum as dBFS columns, and its noise floor: the
// level a fifth of the columns sit under. Interpolates, as there are slightly fewer bins, and
// draws across the tuned frequency itself, where the receiver leaves a spike of its own.
static inline float toColumns(float *power, float *column) {
  const int middle = SPECTRUM_BINS / 2;
  for (int i = -1; i <= 1; i++)
    power[middle + i] = power[middle - 2] + (i + 2) / 4.0f * (power[middle + 2] - power[middle - 2]);
  const float bins = SPECTRUM_BINS * VIEW_MHZ / 40, first = (SPECTRUM_BINS - bins) / 2;
  for (int x = 0; x < TRACE_POINTS; x++) {
    float at = first + (x + 0.5f) * bins / TRACE_POINTS;
    int i = (int)at;
    float f = at - i;
    column[x] = spectrum_dbfs(power[i] + f * (power[i + 1] - power[i]));
  }
  float sorted[TRACE_POINTS];
  std::copy(column, column + TRACE_POINTS, sorted);
  std::nth_element(sorted, sorted + TRACE_POINTS / 5, sorted + TRACE_POINTS);
  return sorted[TRACE_POINTS / 5];
}
