/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The voice core (voice/: envelopes, the SVF, LFOs, the pool and its chain) and the VA and FM2 engines. */
#include <math.h>
#include "t.h"
#include "fixture.h"
#include "voice/env.h"
#include "voice/svf.h"
#include "voice/lfo.h"
#include "voice/chain.h"
#include "engines/va.h"
#include "engines/fm2.h"
#include "engines/bass.h"
#include "engines/keys.h"
#include "engines/strings.h"
#include "engines/sub.h"

#define TRK_VA 3u                     /* the default project: track 4 VA, track 5 FM2 */
#define TRK_FM 4u
#define NBUF 44118u
static float BL[NBUF], BR[NBUF];

static int finite(float x) { return x == x && x < 1e30f && x > -1e30f; }

/* core_render for n frames into BL / BR (from at) */
static void run(uint32_t at, uint32_t n)
{
    while (n) {
        uint32_t m = n < GROOVE_BLOCK ? n : GROOVE_BLOCK;
        core_render(&F_core, BL + at, BR + at, m);
        at += m;
        n -= m;
    }
}

static float peak(uint32_t a, uint32_t b)
{
    float p = 0.0f;
    uint32_t i;
    for (i = a; i < b; i++)
        p = fabsf(BL[i]) > p ? fabsf(BL[i]) : p;
    return p;
}

static int all_finite(uint32_t a, uint32_t b)
{
    uint32_t i;
    for (i = a; i < b; i++)
        if (!finite(BL[i]) || !finite(BR[i]) || (BL[i] != 0.0f && fabsf(BL[i]) < 1e-30f))
            return 0;
    return 1;
}

/* the pitch from the rising zero crossings (interpolated) between frames a and b */
static float pitch(uint32_t a, uint32_t b)
{
    float first = -1.0f, last = 0.0f;
    uint32_t i, n = 0;
    for (i = a + 1u; i < b; i++)
        if (BL[i - 1u] < 0.0f && BL[i] >= 0.0f) {
            float t = (float)(i - 1u) + BL[i - 1u] / (BL[i - 1u] - BL[i]);
            if (first < 0.0f)
                first = t;
            last = t;
            n++;
        }
    return n > 1u ? (float)(n - 1u) * GROOVE_SR / (last - first) : 0.0f;
}

static float cents(float hz, float want) { return 1200.0f * log2f(hz / want); }

static void setp(uint32_t t, uint32_t pid, int32_t v) { project_set_base(&F_prj, t, 0, pid, v); }

static void note(uint32_t t, uint32_t n, uint32_t vel) { core_live(&F_core, t, 0, n, vel); }

/* ------------------------------------------------------------ envelopes --- */
static void envelopes(void)
{
    env_par_t p;
    env_t e = {0};
    float l, f = 0.0f;
    uint32_t i, at = 0;
    env_set(&p, 10.0f, 100.0f, 0.5f, 50.0f, 0.0f, 50.0f);
    env_start(&e);
    for (i = 0; i < 2000u && e.stage == ENV_ATTACK; i++) {
        env_run(&e, &p, 1.0f);
        at = i + 1u;
    }
    CHECK(at >= 438u && at <= 444u);                 /* 10 ms = 441 frames, then the decay */
    CHECK(e.lvl > 0.999f && e.stage == ENV_DECAY);
    for (i = 0; i < 5000u && e.stage == ENV_DECAY; i++) {
        l = env_run(&e, &p, 1.0f);
        if (i == 2205u)                               /* half way: well under the straight line (0.75) */
            f = l;
    }
    CHECK(i >= 4408u && i <= 4415u && e.stage == ENV_SUSTAIN && e.lvl == 0.5f);
    CHECK(f > 0.5f && f < 0.62f);
    for (i = 0; i < 1000u; i++)
        env_run(&e, &p, 32.0f);
    CHECK(e.lvl == 0.5f);                            /* held */
    env_release(&e);
    for (i = 0; i < 5000u && e.stage != ENV_IDLE; i++)
        env_run(&e, &p, 1.0f);
    CHECK(i >= 2200u && i <= 2210u && e.lvl == 0.0f);   /* 50 ms */
    /* a release in the attack starts from where it got: no jump */
    env_start(&e);
    env_run(&e, &p, 100.0f);
    l = e.lvl;
    env_release(&e);
    CHECK(e.from == l && env_run(&e, &p, 1.0f) <= l && e.lvl > 0.9f * l);
    /* a retrigger attacks from the level it has */
    env_start(&e);
    CHECK(e.from == e.lvl);
    /* the attack curve: positive rises faster than straight */
    {
        env_par_t q;
        env_t a = {0}, b = {0};
        env_set(&q, 100.0f, 100.0f, 1.0f, 100.0f, 0.0f, 0.0f);
        env_start(&a);
        env_run(&a, &q, 1000.0f);
        env_set(&q, 100.0f, 100.0f, 1.0f, 100.0f, 60.0f, 0.0f);
        env_start(&b);
        env_run(&b, &q, 1000.0f);
        CHECK(fabsf(a.lvl - 1000.0f / 4411.8f) < 0.01f && b.lvl > a.lvl + 0.2f);
    }
    /* many stages inside one long step */
    env_set(&p, 1.0f, 1.0f, 0.3f, 1.0f, 0.0f, 0.0f);
    e.lvl = 0.0f;
    env_start(&e);
    CHECK(env_run(&e, &p, 500.0f) == 0.3f && e.stage == ENV_SUSTAIN);
}

/* --------------------------------------------------------------- filter --- */
static float sine_through(float hz, float cut, uint32_t type)
{
    svf_t f = {0, 0};
    svf_coef_t c;
    float p = 0.0f;
    uint32_t i;
    svf_coef(&c, cut, 2.0f);
    for (i = 0; i < 8000u; i++) {
        float y = svf_tick(&f, &c, fm_sin_turns((float)i * hz / GROOVE_SR), type);
        if (i > 4000u)
            p = fabsf(y) > p ? fabsf(y) : p;
    }
    return p;
}

static void filter(void)
{
    svf_t f = {0, 0};
    svf_coef_t c;
    uint32_t i, ok = 1, rng = 1;
    float big = 0.0f;
    /* LP at 500 Hz: 8 kHz down by more than 40 dB, 100 Hz through */
    CHECK(sine_through(8000.0f, 500.0f, SVF_LP) < 0.01f);
    CHECK(sine_through(100.0f, 500.0f, SVF_LP) > 0.9f);
    CHECK(sine_through(100.0f, 2000.0f, SVF_HP) < 0.05f && sine_through(8000.0f, 2000.0f, SVF_HP) > 0.9f);
    CHECK(sine_through(1000.0f, 1000.0f, SVF_BP) > 0.4f && sine_through(100.0f, 1000.0f, SVF_BP) < 0.1f);
    /* the top resonance with the cutoff swept fast, end to end, on loud noise: rings, stays bounded and finite */
    for (i = 0; i < 200000u; i++) {
        float hz = 16.0f * powf(1200.0f, 0.5f + 0.5f * sinf((float)i * 0.002f)), y, x;
        rng = rng * 1664525u + 1013904223u;
        x = (float)(int32_t)rng * (1.0f / 2147483648.0f);
        svf_coef(&c, hz, SVF_KMIN);
        y = svf_tick(&f, &c, x, (i / 50000u) % 3u);
        if (!finite(y))
            ok = 0;
        big = fabsf(y) > big ? fabsf(y) : big;
    }
    CHECK(ok && big > 1.0f && big < 60.0f);
    /* silence after (the slowest ring: the lowest cutoff, the top resonance): never a denormal, then exact zero */
    svf_coef(&c, SVF_FMIN, SVF_KMIN);
    for (i = 0; i < 20000000u && (f.ic1 != 0.0f || f.ic2 != 0.0f); i++) {
        svf_tick(&f, &c, 0.0f, SVF_LP);
        f.ic1 = fm_flush(f.ic1);
        f.ic2 = fm_flush(f.ic2);
        if ((f.ic1 != 0.0f && fabsf(f.ic1) < 1e-30f) || (f.ic2 != 0.0f && fabsf(f.ic2) < 1e-30f))
            ok = 0;
    }
    CHECK(ok && f.ic1 == 0.0f && f.ic2 == 0.0f);
}

/* ----------------------------------------------------------------- LFOs --- */
static void lfos(void)
{
    lfo_t l;
    uint32_t i, changes = 0;
    float prev, maxstep = 0.0f;
    CHECK(fabsf(lfo_shape(LFO_SINE, 0.25f, 0, 0) - 1.0f) < 1e-4f && fabsf(lfo_shape(LFO_SINE, 0.0f, 0, 0)) < 1e-4f);
    CHECK(lfo_shape(LFO_TRI, 0.25f, 0, 0) == 1.0f && lfo_shape(LFO_TRI, 0.75f, 0, 0) == -1.0f);
    CHECK(lfo_shape(LFO_SAW, 0.0f, 0, 0) == -1.0f && lfo_shape(LFO_SAW, 0.5f, 0, 0) == 0.0f);
    CHECK(lfo_shape(LFO_SQUARE, 0.2f, 0, 0) == 1.0f && lfo_shape(LFO_SQUARE, 0.7f, 0, 0) == -1.0f);
    /* S&H: one value a cycle; smooth random: no steps */
    lfo_init(&l, 7);
    prev = lfo_run(&l, LFO_SH, LFO_FREE, 0.01f);
    for (i = 0; i < 1000u; i++) {
        float v = lfo_run(&l, LFO_SH, LFO_FREE, 0.01f);
        changes += v != prev;
        CHECK(v >= -1.0f && v <= 1.0f);
        prev = v;
    }
    CHECK(changes >= 9u && changes <= 10u);
    lfo_init(&l, 7);
    prev = lfo_run(&l, LFO_SMOOTH, LFO_FREE, 0.01f);
    for (i = 0; i < 1000u; i++) {
        float v = lfo_run(&l, LFO_SMOOTH, LFO_FREE, 0.01f);
        maxstep = fabsf(v - prev) > maxstep ? fabsf(v - prev) : maxstep;
        prev = v;
    }
    CHECK(maxstep < 0.04f);
    /* one shot: one cycle, then it holds the end */
    lfo_init(&l, 1);
    lfo_restart(&l, 0.0f);
    for (i = 0; i < 300u; i++)
        prev = lfo_run(&l, LFO_SAW, LFO_ONESHOT, 0.01f);
    CHECK(l.done && prev == 1.0f);
    /* the pool: LFO 1 on the cutoff moves the live value, never the stored one */
    {
        float lo = 1e9f, hi = -1e9f;
        fx_reset();
        setp(TRK_VA, PID_FILTER + CH_CUTOFF, 64);
        setp(TRK_VA, PID_LFO1 + CH_DEPTH, 50);
        setp(TRK_VA, PID_LFO1 + CH_RATE, 127);        /* 40 Hz */
        for (i = 0; i < 200u; i++) {
            float v;
            run(0, GROOVE_CTL);
            v = vpool_value(&F_core.vp, TRK_VA, TRK_VA, PID_FILTER + CH_CUTOFF);
            lo = v < lo ? v : lo;
            hi = v > hi ? v : hi;
        }
        CHECK(lo < 10.0f && hi > 118.0f);            /* +-50 % of the range around 64 */
        CHECK(project_base(&F_prj, TRK_VA, 0, PID_FILTER + CH_CUTOFF) == 64);
        CHECK(seq_value(&F_core.seq, TRK_VA, TRK_VA, PID_FILTER + CH_CUTOFF) == 64);
        /* the other tracks untouched; a destination an engine owns (VA SHAPE) moves too, clamped to its range */
        CHECK(vpool_value(&F_core.vp, TRK_FM, TRK_FM, PID_FILTER + CH_CUTOFF) == 127.0f);
        setp(TRK_VA, PID_LFO2 + CH_DEST, PID_ENGINE + VA_SHAPE);
        setp(TRK_VA, PID_LFO2 + CH_DEPTH, 100);
        setp(TRK_VA, PID_LFO2 + CH_SHAPE, LFO_SQUARE);
        setp(TRK_VA, PID_LFO2 + CH_RATE, 127);
        lo = 1e9f;
        hi = -1e9f;
        for (i = 0; i < 200u; i++) {
            float v;
            run(0, GROOVE_CTL);
            v = vpool_value(&F_core.vp, TRK_VA, TRK_VA, PID_ENGINE + VA_SHAPE);
            lo = v < lo ? v : lo;
            hi = v > hi ? v : hi;
        }
        CHECK(lo == 0.0f && hi == 100.0f);
        /* synced: 1/4 at 120 BPM is 2 Hz: 2 square cycles a second */
        setp(TRK_VA, PID_LFO2 + CH_SYNC, 7);
        CHECK(LFO_SYNC_STEPS[7] == 4.0f);
        changes = 0;
        prev = 0.0f;
        for (i = 0; i < NBUF / GROOVE_CTL; i++) {
            float v;
            run(0, GROOVE_CTL);
            v = vpool_value(&F_core.vp, TRK_VA, TRK_VA, PID_ENGINE + VA_SHAPE);
            changes += v != prev && i > 0u;
            prev = v;
        }
        CHECK(changes >= 3u && changes <= 5u);
        /* SYNC's rates named in bars follow the playing pattern's bar (0.3.8): 1 BAR is 16 steps a cycle in 4/4,
         * 12 in 3/4, 14 in 7/8; a note value (1/4) stays 4 steps in any signature */
        {
            const lfo_t *lf = &F_core.vp.lfo[TRK_VA][1];
            float sp = seq_spp(&F_core.seq), p0, d[4];
            uint32_t k;
            CHECK(LFO_SYNC_STEPS[4] == 16.0f && seq_bar(&F_core.seq) == 16u);
            for (k = 0; k < 4u; k++) {
                setp(TRK_VA, PID_LFO2 + CH_SYNC, k == 3u ? 7 : 4);
                if (k == 1u || k == 3u)
                    pattern_set_sig(fx_pat(), 3, SIG_4);
                if (k == 2u)
                    pattern_set_sig(fx_pat(), 7, SIG_8);
                run(0, GROOVE_CTL);
                p0 = lf->ph;
                run(0, GROOVE_CTL);
                d[k] = lf->ph - p0;
                d[k] = d[k] < 0.0f ? d[k] + 1.0f : d[k];
            }
            CHECK(fabsf(d[0] - (float)GROOVE_CTL / (16.0f * sp)) < 1e-6f);
            CHECK(fabsf(d[1] - (float)GROOVE_CTL / (12.0f * sp)) < 1e-6f);
            CHECK(fabsf(d[2] - (float)GROOVE_CTL / (14.0f * sp)) < 1e-6f);
            CHECK(fabsf(d[3] - (float)GROOVE_CTL / (4.0f * sp)) < 1e-6f);
            pattern_set_sig(fx_pat(), 4, SIG_4);
            setp(TRK_VA, PID_LFO2 + CH_SYNC, 7);
        }
        /* retrig: a note restarts it at PHASE */
        setp(TRK_VA, PID_LFO1 + CH_MODE, LFO_RETRIG);
        setp(TRK_VA, PID_LFO1 + CH_PHASE, 25);
        setp(TRK_VA, PID_LFO1 + CH_RATE, 0);
        note(TRK_VA, 60, 100);
        run(0, GROOVE_BLOCK);
        CHECK(fabsf(F_core.vp.lfo[TRK_VA][0].ph - 0.25f) < 0.01f);
    }
}

/* the largest step between frames in a..b (a click shows as one far above a sine's) */
static float max_step(uint32_t a, uint32_t b)
{
    float d = 0.0f;
    uint32_t i;
    for (i = a + 1u; i < b; i++)
        d = fabsf(BL[i] - BL[i - 1u]) > d ? fabsf(BL[i] - BL[i - 1u]) : d;
    return d;
}

/* -------------------------------------------------------------- stealing --- */
static void stealing(void)
{
    uint32_t i, n;
    fx_reset();
    for (i = 0; i <= VPOOL_CAP[ENG_VA]; i++) {       /* one note more than a VA's cap: the first is taken */
        note(TRK_VA, 48u + i, 100);
        run(0, GROOVE_BLOCK);
    }
    for (i = n = 0; i < GROOVE_VOICES; i++)
        n += F_core.vp.v[i].on && F_core.vp.v[i].track == TRK_VA;
    CHECK(n == VPOOL_CAP[ENG_VA] && F_core.vp.steals == 1u);
    for (i = 0; i < GROOVE_VOICES; i++)
        CHECK(!F_core.vp.v[i].on || F_core.vp.v[i].note != 48u);
    /* a released voice goes before an older held one */
    core_live(&F_core, TRK_VA, 0, 51, 0);
    run(0, GROOVE_BLOCK);
    note(TRK_VA, 70, 100);
    run(0, GROOVE_BLOCK);
    for (i = n = 0; i < GROOVE_VOICES; i++)
        n += F_core.vp.v[i].on && (F_core.vp.v[i].note == 51u || F_core.vp.v[i].note == 49u);
    CHECK(n == 1u);                                  /* 51 (released) went; 49 (older, held) stays */
    /* the whole pool: more notes than voices across tracks; never more than the pool, stays finite */
    for (i = 0; i < 40u; i++) {
        note(2u + i % 4u, 40u + i, 100);
        run(0, GROOVE_BLOCK);
    }
    for (i = n = 0; i < GROOVE_VOICES; i++)
        n += F_core.vp.v[i].on;
    CHECK(n <= GROOVE_VOICES && vpool_voices(&F_core.vp) <= GROOVE_VOICES && vpool_cpu_pm(&F_core.vp) > 0u);
    run(0, 8192);
    CHECK(all_finite(0, 8192));
    /* a steal does not click: the tail fades under the new note */
    fx_reset();
    setp(TRK_VA, PID_ENGINE + VA_WAVE1, VA_SINE);
    setp(TRK_VA, PID_ENGINE + VA_MIX, 0);
    for (i = 0; i < VPOOL_CAP[ENG_VA]; i++)
        note(TRK_VA, 60u + i, 127);
    run(0, 4096);
    note(TRK_VA, 40, 127);
    run(4096, 4096);
    CHECK(F_core.vp.steals == 1u && max_step(4000, 8192) < 0.05f);   /* sines of ~260 Hz step ~0.04 a frame */
}

/* ------------------------------------------------------------- engines --- */
static float va_pitch(uint32_t n, int32_t oct, int32_t fine)
{
    fx_reset();
    setp(TRK_VA, PID_ENGINE + VA_WAVE1, VA_SINE);
    setp(TRK_VA, PID_ENGINE + VA_MIX, 0);
    setp(TRK_VA, PID_ENGINE + VA_OCT, oct);
    setp(TRK_VA, PID_ENGINE + VA_FINE, fine);
    note(TRK_VA, n, 100);
    run(0, NBUF);
    return pitch(4410, NBUF);
}

/* a VA note with one parameter set, its rendered first 8192 frames' sum of squares */
static float va_with(uint32_t pid, int32_t v, uint32_t n)
{
    float e = 0.0f;
    uint32_t i;
    fx_reset();
    setp(TRK_VA, pid, v);
    note(TRK_VA, n, 100);
    run(0, 8192);
    for (i = 0; i < 8192u; i++)
        e += BL[i] * BL[i];
    return e;
}

/* the two settings sound different: the difference of the renders against their level (-20 dB at least) */
static int differs(uint32_t pid, int32_t a, int32_t b)
{
    static float A[8192];
    float d = 0.0f, e;
    uint32_t i;
    e = va_with(pid, a, 48);
    for (i = 0; i < 8192u; i++)
        A[i] = BL[i];
    e += va_with(pid, b, 48);
    for (i = 0; i < 8192u; i++)
        d += (A[i] - BL[i]) * (A[i] - BL[i]);
    return d > 0.01f * e;
}

static void va(void)
{
    float pk;
    uint32_t i;
    CHECK(fabsf(cents(va_pitch(69, 0, 0), 440.0f)) < 3.0f);
    CHECK(fabsf(cents(va_pitch(57, 1, 0), 440.0f)) < 3.0f);
    CHECK(fabsf(cents(va_pitch(33, 0, 0), 55.0f)) < 3.0f);
    CHECK(fabsf(cents(va_pitch(69, 0, 50), 440.0f * powf(2.0f, 0.5f / 12.0f))) < 3.0f);
    /* the default saw: loud enough, not too loud, finite; full chords stay under full scale */
    fx_reset();
    note(TRK_VA, 48, 127);
    run(0, NBUF);
    pk = peak(0, NBUF);
    CHECK(pk > 0.15f && pk < 0.6f && all_finite(0, NBUF));
    /* every wave, the sync, the sub and the noise: finite and in range at the top of the keyboard and the bottom */
    for (i = 0; i < VA_WAVES * 2u; i++) {
        fx_reset();
        setp(TRK_VA, PID_ENGINE + VA_WAVE1, (int32_t)(i % VA_WAVES));
        setp(TRK_VA, PID_ENGINE + VA_WAVE2, (int32_t)((i + 1u) % VA_WAVES));
        setp(TRK_VA, PID_ENGINE + VA_SYNC, 1);
        setp(TRK_VA, PID_ENGINE + VA_SEMI2, 7);
        setp(TRK_VA, PID_ENGINE + VA_SUB, 100);
        setp(TRK_VA, PID_ENGINE + VA_NOISE, 100);
        setp(TRK_VA, PID_ENGINE + VA_SHAPE, i < VA_WAVES ? 0 : 100);
        setp(TRK_VA, PID_FILTER + CH_RESO, 100);
        setp(TRK_VA, PID_FILTER + CH_CUTOFF, 80);
        note(TRK_VA, i & 1u ? 120 : 12, 127);
        run(0, 8192);
        pk = peak(0, 8192);
        CHECK(all_finite(0, 8192) && pk > 0.02f && pk < 1.5f);
    }
    /* every knob audible: each moves the sound */
    CHECK(differs(PID_ENGINE + VA_WAVE1, VA_SAW, VA_PULSE));
    CHECK(differs(PID_ENGINE + VA_WAVE2, VA_SAW, VA_TRI));
    CHECK(differs(PID_ENGINE + VA_MIX, 0, 100));
    CHECK(differs(PID_ENGINE + VA_DETUNE, 0, 100));
    CHECK(differs(PID_ENGINE + VA_OCT2, 0, 2));
    CHECK(differs(PID_ENGINE + VA_SEMI2, 0, 7));
    CHECK(differs(PID_ENGINE + VA_SHAPE, 50, 5));
    CHECK(differs(PID_ENGINE + VA_SUB, 0, 100));
    CHECK(differs(PID_ENGINE + VA_NOISE, 0, 100));
    CHECK(differs(PID_ENGINE + VA_OCT, 0, 1));
    CHECK(differs(PID_ENGINE + VA_FINE, 0, 100));
    CHECK(differs(PID_FILTER + CH_CUTOFF, 127, 60));
    /* note on and off without a click: the first frames and the end ramp */
    fx_reset();
    setp(TRK_VA, PID_ENGINE + VA_WAVE1, VA_SINE);
    setp(TRK_VA, PID_ENGINE + VA_MIX, 0);
    setp(TRK_VA, PID_AENV + CH_REL, 0);               /* the shortest release: still no click */
    note(TRK_VA, 60, 127);
    run(0, 4096);
    CHECK(fabsf(BL[0]) < 0.01f && max_step(0, 4096) < 0.02f);
    core_live(&F_core, TRK_VA, 0, 60, 0);
    run(4096, 16384);
    CHECK(peak(4096 + 2000, 4096 + 16384) == 0.0f);
    CHECK(max_step(4096, 4096 + 2000) < 0.02f);
    CHECK(vpool_voices(&F_core.vp) == 0u);
}

static void fm2(void)
{
    float pk, e0 = 0.0f, e1 = 0.0f;
    uint32_t i;
    /* index 0: the carrier alone, a sine at the note */
    fx_reset();
    setp(TRK_FM, PID_ENGINE + FM2_INDEX, 0);
    setp(TRK_FM, PID_ENGINE + FM2_ENVAMT, 0);
    note(TRK_FM, 69, 100);
    run(0, NBUF);
    CHECK(fabsf(cents(pitch(4410, NBUF), 440.0f)) < 3.0f);
    fx_reset();
    setp(TRK_FM, PID_ENGINE + FM2_INDEX, 0);
    setp(TRK_FM, PID_ENGINE + FM2_ENVAMT, 0);
    setp(TRK_FM, PID_ENGINE + FM2_CRATIO, 2);        /* x2 */
    note(TRK_FM, 57, 100);
    run(0, NBUF);
    CHECK(fabsf(cents(pitch(4410, NBUF), 440.0f)) < 3.0f);
    /* the default: non-silent, sane, finite; the index envelope brightens the attack */
    fx_reset();
    note(TRK_FM, 48, 127);
    run(0, NBUF);
    pk = peak(0, NBUF);
    CHECK(pk > 0.15f && pk < 0.6f && all_finite(0, NBUF));
    /* the worst case: top index, feedback, every modulator wave, high and low notes: finite and in range */
    for (i = 0; i < 6u; i++) {
        fx_reset();
        setp(TRK_FM, PID_ENGINE + FM2_INDEX, 100);
        setp(TRK_FM, PID_ENGINE + FM2_ENVAMT, 100);
        setp(TRK_FM, PID_ENGINE + FM2_FEEDBK, 100);
        setp(TRK_FM, PID_ENGINE + FM2_MRATIO, 17);
        setp(TRK_FM, PID_ENGINE + FM2_MWAVE, (int32_t)(i % FM2_WAVES));
        note(TRK_FM, i & 1u ? 120 : 20, 127);
        run(0, 8192);
        pk = peak(0, 8192);
        CHECK(all_finite(0, 8192) && pk > 0.05f && pk < 0.6f);
    }
    /* the index moves the timbre: more high-frequency energy (first difference) with more index */
    for (i = 0; i < 2u; i++) {
        uint32_t k;
        float e = 0.0f;
        fx_reset();
        setp(TRK_FM, PID_ENGINE + FM2_INDEX, i ? 80 : 10);
        setp(TRK_FM, PID_ENGINE + FM2_ENVAMT, 0);
        note(TRK_FM, 48, 100);
        run(0, 8192);
        for (k = 1; k < 8192u; k++)
            e += (BL[k] - BL[k - 1u]) * (BL[k] - BL[k - 1u]);
        if (i)
            e1 = e;
        else
            e0 = e;
    }
    CHECK(e1 > 3.0f * e0);
    /* released to silence */
    core_live(&F_core, TRK_FM, 0, 48, 0);
    run(0, NBUF);
    CHECK(peak(NBUF - 4410, NBUF) == 0.0f && vpool_voices(&F_core.vp) == 0u);
}

/* the chain on a voice: the filter closes, its envelope opens it, velocity */
static void chain(void)
{
    float open, shut, hi_vel, lo_vel;
    open = va_with(PID_FILTER + CH_CUTOFF, 127, 60);
    shut = va_with(PID_FILTER + CH_CUTOFF, 30, 60);
    CHECK(shut < 0.5f * open);
    fx_reset();
    setp(TRK_VA, PID_FILTER + CH_CUTOFF, 30);
    setp(TRK_VA, PID_FILTER + CH_ENVAMT, 80);
    note(TRK_VA, 60, 100);
    run(0, 8192);
    CHECK(peak(0, 2000) > 2.0f * peak(6000, 8192));   /* the filter envelope decays: bright, then dark */
    hi_vel = va_with(PID_AENV + CH_AVEL, 100, 60);
    fx_reset();
    note(TRK_VA, 60, 40);
    run(0, 8192);
    lo_vel = peak(0, 8192);
    fx_reset();
    note(TRK_VA, 60, 127);
    run(0, 8192);
    CHECK(lo_vel < 0.5f * peak(0, 8192) && hi_vel > 0.0f);
    /* a lock of the cutoff on the trig: that note is darker */
    fx_reset();
    fx_trig(TRK_VA, 0, 100);
    pattern_lock_set(fx_pat(), TRK_VA, 0, PID_FILTER + CH_CUTOFF, 20);
    fx_play();
    run(0, 4096);
    shut = peak(2048, 4096);
    fx_reset();
    fx_trig(TRK_VA, 0, 100);
    fx_play();
    run(0, 4096);
    CHECK(shut < 0.6f * peak(2048, 4096));
}

static uint32_t track_voices(uint32_t t, int lane)
{
    uint32_t i, n = 0;
    for (i = 0; i < GROOVE_VOICES; i++)
        n += F_core.vp.v[i].on && F_core.vp.v[i].track == t && (lane < 0 || F_core.vp.v[i].lane == (uint32_t)lane);
    return n;
}

/* the track's one VA voice (NULL: none, or more than one) */
static const va_t *va_voice(void)
{
    const va_t *v = 0;
    uint32_t i, n = 0;
    for (i = 0; i < GROOVE_VOICES; i++)
        if (F_core.vp.v[i].on && F_core.vp.v[i].track == TRK_VA) {
            v = (const va_t *)(const void *)F_core.vp.v[i].st;
            n++;
        }
    return n == 1u ? v : 0;
}

/* VA's GLIDE (0.2.18, va.h). At 0: the poly synth it was, and G MODE means nothing (the same samples either way).
 * Above 0: one voice that slides to a note played over a held one, both oscillators with it and the chain's key
 * tracking; the time is GLIDE whatever the interval (an octave and a fifth are both half way there, in semitones,
 * at the same moment, and there by GLIDE) and whatever the voice's rate; the phase runs on (no step at the note).
 * G MODE: LEGATO starts a note played after a gap on its own pitch; RETRIG slides from the voice still releasing */
static void va_glide(void)
{
    static float keep[8192];
    const va_t *v;
    uint32_t k, i, frames = (uint32_t)(0.201f * GROOVE_SR);   /* GLIDE raw 57: 1000 x (57 / 127)^2 = 201 ms */
    float half[3], a1 = 0.0f;
    CHECK(VA_PARAMS[VA_GMODE].flags & PF_NOLOCK);   /* the pool reads it: not a per-step choice */
    for (k = 0; k < 2u; k++) {        /* GLIDE 0: a voice a note, the same samples in either G MODE */
        fx_reset();
        setp(TRK_VA, PID_ENGINE + VA_GMODE, (int32_t)k);
        note(TRK_VA, 48, 100);
        run(0, 4096);
        note(TRK_VA, 55, 100);
        run(4096, 4096);
        CHECK(track_voices(TRK_VA, -1) == 2u && peak(0, 8192) > 0.01f);
        for (i = 0; i < 8192u; i++) {
            if (k)
                CHECK(BL[i] == keep[i]);
            keep[i] = BL[i];
        }
    }
    for (k = 0; k < 3u; k++) {        /* an octave up, a fifth down, an octave up at 22 kHz: the same time */
        float d;
        fx_reset();
        if (k == 2u)
            setp(TRK_VA, PID_RATE, TRATE_44 + 1);   /* (22 kHz) */
        setp(TRK_VA, PID_ENGINE + VA_GLIDE, 57);
        setp(TRK_VA, PID_ENGINE + VA_MIX, 0);   /* (OSC 1 alone: a pitch to measure) */
        setp(TRK_VA, PID_FILTER + CH_KEYTRK, 100);
        setp(TRK_VA, PID_FILTER + CH_CUTOFF, 60);
        note(TRK_VA, 48, 100);
        run(0, 8192);
        note(TRK_VA, k == 1u ? 41 : 60, 100);   /* over the held note */
        run(8192, 512);
        v = va_voice();
        CHECK(v && track_voices(TRK_VA, -1) == 1u && F_core.vp.steals == 0u);
        d = k == 1u ? 7.0f : -12.0f;  /* the offset it starts from: the old note against the new */
        CHECK(v && v->goff / d > 0.6f && v->goff / d < 1.0f);
        for (i = 8192u - 64u; i < 8192u + 64u; i++)   /* no step where the note changed (a saw's own edge apart) */
            if (fabsf(BL[i] - BL[i - 1u]) > 0.2f)
                CHECK(fabsf(BL[i] - BL[i - 1u]) > 0.5f);   /* (only the saw's wrap) */
        run(8704, frames / 8u - 512u);   /* an eighth of GLIDE in: e^(-6 / 8) = 0.47 of the way left */
        v = va_voice();
        half[k] = v ? v->goff / d : 0.0f;
        CHECK(half[k] > 0.40f && half[k] < 0.54f);
        if (!k)                       /* the key tracking is on its way with it: not yet the new note's cutoff */
            for (i = 0; i < GROOVE_VOICES; i++)
                if (F_core.vp.v[i].on && F_core.vp.v[i].track == TRK_VA)
                    a1 = F_core.vp.v[i].c.a1;
        run(0, frames);               /* GLIDE later: there (inside 0.25 %, then exactly) */
        v = va_voice();
        CHECK(v && fabsf(v->goff) < 0.03f * fabsf(d));
        run(0, 8192);
        v = va_voice();
        CHECK(v && v->goff == 0.0f && v->t1 == v->b1 && v->t2 == v->b2);
        CHECK(fabsf(cents(pitch(4096, 8192), 440.0f * powf(2.0f, ((k == 1u ? 41.0f : 60.0f) - 69.0f) / 12.0f))) < 3.0f);
        if (!k)
            for (i = 0; i < GROOVE_VOICES; i++)
                if (F_core.vp.v[i].on && F_core.vp.v[i].track == TRK_VA)
                    CHECK(a1 != 0.0f && F_core.vp.v[i].c.a1 < a1 * 0.99f);   /* (the cutoff went on up to the note:
                                                                              * a1 falls as it rises) */
    }
    CHECK(fabsf(half[0] - half[1]) < 0.02f && fabsf(half[0] - half[2]) < 0.02f);
    for (k = 0; k < 2u; k++) {        /* a note after a gap (the first one releasing): LEGATO fresh, RETRIG slides */
        fx_reset();
        setp(TRK_VA, PID_ENGINE + VA_GLIDE, 57);
        setp(TRK_VA, PID_ENGINE + VA_GMODE, (int32_t)k);
        note(TRK_VA, 48, 100);
        run(0, 4096);
        note(TRK_VA, 48, 0);
        run(0, 1024);                 /* (23 ms into a 147 ms release) */
        note(TRK_VA, 60, 100);
        run(0, 256);
        v = va_voice();
        CHECK(v && track_voices(TRK_VA, -1) == 1u);
        CHECK(v && (k == VA_RETRIG ? v->goff < -6.0f : v->goff == 0.0f));
        CHECK(all_finite(0, 256));
    }
}

/* a closed hat chokes the ringing open hat (a fast fade, no click); BASS legato slides on the same voice */
static void choke_legato(void)
{
    uint32_t l0, i;
    fx_reset();
    l0 = project_lane0(&F_prj, 0);
    CHECK(project_base(&F_prj, 0, 4, KP_MODEL) == DRUM_OHAT && project_base(&F_prj, 0, 3, KP_MODEL) == DRUM_CHAT);
    core_live(&F_core, 0, 4, 4, 120);                 /* the open hat rings */
    run(0, 8192);
    CHECK(track_voices(0, (int)(l0 + 4u)) == 1u && peak(4096, 8192) > 0.01f);
    core_live(&F_core, 0, 3, 3, 120);                 /* the closed hat: the open one fades within ~5 ms */
    run(8192, 1024);
    CHECK(track_voices(0, (int)(l0 + 4u)) == 0u && track_voices(0, (int)(l0 + 3u)) == 1u);
    /* the other way, and a sound outside the group (the kick) does not choke */
    core_live(&F_core, 0, 4, 4, 120);
    run(0, 1024);
    core_live(&F_core, 0, 0, 0, 120);
    run(1024, 1024);
    CHECK(track_voices(0, (int)(l0 + 4u)) == 1u && track_voices(0, (int)(l0 + 3u)) == 0u);
    /* the newer families' hats choke the same way, and each other across families (one hi-hat a kit) */
    {
        static const uint8_t HH[3][2] = {{DRUM_TIGHT, DRUM_LOOSE}, {DRUM_CHIP, DRUM_GLASS}, {DRUM_CHIP, DRUM_LOOSE}};
        uint32_t h;
        for (h = 0; h < 3u; h++) {
            fx_reset();
            project_reset_sound(&F_prj, F_prj.trk[0].kit, 3, HH[h][0]);
            project_reset_sound(&F_prj, F_prj.trk[0].kit, 4, HH[h][1]);
            core_live(&F_core, 0, 4, 4, 120);         /* the open one rings */
            run(0, 8192);
            CHECK(track_voices(0, (int)(l0 + 4u)) == 1u && peak(4096, 8192) > 0.01f);
            core_live(&F_core, 0, 3, 3, 120);         /* the closed one: the open one fades within ~5 ms */
            run(8192, 1024);
            CHECK(track_voices(0, (int)(l0 + 4u)) == 0u && track_voices(0, (int)(l0 + 3u)) == 1u);
        }
    }
    /* BASS: with GLIDE up, a note over a held one goes to the same voice; with it at 0, a new voice */
    fx_reset();
    setp(1, PID_ENGINE + BASS_GLIDE, 60);
    note(1, 40, 100);
    run(0, 4096);
    note(1, 47, 100);
    run(0, 4096);
    CHECK(track_voices(1, -1) == 1u && F_core.vp.steals == 0u);
    for (i = 0; i < GROOVE_VOICES; i++)
        if (F_core.vp.v[i].on && F_core.vp.v[i].track == 1u)
            CHECK(F_core.vp.v[i].note == 47u && F_core.vp.v[i].gate);
    CHECK(peak(0, 4096) > 0.01f && all_finite(0, 4096));
    fx_reset();
    setp(1, PID_ENGINE + BASS_GLIDE, 0);
    note(1, 40, 100);
    run(0, 4096);
    note(1, 47, 100);
    run(0, 4096);
    CHECK(track_voices(1, -1) == 2u);
    /* SUB (on track 2): LEGATO slides the held voice; RETRIG takes the sounding one (released too) and restarts its
     * envelope from its level; POLY a voice a note */
    {
        static const struct { int32_t mode; uint32_t want; } M[3] = {{SUB_LEGATO, 1}, {SUB_RETRIG, 1}, {SUB_POLY, 3}};
        uint32_t k;
        for (k = 0; k < 3u; k++) {
            fx_reset();
            CHECK(core_set_engine(&F_core, 1, ENG_SUB) == 0);
            setp(1, PID_ENGINE + SUB_MODE, M[k].mode);
            setp(1, PID_ENGINE + SUB_GLIDE, 60);
            note(1, 36, 100);
            run(0, 4096);
            note(1, 43, 100);
            run(0, 4096);
            if (M[k].mode == SUB_RETRIG)
                note(1, 43, 0);       /* released: a RETRIG note still takes it */
            note(1, 48, 100);
            run(0, 4096);
            CHECK(track_voices(1, -1) == M[k].want && F_core.vp.steals == 0u);
            for (i = 0; i < GROOVE_VOICES && M[k].want == 1u; i++)
                if (F_core.vp.v[i].on && F_core.vp.v[i].track == 1u)
                    CHECK(F_core.vp.v[i].note == 48u && F_core.vp.v[i].gate);
            CHECK(peak(0, 4096) > 0.01f && all_finite(0, 4096));
        }
    }
    va_glide();
}

/* the governor's estimate: a voice costs its own model's figure (KEYS by its model, STRINGS by its mode), never
 * more than its engine's dearest (VPOOL_COST_PM), and the voice carries it from its note-on */
static void costs(void)
{
    static const uint32_t KTRK = 2u, STRK = 5u;    /* the default project: track 3 KEYS, track 6 STRINGS */
    uint32_t m, i, pm[KEYS_MODELS], sb, sp, found = 0;
    for (m = 0; m < KEYS_MODELS; m++) {
        setp(KTRK, PID_ENGINE + KEYS_MODEL, (int32_t)m);
        pm[m] = vpool_voice_pm(&F_core.seq, KTRK, KTRK, ENG_KEYS);
        CHECK(pm[m] > 0u && pm[m] <= VPOOL_COST_PM[ENG_KEYS]);
    }
    CHECK(pm[KEYS_REED] > pm[KEYS_TINE] && pm[KEYS_REED] == VPOOL_COST_PM[ENG_KEYS] && pm[KEYS_TOY] < pm[KEYS_TINE]);
    setp(STRK, PID_ENGINE + STR_MODE, STR_BOWED);
    sb = vpool_voice_pm(&F_core.seq, STRK, STRK, ENG_STRINGS);
    setp(STRK, PID_ENGINE + STR_MODE, STR_PLUCKED);
    sp = vpool_voice_pm(&F_core.seq, STRK, STRK, ENG_STRINGS);
    CHECK(sb < sp && sp == VPOOL_COST_PM[ENG_STRINGS]);
    sb = vpool_voice_pm(&F_core.seq, TRK_VA, TRK_VA, ENG_VA);   /* VA lean (two saws), then with the sub: dearest */
    setp(TRK_VA, PID_ENGINE + VA_SUB, 50);
    sp = vpool_voice_pm(&F_core.seq, TRK_VA, TRK_VA, ENG_VA);
    CHECK(sb < sp && sp == VPOOL_COST_PM[ENG_VA]);
    setp(TRK_VA, PID_ENGINE + VA_SUB, 0);
    setp(KTRK, PID_ENGINE + KEYS_MODEL, KEYS_REED);
    note(KTRK, 60, 100);
    run(0, GROOVE_BLOCK);
    for (i = 0; i < GROOVE_VOICES; i++)
        if (F_core.vp.v[i].on && F_core.vp.v[i].track == KTRK && F_core.vp.v[i].note == 60u) {
            found = 1;
            CHECK(F_core.vp.v[i].cpm == pm[KEYS_REED]);
        }
    CHECK(found);
    note(KTRK, 60, 0);
    setp(KTRK, PID_ENGINE + KEYS_MODEL, KEYS_PARAMS[KEYS_MODEL].def);
    setp(STRK, PID_ENGINE + STR_MODE, STRINGS_PARAMS[STR_MODE].def);
}

void test_voice(void)
{
    envelopes();
    filter();
    lfos();
    stealing();
    va();
    fm2();
    chain();
    choke_legato();
    costs();
}
