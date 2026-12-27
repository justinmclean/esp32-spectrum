// Radio spectrum viewer on the M5Stack CoreS3 / CoreS3 SE: 24 MHz of live spectrum anywhere
// from 1831 to about 2750 MHz, as a trace and a scrolling waterfall. Receive only.
//
// Each update is a snapshot: capture 0.4 ms at 40 MS/s, stop, average the FFTs, draw, repeat.
// The screen is idle while the radio listens, as its SPI traffic is loud. Nothing is decoded.
//
// Serial: "tune 2450", "hold", "presets" and "log", and "shot" saves the screen (tools/screenshot.py).
#include <M5Unified.h>
#include <cstdlib>
#include <cstring>
#include "driver/usb_serial_jtag.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "receiver.h"
#include "screen.h"
#include "soc/soc.h"
#include "soc/usb_serial_jtag_reg.h"
#include "spectrum.h"
#include "view.h"

static const int FFTS = RECEIVER_MAX_SAMPLES / SPECTRUM_BINS;
static const int SNAPSHOTS_A_ROW = 3;      // the waterfall moves on every third snapshot
static const char *TAG = "spectrum";

static M5Canvas canvas(&M5.Display), page(&M5.Display);   // the spectrum, and the presets
static unsigned mhz = 1845;
static bool hold, logging, listing, restart = true;
static float level[TRACE_POINTS], peak[TRACE_POINTS], row[TRACE_POINTS];

static void clearPeak() { std::fill(peak, peak + TRACE_POINTS, -100.0f); }

static void tune(unsigned to) {
  if (!receiver_tune(to)) return;
  mhz = to;
  restart = true;
  clearPeak();
  screenClearWaterfall(canvas);
}

static void toggleHold() {
  hold = !hold;
  clearPeak();
}

static void showPresets(bool on) {
  listing = on;
  if (!on) return;
  screenDrawPresets(page, PRESETS, PRESET_COUNT, mhz);
  page.pushSprite(0, 0);
}

static void press(Button b) {
  switch (b) {
    case PREVIOUS: tune(previousPreset(mhz)); break;
    case NEXT: tune(nextPreset(mhz)); break;
    case DOWN: tune(stepped(mhz, -5)); break;
    case UP: tune(stepped(mhz, 5)); break;
    case HOLD: toggleHold(); break;
    case TITLE: showPresets(true); break;
    default: break;
  }
}

// One snapshot into level[], in dB above the noise floor. False if the capture failed.
static bool listen(float *floorDb) {
  static uint32_t power[SPECTRUM_BINS];
  static float mean[SPECTRUM_BINS];
  M5.Display.waitDisplay();
  const uint32_t *samples = receiver_capture(FFTS * SPECTRUM_BINS, RECEIVER_40_MSPS);
  if (!samples) return false;
  std::fill(mean, mean + SPECTRUM_BINS, 0.0f);
  for (int i = 0; i < FFTS; i++) {
    spectrum_power(samples + i * SPECTRUM_BINS, restart, power);
    restart = false;
    for (unsigned b = 0; b < SPECTRUM_BINS; b++) mean[b] += (float)power[b] / FFTS;
  }
  *floorDb = toColumns(mean, level);
  for (float &v : level) v -= *floorDb;
  return true;
}

// ---- serial --------------------------------------------------------------------------------
static void sendAll(const void *data, size_t n) {
  const uint8_t *p = (const uint8_t *)data;
  while (n) {
    int sent = usb_serial_jtag_write_bytes(p, std::min(n, (size_t)2048), pdMS_TO_TICKS(500));
    if (sent <= 0) return;                 // nobody is reading
    p += sent;
    n -= sent;
  }
}

static void screenshot() {
  esp_log_level_set("*", ESP_LOG_NONE);    // a log line would land in the picture
  char head[24];
  sendAll(head, snprintf(head, sizeof head, "SHOT %d %d\n", SCREEN_W, SCREEN_H));
  sendAll((listing ? page : canvas).getBuffer(), SCREEN_W * SCREEN_H * 2);
  esp_log_level_set("*", ESP_LOG_INFO);
}

static void command(const char *line) {
  if (!strcmp(line, "shot")) screenshot();
  else if (!strcmp(line, "log")) logging = !logging;
  else if (!strcmp(line, "hold")) toggleHold();
  else if (!strcmp(line, "presets")) showPresets(!listing);
  else if (!strncmp(line, "tune ", 5)) tune(strtoul(line + 5, nullptr, 10));
}

static void readSerial() {
  static char line[24];
  static size_t len;
  char c;
  while (usb_serial_jtag_read_bytes(&c, 1, 0) == 1) {
    if (c == '\n' || c == '\r') {
      line[len] = 0;
      command(line);
      len = 0;
    } else if (len < sizeof line - 1) line[len++] = c;
  }
}

// ---- main ----------------------------------------------------------------------------------
static void fail(const char *why) {
  ESP_LOGE(TAG, "%s", why);
  M5.Display.setTextDatum(middle_center);
  M5.Display.drawString(why, SCREEN_W / 2, SCREEN_H / 2, &fonts::Font2);
  for (;;) vTaskDelay(portMAX_DELAY);
}

extern "C" void app_main() {
  usb_serial_jtag_driver_config_t usb = {.tx_buffer_size = 4096, .rx_buffer_size = 256};
  // Jukebox leaves on an interrupt for USB being reconnected, which this driver never clears: it
  // would fire for ever and lock up the board.
  REG_WRITE(USB_SERIAL_JTAG_INT_ENA_REG, 0);
  ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));
  auto cfg = M5.config();
  cfg.internal_imu = cfg.internal_mic = cfg.internal_spk = false;
  M5.begin(cfg);
  for (M5Canvas *c : {&canvas, &page}) {
    c->setPsram(true);
    c->setColorDepth(16);
    if (!c->createSprite(SCREEN_W, SCREEN_H)) fail("No memory for the screen");
  }
  screenBegin(canvas);
  clearPeak();
  if (!receiver_init(mhz)) fail("The radio did not start");

  int snapshots = 0, updates = 0, failures = 0;
  int64_t since = esp_timer_get_time();
  for (;;) {
    M5.update();
    auto touch = M5.Touch.getDetail();
    if (touch.wasPressed()) {
      if (listing) {
        int i = screenPresetAt(touch.x, touch.y, PRESET_COUNT);
        if (i >= 0) tune(PRESETS[i].mhz);
        showPresets(false);                // a tap anywhere else goes back
      } else press(screenButtonAt(touch.x, touch.y));
    }
    readSerial();

    float floorDb = 0;
    if (listen(&floorDb)) {
      updates++;
      for (int x = 0; x < TRACE_POINTS; x++) {
        peak[x] = std::max(peak[x], level[x]);
        row[x] = snapshots ? std::max(row[x], level[x]) : level[x];
      }
      if (++snapshots == SNAPSHOTS_A_ROW) {
        screenAddRow(canvas, row);
        snapshots = 0;
      }
      if (!listing) {
        screenDraw(canvas, {mhz, labelFor(mhz), level, hold ? peak : nullptr});
        canvas.pushSprite(0, 0);
      }
    } else failures++;

    int64_t now = esp_timer_get_time();
    if (now - since >= 1000000) {
      if (logging)
        ESP_LOGI(TAG, "%u MHz, %.1f updates a second, %d failed, floor %.1f dBFS, peak %.1f dB", mhz,
                 updates * 1e6 / (now - since), failures, floorDb, *std::max_element(level, level + TRACE_POINTS));
      updates = failures = 0;
      since = now;
    }
    vTaskDelay(1);                         // lets the idle task feed the watchdog
  }
}
