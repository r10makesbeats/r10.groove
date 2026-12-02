/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The BRASS engine: every instrument sounds at its defaults, with every mute; every knob at both ends and random
 * mixes of them stay finite, denormal-free, audible (peak 0.01 .. 1) and end after note-off; the pitch is within 5
 * cents over each instrument's range, solo and as a section; a held note sustains and note-off releases it within
 * the instrument's short release; the breath opens the tone (darker in the first milliseconds than once it speaks). */
#include "t.h"
#include "engines/brass.h"
#include "engines/osc.h"
#include "groove.h"
#include "fastmath.h"

void test_brass(void);

typedef struct { int32_t p[128]; } bctx_t;

static int32_t bget(const void *c, uint32_t id) { return ((const bctx_t *)c)->p[id & 127u]; }

static void bdefaults(bctx_t *c)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    for (i = 0; i < BR_NPARAMS; i++)
        c->p[PID_ENGINE + i] = BRASS_PARAMS[i].def;
}

static brass_slot_t grv_tbr_slots[4];
#define BRCAP 88236u                  /* two seconds captured */
static float grv_tbr_cap[BRCAP];

typedef struct {
    float peak;
    uint32_t frames;                  /* until the voice ended */
    int bad, ended;
} brstat_t;

static engine_note_t brnote(const bctx_t *c, uint8_t note, uint8_t vel)
{
    engine_note_t n;
    n.note = note, n.vel = vel, n.accent = 1, n.kit = 0, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = bget;
    n.getf = 0;
    n.ctx = c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    return n;
}

/* play a note (the hook called every tick, as the pool does), hold it, release, run until it ends (or max) */
static brstat_t brrun(uint32_t *st, const bctx_t *c, uint8_t note, uint8_t vel, uint32_t hold, uint32_t max)
{
    uint32_t f = 0, i;
    float b[GROOVE_CTL];
    engine_note_t n = brnote(c, note, vel);
    brstat_t s = {0.0f, 0, 0, 0};
    BRASS_OPS.note_on(st, &n);
    while (f < max) {
        int alive;
        if (f >= hold && f < hold + GROOVE_CTL)
            BRASS_OPS.note_off(st);
        brass_control(st, &n);
        for (i = 0; i < GROOVE_CTL; i++)
            b[i] = 0.0f;
        alive = BRASS_OPS.render(st, b, GROOVE_CTL);
        for (i = 0; i < GROOVE_CTL; i++) {
            float x = b[i], a = fm_fabsf(x);
            if (x != x || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            if (f + i < BRCAP)
                grv_tbr_cap[f + i] = x;
            s.peak = fm_maxf(s.peak, a);
        }
        f += GROOVE_CTL;
        if (!alive) {
            s.ended = 1;
            break;
        }
    }
    for (i = f; i < BRCAP; i++)
        grv_tbr_cap[i] = 0.0f;
    s.frames = f;
    return s;
}

static float brcorr(uint32_t a, uint32_t len, uint32_t lag)
{
    float num = 0.0f, e0 = 0.0f, e1 = 0.0f;
    uint32_t i;
    for (i = a; i < a + len; i++) {
        num += grv_tbr_cap[i] * grv_tbr_cap[i + lag];
        e0 += grv_tbr_cap[i] * grv_tbr_cap[i];
        e1 += grv_tbr_cap[i + lag] * grv_tbr_cap[i + lag];
    }
    return num * fm_rsqrtf(e0 * e1 + 1e-30f);
}

/* the period in the capture from a, by normalised autocorrelation at m periods (m so the lag is at least ~300
 * samples: a high note's period is measured over many), refined by a parabola */
static float brperiod(uint32_t a, uint32_t len, float expect)
{
    uint32_t m = (uint32_t)(300.0f / expect) + 1u, lo, hi, L, best;
    float e = expect * (float)m, bv = -2.0f, ym, y0, yp, den;
    lo = (uint32_t)(e - fm_maxf(e * 0.03f, 2.0f));
    hi = (uint32_t)(e + fm_maxf(e * 0.03f, 2.0f)) + 1u;
    best = lo;
    for (L = lo; L <= hi; L++) {
        float v = brcorr(a, len, L);
        if (v > bv) {
            bv = v;
            best = L;
        }
    }
    ym = brcorr(a, len, best - 1u);
    y0 = brcorr(a, len, best);
    yp = brcorr(a, len, best + 1u);
    den = ym - 2.0f * y0 + yp;
    return ((float)best + (den < 0.0f ? 0.5f * (ym - yp) / den : 0.0f)) / (float)m;
}

static float brcents(float ratio) { return 1200.0f * fm_log2f(ratio); }

static int brsane(const brstat_t *s) { return !s->bad && s->ended && s->peak > 0.01f && s->peak < 1.0f; }

static void brclear(uint32_t *st)
{
    uint32_t i;
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        st[i] = 0;
}

static uint32_t grv_tbr_rng = 12345u;
static uint32_t brrand_n(uint32_t n)
{
    grv_tbr_rng = grv_tbr_rng * 1664525u + 1013904223u;
    return (grv_tbr_rng >> 8) % n;
}

void test_brass(void)
{
    /* each instrument's written range (sounding): trumpet F#3-D6, horn B1-F5, trombone E2-D5, low brass D1-F4,
     * the sax-like reed C#3-A5 */
    static const uint8_t LO[BR_NINSTR] = {54, 35, 40, 26, 49}, HI[BR_NINSTR] = {86, 77, 74, 65, 81};
    bctx_t c;
    uint32_t st[ENGINE_VOICE_BYTES / 4u], in, mu, i, k, note, fails = 0;
    float worst = 0.0f;

    osc_init();
    brass_attach(0, 0);
    bdefaults(&c);
    brclear(st);
    {
        engine_note_t n = brnote(&c, 60, 100);
        float b[64] = {0};
        BRASS_OPS.note_on(st, &n);
        CHECK(BRASS_OPS.render(st, b, 64) == 0 && b[10] == 0.0f);
    }
    brass_attach(grv_tbr_slots, sizeof grv_tbr_slots);
    CHECK(brass_slots() == 4u);

    /* every instrument with every mute, mid-range, loud and soft: a real level, under full scale, it ends */
    for (in = 0; in < BR_NINSTR; in++)
        for (mu = 0; mu < BR_NMUTES; mu++) {
            brstat_t s;
            uint8_t mid = (uint8_t)((LO[in] + HI[in]) / 2u);
            bdefaults(&c);
            c.p[BR_INSTR] = (int32_t)in;
            c.p[BR_MUTE] = (int32_t)mu;
            brclear(st);
            s = brrun(st, &c, mid, 127, 44118u, 44118u * 4u);
            CHECK(brsane(&s) && s.peak > 0.1f);
            printf("  brass: %s %s peak %.3f, ends %u ms after note-off\n", BRASS_PARAMS[BR_INSTR].labels[in],
                   BRASS_PARAMS[BR_MUTE].labels[mu], (double)s.peak, (unsigned)((s.frames - 44118u) * 1000u / 44118u));
            if (!brsane(&s) || s.peak <= 0.1f)
                printf("  brass: %s mute %u peak %g bad %d ended %d\n", BRASS_PARAMS[BR_INSTR].labels[in], (unsigned)mu,
                       (double)s.peak, s.bad, s.ended);
            s = brrun(st, &c, mid, 20, 22050, 44118u * 4u);
            CHECK(brsane(&s));
        }

    /* in tune within 5 cents over each instrument's range, solo (no vibrato) and as the default section, 0.4 s in
     * (past the scoop at its deepest) */
    for (in = 0; in < BR_NINSTR; in++)
        for (k = 0; k < 2u; k++)
            for (note = LO[in]; note <= HI[in]; note++) {
                float want = 440.0f * fm_exp2f(((float)note - 69.0f) / 12.0f), err;
                bdefaults(&c);
                c.p[BR_INSTR] = (int32_t)in;
                c.p[BR_VIB] = 0;
                c.p[BR_SCOOP] = 100;
                if (!k)
                    c.p[BR_ENSEM] = 0;
                brclear(st);
                brrun(st, &c, (uint8_t)note, 110, 88200u, 44118u);
                err = brcents(GROOVE_SR / brperiod(17640u, 6000u, GROOVE_SR / want) / want);
                worst = fm_maxf(worst, fm_fabsf(err));
                if (fm_fabsf(err) > 5.0f) {
                    fails++;
                    printf("  brass: %s %s note %u is %.2f cents out\n", BRASS_PARAMS[BR_INSTR].labels[in],
                           k ? "section" : "solo", (unsigned)note, (double)err);
                }
            }
    CHECK(fails == 0);
    printf("  brass: worst tuning error %.2f cents\n", (double)worst);

    /* every knob at both ends, every instrument at the bottom and the top of its range: stable, audible, bounded */
    fails = 0;
    for (in = 0; in < BR_NINSTR; in++)
        for (i = 1; i < BR_NPARAMS; i++)
            for (k = 0; k < 4u; k++) {
                brstat_t s;
                bdefaults(&c);
                c.p[BR_INSTR] = (int32_t)in;
                c.p[PID_ENGINE + i] = k & 1u ? BRASS_PARAMS[i].max : BRASS_PARAMS[i].min;
                brclear(st);
                s = brrun(st, &c, k & 2u ? HI[in] : LO[in], 127, 22050, 44118u * 4u);
                if (!brsane(&s)) {
                    fails++;
                    printf("  brass: %s %s=%d peak %g bad %d ended %d\n", BRASS_PARAMS[BR_INSTR].labels[in],
                           BRASS_PARAMS[i].name, (int)c.p[PID_ENGINE + i], (double)s.peak, s.bad, s.ended);
                }
            }
    CHECK(fails == 0);

    /* random mixes of every knob, notes and velocities */
    fails = 0;
    for (k = 0; k < 150u; k++) {
        brstat_t s;
        uint8_t nn = (uint8_t)(24u + brrand_n(72u)), vel = (uint8_t)(1u + brrand_n(127u));
        for (i = 0; i < BR_NPARAMS; i++) {
            const param_def_t *d = &BRASS_PARAMS[i];
            c.p[PID_ENGINE + i] = d->min + (int32_t)brrand_n((uint32_t)(d->max - d->min + 1));
        }
        brclear(st);
        s = brrun(st, &c, nn, vel, 2205u + brrand_n(30000u), 44118u * 4u);
        if (!brsane(&s)) {
            fails++;
            printf("  brass: random mix %u (note %u vel %u) peak %g bad %d ended %d:", (unsigned)k, (unsigned)nn,
                   (unsigned)vel, (double)s.peak, s.bad, s.ended);
            for (i = 0; i < BR_NPARAMS; i++)
                printf(" %s %d", BRASS_PARAMS[i].name, (int)c.p[PID_ENGINE + i]);
            printf("\n");
        }
    }
    CHECK(fails == 0);

    /* a held note sustains; note-off stops the breath: every instrument ends within 400 ms */
    for (in = 0; in < BR_NINSTR; in++) {
        brstat_t a;
        float tail = 0.0f;
        bdefaults(&c);
        c.p[BR_INSTR] = (int32_t)in;
        brclear(st);
        a = brrun(st, &c, (uint8_t)((LO[in] + HI[in]) / 2u), 100, 88200u, 88200u);
        for (i = 66150u; i < 88200u; i++)
            tail = fm_maxf(tail, fm_fabsf(grv_tbr_cap[i]));
        CHECK(!a.ended && tail > 0.05f);
        a = brrun(st, &c, (uint8_t)((LO[in] + HI[in]) / 2u), 100, 22050u, 44118u * 4u);
        CHECK(a.ended && a.frames < 22050u + 17647u);
    }

    /* the breath opens the tone: the first 15 ms are darker (less of the top, by the first difference's share of
     * the energy) than the sustain; and a harder note is brighter than a soft one */
    {
        float e[4] = {0}, d[4] = {0};
        bdefaults(&c);
        c.p[BR_BREATH] = 0;
        c.p[BR_ENSEM] = 0;
        c.p[BR_ATTACK] = 0;
        c.p[BR_SCOOP] = 0;
        brclear(st);
        brrun(st, &c, 60, 127, 44118u, 44118u);
        for (i = 1; i < 662u; i++) {
            float h = grv_tbr_cap[i] - grv_tbr_cap[i - 1u];
            e[0] += grv_tbr_cap[i] * grv_tbr_cap[i];
            d[0] += h * h;
        }
        for (i = 22050u; i < 26460u; i++) {
            float h = grv_tbr_cap[i] - grv_tbr_cap[i - 1u];
            e[1] += grv_tbr_cap[i] * grv_tbr_cap[i];
            d[1] += h * h;
        }
        brrun(st, &c, 60, 30, 44118u, 44118u);
        for (i = 22050u; i < 26460u; i++) {
            float h = grv_tbr_cap[i] - grv_tbr_cap[i - 1u];
            e[2] += grv_tbr_cap[i] * grv_tbr_cap[i];
            d[2] += h * h;
        }
        CHECK(d[0] / e[0] < 0.7f * d[1] / e[1]);
        CHECK(d[2] / e[2] < 0.7f * d[1] / e[1]);
        printf("  brass: brightness onset %.4f sustain %.4f soft %.4f\n", (double)(d[0] / e[0]), (double)(d[1] / e[1]),
               (double)(d[2] / e[2]));
    }

    brass_register();
    {
        param_sel_t sel = {ENG_BRASS, 0, {0, 0}};
        CHECK(params_def(&sel, PID_ENGINE + BR_INSTR) == &BRASS_PARAMS[BR_INSTR]);
    }
    brass_attach(0, 0);
}
