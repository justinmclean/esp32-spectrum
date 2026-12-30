// SPDX-License-Identifier: GPL-3.0-or-later
// Which of the 10 DECT channels (cordless home phones, 1880 to 1900 MHz) are in use. A base sends a
// burst of about 0.37 ms on its channel every 10 ms, even when no one is on the phone, so a snapshot
// catches it now and then. Nothing is decoded: it can't tell bases apart.
#pragma once
#include <stdint.h>

class DectActivity {
 public:
  // 1893 is almost exactly between channels 2 and 3, so no channel is near the receiver's own spike,
  // and channel 9 is still inside the receive filter.
  static const int CHANNELS = 10, TUNE_MHZ = 1893;
  static constexpr float WIDTH_MHZ = 0.9f;   // measured across the middle of each 1.728 MHz channel
  static constexpr float SPIKE_MHZ = 0.45f;  // and never this close to the tuned frequency
  static float channelMhz(int ch) { return 1897.344f - 1.728f * ch; }

  void begin();
  // One snapshot, cut into short FFTs: the power in each channel, in dB, for each FFT in turn.
  // db[f * CHANNELS + ch].
  void add(const float *db, int ffts, uint32_t nowMs);

  bool learning() const { return snapshots_ < LEARN; }
  bool inUse(int ch, uint32_t nowMs) const;    // a burst within the last RECENT_MS
  int channelsInUse(uint32_t nowMs) const;
  float strength(int ch) const { return strength_[ch]; }   // dB above the noise, of recent bursts
  uint32_t lastSeen(int ch) const { return seen_[ch]; }    // 0 if never
  // Snapshots with a burst on this channel in the last RECENT_MS: one stray hit and a base heard
  // steadily both make a channel in use, and this tells them apart.
  int bursts(int ch, uint32_t nowMs) const;

  static const int LEARN = 20, RECENT_MS = 5000;
  static const int MOST_BURSTS = 80;   // more than the snapshots in RECENT_MS, about 13 a second
  static constexpr float BURST_DB = 10;

 private:
  float noise_[CHANNELS], strength_[CHANNELS];
  uint32_t seen_[CHANNELS];
  uint32_t times_[CHANNELS][MOST_BURSTS];   // when bursts were seen, a ring, newest at next_ - 1
  int next_[CHANNELS];
  int snapshots_;
};
