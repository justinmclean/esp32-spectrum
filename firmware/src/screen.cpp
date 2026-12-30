#include "screen.h"
#include <algorithm>
#include "dect.h"
#include "zigbee.h"
#include "scan.h"
#include <cmath>
#include <cstdio>

static const int TOP_H = 24, TRACE_H = 78, TICKS_Y = TRACE_Y + TRACE_H, TICKS_H = 14, ROW = 2,
                 BUTTON_Y = FALL_Y + FALL_H + 2, BUTTON_W = SCREEN_W / BUTTONS;
static_assert(FALL_Y == TICKS_Y + TICKS_H, "the waterfall sits under the frequencies");
static const float BOTTOM_DB = -4, TOP_DB = 36;   // around the noise floor

// The Wi-Fi waterfall's colours (viridis): deep navy through blue and teal to green and yellow.
static uint16_t heat(float db) {
  static const uint8_t stops[6][3] = {{8, 10, 32}, {68, 1, 84}, {59, 82, 139}, {33, 145, 140},
                                      {94, 201, 98}, {253, 231, 37}};
  float x = std::clamp(db / 30, 0.0f, 1.0f) * 5;
  int i = std::min((int)x, 4);
  float f = x - i;
  int c[3];
  for (int k = 0; k < 3; k++) c[k] = stops[i][k] + f * (stops[i + 1][k] - stops[i][k]);
  return lgfx::color565(c[0], c[1], c[2]);
}

static int traceY(float db) {
  float v = std::clamp((db - BOTTOM_DB) / (TOP_DB - BOTTOM_DB), 0.0f, 1.0f);
  return TRACE_Y + TRACE_H - 1 - (int)(v * (TRACE_H - 1));
}

void screenBegin(LovyanGFX &g) { g.fillScreen(TFT_BLACK); }

void screenClearWaterfall(LovyanGFX &fall) { fall.fillRect(0, 0, SCREEN_W, FALL_H, heat(0)); }

void screenAddRow(LovyanGFX &fall, const float *level) {
  fall.setScrollRect(0, 0, SCREEN_W, FALL_H);
  fall.scroll(0, ROW);                      // older rows move down
  for (int x = 0; x < SCREEN_W; x++) fall.drawFastVLine(x, 0, ROW, heat(level[x]));
}

static void drawTop(LovyanGFX &g, const View &v) {
  char s[24];
  g.fillRect(0, 0, SCREEN_W, TOP_H, TFT_NAVY);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.setTextDatum(middle_left);
  if (v.span >= VIEW_MHZ) snprintf(s, sizeof s, "%.0f MHz", v.middle);
  else snprintf(s, sizeof s, v.span > 4 ? "%.1f MHz" : "%.2f MHz", v.middle);
  const int right = 6 + g.textWidth(s);
  g.drawString(s, 6, TOP_H / 2);
  g.setFont(&fonts::Font2);
  snprintf(s, sizeof s, "span %.0f", v.span);
  g.setTextColor(TFT_LIGHTGREY, TFT_NAVY);
  g.drawString(s, std::max(104, right + 10), TOP_H / 2);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setTextDatum(middle_right);
  g.drawString(v.label, SCREEN_W - 22, TOP_H / 2);
  for (int i = -1; i <= 1; i++) g.drawFastHLine(SCREEN_W - 16, TOP_H / 2 + i * 4, 11, TFT_LIGHTGREY);   // opens the presets
}

static void drawTrace(LovyanGFX &g, const View &v) {
  g.fillRect(0, TOP_H, SCREEN_W, FALL_Y - TOP_H, TFT_BLACK);
  const uint16_t grid = lgfx::color565(40, 44, 60);
  for (int db = 0; db < TOP_DB; db += 10) g.drawFastHLine(0, traceY(db), SCREEN_W, grid);
  g.setFont(&fonts::Font0);
  g.setTextDatum(top_center);
  const float pixels = SCREEN_W / v.span, left = v.middle - v.span / 2;
  if (v.span >= VIEW_MHZ) {
    for (int offset = -10; offset <= 10; offset += 5) {   // the centre, and every 5 MHz
      int x = SCREEN_W / 2 + lroundf(offset * pixels);
      g.drawFastVLine(x, TRACE_Y, TRACE_H + 2, grid);
      g.setTextColor(offset ? TFT_DARKGREY : TFT_WHITE, TFT_BLACK);
      g.drawNumber(lroundf(v.middle) + offset, x, TICKS_Y + 4);
    }
  } else {                                              // round frequencies, about every 50 pixels
    const float step = v.span > 8 ? 2 : v.span > 4 ? 1 : 0.5f;
    g.setTextColor(TFT_DARKGREY, TFT_BLACK);
    for (float f = ceilf(left / step) * step; f < left + v.span; f += step) {
      int x = lroundf((f - left) * pixels);
      char s[12];
      snprintf(s, sizeof s, step < 1 ? "%.1f" : "%.0f", f);
      g.drawFastVLine(x, TRACE_Y, TRACE_H + 2, grid);
      if (x > 14 && x < SCREEN_W - 14) g.drawString(s, x, TICKS_Y + 4);
    }
  }
  const uint16_t fill = lgfx::color565(16, 60, 74), line = lgfx::color565(94, 201, 98),
                 held = lgfx::color565(253, 231, 37);
  for (int x = 0, last = traceY(v.level[0]); x < SCREEN_W; x++) {
    int y = traceY(v.level[x]);
    g.drawFastVLine(x, y, TRACE_Y + TRACE_H - y, fill);
    g.drawFastVLine(x, std::min(y, last), std::abs(y - last) + 1, line);
    last = y;
  }
  if (!v.peak) return;
  for (int x = 1; x < SCREEN_W; x++) g.drawLine(x - 1, traceY(v.peak[x - 1]), x, traceY(v.peak[x]), held);
}

static void drawButtons(LovyanGFX &g, const View &v) {
  char down[24], up[24];
  const float step = v.span / 4;   // the - and + buttons move a quarter of the screen
  snprintf(down, sizeof down, step >= 1 ? "-%g MHz" : "-%g", step);
  snprintf(up, sizeof up, step >= 1 ? "+%g MHz" : "+%g", step);
  const char *const names[BUTTONS] = {"Out", down, up, "Hold", v.raw ? "Raw" : "Clean"};
  g.setFont(&fonts::Font2);
  g.setTextDatum(middle_center);
  for (int b = 0; b < BUTTONS; b++) {
    bool lit = b == HOLD && v.peak, dim = b == OUT && v.span >= VIEW_MHZ;
    uint16_t back = lit ? lgfx::color565(253, 231, 37) : TFT_NAVY;
    g.fillRoundRect(b * BUTTON_W + 1, BUTTON_Y, BUTTON_W - 2, SCREEN_H - BUTTON_Y, 4, back);
    g.setTextColor(lit ? TFT_BLACK : dim ? TFT_DARKGREY : TFT_WHITE, back);
    g.drawString(names[b], b * BUTTON_W + BUTTON_W / 2, (BUTTON_Y + SCREEN_H) / 2);
  }
}

void screenDraw(LovyanGFX &g, const View &v) {
  drawTop(g, v);
  drawTrace(g, v);
  drawButtons(g, v);
}

Button screenButtonAt(int x, int y) {
  if (y < TOP_H + 6) return TITLE;          // a little over, as it is a thin strip
  if (x < 0 || x >= SCREEN_W) return NONE;
  if (y < BUTTON_Y) return TRACE;
  return (Button)(x / BUTTON_W);
}

static const int LIST_Y = 28, LIST_ROW = 35, LIST_COLUMN = SCREEN_W / 2;

void screenDrawPresets(LovyanGFX &g, const Preset *presets, int count, unsigned mhz, const char *city) {
  g.fillScreen(TFT_BLACK);
  g.fillRect(0, 0, SCREEN_W, TOP_H, TFT_NAVY);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.setTextDatum(middle_left);
  g.drawString("Presets", 6, TOP_H / 2);
  g.setFont(&fonts::Font2);
  g.setTextDatum(middle_right);
  g.drawString("Back", SCREEN_W - 6, TOP_H / 2);
  for (int i = 0; i < count; i++) {
    int x = i % 2 * LIST_COLUMN, y = LIST_Y + i / 2 * LIST_ROW;
    bool lit = presets[i].mhz == mhz;
    uint16_t back = lit ? lgfx::color565(253, 231, 37) : TFT_NAVY, ink = lit ? TFT_BLACK : TFT_WHITE;
    g.fillRoundRect(x + 2, y, LIST_COLUMN - 4, LIST_ROW - 3, 4, back);
    g.setTextColor(ink, back);
    g.setTextDatum(middle_left);
    g.setFont(&fonts::FreeSansBold9pt7b);
    g.drawNumber(presets[i].mhz, x + 8, y + LIST_ROW / 2 - 1);
    g.setFont(&fonts::Font2);
    g.drawString(presets[i].label, x + 56, y + LIST_ROW / 2 - 1);
  }
  // Then the city, for naming peaks (a tap moves on to the next one), Scan, and the DECT page.
  int y = LIST_Y + (count + 1) / 2 * LIST_ROW;
  g.fillRoundRect(2, y, LIST_COLUMN - 4, LIST_ROW - 3, 4, TFT_NAVY);
  g.setTextColor(TFT_LIGHTGREY, TFT_NAVY);
  g.setTextDatum(middle_left);
  g.setFont(&fonts::Font2);
  g.drawString("City", 8, y + LIST_ROW / 2 - 1);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.drawString(city, 44, y + LIST_ROW / 2 - 1);
  g.fillRoundRect(LIST_COLUMN + 2, y, LIST_COLUMN - 4, LIST_ROW - 3, 4, TFT_NAVY);
  g.drawString("Scan", LIST_COLUMN + 8, y + LIST_ROW / 2 - 1);
  g.setFont(&fonts::Font2);
  g.setTextColor(TFT_LIGHTGREY, TFT_NAVY);
  g.drawString("all 1831-2799", LIST_COLUMN + 60, y + LIST_ROW / 2 - 1);
  y += LIST_ROW;
  g.fillRoundRect(2, y, LIST_COLUMN - 4, LIST_ROW - 3, 4, TFT_NAVY);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.drawString("DECT", 8, y + LIST_ROW / 2 - 1);
  g.setFont(&fonts::Font2);
  g.setTextColor(TFT_LIGHTGREY, TFT_NAVY);
  g.drawString("cordless phones", 60, y + LIST_ROW / 2 - 1);
  g.fillRoundRect(LIST_COLUMN + 2, y, LIST_COLUMN - 4, LIST_ROW - 3, 4, TFT_NAVY);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.drawString("Zigbee", LIST_COLUMN + 8, y + LIST_ROW / 2 - 1);
  g.setFont(&fonts::Font2);
  g.setTextColor(TFT_LIGHTGREY, TFT_NAVY);
  g.drawString("and Thread", LIST_COLUMN + 74, y + LIST_ROW / 2 - 1);
}

int screenPresetAt(int x, int y, int count) {
  if (y < LIST_Y || x < 0 || x >= SCREEN_W) return PRESET_NONE;
  const int row = (y - LIST_Y) / LIST_ROW;
  if (row == (count + 1) / 2) return x < LIST_COLUMN ? PRESET_CITY : PRESET_SCAN;
  if (row == (count + 1) / 2 + 1) return x < LIST_COLUMN ? PRESET_DECT : PRESET_ZIGBEE;
  int i = row * 2 + x / LIST_COLUMN;
  return i < count ? i : PRESET_NONE;
}

// ---- the scan page --------------------------------------------------------------------------
static const int SCAN_ROW = FALL_H / SCAN_ROWS, SCAN_BUTTON_W = SCREEN_W / 2;

static void drawBackAndRestart(LovyanGFX &g) {
  g.setFont(&fonts::Font2);
  g.setTextDatum(middle_center);
  const char *const names[2] = {"Back", "Start again"};
  for (int b = 0; b < 2; b++) {
    g.fillRoundRect(b * SCAN_BUTTON_W + 1, BUTTON_Y, SCAN_BUTTON_W - 2, SCREEN_H - BUTTON_Y, 4, TFT_NAVY);
    g.setTextColor(TFT_WHITE, TFT_NAVY);
    g.drawString(names[b], b * SCAN_BUTTON_W + SCAN_BUTTON_W / 2, (BUTTON_Y + SCREEN_H) / 2);
  }
}

void screenDrawScan(LovyanGFX &g, const Scanner &s, const char *city) {
  char t[64];
  g.fillScreen(TFT_BLACK);
  g.fillRect(0, 0, SCREEN_W, TOP_H, TFT_NAVY);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.setTextDatum(middle_left);
  g.drawString("Scan", 6, TOP_H / 2);
  g.setFont(&fonts::Font2);
  g.setTextColor(TFT_LIGHTGREY, TFT_NAVY);
  snprintf(t, sizeof t, "sweep %d, block %d of %d", s.sweep() + 1, s.block() + 1, Scanner::BLOCKS);
  g.drawString(t, 60, TOP_H / 2);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setTextDatum(middle_right);
  g.drawString(city, SCREEN_W - 6, TOP_H / 2);

  // The whole range, about 3 MHz a column, with a mark under the block it is listening to.
  const uint16_t grid = lgfx::color565(40, 44, 60), fill = lgfx::color565(16, 60, 74),
                 line = lgfx::color565(94, 201, 98);
  for (int db = 0; db < TOP_DB; db += 10) g.drawFastHLine(0, traceY(db), SCREEN_W, grid);
  g.setFont(&fonts::Font0);
  g.setTextDatum(top_center);
  g.setTextColor(TFT_DARKGREY, TFT_BLACK);
  for (int mhz = 1900; mhz <= 2700; mhz += 100) {
    const int x = s.xAt(mhz);
    g.drawFastVLine(x, TRACE_Y, TRACE_H + 2, grid);
    g.drawNumber(mhz, x, TICKS_Y + 4);
  }
  const float *c = s.columns();
  for (int x = 0, last = traceY(c[0]); x < SCREEN_W; x++) {
    if (c[x] <= -100) continue;
    const int y = traceY(c[x]);
    g.drawFastVLine(x, y, TRACE_Y + TRACE_H - y, fill);
    g.drawFastVLine(x, std::min(y, last), std::abs(y - last) + 1, line);
    last = y;
  }
  const int from = s.xAt(Scanner::LOWEST + s.block() * Scanner::BLOCK), to = s.xAt(Scanner::LOWEST + (s.block() + 1) * Scanner::BLOCK);
  g.fillRect(from, TICKS_Y, std::max(2, std::min(to, (int)SCREEN_W) - from), 2, TFT_WHITE);

  // The strongest signals found, named.
  const Found *list;
  const int n = s.found(&list);
  g.setFont(&fonts::Font2);
  if (!n) {
    g.setTextDatum(middle_center);
    g.setTextColor(TFT_DARKGREY, TFT_BLACK);
    g.drawString(s.sweep() ? "Nothing stands out" : "Listening across the range...", SCREEN_W / 2, FALL_Y + FALL_H / 2);
  }
  for (int i = 0; i < std::min(n, (int)SCAN_ROWS); i++) {
    const Found &f = list[i];
    const int y = FALL_Y + i * SCAN_ROW + SCAN_ROW / 2;
    g.setTextDatum(middle_left);
    g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    if (f.to - f.from >= 3) snprintf(t, sizeof t, "%.0f-%.0f", f.from, f.to);
    else snprintf(t, sizeof t, "%.1f", (f.from + f.to) / 2);
    g.drawString(t, 4, y);
    g.setTextColor(TFT_WHITE, TFT_BLACK);
    g.drawString(f.label.title, 80, y);
    g.setTextDatum(middle_right);
    g.setTextColor(f.sweep == s.sweep() ? TFT_WHITE : TFT_DARKGREY, TFT_BLACK);
    snprintf(t, sizeof t, "+%.0f dB", f.db);
    g.drawString(t, SCREEN_W - 4, y);
  }

  drawBackAndRestart(g);
}

int screenScanAt(int x, int y) {
  if (x < 0 || x >= SCREEN_W || y < TOP_H) return SCAN_NONE;
  if (y >= BUTTON_Y) return x < SCAN_BUTTON_W ? SCAN_BACK : SCAN_RESTART;
  if (y < FALL_Y) return SCAN_PICTURE;
  return std::min((y - FALL_Y) / SCAN_ROW, (int)SCAN_ROWS - 1);
}

// ---- the DECT page --------------------------------------------------------------------------
static const int DECT_Y = TOP_H + 4, DECT_ROW = (BUTTON_Y - DECT_Y - 2) / DectActivity::CHANNELS,
                 BAR_X = 104, BAR_W = 110;   // room on the right for "+25 dB, 12x"

void screenDrawDect(LovyanGFX &g, const DectActivity &d, uint32_t now) {
  char t[32];
  g.fillScreen(TFT_BLACK);
  g.fillRect(0, 0, SCREEN_W, TOP_H, TFT_NAVY);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.setTextDatum(middle_left);
  g.drawString("DECT", 6, TOP_H / 2);
  g.setFont(&fonts::Font2);
  g.setTextColor(TFT_LIGHTGREY, TFT_NAVY);
  g.drawString("1880-1900 MHz", 64, TOP_H / 2);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setTextDatum(middle_right);
  if (d.learning()) snprintf(t, sizeof t, "Learning the band...");
  else snprintf(t, sizeof t, "%d channel%s in use", d.channelsInUse(now), d.channelsInUse(now) == 1 ? "" : "s");
  g.drawString(t, SCREEN_W - 6, TOP_H / 2);

  const uint16_t on = lgfx::color565(94, 201, 98), was = lgfx::color565(70, 76, 96), track = lgfx::color565(24, 28, 44);
  for (int ch = 0; ch < DectActivity::CHANNELS; ch++) {
    const int y = DECT_Y + ch * DECT_ROW, mid = y + DECT_ROW / 2;
    const bool live = d.inUse(ch, now);
    g.setTextDatum(middle_left);
    g.setTextColor(live ? TFT_WHITE : TFT_DARKGREY, TFT_BLACK);
    snprintf(t, sizeof t, "%d", ch);
    g.drawString(t, 6, mid);
    snprintf(t, sizeof t, "%.1f", DectActivity::channelMhz(ch));
    g.drawString(t, 30, mid);
    g.fillRect(BAR_X, y + 3, BAR_W, DECT_ROW - 6, track);
    if (d.lastSeen(ch)) {
      const int w = (int)(std::clamp(d.strength(ch) / 40, 0.0f, 1.0f) * BAR_W);
      g.fillRect(BAR_X, y + 3, w, DECT_ROW - 6, live ? on : was);
      const uint32_t ago = (now - d.lastSeen(ch)) / 1000;
      // In use: how strong, and how many snapshots caught a burst in the last 5 s.
      if (live) snprintf(t, sizeof t, "+%.0f dB, %dx", d.strength(ch), d.bursts(ch, now));
      else if (ago < 120) snprintf(t, sizeof t, "%u s ago", (unsigned)ago);
      else snprintf(t, sizeof t, "%u min ago", (unsigned)(ago / 60));
      g.setTextDatum(middle_right);
      g.drawString(t, SCREEN_W - 6, mid);
    }
  }
  drawBackAndRestart(g);
}

int screenDectAt(int x, int y) {
  if (x < 0 || x >= SCREEN_W || y < BUTTON_Y) return SCAN_NONE;
  return x < SCAN_BUTTON_W ? SCAN_BACK : SCAN_RESTART;
}

// ---- the Zigbee page ------------------------------------------------------------------------
static const int ZB_TOP = TOP_H + 20, ZB_BOTTOM = BUTTON_Y - 44, ZB_COLUMN = SCREEN_W / ZigbeeActivity::CHANNELS;

void screenDrawZigbee(LovyanGFX &g, const ZigbeeActivity &z, uint32_t now) {
  char t[128];
  g.fillScreen(TFT_BLACK);
  g.fillRect(0, 0, SCREEN_W, TOP_H, TFT_NAVY);
  g.setTextColor(TFT_WHITE, TFT_NAVY);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.setTextDatum(middle_left);
  g.drawString("Zigbee", 6, TOP_H / 2);
  g.setFont(&fonts::Font2);
  g.setTextColor(TFT_LIGHTGREY, TFT_NAVY);
  g.drawString("channels 11-26, 2405-2480 MHz", 72, TOP_H / 2);
  // Each green channel with how many finds since it turned green and the best score, as one find
  // keeps it green for 10 minutes. Just the channels if that doesn't fit.
  g.setFont(&fonts::Font2);
  int heard = 0;
  for (int detail = 1; detail >= 0; detail--) {
    int len = snprintf(t, sizeof t, "Zigbee on");
    heard = 0;
    for (int i = 0; i < ZigbeeActivity::CHANNELS && len < (int)sizeof t - 24; i++) {
      if (!z.heardLately(i, now)) continue;
      len += snprintf(t + len, sizeof t - len, "%s %d", heard++ ? "," : "", i + ZigbeeActivity::FIRST);
      if (detail) len += snprintf(t + len, sizeof t - len, " (%dx, best %.2f)", z.finds(i), z.bestScore(i));
    }
    if (g.textWidth(t) <= SCREEN_W - 8) break;
  }
  if (!heard) snprintf(t, sizeof t, z.learning() ? "Learning the band..." : "No Zigbee heard yet");
  g.setTextColor(heard ? lgfx::color565(94, 201, 98) : TFT_WHITE, TFT_BLACK);
  g.setTextDatum(middle_left);
  g.drawString(t, 4, TOP_H + 10);

  // The scale: at least 5%, so a quiet band doesn't blow noise up into tall bars.
  float most = 0.05f;
  for (int i = 0; i < ZigbeeActivity::CHANNELS; i++) most = std::max(most, z.busy(i) * 1.1f);
  const uint16_t grid = lgfx::color565(40, 44, 60), bar = lgfx::color565(110, 120, 150),
                 lit = lgfx::color565(94, 201, 98);
  g.setFont(&fonts::Font0);
  g.setTextColor(TFT_DARKGREY, TFT_BLACK);
  g.setTextDatum(bottom_right);
  snprintf(t, sizeof t, "top %.0f%%", most * 100);
  g.drawString(t, SCREEN_W - 4, ZB_TOP - 3);
  g.drawFastHLine(0, ZB_TOP, SCREEN_W, grid);
  g.drawFastHLine(0, (ZB_TOP + ZB_BOTTOM) / 2, SCREEN_W, grid);
  g.drawFastHLine(0, ZB_BOTTOM, SCREEN_W, grid);

  for (int i = 0; i < ZigbeeActivity::CHANNELS; i++) {
    const int x = i * ZB_COLUMN, h = (int)(std::clamp(z.busy(i) / most, 0.0f, 1.0f) * (ZB_BOTTOM - ZB_TOP));
    const bool live = z.heardLately(i, now);
    if (h) g.fillRect(x + 3, ZB_BOTTOM - h, ZB_COLUMN - 6, h, live ? lit : bar);
    else if (live) g.fillRect(x + 3, ZB_BOTTOM - 2, ZB_COLUMN - 6, 2, lit);
    // Wi-Fi over the channel: a strip under it, brighter the more often.
    const float w = std::clamp(z.wifi(i) / 0.5f, 0.0f, 1.0f);
    if (w > 0.05f) g.fillRect(x + 1, ZB_BOTTOM + 3, ZB_COLUMN - 2, 5, lgfx::color565(60 + 190 * w, 40 + 100 * w, 20));
    g.setFont(&fonts::Font2);
    g.setTextDatum(top_center);
    g.setTextColor(live ? lit : TFT_LIGHTGREY, TFT_BLACK);
    snprintf(t, sizeof t, "%d", i + ZigbeeActivity::FIRST);
    g.drawString(t, x + ZB_COLUMN / 2, ZB_BOTTOM + 10);
  }
  g.setFont(&fonts::Font0);
  g.setTextDatum(bottom_left);
  g.setTextColor(TFT_DARKGREY, TFT_BLACK);
  g.drawString("Bar: bursts  Green: Zigbee heard  Orange: Wi-Fi", 4, BUTTON_Y - 3);
  drawBackAndRestart(g);
}
