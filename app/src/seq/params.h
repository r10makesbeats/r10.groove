/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The parameter registry: every sound parameter a track has, addressed by a one-byte id. P-locks, LFO destinations,
 * MIDI CCs and the UI's knobs all name a parameter by its id, so the sequencer never needs to know what a parameter
 * does (docs/DESIGN.md § Parameters).
 *
 * The id space (128 ids, one byte; 7 bits in a p-lock):
 *   0..15    ENGINE     the track's engine (a table per engine id)
 *   16..23   FILTER     24..31 FILTER ENV     32..39 AMP ENV
 *   40..63   LFO 1..3   (8 each)
 *   64..79   INSERT 1, 2 (8 each: a table per FX id, the slot's type in its first)
 *   80..87   MIXER      LEVEL PAN DLY SEND REV SEND (+4 spare; the ids PID_VOL .. PID_SEND_B)
 *   88..111  TRACK      RATE GRIT PITCH FINE NOTE, PITCH ENV's AMOUNT ATTACK DECAY CURVE (93..96, 0.3.13:
 *                       voice/chain.h), STRUM's TIME MODE SHAPE HUMAN TAPER (97..101, 0.4.2: PID_STRUM); FOLLOW
 *                       and FIT (102, 103, 0.5.5: PID_FOLLOW); 104..109 spare for later per-track parameters; 110..111 (0.5.3) the words of LOCK's seed (PID_LSEED:
 *                       never registered, never locked; project_clamp keeps them)
 *   112..119 DRUM       a kit sound's model parameters 1-8 (a table per drum model)
 *   120..127 KIT        a kit sound's own LEVEL PAN DLY SEND REV SEND at 121..124; 120 and 125..127 are the model's
 *                       parameters 9-12 (0.4.0: pid_drum; the FX family's models register them). Until 0.4.0 id 120
 *                       was MODEL, never lockable: no lock moved, and MODEL is no parameter id any more (KP_MODEL)
 * Ids 0..111 are the track's (track_t.p), 112..127 a kit sound's (ksound_t, seq/project.h ks_get).
 *
 * A slice adds its parameters by registering a table for its group (and key: an engine, FX or drum-model id) at
 * boot: params_register(PG_FILTER, 0, FILTER_PARAMS, 6). Nothing else changes: the knobs show it, p-locks reach it.
 * Values are raw integers in a def's [min, max] (within PARAM_VMIN..PARAM_VMAX, what a lock stores); the def says
 * how to show them and how they map to a unit or physical value. Pure: no platform calls. */
#pragma once
#include <stdint.h>

#define PARAM_VMIN (-4096)            /* a p-lock keeps 13 bits of value (14 before 2026-12-01: the lane took a bit
                                       * for 12 tracks' 34 lanes); every registered range is far inside (test_params) */
#define PARAM_VMAX 4095

enum {
    PID_ENGINE = 0, PID_FILTER = 16, PID_FENV = 24, PID_AENV = 32, PID_LFO1 = 40, PID_LFO2 = 48, PID_LFO3 = 56,
    PID_INS1 = 64, PID_INS2 = 72, PID_MIX = 80, PID_TRACK = 88, PID_TRACK_COUNT = 112,
    PID_DRUM = 112, PID_KIT = 120, PID_COUNT = 128
};
enum { PID_VOL = PID_MIX, PID_PAN, PID_SEND_A, PID_SEND_B };
/* the TRACK group's NOTE (0.2.22, voice/chain.h CH_NOTE): a trig's note as a p-lock (seq.c moves the step's chord
 * so its lowest note is the lock's). Its base is the track's note (track_t.note, what a new step gets: project_base
 * reads and writes that, there is no second copy in track_t.p). Named here because the sequencer plays it */
enum { PID_NOTE = PID_TRACK + 4 };
/* the TRACK group's STRUM (0.4.2, voice/chain.h CH_ST_*; docs/DESIGN.md § Strum): a chord's notes one after another,
 * every engine and a MIDI track, live chords and step chords. Named here because the sequencer plays it (seq.c): it
 * gives each note its own start. All five 0 (what every project from before holds: the ids were spare): no strum.
 * TIME is the whole chord's spread in steps of 2 ms (0..125: 0..250 ms; a parameter's range is a byte) */
enum { PID_STRUM = PID_TRACK + 9 };
enum { ST_TIME, ST_MODE, ST_SHAPE, ST_HUMAN, ST_TAPER, ST_N };
/* LOCK's seed (0.5.3, docs/DESIGN.md § Sequencer; seq/project.h project_lock_seed): two words of the track's values
 * that are no parameter. Saved with the track's sound set (per pattern) */
enum { PID_LSEED = PID_TRACK + 22 };
/* FOLLOW and FIT (0.5.5, docs/DESIGN.md § Chord follow and the conductor; seq/follow.h): a melodic track plays in
 * another track's chords or its pattern's conductor. Named here because the sequencer plays them (seq.c). FOLLOW: 0
 * OFF (what every project from before holds: the ids were spare), 1..12 a track, FOL_COND the conductor; FIT: ROOT
 * (transpose), TONES (then to the nearest chord tone). Not lockable, not LFO destinations */
enum { PID_FOLLOW = PID_TRACK + 14, PID_FIT };
#define FOL_COND 13
enum { FIT_ROOT, FIT_TONES };
enum { STM_UP, STM_DOWN, STM_ALT, STM_RANDOM, STM_COUNT };   /* low note first; high first; a chord each way in turn;
                                                              * a new order each chord */
#define ST_TIME_MS 2                  /* TIME's unit, ms */
enum { KP_LEVEL = PID_KIT + 1, KP_PAN, KP_SEND_A, KP_SEND_B };
/* a kit sound's MODEL (0.4.0): a field of the sound, not a parameter (it was id 120, PF_NOLOCK). Past the registry's
 * 128 ids so no lock or LFO can name it; project_base, project_set_base, seq_value and params_def still answer it */
#define KP_MODEL 130u                 /* (128 and 129 are the note-on's questions: engines/engine.h ENGINE_Q_*) */
#define PID_KIT_N 16u                 /* a kit sound's ids: 112..127 */
#define PID_IS_KIT(id) ((id) >= PID_DRUM)
#define PID_DRUM_N 12u                /* a drum model's parameters at most: 1-8 every model's, 9-12 where it has them */
/* a drum model's parameter k (0..11) as an id: 112..119, then 120, 125, 126, 127 (LEVEL PAN and the sends kept their
 * ids between); and an id's k, -1: not a model's parameter */
static inline uint32_t pid_drum(uint32_t k)
{
    return k < 8u ? PID_DRUM + k : k == 8u ? (uint32_t)PID_KIT : (uint32_t)PID_KIT + k - 4u;
}
static inline int32_t pid_drum_k(uint32_t id)
{
    return id < PID_DRUM || id >= PID_COUNT ? -1 : id < PID_KIT ? (int32_t)(id - PID_DRUM)
           : id == PID_KIT ? 8 : id > KP_SEND_B ? (int32_t)(id - PID_KIT + 4u) : -1;
}

/* the groups, and what keys each one's table */
enum { PG_ENGINE, PG_FILTER, PG_FENV, PG_AENV, PG_LFO1, PG_LFO2, PG_LFO3, PG_INS1, PG_INS2, PG_MIX, PG_TRACK,
       PG_DRUM, PG_KIT, PG_COUNT };
enum { PK_NONE, PK_ENGINE, PK_FX, PK_DRUM };
#define PARAM_KEYS 56u                /* engine, FX and drum-model ids below this (53 drum models) */

enum { PF_INT, PF_PCT, PF_BIP, PF_PAN, PF_ENUM, PF_NOTE, PF_MS, PF_HZ, PF_ST, PF_ONOFF,
       PF_DEST,                       /* how it shows; PF_DEST: a parameter id (-1 OFF), the UI shows its name */
       PF_RATE,                       /* a rate knob: min..-1 a tempo division (labels[v - min], slow to fast), then
                                       * 0..max free Hz (lo..hi, exponential) */
       PF_VOWEL };                    /* a morph along A E I O U over min..max: shows the nearest letter */
/* a PF_INT with labels shows labels[0] at its minimum (GATE's SWING: TRACK, then 50..75) */
enum { PC_LIN, PC_EXP, PC_SQR };                     /* how params_phys maps it: lo..hi straight, exponential, x^2 */
#define PF_NOLOCK 1u                  /* flags: not lockable (a choice that would make no sense per step) */
#define PF_NOMOD 2u                   /* .. not an LFO destination (NOTE: PITCH is the one to modulate) */
#define PF_INKEY 4u                   /* .. a note: a knob's detent goes to the next note of the project's scale
                                       * (chromatic with SCALE OFF) */
#define PF_PLAIN 8u                   /* .. shown as a plain number, not its unit: a % (0..100), or -100..+100 for a
                                       * range under 0 (0.2.23: a widened drum knob plays past lo..hi at its ends,
                                       * so its Hz / ms / semitones would not be what plays) */

typedef struct {
    const char *name;                 /* at most 6 characters: the knob strip */
    int8_t min, max, def;             /* a byte each (0.3.4): every registered range is inside -128..127, and an
                                       * entry is 24 B, not 28. A table entry out of range does not build in the
                                       * tests (-Wconstant-conversion, -Werror) and warns in the device's build */
    uint8_t fmt, curve, cc, flags;    /* cc: the MIDI CC a MIDI track sends for a lock of it (0: none) */
    const char *const *labels;        /* PF_ENUM: max - min + 1 names */
    float lo, hi;                     /* params_phys: the physical range (PF_MS ms, PF_HZ Hz) */
} param_def_t;

typedef struct { uint8_t engine, drum, ins[2]; } param_sel_t;   /* the keys of a track's (or sound's) tables */

void params_reset(void);              /* forget every registration (boot, tests) */
/* register a table for a group: ids first .. first + n - 1 of the group; key: the engine / FX / drum id the table
 * belongs to (ignored by unkeyed groups). 0 = ok, -1 a bad group, key or count (more than the group holds) */
int params_register(uint32_t group, uint32_t key, const param_def_t *defs, uint32_t n);   /* (PG_DRUM: up to PID_DRUM_N) */
const param_def_t *params_def(const param_sel_t *sel, uint32_t id);   /* NULL: nothing registered there (KP_MODEL:
                                                                       * the MODEL list's definition) */
uint32_t params_group(uint32_t id);   /* PG_* of an id (a model's 9-12: PG_DRUM) */
uint32_t params_first(uint32_t group);
uint32_t params_size(uint32_t group);
int32_t params_clamp(const param_def_t *d, int32_t v);
int32_t params_step(const param_def_t *d, int32_t v, int32_t detents);   /* a knob turn (wide ranges go faster) */
float params_unit(const param_def_t *d, int32_t v);   /* 0..1 */
float params_phys(const param_def_t *d, int32_t v);   /* lo..hi by the curve */
float params_physf(const param_def_t *d, float v);    /* the same for a modulated (unrounded) value */
uint32_t params_cc_value(const param_def_t *d, int32_t v);   /* 0..127 */
void params_format(const param_def_t *d, int32_t v, char *out);   /* at most 7 characters + 0 */
/* small text helpers the UI shares (no libc) */
void params_int_text(int32_t v, char *out);
void params_note_text(int32_t note, char *out);
