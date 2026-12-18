/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The SUB engine: it sounds at its defaults; every knob at both ends, low and high notes, soft and hard, every rate
 * and random mixes stay finite, denormal-free, audible and under full scale; it is in tune from A1 to A3 at all
 * three rates; every knob changes the sound; WAVE goes from a pure sine to strong odd harmonics, HARM brings the 2nd
 * and 3rd up, DRIVE 0 is the clean path and above it adds harmonics at the same peak; DROP starts high and settles;
 * a SLIDE glides to the new note (midway between, there by GLIDE) without a step, GLIDE 0 jumps; RETRIG strikes a
 * new click, SLIDE none; live WAVE moves (an LFO) ramp without a step. */
#include <math.h>
#ifndef M_PI                          /* (not in strict C99: glibc hides it) */
#define M_PI 3.14159265358979323846
#endif
#include "t.h"

#pragma GCC diagnostic ignored "-Wdouble-promotion"   /* (host-only double maths: the measurements) */
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#include "engines/sub.h"
#include "groove.h"

void test_sub(void);

typedef struct { int32_t p[128]; int wobble; uint32_t tick; } sctx_t;

static int32_t sget(const void *c, uint32_t id) { return ((const sctx_t *)c)->p[id & 127u]; }
/* getf: the base, or (wobble) WAVE thrown between its ends every tick (a square LFO at full depth) */
static float sgetf(const void *c, uint32_t id)
{
    const sctx_t *x = (const sctx_t *)c;
    if (x->wobble && id == PID_ENGINE + SUB_WAVE)
        return (x->tick & 1u) ? 100.0f : 0.0f;
    return (float)x->p[id & 127u];
}

static void sdefaults(sctx_t *c)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    for (i = 0; i < SUB_NPARAMS; i++)
        c->p[PID_ENGINE + i] = SUB_PARAMS[i].def;
    c->wobble = 0;
    c->tick = 0;
}

static void sset(sctx_t *c, uint32_t id, int32_t v) { c->p[PID_ENGINE + id] = v; }

static engine_note_t snote(sctx_t *c, uint8_t note, uint8_t vel, uint32_t rsh, uint8_t legato)
{
    engine_note_t n;
    n.note = note, n.vel = vel, n.accent = 0, n.kit = 0, n.lane = 0;
    n.legato = legato, n.rsv[0] = n.rsv[1] = 0;
    n.get = sget;
    n.getf = sgetf;
    n.ctx = c;
    engine_note_rate(&n, rsh);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    return n;
}

#define SCAP 44100u
static float grv_ts_cap[SCAP], grv_ts_b[SCAP];

typedef struct { float peak; int bad; } sstat_t;

/* frames of the voice into to (at its rate), the control hook once a tick */
static sstat_t srun(uint32_t *st, sctx_t *c, const engine_note_t *n, float *to, uint32_t frames)
{
    uint32_t k = ENGINE_CTL(n->rsh), f, i;
    sstat_t s = {0.0f, 0};
    for (f = 0; f + k <= frames; f += k) {
        sub_control(st, n);
        c->tick++;
        for (i = 0; i < k; i++)
            to[f + i] = 0.0f;
        SUB_OPS.render(st, to + f, k);
        for (i = 0; i < k; i++) {
            float x = to[f + i], a = fabsf(x);
            if (x != x || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            s.peak = a > s.peak ? a : s.peak;
        }
    }
    return s;
}

static void sclear(uint32_t *st)
{
    uint32_t i;
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        st[i] = 0;
}

/* a fresh note: frames of it into to */
static sstat_t splay(sctx_t *c, uint8_t note, uint8_t vel, uint32_t rsh, float *to, uint32_t frames)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u];
    engine_note_t n = snote(c, note, vel, rsh, ENGINE_LEGATO_NONE);
    sclear(st);
    SUB_OPS.note_on(st, &n);
    return srun(st, c, &n, to, frames);
}

/* the frequency over [a, a + len) by the rising zero crossings (interpolated), Hz at rate sr */
static double sfreq(const float *x, uint32_t a, uint32_t len, double sr)
{
    double first = -1.0, last = -1.0;
    uint32_t i, cnt = 0;
    for (i = a + 1u; i < a + len; i++)
        if (x[i - 1u] < 0.0f && x[i] >= 0.0f) {
            double t = (double)(i - 1u) + (double)x[i - 1u] / ((double)x[i - 1u] - (double)x[i]);
            if (first < 0.0)
                first = t;
            last = t;
            cnt++;
        }
    return cnt > 1u ? (double)(cnt - 1u) * sr / (last - first) : 0.0;
}

/* the level of harmonic k of f0 in x[a .. a + len) (Goertzel, Hann), linear */
static double samp(const float *x, uint32_t a, uint32_t len, double f, double sr)
{
    double w = 2.0 * M_PI * f / sr, cw = 2.0 * cos(w), s1 = 0.0, s2 = 0.0;
    uint32_t i;
    for (i = 0; i < len; i++) {
        double h = 0.5 - 0.5 * cos(2.0 * M_PI * (double)i / (double)len), s = x[a + i] * h + cw * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    return sqrt(fmax(s1 * s1 + s2 * s2 - cw * s1 * s2, 0.0)) / (0.25 * (double)len);
}

static double sdb(double a, double ref) { return 20.0 * log10((a + 1e-12) / (ref + 1e-12)); }

static double sdiff(const float *a, const float *b, uint32_t n)
{
    double d = 0.0, e = 1e-20;
    uint32_t i;
    for (i = 0; i < n; i++) {
        d += ((double)a[i] - b[i]) * ((double)a[i] - b[i]);
        e += (double)a[i] * a[i];
    }
    return d / e;
}

static double sdenergy(const float *x, uint32_t a, uint32_t n)   /* the first difference's energy (the click) */
{
    double e = 0.0;
    uint32_t i;
    for (i = a + 1u; i < a + n; i++)
        e += ((double)x[i] - x[i - 1u]) * ((double)x[i] - x[i - 1u]);
    return e;
}

static float smaxstep(const float *x, uint32_t a, uint32_t n)
{
    float m = 0.0f;
    uint32_t i;
    for (i = a + 1u; i < a + n; i++)
        m = fabsf(x[i] - x[i - 1u]) > m ? fabsf(x[i] - x[i - 1u]) : m;
    return m;
}

static void test_safe(void)
{
    static const uint8_t NOTES[3] = {24, 45, 72};
    static const uint8_t VELS[2] = {1, 127};
    sctx_t c;
    uint32_t i, e, k, r, bad = 0, loud = 0, quiet = 0, rng = 12345u;
    float worst = 0.0f;
    for (i = 0; i < SUB_NPARAMS; i++)
        for (e = 0; e < 2u; e++)
            for (k = 0; k < 6u; k++)
                for (r = 0; r < ENGINE_RATES; r += 2u) {
                    sstat_t s;
                    sdefaults(&c);
                    sset(&c, SUB_CLICK, 100);
                    sset(&c, i, e ? SUB_PARAMS[i].max : SUB_PARAMS[i].min);
                    s = splay(&c, NOTES[k % 3u], VELS[k / 3u], r, grv_ts_cap, 8192u >> r);
                    bad |= s.bad;
                    loud += s.peak >= 0.95f;
                    quiet += s.peak < 0.05f;
                    worst = s.peak > worst ? s.peak : worst;
                }
    for (k = 0; k < 300u; k++) {      /* random mixes: every knob anywhere */
        sstat_t s;
        sdefaults(&c);
        for (i = 0; i < SUB_NPARAMS; i++) {
            const param_def_t *d = &SUB_PARAMS[i];
            rng = rng * 1664525u + 1013904223u;
            sset(&c, i, d->min + (int32_t)((rng >> 8) % (uint32_t)(d->max - d->min + 1)));
        }
        rng = rng * 1664525u + 1013904223u;
        s = splay(&c, (uint8_t)(12u + (rng >> 9) % 80u), (uint8_t)(1u + (rng >> 20) % 127u), (rng >> 4) % 3u,
                  grv_ts_cap, 4096u);
        bad |= s.bad;
        loud += s.peak >= 0.95f;
        quiet += s.peak < 0.05f;
        worst = s.peak > worst ? s.peak : worst;
    }
    printf("  sub: extremes and 300 random mixes: loudest peak %.3f\n", worst);
    CHECK(!bad && !loud && !quiet);
}

static void test_defaults_tune(void)
{
    static const uint8_t NOTES[3] = {33, 45, 57};
    sctx_t c;
    uint32_t i, r;
    double worst = 0.0;
    sstat_t s;
    sdefaults(&c);
    s = splay(&c, 33, 100, 0, grv_ts_cap, SCAP);
    CHECK(!s.bad && s.peak > 0.4f && s.peak < 0.95f);
    CHECK(SUB_PARAMS[SUB_MODE].flags & PF_NOLOCK);   /* the pool reads MODE: not a per-step choice */
    for (r = 0; r < ENGINE_RATES; r++)
        for (i = 0; i < 3u; i++) {
            double sr = (double)ENGINE_SR[r], f0 = 440.0 * pow(2.0, ((double)NOTES[i] - 69.0) / 12.0), ct;
            splay(&c, NOTES[i], 100, r, grv_ts_cap, SCAP >> r);
            ct = 1200.0 * log2(sfreq(grv_ts_cap, (uint32_t)(0.2 * sr), (uint32_t)(0.25 * sr), sr) / f0);
            CHECK(fabs(ct) < 3.0);
            worst = fabs(ct) > worst ? fabs(ct) : worst;
        }
    printf("  sub: A1 .. A3 in tune at 44 / 22 / 11 kHz: worst %.2f cents\n", worst);
}

/* WAVE, HARM, DRIVE by their harmonics (A1, the click off, measured at 0.25 s) */
static void harmonics(sctx_t *c, double *h)
{
    uint32_t k;
    double f0 = 55.0;
    splay(c, 33, 100, 0, grv_ts_cap, SCAP);
    for (k = 0; k < 7u; k++)
        h[k] = samp(grv_ts_cap, 11025u, 16384u, f0 * (double)(k + 1u), (double)ENGINE_SR[0]);
}

static void test_timbre(void)
{
    sctx_t c;
    double h[7], thd = 0.0;
    uint32_t k;
    sstat_t s;
    sdefaults(&c);
    sset(&c, SUB_CLICK, 0);
    sset(&c, SUB_HARM, 0);
    sset(&c, SUB_TONE, 127);
    harmonics(&c, h);
    for (k = 1; k < 7u; k++)
        thd += h[k] * h[k];
    printf("  sub: WAVE 0 HARM 0: THD %.1f dB\n", 10.0 * log10(thd / (h[0] * h[0]) + 1e-30));
    CHECK(10.0 * log10(thd / (h[0] * h[0]) + 1e-30) < -50.0);
    sset(&c, SUB_WAVE, 50);           /* the triangle: odd harmonics at 1 / k^2 */
    harmonics(&c, h);
    CHECK(fabs(sdb(h[2], h[0]) + 19.1) < 2.0 && sdb(h[1], h[0]) < -50.0);
    sset(&c, SUB_WAVE, 100);          /* the rounded square: strong odd harmonics */
    harmonics(&c, h);
    printf("  sub: WAVE 100: h3 %.1f dB, h5 %.1f dB, h7 %.1f dB\n", sdb(h[2], h[0]), sdb(h[4], h[0]), sdb(h[6], h[0]));
    CHECK(sdb(h[2], h[0]) > -13.0 && sdb(h[4], h[0]) > -22.0 && sdb(h[1], h[0]) < -50.0);
    sset(&c, SUB_WAVE, 0);
    sset(&c, SUB_HARM, 100);          /* the 2nd and 3rd for small speakers */
    harmonics(&c, h);
    CHECK(sdb(h[1], h[0]) > -7.0 && sdb(h[2], h[0]) > -13.0);
    sset(&c, SUB_HARM, 0);
    sset(&c, SUB_DRIVE, 100);         /* the drive: harmonics on a sine, the peak held */
    harmonics(&c, h);
    s = splay(&c, 33, 100, 0, grv_ts_cap, SCAP);
    printf("  sub: DRIVE 100 on a sine: h3 %.1f dB, peak %.3f\n", sdb(h[2], h[0]), s.peak);
    CHECK(sdb(h[2], h[0]) > -30.0 && s.peak < 0.8f);
    {   /* DRIVE 0 is the clean path, sample for sample */
        sdefaults(&c);
        sset(&c, SUB_DRIVE, 0);
        splay(&c, 40, 90, 0, grv_ts_cap, 8192u);
        splay(&c, 40, 90, 0, grv_ts_b, 8192u);
        CHECK(sdiff(grv_ts_cap, grv_ts_b, 8192u) == 0.0);
    }
}

/* every knob changes the sound between its ends (MODE is the pool's: the voicing) */
static void test_audible(void)
{
    sctx_t c;
    uint32_t i;
    for (i = 0; i < SUB_NPARAMS; i++) {
        double d;
        if (i == SUB_MODE)
            continue;
        sdefaults(&c);
        sset(&c, SUB_DROP, 12);
        sset(&c, SUB_WAVE, 50);
        sset(&c, SUB_CLICK, 60);
        if (i == SUB_GLIDE) {         /* a glide needs a slide: A1, then A2 on the held voice */
            uint32_t st[ENGINE_VOICE_BYTES / 4u], e;
            float *to[2] = {grv_ts_cap, grv_ts_b};
            for (e = 0; e < 2u; e++) {
                engine_note_t n = snote(&c, 33, 60, 0, ENGINE_LEGATO_NONE), m;
                sset(&c, i, e ? SUB_PARAMS[i].max : SUB_PARAMS[i].min);
                sclear(st);
                SUB_OPS.note_on(st, &n);
                srun(st, &c, &n, to[e], 4096u);
                m = snote(&c, 45, 60, 0, ENGINE_LEGATO_SLIDE);
                SUB_OPS.note_on(st, &m);
                srun(st, &c, &m, to[e], 8192u);
            }
        } else {
            sset(&c, i, SUB_PARAMS[i].min);
            splay(&c, 33, 60, 0, grv_ts_cap, 8192u);
            sset(&c, i, SUB_PARAMS[i].max);
            splay(&c, 33, 60, 0, grv_ts_b, 8192u);
        }
        if (i == SUB_CLICK || i == SUB_CTONE || i == SUB_VELO) {   /* the click's knobs: its first 23 ms, as the
                                                                       * first difference (the transient's band) */
            uint32_t j;
            for (j = 1023u; j > 0u; j--) {
                grv_ts_cap[j] -= grv_ts_cap[j - 1u];
                grv_ts_b[j] -= grv_ts_b[j - 1u];
            }
            d = sdiff(grv_ts_cap, grv_ts_b, 1024u);
        } else {
            d = sdiff(grv_ts_cap, grv_ts_b, 8192u);
        }
        if (d < 0.003)
            printf("  sub: %s barely moves the sound (%.5f)\n", SUB_PARAMS[i].name, d);
        CHECK(d >= 0.003);
    }
}

static void test_drop(void)
{
    sctx_t c;
    double sr = (double)ENGINE_SR[0], early, late;
    sdefaults(&c);
    sset(&c, SUB_CLICK, 0);
    sset(&c, SUB_HARM, 0);
    sset(&c, SUB_DROP, 24);           /* two octaves over, settling in D TIME (about 50 ms) */
    splay(&c, 33, 100, 0, grv_ts_cap, SCAP);
    early = sfreq(grv_ts_cap, 0, (uint32_t)(0.016 * sr), sr);   /* (the first full period) */
    late = sfreq(grv_ts_cap, (uint32_t)(0.25 * sr), (uint32_t)(0.2 * sr), sr);
    printf("  sub: DROP 24: %.0f Hz in the first 16 ms, %.2f Hz from 250 ms\n", early, late);
    CHECK(early > 100.0 && fabs(1200.0 * log2(late / 55.0)) < 3.0);
}

static void test_glide(void)
{
    sctx_t c;
    uint32_t st[ENGINE_VOICE_BYTES / 4u];
    double sr = (double)ENGINE_SR[0], mid, end, jump;
    engine_note_t n, m;
    float before, at;
    sdefaults(&c);
    sset(&c, SUB_CLICK, 0);
    sset(&c, SUB_HARM, 0);
    sset(&c, SUB_GLIDE, 57);          /* about 100 ms */
    n = snote(&c, 33, 100, 0, ENGINE_LEGATO_NONE);
    sclear(st);
    SUB_OPS.note_on(st, &n);
    srun(st, &c, &n, grv_ts_cap, 8192u);
    before = smaxstep(grv_ts_cap, 4096u, 4096u);
    m = snote(&c, 45, 100, 0, ENGINE_LEGATO_SLIDE);
    SUB_OPS.note_on(st, &m);
    srun(st, &c, &m, grv_ts_cap + 8192u, 16384u);
    at = smaxstep(grv_ts_cap, 8000u, 400u);   /* the slide's start: no step */
    mid = sfreq(grv_ts_cap, 8192u + (uint32_t)(0.012 * sr), (uint32_t)(0.03 * sr), sr);
    end = sfreq(grv_ts_cap, 8192u + (uint32_t)(0.12 * sr), (uint32_t)(0.12 * sr), sr);
    printf("  sub: GLIDE 100 ms A1 -> A2: %.1f Hz 12..42 ms in, %.2f Hz from 120 ms\n", mid, end);
    CHECK(mid > 62.0 && mid < 100.0);
    CHECK(fabs(1200.0 * log2(end / 110.0)) < 5.0);
    CHECK(at < 2.5f * before);
    sset(&c, SUB_GLIDE, 0);           /* GLIDE 0: a jump (the phase kept) */
    n = snote(&c, 33, 100, 0, ENGINE_LEGATO_NONE);
    sclear(st);
    SUB_OPS.note_on(st, &n);
    srun(st, &c, &n, grv_ts_cap, 8192u);
    m = snote(&c, 45, 100, 0, ENGINE_LEGATO_SLIDE);
    SUB_OPS.note_on(st, &m);
    srun(st, &c, &m, grv_ts_cap + 8192u, 8192u);
    jump = sfreq(grv_ts_cap, 8192u + 64u, (uint32_t)(0.05 * sr), sr);
    CHECK(fabs(1200.0 * log2(jump / 110.0)) < 10.0);
}

/* RETRIG strikes a new click (and the drop); SLIDE does not */
static void test_retrig(void)
{
    sctx_t c;
    uint32_t st[ENGINE_VOICE_BYTES / 4u], e;
    double hit[2], calm;
    sdefaults(&c);
    sset(&c, SUB_CLICK, 100);
    sset(&c, SUB_CTONE, 110);
    for (e = 0; e < 2u; e++) {
        engine_note_t n = snote(&c, 33, 120, 0, ENGINE_LEGATO_NONE), m;
        sclear(st);
        SUB_OPS.note_on(st, &n);
        srun(st, &c, &n, grv_ts_cap, 8192u);
        calm = sdenergy(grv_ts_cap, 8192u - 256u, 256u);
        m = snote(&c, 36, 120, 0, e ? ENGINE_LEGATO_RETRIG : ENGINE_LEGATO_SLIDE);
        SUB_OPS.note_on(st, &m);
        srun(st, &c, &m, grv_ts_cap + 8192u, 1024u);
        hit[e] = sdenergy(grv_ts_cap, 8192u, 256u);
    }
    printf("  sub: the 6 ms after a SLIDE x%.1f the calm's first-difference energy, after a RETRIG x%.0f\n",
           hit[0] / calm, hit[1] / calm);
    CHECK(hit[1] > 10.0 * calm && hit[0] < 3.0 * calm);
    /* Several MIDI notes can share a timestamp. Even a long, low click
     * must not accumulate a fresh click's worth of energy on every hit. */
    sset(&c, SUB_CTONE, 0);
    for (e = 0; e < ENGINE_RATES; e++) {
        engine_note_t n = snote(&c, 33, 127, e, ENGINE_LEGATO_NONE);
        uint32_t i;
        sclear(st);
        n.accent = 1;
        SUB_OPS.note_on(st, &n);
        n.legato = ENGINE_LEGATO_RETRIG;
        for (i = 0; i < 12; i++)
            SUB_OPS.note_on(st, &n);
        CHECK(srun(st, &c, &n, grv_ts_cap, 4096).peak <= 0.951f);
    }
}

/* WAVE thrown between its ends every tick (an LFO): the ramps keep it smooth */
static void test_ramps(void)
{
    sctx_t c;
    float step_still, step_moving;
    sdefaults(&c);
    sset(&c, SUB_CLICK, 0);
    sset(&c, SUB_WAVE, 100);
    splay(&c, 33, 100, 0, grv_ts_cap, 8192u);
    step_still = smaxstep(grv_ts_cap, 2048u, 6000u);
    c.wobble = 1;
    splay(&c, 33, 100, 0, grv_ts_cap, 8192u);
    step_moving = smaxstep(grv_ts_cap, 2048u, 6000u);
    printf("  sub: WAVE swung every tick: biggest step %.4f (held at 100 %%: %.4f)\n", step_moving, step_still);
    CHECK(step_moving < 2.0f * step_still && step_moving < 0.05f);
}

void test_sub(void)
{
    test_defaults_tune();
    test_safe();
    test_timbre();
    test_audible();
    test_drop();
    test_glide();
    test_retrig();
    test_ramps();
}
