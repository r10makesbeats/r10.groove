/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* MIDI out held back, and CLK OFS (0.2.14; core/core.h core_mq_t, docs/DESIGN.md § Render "what moves later").
 * The hold: with a block's hold every packet leaves exactly one block later, in the same order, none lost or added;
 * the queue empties through a stop, a mute of the debt valve and a load (sent, not dropped); a flood past its room
 * leaves early, in order. CLK OFS with the clock INT: MIDI out later by that much on average (a packet leaves on a
 * block's edge), earlier only as far as the hold goes. With the clock EXT: the steps themselves, later or earlier
 * than the clock in puts them, to the frame; the first step after Start cannot come before its clock; half a step
 * is the most it goes early; a tempo change does not unsettle it. */
#include <string.h>
#include "t.h"
#include "fixture.h"

#define CAP 4096u
typedef struct { uint32_t pkt[CAP]; uint16_t blk[CAP]; uint32_t n, blocks; } cap_t;
static cap_t A, B;

/* a MIDI track (8) playing a note a step, clock out on: every block rendered, each packet with the block it left in */
static void machine(uint32_t hold, int32_t ofs)
{
    uint32_t s;
    fx_reset();
    F_prj.clock_out = 1;
    F_prj.trk[7].route = ROUTE_MIDI;
    for (s = 0; s < 16u; s++)
        fx_trig(7, s, 100);
    F_core.mq.hold = (uint16_t)hold;
    F_core.clk_ofs = (int8_t)ofs;
}

static void blocks(cap_t *c, uint32_t n)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    while (n--) {
        uint32_t was = F_nmidi, i;
        core_render(&F_core, l, r, GROOVE_BLOCK);
        for (i = was; i < F_nmidi && c->n < CAP; i++) {
            c->pkt[c->n] = F_midi[i];
            c->blk[c->n++] = (uint16_t)c->blocks;
        }
        if (F_nmidi > 900u)           /* (the fixture's capture holds 1024) */
            F_nmidi = 0;
        c->blocks++;
    }
}

static uint32_t held(void) { return (uint16_t)(F_core.mq.w - F_core.mq.r); }

static void take(cap_t *c, uint32_t hold, int32_t ofs, uint32_t n)
{
    memset(c, 0, sizeof *c);
    machine(hold, ofs);
    fx_play();
    blocks(c, n);
}

static uint32_t count(const cap_t *c, uint32_t status)   /* packets of a status (the channel aside) */
{
    uint32_t i, k = 0;
    for (i = 0; i < c->n; i++)
        k += (c->pkt[i] >> 8 & 0xFFu) == status || ((c->pkt[i] >> 8 & 0xF0u) == status && status < 0xF0u);
    return k;
}

static void hold_one_block(void)
{
    uint32_t i;
    take(&A, 0, 0, 300);              /* as the export and before render-ahead: sent in its block */
    CHECK(A.n > 100u && count(&A, 0xF8) > 70u && count(&A, 0x90) >= 10u && count(&A, 0xFA) == 1u);
    CHECK(held() == 0u && F_core.mq.early == 0u);
    fx_play();                        /* STOP: the stop, and the sounding notes' note-offs */
    blocks(&A, 4);
    CHECK(count(&A, 0xFC) == 1u && count(&A, 0x80) >= count(&A, 0x90));
    take(&B, GROOVE_BLOCK, 0, 300);   /* render-ahead: every packet one block later, the same packets in order */
    CHECK(F_core.mq.early == 0u && F_core.mq.delay == GROOVE_BLOCK);
    fx_play();                        /* the stop and the note-offs come through the hold like the rest; then it is
                                       * empty: no note left on */
    blocks(&B, 5);
    CHECK(held() == 0u && !F_core.seq.tp.playing);
    CHECK(B.n == A.n);
    for (i = 0; i < A.n && i < B.n; i++)
        CHECK(B.pkt[i] == A.pkt[i] && B.blk[i] == A.blk[i] + 1u);
    CHECK(F_core.midi_notes > 0u && count(&B, 0x80) >= count(&B, 0x90) && count(&B, 0xFC) == 1u);
}

static void load_and_mute(void)
{
    uint32_t was, h, i;
    cap_t *c = &B;
    /* a load with packets waiting: sent at once, in order, before the core is rebuilt; the app's hold and the
     * device's CLK OFS stay */
    take(c, GROOVE_BLOCK, 7, 9);      /* (INT, +7 ms: more waits) */
    for (i = 0; i < 40u && !held(); i++)
        blocks(c, 1);
    h = held();
    CHECK(h > 0u);
    was = F_nmidi;
    {   /* (0.2.18: and the MIDI tracks' notes still sounding out there get their note-offs with it, after the
         * queue: a note-on that went out is never left hanging by a reload) */
        uint32_t t, k, on = 0;
        for (t = 0; t < GROOVE_TRACKS; t++)
            for (k = 0; k < CORE_MNOTES; k++)
                on += F_core.mnote[t][k][0] != 0xFFu;
        core_reload(&F_core);
        CHECK(F_nmidi == was + h + on && held() == 0u && F_core.mq.hold == GROOVE_BLOCK && F_core.clk_ofs == 7);
        h += on;
        for (t = 0; t < GROOVE_TRACKS; t++)
            for (k = 0; k < CORE_MNOTES; k++)
                CHECK(F_core.mnote[t][k][0] == 0xFFu);
    }
    core_midi_flush(&F_core);         /* (nothing left: nothing sent) */
    CHECK(F_nmidi == was + h);
    /* the debt valve's mute: the sequencer and MIDI out keep time, a block later as ever */
    take(&A, 0, 0, 120);
    memset(c, 0, sizeof *c);
    machine(GROOVE_BLOCK, 0);
    fx_play();
    blocks(c, 40);
    F_core.vlv.hold = 60;             /* (as valve() leaves it at a mute) */
    blocks(c, 81);
    CHECK(!F_core.vlv.hold && c->n >= count(&A, 0xF8));
    for (i = 0, was = 0; i < A.n; i++)   /* the clock, tick for tick, each a block after its own */
        if ((A.pkt[i] >> 8 & 0xFFu) == 0xF8u) {
            while (was < c->n && (c->pkt[was] >> 8 & 0xFFu) != 0xF8u)
                was++;
            CHECK(was < c->n && c->blk[was] == A.blk[i] + 1u);
            was++;
        }
}

/* the mean wait of a take's packets against the unheld take's, in frames (each packet: its block against A's) */
static float mean_wait(const cap_t *a, const cap_t *b, uint32_t *lo, uint32_t *hi)
{
    uint32_t i, sum = 0;
    *lo = 99, *hi = 0;
    for (i = 0; i < a->n && i < b->n; i++) {
        uint32_t d = (uint32_t)(b->blk[i] - a->blk[i]);
        CHECK(b->pkt[i] == a->pkt[i]);
        sum += d;
        *lo = d < *lo ? d : *lo;
        *hi = d > *hi ? d : *hi;
    }
    return (float)sum * (float)GROOVE_BLOCK / (float)(i ? i : 1u);
}

static void offset_int(void)
{
    uint32_t lo, hi;
    float w;
    take(&A, 0, 0, 900);
    /* +10 ms on the hold: 256 + 441 frames: a packet leaves 2 or 3 blocks later, 697 frames on average */
    take(&B, GROOVE_BLOCK, 10, 905);
    w = mean_wait(&A, &B, &lo, &hi);
    CHECK(B.n >= A.n - 4u && lo == 2u && hi == 3u && F_core.mq.delay == 697u);
    CHECK_NEAR(w, 697.0f, 30.0f);
    printf("  midihold: INT +10 ms: MIDI out %.0f frames later on average (697 asked), %u..%u blocks\n", (double)w,
           (unsigned)lo, (unsigned)hi);
    /* -3 ms: 256 - 132 = 124 frames: this block or the next */
    take(&B, GROOVE_BLOCK, -3, 902);
    w = mean_wait(&A, &B, &lo, &hi);
    CHECK(lo == 0u && hi == 1u && F_core.mq.delay == 124u);
    CHECK_NEAR(w, 124.0f, 30.0f);
    /* -50 ms: as far as the hold goes (5.8 ms): nothing leaves before its block is rendered */
    take(&B, GROOVE_BLOCK, -50, 900);
    w = mean_wait(&A, &B, &lo, &hi);
    CHECK(lo == 0u && hi == 0u && F_core.mq.delay == 0u && B.n == A.n);
    /* no render-ahead: + as asked, - nothing to give */
    take(&B, 0, -8, 900);
    CHECK(F_core.mq.delay == 0u && B.n == A.n);
    take(&B, 0, 50, 910);
    w = mean_wait(&A, &B, &lo, &hi);
    CHECK(F_core.mq.delay == 2205u);
    CHECK_NEAR(w, 2205.0f, 30.0f);
    /* EXT: the offset is the sequencer's (its steps against the clock in); MIDI out keeps the hold alone */
    machine(GROOVE_BLOCK, 10);
    F_prj.clock = CLOCK_EXT;
    blocks(&B, 2);
    CHECK(F_core.mq.delay == GROOVE_BLOCK && F_core.seq.ext_ofs == 441);
    F_prj.clock = CLOCK_INT;
    blocks(&B, 1);
    CHECK(F_core.mq.delay == 697u && F_core.seq.ext_ofs == 0);
}

/* more than the queue holds: twelve MIDI tracks' live notes, 24 packets a block, under +50 ms (ten blocks' wait):
 * the oldest leave early; the same packets in the same order, none dropped */
static void flood(void)
{
    uint32_t t, i, k, b;
    cap_t *c;
    for (k = 0; k < 2u; k++) {
        c = k ? &B : &A;
        memset(c, 0, sizeof *c);
        fx_reset();
        for (t = 0; t < GROOVE_TRACKS; t++)
            F_prj.trk[t].route = ROUTE_MIDI;
        F_core.mq.hold = (uint16_t)(k ? GROOVE_BLOCK : 0u);
        F_core.clk_ofs = (int8_t)(k ? 50 : 0);
        for (b = 0; b < 60u; b++) {
            for (t = 0; t < GROOVE_TRACKS; t++) {   /* two notes a track: on in the even blocks, off in the odd */
                core_live(&F_core, t, 0, 40u + (b / 2u) % 20u, b & 1u ? 0u : 100u);
                core_live(&F_core, t, 0, 70u + (b / 2u) % 20u, b & 1u ? 0u : 100u);
            }
            blocks(c, 1);
        }
        blocks(c, 14);                /* (what waits comes out) */
        CHECK(held() == 0u);
    }
    CHECK(A.n >= 60u * 24u && F_core.mq.early > 0u);
    CHECK(B.n == A.n);
    for (i = 0; i < A.n && i < B.n; i++)
        if (B.pkt[i] != A.pkt[i])
            break;
    CHECK(i == A.n);
    CHECK(count(&B, 0x90) == count(&B, 0x80));
    printf("  midihold: flood: %u packets, %u left early, order kept\n", (unsigned)A.n, (unsigned)F_core.mq.early);
}

/* ------------------------------------------------------------------ EXT: the steps against the clock in --- */
#define STEPS 12u
/* a trig a step on lane 1; Start, then a clock every iv frames (a block's first frame: iv a multiple of 256), the
 * tempo changing to iv2 after step 6's clock; t[k]: step k's note-on frame, c[k]: its boundary clock's frame */
static void follow(int32_t ofs, uint32_t iv, uint32_t iv2, uint32_t t[STEPS], uint32_t c[STEPS])
{
    uint32_t s, clocks = 0, next;
    fx_reset();
    F_prj.clock = CLOCK_EXT;
    for (s = 0; s < 16u; s++)
        fx_trig(1, s, 100);
    F_core.seq.ext_ofs = ofs;
    fx_play();
    fx_run(512, 256);
    seq_midi_rt(&F_core.seq, 0xFA, 0);
    next = fx_now();
    while (clocks < STEPS * 6u + 1u) {
        if (fx_now() == next) {
            if (clocks % 6u == 0u && clocks / 6u < STEPS)
                c[clocks / 6u] = fx_now();
            seq_midi_rt(&F_core.seq, 0xF8, 0);
            clocks++;
            next += clocks > 36u ? iv2 : iv;
        }
        fx_run(256, 256);
    }
    fx_run(256u * 40u, 256);
    CHECK(fx_count(EV_NOTE_ON, 1) >= STEPS);
    for (s = 0; s < STEPS; s++)
        t[s] = fx_nth(EV_NOTE_ON, 1, s) ? fx_nth(EV_NOTE_ON, 1, s)->t : 0u;
}

static void offset_ext(void)
{
    uint32_t t0[STEPS], t[STEPS], c[STEPS], k;
    follow(0, 1024, 1024, t0, c);     /* 6144 frames a step */
    for (k = 0; k < STEPS; k++)
        CHECK(t0[k] == c[k]);         /* (a steady clock on the block's edge: each step on its clock, to the frame) */
    follow(441, 1024, 1024, t, c);    /* +10 ms: every step that much after its clock, the first too */
    for (k = 0; k < STEPS; k++)
        CHECK(t[k] == c[k] + 441u);
    /* -10 ms: before its clock. The first step cannot be (no clock came before it), nor the second on the very
     * first clocks since power-on (no tempo measured yet at its boundary: it is placed on its clock) */
    follow(-441, 1024, 1024, t, c);
    CHECK(t[0] == c[0] && t[1] == c[1]);
    for (k = 2; k < STEPS; k++)
        CHECK(t[k] == c[k] - 441u);
    follow(-2206, 1024, 1024, t, c);  /* -50 ms: under half a step (3072): whole */
    CHECK(t[0] == c[0] && t[1] == c[1]);
    for (k = 2; k < STEPS; k++)
        CHECK(t[k] == c[k] - 2206u);
    follow(-2206, 256, 256, t, c);    /* a fast clock (1536 frames a step, 430 BPM): half a step at most */
    CHECK(t[0] == c[0]);
    for (k = 2; k < STEPS; k++)       /* (from the second: the tempo is measured once two clocks are in) */
        CHECK(t[k] == c[k] - 768u);
    /* a tempo change (6144 -> 4608 frames a step after step 6): no step lost or doubled; the steps right after it
     * are placed by a tempo still settling (two or three steps, with or without an offset; an early offset places
     * a step sooner, on a little less of the new tempo: at most half as much again out), then in place again */
    follow(-441, 1024, 768, t, c);
    follow(0, 1024, 768, t0, c);
    for (k = 1; k < STEPS; k++) {
        int32_t e0 = (int32_t)t0[k] - (int32_t)c[k], e = (int32_t)t[k] - ((int32_t)c[k] - 441);
        CHECK(t[k] > t[k - 1u]);
        e0 = e0 < 0 ? -e0 : e0;
        e = e < 0 ? -e : e;
        if (k >= 2u && k <= 6u)
            CHECK(e == 0 && e0 == 0);
        else if (k >= 7u && k <= 9u)
            CHECK(e <= e0 + e0 / 2 + 64 && e0 < 1024);
        else if (k >= 10u)
            CHECK(e <= 8 && e0 <= 8);
    }
    printf("  midihold: EXT -10 ms through a tempo change: step 7 %d, 8 %d, 9 %d frames off its place (no offset: %d, "
           "%d, %d)\n", (int)t[7] - ((int)c[7] - 441), (int)t[8] - ((int)c[8] - 441), (int)t[9] - ((int)c[9] - 441),
           (int)t0[7] - (int)c[7], (int)t0[8] - (int)c[8], (int)t0[9] - (int)c[9]);
}

void test_midihold(void)
{
    hold_one_block();
    load_and_mute();
    offset_int();
    flood();
    offset_ext();
}
