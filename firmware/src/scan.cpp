// SPDX-License-Identifier: GPL-3.0-or-later
#include "scan.h"
#include <algorithm>
#include <math.h>
#include <string.h>

static const float STANDS_OUT_DB = 8;   // above the noise, as the labeller counts it
static const float ONCE_DB = 15;        // seen in only one snapshot, it has to stand out more
static const float NEAR_MHZ = 0.3f;     // pieces this close are one signal
static const float WIFI_NEAR_MHZ = 3;   // in the 2.4 GHz band, where a snapshot catches only parts of Wi-Fi
static const float WIFI_MHZ = 22;       // but never wider than one Wi-Fi channel
static const int FORGET = 2;            // sweeps a signal can be missing before it leaves the list

void Scanner::begin(int city) {
  city_ = city;
  block_ = sweep_ = taken_ = count_ = 0;
  std::fill(column_, column_ + COLUMNS, -100.0f);
}

void Scanner::setCity(int city) {
  city_ = city;
  for (int i = 0; i < count_; i++) {
    Found &f = found_[i];
    labelFor(city_, (f.from + f.to) / 2, f.to - f.from, f.present, false, 0, &f.label);
  }
}

int Scanner::tuneMhz() const { return std::min(LOWEST + block_ * BLOCK + BLOCK / 2, HIGHEST - BLOCK / 2); }

int Scanner::xAt(float mhz) const { return (int)lroundf((mhz - LOWEST) * COLUMNS / (HIGHEST - LOWEST)); }

bool Scanner::add(const float *db, int bins, float centre, float span) {
  if (bins < 64 || bins > MAX_BINS || span <= 0) return false;
  const float step = span / bins, low = centre - span / 2;
  const int tune = tuneMhz();
  if (fabsf(centre - tune) > 1) return false;   // from before the retune

  // A copy with the receiver's spike and the board's crystal and clock lines drawn straight over.
  float c[MAX_BINS];
  bool gone[MAX_BINS];
  for (int b = 0; b < bins; b++) {
    const float f = low + (b + 0.5f) * step;
    gone[b] = fabsf(f - tune) < 0.35f || NoiseLines::pattern(f, 0.15f);
    c[b] = db[b];
  }
  for (int b = 0; b < bins; b++) {
    if (!gone[b]) continue;
    int a = b, z = b;
    while (a >= 0 && gone[a]) a--;
    while (z < bins && gone[z]) z++;
    for (int k = b; k < z; k++)
      c[k] = a < 0 ? (z < bins ? db[z] : -100) : z >= bins ? db[a] : db[a] + (db[z] - db[a]) * (k - a) / (float)(z - a);
    b = z;
  }

  // About half a MHz of smoothing, as the labeller does, and this snapshot's noise floor: the
  // level a fifth of the useful 24 MHz sits under.
  const int half = std::max(1, (int)(0.25f * bins / span + 0.5f));
  float sm[MAX_BINS], sorted[MAX_BINS];
  int n = 0;
  for (int b = 0; b < bins; b++) {
    float sum = 0;
    int k = 0;
    for (int i = std::max(0, b - half); i <= std::min(bins - 1, b + half); i++, k++) sum += powf(10, c[i] / 10);
    sm[b] = 10 * log10f(sum / k + 1e-12f);
    if (fabsf(low + (b + 0.5f) * step - tune) < BLOCK / 2) sorted[n++] = sm[b];
  }
  if (!n) return false;
  std::nth_element(sorted, sorted + n / 5, sorted + n);
  const float floor = sorted[n / 5];

  if (!taken_) {
    std::fill(max_, max_ + bins, -200.0f);
    memset(on_, 0, sizeof on_);
    floor_ = 0;
  }
  for (int b = 0; b < bins; b++) {
    max_[b] = std::max(max_[b], sm[b]);
    on_[b] += sm[b] > floor + STANDS_OUT_DB;
  }
  floor_ += floor / SNAPSHOTS;
  if (++taken_ < SNAPSHOTS) return false;

  finish(bins, centre, span);
  taken_ = 0;
  if (++block_ == BLOCKS) {
    block_ = 0;
    sweep_++;
    int kept = 0;
    for (int i = 0; i < count_; i++)
      if (found_[i].sweep >= sweep_ - FORGET) found_[kept++] = found_[i];
    count_ = kept;
  }
  return true;
}

void Scanner::finish(int bins, float centre, float span) {
  const float step = span / bins, low = centre - span / 2;
  const float from = LOWEST + block_ * BLOCK, to = std::min((float)HIGHEST, from + BLOCK);
  const int tune = tuneMhz();
  auto binAt = [&](float mhz) { return std::clamp((int)floorf((mhz - low) / step), 0, bins - 1); };

  // The picture: each column is about 3 MHz, so it shows the strongest bin in it.
  for (int x = 0; x < COLUMNS; x++) {
    const float a = mhzAt(x), z = mhzAt(x + 1), middle = (a + z) / 2;
    if (middle < from || middle >= to) continue;
    float top = -200;
    for (int b = binAt(a); b <= binAt(z); b++) top = std::max(top, max_[b]);
    column_[x] = top - floor_;
  }

  // Each run of bins that stood out is a signal.
  const int first = binAt(from), last = binAt(to - step / 2);
  for (int b = first; b <= last; b++) {
    if (!on_[b]) continue;
    int z = b, most = 0;
    float top = -200;
    while (z + 1 <= last && on_[z + 1]) z++;
    for (int i = b; i <= z; i++) { top = std::max(top, max_[i]); most = std::max(most, (int)on_[i]); }
    if (most < 2 && top - floor_ < ONCE_DB) { b = z; continue; }   // a flicker of noise
    // Less the quarter MHz the smoothing added on each side, but not where the block cuts it off.
    float a = b == first ? from : low + b * step + 0.235f, e = z == last ? to : low + (z + 1) * step - 0.235f;
    if (e - a < step) {
      const float m = (a + e) / 2;
      a = m - step / 2;
      e = m + step / 2;
    }
    keep(a, e, top - floor_, (float)most / SNAPSHOTS, tune);
    b = z;
  }
}

void Scanner::keep(float from, float to, float db, float present, float tune) {
  const float middle = (from + to) / 2, width = to - from;
  if (width < 0.35f && NoiseLines::pattern(middle, 0.2f)) return;   // the board's own
  // Wi-Fi comes in pieces, so there pieces join up across sweeps too, as far as a channel's width.
  const bool wifi = middle > 2400 && middle < 2483.5f;
  const float near = wifi ? WIFI_NEAR_MHZ : NEAR_MHZ;
  int at = -1;
  for (int i = 0; i < count_ && at < 0; i++)
    if (from <= found_[i].to + near && to >= found_[i].from - near &&
        (!wifi || std::max(to, found_[i].to) - std::min(from, found_[i].from) <= WIFI_MHZ)) at = i;
  if (at >= 0 && (found_[at].sweep == sweep_ || wifi)) {   // more of something already seen
    Found &f = found_[at];
    f.sweep = sweep_;
    f.from = std::min(f.from, from);
    f.to = std::max(f.to, to);
    f.db = std::max(f.db, db);
    f.present = std::max(f.present, present);
  } else {
    if (at < 0 && count_ < MOST) at = count_++;
    if (at < 0) {                                 // full: it replaces the weakest, if it's stronger
      at = 0;
      for (int i = 1; i < count_; i++) if (found_[i].db < found_[at].db) at = i;
      if (found_[at].db >= db) return;
    }
    found_[at] = {from, to, db, present, sweep_, {}};
  }
  Found &f = found_[at];
  labelFor(city_, (f.from + f.to) / 2, f.to - f.from, f.present, false, tune, &f.label);
  if (!strncmp(f.label.title, "Board noise", 11) || !strncmp(f.label.title, "Receiver", 8)) {
    found_[at] = found_[--count_];   // not worth a line in the list
  }
}

int Scanner::found(const Found **list) const {
  static Found sorted[MOST];
  std::copy(found_, found_ + count_, sorted);
  std::sort(sorted, sorted + count_, [](const Found &a, const Found &b) { return a.db > b.db; });
  *list = sorted;
  return count_;
}
