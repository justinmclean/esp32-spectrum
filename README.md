# ESP32 Spectrum

A live radio spectrum on an M5Stack CoreS3: 24 MHz at a time, anywhere from 1831 to about
2750 MHz (ESP-SDR's measured limit for the S3), with a trace and a scrolling waterfall. No
browser or computer needed. It only receives and shows how strong signals are.

![The presets, and the page that picks them](docs/spectrum.png)

![Mobile bands around Hobart, 1831 to 2660 MHz](docs/bands.png)

## How it works

- **The radio.** It puts the ESP32-S3's own Wi-Fi receiver to work as a general one, using the
  method from [ESP-SDR](https://github.com/ESPARGOS/esp-sdr) at commit `3ab3b65`. Each
  snapshot is 0.4 ms at 40 million samples a second.
- **The picture.** Snapshot, 512-point FFTs, draw, repeat, about 14 times a second. The screen
  stays idle during a snapshot so it doesn't interfere. Heights are relative to the noise, and
  a grid line is 10 dB: the levels are not calibrated.
- **Not everything shows.** It listens about half a percent of the time, so short bursts
  such as Bluetooth come and go. Hold keeps the peaks.

## Using it

| Touch | Does |
| --- | --- |
| Top line | Opens the page of presets |
| < Preset, Preset > | Steps through the presets |
| -5 MHz, +5 MHz | Moves the frequency |
| Hold | Keeps the peaks, in yellow |

Presets: 1845 and 1860 (band 3 mobile), 2140 (band 1), 2437 (Wi-Fi channel 6), 2450 (microwave
ovens), 2480 (Bluetooth), 2625 (a try for Starlink) and 2660 (band 7).

## Run it

Needs [PlatformIO](https://platformio.org). From `firmware/`:

```bash
pio run -t upload
```

Over serial, `tune 2450`, `hold`, `presets` and `log` do what they say, and `shot` sends the
screen to `tools/screenshot.py`.

## ESP-IDF version

Keep ESP-IDF at 5.5.5, as set in `platformio.ini`. The receiver uses undocumented parts of
Espressif's radio library, which can change between versions without notice, and 5.5.5 is the
version ESP-SDR was written for. On another version it may build but not receive.

## Licence

GPL version 3 (`LICENSE`), because the receiver code comes from ESP-SDR.
