/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Small DSP pieces the KIT and BASS engines share: a noise source, decay and one-pole coefficients, a constant-peak
 * bandpass biquad, an arctangent (fastmath.h has none). All static inline, float only, no libm, no state of their
 * own. Coefficient helpers are for note-on (they call fm_expf / fm_cosf); the per-sample helpers are a few flops.
 * Every coefficient helper takes the voice's rate sr (engine_note_t.sr: engines/engine.h), so a lowered voice keeps
 * its times and corners; dsp_kpow / dsp_c1 move a constant made for 44.1 kHz to a voice's rate. */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "fastmath.h"

/* white noise in [-1, 1): a 32-bit LCG (one multiply-add; the top bits are good enough for audio noise) */
static inline float dsp_noise(uint32_t *r)
{
    *r = *r * 1664525u + 1013904223u;
    return (float)(int32_t)*r * (1.0f / 2147483648.0f);
}

/* a uniform number in [0, 1) */
static inline float dsp_rand01(uint32_t *r)
{
    *r = *r * 1664525u + 1013904223u;
    return (float)(*r >> 8) * (1.0f / 16777216.0f);
}

/* the per-sample multiplier of an exponential decay that falls 60 dB in ms milliseconds */
static inline float dsp_t60(float ms, float sr)
{
    if (ms < 0.05f)
        ms = 0.05f;
    return fm_expf(-6.9077553f / (ms * 0.001f * sr));
}

/* the per-sample multiplier of an exponential with time constant ms (1/e in ms) */
static inline float dsp_tau(float ms, float sr)
{
    if (ms < 0.02f)
        ms = 0.02f;
    return fm_expf(-1.0f / (ms * 0.001f * sr));
}

/* a one-pole low-pass coefficient (s += c * (x - s)) for a cutoff in Hz */
static inline float dsp_lp1(float hz, float sr)
{
    hz = fm_clampf(hz, 1.0f, 0.45f * sr);
    return 1.0f - fm_expf(-FM_TWO_PI * hz / sr);
}

/* a per-sample multiplier k made for 44.1 kHz, at the rate GROOVE_SR / 2^sh: k^(2^sh) (the same time) */
static inline float dsp_kpow(float k, uint32_t sh)
{
    while (sh--)
        k *= k;
    return k;
}

/* a one-pole coefficient c (s += c (x - s)) made for 44.1 kHz, at GROOVE_SR / 2^sh: the same corner */
static inline float dsp_c1(float c, uint32_t sh) { return sh ? 1.0f - dsp_kpow(1.0f - c, sh) : c; }

/* a bandpass biquad with a constant 0 dB peak (b1 = 0, b2 = -b0), transposed direct form II: 3 coefficients, 2
 * states. Stable for every fc below Nyquist and every q > 0. */
typedef struct { float b0, a1, a2, s1, s2; } dsp_bp_t;

static inline void dsp_bp_set(dsp_bp_t *f, float hz, float q, float sr)
{
    float w = FM_TWO_PI * fm_clampf(hz, 20.0f, 0.46f * sr) / sr;
    float al = fm_sinf(w) / (2.0f * fm_maxf(q, 0.3f)), n = 1.0f / (1.0f + al);
    f->b0 = al * n;
    f->a1 = -2.0f * fm_cosf(w) * n;
    f->a2 = (1.0f - al) * n;
}

static inline float dsp_bp(dsp_bp_t *f, float x)
{
    float y = f->b0 * x + f->s1;
    f->s1 = f->s2 - f->a1 * y;
    f->s2 = -f->b0 * x - f->a2 * y;
    return y;
}

static inline void dsp_bp_flush(dsp_bp_t *f)
{
    f->s1 = fm_flush(f->s1);
    f->s2 = fm_flush(f->s2);
}

/* the gain that keeps white noise through a bandpass of centre hz and quality q at about the same loudness
 * (1 / sqrt of the bandwidth's share of the spectrum), capped so a very narrow band cannot run away */
static inline float dsp_bp_noise_gain(float hz, float q, float sr)
{
    float share = FM_PI * fm_maxf(hz, 20.0f) / (fm_maxf(q, 0.3f) * sr);
    return fm_minf(fm_rsqrtf(fm_maxf(share, 1e-4f)), 6.0f);
}

/* a cheap sine of a phase in [0, 1) turns: a parabola refined once (abs error about 1e-3, harmonics near -60 dB),
 * a third of fm_sin_turns' cost; for drum modes, not for anything held and exposed */
static inline float dsp_sin01(float ph)
{
    float x = ph >= 0.5f ? ph - 1.0f : ph, y;  /* [-0.5, 0.5) */
    y = 8.0f * x - 16.0f * x * fm_fabsf(x);
    return 0.225f * (y * fm_fabsf(y) - y) + y;
}

/* atan(x), abs error about 1e-5: an odd polynomial on [-1, 1] and atan(x) = pi/2 - atan(1/x) beyond */
static inline float dsp_atanf(float x)
{
    float a = fm_fabsf(x), z, z2, p;
    int inv = a > 1.0f;
    z = inv ? 1.0f / a : a;
    z2 = z * z;
    p = 0.0208351f;
    p = p * z2 - 0.0851330f;
    p = p * z2 + 0.1801410f;
    p = p * z2 - 0.3302995f;
    p = p * z2 + 0.9998660f;
    p *= z;
    if (inv)
        p = 1.57079633f - p;
    return x < 0.0f ? -p : p;
}
