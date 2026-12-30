// SPDX-License-Identifier: GPL-3.0-or-later
// How busy each of the 16 Zigbee channels (11 to 26, 2405 to 2480 MHz, 5 MHz apart) is, and which
// have had a Zigbee packet heard on them. Busy: a narrow burst, the middle of the channel up and the
// gaps either side not, in a snapshot. Bluetooth makes those too, so busy alone doesn't make a channel
// Zigbee. Wi-Fi is 20 MHz wide and lifts the gaps as well, so it is counted apart. Heard: the start of
// an 802.15.4 packet was found there (preamble.h), which only Zigbee, Thread and Matter send.
#pragma once
#include <stdint.h>

class ZigbeeActivity {
 public:
  static const int CHANNELS = 16, FIRST = 11;   // index i is Zigbee channel FIRST + i
  // Four tunings, four channels each. Tuning is in whole MHz, so each is 1 MHz above a channel: the
  // gaps stay clear of the receiver's own spike, and that channel loses only a sliver of its middle.
  static const int TUNES = 4, PER_TUNE = CHANNELS / TUNES;
  static constexpr float WIDTH_MHZ = 1.6f;   // measured across the middle of each 2 MHz channel
  static constexpr float GAP_MHZ = 2.5f;     // the gaps either side, 1 MHz wide, halfway to the next
  static constexpr float SPIKE_MHZ = 0.45f;  // never this close to the tuned frequency
  static float channelMhz(int i) { return 2405.0f + 5.0f * i; }
  static int tuneMhz(int t) { return 2411 + 20 * t; }

  // What add() takes for each FFT: the power in dB in the middle of each of the tuning's channels,
  // then in the gap below and the gap above it.
  enum Part { MIDDLE, BELOW, ABOVE, PARTS };

  void begin();
  // One snapshot at tuning t, cut into short FFTs: db[(f * PER_TUNE + k) * PARTS + part] for its
  // channel k, which is index t * PER_TUNE + k.
  void add(int t, const float *db, int ffts);

  bool learning() const;
  float busy(int i) const { return busy_[i]; }   // share of recent snapshots with a narrow burst
  float wifi(int i) const { return wifi_[i]; }   // and with something wide
  int looks(int i) const { return looks_[i]; }
  // A packet start was found on channel index i, matching itself this well (PreambleResult::repeat).
  void heard(int i, uint32_t nowMs, float score = 1);
  bool heardLately(int i, uint32_t nowMs) const { return lastHeard_[i] && nowMs - lastHeard_[i] < HEARD_MS; }
  uint32_t lastHeard(int i) const { return lastHeard_[i]; }   // 0 if never
  int heardCount(int i) const { return heardCount_[i]; }
  // Since the channel last turned green: how many finds, and the best score. A channel stays green
  // for HEARD_MS after one find, so these say whether that rests on one find or many.
  int finds(int i) const { return finds_[i]; }
  float bestScore(int i) const { return best_[i]; }

  static const int LEARN = 12;                  // snapshots per tuning before it counts anything
  static constexpr float BURST_DB = 10, GAP_DB = 5;
  static constexpr float RECENT = 1.0f / 300;   // weight of each snapshot: about the last 300 count
  static const uint32_t HEARD_MS = 10 * 60 * 1000;   // a network can go minutes between finds

 private:
  float noise_[CHANNELS][PARTS], busy_[CHANNELS], wifi_[CHANNELS];
  int looks_[CHANNELS], heardCount_[CHANNELS], finds_[CHANNELS];
  float best_[CHANNELS];
  uint32_t lastHeard_[CHANNELS];
};
