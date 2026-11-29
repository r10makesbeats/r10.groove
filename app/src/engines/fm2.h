/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* FM2: two-operator FM (docs/DESIGN.md § Engines), for basses, bells and keys. A modulator (SINE, HALF: a
 * half-wave sine, ABS: a full-wave rectified sine) at its ratio (coarse 0.5..16 plus FINE 0..0.99) phase-modulates a
 * sine carrier at its own ratio. The index is INDEX plus ENV AMT times the engine's own index envelope (ATK, DEC,
 * SUS; a note-off decays it at DEC), scaled by velocity (VEL) and key (KEY: less index up the keyboard, like a real
 * tine or bell). FEEDBK feeds the modulator back into itself (the mean of its last two outputs: the classic way to
 * keep it from chirping), from sine toward a bright saw. The index is held under what would fold past Nyquist (the
 * sidebands at fc + (I + 1) fm stay under 19 kHz), so high notes do not alias into noise. Every continuous parameter
 * ramps over the control tick (fm2_control). The amp envelope, filter and velocity level are the voice chain's. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"
#include "../voice/env.h"

enum { FM2_CRATIO, FM2_MRATIO, FM2_MFINE, FM2_INDEX, FM2_ENVAMT, FM2_EATK, FM2_EDEC, FM2_ESUS, FM2_FEEDBK,
       FM2_MWAVE, FM2_OCT, FM2_FINE, FM2_VEL, FM2_KEY, FM2_NPARAMS };
enum { FM2_SINE, FM2_HALF, FM2_ABS, FM2_WAVES };

typedef struct {
    float pc, pm;                     /* carrier, modulator phases */
    float ic, im, tic, tim;           /* increments now, targets */
    float idx, tidx;                  /* the index (in cycles of carrier phase), target */
    float fb, tfb;                    /* feedback, target */
    float y1, y2;                     /* the modulator's last two outputs */
    float lvl;
    env_t ie;                         /* the index envelope */
    env_par_t iep;                    /* its times, mapped from ier (only when they move: two exps) */
    float ier[3];
    uint8_t mw, note, vel, gate;
    uint8_t acc, rsv[3];
} fm2_t;

extern const engine_ops_t FM2_OPS;
extern const param_def_t FM2_PARAMS[FM2_NPARAMS];
void fm2_register(void);
void fm2_control(void *voice, const engine_note_t *n);   /* engine_control */
