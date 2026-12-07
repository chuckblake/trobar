/* SPDX-License-Identifier: GPL-3.0-only */
/* TROBAR: a medieval beat machine for the M-VAVE FM-1. What main.c (the panel, the screen, the sequencer)
 * and engine.c (the sound) share. Integers only: the chip has no FPU. */
#ifndef TROBAR_H
#define TROBAR_H
#include "fm1.h"

#define TRACKS 4
#define STEPS_MAX 128
#define POLY 4 /* notes a step, a track */

enum { I_LUTE,
       I_HARP,
       I_GURDY,
       I_PIPES,
       I_FLUTE,
       I_ORGAN,
       I_MONKS,
       I_BELLS,
       I_PSALT,
       I_VIELLE,
       I_SHAWM,
       I_DULCI,
       I_CHIMES,
       I_CANTOR,
       I_KIT,
       I_COUNT };

#define KIT_SOUNDS 20
enum { FX_STAMMER = 1,
       FX_DUNGEON = 2,
       FX_TIN = 4,
       FX_RUST = 8,
       FX_FLAIL = 16,
       FX_NAVE = 32,
       FX_VALLEY = 64 };

/* a note in a step: note 0 = empty; len: bits 0..5 steps, bit 6 accent, bit 7 "just recorded ahead, don't play once" */
typedef struct {
  uint8_t note, len;
} cell_t;

typedef struct {
  uint8_t inst, tone, length, volume; /* 0..127 */
  int8_t octave;
  uint8_t chord;   /* a key plays: 0 itself, 1 ORGANUM (fifth and octave), 2 TRIAD (in the mode), 3 FULL (and the octave) */
  uint8_t voicing; /* 0 close, 1 open: the middle note an octave up */
  uint8_t strum;   /* 0..12: x 10 ms between a chord's notes, low to high */
} track_t;

typedef struct {
  uint8_t magic, version;
  uint8_t tempo;  /* BPM, a beat = 4 steps */
  uint8_t swing;  /* 0..3 ticks the off steps come late */
  uint8_t length; /* steps, 4..STEPS_MAX */
  uint8_t beat;   /* steps a pulse: 3 or 4 (the click, the bar lines) */
  uint8_t root;   /* 0..11, C = 0 */
  uint8_t mode;   /* 0 chromatic, 1.. the church modes */
  uint8_t drone;  /* level 0..127 */
  uint8_t drone_on;
  uint8_t nave, valley; /* reverb, echo 0..127 */
  uint8_t sync;         /* 0 its own clock, 1 follows MIDI clock */
  uint8_t click;        /* 0 off, 1 while recording, 2 always */
  uint8_t track;        /* the selected one */
  uint8_t arp;          /* 0 off, 1 up, 2 down, 3 up-down, 4 random */
  uint8_t mute;         /* bit t */
  uint8_t pad[3];
  track_t trk[TRACKS];
  cell_t pat[TRACKS][STEPS_MAX][POLY];
} song_t;

#define SONG_MAGIC 0x7Bu
#define SONG_VERSION 4u

extern song_t song;

/* ---- engine.c: everything here runs in audio() */
void eng_init(void);
void eng_note_on(int track, int note, int vel); /* note: the sounding MIDI note (kit: 53 + the sound) */
void eng_note_off(int track, int note);
void eng_all_off(void);
void eng_click(int strong);
void eng_step_mark(void); /* a step starts now (the FLAIL punch-in keeps time by it) */
void eng_render(int32_t *out, uint32_t frames); /* adds to out, L R L R */
extern volatile uint8_t eng_fx;                 /* FX_* held (written by loop) */
extern volatile uint8_t eng_drone_live;         /* the wheel turns: with the sequencer, or started by hand */
extern volatile uint32_t eng_step_len;          /* frames a step, for the echo and the stammer */

#endif
