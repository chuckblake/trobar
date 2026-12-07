#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Makes samples/*.wav from the Versilian Community Sample Library (VCSL, CC0, https://github.com/sgossner/VCSL).
Run once, by whoever changes the choice of samples (needs numpy and scipy; the firmware build does not):

  python3 tools/vcsl_import.py /path/to/VCSL

Each sample: one channel, the silence before it cut, 22050 Hz, cut to length with a fade, as loud as it goes,
16 bits. tools/samples.py then packs samples/*.wav into src/samples.h."""

import sys, wave
from pathlib import Path
import numpy as np
from scipy.signal import resample_poly

RATE = 22050
Z = "Chordophones/Zithers/Psaltery, Bowed and Plucked/Pluck/BowedPsaltery_{}_Main_Pluck_{}.wav"
PICKS = [  # name, VCSL path, seconds kept, seconds of fade at the end. The psaltery sounds an octave above the
  # note in VCSL's file names (measured: its A#3 is 466 Hz); the names here are the MIDI notes that sound
  ("psaltery_70", Z.format("A#3", "rr1"), 1.35, 0.45),
  ("psaltery_74", Z.format("D4", "rr1"), 1.35, 0.45),
  ("psaltery_78", Z.format("F#4", "rr1"), 1.35, 0.45),
  ("psaltery_82", Z.format("A#4", "rr1"), 1.25, 0.45),
  ("psaltery_86", Z.format("D5", "rr1"), 1.15, 0.45),
  ("psaltery_90", Z.format("F#5", "rr3"), 1.05, 0.45),
  ("clap", "Idiophones/Struck Idiophones/Claps/Clap_rr1.wav", 0.42, 0.12),
  ("hoof_a", "Idiophones/Struck Idiophones/Woodblock/wood_click_ff.wav", 0.14, 0.05),
  ("hoof_b", "Idiophones/Struck Idiophones/Woodblock/wood_click2_mp.wav", 0.14, 0.05),
  ("dragon", "Aerophones/Lip Aerophones/Didgeridoo/Didgeridoo1_BarkDown2_Main.wav", 1.9, 0.3),
]


def read(path):
  w = wave.open(str(path))
  n, ch, sw, sr = w.getnframes(), w.getnchannels(), w.getsampwidth(), w.getframerate()
  raw = np.frombuffer(w.readframes(n), dtype=np.uint8).reshape(-1, sw)
  pad = np.zeros((len(raw), 4 - sw), np.uint8)
  a = np.hstack([pad, raw]).view("<i4").reshape(-1, ch).astype(np.float64) / 2**31  # (the low bytes padded: left-justified)
  return a.mean(axis=1), sr


def main(vcsl):
  out = Path(__file__).resolve().parents[1] / "samples"
  out.mkdir(exist_ok=True)
  for name, rel, keep, fade in PICKS:
    x, sr = read(Path(vcsl) / rel)
    x = resample_poly(x, RATE, sr) if sr != RATE else x
    start = max(0, int(np.argmax(np.abs(x) > 0.02 * np.abs(x).max())) - 20)
    x = x[start : start + int(keep * RATE)]
    f = int(fade * RATE)
    x[-f:] *= np.linspace(1, 0, f) ** 2
    x = x / np.abs(x).max() * 0.98
    w = wave.open(str(out / f"{name}.wav"), "w")
    w.setnchannels(1), w.setsampwidth(2), w.setframerate(RATE)
    w.writeframes((x * 32767).astype("<i2").tobytes())
    print(f"samples/{name}.wav  {len(x) / RATE:.2f} s")


main(sys.argv[1])
