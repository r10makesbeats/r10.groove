/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The GEN tools (EDIT's banks GEN 1-3, docs/DESIGN.md § Sequencer, GEN): edits that rewrite one lane's steps
 * 0..len-1 at once. Afterwards they are ordinary steps: nothing of them is stored, no format changed. Main loop only
 * (core_gen), never the render's. Pure: no platform calls.
 *
 * A trig a tool turns off keeps its step's data and locks, as a tapped-off step does; a trig a tool turns on gets
 * back what its step held (a step never used: a plain one, the track's note on a melodic lane). So EUCLID down and up
 * again, INVERT twice, a MUTATE's move: nothing is lost. Seeded tools hash (seed, step): the same seed, the same roll.
 * The new lane is made outside the render lock (cold main-loop code, built for size) and written back under it in one
 * copy (gen_put: with pattern_lock_move the only code the flash pass keeps at -O2 for the lock) */
#pragma once
#include <stdint.h>
#include "pattern.h"

/* the values (0.5.1: GEN 1 is one fill, TYPE's; 0.5.4: GEN 3 too has a TYPE): TYPE, then each fill type's amount and
 * ROTATE (EUCLID: HITS; EVERY: EVERY; RANDOM: DENSITY), RANDOM's SEED (MUTATE rolls with it too), GEN 2 MOVE's four,
 * MAP's X Y and a DENSITY a part (KICK SNARE HATS), BREAK's STYLE BUSY GHOST, GEN 3's TYPE; then (kept from visit to
 * visit) GEN 3 RANDOM's roll and RANGE, ACCENT, LOOP's LENGTH and CHANGE, LOOP's and LEARN's SEED. What each knob
 * shows is GEN_VIEW's. A tool is named by its value: GK_TYPE the fill of the TYPE on show, GK_ROLL GEN 3's TYPE's
 * notes */
enum { GK_TYPE, GK_HITS, GK_EROT, GK_EVERY, GK_VROT, GK_DENSITY, GK_RROT, GK_SEED, GK_SHIFT, GK_REVERSE, GK_INVERT,
       GK_MUTATE, GK_X, GK_Y, GK_MDENS, GK_STYLE = GK_MDENS + 3, GK_BUSY, GK_GHOST, GK_NTYPE, GK_ROLL, GK_RANGE,
       GK_ACCENT, GK_LENGTH, GK_CHANGE, GK_NSEED, GK_COUNT };
enum { GT_EUCLID, GT_EVERY, GT_RANDOM, GT_MAP, GT_BREAK, GT_COUNT };   /* GEN 1's TYPE */
enum { GN_RANDOM, GN_LOOP, GN_LEARN, GN_COUNT };                       /* GEN 3's TYPE */
enum { GP_KICK, GP_SNARE, GP_HATS, GP_COUNT };                         /* MAP's and BREAK's parts */
enum { GS_BOOM, GS_LAZY, GS_HALF, GS_BREAK, GS_SHUFFLE, GS_COUNT };    /* BREAK's STYLE */
#define GEN_EVERY_PLACES 6u           /* EVERY: 2 3 4 6 8 16 */
#define GEN_ACC_PLACES 16u            /* ACCENT: OFF, every 2 .. 16 (place k: every k + 1) */
#define GEN_NONE 0xFFu                /* GEN_VIEW: a blank knob */
/* what K2 K3 K4 show: GEN 1 by its TYPE (rows 0-4; MAP's K4 GK_MDENS: + the part), GEN 2 (row 5), GEN 3 by its TYPE
 * (rows 6-8) */
extern const uint8_t GEN_VIEW[GT_COUNT + 1u + GN_COUNT][3];
/* MAP's drum map (gen_map.c): 25 nodes (x * 5 + y), each KICK SNARE HATS x 32 32nds of a bar, weights 0..255 */
extern const uint8_t GEN_MAP[25][96];

typedef struct {
    uint8_t op;                       /* the tool: GK_TYPE (the fill) SHIFT REVERSE INVERT MUTATE ROLL ACCENT */
    /* the values: TYPE (GT_*), HITS (0..len), EUCLID's ROTATE, EVERY's place, EVERY's ROTATE (0..len-1), DENSITY
     * (0..100 %), RANDOM's ROTATE, SEED (RANDOM's and MUTATE's roll number), SHIFT's net steps (as int8), REVERSE's and INVERT's parity,
     * MUTATE's count (each a new roll), X Y (0..100), the parts' DENSITY (0..100 %), STYLE (GS_*), BUSY and GHOST
     * (0..100 %), GEN 3's TYPE (GN_*), RANDOM's roll number (the notes), RANGE (octaves, 1..4), ACCENT's place,
     * LENGTH (2..16), CHANGE (0..50 %), SEED (LOOP's and LEARN's) */
    uint8_t k[GK_COUNT];
    int8_t dir;                       /* SHIFT: +1 a step later, -1 earlier (wrapping inside len) */
    uint8_t base;                     /* NOTES from this note (> 127: the lane's lowest, else note; written back) */
    uint8_t note, scale, root;        /* the track's note (a new trig's), the project's SCALE and KEY */
    uint8_t part;                     /* MAP's and BREAK's part on this lane (GP_*) */
    uint8_t src_ok;                   /* 0: src is taken from the lane at the next run (the preview's base) */
    uint8_t src[GROOVE_MAX_STEPS];    /* LEARN's line: each step's lowest note, GROOVE_NOTE_NONE a rest */
} gen_t;

/* a lane as a tool leaves it: its 64 steps and notes, map where each step went (a move; else in place) */
typedef struct { step_t s[GROOVE_MAX_STEPS]; } gen_steps_t;
typedef struct { uint8_t n[GROOVE_MAX_STEPS][GROOVE_CHORD]; } gen_notes_t;
/* (a step lies on 4 bytes in a pattern, a chord on 2: copied a word or a half at a time, not byte by byte) */
typedef step_t gen_step4_t __attribute__((aligned(4)));
typedef struct { uint8_t n[GROOVE_CHORD]; } __attribute__((aligned(2))) gen_chord_t;
typedef struct {
    gen_steps_t st;
    gen_notes_t nt;
    int8_t map[GROOVE_MAX_STEPS];
} __attribute__((aligned(4))) gen_lane_t;

extern const uint8_t GEN_EVERY_N[GEN_EVERY_PLACES];
uint32_t gen_hash(uint32_t seed, uint32_t i);
/* g->op on lane's steps 0..len-1 into o, the pattern as it was (but a NOTE lock NOTES moves: one word). 1: o to put,
 * 2: o to put, LEARN had under 3 notes and played LOOP; 0: nothing */
uint32_t gen_run(pattern_t *p, uint32_t lane, uint32_t len, gen_t *g, gen_lane_t *o);
/* .. o into the pattern, the locks with their steps: under the lock hook, so the render never sees half a lane */
void gen_put(pattern_t *p, uint32_t lane, const gen_lane_t *o);
/* a drum's part for MAP and BREAK by its General MIDI note (engines/engine.h DRUM_GM_NOTE): rank << 2 | GP_* (a lower
 * rank first: a kick before a low kick, a snare before a clap before a rim, a closed hat before an open one, a shaker,
 * a ride), GEN_NONE: none (toms, congas, bells, effects) */
uint32_t gen_part(uint32_t gm);
