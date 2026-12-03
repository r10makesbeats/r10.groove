/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Band-limited oscillator pieces shared by the synth engines: polyBLEP (a two-sample polynomial step residual, after
 * Valimaki and Huovilainen) for the saw's and the pulse's steps, a note-to-increment helper, and a small noise
 * generator. Phases are in cycles (0..1), increments in cycles a frame. Static inline: the render's loops. */
#pragma once
#include <stdint.h>
#include "fastmath.h"
#include "../groove.h"
#include "../seq/params.h"

/* the residual of a unit-height step at phase 0 (a falling saw edge's: subtract it), dt the increment */
GRV_INLINE float osc_blep(float t, float dt, float inv)
{
    if (t < dt) {
        float x = t * inv;
        return x + x - x * x - 1.0f;
    }
    if (t > 1.0f - dt) {
        float x = (t - 1.0f) * inv;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}

GRV_INLINE float osc_wrap(float t) { return t >= 1.0f ? t - 1.0f : t; }

/* cycles a frame for a pitch in semitones (MIDI note numbers, fractional) at sample period dt (engine_note_t.dt),
 * held below 0.45 (Nyquist) */
static inline float osc_inc(float note, float dt)
{
    return fm_minf(440.0f * fm_exp2f((note - 69.0f) * (1.0f / 12.0f)) * dt, 0.45f);
}

/* a sine table (in RAM: filled once at boot by osc_init, from fm_sin_turns) read with linear interpolation: error
 * under 5e-6 (-106 dB), a third of the polynomial's cost in a loop that chains it (FM) */
#define OSC_SINE_N 1024u
extern float OSC_SINE[OSC_SINE_N + 1u];
void osc_init(void);

GRV_INLINE float osc_sin(float ph)          /* a phase in cycles, any value */
{
    float x = (ph - fm_floorf(ph)) * (float)OSC_SINE_N, f;
    uint32_t i = (uint32_t)x;
    i = i < OSC_SINE_N ? i : OSC_SINE_N - 1u;
    f = x - (float)i;
    return OSC_SINE[i] + f * (OSC_SINE[i + 1u] - OSC_SINE[i]);
}

GRV_INLINE float osc_noise(uint32_t *s)
{
    *s = *s * 1664525u + 1013904223u;
    return (float)(int32_t)*s * (1.0f / 2147483648.0f);
}

/* A widened knob (2026-12-02: r10 found many knobs too subtle). The knob's place u (0..1 over its raw range) is moved
 * away from its default's ud by k e^3 / s^2 (e = u - ud, s the room on that side): at the default exactly u itself (the
 * default sounds as it did, to the bit), near it nearly so, and each end k times its room further out (klo below the
 * default, khi above; 0: that side as it was). The physical value then follows the def's curve past lo..hi (PC_EXP
 * keeps multiplying, PC_LIN keeps adding). The engine's own mapping, not the registry's: the screen shows the raw
 * knob as before. Flash code: a control hook's or a note-on's, never a render loop's */
float osc_wide(const param_def_t *d, float v, float klo, float khi);

/* the same stretch on a place u (0..1) with its default at ud: for a 0..1 knob whose physical value is its place (a
 * PF_PCT over 0..1: ud is the default's value, e.g. 0.4f for 40 %, exact) */
static inline float osc_wide_u(float u, float ud, float klo, float khi)
{
    float e = u - ud, sd = e < 0.0f ? ud : 1.0f - ud, k = e < 0.0f ? klo : khi;
    return sd > 0.0f ? u + k * e * e * e / (sd * sd) : u;
}
