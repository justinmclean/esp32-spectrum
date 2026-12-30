// From the repository: c++ -std=c++17 -Wall -Ifirmware/src test/zigbee_test.cpp firmware/src/zigbee.cpp -o /tmp/zigbee_test && /tmp/zigbee_test
// Simulates snapshots of the Zigbee band, 31 FFTs of 12.8 us each, about 25 a second and four in a
// row at each tuning, with Zigbee packets, Wi-Fi frames and Bluetooth hopping, and checks how busy
// ZigbeeActivity finds each channel. Telling Zigbee from Bluetooth is preamble_test's job.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
#include "zigbee.h"

static std::mt19937 rng(1);
static const int FFTS = 31;
static const double FFT_MS = 0.0128, EVERY_MS = 40;
typedef ZigbeeActivity Z;

struct Burst { double from, to, mhz, width; float db; };   // ms, and what it covers

// The bursts on air from `from` to `to` ms.
struct Air {
  int zigbee = -1;              // channel index with a network on it
  double zigbeePerSecond = 0;
  bool wifi = false;            // Wi-Fi channel 6, 2437 MHz
  double bluetoothDuty = 0;     // share of 625 us slots in use, each on a random 1 MHz channel
  std::vector<Burst> bursts;
  void fill(double from, double to) {
    std::uniform_real_distribution<double> u(0, 1);
    for (double t = from; t < to; t += 0.625)
      if (u(rng) < bluetoothDuty) bursts.push_back({t, t + 0.4, 2402.0 + (int)(u(rng) * 79), 1, 22});
    if (zigbee >= 0) {
      std::exponential_distribution<double> gap(zigbeePerSecond / 1000);
      for (double t = from + gap(rng); t < to; t += gap(rng))
        bursts.push_back({t, t + 0.5 + u(rng) * 3.5, Z::channelMhz(zigbee), 2, 25});
    }
    if (wifi)
      for (double t = from; t < to;) {
        const double len = 0.2 + u(rng) * 1.8;
        if (u(rng) < 0.3) bursts.push_back({t, t + len, 2437, 20, 20});
        t += len + 0.1;
      }
  }
};

static float db[FFTS * Z::PER_TUNE * Z::PARTS];

// One snapshot at tuning tune starting at t ms.
static void snap(Air &air, int tune, double t) {
  air.bursts.clear();
  air.fill(t - 5, t + 1);
  std::exponential_distribution<float> noise(1);
  for (int f = 0; f < FFTS; f++) {
    const double at = t + f * FFT_MS;
    for (int k = 0; k < Z::PER_TUNE; k++) {
      const float mid = Z::channelMhz(tune * Z::PER_TUNE + k);
      const float centre[Z::PARTS] = {mid, mid - Z::GAP_MHZ, mid + Z::GAP_MHZ};
      const float half[Z::PARTS] = {Z::WIDTH_MHZ / 2, 0.5f, 0.5f};
      for (int p = 0; p < Z::PARTS; p++) {
        float sum = 0;
        for (int s = 0; s < 6; s++) sum += noise(rng);
        float power = 1e-6f * sum / 6;
        for (const Burst &b : air.bursts)
          if (at >= b.from && at < b.to && fabs(b.mhz - centre[p]) < b.width / 2 + half[p] * 0.5)
            power += 1e-6f * powf(10, b.db / 10);
        db[(f * Z::PER_TUNE + k) * Z::PARTS + p] = 10 * log10f(power);
      }
    }
  }
}

static Z run(Air air, int snapshots) {
  Z z;
  z.begin();
  double t = 0;
  for (int n = 0; n < snapshots; n++, t += EVERY_MS) {
    const int tune = n / 4 % Z::TUNES;
    snap(air, tune, t);
    z.add(tune, db, FFTS);
  }
  return z;
}

static void show(const char *what, const Z &z) {
  printf("%-28s", what);
  for (int i = 0; i < Z::CHANNELS; i++) printf(" %4.1f%s", 100 * z.busy(i), z.wifi(i) > 0.05f ? "w" : " ");
  printf("\n");
}

int main() {
  const int N = 6000;   // 4 minutes
  Air quiet;
  Z z = run(quiet, N);
  show("quiet", z);
  assert(!z.learning());
  for (int i = 0; i < Z::CHANNELS; i++) assert(z.busy(i) < 0.01f && z.wifi(i) < 0.01f);

  Air wifi;
  wifi.wifi = true;
  z = run(wifi, N);
  show("Wi-Fi on 6", z);
  for (int i = 0; i < Z::CHANNELS; i++) {
    const bool under = fabsf(Z::channelMhz(i) - 2437) < 9;
    assert(under ? z.wifi(i) > 0.1f : z.wifi(i) < 0.01f);
    assert(z.busy(i) < 0.02f);
  }

  Air bt;
  bt.bluetoothDuty = 0.5;
  z = run(bt, N);
  show("Bluetooth, half the slots", z);

  Air net;
  net.zigbee = 4;   // channel 15
  net.zigbeePerSecond = 30;
  net.bluetoothDuty = 0.3;
  net.wifi = true;
  z = run(net, N);
  show("Zigbee on 15, BT and Wi-Fi", z);
  for (int i = 0; i < Z::CHANNELS; i++) if (i != 4) assert(z.busy(i) < z.busy(4) / 3);

  net.zigbee = 14;   // channel 25, next to Bluetooth's busiest end
  net.wifi = false;
  z = run(net, N);
  show("Zigbee on 25 and BT", z);
  for (int i = 0; i < Z::CHANNELS; i++) if (i != 14) assert(z.busy(i) < z.busy(14) / 3);

  // Finds and the best score count from when a channel turns green, so one find stands out.
  {
    Z h;
    h.begin();
    h.heard(4, 1000, 0.95f);
    assert(h.heardLately(4, 2000) && h.finds(4) == 1 && h.bestScore(4) == 0.95f);
    h.heard(4, 60000, 0.98f);
    h.heard(4, 120000, 0.92f);
    assert(h.finds(4) == 3 && h.bestScore(4) == 0.98f && h.heardCount(4) == 3);
    const uint32_t later = 120000 + Z::HEARD_MS + 1;   // gone out, then one find
    assert(!h.heardLately(4, later));
    h.heard(4, later, 0.91f);
    assert(h.finds(4) == 1 && h.bestScore(4) == 0.91f && h.heardCount(4) == 4);
    assert(h.finds(5) == 0 && h.bestScore(5) == 0);
    printf("finds: reset after going out, best %.2f\n", h.bestScore(4));
  }

  printf("all passed\n");
}
