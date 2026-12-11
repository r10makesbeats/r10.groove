/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT engine: every model sounds at its defaults; every knob at both ends (and random mixes of them) stays
 * finite, denormal-free, audible and under full scale, and the voice ends; the kick's pitch follows TUNE; DECAY
 * lengthens every model's decay; a widened knob (kit_kw) keeps its default's value exactly and reaches past both ends. */
#include "t.h"
#include "engines/kit.h"
#include "groove.h"
#include "fastmath.h"

void test_kit(void);
/* (engines/kit_voice.h, the KIT's own: the widened knobs' mapping) */
float kit_kw(const engine_note_t *n, uint32_t m, uint32_t i, float lo, float hi);

typedef struct { int32_t p[128]; } kctx_t;

static int32_t kget(const void *c, uint32_t id) { return ((const kctx_t *)c)->p[id & 127u]; }

static void kdefaults(kctx_t *c, uint32_t m)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    c->p[KP_MODEL & 127u] = (int32_t)m;
    for (i = 0; i < kit_params(m); i++)
        c->p[pid_drum(i)] = KIT_TABLES[m][i].def;
}

typedef struct {
    float peak;
    uint32_t frames;                  /* until the voice said it was done */
    uint32_t t40;                     /* first block (in frames) after the peak whose peak is 40 dB under it */
    int bad;                          /* a NaN, an infinity or a denormal came out */
    int ended;
} kstat_t;

#define KMAX_FRAMES (44118u * 12u)
static float grv_tk_cap[44118];       /* the first second, for pitch measurements */

static kstat_t krun(const kctx_t *c, uint8_t vel, uint8_t accent)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0, i;
    float b[GROOVE_CTL];
    engine_note_t n;
    kstat_t s = {0.0f, 0, 0, 0, 0};
    uint32_t peak_at = 0;
    n.note = 0, n.vel = vel, n.accent = accent, n.kit = 1, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = kget;
    n.getf = 0;
    n.ctx = c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    KIT_OPS.note_on(st, &n);
    while (f < KMAX_FRAMES) {
        int alive;
        float bp = 0.0f;
        if (f == 22016u && kit_held((uint32_t)c->p[KP_MODEL & 127u]))   /* (a model the note holds: let go at 0.5 s) */
            KIT_OPS.note_off(st);
        for (i = 0; i < GROOVE_CTL; i++)
            b[i] = 0.0f;
        alive = KIT_OPS.render(st, b, GROOVE_CTL);
        for (i = 0; i < GROOVE_CTL; i++) {
            float x = b[i], a = fm_fabsf(x);
            if (x != x || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            if (f + i < 44118u)
                grv_tk_cap[f + i] = x;
            bp = fm_maxf(bp, a);
        }
        if (bp > s.peak) {
            s.peak = bp;
            peak_at = f;
            s.t40 = 0;
        } else if (!s.t40 && bp < s.peak * 0.01f && f > peak_at) {
            s.t40 = f;
        }
        f += GROOVE_CTL;
        if (!alive) {
            s.ended = 1;
            break;
        }
    }
    if (!s.t40)
        s.t40 = f;
    s.frames = f;
    for (i = f; i < 44118u; i++)
        grv_tk_cap[i] = 0.0f;
    return s;
}

static int ksane(const kstat_t *s) { return !s->bad && s->ended && s->peak > 0.01f && s->peak < 1.0f; }

/* the pitch between frames a and b, by counting rising zero crossings (with sub-sample positions) */
static float kpitch(uint32_t a, uint32_t b)
{
    float first = -1.0f, last = 0.0f;
    uint32_t i, cnt = 0;
    for (i = a + 1u; i < b; i++)
        if (grv_tk_cap[i - 1u] < 0.0f && grv_tk_cap[i] >= 0.0f) {
            float pos = (float)(i - 1u) + grv_tk_cap[i - 1u] / (grv_tk_cap[i - 1u] - grv_tk_cap[i]);
            if (first < 0.0f)
                first = pos;
            else
                cnt++;
            last = pos;
        }
    return cnt ? (float)cnt * 44117.647f / (last - first) : 0.0f;
}

void test_kit(void)
{
    kctx_t c;
    uint32_t m, i, k, fails = 0;
    uint32_t rng = 12345u;

    kit_seed_reset();                 /* the same hits whatever ran before (the seed runs on across hits) */
    /* the contract: the voice fits, every model has a table, TUNE and DECAY come first (a model the note holds has
     * no DECAY: its length is the note's) */
    for (m = 0; m < DRUM_COUNT; m++) {
        CHECK(KIT_TABLES[m] != 0);
        CHECK(KIT_TABLES[m][0].name[0] == 'T' && (KIT_TABLES[m][1].name[0] == 'D' || kit_held(m)));
        for (i = 0; i < KIT_PARAMS; i++)
            CHECK(KIT_TABLES[m][i].def >= KIT_TABLES[m][i].min && KIT_TABLES[m][i].def <= KIT_TABLES[m][i].max);
    }

    /* the widened knobs (0.2.23): at the default exactly the registered value (a kit at its defaults renders as
     * before), a step beside it within a tenth of a step of the registered one, the ends past the registered ends */
    for (m = 0; m < DRUM_COUNT; m++)
        for (i = 0; i < KIT_PARAMS; i++) {
            const param_def_t *d = &KIT_TABLES[m][i];
            engine_note_t n;
            float step, up;
            int32_t v = d->def < d->max ? d->def + 1 : d->def - 1;
            if (d->fmt == PF_INT || d->fmt == PF_ENUM || d->max <= d->min)   /* (counts and choices: never widened) */
                continue;
            kdefaults(&c, m);
            n.get = kget, n.ctx = &c, n.pitch = 0.0f, n.sr = 44117.647f;
            CHECK(kit_kw(&n, m, i, 1.0f, 1.0f) == params_phys(d, d->def));
            step = fm_fabsf(params_phys(d, v) - params_phys(d, d->def));
            c.p[PID_DRUM + i] = v;
            CHECK(fm_fabsf(kit_kw(&n, m, i, 1.0f, 1.0f) - params_phys(d, d->def)) <= 2.0f * step + 1e-6f);
            c.p[PID_DRUM + i] = d->max;
            up = params_phys(d, d->max) > params_phys(d, d->min) ? 1.0f : -1.0f;
            if (d->def < d->max)
                CHECK(up * (kit_kw(&n, m, i, 0.0f, 0.5f) - params_phys(d, d->max)) > 0.0f);
            c.p[PID_DRUM + i] = d->min;
            if (d->def > d->min)
                CHECK(up * (params_phys(d, d->min) - kit_kw(&n, m, i, 0.5f, 0.0f)) > 0.0f);
        }

    /* every model at its defaults, accented and soft (the chain scales the level by velocity: a soft hit here is
     * only a softer attack, and an unaccented one a little quieter) */
    for (m = 0; m < DRUM_COUNT; m++) {
        kstat_t s, w;
        kdefaults(&c, m);
        s = krun(&c, 127, 1);
        CHECK(ksane(&s));
        CHECK(s.peak > 0.2f);         /* a full hit is a real level, not a whisper */
        w = krun(&c, 20, 0);
        CHECK(ksane(&w) && w.peak < s.peak * 1.2f);   /* (noise models: hit-to-hit noise moves the peak) */
        if (!ksane(&s) || s.peak <= 0.2f || !ksane(&w) || w.peak >= s.peak * 1.2f)
            printf("  kit: model %u peak %g, soft %g\n", (unsigned)m, (double)s.peak, (double)w.peak);
    }

    /* every knob of every model at both ends: stable, audible, under full scale, and it ends */
    for (m = 0; m < DRUM_COUNT; m++)
        for (i = 0; i < KIT_PARAMS; i++)
            for (k = 0; k < 2u; k++) {
                kstat_t s;
                kdefaults(&c, m);
                c.p[PID_DRUM + i] = k ? KIT_TABLES[m][i].max : KIT_TABLES[m][i].min;
                s = krun(&c, 127, 1);
                if (!ksane(&s)) {
                    fails++;
                    printf("  kit: model %u param %s=%d peak %g bad %d ended %d\n", (unsigned)m,
                           KIT_TABLES[m][i].name, (int)c.p[PID_DRUM + i], (double)s.peak, s.bad, s.ended);
                }
            }
    CHECK(fails == 0);

    /* random mixes of every knob's extremes and middles (a worst case is usually a combination) */
    fails = 0;
    kit_seed_reset();                 /* (0.5.7: the mixes' noise as it was, whatever models came before) */
    for (k = 0; k < 400u + 7u * 12u + 4u * 12u; k++) {   /* (the first 400 as before 0.5.7, over the first 53
                                                         * models; then CIRCUIT's first 14, then its hats: 0.5.9) */
        kstat_t s;
        m = k < 400u ? k % DRUM_FX_END : k < 484u ? DRUM_CIRC0 + (k - 400u) % 14u : DRUM_SNICK + (k - 484u) % 4u;
        kdefaults(&c, m);
        for (i = 0; i < KIT_PARAMS; i++) {
            const param_def_t *d = &KIT_TABLES[m][i];
            uint32_t pick;
            rng = rng * 1664525u + 1013904223u;
            pick = (rng >> 24) % 3u;
            c.p[PID_DRUM + i] = pick == 0 ? d->min : pick == 1 ? d->max : (d->min + d->max) / 2;
        }
        s = krun(&c, 127, 1);
        if (!ksane(&s)) {
            fails++;
            printf("  kit: random mix %u (model %u) peak %g bad %d ended %d\n", (unsigned)k, (unsigned)m,
                   (double)s.peak, s.bad, s.ended);
        }
    }
    CHECK(fails == 0);

    /* the kick's tail pitch follows TUNE (measured 250..600 ms in, after the sweep) */
    for (k = 0; k <= 127u; k += 32u) {
        kstat_t s;
        float want, got;
        kdefaults(&c, DRUM_KICK);
        c.p[PID_DRUM + 0] = (int32_t)(k > 127u ? 127u : k);
        c.p[PID_DRUM + 1] = 120;      /* a long decay so the tail is there to measure */
        want = params_phys(&KIT_TABLES[DRUM_KICK][0], c.p[PID_DRUM + 0]);
        s = krun(&c, 127, 1);
        got = kpitch(11029, 26470);
        CHECK(!s.bad);
        CHECK_NEAR(got / want, 1.0f, 0.02f);
        if (fm_fabsf(got / want - 1.0f) > 0.02f)
            printf("  kit: kick TUNE %u wants %.1f Hz, plays %.1f Hz\n", (unsigned)k, (double)want, (double)got);
    }

    /* DECAY lengthens every model's decay (to -40 dB); a model the note holds: its RELEASE */
    for (m = 0; m < DRUM_COUNT; m++) {
        kstat_t a, b;
        uint32_t at = m == DRUM_SIREN ? PID_DRUM + 7u : m == DRUM_HORN ? pid_drum(8) : PID_DRUM + 1u;
        kdefaults(&c, m);
        if (m == DRUM_ALARM)
            c.p[PID_DRUM + 6] = 100;  /* (DUTY full: no gap between its turns to take for its end) */
        /* (a DECAY in beats, the FX family's RISER and ALARM: its shortest and its longest choice) */
        c.p[at] = kit_decay_beats(m) ? KIT_TABLES[m][1].min : 15;
        a = krun(&c, 127, 1);
        c.p[at] = kit_decay_beats(m) ? KIT_TABLES[m][1].max : 110;
        b = krun(&c, 127, 1);
        CHECK(b.t40 > a.t40 + a.t40 / 2u);
        if (b.t40 <= a.t40 + a.t40 / 2u)
            printf("  kit: model %u DECAY 15 -> %u frames, 110 -> %u\n", (unsigned)m, (unsigned)a.t40,
                   (unsigned)b.t40);
    }

    /* the registry gets one table per model (registering again only replaces the same tables) */
    kit_register();
    {
        param_sel_t sel = {ENG_KIT, DRUM_SNARE, {0, 0}};
        const param_def_t *d = params_def(&sel, PID_DRUM + 1);
        CHECK(d && d->name[0] == 'D');
        sel.drum = DRUM_TRIANGLE;
        CHECK(params_def(&sel, PID_DRUM + 7) == &KIT_TABLES[DRUM_TRIANGLE][7]);
    }
}
