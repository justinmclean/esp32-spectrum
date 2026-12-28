// SPDX-License-Identifier: GPL-3.0-or-later
// Says what a peak probably is, from its frequency, its width and how often it is there.
// Australian bands, for the CoreS3's range of about 1.8 to 2.8 GHz. A best guess, not an identification.
#pragma once
#include "lines.h"
#include "phones.h"

struct Label {
  char title[40];    // "Optus tower"
  char detail[64];   // "1860-1880, always on"
  float mhz;         // the middle of what was found
  float width;       // MHz, 0 if nothing was found
  float present;     // 0 to 1, share of snapshots it was in
};

class PeakLabeller {
 public:
  static const int SNAPSHOTS = 40, MAX_BINS = 2048;
  void begin(int city, float tapMhz);  // the finger can be up to 1 MHz out
  // Feed it snapshots cleaned by the same NoiseLines until it returns true, so that a real signal wins
  // over a line beside it. Don't retune while it is working.
  bool add(const float *cleaned, int bins, float centreMhz, float spanMhz, const NoiseLines &lines);
  bool working() const { return left_ > 0; }
  const Label &label() const { return label_; }

 private:
  int city_, left_ = 0, bins_;
  float tap_, centre_, span_;
  float mean_[MAX_BINS];
  uint8_t on_[MAX_BINS];
  Label label_ = {};
  void finish(const NoiseLines &lines);
};

// The naming on its own. line: a thin line that never changes.
void labelFor(int city, float mhz, float width, float present, bool line, float centreMhz, Label *label);
