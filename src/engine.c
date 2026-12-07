/* SPDX-License-Identifier: GPL-3.0-only */
/* TROBAR's sound: ten voices shared by four tracks, nine instruments made in code (no samples), a drone,
 * punch-in effects, an echo and a stone-hall reverb. Everything here runs in audio(), in integers.
 *
 *   LUTE, HARP     plucked strings: a delay line with a loss filter (Karplus-Strong), read between samples
 *   GURDY, VIELLE  a bowed string as a waveguide: two delay lines either side of the bow, and the bow's friction
 *                  (after J. O. Smith and the Synthesis ToolKit's Bowed). The gurdy's bow is a wheel, with the
 *                  buzzing bridge's bark at the start of a note; the vielle's has an arm, and vibrato
 *   SHAWM          a reed on a conical bore, a waveguide too (after the ToolKit's Saxofony)
 *   PIPES          a reed as a pulse wave through a resonant filter, with a piper's grace note
 *   FLUTE, ORGAN   sines: a recorder with breath, a portative's pipes with chiff
 *   MONKS          two saws through two vowel formants, OO to EE
 *   BELLS, DULCIMER  modal synthesis: six resonances, each a small rotating pair of numbers that is struck and
 *                  dies away at its own rate (a bell's partials; a dulcimer's paired strings, beating)
 *   CHIMES         two-operator FM with a falling index
 *   CANTOR         one singer: a glottal pulse (the vocal folds open, then shut) through three vowel formants
 *   PSALTERY       a recorded one: six plucked notes of a psaltery (samples.h), played faster or slower
 *   KIT            twenty drums and noises of the age, one table (KIT[]); the clap, the hooves and the dragon
 *                  are recordings too (hands, a woodblock, a didgeridoo an octave down); the tambour, the
 *                  jingles and the coins are many small things colliding (after Perry Cook's PhISEM); the
 *                  tabor, the frame drum, the naker, the two bells and the anvil are modal too (a drum head's
 *                  modes, a bell's, a steel block's); the huzzah is three of the cantor's voices shouting */
#include "trobar.h"
#include "samples.h"

#define NV 10
#define KSN 1024u
#define KSM (KSN - 1u)
#define FULL (1 << 30)
#define CHUNK 128u

typedef struct {
  uint8_t state; /* 0 free, 1 held, 2 released */
  uint8_t inst, note, track, kit, flam;
  uint16_t w;
  uint32_t age, t, quiet, gapc;
  int32_t gain;            /* Q15 */
  int32_t env, e1, e2, e3; /* Q30 */
  uint32_t ph, ph2, ph3, inc, inc_t;
  int32_t per; /* the period in frames, Q16 */
  int32_t k;   /* the saw's scale */
  int32_t s[12];
  int32_t nf, nf_t;
} voice_t;

static voice_t vc[NV];
static int16_t ks[NV][KSN]; /* a voice's delay line; the waveguides split it: NECK frames and the rest */
#define NECK 768u
static int16_t BOWT[256]; /* the bow's grip against how fast it slips: (|x| + 0.75)^-4, at most 1 */
static uint32_t age_ctr;
static uint32_t rng = 0x2545F491u;

volatile uint8_t eng_fx, eng_drone_live;
volatile uint32_t eng_step_len = 6615;

static inline int32_t noise(void) { /* -32768..32767 */
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return (int32_t)(rng & 0xFFFFu) - 32768;
}

/* e towards t; r: the time constant is 2^(r/2) frames (20: 23 ms, 24: 93 ms, 28: 0.37 s, 32: 1.5 s) */
static inline int32_t slew(int32_t e, int32_t t, int r) {
  int32_t d = t - e;
  int k = r >> 1;
  return e + ((r & 1) ? (d >> k) - (d >> (k + 2)) : (d >> k));
}

static inline int32_t fsin(uint32_t phase) { /* fm1.h's sine(), here so that the voices' loops call nothing */
  int32_t x = (int32_t)phase >> 16, ax = x < 0 ? -x : x, y, ay;
  y = (x * (32768 - ax)) >> 13;
  ay = y < 0 ? -y : y;
  y += ((((y * ay) >> 15) - y) * 7373) >> 15;
  return y > 32767 ? 32767 : y < -32767 ? -32767
                                        : y;
}

static inline int32_t sat16(int32_t v) { return v > 32767 ? 32767 : v < -32767 ? -32767
                                                                               : v; }

static int32_t period_q16(uint32_t inc) { /* 2^32 / inc, without a 64-bit division */
  uint32_t q, r, d, f;
  if (inc < 65536u) {
    inc = 65536u;
  }
  q = 0xFFFFFFFFu / inc;
  r = 0xFFFFFFFFu % inc;
  d = inc >> 16;
  f = r / d;
  return (int32_t)((q << 16) | (f > 65535u ? 65535u : f));
}

static inline uint32_t hz_inc(uint32_t hz) { return hz * 97391u; } /* 2^32 / 44100 */

static inline int32_t fcoef(int32_t hz) { /* a state-variable filter's f, Q15; it stays stable below ~3.4 kHz */
  int32_t f = (hz * 299) >> 6;
  return f > 16000 ? 16000 : f < 60 ? 60
                                    : f;
}

/* a saw with little aliasing: the difference of a parabola (DPW). k = the period in frames, Q6 */
static inline int32_t dpw(uint32_t ph, int32_t *prev, int32_t k) {
  int32_t x = (int32_t)ph >> 16, p = x * x, d = p - *prev;
  *prev = p;
  return ((d >> 10) * k) >> 13;
}

#define SVF(low, band, in, f, q) \
  do { \
    int32_t hi_; \
    (low) += ((f) * (band)) >> 15; \
    hi_ = (in) - (low) - (((q) * (band)) >> 15); \
    (band) += ((f) * hi_) >> 15; \
    (band) = (band) > 60000 ? 60000 : (band) < -60000 ? -60000 \
                                                      : (band); \
  } while (0)

/* ---- the kit: tone (a sweep, sine / square / FM) + filtered noise, each with its own decay */
typedef struct {
  uint16_t f0, f1;     /* tone, Hz: from, to */
  uint8_t ps, wave;    /* the sweep's speed (slew code); 0 sine, 1 square, 2 FM */
  uint8_t tl, td;      /* tone: level, decay (slew code) */
  uint8_t fm, fi, fd;  /* FM: ratio x 4, index, its decay */
  uint8_t nl, nd, nm;  /* noise: level, decay; 0 low-pass, 1 band-pass, 2 high-pass */
  uint16_t n0, n1;     /* its filter, Hz: from, to */
  uint8_t ns, nq;      /* that sweep's speed; damping (255 flat .. 30 whistling) */
  uint8_t flam, gap;   /* hits after the first, and the ms between them */
  uint8_t am, att;     /* tremble, Hz; a swell (slew code, 0 = at once) */
} kit_t;

static const kit_t KIT[KIT_SOUNDS] = {
  /* f0    f1  ps wv   tl  td  fm   fi  fd   nl  nd nm    n0    n1  ns   nq fl gap  am att */
  {150, 68, 19, 0, 190, 27, 0, 0, 0, 40, 20, 0, 900, 500, 20, 255, 0, 0, 0, 0},          /* TABOR */
  {230, 130, 18, 0, 185, 25, 0, 0, 0, 35, 19, 1, 1500, 1500, 20, 180, 0, 0, 0, 0},       /* FRAME drum */
  {340, 250, 16, 0, 180, 23, 0, 0, 0, 60, 18, 1, 3000, 3000, 20, 160, 0, 0, 0, 0},      /* NAKER */
  {210, 170, 16, 0, 120, 23, 0, 0, 0, 150, 24, 1, 3300, 2600, 22, 220, 0, 0, 0, 0},      /* RATTLE (a snared tabor) */
  {0, 0, 16, 0, 0, 16, 0, 0, 0, 235, 23, 2, 7000, 7000, 20, 255, 0, 0, 0, 0},            /* TAMBOUR */
  {0, 0, 16, 0, 0, 16, 0, 0, 0, 200, 26, 2, 8000, 8000, 20, 255, 0, 0, 28, 0},           /* JINGLES */
  {0, 0, 16, 0, 0, 16, 0, 0, 0, 245, 22, 1, 1300, 1100, 22, 90, 0, 0, 0, 0},           /* CLAP */
  {520, 470, 16, 0, 190, 19, 0, 0, 0, 60, 16, 1, 2000, 2000, 20, 200, 0, 0, 0, 0},      /* CLOG (a wooden heel) */
  {1320, 1320, 16, 2, 130, 29, 14, 90, 26, 0, 16, 0, 0, 0, 20, 255, 0, 0, 0, 0},         /* HANDBELL */
  {196, 196, 16, 2, 150, 33, 11, 150, 31, 0, 16, 0, 0, 0, 20, 255, 0, 0, 0, 0},          /* CHURCH bell */
  {2100, 2100, 16, 2, 120, 26, 9, 210, 22, 110, 16, 2, 5000, 5000, 20, 255, 0, 0, 0, 0}, /* ANVIL */
  {2900, 2700, 26, 2, 110, 28, 7, 255, 27, 170, 20, 2, 6000, 6000, 20, 255, 1, 40, 0, 0}, /* SWORD */
  {0, 0, 16, 0, 0, 16, 0, 0, 0, 235, 24, 1, 500, 3300, 23, 45, 0, 0, 0, 0},              /* ARROW */
  {700, 600, 16, 0, 180, 18, 0, 0, 0, 70, 17, 1, 1800, 1800, 20, 200, 2, 105, 0, 0},     /* HOOVES */
  {115, 44, 31, 1, 150, 31, 0, 0, 0, 200, 31, 0, 900, 200, 30, 120, 0, 0, 23, 24},       /* DRAGON */
  {52, 36, 30, 0, 130, 32, 0, 0, 0, 170, 33, 0, 320, 80, 31, 255, 0, 0, 7, 0},           /* THUNDER */
  {0, 0, 16, 0, 0, 16, 0, 0, 0, 215, 33, 1, 500, 1500, 31, 50, 0, 0, 0, 28},             /* WIND */
  {185, 240, 25, 1, 120, 25, 0, 0, 0, 170, 25, 1, 900, 1350, 25, 90, 0, 0, 0, 20},       /* HUZZAH (a crowd, roughly) */
  {294, 294, 16, 2, 150, 29, 4, 115, 30, 0, 16, 0, 0, 0, 20, 255, 0, 0, 0, 21},          /* HORN */
  {4200, 3900, 22, 2, 140, 21, 6, 120, 20, 0, 16, 0, 0, 0, 20, 255, 3, 28, 0, 0},        /* COINS */
};

static void kit_trig(voice_t *v, const kit_t *K) {
  v->e1 = v->e2 = v->e3 = FULL;
  v->inc = hz_inc(K->f0);
  v->inc_t = hz_inc(K->f1);
  v->nf = (int32_t)K->n0 << 8;
  v->nf_t = (int32_t)K->n1 << 8;
  v->ph = 0;
}

/* ---- the recordings: one byte a frame (SMP_LAW[] opens it up), 22050 Hz; a step of 32768 (Q16) is their own pitch */
typedef struct {
  const uint8_t *d;
  uint16_t n;
} smp_t;
#define SMP(x) {x, (uint16_t)sizeof x}
static const smp_t PSALT[6] = {SMP(SMP_PSALTERY_70), SMP(SMP_PSALTERY_74), SMP(SMP_PSALTERY_78), SMP(SMP_PSALTERY_82), SMP(SMP_PSALTERY_86), SMP(SMP_PSALTERY_90)};
static const uint16_t SEMI[25] = {8192, 8679, 9195, 9742, 10321, 10935, 11585, 12274, 13004, 13777, 14596, 15464, 16384, 17358, 18390, 19484, 20643, 21870, 23170, 24548, 26008, 27554, 29193, 30929, 32768}; /* 2^(d/12), Q14, d = -12..12 */
typedef struct {
  smp_t a, b;         /* the first hit, and every other one after it */
  uint16_t inc, incb; /* their steps */
} ksmp_t;
static const ksmp_t KSMP[3] = {
  {SMP(SMP_CLAP), SMP(SMP_CLAP), 32768, 32768},
  {SMP(SMP_HOOF_A), SMP(SMP_HOOF_B), 30000, 27000},
  {SMP(SMP_DRAGON), SMP(SMP_DRAGON), 16384, 16384}, /* a didgeridoo's bark, an octave down */
};
static inline const ksmp_t *ksmp(int kit) { return kit == 6 ? &KSMP[0] : kit == 13 ? &KSMP[1] : kit == 14 ? &KSMP[2]
                                                                                                         : 0; }

static inline int32_t smp_at(const smp_t *S, uint32_t ph) { /* the frame at ph (Q16), between two bytes */
  uint32_t i = ph >> 16;
  int32_t s0 = SMP_LAW[S->d[i]], s1 = SMP_LAW[S->d[i + 1u]];
  return s0 + (((s1 - s0) * (int32_t)((ph & 0xFFFFu) >> 2)) >> 14);
}

/* ---- modal synthesis: a mode is two numbers turning around each other (the "magic circle"), e = 2 sin(pi f / fs)
 * a step; struck by a push to one of them, it rings at f and is shrunk a little every frame */
typedef struct {
  uint16_t ratio;   /* its frequency over the note's, Q10 */
  uint8_t amp, dec; /* how hard the strike drives it; how long it rings (slew code) */
} mode_t;
#define MODES 6
static const mode_t M_BELL[MODES] = {{512, 110, 33}, {1024, 255, 32}, {1219, 150, 31}, {1536, 80, 30}, {2048, 150, 30}, {2806, 70, 29}};   /* hum, prime, tierce (a minor third), quint, nominal, and one above */
static const mode_t M_DULC[MODES] = {{1024, 255, 31}, {1028, 230, 31}, {2051, 150, 30}, {2059, 120, 30}, {3082, 90, 29}, {4116, 60, 28}}; /* two strings a course, not quite in tune */
static const mode_t M_DRUM[MODES] = {{1024, 255, 27}, {1628, 150, 25}, {2191, 90, 24}, {2355, 70, 24}, {2714, 50, 23}, {2990, 40, 23}};   /* a round skin: 1, 1.59, 2.14, 2.30, 2.65, 2.92 */
static const mode_t M_ANVIL[MODES] = {{1024, 200, 28}, {1505, 255, 27}, {2140, 200, 27}, {2621, 160, 26}, {3471, 140, 26}, {4198, 120, 25}};
typedef struct {
  const mode_t *m;
  uint16_t hz;
  int8_t dec;    /* added to every mode's decay code */
  uint8_t thump; /* a stick's noise at the start, 0..255 */
  uint8_t lvl;   /* loudness, 64 = as struck */
} kmod_t;
static const kmod_t KMOD[6] = {{M_DRUM, 82, 0, 200, 110}, {M_DRUM, 150, -2, 150, 115}, {M_DRUM, 250, -4, 130, 125}, {M_BELL, 1320, -5, 0, 90}, {M_BELL, 262, 1, 0, 100}, {M_ANVIL, 1700, 0, 60, 80}};
static inline const kmod_t *kmod(int kit) { return kit <= 2 ? &KMOD[kit] : kit >= 8 && kit <= 10 ? &KMOD[kit - 5]
                                                                                              : 0; }

/* ---- voices */
static void voice_clear(voice_t *v) {
  uint8_t *p = (uint8_t *)v;
  for (uint32_t i = 0; i < sizeof *v; i++) {
    p[i] = 0;
  }
}

static voice_t *alloc(int track, int note, int inst) {
  voice_t *best = &vc[0];
  uint32_t bs = 0;
  for (int i = 0; i < NV; i++) {
    voice_t *v = &vc[i];
    if (v->state && v->track == track && v->note == note && v->inst == inst) {
      return v;
    }
  }
  for (int i = 0; i < NV; i++) {
    voice_t *v = &vc[i];
    uint32_t sc = !v->state ? 0xFFFFFFFFu : ((age_ctr - v->age) >> 2) + (v->state == 2 ? 0x80000000u : 0u);
    if (sc > bs) {
      bs = sc;
      best = v;
    }
  }
  return best;
}

static void modal_strike(voice_t *v, const mode_t *M, int tone) { /* the higher modes more, the harder it is struck */
  for (int j = 0; j < MODES; j++) {
    v->s[2 * j] = (M[j].amp * (j < 2 ? 256 : 70 + tone * 2)) << 8;
    v->s[2 * j + 1] = 0;
  }
  v->e2 = FULL;
  v->nf = 0;
}

static void ks_start(voice_t *v, int harp, int tone, int vel) {
  int16_t *b = ks[v - vc];
  uint32_t P = (uint32_t)v->per >> 16, half = P / 2u, i;
  int32_t lp = 0, c = 5000 + tone * 150 + vel * 60, mx = 1, mean = 0;
  if (P > KSN - 2u) {
    P = KSN - 2u;
  }
  for (i = 0; i < KSN; i++) {
    b[i] = 0;
  }
  if (harp) { /* plucked in the middle: the second half mirrors the first, so only odd harmonics */
    for (i = 0; i < half; i++) {
      lp += ((noise() - lp) * (c >> 1)) >> 15;
      b[i] = (int16_t)(lp >> 1);
      b[i + half] = (int16_t)(-(lp >> 1));
    }
  } else { /* near the bridge: everything */
    for (i = 0; i < P; i++) {
      lp += ((noise() - lp) * c) >> 15;
      b[i] = (int16_t)(lp >> 1);
      mean += b[i];
    }
    mean /= (int32_t)P;
    for (i = 0; i < P; i++) {
      b[i] = (int16_t)(b[i] - mean);
    }
  }
  for (i = 0; i < P; i++) {
    int32_t a = b[i] < 0 ? -b[i] : b[i];
    if (a > mx) {
      mx = a;
    }
  }
  mx = (13000 << 8) / mx; /* every pluck as loud as the next */
  for (i = 0; i < P; i++) {
    b[i] = (int16_t)sat16((b[i] * mx) >> 8);
  }
  v->w = (uint16_t)P;
  v->s[0] = 0;
  v->quiet = 0;
}

void eng_note_on(int tr, int note, int vel) {
  const track_t *T = &song.trk[tr & 3];
  int inst = T->inst < I_COUNT ? T->inst : 0, same;
  voice_t *v;
  tr &= 3;
  if (inst == I_KIT) {
    int idx = ((note - KEY_FIRST_NOTE) % KIT_SOUNDS + KIT_SOUNDS) % KIT_SOUNDS;
    v = alloc(tr, idx, I_KIT);
    voice_clear(v);
    v->state = 1;
    v->inst = I_KIT;
    v->track = (uint8_t)tr;
    v->note = v->kit = (uint8_t)idx;
    v->age = ++age_ctr;
    v->gain = vel * (T->volume + 1) * 2;
    v->flam = KIT[idx].flam;
    v->gapc = v->flam ? KIT[idx].gap * 44u : 0;
    v->env = KIT[idx].att ? 0 : FULL;
    kit_trig(v, &KIT[idx]);
    if (kmod(idx)) {
      modal_strike(v, kmod(idx)->m, 100);
    }
    if (idx == 4 || idx == 5 || idx == 19) { /* the shaken ones (SHK[]): nothing has collided yet */
      v->e2 = 0;
    }
    return;
  }
  while (note < 29) {
    note += 12;
  }
  while (note > 103) {
    note -= 12;
  }
  v = alloc(tr, note, inst);
  same = v->state && v->track == tr && v->note == note && v->inst == inst && ((inst >= I_GURDY && inst <= I_MONKS) || inst == I_VIELLE || inst == I_SHAWM || inst == I_CANTOR);
  if (!same) {
    voice_clear(v);
  }
  v->state = 1;
  v->inst = (uint8_t)inst;
  v->track = (uint8_t)tr;
  v->note = (uint8_t)note;
  v->age = ++age_ctr;
  v->t = 0;
  v->gain = vel * (T->volume + 1) * 2;
  v->inc = note_inc(note);
  v->per = period_q16(v->inc);
  v->k = v->per >> 10;
  v->e1 = FULL;
  if (inst == I_GURDY || inst == I_VIELLE || inst == I_SHAWM) {
    if (!same) { /* an empty string, an empty bore */
      int16_t *b = ks[v - vc];
      for (uint32_t i = 0; i < KSN; i++) {
        b[i] = 0;
      }
    }
    v->quiet = 0;
  } else if (inst == I_LUTE || inst == I_HARP) {
    ks_start(v, inst == I_HARP, T->tone, vel);
  } else if (inst == I_CHIMES) {
    v->env = FULL;
  } else if (inst == I_BELLS || inst == I_DULCI) {
    modal_strike(v, inst == I_BELLS ? M_BELL : M_DULC, T->tone);
  } else if (inst == I_PSALT) { /* the nearest of the six recorded notes (A#4 and every major third above), bent to this one */
    int z = note < 68 ? 0 : (note - 68) / 4, d;
    uint32_t step = 32768u;
    z = z > 5 ? 5 : z;
    d = note - (70 + 4 * z);
    while (d < -12) {
      d += 12, step >>= 1;
    }
    while (d > 12) {
      d -= 12, step <<= 1;
    }
    v->kit = (uint8_t)z;
    v->inc = (step * SEMI[d + 12]) >> 14;
    v->ph = 0;
    v->s[0] = 0;
    v->env = FULL;
  } else if (inst == I_PIPES && !same) {
    v->s[1] = 0x2400 * 0x2400; /* the second saw starts where its phase does */
  }
}

void eng_note_off(int tr, int note) {
  while (note < 29) {
    note += 12;
  }
  while (note > 103) {
    note -= 12;
  }
  for (int i = 0; i < NV; i++) {
    voice_t *v = &vc[i];
    if (v->state == 1 && v->track == (tr & 3) && v->note == note && v->inst != I_KIT) {
      v->state = 2;
    }
  }
}

void eng_all_off(void) {
  for (int i = 0; i < NV; i++) {
    if (vc[i].state == 1 && vc[i].inst != I_KIT) {
      vc[i].state = 2;
    }
  }
}

/* ---- the instruments: each adds n frames to the mono bus */
#define BOW_COMP 53740u  /* frames (Q16) a bowed string's loop is longer than its two delay lines */
#define REED_COMP 32768u /* the same for the shawm's bore */
#define OUT(y) \
  do { \
    int32_t y_ = (y); \
    y_ = y_ > 60000 ? 60000 : y_ < -60000 ? -60000 \
                                          : y_; \
    bus[i] += (((y_ * (env >> 15)) >> 15) * g) >> 15; \
  } while (0)

static void r_ks(voice_t *v, int32_t *bus, uint32_t n, int harp) {
  int16_t *b = ks[v - vc];
  const track_t *T = &song.trk[v->track];
  int32_t kb = 16000 - T->tone * 110, g = v->gain, z1 = v->s[0], pk = 0;
  int32_t fb = harp ? 32560 + ((T->length * 190) >> 7) : v->state == 1 ? 32300 + ((T->length * 440) >> 7)
                                                                        : 31200;
  uint32_t D = (uint32_t)v->per - ((uint32_t)kb << 1), di = D >> 16, w = v->w;
  int32_t df = (int32_t)((D & 0xFFFFu) >> 1);
  if (di < 2u) {
    di = 2u;
  }
  for (uint32_t i = 0; i < n; i++) {
    uint32_t i0 = (w - di) & KSM;
    int32_t y0 = b[i0], y1 = b[(i0 - 1u) & KSM];
    int32_t y = y0 + (((y1 - y0) * df + 16384) >> 15); /* rounded: a loop that only rounds down drifts off centre */
    int32_t z = y + (((z1 - y) * kb + 16384) >> 15);
    z1 = y;
    b[w] = (int16_t)((z * fb + 16384) >> 15);
    w = (w + 1u) & KSM;
    bus[i] += (y * g) >> 15;
    pk |= y < 0 ? -y : y;
  }
  v->w = (uint16_t)w;
  v->s[0] = z1;
  v->quiet = pk < 48 ? v->quiet + n : 0;
  if (v->quiet > 1500u) {
    v->state = 0;
  }
}

static void r_reed(voice_t *v, int32_t *bus, uint32_t n, int pipes) {
  const track_t *T = &song.trk[v->track];
  int32_t env = v->env, tgt = v->state == 1 ? FULL : 0, g = v->gain, k = v->k;
  int ra = pipes ? 16 : 21, rr = pipes ? 20 : 23 + (T->length >> 5);
  int32_t f = fcoef(pipes ? 1000 + T->tone * 14 : 450 + T->tone * 20), q = pipes ? 9000 : 14000;
  uint32_t inc = v->inc, inc2 = inc + (inc >> 8), ph = v->ph, ph2 = v->ph2, ph3 = v->ph3, t = v->t;
  int32_t p0 = v->s[0], p1 = v->s[1], low = v->s[2], band = v->s[3];
  for (uint32_t i = 0; i < n; i++) {
    int32_t s1, s2, x, y;
    env = slew(env, tgt, tgt ? ra : rr);
    s1 = dpw(ph, &p0, k);
    if (pipes) {
      s2 = dpw(ph + 0x24000000u, &p1, k);
      x = (s1 - s2) >> 3;
      ph += t < 1200u ? inc + (inc >> 3) : inc; /* a grace note from above, as a piper's finger */
      SVF(low, band, x, f, q);
      y = band + x;
    } else {
      s2 = dpw(ph2, &p1, k);
      x = (s1 + s2) >> 3;
      ph += inc;
      ph2 += inc2;
      ph3 += 487000u; /* the wheel is never quite round: 5 Hz */
      SVF(low, band, x, f, q);
      y = ((low + (band >> 1)) * (28000 + (fsin(ph3) >> 3))) >> 15;
    }
    t++;
    OUT(y);
  }
  v->env = env, v->ph = ph, v->ph2 = ph2, v->ph3 = ph3, v->t = t;
  v->s[0] = p0, v->s[1] = p1, v->s[2] = low, v->s[3] = band;
  if (!tgt && env < (1 << 16)) {
    v->state = 0;
  }
}

static inline int32_t vibrato(uint32_t inc, uint32_t lfo, uint32_t t) { /* comes in after a moment, +-0.4 % */
  int32_t depth = t < 6000u ? 0 : (int32_t)((t - 6000u) >> 6);
  int32_t dv = ((int32_t)(inc >> 15) * (fsin(lfo) >> 4)) >> 4;
  return (dv * (depth > 256 ? 256 : depth)) >> 8;
}

static void r_flute(voice_t *v, int32_t *bus, uint32_t n) {
  const track_t *T = &song.trk[v->track];
  int32_t env = v->env, e1 = v->e1, tgt = v->state == 1 ? FULL : 0, g = v->gain, lp = v->s[0];
  int32_t h2 = 3000 + T->tone * 50, h3 = T->tone * 36, br = 300 + T->tone * 6;
  uint32_t inc = v->inc, ph = v->ph, ph3 = v->ph3, t = v->t;
  for (uint32_t i = 0; i < n; i++) {
    int32_t s, y;
    env = slew(env, tgt, tgt ? 19 : 22 + (T->length >> 5));
    e1 = slew(e1, 0, 20);
    ph3 += 530000u;
    ph += inc + (uint32_t)vibrato(inc, ph3, t);
    s = fsin(ph) + ((fsin(ph << 1) * h2) >> 15) + ((fsin(ph * 3u) * h3) >> 15);
    lp += (noise() - lp) >> 3;
    y = (s >> 2) + ((lp * (br + (e1 >> 16))) >> 15);
    t++;
    OUT(y);
  }
  v->env = env, v->e1 = e1, v->ph = ph, v->ph3 = ph3, v->t = t, v->s[0] = lp;
  if (!tgt && env < (1 << 16)) {
    v->state = 0;
  }
}

static void r_organ(voice_t *v, int32_t *bus, uint32_t n) {
  const track_t *T = &song.trk[v->track];
  int32_t env = v->env, e1 = v->e1, tgt = v->state == 1 ? FULL : 0, g = v->gain, lp = v->s[0];
  int32_t t3 = 2000 + T->tone * 110, t4 = T->tone * 70;
  uint32_t inc = v->inc, ph = v->ph, ph2 = v->ph2;
  for (uint32_t i = 0; i < n; i++) {
    int32_t s, y;
    env = slew(env, tgt, tgt ? 18 : 22 + (T->length >> 5));
    e1 = slew(e1, 0, 18);
    ph += inc;
    ph2 += inc >> 1;
    s = fsin(ph) + (fsin(ph << 1) >> 1) + ((fsin(ph * 3u) * t3) >> 15) + ((fsin(ph << 2) * t4) >> 15) + (fsin(ph2) >> 3);
    lp += (noise() - lp) >> 2;
    y = ((s * 3) >> 4) + ((lp * (e1 >> 18)) >> 15);
    OUT(y);
  }
  v->env = env, v->e1 = e1, v->ph = ph, v->ph2 = ph2, v->s[0] = lp;
  if (!tgt && env < (1 << 16)) {
    v->state = 0;
  }
}

static void r_monks(voice_t *v, int32_t *bus, uint32_t n) {
  static const int16_t VOW[5][2] = {{300, 870}, {450, 800}, {700, 1150}, {500, 1700}, {300, 2200}}; /* OO OH AH EH EE */
  const track_t *T = &song.trk[v->track];
  int vi = T->tone >> 5, vf = T->tone & 31;
  int32_t f1 = fcoef(VOW[vi][0] + (((VOW[vi + 1][0] - VOW[vi][0]) * vf) >> 5));
  int32_t f2 = fcoef(VOW[vi][1] + (((VOW[vi + 1][1] - VOW[vi][1]) * vf) >> 5));
  int32_t env = v->env, tgt = v->state == 1 ? FULL : 0, g = v->gain, k = v->k;
  uint32_t inc = v->inc, ph = v->ph, ph2 = v->ph2, ph3 = v->ph3, t = v->t;
  int32_t p0 = v->s[0], p1 = v->s[1], l1 = v->s[2], b1 = v->s[3], l2 = v->s[4], b2 = v->s[5];
  for (uint32_t i = 0; i < n; i++) {
    int32_t x, y;
    uint32_t dv;
    env = slew(env, tgt, tgt ? 24 : 25 + (T->length >> 5));
    ph3 += 500000u;
    dv = (uint32_t)vibrato(inc, ph3, t);
    x = (dpw(ph, &p0, k) + dpw(ph2, &p1, k)) >> 4;
    x += noise() >> 8;
    ph += inc + dv;
    ph2 += inc + dv + (inc >> 8);
    SVF(l1, b1, x, f1, 4000);
    SVF(l2, b2, x, f2, 4000);
    y = b1 + ((b2 * 3) >> 2);
    t++;
    OUT(y);
  }
  v->env = env, v->ph = ph, v->ph2 = ph2, v->ph3 = ph3, v->t = t;
  v->s[0] = p0, v->s[1] = p1, v->s[2] = l1, v->s[3] = b1, v->s[4] = l2, v->s[5] = b2;
  if (!tgt && env < (1 << 16)) {
    v->state = 0;
  }
}

static void r_bells(voice_t *v, int32_t *bus, uint32_t n) {
  const track_t *T = &song.trk[v->track];
  int32_t env = v->env, e1 = v->e1, g = v->gain, depth = 20 + (T->tone >> 2);
  int rd = 30 + (T->length >> 5);
  uint32_t inc = v->inc, ph = v->ph, ph2 = v->ph2, ph3 = v->ph3;
  for (uint32_t i = 0; i < n; i++) {
    int32_t m, y, mult;
    env = slew(env, 0, rd);
    e1 = slew(e1, 0, 25);
    mult = (((e1 >> 15) + 6000) * depth) >> 5;
    m = fsin(ph2);
    ph2 += inc * 3u + (inc >> 1);
    y = (fsin(ph + (uint32_t)(m * mult)) * 3) >> 4;
    y += (fsin(ph3 + (uint32_t)(m * (mult >> 1))) * (e1 >> 16)) >> 17;
    ph += inc;
    ph3 += inc * 2u + (inc >> 1) + (inc >> 2);
    OUT(y);
  }
  v->env = env, v->e1 = e1, v->ph = ph, v->ph2 = ph2, v->ph3 = ph3;
  if (env < (1 << 16)) {
    v->state = 0;
  }
}

/* a delay line of len frames at b, read frac (Q16) frames behind the newest */
static inline int32_t wg_read(const int16_t *b, uint32_t w, uint32_t len, uint32_t d) {
  uint32_t di = d >> 16, i0 = w + len - di, i1;
  int32_t y0, y1;
  i0 = i0 >= len ? i0 - len : i0;
  i1 = i0 ? i0 - 1u : len - 1u;
  y0 = b[i0], y1 = b[i1];
  return y0 + (((y1 - y0) * (int32_t)((d & 0xFFFFu) >> 2)) >> 14);
}

static void r_bowed(voice_t *v, int32_t *bus, uint32_t n, int gurdy) {
  const track_t *T = &song.trk[v->track];
  int16_t *nk = ks[v - vc], *br = nk + NECK;
  int32_t env = v->env, e1 = v->e1, tgt = v->state == 1 ? FULL : 0, g = v->gain;
  int32_t slope = 1150 - T->tone * 6, maxv = gurdy ? 3600 : 3000, z = v->s[0], low = v->s[2], band = v->s[3], pk = 0;
  int32_t f = fcoef(gurdy ? 700 + T->tone * 12 : 500 + T->tone * 10), dx1 = v->s[4], dcx = v->s[5];
  uint32_t P = (uint32_t)v->per, bl = ((P >> 16) * 33u) >> 8, dn, w = v->w, bi = v->kit, ph3 = v->ph3, t = v->t;
  int ra = gurdy ? 20 : 22, rr = 21 + (T->length >> 5);
  bl = bl < 2u ? 2u : bl > 250u ? 250u
                                : bl;
  dn = P - (bl << 16) - BOW_COMP;
  dn = dn < (2u << 16) ? (2u << 16) : dn > ((NECK - 2u) << 16) ? ((NECK - 2u) << 16)
                                                                 : dn;
  bi = bi >= bl ? 0 : bi;
  for (uint32_t i = 0; i < n; i++) {
    int32_t bo, no, sv, dv, a, nv, bv, y;
    uint32_t d = dn;
    env = slew(env, tgt, tgt ? ra : rr);
    e1 = slew(e1, 0, 24);
    ph3 += gurdy ? 487000u : 520000u;
    bv = ((env >> 15) * maxv) >> 15;
    if (gurdy) { /* the wheel: never quite round, and jerked at the start of the note */
      bv = (bv * (30000 + (fsin(ph3) >> 4) + (e1 >> 16))) >> 15;
    } else { /* the arm: vibrato, once the note has settled */
      int32_t depth = t < 7000u ? 0 : (int32_t)((t - 7000u) >> 6), m = ((fsin(ph3) >> 4) * (depth > 256 ? 256 : depth)) >> 8;
      d = (uint32_t)((int32_t)dn + (((int32_t)(dn >> 12) * m) >> 7));
    }
    bo = br[bi];
    no = wg_read(nk, w, NECK, d);
    z += ((bo - z) * 18000) >> 15; /* the string's losses at the bridge */
    bo = -((z * 31100) >> 15);
    sv = bo - no;
    dv = bv - sv;
    a = ((dv < 0 ? -dv : dv) * slope) >> 16;
    nv = (dv * BOWT[a > 255 ? 255 : a]) >> 15;
    nk[w] = (int16_t)sat16(bo + nv);
    w = w + 1u >= NECK ? 0 : w + 1u;
    br[bi] = (int16_t)sat16(nv - no);
    bi = bi + 1u >= bl ? 0 : bi + 1u;
    SVF(low, band, z, f, 13000); /* the body */
    y = low + band;
    if (gurdy) { /* the dog barks: the loose bridge rattles while the wheel jerks */
      int32_t bz = y * 6;
      bz = bz > 5000 ? 5000 : bz < -5000 ? -5000
                                         : bz;
      y += (bz * (e1 >> 16)) >> 14;
    }
    dcx = y - dx1 + ((dcx * 32600) >> 15); /* (the bow leans one way: no standing offset in the sound) */
    dx1 = y, y = dcx;
    pk |= y < 0 ? -y : y;
    t++;
    bus[i] += (y * g) >> 15;
  }
  v->env = env, v->e1 = e1, v->w = (uint16_t)w, v->kit = (uint8_t)bi, v->ph3 = ph3, v->t = t;
  v->s[0] = z, v->s[2] = low, v->s[3] = band, v->s[4] = dx1, v->s[5] = dcx;
  v->quiet = (!tgt && (pk < 40 || env < (1 << 14))) ? v->quiet + n : 0; /* let go and still, or only a murmur left */
  if (v->quiet > (pk < 40 ? 1500u : 12000u)) {
    v->state = 0;
  }
}

static void r_shawm(voice_t *v, int32_t *bus, uint32_t n) {
  const track_t *T = &song.trk[v->track];
  int16_t *d0 = ks[v - vc], *d1 = d0 + NECK;
  int32_t env = v->env, tgt = v->state == 1 ? FULL : 0, g = v->gain, prev = v->s[0], x1 = v->s[1], y1 = v->s[2], pk = 0;
  int32_t press = 9500 + T->tone * 28;
  uint32_t P = (uint32_t)v->per, total = P - REED_COMP, l1 = ((total >> 16) * 51u) >> 8, l0, w = v->w, i1 = v->kit;
  l1 = l1 < 2u ? 2u : l1 > 250u ? 250u
                                : l1;
  l0 = total - (l1 << 16);
  l0 = l0 < (2u << 16) ? (2u << 16) : l0 > ((NECK - 2u) << 16) ? ((NECK - 2u) << 16)
                                                                 : l0;
  i1 = i1 >= l1 ? 0 : i1;
  for (uint32_t i = 0; i < n; i++) {
    int32_t o0, fl, temp, last, pd, rt, bp, y;
    env = slew(env, tgt, tgt ? 17 : 20 + (T->length >> 5));
    bp = ((env >> 15) * press) >> 15;
    bp += (noise() * (bp >> 4)) >> 15; /* breath is never smooth */
    o0 = wg_read(d0, w, NECK, l0);
    fl = (o0 + prev) >> 1; /* the bell end lets the highs out */
    prev = o0;
    temp = -((fl * 31100 + 16384) >> 15);
    last = temp - d1[i1];
    pd = bp - last;
    pd = pd > 40000 ? 40000 : pd < -40000 ? -40000
                                          : pd;
    rt = 22938 + ((pd * 19661) >> 15); /* the reed: how far it stands open */
    rt = rt > 32767 ? 32767 : rt < -32767 ? -32767
                                          : rt;
    d1[i1] = (int16_t)sat16(temp);
    i1 = i1 + 1u >= l1 ? 0 : i1 + 1u;
    d0[w] = (int16_t)sat16(bp - ((pd * rt + 16384) >> 15) - temp);
    w = w + 1u >= NECK ? 0 : w + 1u;
    y = last - x1 + ((y1 * 32600) >> 15); /* (no standing pressure in the sound) */
    x1 = last, y1 = y;
    pk |= y < 0 ? -y : y;
    bus[i] += ((y + (y >> 2)) * g) >> 16;
  }
  v->env = env, v->w = (uint16_t)w, v->kit = (uint8_t)i1, v->s[0] = prev, v->s[1] = x1, v->s[2] = y1;
  v->quiet = (!tgt && (pk < 40 || env < (1 << 14))) ? v->quiet + n : 0;
  if (v->quiet > (pk < 40 ? 1500u : 12000u)) {
    v->state = 0;
  }
}

/* ---- shaken things (PhISEM): energy put in by the shake leaks away; while it lasts, a few of the many small
 * objects collide each moment, and every collision rings three resonances */
typedef struct {
  uint8_t kit, objs, sys; /* which kit sound; how many objects; the shake's decay (slew code) */
  uint16_t f[3], r[3];    /* the resonances, Hz, and how long they ring (Q15, below 32768) */
  uint8_t shift;          /* output level */
} shk_t;
static const shk_t SHK[3] = {
  {4, 32, 22, {2300, 5600, 8100}, {31457, 32440, 32440}, 0},  /* TAMBOUR */
  {5, 32, 25, {2500, 5300, 8300}, {32440, 32440, 32440}, 1},  /* JINGLES: sleigh bells */
  {19, 9, 24, {3300, 5900, 9000}, {32620, 32620, 32620}, 0},  /* COINS */
};
static inline const shk_t *shk(int kit) { return kit == 4 ? &SHK[0] : kit == 5 ? &SHK[1] : kit == 19 ? &SHK[2]
                                                                                                  : 0; }

static void r_shake(voice_t *v, const shk_t *S, int32_t *bus, uint32_t n) {
  int32_t a1[3], a2[3], g = v->gain >> 1, shake = v->e1, lvl = v->e2;
  for (int j = 0; j < 3; j++) { /* y = x + 2 r cos(w) y1 - r^2 y2, the coefficients in Q13 */
    int32_t c = fsin(hz_inc(S->f[j]) + 0x40000000u);
    a1[j] = ((S->r[j] * c) >> 15) >> 1;
    a2[j] = ((S->r[j] * S->r[j]) >> 15) >> 2;
  }
  for (uint32_t i = 0; i < n; i++) {
    int32_t x, out = 0;
    shake = slew(shake, 0, S->sys);
    if ((uint32_t)(noise() & 1023) < S->objs) {
      lvl += shake >> 4;
      lvl = lvl > FULL ? FULL : lvl;
    }
    lvl -= lvl >> 4;
    x = (noise() * (lvl >> 16)) >> 15;
    for (int j = 0; j < 3; j++) {
      int32_t y = x + ((a1[j] * v->s[2 * j]) >> 13) - ((a2[j] * v->s[2 * j + 1]) >> 13);
      y = y > 120000 ? 120000 : y < -120000 ? -120000
                                            : y;
      v->s[2 * j + 1] = v->s[2 * j];
      v->s[2 * j] = y;
      out += y;
    }
    out >>= S->shift;
    out = out > 60000 ? 60000 : out < -60000 ? -60000
                                             : out;
    bus[i] += (out * g) >> 14;
  }
  v->e1 = shake, v->e2 = lvl;
  if (shake < (1 << 15) && lvl < (1 << 15)) {
    v->state = 0;
  }
}

static inline int32_t mul20(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 20); }

/* a mode's step, 2 sin(pi f / fs) in Q20, from f as a phase step. Exact to a cent (fsin's parabola is 1 % flat
 * for small angles, which a mode would turn into a fifth of a semitone) */
static int32_t mode_step(uint32_t fi) {
  int32_t a = (int32_t)(((uint64_t)fi * 843314857u) >> 32); /* pi f / fs, Q28 */
  int32_t a2 = (int32_t)(((int64_t)a * a) >> 28);
  int32_t t3 = (int32_t)(((int64_t)a2 * a) >> 28) / 6;
  int32_t t5 = (int32_t)(((int64_t)t3 * a2) >> 28) / 20;
  int32_t t7 = (int32_t)(((int64_t)t5 * a2) >> 28) / 42;
  return (a - t3 + t5 - t7) >> 7;
}

static void r_modal(voice_t *v, int32_t *bus, uint32_t n, const mode_t *M, uint32_t inc, int dec, int thump, int lvl) {
  int32_t e[MODES], g = v->gain, e2 = v->e2, lp = v->nf, mx = 0;
  int k[MODES], half[MODES];
  for (int j = 0; j < MODES; j++) {
    uint32_t fi = ((inc >> 12) * M[j].ratio) << 2;
    int d = M[j].dec + dec;
    d = d < 12 ? 12 : d > 36 ? 36
                             : d;
    e[j] = (inc >> 12) * M[j].ratio > 0x18000000u ? 0 : mode_step(fi); /* (none above 16 kHz) */
    k[j] = d >> 1, half[j] = d & 1;
  }
  for (uint32_t i = 0; i < n; i++) {
    int32_t out = 0;
    for (int j = 0; j < MODES; j++) {
      int32_t x1 = v->s[2 * j], x2 = v->s[2 * j + 1];
      if (!e[j]) {
        continue;
      }
      x1 -= mul20(e[j], x2);
      x2 += mul20(e[j], x1);
      x1 -= half[j] ? (x1 >> k[j]) - (x1 >> (k[j] + 2)) : x1 >> k[j];
      x2 -= half[j] ? (x2 >> k[j]) - (x2 >> (k[j] + 2)) : x2 >> k[j];
      v->s[2 * j] = x1, v->s[2 * j + 1] = x2;
      out += x2;
    }
    out = ((out >> 12) * lvl) >> 6;
    if (thump) { /* the stick on the skin */
      e2 = slew(e2, 0, 17);
      lp += (noise() - lp) >> 3;
      out += (lp * (((e2 >> 15) * thump) >> 8)) >> 15;
    }
    out = out > 60000 ? 60000 : out < -60000 ? -60000
                                             : out;
    bus[i] += (out * (g >> 1)) >> 14;
  }
  for (int j = 0; j < MODES; j++) {
    int32_t a = v->s[2 * j] < 0 ? -v->s[2 * j] : v->s[2 * j], b = v->s[2 * j + 1] < 0 ? -v->s[2 * j + 1] : v->s[2 * j + 1];
    mx = e[j] && a + b > mx ? a + b : mx;
  }
  v->e2 = e2, v->nf = lp;
  if (mx < (1 << 17)) {
    v->state = 0;
  }
}

/* one cycle of the voice's source at ph: the folds open for six tenths of it (a raised cosine of air), then shut.
 * What is heard is how fast the flow changes, so the difference from the last frame, scaled by the period (k) */
static inline int32_t glottis(uint32_t ph, int32_t *prev, int32_t k, int32_t *open) {
  uint32_t p = ph >> 16;
  int32_t gl = p < 39322u ? (32767 - fsin(p * 109227u + 0x40000000u)) >> 1 : 0, d = gl - *prev;
  *prev = gl;
  *open = gl;
  return (d * (k >> 4)) >> 6;
}

static const int16_t VOWEL[5][3] = {{300, 870, 2240}, {570, 840, 2410}, {730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}}; /* OO OH AH EH EE */

static void r_cantor(voice_t *v, int32_t *bus, uint32_t n) {
  const track_t *T = &song.trk[v->track];
  int vi = T->tone >> 5, vf = T->tone & 31;
  int32_t f[3], env = v->env, tgt = v->state == 1 ? FULL : 0, g = v->gain, jit = v->s[7], prev = v->s[6];
  uint32_t inc = v->inc, ph = v->ph, ph3 = v->ph3, t = v->t;
  for (int j = 0; j < 3; j++) {
    f[j] = fcoef(VOWEL[vi][j] + (((VOWEL[vi + 1][j] - VOWEL[vi][j]) * vf) >> 5));
  }
  for (uint32_t i = 0; i < n; i++) {
    int32_t x, y, open;
    env = slew(env, tgt, tgt ? 22 : 24 + (T->length >> 5));
    ph3 += 540000u;
    jit += (noise() - jit) >> 10; /* no throat holds a pitch still */
    ph += inc + (uint32_t)(vibrato(inc, ph3, t) * 2) + (uint32_t)(((int32_t)(inc >> 15) * (jit >> 4)) >> 4);
    x = glottis(ph, &prev, v->k, &open) >> 2;
    x += (noise() * (open >> 6)) >> 15; /* breath, while the folds are open */
    SVF(v->s[0], v->s[1], x, f[0], 3500);
    SVF(v->s[2], v->s[3], x, f[1], 3800);
    SVF(v->s[4], v->s[5], x, f[2], 4500);
    y = (v->s[1] + ((v->s[3] * 3) >> 2) + (v->s[5] >> 1)) * 3;
    t++;
    OUT(y);
  }
  v->env = env, v->ph = ph, v->ph3 = ph3, v->t = t, v->s[6] = prev, v->s[7] = jit;
  if (!tgt && env < (1 << 16)) {
    v->state = 0;
  }
}

/* HUZZAH: three of them shout "hey": the pitch jumps and sags, the vowel closes from EH towards EE */
static void r_huzzah(voice_t *v, int32_t *bus, uint32_t n) {
  static const uint32_t BASE[3] = {150u * 97391u, 181u * 97391u, 209u * 97391u};
  int32_t g = v->gain, env = v->env;
  uint32_t t = v->t;
  for (uint32_t i = 0; i < n; i++) {
    int32_t up = t < 3500u ? (int32_t)t : 3500, down = t > 3500u ? (int32_t)(t - 3500u) : 0;
    int32_t bend = 256 + (up * 70) / 3500 - (down > 22000 ? 90 : (down * 90) / 22000); /* Q8: up a third, down a fourth */
    int32_t glide = t > 12000u ? 256 : (int32_t)((t * 256u) / 12000u), x = 0, open = 0, o, y;
    int32_t f1 = fcoef(620 - ((230 * glide) >> 8)), f2 = fcoef(1650 + ((500 * glide) >> 8));
    env = slew(env, t < 9000u ? FULL : 0, t < 9000u ? 16 : 25);
    for (int j = 0; j < 3; j++) {
      uint32_t *ph = j == 0 ? &v->ph : j == 1 ? &v->ph2
                                              : &v->ph3;
      *ph += (BASE[j] >> 8) * (uint32_t)bend;
      x += glottis(*ph, &v->s[6 + j], 16000 - 2400 * j, &o) >> 3;
      open += o;
    }
    x += (noise() * ((open >> 7) + (t < 1800u ? 2500 : 0))) >> 15; /* the H, and the breath */
    SVF(v->s[0], v->s[1], x, f1, 5000);
    SVF(v->s[2], v->s[3], x, f2, 5000);
    y = (v->s[1] + v->s[3]) * 2;
    y = y > 60000 ? 60000 : y < -60000 ? -60000
                                       : y;
    y = (y * (env >> 15)) >> 15;
    bus[i] += (y * (g >> 1)) >> 14;
    t++;
  }
  v->env = env, v->t = t;
  if (t > 9000u && env < (1 << 16)) {
    v->state = 0;
  }
}

static void r_psalt(voice_t *v, int32_t *bus, uint32_t n) {
  const track_t *T = &song.trk[v->track];
  const smp_t *S = &PSALT[v->kit];
  int32_t env = v->env, g = v->gain, lp = v->s[0], a = 3000 + T->tone * 230;
  int rd = (v->state == 1 ? 28 : 22) + (T->length >> 3);
  uint32_t ph = v->ph, inc = v->inc, end = ((uint32_t)S->n - 1u) << 16;
  for (uint32_t i = 0; i < n; i++) {
    if (ph >= end) {
      env = 0;
      break;
    }
    env = slew(env, 0, rd);
    lp += (((smp_at(S, ph) - lp) >> 1) * a) >> 14;
    ph += inc;
    OUT(lp >> 1);
  }
  v->env = env, v->ph = ph, v->s[0] = lp;
  if (env < (1 << 16)) {
    v->state = 0;
  }
}

static void r_kit_smp(voice_t *v, const ksmp_t *X, int32_t *bus, uint32_t n) {
  const kit_t *K = &KIT[v->kit];
  int32_t g = v->gain >> 1;
  for (uint32_t i = 0; i < n; i++) {
    const smp_t *S = v->s[2] ? &X->b : &X->a;
    int32_t y = 0;
    if (v->gapc && --v->gapc == 0) { /* the next hoof */
      v->ph = 0;
      v->s[2] ^= 1;
      S = v->s[2] ? &X->b : &X->a;
      if (--v->flam) {
        v->gapc = K->gap * 44u;
      }
    }
    if (v->ph < ((uint32_t)S->n - 1u) << 16) {
      y = (smp_at(S, v->ph) * 3) >> 2;
      v->ph += v->s[2] ? X->incb : X->inc;
    } else if (!v->flam && !v->gapc) {
      v->state = 0;
      return;
    }
    if (K->am) {
      v->ph3 += K->am * 97391u;
      y = (y * (20000 + ((fsin(v->ph3) * 3) >> 3))) >> 15;
    }
    bus[i] += (y * g) >> 14;
  }
}

static void r_kit(voice_t *v, int32_t *bus, uint32_t n) {
  const kit_t *K = &KIT[v->kit];
  int32_t g = v->gain, env = v->env, e1 = v->e1, e2 = v->e2, e3 = v->e3, low = v->s[0], band = v->s[1];
  int psh = K->ps >> 1, nsh = K->ns >> 1;
  if (ksmp(v->kit)) {
    r_kit_smp(v, ksmp(v->kit), bus, n);
    return;
  }
  if (shk(v->kit)) {
    r_shake(v, shk(v->kit), bus, n);
    return;
  }
  if (kmod(v->kit)) {
    const kmod_t *X = kmod(v->kit);
    r_modal(v, bus, n, X->m, hz_inc(X->hz), X->dec, X->thump, X->lvl);
    return;
  }
  if (v->kit == 17) {
    r_huzzah(v, bus, n);
    return;
  }
  for (uint32_t i = 0; i < n; i++) {
    int32_t y = 0;
    if (v->gapc && --v->gapc == 0) {
      kit_trig(v, K);
      e1 = e2 = e3 = FULL;
      if (--v->flam) {
        v->gapc = K->gap * 44u;
      }
    }
    if (K->tl) {
      int32_t t;
      e1 = slew(e1, 0, K->td);
      v->inc = (uint32_t)((int32_t)v->inc + (((int32_t)v->inc_t - (int32_t)v->inc) >> psh));
      if (K->wave == 0) {
        t = fsin(v->ph);
      } else if (K->wave == 1) {
        t = (int32_t)v->ph < 0 ? -20000 : 20000;
      } else {
        int32_t m = fsin(v->ph2);
        e3 = slew(e3, 0, K->fd);
        v->ph2 += (v->inc >> 2) * K->fm;
        t = fsin(v->ph + (uint32_t)(m * (((e3 >> 15) * K->fi) >> 7)));
      }
      v->ph += v->inc;
      y = (t * (((e1 >> 15) * K->tl) >> 8)) >> 15;
    }
    if (K->nl) {
      int32_t nz = noise(), nn;
      e2 = slew(e2, 0, K->nd);
      v->nf += (v->nf_t - v->nf) >> nsh;
      if (K->nm == 2) {
        int32_t a = (v->nf >> 8) * 4;
        low += ((nz - low) * (a > 26000 ? 26000 : a)) >> 15;
        nn = nz - low;
      } else {
        int32_t f = fcoef(v->nf >> 8), x = nz >> 2;
        SVF(low, band, x, f, (int32_t)K->nq << 7);
        nn = K->nm ? band : low;
      }
      y += (nn * (((e2 >> 15) * K->nl) >> 8)) >> (K->nm == 2 ? 15 : 14);
    }
    if (K->am) {
      v->ph3 += K->am * 97391u;
      y = (y * (20000 + ((fsin(v->ph3) * 3) >> 3))) >> 15;
    }
    if (K->att) {
      env = slew(env, FULL, K->att);
      y = (y * (env >> 15)) >> 15;
    }
    y = y > 60000 ? 60000 : y < -60000 ? -60000
                                       : y;
    bus[i] += (y * (g >> 1)) >> 14;
  }
  v->env = env, v->e1 = e1, v->e2 = e2, v->e3 = e3, v->s[0] = low, v->s[1] = band;
  if (!v->flam && !v->gapc && (!K->tl || e1 < (1 << 17)) && (!K->nl || e2 < (1 << 17))) {
    v->state = 0;
  }
}

/* ---- the drone: the tonic, its fifth and its octave on one wheel, as long as LFO's light is on */
static struct {
  uint32_t ph[3], inc[3], lfo;
  int32_t p[3], k[3], lvl, low, band;
  uint8_t root;
} dr = {.root = 255};

static void r_drone(int32_t *bus, uint32_t n) {
  int32_t tgt = song.drone_on && eng_drone_live ? (int32_t)song.drone << 8 : 0, f = fcoef(900);
  if (!tgt && dr.lvl < 16) {
    dr.lvl = 0;
    return;
  }
  if (dr.root != song.root) {
    static const uint8_t ST[3] = {0, 7, 12};
    dr.root = song.root;
    for (int j = 0; j < 3; j++) {
      dr.inc[j] = note_inc(36 + (dr.root % 12) + ST[j]) + (j == 2 ? 9000u : 0u);
      dr.k[j] = period_q16(dr.inc[j]) >> 10;
    }
  }
  for (uint32_t i = 0; i < n; i++) {
    int32_t x, y;
    dr.lvl = slew(dr.lvl, tgt, 26);
    x = dpw(dr.ph[0], &dr.p[0], dr.k[0]) >> 2;
    x += (dpw(dr.ph[1], &dr.p[1], dr.k[1]) * 3) >> 4;
    x += dpw(dr.ph[2], &dr.p[2], dr.k[2]) >> 3;
    dr.ph[0] += dr.inc[0], dr.ph[1] += dr.inc[1], dr.ph[2] += dr.inc[2];
    dr.lfo += 440000u;
    SVF(dr.low, dr.band, x, f, 12000);
    y = ((dr.low + (dr.band >> 1)) * (27000 + (fsin(dr.lfo) >> 3))) >> 15;
    bus[i] += (y * dr.lvl) >> 15;
  }
}

/* ---- the click */
static struct {
  uint32_t ph, inc;
  int32_t env;
} ck;

void eng_click(int strong) {
  ck.inc = hz_inc(strong ? 1760u : 1175u);
  ck.env = FULL >> 2;
  ck.ph = 0;
}

/* ---- the effects: punch-ins, the valley's echo, the nave's reverb */
#define ECHO_N 16384u
#define LOOP_N 8192u
static const uint16_t CL[4] = {1116, 1188, 1277, 1356};
static const uint16_t AL[4] = {556, 441, 579, 464};
static int16_t echo_buf[ECHO_N] POOL, loop_buf[LOOP_N] POOL, comb[4][1400] POOL, apb[4][600] POOL;
static struct {
  uint32_t ew, lw, lstart, llen, lpos, gc, rc, quiet;
  int32_t lp1, lp2, hp, rh, elp, cf[4];
  uint16_t ci[4], ai[4];
  uint8_t st_on;
} fx;

void eng_step_mark(void) { fx.gc = 0; }

static inline int32_t allpass(int j, int32_t in) {
  int16_t *b = apb[j];
  int32_t bo = b[fx.ai[j]], o = bo - in;
  b[fx.ai[j]] = (int16_t)sat16(in + (bo >> 1));
  if (++fx.ai[j] >= AL[j]) {
    fx.ai[j] = 0;
  }
  return o;
}

static inline int32_t soft(int32_t v) { /* the loud bends before it breaks: 2:1 above two thirds, 8:1 near the top */
  int32_t a = v < 0 ? -v : v;
  if (a > 20000) {
    a = 20000 + ((a - 20000) >> 1);
  }
  if (a > 29000) {
    a = 29000 + ((a - 29000) >> 3);
  }
  a = a > 32700 ? 32700 : a;
  return v < 0 ? -a : a;
}

static void effects(const int32_t *bus, int32_t *out, uint32_t n) {
  uint32_t on = eng_fx, sl = eng_step_len, ed;
  int32_t send = (on & FX_VALLEY) ? 127 : song.valley, efb = (on & FX_VALLEY) ? 24000 : 14000;
  int32_t rs = (on & FX_NAVE) ? 127 : song.nave, rfb = (on & FX_NAVE) ? 31000 : 27600;
  int reverb;
  sl = sl < 600u ? 600u : sl;
  ed = 2u * sl < ECHO_N ? 2u * sl : sl < ECHO_N ? sl
                                                : ECHO_N - 1u;
  fx.quiet = rs ? 0 : fx.quiet + n;
  reverb = fx.quiet < 300000u; /* its tail is gone a few seconds after NAVE reaches 0: skip the work */
  for (uint32_t i = 0; i < n; i++) {
    int32_t x = (bus[i] * 5) >> 3, d, l = 0, r = 0;
    x = x > 65000 ? 65000 : x < -65000 ? -65000
                                       : x;
    if (on & FX_STAMMER) { /* the last step, again and again */
      if (!fx.st_on) {
        fx.st_on = 1;
        fx.llen = sl < LOOP_N - 1u ? sl : LOOP_N - 1u;
        fx.lstart = fx.lw - fx.llen;
        fx.lpos = 0;
      }
      x = loop_buf[(fx.lstart + fx.lpos) % LOOP_N];
      if (++fx.lpos >= fx.llen) {
        fx.lpos = 0;
      }
    } else {
      fx.st_on = 0;
      loop_buf[fx.lw++ % LOOP_N] = (int16_t)sat16(x);
    }
    if (on & FX_DUNGEON) { /* heard through a cellar door */
      fx.lp1 += (x - fx.lp1) >> 4;
      fx.lp2 += (fx.lp1 - fx.lp2) >> 4;
      x = fx.lp2 + (fx.lp2 >> 1);
    }
    if (on & FX_TIN) { /* through a helmet */
      fx.hp += (x - fx.hp) >> 3;
      x -= fx.hp;
    }
    if (on & FX_RUST) { /* coarse and few */
      if (++fx.rc >= 7u) {
        fx.rc = 0;
        fx.rh = x & ~0x7FF;
      }
      x = fx.rh;
    }
    if ((on & FX_FLAIL) && fx.gc > sl / 2u) { /* half of every step struck out */
      x >>= 5;
    }
    fx.gc++;
    d = echo_buf[(fx.ew - ed) % ECHO_N];
    fx.elp += (d - fx.elp) >> 1;
    echo_buf[fx.ew++ % ECHO_N] = (int16_t)sat16(((x * send) >> 7) + ((fx.elp * efb) >> 15));
    if (reverb) {
      int32_t in = ((x + d) * rs) >> 9, a[4];
      for (int c = 0; c < 4; c++) {
        int32_t y = comb[c][fx.ci[c]];
        fx.cf[c] += ((y - fx.cf[c]) * 20000) >> 15;
        comb[c][fx.ci[c]] = (int16_t)sat16(in + ((fx.cf[c] * rfb) >> 15));
        if (++fx.ci[c] >= CL[c]) {
          fx.ci[c] = 0;
        }
        a[c] = y;
      }
      l = allpass(1, allpass(0, a[0] + a[1] + a[2] + a[3]));
      r = allpass(3, allpass(2, a[0] - a[1] + a[2] - a[3]));
    }
    out[2u * i] += soft(x + d + l);
    out[2u * i + 1u] += soft(x + d + r);
  }
}

void eng_render(int32_t *out, uint32_t frames) {
  static int32_t bus[CHUNK];
  while (frames) {
    uint32_t n = frames > CHUNK ? CHUNK : frames;
    for (uint32_t i = 0; i < n; i++) {
      bus[i] = 0;
    }
    for (int j = 0; j < NV; j++) {
      voice_t *v = &vc[j];
      if (!v->state) {
        continue;
      }
      switch (v->inst) {
        case I_LUTE:
        case I_HARP:
          r_ks(v, bus, n, v->inst == I_HARP);
          break;
        case I_GURDY:
        case I_VIELLE:
          r_bowed(v, bus, n, v->inst == I_GURDY);
          break;
        case I_SHAWM:
          r_shawm(v, bus, n);
          break;
        case I_PIPES:
          r_reed(v, bus, n, 1);
          break;
        case I_FLUTE:
          r_flute(v, bus, n);
          break;
        case I_ORGAN:
          r_organ(v, bus, n);
          break;
        case I_MONKS:
          r_monks(v, bus, n);
          break;
        case I_CHIMES:
          r_bells(v, bus, n);
          break;
        case I_BELLS:
        case I_DULCI:
          r_modal(v, bus, n, v->inst == I_BELLS ? M_BELL : M_DULC, v->inc, (song.trk[v->track].length >> 4) - (v->inst == I_BELLS ? 4 : (v->state == 1 ? 3 : 6)), 0, 76);
          break;
        case I_CANTOR:
          r_cantor(v, bus, n);
          break;
        case I_PSALT:
          r_psalt(v, bus, n);
          break;
        default:
          r_kit(v, bus, n);
          break;
      }
    }
    r_drone(bus, n);
    if (ck.env > (1 << 14)) {
      for (uint32_t i = 0; i < n; i++) {
        ck.env = slew(ck.env, 0, 18);
        ck.ph += ck.inc;
        bus[i] += (fsin(ck.ph) * (ck.env >> 15)) >> 15;
      }
    }
    effects(bus, out, n);
    out += 2u * n;
    frames -= n;
  }
}

void eng_init(void) {
  for (int i = 0; i < 256; i++) { /* x = i / 64 + 0.75 in Q10; the table is x^-4 in Q15 */
    int32_t x = i * 16 + 768, x2 = (x * x) >> 10, x4 = (x2 * x2) >> 10, t = (32768 << 10) / x4;
    BOWT[i] = (int16_t)(t > 32767 ? 32767 : t);
  }
  for (int i = 0; i < NV; i++) {
    voice_clear(&vc[i]);
  }
}
