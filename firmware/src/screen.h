// Everything drawn on the 320x240 screen. It draws to a canvas, so it also runs on a
// computer (test/render.cpp).
#pragma once
#include <M5GFX.h>

enum { SCREEN_W = 320, SCREEN_H = 240, TRACE_POINTS = SCREEN_W };
enum Button { PREVIOUS, DOWN, UP, NEXT, HOLD, BUTTONS, NONE = BUTTONS, TITLE };

struct Preset { unsigned mhz; const char *label; };

static const float VIEW_MHZ = 24;   // about what the receive filter passes

struct View {
  unsigned mhz;
  const char *label;                // "" away from a preset
  const float *level;               // dB above the noise floor, one per column
  const float *peak;                // the same with peak hold on, else NULL
};

void screenBegin(LovyanGFX &g);
void screenClearWaterfall(LovyanGFX &g);
void screenAddRow(LovyanGFX &g, const float *level);   // one new row on the waterfall
void screenDraw(LovyanGFX &g, const View &v);          // all but the waterfall
Button screenButtonAt(int x, int y);                   // TITLE is the top line

// The page of presets, up to 10, with the tuned one lit.
void screenDrawPresets(LovyanGFX &g, const Preset *presets, int count, unsigned mhz);
int screenPresetAt(int x, int y, int count);           // -1 away from them all
