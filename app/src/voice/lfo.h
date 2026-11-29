/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* A track LFO (3 per track, docs/DESIGN.md § Per-track voice chain), run once per control tick. Its output is
 * -1..+1; the pool scales it by DEPTH and adds it on top of the destination's live value (base or lock) without
 * writing to it. Shapes: sine, triangle, saw (a rising ramp), square, S&H (a new random value each cycle) and smooth
 * random (successive random values joined by a smoothstep). Modes: FREE runs on (a synced FREE LFO restarts at its
 * PHASE when the transport starts, so it sits on the bar), RETRIG restarts at PHASE on every note of the track,
 * ONE SHOT restarts on a note, runs one cycle and holds its end value. Pure, float only. */
#pragma once
#include <stdint.h>

enum { LFO_SINE, LFO_TRI, LFO_SAW, LFO_SQUARE, LFO_SH, LFO_SMOOTH, LFO_SHAPES };
enum { LFO_FREE, LFO_RETRIG, LFO_ONESHOT, LFO_MODES };
#define LFO_SYNCS 15u                 /* the SYNC choices: FREE (Hz), then 8 bars .. 1/64 */
extern const char *const LFO_SHAPE_NAMES[LFO_SHAPES];
extern const char *const LFO_MODE_NAMES[LFO_MODES];
extern const char *const LFO_SYNC_NAMES[LFO_SYNCS];
extern const float LFO_SYNC_STEPS[LFO_SYNCS];   /* a cycle in 16th steps (0: FREE) */

typedef struct {
    float ph;                         /* 0..1 */
    float r0, r1;                     /* S&H / smooth random: the last and the next value */
    float out;
    uint32_t rng;
    uint8_t done, rsv[3];
} lfo_t;

void lfo_init(lfo_t *l, uint32_t seed);
void lfo_restart(lfo_t *l, float phase);   /* phase 0..1 */
/* the value at the current phase, then the phase moves by inc (cycles); ONE SHOT stops after one cycle */
float lfo_run(lfo_t *l, uint32_t shape, uint32_t mode, float inc);
float lfo_shape(uint32_t shape, float ph, float r0, float r1);   /* (tests) */
