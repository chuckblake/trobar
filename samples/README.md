# The recordings

Everything in this folder comes from the **Versilian Community Sample Library** (VCSL) by Versilian Studios LLC,
<https://github.com/sgossner/VCSL>, which is under **CC0 1.0** (public domain). Thank you, Sam Gossner and
contributors.

| Here | In VCSL | In TROBAR |
| --- | --- | --- |
| `psaltery_70.wav` | `Chordophones/Zithers/Psaltery, Bowed and Plucked/Pluck/BowedPsaltery_A#3_Main_Pluck_rr1.wav` | PSALTERY |
| `psaltery_74.wav` | `.../Pluck/BowedPsaltery_D4_Main_Pluck_rr1.wav` | PSALTERY |
| `psaltery_78.wav` | `.../Pluck/BowedPsaltery_F#4_Main_Pluck_rr1.wav` | PSALTERY |
| `psaltery_82.wav` | `.../Pluck/BowedPsaltery_A#4_Main_Pluck_rr1.wav` | PSALTERY |
| `psaltery_86.wav` | `.../Pluck/BowedPsaltery_D5_Main_Pluck_rr1.wav` | PSALTERY |
| `psaltery_90.wav` | `.../Pluck/BowedPsaltery_F#5_Main_Pluck_rr3.wav` | PSALTERY |
| `clap.wav` | `Idiophones/Struck Idiophones/Claps/Clap_rr1.wav` | the kit's CLAP |
| `hoof_a.wav` | `Idiophones/Struck Idiophones/Woodblock/wood_click_ff.wav` | the kit's HOOVES |
| `hoof_b.wav` | `Idiophones/Struck Idiophones/Woodblock/wood_click2_mp.wav` | the kit's HOOVES |
| `dragon.wav` | `Aerophones/Lip Aerophones/Didgeridoo/Didgeridoo1_BarkDown2_Main.wav` | the kit's DRAGON (played an octave down) |

The psaltery sounds an octave above the note in VCSL's file names (its "A#3" measures 466 Hz, A#4), so the
files here carry the MIDI note that sounds: 70 is A#4.

What was done to them (`tools/vcsl_import.py`): mixed to one channel, the silence before the sound cut, resampled to
22050 Hz, cut to length with a fade, made as loud as it goes, 16 bits. `tools/samples.py` packs them into
`src/samples.h`, one byte a frame (mu-law), 217 KiB in all.

To change or add one: put a WAV here (mono, 16 bits, 22050 Hz, under 2.9 s, and yours to share: CC0 or public
domain, with its source in this table), run `python3 tools/samples.py`, and use its `SMP_NAME` in `src/engine.c`.
