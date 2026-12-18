/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The governor's two guarantees of 0.2.13 (docs/DESIGN.md § CPU budget), on the host.
 * The admission (core.c admit): before a block with new notes renders, the estimate with them in it is held to the
 * lines by stealing the oldest voices, released ones first, then the oldest held; the new notes always sound.
 * The debt valve (core.h core_valve_t): the render's time on a stand-in clock that says what the test wants (a block
 * that takes 2.5 blocks, whatever the estimate believes): it steals, and when stealing cannot help it mutes, so the
 * blocks that end with no debt (the ones after which the device's main loop runs) keep coming: with a load of
 * voices, with a fixed load nothing can be stolen from, as written (nothing shed), on one core, on two, in POWER. */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "voice/chain.h"
#include "fx/fx.h"

/* ---------------------------------------------------------------- the stand-in machine --- */
static uint32_t clk, calls, lump;     /* the clock; its reads this block; the block's time, added at the second read
                                       * (the first is the render's start) */
static uint32_t ticks(void)
{
    clk += 3u;
    if (++calls == 2u)
        clk += lump;
    return clk;
}
static int on2(void) { return 1; }
static int run2(void (*fn)(uint32_t), uint32_t arg)
{
    fn(arg);
    return 1;
}
static int wait2(void) { return 0; }

#define PM(x) ((uint32_t)(x) * 139u + 70u)   /* per mille of a block in the clock's ticks */

static uint32_t sounding(void)
{
    uint32_t i, n = 0;
    for (i = 0; i < GROOVE_VOICES; i++)
        n += F_core.vp.v[i].on;
    return n;
}

static int voice_of(uint32_t track, uint32_t note)
{
    uint32_t i;
    for (i = 0; i < GROOVE_VOICES; i++)
        if (F_core.vp.v[i].on && F_core.vp.v[i].track == track && F_core.vp.v[i].note == note)
            return (int)i;
    return -1;
}

/* the starter with every track playing and a crowd of held notes; two: both cores; power: CPU MODE POWER */
static void machine(int two, int power)
{
    uint32_t i;
    fx_reset();
    core_demo(&F_core);
    for (i = 3; i < 7u; i++)
        core_toggle_mute(&F_core, i);
    core_set_insert(&F_core, 2, 0, FX_CHORUS);
    core_set_insert(&F_core, 1, 1, FX_TAPE);
    F_core.hk.ticks = ticks;
    if (two) {
        F_core.hk.cpu2_on = on2;
        F_core.hk.cpu2_run = run2;
        F_core.hk.cpu2_wait = wait2;
    }
    F_core.cpu_mode = (uint8_t)(power ? CORE_CPU_POWER : CORE_CPU_LOWLAT);
    /* (the estimate believes all is well: the valve alone is under test) */
    F_core.gov.ratio[GOV_C1] = F_core.gov.ratio[GOV_C2] = F_core.gov.ratio[GOV_SER] = 0.05f;
    F_core.vlv.on = 1;
    fx_play();
}

static void crowd(void)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        core_live(&F_core, 3, 0, 60u + i, 100);
        core_live(&F_core, 4, 0, 62u + i, 100);
        core_live(&F_core, 6, 0, 55u + i, 100);
        core_live(&F_core, 5, 0, 48u + i, 100);
    }
}

typedef struct {
    uint32_t blocks, free_blocks;     /* rendered; ended with no debt (the main loop's) */
    uint32_t run_max;                 /* the longest run of blocks that ended in debt */
    uint32_t loud, bad;               /* blocks with sound; with a sample that is no number or far over full scale */
    uint32_t held_loud;               /* muted blocks that were not silent */
    float step_max;                   /* the largest step between two output samples (across blocks too) */
} run_t;
static float last_l, last_r;

/* blocks of the machine under a clock model: a block takes base + per x (voices sounding at its start) per mille; a
 * muted block 30 */
static void run(run_t *o, uint32_t blocks, uint32_t base, uint32_t per)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t b, i, run_now = 0;
    for (b = 0; b < blocks; b++) {
        int held = F_core.vlv.hold != 0u, any = 0;
        calls = 0;
        lump = PM(held ? 30u : base + per * sounding());
        core_render(&F_core, l, r, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK; i++) {
            float dl = fm_fabsf(l[i] - last_l), dr = fm_fabsf(r[i] - last_r);
            o->step_max = fm_maxf(o->step_max, fm_maxf(dl, dr));
            last_l = l[i], last_r = r[i];
            any |= l[i] != 0.0f || r[i] != 0.0f;
            if (!(l[i] == l[i]) || !(r[i] == r[i]) || fm_fabsf(l[i]) > 4.0f || fm_fabsf(r[i]) > 4.0f)
                o->bad++;
        }
        o->loud += (uint32_t)any;
        o->held_loud += held && any;
        o->blocks++;
        if (F_core.vlv.debt) {
            run_now++;
            o->run_max = run_now > o->run_max ? run_now : o->run_max;
        } else {
            run_now = 0;
            o->free_blocks++;
        }
    }
}

static void zero(run_t *o)
{
    memset(o, 0, sizeof *o);
    last_l = last_r = 0.0f;
}

/* a load of voices the estimate knows nothing of: 22 voices, every block 2.5 blocks long */
static void voices_load(int two, int power)
{
    run_t o;
    uint32_t n0;
    machine(two, power);
    zero(&o);
    run(&o, 40, 100, 0);              /* (the starter under a light clock: nothing to do) */
    CHECK(!F_core.vlv.debt && !F_core.vlv.deep && !F_core.vlv.fast && !F_core.vlv.mutes && !F_core.vp.cuts);
    crowd();
    run(&o, 2, 100, 0);
    n0 = sounding();
    CHECK(n0 >= 18u);
    run(&o, 1, 300, 100);             /* 300 + 100 a voice: over two blocks */
    CHECK(F_core.vlv.deep > 0u && F_core.vp.cuts == F_core.vlv.deep && sounding() < n0);   /* DEEP at once */
    CHECK(F_core.mix.warn > 0u);      /* the meter flashes */
    run(&o, 600, 300, 100);
    /* the valve holds the machine where the main loop gets time: the debt never reaches a mute, no run of late
     * blocks is long, most blocks end free, the song plays on (thinned) */
    CHECK(F_core.vlv.mutes == 0u && o.run_max <= CORE_RUN_FAST + 8u && o.free_blocks > 400u);
    CHECK(o.loud > 600u && o.bad == 0u && sounding() <= 7u);
    CHECK(F_core.vp.cuts == F_core.vlv.deep + F_core.vlv.fast && F_core.vlv.debt_max >= CORE_DEBT_DEEP);
    printf("  valve: voices %s%s: %u sounding -> %u, deep %u fast %u, %u of %u blocks free, longest late run %u, "
           "largest step %.3f\n", two ? "two cores" : "one core", power ? " POWER" : "", (unsigned)n0, (unsigned)sounding(),
           (unsigned)F_core.vlv.deep, (unsigned)F_core.vlv.fast, (unsigned)o.free_blocks, (unsigned)o.blocks,
           (unsigned)o.run_max, (double)o.step_max);
    CHECK(o.step_max < 0.5f);         /* (a stolen voice fades from its last frame: no step of the output's size) */
}

/* a fixed load: every block 2.5 blocks long whatever sounds (the FX): nothing to steal helps */
static void fixed_load(int two, int power)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    run_t o;
    uint32_t holds[6] = {0, 0, 0, 0, 0, 0}, nh = 0, b, mutes = 0, step0, i;
    machine(two, power);
    zero(&o);
    run(&o, 40, 100, 0);
    crowd();
    run(&o, 2, 100, 0);
    run(&o, 1, 2500, 0);              /* DEEP: every voice it can (no help) */
    CHECK(F_core.vlv.deep > 0u && !F_core.vlv.mutes && F_core.vlv.debt >= CORE_DEBT_DEEP);
    calls = 0;                        /* the next one: the mute; its output ends at nothing */
    lump = PM(2500u);
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(F_core.vlv.mutes == 1u && F_core.vlv.hold == CORE_MUTE_BLOCKS && !F_core.vlv.debt && sounding() == 0u);
    CHECK(l[GROOVE_BLOCK - 1u] == 0.0f && r[GROOVE_BLOCK - 1u] == 0.0f);
    for (i = 1; i < GROOVE_BLOCK; i++)   /* (and no step on the way down) */
        CHECK(fm_fabsf(l[i] - l[i - 1u]) < 0.5f);
    step0 = F_core.seq.tp.steps_fired;
    zero(&o);
    for (b = 0; b < 3000u; b++) {     /* the load stays: mute after mute, each hold twice the last, to its cap */
        run(&o, 1, 2500, 0);
        if (F_core.vlv.mutes != mutes + 1u && F_core.vlv.mutes != mutes)
            CHECK(0);
        if (F_core.vlv.mutes > mutes + 1u - 1u && F_core.vlv.hold && nh < 6u && F_core.vlv.mutes > nh + 1u)
            holds[nh++] = F_core.vlv.hold;
        mutes = F_core.vlv.mutes;
    }
    CHECK(nh >= 4u && holds[0] == 2u * CORE_MUTE_BLOCKS && holds[1] == 4u * CORE_MUTE_BLOCKS
          && holds[2] == CORE_MUTE_MAX && holds[3] == CORE_MUTE_MAX);
    CHECK(o.held_loud == 0u && o.bad == 0u);               /* a muted block is silence */
    CHECK(o.run_max <= 3u && o.free_blocks * 100u > o.blocks * 95u);   /* the main loop has nearly all the time */
    CHECK(F_core.seq.tp.playing && F_core.seq.tp.steps_fired > step0 + 100u);   /* the sequencer kept its time */
    CHECK(F_core.mix.warn > 0u);
    printf("  valve: fixed load %s%s: %u mutes in %u blocks, %u free, longest late run %u\n", two ? "two cores" : "one core",
           power ? " POWER" : "", (unsigned)F_core.vlv.mutes, (unsigned)o.blocks, (unsigned)o.free_blocks,
           (unsigned)o.run_max);
    /* the load gone: it plays again, and stays so; after CORE_MUTE_CALM a new mute is a short one again */
    mutes = F_core.vlv.mutes;
    zero(&o);
    run(&o, CORE_MUTE_MAX + CORE_MUTE_CALM + 8u, 100, 0);
    CHECK(F_core.vlv.mutes == mutes && !F_core.vlv.hold && o.loud > CORE_MUTE_CALM - 8u && o.bad == 0u);
    CHECK(F_core.mix.tl.state == (power ? MIX_ST_PEND : MIX_ST_EMPTY) || F_core.mix.tl.state == MIX_ST_READY);
    CHECK(o.step_max < 0.5f);         /* (the first block after a mute fades in) */
    run(&o, 2, 2500, 0);
    CHECK(F_core.vlv.mutes == mutes + 1u && F_core.vlv.hold >= CORE_MUTE_BLOCKS - 1u && F_core.vlv.hold <= CORE_MUTE_BLOCKS);
}

/* as written (the bench's livex): nothing is stolen, the mute alone stays armed */
static void as_written(void)
{
    run_t o;
    machine(1, 0);
    F_core.mix.noshed = 1;
    zero(&o);
    run(&o, 40, 100, 0);
    crowd();
    run(&o, 2, 100, 0);
    run(&o, 1, 300, 100);
    CHECK(!F_core.vp.cuts && !F_core.vlv.deep && !F_core.vlv.mutes && F_core.vlv.debt >= CORE_DEBT_DEEP);
    run(&o, 1, 300, 100);
    CHECK(!F_core.vp.cuts && F_core.vlv.mutes == 1u && F_core.vlv.hold);
}

/* a little over, for long: no debt worth a steal, but no time for the main loop either: FAST by the run */
static void slow_creep(void)
{
    run_t o;
    machine(1, 0);
    zero(&o);
    run(&o, 40, 100, 0);
    crowd();
    run(&o, 2, 100, 0);
    run(&o, CORE_RUN_FAST - 1u, 990, 0);   /* 30 over a block: 15 blocks, 450 of debt: nothing yet */
    CHECK(!F_core.vp.cuts && F_core.vlv.debt > 300u && F_core.vlv.debt < CORE_DEBT_FAST);
    run(&o, 1, 990, 0);
    CHECK(F_core.vp.cuts >= 1u && F_core.vp.cuts <= CORE_FAST_VOICES && F_core.vlv.fast == F_core.vp.cuts);
    /* not armed: nothing is measured, nothing done */
    machine(1, 0);
    F_core.vlv.on = 0;
    crowd();
    run(&o, 50, 2500, 0);
    CHECK(!F_core.vp.cuts && !F_core.vlv.mutes && !F_core.vlv.debt && !F_core.vlv.debt_max);
}

/* ------------------------------------------------------------------ the admission --- */
#define VA_TRACKS 6u
static const uint8_t VA_TRK[VA_TRACKS] = {3, 7, 8, 9, 10, 11};

static void blocks(uint32_t n)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    while (n--)
        core_render(&F_core, l, r, GROOVE_BLOCK);
}

/* stopped, VA voices held one after another (note 40 + k on track VA_TRK[k % 6]) until the path is near the line;
 * the two oldest released (a long release: they sound on); then a KEYS chord in one block */
static void admission(int two)
{
    uint32_t k, n = 0, i, cut_rel = 0, cut_held = 0, oldest_kept = 0xFFFFFFFFu, newest_cut = 0, admits, kept = 0;
    fx_reset();
    core_demo(&F_core);
    for (i = 0; i < VA_TRACKS; i++) {
        if (VA_TRK[i] != 3u)
            CHECK(!core_set_engine(&F_core, VA_TRK[i], ENG_VA));
        project_set_base(&F_prj, VA_TRK[i], 0, PID_AENV + CH_REL, 127);
        project_set_base(&F_prj, VA_TRK[i], 0, PID_AENV + CH_SUS, 127);
    }
    if (two) {
        F_core.hk.cpu2_on = on2;
        F_core.hk.cpu2_run = run2;
        F_core.hk.cpu2_wait = wait2;
        /* (two cores carry the whole pool under the line at the tables' figures: a chip that runs twice them) */
        F_core.gov.ratio[GOV_C1] = F_core.gov.ratio[GOV_C2] = F_core.gov.ratio[GOV_SER] = 2.0f;
    }
    blocks(4);
    for (k = 0; k < 4u * VA_TRACKS; k++) {
        /* Leave room for a last single VA strike without a cut on the simulated 2x chip.
         * The four-note KEYS chord must still cross the line. */
        uint32_t reserve = two ? 2u * (vpool_voice_pm(&F_core.seq, 3, 3, ENG_VA) + MIX_FADER_PM) : 100u;
        if (F_core.mix.path_pm + reserve > MIX_CORE_PM)
            break;
        core_live(&F_core, VA_TRK[k % VA_TRACKS], 0, 40u + k, 100);
        blocks(3);
        n++;
    }
    CHECK(n >= 4u && n < 4u * VA_TRACKS && F_core.admits == 0u && F_core.vp.cuts == 0u && sounding() == n);
    CHECK(F_core.mix.cores == (two ? 2u : 1u));
    core_live(&F_core, VA_TRK[0], 0, 40u, 0);   /* the two oldest: released, still sounding */
    core_live(&F_core, VA_TRK[1], 0, 41u, 0);
    blocks(3);
    CHECK(voice_of(VA_TRK[0], 40u) >= 0 && !F_core.vp.v[voice_of(VA_TRK[0], 40u)].gate && sounding() == n);
    CHECK(F_core.admits == 0u);
    for (i = 0; i < 4u; i++)          /* the chord: four KEYS notes in one block (and its note-ons' own cost) */
        core_live(&F_core, 2, 0, 72u + i, 110);
    blocks(1);
    admits = F_core.admits;
    CHECK(admits >= 1u && F_core.vp.cuts == admits && F_core.mix.warn == MIX_WARN_BLOCKS - 1u);
    for (i = 0; i < 4u; i++) {        /* every new note sounds, held */
        int v = voice_of(2, 72u + i);
        CHECK(v >= 0 && F_core.vp.v[v].gate);
    }
    cut_rel = (voice_of(VA_TRK[0], 40u) < 0) + (voice_of(VA_TRK[1], 41u) < 0);
    for (k = 2; k < n; k++) {         /* the held ones, oldest first (note 40 + k: struck in that order) */
        if (voice_of(VA_TRK[k % VA_TRACKS], 40u + k) < 0) {
            cut_held++;
            newest_cut = k;
        } else {
            kept++;
            if (oldest_kept == 0xFFFFFFFFu)
                oldest_kept = k;
        }
    }
    CHECK(cut_rel + cut_held == admits);
    CHECK(cut_rel >= 1u && (cut_rel == 2u || cut_held == 0u));    /* released first; a held one only after both */
    /* then the oldest held of the leg that was over (one core: of all): no kept voice of its group is older */
    for (k = 2; k < n; k++)
        if (voice_of(VA_TRK[k % VA_TRACKS], 40u + k) < 0)
            for (i = 2; i < k; i++)
                CHECK(voice_of(VA_TRK[i % VA_TRACKS], 40u + i) < 0
                      || F_core.vp.grp[VA_TRK[i % VA_TRACKS]] != F_core.vp.grp[VA_TRK[k % VA_TRACKS]]);
    (void)newest_cut, (void)oldest_kept;
    CHECK(kept >= 1u);
    printf("  valve: admission %s: %u VA voices held near the line, a 4-note KEYS chord stole %u released and %u held "
           "(steady %u, the block %u per mille)\n", two ? "two cores" : "one core", (unsigned)n, (unsigned)cut_rel,
           (unsigned)cut_held, (unsigned)F_core.adm_st, (unsigned)F_core.adm_ch);
    CHECK(F_core.adm_st + (F_core.non_avg >> 4) <= MIX_CORE_PM + 4u && F_core.adm_ch <= MIX_CHORD_PM);
    CHECK(two || F_core.adm_ch > F_core.adm_st);                  /* (the note-ons' own cost is in the block's; two
                                                                   * cores: when the chord's leg is the longer) */
    /* another chord (four STRINGS notes): the oldest go again, never a note just struck; one core: the KEYS chord,
     * newer than every VA voice left, stays whole. As written: none */
    blocks(6);
    admits = F_core.admits;
    for (i = 0; i < 4u; i++)
        core_live(&F_core, 5, 0, 80u + i, 110);
    blocks(1);
    CHECK(F_core.admits > admits);
    for (i = 0; i < 4u; i++) {
        CHECK(voice_of(5, 80u + i) >= 0);
        CHECK(two || voice_of(2, 72u + i) >= 0);
    }
    blocks(6);
    admits = F_core.admits;
    F_core.mix.noshed = 1;
    for (i = 0; i < 2u; i++)
        core_live(&F_core, 4, 0, 84u + i, 110);
    blocks(1);
    CHECK(F_core.admits == admits && voice_of(4, 84u) >= 0);
}

void test_valve(void)
{
    voices_load(1, 0);
    voices_load(0, 0);
    voices_load(1, 1);
    fixed_load(1, 0);
    fixed_load(0, 0);
    fixed_load(1, 1);
    as_written();
    slow_creep();
    admission(0);
    admission(1);
}
