#!/usr/bin/env python3
"""Make docs/spectrum.png: the screen at every preset, then the page of presets, in a 3 x 3 grid.

    python3 tools/preset_sheet.py /dev/cu.usbmodem101 docs/spectrum.png

Reads the presets from firmware/src/view.h. Bluetooth is taken with Hold on, as its bursts are
too short to catch otherwise. Given frequencies instead, it takes just those, for docs/bands.png:

    python3 tools/preset_sheet.py /dev/cu.usbmodem101 docs/bands.png 1831 1845 1870 2120 2140 2160 2640 2660 2680
"""
import os
import re
import struct
import sys
import time
import zlib

import serial

W, H, GAP, GREY = 320, 240, 9, (80, 80, 80)


def send(s, line, wait):
    s.write((line + "\n").encode())
    time.sleep(wait)
    s.read(1000000)


def shot(s):
    s.write(b"shot\n")
    head, start = b"", time.time()
    while not (b"SHOT " in head and head.endswith(b"\n")):
        head += s.read(1)
        if time.time() - start > 10:
            sys.exit("no answer to shot")
    w, h = map(int, head.split(b"SHOT ")[-1].split())
    data = s.read(w * h * 2)
    if (w, h) != (W, H) or len(data) != w * h * 2:
        sys.exit("short screenshot")
    px = []
    for i in range(0, len(data), 2):
        v = data[i] << 8 | data[i + 1]   # M5GFX readRect gives byte-swapped RGB565
        px.append(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31))
    return px


def main():
    port, out = sys.argv[1], sys.argv[2]
    view = open(os.path.join(os.path.dirname(__file__), "..", "firmware", "src", "view.h")).read()
    presets = re.findall(r'\{(\d+), "([^"]+)"\}', view.split("PRESETS[]")[1].split("};")[0])
    if sys.argv[3:]:
        presets = [(mhz, "") for mhz in sys.argv[3:]]
    s = serial.Serial(port, 115200, timeout=1)
    time.sleep(2)
    s.read(1000000)
    shots = []
    for mhz, label in presets:
        send(s, "tune " + mhz, 3)
        if label == "Bluetooth":
            send(s, "hold", 8)
            shots.append(shot(s))
            send(s, "hold", 0.5)
        else:
            shots.append(shot(s))
    if not sys.argv[3:]:
        send(s, "presets", 1.5)
        shots.append(shot(s))
        send(s, "presets", 0.5)

    cols = 3
    rows_n = (len(shots) + cols - 1) // cols
    tw, th = cols * W + (cols - 1) * GAP, rows_n * H + (rows_n - 1) * GAP
    img = [[GREY] * tw for _ in range(th)]
    for n, px in enumerate(shots):
        ox, oy = n % cols * (W + GAP), n // cols * (H + GAP)
        for y in range(H):
            img[oy + y][ox:ox + W] = px[y * W:(y + 1) * W]
    raw = b"".join(b"\x00" + bytes(c for p in row for c in p) for row in img)
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", tw, th, 8, 2, 0, 0, 0))
    open(out, "wb").write(png + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))
    print("saved", out, tw, th)


if __name__ == "__main__":
    main()
