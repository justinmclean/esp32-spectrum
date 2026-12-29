// SPDX-License-Identifier: GPL-3.0-or-later
// Sweeps the whole range in 24 MHz blocks, draws one picture of it, and keeps a list of what stands
// out, each with a best-guess name. No hardware here: give it snapshots, and retune when tuneMhz()
// changes.
#pragma once
#include "labels.h"

struct Found {
  float from, to;    // MHz
  float db;          // strongest, in dB above that block's noise
  float present;     // 0 to 1, the most snapshots in a block it was in
  int sweep;         // the last sweep it was seen in
  Label label;
};

class Scanner {
 public:
  static const int LOWEST = 1831, HIGHEST = 2799, BLOCK = 24, BLOCKS = 41, SNAPSHOTS = 4,
                   COLUMNS = 320, MOST = 32, MAX_BINS = 512;
  void begin(int city);
  void setCity(int city);
  int tuneMhz() const;              // retune, and drop the next capture, whenever this changes
  int block() const { return block_; }
  int sweep() const { return sweep_; }
  // One snapshot: dB per bin across the capture, lowest first, as in NoiseLines::clean. True when
  // that was the last for this block, so tuneMhz() has moved on.
  bool add(const float *db, int bins, float centreMhz, float spanMhz);
  const float *columns() const { return column_; }   // dB above the noise, -100 where not seen yet
  int found(const Found **list) const;                // strongest first
  float mhzAt(float x) const { return LOWEST + x * (HIGHEST - LOWEST) / (float)COLUMNS; }
  int xAt(float mhz) const;

 private:
  int city_, block_, sweep_, taken_;
  float floor_;
  float max_[MAX_BINS];             // the strongest each bin was, smoothed, in dB
  uint8_t on_[MAX_BINS];            // snapshots each bin stood out in
  float column_[COLUMNS];
  Found found_[MOST];
  int count_;
  void finish(int bins, float centre, float span);
  void keep(float from, float to, float db, float present, float tune);
};
