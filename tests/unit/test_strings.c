/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The STRINGS engine: both modes sound at their defaults; every knob at both ends and random mixes of them stay
 * finite, denormal-free, audible (peak 0.01 .. 1) and end after note-off; the pitch is within 5 cents over each body
 * size's range, solo and as a section; a held bowed note sustains and note-off releases it; the hook moves BRIGHT
 * under a held note without a step. */
#include "t.h"
#include "engines/strings.h"
#include "engines/osc.h"
#include "groove.h"
#include "fastmath.h"

void test_strings(void);

typedef struct { int32_t p[128]; } sctx_t;

static int32_t sget(const void *c, uint32_t id) { return ((const sctx_t *)c)->p[id & 127u]; }

static void sdefaults(sctx_t *c, uint32_t mode)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    for (i = 0; i < STR_NPARAMS; i++)
        c->p[PID_ENGINE + i] = STRINGS_PARAMS[i].def;
    c->p[STR_MODE] = (int32_t)mode;
}

static strings_slot_t grv_ts_slots[4];
#define SCAP 88236u                   /* two seconds captured */
static float grv_ts_cap[SCAP];

typedef struct {
    float peak;
    uint32_t frames;                  /* until the voice ended */
    int bad, ended;
} sstat_t;

static engine_note_t snote(const sctx_t *c, uint8_t note, uint8_t vel)
{
    engine_note_t n;
    n.note = note, n.vel = vel, n.accent = 1, n.kit = 0, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = sget;
    n.getf = 0;
    n.ctx = c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f;
    return n;
}

/* play a note (the hook called every tick, as the pool does), hold it, release, run until it ends (or max) */
static sstat_t srun(uint32_t *st, const sctx_t *c, uint8_t note, uint8_t vel, uint32_t hold, uint32_t max)
{
    uint32_t f = 0, i;
    float b[GROOVE_CTL];
    engine_note_t n = snote(c, note, vel);
    sstat_t s = {0.0f, 0, 0, 0};
    STRINGS_OPS.note_on(st, &n);
    while (f < max) {
        int alive;
        if (f >= hold && f < hold + GROOVE_CTL)
            STRINGS_OPS.note_off(st);
        strings_control(st, &n);
        for (i = 0; i < GROOVE_CTL; i++)
            b[i] = 0.0f;
        alive = STRINGS_OPS.render(st, b, GROOVE_CTL);
        for (i = 0; i < GROOVE_CTL; i++) {
            float x = b[i], a = fm_fabsf(x);
            if (x != x || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            if (f + i < SCAP)
                grv_ts_cap[f + i] = x;
            s.peak = fm_maxf(s.peak, a);
        }
        f += GROOVE_CTL;
        if (!alive) {
            s.ended = 1;
            break;
        }
    }
    for (i = f; i < SCAP; i++)
        grv_ts_cap[i] = 0.0f;
    s.frames = f;
    return s;
}

static float scorr(uint32_t a, uint32_t len, uint32_t lag)
{
    float num = 0.0f, e0 = 0.0f, e1 = 0.0f;
    uint32_t i;
    for (i = a; i < a + len; i++) {
        num += grv_ts_cap[i] * grv_ts_cap[i + lag];
        e0 += grv_ts_cap[i] * grv_ts_cap[i];
        e1 += grv_ts_cap[i + lag] * grv_ts_cap[i + lag];
    }
    return num * fm_rsqrtf(e0 * e1 + 1e-30f);
}

/* the period in the capture from a, by normalised autocorrelation at m periods (m so the lag is at least ~300
 * samples: a high note's period is measured over many), refined by a parabola */
static float speriod(uint32_t a, uint32_t len, float expect)
{
    uint32_t m = (uint32_t)(300.0f / expect) + 1u, lo, hi, L, best;
    float e = expect * (float)m, bv = -2.0f, ym, y0, yp, den;
    lo = (uint32_t)(e - fm_maxf(e * 0.03f, 2.0f));
    hi = (uint32_t)(e + fm_maxf(e * 0.03f, 2.0f)) + 1u;
    best = lo;
    for (L = lo; L <= hi; L++) {
        float v = scorr(a, len, L);
        if (v > bv) {
            bv = v;
            best = L;
        }
    }
    ym = scorr(a, len, best - 1u);
    y0 = scorr(a, len, best);
    yp = scorr(a, len, best + 1u);
    den = ym - 2.0f * y0 + yp;
    return ((float)best + (den < 0.0f ? 0.5f * (ym - yp) / den : 0.0f)) / (float)m;
}

static float scents(float ratio) { return 1200.0f * fm_log2f(ratio); }

static int ssane(const sstat_t *s) { return !s->bad && s->ended && s->peak > 0.01f && s->peak < 1.0f; }

static void sclear(uint32_t *st)
{
    uint32_t i;
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        st[i] = 0;
}

static uint32_t grv_ts_rng = 12345u;
static uint32_t srand_n(uint32_t n)
{
    grv_ts_rng = grv_ts_rng * 1664525u + 1013904223u;
    return (grv_ts_rng >> 8) % n;
}

void test_strings(void)
{
    static const char *const MN[2] = {"BOWED", "PLUCK"};
    /* the body sizes and the range each plays: violin G3-E7, viola C3-C7, cello C2-A5, double bass F1-G3 */
    static const int32_t SIZES[4] = {0, 33, 67, 100};
    static const uint8_t LO[4] = {55, 48, 36, 29}, HI[4] = {100, 96, 81, 55};
    sctx_t c;
    uint32_t st[ENGINE_VOICE_BYTES / 4u], mode, i, k, z, note, fails = 0;
    float worst = 0.0f;

    osc_init();
    strings_attach(0, 0);
    sdefaults(&c, STR_BOWED);
    sclear(st);
    {
        engine_note_t n = snote(&c, 60, 100);
        float b[64] = {0};
        STRINGS_OPS.note_on(st, &n);
        CHECK(STRINGS_OPS.render(st, b, 64) == 0 && b[10] == 0.0f);
    }
    strings_attach(grv_ts_slots, sizeof grv_ts_slots);
    CHECK(strings_slots() == 4u);

    /* each mode at its defaults: a real level, under full scale, it ends after note-off; soft notes too */
    for (mode = 0; mode < 2u; mode++) {
        sstat_t s;
        sdefaults(&c, mode);
        sclear(st);
        s = srun(st, &c, 60, 127, 44118u, 44118u * 6u);
        CHECK(ssane(&s) && s.peak > 0.1f);
        printf("  strings: %s default peak %.3f, ends %u ms after note-off\n", MN[mode], (double)s.peak,
               (unsigned)((s.frames - 44118u) * 1000u / 44118u));
        s = srun(st, &c, 60, 20, 22050, 44118u * 6u);
        CHECK(ssane(&s));
    }

    /* in tune within 5 cents over each size's range, solo (no vibrato) and as the default section, both modes */
    for (mode = 0; mode < 2u; mode++)
        for (z = 0; z < 4u; z++)
            for (k = 0; k < 2u; k++)
                for (note = LO[z]; note <= HI[z]; note += 2u) {
                    float want = 440.0f * fm_exp2f(((float)note - 69.0f) / 12.0f), err;
                    sdefaults(&c, mode);
                    c.p[STR_SIZE] = SIZES[z];
                    c.p[STR_VIB] = 0;
                    if (!k)
                        c.p[STR_ENSEM] = 0;
                    sclear(st);
                    srun(st, &c, (uint8_t)note, 110, 88200u, 44118u);
                    err = scents(GROOVE_SR / speriod(17640u, 6000u, GROOVE_SR / want) / want);
                    worst = fm_maxf(worst, fm_fabsf(err));
                    if (fm_fabsf(err) > 5.0f) {
                        fails++;
                        printf("  strings: %s size %d %s note %u is %.2f cents out\n", MN[mode], (int)SIZES[z],
                               k ? "section" : "solo", (unsigned)note, (double)err);
                    }
                }
    CHECK(fails == 0);
    printf("  strings: worst tuning error %.2f cents\n", (double)worst);

    /* every knob at both ends, low and high notes, both modes: stable, audible, bounded, it ends */
    fails = 0;
    for (mode = 0; mode < 2u; mode++)
        for (i = 1; i < STR_NPARAMS; i++)
            for (k = 0; k < 4u; k++) {
                sstat_t s;
                sdefaults(&c, mode);
                c.p[PID_ENGINE + i] = k & 1u ? STRINGS_PARAMS[i].max : STRINGS_PARAMS[i].min;
                sclear(st);
                s = srun(st, &c, k & 2u ? 96 : 31, 127, 22050, 44118u * 16u);
                if (!ssane(&s)) {
                    fails++;
                    printf("  strings: %s %s=%d peak %g bad %d ended %d\n", MN[mode], STRINGS_PARAMS[i].name,
                           (int)c.p[PID_ENGINE + i], (double)s.peak, s.bad, s.ended);
                }
            }
    CHECK(fails == 0);

    /* random mixes of every knob, notes and velocities */
    fails = 0;
    for (k = 0; k < 120u; k++) {
        sstat_t s;
        uint8_t nn = (uint8_t)(24u + srand_n(80u)), vel = (uint8_t)(1u + srand_n(127u));
        for (i = 0; i < STR_NPARAMS; i++) {
            const param_def_t *d = &STRINGS_PARAMS[i];
            c.p[PID_ENGINE + i] = d->min + (int32_t)srand_n((uint32_t)(d->max - d->min + 1));
        }
        sclear(st);
        s = srun(st, &c, nn, vel, 4410u + srand_n(30000u), 44118u * 16u);
        if (!ssane(&s)) {
            fails++;
            printf("  strings: random mix %u (note %u vel %u) peak %g bad %d ended %d:", (unsigned)k, (unsigned)nn,
                   (unsigned)vel, (double)s.peak, s.bad, s.ended);
            for (i = 0; i < STR_NPARAMS; i++)
                printf(" %s %d", STRINGS_PARAMS[i].name, (int)c.p[PID_ENGINE + i]);
            printf("\n");
        }
    }
    CHECK(fails == 0);

    /* a held bowed note sustains (still sounding 1.5 s in); note-off releases it within the ring */
    {
        sstat_t a;
        float tail = 0.0f;
        sdefaults(&c, STR_BOWED);
        sclear(st);
        a = srun(st, &c, 60, 100, 88200u, 88200u);
        for (i = 66150u; i < 88200u; i++)
            tail = fm_maxf(tail, fm_fabsf(grv_ts_cap[i]));
        CHECK(!a.ended && tail > 0.1f);
        a = srun(st, &c, 60, 100, 22050u, 44118u * 4u);
        CHECK(a.ended && a.frames < 22050u + 44118u);
        c.p[STR_DECAY] = 0;           /* the shortest ring: under 200 ms */
        a = srun(st, &c, 60, 100, 22050u, 44118u * 4u);
        CHECK(a.ended && a.frames < 22050u + 8820u);
        /* plucked: note-off damps a long string (DECAY at its top) to well under a second */
        sdefaults(&c, STR_PLUCKED);
        c.p[STR_DECAY] = 127;
        a = srun(st, &c, 48, 100, 22050u, 44118u * 16u);
        CHECK(a.ended && a.frames < 22050u + 44118u);
        a = srun(st, &c, 48, 100, 44118u * 20u, 44118u * 3u);
        CHECK(!a.ended);              /* held, it rings on */
    }

    /* the hook moves BRIGHT under a held note: darker, smoothly, no step */
    {
        engine_note_t n1;
        float b[GROOVE_CTL], e_open = 0.0f, e_dark = 0.0f, jump = 0.0f, inner = 0.0f, last = 0.0f;
        uint32_t f;
        sdefaults(&c, STR_BOWED);
        c.p[STR_BRIGHT] = 100;
        c.p[STR_VIB] = 0;
        sclear(st);
        n1 = snote(&c, 57, 110);
        STRINGS_OPS.note_on(st, &n1);
        for (f = 0; f < 44118u; f += GROOVE_CTL) {
            if (f == 22016u)
                c.p[STR_BRIGHT] = 0;
            strings_control(st, &n1);
            for (i = 0; i < GROOVE_CTL; i++)
                b[i] = 0.0f;
            STRINGS_OPS.render(st, b, GROOVE_CTL);
            for (i = 1; i < GROOVE_CTL; i++) {
                float hp = b[i] - b[i - 1u];
                if (f >= 11025u && f < 22016u)
                    e_open += hp * hp;
                if (f >= 33075u)
                    e_dark += hp * hp;
                if (f >= 11025u)
                    inner = fm_maxf(inner, fm_fabsf(hp));
            }
            if (f >= 11025u)
                jump = fm_maxf(jump, fm_fabsf(b[0] - last));
            last = b[GROOVE_CTL - 1u];
        }
        CHECK(e_dark < e_open * 0.5f);
        /* a bright saw has steep edges of its own: no step across a call may be bigger than one inside a call */
        CHECK(jump <= inner * 1.1f);
        if (jump > inner * 1.1f)
            printf("  strings: BRIGHT step %g, the wave's own steps %g\n", (double)jump, (double)inner);
    }

    strings_register();
    {
        param_sel_t sel = {ENG_STRINGS, 0, {0, 0}};
        CHECK(params_def(&sel, PID_ENGINE + STR_MODE) == &STRINGS_PARAMS[STR_MODE]);
    }
    strings_attach(0, 0);
}
