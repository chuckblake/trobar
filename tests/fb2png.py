# SPDX-License-Identifier: GPL-3.0-only
"""raw RGB565 (byte-swapped, as the panel takes it) -> PNG: python3 tests/fb2png.py in.raw out.png [scale]"""
import sys
from PIL import Image
d = open(sys.argv[1], "rb").read()
im = Image.new("RGB", (240, 240))
px = im.load()
for i in range(240 * 240):
  c = d[2 * i] << 8 | d[2 * i + 1]
  px[i % 240, i // 240] = ((c >> 11) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)
s = int(sys.argv[3]) if len(sys.argv) > 3 else 1
im.resize((240 * s, 240 * s), Image.NEAREST).save(sys.argv[2])
