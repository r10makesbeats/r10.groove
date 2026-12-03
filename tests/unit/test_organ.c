/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ORGAN engine: its defaults sound; every knob at both ends, low and high notes, every rate and random mixes stay
 * finite, denormal-free and under full scale (all nine drawbars out with LEAK, CLICK and the percussion included);
 * each drawbar alone plays its own partial; the 8' is in tune A2..A5; the percussion strikes a group's first note
 * only, 2ND and 3RD at their partials, FAST shorter than SLOW; CLICK adds an onset; LEAK 0 is clean; every knob is
 * heard; a drawbar moved under a held note glides; the scanner (the post hook): OFF passes the dry exactly, V3 bends
 * the pitch more than V1, C3 beats against the dry, its output is bounded, its tail ends and reset silences. */
#include <math.h>
#ifndef M_PI                          /* (not in strict C99: glibc hides it) */
#define M_PI 3.14159265358979323846
#endif
#include "t.h"
#include "engines/organ.h"
#include "engines/osc.h"
#include "groove.h"
#include "fastmath.h"

#pragma GCC diagnostic ignored "-Wdouble-promotion"   /* (host-only double maths: the measurements) */
#pragma GCC diagnostic ignored "-Wfloat-conversion"

void test_organ(void);

typedef struct { float p[128]; } octx_t;

static int32_t oget(const void *c, uint32_t id) { return (int32_t)lrintf(((const octx_t *)c)->p[id & 127u]); }
static float ogetf(const void *c, uint32_t id) { return ((const octx_t *)c)->p[id & 127u]; }

static void odefaults(octx_t *c)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0.0f;
    for (i = 0; i < ORGAN_NPARAMS; i++)
        c->p[PID_ENGINE + i] = (float)ORGAN_PARAMS[i].def;
}

static void obars(octx_t *c, const char *bars)   /* a registration, "888000000" */
{
    uint32_t i;
    for (i = 0; i < ORGAN_DRAWBARS; i++)
        c->p[PID_ENGINE + ORGAN_DB16 + i] = (float)(bars[i] - '0');
}

static void oclean(octx_t *c)         /* no click, no leak, no percussion: the drawbars alone */
{
    c->p[PID_ENGINE + ORGAN_CLICK] = 0.0f;
    c->p[PID_ENGINE + ORGAN_LEAK] = 0.0f;
    c->p[PID_ENGINE + ORGAN_PERC] = ORGAN_PERC_OFF;
}

#define OCAP 44118u                   /* one second at 44.1 kHz */
static float grv_to_cap[OCAP];

typedef struct { float peak; int bad; } ostat_t;

/* a note held for hold frames then released, frames rendered in all (the control hook a tick, as the pool) */
static ostat_t orun(octx_t *c, uint8_t note, uint8_t vel, uint32_t legato, uint32_t rsh, uint32_t frames,
                    uint32_t hold)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u], f, i, k = ENGINE_CTL(rsh);
    engine_note_t n;
    ostat_t s = {0.0f, 0};
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        st[i] = 0;
    n.note = note, n.vel = vel, n.accent = 0, n.kit = 0, n.lane = 0;
    n.legato = (uint8_t)legato, n.rsv[0] = n.rsv[1] = 0;
    n.get = oget, n.getf = ogetf, n.ctx = c;
    engine_note_rate(&n, rsh);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    ORGAN_OPS.note_on(st, &n);
    for (f = 0; f + k <= frames && f + k <= OCAP; f += k) {
        float *b = grv_to_cap + f;
        if (f >= hold && f < hold + k)
            ORGAN_OPS.note_off(st);
        organ_control(st, &n);
        for (i = 0; i < k; i++)
            b[i] = 0.0f;
        ORGAN_OPS.render(st, b, k);
        for (i = 0; i < k; i++) {
            float a = fabsf(b[i]);
            if (b[i] != b[i] || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            s.peak = a > s.peak ? a : s.peak;
        }
    }
    for (; f < OCAP; f++)
        grv_to_cap[f] = 0.0f;
    return s;
}

/* the level (dB) of hz in the capture [at, at + n) at rate sr (Goertzel, a Hann window) */
static double odb(uint32_t at, uint32_t n, double hz, double sr)
{
    double w = 2.0 * M_PI * hz / sr, c = 2.0 * cos(w), s1 = 0.0, s2 = 0.0, p;
    uint32_t i;
    for (i = 0; i < n; i++) {
        double h = 0.5 - 0.5 * cos(2.0 * M_PI * (double)i / (double)n);
        double s = (double)grv_to_cap[at + i] * h + c * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    p = s1 * s1 + s2 * s2 - c * s1 * s2;
    return 10.0 * log10(p / ((double)n * n) + 1e-30);
}

static double orms(uint32_t at, uint32_t n)
{
    double e = 0.0;
    uint32_t i;
    for (i = at; i < at + n; i++)
        e += (double)grv_to_cap[i] * grv_to_cap[i];
    return sqrt(e / (double)n);
}

static float dsp_rand01_test(uint32_t *r)   /* [0, 1) */
{
    *r = *r * 1664525u + 1013904223u;
    return (float)(*r >> 8) * (1.0f / 16777216.0f);
}

static double hz_of(uint32_t note) { return 440.0 * pow(2.0, ((double)note - 69.0) / 12.0); }

/* the frequency of a near-sine in the capture by its rising zero crossings over [at, at + n) */
static double zc_hz(uint32_t at, uint32_t n, double sr)
{
    double first = -1.0, last = 0.0;
    uint32_t i, cnt = 0;
    for (i = at; i + 1u < at + n; i++)
        if (grv_to_cap[i] <= 0.0f && grv_to_cap[i + 1u] > 0.0f) {
            double t = (double)i + grv_to_cap[i] / (double)(grv_to_cap[i] - grv_to_cap[i + 1u]);
            if (first < 0.0)
                first = t;
            else
                cnt++;
            last = t;
        }
    return cnt ? sr * (double)cnt / (last - first) : 0.0;
}

static void test_basics(void)
{
    static const uint8_t NOTES[3] = {28, 60, 100};
    octx_t c;
    ostat_t s;
    uint32_t i, r, k, bad = 0, over = 0;
    uint32_t seed = 12345u;
    odefaults(&c);
    s = orun(&c, 57, 100, ENGINE_LEGATO_NONE, 0, 22050, 20000);
    CHECK(!s.bad && s.peak > 0.1f && s.peak <= 0.8f);
    printf("  organ: defaults (888000000, C3) peak %.3f\n", s.peak);
    /* every knob at both ends, on top of everything out (the loudest registration) */
    for (i = 0; i < ORGAN_NPARAMS; i++)
        for (k = 0; k < 2u; k++)
            for (r = 0; r < ENGINE_RATES; r++) {
                uint32_t nt;
                odefaults(&c);
                obars(&c, "888888888");
                c.p[PID_ENGINE + ORGAN_LEAK] = 100.0f;
                c.p[PID_ENGINE + ORGAN_CLICK] = 100.0f;
                c.p[PID_ENGINE + ORGAN_PERC] = ORGAN_PERC_3RD;
                c.p[PID_ENGINE + ORGAN_PLVL] = 100.0f;
                c.p[PID_ENGINE + i] = (float)(k ? ORGAN_PARAMS[i].max : ORGAN_PARAMS[i].min);
                for (nt = 0; nt < 3u; nt++) {
                    s = orun(&c, NOTES[nt], 127, ENGINE_LEGATO_NONE, r, 8820u >> r, 6000u >> r);
                    bad |= (uint32_t)s.bad;
                    over |= s.peak >= 1.0f;
                }
            }
    for (i = 0; i < 40u; i++) {       /* random mixes, LFO-fine values */
        odefaults(&c);
        for (k = 0; k < ORGAN_NPARAMS; k++) {
            float u = dsp_rand01_test(&seed);
            c.p[PID_ENGINE + k] = (float)ORGAN_PARAMS[k].min + u * (float)(ORGAN_PARAMS[k].max - ORGAN_PARAMS[k].min);
            if (ORGAN_PARAMS[k].fmt == PF_ENUM || k == ORGAN_OCT)
                c.p[PID_ENGINE + k] = floorf(c.p[PID_ENGINE + k] + 0.5f);
        }
        s = orun(&c, (uint8_t)(24u + i * 2u), (uint8_t)(1u + i * 3u), ENGINE_LEGATO_NONE, i % 3u, 6000u, 4000u);
        bad |= (uint32_t)s.bad;
        over |= s.peak >= 1.0f;
    }
    CHECK(!bad && !over);
}

static void test_drawbars(void)
{
    static const double MUL[ORGAN_DRAWBARS] = {0.5, 1.5, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0};
    octx_t c;
    uint32_t i, j, note, ok = 1;
    double f0 = hz_of(57), worst = 0.0;
    for (i = 0; i < ORGAN_DRAWBARS; i++) {   /* each drawbar alone: its partial, 30 dB over the others' */
        char reg[10] = "000000000";
        double own, other = -400.0;
        reg[i] = '8';
        odefaults(&c);
        oclean(&c);
        obars(&c, reg);
        orun(&c, 57, 100, ENGINE_LEGATO_NONE, 0, 22050, 22050);
        own = odb(4410, 8192, f0 * MUL[i], GROOVE_SR);
        for (j = 0; j < ORGAN_DRAWBARS; j++)
            if (j != i) {
                double d = odb(4410, 8192, f0 * MUL[j], GROOVE_SR);
                other = d > other ? d : other;
            }
        ok &= own > other + 30.0;
    }
    CHECK(ok);
    for (note = 45; note <= 81; note += 6) {   /* the 8' in tune, A2..A5 */
        double hz, ct;
        odefaults(&c);
        oclean(&c);
        obars(&c, "008000000");
        orun(&c, (uint8_t)note, 100, ENGINE_LEGATO_NONE, 0, 22050, 22050);
        hz = zc_hz(2205, 17640, GROOVE_SR);
        ct = fabs(1200.0 * log2(hz / hz_of(note)));
        worst = ct > worst ? ct : worst;
    }
    CHECK(worst < 3.0);
    printf("  organ: each drawbar its own partial; the 8' A2..A5 within %.3f cents\n", worst);
    {   /* the top: a 1' high up folds back an octave (the top wheel) and stays under Nyquist at every rate */
        uint32_t r;
        for (r = 0; r < ENGINE_RATES; r++) {
            ostat_t s;
            odefaults(&c);
            oclean(&c);
            obars(&c, "000000008");
            s = orun(&c, 100, 100, ENGINE_LEGATO_NONE, r, 8820u >> r, 8820u >> r);
            CHECK(!s.bad && s.peak < 0.8f);
        }
    }
}

static void test_perc_click_leak(void)
{
    octx_t c;
    double f0 = hz_of(57), base2, p2, h2, p3, fast, slow, a, b, c0, c1, l0, l1;
    odefaults(&c);
    oclean(&c);
    obars(&c, "008000000");
    orun(&c, 57, 100, ENGINE_LEGATO_NONE, 0, 22050, 22050);
    base2 = odb(441, 2048, 2.0 * f0, GROOVE_SR);
    c.p[PID_ENGINE + ORGAN_PERC] = ORGAN_PERC_2ND;
    orun(&c, 57, 100, ENGINE_LEGATO_NONE, 0, 22050, 22050);
    p2 = odb(441, 2048, 2.0 * f0, GROOVE_SR);
    a = odb(441, 2048, 2.0 * f0, GROOVE_SR);
    b = odb(13230, 2048, 2.0 * f0, GROOVE_SR);   /* 0.3 s on */
    fast = a - b;
    orun(&c, 57, 100, ENGINE_LEGATO_HELD, 0, 22050, 22050);   /* a later note of a held group: none */
    h2 = odb(441, 2048, 2.0 * f0, GROOVE_SR);
    c.p[PID_ENGINE + ORGAN_PDEC] = ORGAN_PDEC_SLOW;
    orun(&c, 57, 100, ENGINE_LEGATO_NONE, 0, 22050, 22050);
    slow = odb(441, 2048, 2.0 * f0, GROOVE_SR) - odb(13230, 2048, 2.0 * f0, GROOVE_SR);
    c.p[PID_ENGINE + ORGAN_PERC] = ORGAN_PERC_3RD;
    c.p[PID_ENGINE + ORGAN_PDEC] = ORGAN_PDEC_FAST;
    orun(&c, 57, 100, ENGINE_LEGATO_NONE, 0, 22050, 22050);
    p3 = odb(441, 2048, 3.0 * f0, GROOVE_SR) - odb(441, 2048, 2.0 * f0, GROOVE_SR);
    printf("  organ: PERC 2ND +%.1f dB at 4' (held group %.1f), 3RD's 2 2/3' over 4' %.1f dB; 0.3 s decay FAST %.1f, "
           "SLOW %.1f dB\n", p2 - base2, h2 - base2, p3, fast, slow);
    printf("  organ: (absolute: 4' without PERC %.1f, with %.1f, held group %.1f dB)\n", base2, p2, h2);
    CHECK(base2 < -80.0 && p2 > -35.0 && p2 > base2 + 40.0 && h2 < -80.0);
    CHECK(p3 > 40.0);
    CHECK(fast > slow + 10.0 && slow > 3.0);
    /* CLICK: an onset of noise (the first 5 ms' high band) over the sine's start */
    odefaults(&c);
    oclean(&c);
    obars(&c, "008000000");
    orun(&c, 45, 100, ENGINE_LEGATO_NONE, 0, 4410, 4410);
    c0 = odb(0, 256, 4000.0, GROOVE_SR);
    c.p[PID_ENGINE + ORGAN_CLICK] = 100.0f;
    orun(&c, 45, 100, ENGINE_LEGATO_NONE, 0, 4410, 4410);
    c1 = odb(0, 256, 4000.0, GROOVE_SR);
    CHECK(c1 > c0 + 30.0 && orms(2205, 2048) > 0.0);
    {   /* and it is soon over: 90 ms on, the click's band is gone (CLICK 100 % rings 64 ms since 2026-12-02) */
        double late = odb(3969, 256, 4000.0, GROOVE_SR);
        CHECK(late < c1 - 30.0);
    }
    /* LEAK: 0 clean (5f / 2 far down), up: there */
    odefaults(&c);
    oclean(&c);
    obars(&c, "008000000");
    orun(&c, 57, 100, ENGINE_LEGATO_NONE, 0, 22050, 22050);
    l0 = odb(4410, 8192, 2.5 * f0, GROOVE_SR) - odb(4410, 8192, f0, GROOVE_SR);
    c.p[PID_ENGINE + ORGAN_LEAK] = 100.0f;
    orun(&c, 57, 100, ENGINE_LEGATO_NONE, 0, 22050, 22050);
    l1 = odb(4410, 8192, 2.5 * f0, GROOVE_SR) - odb(4410, 8192, f0, GROOVE_SR);
    printf("  organ: CLICK +%.1f dB at the onset; LEAK 0 %.1f dB, 100 %% %.1f dB (5 f / 2 under the 8')\n", c1 - c0,
           l0, l1);
    CHECK(l0 < -90.0 && l1 > -45.0 && l1 < -5.0);   /* (100 %: a worn console's -10 dB since 2026-12-02) */
}

/* the rms difference of two captures of 0.3 s, against the first's rms */
static float grv_to_a[13230];
static double odiff(void)
{
    double e = 0.0, r = 0.0;
    uint32_t i;
    for (i = 0; i < 13230u; i++) {
        double d = (double)grv_to_cap[i] - grv_to_a[i];
        e += d * d;
        r += (double)grv_to_a[i] * grv_to_a[i];
    }
    return sqrt(e / (r + 1e-30));
}

static void test_audible(void)
{
    octx_t c;
    uint32_t i, k, ok = 1;
    for (i = 0; i < ORGAN_NPARAMS; i++) {
        double d;
        if (i == ORGAN_VIB)           /* (the scanner: the post hook, below) */
            continue;
        for (k = 0; k < 2u; k++) {
            odefaults(&c);
            obars(&c, "868000000");
            c.p[PID_ENGINE + ORGAN_PERC] = i == ORGAN_PERC ? (float)(k ? 2 : 0) : ORGAN_PERC_2ND;
            c.p[PID_ENGINE + i] = (float)(k ? ORGAN_PARAMS[i].max : ORGAN_PARAMS[i].min);
            orun(&c, 57, 100, ENGINE_LEGATO_NONE, 0, 13230, 13230);
            if (!k) {
                uint32_t j;
                for (j = 0; j < 13230u; j++)
                    grv_to_a[j] = grv_to_cap[j];
            }
        }
        d = odiff();
        if (d < 0.02) {
            printf("  organ: %s barely heard (%.4f)\n", ORGAN_PARAMS[i].name, d);
            ok = 0;
        }
    }
    CHECK(ok);
}

/* a drawbar moved under a held note: the 4' from 0 to 8 at 0.2 s glides in, no step */
static void test_glide(void)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f, i;
    octx_t c;
    engine_note_t n;
    float prev = 0.0f, jump = 0.0f, pk = 0.0f;
    odefaults(&c);
    oclean(&c);
    obars(&c, "008000000");
    n.note = 45, n.vel = 100, n.accent = 0, n.kit = 0, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = oget, n.getf = ogetf, n.ctx = &c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    ORGAN_OPS.note_on(st, &n);
    for (f = 0; f < 17640u; f += GROOVE_CTL) {
        float b[GROOVE_CTL] = {0};
        if (f == 8820u - 8820u % GROOVE_CTL)
            c.p[PID_ENGINE + ORGAN_DB4] = 8.0f;
        organ_control(st, &n);
        ORGAN_OPS.render(st, b, GROOVE_CTL);
        for (i = 0; i < GROOVE_CTL; i++) {
            float d = fabsf(b[i] - prev);
            if (f > 441u)
                jump = d > jump ? d : jump;
            pk = fabsf(b[i]) > pk ? fabsf(b[i]) : pk;
            prev = b[i];
        }
    }
    /* the steepest slope of 8' + 4' at full level: 2 pi (f + 2 * 2f) / sr x the weights, with room */
    CHECK(jump < 0.08f && pk > 0.2f);
}

/* ------------------------------------------------------------- the scanner --- */
static uint32_t grv_to_post[ENGINE_POST_BYTES / 4u];
static float grv_to_x[GROOVE_BLOCK], grv_to_y[GROOVE_BLOCK];

/* a sine (hz, level) through the scanner at mode, nb blocks into the capture; returns the last run's result */
static int scan(uint32_t mode, double hz, float lvl, uint32_t nb, int fresh)
{
    octx_t c;
    uint32_t b, i;
    int r = 0;
    odefaults(&c);
    c.p[PID_ENGINE + ORGAN_VIB] = (float)mode;
    if (fresh)
        ORGAN_POST.reset(grv_to_post);
    for (b = 0; b < nb; b++) {
        for (i = 0; i < GROOVE_BLOCK; i++)
            grv_to_x[i] = lvl * (float)sin(2.0 * M_PI * hz * (double)(b * GROOVE_BLOCK + i) / GROOVE_SR);
        r = ORGAN_POST.run(grv_to_post, grv_to_x, grv_to_y, GROOVE_BLOCK, ogetf, &c);
        for (i = 0; i < GROOVE_BLOCK && b * GROOVE_BLOCK + i < OCAP; i++)
            grv_to_cap[b * GROOVE_BLOCK + i] = grv_to_x[i];
    }
    return r;
}

/* the pitch's swing: the largest / smallest of the zero-crossing frequency over 20 ms windows */
static double swing(void)
{
    double lo = 1e9, hi = 0.0;
    uint32_t at;
    for (at = 4410; at + 882u < 40000u; at += 441u) {
        double f = zc_hz(at, 882, GROOVE_SR);
        lo = f < lo ? f : lo;
        hi = f > hi ? f : hi;
    }
    return hi / lo;
}

/* the level's swing: the largest / smallest peak over 5 ms windows */
static double beat(void)
{
    double lo = 1e9, hi = 0.0;
    uint32_t at, i;
    for (at = 4410; at + 220u < 40000u; at += 220u) {
        double p = 0.0;
        for (i = at; i < at + 220u; i++)
            p = fabs(grv_to_cap[i]) > p ? fabs(grv_to_cap[i]) : p;
        lo = p < lo ? p : lo;
        hi = p > hi ? p : hi;
    }
    return hi / (lo + 1e-9);
}

static void test_post(void)
{
    octx_t c;
    uint32_t b, i, exact = 1, bad = 0, seed = 777u, ended = 0;
    double sv1, sv3, bc3, bv3;
    float pk = 0.0f;
    odefaults(&c);
    c.p[PID_ENGINE + ORGAN_VIB] = ORGAN_VIB_OFF;
    ORGAN_POST.reset(grv_to_post);
    for (b = 0; b < 20u; b++) {       /* OFF: the dry exactly, both sides */
        float keep[GROOVE_BLOCK];
        for (i = 0; i < GROOVE_BLOCK; i++)
            keep[i] = grv_to_x[i] = dsp_rand01_test(&seed) - 0.5f;
        ORGAN_POST.run(grv_to_post, grv_to_x, grv_to_y, GROOVE_BLOCK, ogetf, &c);
        for (i = 0; i < GROOVE_BLOCK; i++)
            exact &= grv_to_x[i] == keep[i] && grv_to_y[i] == keep[i];
    }
    CHECK(exact);
    scan(ORGAN_VIB_V1, 1000.0, 0.5f, 160, 1);
    sv1 = swing();
    scan(ORGAN_VIB_V3, 1000.0, 0.5f, 160, 1);
    sv3 = swing();
    bv3 = beat();
    scan(ORGAN_VIB_C3, 1000.0, 0.5f, 160, 1);
    bc3 = beat();
    printf("  organ: scanner pitch swing V1 %.2f %%, V3 %.2f %%; level swing V3 x%.2f, C3 x%.2f\n",
           (sv1 - 1.0) * 100.0, (sv3 - 1.0) * 100.0, bv3, bc3);
    CHECK(sv3 > 1.015 && sv1 > 1.003 && sv3 > sv1 * 1.01);
    CHECK(bv3 < 1.1 && bc3 > 1.3);
    /* bounded: full-scale noise through every mode, switched every block */
    ORGAN_POST.reset(grv_to_post);
    for (b = 0; b < 140u; b++) {
        c.p[PID_ENGINE + ORGAN_VIB] = (float)(b % ORGAN_VIBS);
        for (i = 0; i < GROOVE_BLOCK; i++)
            grv_to_x[i] = 2.0f * dsp_rand01_test(&seed) - 1.0f;
        ORGAN_POST.run(grv_to_post, grv_to_x, grv_to_y, GROOVE_BLOCK, ogetf, &c);
        for (i = 0; i < GROOVE_BLOCK; i++) {
            bad |= grv_to_x[i] != grv_to_x[i] || grv_to_y[i] != grv_to_y[i];
            pk = fabsf(grv_to_x[i]) > pk ? fabsf(grv_to_x[i]) : pk;
        }
    }
    CHECK(!bad && pk <= 1.0f);
    /* the tail: silence in, it says so within a few blocks; reset: silent at once */
    c.p[PID_ENGINE + ORGAN_VIB] = ORGAN_VIB_C3;
    for (b = 0; b < 8u && !ended; b++) {
        for (i = 0; i < GROOVE_BLOCK; i++)
            grv_to_x[i] = 0.0f;
        ended = !ORGAN_POST.run(grv_to_post, grv_to_x, grv_to_y, GROOVE_BLOCK, ogetf, &c);
    }
    CHECK(ended && b <= 3u);
    scan(ORGAN_VIB_V3, 300.0, 0.5f, 4, 1);
    ORGAN_POST.reset(grv_to_post);
    {
        float m = 0.0f;
        int r;
        for (i = 0; i < GROOVE_BLOCK; i++)
            grv_to_x[i] = 0.0f;
        r = ORGAN_POST.run(grv_to_post, grv_to_x, grv_to_y, GROOVE_BLOCK, ogetf, &c);
        for (i = 0; i < GROOVE_BLOCK; i++)
            m = fabsf(grv_to_x[i]) + fabsf(grv_to_y[i]) > m ? fabsf(grv_to_x[i]) + fabsf(grv_to_y[i]) : m;
        CHECK(!r && m == 0.0f);
    }
}

void test_organ(void)
{
    osc_init();
    test_basics();
    test_drawbars();
    test_perc_click_leak();
    test_audible();
    test_glide();
    test_post();
}
