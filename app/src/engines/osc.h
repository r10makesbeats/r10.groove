/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Band-limited oscillator pieces shared by the synth engines: polyBLEP (a two-sample polynomial step residual, after
 * Valimaki and Huovilainen) for the saw's and the pulse's steps, a note-to-increment helper, and a small noise
 * generator. Phases are in cycles (0..1), increments in cycles a frame. Static inline: the render's loops. */
#pragma once
#include <stdint.h>
#include "fastmath.h"
#include "../groove.h"

/* the residual of a unit-height step at phase 0 (a falling saw edge's: subtract it), dt the increment */
static inline float osc_blep(float t, float dt, float inv)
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

static inline float osc_wrap(float t) { return t >= 1.0f ? t - 1.0f : t; }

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

static inline float osc_sin(float ph)          /* a phase in cycles, any value */
{
    float x = (ph - fm_floorf(ph)) * (float)OSC_SINE_N, f;
    uint32_t i = (uint32_t)x;
    i = i < OSC_SINE_N ? i : OSC_SINE_N - 1u;
    f = x - (float)i;
    return OSC_SINE[i] + f * (OSC_SINE[i + 1u] - OSC_SINE[i]);
}

static inline float osc_noise(uint32_t *s)
{
    *s = *s * 1664525u + 1013904223u;
    return (float)(int32_t)*s * (1.0f / 2147483648.0f);
}
