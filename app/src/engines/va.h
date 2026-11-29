/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* VA: a two-oscillator virtual analog (docs/DESIGN.md § Engines). Each oscillator SAW, PULSE, TRI or SINE, and one
 * SHAPE knob that every wave answers: the pulse's width, a second saw slid against the first (thick at the middle of
 * its travel, an octave up at the ends), the triangle's skew toward a ramp, the sine's phase bend. Saw and pulse
 * are polyBLEP band-limited. OSC 2 has its own octave, semitone and fine detune, and can be hard-synced to OSC 1
 * (the restart's step band-limited too). A sub square one or two octaves under OSC 1, and white noise. The filter,
 * envelopes and velocity are the voice chain's (voice/pool.h). Parameters: VA_* (engine ids 0..12); every
 * continuous one ramps to its new value over the control tick (va_control), so locks and LFOs do not zipper.
 * Prior art: the ANALOG engine of Felucca-Engines (MIT), redone in float for this chain. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { VA_WAVE1, VA_WAVE2, VA_MIX, VA_DETUNE, VA_OCT2, VA_SEMI2, VA_SHAPE, VA_SUB, VA_NOISE, VA_SYNC, VA_SUBOCT,
       VA_OCT, VA_FINE, VA_NPARAMS };
enum { VA_SAW, VA_PULSE, VA_TRI, VA_SINE, VA_WAVES };

typedef struct {
    float p1, p2, ps;                 /* phases: OSC 1, OSC 2, the sub */
    float i1, i2, t1, t2;             /* increments now, and their targets */
    float sh, tsh;                    /* SHAPE 0.05..0.95 */
    float g1, g2, gs, gn;             /* OSC 1, OSC 2, sub, noise gains */
    float tg1, tg2, tgs, tgn;
    float pend;                       /* sync: the step residual left for OSC 2's next sample */
    uint32_t rng;
    uint8_t w1, w2, sync, subo;
    uint8_t note, acc, rsv[2];
} va_t;

extern const engine_ops_t VA_OPS;
extern const param_def_t VA_PARAMS[VA_NPARAMS];
void va_register(void);
void va_control(void *voice, const engine_note_t *n);   /* engine_control */
