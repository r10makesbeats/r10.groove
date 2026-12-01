/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The render split across the two cores (docs/DESIGN.md § Render, core_render): group 1 handed to the "second core"
 * in every way the platform may take it: at once (the host's plat_cpu2_run), after the first core's share (the
 * device's order at its extreme), refused (one core), dropped before it ran (cpu2_fallback). The groups touch
 * nothing of each other's, so all four give the same bits; and close to the one-core render (only the voices'
 * places in the pool, and so their sums' order, differ). */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "fastmath.h"

enum { M_NONE, M_NOW, M_LATER, M_REFUSE, M_DROP };
static int mode;
static void (*job_fn)(uint32_t);
static uint32_t job_arg;
static uint32_t clk;
static uint32_t late;                 /* the fake clock's jump in a wait: the second core "took" that much longer */
static int timed;                     /* the hooks get the clock (the timing's balance on: core_render's bias) */

static int on2(void) { return mode != M_NONE; }
static int run2(void (*fn)(uint32_t), uint32_t arg)
{
    if (mode == M_REFUSE)
        return 0;
    if (mode == M_NOW) {
        fn(arg);
        return 1;
    }
    job_fn = fn;
    job_arg = arg;
    return 1;
}
static int wait2(void)
{
    clk += late;
    if (mode == M_DROP) {
        job_fn = 0;
        return -1;
    }
    if (job_fn) {
        void (*fn)(uint32_t) = job_fn;
        job_fn = 0;
        fn(job_arg);
    }
    return 0;
}
static uint32_t ticks(void) { return clk += 7u; }

typedef struct { uint32_t hash; float energy, peak; int finite; uint32_t splits; } take_t;

/* the starter with every track playing, inserts on three, a crowd of held notes (over the pool: steals) */
static take_t take(int m, int crowd)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    take_t t = {2166136261u, 0.0f, 0.0f, 1, 0};
    uint32_t b, i;
    fx_reset();
    core_demo(&F_core);
    for (i = 3; i < 7u; i++)
        core_toggle_mute(&F_core, i);   /* the lead, bells, pad and stabs too */
    core_set_insert(&F_core, 0, 0, FX_COMP);
    core_set_insert(&F_core, 1, 0, FX_SAT);
    core_set_insert(&F_core, 2, 0, FX_CHORUS);
    /* 0.2.4: the inserts run in the groups' jobs: a FOLLOW DUCK keyed by another track (one unit with it), a TRIG
     * DUCK and a RING KEY (their keys set before the job), PHASER and TAPE on more tracks (stereo, a noise) */
    core_set_insert(&F_core, 4, 1, FX_DUCK);
    project_set_base(&F_prj, 4, 0, PID_INS2 + 1u + DUCK_SOURCE, 2);   /* (track 2) */
    project_set_base(&F_prj, 4, 0, PID_INS2 + 1u + DUCK_MODE, DUCK_FOLLOW);
    core_set_insert(&F_core, 5, 1, FX_DUCK);  /* (TRIG from the kick: the default) */
    core_set_insert(&F_core, 6, 0, FX_RING);
    project_set_base(&F_prj, 6, 0, PID_INS1 + 1u + RM_KEY, 3);
    core_set_insert(&F_core, 3, 1, FX_PHASER);
    core_set_insert(&F_core, 1, 1, FX_TAPE);
    F_core.hk.cpu2_on = on2;
    F_core.hk.cpu2_run = run2;
    F_core.hk.cpu2_wait = wait2;
    F_core.hk.ticks = timed ? ticks : 0;
    mode = m;
    job_fn = 0;
    fx_play();
    for (b = 0; b < 600u; b++) {
        if (crowd && b == 40u)
            for (i = 0; i < 6u; i++) {
                core_live(&F_core, 3, 0, 60u + i, 100);
                core_live(&F_core, 4, 0, 62u + i, 100);
                core_live(&F_core, 6, 0, 55u + i, 100);
                core_live(&F_core, 5, 0, 48u + i, 100);
            }
        if (crowd && b == 300u)
            for (i = 0; i < 6u; i++) {
                core_live(&F_core, 3, 0, 60u + i, 0);
                core_live(&F_core, 6, 0, 55u + i, 0);
            }
        core_render(&F_core, l, r, GROOVE_BLOCK);
        t.splits += F_core.split;
        for (i = 0; i < GROOVE_BLOCK; i++) {
            uint32_t u, v;
            memcpy(&u, &l[i], 4);
            memcpy(&v, &r[i], 4);
            t.hash = (t.hash ^ u) * 16777619u;
            t.hash = (t.hash ^ v) * 16777619u;
            t.energy += l[i] * l[i] + r[i] * r[i];
            t.peak = fm_maxf(t.peak, fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])));
            if (!(l[i] == l[i]) || !(r[i] == r[i]) || fm_fabsf(l[i]) > 4.0f)
                t.finite = 0;
        }
    }
    return t;
}

static void same_bits(int crowd)
{
    take_t one = take(M_NONE, crowd), again = take(M_NONE, crowd), now = take(M_NOW, crowd), later, refuse, drop;
    uint32_t jobs = F_core.jobs2;
    later = take(M_LATER, crowd);
    refuse = take(M_REFUSE, crowd);
    CHECK(F_core.redo2 > 0u && F_core.jobs2 == 0u);
    drop = take(M_DROP, crowd);
    CHECK(F_core.redo2 > 0u && F_core.jobs2 == 0u);
    CHECK(now.splits > 300u && jobs == now.splits);   /* most blocks split (a few: nothing to hand over) */
    CHECK(one.splits == 0u && one.hash == again.hash);   /* a fresh machine sounds the same (engine statics reset) */
    CHECK(now.hash == later.hash && now.hash == refuse.hash && now.hash == drop.hash);
    CHECK(now.finite && one.finite && now.peak > 0.1f && now.peak <= 1.0f);
    if (!crowd)                       /* no pool overflow: the same notes, the sums in another order */
        CHECK_NEAR(now.energy / one.energy, 1.0f, 0.01f);
    else                              /* over the pool: each core steals among its own voices */
        CHECK_NEAR(now.energy / one.energy, 1.0f, 0.25f);
}

static void units(void)
{
    uint8_t unit[GROOVE_TRACKS], cls[GROOVE_TRACKS], link[GROOVE_TRACKS];
    uint32_t t;
    fx_reset();
    core_set_engine(&F_core, 5, ENG_KIT);   /* a second kit: shares the kit's noise seed with track 1 */
    core_set_engine(&F_core, 6, ENG_KEYS);  /* a second KEYS: its tremolo phase with track 3 */
    vpool_units(&F_core.vp, unit, cls, 0);
    CHECK(unit[5] == unit[0] && unit[6] == unit[2] && unit[1] == 1u && unit[3] == 3u && unit[4] == 4u);
    CHECK((cls[0] & VPOOL_CLASS_KIT) && !(cls[3] & VPOOL_CLASS_KIT));
    /* a FOLLOW DUCK on track 9 keyed by track 5 (the second kit): one unit with the kits */
    core_set_insert(&F_core, 8, 0, FX_DUCK);
    project_set_base(&F_prj, 8, 0, PID_INS1 + 1u + DUCK_SOURCE, 6);
    project_set_base(&F_prj, 8, 0, PID_INS1 + 1u + DUCK_MODE, DUCK_FOLLOW);
    {
        static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
        core_render(&F_core, l, r, GROOVE_BLOCK);   /* (the slots read their values) */
    }
    for (t = 0; t < GROOVE_TRACKS; t++)
        link[t] = (uint8_t)mix_duck_link(&F_core, t);
    vpool_units(&F_core.vp, unit, cls, link);
    CHECK(link[8] == 5u && link[3] == 0xFFu && unit[8] == unit[0] && unit[5] == unit[0] && unit[3] == 3u);
}

/* stopped, the inserts' tails split too (their cost weighs the units: 0.2.4); the same bits as on one core's group
 * order, and both cores carry some */
static void stopped_tails(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t b, splits = 0, i;
    take(M_NOW, 0);
    core_play(&F_core);           /* (a toggle: stop) */
    for (b = 0; b < 40u; b++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        splits += F_core.split;
        for (i = 0; i < GROOVE_BLOCK; i++)
            CHECK(l[i] == l[i] && r[i] == r[i]);
    }
    CHECK(splits > 10u && F_core.mix.core_pm[1] > 0u);
    printf("  cpu2: stopped, the tails split %u of 40 blocks, core 2 %u per mille\n", (unsigned)splits,
           (unsigned)F_core.mix.core_pm[1]);
}

/* the governor on two cores: each core's estimate is its own; a core over MIX_CORE_PM sheds its own voices */
static void governor(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t b;
    timed = 1;
    late = 0;
    take(M_NOW, 1);
    CHECK(F_core.mix.cores == 2u && F_core.mix.core_pm[1] > 0u && F_core.job_ticks > 0u);
    CHECK(F_core.mix.core_pm[0] + F_core.mix.core_pm[1] == F_core.mix.total_pm);
    core_overload(&F_core);           /* measured over: the dearer core sheds released voices */
    b = F_core.vp.sheds;
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(F_core.vp.sheds >= b);
    timed = 0;
}

/* the timing's balance: a second core that keeps the first waiting gets less; one done first gets more; bounded */
static void balance(void)
{
    timed = 1;
    late = 0;
    take(M_NOW, 0);
    CHECK(F_core.bias > 100 && F_core.bias <= 250);
    late = 40000u;                    /* (about 29 % of a block) */
    take(M_LATER, 0);
    CHECK(F_core.bias < -100 && F_core.bias >= -250);
    timed = 0;
    late = 0;
}

void test_cpu2(void)
{
    same_bits(0);
    same_bits(1);
    units();
    stopped_tails();
    governor();
    balance();
}
