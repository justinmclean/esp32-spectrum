// SPDX-License-Identifier: GPL-3.0-or-later
#include "labels.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// Tower blocks from esp32-tower-compare's places.h (ACMA register, 24 December 2026).
struct Tower { uint8_t carrier; short from, to; };
#define T PHONE_TELSTRA
#define O PHONE_OPTUS
#define V PHONE_VODAFONE
#define BAND1 {T, 2110, 2130}, {O, 2130, 2150}, {V, 2150, 2170}
#define BAND7(first) {T, first, 2670}, {O, 2670, 2690}
static const Tower TOWERS[PHONE_CITIES][11] = {
    {{T, 1825, 1840}, {V, 1840, 1860}, {O, 1860, 1880}, BAND1, BAND7(2630)},
    {{V, 1820, 1850}, {O, 1850, 1865}, {V, 2110, 2125}, {T, 2125, 2130}, {O, 2130, 2150}, {T, 2150, 2160}, {V, 2160, 2170}, BAND7(2620)},
    {{V, 1825, 1850}, {O, 1850, 1865}, BAND1, BAND7(2620)},
    {{V, 1825, 1850}, {O, 1850, 1865}, BAND1, BAND7(2630)},
    {{V, 1825, 1855}, {O, 1855, 1875}, {V, 1875, 1880}, {T, 2110, 2130}, {O, 2130, 2150}, {T, 2150, 2160}, {V, 2160, 2170}, BAND7(2630)},
    {{T, 1825, 1840}, {V, 1840, 1845}, {O, 1845, 1870}, {V, 1870, 1880}, BAND1, BAND7(2630)},
};
#undef T
#undef O
#undef V

#define TITLE(...) snprintf(l->title, sizeof l->title, __VA_ARGS__)
#define DETAIL(...) snprintf(l->detail, sizeof l->detail, __VA_ARGS__)

void labelFor(int city, float mhz, float width, float present, bool line, float centre, Label *l) {
  l->mhz = mhz; l->width = width; l->present = present;
  const bool thin = width < 0.35f, always = present > 0.9f;
  const char *often = always ? "always on" : present > 0.3f ? "comes and goes" : "short bursts";
  if (city < 0 || city >= PHONE_CITIES) city = 0;

  if (width <= 0) { TITLE("Nothing stands out"); DETAIL("Tap closer, or try again when it's there"); return; }
  if (thin && fabsf(mhz - centre) < 0.3f) { TITLE("Receiver's centre spike"); DETAIL("Not a signal. Retune and it moves"); return; }
  if (thin && (line || always)) {  // or one it hasn't learned yet
    const int p = NoiseLines::pattern(mhz, 0.2f);
    if (p) { TITLE("Board noise"); DETAIL("%d x %d MHz, %s", (int)roundf(mhz / p), p, p == 40 ? "the crystal" : "probably the USB clock"); }
    else { TITLE("Board noise, probably"); DETAIL("A thin line that never changes"); }
    return;
  }

  if ((mhz >= 1805 && mhz < 1880) || (mhz >= 2110 && mhz < 2170) || (mhz >= 2620 && mhz < 2690)) {
    for (const Tower &t : TOWERS[city])
      if (t.to && mhz >= t.from && mhz < t.to) {
        TITLE("%s tower", phoneCarrierName(t.carrier));
        DETAIL("%d-%d MHz, %s", t.from, t.to, often);
        return;
      }
    if (mhz >= 2620 && mhz < 2630) { TITLE("Satellite phone service?"); DETAIL("Starlink's block, with no towers listed here"); return; }
    TITLE("Phone tower"); DETAIL("Carrier not listed for %s", phoneCityName(city));
  } else if (mhz >= 1880 && mhz < 1900) {
    const int ch = (int)roundf((1897.344f - mhz) / 1.728f);
    if (width < 3 && ch >= 0 && ch < 10 && fabsf(1897.344f - 1.728f * ch - mhz) < 0.6f) {
      TITLE("DECT channel %d", ch); DETAIL("Cordless phone, headset or monitor");
    } else { TITLE("Cordless phone band"); DETAIL("But it doesn't fit a DECT channel"); }
  } else if (mhz >= 1900 && mhz < 1920) {
    TITLE("Wireless link, maybe"); DETAIL("Licensed links and indoor broadband");
  } else if ((mhz >= 1920 && mhz < 1980) || (mhz >= 2500 && mhz < 2570)) {
    const int c = phoneCarrierAt(city, mhz);
    if (c >= 0) TITLE("Phone on %s", phoneCarrierName(c)); else TITLE("Phone");
    if (always) DETAIL("Sending steadily, probably an upload"); else DETAIL("Someone nearby, %s", often);
  } else if (mhz >= 2400 && mhz < 2483.5f) {
    if (width > 12) {
      int ch = (int)roundf((mhz - 2407) / 5);
      ch = ch < 1 ? 1 : ch > 13 ? 13 : ch;
      TITLE("Wi-Fi, about channel %d", ch); DETAIL("Or a microwave oven, if it's smeared");
    } else if (width < 3.5f) {
      const bool advert = fabsf(mhz - 2402) < 1 || fabsf(mhz - 2426) < 1 || fabsf(mhz - 2480) < 1;
      TITLE(advert ? "Bluetooth, probably" : "Bluetooth or Zigbee");
      DETAIL(advert ? "Where devices announce themselves" : "Narrow, %s", often);
    } else { TITLE("Wi-Fi or a microwave oven"); DETAIL("%.0f MHz wide, %s", width, often); }
  } else if (always) {
    if (mhz >= 2010 && mhz < 2110) { TITLE("Fixed or TV link, maybe"); DETAIL("%.0f MHz wide, always on", width); }
    else if (mhz >= 2300 && mhz < 2400) { TITLE("Wireless broadband"); DETAIL("%.0f MHz wide, always on", width); }
    else if (mhz >= 2570 && mhz < 2620) { TITLE("TV camera link, maybe"); DETAIL("%.0f MHz wide, always on", width); }
    else { TITLE("Not sure"); DETAIL("%.1f MHz wide, always on", width); }
  } else if (mhz >= 2300 && mhz < 2400) {
    TITLE("Wireless broadband, maybe"); DETAIL("%.0f MHz wide, %s", width, often);
  } else if (mhz >= 2700) {
    TITLE("Radar, maybe"); DETAIL("%.1f MHz wide, %s", width, often);
  } else {
    TITLE("Ghost, probably"); DETAIL("Try your phone in flight mode, Wi-Fi off");
  }
}

void PeakLabeller::begin(int city, float tap) {
  city_ = city; tap_ = tap; bins_ = 0; left_ = SNAPSHOTS;
  memset(mean_, 0, sizeof mean_);
  memset(on_, 0, sizeof on_);
  label_ = {};
}

bool PeakLabeller::add(const float *cleaned, int bins, float centre, float span, const NoiseLines &lines) {
  if (left_ <= 0) return true;
  if (bins < 64 || bins > MAX_BINS || fabsf(tap_ - centre) > 12) { finish(lines); return true; }
  if (!bins_) { bins_ = bins; centre_ = centre; span_ = span; }
  if (bins != bins_ || fabsf(centre - centre_) > 0.01f || span != span_) { left_ = 0; finish(lines); return true; }

  // About half a MHz of smoothing, then see which parts are well above an empty band.
  const int half = (int)(0.25f * bins / span + 0.5f);
  const float limit = powf(10, (lines.quietDb() + 8) / 10);
  float sum = 0;
  int n = 0;
  for (int b = 0; b < half && b < bins; b++, n++) sum += powf(10, cleaned[b] / 10);
  for (int b = 0; b < bins; b++) {
    if (b + half < bins) { sum += powf(10, cleaned[b + half] / 10); n++; }
    if (b - half - 1 >= 0) { sum -= powf(10, cleaned[b - half - 1] / 10); n--; }
    const float power = sum / n;
    mean_[b] += power / SNAPSHOTS;
    on_[b] += power > limit;
  }
  if (--left_ > 0) return false;
  finish(lines);
  return true;
}

void PeakLabeller::finish(const NoiseLines &lines) {
  left_ = 0;
  int at = -1;
  const float step = bins_ ? span_ / bins_ : 1, low = centre_ - span_ / 2;
  for (int b = 0; b < bins_; b++) {
    const float f = low + (b + 0.5f) * step;
    if (fabsf(f - tap_) <= 1 && on_[b] >= 2 && (at < 0 || mean_[b] > mean_[at])) at = b;
  }
  if (at < 0) {
    // No signal there, so it was one of the lines that had been taken out, or nothing.
    float best = 1, mhz, found = 0;
    if (fabsf(centre_ - tap_) < best) { best = fabsf(centre_ - tap_); found = centre_; }
    for (int i = 0; i < NoiseLines::MOST; i++)
      if (lines.line(i, &mhz) && fabsf(mhz - tap_) < best) { best = fabsf(mhz - tap_); found = mhz; }
    if (found) labelFor(city_, found, 0.1f, 1, true, centre_, &label_);
    else labelFor(city_, tap_, 0, 0, false, centre_, &label_);
    return;
  }

  // How far it reaches either side, less what the smoothing added.
  const int need = on_[at] * 3 / 10 > 2 ? on_[at] * 3 / 10 : 2;
  const float drop = mean_[at] / 30;
  int a = at, z = at;
  while (a > 0 && on_[a - 1] >= need && mean_[a - 1] > drop) a--;
  while (z < bins_ - 1 && on_[z + 1] >= need && mean_[z + 1] > drop) z++;
  float width = (z - a + 1) * step - 0.47f;
  if (width < step) width = step;
  const float middle = low + (a + z + 1) / 2.0f * step;
  labelFor(city_, middle, width, (float)on_[at] / SNAPSHOTS, lines.lineAt(middle, 0.2f), centre_, &label_);
}
