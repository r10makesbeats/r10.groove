/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The voice chain's state-variable filter: the trapezoidal (zero-delay feedback) SVF, low-pass, band-pass and
 * high-pass taps of one structure. Stable for any cutoff below Nyquist and any damping k > 0, also while both
 * move every sample; the chain keeps k >= SVF_KMIN, so the top resonance rings hard but never self-oscillates or
 * runs away. Drive-free: no saturation anywhere (dirt is the FX's job). The coefficients are set per control tick
 * and stepped linearly per sample across it (svf_coef / the chain's ramp), so a moving cutoff has no zipper.
 * Pure, float only, static inline (the render's inner loop). */
#pragma once
#include "fastmath.h"
#include "../groove.h"

enum { SVF_LP, SVF_BP, SVF_HP, SVF_TYPES };
#define SVF_KMIN 0.06f                /* Q about 17 at the top of RESO */
#define SVF_FMIN 16.0f
#define SVF_FMAX (0.45f * GROOVE_SR)  /* (at a voice's lower rate: 0.45 of its rate, svf_coef_sr) */

typedef struct { float ic1, ic2; } svf_t;
typedef struct { float a1, a2, a3, k; } svf_coef_t;

/* hz: the cutoff (clamped to SVF_FMIN .. 0.45 sr), k: the damping (2: no resonance .. SVF_KMIN), at the rate sr
 * (dt = 1 / sr: a voice's, engines/engine.h) */
static inline void svf_coef_sr(svf_coef_t *c, float hz, float k, float sr, float dt)
{
    float g = fm_tanf(FM_PI * fm_clampf(hz, SVF_FMIN, 0.45f * sr) * dt);
    k = fm_clampf(k, SVF_KMIN, 2.0f);
    c->k = k;
    c->a1 = 1.0f / (1.0f + g * (g + k));
    c->a2 = g * c->a1;
    c->a3 = g * c->a2;
}

/* the same at the full rate (the FX) */
static inline void svf_coef(svf_coef_t *c, float hz, float k)
{
    float g = fm_tanf(FM_PI * fm_clampf(hz, SVF_FMIN, SVF_FMAX) * (1.0f / GROOVE_SR));
    k = fm_clampf(k, SVF_KMIN, 2.0f);
    c->k = k;
    c->a1 = 1.0f / (1.0f + g * (g + k));
    c->a2 = g * c->a1;
    c->a3 = g * c->a2;
}

/* one sample through the filter; type: SVF_* */
static inline float svf_tick(svf_t *f, const svf_coef_t *c, float x, uint32_t type)
{
    float v3 = x - f->ic2;
    float v1 = c->a1 * f->ic1 + c->a2 * v3;
    float v2 = f->ic2 + c->a2 * f->ic1 + c->a3 * v3;
    f->ic1 = 2.0f * v1 - f->ic1;
    f->ic2 = 2.0f * v2 - f->ic2;
    return type == SVF_LP ? v2 : type == SVF_BP ? v1 : x - c->k * v1 - v2;
}
