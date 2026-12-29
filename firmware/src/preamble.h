// SPDX-License-Identifier: GPL-3.0-or-later
// Looks for the start of an 802.15.4 packet (Zigbee, Thread, Matter) in one channel of a snapshot.
// Every such packet starts the same way: one 16 us symbol, the same in every packet, sent 8 times.
// So for 128 us the channel repeats itself exactly every 16 us. Noise, Bluetooth and Wi-Fi data
// don't. A plain carrier, such as the board's own lines, or Wi-Fi's training pattern, repeats every
// 16 us too, but also every 8 us, which the 802.15.4 symbol doesn't. Comparing the channel with
// itself also means a radio's frequency error doesn't matter. Nothing after the preamble is read.
#pragma once
#include <stdint.h>

struct PreambleResult {
  float repeat;   // the best match with itself 16 us earlier, 0 to 1, where 8 us earlier doesn't match
  float half;     // the match 8 us earlier, where repeat is best
  float power;    // the channel's mean power, for comparing it with its neighbours
  bool found;
};

// samples: n words straight from the receiver at 40 MSPS (I in bits 10-19, Q in bits 0-9),
// offsetMhz: the channel's middle less the tuned frequency.
PreambleResult findPreamble(const uint32_t *samples, int n, float offsetMhz);

// Real packets score 0.96 or more, with about 0.25 at 8 us, even 3 dB over the noise. Bluetooth tops
// out near 0.66 in the tests, and once reached 0.74 with 0.45 at 8 us on the board.
static const float PREAMBLE_REPEAT = 0.9f, PREAMBLE_HALF = 0.35f;
