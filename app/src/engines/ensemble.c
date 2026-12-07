/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ENSEMBLE engine (ensemble.h). A voice: one phase (cycles) drives the 8' saw and, doubled and wrapped, the 4'
 * (exactly an octave up, locked), each band-limited by its own polyBLEP at its own increment; a 4' (or an 8') near
 * Nyquist fades out rather than alias. The sections' blend gives the two saws' weights and one corner, ramped over
 * the render from the control hook's targets. The post (per track): BODY's two bandpasses, the lows split off dry,
 * then the line at half rate (a pair's mean in, three taps read with linear interpolation once a half-rate tick, the
 * taps' delays stepped from the LFOs every 16 ticks), the wet blended left and right and interpolated back up. */
#include "ensemble.h"
#include "../voice/cost_tables.h"
#include "osc.h"
#include "dsp_kit.h"

/* -------------------------------------------------------------- voice --- */
typedef struct {
    float ph, inc;                    /* the 8' phase and increment (the voice's rate) */
    float g8, g4, tg8, tg4;           /* the saws' gains now, and their targets */
    float c, tc;                      /* the tone low-pass coefficient now, target */
    float s;                          /* its state */
    float acc;                        /* the accent's brightening (x the corner) */
    uint8_t rsh, note, rsv[2];
} ens_t;

typedef char grv_ens_fits[sizeof(ens_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

#define ENS_LEVEL 0.55f               /* a voice's peak (two saws at their blend): room for chords */

const param_def_t ENSEMBLE_PARAMS[ENS_NPARAMS] = {
    {"VIOLIN", 0, 100, 70, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},    /* the bright section: 4' strong, thin */
    {"VIOLA", 0, 100, 45, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},     /* in between */
    {"CELLO", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},     /* the dark one: mostly 8', full */
    {"TONE", 0, 100, 55, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},     /* the tone low-pass: dark .. bright */
    {"DEPTH", 0, 100, 70, PF_PCT, PC_LIN, 93, 0, 0, 0.0f, 1.0f},    /* the ensemble: swing and wet share */
    {"RATE", 0, 127, 99, PF_HZ, PC_EXP, 0, 0, 0, 0.05f, 1.0915f}, /* its slow LFO (the fast one x9; 0.55 Hz) */
    {"BODY", 0, 100, 40, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},      /* the formant-ish body EQ */
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
};

void ensemble_register(void) { params_register(PG_ENGINE, ENG_ENSEMBLE, ENSEMBLE_PARAMS, ENS_NPARAMS); }

static float fraw(const engine_note_t *n, uint32_t id)
{
    return n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
}
static float fpar(const engine_note_t *n, uint32_t id) { return params_physf(&ENSEMBLE_PARAMS[id], fraw(n, id)); }

/* a widened knob (0.2.23): x as it always was up to its default d, then on to top at x = 1 (a quadratic that keeps
 * the default's slope): the default sounds as before, the range's top reaches much further */
static float kw(float x, float d, float top)
{
    float u = x - d;
    return u > 0.0f ? d + u * (1.0f + ((top - d) / (1.0f - d) - 1.0f) / (1.0f - d) * u) : x;
}

/* the sections: the 8' and 4' weights and the corner (Hz) each brings */
static const float SEC_A8[3] = {0.48f, 0.78f, 0.95f};
static const float SEC_A4[3] = {0.62f, 0.34f, 0.10f};
static const float SEC_LOGC[3] = {12.77f, 12.13f, 11.34f};   /* log2 of 7.0, 4.5, 2.6 kHz */

/* the targets from the live values: the blend's weights (normalised: any blend at one loudness; all three at 0 is
 * silence, a mixer's), its corner (the sections' corners in log, by their levels), TONE about it; a saw near the
 * voice's Nyquist fades out (an increment over 0.3 a frame: no aliasing at the top) */
static void ens_targets(ens_t *v, const engine_note_t *n)
{
    float w[3], sum, a8 = 0.0f, a4 = 0.0f, lc = 0.0f, norm, hz, t;
    uint32_t k;
    /* (0.2.23: a section turned up past its default takes over the blend, up to four times a full section) */
    w[0] = kw(fpar(n, ENS_VIOLIN), 0.70f, 4.0f);
    w[1] = kw(fpar(n, ENS_VIOLA), 0.45f, 4.0f);
    w[2] = kw(fpar(n, ENS_CELLO), 0.30f, 4.0f);
    sum = w[0] + w[1] + w[2];
    for (k = 0; k < 3u; k++) {
        a8 += w[k] * SEC_A8[k];
        a4 += w[k] * SEC_A4[k];
        lc += w[k] * SEC_LOGC[k];
    }
    lc = sum > 1e-4f ? lc / sum : SEC_LOGC[1];
    /* (below one full section in all the blend is quieter: the levels are levels; above it, one loudness) */
    norm = ENS_LEVEL * fm_minf(sum, 1.0f) / fm_maxf(a8 + a4, 1e-4f);
    v->tg8 = a8 * norm * fm_clampf((0.42f - v->inc) * (1.0f / 0.12f), 0.0f, 1.0f);
    v->tg4 = a4 * norm * fm_clampf((0.42f - 2.0f * v->inc) * (1.0f / 0.12f), 0.0f, 1.0f);
    /* TONE: +-1.65 octaves about the blend's corner, opened on to -3 .. +3.2 (0.2.23: the middle as before) */
    t = fpar(n, ENS_TONE) - 0.55f;
    hz = fm_exp2f(lc + 3.0f * t * (1.0f + (t > 0.0f ? 3.0f : 1.5f) * fm_fabsf(t))) * v->acc;
    v->tc = dsp_lp1(hz, n->sr);
}

/* the 8' saw's increment: note + OCT octaves folded into C1 .. C8, the track's tuning on top (engine.h) */
static float ens_inc(const engine_note_t *n)
{
    float p = (float)n->note + 12.0f * (float)params_clamp(&ENSEMBLE_PARAMS[ENS_OCT],
                                                           n->get(n->ctx, PID_ENGINE + ENS_OCT));
    while (p > 108.0f)                /* C8 at most (OCT folds by octaves) */
        p -= 12.0f;
    while (p < 24.0f)
        p += 12.0f;
    return osc_inc(p + n->pitch, n->dt);
}

static void ens_on(void *vv, const engine_note_t *n)
{
    ens_t *v = (ens_t *)vv;
    v->note = n->note;
    v->rsh = (uint8_t)n->rsh;
    v->acc = n->accent ? 1.3f : 1.0f;
    v->inc = ens_inc(n);
    v->ph = 0.37f * (float)(n->note % 7u) * (1.0f / 7.0f);   /* keys of a chord do not start in phase */
    ens_targets(v, n);
    v->g8 = v->tg8;
    v->g4 = v->tg4;
    v->c = v->tc;
    v->s = 0.0f;
}

static void ens_off(void *vv) { (void)vv; }   /* the chain's AMP ENV releases it and ends the voice */

void ensemble_control(void *vv, const engine_note_t *n)
{
    ens_t *v = (ens_t *)vv;
    v->inc = ens_inc(n);              /* (the track's tuning: the next call's pitch, phase continuous) */
    ens_targets(v, n);
}

int ensemble_render(void *vv, float *out, uint32_t n)
{
    ens_t *v = (ens_t *)vv;
    float ph = v->ph, inc = v->inc, inc4 = 2.0f * inc, inv = 1.0f / inc, inv4 = 0.5f * inv;
    float fn = 1.0f / (float)(n ? n : 1u), g8 = v->g8, g4 = v->g4, c = v->c, s = v->s;
    float d8 = (v->tg8 - g8) * fn, d4 = (v->tg4 - g4) * fn, dc = (v->tc - c) * fn;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float p4 = ph + ph, a, b;
        p4 = osc_wrap(p4);
        g8 += d8;
        g4 += d4;
        c += dc;
        a = ph + ph - 1.0f - osc_blep(ph, inc, inv);
        b = p4 + p4 - 1.0f - osc_blep(p4, inc4, inv4);
        s += c * (g8 * a + g4 * b - s);
        out[i] += s;
        ph = osc_wrap(ph + inc);
    }
    v->ph = ph;
    v->g8 = v->tg8;
    v->g4 = v->tg4;
    v->c = v->tc;
    v->s = fm_flush(s);
    return 1;
}

const engine_ops_t ENSEMBLE_OPS = {"ENSEMBLE", ens_on, ens_off, ensemble_render};

/* --------------------------------------------------------------- post --- */
#define ENS_LEN 240u                  /* the line: 16-bit at half rate, 10.9 ms */
#define ENS_Q16 8192.0f               /* +-4 full scale */
#define ENS_BASE_MS 5.0f              /* the taps' centre */
#define ENS_SLOW_MS 2.5f              /* the slow LFO's swing (full DEPTH) */
#define ENS_FAST_MS 0.25f             /* the fast one's */
#define ENS_FAST_X 9.0f               /* the fast LFO's rate over the slow one's */
#define ENS_TICKS 16u                 /* half-rate ticks between the taps' LFO updates (0.73 ms) */
#define ENS_LIVE (2u * ENS_LEN + 64u) /* full-rate frames the line rings after its last input */

typedef struct {
    uint16_t w;                       /* the line's write index */
    uint8_t half, cnt;                /* a half-rate tick now; ticks to the next LFO update */
    uint32_t live;                    /* frames left to ring */
    float phs, phf;                   /* the LFOs' phases (cycles) */
    float tp[3], td[3];               /* the taps' delays (half-rate samples) and their steps a tick */
    float wl0, wl1, wr0, wr1;         /* the wet's last two half-rate values, left and right */
    float prev;                       /* the input's previous sample (the pair's mean) */
    float xl;                         /* the lows' one-pole */
    float b1[2], b2[2];               /* BODY's bandpasses' states */
    float dep, bod;                   /* DEPTH and BODY now (ramped to the block's targets) */
    int16_t line[ENS_LEN];
} ens_post_t;

typedef char grv_ens_post_fits[sizeof(ens_post_t) <= ENGINE_POST_BYTES ? 1 : -1];

static int16_t ens_to16(float x)
{
    float q = fm_clampf(x * ENS_Q16, -32767.0f, 32767.0f);
    return (int16_t)(int32_t)q;       /* toward zero: the line empties to exact silence */
}

void ens_post_reset(void *mem)
{
    uint8_t *b = (uint8_t *)mem;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof(ens_post_t); i++)
        b[i] = 0;
    ((ens_post_t *)mem)->dep = -1.0f;   /* (the first block starts at its targets) */
}

/* a constant-peak bandpass's coefficients (dsp_kit.h's, without its state) */
static void bp_coef(float hz, float q, float sr, float *b0, float *a1, float *a2)
{
    float w = FM_TWO_PI * hz / sr, al = fm_sinf(w) / (2.0f * q), k = 1.0f / (1.0f + al);
    *b0 = al * k;
    *a1 = -2.0f * fm_cosf(w) * k;
    *a2 = (1.0f - al) * k;
}

static float rd(const int16_t *m, float pos)
{
    uint32_t ip = (uint32_t)(int32_t)pos, i1;
    float fr = pos - (float)ip, s0;
    ip = ip >= ENS_LEN ? ip - ENS_LEN : ip;
    i1 = ip + 1u >= ENS_LEN ? ip + 1u - ENS_LEN : ip + 1u;
    s0 = (float)m[ip];
    return (s0 + fr * ((float)m[i1] - s0)) * (1.0f / ENS_Q16);
}

/* RATE (0.2.23: 0.05 .. 1.09 Hz, 0.15 .. 0.8 before). Its registered default reads the old range's row: fastmath's
 * powf differs by about 1e-4 between the two, and the default is to sound to the bit as it did */
static float ens_rate(float raw)
{
    static const param_def_t WAS = {"RATE", 0, 127, 99, PF_HZ, PC_EXP, 0, 0, 0, 0.15f, 0.8f};
    const param_def_t *d = &ENSEMBLE_PARAMS[ENS_RATE];
    return params_physf(raw == (float)d->def ? &WAS : d, raw);
}

int ens_post_run(void *mem, float *x, float *y, uint32_t n, engine_getf_fn get, const void *ctx)
{
    ens_post_t *S = (ens_post_t *)mem;
    const float sr = ENGINE_SR[0], srh = 0.5f * ENGINE_SR[0];
    float dep1 = params_physf(&ENSEMBLE_PARAMS[ENS_DEPTH], get(ctx, PID_ENGINE + ENS_DEPTH));
    float bod1 = kw(params_physf(&ENSEMBLE_PARAMS[ENS_BODY], get(ctx, PID_ENGINE + ENS_BODY)), 0.40f, 4.0f);
    float rate = ens_rate(get(ctx, PID_ENGINE + ENS_RATE));
    float fn = 1.0f / (float)(n ? n : 1u), dep, bod, ddep, dbod, cl = dsp_lp1(180.0f, sr), kb;
    float b10, b11, b12, b20, b21, b22, ms = 0.001f * srh, incs, incf;
    float tp0 = S->tp[0], tp1 = S->tp[1], tp2 = S->tp[2], td0 = S->td[0], td1 = S->td[1], td2 = S->td[2];
    float wl0 = S->wl0, wl1 = S->wl1, wr0 = S->wr0, wr1 = S->wr1, prev = S->prev, xl = S->xl;
    float s11 = S->b1[0], s12 = S->b1[1], s21 = S->b2[0], s22 = S->b2[1], in = 0.0f;
    uint32_t i, w = S->w, half = S->half, cnt = S->cnt;
    int16_t *m = S->line;
    if (S->dep < 0.0f) {              /* fresh: no ramp in, the taps at their place */
        S->dep = dep1;
        S->bod = bod1;
        cnt = 0;
    }
    dep = S->dep;
    bod = S->bod;
    ddep = (dep1 - dep) * fn;
    dbod = (bod1 - bod) * fn;
    bp_coef(900.0f, 1.4f, sr, &b10, &b11, &b12);
    bp_coef(2600.0f, 1.8f, sr, &b20, &b21, &b22);
    kb = 1.0f / (1.0f + 0.6f * bod);  /* (bod + 0 each frame is bod: the same k) */
    incs = rate * (float)ENS_TICKS / srh;
    incf = incs * ENS_FAST_X;
    for (i = 0; i < n; i++) {
        float xi = x[i], u, v1, v2, k, hi, ol, orr;
        in = fm_maxf(in, fm_fabsf(xi));
        dep += ddep;
        bod += dbod;
        /* BODY: the two peaks added, normalised (at 100 %: +2.8 dB at 900 Hz, the rest a little down) */
        v1 = b10 * xi + s11;
        s11 = s12 - b11 * v1;
        s12 = -b10 * xi - b12 * v1;
        v2 = b20 * xi + s21;
        s21 = s22 - b21 * v2;
        s22 = -b20 * xi - b22 * v2;
        k = dbod == 0.0f ? kb : 1.0f / (1.0f + 0.6f * bod);   /* (BODY still: the block's one divide, 0.4.4) */
        u = bod > 0.0f ? (xi + bod * (1.2f * v1 + 0.8f * v2)) * k : xi;
        xl += cl * (u - xl);              /* (flushed a block: no denormal within one) */
        hi = u - xl;
        if (half) {                   /* a half-rate tick: the pair's mean in, the three taps read */
            float t0, t1, t2, base = (float)(w + ENS_LEN);
            if (cnt == 0u) {          /* the LFOs: three phases 120 degrees apart, slow + fast */
                float sw = (0.4f + 0.6f * dep) * ms, a = ENS_SLOW_MS * sw, b = ENS_FAST_MS * sw, c0 = ENS_BASE_MS * ms;
                float q0 = c0 + a * osc_sin(S->phs) + b * osc_sin(S->phf);
                float q1 = c0 + a * osc_sin(S->phs + 0.33333333f) + b * osc_sin(S->phf + 0.33333333f);
                float q2 = c0 + a * osc_sin(S->phs + 0.66666667f) + b * osc_sin(S->phf + 0.66666667f);
                if (tp0 == 0.0f)      /* (fresh: start there) */
                    tp0 = q0, tp1 = q1, tp2 = q2;
                td0 = (q0 - tp0) * (1.0f / (float)ENS_TICKS);
                td1 = (q1 - tp1) * (1.0f / (float)ENS_TICKS);
                td2 = (q2 - tp2) * (1.0f / (float)ENS_TICKS);
                S->phs += incs;
                S->phf += incf;
                S->phs -= fm_floorf(S->phs);
                S->phf -= fm_floorf(S->phf);
            }
            cnt = cnt + 1u >= ENS_TICKS ? 0u : cnt + 1u;
            m[w] = ens_to16(0.5f * (hi + prev));
            tp0 += td0;
            tp1 += td1;
            tp2 += td2;
            t0 = rd(m, base - tp0);
            t1 = rd(m, base - tp1);
            t2 = rd(m, base - tp2);
            w = w + 1u >= ENS_LEN ? 0u : w + 1u;
            wl0 = wl1, wr0 = wr1;
            wl1 = 0.5f * t0 + 0.3f * t1 + 0.2f * t2;   /* each side's blend sums to 1: no level runs away */
            wr1 = 0.2f * t0 + 0.3f * t1 + 0.5f * t2;
            ol = 0.5f * (wl0 + wl1);
            orr = 0.5f * (wr0 + wr1);
        } else {
            ol = wl1;
            orr = wr1;
        }
        prev = hi;
        half ^= 1u;
        if (dep <= 0.0f && dep1 <= 0.0f) {   /* DEPTH 0: the dry voices, mono (exact) */
            x[i] = u;
            y[i] = u;
        } else {
            x[i] = u + dep * (ol - hi);
            y[i] = u + dep * (orr - hi);
        }
    }
    S->tp[0] = tp0, S->tp[1] = tp1, S->tp[2] = tp2, S->td[0] = td0, S->td[1] = td1, S->td[2] = td2;
    S->wl0 = fm_flush(wl0), S->wl1 = fm_flush(wl1), S->wr0 = fm_flush(wr0), S->wr1 = fm_flush(wr1);
    S->prev = fm_flush(prev);
    S->xl = fm_flush(xl);
    S->b1[0] = fm_flush(s11), S->b1[1] = fm_flush(s12), S->b2[0] = fm_flush(s21), S->b2[1] = fm_flush(s22);
    S->w = (uint16_t)w;
    S->half = (uint8_t)half;
    S->cnt = (uint8_t)cnt;
    S->dep = dep1;
    S->bod = bod1;
    if (in > 1e-6f)
        S->live = ENS_LIVE;
    else
        S->live = S->live > n ? S->live - n : 0u;
    if (!S->live) {                   /* rung out: the line is silent (16-bit, toward zero), the states too */
        S->wl0 = S->wl1 = S->wr0 = S->wr1 = S->prev = S->xl = 0.0f;
        S->b1[0] = S->b1[1] = S->b2[0] = S->b2[1] = 0.0f;
        return 0;
    }
    return 1;
}

const engine_post_t ENSEMBLE_POST = {ens_post_reset, ens_post_run, CT_ENSEMBLE_POST_PM};   /* (DEPTH 100:
                                                                                             * voice/cost_tables.h) */
