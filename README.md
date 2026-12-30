# ESP32 Spectrum

A live radio spectrum on an M5Stack CoreS3: 24 MHz at a time, anywhere from about 1.8 to 2.7 GHz,
with a trace and a scrolling waterfall. It zooms in to 3 MHz, hides the board's own noise, says what
a peak probably is when you tap it, can scan the whole range, and shows which DECT cordless phone
channels are in use and which Zigbee channels are busy. No browser or computer needed. It only
receives and shows how strong signals are.

![Band 3 towers, Wi-Fi, a named peak, a 3 MHz zoom, Bluetooth with Hold on, a scan of the whole range, the DECT and Zigbee pages, and the presets](docs/spectrum.png)

## How it works

- **The radio.** It puts the ESP32-S3's own Wi-Fi receiver to work as a general one, using the
  method from [ESP-SDR](https://github.com/ESPARGOS/esp-sdr) at commit `3ab3b65`. Each
  snapshot is 0.4 ms at 40 million samples a second.
- **The picture.** Snapshot, FFTs, draw, repeat, about 19 times a second at 24 MHz. The screen stays
  idle during a snapshot, and only the rows that changed are sent to it. The gain is fixed. Heights are relative to the noise, and a grid line is
  10 dB: the levels are not calibrated. It listens under 1% of the time, so short
  bursts such as Bluetooth come and go. Hold keeps the peaks.
- **Zoom.** 24, 12, 6 or 3 MHz across the screen. Zoomed in, the FFTs are longer (1024 or 2048
  points, about 20 kHz a step at 2048), so there is more real detail, not just a bigger picture.
- **The board's noise.** The board makes thin lines that never change, mostly at multiples of 40
  MHz (its crystal) and 48 MHz (probably its USB clock). It learns them over a few seconds and
  takes them out of the picture, leaving a small orange tick at the top where each one was. Raw
  shows them again. It starts learning again when the zoom changes the FFT length.
- **Naming a peak.** Tap a peak and it watches that spot for 40 snapshots, about 3 seconds, then
  says what it probably is: a carrier's tower, a phone, DECT, Wi-Fi, Bluetooth, the board's own
  noise and so on. It goes by the frequency, how wide the signal is and how often it's there, and
  which carrier holds which frequencies in the chosen city. The names are best guesses, not
  identifications: nothing is decoded.
- **Scan.** Sweeps 1831 to 2799 MHz in 41 blocks of 24 MHz, four short snapshots each, about 7.5
  seconds a sweep, and draws the whole range at about 3 MHz a column. Under it are the five
  strongest signals, named the same way, leaving out the board's own lines. A signal not seen for
  two sweeps drops off the list, and one missed in the latest sweep is greyed. Wi-Fi comes in
  pieces, as a snapshot catches only part of it, so pieces in the 2.4 GHz band are joined up to the
  width of one channel. Tap the picture or a signal to look at it in the spectrum.
- **DECT.** Cordless phones use 10 channels between 1880 and 1900 MHz, 1.728 MHz apart. A base sends
  a short burst, about 0.37 ms, every 10 ms even when no one is on a call. The page tunes to 1893
  MHz and checks each channel, averaged over 51 µs at a time, right through every snapshot, starting
  each snapshot at a random point in that 10 ms, so a base is caught whichever slot it uses. A
  channel is in use if a burst stands 10 dB above its noise within the last 5 seconds, and its row
  shows how strong the bursts are and how many snapshots caught one in those 5 seconds, so one stray
  burst and a base heard steadily don't look the same. Something
  that lifts several channels at once is not a burst and is ignored. It shows channels in use, not
  how many bases or phones there are: one base with a call on can use two channels, and nothing is
  decoded.
- **Zigbee.** Zigbee, Thread and Matter use 16 channels, 11 to 26, from 2405 to 2480 MHz, 5 MHz
  apart. The page goes through them in four tunings of four channels. A bar shows how often a
  channel has a narrow burst, with its middle up and the gaps either side not. Wi-Fi lifts the gaps
  too, so it is shown apart, in orange under the channels it covers. Bluetooth also makes narrow
  bursts: its adverts on 2402, 2426 and 2480 MHz lift channels 11, 15 and 26. So a channel only
  turns green, as Zigbee, when the start of an 802.15.4 packet is found on it. Every packet starts
  with the same 16 µs symbol sent 8 times, so the page looks for a channel that repeats itself every
  16 µs but not every 8 µs, which Bluetooth, Wi-Fi and steady carriers don't. Nothing after that is
  read. Only packets that start during a snapshot are caught, so a quiet network can take minutes to
  turn green, and it stays green for 10 minutes. The line above the bars gives each green channel's
  number of finds since it turned green and the best match, from 0.9 (the least that counts) to 1,
  so a channel that is green on one find is easy to spot.

## Using it

| Touch | Does |
| --- | --- |
| Top line | Opens the page of presets |
| Tap on the picture | Names the peak there. Tap again to close the answer |
| Double tap or long press | Zooms in there |
| Out | Zooms out a step |
| - and + | Moves by a quarter of the screen: 6 MHz at full width |
| Hold | Keeps the peaks, in yellow |
| Clean | Switches to Raw, which shows the board's noise lines |

Presets: 1845 and 1860 (band 3 mobile), 2140 (band 1), 2437 (Wi-Fi channel 6), 2450 (microwave
ovens), 2480 (Bluetooth), 2625 (a try for Starlink) and 2660 (band 7). Under them is the city, for
naming towers (tap it for the next one), Scan, DECT and Zigbee. It starts at Sydney/Melbourne, as
Tower Compare does, and the others are Brisbane, Perth/Adelaide, Canberra, Darwin and Hobart.

## Run it

Needs [PlatformIO](https://platformio.org). From `firmware/`:

```bash
pio run -t upload
```

Over serial, `tune 2450`, `zoom 1872` (in, there), `out`, `up`, `down`, `name 1870` (as a tap
there), `raw`, `city`, `hold`, `presets`, `scan`, `dect`, `zigbee`, `gain 40` or `gain auto`, and
`log` do what they say, and `shot` sends the screen to `tools/screenshot.py`.

The tests in `test/` run on a computer. The command for each is at the top of the file.

## ESP-IDF version

Keep ESP-IDF at 5.5.5, as set in `platformio.ini`. The receiver calls undocumented functions in
Espressif's ESP32-S3 radio library, and 5.5.5 has exactly the same library files as the ESP-IDF
version ESP-SDR uses.

## Licence

GPL version 3 (`LICENSE`), because the receiver code comes from ESP-SDR.
