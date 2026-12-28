// SPDX-License-Identifier: GPL-3.0-or-later
// Finds thin lines that never change, which are nearly always the board's own noise, and takes them
// out of the picture. It works on a copy: the raw spectrum is left alone.
#pragma once
#include <stdint.h>

class NoiseLines {
 public:
  static const int MOST = 96;
  void reset();
  // Learns from one raw snapshot, and writes it to out with the known lines levelled off.
  // db: dB per bin, lowest frequency first, not smoothed or held. out can be null to only learn,
  // but must not be db. Returns how many lines were taken out.
  int clean(const float *db, float *out, int bins, float centreMhz, float spanMhz);
  // Is there a known line within this distance?
  bool lineAt(float mhz, float within = 0.12f) const;
  int count() const;                        // confirmed lines so far
  bool line(int index, float *mhz) const;   // index 0 to MOST - 1, false if that one is unused
  // The quietest background seen, for telling a wide signal from an empty band. Reset after a gain change.
  float quietDb() const { return quiet_; }
  // The board's two known patterns. Returns 40, 48 or 0.
  static int pattern(float mhz, float within = 0.12f);

 private:
  struct Line { float mhz, level; uint8_t score; bool sure; };
  Line lines_[MOST];
  float quiet_;
};
