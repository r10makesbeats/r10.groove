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
static uint32_t slow;                 /* .. after a job run at once: the first core's own leg that much longer */
static int timed;                     /* the hooks get the clock (the timing's balance on: core_render's bias) */
static int asis;                      /* take: the project as written (mix_t.noshed: no shed, no admission) */

static int on2(void) { return mode != M_NONE; }
static int run2(void (*fn)(uint32_t), uint32_t arg)
{
    if (mode == M_REFUSE)
        return 0;
    if (mode == M_NOW) {
        fn(arg);
        clk += slow;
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
    F_core.mix.noshed = (uint8_t)asis;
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
    /* (as written: one core's budget is half of two's, so the governor's admission (0.2.13) steals on one core what
     * two cores play; the split's own sameness is what is compared here) */
    take_t one = ((void)(asis = 1), take(M_NONE, crowd)), again = take(M_NONE, crowd), now = take(M_NOW, crowd), later,
           refuse, drop;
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
    asis = 0;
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

/* A single long render must not cut notes released much later just because the
 * meter is still flashing. Renewed reports keep protecting the same workload. */
static void overload_recovery(void)
{
    float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t two, repeat, i, b;
    for (two = 0; two < 2u; two++)
        for (repeat = 0; repeat < 2u; repeat++) {
            fx_reset();
            mode = two ? M_NOW : M_NONE;
            F_core.hk.cpu2_on = on2;
            F_core.hk.cpu2_run = run2;
            F_core.hk.cpu2_wait = wait2;
            for (i = 0; i < 6u; i++)
                core_live(&F_core, i < 3u ? 2u : 4u, 0, 60u + i, 100);
            for (b = 0; b < 8u; b++)
                core_render(&F_core, l, r, GROOVE_BLOCK);
            CHECK(F_core.mix.cores == two + 1u && F_core.mix.path_pm < MIX_CORE_PM);
            CHECK(F_core.vp.sheds == 0u && F_core.admits == 0u);
            core_live(&F_core, 2u, 0, 60u, 0);
            core_overload(&F_core);
            core_render(&F_core, l, r, GROOVE_BLOCK);
            CHECK(F_core.vp.sheds == 1u && !F_core.mix.over);
            for (b = 1; b < MIX_SHED_BLOCKS; b++) {
                core_render(&F_core, l, r, GROOVE_BLOCK);
                CHECK(F_core.mix.over);   /* no more releases to shed */
            }
            if (repeat)
                core_overload(&F_core);
            for (i = 1; i < 6u; i++)
                core_live(&F_core, i < 3u ? 2u : 4u, 0, 60u + i, 0);
            for (b = 0; b < 6u; b++) {
                core_render(&F_core, l, r, GROOVE_BLOCK);
                CHECK(F_core.mix.path_pm < MIX_CORE_PM && !F_core.mix.over);
            }
            CHECK(F_core.vp.sheds == (repeat ? 1u + MIX_SHED_BLOCKS : 1u));
            CHECK(F_core.admits == 0u && F_core.mix.over_hold > MIX_WARN_BLOCKS);
            for (b = 0; b < MIX_OVER_BLOCKS; b++)
                core_render(&F_core, l, r, GROOVE_BLOCK);
            CHECK(!F_core.mix.over_hold && !F_core.mix.over);
        }
}

/* the timing's trim of the split (0.2.9): the legs' measured difference against the one the split dealt for. A
 * first core whose leg runs long past the job's end sends work to the second; a job that ends long after the first
 * core's leg sends it back; bounded; and with the legs timed as estimated it stays near nothing */
static void balance(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t b;
    timed = 1;
    late = 0;
    slow = 40000u;                    /* (about 29 % of a block, on the first core after the hand-over) */
    take(M_NOW, 0);
    CHECK(F_core.bias > 100 && F_core.bias <= 250);
    slow = 0;
    late = 40000u;                    /* (the job that much later) */
    take(M_LATER, 0);
    CHECK(F_core.bias < -100 && F_core.bias >= -250);
    late = 0;
    F_core.hk.cpu2_on = 0;            /* one core from here: no legs to compare, the trim fades */
    for (b = 0; b < 200u; b++)
        core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(F_core.bias > -16 && F_core.bias <= 0);
    timed = 0;
}

/* the split's legs (0.2.9): what runs side by side is balanced, the first core's group against the job; the tail
 * (here two send buses and a master slot: a sixth of a block) is no head start for the first core, so the job does
 * not come out longer by it. The kept units are a fresh walk's, through an engine change with its old voices still
 * sounding (stale) and after they end */
static int units_fresh(void)
{
    uint8_t unit[GROOVE_TRACKS], cls[GROOVE_TRACKS], link[GROOVE_TRACKS];
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++)
        link[t] = (uint8_t)mix_duck_link(&F_core, t);
    vpool_units(&F_core.vp, unit, cls, link);
    return !memcmp(unit, F_core.units.unit, sizeof unit) && !memcmp(cls, F_core.units.cls, sizeof cls);
}

static void legs(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t b, i, t, splits = 0, pre = 0, job = 0, ser = 0;
    fx_reset();
    core_demo(&F_core);
    for (i = 3; i < 7u; i++)
        core_toggle_mute(&F_core, i);
    for (t = 0; t < 4u; t++) {
        project_set_base(&F_prj, t, 0, PID_SEND_A, 60);
        project_set_base(&F_prj, t, 0, PID_SEND_B, 60);
    }
    core_set_insert(&F_core, GROOVE_TRACKS, 0, FX_TAPE);
    core_set_insert(&F_core, 4, 1, FX_DUCK);   /* (a FOLLOW link: tracks 5 and 2 one unit) */
    project_set_base(&F_prj, 4, 0, PID_INS2 + 1u + DUCK_SOURCE, 2);
    project_set_base(&F_prj, 4, 0, PID_INS2 + 1u + DUCK_MODE, DUCK_FOLLOW);
    F_core.hk.cpu2_on = on2;
    F_core.hk.cpu2_run = run2;
    F_core.hk.cpu2_wait = wait2;
    F_core.hk.ticks = 0;              /* (no clock: no trim, the estimate's own balance) */
    F_core.mix.noshed = 1;
    mode = M_NOW;
    fx_play();
    for (b = 0; b < 300u; b++) {
        if (b == 20u)
            for (i = 0; i < 3u; i++) {
                core_live(&F_core, 3, 0, 60u + 3u * i, 100);
                core_live(&F_core, 4, 0, 62u + 3u * i, 100);
                core_live(&F_core, 5, 0, 48u + 4u * i, 100);
                core_live(&F_core, 6, 0, 55u + 4u * i, 100);
            }
        core_render(&F_core, l, r, GROOVE_BLOCK);
        if (b < 40u || !F_core.split)
            continue;
        splits++;
        pre += F_core.mix.pre_pm - MIX_BASE_PM;
        job += F_core.mix.core_pm[1];
        ser += F_core.mix.ser_pm;
    }
    CHECK(splits > 250u && F_core.units.ok && !F_core.units.stale && units_fresh());
    CHECK(F_core.units.unit[4] == F_core.units.unit[1]);
    printf("  cpu2: the legs over %u split blocks: the first core's group %u, the job %u, then the serial part %u "
           "(per mille)\n", (unsigned)splits, (unsigned)(pre / splits), (unsigned)(job / splits),
           (unsigned)(ser / splits));
    /* (0.2.12: the faders are in the legs and the send FX in the job's: what is left serial is the master) */
    CHECK(ser / splits > 30u && ser / splits < 150u && F_core.mix.snd.pm > 60u);
    /* balanced within a fifth (whole tracks are dealt); 0.2.8 gave the job the first core's leg plus the tail */
    CHECK(pre * 5u < job * 6u && job * 5u < pre * 6u);
    core_set_engine(&F_core, 3, ENG_KEYS);   /* the VA lead's voices sound on: their engine's class stays its track's */
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(F_core.units.stale && units_fresh());
    vpool_init(&F_core.vp, &F_core.seq);
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(!F_core.units.stale && units_fresh() && F_core.units.eng[3] == ENG_KEYS);
    core_set_insert(&F_core, 4, 1, FX_NONE);   /* the link gone: the units follow */
    core_render(&F_core, l, r, GROOVE_BLOCK);
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(units_fresh() && F_core.units.link[4] == 0xFFu);
}

/* ---- CPU MODE (core/mix.h, the tail): POWER's output is LOW LAT's a block (256 frames) later, on one core and
 * split, whichever way the second core takes its job; a switch mid-play fades over a block (no step) ---- */
#define PIPE_BLOCKS 360u
static float pl[4][PIPE_BLOCKS * GROOVE_BLOCK], pr[4][PIPE_BLOCKS * GROOVE_BLOCK];

/* the starter with sends (the tracks' and a kit sound's own), the master's slots (a FOLLOW DUCK keyed by the snare
 * track, a RING on the notes), its punch-ins from the step-FX lane (an LP FILTER, a SCRATCH's pre-roll, a STUTTER, a DUB
 * THROW into the delay) and a TAPE and COMP on tracks; sw: CPU MODE per block (0 LOW LAT, 1 POWER, 2 switching) */
static int pipe_sends = 1;            /* the takes' projects send (0: no send, no DUB THROW: nothing for the buses) */
static take_t pipe_take(int m, int sw, float *L, float *R)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    take_t t = {2166136261u, 0.0f, 0.0f, 1, 0};
    uint32_t b, i;
    fx_reset();
    core_demo(&F_core);
    for (i = 3; i < 6u; i++)
        core_toggle_mute(&F_core, i);
    if (pipe_sends) {
        project_set_base(&F_prj, 1, 0, PID_SEND_A, 70);
        project_set_base(&F_prj, 3, 0, PID_SEND_B, 90);
        project_set_base(&F_prj, 0, 1, KP_SEND_B, 80);   /* (the kit's voices write the bus while they render) */
    } else {                          /* (the starter's own sends too) */
        for (i = 0; i < GROOVE_TRACKS; i++) {
            project_set_base(&F_prj, i, 0, PID_SEND_A, 0);
            project_set_base(&F_prj, i, 0, PID_SEND_B, 0);
        }
    }
    core_set_insert(&F_core, 1, 1, FX_TAPE);
    core_set_insert(&F_core, 2, 0, FX_COMP);
    core_set_insert(&F_core, GROOVE_TRACKS, 0, FX_DUCK);
    F_prj.fx.mins[0][1 + DUCK_SOURCE] = 2;   /* (track 2) */
    F_prj.fx.mins[0][1 + DUCK_MODE] = DUCK_FOLLOW;
    F_prj.fx.mins[0][1 + DUCK_DEPTH] = 80;
    core_set_insert(&F_core, GROOVE_TRACKS, 1, FX_RING);
    F_prj.fx.mins[1][1 + RM_KEY] = 3;
    F_prj.fx.pin_target = 0;          /* (the MASTER: the tail's) */
    core_sfx_put(&F_core, 2, FXP_SWEEPLP, 2u * SFX_LEN_UNIT, 0);
    if (pipe_sends)
        core_sfx_put(&F_core, 6, FXP_THROW, 2u * SFX_LEN_UNIT, 0);
    core_sfx_put(&F_core, 10, FXP_SCRATCH, SFX_LEN_UNIT, 0);
    core_sfx_put(&F_core, 13, FXP_STUTTER, 2u * SFX_LEN_UNIT, 0);
    F_core.hk.cpu2_on = on2;
    F_core.hk.cpu2_run = run2;
    F_core.hk.cpu2_wait = wait2;
    F_core.hk.ticks = 0;
    F_core.mix.noshed = 1;            /* (the tail's timing, not the governor: with 0.2.9's tables this project sits
                                       * at its line, and POWER counts the tail a block later than LOW LAT) */
    mode = m;
    job_fn = 0;
    fx_play();
    for (b = 0; b < PIPE_BLOCKS; b++) {
        F_core.cpu_mode = (uint8_t)(sw == 2 ? ((b / 40u) & 1u ? CORE_CPU_POWER : CORE_CPU_LOWLAT)
                                            : sw ? CORE_CPU_POWER : CORE_CPU_LOWLAT);
        core_render(&F_core, l, r, GROOVE_BLOCK);
        t.splits += F_core.split;
        for (i = 0; i < GROOVE_BLOCK; i++) {
            uint32_t u, v;
            L[b * GROOVE_BLOCK + i] = l[i];
            R[b * GROOVE_BLOCK + i] = r[i];
            memcpy(&u, &l[i], 4);
            memcpy(&v, &r[i], 4);
            t.hash = (t.hash ^ u) * 16777619u;
            t.hash = (t.hash ^ v) * 16777619u;
            t.peak = fm_maxf(t.peak, fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])));
        }
    }
    return t;
}

/* the largest difference of b (from block 2) against a a block earlier; the first two blocks of b (the start's fade
 * out and in of the first block) against a's first */
static float pipe_off(const float *a, const float *b, float *start)
{
    float d = 0.0f, s = 0.0f;
    uint32_t i;
    for (i = 2u * GROOVE_BLOCK; i < PIPE_BLOCKS * GROOVE_BLOCK; i++)
        d = fm_maxf(d, fm_fabsf(b[i] - a[i - GROOVE_BLOCK]));
    for (i = 0; i < GROOVE_BLOCK; i++)
        s = fm_maxf(s, fm_fabsf(b[i] + b[i + GROOVE_BLOCK] - a[i]));
    *start = s;
    return d;
}

static void pipe_delay(void)
{
    take_t low, pow, now, later, refuse, drop, low2;
    float d1, d2, s1, s2, e = 0.0f, ea = 0.0f, eb = 0.0f, ed = 0.0f;
    uint32_t i;
    /* nothing sent (0.2.12: LOW LAT's sends run a block behind, POWER's in their block, so only without them are
     * the two the same bits): one core, POWER is LOW LAT a block later to the bit, the faders in the leg (LOW LAT)
     * or after it (POWER), the punch-ins and the master's FOLLOW and RING alike */
    pipe_sends = 0;
    low = pipe_take(M_NONE, 0, pl[0], pr[0]);
    pow = pipe_take(M_NONE, 1, pl[1], pr[1]);
    CHECK(low.peak > 0.1f && pow.peak == low.peak && F_core.mix.send_in[0] == 0.0f && F_core.mix.send_in[1] == 0.0f);
    d1 = fm_maxf(pipe_off(pl[0], pl[1], &s1), pipe_off(pr[0], pr[1], &s2));   /* one core: the very bits, later */
    CHECK(d1 == 0.0f && s1 < 1e-6f && s2 < 1e-6f);
    for (i = 0; i < PIPE_BLOCKS * GROOVE_BLOCK; i++)
        e += pl[0][i] * pl[0][i];
    CHECK(e > 1.0f);
    pipe_sends = 1;
    /* with the sends (a track's DELAY and REVERB sends, a kit sound's own, a DUB THROW): the same music; the REVERB
     * starts a frame apart (its pre-delay takes back 255 of the block's 256 frames) and the master works on that */
    low = pipe_take(M_NONE, 0, pl[0], pr[0]);
    pow = pipe_take(M_NONE, 1, pl[1], pr[1]);
    for (i = 2u * GROOVE_BLOCK; i < PIPE_BLOCKS * GROOVE_BLOCK; i++) {
        float d = pl[1][i] - pl[0][i - GROOVE_BLOCK];
        ea += pl[0][i - GROOVE_BLOCK] * pl[0][i - GROOVE_BLOCK];
        ed += d * d;
    }
    CHECK(low.peak > 0.1f && ed < 0.002f * ea);
    printf("  cpu2: POWER against LOW LAT a block later, with sends, one core: the difference %.1f dB under the music\n",
           (double)(10.0f * fm_log2f(ed / ea + 1e-20f) * 0.30103f));
    /* split: the job's tail at once, after the first core's share, refused, dropped: the same bits (the cores share
     * nothing while the job runs) */
    now = pipe_take(M_NOW, 1, pl[1], pr[1]);
    later = pipe_take(M_LATER, 1, pl[2], pr[2]);
    refuse = pipe_take(M_REFUSE, 1, pl[2], pr[2]);
    drop = pipe_take(M_DROP, 1, pl[2], pr[2]);
    CHECK(now.splits > 200u && now.hash == later.hash && now.hash == refuse.hash && now.hash == drop.hash);
    /* LOW LAT split (0.2.12: each group's faders and send set in its leg, the send FX on the last block's buses in
     * the job): the same bits whichever way the job runs; against one core the same music (the groups' sums in
     * another order, the voices' places) */
    low2 = pipe_take(M_NOW, 0, pl[2], pr[2]);
    later = pipe_take(M_LATER, 0, pl[1], pr[1]);
    refuse = pipe_take(M_REFUSE, 0, pl[1], pr[1]);
    drop = pipe_take(M_DROP, 0, pl[1], pr[1]);
    CHECK(low2.splits > 200u && low2.hash == later.hash && low2.hash == refuse.hash && low2.hash == drop.hash);
    d2 = 0.0f;
    ea = 0.0f;
    for (i = 0; i < PIPE_BLOCKS * GROOVE_BLOCK; i++) {
        d2 = fm_maxf(d2, fm_fabsf(pl[2][i] - pl[0][i]));
        ea += pl[0][i] * pl[0][i];
        eb += pl[2][i] * pl[2][i];
    }
    CHECK(d2 < 0.1f);
    CHECK_NEAR(eb / ea, 1.0f, 0.01f);
    printf("  cpu2: CPU MODE POWER = LOW LAT 256 frames later (no sends): one core off by %.1e; LOW LAT split (%u / %u "
           "blocks) against one core off by %.1e, energy x%.4f\n", (double)d1, (unsigned)low2.splits,
           (unsigned)PIPE_BLOCKS, (double)d2, (double)(eb / ea));
}

/* the sends a block behind (0.2.12), heard alone: every track's fader at 0, the kit's sounds sending by themselves
 * (a kit sound's own sends are before its track's fader). POWER runs the sends in their block and plays everything a
 * block late, so on one core it is the old LOW LAT 256 frames later: the reference. which: 0 the DELAY (defaults:
 * PING, MOD 10, FDBK 45), 1 the REVERB with PRE 0, 2 the REVERB as it comes (PRE 10 ms) */
static void wet_take(int which, int sw, float *L)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t b, i, t;
    fx_reset();
    core_demo(&F_core);
    for (t = 0; t < GROOVE_TRACKS; t++)
        project_set_base(&F_prj, t, 0, PID_VOL, 0);
    for (i = 0; i < 4u; i++)
        project_set_base(&F_prj, 0, i, which ? KP_SEND_B : KP_SEND_A, 127);
    if (which == 1)
        F_prj.fx.rev[REV_PRE] = 0;
    F_core.cpu_mode = (uint8_t)(sw ? CORE_CPU_POWER : CORE_CPU_LOWLAT);
    fx_play();
    for (b = 0; b < PIPE_BLOCKS; b++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK; i++)
            L[b * GROOVE_BLOCK + i] = l[i];
    }
}

static void send_lag(void)
{
    const uint32_t N = PIPE_BLOCKS * GROOVE_BLOCK, B0 = 3u * GROOVE_BLOCK;
    float e, d, pk;
    uint32_t i;
    /* the DELAY: LOW LAT's echoes on the very frames they had (POWER's are those, 256 later): to the bit */
    wet_take(0, 0, pl[0]);
    wet_take(0, 1, pl[1]);
    for (i = B0, d = pk = 0.0f; i + GROOVE_BLOCK < N; i++) {
        d = fm_maxf(d, fm_fabsf(pl[0][i] - pl[1][i + GROOVE_BLOCK]));
        pk = fm_maxf(pk, fm_fabsf(pl[0][i]));
    }
    CHECK(pk > 0.02f && d == 0.0f);
    printf("  cpu2: the sends a block behind: the DELAY alone, peak %.3f, against its old frames off by %.1e\n",
           (double)pk, (double)d);
    /* the REVERB with no pre-delay to shorten: exactly one block late (POWER's whole output is a block late: equal) */
    wet_take(1, 0, pl[0]);
    wet_take(1, 1, pl[1]);
    for (i = B0, d = pk = 0.0f; i < N; i++) {
        d = fm_maxf(d, fm_fabsf(pl[0][i] - pl[1][i]));
        pk = fm_maxf(pk, fm_fabsf(pl[0][i]));
    }
    CHECK(pk > 0.02f && d == 0.0f);
    for (i = B0, d = 0.0f; i + GROOVE_BLOCK < N; i++)   /* (and not where it was: the lag is real) */
        d = fm_maxf(d, fm_fabsf(pl[0][i] - pl[1][i + GROOVE_BLOCK]));
    CHECK(d > 0.001f);
    /* .. and with its 10 ms of pre-delay, 255 frames of the lag taken back: a frame late */
    wet_take(2, 0, pl[0]);
    wet_take(2, 1, pl[1]);
    for (i = B0, d = e = 0.0f; i + GROOVE_BLOCK < N; i++) {
        float x = pl[0][i] - pl[1][i + GROOVE_BLOCK - 1u];
        d += x * x;
        e += pl[0][i] * pl[0][i];
    }
    CHECK(e > 0.01f && d < 0.001f * e);
    printf("  cpu2: .. the REVERB alone: PRE 0 a block late to the bit; PRE 10 ms a frame late, the rest %.1f dB under "
           "it\n", (double)(10.0f * fm_log2f(d / e + 1e-20f) * 0.30103f));
}

/* CPU MODE turned every 40 blocks while playing (both ways): no sample's step at a switch beyond the music's own
 * largest step (in LOW LAT throughout) */
static void pipe_switch(void)
{
    float mx = 0.0f, sw = 0.0f;
    uint32_t i, k;
    for (k = 0; k < 2u; k++) {        /* (one core, then split) */
        float *a = pl[0], *b = pl[1];
        pipe_take(k ? M_NOW : M_NONE, 0, a, pr[0]);
        pipe_take(k ? M_NOW : M_NONE, 2, b, pr[1]);
        for (i = 1; i < PIPE_BLOCKS * GROOVE_BLOCK; i++) {
            mx = fm_maxf(mx, fm_fabsf(a[i] - a[i - 1u]));
            if (i / GROOVE_BLOCK % 40u <= 1u && i >= GROOVE_BLOCK)   /* (the switches' blocks and the next) */
                sw = fm_maxf(sw, fm_fabsf(b[i] - b[i - 1u]));
        }
    }
    CHECK(mx > 0.01f && sw <= mx);
    printf("  cpu2: CPU MODE switched every 40 blocks: largest step %.3f there, %.3f in the music\n", (double)sw,
           (double)mx);
}

/* the stage profile (core.h core_prof_t, 0.2.6): on the clock every block; a take hands the window over; the job's
 * stages only where the second core ran it */
static void prof_stages(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    const core_prof_win_t *w = &F_core.prof.out;
    uint32_t b, k, sum = 0;
    uint8_t seq;
    timed = 1;
    late = 0;
    take(M_LATER, 0);
    seq = F_core.prof.seq;
    F_core.prof.take = 1;
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(!F_core.prof.take && F_core.prof.seq == (uint8_t)(seq + 1u) && w->n > 500u);   /* (the take's whole run) */
    F_core.prof.take = 1;
    for (b = 0; b < 20u; b++)
        core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(w->n == 1u);                /* (the window the take closed: one block) */
    F_core.prof.take = 1;
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(w->n == 20u && F_core.prof.win.n == 0u);
    for (k = 0; k < CP_CORE1 - 1u; k++)
        sum += w->sum[k];
    CHECK(w->sum[CP_TOTAL] >= sum && w->sum[CP_SEQ] > 0u && w->sum[CP_VOICES] > 0u && w->sum[CP_MASTER] > 0u);
    CHECK(w->sum[CP_J_TOTAL] > 0u && w->sum[CP_J_VOICES] > 0u && w->max[CP_J_TOTAL] >= w->sum[CP_J_TOTAL] / 20u);
    CHECK(w->sum[CP_TAIL1] == 0u && w->sum[CP_J_TAIL] <= w->sum[CP_J_VOICES]);   /* (LOW LAT: no stash; the job's
                                                                                  * tail word only the clock's step) */
    take(M_REFUSE, 0);                /* refused: no job words, the work on the first core's */
    F_core.prof.take = 1;
    core_render(&F_core, l, r, GROOVE_BLOCK);
    F_core.prof.take = 1;
    for (b = 0; b < 10u; b++)
        core_render(&F_core, l, r, GROOVE_BLOCK);
    F_core.prof.take = 1;
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(w->n == 10u && w->sum[CP_J_TOTAL] == 0u && w->sum[CP_VOICES] > 0u);
    printf("  cpu2: the stage profile, 20 blocks on the fake clock: total %u ticks, the job %u\n",
           (unsigned)w->sum[CP_TOTAL], (unsigned)w->sum[CP_J_TOTAL]);
    timed = 0;
}

void test_cpu2(void)
{
    same_bits(0);
    same_bits(1);
    units();
    stopped_tails();
    governor();
    overload_recovery();
    balance();
    legs();
    pipe_delay();
    send_lag();
    pipe_switch();
    prof_stages();
}
