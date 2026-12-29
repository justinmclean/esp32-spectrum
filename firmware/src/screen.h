// Everything drawn on the 320x240 screen. It draws to a canvas, so it also runs on a
// computer (test/render.cpp).
#pragma once
#include <M5GFX.h>

enum { SCREEN_W = 320, SCREEN_H = 240, TRACE_POINTS = SCREEN_W };
// Where the trace starts, and the waterfall, which is a sprite of its own, SCREEN_W x FALL_H.
enum { TRACE_Y = 26, FALL_Y = 118, FALL_H = 84 };
enum Button { OUT, DOWN, UP, HOLD, CLEAN, BUTTONS, NONE = BUTTONS, TITLE, TRACE };
enum { PRESET_NONE = -1, PRESET_CITY = -2, PRESET_SCAN = -3, PRESET_DECT = -4, PRESET_ZIGBEE = -5 };
// What a touch on the scan page means: a row of the list from 0, or one of these.
enum { SCAN_NONE = -1, SCAN_BACK = -2, SCAN_RESTART = -3, SCAN_PICTURE = -4, SCAN_ROWS = 5 };
class Scanner;
class DectActivity;
class ZigbeeActivity;

struct Preset { unsigned mhz; const char *label; };

static const float VIEW_MHZ = 24;   // about what the receive filter passes

struct View {
  float middle, span;               // MHz across the screen: 24, 12, 6 or 3
  const char *label;                // "" away from a preset
  const float *level;               // dB above the noise floor, one per column
  const float *peak;                // the same with peak hold on, else NULL
  bool raw;                         // showing the board's noise lines
};

void screenBegin(LovyanGFX &g);
void screenClearWaterfall(LovyanGFX &fall);
void screenAddRow(LovyanGFX &fall, const float *level);   // one new row on the waterfall
void screenDraw(LovyanGFX &g, const View &v);             // all but the waterfall
Button screenButtonAt(int x, int y);                      // TITLE is the top line, TRACE the picture

// The page of presets, up to 8, with the tuned one lit, and the city, Scan and DECT underneath.
void screenDrawPresets(LovyanGFX &g, const Preset *presets, int count, unsigned mhz, const char *city);
int screenPresetAt(int x, int y, int count);              // PRESET_CITY, PRESET_SCAN or PRESET_NONE

// The whole range at once, and the strongest signals found, named.
void screenDrawScan(LovyanGFX &g, const Scanner &s, const char *city);
int screenScanAt(int x, int y);

// The 10 DECT channels: which are in use, how strong and how lately. Touches as for the scan page:
// SCAN_BACK or SCAN_RESTART.
void screenDrawDect(LovyanGFX &g, const DectActivity &d, uint32_t nowMs);
int screenDectAt(int x, int y);

// The 16 Zigbee channels: how often each has a narrow burst, which have had a Zigbee packet heard,
// and which have Wi-Fi over them. Touches as for the DECT page.
void screenDrawZigbee(LovyanGFX &g, const ZigbeeActivity &z, uint32_t nowMs);
