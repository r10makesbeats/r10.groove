/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ENSEMBLE engine: the voice sounds at its defaults; every knob at both ends, low and high notes and random
 * mixes stay finite, denormal-free and under full scale; it is in tune from A2 to A5; every knob changes the sound;
 * VIOLIN and CELLO are different sections by the numbers (brightness, the 4' share); the control hook moves TONE
 * under a held note without a step. The post (the per-track ensemble): DEPTH 0 is the dry voices exactly (mono),
 * DEPTH widens (left and right decorrelate) and modulates (a sine's period wobbles), RATE sets how fast, BODY and
 * DEPTH change the sound, no setting runs the level away, its tail ends and run says so, reset silences it. */
#include <math.h>
#include "t.h"

#pragma GCC diagnostic ignored "-Wdouble-promotion"   /* (host-only double maths: the measurements) */
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#include "engines/ensemble.h"
#include "groove.h"
#include "fastmath.h"

void test_ensemble(void);

typedef struct { int32_t p[128]; } ectx_t;

static int32_t eget(const void *c, uint32_t id) { return ((const ectx_t *)c)->p[id & 127u]; }
static float egetf(const void *c, uint32_t id) { return (float)((const ectx_t *)c)->p[id & 127u]; }

static void edefaults(ectx_t *c)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    for (i = 0; i < ENS_NPARAMS; i++)
        c->p[PID_ENGINE + i] = ENSEMBLE_PARAMS[i].def;
}

#define ECAP 88235u                   /* two seconds */
static float grv_te[ECAP], grv_te2[ECAP], grv_tl[ECAP], grv_tr[ECAP];

typedef struct { float peak; int bad; } estat_t;

/* a note held for frames (the control hook once a tick, as the pool calls it) into cap at rate rsh */
static estat_t erun(const ectx_t *c, uint8_t note, uint32_t rsh, uint32_t frames, float *cap)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f, i, k = ENGINE_CTL(rsh);
    engine_note_t n;
    estat_t s = {0.0f, 0};
    n.note = note, n.vel = 100, n.accent = 0, n.kit = 0, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = eget, n.getf = egetf, n.ctx = c;
    engine_note_rate(&n, rsh);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    ENSEMBLE_OPS.note_on(st, &n);
    for (f = 0; f + k <= frames; f += k) {
        float b[GROOVE_CTL];
        ensemble_control(st, &n);
        for (i = 0; i < k; i++)
            b[i] = 0.0f;
        ENSEMBLE_OPS.render(st, b, k);
        for (i = 0; i < k; i++) {
            float a = fabsf(b[i]);
            if (b[i] != b[i] || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            s.peak = a > s.peak ? a : s.peak;
            if (cap && f + i < ECAP)
                cap[f + i] = b[i];
        }
    }
    ENSEMBLE_OPS.note_off(st);
    return s;
}

static double rms(const float *x, uint32_t a, uint32_t n)
{
    double s = 0.0;
    uint32_t i;
    for (i = a; i < a + n; i++)
        s += (double)x[i] * x[i];
    return sqrt(s / n);
}

/* how different two captures are: the difference's energy over the first's */
static double diff(const float *a, const float *b, uint32_t from, uint32_t n)
{
    double d = 0.0, e = 1e-30;
    uint32_t i;
    for (i = from; i < from + n; i++) {
        d += ((double)a[i] - b[i]) * ((double)a[i] - b[i]);
        e += (double)a[i] * a[i];
    }
    return d / e;
}

/* brightness: the first difference's RMS over the signal's (rises with the spectral centroid) */
static double bright(const float *x, uint32_t a, uint32_t n)
{
    double d = 0.0, e = 1e-30;
    uint32_t i;
    for (i = a + 1u; i < a + n; i++) {
        d += ((double)x[i] - x[i - 1u]) * ((double)x[i] - x[i - 1u]);
        e += (double)x[i] * x[i];
    }
    return sqrt(d / e);
}

static double goertzel(const float *x, uint32_t a, uint32_t n, double hz, double sr)
{
    double w = 2.0 * 3.14159265358979 * hz / sr, c = 2.0 * cos(w), s1 = 0.0, s2 = 0.0;
    uint32_t i;
    for (i = 0; i < n; i++) {
        double h = 0.5 - 0.5 * cos(2.0 * 3.14159265358979 * (double)i / (double)n);
        double s = (double)x[a + i] * h + c * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    return sqrt(s1 * s1 + s2 * s2 - c * s1 * s2);
}

/* the period nearest p0 (frames) by normalised autocorrelation, with a parabolic peak */
static double period(const float *x, uint32_t at, uint32_t w, double p0)
{
    int32_t lo = (int32_t)(p0 * 0.9), hi = (int32_t)(p0 * 1.1) + 1, L, best = lo;
    double r[1024], rb = -2.0;
    for (L = lo; L <= hi && L - lo < 1024; L++) {
        double s = 0.0, e0 = 1e-30, e1 = 1e-30;
        uint32_t i;
        for (i = at; i < at + w; i++) {
            s += (double)x[i] * x[i + (uint32_t)L];
            e0 += (double)x[i] * x[i];
            e1 += (double)x[i + (uint32_t)L] * x[i + (uint32_t)L];
        }
        r[L - lo] = s / sqrt(e0 * e1);
        if (r[L - lo] > rb)
            rb = r[L - lo], best = L;
    }
    if (best > lo && best < hi) {
        double a = r[best - 1 - lo], b = r[best - lo], c = r[best + 1 - lo], d = a - 2.0 * b + c;
        return (double)best + (d < 0.0 ? 0.5 * (a - c) / d : 0.0);
    }
    return (double)best;
}

static uint32_t rng_s = 0x2468ACEu;
static uint32_t rnd(uint32_t n)
{
    rng_s = rng_s * 1664525u + 1013904223u;
    return (rng_s >> 8) % n;
}

static void test_voice_ranges(void)
{
    ectx_t c;
    estat_t s;
    uint32_t id, k, bad = 0;
    float worst = 0.0f, quiet = 1.0f;
    edefaults(&c);
    s = erun(&c, 57, 0, 22050, grv_te);
    CHECK(!s.bad && s.peak > 0.2f && s.peak <= 0.8f);
    printf("  ensemble: defaults peak %.3f\n", s.peak);
    for (id = 0; id < ENS_NPARAMS; id++)
        for (k = 0; k < 2u; k++) {
            uint32_t note;
            edefaults(&c);
            c.p[id] = k ? ENSEMBLE_PARAMS[id].max : ENSEMBLE_PARAMS[id].min;
            for (note = 24; note <= 108; note += 21) {
                uint32_t r;
                for (r = 0; r < ENGINE_RATES; r++) {
                    s = erun(&c, (uint8_t)note, r, 4096, 0);
                    bad |= (uint32_t)s.bad;
                    worst = s.peak > worst ? s.peak : worst;
                }
            }
        }
    for (k = 0; k < 60u; k++) {      /* random mixes */
        edefaults(&c);
        for (id = 0; id < ENS_NPARAMS; id++)
            c.p[id] = ENSEMBLE_PARAMS[id].min + (int32_t)rnd((uint32_t)(ENSEMBLE_PARAMS[id].max - ENSEMBLE_PARAMS[id].min + 1));
        s = erun(&c, (uint8_t)(24u + rnd(85u)), rnd(3u), 4096, 0);
        bad |= (uint32_t)s.bad;
        worst = s.peak > worst ? s.peak : worst;
        if (c.p[ENS_VIOLIN] + c.p[ENS_VIOLA] + c.p[ENS_CELLO] >= 100 && s.peak < quiet)
            quiet = s.peak;
    }
    printf("  ensemble: loudest voice anywhere %.3f, quietest full blend %.3f\n", worst, quiet);
    CHECK(!bad && worst <= 0.8f && quiet > 0.05f);
}

static void test_tune(void)
{
    static const uint8_t NOTES[4] = {45, 57, 69, 81};
    ectx_t c;
    uint32_t i;
    double w = 0.0;
    edefaults(&c);
    for (i = 0; i < 4u; i++) {
        double f0 = 440.0 * pow(2.0, ((double)NOTES[i] - 69.0) / 12.0), sr = (double)ENGINE_SR[0], p, ct;
        erun(&c, NOTES[i], 0, 22050, grv_te);
        p = period(grv_te, 4000, 4000, sr / f0);
        ct = 1200.0 * log2(sr / p / f0);
        CHECK(fabs(ct) < 3.0);
        w = fabs(ct) > w ? fabs(ct) : w;
    }
    printf("  ensemble: in tune A2..A5, worst %.2f cents\n", w);
}

static void test_knobs(void)
{
    static const uint32_t IDS[] = {ENS_VIOLIN, ENS_VIOLA, ENS_CELLO, ENS_TONE, ENS_OCT};
    ectx_t c;
    uint32_t i;
    double vb, cb, v42, c42;
    for (i = 0; i < sizeof IDS / sizeof IDS[0]; i++) {
        double d;
        edefaults(&c);
        if (IDS[i] == ENS_VIOLA)      /* (a section against a different one: VIOLA beside the VIOLIN alone) */
            c.p[ENS_VIOLIN] = 100, c.p[ENS_CELLO] = 0;
        c.p[IDS[i]] = ENSEMBLE_PARAMS[IDS[i]].min;
        erun(&c, 57, 0, 8192, grv_te);
        c.p[IDS[i]] = ENSEMBLE_PARAMS[IDS[i]].max;
        erun(&c, 57, 0, 8192, grv_te2);
        d = diff(grv_te, grv_te2, 2048, 6000);
        CHECK(d > 0.02);
        if (d <= 0.02)
            printf("  ensemble: %s barely changes the sound (%.4f)\n", ENSEMBLE_PARAMS[IDS[i]].name, d);
    }
    /* the sections: VIOLIN alone brighter, its 4' share higher, than CELLO alone */
    edefaults(&c);
    c.p[ENS_VIOLIN] = 100, c.p[ENS_VIOLA] = 0, c.p[ENS_CELLO] = 0;
    erun(&c, 57, 0, 16384, grv_te);
    edefaults(&c);
    c.p[ENS_VIOLIN] = 0, c.p[ENS_VIOLA] = 0, c.p[ENS_CELLO] = 100;
    erun(&c, 57, 0, 16384, grv_te2);
    vb = bright(grv_te, 4096, 8192);
    cb = bright(grv_te2, 4096, 8192);
    v42 = goertzel(grv_te, 4096, 8192, 440.0, ENGINE_SR[0]) / goertzel(grv_te, 4096, 8192, 220.0, ENGINE_SR[0]);
    c42 = goertzel(grv_te2, 4096, 8192, 440.0, ENGINE_SR[0]) / goertzel(grv_te2, 4096, 8192, 220.0, ENGINE_SR[0]);
    printf("  ensemble: VIOLIN brightness %.3f, 2nd / 1st %.2f; CELLO %.3f, %.2f; RMS %.3f / %.3f\n", vb, v42, cb, c42,
           rms(grv_te, 4096, 8192), rms(grv_te2, 4096, 8192));
    CHECK(vb > 1.6 * cb && v42 > 2.0 * c42);
    CHECK(fabs(20.0 * log10(rms(grv_te, 4096, 8192) / rms(grv_te2, 4096, 8192))) < 4.0);   /* one loudness */
}

/* TONE swept by the control hook under a held note: no step from one sample to the next past a saw's own */
static void test_ramp(void)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f, i;
    ectx_t c;
    engine_note_t n;
    float last = 0.0f, jump = 0.0f, steady = 0.0f, b[GROOVE_CTL];
    edefaults(&c);
    c.p[ENS_TONE] = 0;
    n.note = 45, n.vel = 100, n.accent = 0, n.kit = 0, n.lane = 0, n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = eget, n.getf = egetf, n.ctx = &c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    ENSEMBLE_OPS.note_on(st, &n);
    for (f = 0; f < 200u; f++) {
        if (f == 100u)
            c.p[ENS_TONE] = 100;      /* a jump of the knob: the render ramps it over the tick */
        ensemble_control(st, &n);
        for (i = 0; i < GROOVE_CTL; i++)
            b[i] = 0.0f;
        ENSEMBLE_OPS.render(st, b, GROOVE_CTL);
        for (i = 0; i < GROOVE_CTL; i++) {
            float d = fabsf(b[i] - last);
            if (f >= 98u && f <= 102u)   /* around the jump */
                jump = d > jump ? d : jump;
            else if (f > 150u)        /* settled at TONE 100: the saw's own edges */
                steady = d > steady ? d : steady;
            last = b[i];
        }
    }
    CHECK(jump <= steady * 1.05f && steady > 0.1f);
}

/* --------------------------------------------------------------- post --- */
static uint32_t grv_tpm[ENGINE_POST_BYTES / 4u];

/* a 4-note saw chord (the voices at the defaults, summed) into grv_te */
static void chord(void)
{
    static const uint8_t CH[4] = {48, 55, 60, 64};
    ectx_t c;
    uint32_t k, i;
    edefaults(&c);
    for (i = 0; i < ECAP; i++)
        grv_te2[i] = 0.0f;
    for (k = 0; k < 4u; k++) {
        erun(&c, CH[k], 0, ECAP, grv_te);
        for (i = 0; i < ECAP; i++)
            grv_te2[i] += 0.5f * grv_te[i];
    }
    for (i = 0; i < ECAP; i++)
        grv_te[i] = grv_te2[i];
}

/* the post over src (n frames, block by block) into grv_tl / grv_tr; returns the last block's run result */
static int post(const ectx_t *c, const float *src, uint32_t n, int fresh)
{
    uint32_t f, i;
    int r = 1;
    if (fresh)
        ENSEMBLE_POST.reset(grv_tpm);
    for (f = 0; f < n; f += GROOVE_BLOCK) {
        uint32_t m = n - f < GROOVE_BLOCK ? n - f : GROOVE_BLOCK;
        for (i = 0; i < m; i++)
            grv_tl[f + i] = src ? src[f + i] : 0.0f;
        r = ENSEMBLE_POST.run(grv_tpm, grv_tl + f, grv_tr + f, m, egetf, c);
    }
    return r;
}

static double corr(const float *a, const float *b, uint32_t at, uint32_t n)
{
    double s = 0.0, ea = 1e-30, eb = 1e-30;
    uint32_t i;
    for (i = at; i < at + n; i++) {
        s += (double)a[i] * b[i];
        ea += (double)a[i] * a[i];
        eb += (double)b[i] * b[i];
    }
    return s / sqrt(ea * eb);
}

static float peak(const float *x, uint32_t at, uint32_t n)
{
    float p = 0.0f;
    uint32_t i;
    for (i = at; i < at + n; i++)
        p = fabsf(x[i]) > p ? fabsf(x[i]) : p;
    return p;
}

/* a sine's zero-crossing periods through the post's left: their spread (frames), and how often the smoothed series
 * crosses its mean (the wobble's speed) */
static void wobble(const ectx_t *c, double *spread, uint32_t *cross)
{
    static double per[4096];
    uint32_t i, np = 0, k;
    double last = -1.0, mean = 0.0, var = 0.0, prev = 0.0;
    for (i = 0; i < ECAP; i++)
        grv_te2[i] = 0.3f * sinf(2.0f * 3.14159265f * 1000.0f * (float)i / ENGINE_SR[0]);
    post(c, grv_te2, ECAP, 1);
    for (i = 4410u; i + 1u < ECAP && np < 4096u; i++)
        if (grv_tl[i] <= 0.0f && grv_tl[i + 1u] > 0.0f) {
            double t = (double)i + grv_tl[i] / (grv_tl[i] - grv_tl[i + 1u]);
            if (last >= 0.0)
                per[np++] = t - last;
            last = t;
        }
    for (i = 0; i < np; i++)
        mean += per[i] / np;
    for (i = 0; i < np; i++)
        var += (per[i] - mean) * (per[i] - mean) / np;
    *spread = sqrt(var);
    *cross = 0;
    for (i = 8; i < np; i++) {        /* an 8-period average (8 ms) against the mean */
        double a = 0.0;
        for (k = 0; k < 8u; k++)
            a += per[i - k] / 8.0;
        if (i > 8u && (a - mean) * (prev - mean) < 0.0)
            (*cross)++;
        prev = a;
    }
}

static void test_post(void)
{
    ectx_t c;
    uint32_t i, same = 1, mono = 1, f;
    float pin, pout, pmax = 0.0f;
    double cr0, cr1, sp0, sp1, spm, d;
    uint32_t xl, xh, xm;
    int r = 1;
    chord();
    pin = peak(grv_te, 8820, ECAP - 8820);
    /* DEPTH 0, BODY 0: the dry voices exactly, mono */
    edefaults(&c);
    c.p[ENS_DEPTH] = 0, c.p[ENS_BODY] = 0;
    post(&c, grv_te, ECAP, 1);
    for (i = 0; i < ECAP; i++) {
        same &= grv_tl[i] == grv_te[i];
        mono &= grv_tr[i] == grv_tl[i];
    }
    CHECK(same && mono);
    c.p[ENS_BODY] = 100;              /* BODY on, DEPTH 0: still mono */
    post(&c, grv_te, ECAP, 1);
    for (i = 0, mono = 1; i < ECAP; i++)
        mono &= grv_tr[i] == grv_tl[i];
    CHECK(mono);
    d = diff(grv_te, grv_tl, 8820, 40000);
    CHECK(d > 0.01);                  /* BODY is heard */
    /* DEPTH: wide (left and right decorrelate) and bounded at every depth, BODY 0 */
    edefaults(&c);
    c.p[ENS_BODY] = 0;
    c.p[ENS_DEPTH] = 0;
    post(&c, grv_te, ECAP, 1);
    cr0 = corr(grv_tl, grv_tr, 8820, 60000);
    for (i = 10; i <= 100u; i += 30u) {
        c.p[ENS_DEPTH] = (int32_t)i;
        post(&c, grv_te, ECAP, 1);
        pout = peak(grv_tl, 8820, ECAP - 8820);
        pout = peak(grv_tr, 8820, ECAP - 8820) > pout ? peak(grv_tr, 8820, ECAP - 8820) : pout;
        pmax = pout > pmax ? pout : pmax;
    }
    cr1 = corr(grv_tl, grv_tr, 8820, 60000);
    d = diff(grv_te, grv_tl, 8820, 60000);
    printf("  ensemble post: L/R correlation %.3f at DEPTH 0, %.3f at 100; chord peak %.3f in, %.3f out (%+.2f dB)\n",
           cr0, cr1, pin, pmax, 20.0 * log10(pmax / pin));
    CHECK(cr0 > 0.9999 && cr1 < 0.97 && d > 0.05);
    CHECK(pmax <= pin * 1.122f);      /* +1 dB at most */
    /* BODY at full and every knob at both ends: finite and bounded */
    for (f = 0; f < 3u; f++) {
        uint32_t id = f == 0 ? ENS_BODY : f == 1 ? ENS_RATE : ENS_DEPTH, k;
        for (k = 0; k < 2u; k++) {
            edefaults(&c);
            c.p[id] = k ? ENSEMBLE_PARAMS[id].max : ENSEMBLE_PARAMS[id].min;
            post(&c, grv_te, ECAP, 1);
            for (i = 0; i < ECAP; i++)
                CHECK(grv_tl[i] == grv_tl[i] && grv_tr[i] == grv_tr[i]);
            pout = peak(grv_tl, 0, ECAP) > peak(grv_tr, 0, ECAP) ? peak(grv_tl, 0, ECAP) : peak(grv_tr, 0, ECAP);
            CHECK(pout <= pin * 1.45f);
        }
    }
    /* modulation: a 1 kHz sine's period wobbles at DEPTH 100, not at 0; RATE sets its speed */
    edefaults(&c);
    c.p[ENS_BODY] = 0;
    c.p[ENS_DEPTH] = 0;
    wobble(&c, &sp0, &xm);
    c.p[ENS_DEPTH] = 100;
    c.p[ENS_RATE] = 45;               /* (0.15 Hz, the slowest before 0.2.23: the new bottom barely moves in the capture) */
    wobble(&c, &sp1, &xl);
    c.p[ENS_RATE] = 127;
    wobble(&c, &spm, &xh);
    printf("  ensemble post: a sine's period spread %.4f frames dry, %.3f / %.3f at DEPTH 100 (RATE 0.15 Hz / max); "
           "wobble crossings %u / %u\n", sp0, sp1, spm, xl, xh);
    CHECK(sp0 < 0.01 && sp1 > 0.05 && spm > 0.05);
    CHECK(xh > 2u * xl && xl >= 2u);
    /* the tail: rings out, run says 0, silent after */
    edefaults(&c);
    post(&c, grv_te, 22050, 1);
    for (f = 0; f < 40u && r; f++)
        r = post(&c, 0, GROOVE_BLOCK, 0);
    CHECK(!r && f <= 4u);
    post(&c, 0, GROOVE_BLOCK, 0);
    CHECK(peak(grv_tl, 0, GROOVE_BLOCK) == 0.0f && peak(grv_tr, 0, GROOVE_BLOCK) == 0.0f);
    /* reset: silent from a loud line */
    post(&c, grv_te, 22050, 1);
    ENSEMBLE_POST.reset(grv_tpm);
    r = post(&c, 0, GROOVE_BLOCK, 0);
    CHECK(!r && peak(grv_tl, 0, GROOVE_BLOCK) == 0.0f && peak(grv_tr, 0, GROOVE_BLOCK) == 0.0f);
}

void test_ensemble(void)
{
    test_voice_ranges();
    test_tune();
    test_knobs();
    test_ramp();
    test_post();
}
