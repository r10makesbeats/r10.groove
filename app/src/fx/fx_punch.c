/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The punch-in / step FX (docs/DESIGN.md § Punch-in and step FX): 16 momentary FX for the performance layer. Each
 * fades in over 8 ms when engaged and out over 8 ms when released (a crossfade with the dry: no click), and stops
 * costing anything once faded out. Tempo-aware ones take the 16th's length (spstep) at engage.
 *
 * Ten of them play from one shared capture buffer (8,192 frames of 12-bit stereo): STUTTER, TAPE STOP, BRAKE, PITCH
 * DROP, ECHO FREEZE, REVERSE, OCTAVE DOWN, WOBBLE, HALF TIME, ROLL. One of these runs at a time: engaging another
 * fades the running one out first, then starts the new one. The capture starts at the engage and records at the
 * full rate when what the FX needs fits (186 ms), else at 1/2, 1/3 .. 1/16 of it (the buffer's averaged frames), as
 * a sampler holds a long sample at a lower rate: long repeats and slow stops are darker (a low-pass follows the
 * rate). A loop's or a chunk's ends are crossfaded over 3 ms against what was recorded past them.
 *
 * The other six stack on top (in this order): FILTER SWEEP LP, FILTER SWEEP HP, LOFI RADIO, BITCRUSH, GATE CHOP,
 * SIDECHAIN PUMP. Chop and pump count from their engage (the layer above can engage on a step). */
#include "fx.h"
#include "../voice/cost_tables.h"
#include "fx_dsp.h"
#include "../voice/svf.h"

#define SR GROOVE_SR
#define FADE (1.0f / (0.008f * GROOVE_SR))
#define XF 132.0f                     /* 3 ms: loop and chunk crossfades */
#define BUFFER_FX ((1u << FXP_STUTTER) | (1u << FXP_TAPESTOP) | (1u << FXP_BRAKE) | (1u << FXP_PITCHDROP) |     \
                   (1u << FXP_FREEZE) | (1u << FXP_REVERSE) | (1u << FXP_OCTDOWN) | (1u << FXP_WOBBLE) |        \
                   (1u << FXP_HALFTIME) | (1u << FXP_ROLL))

const float FXP_DEF_A[FXP_COUNT] = {0.34f, 0.4f, 0.5f, 0.5f, 0.5f, 0.4f, 0.5f, 0.3f,
                                    0.5f,  0.5f, 0.5f, 0.0f, 0.7f, 0.34f, 0.5f, 1.0f};
const float FXP_DEF_B[FXP_COUNT] = {0.0f, 0.0f, 0.6f, 0.5f, 0.6f, 0.5f, 0.5f, 0.478f,
                                    0.7f, 1.0f, 0.4f, 0.7f, 0.5f, 0.5f, 1.0f, 0.5f};

typedef struct {
    float g[FXP_COUNT];               /* fade gains */
    uint32_t held, snd;               /* held, and still sounding (fade-outs included) */
    int32_t bfx, bpend;               /* the capture's FX now (-1 none), one waiting for it */
    uint32_t t, D, dc, cw;            /* frames since its engage; decimation, its count, the capture frames */
    float acl, acr;                   /* the decimation's sums */
    float L, F, rp, sh, gs, lpc, fz;  /* loop / chunk length; xfade; read position; shifter phase; repeat gain;
                                       * the rate's low-pass; FREEZE's darkening */
    float rl, lstart, lcur;           /* ROLL: repeats left at this length, the repeat's start, its length */
    float lp[2], lp2[2];              /* the capture FX's low-passes */
    float iD, kc, kv, kv2, wd, wdd;   /* 1 / D; a coefficient, a speed and its step (updated every 16 frames);
                                       * WOBBLE's delay and its step */
    svf_coef_t sq[2];                 /* the sweeps' coefficients (every 16 frames) */
    uint32_t wlim;                    /* frames to record (the loop FX hold theirs), 0: for as long as it plays */
    uint32_t tt[FXP_COUNT];           /* frames since each one's engage */
    svf_t sw[2][2];                   /* the sweeps' filters */
    float ch, chph, cr[2], rad[4], pump;   /* crush's phase; held samples; radio's filters; pump's gain */
    float gate;
} pin_t;
typedef char grv_pin_fits[sizeof(pin_t) <= FXP_STATE_WORDS * 4u ? 1 : -1];
#define PS(p) ((pin_t *)(void *)(p)->st)

void fxp_reset(fxp_t *p)
{
    pin_t *s = PS(p);
    uint32_t i;
    for (i = 0; i < FXP_STATE_WORDS; i++)
        p->st[i] = 0u;
    s->bfx = s->bpend = -1;
    s->D = 1u;
    p->req_on = p->req_off = 0u;
}

void fxp_init(fxp_t *p, void *mem, uint32_t bytes)
{
    uint32_t i;
    p->cap = (uint8_t *)mem;
    p->capn = FXP_CAP_FRAMES;         /* a power of two (the ring's index is masked) */
    while (p->capn > 64u && (!mem || p->capn * 3u > bytes))
        p->capn >>= 1;
    if (!mem)
        p->capn = 0u;
    for (i = 0; i < FXP_COUNT; i++) {
        p->ra[i] = FXP_DEF_A[i];
        p->rb[i] = FXP_DEF_B[i];
    }
    fxp_reset(p);
}

void fxp_engage(fxp_t *p, uint32_t id, float a, float b)
{
    if (id >= FXP_COUNT)
        return;
    fxp_depth(p, id, a, b);
    p->req_off &= ~(1u << id);
    p->req_on |= 1u << id;
}
void fxp_release(fxp_t *p, uint32_t id)
{
    if (id >= FXP_COUNT)
        return;
    p->req_on &= ~(1u << id);
    p->req_off |= 1u << id;
}
void fxp_depth(fxp_t *p, uint32_t id, float a, float b)
{
    if (id >= FXP_COUNT)
        return;
    p->ra[id] = fm_clampf(a, 0.0f, 1.0f);
    p->rb[id] = fm_clampf(b, 0.0f, 1.0f);
}
uint32_t fxp_sounding(const fxp_t *p) { return PS(p)->snd | PS(p)->held; }

/* a choice of n from a depth 0..1 */
static uint32_t pick(float a, uint32_t n)
{
    uint32_t i = (uint32_t)(int32_t)(a * (float)n);
    return i >= n ? n - 1u : i;
}

/* ---- the capture ----------------------------------------------------------------------------------------------- */
GRV_INLINE void cap_put(fxp_t *p, float l, float r)
{
    pin_t *s = PS(p);
    if (s->D == 1u) {
        fxu_put12x2(p->cap, s->cw & (p->capn - 1u), l, r);
        s->cw++;
        return;
    }
    s->acl += l;
    s->acr += r;
    if (++s->dc >= s->D) {
        float k = 1.0f / (float)s->D;
        fxu_put12x2(p->cap, s->cw & (p->capn - 1u), s->acl * k, s->acr * k);
        s->cw++;
        s->dc = 0u;
        s->acl = s->acr = 0.0f;
    }
}

/* the capture at time tau (frames since the engage, fractional); 0 if it is not captured yet (then the caller
 * plays the live input, which is what it would hold) */
GRV_INLINE int cap_get(const fxp_t *p, float tau, float *l, float *r)
{
    const pin_t *s = PS(p);
    float q = s->D == 1u ? tau : (tau - 0.5f * (float)(s->D - 1u)) * s->iD, fr, la, ra, lb, rb;
    uint32_t i0, i1, msk = p->capn - 1u;
    if (q < 0.0f)
        q = 0.0f;
    if (s->cw == 0u || q > (float)(s->cw - 1u))
        return 0;
    i0 = (uint32_t)(int32_t)q;
    fr = q - (float)i0;
    i1 = i0 + 1u < s->cw ? i0 + 1u : i0;
    fxu_get12x2(p->cap, i0 & msk, &la, &ra);
    fxu_get12x2(p->cap, i1 & msk, &lb, &rb);
    *l = la + fr * (lb - la);
    *r = ra + fr * (rb - ra);
    return 1;
}
GRV_INLINE void cap_or(const fxp_t *p, float tau, float xl, float xr, float *l, float *r)
{
    if (!cap_get(p, tau, l, r))
        *l = xl, *r = xr;
}

/* the decimation for a span of frames (and the span, shortened by halving when even 1/16 cannot hold it) */
static uint32_t rate_for(const fxp_t *p, float *span, float *len)
{
    float room = (float)(p->capn - 8u);
    uint32_t D = (uint32_t)(int32_t)(*span / room) + 1u;
    while (D > 16u && len) {
        *len *= 0.5f;
        *span *= 0.5f;
        D = (uint32_t)(int32_t)(*span / room) + 1u;
    }
    return D > 16u ? 16u : D;
}

static float div_steps(uint32_t i) { return i == 0u ? 4.0f : i == 1u ? 2.0f : i == 2u ? 1.0f : 0.5f; }

static void start_buffer(fxp_t *p, uint32_t id, float sp)
{
    pin_t *s = PS(p);
    float a = p->ra[id], b = p->rb[id], span = 0.0f, len = 0.0f;
    s->bfx = (int32_t)id;
    s->t = 0u;
    s->cw = 0u;
    s->dc = 0u;
    s->acl = s->acr = 0.0f;
    s->rp = 0.0f;
    s->sh = 0.0f;
    s->gs = 1.0f;
    s->fz = 0.0f;
    s->lp[0] = s->lp[1] = s->lp2[0] = s->lp2[1] = 0.0f;
    switch (id) {
    case FXP_STUTTER:
        len = div_steps(pick(a, 4u)) * sp;
        span = len + XF + 4.0f;
        break;
    case FXP_ROLL:
        len = (a < 0.5f ? 2.0f : 4.0f) * sp;
        span = len + XF + 4.0f;
        s->lcur = len;
        s->lstart = len;
        s->rl = 2.0f;
        break;
    case FXP_FREEZE:
        len = (a < 0.34f ? 2.0f : a < 0.67f ? 3.0f : 4.0f) * sp;
        span = len + XF + 4.0f;
        break;
    case FXP_REVERSE:
        len = div_steps(pick(a, 3u)) * sp;
        span = 2.0f * len + 2.0f * XF + 4.0f;
        break;
    case FXP_HALFTIME:
        len = div_steps(pick(a, 3u)) * sp;
        span = len + 2.0f * XF + 4.0f;
        break;
    case FXP_TAPESTOP:
        len = 2.0f * fm_exp2f(3.0f * a) * sp;          /* 1/8 .. 1 bar */
        span = len * (1.0f - 1.0f / (2.0f + 2.0f * b)) + 8.0f;
        break;
    case FXP_BRAKE:
        len = fm_exp2f(3.0f * a) * sp;                 /* 1/16 .. 1/2 */
        span = len * (2.0f / 3.0f) + 8.0f;
        break;
    case FXP_PITCHDROP:
    case FXP_OCTDOWN:
        len = (1.0f + 15.0f * a) * sp;                 /* PITCH DROP's glide */
        span = 1100.0f;
        break;
    default:                          /* WOBBLE */
        span = 1200.0f;
        break;
    }
    if (len < 16.0f && id != FXP_PITCHDROP && id != FXP_OCTDOWN && id != FXP_WOBBLE)
        len = 16.0f;
    s->D = rate_for(p, &span, id == FXP_TAPESTOP || id == FXP_BRAKE ? 0 : &len);
    if (id == FXP_TAPESTOP || id == FXP_BRAKE) {   /* a stop that cannot be held: shorter */
        float most = (float)(p->capn - 8u) * 16.0f;
        if (span > most)
            len *= most / span;
    }
    s->L = len;
    s->F = fm_minf(XF, 0.25f * len);
    s->wlim = id == FXP_STUTTER || id == FXP_FREEZE || id == FXP_ROLL
                  ? (uint32_t)(int32_t)(len + s->F) + 2u * s->D + 2u : 0u;   /* the loop and its crossfade's tail */
    s->lpc = s->D > 1u ? fxu_lpc(0.4f * SR / (float)s->D, SR) : 1.0f;
    s->iD = 1.0f / (float)s->D;
    s->kc = 1.0f;
    s->kv = 1.0f;
    s->kv2 = 0.0f;
    s->wd = 2.0f;
    s->wdd = 0.0f;
}

/* the granular shifter: two heads 1024 frames apart in delay, sin^2 windows; r the speed (0.5: an octave down) */
#define SHW 1024.0f
GRV_INLINE void shifter(fxp_t *p, float r, float xl, float xr, float *ol, float *orr)
{
    pin_t *s = PS(p);
    float ph = s->sh, ph2 = ph + 0.5f, c, w1, w2, al, ar, bl, br;
    if (ph2 >= 1.0f)
        ph2 -= 1.0f;
    c = fm_sin_turns(ph + 0.25f);    /* cos 2 pi ph */
    w1 = 0.5f - 0.5f * c;
    w2 = 0.5f + 0.5f * c;
    cap_or(p, (float)s->t - ph * SHW, xl, xr, &al, &ar);
    cap_or(p, (float)s->t - ph2 * SHW, xl, xr, &bl, &br);
    *ol = w1 * al + w2 * bl;
    *orr = w1 * ar + w2 * br;
    s->sh += (1.0f - r) * (1.0f / SHW);
    if (s->sh >= 1.0f)
        s->sh -= 1.0f;
}

/* one frame of the capture FX: x in, the wet out. id: s->bfx (a constant in the one-FX loops: its switch folds) */
GRV_INLINE void buffer_fx_id(fxp_t *p, uint32_t id, float sp, float xl, float xr, float *yl, float *yr)
{
    pin_t *s = PS(p);
    float t = (float)s->t, L = s->L, F = s->F, a = p->ra[id], b = p->rb[id], ml, mr, ol, orr, w;
    *yl = xl, *yr = xr;
    switch (id) {
    case FXP_STUTTER:
    case FXP_FREEZE: {
        float u, pos;
        uint32_t k;
        if (t < L) {
            if (id == FXP_FREEZE)
                *yl = xl, *yr = xr;
            break;
        }
        u = t - L;
        k = (uint32_t)(int32_t)(u / L);
        pos = u - (float)k * L;
        cap_or(p, pos, xl, xr, &ml, &mr);
        if (pos < F) {
            if (k == 0u)
                ol = xl, orr = xr;
            else
                cap_or(p, L + pos, xl, xr, &ol, &orr);
            w = pos / F;
            ml = ol + w * (ml - ol);
            mr = orr + w * (mr - orr);
        }
        if (id == FXP_STUTTER) {
            s->gs *= 1.0f - b * 0.6f / L;         /* b: the repeats fade (to ~55 % a repeat at the top) */
            *yl = ml * s->gs;
            *yr = mr * s->gs;
        } else {                       /* ECHO FREEZE: the loop under the live sound, darker each time round */
            float c;
            if ((s->t & 15u) == 0u)
                s->kc = fxu_lpc(9000.0f * fm_exp2f(-0.6f * u / L), SR);
            c = s->kc;
            s->lp[0] += c * (ml - s->lp[0]) + FXU_DN;
            s->lp[1] += c * (mr - s->lp[1]) + FXU_DN;
            *yl = xl + b * s->lp[0];
            *yr = xr + b * s->lp[1];
        }
        break;
    }
    case FXP_ROLL: {
        float pos;
        if (t < s->lstart)
            break;
        pos = t - s->lstart;
        if (pos >= s->lcur) {          /* the next repeat: maybe shorter (the roll builds) */
            float prev = s->lcur;
            s->lstart += prev;
            pos -= prev;
            s->rl -= 1.0f;
            if (s->rl <= 0.0f && s->lcur > L * 0.126f) {
                s->lcur *= 0.5f;
                s->rl = b < 0.5f ? 4.0f : 2.0f;
            }
            s->fz = prev;              /* (the repeat before's length: its continuation fades out) */
        }
        cap_or(p, pos, xl, xr, &ml, &mr);
        if (pos < F) {
            if (s->fz == 0.0f)
                ol = xl, orr = xr;
            else
                cap_or(p, s->fz + pos, xl, xr, &ol, &orr);
            w = pos / F;
            ml = ol + w * (ml - ol);
            mr = orr + w * (mr - orr);
        }
        *yl = ml, *yr = mr;
        break;
    }
    case FXP_REVERSE: {
        uint32_t k;
        float u, rl, rr;
        if (t < L)
            break;
        k = (uint32_t)(int32_t)(t / L);
        u = t - (float)k * L;
        cap_or(p, (float)k * L - u - 1.0f, xl, xr, &rl, &rr);
        if (u < F) {
            if (k == 1u)
                ol = xl, orr = xr;
            else
                cap_or(p, (float)(k - 2u) * L - u - 1.0f, xl, xr, &ol, &orr);
            w = u / F;
            rl = ol + w * (rl - ol);
            rr = orr + w * (rr - orr);
        }
        *yl = xl + b * (rl - xl);
        *yr = xr + b * (rr - xr);
        break;
    }
    case FXP_HALFTIME: {
        uint32_t k = (uint32_t)(int32_t)(t / (2.0f * L));
        float u = t - 2.0f * L * (float)k, hl, hr;
        cap_or(p, 2.0f * L * (float)k + 0.5f * u, xl, xr, &hl, &hr);
        if (k > 0u && u < F) {
            cap_or(p, 2.0f * L * (float)k - L + 0.5f * u, xl, xr, &ol, &orr);
            w = u / F;
            hl = ol + w * (hl - ol);
            hr = orr + w * (hr - orr);
        }
        *yl = xl + b * (hl - xl);
        *yr = xr + b * (hr - xr);
        break;
    }
    case FXP_TAPESTOP:
    case FXP_BRAKE: {
        float x = t / L, v, lv;
        if (x >= 1.0f) {
            *yl = *yr = 0.0f;
            break;
        }
        if ((s->t & 15u) == 0u) {     /* the speed 16 frames on, and the step to it (straight between) */
            float x2 = fm_minf(1.0f, (t + 16.0f) / L), vn;
            vn = id == FXP_BRAKE ? (1.0f - x2) * (1.0f - x2) : fm_powf(1.0f - x2 + 1e-9f, 1.0f + 2.0f * b);
            s->kv2 = (vn - s->kv) * (1.0f / 16.0f);
            if (id == FXP_BRAKE)      /* the platter's sound darkens as it slows */
                s->kc = fxu_lpc(200.0f + 16000.0f * fm_powf(s->kv + 1e-9f, 0.5f + 1.5f * b), SR);
        }
        v = s->kv;
        s->kv = fm_maxf(0.0f, s->kv + s->kv2);
        cap_or(p, s->rp, xl, xr, &ml, &mr);
        s->rp += v;
        lv = fm_minf(1.0f, v * 6.0f);  /* the last of it fades to silence */
        if (id == FXP_BRAKE) {
            s->lp2[0] += s->kc * (ml - s->lp2[0]) + FXU_DN;
            s->lp2[1] += s->kc * (mr - s->lp2[1]) + FXU_DN;
            ml = s->lp2[0], mr = s->lp2[1];
        }
        *yl = ml * lv;
        *yr = mr * lv;
        break;
    }
    case FXP_PITCHDROP: {
        if ((s->t & 15u) == 0u) {
            float semis = 1.0f + 23.0f * b, x = fm_minf(1.0f, (t + 16.0f) / fm_maxf(L, 1.0f));
            s->kv2 = (fm_exp2f(-semis * x * (1.0f / 12.0f)) - s->kv) * (1.0f / 16.0f);
        }
        shifter(p, s->kv, xl, xr, yl, yr);
        s->kv += s->kv2;
        break;
    }
    case FXP_OCTDOWN: {
        if (s->t == 0u)
            s->kc = fxu_lpc(300.0f * fm_exp2f(4.7f * b), SR);
        shifter(p, 0.5f, xl, xr, &ml, &mr);
        s->lp2[0] += s->kc * (ml - s->lp2[0]) + FXU_DN;
        s->lp2[1] += s->kc * (mr - s->lp2[1]) + FXU_DN;
        *yl = xl + a * s->lp2[0];
        *yr = xr + a * s->lp2[1];
        break;
    }
    case FXP_WOBBLE: {
        if ((s->t & 15u) == 0u) {
            float per = fm_maxf(div_steps(pick(a, 4u)) * 2.0f * sp, 64.0f);
            float dn = 2.0f + 1100.0f * b * (0.5f - 0.5f * fm_sin_turns((t + 16.0f) / per + 0.25f));
            s->wdd = (dn - s->wd) * (1.0f / 16.0f);
        }
        cap_or(p, t - s->wd, xl, xr, yl, yr);
        s->wd += s->wdd;
        break;
    }
    default:
        break;
    }
    if (s->D > 1u) {                  /* the capture's lower rate: its images out */
        s->lp[0] += s->lpc * (*yl - s->lp[0]) + FXU_DN;
        s->lp[1] += s->lpc * (*yr - s->lp[1]) + FXU_DN;
        if (id != FXP_FREEZE && id != FXP_OCTDOWN)
            *yl = s->lp[0], *yr = s->lp[1];
    }
}

static void buffer_fx(fxp_t *p, float sp, float xl, float xr, float *yl, float *yr)
{
    buffer_fx_id(p, (uint32_t)PS(p)->bfx, sp, xl, xr, yl, yr);
}

GRV_INLINE void mixin(float *l, float *r, float g, float wl, float wr)
{
    *l += g * (wl - *l);
    *r += g * (wr - *r);
}

/* the frames of one held capture FX (fxp_process's loop with only its parts: its fade in, the capture, the FX) */
GRV_INLINE void one_fx(fxp_t *p, const uint32_t id, float *l, float *r, uint32_t n, float sp)
{
    pin_t *s = PS(p);
    uint32_t i;
    for (i = 0; i < n; i++) {
        float xl = l[i], xr = r[i], yl, yr;
        if (s->g[id] < 1.0f)
            s->g[id] = fm_minf(1.0f, s->g[id] + FADE);
        if (!s->wlim || s->t < s->wlim)
            cap_put(p, xl, xr);
        buffer_fx_id(p, id, sp, xl, xr, &yl, &yr);
        mixin(&xl, &xr, s->g[id], yl, yr);
        s->t++;
        l[i] = xl;
        r[i] = xr;
    }
}

void fxp_process(fxp_t *p, float *l, float *r, uint32_t n, float sp)
{
    pin_t *s = PS(p);
    uint32_t on = p->req_on, off = p->req_off, i, k, act;
    sp = fm_maxf(sp, 64.0f);
    p->req_on = 0u;                   /* (the main loop sets bits; a set between the read and here waits a block) */
    p->req_off = 0u;
    for (k = 0; k < FXP_COUNT; k++) {
        uint32_t b = 1u << k;
        if (on & b) {
            s->held |= b;
            if (!(s->snd & b) || (BUFFER_FX & b))
                s->tt[k] = 0u;
            s->snd |= b;
            if (BUFFER_FX & b) {
                if (s->bfx < 0)
                    start_buffer(p, k, sp);
                else if (s->bfx != (int32_t)k) {
                    s->held &= ~(1u << (uint32_t)s->bfx);   /* the running one fades out first */
                    s->bpend = (int32_t)k;
                } else {
                    start_buffer(p, k, sp);
                }
            }
        }
        if (off & b) {
            s->held &= ~b;
            if (s->bpend == (int32_t)k)
                s->bpend = -1, s->snd &= ~b;
        }
    }
    act = s->snd;
    if (!act || !p->cap) {
        if (!p->cap)
            act &= ~BUFFER_FX;
        if (!act)
            return;
    }
    if (s->bfx >= 0 && p->cap && act == 1u << (uint32_t)s->bfx && (s->held & act) && s->bpend < 0) {
        /* one capture FX held, nothing else sounding (a punch-in's usual block): its own loop, its switch folded
         * (one_fx); the same frames as the loop below (which holds CHOP's and PUMP's gains at 1 while they rest) */
        s->gate = 1.0f;
        s->pump = 1.0f;
        switch ((uint32_t)s->bfx) {
        case FXP_STUTTER: one_fx(p, FXP_STUTTER, l, r, n, sp); break;
        case FXP_TAPESTOP: one_fx(p, FXP_TAPESTOP, l, r, n, sp); break;
        case FXP_BRAKE: one_fx(p, FXP_BRAKE, l, r, n, sp); break;
        case FXP_PITCHDROP: one_fx(p, FXP_PITCHDROP, l, r, n, sp); break;
        case FXP_FREEZE: one_fx(p, FXP_FREEZE, l, r, n, sp); break;
        case FXP_REVERSE: one_fx(p, FXP_REVERSE, l, r, n, sp); break;
        case FXP_OCTDOWN: one_fx(p, FXP_OCTDOWN, l, r, n, sp); break;
        case FXP_WOBBLE: one_fx(p, FXP_WOBBLE, l, r, n, sp); break;
        case FXP_HALFTIME: one_fx(p, FXP_HALFTIME, l, r, n, sp); break;
        case FXP_ROLL: one_fx(p, FXP_ROLL, l, r, n, sp); break;
        default: one_fx(p, (uint32_t)s->bfx, l, r, n, sp); break;
        }
    } else {
        /* the stacking FX's per-block values */
        float rc = 600.0f * fm_exp2f(2.0f * p->ra[FXP_RADIO]), rdr = 1.0f + 8.0f * p->rb[FXP_RADIO];
        float rch = fxu_lpc(0.5f * rc, SR), rcl = fxu_lpc(2.5f * rc, SR);
        float rmk = 3.0f * fm_powf(rdr, -0.35f);   /* (a band out of a bass-heavy mix: made up) */
        float cbits = fm_exp2f(15.0f - 13.0f * p->ra[FXP_CRUSH]), cicb = 1.0f / cbits;
        float crat = fm_exp2f(-5.0f * p->rb[FXP_CRUSH]);
        float cper = div_steps(1u + pick(p->ra[FXP_CHOP], 3u)) * sp, cduty = 0.25f + 0.5f * p->rb[FXP_CHOP];
        float pper = (p->ra[FXP_PUMP] < 0.5f ? 4.0f : 2.0f) * sp, pdep = p->rb[FXP_PUMP];
        for (i = 0; i < n; i++) {
            float xl = l[i], xr = r[i], yl, yr;
            uint32_t m = act & ~(s->bpend >= 0 ? 1u << (uint32_t)s->bpend : 0u);
            while (m) {               /* the fades of what sounds */
                uint32_t b = m & (0u - m);
                k = (uint32_t)__builtin_ctz(m);
                m &= ~b;
                if (s->held & b) {
                    if (s->g[k] < 1.0f)
                        s->g[k] = fm_minf(1.0f, s->g[k] + FADE);
                    continue;
                }
                s->g[k] -= FADE;
                if (s->g[k] > 0.0f)
                    continue;
                s->g[k] = 0.0f;
                s->snd &= ~b;
                act &= ~b;
                if ((int32_t)k == s->bfx) {
                    s->bfx = -1;
                    if (s->bpend >= 0) {
                        uint32_t nk = (uint32_t)s->bpend;
                        s->bpend = -1;
                        if (s->held & (1u << nk))
                            start_buffer(p, nk, sp);
                        else
                            s->snd &= ~(1u << nk), act &= ~(1u << nk);
                    }
                }
            }
            if (s->bfx >= 0 && p->cap) {
                uint32_t id = (uint32_t)s->bfx;
                if (!s->wlim || s->t < s->wlim)
                    cap_put(p, xl, xr);
                buffer_fx(p, sp, xl, xr, &yl, &yr);
                mixin(&xl, &xr, s->g[id], yl, yr);
                s->t++;
            }
            if (act & (3u << FXP_SWEEPLP)) {
                uint32_t j;
                for (j = 0; j < 2u; j++) {
                    uint32_t id = j ? FXP_SWEEPHP : FXP_SWEEPLP;
                    if (!(act & (1u << id)))
                        continue;
                    if ((s->tt[id] & 15u) == 0u) {   /* the cutoff every 16 frames */
                        float T = fm_exp2f(4.0f * p->ra[id]) * sp, x = fm_minf(1.0f, (float)s->tt[id] / T), hz;
                        if (j == 0u)
                            hz = 18000.0f * fm_powf((2000.0f * fm_exp2f(-4.32f * p->rb[id])) / 18000.0f, x);
                        else
                            hz = 20.0f * fm_powf((300.0f * fm_exp2f(3.7f * p->rb[id])) / 20.0f, x);
                        svf_coef(&s->sq[j], hz, 0.7f);
                    }
                    yl = svf_tick(&s->sw[j][0], &s->sq[j], xl + FXU_DN, j ? SVF_HP : SVF_LP);
                    yr = svf_tick(&s->sw[j][1], &s->sq[j], xr + FXU_DN, j ? SVF_HP : SVF_LP);
                    mixin(&xl, &xr, s->g[id], yl, yr);
                    s->tt[id]++;
                }
            }
            if (act & (1u << FXP_RADIO)) {
                float mm = 0.5f * (xl + xr), *f = s->rad;
                f[0] += rch * (mm - f[0]) + FXU_DN;
                mm -= f[0];
                f[1] += rch * (mm - f[1]) + FXU_DN;
                mm -= f[1];
                f[2] += rcl * (mm - f[2]) + FXU_DN;
                f[3] += rcl * (f[2] - f[3]) + FXU_DN;
                mm = fxu_soft(f[3] * rdr) * rmk;
                mixin(&xl, &xr, s->g[FXP_RADIO], mm, mm);
            }
            if (act & (1u << FXP_CRUSH)) {
                s->chph += crat;
                if (s->chph >= 1.0f) {
                    s->chph -= 1.0f;
                    s->cr[0] = fm_floorf(fm_clampf(xl, -2.0f, 2.0f) * cbits + 0.5f) * cicb;
                    s->cr[1] = fm_floorf(fm_clampf(xr, -2.0f, 2.0f) * cbits + 0.5f) * cicb;
                }
                mixin(&xl, &xr, s->g[FXP_CRUSH], s->cr[0], s->cr[1]);
            }
            if (act & (1u << FXP_CHOP)) {
                float ph = (float)s->tt[FXP_CHOP] / cper;
                ph -= fm_floorf(ph);
                s->gate += 0.0175f * ((ph < cduty ? 1.0f : 0.0f) - s->gate);   /* ~1.3 ms edges */
                mixin(&xl, &xr, s->g[FXP_CHOP], xl * s->gate, xr * s->gate);
                s->tt[FXP_CHOP]++;
            } else {
                s->gate = 1.0f;
            }
            if (act & (1u << FXP_PUMP)) {
                float ph = (float)s->tt[FXP_PUMP] / pper, e;
                ph -= fm_floorf(ph);
                e = (1.0f - ph) * (1.0f - ph);
                e *= e;
                s->pump += 0.0157f * (1.0f - pdep * e - s->pump);   /* the dip's 1.5 ms attack: no click */
                mixin(&xl, &xr, s->g[FXP_PUMP], xl * s->pump, xr * s->pump);
                s->tt[FXP_PUMP]++;
            } else {
                s->pump = 1.0f;
            }
            l[i] = xl;
            r[i] = xr;
        }
    }
    for (k = 0; k < 2u; k++) {
        s->lp[k] = fm_flush(s->lp[k]);
        s->lp2[k] = fm_flush(s->lp2[k]);
        s->sw[0][k].ic1 = fm_flush(s->sw[0][k].ic1);
        s->sw[0][k].ic2 = fm_flush(s->sw[0][k].ic2);
        s->sw[1][k].ic1 = fm_flush(s->sw[1][k].ic1);
        s->sw[1][k].ic2 = fm_flush(s->sw[1][k].ic2);
    }
    for (k = 0; k < 4u; k++)
        s->rad[k] = fm_flush(s->rad[k]);
}

/* the CPU meter: each one's while it sounds (per mille of a core a block, the bench: fx.h) */
static const uint8_t COST_PM[FXP_COUNT] = CT_FXP_COST_PM;   /* (voice/cost_tables.h: the on-device bench) */
uint32_t fxp_cost_pm(const fxp_t *p)
{
    uint32_t m = fxp_sounding(p), c = 0, k;
    for (k = 0; k < FXP_COUNT; k++)
        if (m & 1u << k)
            c += COST_PM[k];
    return c;
}
