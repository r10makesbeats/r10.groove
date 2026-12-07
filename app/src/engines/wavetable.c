/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The WAVETABLE engine (wavetable.h). Per sample, for each unison oscillator: its phase, WARP's phase map, two
 * linearly interpolated reads (the frame under POS and the next) and their crossfade; the sub's sine. Per call (at
 * most a control tick): the live values ease toward the hook's targets (POS and WARP ramped per sample across the
 * call, the pitches by increments), the mip level for the fastest oscillator. */
#include "wavetable.h"
#include "osc.h"
#include "dsp_kit.h"
#include "../ram_math.h"   /* (after every header: this unit has RAM code) */

#define WT_UNI 3u
#define WT_OUT (0.45f / 32768.0f)

static const char *const TABLES[WT_TABLES] = {"BASIC", "PWM", "FORMNT", "VOCAL", "ORGAN", "HARMS",
                                              "ODDS", "DIGI", "FM", "SYNC", "WARM", "GLASS"};
static const char *const WMODES[WT_WMODES] = {"BEND", "SYNC", "MIRROR"};

const param_def_t WAVETABLE_PARAMS[WT_NPARAMS] = {
    {"TABLE", 0, WT_TABLES - 1, 0, PF_ENUM, PC_LIN, 0, 0, TABLES, 0.0f, 0.0f},
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
    {"POS", 0, 100, 0, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},          /* the frame */
    {"WARP", 0, 100, 0, PF_PCT, PC_LIN, 71, 0, 0, 0.0f, 1.0f},
    {"W MODE", 0, WT_WMODES - 1, WT_BEND, PF_ENUM, PC_LIN, 0, 0, WMODES, 0.0f, 0.0f},
    {"UNISON", 1, 3, 1, PF_INT, PC_LIN, 0, 0, 0, 1.0f, 3.0f},
    {"DETUNE", 0, 100, 25, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},       /* +-6 cents at 25 %, +-80 at 100 % */
    {"SUB", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},           /* a sine an octave under */
};

static const float UNI_DET[WT_UNI][WT_UNI] = {{0.0f, 0.0f, 0.0f}, {0.5f, -0.5f, 0.0f}, {0.0f, 1.0f, -1.0f}};

typedef struct {
    float ph[WT_UNI], inc[WT_UNI], sph;
    float pos, tpos, warp, twarp, det, tdet, sub, tsub;
    float note;                       /* the pitch (semitones) */
    uint8_t live, gate, table, mode, uni, lvl, rsh, rsv;
} wt_t;

typedef char grv_wt_fits[sizeof(wt_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

void wavetable_register(void) { params_register(PG_ENGINE, ENG_WAVETABLE, WAVETABLE_PARAMS, WT_NPARAMS); }

static float fraw(const engine_note_t *n, uint32_t id)
{
    return n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
}
static float fpar(const engine_note_t *n, uint32_t id) { return params_physf(&WAVETABLE_PARAMS[id], fraw(n, id)); }
static int32_t epar(const engine_note_t *n, uint32_t id)
{
    return params_clamp(&WAVETABLE_PARAMS[id], n->get(n->ctx, PID_ENGINE + id));
}

GRV_INLINE uint32_t level_of(float inc, float bw)   /* (inline: wt_render is RAM code) */
{
    float h = 0.48f / fm_maxf(inc * bw, 1e-6f);   /* the harmonics that fit under 0.48 of the rate */
    uint32_t l = 0;
    while (l + 1u < WT_LEVELS && (float)(WT_HMAX >> l) > h)
        l++;
    return l;
}
uint32_t wavetable_level(float inc, float bw) { return level_of(inc, bw); }

static void targets(wt_t *v, const engine_note_t *n)
{
    v->tpos = fm_clampf(fpar(n, WT_POS), 0.0f, 1.0f);
    v->twarp = fm_clampf(fpar(n, WT_WARP), 0.0f, 1.0f);
    v->tdet = osc_wide(&WAVETABLE_PARAMS[WT_DETUNE], fraw(n, WT_DETUNE), 0.0f, 3.0f);   /* (widened: osc.h) */
    v->tsub = fpar(n, WT_SUB);
}

/* the pitch in semitones: note + OCT octaves folded into C0 .. C9, the track's tuning on top (engine.h) */
static float wt_note(const engine_note_t *n)
{
    float p = (float)n->note + 12.0f * (float)epar(n, WT_OCT);
    while (p > 120.0f)
        p -= 12.0f;
    while (p < 12.0f)
        p += 12.0f;
    return p + n->pitch;
}

static void wt_on(void *vv, const engine_note_t *n)
{
    wt_t *v = (wt_t *)vv;
    float p = wt_note(n);
    uint32_t j, r = 0x9E3779B9u ^ ((uint32_t)n->note * 2246822519u);
    v->note = p;
    v->rsh = (uint8_t)n->rsh;
    v->table = (uint8_t)epar(n, WT_TABLE);
    v->mode = (uint8_t)epar(n, WT_WMODE);
    v->uni = (uint8_t)epar(n, WT_UNISON);
    targets(v, n);
    v->pos = v->tpos;
    v->warp = v->twarp;
    v->det = v->tdet;
    v->sub = v->tsub;
    for (j = 0; j < WT_UNI; j++) {
        v->ph[j] = j ? dsp_rand01(&r) : 0.0f;
        v->inc[j] = osc_inc(p + 0.25f * v->det * UNI_DET[v->uni - 1u][j], n->dt);
    }
    v->sph = 0.0f;
    v->lvl = (uint8_t)wavetable_level(v->inc[0] * 1.02f, 1.0f);
    v->gate = 1;
    v->live = 1;
}

static void wt_off(void *vv) { ((wt_t *)vv)->gate = 0; }

void wavetable_control(void *vv, const engine_note_t *n)
{
    wt_t *v = (wt_t *)vv;
    if (v->live) {
        v->note = wt_note(n);         /* (the track's tuning: the next call's increments; the mip level follows) */
        targets(v, n);
    }
}

/* a crossfaded pair of reads: frames A and B (frame fr of the way from A to B; each with its guard sample before
 * index 0 and two after L - 1), at phase p of a level L long: the four samples crossfaded, then a Catmull-Rom cubic */
GRV_INLINE float rd2(const int16_t *A, const int16_t *B, float fr, float p, float Lf, uint32_t Lm)
{
    float x = p * Lf, f, p0, p1, p2, p3;
    uint32_t i = (uint32_t)x;
    const int16_t *a, *b;
    i = i < Lm ? i : Lm - 1u;
    f = x - (float)i;
    a = A + i;
    b = B + i;
    p0 = (float)a[-1] + fr * (float)(b[-1] - a[-1]);
    p1 = (float)a[0] + fr * (float)(b[0] - a[0]);
    p2 = (float)a[1] + fr * (float)(b[1] - a[1]);
    p3 = (float)a[2] + fr * (float)(b[2] - a[2]);
    return p1 + 0.5f * f * (p2 - p0 + f * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + f * (3.0f * (p1 - p2) + p3 - p0)));
}

/* rd2 with fr exactly 0 or 1 (POS on a frame: its ends, the default): the one frame's samples, which are what the
 * crossfade gives there to the bit (an int16 step times 0 or 1 added to an int16: exact) */
GRV_INLINE float rd1(const int16_t *A, float p, float Lf, uint32_t Lm)
{
    float x = p * Lf, f, p0, p1, p2, p3;
    uint32_t i = (uint32_t)x;
    const int16_t *a;
    i = i < Lm ? i : Lm - 1u;
    f = x - (float)i;
    a = A + i;
    p0 = (float)a[-1];
    p1 = (float)a[0];
    p2 = (float)a[1];
    p3 = (float)a[2];
    return p1 + 0.5f * f * (p2 - p0 + f * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + f * (3.0f * (p1 - p2) + p3 - p0)));
}

/* the call's constant-frame loops (wt_render): one frame read (one) or the pair */
GRV_INLINE void wt_still(float *acc, const int16_t *A, const int16_t *B, float fr, float Lf, uint32_t L, uint32_t n,
                         float *pp, float *pin, float d, float w0, const int mir, const int one)
{
    float p = *pp, in = *pin;
    uint32_t i;
    if (mir) {
        for (i = 0; i < n; i++) {
            float a, m = p < 0.5f ? 2.0f * p : 2.0f - 2.0f * p;
            a = one ? rd1(A, p, Lf, L) : rd2(A, B, fr, p, Lf, L);
            acc[i] += a + w0 * ((one ? rd1(A, m, Lf, L) : rd2(A, B, fr, m, Lf, L)) - a);
            p = osc_wrap(p + in);
            in += d;
        }
    } else {
        for (i = 0; i < n; i++) {
            acc[i] += one ? rd1(A, p, Lf, L) : rd2(A, B, fr, p, Lf, L);
            p = osc_wrap(p + in);
            in += d;
        }
    }
    *pp = p;
    *pin = in;
}

/* the warp's phase maps: BEND squeezes the first half of the cycle into kb (a phase bend, continuous); SYNC reads
 * r cycles in one (windowed at the reset: no step); MIRROR plays it forward then back */
GRV_INLINE float bend(float p, float kb, float m1, float m2) { return p < kb ? p * m1 : 0.5f + (p - kb) * m2; }

/* the frame pair under POS (f: frames, fractional) and the fraction between them */
#define WT_FRAME(f)                                                                                                \
    uint32_t fi = (uint32_t)(f);                                                                                   \
    const int16_t *A, *B;                                                                                          \
    float fr;                                                                                                      \
    fi = fi < WT_FRAMES - 1u ? fi : WT_FRAMES - 2u;                                                                \
    fr = (f) - (float)fi;                                                                                          \
    A = base + fi * S;                                                                                             \
    B = A + S

/* the unison's increments this call (flash code: fm_exp2f; wt_render, RAM code, calls it once a call through a
 * pointer: fm1.toml ram_code_allow) */
static __attribute__((noinline)) void wt_incs(const wt_t *v, uint32_t nu, float dt, float *t)
{
    uint32_t j;
    for (j = 0; j < nu; j++)
        t[j] = osc_inc(v->note + 0.25f * v->det * UNI_DET[nu - 1u][j], dt);
}

GRV_RAM static int wt_render(void *vv, float *out, uint32_t n)   /* (RAM code: groove.h GRV_RAM) */
{
    wt_t *v = (wt_t *)vv;
    float dt = ENGINE_DT[v->rsh], fn, inc[WT_UNI], dinc[WT_UNI], ph[WT_UNI], mx = 0.0f, bw, w0, w1, dw, fp, dfp;
    float sub, dsub, sph, g, Lf, m1a, m2a, dm1, dm2, acc[GROOVE_CTL], tg[WT_UNI];
    const int16_t *base;
    uint32_t i, j, nu, L, S, need, top;
    if (!v->live || !n)
        return v->live;
    fn = 1.0f / (float)n;
    nu = v->uni;
    w0 = v->warp;
    fp = v->pos * (float)(WT_FRAMES - 1u);
    sub = v->sub;
    v->pos += 0.35f * (v->tpos - v->pos);
    v->warp += 0.35f * (v->twarp - v->warp);
    v->det += 0.35f * (v->tdet - v->det);
    v->sub += 0.35f * (v->tsub - v->sub);
    w1 = v->warp;
    dw = (w1 - w0) * fn;
    GRV_FAR(wt_incs)(v, nu, dt, tg);
    for (j = 0; j < nu; j++) {
        float t = tg[j];
        inc[j] = v->inc[j];
        dinc[j] = (t - inc[j]) * fn;
        ph[j] = v->ph[j];
        mx = fm_maxf(mx, fm_maxf(t, inc[j]));
    }
    /* the warp's bandwidth (its worst over the call), the level that holds it */
    {
        float w = fm_maxf(w0, w1);
        bw = v->mode == WT_BEND   ? 0.5f / (0.5f - 0.35f * w)
             : v->mode == WT_SYNC ? (1.0f + 3.0f * w) * (w > 0.0f ? 1.3f : 1.0f)
                                  : (w > 0.0f ? 2.0f : 1.0f);
    }
    need = level_of(mx, bw);
    if (need > v->lvl || level_of(mx * 1.2f, bw) < v->lvl)   /* down at once, up with a margin */
        v->lvl = (uint8_t)need;
    top = WT_TOP[v->table];
    base = WT_DATA + WT_OFF[v->table][v->lvl > top ? v->lvl : top] + 1u;   /* (past the guard sample) */
    L = 4u * (WT_HMAX >> (v->lvl > top ? v->lvl : top));
    S = L + WT_GUARD;
    Lf = (float)L;
    dfp = (v->pos * (float)(WT_FRAMES - 1u) - fp) * fn;
    g = WT_OUT / (1.0f + 0.45f * (float)(nu - 1u));   /* (three in phase stay under full scale) */
    dsub = (v->sub - sub) * fn;
    m1a = 0.5f / (0.5f - 0.35f * w0);
    m2a = 0.5f / (0.5f + 0.35f * w0);
    dm1 = (0.5f / (0.5f - 0.35f * w1) - m1a) * fn;
    dm2 = (0.5f / (0.5f + 0.35f * w1) - m2a) * fn;
    sph = v->sph;
    for (i = 0; i < n; i++)
        acc[i] = 0.0f;
    /* one oscillator at a time over the call (its phase and increment stay in registers), the mode's loop each */
    for (j = 0; j < nu; j++) {
        float p = ph[j], in = inc[j], d = dinc[j], f = fp;
        if (dfp == 0.0f && dw == 0.0f && w1 == w0 && dm1 == 0.0f && dm2 == 0.0f && v->mode != WT_SYNC) {
            /* POS and the warp still over the call (a held note: the usual call): the frame pair and the warp are the
             * call's constants, out of the loop (a step of 0 added changes nothing: the same frames) */
            WT_FRAME(f);
            if (v->mode == WT_BEND && w0 > 0.0f) {
                float kb = 0.5f - 0.35f * w0;
                for (i = 0; i < n; i++) {
                    acc[i] += rd2(A, B, fr, bend(p, kb, m1a, m2a), Lf, L);
                    p = osc_wrap(p + in);
                    in += d;
                }
            } else {                  /* (the plain read, or MIRROR's two: one frame's when POS sits on one, 0.4.4) */
                int mir = v->mode != WT_BEND && w0 > 0.0f;
                if (fr == 0.0f || fr == 1.0f) {
                    const int16_t *C = fr == 0.0f ? A : B;
                    if (mir)
                        wt_still(acc, C, C, fr, Lf, L, n, &p, &in, d, w0, 1, 1);
                    else
                        wt_still(acc, C, C, fr, Lf, L, n, &p, &in, d, w0, 0, 1);
                } else if (mir) {
                    wt_still(acc, A, B, fr, Lf, L, n, &p, &in, d, w0, 1, 0);
                } else {
                    wt_still(acc, A, B, fr, Lf, L, n, &p, &in, d, w0, 0, 0);
                }
            }
        } else if (v->mode == WT_BEND && w0 <= 0.0f && w1 <= 0.0f) {
            for (i = 0; i < n; i++) {
                WT_FRAME(f);
                acc[i] += rd2(A, B, fr, p, Lf, L);
                p = osc_wrap(p + in);
                in += d;
                f += dfp;
            }
        } else if (v->mode == WT_BEND) {
            for (i = 0; i < n; i++) {
                float w = w0 + dw * (float)i;
                WT_FRAME(f);
                acc[i] += rd2(A, B, fr, bend(p, 0.5f - 0.35f * w, m1a + dm1 * (float)i, m2a + dm2 * (float)i), Lf, L);
                p = osc_wrap(p + in);
                in += d;
                f += dfp;
            }
        } else if (v->mode == WT_SYNC) {
            for (i = 0; i < n; i++) {
                float w = w0 + dw * (float)i, q = p * (1.0f + 3.0f * w), e = 4.0f * p * (1.0f - p);
                WT_FRAME(f);
                q -= fm_floorf(q);
                /* windowed at the reset, flat there (no kink): the window's depth comes in with the warp */
                acc[i] += (1.0f - fm_minf(3.0f * w, 1.0f) * (1.0f - e * e)) * rd2(A, B, fr, q, Lf, L);
                p = osc_wrap(p + in);
                in += d;
                f += dfp;
            }
        } else {
            for (i = 0; i < n; i++) {
                float w = w0 + dw * (float)i, a, m = p < 0.5f ? 2.0f * p : 2.0f - 2.0f * p;
                WT_FRAME(f);
                a = rd2(A, B, fr, p, Lf, L);
                acc[i] += w > 0.0f ? a + w * (rd2(A, B, fr, m, Lf, L) - a) : a;
                p = osc_wrap(p + in);
                in += d;
                f += dfp;
            }
        }
        ph[j] = p;
        inc[j] = in;
    }
    for (i = 0; i < n; i++) {
        float y = acc[i] * g;
        sub += dsub;
        if (sub > 0.0f || dsub != 0.0f) {   /* (the sub's increment: the first oscillator's, at the call's end) */
            y += 0.3f * sub * osc_sin(sph);
            sph += 0.5f * inc[0];
            sph -= sph >= 1.0f ? 1.0f : 0.0f;
        }
        out[i] += y;
    }
    for (j = 0; j < nu; j++) {
        v->ph[j] = ph[j];
        v->inc[j] = inc[j];
    }
    v->sph = sph;
    return 1;                         /* the amp envelope ends the voice */
}

const engine_ops_t WAVETABLE_OPS = {"WAVETABLE", wt_on, wt_off, wt_render};
