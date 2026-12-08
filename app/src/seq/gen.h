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

/* the values (0.5.1: GEN 1 is one fill, TYPE's): TYPE, then each type's amount and ROTATE (EUCLID: HITS; EVERY:
 * EVERY; RANDOM: DENSITY; GEN 1's K2 K3 are GK_HITS + 2 x TYPE, + 1), RANDOM's SEED (K4; MUTATE rolls with it too),
 * GEN 2 MOVE's four, GEN 3 NOTES' three. A tool is named by its value: GK_TYPE the fill of the TYPE on show, GK_ROLL
 * the notes */
enum { GK_TYPE, GK_HITS, GK_EROT, GK_EVERY, GK_VROT, GK_DENSITY, GK_RROT, GK_SEED, GK_SHIFT, GK_REVERSE, GK_INVERT,
       GK_MUTATE, GK_ROLL, GK_RANGE, GK_ACCENT, GK_COUNT };
enum { GT_EUCLID, GT_EVERY, GT_RANDOM, GT_COUNT };   /* TYPE */
#define GEN_EVERY_PLACES 6u           /* EVERY: 2 3 4 6 8 16 */
#define GEN_ACC_PLACES 16u            /* ACCENT: OFF, every 2 .. 16 (place k: every k + 1) */

typedef struct {
    uint8_t op;                       /* the tool: GK_TYPE (the fill) SHIFT REVERSE INVERT MUTATE ROLL ACCENT */
    /* the values: TYPE (GT_*), HITS (0..len), EUCLID's ROTATE, EVERY's place, EVERY's ROTATE (0..len-1), DENSITY
     * (0..100 %), RANDOM's ROTATE, SEED (RANDOM's and MUTATE's roll number), SHIFT's net steps (as int8), REVERSE's and INVERT's parity,
     * MUTATE's count (each a new roll), RANDOM's roll number (the notes), RANGE (octaves, 1..4), ACCENT's place */
    uint8_t k[GK_COUNT];
    int8_t dir;                       /* SHIFT: +1 a step later, -1 earlier (wrapping inside len) */
    uint8_t base;                     /* NOTES from this note (> 127: the lane's lowest, else note; written back) */
    uint8_t note, scale, root;        /* the track's note (a new trig's), the project's SCALE and KEY */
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
/* g->op on lane's steps 0..len-1 into o, the pattern as it was (but a NOTE lock NOTES moves: one word). 1: o to put */
uint32_t gen_run(pattern_t *p, uint32_t lane, uint32_t len, gen_t *g, gen_lane_t *o);
/* .. o into the pattern, the locks with their steps: under the lock hook, so the render never sees half a lane */
void gen_put(pattern_t *p, uint32_t lane, const gen_lane_t *o);
