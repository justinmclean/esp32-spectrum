// From the repository: c++ -std=c++17 -O2 -Wall -Ifirmware/src test/preamble_test.cpp firmware/src/preamble.cpp -o /tmp/preamble_test && /tmp/preamble_test
// Builds snapshots as the receiver gives them (40 MSPS, 10-bit I and Q) with real 802.15.4 packets,
// Bluetooth LE packets, Wi-Fi and steady carriers in them, and checks which findPreamble() finds.
#include <cassert>
#include <functional>
#include <cmath>
#include <complex>
#include <cstdio>
#include <random>
#include <vector>
#include "preamble.h"

typedef std::complex<double> C;
static std::mt19937 rng(1);
static const int N = 16380;
static const double RATE = 40e6;

// 802.15.4 at 2.4 GHz: each 4-bit symbol is 32 chips at 2 Mchip/s, O-QPSK with half-sine pulses.
static const char *SYMBOL0 = "11011001110000110101001000101110";
static int chip(int symbol, int c) {
  int v = SYMBOL0[((c - 4 * (symbol & 7)) % 32 + 32) % 32] - '0';
  if (symbol >= 8 && (c & 1)) v ^= 1;   // symbols 8 to 15 invert the odd chips
  return v ? 1 : -1;
}

// A packet: preamble (8 x symbol 0), the start byte 0xA7, then random symbols. Returns its samples.
static std::vector<C> zigbee(int dataSymbols) {
  std::vector<int> symbols(8, 0);
  symbols.push_back(7), symbols.push_back(10);
  std::uniform_int_distribution<int> any(0, 15);
  for (int k = 0; k < dataSymbols; k++) symbols.push_back(any(rng));
  const int perChip = 20;   // 0.5 us
  std::vector<C> out(symbols.size() * 32 * perChip + perChip, 0);
  for (size_t s = 0; s < symbols.size(); s++)
    for (int c = 0; c < 32; c++) {
      const int start = (s * 32 + c) * perChip;   // each pulse lasts two chips
      for (int k = 0; k < 2 * perChip; k++) {
        const double p = sin(M_PI * k / (2 * perChip)) * chip(symbols[s], c);
        if (start + k < (int)out.size()) out[start + k] += (c & 1) ? C(0, p) : C(p, 0);
      }
    }
  return out;
}

// Bluetooth LE 1M: GFSK at 1 Msym/s, 250 kHz deviation, starting 0xAA then random bits.
static std::vector<C> bluetooth(int bits, int symbolRate = 1000000) {
  std::vector<int> b;
  for (int k = 0; k < 8; k++) b.push_back(k & 1);
  std::bernoulli_distribution coin(0.5);
  for (int k = 0; k < bits; k++) b.push_back(coin(rng));
  const int per = RATE / symbolRate;
  std::vector<double> f(b.size() * per);
  for (size_t k = 0; k < f.size(); k++) f[k] = b[k / per] ? 1 : -1;
  // Gaussian filter, BT 0.5, roughly
  std::vector<double> g(f.size(), 0);
  const int span = per;
  for (size_t k = 0; k < f.size(); k++) {
    double s = 0, w = 0;
    for (int j = -span; j <= span; j++) {
      const double t = (double)j / per, ww = exp(-t * t / (2 * 0.17));
      if (k + j < f.size()) s += ww * f[k + j], w += ww;
    }
    g[k] = s / w;
  }
  std::vector<C> out(f.size());
  double phase = 0;
  for (size_t k = 0; k < f.size(); k++) {
    phase += 2 * M_PI * 0.25 * symbolRate / 1e6 * 1e6 * g[k] / RATE;
    out[k] = std::polar(1.0, phase);
  }
  return out;
}

// Wi-Fi: the short training pattern (0.8 us repeats, 8 us), then noise-like OFDM 16.6 MHz wide.
static std::vector<C> wifi(int us) {
  std::normal_distribution<double> g(0, 1);
  std::vector<C> stf(32);
  for (auto &v : stf) v = C(g(rng), g(rng));
  std::vector<C> out(us * 40, 0);
  for (int k = 0; k < 320; k++) out[k] = stf[k % 32];
  for (int k = 320; k < (int)out.size(); k++) {
    out[k] = C(g(rng), g(rng));
  }
  return out;
}

struct Source { std::vector<C> wave; double startUs, mhz, db; };

// A snapshot tuned to 0 MHz, with noise at 0 dB and the sources at their offsets, packed as the
// receiver packs them.
static std::vector<uint32_t> snapshot(const std::vector<Source> &sources, double spikeDb = 20) {
  std::normal_distribution<double> g(0, 1);
  std::uniform_real_distribution<double> u(0, 2 * M_PI);
  std::vector<C> x(N);
  const double unit = 6;   // noise, in counts of the 10-bit converter
  for (auto &v : x) v = unit * C(g(rng), g(rng)) / sqrt(2.0);
  const C spike = std::polar(unit * pow(10, spikeDb / 20), u(rng));
  for (auto &v : x) v += spike;
  for (const Source &s : sources) {
    const double amp = unit * pow(10, s.db / 20), err = (u(rng) / M_PI - 1) * 0.1;   // +-100 kHz
    const C start = std::polar(1.0, u(rng));
    const int first = lround(s.startUs * 40);
    for (size_t k = 0; k < s.wave.size(); k++) {
      const long at = first + (long)k;
      if (at < 0 || at >= N) continue;
      x[at] += amp * s.wave[k] * start * std::polar(1.0, 2 * M_PI * (s.mhz + err) * 1e6 * at / RATE);
    }
  }
  std::vector<uint32_t> out(N);
  for (int k = 0; k < N; k++) {
    const int i = std::max(-512L, std::min(511L, lround(x[k].real())));
    const int q = std::max(-512L, std::min(511L, lround(x[k].imag())));
    out[k] = ((uint32_t)(i & 1023) << 10) | (uint32_t)(q & 1023) | (40u << 20);
  }
  return out;
}

static int count(int tries, double channel, std::function<std::vector<Source>()> make, float *best = nullptr) {
  int found = 0;
  for (int t = 0; t < tries; t++) {
    const auto s = snapshot(make());
    const PreambleResult r = findPreamble(s.data(), N, channel);
    found += r.found;
    if (best && r.repeat > *best) *best = r.repeat;
  }
  return found;
}

int main() {
  std::uniform_real_distribution<double> when(-40, 320);   // preamble start, us: 80 us or more inside
  const int T = 300;
  float most = 0;

  int n = count(T, 4, [&] { return std::vector<Source>{}; }, &most);
  printf("noise only: %d of %d, best %.2f\n", n, T, most);
  assert(n == 0);

  for (double db : {6.0, 10.0, 20.0, 35.0}) {
    n = count(T, 4, [&] { return std::vector<Source>{{zigbee(20), when(rng), 4, db}}; });
    printf("Zigbee at %2.0f dB: %d of %d found\n", db, n, T);
    assert(n > T * (db < 8 ? 0.6 : 0.95));
  }

  most = 0;
  n = count(T, 4, [&] { return std::vector<Source>{{bluetooth(400), when(rng) - 100, 4, 30}}; }, &most);
  printf("Bluetooth LE 1M on it at 30 dB: %d of %d, best %.2f\n", n, T, most);
  assert(n == 0);
  most = 0;
  n = count(T, 4, [&] { return std::vector<Source>{{bluetooth(800, 2000000), when(rng) - 100, 4, 30}}; }, &most);
  printf("Bluetooth LE 2M on it at 30 dB: %d of %d, best %.2f\n", n, T, most);
  assert(n == 0);

  most = 0;
  n = count(T, 4, [&] { return std::vector<Source>{{std::vector<C>(N, 1), 0, 4.3, 30}}; }, &most);
  printf("steady carrier at 30 dB: %d of %d, best %.2f\n", n, T, most);
  assert(n == 0);

  most = 0;
  n = count(T, 4, [&] { return std::vector<Source>{{wifi(400), when(rng) - 50, 4 + 3, 25}}; }, &most);
  printf("Wi-Fi over it at 25 dB: %d of %d, best %.2f\n", n, T, most);
  assert(n == 0);

  // A packet on the channel 5 MHz away: strong enough, it is heard here too, so the firmware gives a
  // find to whichever channel is loudest. Here, check this channel's power is the lower one.
  int louder = 0;
  for (int t = 0; t < 100; t++) {
    const auto s = snapshot({{zigbee(20), when(rng), 9, 40}});
    louder += findPreamble(s.data(), N, 9).power > findPreamble(s.data(), N, 4).power;
  }
  printf("Zigbee 5 MHz away at 40 dB: its own channel louder in %d of 100\n", louder);
  assert(louder == 100);

  // The channel 1 MHz from the tuned frequency, as each tuning has, with the receiver's spike.
  n = count(T, -1, [&] { return std::vector<Source>{{zigbee(20), when(rng), -1, 10}}; });
  printf("Zigbee at 10 dB, 1 MHz from the spike: %d of %d found\n", n, T);
  assert(n > T * 0.95);

  printf("all passed\n");
}
