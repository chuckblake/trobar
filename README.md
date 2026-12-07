# TROBAR

**A medieval beat machine for the M-VAVE FM-1.** Lute, harp, hurdy-gurdy, bagpipe, recorder, portative organ, a
choir of monks and a cantor, bells and chimes, a psaltery, a dulcimer, a vielle, a shawm, and a kit of twenty drums and noises of the age (tabor, anvil, sword, arrow,
hooves, a dragon), on four tracks with a sequencer you play into, a drone, punch-in effects and a screen like a
manuscript. Most of it is made in code; the psaltery, the clap, the hooves and the dragon are recordings from the
CC0 [Versilian Community Sample Library](https://github.com/sgossner/VCSL) ([samples/](samples/README.md)).

*Trobar* is the troubadours' word for what they did: to find, to compose.

![TROBAR's screens: an instrument, the four patterns, the CODEX, a settings page, the kit, a punch-in](docs/screens.png)

Try it in the browser, and install it on the FM-1 from Chrome or Edge: <https://chuckblake.com/trobar/>

> **Status: 0.1, a beta.** It is built and tested in the emulator (`tests/`: the songs, every instrument's tuning,
> recording, saving, the arpeggiator, the drone, the effects, MIDI). **It has not run on an FM-1 yet**: how it
> sounds through the FM-1's own output, and how much of the chip's time ten voices and the reverb take, are still
> to be found out there. Installing firmware is at your own risk; hold **OCT-** while switching on for the USB rescue.

## Play it

Switch on, press **PLAY**: the first of three songs. Play along on the keys.

| | |
| --- | --- |
| **Keys** | play the selected track's instrument. With a mode set, a key outside it plays its lower neighbour, so nothing is out of key. |
| **SELECT**, **SEL** | the track, I to IV |
| **PRESETS** | the track's instrument |
| **KNOB 1..4** | what the bottom of the screen says. At home: TONE, LENGTH, VOLUME, and NAVE (the reverb) |
| **OCT-**, **OCT+** | the track's octave |
| **ALGORITHM** | the mode: free, Ionian, Dorian, Phrygian, Lydian, Mixolydian, Aeolian |
| **PLAY** | starts and stops the sequencer |
| **REC** | armed, what you play is written into the track's pattern, on the step, as long as you held it (with a click) |
| **ARP** | the arpeggiator over the keys you hold: off, up, down, up-down, at random |
| **LFO** | the drone: the tonic, its fifth and its octave, as a hurdy-gurdy's wheel holds them. It turns with the sequencer; pressed while that rests, it starts at once, to play over. |
| **ENV** | mutes the track |
| **FX** held | the first seven white keys are punch-in effects, for as long as you hold them (below) |
| **EDIT + REC** | erases the track's pattern. **EDIT + PLAY**: all four. |
| **SEQ** | all four patterns at once |
| **GLO** | four pages of settings: TEMPUS, MODUS, MACHINA, CHORDA (below) |
| **HOME** | back home. Pressed there: the CODEX, with your saved song, the three songs, and a blank one. PLAY opens what is selected. |
| **SAVE** | writes the song (patterns, instruments, settings) to the FM-1's flash. It stops the sequencer first. |

### The instruments

| | | TONE | LENGTH |
| --- | --- | --- | --- |
| **LUTE** | a plucked string, damped when you let go | dark to bright | how long it rings |
| **HARP** | plucked in the middle, rings on | dark to bright | how long it rings |
| **GURDY** | a string bowed by a wheel (a waveguide model), with the buzzing bridge's bark as each note starts | the wheel's pressure, and the body | the release |
| **PIPES** | a reed, with a piper's grace note from above | the reed's edge | |
| **FLUTE** | a recorder with breath, and vibrato on long notes | breath and overtones | the release |
| **ORGAN** | a portative: five pipes a key, with chiff | the upper pipes | the release |
| **MONKS** | a choir, two voices to a note | the vowel, OO to EE | the release |
| **BELLS** | a cast bell, modelled by its partials: the hum an octave below, the minor third that makes a bell a bell | how hard it is struck | how long it rings |
| **CHIMES** | small struck metal, brighter and simpler (FM) | how hard it is struck | how long it rings |
| **DULCIMER** | hammered strings, two to a note and not quite in tune, so they shimmer (modal) | how hard the hammer | how long it rings |
| **CANTOR** | one singer: a model of the vocal folds through three formants, with a throat's unsteadiness | the vowel, OO to EE | the release |
| **VIELLE** | the medieval fiddle: the same bowed string under an arm, with vibrato on long notes | the bow's pressure, and the body | the release |
| **SHAWM** | a loud double reed on a conical bore (a waveguide model): the oboe's grandfather | how hard it is blown | the release |
| **PSALTERY** | a real one, plucked: six recorded notes, bent to the others. It sits high: A#4 is its lowest string | dark to open | how long it rings, held and let go |
| **KIT** | twenty sounds on the first twenty keys (the rest repeat) | | |

The kit, from the lowest key: TABOR, FRAME drum, NAKER, RATTLE, TAMBOUR, JINGLES, CLAP, CLOG, HANDBELL, CHURCH bell,
ANVIL, SWORD, ARROW, HOOVES, DRAGON, THUNDER, WIND, HUZZAH, HORN, COINS. CLAP is a recording of hands, HOOVES of
a woodblock, DRAGON of a didgeridoo's bark an octave down. TAMBOUR, JINGLES and COINS are modelled as many small
things colliding (Perry Cook's PhISEM), so no two hits are the same. TABOR, FRAME and NAKER are a round skin's modes;
HANDBELL, CHURCH and ANVIL are modal too. HUZZAH is three of the cantor's voices shouting. The rest are simpler.

### The punch-ins (FX held, white keys from the left)

| | |
| --- | --- |
| **STAMMER** | the last step, again and again |
| **DUNGEON** | heard through a cellar door |
| **TIN HELM** | heard from inside a helmet |
| **RUST** | coarse and crumbling |
| **FLAIL** | half of every step struck out |
| **NAVE** | the whole reverb, and a longer one |
| **VALLEY** | the echo, answering itself |

### The settings (GLO)

| | |
| --- | --- |
| **TEMPUS** | TEMPO (a beat is four steps), SWING, STEPS (the pattern's length, 4 to 128), PULSE (3 or 4 steps: the click and the bar lines; 3 for jigs and round dances) |
| **MODUS** | ROOT, MODE, DRONE (its level), VALLEY (the echo, two steps long) |
| **CHORDA** | for the selected track: CHORD (what a key plays: SINGLE, an ORGANUM of fifth and octave, a TRIAD from the mode, or a FULL chord with the octave on top), VOICE (CLOSE, or OPEN with the middle note an octave up), STRUM (the time between the notes, low to high) |
| **MACHINA** | SYNC (its OWN clock, sent over USB MIDI, or a MIDI clock coming in), CLICK (off, while recording, always), LAMPS (the keys' backlight) |

### Chords

On the CHORDA page a track's keys can play chords. A TRIAD is stacked from the mode, so in D Dorian the D key plays D
minor and the G key G major, and nothing leaves the key. ORGANUM is the older sound: a fifth and an octave, no
third. Chords record into the sequencer as they are played, and with ARP on the arpeggiator walks through them.
The idea of chords from one key came from Quixotic7's [ChoralRoot](https://github.com/Quixotic7/ChoralRootFM1);
TROBAR's are its own, much simpler ones.

### MIDI

Notes in over USB or the TRS jack: channels 1 to 4 play tracks I to IV, any other channel the selected track. The
keys send their notes over USB on the track's channel. With SYNC set to MIDI, TROBAR follows the clock and
start / stop coming in; otherwise it sends its own.

### The songs

CAROLE (a round dance in D Dorian, in three), VESPERS (a chant in E Phrygian) and MARKET DAY (G Mixolydian) were written
for TROBAR; they are text in [tools/songs.py](tools/songs.py), and easy to change or add to.

## Build it

Only Docker is needed:

```sh
./fm1 dev              # http://localhost:8000: the emulator, the installer, the rescue; rebuilds when you save
./fm1 build            # build/web (the site) and build/trobar-VERSION.fwsc (the FM-1 package)
tests/run_tests.sh     # the tests, on the emulator (needs node)
./fm1 flash            # install the build on the FM-1 over USB
```

`src/engine.c` is the sound, `src/main.c` the sequencer, the panel and the screen, `src/songs.h` the songs (made
by `python3 tools/songs.py`), `src/samples.h` the recordings (made by `python3 tools/samples.py` from `samples/`). What they can call is in [platform/fm1.h](platform/fm1.h). The chip has no FPU:
integers only, no 64-bit division; the build refuses what would break it.

Every push to `main` builds the firmware, runs the tests and publishes the emulator and the installer to GitHub
Pages (Settings → Pages → Source: GitHub Actions); a tag (`v0.1`) also makes a release with the `.fwsc`.

## Thanks

TROBAR stands on [foma](https://github.com/konsumer/foma) (konsumer), which is
[Dinghy](https://github.com/zvenson/dinghy) (zvenson) made smaller, on the platform of
[Felucca](https://github.com/hugelton/Felucca) (Leo Kuroshita, Hügelton Instruments) as
[SLOOP](https://github.com/isod89/sloop-fm1) (isod89) carries it: the boot, the updater, the USB rescue, USB and
MIDI, the screen and the emulator are theirs. [GHOULBOX](https://github.com/jasonpersinger/ghoulbox-fm1-dungeon-synth)
(Jason Persinger) showed how well the Middle Ages suit the FM-1; if you want the dark side of them, go there.
[X0X](https://github.com/charlesvestal/fm1-x0x) (Charles Vestal) showed a groovebox fits. The idea of a medieval
beat machine with foley and punch-in effects is teenage engineering's EP-1320; TROBAR shares none of its sounds or
code and is not connected with them. And [The Firmware Hub](https://thefirmwarehub.com) (zvenson) is where all of
this is found.

The sound engine uses well-known methods: Karplus and Strong's plucked string, Julius O. Smith's digital waveguides
for the bowed string and the reed (after the Bowed and Saxofony instruments of Perry Cook's and Gary Scavone's
Synthesis ToolKit; no ToolKit code is in it), Cook's PhISEM for the shaken sounds, modal synthesis on coupled-form
("magic circle") resonators for the bells, the dulcimer and the drums, a raised-cosine glottal pulse (after
Rosenberg) through formant filters for the cantor, the differentiated-parabola saw
(Välimäki), Chamberlin's state-variable filter, and a Schroeder reverb with the delay lengths of Jezar's Freeverb
(public domain). The recordings are from the Versilian Community Sample Library by Versilian Studios, who gave
it to the public domain (CC0).

By Chuck Blake, written with Claude (Anthropic).

## License

GPL-3.0-only. Credits and third-party parts: [LICENSING.md](LICENSING.md). "M-VAVE" and "FM-1" belong to their
owners; TROBAR is not made or endorsed by them.
