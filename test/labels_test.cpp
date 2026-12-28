// SPDX-License-Identifier: GPL-3.0-or-later
// From the repository: c++ -std=c++17 -Wall -Ifirmware/src test/labels_test.cpp firmware/src/labels.cpp firmware/src/lines.cpp firmware/src/phones.cpp -o /tmp/labels_test && /tmp/labels_test
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <functional>
#include <random>
#include "labels.h"
#include "zoom.h"

static std::mt19937 rng(1);
static int N = 512;
static float db[2048], out[2048];
typedef std::function<float(float, int)> Signal;
static Signal none = [](float, int) { return 0.f; };

static bool boardLine(float f) {
  for (float m : {1872.f, 1920.f, 1968.f, 2016.f, 2064.f, 2112.f, 2160.f, 1840.f, 1880.f, 1960.f, 2000.f, 2080.f, 2120.f, 2440.f, 2480.f, 1907.3f, 1911.8f})
    if (fabsf(f - m) < 0.05f) return true;
  return false;
}
static void snap(float centre, Signal s, int k) {
  static std::exponential_distribution<float> noise(1);
  for (int i = 0; i < N; i++) {
    const float off = (i + 0.5f) * 40 / N - 20, f = centre + off;
    float power = (1 + s(f, k)) * noise(rng);
    if (boardLine(f)) power += 60;
    if (fabsf(off) < 0.05f) power += 1000;
    db[i] = -70 + 10 * log10f(power / (1 + powf(off / 11, 12)) + 1e-6f);
  }
}
static float at(const float *v, float centre, float mhz) {
  float best = -999;
  for (int i = 0; i < N; i++) if (fabsf(centre + (i + 0.5f) * 40 / N - 20 - mhz) < 0.1f && v[i] > best) best = v[i];
  return best;
}
static Signal block(float from, float to, float power, int every = 1) {
  return [=](float f, int k) { return f > from && f < to && k % every == 0 ? power : 0.f; };
}

int main() {
  // Learns the board's lines and flattens them, and doesn't invent others.
  NoiseLines n;
  n.reset();
  for (int c : {1845, 1870, 1890, 1909, 1930, 1955, 1975, 2006, 2050, 2070, 2120, 2150, 2440, 2475})
    for (int k = 0; k < 60; k++) { snap(c, none, k); n.clean(db, out, N, c, 40); }
  float m;
  printf("lines:");
  for (int i = 0; i < NoiseLines::MOST; i++) if (n.line(i, &m)) { printf(" %.1f", m); assert(boardLine(m) || boardLine(m - .04f) || boardLine(m + .04f)); }
  printf("\n");
  for (float f : {1840.f, 1872.f, 1880.f, 1907.3f, 1911.8f, 1920.f, 1968.f, 2016.f, 2064.f, 2080.f, 2480.f}) assert(n.lineAt(f));
  float before = 0, after = 0;
  for (int k = 0; k < 50; k++) { snap(1909, none, k); n.clean(db, out, N, 1909, 40); before += at(db, 1909, 1907.3f) / 50; after += at(out, 1909, 1907.3f) / 50; }
  printf("1907.3 line %.0f dB before, %.0f after\n", before, after);
  assert(before - after > 14);

  // An hour or so of plain noise, and of a tower, must not turn into lines.
  for (Signal s : {none, block(1941, 1959, 60)}) {
    NoiseLines q; q.reset();
    for (int k = 0; k < 40000; k++) { snap(1950, s, k); q.clean(db, nullptr, N, 1950, 40); }
    printf("long run: %d lines\n", q.count());
    assert(q.count() == 1 && q.lineAt(1960));  // the one real line, just past the tower's edge
  }

  // Real signals come through untouched: a tower, a pulsing DECT burst and a flickering thin one.
  for (Signal s : {block(1861, 1879, 50), block(1886.4f, 1887.6f, 60, 5), block(1889, 1889.2f, 200, 3)}) {
    NoiseLines q = n;
    double lost = 0; int looked = 0;
    for (int k = 0; k < 300; k++) {
      snap(1883, s, k); q.clean(db, out, N, 1883, 40);
      for (int i = 0; i < N; i++) { float f = 1883 + (i + .5f) * 40 / N - 20; if (s(f, k) > 0 && !boardLine(f) && fabsf(f - 1872) > .3f && fabsf(f - 1883) > .3f) { lost += db[i] - out[i]; looked++; } }
    }
    printf("signal lost %.3f dB\n", lost / looked);
    assert(lost / looked < 0.05);
  }

  // A line that goes away is forgotten.
  NoiseLines g; g.reset();
  for (int k = 0; k < 60; k++) { snap(1890, block(1893, 1893.1f, 300), k); g.clean(db, out, N, 1890, 40); }
  for (int k = 0; k < 60; k++) { snap(1890, none, k); g.clean(db, out, N, 1890, 40); }
  assert(!g.lineAt(1893.05f));

  // Tap on things, up to 0.8 MHz out.
  struct { const char *want; int city; float centre, tap; Signal s; } taps[] = {
      {"Optus tower", 0, 1870, 1873.5f, block(1861, 1879, 60)},
      {"Vodafone tower", 1, 1845, 1841.5f, block(1835.5f, 1849.5f, 60)},
      {"Telstra tower", 0, 1835, 1829, block(1825.7f, 1839.3f, 60)},
      {"Board noise", 0, 1890, 1872.4f + 6.9f, none},
      {"Board noise", 0, 2006, 2016.5f, none},
      {"Board noise, probably", 0, 1909, 1907.9f, none},
      {"DECT channel 6", 0, 1890, 1887.6f, block(1886.4f, 1887.55f, 60, 9)},
      {"DECT channel 0", 0, 1892, 1896.8f, block(1896.8f, 1897.9f, 60, 13)},
      {"Phone on Telstra", 0, 1930, 1927, block(1924, 1933, 100, 2)},
      {"Phone on Vodafone", 1, 1930, 1927, block(1924, 1933, 100, 2)},
      {"Phone on Optus", 0, 2560, 2556, block(2553, 2557, 100, 3)},
      {"Ghost, probably", 0, 2050, 2054, block(2048, 2057, 60, 7)},
      {"Fixed or TV link, maybe", 0, 2035, 2031, block(2027, 2034, 60)},
      {"Wi-Fi, about channel 6", 0, 2437, 2440.4f, block(2428.5f, 2445.5f, 100, 4)},
      {"Bluetooth, probably", 0, 2475, 2479.7f, block(2479.2f, 2480.8f, 300, 8)},
      {"Bluetooth or Zigbee", 0, 2450, 2455, block(2454, 2455.2f, 300, 8)},
      {"Receiver's centre spike", 0, 1890, 1890.5f, none},
      {"Nothing stands out", 0, 1950, 1945, none},
      {"Board noise, probably", 0, 2230, 2225, block(2225.3f, 2225.4f, 400)},  // not learned yet
      {"Phone on Vodafone", 0, 1970, 1968, block(1965, 1972, 100, 4)},          // board line in the middle
  };
  int wrong = 0;
  for (auto &t : taps) {
    int right = 0;
    static PeakLabeller p;
    for (int go = 0; go < 25; go++) {
      p.begin(t.city, t.tap);
      int k = go;
      do { snap(t.centre, t.s, k++); n.clean(db, out, N, t.centre, 40); } while (!p.add(out, N, t.centre, 40, n));
      right += !strcmp(p.label().title, t.want);
      if (strcmp(p.label().title, t.want) && right == go) printf("   got \"%s\" %.1f, %.1f wide\n", p.label().title, p.label().mhz, p.label().width);
    }
    printf("%2d/25 %-26s %s (%.1f MHz, %.1f wide)\n", right, t.want, p.label().detail, p.label().mhz, p.label().width);
    wrong += right < 24;
  }
  assert(!wrong);

  // Zoom: a tap goes in one step around that spot, and the ends of the tuning range are respected.
  ZoomView z;
  z.begin(1890);
  assert(z.span() == 24 && z.fftSize() == 512 && z.tuneMhz() == 1890);
  float was = z.span();
  while (z.in(1897.3f)) {
    assert(z.span() == was / 2 && z.left() <= 1897.3f && z.right() >= 1897.3f);
    assert(z.left() >= z.tuneMhz() - 12.01f && z.right() <= z.tuneMhz() + 12.01f);
    assert(fabsf(z.mhzAt(z.xAt(1897.3f)) - 1897.3f) < 0.01f);
    was = z.span();
  }
  assert(z.span() == 3 && z.fftSize() == 2048 && fabsf(z.middle() - 1897.3f) < 0.01f);
  assert(z.tuneMhz() < z.left() - 1);  // keeps the centre spike out of the picture
  for (float f : {1800.f, 1832.f, 2798.f, 2900.f}) {
    z.begin(f); while (z.in(f)) {}
    assert(z.tuneMhz() >= 1831 && z.tuneMhz() <= 2799 && z.right() <= z.tuneMhz() + 12.01f && z.left() >= z.tuneMhz() - 12.01f);
    while (z.out()) {}
    assert(z.span() == 24 && z.tuneMhz() >= 1831 && z.tuneMhz() <= 2799);
  }

  // At full zoom two thin signals 100 kHz apart are separate, and lines are still found and labelled.
  N = 2048;
  z.begin(1890); z.in(1887); z.in(1887); z.in(1887);
  float col[ZoomView::WIDTH], hold[ZoomView::WIDTH];
  for (float &h : hold) h = -999;
  NoiseLines fine; fine.reset();
  for (int k = 0; k < 60; k++) {
    snap(z.tuneMhz(), [](float f, int) { return fabsf(f - 1886.9f) < .02f || fabsf(f - 1887.0f) < .02f ? 300.f : 0.f; }, k);
    fine.clean(db, out, N, z.tuneMhz(), 40);
    z.columns(db, N, z.tuneMhz(), 40, col);
    for (int x = 0; x < ZoomView::WIDTH; x++) if (col[x] > hold[x]) hold[x] = col[x];
  }
  const float p1 = hold[z.xAt(1886.9f)], dip = hold[z.xAt(1886.95f)], p2 = hold[z.xAt(1887.0f)];
  printf("zoomed: %.0f, %.0f, %.0f dB\n", p1, dip, p2);
  assert(p1 > dip + 8 && p2 > dip + 8 && fine.lineAt(1880));
  static PeakLabeller zp;
  zp.begin(0, 1887.2f);
  int k = 0;
  do { snap(1884, block(1886.4f, 1887.55f, 60, 6), k++); fine.clean(db, out, N, 1884, 40); } while (!zp.add(out, N, 1884, 40, fine));
  assert(!strcmp(zp.label().title, "DECT channel 6"));

  // Every frequency in every city gets a name that fits on the screen.
  Label l;
  for (int c = 0; c < PHONE_CITIES; c++) for (float f = 1800; f < 2800; f += 0.3f)
    for (float w : {0.f, .5f, 1.5f, 8.f, 20.f}) for (float on : {.1f, .5f, 1.f}) for (bool line : {false, true}) {
      l = {}; labelFor(c, f, w, on, line, 1900, &l); assert(l.title[0] && l.detail[0] && strlen(l.title) < 28 && strlen(l.detail) < 48);
    }
  puts("all passed");
}
