/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* EDIT's GEN tools (seq/gen.h): GEN 1 is one fill, TYPE's (EUCLID's counts and spread, EVERY + ROTATE, each type its
 * own ROTATE; RANDOM's DENSITY only adding steps as it rises, the same for a seed, its roll turned by its ROTATE),
 * SHIFT's wrap with locks travelling, REVERSE and INVERT twice the lane as it was, NOTES inside the KEY's scale and the
 * RANGE, ACCENT every Nth note, MUTATE small and repeatable, a kit lane; 0.5.4: MAP (DENSITY 0 nothing, full every
 * step the node has, accents, repeatable), BREAK (never a kick on the backbeat snare, BUSY only adding, repeatable),
 * LOOP (repeatable, a locked loop repeats every LENGTH, in the scale), LEARN (its notes and moves the lane's own;
 * under 3 notes it plays LOOP), the drum parts. (The preview and COMMIT: test_nav.c) */
#include <string.h>
#include "t.h"
#include "seq/gen.h"
#include "seq/project.h"
#include "seq/params.h"

static pattern_t P, Q;

static uint32_t trigs(const pattern_t *p, uint32_t lane, uint32_t len, uint8_t *on)
{
    uint32_t s, k = 0;
    for (s = 0; s < len; s++) {
        uint32_t t = pattern_step_c(p, lane, s)->flags & SF_TRIG;
        if (on)
            on[s] = (uint8_t)t;
        k += t;
    }
    return k;
}

static void run(uint32_t lane, uint32_t len, gen_t *g, uint32_t op)   /* (core_gen's two halves) */
{
    static gen_lane_t o;
    g->op = (uint8_t)op;
    if (gen_run(&P, lane, len, g, &o))
        gen_put(&P, lane, &o);
}

static void fill(uint32_t lane, uint32_t len, gen_t *g, uint32_t type)   /* GEN 1: TYPE's fill */
{
    g->k[GK_TYPE] = (uint8_t)type;
    run(lane, len, g, GK_TYPE);
}

static int same(void) { return !memcmp(&P, &Q, sizeof P); }

/* 0.5.4: MAP BREAK LOOP LEARN */
static void test_gen054(gen_t *gp)
{
    static const uint8_t XY[5] = {0, 25, 50, 75, 100};
    const uint32_t kl = GROOVE_TRACKS + 2u;   /* (a kit lane) */
    gen_t g = *gp;
    uint8_t on[64], was[64], src[64];
    uint32_t s, x, y, pt, d, k, prev, ty;

    /* parts by the General MIDI note: kicks, snares (a clap, a rim after), hats; a tom none */
    CHECK(gen_part(36) == (0u << 2 | GP_KICK) && (gen_part(35) & 3u) == GP_KICK && gen_part(39) == (4u << 2 | GP_SNARE));
    CHECK((gen_part(38) >> 2) < (gen_part(39) >> 2) && (gen_part(42) & 3u) == GP_HATS && (gen_part(46) >> 2) > (gen_part(42) >> 2));
    CHECK(gen_part(45) == GEN_NONE && gen_part(56) == GEN_NONE);

    /* MAP: DENSITY 0 writes nothing anywhere on the map; full writes every 16th the node has a weight on (its 32nd
     * after it: half a step late), nothing else; over 192 an accent; the same knobs, the same lane */
    g.k[GK_TYPE] = GT_MAP;
    g.op = GK_TYPE;
    for (x = 0; x < 5u; x++)
        for (y = 0; y < 5u; y++)
            for (pt = 0; pt < GP_COUNT; pt++) {
                const uint8_t *nd = GEN_MAP[x * 5u + y] + pt * 32u;
                g.k[GK_X] = XY[x];
                g.k[GK_Y] = XY[y];
                g.part = (uint8_t)pt;
                g.k[GK_MDENS + pt] = 0;
                pattern_clear(&P);
                run(kl, 64, &g, GK_TYPE);
                CHECK(trigs(&P, kl, 64, 0) == 0u);
                g.k[GK_MDENS + pt] = 100;
                run(kl, 64, &g, GK_TYPE);
                trigs(&P, kl, 64, on);
                for (s = 0; s < 64u; s++) {
                    const step_t *t = pattern_step_c(&P, kl, s);
                    uint32_t e = nd[2u * (s & 15u)], o = nd[2u * (s & 15u) + 1u];
                    CHECK(!!on[s] == (e || o));
                    if (on[s])
                        CHECK(t->micro == (e ? 0 : 12) && !!(t->flags & SF_ACCENT) == ((e ? e : o) > 192u));
                }
                Q = P;
                run(kl, 64, &g, GK_TYPE);
                CHECK(same());
            }
    g.k[GK_X] = 30;                   /* (between the nodes: DENSITY up only adds) */
    g.k[GK_Y] = 60;
    g.part = GP_HATS;
    for (prev = 0, d = 0; d <= 100u; d += 10u) {
        pattern_clear(&P);
        g.k[GK_MDENS + GP_HATS] = (uint8_t)d;
        run(kl, 16, &g, GK_TYPE);
        k = trigs(&P, kl, 16, on);
        CHECK(k >= prev);
        prev = k;
    }
    CHECK(prev > 4u);

    /* BREAK: every style keeps the kick off its backbeat snare (BOOM's 5 and 13) at every BUSY; BUSY and GHOST only
     * add hits; the same knobs, the same lane; ghosts quieter than the backbeat */
    g.k[GK_TYPE] = GT_BREAK;
    for (ty = 0; ty < GS_COUNT; ty++) {
        uint8_t sn[64];
        g.k[GK_STYLE] = (uint8_t)ty;
        g.k[GK_GHOST] = 0;
        g.k[GK_BUSY] = 0;
        g.part = GP_SNARE;
        pattern_clear(&P);
        run(kl, 64, &g, GK_TYPE);
        CHECK(trigs(&P, kl, 64, sn) >= 4u);   /* (the backbeat alone) */
        if (ty == GS_BOOM)
            for (s = 0; s < 64u; s++)
                CHECK(!!sn[s] == ((s & 15u) == 4u || (s & 15u) == 12u));
        for (pt = 0; pt < GP_COUNT; pt += 2u) {
            g.part = (uint8_t)pt;
            for (prev = 0, d = 0; d <= 100u; d += 10u) {
                pattern_clear(&P);
                g.k[GK_BUSY] = (uint8_t)d;
                run(kl, 64, &g, GK_TYPE);
                k = trigs(&P, kl, 64, on);
                CHECK(k >= prev);
                for (s = 0; s < 64u; s++)
                    CHECK(!(pt == GP_KICK && sn[s] && on[s]) && (!was[s] || on[s] || !d));
                memcpy(was, on, sizeof was);
                prev = k;
                Q = P;
                run(kl, 64, &g, GK_TYPE);
                CHECK(same());
            }
            CHECK(prev > (pt == GP_KICK ? 4u : 16u));
        }
        g.part = GP_SNARE;            /* GHOST: up only adds, below the backbeat's velocity */
        for (prev = 0, d = 0; d <= 100u; d += 25u) {
            pattern_clear(&P);
            g.k[GK_GHOST] = (uint8_t)d;
            run(kl, 64, &g, GK_TYPE);
            k = trigs(&P, kl, 64, on);
            CHECK(k >= prev);
            for (s = 0; s < 64u; s++)
                if (on[s] && !sn[s])
                    CHECK(pattern_step_c(&P, kl, s)->vel < 64u);
            prev = k;
        }
        CHECK(prev > 4u);
    }

    /* LOOP: the same SEED the same line; CHANGE 0 a loop of LENGTH steps; every note in the scale within RANGE; another
     * SEED another line; CHANGE up: the passes differ */
    g.k[GK_NTYPE] = GN_LOOP;
    g.scale = SCALE_MINOR;
    g.root = 0;
    g.note = 48;
    g.k[GK_RANGE] = 2;
    g.k[GK_NSEED] = 7;
    g.k[GK_CHANGE] = 0;
    for (k = 2; k <= 16u; k++) {
        g.k[GK_LENGTH] = (uint8_t)k;
        pattern_clear(&P);
        g.k[GK_HITS] = 64;
        g.k[GK_EROT] = 0;
        g.k[GK_TYPE] = GT_EUCLID;
        run(0, 64, &g, GK_TYPE);
        g.base = 0xFF;
        run(0, 64, &g, GK_ROLL);
        for (s = 0; s < 64u; s++) {
            int32_t lo = pattern_low_note(&P, 0, s);
            CHECK(lo == scale_snap(SCALE_MINOR, 0, lo) && lo >= 48 && lo < 72);
            if (s + k < 64u)
                CHECK(lo == pattern_low_note(&P, 0, s + k));
        }
        Q = P;
        run(0, 64, &g, GK_ROLL);
        CHECK(same());
    }
    for (s = 0; s < 64u; s++)
        src[s] = (uint8_t)pattern_low_note(&P, 0, s);
    g.k[GK_NSEED] = 8;
    run(0, 64, &g, GK_ROLL);
    for (k = 0, s = 0; s < 64u; s++)
        k += src[s] != (uint8_t)pattern_low_note(&P, 0, s);
    CHECK(k > 8u);
    g.k[GK_CHANGE] = 50;
    g.k[GK_LENGTH] = 8;
    run(0, 64, &g, GK_ROLL);
    for (k = 0, s = 0; s + 8u < 64u; s++)
        k += pattern_low_note(&P, 0, s) != pattern_low_note(&P, 0, s + 8u);
    CHECK(k > 8u);

    /* LEARN: under 3 notes it plays LOOP (and says so: 2); else a line of the lane's own notes, each move one the lane
     * has (round its end), its hits and rests by the lane's chain; the same SEED, the same line */
    g.k[GK_NTYPE] = GN_LEARN;
    g.k[GK_CHANGE] = 10;
    pattern_clear(&P);
    P.mel[0][0].flags = P.mel[0][8].flags = SF_TRIG;
    P.note[0][0][0] = 50;
    P.note[0][8][0] = 55;
    g.src_ok = 0;
    g.base = 0xFF;
    g.op = GK_ROLL;
    {
        static gen_lane_t o;
        static pattern_t loop;
        CHECK(gen_run(&P, 0, 16, &g, &o) == 2u);
        gen_put(&P, 0, &o);
        loop = P;
        pattern_clear(&P);            /* (LOOP itself on the same lane: the same) */
        P.mel[0][0].flags = P.mel[0][8].flags = SF_TRIG;
        P.note[0][0][0] = 50;
        P.note[0][8][0] = 55;
        g.k[GK_NTYPE] = GN_LOOP;
        g.base = 0xFF;
        CHECK(gen_run(&P, 0, 16, &g, &o) == 1u);
        gen_put(&P, 0, &o);
        CHECK(!memcmp(&P, &loop, sizeof P));
        g.k[GK_NTYPE] = GN_LEARN;
    }
    {                                 /* a line of 4 notes: C D (rest) F D, then rests */
        static const uint8_t LINE[16] = {48, 50, 0xFF, 53, 50, 0xFF, 0xFF, 0xFF, 48, 0xFF, 53, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
        uint32_t n0, seen = 0;
        pattern_clear(&P);
        for (s = 0; s < 16u; s++)
            if (LINE[s] <= 127u) {
                P.mel[0][s].flags = SF_TRIG;
                P.note[0][s][0] = LINE[s];
            }
        g.src_ok = 0;
        for (k = 1; k < 30u; k++) {
            int32_t last = -1;
            static pattern_t base;
            base = P;
            g.k[GK_NSEED] = (uint8_t)k;
            CHECK(gen_run(&P, 0, 16, &g, &(gen_lane_t){0}) == 1u);
            run(0, 16, &g, GK_ROLL);
            n0 = trigs(&P, 0, 16, on);
            CHECK(n0 >= 1u);
            for (s = 0; s < 16u; s++) {
                int32_t lo = pattern_low_note(&P, 0, s);
                if (!on[s])
                    continue;
                CHECK(lo == 48 || lo == 50 || lo == 53);
                if (last >= 0) {      /* (a move the line has: C-D D-F F-D D-C C-F F-C) */
                    uint32_t mv = (uint32_t)last << 8 | (uint32_t)lo;
                    CHECK(mv == (48u << 8 | 50u) || mv == (50u << 8 | 53u) || mv == (53u << 8 | 50u)
                          || mv == (50u << 8 | 48u) || mv == (48u << 8 | 53u) || mv == (53u << 8 | 48u));
                }
                last = lo;
            }
            seen |= n0 != 5u;
            Q = P;                    /* (the line it learnt is the visit's first: the same SEED, the same) */
            P = base;
            run(0, 16, &g, GK_ROLL);
            CHECK(same());
        }
        CHECK(seen);
    }
    *gp = g;
}

void test_gen(void)
{
    gen_t g;
    uint8_t on[64], was[64];
    uint32_t s, h, k, d, prev;
    memset(&g, 0, sizeof g);
    g.note = 48;
    g.k[GK_RANGE] = 1;
    g.base = 0xFF;

    /* EUCLID: hits steps of 16, the first on step 1, spread evenly (gaps differ by one at most) */
    for (h = 0; h <= 16u; h++) {
        uint32_t lo = 99, hi = 0, last = 99, first = 99;
        pattern_clear(&P);
        g.k[GK_HITS] = (uint8_t)h;
        fill(0, 16, &g, GT_EUCLID);
        CHECK(trigs(&P, 0, 16, on) == h);
        for (s = 0; s < 16u; s++)
            if (on[s]) {
                if (last != 99) {
                    lo = s - last < lo ? s - last : lo;
                    hi = s - last > hi ? s - last : hi;
                } else {
                    first = s;
                }
                last = s;
            }
        if (h >= 2u)
            CHECK(hi - lo <= 1u && first == 0u);
    }
    pattern_clear(&P);                /* E(3,8): 1 . . 4 . . 7 . ; over LEN 64 too, nothing past LEN */
    g.k[GK_HITS] = 3;
    fill(0, 8, &g, GT_EUCLID);
    CHECK(trigs(&P, 0, 8, on) == 3u && on[0] && on[3] && on[6]);
    CHECK(trigs(&P, 0, 64, 0) == 3u);
    CHECK(P.note[0][3][0] == 48u);    /* (a step never used: the track's note) */
    g.k[GK_HITS] = 99;              /* (more hits than steps: every step) */
    fill(0, 8, &g, GT_EUCLID);
    CHECK(trigs(&P, 0, 8, 0) == 8u);

    /* EVERY 8 + ROTATE 4: the backbeat, 5 and 13; ROTATE is absolute */
    pattern_clear(&P);
    g.k[GK_EVERY] = 4;                /* (8: 2 3 4 6 8) */
    g.k[GK_EROT] = g.k[GK_VROT] = 4;
    fill(0, 16, &g, GT_EVERY);
    CHECK(trigs(&P, 0, 16, on) == 2u && on[4] && on[12]);
    g.k[GK_EROT] = g.k[GK_VROT] = 0;
    fill(0, 16, &g, GT_EVERY);
    CHECK(trigs(&P, 0, 16, on) == 2u && on[0] && on[8]);
    g.k[GK_EROT] = 3;                 /* (EUCLID's ROTATE is not EVERY's) */
    fill(0, 16, &g, GT_EVERY);
    CHECK(trigs(&P, 0, 16, on) == 2u && on[0] && on[8]);
    g.k[GK_EROT] = 0;
    g.k[GK_EVERY] = 0;                /* (2: every other step) */
    fill(0, 16, &g, GT_EVERY);
    CHECK(trigs(&P, 0, 16, on) == 8u && on[0] && on[14]);
    g.k[GK_HITS] = 3;               /* EUCLID turned: 3 of 8 from step 2 */
    g.k[GK_EROT] = g.k[GK_VROT] = 1;
    fill(0, 8, &g, GT_EUCLID);
    CHECK(trigs(&P, 0, 8, on) == 3u && on[1] && on[4] && on[7]);
    g.k[GK_EROT] = g.k[GK_VROT] = 0;

    /* SHIFT: one step later, the last onto the first, notes, data and locks with them; back again: as it was */
    pattern_clear(&P);
    g.k[GK_HITS] = 4;
    fill(0, 16, &g, GT_EUCLID);       /* 1 5 9 13 */
    P.mel[0][12].vel = 77;
    P.note[0][12][0] = 70;
    CHECK(!pattern_lock_set(&P, 0, 12, PID_NOTE, 72) && !pattern_lock_set(&P, 0, 0, 3, 5));
    CHECK(!pattern_lock_set(&P, 1, 12, 3, 9));   /* (another lane's: stays) */
    P.mel[0][20].flags = SF_TRIG;     /* (past LEN: stays) */
    Q = P;
    g.dir = 1;
    for (k = 0; k < 4u; k++)
        run(0, 16, &g, GK_SHIFT);    /* 4 later: 13 onto 1 */
    CHECK(trigs(&P, 0, 16, on) == 4u && on[4] && on[8] && on[12] && on[0]);
    CHECK(P.mel[0][0].vel == 77u && P.note[0][0][0] == 70u && (P.mel[0][0].flags & SF_LOCKS));
    CHECK(pattern_lock_find(&P, 0, 0, PID_NOTE) >= 0 && pattern_lock_find(&P, 0, 4, 3) >= 0);
    CHECK(pattern_lock_find(&P, 0, 12, PID_NOTE) < 0 && !(P.mel[0][12].flags & SF_LOCKS));
    CHECK(pattern_lock_find(&P, 1, 12, 3) >= 0 && (P.mel[0][20].flags & SF_TRIG));
    g.dir = -1;
    for (k = 0; k < 4u; k++)
        run(0, 16, &g, GK_SHIFT);
    CHECK(same());
    g.dir = -1;                       /* left from step 1 wraps onto LEN's last */
    run(0, 16, &g, GK_SHIFT);
    CHECK(trigs(&P, 0, 16, on) == 4u && on[15] && on[3]);
    g.dir = 1;
    run(0, 16, &g, GK_SHIFT);
    CHECK(same());

    /* REVERSE: the mirror inside LEN, locks with the steps; twice: the lane as it was */
    run(0, 16, &g, GK_REVERSE);
    CHECK(trigs(&P, 0, 16, on) == 4u && on[15] && on[11] && on[3] && P.mel[0][3].vel == 77u);
    CHECK(pattern_lock_find(&P, 0, 3, PID_NOTE) >= 0 && pattern_lock_find(&P, 0, 15, 3) >= 0);
    run(0, 16, &g, GK_REVERSE);
    CHECK(same());
    run(0, 13, &g, GK_REVERSE);      /* (an odd LEN: the middle step stays) */
    run(0, 13, &g, GK_REVERSE);
    CHECK(same());

    /* INVERT: trigs become rests, rests trigs; twice: as it was (a step turned off keeps its data, as a tap's; the
     * track's note 60 here, so the rests' notes stay too) */
    g.note = 60;
    run(0, 16, &g, GK_INVERT);
    CHECK(trigs(&P, 0, 16, on) == 12u && !on[0] && !on[12] && on[1]);
    CHECK(P.mel[0][12].vel == 77u && pattern_lock_find(&P, 0, 12, PID_NOTE) >= 0);
    run(0, 16, &g, GK_INVERT);
    CHECK(P.mel[0][1].flags == 0u);   /* (the rest it gave a trig and took back: nothing left on it) */
    CHECK(same());

    /* DENSITY: up only adds steps (a fixed seed), 0 none, 100 all; the same seed, the same steps; another seed
     * other steps */
    prev = 0;
    memset(was, 0, sizeof was);
    g.k[GK_SEED] = 37;
    for (d = 0; d <= 100u; d += 5u) {
        pattern_clear(&P);
        g.k[GK_DENSITY] = (uint8_t)d;
        fill(0, 64, &g, GT_RANDOM);
        k = trigs(&P, 0, 64, on);
        CHECK(k >= prev);
        for (s = 0; s < 64u; s++)
            CHECK(!was[s] || on[s]);  /* (a step once in stays) */
        memcpy(was, on, sizeof was);
        prev = k;
        if (!d)
            CHECK(k == 0u);
        if (d == 50u)
            CHECK(k > 16u && k < 48u);
    }
    CHECK(prev == 64u);
    g.k[GK_DENSITY] = 50;
    pattern_clear(&P);
    fill(0, 64, &g, GT_RANDOM);
    trigs(&P, 0, 64, was);
    pattern_clear(&P);
    fill(0, 64, &g, GT_RANDOM);
    trigs(&P, 0, 64, on);
    CHECK(!memcmp(on, was, 64));
    g.k[GK_SEED] = 38;
    pattern_clear(&P);
    fill(0, 64, &g, GT_RANDOM);
    trigs(&P, 0, 64, on);
    CHECK(memcmp(on, was, 64) != 0);
    pattern_clear(&P);                /* RANDOM's own ROTATE turns its roll: 3 later */
    fill(0, 16, &g, GT_RANDOM);
    trigs(&P, 0, 16, was);
    g.k[GK_RROT] = 3;
    pattern_clear(&P);
    fill(0, 16, &g, GT_RANDOM);
    trigs(&P, 0, 16, on);
    for (s = 0; s < 16u; s++)
        CHECK(on[s] == was[(s + 13u) % 16u]);
    g.k[GK_RROT] = 0;

    /* NOTES: each trig a note of the KEY's scale (C minor), from the lane's lowest note up RANGE octaves; a chord
     * keeps its shape; rests untouched; the same roll the same notes; a NOTE lock follows */
    pattern_clear(&P);
    g.k[GK_HITS] = 16;
    g.k[GK_EROT] = g.k[GK_VROT] = 0;
    g.note = 48;
    fill(0, 16, &g, GT_EUCLID);
    P.note[0][3][0] = 50;             /* a chord on step 4: D3 F3 A3 (D3 the lane's lowest) */
    P.note[0][3][1] = 53;
    P.note[0][3][2] = 57;
    P.mel[0][5].flags = 0;
    P.note[0][5][0] = 30;             /* (a rest: not a note of the lane) */
    CHECK(!pattern_lock_set(&P, 0, 7, PID_NOTE, 40));
    g.base = 0xFF;                    /* (found once: the lowest, the track's 48 on the plain steps; then kept) */
    for (h = 1; h <= 4u; h++) {
        g.scale = SCALE_MINOR;
        g.root = 0;
        g.k[GK_ROLL] = 5;
        g.k[GK_RANGE] = (uint8_t)h;
        run(0, 16, &g, GK_ROLL);
        CHECK(g.base == 48u);
        for (s = 0; s < 16u; s++) {
            int32_t lo = pattern_low_note(&P, 0, s);
            if (s == 5u) {
                CHECK(P.note[0][5][0] == 30u);
                continue;
            }
            CHECK(lo == scale_snap(SCALE_MINOR, 0, lo) && lo >= 48 && lo < 48 + 12 * (int32_t)h);
        }
        CHECK(P.note[0][3][1] - P.note[0][3][0] == 3 && P.note[0][3][2] - P.note[0][3][0] == 7);
        CHECK(lock_value(P.lock[pattern_lock_find(&P, 0, 7, PID_NOTE)]) == pattern_low_note(&P, 0, 7));
    }
    Q = P;
    run(0, 16, &g, GK_ROLL);        /* (the same roll and base: the same notes) */
    CHECK(same());
    g.k[GK_ROLL] = 6;
    run(0, 16, &g, GK_ROLL);
    CHECK(!same());
    g.scale = SCALE_OFF;              /* (OFF: the major scale, as KEYS SCALE) */
    run(0, 16, &g, GK_ROLL);
    for (s = 0; s < 16u; s++)
        if (s != 5u)
            CHECK(scale_snap(SCALE_MAJOR, 0, pattern_low_note(&P, 0, s)) == pattern_low_note(&P, 0, s));
    {                                 /* trigs with no notes: from the track's note */
        pattern_clear(&P);
        g.k[GK_HITS] = 3;
        fill(1, 8, &g, GT_EUCLID);
        for (s = 0; s < 8u; s++)
            P.note[1][s][0] = GROOVE_NOTE_NONE;
        g.note = 62;
        g.base = 0xFF;
        g.k[GK_RANGE] = 1;
        run(1, 8, &g, GK_ROLL);
        CHECK(g.base == 62u && P.note[1][3][0] >= 62u && P.note[1][3][0] < 74u && P.note[1][1][0] == GROOVE_NOTE_NONE);
    }

    /* ACCENT every 3rd note from the lane's first trig: trigs on 2 3 5 8 10 11 -> 2 and 8 accented */
    pattern_clear(&P);
    for (s = 0; s < 16u; s++)
        if (s == 1u || s == 2u || s == 4u || s == 7u || s == 9u || s == 10u)
            P.mel[0][s].flags = SF_TRIG;
    P.mel[0][3].flags = SF_ACCENT;    /* (a rest's accent: left alone) */
    g.k[GK_ACCENT] = 2;               /* (every 3rd: OFF 2 3) */
    run(0, 16, &g, GK_ACCENT);
    for (s = 0; s < 16u; s++)
        CHECK(!!(P.mel[0][s].flags & SF_ACCENT) == (s == 1u || s == 7u || s == 3u));
    g.k[GK_ACCENT] = 0;               /* OFF: the lane's trigs lose theirs */
    run(0, 16, &g, GK_ACCENT);
    for (s = 0; s < 16u; s++)
        CHECK(!!(P.mel[0][s].flags & SF_ACCENT) == (s == 3u));

    /* MUTATE: a small change (one or two steps, the trigs one more, one fewer or as many); the same seed and count,
     * the same change */
    pattern_clear(&P);
    g.k[GK_HITS] = 5;
    fill(0, 16, &g, GT_EUCLID);
    Q = P;
    g.k[GK_SEED] = 9;
    for (k = 0; k < 20u; k++) {
        uint32_t diff = 0, n0 = trigs(&P, 0, 16, was), n1;
        g.k[GK_MUTATE] = (uint8_t)k;
        run(0, 16, &g, GK_MUTATE);
        n1 = trigs(&P, 0, 16, on);
        for (s = 0; s < 16u; s++)
            diff += on[s] != was[s];
        CHECK(diff >= 1u && diff <= 2u && n1 + 1u >= n0 && n1 <= n0 + 1u);
    }
    {
        static pattern_t keep;
        keep = P;
        P = Q;
        for (k = 0; k < 20u; k++) {
            g.k[GK_MUTATE] = (uint8_t)k;
            run(0, 16, &g, GK_MUTATE);
        }
        CHECK(!memcmp(&P, &keep, sizeof P));
    }

    /* a kit lane (no notes): fills and moves work, NOTES does nothing */
    pattern_clear(&P);
    g.k[GK_HITS] = 4;
    fill(GROOVE_TRACKS + 3, 16, &g, GT_EUCLID);
    CHECK(trigs(&P, GROOVE_TRACKS + 3, 16, on) == 4u && on[0] && on[12]);
    g.dir = 1;
    run(GROOVE_TRACKS + 3, 16, &g, GK_SHIFT);
    CHECK(trigs(&P, GROOVE_TRACKS + 3, 16, on) == 4u && on[1] && on[13]);
    Q = P;
    run(GROOVE_TRACKS + 3, 16, &g, GK_ROLL);
    CHECK(same());
    CHECK(gen_hash(1, 2) == gen_hash(1, 2) && gen_hash(1, 2) != gen_hash(2, 1));
    /* HATS runs only on one KIT lane and changes only trig and velocity, with no rounding up at short LEN. */
    g.k[GK_STRONG] = 110;
    g.k[GK_SOFT] = 65;
    for (h = 1; h <= GROOVE_MAX_STEPS; h++) {
        uint32_t l = GROOVE_TRACKS + 3u;
        pattern_clear(&P);
        P.kit[0][0][0].flags = SF_TRIG;   /* other lane */
        P.kit[0][3][63].flags = SF_TRIG;
        P.kit[0][3][2].flags = SF_TRIG | SF_ACCENT;
        P.kit[0][3][2].micro = -4;
        step_set_ratchet(&P.kit[0][3][2], 3);
        CHECK(!pattern_lock_set(&P, l, 2, PID_DRUM, 7));
        Q = P;
        for (k = 0; k < 3u; k++) {    /* OFF, 35, OFF again */
            g.k[GK_HGHOST] = k == 1u ? 35 : 0;
            run(l, h, &g, GK_STRONG);
            for (s = 0; s < h; s++) {
                step_t *st = &Q.kit[0][3][s];
                if (s % 2u && k != 1u)
                    st->flags &= (uint8_t)~SF_TRIG;
                else {
                    st->flags |= SF_TRIG;
                    st->vel = (uint8_t)(s % 2u ? 35 : s % 4u ? 65 : 110);
                }
            }
            CHECK(same());
        }
        run(1, h, &g, GK_STRONG);     /* melodic lanes have NOTES instead */
        CHECK(same());
    }
    test_gen054(&g);
}
