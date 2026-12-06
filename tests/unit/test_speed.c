/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* SPEED and the time signature (0.3.8, docs/DESIGN.md § Sequencer): each speed's steps on their frames; note
 * lengths, micro-timing, ratchets and swing in the track's own steps (a slower track's early micro past the
 * look-ahead); a 1x track beside them on the very frames it had; polymeter, RESET and conditions with a speed; the
 * pattern's end with mixed speeds and a queued pattern there; a speed changed while playing; live record on a 1/2x
 * track; the click, the count-in and MUTE AT NEXT BAR in 3/4 and 7/8; the lengths' conversion; an empty pattern
 * taking the signature of the one it was picked from; the placement helpers themselves. */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "seq/live.h"

#define ON EV_NOTE_ON
#define OFF EV_NOTE_OFF

static float spp;

static void start(void)
{
    fx_play();
    spp = transport_samples_per_step(120.0f);
}

static int32_t on_at(int lane, uint32_t n)
{
    const fx_ev_t *e = fx_nth(ON, lane, n);
    return e ? (int32_t)e->t : -1;
}

static int32_t at(float steps) { return (int32_t)(steps * spp); }

/* the helpers: ptrack_at / ptrack_step / ptrack_next / ptrack_span, the master length, the conversion */
static void helpers(void)
{
    static const uint8_t TICKS[SPD_COUNT] = {24, 192, 96, 48, 32, 16, 12};
    ptrack_t t = {16, 0, 0, 0};
    pattern_t *p;
    uint32_t i, loop, in, ps;
    for (i = 0; i < SPD_COUNT; i++) {
        CHECK(SPD_TICKS[i] == TICKS[i] && SPD_MULT[i] * 24.0f > (float)TICKS[i] - 0.001f
              && SPD_MULT[i] * 24.0f < (float)TICKS[i] + 0.001f && spd_place(SPD_ORDER[i]) == i);
        if (i)                        /* (the knob's order: slow to fast) */
            CHECK(SPD_TICKS[SPD_ORDER[i]] < SPD_TICKS[SPD_ORDER[i - 1u]]);
    }
    CHECK(SPD_MULT[SPD_1] == 1.0f && SPD_ORDER[4] == SPD_1 && !strcmp(SPD_NAMES[4], "1x") && !strcmp(SPD_NAMES[6], "2x"));
    /* 1x: ptrack_at on a 16th's first tick is ptrack_step, the old placement, with and without a RESET */
    for (i = 0; i < 3u; i++) {
        t.len = (uint8_t)(i == 0u ? 16u : i == 1u ? 3u : 5u);
        t.reset = (uint8_t)(i == 2u ? 7u : i == 1u ? 16u : 0u);
        for (ps = 0; ps < 200u; ps++) {
            uint32_t l2, a = ptrack_at(&t, ps * PTICKS, &loop, &in), b = ptrack_step(&t, ps, &l2);
            CHECK(a == b && loop == l2 && in == 0u);
            CHECK(ptrack_at(&t, ps * PTICKS + 13u, 0, &in) == b && in == 13u);
        }
    }
    /* 2x, LEN 3, free: 32nds; step k % 3, pass k / 3 */
    t.len = 3, t.reset = 0, t.speed = SPD_2;
    CHECK(ptrack_at(&t, 0, &loop, &in) == 0u && loop == 0u && in == 0u);
    CHECK(ptrack_at(&t, 12, &loop, 0) == 1u && ptrack_at(&t, 35, &loop, &in) == 2u && loop == 0u && in == 11u);
    CHECK(ptrack_at(&t, 36, &loop, 0) == 0u && loop == 1u && ptrack_step(&t, 3, &loop) == 0u && loop == 2u);
    CHECK(ptrack_next(&t, 0) == 0u && ptrack_next(&t, 1) == 12u && ptrack_next(&t, 12) == 12u);
    /* .. RESET 4 (96 ticks: 8 of its steps): 1 2 3 1 2 3 1 2 | 1 .., three passes a window */
    t.reset = 4;
    CHECK(ptrack_at(&t, 84, &loop, 0) == 1u && loop == 2u && ptrack_at(&t, 96, &loop, 0) == 0u && loop == 3u);
    CHECK(ptrack_span(&t) == 3u && ptrack_loop_ticks(&t) == 36u);
    /* 3/4x (32 ticks), RESET 3 (72 ticks): steps start at 0 32 64, then the window's start again at 72 */
    t.len = 16, t.reset = 3, t.speed = SPD_3_4;
    CHECK(ptrack_next(&t, 65) == 72u && ptrack_next(&t, 73) == 104u && ptrack_at(&t, 71, &loop, &in) == 2u && in == 7u);
    CHECK(ptrack_span(&t) == 3u && ptrack_loop_ticks(&t) == 72u && ptrack_at(&t, 72, &loop, 0) == 0u && loop == 1u);
    CHECK(ptrack_early(&t) == 4u);
    /* RESET up to 128 (0.3.13; 64 before): at every speed and length the placement is the walk it describes (a
     * step every d ticks, step 1 again and a new pass at each length's end and at each window's start), over four
     * windows; the span never past LEN, the loop the shorter of the length and the window */
    {
        static const uint8_t RS[5] = {65, 96, 100, 127, 128}, LN[5] = {1, 5, 48, 63, 64};
        uint32_t a, b, sp;
        for (a = 0; a < 5u; a++)
            for (b = 0; b < 5u; b++)
                for (sp = 0; sp < SPD_COUNT; sp++) {
                    uint32_t d, r = RS[a] * PTICKS, pt, step = 0, pass = 0, at = 0, bad = 0, nx;
                    t.reset = RS[a], t.len = LN[b], t.speed = (uint8_t)sp;
                    d = ptrack_ticks(&t);
                    for (pt = 0; pt < 4u * r; pt++) {
                        if (pt && pt % r == 0u)
                            step = 0, at = 0, pass++;          /* the window's start */
                        else if (pt && at == d) {
                            at = 0;
                            if (++step == LN[b])
                                step = 0, pass++;              /* the length's end */
                        }
                        bad += ptrack_at(&t, pt, &loop, &in) != step || loop != pass || in != at;
                        nx = ptrack_next(&t, pt);
                        bad += at == 0u ? nx != pt : nx != (pt + d - at < (pt / r + 1u) * r ? pt + d - at : (pt / r + 1u) * r);
                        if (pt % PTICKS == 0u) {
                            uint32_t l2;
                            bad += ptrack_step(&t, pt / PTICKS, &l2) != step || l2 != pass;
                        }
                        at++;
                    }
                    CHECK(!bad);
                    CHECK(ptrack_span(&t) == ((r + d - 1u) / d < LN[b] ? (r + d - 1u) / d : LN[b]) && ptrack_span(&t) <= 64u);
                    CHECK(ptrack_loop_ticks(&t) == (r < LN[b] * d ? r : LN[b] * d));
                }
        t.len = 16, t.reset = 3, t.speed = SPD_3_4;
    }
    t.speed = SPD_1_8;
    CHECK(ptrack_early(&t) == 84u && ptrack_ticks(&t) == 192u);
    t.speed = SPD_2;
    CHECK(ptrack_early(&t) == 0u);
    /* a live arp's rate as a step's arp on a track of that speed (a recording plays back what was heard): at 1x
     * 1/32 is x2 and 1/16T x1.5, the rest a note a step or slower; at 1/2x 1/16 is x2, 1/16T x3, 1/32 x4, 1/8T x1.5;
     * at 2x nothing is faster than a step; 1/16 on a 3/4x track is 4 in 3 steps, no step arp's rate */
    CHECK(live_rate_step_arp_at(AR_32, 24) == 1u && live_rate_step_arp_at(AR_16T, 24) == ARP_RATE_X1_5
          && live_rate_step_arp_at(AR_16, 24) == 0xFFu && live_rate_step_arp_at(AR_4, 24) == 0xFFu);
    for (i = 0; i < AR_COUNT; i++)
        CHECK(live_rate_step_arp_at(i, 24) == live_rate_step_arp(i));
    CHECK(live_rate_step_arp_at(AR_16, 48) == 1u && live_rate_step_arp_at(AR_16T, 48) == 2u
          && live_rate_step_arp_at(AR_32, 48) == 3u && live_rate_step_arp_at(AR_8T, 48) == ARP_RATE_X1_5
          && live_rate_step_arp_at(AR_8, 48) == 0xFFu);
    CHECK(live_rate_step_arp_at(AR_32, 12) == 0xFFu && live_rate_step_arp_at(AR_16, 32) == 0xFFu
          && live_rate_step_arp_at(AR_32, 96) == 5u && live_rate_step_arp_at(AR_16T, 96) == 4u);
    /* the pattern's end: the longest track in time, up to a whole 16th */
    fx_reset();
    p = fx_pat();
    CHECK(pattern_master_len(p) == 16u);
    p->trk[3].speed = SPD_2;          /* (16 steps at 2x: 8) */
    CHECK(pattern_master_len(p) == 16u);
    for (i = 0; i < GROOVE_TRACKS; i++)
        p->trk[i].speed = SPD_2;
    CHECK(pattern_master_len(p) == 8u);
    p->trk[0].speed = SPD_3_2;        /* 16 x 16 ticks = 10 2/3 16ths: 11 */
    CHECK(pattern_master_len(p) == 11u);
    p->trk[1].speed = SPD_1_2, p->trk[1].len = 12;
    CHECK(pattern_master_len(p) == 24u);
    p->trk[2].speed = SPD_1_8, p->trk[2].len = 64;
    CHECK(pattern_master_len(p) == 512u && pattern_sfx_len(512u) == 64u && pattern_sfx_step(512u, 511u) == 63u
          && pattern_sfx_step(512u, 64u) == 0u && pattern_sfx_step(12u, 13u) == 1u && pattern_sfx_len(12u) == 12u);
    /* the signature: a bar, a beat; whole bars keep their count */
    fx_reset();
    p = fx_pat();
    CHECK(pattern_bar(p) == 16u && pattern_beat(p) == 4u && pattern_beats(p) == 4u && pattern_sig_plain(p));
    CHECK(sig_convert(16, 16, 12) == 12u && sig_convert(32, 16, 12) == 24u && sig_convert(64, 16, 12) == 48u);
    CHECK(sig_convert(64, 16, 20) == 60u && sig_convert(10, 16, 12) == 10u && sig_convert(0, 16, 12) == 0u);
    CHECK(sig_convert(12, 12, 64) == 64u && sig_convert(24, 12, 64) == 64u && sig_convert(48, 12, 14) == 56u);
    /* a RESET's whole bars go to 128 (0.3.13), a LEN's to 64 as before */
    CHECK(sig_convert_max(64, 16, 20, PTRACK_RESET_MAX) == 80u && sig_convert_max(128, 16, 12, PTRACK_RESET_MAX) == 96u
          && sig_convert_max(96, 12, 16, PTRACK_RESET_MAX) == 128u && sig_convert_max(120, 12, 16, PTRACK_RESET_MAX) == 128u
          && sig_convert_max(100, 16, 12, PTRACK_RESET_MAX) == 100u && sig_convert(64, 16, 20) == 60u);
    p->trk[1].len = 32, p->trk[2].len = 10, p->trk[3].reset = 16, p->trk[4].reset = 5, p->trk[5].reset = 128;
    fx_trig(1, 30, 100);
    pattern_set_sig(p, 3, SIG_4);
    CHECK(pattern_bar(p) == 12u && pattern_beat(p) == 4u && p->trk[0].len == 12u && p->trk[1].len == 24u
          && p->trk[2].len == 10u && p->trk[3].reset == 12u && p->trk[4].reset == 5u && p->trk[5].reset == 96u);
    p->trk[5].reset = 0;
    CHECK(p->mel[1][30].flags & SF_TRIG);              /* (past the new length: kept) */
    pattern_set_sig(p, 7, SIG_8);
    CHECK(pattern_bar(p) == 14u && pattern_beat(p) == 2u && p->trk[0].len == 14u && p->trk[1].len == 28u);
    pattern_set_sig(p, 16, SIG_16);
    CHECK(pattern_bar(p) == 16u && pattern_beat(p) == 1u && p->trk[1].len == 32u && !pattern_sig_plain(p));
    pattern_set_sig(p, 99, 9);                         /* (out of range: 16 beats, UNIT 4: the most, 64) */
    CHECK(pattern_bar(p) == 64u && p->trk[0].len == 64u && p->trk[1].len == 64u);
}

/* each speed: its steps on their frames (a step lasts 24 / speed ticks of 1/24 16th), and a 1x track beside it
 * (with a swing and micro-timing) on the very frames it has without */
static void step_timing(void)
{
    static const float MULT[SPD_COUNT] = {1.0f, 8.0f, 4.0f, 2.0f, 4.0f / 3.0f, 2.0f / 3.0f, 0.5f};
    static int32_t ref[8];
    uint32_t id, k, n, want_n;
    for (id = 0; id < SPD_COUNT; id++) {
        fx_reset();
        F_prj.swing = 58;
        if (id)
            fx_pat()->trk[1].speed = (uint8_t)id;
        for (k = 0; k < 8u; k++)
            fx_trig(1, k, 100);
        for (k = 0; k < 6u; k++)      /* (the 1x track: every 16th, micro on two of them) */
            fx_trig(2, k, 100);
        pattern_step(fx_pat(), 2, 2)->micro = -7;
        pattern_step(fx_pat(), 2, 5)->micro = 9;
        start();
        fx_run((uint32_t)(7.97f * spp), 256);
        if (!id) {
            for (k = 0; k < 6u; k++)
                ref[k] = on_at(2, k);
            CHECK(ref[0] == 0 && ref[1] == at(1.16f) && fx_count(ON, 2) == 6u);
            continue;
        }
        for (k = 0; k < 6u; k++)      /* (to the frame) */
            CHECK(on_at(2, k) == ref[k]);
        n = fx_count(ON, 1);
        for (k = 0, want_n = 0; k < 8u; k++) {   /* its own swing: the odd steps 0.16 of ITS step late */
            float want = (float)k * MULT[id] + (k & 1u ? 0.16f * MULT[id] : 0.0f);
            if (want > 7.95f)
                continue;
            want_n++;
            CHECK_NEAR(on_at(1, k), at(want), 2);
        }
        CHECK(n == want_n);
        CHECK(F_core.seq.drops == 0u);
    }
    /* any block size: the same frames */
    for (k = 0; k < 2u; k++) {
        fx_reset();
        fx_pat()->trk[1].speed = SPD_3_2;
        fx_pat()->trk[3].speed = SPD_1_4;
        for (n = 0; n < 16u; n++)
            fx_trig(1, n, 100);
        fx_trig(3, 1, 100);
        pattern_step(fx_pat(), 3, 1)->micro = -11;
        start();
        fx_run((uint32_t)(8.0f * spp), k ? 37u : 256u);
        for (n = 0; n < 8u; n++)
            if (k)
                CHECK(on_at(1, n) == ref[n]);
            else
                ref[n] = on_at(1, n);
        CHECK(fx_count(ON, 1) == 12u);                 /* (3 in 2 16ths) */
        CHECK_NEAR(on_at(3, 0), at(4.0f - 4.0f * 11.0f / 24.0f), 2);
    }
}

/* note length, micro-timing and ratchets are the track's steps': 2x half as long, 1/2x twice; a slower track's
 * step pulled further early than the 16th's look-ahead still lands on its frame */
static void lengths_micro_ratchets(void)
{
    const fx_ev_t *a, *b;
    uint32_t k;
    fx_reset();
    fx_pat()->trk[1].speed = SPD_2;
    fx_trig(1, 1, 100);                                /* its step 2: 0.5 16ths in; the default length 6/8 of ITS step */
    fx_trig(1, 2, 100);
    pattern_step(fx_pat(), 1, 2)->micro = 6;           /* a quarter of its step late: 1.125 */
    fx_trig(1, 3, 100);
    step_set_ratchet(pattern_step(fx_pat(), 1, 3), 2); /* 1.5 and 1.75 */
    fx_trig(1, 6, 100);
    pattern_step(fx_pat(), 1, 6)->micro = -12;         /* half its step early: 2.75 */
    pattern_step(fx_pat(), 1, 6)->len = 16;            /* two of its steps: a 16th */
    start();
    fx_run((uint32_t)(4.0f * spp), 256);
    a = fx_nth(ON, 1, 0), b = fx_nth(OFF, 1, 0);
    CHECK(a && b && fx_count(ON, 1) == 5u);
    CHECK_NEAR((int32_t)a->t, at(0.5f), 1);
    CHECK_NEAR((int32_t)(b->t - a->t), at(0.375f), 1);
    CHECK_NEAR(on_at(1, 1), at(1.125f), 1);
    CHECK_NEAR(on_at(1, 2), at(1.5f), 1);
    CHECK_NEAR(on_at(1, 3), at(1.75f), 1);
    CHECK_NEAR(on_at(1, 4), at(2.75f), 1);
    for (k = 0; k < F_nev; k++)       /* (its note-off a 16th after it) */
        if (F_ev[k].e.type == OFF && F_ev[k].t > (uint32_t)at(3.5f))
            CHECK_NEAR((int32_t)F_ev[k].t, at(3.75f), 1);
    /* 1/2x: a step is two 16ths */
    fx_reset();
    fx_pat()->trk[1].speed = SPD_1_2;
    fx_trig(1, 0, 100);
    pattern_step(fx_pat(), 1, 0)->len = 8;             /* one of its steps: two 16ths */
    fx_trig(1, 1, 100);
    pattern_step(fx_pat(), 1, 1)->micro = -12;         /* a whole 16th early: 1.0 (the look-ahead is half of one) */
    fx_trig(1, 2, 100);
    step_set_ratchet(pattern_step(fx_pat(), 1, 2), 4); /* 4.0 4.5 5.0 5.5 */
    fx_trig(1, 4, 100);
    pattern_step(fx_pat(), 1, 4)->micro = 12;          /* 8 + 1 */
    start();
    fx_run((uint32_t)(9.5f * spp), 256);
    a = fx_nth(ON, 1, 0), b = fx_nth(OFF, 1, 0);
    CHECK(a && b && a->t == 0u && fx_count(ON, 1) == 7u);
    CHECK_NEAR((int32_t)on_at(1, 1), at(1.0f), 1);
    for (k = 0; k < F_nev; k++)
        if (F_ev[k].e.type == OFF) {
            CHECK_NEAR((int32_t)F_ev[k].t, at(2.0f), 1);   /* (the first note-off: step 1's, two 16ths long) */
            break;
        }
    for (k = 0; k < 4u; k++)
        CHECK_NEAR(on_at(1, 2u + k), at(4.0f + 0.5f * (float)k), 1);
    CHECK_NEAR(on_at(1, 6), at(9.0f), 1);
    /* 1/8x: half a step early is four 16ths */
    fx_reset();
    fx_pat()->trk[1].speed = SPD_1_8;
    fx_trig(1, 1, 100);
    pattern_step(fx_pat(), 1, 1)->micro = -12;
    fx_trig(1, 2, 100);
    pattern_step(fx_pat(), 1, 2)->micro = -6;
    start();
    fx_run((uint32_t)(15.0f * spp), 256);
    CHECK(fx_count(ON, 1) == 2u);
    CHECK_NEAR(on_at(1, 0), at(4.0f), 2);
    CHECK_NEAR(on_at(1, 1), at(14.0f), 2);
    /* a step's arp runs at the track's speed: x4 over one of a 1/2x track's steps is four notes two 16ths apart / 4 */
    fx_reset();
    fx_pat()->trk[1].speed = SPD_1_2;
    fx_trig(1, 0, 100);
    pattern_step(fx_pat(), 1, 0)->len = 8;
    pattern_step(fx_pat(), 1, 0)->arp = ARP_MAKE(ARP_UP, 3);
    start();
    fx_run((uint32_t)(3.0f * spp), 256);
    CHECK(fx_count(ON, 1) == 4u);
    for (k = 0; k < 4u; k++)
        CHECK_NEAR(on_at(1, k), at(0.5f * (float)k), 1);
}

/* polymeter and RESET with a speed; conditions count the track's own passes; the playhead */
static void polymeter_reset(void)
{
    static const float W[6] = {0.0f, 1.5f, 3.0f, 4.0f, 5.5f, 7.0f};
    uint32_t k;
    fx_reset();
    fx_pat()->trk[1].speed = SPD_2;                    /* LEN 3 at 2x, RESET 4: 1 2 3 1 2 3 1 2 | 1 .. */
    fx_pat()->trk[1].len = 3;
    fx_pat()->trk[1].reset = 4;
    fx_trig(1, 0, 100);
    fx_pat()->trk[2].speed = SPD_3_2;                  /* LEN 4 at 3/2x, free: its step 1 every 2 2/3 16ths */
    fx_pat()->trk[2].len = 4;
    fx_trig(2, 0, 100);
    fx_pat()->trk[3].speed = SPD_1_2;                  /* LEN 16 at 1/2x, RESET 6: its steps 1 2 3 over and over */
    fx_pat()->trk[3].reset = 6;
    fx_trig(3, 2, 100);
    fx_trig(3, 3, 100);                                /* (never reached) */
    fx_pat()->trk[4].speed = SPD_2;                    /* LEN 4 at 2x: 1:2 on its step 1: every other pass (4 16ths) */
    fx_pat()->trk[4].len = 4;
    fx_trig(4, 0, 100);
    pattern_step(fx_pat(), 4, 0)->cond = (uint8_t)cond_ab(1, 2);
    start();
    fx_run((uint32_t)(7.6f * spp), 256);
    CHECK(fx_count(ON, 1) == 6u && fx_count(ON, 2) == 3u && fx_count(ON, 3) == 1u && fx_count(ON, 4) == 2u);
    for (k = 0; k < 6u; k++)
        CHECK_NEAR(on_at(1, k), at(W[k]), 1);
    CHECK_NEAR(on_at(2, 1), at(8.0f / 3.0f), 2);
    CHECK_NEAR(on_at(2, 2), at(16.0f / 3.0f), 2);
    CHECK_NEAR(on_at(3, 0), at(4.0f), 1);
    CHECK_NEAR(on_at(4, 1), at(4.0f), 1);
    /* the playhead: 7.6 16ths in (tick 182): 2x LEN 3 RESET 4: window tick 86, its step 8 -> 2; 1/2x RESET 6: 38 -> 1 */
    CHECK(F_core.seq.now_pstep == 7u && seq_now_tick(&F_core.seq) >= 181u && seq_now_tick(&F_core.seq) <= 183u);
    CHECK(seq_track_step(&F_core.seq, 1) == 1u && seq_track_step(&F_core.seq, 3) == 0u
          && seq_track_step(&F_core.seq, 0) == 7u);
    fx_run((uint32_t)(0.2f * spp), 256);               /* 7.8: tick 187: 2x step (187 - 96) / 12 = 7 -> step 2 */
    CHECK(seq_track_step(&F_core.seq, 1) == 1u);
    fx_run((uint32_t)(0.5f * spp), 256);               /* 8.3: the window again: tick 7 -> step 1 */
    CHECK(seq_track_step(&F_core.seq, 1) == 0u && seq_track_step(&F_core.seq, 4) == 0u);
    /* a KIT's lanes follow their track's speed */
    fx_reset();
    fx_pat()->trk[0].speed = SPD_2;
    fx_trig(GROOVE_TRACKS + 0, 0, 100);
    fx_trig(GROOVE_TRACKS + 2, 3, 100);
    start();
    fx_run((uint32_t)(3.0f * spp), 256);
    CHECK(fx_count(ON, (int)GROOVE_TRACKS) == 1u && fx_count(ON, (int)GROOVE_TRACKS + 2) == 1u);
    CHECK_NEAR(on_at((int)GROOVE_TRACKS + 2, 0), at(1.5f), 1);
}

/* the pattern's end: the longest track in time; a queued pattern takes over there; a slower track's steps past the
 * end run on when nothing is queued and are held for a queued pattern */
static void pattern_end(void)
{
    uint32_t k;
    /* tracks of 16 steps at 2x (8 16ths) and one of 6 at 1/2x (12): the end is 12 */
    fx_reset();
    for (k = 0; k < GROOVE_TRACKS; k++)
        fx_pat()->trk[k].speed = SPD_2;
    fx_pat()->trk[1].speed = SPD_1_2;
    fx_pat()->trk[1].len = 6;
    fx_trig(1, 0, 100);
    pattern_step(fx_pat(), 1, 0)->micro = -12;         /* its step 1, a 16th early: 11.0 on every pass but the first */
    fx_trig(3, 0, 100);
    pattern_clear(F_core.slot[1]);                     /* pattern B: lane 2 on step 0 */
    F_core.slot[1]->mel[2][0].flags = SF_TRIG;
    CHECK(pattern_master_len(fx_pat()) == 12u);
    start();
    fx_run((uint32_t)(11.9f * spp), 256);
    CHECK(fx_count(ON, 1) == 2u && on_at(1, 0) == 0);  /* (the start: clamped; then pulled across the end) */
    CHECK_NEAR(on_at(1, 1), at(11.0f), 2);
    CHECK(fx_count(ON, 3) == 2u);                      /* (2x, 16 steps: again at 8) */
    seq_req_queue(&F_core.seq);                        /* too late for this end: its steps past it are out */
    fx_run((uint32_t)(2.0f * spp), 256);
    CHECK(seq_queued(&F_core.seq) && F_core.seq.cur == 0u && F_core.seq.ends == 1u);
    fx_run((uint32_t)(11.0f * spp), 256);              /* .. the next one: B from 24, and A's early step held */
    CHECK(!seq_queued(&F_core.seq) && F_core.seq.cur == 1u && fx_count(ON, 2) == 1u);
    CHECK_NEAR(on_at(2, 0), at(24.0f), 1);
    CHECK(fx_count(ON, 1) == 2u);                      /* (no third: it was the next pattern's time) */
    /* queued in time: the hand-over on the first end, exactly there */
    fx_reset();
    fx_pat()->trk[1].speed = SPD_1_2;
    fx_pat()->trk[1].len = 8;
    fx_trig(1, 0, 100);
    pattern_step(fx_pat(), 1, 0)->micro = -12;
    pattern_clear(F_core.slot[1]);
    F_core.slot[1]->mel[2][0].flags = SF_TRIG;
    F_core.slot[1]->trk[2].speed = SPD_1_4;
    F_core.slot[1]->mel[2][1].flags = SF_TRIG;         /* (B's slow track: its step 2 at 4 16ths) */
    start();
    fx_run((uint32_t)(3.0f * spp), 256);
    seq_req_queue(&F_core.seq);
    fx_run((uint32_t)(22.0f * spp), 256);
    CHECK(F_core.seq.cur == 1u && fx_count(ON, 1) == 1u && fx_count(ON, 2) == 2u);
    CHECK_NEAR(on_at(2, 0), at(16.0f), 1);
    CHECK_NEAR(on_at(2, 1), at(20.0f), 1);
    /* .. and taken back before the end: the pattern goes round, its held step played on the end's 16th */
    fx_reset();
    fx_pat()->trk[1].speed = SPD_1_2;
    fx_pat()->trk[1].len = 8;
    fx_trig(1, 0, 100);
    start();
    fx_run((uint32_t)(3.0f * spp), 256);
    seq_req_queue(&F_core.seq);
    fx_run((uint32_t)(12.4f * spp), 256);
    seq_req_unqueue(&F_core.seq);
    fx_run((uint32_t)(20.0f * spp), 256);
    CHECK(F_core.seq.cur == 0u && fx_count(ON, 1) == 3u);
    CHECK_NEAR(on_at(1, 1), at(16.0f), 1);
    CHECK_NEAR(on_at(1, 2), at(32.0f), 1);
    CHECK(F_core.seq.drops == 0u);
}

/* a SPEED changed while playing: the track is where it would be at the new speed, and every note gets its end */
static void change_playing(void)
{
    uint32_t k, on = 0, off = 0;
    fx_reset();
    for (k = 0; k < 64u; k++) {
        fx_trig(1, k, 100);
        fx_pat()->note[1][k][0] = (uint8_t)(30u + k);
        pattern_step(fx_pat(), 1, k)->len = 40;        /* 5 steps long: notes ring across the change */
    }
    fx_pat()->trk[1].len = 64;
    start();
    fx_run((uint32_t)(3.2f * spp), 256);
    CHECK(fx_count(ON, 1) == 4u && seq_track_step(&F_core.seq, 1) == 3u);
    core_set_speed(&F_core, 1, SPD_2);                 /* tick 77: its step 6 at 2x */
    CHECK(seq_track_step(&F_core.seq, 1) == 6u);
    fx_run((uint32_t)(1.2f * spp), 256);               /* to 4.4 */
    for (k = 0; k < F_nev; k++)                        /* at 4.0: its step 8 (note 38) */
        if (F_ev[k].e.type == ON && F_ev[k].t >= (uint32_t)at(3.99f) && F_ev[k].t <= (uint32_t)at(4.01f))
            CHECK(F_ev[k].e.note == 38u);
    CHECK(seq_track_step(&F_core.seq, 1) == 8u);
    core_set_speed(&F_core, 1, SPD_1_4);               /* tick 105: its step 1 at 1/4x; the next one, 2, at 8.0 */
    CHECK(seq_track_step(&F_core.seq, 1) == 1u);
    fx_run((uint32_t)(4.0f * spp), 256);
    for (k = 0; k < F_nev; k++)
        if (F_ev[k].e.type == ON && F_ev[k].t >= (uint32_t)at(7.9f))
            CHECK(F_ev[k].e.note == 32u && F_ev[k].t <= (uint32_t)at(8.01f));
    core_set_speed(&F_core, 1, SPD_1);
    fx_run((uint32_t)(40.0f * spp), 256);
    fx_play();                                         /* stop: what still rings ends */
    fx_run(512, 256);
    for (k = 0; k < F_nev; k++) {
        on += F_ev[k].e.type == ON;
        off += F_ev[k].e.type == OFF;
    }
    CHECK(on > 40u && on == off && F_core.seq.drops == 0u);
}

/* the click, the count-in and MUTE AT NEXT BAR follow the pattern's bar */
static void click_countin_bar(void)
{
    const fx_ev_t *e;
    uint32_t k;
    /* 3/4: a click every 4 steps, the bar's first (0, 12, 24) accented */
    fx_reset();
    pattern_set_sig(fx_pat(), 3, SIG_4);
    F_prj.rec.click = CK_ALWAYS;
    start();
    fx_run((uint32_t)(24.5f * spp), 256);
    CHECK(fx_count(EV_CLICK, -1) == 7u);
    for (k = 0; k < 7u; k++) {
        e = fx_nth(EV_CLICK, -1, k);
        CHECK_NEAR((int32_t)e->t, at(4.0f * (float)k), 1);
        CHECK(e->e.pid == (k % 3u == 0u));
    }
    /* 7/8: a click every 2 steps, accented every 14 */
    fx_reset();
    pattern_set_sig(fx_pat(), 7, SIG_8);
    F_prj.rec.click = CK_ALWAYS;
    start();
    fx_run((uint32_t)(28.5f * spp), 256);
    CHECK(fx_count(EV_CLICK, -1) == 15u);
    for (k = 0; k < 15u; k++) {
        e = fx_nth(EV_CLICK, -1, k);
        CHECK_NEAR((int32_t)e->t, at(2.0f * (float)k), 1);
        CHECK(e->e.pid == (k % 7u == 0u));
    }
    /* 5/16: every step, accented every 5 */
    fx_reset();
    pattern_set_sig(fx_pat(), 5, SIG_16);
    F_prj.rec.click = CK_ALWAYS;
    start();
    fx_run((uint32_t)(10.5f * spp), 256);
    CHECK(fx_count(EV_CLICK, -1) == 11u && fx_nth(EV_CLICK, -1, 5)->e.pid == 1u && fx_nth(EV_CLICK, -1, 6)->e.pid == 0u);
    /* the count-in: COUNT-IN bars of the pattern about to play. 3/4, a bar: 3 clicks over 12 steps, then step 0 */
    fx_reset();
    pattern_set_sig(fx_pat(), 3, SIG_4);
    core_set_rec(&F_core, 1);
    core_play(&F_core);
    CHECK(F_core.seq.tp.req_pre == 12u && core_count_beats(&F_core, &k) == 3u && k == 3u);
    fx_run((uint32_t)(0.5f * spp), GROOVE_BLOCK);
    CHECK(F_core.seq.counting && core_count_beat(&F_core) == 3u);
    fx_run((uint32_t)(11.0f * spp), GROOVE_BLOCK);
    CHECK(F_core.seq.counting && core_count_beat(&F_core) == 1u && fx_count(EV_CLICK, -1) == 3u
          && fx_count(EV_STEP, -1) == 0u);
    CHECK(fx_nth(EV_CLICK, -1, 0)->e.pid == 1u && fx_nth(EV_CLICK, -1, 1)->e.pid == 0u);
    fx_run((uint32_t)(1.0f * spp), GROOVE_BLOCK);
    CHECK(!F_core.seq.counting && fx_count(EV_STEP, -1) == 1u);
    CHECK_NEAR((int32_t)fx_nth(EV_STEP, -1, 0)->t, at(12.0f), 2);
    e = fx_nth(EV_CLICK, -1, 3);                        /* (recording: the click goes on from step 0, accented) */
    CHECK(e && e->e.pid == 1u);
    CHECK_NEAR((int32_t)e->t, at(12.0f), 2);
    /* 7/8, two bars: 14 clicks over 28 steps, accented on the 1st and the 8th */
    fx_reset();
    pattern_set_sig(fx_pat(), 7, SIG_8);
    F_prj.rec.count_in = CI_2BARS;
    core_set_rec(&F_core, 1);
    core_play(&F_core);
    CHECK(F_core.seq.tp.req_pre == 28u && core_count_beats(&F_core, &k) == 14u && k == 7u);
    fx_run((uint32_t)(0.5f * spp), GROOVE_BLOCK);
    CHECK(core_count_beat(&F_core) == 14u);
    fx_run((uint32_t)(27.0f * spp), GROOVE_BLOCK);
    CHECK(fx_count(EV_CLICK, -1) == 14u && fx_count(EV_STEP, -1) == 0u && core_count_beat(&F_core) == 1u);
    for (k = 0; k < 14u; k++) {
        e = fx_nth(EV_CLICK, -1, k);
        CHECK_NEAR((int32_t)e->t, at(2.0f * (float)k), 2);
        CHECK(e->e.pid == (k % 7u == 0u));
    }
    /* 16/4, two bars: 128 steps (the most) */
    fx_reset();
    pattern_set_sig(fx_pat(), 16, SIG_4);
    F_prj.rec.count_in = CI_2BARS;
    core_set_rec(&F_core, 1);
    core_play(&F_core);
    CHECK(F_core.seq.tp.req_pre == 128u);
    /* MUTE AT NEXT BAR in 3/4: tapped on step 5, it lands on step 12; in 7/8 on 14. A slower track's step that
     * starts on the bar is judged with the bar's mutes though it is processed before it */
    for (k = 0; k < 2u; k++) {
        uint32_t bar = k ? 14u : 12u, s, n1 = 0, n2 = 0, i;
        fx_reset();
        pattern_set_sig(fx_pat(), k ? 7u : 3u, k ? SIG_8 : SIG_4);
        CHECK(fx_pat()->trk[1].len == bar);
        fx_pat()->trk[2].speed = SPD_1_2;              /* (bar / 2 of its steps a bar) */
        fx_pat()->trk[2].len = (uint8_t)(bar / 2u);
        for (s = 0; s < bar; s++)
            fx_trig(1, s, 100);
        for (s = 0; s < bar / 2u; s++)
            fx_trig(2, s, 100);
        F_prj.perf.mute_tm = MT_BAR;
        start();
        fx_run((uint32_t)(5.3f * spp), 256);
        CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 0) == CORE_MT_QUEUED);
        CHECK(core_mute_tap(&F_core, SM_MUTE, 2, 0) == CORE_MT_QUEUED);
        fx_run((uint32_t)(((float)bar + 6.0f) * spp), 256);
        for (i = 0; i < F_nev; i++)
            if (F_ev[i].e.type == ON) {
                n1 += F_ev[i].e.lane == 1u;
                n2 += F_ev[i].e.lane == 2u;
                CHECK(F_ev[i].t < (uint32_t)at((float)bar - 0.5f));
            }
        CHECK(n1 == bar && n2 == bar / 2u && F_core.seq.shown[SM_MUTE] == 6u);
    }
}

/* live record on a 1/2x track: a note lands on the track's own step, its micro and length in that step's units,
 * QUANT on the track's own grid; an empty pattern takes the signature of the one it is picked from; CLEAR PATTERN
 * keeps the signature and the speeds */
static void record_and_pick(void)
{
    pattern_t *p;
    int32_t m;
    fx_reset();
    p = fx_pat();
    p->trk[2].speed = SPD_1_2;
    F_prj.quant = QG_OFF;
    core_set_rec(&F_core, 1);
    F_prj.rec.count_in = CI_OFF;
    core_play(&F_core);
    spp = fx_spp();
    fx_run((uint32_t)(4.5f * spp), GROOVE_BLOCK);      /* tick 108: its step 3 (96..143), a quarter of it gone */
    CHECK(core_rec_step(&F_core, 2) == 2 && core_record(&F_core, 2, 0, 62, 100) == 2);
    m = p->mel[2][2].micro;
    CHECK((p->mel[2][2].flags & SF_TRIG) && p->note[2][2][0] == 62u && m >= 5 && m <= 7);
    core_record_len(&F_core, 2, 2, (uint32_t)(2.0f * spp));   /* held two 16ths: one of its steps */
    CHECK(p->mel[2][2].len == STEP_LEN_UNIT);
    fx_run((uint32_t)(3.0f * spp), GROOVE_BLOCK);      /* 7.5: tick 180: its step 4 (144..191), 3/4 gone: the next, early */
    CHECK(core_record(&F_core, 2, 0, 64, 100) == 4);
    m = p->mel[2][4].micro;
    CHECK(m >= -7 && m <= -5);
    F_prj.quant = QG_16;                               /* (the track's own steps: 9.0 is tick 216, step 5 + 12 / 24:
                                                        * a tie goes to the earlier point) */
    fx_run((uint32_t)(1.3f * spp), GROOVE_BLOCK);      /* 8.8: tick 211: step 5 less a little */
    CHECK(core_record(&F_core, 2, 0, 65, 100) == 4 || p->mel[2][5].micro == 0);
    fx_run((uint32_t)(1.6f * spp), GROOVE_BLOCK);      /* 10.4: tick 250: step 6 (240) a little gone: onto it */
    CHECK(core_record(&F_core, 2, 0, 67, 100) == 5 && p->mel[2][5].micro == 0 && p->note[2][5][0] == 67u);
    core_play(&F_core);
    fx_run(GROOVE_BLOCK, GROOVE_BLOCK);
    /* a count-in's last half step of the TRACK's: a note a 16th before step 0 is early for it at 1/2x */
    fx_reset();
    p = fx_pat();
    p->trk[2].speed = SPD_1_2;
    F_prj.quant = QG_OFF;
    core_set_rec(&F_core, 1);
    core_play(&F_core);
    fx_run((uint32_t)(15.25f * spp), GROOVE_BLOCK);    /* 0.75 of a 16th before: 3/8 of its step */
    CHECK(F_core.seq.counting && core_record(&F_core, 2, 0, 60, 100) == 0);
    m = p->mel[2][0].micro;
    CHECK(m >= -10 && m <= -8);
    CHECK(core_record(&F_core, 3, 0, 60, 100) == -1);  /* (a 1x track: more than half a step before: not recorded) */
    core_play(&F_core);
    fx_run(GROOVE_BLOCK, GROOVE_BLOCK);

    /* the signature of an empty pattern: the one it was picked from */
    fx_reset();
    p = fx_pat();
    fx_trig(1, 0, 100);
    pattern_set_sig(p, 7, SIG_8);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && pattern_bar(fx_pat()) == 14u && fx_pat()->trk[0].len == 16u);
    CHECK(F_prj.bank_len[0] > 0u);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && pattern_bar(fx_pat()) == 14u && F_prj.bank_len[1] == 0u);
    pattern_set_sig(fx_pat(), 3, SIG_4);               /* (the empty one was never written: it follows again) */
    CHECK(core_pick_pattern(&F_core, 1) == 0 && pattern_bar(fx_pat()) == 12u);
    fx_trig(1, 2, 100);                                /* written now: 3/4 is its own */
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.bank_len[1] > 0u);
    pattern_set_sig(fx_pat(), 5, SIG_4);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && pattern_bar(fx_pat()) == 12u && pattern_beats(fx_pat()) == 3u);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && pattern_bar(fx_pat()) == 20u);
    /* .. queued while playing too (the spare slot's) */
    fx_play();
    fx_run(2000, 256);
    CHECK(core_pick_pattern(&F_core, 5) == 1 && pattern_bar(F_core.slot[(F_core.seq.cur ^ 1u) & 1u]) == 20u);
    CHECK(core_pick_pattern(&F_core, 1) == 1 && pattern_bar(F_core.slot[(F_core.seq.cur ^ 1u) & 1u]) == 12u);
    fx_play();
    fx_run(512, 256);
    core_poll(&F_core);
    /* CLEAR PATTERN keeps the signature, the speeds and the lengths; UNDO after a new signature: the old lengths */
    fx_reset();
    p = fx_pat();
    fx_trig(1, 0, 100);
    p->trk[1].len = 32, p->trk[2].speed = SPD_3_2;
    pattern_set_sig(p, 3, SIG_4);
    core_clear_pattern(&F_core);
    CHECK(pattern_bar(p) == 12u && p->trk[1].len == 24u && p->trk[2].speed == SPD_3_2 && !(p->mel[1][0].flags & SF_TRIG));
    core_undo_mark(&F_core);
    core_set_sig(&F_core, 4, SIG_4);
    CHECK(pattern_bar(p) == 16u && p->trk[1].len == 32u && p->trk[0].len == 16u);
    CHECK(core_undo(&F_core) == 0 && pattern_bar(p) == 12u && p->trk[1].len == 24u && p->trk[0].len == 12u);
}

void test_speed(void)
{
    helpers();
    step_timing();
    lengths_micro_ratchets();
    polymeter_reset();
    pattern_end();
    change_playing();
    click_countin_bar();
    record_and_pick();
}
