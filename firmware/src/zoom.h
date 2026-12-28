// SPDX-License-Identifier: GPL-3.0-or-later
// Zoom for the spectrum view: 24, 12, 6 or 3 MHz across the screen. A longer FFT gives real extra
// detail, about 20 kHz a step, not just a bigger picture. The sample rate stays at 40 MS/s, because
// a slower one would fold nearby towers into the view.
#pragma once
#include <math.h>

class ZoomView {
 public:
  static const int WIDTH = 320, LOWEST = 1831, HIGHEST = 2799;

  void begin(float mhz) { middle_ = mhz; step_ = 0; settle(); }
  // One step in, centred on this frequency. False if already all the way in.
  bool in(float mhz) { if (step_ == 3) return false; step_++; middle_ = mhz; settle(); return true; }
  bool out() { if (!step_) return false; step_--; settle(); return true; }
  void move(float mhz) { middle_ += mhz; settle(); }  // for the - and + buttons, try span() / 4

  float span() const { return 24.0f / (1 << step_); }
  float middle() const { return middle_; }
  float left() const { return middle_ - span() / 2; }
  float right() const { return middle_ + span() / 2; }
  int tuneMhz() const { return tune_; }  // retune, and drop the next capture, whenever this changes
  int fftSize() const { return step_ == 0 ? 512 : step_ == 1 ? 1024 : 2048; }

  float mhzAt(float x) const { return left() + x * span() / WIDTH; }
  int xAt(float mhz) const { return (int)lroundf((mhz - left()) * WIDTH / span()); }

  // One level per screen column from a snapshot: the strongest bin in it, or a line between two bins.
  void columns(const float *db, int bins, float centreMhz, float captureMhz, float *column) const {
    const float perBin = captureMhz / bins, low = centreMhz - captureMhz / 2;
    for (int x = 0; x < WIDTH; x++) {
      const float a = (mhzAt(x - 0.5f) - low) / perBin - 0.5f, b = (mhzAt(x + 0.5f) - low) / perBin - 0.5f;
      const int first = (int)ceilf(a), last = (int)ceilf(b) - 1;
      if (last < 0 || a > bins - 1) { column[x] = -200; continue; }
      if (last >= first) {
        float top = -200;
        for (int i = first < 0 ? 0 : first; i <= last && i < bins; i++) if (db[i] > top) top = db[i];
        column[x] = top;
      } else {
        const float at = (a + b) / 2;
        int i = (int)floorf(at);
        i = i < 0 ? 0 : i > bins - 2 ? bins - 2 : i;
        column[x] = db[i] + (db[i + 1] - db[i]) * (at - i);
      }
    }
  }

 private:
  float middle_ = 1890;
  int step_ = 0, tune_ = 1890;
  void settle() {
    if (middle_ < LOWEST) middle_ = LOWEST;
    if (middle_ > HIGHEST) middle_ = HIGHEST;
    // Close in, tune off to one side so the receiver's centre spike isn't in the picture.
    float t = middle_;
    if (step_ >= 2) t = middle_ - 5 < LOWEST ? middle_ + 5 : middle_ - 5;
    tune_ = (int)lroundf(t);
    if (step_ == 0) middle_ = tune_;
  }
};
