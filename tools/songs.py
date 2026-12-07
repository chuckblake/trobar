#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""TROBAR's three demo songs, written as text and turned into src/songs.h.

  python3 tools/songs.py        (rewrites src/songs.h)

A part is a line of "NOTE:STEPS": D4:2 is a D4 two steps long, -:3 a rest, D3+A3+D4:4 a chord (four notes at most),
a ! after a note accents it. On a KIT track the names are the kit's sounds (TAB, CLP, ...). The tunes are original,
written for TROBAR in the manner of an estampie, a chant and a market dance."""

from pathlib import Path

INST = "LUTE HARP GURDY PIPES FLUTE ORGAN MONKS BELLS PSALTERY VIELLE SHAWM DULCIMER CHIMES CANTOR KIT".split()
KIT = "TAB FRM NAK RTL TMB JNG CLP CLG HBL CHB ANV SWD ARW HOV DRG THN WND HUZ HRN COI".split()
NOTES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
MODES = "CHROMATIC IONIAN DORIAN PHRYGIAN LYDIAN MIXOLYDIAN AEOLIAN".split()


def pitch(name):
  if name in KIT:
    return 53 + KIT.index(name)
  n = NOTES[name[0]]
  rest = name[1:]
  if rest[0] in "#b":
    n += 1 if rest[0] == "#" else -1
    rest = rest[1:]
  return 12 * (int(rest) + 1) + n


def part(text, length):
  out, step = [], 0
  for tok in text.split():
    names, steps = tok.split(":")
    steps = int(steps)
    if names != "-":
      names = names.split("+")
      assert len(names) <= 4, tok
      for nm in names:
        acc = nm.endswith("!")
        out.append((step, pitch(nm.rstrip("!")), min(steps, 63) | (64 if acc else 0)))
    step += steps
  assert step == length, f"part is {step} steps, the song {length}: {text[:40]}..."
  return out


SONGS = [
  dict(
    name="ESTAMPIE",
    tempo=84, swing=0, length=48, beat=3, root="D", mode="DORIAN", drone=74, drone_on=1, nave=52, valley=0,
    tracks=[
      ("PIPES", 70, 40, 84, 0,
       "D5:2 E5:1 F5:2 E5:1  D5:2 C5:1 A4:3  D5:2 E5:1 F5:2 G5:1  A5:3 A5:2 G5:1 "
       "F5:2 G5:1 A5:2 F5:1  E5:2 F5:1 G5:2 E5:1  D5:2 E5:1 F5:1 E5:1 C5:1  D5:5 -:1"),
      ("LUTE", 78, 70, 100, 0,
       "D3:2 A3:1 D4:2 A3:1  C3:2 G3:1 C4:2 G3:1  D3:2 A3:1 D4:2 A3:1  A2:2 E3:1 A3:2 E3:1 "
       "F3:2 C4:1 F4:2 C4:1  C3:2 G3:1 C4:2 G3:1  D3:2 A3:1 C3:2 G3:1  D3:3 D3+A3+D4:3"),
      ("FLUTE", 50, 50, 70, 0,
       "-:24  C6:3 A5:3  G5:3 C6:3  A5:3 G5:3  F5:2 E5:1 D5:3"),
      ("KIT", 64, 64, 104, 0,
       "TAB!:2 TMB:1 FRM:2 TMB:1 " * 3 + "TAB!:2 TMB:1 FRM:1 NAK:1 NAK:1 "
       + "TAB!:2 TMB:1 FRM:2 TMB:1 " * 3 + "TAB!:2 CLP:1 TAB:1 CLP:1 CLP:1"),
    ],
  ),
  dict(
    name="VESPERS",
    tempo=66, swing=0, length=64, beat=4, root="E", mode="PHRYGIAN", drone=0, drone_on=0, nave=112, valley=30,
    tracks=[
      ("MONKS", 40, 90, 104, 0,
       "E3:4 F3:2 G3:2  A3:4 G3:2 F3:2  G3:3 A3:1 B3:2 A3:2  G3:2 F3:2 E3:4 "
       "A3:4 B3:2 C4:2  B3:4 A3:2 G3:2  F3:2 G3:2 A3:2 F3:2  E3:7 -:1"),
      ("ORGAN", 30, 80, 60, 0, "E2+B2:31 -:1 E2+B2:31 -:1"),
      ("BELLS", 60, 110, 62, 0, "E5:4 -:28 B4:4 -:28"),
      ("KIT", 64, 64, 80, 0, "CHB:1 -:23 WND:1 -:39"),
    ],
  ),
  dict(
    name="MARKET DAY",
    tempo=118, swing=1, length=64, beat=4, root="G", mode="MIXOLYDIAN", drone=0, drone_on=0, nave=40, valley=18,
    tracks=[
      ("FLUTE", 60, 40, 90, 0,
       "G5:2 B5:2 D6:2 B5:2  C6:2 A5:2 F5:2 A5:2 "
       "G5:2 B5:2 D6:1 E6:1 D6:2  C6:2 B5:2 A5:4 "
       "G5:2 B5:2 D6:2 B5:2  C6:2 A5:2 F5:2 A5:2 "
       "B5:2 C6:2 D6:2 B5:2  A5:2 F5:2 G5:4"),
      ("LUTE", 84, 64, 100, 0,
       "G2:2 D3:2 G3:2 D3:2  F2:2 C3:2 F3:2 C3:2 "
       "G2:2 D3:2 G3:2 D3:2  C3:2 G3:2 D3:4 "
       "G2:2 D3:2 G3:2 D3:2  F2:2 C3:2 F3:2 C3:2 "
       "G2:2 D3:2 G3:2 D3:2  F2:2 C3:2 G2+D3+G3:4"),
      ("PSALTERY", 110, 70, 84, 0,
       "G5:1 B5:1 D6:1 G6:2 -:3  F5:1 A5:1 C6:1 F6:2 -:3 "
       "G5:1 B5:1 D6:1 G6:2 -:3  C5:1 E5:1 G5:1 C6:2 -:3 "
       "G5:1 B5:1 D6:1 G6:2 -:3  F5:1 A5:1 C6:1 F6:2 -:3 "
       "G5:1 B5:1 D6:1 G6:2 -:3  -:4 G5+B5+D6:4"),
      ("KIT", 64, 64, 100, 0,
       "TAB!+JNG:2 TMB:2 CLP:2 TMB:2 TAB:2 TAB+TMB:2 CLP:2 TMB:2 " * 3
       + "TAB!+JNG:2 TMB:2 CLP:2 TMB:2 TAB:2 TAB+TMB:2 CLP+HUZ:2 CLG:2"),
    ],
  ),
]


def main():
  o = ["/* SPDX-License-Identifier: GPL-3.0-only */", "/* Made by tools/songs.py: change the songs there. */", ""]
  for i, s in enumerate(SONGS):
    notes = []
    for t, (_, _, _, _, _, text) in enumerate(s["tracks"]):
      notes += [(t, *n) for n in part(text, s["length"])]
    o.append(f"static const dnote_t DEMO{i}_NOTES[] = {{")
    for k in range(0, len(notes), 8):
      o.append("  " + " ".join(f"{{{t}, {st}, {n}, {ln}}}," for t, st, n, ln in notes[k : k + 8]))
    o.append("};")
    s["count"] = len(notes)
  o.append("")
  o.append("static const demo_t DEMOS[] = {")
  for i, s in enumerate(SONGS):
    trk = ", ".join(f"{{{INST.index(n)}, {tone}, {ln}, {vol}, {octv}, 0, 0, 0}}" for n, tone, ln, vol, octv, _ in s["tracks"])
    o.append(
      f'  {{"{s["name"]}", {s["tempo"]}, {s["swing"]}, {s["length"]}, {s["beat"]}, {NOTES[s["root"]]}, '
      f'{MODES.index(s["mode"])}, {s["drone"]}, {s["drone_on"]}, {s["nave"]}, {s["valley"]}, {{{trk}}}, DEMO{i}_NOTES, {s["count"]}}},'
    )
  o.append("};")
  o.append(f"#define DEMO_COUNT {len(SONGS)}")
  Path(__file__).resolve().parents[1].joinpath("src/songs.h").write_text("\n".join(o) + "\n")
  print("src/songs.h:", ", ".join(f'{s["name"]} {s["count"]} notes' for s in SONGS))


main()
