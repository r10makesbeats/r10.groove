/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The FX modules' shared small DSP (internal to app/src/fx): soft clips, one-poles, noise, the 16- and 12-bit line
 * storage, and the kernels two placements share (the compressor and the 3-band EQ: an insert type and the master's
 * fixed ones). Float only, fastmath for every function. */
#pragma once
#include <stdint.h>
#include "fastmath.h"
#include "../groove.h"

#define FXU_DN 1e-18f                 /* added at recursive filters' inputs: a state never decays into denormals */
#define FXU_Q16 8192.0f               /* 16-bit lines hold +-4 full scale (12 dB headroom) */
#define FXU_Q12 1024.0f               /* 12-bit lines: +-2 (6 dB headroom) */

/* a soft clip without a division: the cubic x - 4/27 x^3 to +-1.5 (unity slope at 0, flat at +-1 from there on);
 * |soft(x)| <= min(|x|, 1) */
static inline __attribute__((always_inline)) float fxu_soft(float x)
{
    x = fm_clampf(x, -1.5f, 1.5f);
    return x - 0.14814815f * x * x * x;
}

/* fxu_soft's antiderivative (0 at 0, even): x^2 / 2 - x^4 / 27 to |x| = 1.5, then |x| - 0.5625 */
static inline __attribute__((always_inline)) float fxu_soft_F(float x)
{
    float a = fm_fabsf(x), a2;
    if (a >= 1.5f)
        return a - 0.5625f;
    a2 = a * a;
    return a2 * (0.5f - 0.037037037f * a2);
}

/* fxu_soft anti-aliased (first-order antiderivative anti-aliasing): the curve's mean between the last input u0 and
 * this one u1, half a sample late. Both inside the cubic: its mean in closed form, (s / 2)(1 - 2 (u0^2 + u1^2) / 27)
 * with s = u0 + u1 (no divide); both past the same knee: +-1; across a knee (a few samples a cycle, out of line):
 * (F(u1) - F(u0)) / (u1 - u0), a step under 1e-3 the curve at the midpoint. A hard-driven input then folds far less
 * of its harmonics back under Nyquist (no inharmonic, metallic partials) */
static __attribute__((noinline)) float fxu_soft_knee(float u0, float u1)
{
    float d = u1 - u0;
    if (fm_fabsf(d) < 1e-3f)
        return fxu_soft(0.5f * (u0 + u1));
    return (fxu_soft_F(u1) - fxu_soft_F(u0)) / d;
}
static inline __attribute__((always_inline)) float fxu_soft_adaa(float u0, float u1)
{
    if (fm_fabsf(u0) < 1.5f && fm_fabsf(u1) < 1.5f)
        return (u0 + u1) * (0.5f - 0.037037037f * (u0 * u0 + u1 * u1));
    if (u0 >= 1.5f && u1 >= 1.5f)
        return 1.0f;
    if (u0 <= -1.5f && u1 <= -1.5f)
        return -1.0f;
    return fxu_soft_knee(u0, u1);
}

static inline uint32_t fxu_rng(uint32_t *s)
{
    *s = *s * 1664525u + 1013904223u;
    return *s;
}
static inline float fxu_noise(uint32_t *s) { return (float)(int32_t)fxu_rng(s) * (1.0f / 2147483648.0f); }
static inline float fxu_uni(uint32_t *s) { return (float)(fxu_rng(s) >> 8) * (1.0f / 16777216.0f); }

/* the one-pole coefficient for a cutoff hz at rate sr (y += c (x - y)) */
static inline float fxu_lpc(float hz, float sr)
{
    float c = 1.0f - fm_expf(-FM_TWO_PI * hz / sr);
    return fm_clampf(c, 1e-5f, 1.0f);
}
/* a time constant in ms at rate sr */
static inline float fxu_tc(float ms, float sr)
{
    float n = ms * 0.001f * sr;
    return n < 1.0f ? 1.0f : 1.0f - fm_expf(-1.0f / n);
}

static inline int16_t fxu_to16(float x)
{
    float v = fm_clampf(x * FXU_Q16, -32767.0f, 32767.0f);
    return (int16_t)(int32_t)v;       /* toward zero: a decaying loop ends in exact silence */
}
static inline float fxu_from16(int16_t v) { return (float)v * (1.0f / FXU_Q16); }

/* 12-bit samples, two in three bytes (lines that hold time, not detail) */
static inline void fxu_put12(uint8_t *b, uint32_t i, float x)
{
    float v = fm_clampf(x * FXU_Q12, -2047.0f, 2047.0f);
    uint32_t q = (uint32_t)(int32_t)v & 0xFFFu;
    uint8_t *p = b + (i >> 1) * 3u;
    if (i & 1u) {
        p[1] = (uint8_t)((p[1] & 0x0Fu) | (q & 0xFu) << 4);
        p[2] = (uint8_t)(q >> 4);
    } else {
        p[0] = (uint8_t)q;
        p[1] = (uint8_t)((p[1] & 0xF0u) | q >> 8);
    }
}
static inline float fxu_get12(const uint8_t *b, uint32_t i)
{
    const uint8_t *p = b + (i >> 1) * 3u;
    int32_t q = (i & 1u) ? (int32_t)(p[1] >> 4 | (uint32_t)p[2] << 4) : (int32_t)(p[0] | (uint32_t)(p[1] & 0xFu) << 8);
    if (q & 0x800)
        q -= 0x1000;
    return (float)q * (1.0f / FXU_Q12);
}

/* bend(x, k): the chain's curve, x / (x + k (1 - x)) (k 1: straight) */
static inline float fxu_bend(float x, float k) { return x / (x + k * (1.0f - x) + 1e-12f); }

/* a stereo frame of 12-bit samples in three bytes (no read-modify-write) */
static inline void fxu_put12x2(uint8_t *b, uint32_t i, float l, float r)
{
    uint32_t a = (uint32_t)(int32_t)fm_clampf(l * FXU_Q12, -2047.0f, 2047.0f) & 0xFFFu;
    uint32_t c = (uint32_t)(int32_t)fm_clampf(r * FXU_Q12, -2047.0f, 2047.0f) & 0xFFFu;
    uint8_t *p = b + 3u * i;
    p[0] = (uint8_t)a;
    p[1] = (uint8_t)(a >> 8 | (c & 0xFu) << 4);
    p[2] = (uint8_t)(c >> 4);
}
GRV_INLINE void fxu_get12x2(const uint8_t *b, uint32_t i, float *l, float *r)
{
    const uint8_t *p = b + 3u * i;
    int32_t a = (int32_t)(p[0] | (uint32_t)(p[1] & 0xFu) << 8), c = (int32_t)(p[1] >> 4 | (uint32_t)p[2] << 4);
    a -= (a & 0x800) << 1;
    c -= (c & 0x800) << 1;
    *l = (float)a * (1.0f / FXU_Q12);
    *r = (float)c * (1.0f / FXU_Q12);
}

/* ---- the compressor kernel (insert COMP, the master's glue COMP) ---------------------------------------------- */
typedef struct {
    float thr, slope, knee;           /* threshold dB, 1 - 1 / ratio, the soft knee's width dB */
    float ka, kr, ka2, kr2;           /* attack / release coefficients (per 4 frames); PUNCH's slow pair */
    float makeup, mix;                /* linear; 0..1 */
    float gs, gs2, ms, g;             /* gain reduction dB (fast, slow), the RMS detector, the last gain */
    uint32_t mode, blk;               /* blk: frames a detector step */
} fxk_comp_t;
void fxk_comp_set(fxk_comp_t *c, float thr_db, float ratio, float att_ms, float rel_ms, float makeup_db, float mix,
                  uint32_t mode);
void fxk_comp_reset(fxk_comp_t *c);
void fxk_comp_run(fxk_comp_t *c, float *l, float *r, uint32_t n);
void fxk_comp_run1(fxk_comp_t *c, float *x, uint32_t n);   /* mono */

/* ---- the 3-band EQ kernel: low shelf, peak, high shelf (biquads, stereo) --------------------------------------- */
typedef struct { float b0, b1, b2, a1, a2; } fxk_bq_t;
typedef struct {
    fxk_bq_t q[3];
    float z[3][2][2];                 /* [band][channel][state] (transposed direct form II) */
    uint8_t on[3];
} fxk_eq_t;
void fxk_eq_set(fxk_eq_t *e, float low_db, float lf, float mid_db, float mf, float mq, float high_db, float hf);
void fxk_eq_reset(fxk_eq_t *e);
void fxk_eq_run(fxk_eq_t *e, float *l, float *r, uint32_t n);
void fxk_eq_run1(fxk_eq_t *e, float *x, uint32_t n);   /* mono */
