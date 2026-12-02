/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's newer families, one suite each (ANALOG, FM DRUM, MODAL: engines/kit_analog.c, kit_fm.c, kit_modal.c):
 * every model at every knob's ends is finite, under full scale and ends; every knob is audible (its two ends sound
 * apart); the family's models are told apart at their defaults; each model keeps its level and length at 22 and
 * 11 kHz (the rate contract; their pitch: tests/unit/test_rate.c); the hats choke each other (engine.h DRUM_CHOKE;
 * the pool's fade: test_voice.c); the factory kits of each family write only values that differ from the defaults.
 * test_kit.c sweeps every model too (random mixes, DECAY's reach). */
#include <math.h>
#include "t.h"
#include "engines/kit.h"
#include "store/preset.h"
#include "groove.h"
#include "fastmath.h"

void test_kit_analog(void);
void test_kit_fm(void);
void test_kit_modal(void);

typedef struct { int32_t p[128]; } fctx_t;

static int32_t fget(const void *c, uint32_t id) { return ((const fctx_t *)c)->p[id & 127u]; }

static void fdefaults(fctx_t *c, uint32_t m)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    c->p[KP_MODEL] = (int32_t)m;
    for (i = 0; i < KIT_PARAMS; i++)
        c->p[PID_DRUM + i] = KIT_TABLES[m][i].def;
}

#define FCAP (44118u * 2u)            /* the first 2 s at 44.1 kHz */
#define FMAX (44118u * 12u)
static float grv_fa[FCAP], grv_fb[FCAP];

typedef struct {
    float peak;
    uint32_t frames;                  /* at the voice's rate, until it said it was done */
    int bad, ended;
} fstat_t;

/* one accented hit at rsh into buf (its first FCAP >> rsh frames; zeros after) */
static fstat_t frun(const fctx_t *c, uint32_t rsh, float *buf)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0, i, k = ENGINE_CTL(rsh), cap = FCAP >> rsh;
    float b[GROOVE_CTL];
    engine_note_t n;
    fstat_t s = {0.0f, 0, 0, 0};
    kit_seed_reset();                 /* every render the same noise: only the knob differs */
    n.note = 0, n.vel = 127, n.accent = 1, n.kit = 1, n.lane = 0, n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = fget, n.getf = 0, n.ctx = c;
    engine_note_rate(&n, rsh);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    KIT_OPS.note_on(st, &n);
    for (i = 0; i < cap; i++)
        buf[i] = 0.0f;
    while (f < (FMAX >> rsh)) {
        int alive;
        for (i = 0; i < k; i++)
            b[i] = 0.0f;
        alive = KIT_OPS.render(st, b, k);
        for (i = 0; i < k; i++) {
            float a = fm_fabsf(b[i]);
            if (b[i] != b[i] || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            s.peak = fm_maxf(s.peak, a);
            if (f + i < cap)
                buf[f + i] = b[i];
        }
        f += k;
        if (!alive) {
            s.ended = 1;
            break;
        }
    }
    s.frames = f;
    return s;
}

/* how far apart two renders are: the difference's energy over theirs (0 the same, 1 unrelated), over the first 2 s
 * or over the attack (the first 60 ms: a strike's knob changes only that, and an attack is what the ear hears
 * first), whichever is further */
static double fapart_n(uint32_t len)
{
    double d = 0.0, e = 1e-30;
    uint32_t i;
    for (i = 0; i < len; i++) {
        double x = (double)grv_fa[i], y = (double)grv_fb[i];
        d += (x - y) * (x - y);
        e += x * x + y * y;
    }
    return d / e;
}

static double fapart(void)
{
    double a = fapart_n(FCAP), b = fapart_n(2647u);
    return a > b ? a : b;
}

static void family(const char *name, uint32_t m0, uint32_t m1)
{
    fctx_t c;
    uint32_t m, i, j, bad = 0, mute = 0, alike = 0, rate = 0;
    for (m = m0; m < m1; m++) {
        fstat_t a, b;
        for (i = 0; i < KIT_PARAMS; i++) {
            const param_def_t *d = &KIT_TABLES[m][i];
            fdefaults(&c, m);
            c.p[PID_DRUM + i] = d->min;
            a = frun(&c, 0, grv_fa);
            c.p[PID_DRUM + i] = d->max;
            b = frun(&c, 0, grv_fb);
            if (a.bad || b.bad || !a.ended || !b.ended || a.peak >= 1.0f || b.peak >= 1.0f || a.peak < 0.01f
                || b.peak < 0.01f) {
                bad++;
                printf("  %s: %s %s ends: peak %g / %g, bad %d / %d, ended %d / %d\n", name, DRUM_NAMES[m], d->name,
                       (double)a.peak, (double)b.peak, a.bad, b.bad, a.ended, b.ended);
            }
            if (fapart() < 0.01) {    /* the knob's two ends sound the same: it does nothing */
                mute++;
                printf("  %s: %s %s is not audible (%.4f apart)\n", name, DRUM_NAMES[m], d->name, fapart());
            }
        }
        /* the rate contract: at 22 and 11 kHz the hit keeps its level and its length */
        fdefaults(&c, m);
        a = frun(&c, 0, grv_fa);
        for (j = 1; j < ENGINE_RATES; j++) {
            float lr;
            b = frun(&c, j, grv_fb);
            lr = (float)(b.frames << j) / (float)a.frames;
            /* (at 11 kHz a hat's or a shaker's band is mostly over the Nyquist: only a sound there, not its level) */
            if (b.bad || !b.ended || b.peak < (j == 1u ? 0.4f * a.peak : 0.01f) || b.peak >= 1.0f || lr < 0.75f
                || lr > 1.33f) {
                rate++;
                printf("  %s: %s at rate %u: peak %g (%g at 44 kHz), length x%.2f\n", name, DRUM_NAMES[m],
                       (unsigned)j, (double)b.peak, (double)a.peak, (double)lr);
            }
        }
    }
    /* the family's models are told apart at their defaults */
    for (m = m0; m < m1; m++)
        for (j = m + 1u; j < m1; j++) {
            fdefaults(&c, m);
            frun(&c, 0, grv_fa);
            fdefaults(&c, j);
            frun(&c, 0, grv_fb);
            if (fapart() < 0.2) {
                alike++;
                printf("  %s: %s and %s sound alike (%.3f apart)\n", name, DRUM_NAMES[m], DRUM_NAMES[j], fapart());
            }
        }
    CHECK(bad == 0);
    CHECK(mute == 0);
    CHECK(alike == 0);
    CHECK(rate == 0);
    /* the family's factory kits: its models, and only values that differ from the defaults */
    {
        uint32_t k, s, found = 0;
        for (k = 0; k < KIT_FACTORY; k++) {
            uint32_t own = 0;
            for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
                const factory_drum_t *fd = &FACTORY_KITS[k].s[s];
                own += fd->model >= m0 && fd->model < m1;
                if (fd->model < m0 || fd->model >= m1)
                    continue;
                for (i = 0; i < 8u && fd->pv[i].id1; i++)
                    if (fd->pv[i].id1 - 1u >= PID_DRUM && fd->pv[i].id1 - 1u < PID_DRUM + KIT_PARAMS)
                        CHECK(fd->pv[i].v != KIT_TABLES[fd->model][fd->pv[i].id1 - 1u - PID_DRUM].def);
            }
            found += own == GROOVE_KIT_SOUNDS;
        }
        CHECK(found == 1u);           /* one kit of the family alone */
    }
    printf("  %s: %u models, %u knobs at both ends, at 3 rates: %u bad, %u not audible, %u alike, %u off-rate\n",
           name, (unsigned)(m1 - m0), (unsigned)((m1 - m0) * KIT_PARAMS), (unsigned)bad, (unsigned)mute,
           (unsigned)alike, (unsigned)rate);
}

void test_kit_analog(void)
{
    family("ANALOG", DRUM_ANALOG0, DRUM_FM0);
    CHECK(DRUM_CHOKE[DRUM_TIGHT] && DRUM_CHOKE[DRUM_TIGHT] == DRUM_CHOKE[DRUM_LOOSE]);
    CHECK(DRUM_CHOKE[DRUM_TIGHT] == DRUM_CHOKE[DRUM_CHAT]);   /* one hi-hat a kit, whichever families */
    CHECK(!DRUM_CHOKE[DRUM_WASH] && !DRUM_CHOKE[DRUM_THUMP]);
}

void test_kit_fm(void)
{
    family("FM DRUM", DRUM_FM0, DRUM_MODAL0);
    CHECK(DRUM_CHOKE[DRUM_CHIP] && DRUM_CHOKE[DRUM_CHIP] == DRUM_CHOKE[DRUM_GLASS]);
    CHECK(!DRUM_CHOKE[DRUM_SHEEN] && !DRUM_CHOKE[DRUM_ZAP]);
}

void test_kit_modal(void)
{
    uint32_t m;
    family("MODAL", DRUM_MODAL0, DRUM_COUNT);
    for (m = DRUM_MODAL0; m < DRUM_COUNT; m++)
        CHECK(!DRUM_CHOKE[m]);
    /* the picklist's groups follow the ids (each family appended whole) */
    CHECK(drum_group(DRUM_SNAP) == DRUM_GRP_CLASSIC && drum_group(DRUM_THUMP) == DRUM_GRP_ANALOG);
    CHECK(drum_group(DRUM_WASH) == DRUM_GRP_ANALOG && drum_group(DRUM_ZAP) == DRUM_GRP_FM);
    CHECK(drum_group(DRUM_SHEEN) == DRUM_GRP_FM && drum_group(DRUM_SKIN) == DRUM_GRP_MODAL);
    CHECK(drum_group(DRUM_BRONZE) == DRUM_GRP_MODAL);
}
