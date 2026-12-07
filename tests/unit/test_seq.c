/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "fixture.h"

#define ON EV_NOTE_ON
#define OFF EV_NOTE_OFF

static float spp;

static void start(void)
{
    fx_play();
    spp = transport_samples_per_step(120.0f);
}

/* the frame of note-on n on a lane, -1 none */
static int32_t on_at(int lane, uint32_t n)
{
    const fx_ev_t *e = fx_nth(ON, lane, n);
    return e ? (int32_t)e->t : -1;
}

static void swing_micro(void)
{
    fx_reset();
    F_prj.clock_out = 0;
    F_prj.swing = 60;
    fx_trig(1, 0, 100);
    fx_trig(1, 1, 100);
    fx_trig(1, 2, 100);
    fx_trig(1, 3, 100);
    pattern_step(fx_pat(), 1, 2)->micro = 6;           /* +6/24: a quarter step late */
    pattern_step(fx_pat(), 1, 3)->micro = -12;         /* half a step early (and swung) */
    start();
    fx_run(4u * 5515u, 256);
    CHECK(on_at(1, 0) == 0);
    CHECK_NEAR(on_at(1, 1), (int32_t)(spp * 1.2f), 1);   /* swing 60 %: the off-beat 16th 0.2 step late */
    CHECK_NEAR(on_at(1, 2), (int32_t)(spp * 2.25f), 1);
    CHECK_NEAR(on_at(1, 3), (int32_t)(spp * (3.0f + 0.2f - 0.5f)), 1);
    /* the track's own swing wins over the global */
    fx_reset();
    F_prj.swing = 60;
    fx_pat()->trk[2].swing = 75;
    fx_trig(2, 1, 100);
    fx_trig(3, 1, 100);
    start();
    fx_run(3u * 5515u, 100);                           /* (any block size: the same frames) */
    CHECK_NEAR(on_at(2, 0), (int32_t)(spp * 1.5f), 1);
    CHECK_NEAR(on_at(3, 0), (int32_t)(spp * 1.2f), 1);
    /* early micro on step 0 can't go before the start: it clamps to frame 0 */
    fx_reset();
    fx_trig(1, 0, 100);
    pattern_step(fx_pat(), 1, 0)->micro = -12;
    start();
    fx_run(1000, 256);
    CHECK(on_at(1, 0) == 0);
}

static void lengths_polymeter(void)
{
    uint32_t i;
    fx_reset();
    fx_pat()->trk[1].len = 3;
    fx_pat()->trk[2].len = 5;
    fx_trig(1, 0, 100);
    fx_trig(2, 0, 100);
    fx_trig(2, 4, 100);
    start();
    fx_run((uint32_t)(15.5f * spp), 256);
    CHECK(fx_count(ON, 1) == 6u && fx_count(ON, 2) == 7u);   /* steps 0-15: 0 3 6 9 12 15; 0 4 5 9 10 14 15 */
    for (i = 0; i < 6u; i++)
        CHECK_NEAR(on_at(1, i), (int32_t)(spp * 3.0f * (float)i), 1);
    CHECK_NEAR(on_at(2, 1), (int32_t)(spp * 4.0f), 1);
    CHECK_NEAR(on_at(2, 2), (int32_t)(spp * 5.0f), 1);
    /* note length: half a step, its note-off there */
    {
        const fx_ev_t *a = fx_nth(ON, 1, 0), *b = fx_nth(OFF, 1, 0);
        CHECK(a && b && b->e.note == a->e.note);
        CHECK_NEAR((int32_t)(b->t - a->t), (int32_t)(spp * 6.0f / 8.0f), 1);   /* STEP_LEN_DEFAULT = 6/8 */
    }
}

/* the steps (0..63, pattern steps from the start) lane plays a trig on, as a bit set, over n pattern steps */
static uint64_t steps_heard(int lane, uint32_t n)
{
    uint64_t m = 0;
    uint32_t i;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == ON && (int)F_ev[i].e.lane == lane) {
            uint32_t st = (uint32_t)((float)F_ev[i].t / spp + 0.5f);
            if (st < n && st < 64u)
                m |= 1ull << st;
        }
    return m;
}

/* RESET (0.3.2): a track starts over at its step 1 every RESET pattern steps, whatever its length; the others free */
static void reset_polymeter(void)
{
    uint64_t want = 0;
    uint32_t i;
    fx_reset();
    fx_pat()->trk[1].len = 3;                          /* LEN 3, RESET 16: 1 2 3 1 2 3 .. 1 2 3 1 | 1 2 3 */
    fx_pat()->trk[1].reset = 16;
    fx_trig(1, 0, 100);
    fx_pat()->trk[2].len = 3;                          /* LEN 3, RESET OFF: free (0 3 6 .. 15 18 21 ..) */
    fx_trig(2, 0, 100);
    fx_pat()->trk[3].len = 16;                         /* LEN 16, RESET 6: steps 1-6 over and over */
    fx_pat()->trk[3].reset = 6;
    fx_trig(3, 5, 100);
    fx_trig(3, 6, 100);                                /* (step 7: never reached) */
    start();
    fx_run((uint32_t)(31.5f * spp), 256);
    for (i = 0; i < 32u; i++)
        if (i % 16u % 3u == 0u)
            want |= 1ull << i;
    CHECK(steps_heard(1, 32) == want);                 /* 0 3 6 9 12 15 16 19 .. 31 */
    CHECK(steps_heard(2, 32) == 0x49249249ull);        /* 0 3 6 .. 30 */
    CHECK(steps_heard(3, 32) == ((1ull << 5) | (1ull << 11) | (1ull << 17) | (1ull << 23) | (1ull << 29)));
    /* a KIT's lanes follow their track's RESET (track 1, the KIT on slot 0) */
    fx_reset();
    fx_pat()->trk[0].len = 4;
    fx_pat()->trk[0].reset = 6;
    fx_trig(GROOVE_TRACKS + 0, 0, 100);
    fx_trig(GROOVE_TRACKS + 2, 3, 100);
    start();
    fx_run((uint32_t)(11.5f * spp), 256);
    CHECK(steps_heard(GROOVE_TRACKS + 0, 12) == ((1ull << 0) | (1ull << 4) | (1ull << 6) | (1ull << 10)));
    CHECK(steps_heard(GROOVE_TRACKS + 2, 12) == ((1ull << 3) | (1ull << 9)));
    /* the playhead the screen shows: the same place */
    CHECK(F_core.seq.now_pstep == 11u && seq_track_step(&F_core.seq, 0) == 1u);
    /* conditions count passes: each start at step 1 (the length's or the reset's) is a new one. LEN 3, RESET 8:
     * passes 0 1 2 | 3 4 5 | ..: step 1 at 1:2 plays on pattern steps 0 6 | 11 | 16 22 .. (passes 0 2 4 6 ..) */
    fx_reset();
    fx_pat()->trk[1].len = 3;
    fx_pat()->trk[1].reset = 8;
    fx_trig(1, 0, 100);
    pattern_step(fx_pat(), 1, 0)->cond = (uint8_t)cond_ab(1, 2);
    fx_trig(2, 0, 100);                                /* (FIRST: once, at the very start) */
    fx_pat()->trk[2].len = 3;
    fx_pat()->trk[2].reset = 8;
    pattern_step(fx_pat(), 2, 0)->cond = COND_FIRST;
    start();
    fx_run((uint32_t)(23.5f * spp), 256);
    CHECK(steps_heard(1, 24) == ((1ull << 0) | (1ull << 6) | (1ull << 11) | (1ull << 16) | (1ull << 22)));
    CHECK(steps_heard(2, 24) == 1ull);
    /* a queued pattern takes over at the end (16): the count starts again there with it */
    fx_reset();
    fx_pat()->trk[4].len = 16;
    pattern_clear(F_core.slot[1]);
    F_core.slot[1]->trk[1].len = 5;
    F_core.slot[1]->trk[1].reset = 7;
    F_core.slot[1]->mel[1][0].flags = SF_TRIG;
    F_core.slot[1]->mel[1][0].vel = 100;
    start();
    fx_run((uint32_t)(3.5f * spp), 256);
    seq_req_queue(&F_core.seq);
    fx_run((uint32_t)(28.0f * spp), 256);
    CHECK(F_core.seq.cur == 1u);
    CHECK(steps_heard(1, 32) == ((1ull << 16) | (1ull << 21) | (1ull << 23) | (1ull << 28) | (1ull << 30)));
}

static uint32_t loops_with(uint32_t cond, uint32_t fill)
{
    fx_reset();
    fx_pat()->trk[1].len = 2;
    fx_trig(1, 0, 100);
    pattern_step(fx_pat(), 1, 0)->cond = (uint8_t)cond;
    F_core.seq.fill = (uint8_t)fill;
    start();
    fx_run((uint32_t)(15.5f * spp), 256);              /* 8 loops of the 2-step track */
    return fx_count(ON, 1);
}

static void conditions(void)
{
    uint32_t i, a, b;
    CHECK(loops_with(COND_NONE, 0) == 8u);
    CHECK(loops_with(cond_ab(1, 2), 0) == 4u && on_at(1, 1) > 0);
    CHECK(loops_with(cond_ab(2, 4), 0) == 2u);
    CHECK_NEAR(on_at(1, 0), (int32_t)(spp * 2.0f), 1);   /* loop 1 (the second) of every 4 */
    CHECK(loops_with(cond_ab(3, 3), 0) == 2u);         /* loops 2 and 5 */
    CHECK(loops_with(COND_FIRST, 0) == 1u && on_at(1, 0) == 0);
    CHECK(loops_with(COND_NFIRST, 0) == 7u);
    CHECK(loops_with(COND_FILL, 0) == 0u && loops_with(COND_FILL, 1) == 8u);
    CHECK(loops_with(COND_NFILL, 0) == 8u && loops_with(COND_NFILL, 1) == 0u);
    /* PRE / NOT PRE follow the last judged step of the lane: step 0 at 50 %, step 1 PRE, step 2 NOT PRE */
    fx_reset();
    fx_pat()->trk[1].len = 3;
    for (i = 0; i < 3u; i++)
        fx_trig(1, i, 100);
    pattern_step(fx_pat(), 1, 0)->prob = 50;
    pattern_step(fx_pat(), 1, 1)->cond = COND_PRE;
    pattern_step(fx_pat(), 1, 2)->cond = COND_NPRE;
    start();
    fx_run((uint32_t)(3.0f * 64.0f * spp), 256);
    a = b = 0;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == ON && F_ev[i].e.lane == 1u) {
            uint32_t st = (uint32_t)((float)F_ev[i].t / spp + 0.5f) % 3u;
            a += st == 0u;
            b += st == 1u;
        }
    CHECK(a > 16u && a < 48u);                         /* about half of 64 */
    CHECK(b == a);                                     /* PRE: exactly when step 0 played */
    CHECK(fx_count(ON, 1) == 64u + a);                 /* NOT PRE: exactly when it did not */
}

static void probability(void)
{
    uint32_t first[64], n1, i, same = 1;
    fx_reset();
    fx_pat()->trk[1].len = 1;
    fx_trig(1, 0, 100);
    pattern_step(fx_pat(), 1, 0)->prob = 30;
    start();
    fx_run((uint32_t)(64.0f * spp), 256);
    n1 = fx_count(ON, 1);
    for (i = 0; i < n1 && i < 64u; i++)
        first[i] = fx_nth(ON, 1, i)->t;
    CHECK(n1 > 8u && n1 < 30u);
    /* stop and start again: the dice are seeded at every start, so the run repeats exactly */
    fx_play();
    fx_run(256, 256);
    F_nev = 0;
    fx_play();
    {
        uint32_t t0 = fx_now();
        fx_run((uint32_t)(64.0f * spp), 256);
        CHECK(fx_count(ON, 1) == n1);
        for (i = 0; i < n1 && i < 64u; i++)
            same &= fx_nth(ON, 1, i)->t - t0 - first[i] <= 1u || first[i] - (fx_nth(ON, 1, i)->t - t0) <= 1u;
        CHECK(same);
    }
    /* 0 % never, 100 % always */
    pattern_step(fx_pat(), 1, 0)->prob = 0;
    fx_run((uint32_t)spp, 256);                        /* (a step already looked ahead at keeps its dice) */
    F_nev = 0;
    fx_run((uint32_t)(8.0f * spp), 256);
    CHECK(fx_count(ON, 1) == 0u);
}

static void ratchets_chords_arps(void)
{
    step_t *s;
    uint8_t *nt;
    uint32_t i;
    /* ratchet x4, ramp -50 %: four hits a quarter step apart, 100 -> 50 */
    fx_reset();
    fx_trig(1, 0, 100);
    s = pattern_step(fx_pat(), 1, 0);
    step_set_ratchet(s, 4);
    s->ramp = -50;
    start();
    fx_run((uint32_t)(0.99f * spp), 256);
    CHECK(fx_count(ON, 1) == 4u && fx_count(OFF, 1) == 4u);
    for (i = 0; i < 4u; i++)
        CHECK_NEAR(on_at(1, i), (int32_t)(spp * 0.25f * (float)i), 1);
    CHECK(fx_nth(ON, 1, 0)->e.vel == 100 && fx_nth(ON, 1, 1)->e.vel == 84);
    CHECK(fx_nth(ON, 1, 2)->e.vel == 67 && fx_nth(ON, 1, 3)->e.vel == 50);
    CHECK(fx_nth(OFF, 1, 0)->t < (uint32_t)on_at(1, 1));   /* each hit ends before the next */
    /* x8, no ramp */
    fx_reset();
    fx_trig(1, 0, 90);
    step_set_ratchet(pattern_step(fx_pat(), 1, 0), 8);
    start();
    fx_run((uint32_t)(0.95f * spp), 256);
    CHECK(fx_count(ON, 1) == 8u && fx_nth(ON, 1, 7)->e.vel == 90);
    /* a chord: three notes on the same frame */
    fx_reset();
    fx_trig(2, 0, 100);
    nt = pattern_notes(fx_pat(), 2, 0);
    nt[0] = 60, nt[1] = 64, nt[2] = 67;
    start();
    fx_run(1000, 256);
    CHECK(fx_count(ON, 2) == 3u && on_at(2, 2) == 0);
    CHECK(fx_nth(ON, 2, 0)->e.note == 60 && fx_nth(ON, 2, 1)->e.note == 64 && fx_nth(ON, 2, 2)->e.note == 67);
    /* arp UP x4 over one step: 60 64 67 60 a quarter step apart (entered out of order: sorted) */
    fx_reset();
    fx_trig(2, 0, 100);
    s = pattern_step(fx_pat(), 2, 0);
    s->len = 8;
    s->arp = ARP_MAKE(ARP_UP, 3);
    nt = pattern_notes(fx_pat(), 2, 0);
    nt[0] = 67, nt[1] = 60, nt[2] = 64;
    start();
    fx_run((uint32_t)(0.95f * spp), 256);
    CHECK(fx_count(ON, 2) == 4u);
    CHECK(fx_nth(ON, 2, 0)->e.note == 60 && fx_nth(ON, 2, 1)->e.note == 64 && fx_nth(ON, 2, 2)->e.note == 67
          && fx_nth(ON, 2, 3)->e.note == 60);
    CHECK_NEAR(on_at(2, 3), (int32_t)(spp * 0.75f), 1);
    /* DOWN, ORDER, UPDOWN over two steps at x4 */
    s->arp = ARP_MAKE(ARP_DOWN, 3);
    fx_reset();
    fx_trig(2, 0, 100);
    s = pattern_step(fx_pat(), 2, 0);
    s->len = 16;
    s->arp = ARP_MAKE(ARP_UPDOWN, 3);
    nt = pattern_notes(fx_pat(), 2, 0);
    nt[0] = 60, nt[1] = 64, nt[2] = 67;
    start();
    fx_run((uint32_t)(1.95f * spp), 256);
    CHECK(fx_count(ON, 2) == 8u);
    {
        static const uint8_t UD[8] = {60, 64, 67, 64, 60, 64, 67, 64};
        for (i = 0; i < 8u; i++)
            CHECK(fx_nth(ON, 2, i)->e.note == UD[i]);
    }
    fx_reset();
    fx_trig(2, 0, 100);
    s = pattern_step(fx_pat(), 2, 0);
    s->len = 8;
    s->arp = ARP_MAKE(ARP_ORDER, 1);                   /* x2 */
    nt = pattern_notes(fx_pat(), 2, 0);
    nt[0] = 67, nt[1] = 60;
    start();
    fx_run((uint32_t)(0.95f * spp), 256);
    CHECK(fx_count(ON, 2) == 2u && fx_nth(ON, 2, 0)->e.note == 67 && fx_nth(ON, 2, 1)->e.note == 60);
}

static void locks(void)
{
    const fx_ev_t *lk, *on;
    uint32_t i;
    fx_reset();
    fx_trig(2, 0, 100);
    fx_trig(2, 2, 100);
    fx_trig(2, 3, 100);
    pattern_lock_set(fx_pat(), 2, 2, PID_VOL, 30);
    pattern_lock_set(fx_pat(), 2, 2, PID_ENGINE, -5);
    start();
    fx_run((uint32_t)(2.5f * spp), 256);
    CHECK(seq_value(&F_core.seq, 2, 2, PID_VOL) == 30 && seq_value(&F_core.seq, 2, 2, PID_ENGINE) == -5);
    CHECK(seq_value(&F_core.seq, 3, 3, PID_VOL) == 100);   /* other lanes: the base */
    lk = fx_nth(EV_LOCK, 2, 0);
    on = fx_nth(ON, 2, 1);
    CHECK(lk && on && lk->t == on->t && lk < on);      /* the lock lands on its trig, just before the note */
    fx_run(spp > 0.0f ? (uint32_t)(1.0f * spp) : 1u, 256);
    CHECK(seq_value(&F_core.seq, 2, 2, PID_VOL) == 100);   /* step 3: a trig without locks: back to the base */
    /* a kit sound's lock */
    fx_reset();
    fx_trig(GROOVE_TRACKS + 3, 0, 100);
    pattern_lock_set(fx_pat(), GROOVE_TRACKS + 3, 0, KP_LEVEL, 12);
    start();
    fx_run(300, 256);
    CHECK(seq_value(&F_core.seq, 0, GROOVE_TRACKS + 3, KP_LEVEL) == 12);
    CHECK(seq_value(&F_core.seq, 0, GROOVE_TRACKS + 4, KP_LEVEL) == 100);
    for (i = 0; i < F_nev; i++)
        CHECK(F_ev[i].e.type != EV_LOCK || F_ev[i].e.lane == GROOVE_TRACKS + 3);
}

static void kit_lanes(void)
{
    uint32_t i;
    fx_reset();
    fx_trig(GROOVE_TRACKS + 0, 0, 120);                /* kick */
    fx_trig(GROOVE_TRACKS + 1, 4, 100);                /* snare */
    for (i = 0; i < 16u; i += 2u)
        fx_trig(GROOVE_TRACKS + 3, i, 80);             /* hats */
    fx_pat()->kit[0][3][6].prob = 0;                   /* each lane has its own step options */
    start();
    fx_run((uint32_t)(15.5f * spp), 256);
    CHECK(fx_count(ON, GROOVE_TRACKS + 0) == 1u && fx_count(ON, GROOVE_TRACKS + 1) == 1u);
    CHECK(fx_count(ON, GROOVE_TRACKS + 3) == 7u);
    CHECK(fx_nth(ON, GROOVE_TRACKS + 1, 0)->e.note == 1u && fx_nth(ON, GROOVE_TRACKS + 1, 0)->e.track == 0u);
    CHECK_NEAR(on_at(GROOVE_TRACKS + 1, 0), (int32_t)(4.0f * spp), 1);
    CHECK(fx_count(ON, 0) == 0u);                      /* the kit track's melodic lane is not played */
    /* a second kit on track 5: its own 11 lanes */
    fx_reset();
    project_set_engine(&F_prj, 5, ENG_KIT);
    fx_trig(GROOVE_TRACKS + 11 + 2, 1, 100);
    start();
    fx_run((uint32_t)(2.0f * spp), 256);
    CHECK(fx_count(ON, GROOVE_TRACKS + 13) == 1u && fx_nth(ON, GROOVE_TRACKS + 13, 0)->e.track == 5u);
}

static void chaining(void)
{
    fx_reset();
    fx_trig(1, 0, 100);                                /* pattern A: lane 1 on step 0 */
    pattern_clear(F_core.slot[1]);                     /* pattern B in the spare slot: lane 2 on step 0 */
    F_core.slot[1]->mel[2][0].flags = SF_TRIG;
    F_core.slot[1]->mel[2][0].vel = 100;
    fx_pat()->trk[4].len = 12;                         /* the master length: the longest track (16) */
    start();
    fx_run((uint32_t)(3.5f * spp), 256);
    seq_req_queue(&F_core.seq);
    CHECK(seq_queued(&F_core.seq));
    fx_run((uint32_t)(14.0f * spp), 256);
    CHECK(!seq_queued(&F_core.seq) && F_core.seq.cur == 1u);
    CHECK(fx_count(ON, 1) == 1u && fx_count(ON, 2) == 1u);
    CHECK_NEAR(on_at(2, 0), (int32_t)(16.0f * spp), 1); /* B starts at the end of A */
    CHECK(F_core.seq.now_pstep == 1u || F_core.seq.now_pstep == 0u);
    /* unqueue before the end: no takeover */
    fx_reset();
    start();
    fx_run(1000, 256);
    seq_req_queue(&F_core.seq);
    seq_req_unqueue(&F_core.seq);
    fx_run((uint32_t)(17.0f * spp), 256);
    CHECK(F_core.seq.cur == 0u);
}

static void mutes_solo(void)
{
    fx_reset();
    fx_trig(1, 0, 100);
    fx_trig(2, 0, 100);
    fx_trig(3, 0, 100);
    core_toggle_mute(&F_core, 1);
    start();
    fx_run(1000, 256);
    CHECK(fx_count(ON, 1) == 0u && fx_count(ON, 2) == 1u && fx_count(ON, 3) == 1u);
    fx_reset();
    fx_trig(1, 0, 100);
    fx_trig(2, 0, 100);
    core_toggle_solo(&F_core, 2);
    start();
    fx_run(1000, 256);
    CHECK(fx_count(ON, 1) == 0u && fx_count(ON, 2) == 1u);
}

static void clock_in_out(void)
{
    uint32_t i, iv = 900, f = 0, next_clk = 0, clocks = 0;
    /* out: start, then 6 clocks a step on INT */
    fx_reset();
    start();
    fx_run((uint32_t)(2.0f * spp) - 10u, 256);
    CHECK(fx_count(EV_START, -1) == 1u && fx_nth(EV_START, -1, 0)->t == 0u);
    CHECK(fx_count(EV_CLOCK, -1) == 12u);
    CHECK_NEAR((int32_t)fx_nth(EV_CLOCK, -1, 1)->t, (int32_t)(spp / 6.0f), 1);
    fx_play();
    fx_run(256, 256);
    CHECK(fx_count(EV_STOP, -1) == 1u);
    /* in: EXT follows the clock: a step every 6, the tempo measured (900 frames a clock: 122.5 BPM) */
    fx_reset();
    F_prj.clock = CLOCK_EXT;
    fx_trig(1, 0, 100);
    fx_trig(1, 1, 100);
    fx_trig(1, 4, 100);
    fx_play();                                         /* PLAY waits for the clock: nothing yet */
    fx_run(2000, 128);
    CHECK(!F_core.seq.tp.playing && fx_count(ON, 1) == 0u);
    seq_midi_rt(&F_core.seq, 0xFA, 0);
    f = fx_now();
    next_clk = f;
    while (clocks < 6u * 6u) {                         /* 6 steps of clock, 128-frame blocks */
        while (next_clk < fx_now() + 128u && clocks < 36u) {
            seq_midi_rt(&F_core.seq, 0xF8, next_clk - fx_now());
            next_clk += iv;
            clocks++;
        }
        fx_run(128, 128);
    }
    CHECK(fx_count(ON, 1) == 3u);
    CHECK_NEAR((int32_t)(fx_nth(ON, 1, 0)->t - f), 0, 1);
    CHECK_NEAR((int32_t)(fx_nth(ON, 1, 1)->t - f), (int32_t)(6u * iv), 130);
    CHECK_NEAR((int32_t)(fx_nth(ON, 1, 2)->t - f), (int32_t)(24u * iv), 130);
    CHECK_NEAR(F_core.seq.ext_bpm, GROOVE_SR * 2.5f / 900.0f, 0.5f);
    CHECK(fx_count(EV_CLOCK, -1) == 0u);               /* no clock out while following */
    /* the clock stops: the steps stop (one lookahead at most) */
    i = F_core.seq.gnext;
    fx_run(20000, 128);
    CHECK(F_core.seq.gnext <= i + 1u);
    seq_midi_rt(&F_core.seq, 0xFC, 0);
    CHECK(!F_core.seq.tp.playing);
}

static void live_note_events(void)
{
    fx_reset();
    seq_live(&F_core.seq, 3, 3, 62, 90);
    fx_run(256, 256);
    CHECK(fx_count(ON, 3) == 1u && fx_nth(ON, 3, 0)->e.note == 62 && fx_nth(ON, 3, 0)->e.vel == 90);
    seq_live(&F_core.seq, 3, 3, 62, 0);
    fx_run(256, 256);
    CHECK(fx_count(OFF, 3) == 1u && fx_nth(OFF, 3, 0)->t == 256u);
    /* stop: sounding notes get their note-offs at once */
    fx_reset();
    fx_trig(1, 0, 100);
    pattern_step(fx_pat(), 1, 0)->len = 64;            /* 8 steps long */
    start();
    fx_run(1000, 256);
    CHECK(fx_count(OFF, 1) == 0u);
    fx_play();
    fx_run(256, 256);
    CHECK(fx_count(OFF, 1) == 1u && fx_nth(OFF, 1, 0)->t == 1000u);
    CHECK(F_core.seq.drops == 0u);
}

/* STRUM (0.4.2, docs/DESIGN.md § Strum; seq.c fire and the live drain): the track's TIME MODE SHAPE HUMAN TAPER give
 * each note of a chord its own start and level */
#define ST_T60 2647                   /* TIME 30: 60 ms in frames */
static const uint8_t ST_CH[4] = {60, 48, 64, 55};   /* (as entered: not by pitch) */
static const uint8_t ST_UP[4] = {48, 55, 60, 64};

static void strum_set(int32_t time, int32_t mode, int32_t shape, int32_t human, int32_t taper)
{
    int16_t *p = F_prj.trk[2].p;
    p[PID_STRUM + ST_TIME] = (int16_t)time, p[PID_STRUM + ST_MODE] = (int16_t)mode;
    p[PID_STRUM + ST_SHAPE] = (int16_t)shape, p[PID_STRUM + ST_HUMAN] = (int16_t)human;
    p[PID_STRUM + ST_TAPER] = (int16_t)taper;
}

static step_t *strum_chord(uint32_t step)
{
    uint8_t *nt = pattern_notes(fx_pat(), 2, step);
    uint32_t i;
    fx_trig(2, step, 100);
    for (i = 0; i < 4u; i++)
        nt[i] = ST_CH[i];
    return pattern_step(fx_pat(), 2, step);
}

/* the k-th event of a type for a note on lane 2: its frame, -1 none; *vel its velocity */
static int32_t note_at(uint32_t type, uint32_t note, uint32_t k, uint32_t *vel)
{
    uint32_t i;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == type && F_ev[i].e.lane == 2 && F_ev[i].e.note == note && !k--) {
            if (vel)
                *vel = F_ev[i].e.vel;
            return (int32_t)F_ev[i].t;
        }
    return -1;
}

static void strum_events(void)
{
    uint32_t i, k, v;
    int32_t a[4], b[4];
    step_t *s;
    /* UP: low note first whatever order the chord was entered in, a third of TIME a note; DOWN: high first */
    for (k = 0; k < 2u; k++) {
        fx_reset();
        strum_set(30, k ? STM_DOWN : STM_UP, 0, 0, 0);
        strum_chord(0);
        start();
        fx_run((uint32_t)(0.95f * spp), 256);
        CHECK(fx_count(ON, 2) == 4u && fx_count(OFF, 2) == 4u);
        for (i = 0; i < 4u; i++) {
            CHECK_NEAR(note_at(ON, ST_UP[k ? 3u - i : i], 0, &v), (int32_t)i * ST_T60 / 3, 2);
            CHECK(v == 100u);
        }
    }
    /* TIME 0, HUMAN 0, TAPER 0: together, whatever MODE and SHAPE say (what every older project holds) */
    fx_reset();
    strum_set(0, STM_DOWN, 80, 0, 0);
    strum_chord(0);
    start();
    fx_run(1000, 256);
    CHECK(fx_count(ON, 2) == 4u && on_at(2, 3) == 0 && fx_nth(ON, 2, 0)->e.note == 60);
    /* ALT: a chord each way in turn, from low first at every start */
    for (k = 0; k < 2u; k++) {
        if (!k) {
            fx_reset();
            strum_set(30, STM_ALT, 0, 0, 0);
            strum_chord(0);
            strum_chord(2);
            strum_chord(4);
        } else {                      /* (stopped and started again: the same) */
            fx_play();
            fx_run(256, 256);
            F_nev = 0;
        }
        start();
        fx_run((uint32_t)(5.9f * spp), 256);
        CHECK(fx_count(ON, 2) == 12u);
        for (i = 0; i < 3u; i++) {
            int32_t lo = note_at(ON, 48, i, 0), hi = note_at(ON, 64, i, 0), t0 = F_ev[0].t + (int32_t)(spp * 2.0f * (float)i);
            CHECK_NEAR(i == 1u ? hi : lo, t0, 2);
            CHECK_NEAR(i == 1u ? lo : hi, t0 + ST_T60, 2);
        }
    }
    /* RANDOM: every note has one of the four places, each place once; a new order the next chord; and the run
     * repeats (the project's dice) */
    for (k = 0; k < 2u; k++) {
        uint32_t seen[2] = {0, 0}, same = 0, j;
        fx_reset();
        strum_set(30, STM_RANDOM, 0, 0, 0);
        for (i = 0; i < 8u; i++)
            strum_chord(i * 2u);
        start();
        fx_run((uint32_t)(15.9f * spp), 256);
        CHECK(fx_count(ON, 2) == 32u);
        for (j = 0; j < 8u; j++) {
            uint32_t ord = 0;
            for (i = 0; i < 4u; i++) {
                int32_t d = note_at(ON, ST_UP[i], j, 0) - (int32_t)(spp * 2.0f * (float)j);
                uint32_t pl = (uint32_t)((d + 300) / (ST_T60 / 3));
                CHECK(pl < 4u);
                CHECK_NEAR(d, (int32_t)pl * ST_T60 / 3, 3);
                ord = ord << 2 | (pl & 3u);
                if (j < 2u)
                    seen[j] |= 1u << pl;
            }
            same += ord == 0x1Bu;     /* (0 1 2 3: UP's) */
            if (!j)
                a[k] = (int32_t)ord;
        }
        CHECK(seen[0] == 15u && seen[1] == 15u && same < 4u);
    }
    CHECK(a[0] == a[1]);
    /* SHAPE: + the gaps close up along the chord (1 - (1 - u)^3), - they open out (u^3); the ends stay */
    for (k = 0; k < 2u; k++) {
        static const float U[2][4] = {{0.0f, 0.70370f, 0.96296f, 1.0f}, {0.0f, 0.03704f, 0.29630f, 1.0f}};
        fx_reset();
        strum_set(30, STM_UP, k ? -100 : 100, 0, 0);
        strum_chord(0);
        start();
        fx_run((uint32_t)(0.95f * spp), 256);
        for (i = 0; i < 4u; i++)
            CHECK_NEAR(note_at(ON, ST_UP[i], 0, 0), (int32_t)((float)ST_T60 * U[k][i]), 3);
        a[0] = note_at(ON, 55, 0, 0) - note_at(ON, 48, 0, 0), a[1] = note_at(ON, 64, 0, 0) - note_at(ON, 60, 0, 0);
        CHECK(k ? a[0] < a[1] : a[0] > a[1]);
    }
    /* half way: half the bend */
    fx_reset();
    strum_set(30, STM_UP, 50, 0, 0);
    strum_chord(0);
    start();
    fx_run((uint32_t)(0.95f * spp), 256);
    CHECK_NEAR(note_at(ON, 55, 0, 0), (int32_t)((float)ST_T60 * (0.33333f + 0.5f * (0.70370f - 0.33333f))), 3);
    /* TAPER: - the later notes softer (the last at 40 %), + the first ones; never over the step's velocity; with
     * TIME 0 too (MODE says which note is "later") */
    for (k = 0; k < 4u; k++) {
        static const uint8_t V[2][4] = {{100, 80, 60, 40}, {40, 60, 80, 100}};
        fx_reset();
        strum_set(k < 2u ? 30 : 0, k == 3u ? STM_DOWN : STM_UP, 0, 0, k & 1u ? 100 : -100);
        strum_chord(0);
        start();
        fx_run((uint32_t)(0.95f * spp), 256);
        for (i = 0; i < 4u; i++) {
            note_at(ON, ST_UP[k == 3u ? 3u - i : i], 0, &v);
            CHECK(v == V[k & 1u][i]);
            if (k >= 2u)
                CHECK(note_at(ON, ST_UP[i], 0, 0) == 0);
        }
    }
    /* HUMAN: each note up to 10 ms off its place (never before the chord) and up to a quarter softer; not all
     * alike; the run repeats */
    for (k = 0; k < 2u; k++) {
        uint32_t moved = 0, soft = 0;
        fx_reset();
        strum_set(0, STM_UP, 0, 100, 0);
        strum_chord(0);
        strum_chord(2);
        start();
        fx_run((uint32_t)(2.95f * spp), 256);
        CHECK(fx_count(ON, 2) == 8u);
        for (i = 0; i < 4u; i++) {
            int32_t d = note_at(ON, ST_UP[i], 0, &v), d2 = note_at(ON, ST_UP[i], 1, 0) - (int32_t)(spp * 2.0f);
            CHECK(d >= 0 && d <= 442 && v >= 75u && v <= 100u && d2 >= -1 && d2 <= 442);
            moved += (d > 0) + (d2 > 0), soft += v < 100u;
            b[i] = d + 1000 * (int32_t)v;
            if (k)
                CHECK(b[i] == a[i]);
            else
                a[i] = b[i];
        }
        CHECK(moved >= 2u && soft >= 2u);
    }
    /* a note-off never overtakes its note: a step shorter than the strum holds every note its own length (LEN
     * 1/8 step: 689 frames), a longer one 30 ms at least; the notes the step's end comes after end on it */
    for (k = 0; k < 2u; k++) {
        int32_t hl = (int32_t)(spp * (k ? 1.0f : 0.125f)), hold = k ? 1323 : hl;
        fx_reset();
        strum_set(125, STM_UP, 0, 0, 0);               /* 250 ms: 11029 frames */
        strum_chord(0)->len = (uint8_t)(k ? 8 : 1);
        start();
        fx_run((uint32_t)(3.5f * spp), 256);
        CHECK(fx_count(ON, 2) == 4u && fx_count(OFF, 2) == 4u);
        for (i = 0; i < 4u; i++) {
            int32_t on = note_at(ON, ST_UP[i], 0, 0), off = note_at(OFF, ST_UP[i], 0, 0);
            CHECK_NEAR(on, (int32_t)i * 11029 / 3, 2);
            CHECK_NEAR(off, on + hold > hl ? on + hold : hl, 2);
            CHECK(off > on);
        }
    }
    /* a ratchet: every hit strummed, its spread inside the first half of the hit, each note out before the next
     * hit's; ALT: a hit each way */
    fx_reset();
    strum_set(125, STM_ALT, 0, 0, 0);
    s = strum_chord(0);
    step_set_ratchet(s, 4);
    start();
    fx_run((uint32_t)(1.5f * spp), 256);
    CHECK(fx_count(ON, 2) == 16u && fx_count(OFF, 2) == 16u);
    for (k = 0; k < 4u; k++) {
        int32_t h0 = (int32_t)(spp * 0.25f * (float)k), half = (int32_t)(spp * 0.125f);
        for (i = 0; i < 4u; i++) {
            uint32_t nt = ST_UP[k & 1u ? 3u - i : i];
            int32_t on = note_at(ON, nt, k, 0), off = note_at(OFF, nt, k, 0);
            CHECK_NEAR(on, h0 + (int32_t)i * half / 3, 2);
            CHECK(off > on && (k == 3u || off < note_at(ON, nt, k + 1u, 0)));
        }
    }
    /* .. and a short strum under a ratchet keeps its own time; the ramp still scales each hit */
    fx_reset();
    strum_set(5, STM_UP, 0, 0, 0);                     /* 10 ms: 441 frames */
    s = strum_chord(0);
    step_set_ratchet(s, 2);
    s->ramp = -50;
    start();
    fx_run((uint32_t)(1.5f * spp), 256);
    CHECK_NEAR(note_at(ON, 64, 0, &v), 441, 2);
    CHECK(v == 100u);
    CHECK_NEAR(note_at(ON, 64, 1, &v), (int32_t)(spp * 0.5f) + 441, 2);
    CHECK(v == 50u);
    /* a step's lock is that chord's strum: TIME locked on step 1 only, read where the chord is queued */
    fx_reset();
    strum_chord(0);
    strum_chord(4);
    CHECK(core_lock_set(&F_core, 2, 0, PID_STRUM + ST_TIME, 30) == 0);
    CHECK(core_lock_set(&F_core, 2, 0, PID_STRUM + ST_MODE, STM_DOWN) == 0);
    start();
    fx_run((uint32_t)(4.9f * spp), 256);
    CHECK_NEAR(note_at(ON, 48, 0, 0), ST_T60, 2);
    CHECK(note_at(ON, 64, 0, 0) == 0);
    CHECK_NEAR(note_at(ON, 48, 1, 0), (int32_t)(spp * 4.0f), 1);
    CHECK_NEAR(note_at(ON, 64, 1, 0), (int32_t)(spp * 4.0f), 1);
    /* a step's arp is not strummed: its notes in turn, as ever; nor a single note; nor a kit's sounds */
    fx_reset();
    strum_set(30, STM_DOWN, 0, 100, -100);
    s = strum_chord(0);
    s->len = 8;
    s->arp = ARP_MAKE(ARP_UP, 3);
    fx_trig(2, 4, 90);
    F_prj.trk[0].p[PID_STRUM + ST_TIME] = 30;
    fx_trig(GROOVE_TRACKS, 0, 100);
    fx_trig(GROOVE_TRACKS + 1u, 0, 100);
    start();
    fx_run((uint32_t)(4.9f * spp), 256);
    CHECK(fx_count(ON, 2) == 5u);
    for (i = 0; i < 4u; i++) {
        CHECK(fx_nth(ON, 2, i)->e.note == ST_UP[i] && fx_nth(ON, 2, i)->e.vel == 100);
        CHECK_NEAR(on_at(2, i), (int32_t)(spp * 0.25f * (float)i), 1);
    }
    CHECK_NEAR(on_at(2, 4), (int32_t)(spp * 4.0f), 1);
    CHECK(fx_nth(ON, 2, 4)->e.vel == 90);
    CHECK(on_at((int)GROOVE_TRACKS, 0) == 0 && on_at((int)GROOVE_TRACKS + 1, 0) == 0);
    /* a live chord (the keys): note k of n in a row, low to high; the same places from the block it arrives in */
    fx_reset();
    strum_set(30, STM_DOWN, 0, 0, -100);
    fx_run(512, 256);
    for (i = 0; i < 4u; i++)
        seq_live_chord(&F_core.seq, 2, 2, ST_UP[i], 100, i, 4);
    fx_run(256, 256);
    CHECK(fx_count(ON, 2) == 1u && fx_nth(ON, 2, 0)->e.note == 64 && fx_nth(ON, 2, 0)->t == 512u);
    /* .. the keys let go inside the strum: the note that sounds ends now, the three still to come 30 ms after
     * they start, never before */
    for (i = 0; i < 4u; i++)
        seq_live(&F_core.seq, 2, 2, ST_UP[i], 0);
    fx_run(8192, 256);
    CHECK(fx_count(ON, 2) == 4u && fx_count(OFF, 2) == 4u);
    for (i = 0; i < 4u; i++) {
        int32_t on = note_at(ON, ST_UP[3u - i], 0, &v), off = note_at(OFF, ST_UP[3u - i], 0, 0);
        CHECK_NEAR(on, 512 + (int32_t)i * ST_T60 / 3, 2);
        CHECK(v == 100u - 20u * i);
        CHECK(i ? off == on + 1323 || off == on + 1322 : off == 768);
    }
    /* .. a single live note, and a chord with no strum set, play at once as ever; ALT alternates live chords too */
    fx_reset();
    strum_set(30, STM_ALT, 0, 0, 0);
    seq_live(&F_core.seq, 2, 2, 50, 99);
    fx_run(256, 256);
    CHECK(fx_count(ON, 2) == 1u && fx_nth(ON, 2, 0)->t == 0u && fx_nth(ON, 2, 0)->e.vel == 99);
    for (k = 0; k < 2u; k++) {
        for (i = 0; i < 4u; i++)
            seq_live_chord(&F_core.seq, 2, 2, ST_UP[i], 100, i, 4);
        fx_run(4096, 256);
        CHECK_NEAR(note_at(ON, ST_UP[k ? 3 : 0], k, 0), 256 + 4096 * (int32_t)k, 1);
        CHECK_NEAR(note_at(ON, ST_UP[k ? 0 : 3], k, 0), 256 + 4096 * (int32_t)k + ST_T60, 2);
    }
    /* a step's note of the same pitch queued ahead is not a key's: the key's note-off lands now */
    fx_reset();
    strum_set(0, 0, 0, 0, 0);
    fx_trig(2, 1, 100);
    start();
    fx_run((uint32_t)(0.6f * spp), 256);               /* (step 2's note-on waits in the queue) */
    seq_live(&F_core.seq, 2, 2, 60, 100);
    fx_run(256, 256);
    seq_live(&F_core.seq, 2, 2, 60, 0);
    k = F_nev;
    fx_run(256, 256);
    CHECK(F_nev > k && F_ev[k].e.type == OFF && F_ev[k].e.note == 60 && fx_count(ON, 2) == 1u);
    CHECK(F_core.seq.drops == 0u);
}

/* STRUM's join (0.4.3, seq.c strum_join): single notes from the keys or MIDI in within 30 ms of each other on a track
 * with STRUM TIME are strummed as one chord: the first at once, the rest placed from it by MODE over the notes
 * gathered, never before they arrived */
static void key1(uint32_t note, uint32_t vel) { seq_live_chord(&F_core.seq, 2, 2, note, vel, 0, 1); }

static void strum_join_events(void)
{
    uint32_t k, v;
    /* two keys 10 ms apart (two blocks): UP, low key first: the second waits for its place (TIME 60 ms); DOWN, high
     * key first: the same; TAPER -100 makes the later one 40 % */
    for (k = 0; k < 2u; k++) {
        fx_reset();
        strum_set(30, k ? STM_DOWN : STM_UP, 0, 0, -100);
        key1(k ? 64u : 60u, 100);
        fx_run(512, 256);
        key1(k ? 60u : 64u, 100);
        fx_run(4096, 256);
        CHECK(fx_count(ON, 2) == 2u);
        CHECK(note_at(ON, k ? 64u : 60u, 0, &v) == 0 && v == 100u);
        CHECK_NEAR(note_at(ON, k ? 60u : 64u, 0, &v), ST_T60, 2);
        CHECK(v == 40u);
    }
    /* .. against the strum's way: the second is placed first, so it sounds as it arrives (never earlier) */
    fx_reset();
    strum_set(30, STM_UP, 0, 0, 0);
    key1(64, 100);
    fx_run(512, 256);
    key1(60, 100);
    fx_run(4096, 256);
    CHECK(note_at(ON, 64, 0, 0) == 0 && note_at(ON, 60, 0, 0) == 512);
    /* a single note is not delayed nor softened (HUMAN and TAPER set too), and one 40 ms after it is its own */
    fx_reset();
    strum_set(30, STM_UP, 0, 100, 100);
    key1(64, 100);
    fx_run(1792, 256);                                 /* 40.6 ms */
    key1(67, 90);
    fx_run(4096, 256);
    CHECK(note_at(ON, 64, 0, &v) == 0 && v == 100u);
    CHECK(note_at(ON, 67, 0, &v) == 1792 && v == 90u);
    /* TIME 0 (HUMAN and TAPER set): keys as ever, each at once, as played */
    fx_reset();
    strum_set(0, STM_UP, 0, 100, -100);
    key1(60, 100);
    fx_run(512, 256);
    key1(64, 100);
    fx_run(4096, 256);
    CHECK(note_at(ON, 60, 0, &v) == 0 && v == 100u);
    CHECK(note_at(ON, 64, 0, &v) == 512 && v == 100u);
    CHECK(F_core.seq.sj.n == 0u);
    /* .. nor an audition's (seq_live), nor a key on a KIT's lane */
    fx_reset();
    strum_set(30, STM_UP, 0, 0, 0);
    seq_live(&F_core.seq, 2, 2, 60, 100);
    fx_run(256, 256);
    seq_live(&F_core.seq, 2, 2, 64, 100);
    fx_run(4096, 256);
    CHECK(note_at(ON, 60, 0, 0) == 0 && note_at(ON, 64, 0, 0) == 256);
    /* MIDI in: a chord on one frame, sent high first: UP plays it low first, DOWN high first, from that frame */
    for (k = 0; k < 2u; k++) {
        fx_reset();
        strum_set(30, k ? STM_DOWN : STM_UP, 0, 0, 0);
        fx_run(256, 256);
        seq_note_now(&F_core.seq, 2, 2, 67, 100);
        seq_note_now(&F_core.seq, 2, 2, 64, 100);
        seq_note_now(&F_core.seq, 2, 2, 60, 100);
        fx_run(256, 256);
        /* .. let go a block later: the note sounding ends now, the two to come 30 ms after their starts */
        seq_note_now(&F_core.seq, 2, 2, 60, 0);
        seq_note_now(&F_core.seq, 2, 2, 64, 0);
        seq_note_now(&F_core.seq, 2, 2, 67, 0);
        fx_run(8192, 256);
        CHECK(fx_count(ON, 2) == 3u && fx_count(OFF, 2) == 3u);
        CHECK(note_at(ON, k ? 67u : 60u, 0, 0) == 256);
        CHECK_NEAR(note_at(ON, 64, 0, 0), 256 + ST_T60 / 2, 2);
        CHECK_NEAR(note_at(ON, k ? 60u : 67u, 0, 0), 256 + ST_T60, 2);
        CHECK(note_at(OFF, k ? 67u : 60u, 0, 0) == 512);
        CHECK_NEAR(note_at(OFF, 64, 0, 0), note_at(ON, 64, 0, 0) + 1323, 1);
        CHECK_NEAR(note_at(OFF, k ? 60u : 67u, 0, 0), note_at(ON, k ? 60u : 67u, 0, 0) + 1323, 1);
    }
    /* a note waiting its place moves as more join, its key's note-off with it: UP, 60 67 64 then 62 a block apart,
     * 64 let go before 62 arrives (64 from u 1/2 to 2/3 of TIME, its note-off 30 ms after that) */
    fx_reset();
    strum_set(30, STM_UP, 0, 0, 0);
    key1(60, 100);
    fx_run(256, 256);
    key1(67, 100);
    fx_run(256, 256);
    key1(64, 100);
    fx_run(256, 256);
    seq_live(&F_core.seq, 2, 2, 64, 0);
    fx_run(256, 256);
    key1(62, 100);
    fx_run(8192, 256);
    CHECK(fx_count(ON, 2) == 4u && fx_count(OFF, 2) == 1u);
    CHECK(note_at(ON, 60, 0, 0) == 0 && note_at(ON, 62, 0, 0) == 1024);
    CHECK_NEAR(note_at(ON, 64, 0, 0), ST_T60 * 2 / 3, 2);
    CHECK_NEAR(note_at(ON, 67, 0, 0), ST_T60, 2);
    CHECK_NEAR(note_at(OFF, 64, 0, 0), ST_T60 * 2 / 3 + 1323, 2);
    /* six at most: a seventh within 30 ms starts a chord of its own (at once) */
    fx_reset();
    strum_set(30, STM_UP, 0, 0, 0);
    for (k = 0; k < 7u; k++) {
        key1(60u + k, 100);
        fx_run(256, 256);
    }
    fx_run(4096, 256);
    CHECK(note_at(ON, 66, 0, 0) == 1536);
    CHECK(F_core.seq.drops == 0u);
}

void test_seq(void)
{
    swing_micro();
    lengths_polymeter();
    reset_polymeter();
    conditions();
    probability();
    ratchets_chords_arps();
    locks();
    kit_lanes();
    chaining();
    mutes_solo();
    clock_in_out();
    live_note_events();
    strum_events();
    strum_join_events();
}
