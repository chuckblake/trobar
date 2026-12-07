/* SPDX-License-Identifier: GPL-3.0-only */
/* TROBAR: a medieval beat machine for the M-VAVE FM-1.
 *
 *   keys          play the selected track's instrument (in the mode, if one is set)
 *   SELECT, SEL   the track, I to IV          PRESETS   its instrument
 *   KNOB1..4      what the bottom of the screen says
 *   OCT- OCT+     the track's octave          ALGORITHM the mode
 *   PLAY, REC     the sequencer: REC writes what you play into the pattern, on the step
 *   ARP           the arpeggiator: off, up, down, up-down, at random
 *   LFO           the drone: the tonic and its fifth, as a hurdy-gurdy's wheel holds them, while the sequencer
 *                 runs (pressed while it rests: at once, to play over)
 *   ENV           mutes the track
 *   FX (held)     the first seven white keys become punch-in effects
 *   EDIT + REC    erases the track's pattern; EDIT + PLAY all four
 *   SEQ           all four patterns           GLO       TEMPUS, MODUS, MACHINA, CHORDA (time, key, machine, chords)
 *   chords        CHORDA sets what a key plays on the track: itself, an ORGANUM (fifth and octave), a TRIAD from
 *                 the mode, or a FULL chord; close or open; strummed or together
 *   HOME          back; again: the CODEX (your saved song, three songs to start from, a blank one)
 *   SAVE          writes the song to flash
 *
 * PSALTERY and three of the kit's sounds are recordings (CC0, from VCSL: samples/README.md); the rest is made in code.
 * The sound is engine.c. This file: the sequencer (in audio()), the panel and the screen (in loop()). */
#include "trobar.h"

typedef struct {
  uint8_t track, step, note, len;
} dnote_t;
typedef struct {
  const char *name;
  uint8_t tempo, swing, length, beat, root, mode, drone, drone_on, nave, valley;
  track_t trk[TRACKS];
  const dnote_t *n;
  uint16_t count;
} demo_t;
#include "songs.h"

song_t song;
static song_t stage;                 /* a song on its way in: loop() fills it, audio() takes it */
static volatile uint8_t stage_ready; /* 1: take it; 2: take it and start */

/* ---- loop() -> audio(): notes and commands, one writer, one reader */
enum { EV_ON = 1,
       EV_OFF,
       EV_CLEAR,
       EV_PANIC };
typedef struct {
  uint8_t type, track, note, vel;
} evt_t;
#define EVQ 64u
static evt_t evq[EVQ];
static volatile uint32_t ev_w, ev_r;

static void push(int type, int track, int note, int vel) {
  if (ev_w - ev_r < EVQ) {
    evt_t *e = &evq[ev_w % EVQ];
    e->type = (uint8_t)type, e->track = (uint8_t)track, e->note = (uint8_t)note, e->vel = (uint8_t)vel;
    ev_w = ev_w + 1u;
  }
}

/* ---- the sequencer: all of it runs in audio() */
static volatile uint8_t ui_step, ui_running, ui_beat, rec_armed;
static uint8_t seq_step, seq_tk, seq_sub;
static uint32_t seq_abs;
static struct {
  uint8_t on, track, note, rem;
} act[16]; /* notes the sequencer holds */
static struct {
  uint8_t on, track, note, step, slot;
  uint32_t start;
} held[8]; /* notes being recorded */
static uint8_t arp_note[8], arp_n, arp_i, arp_dir, arp_track;

static void act_add(int track, int note, int len) {
  for (int i = 0; i < 16; i++) {
    if (!act[i].on || (act[i].track == track && act[i].note == note)) {
      act[i].on = 1, act[i].track = (uint8_t)track, act[i].note = (uint8_t)note, act[i].rem = (uint8_t)(len ? len : 1);
      return;
    }
  }
}

static void act_clear(void) {
  for (int i = 0; i < 16; i++) {
    if (act[i].on) {
      eng_note_off(act[i].track, act[i].note);
      act[i].on = 0;
    }
  }
}

static int rec_put(int track, int step, int note, int len) { /* returns the slot */
  cell_t *c = song.pat[track][step];
  int p = 0;
  for (int i = 0; i < POLY; i++) {
    if (c[i].note == note) {
      p = i;
      break;
    }
    if (!c[i].note) {
      p = i;
      break;
    }
  }
  c[p].note = (uint8_t)note;
  c[p].len = (uint8_t)len;
  return p;
}

static void arp_step(void) {
  int n = arp_n, i;
  if (!song.arp || !n) {
    return;
  }
  if (song.arp == 1) {
    i = arp_i = (uint8_t)((arp_i + 1) % n);
  } else if (song.arp == 2) {
    i = arp_i = (uint8_t)((arp_i + n - 1) % n);
  } else if (song.arp == 3) {
    if (n == 1) {
      arp_i = 0;
    } else if (!arp_dir) {
      if (++arp_i >= n - 1) {
        arp_i = (uint8_t)(n - 1), arp_dir = 1;
      }
    } else if (arp_i == 0 || --arp_i == 0) {
      arp_dir = 0;
    }
    i = arp_i;
  } else {
    i = arp_i = (uint8_t)((random32() >> 8) % (uint32_t)n);
  }
  eng_note_on(arp_track, arp_note[i], 100);
  act_add(arp_track, arp_note[i], 1);
  if (rec_armed && ui_running) {
    rec_put(arp_track, ui_step, arp_note[i], 1);
  }
}

static void do_step(void) {
  seq_sub = 0;
  seq_abs++;
  eng_step_mark();
  for (int i = 0; i < 16; i++) {
    if (act[i].on && --act[i].rem == 0) {
      eng_note_off(act[i].track, act[i].note);
      act[i].on = 0;
    }
  }
  if (ui_running) {
    int s = seq_step < song.length ? seq_step : 0, beat = song.beat == 3 ? 3 : 4;
    ui_step = (uint8_t)s;
    for (int t = 0; t < TRACKS; t++) {
      for (int p = 0; p < POLY; p++) {
        cell_t *c = &song.pat[t][s][p];
        if (!c->note) {
          continue;
        }
        if (c->len & 0x80) { /* recorded a moment ago, already heard */
          c->len &= 0x7F;
          continue;
        }
        if (!(song.mute >> t & 1)) {
          eng_note_on(t, c->note, (c->len & 0x40) ? 127 : 92);
          act_add(t, c->note, c->len & 0x3F);
        }
      }
    }
    if ((song.click == 2 || (song.click == 1 && rec_armed)) && s % beat == 0) {
      eng_click(s == 0);
    }
    seq_step = (uint8_t)((s + 1) % (song.length ? song.length : 16));
  }
  arp_step();
}

static void on_clock(int what) {
  if (what == CLOCK_START) {
    act_clear();
    ui_running = 1;
    eng_drone_live = 1;
    seq_step = 0, seq_tk = 0;
  } else if (what == CLOCK_CONTINUE) {
    ui_running = 1;
  } else if (what == CLOCK_STOP) {
    ui_running = 0;
    ui_beat = 0;
    eng_drone_live = 0;
    act_clear();
    for (int i = 0; i < 8; i++) {
      held[i].on = 0;
    }
  } else {
    int sw = song.swing > 3 ? 3 : song.swing;
    if (seq_tk == 0 || seq_tk == 6 + sw) {
      do_step();
    } else {
      seq_sub++;
    }
    seq_tk = (uint8_t)((seq_tk + 1) % 12);
    ui_beat = ui_running && seq_sub < 3 && ui_step % (song.beat == 3 ? 3 : 4) == 0;
  }
}

static void on_event(const evt_t *e) {
  int t = e->track & 3, kit = song.trk[t].inst == I_KIT;
  if (e->type == EV_ON) {
    if (song.arp && !kit) { /* held for the arpeggiator, lowest first */
      int i = arp_n;
      if (arp_n >= 8) {
        return;
      }
      arp_track = (uint8_t)t;
      while (i > 0 && arp_note[i - 1] > e->note) {
        arp_note[i] = arp_note[i - 1];
        i--;
      }
      arp_note[i] = e->note;
      arp_n++;
      return;
    }
    eng_note_on(t, e->note, e->vel);
    if (rec_armed && ui_running) {
      int late = seq_sub >= 3, step = late ? seq_step : ui_step;
      int slot = rec_put(t, step, e->note, 1 | (late ? 0x80 : 0) | (e->vel > 110 ? 0x40 : 0));
      for (int i = 0; i < 8 && !kit; i++) {
        if (!held[i].on) {
          held[i].on = 1, held[i].track = (uint8_t)t, held[i].note = e->note;
          held[i].step = (uint8_t)step, held[i].slot = (uint8_t)slot, held[i].start = seq_abs + (uint32_t)late;
          break;
        }
      }
    }
  } else if (e->type == EV_OFF) {
    for (int i = 0; i < arp_n; i++) {
      if (arp_note[i] == e->note) {
        for (int j = i; j < arp_n - 1; j++) {
          arp_note[j] = arp_note[j + 1];
        }
        arp_n--;
        break;
      }
    }
    eng_note_off(t, e->note);
    for (int i = 0; i < 8; i++) {
      if (held[i].on && held[i].track == t && held[i].note == e->note) {
        cell_t *c = &song.pat[t][held[i].step][held[i].slot];
        uint32_t len = seq_abs + (seq_sub >= 3 ? 1u : 0u) - held[i].start;
        len = len < 1u ? 1u : len > 63u ? 63u
                                        : len;
        if (c->note == e->note) {
          c->len = (uint8_t)((c->len & 0xC0) | len);
        }
        held[i].on = 0;
      }
    }
  } else if (e->type == EV_CLEAR) {
    for (int tr = 0; tr < TRACKS; tr++) {
      if (e->track == 0xFF || e->track == tr) {
        for (int s = 0; s < STEPS_MAX; s++) {
          for (int p = 0; p < POLY; p++) {
            song.pat[tr][s][p].note = 0, song.pat[tr][s][p].len = 0;
          }
        }
      }
    }
    act_clear();
  } else if (e->type == EV_PANIC) {
    act_clear();
    eng_all_off();
    arp_n = 0;
  }
}

void audio(int32_t *out, uint32_t frames) {
  const clock_event_t *ev;
  uint32_t pos = 0;
  int n;
  if (stage_ready) { /* a new song: swap it in between two blocks */
    const uint8_t *s = (const uint8_t *)&stage;
    uint8_t *d = (uint8_t *)&song;
    int start = stage_ready == 2;
    act_clear();
    eng_all_off();
    for (uint32_t i = 0; i < sizeof song; i++) {
      d[i] = s[i];
    }
    arp_n = 0, seq_step = 0, seq_tk = 0, ui_step = 0;
    for (int i = 0; i < 8; i++) {
      held[i].on = 0;
    }
    stage_ready = 0;
    if (start) {
      clock_start();
    }
  }
  while (ev_r != ev_w) {
    on_event(&evq[ev_r % EVQ]);
    ev_r = ev_r + 1u;
  }
  n = clock_events(&ev);
  for (int i = 0; i < n; i++) { /* the sound up to each tick, then the tick: steps start on their frame */
    uint32_t at = ev[i].at > frames ? frames : ev[i].at;
    if (at > pos) {
      eng_render(out + 2u * pos, at - pos);
      pos = at;
    }
    on_clock(ev[i].what);
  }
  if (pos < frames) {
    eng_render(out + 2u * pos, frames - pos);
  }
}

/* ======================================================================== loop(): the panel and the screen */
#define PARCH RGB(236, 220, 178)
#define PARCH2 RGB(212, 192, 146)
#define CREAM RGB(248, 238, 208)
#define INK RGB(52, 36, 24)
#define RED RGB(168, 32, 28)
#define BLUE RGB(36, 62, 140)
#define GOLD RGB(206, 160, 44)
#define GREEN RGB(46, 110, 60)
#define WOOD RGB(140, 90, 44)
#define STRAW RGB(222, 180, 110)

enum { P_HOME,
       P_SEQ,
       P_TEMPUS,
       P_MODUS,
       P_MACHINA,
       P_CHORDA,
       P_CODEX };
static uint8_t page, codex_i, dirty_all = 1, lamps = 1;
static uint32_t toast_until;
static uint8_t held_notes[KEY_COUNT][4], held_n[KEY_COUNT]; /* what each held key plays: a note, or a chord's */
static uint8_t key_track[KEY_COUNT], key_fx[KEY_COUNT];
static struct {
  uint32_t due;
  uint8_t on, key, note;
} strum[12]; /* a strummed chord's later notes, waiting their turn */

static const char *const INST_NAME[I_COUNT] = {"LUTE", "HARP", "GURDY", "PIPES", "FLUTE", "ORGAN", "MONKS", "BELLS", "PSALTERY", "VIELLE", "SHAWM", "DULCIMER", "CHIMES", "CANTOR", "KIT"};
static const char *const INST_SHORT[I_COUNT] = {"LUTE", "HARP", "GURDY", "PIPES", "FLUTE", "ORGAN", "MONKS", "BELLS", "PSALT", "VIELL", "SHAWM", "DULCI", "CHIME", "CANTR", "KIT"};
static const char *const INST_LATIN[I_COUNT] = {"testudo", "cithara", "symphonia", "utricularius", "fistula", "organum", "cantus", "campanae", "psalterium", "viella", "calamus", "dulce melos", "cymbala", "vox", "tumultus"};
static const char *const CHORD_NAME[4] = {"SINGLE", "ORGANUM", "TRIAD", "FULL"};
static const char *const ROMAN[TRACKS] = {"I", "II", "III", "IV"};
static const char *const MODE_NAME[7] = {"FREE", "IONIAN", "DORIAN", "PHRYGI", "LYDIAN", "MIXOLY", "AEOLIA"};
static const char *const NOTE_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const ARP_NAME[5] = {"", "ARP UP", "ARP DOWN", "ARP U-D", "ARP DICE"};
static const char *const FX_NAME[7] = {"STAMMER", "DUNGEON", "TIN HELM", "RUST", "FLAIL", "NAVE", "VALLEY"};
static const char *const KIT_NAME[KIT_SOUNDS] = {"TABOR", "FRAME", "NAKER", "RATTLE", "TAMBOUR", "JINGLES", "CLAP", "CLOG", "HANDBELL", "CHURCH", "ANVIL", "SWORD", "ARROW", "HOOVES", "DRAGON", "THUNDER", "WIND", "HUZZAH", "HORN", "COINS"};
static const uint16_t MODE_MASK[7] = {0xFFF, 0xAB5, 0x6AD, 0x5AB, 0xAD5, 0x6B5, 0x5AD};
static const uint8_t FXKEY[7] = {0, 2, 4, 5, 7, 9, 11}; /* the first seven white keys, from F */

/* 16 x 16 pictures, one for each instrument: k ink, r red, g gold, b blue, w white, n wood, y straw */
static const char *const SPRITE[I_COUNT][16] = {
  {"............kk..", "...........kkk..", "..........knk...", ".........knk....", "........knk.....", ".......knk......", "....kkknk.......", "...kyyynk.......",
   "..kyyyyyk.......", ".kyyykyyyk......", ".kyykrkyyk......", ".kyyykyyyk......", ".kyyyyyyk.......", "..kyyyyk........", "...kkkk.........", "................"},
  {"..kk............", "..kgk.......kk..", "..kgkkkkkkkkgk..", "..kgggggggggk...", "..kgkkkkkkgk....", "..kgk.w.w.gk....", "..kgk.w.wgk.....", "..kgk.w.wgk.....",
   "..kgk.w.gk......", "..kgk.wgk.......", "..kgk.wgk.......", "..kgk.gk........", "..kgkgk.........", "..kggk..........", "..kkk...........", "................"},
  {"................", "................", "................", "....kkkkkkkk....", "..kknnnnnnnnkk..", ".knnnkkkknnnnnk.", ".knnkwwwwknnnnkk", ".knnkwwwwknnnnkg",
   ".knnnkkkknnnnnkg", ".knnyyyyyyyynnkk", ".knnkkkkkkkknnk.", "..kknnnnnnnnkk..", "....kkkkkkkk....", "................", "................", "................"},
  {"..k...k.........", "..k...k.........", "..k...k...k.....", "..k...k..k......", "..kk.kk.k.......", "..kkkkkkk.......", ".krrrrrrrk......", "krrrrrrrrrk.....",
   "krrrrrrrrrk.....", "krrrrrrrrrk.....", ".krrrrrrrkk.....", "..kkkkkkk.kk....", "...........kk...", "............kk..", ".............kk.", "................"},
  {"..............kk", ".............kyk", "............kyk.", "...........kyk..", "..........kkk...", ".........kyk....", "........kyk.....", ".......kkk......",
   "......kyk.......", ".....kyk........", "....kkk.........", "...kyk..........", "..kyyk..........", ".kyyk...........", ".kkk............", "................"},
  {"..k.............", "..k.k...........", "..k.k.k.........", "..k.k.k.k.......", "..k.k.k.k.k.....", "..g.g.g.g.g.k...", "..g.g.g.g.g.g...", "..g.g.g.g.g.g...",
   "..g.g.g.g.g.g...", "..g.g.g.g.g.g...", ".kkkkkkkkkkkkk..", ".knnnnnnnnnnnk..", ".kwkwkwkwkwkwk..", ".kwkwkwkwkwkwk..", ".kkkkkkkkkkkkk..", "................"},
  {"................", ".....kkkkkk.....", "....knnnnnnk....", "...knyyyyyynk...", "...knyyyyyynk...", "...kyykyykyyk...", "...kyyyyyyyyk...", "...kyyykkyyyk...",
   "....kyykkyyk....", ".....kkkkkk.....", "...kknnnnnnkk...", "..knnnnnnnnnnk..", ".knnnnnnnnnnnnk.", ".knnnnnnnnnnnnk.", ".knnnnnnnnnnnnk.", "................"},
  {".......kk.......", "......kggk......", ".....kggggk.....", "....kggggggk....", "....kggggggk....", "...kggggggggk...", "...kggggggggk...", "...kggggggggk...",
   "..kggggggggggk..", "..kggggggggggk..", ".kggggggggggggk.", ".kkkkkkkkkkkkkk.", "......kggk......", "......kggk......", ".......kk.......", "................"},
  {"................", "................", "...kkkkkkkkkk...", "..knnnnnnnnnnk..", "..kwwwwwwwwwwk..", ".knnnnnnnnnnnnk.", ".kwwwwwwwwwwwwk.", ".knnnnknnnnnnnk.",
   "knnnnkrknnnnnnnk", "kwwwwwkwwwwwwwwk", "knnnnnnnnnnnnnnk", "kwwwwwwwwwwwwwwk", "kkkkkkkkkkkkkkkk", "................", "................", "................"},
  {"..kk............", "..knk.........k.", "...knk.......k..", "....knk.....k...", ".....knkk..k....", "....kknnnkk.....", "...knnnnkknk....", "..knnknkknnnk...",
   "..knnnkknknnk...", "...knkknnnnk....", "...kkknnnnnnk...", "..k..knnnnnnk...", ".k....knnnnk....", "k......kkkk.....", "................", "................"},
  {"............kk..", "...........kyk..", "..........kyk...", ".........kyk....", "........kyk.....", ".......kkk......", "......kyk.......", ".....kyk........",
   "....kyk.........", "...kkyk.........", "..kyyyk.........", ".kyyyyk.........", "kyyyyyk.........", "kkkkkkk.........", "................", "................"},
  {"................", "..k..........k..", "...k........k...", "....k......k....", "...kkkkkkkkkk...", "..knwnwnwnwnwk..", "..knwnwnwnwnwk..", ".knwnwnwnwnwnwk.",
   ".knwnwnwnwnwnwk.", "knwnwnwnwnwnwnwk", "knwnwnwnwnwnwnwk", "kkkkkkkkkkkkkkkk", "................", "................", "................", "................"},
  {"kkkkkkkkkkkkkkkk", ".k...k...k...k..", ".k...k...k...k..", "kgk.kgk.kgk.kgk.", "kgk.kgk.kgk.kgk.", "kgk.kgk.kgk.kkk.", "kgk.kgk.kkk..g..", "kgk.kkk..g......",
   "kkk..g..........", ".g..............", "................", "..........kk....", "...........kk...", "............kkk.", "..............kk", "................"},
  {"................", ".....kkkkkk.....", "....kyyyyyyk....", "...kyykyykyyk...", "...kyyyyyyyyk...", "...kyykkkkyyk...", "...kyykrrkyyk...", "....kykkkkyk....",
   ".....kkkkkk.....", "...kkbbbbbbkk...", "..kbbbbbbbbbbk..", ".kbbkwwwwwwkbbk.", ".kbbkwkkkkwkbbk.", ".kbbkwwwwwwkbbk.", ".kbbkkkkkkkkbbk.", "................"},
  {".............kk.", "............kwk.", "...........kwk..", "..........kwk...", ".........kwk....", "..k.....kwk.....", "...kk..kwk......", "....kkkwk.......",
   ".....kgkk.......", "....kgk.kk......", "...kgk....k.....", "..kkkkkkkkkk....", "..krwrwrwrwk....", "..kwrwrwrwrk....", "..krwrwrwrwk....", "..kkkkkkkkkk...."},
};

static void sprite(int inst, int x, int y, int scale) {
  for (int j = 0; j < 16; j++) {
    const char *row = SPRITE[inst][j];
    for (int i = 0; i < 16; i++) {
      uint16_t c;
      switch (row[i]) {
        case 'k':
          c = INK;
          break;
        case 'r':
          c = RED;
          break;
        case 'g':
          c = GOLD;
          break;
        case 'b':
          c = BLUE;
          break;
        case 'w':
          c = WHITE;
          break;
        case 'n':
          c = WOOD;
          break;
        case 'y':
          c = STRAW;
          break;
        default:
          continue;
      }
      rect(x + i * scale, y + j * scale, scale, scale, c);
    }
  }
}

static void label(int x, int y, int w, const char *s, uint16_t fg, uint16_t bg, int font) { /* centred in w, on bg */
  rect(x, y, w, text_height(font), bg);
  text(x + (w - text_width(s, font)) / 2, y, s, fg, font);
}

static char *put(char *d, const char *s) {
  while (*s) {
    *d++ = *s++;
  }
  *d = 0;
  return d;
}

static char *put_int(char *d, int v) {
  char b[12];
  format_int(b, v);
  return put(d, b);
}

static void toast(const char *s) {
  rect(8, 134, 224, 38, RED);
  frame(10, 136, 220, 34, GOLD);
  text((SCREEN_W - text_width(s, FONT_SMALL)) / 2, 145, s, CREAM, FONT_SMALL);
  toast_until = millis() + 900u;
  if (!toast_until) {
    toast_until = 1;
  }
}

/* ---- the knobs of each page */
static uint8_t *param(int k, int *min, int *max) {
  track_t *T = &song.trk[song.track & 3];
  *min = 0, *max = 127;
  if (page == P_HOME || page == P_SEQ) {
    return k == 0 ? &T->tone : k == 1 ? &T->length
                             : k == 2 ? &T->volume
                                      : &song.nave;
  }
  if (page == P_TEMPUS) {
    if (k == 0) {
      return *min = 40, *max = 240, &song.tempo;
    }
    if (k == 1) {
      return *max = 3, &song.swing;
    }
    if (k == 2) {
      return *min = 4, *max = STEPS_MAX, &song.length;
    }
    return *min = 3, *max = 4, &song.beat;
  }
  if (page == P_MODUS) {
    if (k == 0) {
      return *max = 11, &song.root;
    }
    if (k == 1) {
      return *max = 6, &song.mode;
    }
    return k == 2 ? &song.drone : &song.valley;
  }
  if (page == P_CHORDA) {
    if (k == 0) {
      return *max = 3, &T->chord;
    }
    if (k == 1) {
      return *max = 1, &T->voicing;
    }
    if (k == 2) {
      return *max = 12, &T->strum;
    }
  }
  if (page == P_MACHINA) {
    if (k == 0) {
      return *max = 1, &song.sync;
    }
    if (k == 1) {
      return *max = 2, &song.click;
    }
    if (k == 2) {
      return *max = 2, &lamps;
    }
  }
  return 0;
}

static const char *param_name(int k) {
  static const char *const N[6][4] = {{"TONE", "LENGTH", "VOLUME", "NAVE"}, {"TONE", "LENGTH", "VOLUME", "NAVE"}, {"TEMPO", "SWING", "STEPS", "PULSE"}, {"ROOT", "MODE", "DRONE", "VALLEY"}, {"SYNC", "CLICK", "LAMPS", ""}, {"CHORD", "VOICE", "STRUM", ""}};
  return page < P_CODEX ? N[page][k] : "";
}

static void param_text(int k, int v, char *b) {
  static const char *const SYNC[2] = {"OWN", "MIDI"}, *const CLICK[3] = {"OFF", "REC", "ON"}, *const LAMP[3] = {"OFF", "LOW", "FULL"};
  if (page == P_MODUS && k == 0) {
    put(b, NOTE_NAME[v % 12]);
  } else if (page == P_MODUS && k == 1) {
    put(b, MODE_NAME[v % 7]);
  } else if (page == P_CHORDA && k < 2) {
    put(b, k == 0 ? CHORD_NAME[v & 3] : v ? "OPEN" : "CLOSE");
  } else if (page == P_MACHINA) {
    put(b, k == 0 ? SYNC[v & 1] : k == 1 ? CLICK[v % 3]
                                         : LAMP[v % 3]);
  } else {
    put_int(b, v);
  }
}

static void draw_knob(int k) {
  int x = 8 + 56 * k, min, max;
  uint8_t *p = param(k, &min, &max);
  char b[16];
  rect(x, 178, 56, 56, PARCH);
  if (!p) {
    return;
  }
  label(x, 180, 56, param_name(k), INK, PARCH, FONT_SMALL);
  frame(x + 4, 199, 48, 7, INK);
  rect(x + 5, 200, 46 * (*p - min) / (max - min), 5, RED);
  param_text(k, *p, b);
  label(x, 210, 56, b, BLUE, PARCH, FONT_SMALL);
}

static void apply_time(void) {
  uint32_t bpm = song.tempo < 40 ? 40u : song.tempo;
  clock_tempo(bpm * 100u);
  clock_follow(song.sync ? MIDI_ANY : 0);
  clock_send(!song.sync);
  eng_step_len = 661500u / bpm;
  led_backlight(lamps);
}

/* ---- the screen */
static void draw_header(void) {
  char b[12];
  rect(6, 6, 228, 26, PARCH);
  rect(8, 8, 22, 22, GOLD);
  frame(8, 8, 22, 22, INK);
  text(15, 11, "T", RED, FONT_SMALL);
  for (int t = 0; t < TRACKS; t++) {
    int x = 36 + 30 * t, sel = t == song.track, muted = song.mute >> t & 1;
    rect(x, 8, 28, 22, sel ? RED : PARCH2);
    frame(x, 8, 28, 22, INK);
    text(x + (28 - text_width(ROMAN[t], FONT_SMALL)) / 2, 11, ROMAN[t], sel ? CREAM : INK, FONT_SMALL);
    if (muted) {
      line(x + 3, 26, x + 24, 11, sel ? CREAM : RED);
    }
  }
  if (ui_running) {
    for (int i = 0; i < 7; i++) {
      rect(162 + i, 12 + i, 1, 14 - 2 * i, GREEN);
    }
  } else {
    rect(162, 13, 10, 10, INK);
  }
  if (rec_armed) {
    rect(178, 13, 10, 10, RED);
    frame(178, 13, 10, 10, INK);
  }
  put_int(b, song.sync ? (int)(clock_bpm() / 100u) : song.tempo);
  text(232 - text_width(b, FONT_SMALL), 11, b, INK, FONT_SMALL);
}

static void draw_home(void) {
  const track_t *T = &song.trk[song.track & 3];
  int inst = T->inst < I_COUNT ? T->inst : 0;
  char b[24], *e;
  rect(6, 34, 228, 98, PARCH);
  rect(8, 36, 92, 92, GOLD);
  rect(11, 39, 86, 86, CREAM);
  frame(11, 39, 86, 86, RED);
  frame(8, 36, 92, 92, INK);
  sprite(inst, 14, 42, 5);
  text(104, 38, INST_NAME[inst], INK, FONT_BIG);
  text(104, 72, INST_LATIN[inst], RED, FONT_SMALL);
  e = put(b, NOTE_NAME[song.root % 12]);
  e = put(e, " ");
  put(e, MODE_NAME[song.mode % 7]);
  text(104, 92, b, BLUE, FONT_SMALL);
  e = put(b, "OCT ");
  if (T->octave > 0) {
    e = put(e, "+");
  }
  put_int(e, T->octave);
  text(104, 110, inst == I_KIT ? "20 SOUNDS" : b, INK, FONT_SMALL);
  if (song.arp) {
    text(232 - text_width(ARP_NAME[song.arp], FONT_SMALL), 110, ARP_NAME[song.arp], GREEN, FONT_SMALL);
  } else if (T->chord && inst != I_KIT) {
    text(232 - text_width(CHORD_NAME[T->chord & 3], FONT_SMALL), 110, CHORD_NAME[T->chord & 3], GREEN, FONT_SMALL);
  }
}

static int lane_win(void) { return (ui_step / 32) * 32; }

static void draw_cell(int t, int s, int x, int y, int w, int h) { /* one step of one track */
  const cell_t *c = song.pat[t][s];
  int n = 0, beat = song.beat == 3 ? 3 : 4, now = ui_running && s == ui_step;
  for (int p = 0; p < POLY; p++) {
    n += c[p].note != 0;
  }
  rect(x, y, w, h, s >= song.length ? PARCH : now ? GOLD
                                                  : s % beat == 0 ? PARCH2
                                                                  : CREAM);
  if (s < song.length && n) {
    int fill = h * (n + 1) / 5;
    rect(x, y + h - fill, w, fill, now ? RED : (c[0].len & 0x40) ? BLUE
                                                                 : INK);
  }
}

static void draw_lane(void) { /* HOME: the selected track's 32 steps around the playhead */
  int win = lane_win();
  rect(6, 132, 228, 44, PARCH);
  frame(8, 134, 224, 38, INK);
  for (int i = 0; i < 32; i++) {
    draw_cell(song.track & 3, win + i, 10 + (i * 220) / 32, 137, 6, 32);
  }
}

static void draw_seq_row(int t) {
  int y = 36 + 24 * t, win = lane_win(), inst = song.trk[t].inst < I_COUNT ? song.trk[t].inst : 0;
  uint16_t fg = (song.mute >> t & 1) ? PARCH2 : t == song.track ? RED
                                                                : INK;
  rect(6, y, 228, 23, PARCH);
  text(8, y + 3, ROMAN[t], fg, FONT_SMALL);
  text(34, y + 3, INST_SHORT[inst], fg, FONT_SMALL);
  for (int i = 0; i < 32; i++) {
    draw_cell(t, win + i, 78 + (i * 154) / 32, y + 2, 4, 19);
  }
}

static void draw_info(void) { /* under the SEQ, GLO and CODEX pages: where we are, or what to press */
  char b[40], *e;
  rect(6, 132, 228, 44, PARCH);
  frame(8, 134, 224, 38, INK);
  if (page == P_SEQ) {
    e = put(b, "STEP ");
    e = put_int(e, ui_step + 1);
    e = put(e, " OF ");
    e = put_int(e, song.length);
    text(16, 138, b, INK, FONT_SMALL);
    text(16, 154, rec_armed ? "REC: play it in" : "EDIT+REC erases a track", rec_armed ? RED : BLUE, FONT_SMALL);
  } else if (page == P_CODEX) {
    text(16, 138, "PLAY opens the song", INK, FONT_SMALL);
    text(16, 154, "HOME goes back", BLUE, FONT_SMALL);
  } else {
    text(16, 138, "GLO: the next page", INK, FONT_SMALL);
    text(16, 154, "HOME goes back", BLUE, FONT_SMALL);
  }
}

static void draw_glo(void) {
  static const char *const TITLE[4] = {"TEMPUS", "MODUS", "MACHINA", "CHORDA"};
  static const char *const SUB[4] = {"of time and measure", "of key, drone and echo", "of the engine itself", "of chords and the strum"};
  rect(6, 34, 228, 98, PARCH);
  rect(8, 40, 36, 36, BLUE);
  frame(8, 40, 36, 36, INK);
  frame(10, 42, 32, 32, GOLD);
  {
    char c[2] = {TITLE[page - P_TEMPUS][0], 0};
    text(18, 42, c, GOLD, FONT_BIG);
  }
  text(48, 42, TITLE[page - P_TEMPUS] + 1, INK, FONT_BIG);
  text(8, 86, SUB[page - P_TEMPUS], RED, FONT_SMALL);
  text(8, 106, "turn the four knobs below", INK, FONT_SMALL);
}

static void draw_codex(void) {
  rect(6, 34, 228, 98, PARCH);
  rect(6, 176, 228, 58, PARCH);
  for (int i = 0; i < DEMO_COUNT + 2; i++) {
    char b[28], *e = b;
    int y = 38 + 18 * i;
    if (i == 0) {
      put(b, "YOUR FOLIO (saved)");
    } else if (i <= DEMO_COUNT) {
      e = put(e, ROMAN[i - 1]);
      e = put(e, ". ");
      put(e, DEMOS[i - 1].name);
    } else {
      put(b, "BLANK VELLUM");
    }
    if (i == codex_i) {
      rect(8, y, 224, 17, RED);
    }
    text(16, y, b, i == codex_i ? CREAM : INK, FONT_SMALL);
  }
  text(8, 186, "CODEX", GOLD, FONT_BIG);
  text(112, 196, "SELECT turns", INK, FONT_SMALL);
  text(112, 212, "the pages", INK, FONT_SMALL);
}

static void draw_all(void) {
  clear(PARCH);
  frame(2, 2, 236, 236, INK);
  frame(4, 4, 232, 232, GOLD);
  draw_header();
  if (page == P_HOME) {
    draw_home();
    draw_lane();
  } else if (page == P_SEQ) {
    for (int t = 0; t < TRACKS; t++) {
      draw_seq_row(t);
    }
    draw_info();
  } else if (page == P_CODEX) {
    draw_codex();
    draw_info();
    return;
  } else {
    draw_glo();
    draw_info();
  }
  for (int k = 0; k < 4; k++) {
    draw_knob(k);
  }
}

/* ---- songs in and out */
static void stage_blank(void) {
  static const track_t T0[TRACKS] = {{I_LUTE, 72, 80, 100, 0, 0, 0, 0}, {I_GURDY, 60, 64, 80, 0, 0, 0, 0}, {I_FLUTE, 50, 64, 90, 1, 0, 0, 0}, {I_KIT, 64, 64, 100, 0, 0, 0, 0}};
  uint8_t *p = (uint8_t *)&stage;
  for (uint32_t i = 0; i < sizeof stage; i++) {
    p[i] = 0;
  }
  stage.magic = SONG_MAGIC, stage.version = SONG_VERSION;
  stage.tempo = 100, stage.length = 32, stage.beat = 4, stage.root = 2, stage.mode = 2;
  stage.drone = 70, stage.nave = 50, stage.click = 1;
  for (int t = 0; t < TRACKS; t++) {
    stage.trk[t] = T0[t];
  }
}

static void stage_demo(int i) {
  const demo_t *d = &DEMOS[i];
  stage_blank();
  stage.tempo = d->tempo, stage.swing = d->swing, stage.length = d->length, stage.beat = d->beat;
  stage.root = d->root, stage.mode = d->mode, stage.drone = d->drone ? d->drone : 70, stage.drone_on = d->drone_on;
  stage.nave = d->nave, stage.valley = d->valley;
  for (int t = 0; t < TRACKS; t++) {
    stage.trk[t] = d->trk[t];
  }
  for (int k = 0; k < d->count; k++) {
    const dnote_t *n = &d->n[k];
    cell_t *c = stage.pat[n->track & 3][n->step % STEPS_MAX];
    for (int p = 0; p < POLY; p++) {
      if (!c[p].note) {
        c[p].note = n->note, c[p].len = n->len;
        break;
      }
    }
  }
}

static int stage_saved(void) { /* 1: the flash held a song */
  if (settings_load(&stage, sizeof stage) || stage.magic != SONG_MAGIC || stage.version != SONG_VERSION) {
    return 0;
  }
  stage.tempo = stage.tempo < 40 ? 40 : stage.tempo > 240 ? 240
                                                          : stage.tempo;
  stage.length = stage.length < 4 ? 4 : stage.length > STEPS_MAX ? STEPS_MAX
                                                                 : stage.length;
  stage.beat = stage.beat == 3 ? 3 : 4;
  stage.track &= 3, stage.root %= 12, stage.mode %= 7, stage.swing &= 3, stage.arp %= 5, stage.sync &= 1, stage.click %= 3;
  for (int t = 0; t < TRACKS; t++) {
    stage.trk[t].inst %= I_COUNT, stage.trk[t].chord &= 3, stage.trk[t].voicing &= 1;
    stage.trk[t].strum = stage.trk[t].strum > 12 ? 12 : stage.trk[t].strum;
    stage.trk[t].octave = stage.trk[t].octave < -2 ? -2 : stage.trk[t].octave > 2 ? 2
                                                                                 : stage.trk[t].octave;
    for (int s = 0; s < STEPS_MAX; s++) {
      for (int p = 0; p < POLY; p++) {
        stage.pat[t][s][p].len &= 0x7F;
      }
    }
  }
  return 1;
}

static int key_note(int k) {
  const track_t *T = &song.trk[song.track & 3];
  int n = KEY_FIRST_NOTE + k;
  if (T->inst == I_KIT) {
    return n;
  }
  if (song.mode && !(MODE_MASK[song.mode % 7] >> ((n - song.root + 120) % 12) & 1)) {
    n--; /* a key outside the mode plays its lower neighbour */
  }
  return n + 12 * T->octave;
}

static int scale_up(int n, int steps) { /* the note that many degrees of the mode above n */
  uint16_t mask = MODE_MASK[song.mode % 7];
  while (steps > 0 && n < 120) {
    n++;
    steps -= mask >> ((n - song.root + 120) % 12) & 1;
  }
  return n;
}

static int chord_notes(int k, uint8_t *out) { /* what key k plays on the selected track, low to high; returns how many */
  const track_t *T = &song.trk[song.track & 3];
  int n = key_note(k), c[4], m = 1;
  c[0] = n;
  if (T->inst != I_KIT && T->chord == 1) { /* organum: no third at all, as the 12th century had it */
    c[1] = n + 7, c[2] = n + 12, m = 3;
  } else if (T->inst != I_KIT && T->chord) { /* thirds stacked in the mode (major, if there is none) */
    c[1] = song.mode ? scale_up(n, 2) : n + 4;
    c[2] = song.mode ? scale_up(n, 4) : n + 7;
    m = 3;
    if (T->chord == 3) {
      c[3] = n + 12, m = 4;
    }
  }
  if (m > 1 && T->voicing) { /* open: the middle note an octave up, and back in order */
    int mid = c[1] + 12;
    for (int i = 1; i < m - 1; i++) {
      c[i] = c[i + 1];
    }
    c[m - 1] = mid;
    if (m > 2 && c[m - 2] > c[m - 1]) {
      int t = c[m - 2];
      c[m - 2] = c[m - 1], c[m - 1] = t;
    }
  }
  for (int i = 0; i < m; i++) {
    out[i] = (uint8_t)(c[i] > 115 ? c[i] - 12 : c[i] < 1 ? 1
                                                         : c[i]);
  }
  return m;
}

static void key_down(int k) {
  int t = song.track & 3, st = song.trk[t].strum, m = chord_notes(k, held_notes[k]);
  uint32_t now = millis();
  held_n[k] = (uint8_t)m, key_track[k] = (uint8_t)t;
  for (int i = 0; i < m; i++) {
    int j = 0;
    while (i && st && j < 12 && strum[j].on) {
      j++;
    }
    if (i && st && j < 12) { /* a strum: this one a little later */
      strum[j].on = 1, strum[j].key = (uint8_t)k, strum[j].note = held_notes[k][i], strum[j].due = now + (uint32_t)(i * st * 10);
    } else {
      push(EV_ON, t, held_notes[k][i], 100);
      midi_send((uint8_t)(0x90 | t), held_notes[k][i], 100);
    }
  }
}

static void key_up(int k) {
  for (int j = 0; j < 12; j++) {
    if (strum[j].on && strum[j].key == k) {
      strum[j].on = 0;
    }
  }
  for (int i = 0; i < held_n[k]; i++) {
    push(EV_OFF, key_track[k], held_notes[k][i], 0);
    midi_send((uint8_t)(0x80 | key_track[k]), held_notes[k][i], 0);
  }
  held_n[k] = 0;
}

static void strum_run(void) { /* the notes whose turn has come */
  uint32_t now = millis();
  for (int j = 0; j < 12; j++) {
    if (strum[j].on && (int32_t)(now - strum[j].due) >= 0) {
      int k = strum[j].key;
      strum[j].on = 0;
      if (held_n[k]) {
        push(EV_ON, key_track[k], strum[j].note, 92);
        midi_send((uint8_t)(0x90 | key_track[k]), strum[j].note, 92);
      }
    }
  }
}

static int accel(int e, int32_t detents) {
  static uint32_t last[ENC_COUNT];
  uint32_t now = millis(), dt = now - last[e];
  if (!detents) {
    return 0;
  }
  last[e] = now;
  return detents * (dt < 25 ? 6 : dt < 60 ? 3
                                          : 1);
}

static int turn(uint8_t *p, int d, int min, int max) { /* 1: it changed */
  int v = *p + d;
  v = v < min ? min : v > max ? max
                              : v;
  if (v == *p) {
    return 0;
  }
  *p = (uint8_t)v;
  return 1;
}

static void release_keys(void) {
  for (int k = 0; k < KEY_COUNT; k++) {
    if (held_n[k]) {
      key_up(k);
    }
  }
}

void setup(void) {
  eng_init();
  if (!stage_saved()) {
    stage_demo(0);
  }
  { /* nothing sounds yet: take the song here */
    const uint8_t *s = (const uint8_t *)&stage;
    uint8_t *d = (uint8_t *)&song;
    for (uint32_t i = 0; i < sizeof song; i++) {
      d[i] = s[i];
    }
  }
  apply_time();
  draw_all();
  dirty_all = 0;
  print("TROBAR: hail and well met");
}

void loop(void) {
  static uint8_t last_run, last_rec, last_step = 255, last_beat, loading, save_wait, fx_was;
  static uint32_t save_at, tempo_shown;
  uint32_t now = millis();
  uint8_t st, d1, d2;
  int fx_held = button_held(BTN_FX), edit = button_held(BTN_EDIT), redraw_head = 0, redraw_main = 0, redraw_knobs = 0;

  if (loading && !stage_ready) { /* audio() took the new song */
    loading = 0;
    apply_time();
    page = P_HOME;
    dirty_all = 1;
  }

  /* ---- keys: notes, or with FX held the punch-ins */
  for (int k = 0; k < KEY_COUNT; k++) {
    if (key_pressed(k)) {
      int fxi = -1;
      for (int i = 0; i < 7 && fx_held; i++) {
        if (FXKEY[i] == k) {
          fxi = i;
        }
      }
      if (fx_held) {
        if (fxi >= 0) {
          key_fx[k] = (uint8_t)(1u << fxi);
          eng_fx |= key_fx[k];
          toast(FX_NAME[fxi]);
        }
      } else {
        int t = song.track & 3;
        key_down(k);
        if (song.trk[t].inst == I_KIT && page == P_HOME) {
          toast(KIT_NAME[k % KIT_SOUNDS]);
        }
      }
    }
    if (key_released(k)) {
      if (key_fx[k]) {
        eng_fx &= (uint8_t)~key_fx[k];
        key_fx[k] = 0;
      }
      if (held_n[k]) {
        key_up(k);
      }
    }
  }
  strum_run();
  if (fx_was && !fx_held) { /* FX let go: every punch-in ends */
    eng_fx = 0;
    for (int k = 0; k < KEY_COUNT; k++) {
      key_fx[k] = 0;
    }
  }
  fx_was = (uint8_t)fx_held;

  /* ---- MIDI in: channels 1..4 play tracks I..IV, any other the selected track */
  while (midi_read(&st, &d1, &d2)) {
    int ch = st & 0x0F, t = ch < TRACKS ? ch : (song.track & 3);
    if ((st & 0xF0) == 0x90 && d2) {
      push(EV_ON, t, d1, d2);
    } else if ((st & 0xF0) == 0x80 || (st & 0xF0) == 0x90) {
      push(EV_OFF, t, d1, 0);
    } else if ((st & 0xF0) == 0xB0 && (d1 == 123 || d1 == 120)) {
      push(EV_PANIC, 0, 0, 0);
    }
  }

  /* ---- buttons */
  if (button_pressed(BTN_PLAY)) {
    if (page == P_CODEX) {
      int ok = 1;
      if (codex_i == 0) {
        ok = stage_saved();
      } else if (codex_i <= DEMO_COUNT) {
        stage_demo(codex_i - 1);
      } else {
        stage_blank();
      }
      if (ok) {
        release_keys();
        clock_stop();
        stage.track = 0;
        stage_ready = codex_i >= 1 && codex_i <= DEMO_COUNT ? 2 : 1;
        loading = 1;
      } else {
        toast("NOTHING SAVED YET");
      }
    } else if (edit) {
      push(EV_CLEAR, 0xFF, 0, 0);
      toast("ALL FOUR ERASED");
      dirty_all = 1;
    } else if (ui_running) {
      clock_stop();
    } else {
      clock_start();
    }
  }
  if (button_pressed(BTN_REC)) {
    if (edit) {
      push(EV_CLEAR, song.track & 3, 0, 0);
      toast("TRACK ERASED");
      redraw_main = 1;
    } else {
      rec_armed = !rec_armed;
    }
  }
  if (button_pressed(BTN_SEL)) {
    release_keys();
    song.track = (uint8_t)((song.track + 1) & 3);
    redraw_head = redraw_main = redraw_knobs = 1;
  }
  if (button_pressed(BTN_ENV)) {
    song.mute ^= (uint8_t)(1u << (song.track & 3));
    redraw_head = redraw_main = 1;
  }
  if (button_pressed(BTN_LFO)) {
    song.drone_on = !song.drone_on; /* it turns with the sequencer; switched on while that rests, it turns at once */
    eng_drone_live = song.drone_on;
    toast(song.drone_on ? "THE WHEEL TURNS" : "THE WHEEL RESTS");
  }
  if (button_pressed(BTN_ARP)) {
    release_keys();
    push(EV_PANIC, 0, 0, 0);
    song.arp = (uint8_t)((song.arp + 1) % 5);
    redraw_main = 1;
    toast(song.arp ? ARP_NAME[song.arp] : "ARP OFF");
  }
  if (button_pressed(BTN_SEQ)) {
    page = page == P_SEQ ? P_HOME : P_SEQ;
    dirty_all = 1;
  }
  if (button_pressed(BTN_GLO)) {
    page = page == P_TEMPUS ? P_MODUS : page == P_MODUS ? P_MACHINA
                                    : page == P_MACHINA ? P_CHORDA
                                                        : P_TEMPUS;
    dirty_all = 1;
  }
  if (button_pressed(BTN_HOME)) {
    page = page == P_HOME ? P_CODEX : P_HOME;
    dirty_all = 1;
  }
  if (button_pressed(BTN_SAVE)) { /* the flash stalls the sound: stop first, write when it is quiet */
    release_keys();
    clock_stop();
    push(EV_PANIC, 0, 0, 0);
    save_wait = 1;
    save_at = now + 400u;
    toast("WRITING...");
  }
  if (save_wait && (int32_t)(now - save_at) >= 0 && !ui_running) {
    save_wait = 0;
    song.magic = SONG_MAGIC, song.version = SONG_VERSION;
    toast(settings_save(&song, sizeof song) ? "THE INK RAN (ERROR)" : "WRITTEN IN THE CODEX");
  }
  {
    track_t *T = &song.trk[song.track & 3];
    int o = T->octave + button_pressed(BTN_OCT_UP) - button_pressed(BTN_OCT_DOWN);
    o = o < -2 ? -2 : o > 2 ? 2
                            : o;
    if (o != T->octave) {
      release_keys();
      T->octave = (int8_t)o;
      redraw_main = 1;
    }
  }

  /* ---- encoders */
  {
    int d = encoder(ENC_SELECT), p = encoder(ENC_PRESETS), a = encoder(ENC_ALGORITHM);
    if (page == P_CODEX) {
      d += p;
      if (d && turn(&codex_i, d > 0 ? 1 : -1, 0, DEMO_COUNT + 1)) {
        draw_codex();
      }
    } else {
      if (d) {
        release_keys();
        song.track = (uint8_t)((song.track + (d > 0 ? 1 : 3)) & 3);
        redraw_head = redraw_main = redraw_knobs = 1;
      }
      if (p) {
        track_t *T = &song.trk[song.track & 3];
        release_keys();
        push(EV_PANIC, 0, 0, 0);
        T->inst = (uint8_t)((T->inst + (p > 0 ? 1 : I_COUNT - 1)) % I_COUNT);
        redraw_main = 1;
      }
      if (a && turn(&song.mode, a > 0 ? 1 : -1, 0, 6)) {
        redraw_main = redraw_knobs = 1;
      }
    }
    for (int k = 0; k < 4; k++) {
      int min, max, e = encoder(ENC_KNOB1 + k);
      uint8_t *q = param(k, &min, &max);
      if (q && e && turn(q, max - min > 20 ? accel(ENC_KNOB1 + k, e) : (e > 0 ? 1 : -1), min, max)) {
        draw_knob(k);
        if (page >= P_TEMPUS) {
          apply_time();
          redraw_head = 1;
        }
        if ((page == P_MODUS && k < 2) || page == P_CHORDA) {
          release_keys();
        }
        if (page == P_CHORDA) {
          redraw_main = 0;
        }
      }
    }
  }

  /* ---- lights */
  led_button(BTN_PLAY, ui_running ? ui_beat : 0);
  led_button(BTN_REC, rec_armed);
  led_button(BTN_ARP, song.arp != 0);
  led_button(BTN_LFO, song.drone_on);
  led_button(BTN_ENV, song.mute >> (song.track & 3) & 1);
  led_button(BTN_SEQ, page == P_SEQ);
  led_button(BTN_GLO, page >= P_TEMPUS && page <= P_CHORDA);
  led_button(BTN_HOME, page == P_CODEX);
  led_button(BTN_FX, fx_held);
  led_button(BTN_SAVE, save_wait);
  led_button(BTN_OCT_DOWN, song.trk[song.track & 3].octave < 0);
  led_button(BTN_OCT_UP, song.trk[song.track & 3].octave > 0);
  for (int k = 0; k < KEY_COUNT; k++) {
    int fxkey = 0;
    for (int i = 0; i < 7 && fx_held; i++) {
      fxkey |= FXKEY[i] == k;
    }
    led_key(k, fxkey || held_n[k] != 0);
  }

  /* ---- the screen: only what changed */
  if (dirty_all) {
    dirty_all = 0;
    toast_until = 0;
    draw_all();
    last_run = ui_running, last_rec = rec_armed, last_step = ui_step;
    return;
  }
  if (last_run != ui_running || last_rec != rec_armed) {
    last_run = ui_running, last_rec = rec_armed;
    redraw_head = redraw_main = 1;
  }
  if (song.sync && now - tempo_shown > 500u) {
    tempo_shown = now;
    redraw_head = 1;
  }
  (void)last_beat;
  if (redraw_head) {
    draw_header();
  }
  if (page == P_CODEX) {
    if (toast_until && (int32_t)(now - toast_until) >= 0) {
      toast_until = 0;
      draw_info();
    }
    return;
  }
  if (redraw_knobs) {
    for (int k = 0; k < 4; k++) {
      draw_knob(k);
    }
  }
  if (redraw_main) {
    if (page == P_HOME) {
      draw_home();
      if (!toast_until) {
        draw_lane();
      }
    } else if (page == P_SEQ) {
      for (int t = 0; t < TRACKS; t++) {
        draw_seq_row(t);
      }
    }
  }
  if (toast_until && (int32_t)(now - toast_until) >= 0) {
    toast_until = 0;
    if (page == P_HOME) {
      draw_lane();
    } else {
      draw_info();
    }
  }
  if (last_step != ui_step) { /* the playhead: the step it left, the step it is on */
    int was = last_step, is = ui_step, win = lane_win();
    last_step = (uint8_t)is;
    if (was / 32 != is / 32 || was == 255) {
      redraw_main = 1;
      if (page == P_HOME && !toast_until) {
        draw_lane();
      } else if (page == P_SEQ) {
        for (int t = 0; t < TRACKS; t++) {
          draw_seq_row(t);
        }
      }
    } else if (page == P_HOME && !toast_until) {
      draw_cell(song.track & 3, was, 10 + ((was - win) * 220) / 32, 137, 6, 32);
      draw_cell(song.track & 3, is, 10 + ((is - win) * 220) / 32, 137, 6, 32);
    } else if (page == P_SEQ) {
      for (int t = 0; t < TRACKS; t++) {
        draw_cell(t, was, 78 + ((was - win) * 154) / 32, 36 + 24 * t + 2, 4, 19);
        draw_cell(t, is, 78 + ((is - win) * 154) / 32, 36 + 24 * t + 2, 4, 19);
      }
      if (!toast_until && is % 4 == 0) {
        draw_info();
      }
    }
  }
}
