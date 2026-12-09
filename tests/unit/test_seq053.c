/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* 0.5.3, the sequencer's small things (docs/DESIGN.md § Sequencer; shared spec § 1). LAST / NOT LAST: with nothing
 * queued and the chain off LAST never fires and NOT LAST always does; a pattern queued halfway through a pass makes
 * the rest of it LAST; a chain whose next entry is another pattern makes the pass LAST from its first step (the
 * render's latch), one that follows itself does not. LOCK: the loop playing when it is turned on repeats every loop
 * after (prob rolls, a second rolling track beside it, a step arp's RANDOM), off rolls fresh again, and a save and load
 * keep it. SWING TYPE: each template's offsets on the steps, scaled by the swing, STRAIGHT the swing as it was, a
 * track's own over the project's, nothing at 50 %. The five new arp orders, on both arps. A version 21 project
 * loads as 22 and plays the same. */
#include <math.h>
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "seq/live.h"
#include "store/projfile.h"

void test_seq053(void);

#define MT 7u                         /* a MIDI track (the default project's track 8): its note-ons are the MIDI out */
#define BLK 256u

static void run(uint32_t blocks)      /* the render and the main loop's poll, a block each */
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t i;
    for (i = 0; i < blocks; i++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        core_poll(&F_core);
    }
}

static uint32_t note_ons(uint32_t note)   /* MIDI note-ons of the note on MT's channel so far */
{
    uint32_t i, k = 0;
    for (i = 0; i < F_nmidi; i++)
        if ((F_midi[i] >> 8 & 0xFFu) == (0x90u | MT) && (F_midi[i] >> 16 & 127u) == note && (F_midi[i] >> 24))
            k++;
    return k;
}

static void cond_trig(pattern_t *p, uint32_t step, uint32_t cond, uint32_t note)
{
    step_t *s = pattern_step(p, MT, step);
    s->flags |= SF_TRIG;
    s->cond = (uint8_t)cond;
    pattern_notes(p, MT, step)[0] = (uint8_t)note;
}

/* pattern idx (stopped): every track 16 steps; on MT step 2 NOT LAST (50), step 12 LAST (70), step 13 NOT LAST (51);
 * pattern 1: one kick (it packs to something) */
static void last_setup(void)
{
    uint32_t t, i;
    fx_reset();
    F_prj.clock_out = 0;
    for (i = 0; i < 2u; i++) {
        core_pick_pattern(&F_core, i);
        for (t = 0; t < GROOVE_TRACKS; t++)
            core_pat(&F_core)->trk[t].len = 16;
        if (!i) {
            cond_trig(core_pat(&F_core), 2, COND_NLAST, 50);
            cond_trig(core_pat(&F_core), 12, COND_LAST, 70);
            cond_trig(core_pat(&F_core), 13, COND_NLAST, 51);
        } else {
            pattern_step(core_pat(&F_core), GROOVE_TRACKS, 0)->flags |= SF_TRIG;
        }
        core_commit(&F_core);
    }
    core_pick_pattern(&F_core, 0);
    F_nmidi = 0;
}

static void run_to(uint32_t gstep)    /* until the global step gstep is being processed (the look-ahead's) */
{
    uint32_t i;
    for (i = 0; i < 4000u && F_core.seq.gnext <= gstep; i++)
        run(1);
}

static void t_last(void)
{
    char b[8];
    CHECK(COND_LAST == 42u && COND_NLAST == 43u && COND_COUNT == 44u);
    cond_text(COND_LAST, b);
    CHECK(!strcmp(b, "LAST"));
    cond_text(COND_NLAST, b);
    CHECK(!strcmp(b, "!LAST"));
    /* nothing queued, the chain off: LAST never, NOT LAST always */
    last_setup();
    core_play(&F_core);
    run_to(3u * 16u + 15u);
    CHECK(F_core.pat_cur == 0u && note_ons(70) == 0u && note_ons(50) == 4u && note_ons(51) == 4u);
    /* a pattern queued in pass 2 (after its step 2): step 12 plays LAST, 13 not NOT LAST; then the other pattern */
    last_setup();
    core_play(&F_core);
    run_to(16u + 5u);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    run_to(2u * 16u + 4u);
    CHECK(F_core.pat_cur == 1u && note_ons(50) == 2u && note_ons(70) == 1u && note_ons(51) == 1u);
    /* a chain A1 A1 A2: the first pass follows itself (not LAST), the second is LAST from its first step on (its
     * step 2's NOT LAST is silent: the chain arms the next only after that pass's first step) */
    last_setup();
    F_prj.chain.on = 1, F_prj.chain.n = 3, F_prj.chain.pat[0] = 0, F_prj.chain.pat[1] = 0, F_prj.chain.pat[2] = 1;
    core_play(&F_core);
    run_to(16u + 15u);
    CHECK(F_core.pat_cur == 0u && note_ons(50) == 1u && note_ons(51) == 1u && note_ons(70) == 1u);
    run_to(2u * 16u + 4u);
    CHECK(F_core.pat_cur == 1u);
    /* a chain A1 A2: the very first pass after PLAY is LAST (core_play's word) */
    last_setup();
    F_prj.chain.on = 1, F_prj.chain.n = 2, F_prj.chain.pat[0] = 0, F_prj.chain.pat[1] = 1;
    core_play(&F_core);
    run_to(15u);
    CHECK(note_ons(50) == 0u && note_ons(70) == 1u && note_ons(51) == 0u);
    /* a chain of one pattern loops on itself: never LAST */
    last_setup();
    F_prj.chain.on = 1, F_prj.chain.n = 1, F_prj.chain.pat[0] = 0;
    core_play(&F_core);
    run_to(2u * 16u + 15u);
    CHECK(note_ons(70) == 0u && note_ons(50) == 3u && note_ons(51) == 3u);
}

/* ---- LOCK ---- */
/* lane's note-ons in pass k (16 steps, no swing) as a mask of their steps */
static uint32_t pass_mask(uint32_t lane, uint32_t k)
{
    float spp = fx_spp(), t0 = ((float)k * 16.0f - 0.5f) * spp, t1 = t0 + 16.0f * spp;
    uint32_t i, m = 0;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == EV_NOTE_ON && F_ev[i].e.lane == lane && (float)F_ev[i].t >= t0 && (float)F_ev[i].t < t1)
            m |= 1u << ((uint32_t)((float)F_ev[i].t / spp + 0.5f) % 16u);
    return m;
}

/* lane's note-ons in pass k as their notes in order, folded into a hash */
static uint32_t pass_notes(uint32_t lane, uint32_t k)
{
    float spp = fx_spp(), t0 = ((float)k * 16.0f - 0.5f) * spp, t1 = t0 + 16.0f * spp;
    uint32_t i, h = 2166136261u;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == EV_NOTE_ON && F_ev[i].e.lane == lane && (float)F_ev[i].t >= t0 && (float)F_ev[i].t < t1)
            h = (h ^ F_ev[i].e.note) * 16777619u;
    return h;
}

static void run_passes(float from, float to)   /* the seq alone, from pass `from` to pass `to` (16 steps a pass) */
{
    float spp = fx_spp();
    uint32_t a = (uint32_t)(from * 16.0f * spp), b = (uint32_t)(to * 16.0f * spp);
    if (b > a)
        fx_run(b - a, BLK);
}

static void prob_lane(uint32_t lane, uint32_t prob)
{
    uint32_t s;
    for (s = 0; s < 16u; s++) {
        fx_trig(lane, s, 100);
        pattern_step(fx_pat(), lane, s)->prob = (uint8_t)prob;
    }
}

static void t_lock(void)
{
    static uint8_t saved[sizeof(project_t)];
    uint32_t k, m3, h3, len, differ = 0, other = 0;
    /* two rolling tracks (2 and 3), 16 steps; track 2 locked in its fourth loop */
    fx_reset();
    prob_lane(1, 50);
    prob_lane(2, 30);
    CHECK(!F_prj.trk[1].lock && project_lock_seed(&F_prj, 1) == 0u);
    fx_play();
    run_passes(0.0f, 3.5f);
    core_set_lock(&F_core, 1, 1);     /* (halfway through the fourth loop: it keeps that loop's rolls) */
    CHECK(F_prj.trk[1].lock == 1u && project_lock_seed(&F_prj, 1) != 0u);
    run_passes(3.5f, 9.0f);
    m3 = pass_mask(1, 3);
    for (k = 0; k < 3u; k++)
        differ += pass_mask(1, k) != pass_mask(1, k + 1u);
    CHECK(differ >= 2u);              /* (unlocked: the loops roll their own) */
    for (k = 4; k < 9u; k++)
        CHECK(pass_mask(1, k) == m3);
    for (k = 4; k < 8u; k++)
        other += pass_mask(2, k) != pass_mask(2, k + 1u);
    CHECK(other >= 2u);               /* (track 3 is not locked: it still rolls) */
    /* saved and loaded: the same loop from PLAY on */
    CHECK(core_commit(&F_core) == 0);
    len = projfile_len(&F_prj);
    memcpy(saved, &F_prj, len);
    fx_reset();
    CHECK(projfile_read(&F_prj, saved, len) == 0);
    core_reload(&F_core);
    CHECK(F_prj.trk[1].lock == 1u && project_lock_seed(&F_prj, 1) == project_lock_seed((const project_t *)saved, 1));
    fx_play();
    run_passes(0.0f, 4.0f);
    for (k = 0; k < 4u; k++)
        CHECK(pass_mask(1, k) == m3);
    /* off: fresh rolls again at once */
    core_set_lock(&F_core, 1, 0);
    CHECK(!F_prj.trk[1].lock && project_lock_seed(&F_prj, 1) == 0u);
    run_passes(4.0f, 8.0f);
    differ = 0;
    for (k = 4; k < 8u; k++)
        differ += pass_mask(1, k) != m3;
    CHECK(differ >= 3u);
    /* a step arp's RANDOM (a chord of 4 at x4 on 4 steps) with prob beside it: locked, the same notes every loop */
    fx_reset();
    for (k = 0; k < 4u; k++) {
        step_t *s = pattern_step(fx_pat(), 3, k * 4u);
        uint8_t *n = pattern_notes(fx_pat(), 3, k * 4u);
        fx_trig(3, k * 4u, 100);
        s->arp = ARP_MAKE(ARP_RANDOM, 3u);
        s->len = 8;
        n[0] = 48, n[1] = 52, n[2] = 55, n[3] = 59;
    }
    prob_lane(1, 50);
    fx_play();
    run_passes(0.0f, 1.25f);
    core_set_lock(&F_core, 3, 1);
    run_passes(1.25f, 6.0f);
    h3 = pass_notes(3, 1);
    CHECK(pass_notes(3, 0) != h3);
    for (k = 2; k < 6u; k++)
        CHECK(pass_notes(3, k) == h3);
    /* the step arp's WALK: one place at a time, locked the same every loop */
    fx_reset();
    {
        step_t *s = pattern_step(fx_pat(), 3, 0);
        uint8_t *n = pattern_notes(fx_pat(), 3, 0);
        const fx_ev_t *e, *p;
        uint32_t i, ok = 1;
        fx_trig(3, 0, 100);
        s->arp = ARP_MAKE(ARP_WALK, 5u);   /* (x8: 8 notes a step, over 8 steps: 64) */
        s->len = 64;
        n[0] = 48, n[1] = 52, n[2] = 55, n[3] = 59, n[4] = 62;
        F_prj.trk[3].lock = 1;
        project_set_lock_seed(&F_prj, 3, 0x1234567u);
        fx_play();
        run_passes(0.0f, 3.0f);
        p = fx_nth(EV_NOTE_ON, 3, 0);
        CHECK(p && p->e.note == 48u);   /* (from the bottom) */
        for (i = 1; i < 64u && p; i++, p = e) {
            int32_t a, b;
            e = fx_nth(EV_NOTE_ON, 3, i);
            if (!e)
                break;
            for (a = 0; a < 5 && n[a] != p->e.note; a++)
                ;
            for (b = 0; b < 5 && n[b] != e->e.note; b++)
                ;
            ok &= a < 5 && b < 5 && (a - b == 1 || b - a == 1);
        }
        CHECK(ok);
        CHECK(pass_notes(3, 0) == pass_notes(3, 1) && pass_notes(3, 1) == pass_notes(3, 2));
    }
}

/* ---- SWING TYPE ---- */
/* one pass of 16 trigs on track 2 at swing sw, the project's type ty (the track's own: tt, 0 GLB): each step's note-on
 * against its grid place plus the template's offset (STRAIGHT: the off 16ths (sw - 50) / 50 of a step late) */
static int swing_ok(uint32_t ty, uint32_t tt, uint32_t sw)
{
    float spp;
    uint32_t k, ok = 1, play = tt ? tt - 1u : ty;
    fx_reset();
    F_prj.swing = (uint8_t)sw;
    F_prj.lofi.swtype = (uint8_t)ty;
    F_prj.trk[1].swtype = (uint8_t)tt;
    prob_lane(1, 100);
    fx_play();
    spp = fx_spp();
    fx_run((uint32_t)(17.0f * spp), BLK);
    for (k = 0; k < 16u; k++) {
        const fx_ev_t *e = fx_nth(EV_NOTE_ON, 1, k);
        float want = (float)k * spp + (float)swt_ticks(play, k) * (float)(sw - 50u) / 25.0f * spp / 24.0f;
        if (!e || fabsf((float)e->t - want) > 2.0f)
            ok = 0;
    }
    return (int)ok;
}

static void t_swing(void)
{
    static const int8_t T16[4] = {0, 10, 2, 14}, T8[4] = {0, 12, 24, 12}, T3[4] = {0, 8, 16, 8};
    static const int8_t LZ[8] = {0, -2, -4, -2, 8, -2, -4, -2};
    uint32_t k, ty;
    CHECK(SWT_COUNT == 6u && !strcmp(SWT_NAMES[SWT_STRAIGHT], "STRAIGHT") && !strcmp(SWT_NAMES[SWT_DRUNK], "DRUNK"));
    for (k = 0; k < 32u; k++) {
        CHECK(swt_ticks(SWT_STRAIGHT, k) == (k & 1u ? 12 : 0));
        CHECK(swt_ticks(SWT_16, k) == T16[k & 3u] && swt_ticks(SWT_8, k) == T8[k & 3u]
              && swt_ticks(SWT_TRIPLET, k) == T3[k & 3u] && swt_ticks(SWT_LAZY, k) == LZ[k & 7u]);
        CHECK(swt_ticks(SWT_DRUNK, k) >= -5 && swt_ticks(SWT_DRUNK, k) <= 6 && swt_ticks(SWT_DRUNK, k + 32u)
              == swt_ticks(SWT_DRUNK, k));
    }
    CHECK(swt_steps(SWT_TRIPLET, 2, 75) == 16.0f / 24.0f && swt_steps(SWT_LAZY, 4, 50) == 0.0f
          && swt_steps(SWT_8, 2, 60) == 24.0f * 10.0f / 25.0f / 24.0f);
    for (ty = 0; ty < SWT_COUNT; ty++) {
        CHECK(swing_ok(ty, 0, 75));   /* each template at full */
        CHECK(swing_ok(ty, 0, 62));   /* .. scaled */
        CHECK(swing_ok(ty, 0, 50));   /* .. none at 50 % */
    }
    CHECK(swing_ok(SWT_DRUNK, 1u + SWT_LAZY, 70));   /* the track's own over the project's */
    CHECK(swing_ok(SWT_LAZY, 1u + SWT_STRAIGHT, 70));
    /* the project's type, the track's: what plays */
    fx_reset();
    F_prj.lofi.swtype = SWT_8;
    CHECK(project_swtype(&F_prj, 1) == SWT_8);
    F_prj.trk[1].swtype = 1u + SWT_TRIPLET;
    CHECK(project_swtype(&F_prj, 1) == SWT_TRIPLET && project_swtype(&F_prj, 2) == SWT_8);
}

/* ---- the arp orders ---- */
static void order(uint32_t mode, uint32_t n, uint32_t cnt, uint8_t *out)
{
    uint32_t i, rng = 1, prev = 0xFFu;
    for (i = 0; i < cnt; i++)
        out[i] = (uint8_t)(prev = live_arp_pick(&rng, mode, i, n, prev));
}

static void t_arp(void)
{
    static const uint8_t CONV5[5] = {0, 4, 1, 3, 2}, DIV5[5] = {2, 3, 1, 4, 0}, CONV4[8] = {0, 3, 1, 2, 0, 3, 1, 2};
    static const uint8_t DIV4[4] = {2, 1, 3, 0}, PINKY4[12] = {0, 3, 1, 3, 2, 3, 0, 3, 1, 3, 2, 3};
    static const uint8_t THUMB4[12] = {0, 1, 0, 2, 0, 3, 0, 1, 0, 2, 0, 3}, TWO[4] = {0, 1, 0, 1};
    uint8_t o[64];
    uint32_t i, ok = 1, rng = 7;
    CHECK(ARP_CONVERGE == 6 && ARP_WALK == 10 && ARP_MODES == 11);
    for (i = ARP_OFF; i < ARP_MODES; i++) {   /* (the step's byte keeps every mode with every rate) */
        uint32_t r;
        for (r = 0; r < ARP_RATES; r++)
            ok &= ARP_MODE(ARP_MAKE(i, r)) == i && ARP_RATE(ARP_MAKE(i, r)) == r && ARP_MAKE(i, r) < 128u;
    }
    CHECK(ok && ARP_MAKE(ARP_ORDER, 3u) == (ARP_ORDER | 3u << 3));   /* (the old modes' bytes as they were) */
    order(ARP_CONVERGE, 5, 5, o);
    CHECK(!memcmp(o, CONV5, 5));
    order(ARP_CONVERGE, 4, 8, o);
    CHECK(!memcmp(o, CONV4, 8));
    order(ARP_DIVERGE, 5, 5, o);
    CHECK(!memcmp(o, DIV5, 5));
    order(ARP_DIVERGE, 4, 4, o);
    CHECK(!memcmp(o, DIV4, 4));
    order(ARP_PINKY, 4, 12, o);
    CHECK(!memcmp(o, PINKY4, 12) && live_arp_cycle(ARP_PINKY, 4) == 6u);
    order(ARP_THUMB, 4, 12, o);
    CHECK(!memcmp(o, THUMB4, 12) && live_arp_cycle(ARP_THUMB, 4) == 6u);
    order(ARP_PINKY, 2, 4, o);
    CHECK(!memcmp(o, TWO, 4));
    order(ARP_THUMB, 1, 3, o);
    CHECK(!o[0] && !o[1] && !o[2]);
    /* WALK: from the bottom, a place up or down each note, the ends turning back; a draw only where it chooses */
    order(ARP_WALK, 6, 64, o);
    ok = o[0] == 0u;
    for (i = 1; i < 64u; i++)
        ok &= o[i] < 6u && (o[i] + 1u == o[i - 1u] || o[i - 1u] + 1u == o[i]);
    CHECK(ok);
    CHECK(!live_arp_draws(ARP_WALK, 6, 0xFFu) && !live_arp_draws(ARP_WALK, 6, 0) && !live_arp_draws(ARP_WALK, 6, 5)
          && live_arp_draws(ARP_WALK, 6, 3) && live_arp_draws(ARP_RANDOM, 1, 0) && !live_arp_draws(ARP_PINKY, 4, 0));
    CHECK(live_arp_pick(&rng, ARP_WALK, 0, 2, 1) == 0u && rng == 7u);   /* (an end: no draw) */
    /* the live arp: CONVERGE over a held chord of 4 on the grid */
    fx_reset();
    F_prj.live[2].arp = LA_ON;
    F_prj.live[2].mode = ARP_CONVERGE;
    F_prj.live[2].rate = AR_16;
    fx_play();
    seq_live_arp(&F_core.seq, 2, 60, 100);
    seq_live_arp(&F_core.seq, 2, 64, 100);
    seq_live_arp(&F_core.seq, 2, 67, 100);
    seq_live_arp(&F_core.seq, 2, 71, 100);
    fx_run((uint32_t)(9.0f * fx_spp()), BLK);
    {
        static const uint8_t WANT[8] = {60, 71, 64, 67, 60, 71, 64, 67};
        for (i = 0, ok = 1; i < 8u; i++) {
            const fx_ev_t *e = fx_nth(EV_NOTE_ON, 2, i);
            ok &= e && e->e.note == WANT[i];
        }
        CHECK(ok);
    }
    /* .. and the live MODE's knob reaches WALK, the last */
    F_prj.live[2].mode = ARP_MODES - 1u;
    CHECK(project_valid(&F_prj));
    F_prj.live[2].mode = ARP_MODES;
    CHECK(!project_valid(&F_prj));
}

/* ---- a version 21 project ---- */
static void t_v21(void)
{
    static uint8_t b21[sizeof(project_t)];
    static fx_ev_t ev[FX_EVS];
    uint32_t len, n, t;
    /* a project as 0.5.2 saved it: prob, a RANDOM arp, swing; the new bytes held 0 */
    fx_reset();
    prob_lane(1, 60);
    {
        step_t *s = pattern_step(fx_pat(), 3, 0);
        fx_trig(3, 0, 100);
        s->arp = ARP_MAKE(ARP_RANDOM, 2u);
        s->len = 16;
        pattern_notes(fx_pat(), 3, 0)[1] = 64;
    }
    F_prj.swing = 66;
    fx_pat()->trk[2].swing = 58;
    CHECK(core_commit(&F_core) == 0);
    len = projfile_len(&F_prj);
    memcpy(b21, &F_prj, len);
    b21[4] = 21, b21[5] = 0;          /* (version 21: this layout, the same bytes) */
    fx_play();
    run_passes(0.0f, 4.0f);
    n = F_nev;
    memcpy(ev, F_ev, n * sizeof ev[0]);
    /* loaded: version 22, STRAIGHT, GLB, no LOCK; it plays to the frame and the note what it played */
    fx_reset();
    CHECK(projfile_read(&F_prj, b21, len) == 0);
    core_reload(&F_core);
    CHECK(F_prj.version == 24u && PROJECT_VERSION == 24u && F_prj.lofi.swtype == SWT_STRAIGHT);
    for (t = 0; t < GROOVE_TRACKS; t++)
        CHECK(!F_prj.trk[t].swtype && !F_prj.trk[t].lock && !project_lock_seed(&F_prj, t));
    fx_play();
    run_passes(0.0f, 4.0f);
    CHECK(F_nev == n && !memcmp(F_ev, ev, n * sizeof ev[0]));
    /* a 21 that says otherwise in those bytes (never written so): read as 0 */
    b21[offsetof(project_t, trk) + offsetof(track_t, swtype)] = 3;
    b21[offsetof(project_t, trk) + offsetof(track_t, lock)] = 1;
    b21[offsetof(project_t, lofi) + offsetof(project_lofi_t, swtype)] = 2;
    fx_reset();
    CHECK(projfile_read(&F_prj, b21, len) == 0 && !F_prj.trk[0].swtype && !F_prj.trk[0].lock && !F_prj.lofi.swtype);
    /* this version's own: kept through a save and a load (a type out of range held back) */
    F_prj.trk[4].swtype = 1u + SWT_LAZY, F_prj.trk[4].lock = 1, F_prj.lofi.swtype = SWT_TRIPLET;
    project_set_lock_seed(&F_prj, 4, 0xCAFEF00Du);
    len = projfile_len(&F_prj);
    memcpy(b21, &F_prj, len);
    fx_reset();
    CHECK(projfile_read(&F_prj, b21, len) == 0 && F_prj.trk[4].swtype == 1u + SWT_LAZY && F_prj.trk[4].lock == 1u
          && F_prj.lofi.swtype == SWT_TRIPLET && project_lock_seed(&F_prj, 4) == 0xCAFEF00Du);
    F_prj.trk[5].swtype = 9, F_prj.trk[5].lock = 4, F_prj.lofi.swtype = 6;
    project_clamp(&F_prj);
    CHECK(!F_prj.trk[5].swtype && !F_prj.trk[5].lock && !F_prj.lofi.swtype
          && project_lock_seed(&F_prj, 4) == 0xCAFEF00Du);
}

void test_seq053(void)
{
    t_last();
    t_lock();
    t_swing();
    t_arp();
    t_v21();
}
