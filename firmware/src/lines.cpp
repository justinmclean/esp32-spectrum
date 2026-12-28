// SPDX-License-Identifier: GPL-3.0-or-later
#include "lines.h"
#include <algorithm>
#include <cmath>
#include <math.h>
#include <string.h>

static const float STANDS_OUT_DB = 6;     // above the bins around it
static const int NEAR = 3, FAR = 9;       // "around it" is this many bins away, each side
static const float SAME_MHZ = 0.12f;
static const float USEFUL_MHZ = 12;       // beyond this the receive filter hides everything
static const int HIT = 1, MISS = 4, SURE = 24, TOP = 60;  // it has to be there nearly every time

void NoiseLines::reset() { memset(lines_, 0, sizeof lines_); quiet_ = 1e9f; }

int NoiseLines::pattern(float mhz, float within) {
  if (fabsf(mhz - 40 * roundf(mhz / 40)) < within) return 40;
  return fabsf(mhz - 48 * roundf(mhz / 48)) < within ? 48 : 0;
}

// The middle level of the bins on each side, which a thin line can't affect. The higher side counts,
// so the edge of a tower's block doesn't pass for a line.
static float around(const float *db, int bins, int at) {
  float best = -1e9f;
  for (int side = -1; side <= 1; side += 2) {
    float v[FAR - NEAR + 1];
    int n = 0;
    for (int d = NEAR; d <= FAR; d++)
      if (at + side * d >= 0 && at + side * d < bins) v[n++] = db[at + side * d];
    if (!n) continue;
    std::nth_element(v, v + n / 2, v + n);
    best = std::max(best, v[n / 2]);
  }
  return best;
}

int NoiseLines::clean(const float *db, float *out, int bins, float centre, float span) {
  if (out) memcpy(out, db, bins * sizeof *db);
  if (bins < 64 || span <= 0) return 0;
  const float step = span / bins, low = centre - span / 2;
  const int first = std::max(1, (int)((centre - USEFUL_MHZ - low) / step));
  const int last = std::min(bins - 2, (int)((centre + USEFUL_MHZ - low) / step));

  // Quietest background: the lowest few of the 1 MHz averages well inside the filter.
  float low1 = 1e9f, low2 = 1e9f;
  for (int m = -9; m < 9; m++) {
    float sum = 0;
    int n = 0;
    for (int b = std::max(0, (int)((centre + m - low) / step)); b < bins && low + (b + 0.5f) * step < centre + m + 1; b++, n++)
      sum += powf(10, db[b] / 10);
    if (!n || !(sum > 0)) continue;
    const float d = 10 * log10f(sum / n);
    if (d < low1) { low2 = low1; low1 = d; } else if (d < low2) low2 = d;
  }
  if (low2 < 1e8f) quiet_ = quiet_ > 1e8f ? low2 : low2 < quiet_ ? quiet_ + 0.3f * (low2 - quiet_) : quiet_ + 0.002f;

  // Unconfirmed ones left over from another frequency would only fill the list.
  for (Line &l : lines_)
    if (l.score && !l.sure && fabsf(l.mhz - centre) > USEFUL_MHZ + 1) l = {};

  bool met[MOST] = {};
  for (int b = first; b <= last; b++) {
    if (!std::isfinite(db[b])) continue;                    // one bad value would stick to a line for good
    if (db[b] < db[b - 1] || db[b] <= db[b + 1]) continue;  // peaks only
    const float mhz = low + (b + 0.5f) * step;
    const float off = fabsf(mhz - centre);
    if (off < 0.35f || off > USEFUL_MHZ - 0.3f) continue;   // not the centre spike, nor right at the edge
    if (db[b] < around(db, bins, b) + STANDS_OUT_DB) continue;
    int at = -1, spare = -1;
    for (int i = 0; i < MOST; i++) {
      if (!lines_[i].score) { if (spare < 0) spare = i; continue; }
      if (fabsf(lines_[i].mhz - mhz) < SAME_MHZ && (at < 0 || fabsf(lines_[i].mhz - mhz) < fabsf(lines_[at].mhz - mhz))) at = i;
    }
    if (at >= 0) {
      Line &l = lines_[at];
      if (met[at]) continue;
      met[at] = true;
      l.mhz += 0.1f * (mhz - l.mhz);
      l.level += 0.1f * (db[b] - l.level);
      l.score = (uint8_t)std::min(TOP, l.score + HIT);
      // One already expected from the crystal or the 48 MHz clock needs less convincing.
      if (l.score >= (pattern(l.mhz) ? SURE / 3 : SURE)) l.sure = true;
    } else if (spare >= 0) {
      lines_[spare] = {mhz, db[b], 2, false};
      met[spare] = true;
    }
  }

  int removed = 0;
  for (int i = 0; i < MOST; i++) {
    Line &l = lines_[i];
    if (!l.score || l.mhz < low + first * step || l.mhz > low + last * step) continue;
    const int b = std::min(last, std::max(first, (int)((l.mhz - low) / step)));
    const float level = around(db, bins, b);
    if (!met[i] && fabsf(l.mhz - centre) > 0.2f && level < l.level - STANDS_OUT_DB / 2) {
      // Missing, not just buried under something stronger.
      l.score = (uint8_t)std::max(0, l.score - MISS);
      if (!l.score) { l.sure = false; continue; }
    }
    if (!l.sure) continue;
    if (met[i]) removed++;
    if (out)
      for (int k = b - 2; k <= b + 2; k++)
        if (k >= 0 && k < bins && out[k] > level) out[k] = level;
  }
  if (out) {
    const int c = (int)((centre - low) / step);
    const float level = around(db, bins, c);
    for (int k = c - 2; k <= c + 2; k++)
      if (k >= 0 && k < bins && out[k] > level) out[k] = level;
  }
  return removed;
}

bool NoiseLines::lineAt(float mhz, float within) const {
  for (const Line &l : lines_)
    if (l.sure && fabsf(l.mhz - mhz) < within) return true;
  return false;
}
int NoiseLines::count() const {
  int n = 0;
  for (const Line &l : lines_) n += l.sure;
  return n;
}
bool NoiseLines::line(int i, float *mhz) const {
  if (i < 0 || i >= MOST || !lines_[i].sure) return false;
  *mhz = lines_[i].mhz;
  return true;
}
