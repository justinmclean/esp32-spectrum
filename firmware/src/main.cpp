// Radio spectrum viewer on the M5Stack CoreS3 / CoreS3 SE: 24 MHz of live spectrum anywhere
// from about 1.8 to 2.7 GHz, as a trace and a scrolling waterfall, zooming in to 3 MHz. Receive only.
//
// Each update is a snapshot: capture 0.4 ms at 40 MS/s, stop, average the FFTs, draw, repeat.
// The screen is idle while the radio listens, as its SPI traffic is loud. The changed rows are sent
// from the other core, overlapping the FFTs, after the next capture. Nothing is decoded.
// The board's own noise lines are learned and taken out, and a tap on a peak says what it
// probably is.
//
// Scan sweeps the whole range in 24 MHz blocks and lists what stands out. DECT shows which
// cordless phone channels are in use, and Zigbee how busy each Zigbee channel is.
//
// Serial: "tune 2450", "zoom 1872" (in, there), "out", "up", "down", "name 1870" (as a tap there),
// "raw", "city", "hold", "presets", "scan", "dect", "zigbee", "gain 40" or "gain auto", and "log". "shot" saves the
// screen (tools/screenshot.py).
#include <M5Unified.h>
#include <cstdlib>
#include <cstring>
#include <new>
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "rom/ets_sys.h"
#include "esp_log.h"
#include "dect.h"
#include "esp_timer.h"
#include "labels.h"
#include "labels_page.h"
#include "receiver.h"
#include "scan.h"
#include "screen.h"
#include "soc/soc.h"
#include "soc/usb_serial_jtag_reg.h"
#include "spectrum.h"
#include "view.h"
#include "preamble.h"
#include "zigbee.h"
#include "zoom.h"

static const int SNAPSHOTS_A_ROW = 3;      // the waterfall moves on every third snapshot
static const int SCAN_FFTS = 16;           // a shorter snapshot while scanning: 0.2 ms
static const unsigned GAIN = 70;           // fixed, so the labeller's idea of an empty band holds
static const char *TAG = "spectrum";

static M5Canvas canvas(&M5.Display), page(&M5.Display), fall;   // the spectrum, the presets, the waterfall

// A checksum of each band of rows the display shows, so pushCanvas() sends only the bands that
// changed: most updates change the trace and nothing else.
static const int BAND = 8;   // rows
static uint32_t bandSum[SCREEN_H / BAND];
static bool shownValid;
static volatile bool sending;

static uint32_t sumOf(const uint32_t *p) {
  uint32_t a = 0, b = 0;
  for (int i = 0; i < BAND * SCREEN_W / 2; i += 2) {
    a += p[i] ^ (a >> 7);
    b += p[i + 1] ^ (b << 3);
  }
  return a * 31 + b;
}

// The changed rows go to the display from a task on the other core, started just after the next
// capture: the radio still listens with the display quiet, and the 20 ms send overlaps the FFTs.
// It sends straight from the canvas, so nothing draws on the canvas until it has finished.
struct Rows { int16_t y, h; };
static Rows toSend[SCREEN_H / BAND];
static int nToSend;
static bool pending;
static TaskHandle_t sender, waiting;

static void sendTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    M5.Display.startWrite();
    for (int i = 0; i < nToSend; i++)
      M5.Display.pushImage(0, toSend[i].y, SCREEN_W, toSend[i].h,
                           (const lgfx::swap565_t *)canvas.getBuffer() + (size_t)toSend[i].y * SCREEN_W);
    M5.Display.endWrite();
    TaskHandle_t w = waiting;
    waiting = nullptr;
    sending = false;
    if (w) xTaskNotifyGive(w);
  }
}

// Wait until the display is quiet: before a capture, and before anything else draws to it.
static void waitPush() {
  if (!sender) {
    M5.Display.waitDisplay();
    return;
  }
  while (sending) {
    waiting = xTaskGetCurrentTaskHandle();
    if (sending) ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50));
  }
}

// Called just after each capture: sends what pushCanvas() left.
static void startPush() {
  if (!pending) return;
  pending = false;
  sending = true;
  xTaskNotifyGive(sender);
}

static void pushCanvas() {
  if (!sender) {
    canvas.pushSprite(0, 0);
    return;
  }
  waitPush();
  const uint32_t *now = (const uint32_t *)canvas.getBuffer();
  nToSend = 0;
  for (int y = 0, k = 0; y < SCREEN_H; y += BAND, k++) {
    const uint32_t sum = sumOf(now + (size_t)y * SCREEN_W / 2);
    if (shownValid && sum == bandSum[k]) continue;
    bandSum[k] = sum;
    if (nToSend && toSend[nToSend - 1].y + toSend[nToSend - 1].h == y) toSend[nToSend - 1].h += BAND;
    else toSend[nToSend++] = {(int16_t)y, (int16_t)BAND};
  }
  shownValid = true;
  pending = nToSend > 0;
}
static ZoomView zoom;
static NoiseLines lines;
static PeakLabeller *labeller;             // about 10 KB, in PSRAM
static Scanner scanner;
static DectActivity dect;
static ZigbeeActivity zigbee;
static int city = PHONE_SYDNEY_MELBOURNE, gain = GAIN, bins = 512, lastGain;
static unsigned tuned;
static bool hold, raw, logging, listing, naming, scanning, dectOn, zigbeeOn, restart = true, fresh = true;
static float level[TRACE_POINTS], peak[TRACE_POINTS], row[TRACE_POINTS];
static int snapshots;                      // towards the next waterfall row

static void clearPeak() { std::fill(peak, peak + TRACE_POINTS, -100.0f); }

// After any change of view: retune and drop a capture if the frequency moved, start learning the
// lines again if the FFT size changed, and start the picture afresh.
static void settle() {
  if ((unsigned)zoom.tuneMhz() != tuned && receiver_tune(zoom.tuneMhz())) {
    tuned = zoom.tuneMhz();
    restart = fresh = true;
  }
  if (zoom.fftSize() != bins) {
    bins = zoom.fftSize();
    lines.reset();
    restart = fresh = true;
  }
  naming = false;
  snapshots = 0;
  clearPeak();
  screenClearWaterfall(fall);
}

static void tune(unsigned to) {
  zoom.begin(std::clamp(to, RECEIVER_MIN_MHZ, RECEIVER_MAX_MHZ));
  settle();
}

static void zoomIn(float mhz) {
  naming = false;
  if (zoom.in(mhz)) settle();
}

static void setGain(int step) {   // -1 for automatic
  gain = step;
  if (step < 0) receiver_gain_auto();
  else receiver_gain_manual(std::min((unsigned)step, receiver_gain_max()));
  lines.reset();
}

static void name(float mhz) {
  labeller->begin(city, mhz);
  naming = true;
}

// A short tap names the peak there, or closes the answer. A double tap or a long press zooms in.
static void tapTrace(int x, bool zoomIt) {
  if (zoomIt) zoomIn(zoom.mhzAt(x));
  else if (naming) naming = false;
  else name(zoom.mhzAt(x));
}

static void toggleHold() {
  hold = !hold;
  clearPeak();
}

static void showPresets(bool on) {
  listing = on;
  if (!on) return;
  screenDrawPresets(page, PRESETS, PRESET_COUNT, zoom.span() >= VIEW_MHZ ? tuned : 0, phoneCityName(city));
  waitPush();
  pending = false;
  page.pushSprite(0, 0);
  shownValid = false;
}

static void nextCity() {
  city = (city + 1) % PHONE_CITIES;
  naming = false;
  scanner.setCity(city);
}

static void drawScan() {
  waitPush();
  screenDrawScan(canvas, scanner, phoneCityName(city));
  pushCanvas();
}

static void startScan() {
  listing = dectOn = zigbeeOn = false;
  scanning = true;
  scanner.begin(city);
  drawScan();
}

// Back to the spectrum: where it was, or at mhz.
static void stopScan(unsigned mhz = 0) {
  scanning = dectOn = zigbeeOn = false;
  if (mhz) zoom.begin(std::clamp(mhz, RECEIVER_MIN_MHZ, RECEIVER_MAX_MHZ));
  settle();
}

static void drawDect() {
  waitPush();
  screenDrawDect(canvas, dect, esp_timer_get_time() / 1000);
  pushCanvas();
}

static void startDect() {
  listing = scanning = zigbeeOn = false;
  dectOn = true;
  dect.begin();
  drawDect();
}

static void drawZigbee() {
  waitPush();
  screenDrawZigbee(canvas, zigbee, esp_timer_get_time() / 1000);
  pushCanvas();
}

static void startZigbee() {
  listing = scanning = dectOn = false;
  zigbeeOn = true;
  zigbee.begin();
  drawZigbee();
}

// One snapshot of a quarter of the Zigbee band: for each FFT, the power in the middle of each of its
// four channels and in the gaps either side. Four snapshots at each tuning, then on to the next.
static void zigbeeOnce() {
  typedef ZigbeeActivity Z;
  static uint32_t power[SPECTRUM_BINS];
  static float db[(RECEIVER_MAX_SAMPLES / SPECTRUM_BINS) * Z::PER_TUNE * Z::PARTS];
  static int8_t part[SPECTRUM_BINS];   // for each bin, k * PARTS + part, or -1
  static int counts[Z::PER_TUNE * Z::PARTS];
  static int snapshots, mapped = -1;
  const int t = snapshots / 4 % Z::TUNES;
  if (tuned != (unsigned)Z::tuneMhz(t) && receiver_tune(Z::tuneMhz(t))) {
    tuned = Z::tuneMhz(t);
    restart = fresh = true;
  }
  if (mapped != t) {
    mapped = t;
    std::fill(counts, counts + Z::PER_TUNE * Z::PARTS, 0);
    const float step = 40.0f / SPECTRUM_BINS;   // bin b is at tuned + (b - 256) * step
    for (int b = 0; b < (int)SPECTRUM_BINS; b++) {
      const float mhz = Z::tuneMhz(t) + (b - (int)SPECTRUM_BINS / 2) * step;
      part[b] = -1;
      if (fabsf(mhz - Z::tuneMhz(t)) < Z::SPIKE_MHZ) continue;
      for (int k = 0; k < Z::PER_TUNE; k++) {
        const float mid = Z::channelMhz(t * Z::PER_TUNE + k);
        int p = -1;
        if (fabsf(mhz - mid) <= Z::WIDTH_MHZ / 2) p = Z::MIDDLE;
        else if (fabsf(mhz - (mid - Z::GAP_MHZ)) <= 0.5f) p = Z::BELOW;
        else if (fabsf(mhz - (mid + Z::GAP_MHZ)) <= 0.5f) p = Z::ABOVE;
        if (p < 0) continue;
        part[b] = k * Z::PARTS + p;   // a gap is shared by two channels: the lower one takes it
        counts[part[b]]++;
        break;
      }
    }
    // The shared gaps: the gap below channel k + 1 is the gap above channel k.
    for (int k = 0; k + 1 < Z::PER_TUNE; k++) counts[(k + 1) * Z::PARTS + Z::BELOW] = counts[k * Z::PARTS + Z::ABOVE];
  }
  waitPush();
  const int ffts = RECEIVER_MAX_SAMPLES / SPECTRUM_BINS;
  const uint32_t *samples = receiver_capture(ffts * SPECTRUM_BINS, RECEIVER_40_MSPS);
  startPush();
  if (!samples) return;
  if (fresh) {
    fresh = false;
    return;
  }
  for (int f = 0; f < ffts; f++) {
    spectrum_power_n(samples + f * SPECTRUM_BINS, SPECTRUM_BINS, restart, power);
    restart = false;
    float sum[Z::PER_TUNE * Z::PARTS] = {};
    for (int b = 0; b < (int)SPECTRUM_BINS; b++)
      if (part[b] >= 0) sum[part[b]] += power[b];
    for (int k = 0; k + 1 < Z::PER_TUNE; k++) sum[(k + 1) * Z::PARTS + Z::BELOW] = sum[k * Z::PARTS + Z::ABOVE];
    float *out = db + f * Z::PER_TUNE * Z::PARTS;
    for (int j = 0; j < Z::PER_TUNE * Z::PARTS; j++) out[j] = spectrum_dbfs(counts[j] ? sum[j] / counts[j] : 0);
  }
  zigbee.add(t, db, ffts);

  // The start of a Zigbee packet on this tuning's channels. A strong packet is heard faintly next
  // door too, so a find counts only if the channels either side are quieter. They are looked at only
  // when there is a find, as each look takes several milliseconds.
  PreambleResult found[Z::PER_TUNE + 2];
  bool looked[Z::PER_TUNE + 2] = {};
  auto look = [&](int k) {   // k from -1 to PER_TUNE
    const int i = t * Z::PER_TUNE + k;
    if (!looked[k + 1])
      found[k + 1] = i < 0 || i >= Z::CHANNELS ? PreambleResult{0, 0, 0, false}
                                                : findPreamble(samples, ffts * SPECTRUM_BINS, Z::channelMhz(i) - tuned);
    looked[k + 1] = true;
    return found[k + 1];
  };
  for (int k = 0; k < Z::PER_TUNE; k++)
    if (look(k).found && found[k + 1].power >= look(k - 1).power && found[k + 1].power >= look(k + 1).power)
      zigbee.heard(t * Z::PER_TUNE + k, esp_timer_get_time() / 1000, found[k + 1].repeat);
  if (++snapshots % 16 == 0) drawZigbee();
}

// One snapshot of the DECT band: each channel's power in each 12.8 us FFT, as a burst may fill
// only part of the snapshot. The page is drawn every fourth snapshot, between captures.
static void dectOnce() {
  static uint32_t power[SPECTRUM_BINS];
  static float db[(RECEIVER_MAX_SAMPLES / SPECTRUM_BINS) * DectActivity::CHANNELS];
  static int snapshots;
  if (tuned != DectActivity::TUNE_MHZ && receiver_tune(DectActivity::TUNE_MHZ)) {
    tuned = DectActivity::TUNE_MHZ;
    restart = fresh = true;
  }
  waitPush();
  // Left to itself the loop comes round every 40 ms exactly, so it would only ever look at the same
  // few moments of DECT's 10 ms frame, and miss a base that sends at any other. A random wait spreads
  // the snapshots over the whole frame.
  ets_delay_us(esp_random() % 10000);
  const int ffts = RECEIVER_MAX_SAMPLES / SPECTRUM_BINS;
  const uint32_t *samples = receiver_capture(ffts * SPECTRUM_BINS, RECEIVER_40_MSPS);
  startPush();
  if (!samples) return;
  if (fresh) {
    fresh = false;
    return;
  }
  const float step = 40.0f / SPECTRUM_BINS;   // bin b is at tuned + (b - 256) * step
  for (int f = 0; f < ffts; f++) {
    spectrum_power_n(samples + f * SPECTRUM_BINS, SPECTRUM_BINS, restart, power);
    restart = false;
    for (int ch = 0; ch < DectActivity::CHANNELS; ch++) {
      const float mid = DectActivity::channelMhz(ch);
      float sum = 0;
      int n = 0;
      for (int b = 0; b < (int)SPECTRUM_BINS; b++) {
        const float mhz = tuned + (b - (int)SPECTRUM_BINS / 2) * step;
        if (fabsf(mhz - mid) > DectActivity::WIDTH_MHZ / 2 || fabsf(mhz - tuned) < DectActivity::SPIKE_MHZ) continue;
        sum += power[b];
        n++;
      }
      db[f * DectActivity::CHANNELS + ch] = spectrum_dbfs(n ? sum / n : 0);
    }
  }
  dect.add(db, ffts, esp_timer_get_time() / 1000);
  if (++snapshots % 4 == 0) drawDect();
}

// One snapshot of the sweep. The page is drawn once per block, between captures.
static void scanOnce() {
  static uint32_t power[SPECTRUM_BINS];
  static float mean[SPECTRUM_BINS], db[SPECTRUM_BINS];
  static int64_t sweepStart;
  if ((unsigned)scanner.tuneMhz() != tuned && receiver_tune(scanner.tuneMhz())) {
    tuned = scanner.tuneMhz();
    restart = fresh = true;
  }
  waitPush();
  const uint32_t *samples = receiver_capture(SCAN_FFTS * SPECTRUM_BINS, RECEIVER_40_MSPS);
  startPush();
  if (!samples) return;
  if (fresh) {
    fresh = false;
    return;
  }
  std::fill(mean, mean + SPECTRUM_BINS, 0.0f);
  for (int i = 0; i < SCAN_FFTS; i++) {
    spectrum_power_n(samples + i * SPECTRUM_BINS, SPECTRUM_BINS, restart, power);
    restart = false;
    for (unsigned b = 0; b < SPECTRUM_BINS; b++) mean[b] += (float)power[b] / SCAN_FFTS;
  }
  for (unsigned b = 0; b < SPECTRUM_BINS; b++) db[b] = spectrum_dbfs(mean[b]);
  const int sweep = scanner.sweep();
  if (!scanner.add(db, SPECTRUM_BINS, tuned - 20.0f / SPECTRUM_BINS, 40)) return;
  if (scanner.sweep() != sweep) {
    const int64_t now = esp_timer_get_time();
    if (logging && sweepStart) ESP_LOGI(TAG, "scan: sweep %d took %lld ms", sweep + 1, (now - sweepStart) / 1000);
    sweepStart = now;
  }
  drawScan();
}

static void press(Button b) {
  switch (b) {
    case OUT: naming = false; if (zoom.out()) settle(); break;
    case DOWN: zoom.move(-zoom.span() / 4); settle(); break;
    case UP: zoom.move(zoom.span() / 4); settle(); break;
    case HOLD: toggleHold(); break;
    case CLEAN: raw = !raw; clearPeak(); break;
    case TITLE: showPresets(true); break;
    default: break;
  }
}

// One snapshot into level[], in dB above the noise floor. -1 if the capture failed, 0 if it was
// the first after a retune, which is thrown away.
static int listen(float *floorDb) {
  static uint32_t power[SPECTRUM_MAX_BINS];
  static float mean[SPECTRUM_MAX_BINS], db[SPECTRUM_MAX_BINS], cleaned[SPECTRUM_MAX_BINS], column[TRACE_POINTS];
  waitPush();
  const int ffts = RECEIVER_MAX_SAMPLES / bins;
  const uint32_t *samples = receiver_capture(ffts * bins, RECEIVER_40_MSPS);
  startPush();
  if (!samples) return -1;
  lastGain = samples[0] >> 20 & 0xff;
  if (fresh) {
    fresh = false;
    return 0;
  }
  std::fill(mean, mean + bins, 0.0f);
  for (int i = 0; i < ffts; i++) {
    spectrum_power_n(samples + i * bins, bins, restart, power);
    restart = false;
    for (int b = 0; b < bins; b++) mean[b] += (float)power[b] / ffts;
  }
  for (int b = 0; b < bins; b++) db[b] = spectrum_dbfs(mean[b]);
  // Bin bins / 2 is the tuned frequency, so the middle of the 40 MHz is half a bin below it.
  const float centre = tuned - 20.0f / bins;
  lines.clean(db, cleaned, bins, centre, 40);
  if (naming && labeller->working()) labeller->add(cleaned, bins, centre, 40, lines);
  if (raw) {   // as before: drawn straight across the receiver's spike at the tuned frequency
    const int m = bins / 2;
    for (int i = -1; i <= 1; i++) db[m + i] = db[m - 2] + (i + 2) / 4.0f * (db[m + 2] - db[m - 2]);
  }
  const float *shown = raw ? db : cleaned;
  zoom.columns(shown, bins, centre, 40, column);
  *floorDb = noiseFloor(shown, bins);
  for (int x = 0; x < TRACE_POINTS; x++) level[x] = column[x] - *floorDb;
  return 1;
}

static void draw() {
  waitPush();
  screenDraw(canvas, {zoom.middle(), zoom.span(), zoom.span() >= VIEW_MHZ ? presetName(tuned) : "", level,
                      hold ? peak : nullptr, raw});
  fall.pushSprite(&canvas, 0, FALL_Y);
  if (!raw) drawLineTicks(canvas, lines, zoom.left(), zoom.right(), TRACE_Y);
  if (naming) drawLabel(canvas, *labeller, FALL_Y);
  pushCanvas();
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
  else if (!strcmp(line, "out")) press(OUT);
  else if (!strcmp(line, "up")) press(UP);
  else if (!strcmp(line, "down")) press(DOWN);
  else if (!strcmp(line, "raw")) press(CLEAN);
  else if (!strcmp(line, "city")) {
    nextCity();
    showPresets(listing);
    if (scanning) drawScan();
  } else if (!strcmp(line, "scan")) {
    if (scanning) stopScan();
    else startScan();
  } else if (!strcmp(line, "dect")) {
    if (dectOn) stopScan();
    else startDect();
  } else if (!strcmp(line, "zigbee")) {
    if (zigbeeOn) stopScan();
    else startZigbee();
  }
  else if (!strcmp(line, "gain auto")) setGain(-1);
  else if (!strncmp(line, "gain ", 5)) setGain(atoi(line + 5));
  else if (!strncmp(line, "tune ", 5)) tune(strtoul(line + 5, nullptr, 10));
  else if (!strncmp(line, "zoom ", 5)) zoomIn(strtof(line + 5, nullptr));
  else if (!strncmp(line, "name ", 5)) name(strtof(line + 5, nullptr));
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
  for (M5Canvas *c : {&canvas, &page, &fall}) {
    c->setPsram(true);
    c->setColorDepth(16);
    if (!c->createSprite(SCREEN_W, c == &fall ? FALL_H : SCREEN_H)) fail("No memory for the screen");
  }
  xTaskCreatePinnedToCore(sendTask, "send", 4096, nullptr, 5, &sender, 1);
  void *room = heap_caps_malloc(sizeof(PeakLabeller), MALLOC_CAP_SPIRAM);
  if (!room) fail("No memory for naming peaks");
  labeller = new (room) PeakLabeller;
  screenBegin(canvas);
  lines.reset();
  zoom.begin(1845);
  if (!receiver_init(zoom.tuneMhz())) fail("The radio did not start");
  tuned = zoom.tuneMhz();
  settle();
  setGain(GAIN);

  int updates = 0, failures = 0;
  bool onTrace = false;                    // the finger went down on the picture
  int64_t since = esp_timer_get_time();
  for (;;) {
    M5.update();
    auto touch = M5.Touch.getDetail();
    if (touch.wasPressed()) {
      onTrace = false;
      if (dectOn || zigbeeOn) {
        const int i = screenDectAt(touch.x, touch.y);   // the same two buttons on both
        if (i == SCAN_BACK) stopScan();
        else if (i == SCAN_RESTART) dectOn ? startDect() : startZigbee();
      } else if (scanning) {
        const int i = screenScanAt(touch.x, touch.y);
        const Found *list;
        const int n = scanner.found(&list);
        if (i == SCAN_BACK) stopScan();
        else if (i == SCAN_RESTART) startScan();
        else if (i == SCAN_PICTURE) stopScan(lroundf(scanner.mhzAt(touch.x)));
        else if (i >= 0 && i < n) stopScan(lroundf((list[i].from + list[i].to) / 2));
      } else if (listing) {
        int i = screenPresetAt(touch.x, touch.y, PRESET_COUNT);
        if (i == PRESET_CITY) nextCity(), showPresets(true);   // stays on the page
        else if (i == PRESET_SCAN) startScan();
        else if (i == PRESET_DECT) startDect();
        else if (i == PRESET_ZIGBEE) startZigbee();
        else {
          if (i >= 0) tune(PRESETS[i].mhz);
          showPresets(false);              // a tap anywhere else goes back
        }
      } else {
        Button b = screenButtonAt(touch.x, touch.y);
        if (b == TRACE) onTrace = true;
        else press(b);
      }
    } else if (onTrace && touch.wasHold()) {
      onTrace = false;
      tapTrace(touch.x, true);
    } else if (onTrace && touch.wasClicked()) {
      onTrace = false;
      tapTrace(touch.x, touch.getClickCount() >= 2);
    }
    readSerial();
    if (scanning || dectOn || zigbeeOn) {
      if (scanning) scanOnce();
      else if (dectOn) dectOnce();
      else zigbeeOnce();
      vTaskDelay(1);
      continue;
    }

    float floorDb = 0;
    const int64_t started = esp_timer_get_time();
    const int got = listen(&floorDb);
    if (got > 0) {
      updates++;
      for (int x = 0; x < TRACE_POINTS; x++) {
        peak[x] = std::max(peak[x], level[x]);
        row[x] = snapshots ? std::max(row[x], level[x]) : level[x];
      }
      if (++snapshots == SNAPSHOTS_A_ROW) {
        screenAddRow(fall, row);
        snapshots = 0;
      }
      if (!listing) draw();
    } else if (got < 0) failures++;
    const int64_t took = esp_timer_get_time() - started;

    int64_t now = esp_timer_get_time();
    if (now - since >= 1000000) {
      if (logging)
        ESP_LOGI(TAG, "%u MHz, span %.0f, FFT %d, %.1f updates a second, last snapshot %lld ms, %d failed, "
                 "gain %d, floor %.1f dBFS, %d lines", tuned, zoom.span(), bins, updates * 1e6 / (now - since),
                 took / 1000, failures, lastGain, floorDb, lines.count());
      updates = failures = 0;
      since = now;
    }
    vTaskDelay(1);                         // lets the idle task feed the watchdog
  }
}
