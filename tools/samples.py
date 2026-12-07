#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Packs samples/*.wav (22050 Hz, mono, 16 bits) into src/samples.h, one byte a sample (mu-law: 8 bits that sound
like 13). Needs only Python:

  python3 tools/samples.py

Where the recordings come from, and their licence: samples/README.md."""

import math, wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MU = 255.0


def encode(v):  # -1..1 -> a byte
  m = math.log1p(MU * min(1.0, abs(v))) / math.log1p(MU)
  return 128 + int(round(m * 127)) if v >= 0 else 127 - int(round(m * 127))


def decode(b):  # a byte -> -32767..32767
  m = (b - 128) / 127.0 if b >= 128 else (127 - b) / 127.0
  v = (math.exp(m * math.log1p(MU)) - 1) / MU
  return int(round((v if b >= 128 else -v) * 32767))


def main():
  o = ["/* SPDX-License-Identifier: GPL-3.0-only */", "/* Made by tools/samples.py from the WAVs in samples/ (CC0, see samples/README.md): change the samples there. */", ""]
  o.append("static const int16_t SMP_LAW[256] = {")
  for i in range(0, 256, 16):
    o.append("  " + " ".join(f"{decode(b)}," for b in range(i, i + 16)))
  o.append("};")
  names, total = [], 0
  for f in sorted((ROOT / "samples").glob("*.wav")):
    w = wave.open(str(f))
    assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, 22050), f"{f.name}: must be mono, 16 bits, 22050 Hz"
    raw = w.readframes(w.getnframes())
    data = [encode(int.from_bytes(raw[i : i + 2], "little", signed=True) / 32768.0) for i in range(0, len(raw), 2)]
    assert len(data) < 65000, f"{f.name}: longer than 2.9 s"
    name = "SMP_" + f.stem.upper()
    o.append(f"static const uint8_t {name}[{len(data)}] = {{")
    for i in range(0, len(data), 32):
      o.append("  " + ",".join(str(b) for b in data[i : i + 32]) + ",")
    o.append("};")
    names.append((name, len(data)))
    total += len(data)
  (ROOT / "src/samples.h").write_text("\n".join(o) + "\n")
  print(f"src/samples.h: {len(names)} samples, {total // 1024} KiB:", ", ".join(f"{n[4:].lower()} {k}" for n, k in names))


main()
