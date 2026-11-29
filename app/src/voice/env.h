/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ADSR of the voice chain (amp and filter), run once per control tick (the chain ramps between ticks).
 *
 * Feel (docs/DESIGN.md § Per-track voice chain): every stage runs a straight time t 0..1 over its time and bends it
 * with a curve, so a stage always ends at its time (a voice ends cleanly, no endless exponential tail):
 *   bend(x, k) = x / (x + k (1 - x))     k = 1 straight, k > 1 drops fast then slow (the exponential feel)
 *   attack  from + (1 - from) (1 - bend(1 - t, ka))     ka < 1 a softer start, > 1 a snappy convex rise
 *   decay   s + (1 - s) bend(1 - t, kd)                  release  from * bend(1 - t, kd)
 * The curve knobs are -100..+100 (k = 2^(c / 20): 1/32..32); one division a tick, no exp / log. A gate off in any
 * stage releases from the level it has reached, so a short note never jumps. Pure, float only. */
#pragma once
#include <stdint.h>

enum { ENV_IDLE, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE };

typedef struct {
    float ra, rd, rr;                 /* stage rates: 1 / (time in frames) */
    float s;                          /* sustain 0..1 */
    float ka, kd;                     /* curves (bend k) of the attack, and of the decay and release */
} env_par_t;

typedef struct {
    float lvl, t, from;
    uint8_t stage, rsv[3];
} env_t;

float env_k(float curve);             /* a curve knob (-100..+100) to bend's k */
/* times in ms (clamped to 0.1 ms at least), sustain 0..1, curves -100..+100 */
void env_set(env_par_t *p, float a_ms, float d_ms, float s, float r_ms, float acurve, float dcurve);
void env_start(env_t *e);             /* attack from where it is (0 for a new voice: a retrigger does not jump) */
void env_release(env_t *e);           /* release from where it is (no-op once released or idle) */
float env_run(env_t *e, const env_par_t *p, float frames);   /* advance; the level after */
