// SPDX-License-Identifier: GPL-3.0-or-later
// Small extras to draw over the existing spectrum view.
#pragma once
#include <M5GFX.h>
#include <stdio.h>
#include "labels.h"

// Marks where lines were taken out, so nothing disappears without a trace. y is the top of the trace.
inline void drawLineTicks(lgfx::LGFXBase &g, const NoiseLines &n, float leftMhz, float rightMhz, int y) {
  float mhz;
  for (int i = 0; i < NoiseLines::MOST; i++)
    if (n.line(i, &mhz) && mhz > leftMhz && mhz < rightMhz)
      g.fillRect((int)((mhz - leftMhz) * 320 / (rightMhz - leftMhz)), y, 1, 5, 0xFF9632u);
}

// A 320 x 44 card with the answer. Pass working() while it is still looking.
inline void drawLabel(lgfx::LGFXBase &g, const PeakLabeller &p, int y) {
  const uint32_t back = 0x1C2742u;
  const Label &l = p.label();
  char s[40];
  g.fillRect(0, y, 320, 44, back);
  g.fillRect(0, y, 3, 44, 0xFFC533u);
  g.setTextSize(1);
  g.setTextDatum(textdatum_t::top_left);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.setTextColor(0xFFFFFFu, back);
  g.drawString(p.working() ? "Looking..." : l.title, 10, y + 5);
  if (p.working()) return;
  g.setFont(&fonts::Font2);
  g.setTextColor(0xB4C0D4u, back);
  g.drawString(l.detail, 10, y + 25);
  if (l.width <= 0) return;
  g.setTextDatum(textdatum_t::top_right);
  snprintf(s, sizeof s, "%.1f", l.mhz);
  g.drawString(s, 314, y + 5);
}
