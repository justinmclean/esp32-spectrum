// SPDX-License-Identifier: GPL-3.0-or-later
// From the repository: c++ -std=c++17 -Wall -Ifirmware/src test/scan_test.cpp firmware/src/scan.cpp firmware/src/labels.cpp firmware/src/lines.cpp firmware/src/phones.cpp -o /tmp/scan_test && /tmp/scan_test
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <functional>
#include <random>
#include "scan.h"

static std::mt19937 rng(1);
static const int N = 512;
static float db[N];
typedef std::function<float(float, int)> Signal;

// The board's own lines, as in labels_test.cpp, and the receiver's spike at the tuned frequency.
static bool boardLine(float f) {
  for (float m : {1872.f, 1920.f, 1968.f, 2016.f, 2064.f, 2112.f, 2160.f, 1840.f, 1880.f, 1960.f, 2000.f, 2080.f, 2120.f, 2440.f, 2480.f, 1907.3f})
    if (fabsf(f - m) < 0.05f) return true;
  return false;
}
static void snap(float tune, const Signal &s, int k) {
  std::exponential_distribution<float> noise(1);
  const float centre = tune - 20.0f / N;
  for (int i = 0; i < N; i++) {
    const float off = (i + 0.5f) * 40 / N - 20, f = centre + off;
    float power = (1 + s(f, k)) * noise(rng);
    if (boardLine(f)) power += 60;
    if (fabsf(f - tune) < 0.05f) power += 1000;
    db[i] = -70 + 10 * log10f(power / (1 + powf(off / 11, 12)) + 1e-6f);
  }
}

static const Found *at(const Found *list, int n, float mhz) {
  for (int i = 0; i < n; i++) if (mhz >= list[i].from - 0.5f && mhz <= list[i].to + 0.5f) return &list[i];
  return nullptr;
}

int main() {
  // Towers across a block edge, Wi-Fi that comes and goes, a Bluetooth advert channel now and then.
  Signal air = [](float f, int k) {
    if (f > 2130.5f && f < 2149.5f) return 60.f;                 // Optus band 1, across 2143
    if (f > 2670.5f && f < 2689.5f) return 200.f;                // Optus band 7
    if (f > 2428 && f < 2446 && k % 2 == 0) return 100.f;        // Wi-Fi channel 6
    if (f > 2401.5f && f < 2402.5f && k % 4 == 1) return 300.f;  // Bluetooth
    return 0.f;
  };
  Scanner s;
  s.begin(PHONE_SYDNEY_MELBOURNE);
  assert(s.tuneMhz() == 1843);
  int k = 0, blocks = 0;
  while (s.sweep() < 3) {
    const int tune = s.tuneMhz();
    snap(tune, air, k++);
    if (s.add(db, N, tune - 20.0f / N, 40)) blocks++;
  }
  assert(blocks == 3 * Scanner::BLOCKS);

  const Found *list;
  const int n = s.found(&list);
  printf("%d found:\n", n);
  for (int i = 0; i < n; i++)
    printf("  %7.1f-%7.1f %5.1f dB %.2f  %s, %s\n", list[i].from, list[i].to, list[i].db, list[i].present,
           list[i].label.title, list[i].label.detail);
  for (int i = 1; i < n; i++) assert(list[i - 1].db >= list[i].db);   // strongest first

  // Both towers, each in one piece and named.
  const Found *t1 = at(list, n, 2140), *t7 = at(list, n, 2680);
  assert(t1 && t7);
  assert(!strcmp(t1->label.title, "Optus tower") && !strcmp(t7->label.title, "Optus tower"));
  assert(t1->to - t1->from > 17 && t1->to - t1->from < 21);
  assert(t7->to - t7->from > 17 && t7->to - t7->from < 21);
  // Wi-Fi and Bluetooth.
  const Found *w = at(list, n, 2437), *b = at(list, n, 2402);
  assert(w && !strncmp(w->label.title, "Wi-Fi", 5));
  assert(b && !strncmp(b->label.title, "Bluetooth", 9));
  // No board lines, no receiver spikes, nothing invented in the empty parts.
  for (int i = 0; i < n; i++) {
    assert(strncmp(list[i].label.title, "Board noise", 11) && strncmp(list[i].label.title, "Receiver", 8));
    const float m = (list[i].from + list[i].to) / 2;
    assert((m > 2129 && m < 2151) || (m > 2669 && m < 2691) || (m > 2400 && m < 2448));
  }
  // The picture: the towers stand out, a crystal line doesn't.
  assert(s.columns()[s.xAt(2140)] > 15 && s.columns()[s.xAt(2680)] > 20);
  // An empty column sits a few dB up, as it shows the strongest of about 40 bins.
  for (float line : {1920.f, 2000.f}) {
    const float here = s.columns()[s.xAt(line)];
    const float near = (s.columns()[s.xAt(line - 9)] + s.columns()[s.xAt(line + 9)]) / 2;
    assert(here < near + 2.5f && here < 9);
  }
  for (int x = 0; x < Scanner::COLUMNS; x++) assert(s.columns()[x] > -100);

  // A signal that goes away leaves the list after a few sweeps.
  Signal quiet = [](float, int) { return 0.f; };
  while (s.sweep() < 7) {
    const int tune = s.tuneMhz();
    snap(tune, quiet, k++);
    s.add(db, N, tune - 20.0f / N, 40);
  }
  printf("after it went quiet: %d found\n", s.found(&list));
  assert(s.found(&list) == 0);
  printf("all passed\n");
}
