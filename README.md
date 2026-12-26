# ESP32 Spectrum

A live radio spectrum on an M5Stack CoreS3: 24 MHz at a time, anywhere from 1831 to 2799 MHz,
with a trace and a scrolling waterfall. No browser or computer needed. It only receives: it
transmits nothing and decodes nothing.

## How it works

- **The radio.** It puts the ESP32-S3's own Wi-Fi receiver to work as a general one, using the
  method from [ESP-SDR](https://github.com/ESPARGOS/esp-sdr) at commit `3ab3b65`. Each
  snapshot is 0.4 ms at 40 million samples a second.
- **The picture.** Snapshot, 512-point FFTs, draw, repeat, about 14 times a second. The screen
  stays idle during a snapshot so it doesn't interfere. Heights are relative to the noise, and
  a grid line is 10 dB: the levels are not calibrated.
- **Not everything shows.** It listens about half a percent of the time, so short bursts
  such as Bluetooth come and go. Hold keeps the peaks. A strong signal nearby can also
  show up faintly where it isn't.

## Using it

| Touch | Does |
| --- | --- |
| Top line | Opens the page of presets |
| < Preset, Preset > | Steps through the presets |
| -5 MHz, +5 MHz | Moves the frequency |
| Hold | Keeps the peaks, in yellow |

Presets: 1845 and 1855 (band 3 mobile), 2140 (band 1), 2437 (Wi-Fi channel 6), 2450 (microwave
ovens), 2480 (Bluetooth), 2625 (a try for Starlink) and 2650 (band 7).

## Run it

Needs [PlatformIO](https://platformio.org). From `firmware/`:

```bash
pio run -t upload
```

That replaces everything on the board. To keep a launcher such as Jukebox, write
`.pio/build/m5stack-cores3/firmware.bin` to one of its slots instead.

Over serial, `tune 2450`, `hold`, `presets` and `log` do what they say, and `shot` sends the
screen to `tools/screenshot.py`.

## Changing the ESP-IDF version

Don't, without checking. The receiver relies on private details of Espressif's PHY library, so
`platformio.ini` pins ESP-IDF 5.5.5, whose ESP32-S3 PHY archives (`libphy`, `librftest`,
`libbtbb`, `libbttestmode`, `librfate`) are byte for byte those ESP-SDR was written against. With
any other version, compare those files first. The build stops if anything lands in the memory
the radio writes to (`sram_guard.ld`).

## Licence

GPL version 3 (`LICENSE`), because the receiver code comes from ESP-SDR.
