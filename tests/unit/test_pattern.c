/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "seq/pattern.h"
#include "seq/params.h"

static pattern_t A, B;
static uint8_t buf[24576];
static pclip_t clip;

static int same(const pattern_t *a, const pattern_t *b)
{
    const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof *a; i++)
        if (x[i] != y[i])
            return 0;
    return 1;
}

void test_pattern(void)
{
    uint32_t a, b, i;
    int n;
    char t[8];

    /* conditions: A:B enumerated in one byte, both ways */
    CHECK(cond_ab(1, 2) == COND_AB && cond_ab(2, 2) == COND_AB + 1u && cond_ab(1, 3) == COND_AB + 2u);
    CHECK(cond_ab(8, 8) == COND_COUNT - 1u && cond_ab(3, 2) == COND_NONE && cond_ab(1, 9) == COND_NONE);
    for (b = 2; b <= 8; b++)
        for (a = 1; a <= b; a++) {
            uint32_t x, y;
            CHECK(cond_ab_parts(cond_ab(a, b), &x, &y) && x == a && y == b);
        }
    cond_text(cond_ab(3, 4), t);
    CHECK(t[0] == '3' && t[1] == ':' && t[2] == '4' && !t[3]);
    CHECK(arp_rate_iv(5) == 0.125f);
    CHECK_NEAR(arp_rate_iv(ARP_RATE_X1_5) * 3.0f, 2.0f, 1e-6f);

    /* the empty pattern */
    pattern_clear(&A);
    CHECK(A.trk[3].len == 16 && A.nlock == 0 && pattern_master_len(&A) == 16u);
    CHECK(!pattern_notes(&A, GROOVE_TRACKS, 0) && pattern_notes(&A, 2, 0)[0] == 60u && pattern_notes(&A, 11, 0));
    CHECK(pattern_step(&A, GROOVE_TRACKS + 11 + 3, 5) == &A.kit[1][3][5]);   /* kit slot 1, sound 3 */
    n = pattern_pack(&A, buf, sizeof buf);
    CHECK(n == (int)PATTERN_PACK_EMPTY && pattern_packed_size(&A) == n);
    {
        uint8_t e[PATTERN_PACK_EMPTY];
        CHECK(pattern_pack_empty(e) == PATTERN_PACK_EMPTY);
        for (i = 0; i < PATTERN_PACK_EMPTY; i++)
            CHECK(e[i] == buf[i]);
    }

    /* locks: sorted, found, replaced, flagged, cleared */
    CHECK(pattern_lock_set(&A, 3, 10, PID_VOL, 40) == 0);
    CHECK(pattern_lock_set(&A, 3, 2, PID_PAN, -12) == 0);
    CHECK(pattern_lock_set(&A, 1, 63, PID_VOL, PARAM_VMAX) == 0);
    CHECK(pattern_lock_set(&A, 3, 10, PID_ENGINE, PARAM_VMIN) == 0);
    CHECK(pattern_lock_set(&A, 3, 10, PID_VOL, 41) == 0);   /* replaces */
    CHECK(A.nlock == 4u);
    for (i = 1; i < A.nlock; i++)
        CHECK(LOCK_KEY(A.lock[i - 1u]) < LOCK_KEY(A.lock[i]));
    CHECK(lock_value(A.lock[pattern_lock_find(&A, 3, 10, PID_VOL)]) == 41);
    CHECK(lock_value(A.lock[pattern_lock_find(&A, 3, 10, PID_ENGINE)]) == PARAM_VMIN);
    CHECK(lock_value(A.lock[pattern_lock_find(&A, 1, 63, PID_VOL)]) == PARAM_VMAX);
    CHECK(pattern_lock_find(&A, 3, 11, PID_VOL) < 0);
    CHECK((A.mel[3][10].flags & SF_LOCKS) && (A.mel[3][2].flags & SF_LOCKS) && !(A.mel[3][3].flags & SF_LOCKS));
    CHECK(pattern_lock_count(&A, 3, -1) == 3u && pattern_lock_count(&A, 3, 10) == 2u);
    CHECK(pattern_lock_clear(&A, 3, 2, PID_PAN) == 1 && !(A.mel[3][2].flags & SF_LOCKS));
    CHECK(pattern_lock_clear(&A, 3, 2, PID_PAN) == 0);
    CHECK(pattern_lock_set(&A, GROOVE_LANES, 0, 0, 0) == -1);

    /* a busy pattern packs and unpacks to the same bytes */
    A.mel[3][10].flags |= SF_TRIG | SF_ACCENT;
    step_set_ratchet(&A.mel[3][10], 5);
    A.mel[3][10].ramp = -40;
    A.mel[3][10].micro = -7;
    A.mel[3][10].cond = (uint8_t)cond_ab(2, 4);
    A.note[3][10][1] = 64;
    A.mel[3][11].arp = ARP_MAKE(ARP_UPDOWN, 3);
    A.kit[0][4][33].flags = SF_TRIG;
    A.kit[0][4][33].prob = 35;
    A.trk[5].len = 7;
    A.trk[5].swing = 66;
    n = pattern_pack(&A, buf, sizeof buf);
    CHECK(n > (int)PATTERN_PACK_EMPTY && n == pattern_packed_size(&A));
    CHECK(pattern_unpack(&B, buf, (uint32_t)n) == 0);
    CHECK(same(&A, &B));
    CHECK(step_ratchet(&B.mel[3][10]) == 5u);
    CHECK(pattern_pack(&A, buf, (uint32_t)n - 1u) == -1);   /* too small: refused, not overrun */
    buf[4] ^= 1u;                                            /* a wrong size: refused, the pattern left empty */
    CHECK(pattern_unpack(&B, buf, (uint32_t)n) == -1 && B.nlock == 0u && !(B.mel[3][10].flags & SF_TRIG));
    buf[4] ^= 1u;
    buf[n - 1] = 0xFF;                                       /* a lock past the lanes: refused */
    CHECK(pattern_unpack(&B, buf, (uint32_t)n) == -1);

    /* a kit lane last, no locks: the exact size is enough (the bank packs into exactly that) */
    pattern_clear(&B);
    B.kit[1][10][63].flags = SF_TRIG;
    n = pattern_packed_size(&B);
    CHECK(pattern_pack(&B, buf, (uint32_t)n) == n);

    /* the lock pool fills, then refuses */
    pattern_clear(&B);
    for (i = 0; i < GROOVE_LOCKS; i++)
        CHECK(pattern_lock_set(&B, i % GROOVE_LANES, i / GROOVE_LANES, 1, (int32_t)i) == 0);
    CHECK(pattern_lock_set(&B, 29, 63, 99, 1) == -1 && B.nlock == GROOVE_LOCKS);
    n = pattern_pack(&B, buf, sizeof buf);
    CHECK(n > 0 && pattern_unpack(&A, buf, (uint32_t)n) == 0 && same(&A, &B));

    /* copy / paste: a step with its locks and notes to another step */
    pattern_clear(&A);
    A.mel[2][1].flags = SF_TRIG;
    A.mel[2][1].vel = 77;
    A.note[2][1][0] = 50;
    A.note[2][1][1] = 57;
    pattern_lock_set(&A, 2, 1, PID_PAN, 9);
    pattern_copy_steps(&A, &clip, 2, 1, 1, 1);
    CHECK(clip.nlanes == 1 && clip.nsteps == 1 && clip.nlock == 1u && clip.has_notes);
    CHECK(pattern_paste_steps(&A, &clip, 2, 40) == 0u);
    CHECK(A.mel[2][40].vel == 77 && (A.mel[2][40].flags & SF_TRIG) && A.note[2][40][1] == 57);
    CHECK(pattern_lock_find(&A, 2, 40, PID_PAN) >= 0 && (A.mel[2][40].flags & SF_LOCKS));
    /* a kit page (11 lanes x 16 steps) */
    A.kit[1][0][3].flags = SF_TRIG;
    A.kit[1][10][15].flags = SF_TRIG;
    pattern_lock_set(&A, GROOVE_TRACKS + 11 + 10, 15, KP_LEVEL, 5);
    pattern_copy_steps(&A, &clip, GROOVE_TRACKS + 11, 11, 0, 16);
    pattern_paste_steps(&A, &clip, GROOVE_TRACKS + 11, 16);
    CHECK((A.kit[1][0][19].flags & SF_TRIG) && (A.kit[1][10][31].flags & SF_TRIG));
    CHECK(pattern_lock_find(&A, GROOVE_TRACKS + 11 + 10, 31, KP_LEVEL) >= 0);
    /* pasting an empty page over it clears steps and locks */
    pattern_clear(&B);
    pattern_copy_steps(&B, &clip, GROOVE_TRACKS + 11, 11, 0, 16);
    pattern_paste_steps(&A, &clip, GROOVE_TRACKS + 11, 16);
    CHECK(!(A.kit[1][0][19].flags & SF_TRIG) && pattern_lock_find(&A, GROOVE_TRACKS + 21, 31, KP_LEVEL) < 0);

    /* double: 2x length with steps, notes and locks; over 32 stays */
    pattern_clear(&A);
    A.trk[1].len = 12;
    A.mel[1][0].flags = SF_TRIG;
    A.mel[1][11].flags = SF_TRIG;
    A.note[1][11][0] = 72;
    pattern_lock_set(&A, 1, 0, PID_VOL, 10);
    pattern_lock_set(&A, 1, 11, PID_VOL, 11);
    {
        static const uint8_t L1[1] = {1};
        CHECK(pattern_double_track(&A, 1, L1, 1) == 1 && A.trk[1].len == 24);
    }
    CHECK((A.mel[1][12].flags & SF_TRIG) && (A.mel[1][23].flags & SF_TRIG) && A.note[1][23][0] == 72);
    CHECK(lock_value(A.lock[pattern_lock_find(&A, 1, 12, PID_VOL)]) == 10);
    CHECK(lock_value(A.lock[pattern_lock_find(&A, 1, 23, PID_VOL)]) == 11 && A.nlock == 4u);
    A.trk[1].len = 40;
    {
        static const uint8_t L1[1] = {1};
        CHECK(pattern_double_track(&A, 1, L1, 1) == 0 && A.trk[1].len == 40);
    }
    pattern_clear_lane(&A, 1);
    CHECK(!(A.mel[1][0].flags & SF_TRIG) && pattern_lock_count(&A, 1, -1) == 0u);

    /* quantise: a tick (step * 24 + micro) strength % of the way to the nearest grid point; split back */
    {
        int32_t m;
        CHECK(quant_tick(103, 16, 0, 100) == 103 && quant_tick(103, 16, 1, 0) == 103);   /* OFF, 0 %: as played */
        CHECK(quant_tick(103, 16, 1, 100) == 96 && quant_tick(108, 16, 1, 100) == 96);   /* a tie: the earlier */
        CHECK(quant_tick(109, 16, 1, 100) == 120);
        CHECK(quant_tick(100, 16, 1, 50) == 98 && quant_tick(98, 16, 1, 50) == 97);     /* again: closer */
        CHECK(quant_tick(72, 16, 2, 100) == 48 && quant_tick(73, 16, 2, 100) == 96);     /* 1/8 */
        CHECK(quant_tick(40, 16, 4, 100) == 0 && quant_tick(50, 16, 4, 100) == 96);      /* 1/4 */
        CHECK(quant_split(96, 16, &m) == 4u && m == 0);
        CHECK(quant_split(100, 16, &m) == 4u && m == 4 && quant_split(108, 16, &m) == 4u && m == 12);
        CHECK(quant_split(109, 16, &m) == 5u && m == -11);                              /* past half: early */
        /* wrap at the length: the loop's end is the next step 0 */
        CHECK(quant_split(quant_tick(15 * 24 + 14, 16, 1, 100), 16, &m) == 0u && m == 0);
        CHECK(quant_split(15 * 24 + 14, 16, &m) == 0u && m == -10);
        /* an odd length: 15 steps on 1/4, step 14 is nearer the downbeat (step 0 again) than step 12 */
        CHECK(quant_tick(14 * 24, 15, 4, 100) == 360 && quant_split(360, 15, &m) == 0u && m == 0);
        CHECK(quant_tick(13 * 24 + 4, 15, 4, 100) == 288);
        /* 64 steps */
        CHECK(quant_split(quant_tick(63 * 24 + 13, 64, 1, 100), 64, &m) == 0u && m == 0);
        CHECK(quant_split(63 * 24 + 13, 64, &m) == 0u && m == -11);
        CHECK(quant_split(63 * 24 + 12, 64, &m) == 63u && m == 12);
        CHECK(quant_tick(63 * 24, 64, 4, 100) == 64 * 24);
        CHECK(quant_tick(62 * 24, 64, 4, 100) == 60 * 24);   /* (a tie: the earlier point) */
        /* before step 0 (a count-in's last half step): onto step 0 */
        CHECK(quant_tick(-5, 16, 1, 100) == 0 && quant_split(-5, 16, &m) == 0u && m == -5);
        CHECK(quant_tick(-6, 16, 1, 50) == -3);
    }
    /* a lane quantised: trigs move with their data, notes and locks; two on one step: the louder stays */
    {
        step_t *s0;
        pattern_clear(&A);
        A.trk[1].len = 16;
        s0 = pattern_step(&A, 1, 1);                   /* step 2, 3 late: onto step 1 (1/4) with its lock and note */
        s0->flags = SF_TRIG, s0->vel = 90, s0->micro = 3, s0->prob = 60;
        A.note[1][1][0] = 64;
        pattern_lock_set(&A, 1, 1, PID_FILTER, 11);
        s0 = pattern_step(&A, 1, 0);                   /* step 1: a quieter trig there: it goes, with its lock */
        s0->flags = SF_TRIG, s0->vel = 80;
        pattern_lock_set(&A, 1, 0, PID_PAN, 5);
        s0 = pattern_step(&A, 1, 2);                   /* step 3: to step 1 too (a tie goes early), quieter: gone */
        s0->flags = SF_TRIG, s0->vel = 30;
        pattern_lock_set(&A, 1, 2, PID_FILTER, 22);
        s0 = pattern_step(&A, 1, 6);                   /* step 7: to step 9 (1/4: 8), a lock on the way */
        s0->flags = SF_TRIG, s0->vel = 70, s0->micro = 1;
        pattern_lock_set(&A, 1, 6, PID_FILTER, 33);
        pattern_lock_set(&A, 2, 6, PID_FILTER, 44);    /* another lane's: stays */
        CHECK(pattern_quantize(&A, 1, 16, 0, 4, 100) == 2u);
        CHECK(A.mel[1][0].vel == 90 && A.mel[1][0].micro == 0 && A.mel[1][0].prob == 60 && A.note[1][0][0] == 64);
        CHECK((A.mel[1][0].flags & SF_TRIG) && (A.mel[1][0].flags & SF_LOCKS));
        CHECK(!(A.mel[1][1].flags & SF_TRIG) && !(A.mel[1][2].flags & SF_TRIG) && !(A.mel[1][6].flags & SF_TRIG));
        CHECK((A.mel[1][8].flags & SF_TRIG) && A.mel[1][8].vel == 70 && A.mel[1][8].micro == 0);
        CHECK(lock_value(A.lock[pattern_lock_find(&A, 1, 0, PID_FILTER)]) == 11);
        CHECK(pattern_lock_find(&A, 1, 0, PID_PAN) < 0);
        CHECK(lock_value(A.lock[pattern_lock_find(&A, 1, 8, PID_FILTER)]) == 33 && pattern_lock_count(&A, 1, -1) == 2u);
        CHECK(pattern_lock_find(&A, 2, 6, PID_FILTER) >= 0 && A.nlock == 3u);
        for (i = 1; i < A.nlock; i++)                  /* the pool still sorted */
            CHECK(LOCK_KEY(A.lock[i - 1u]) < LOCK_KEY(A.lock[i]));
        CHECK(pattern_quantize(&A, 1, 16, 0, 4, 100) == 0u && pattern_quantize(&A, 1, 16, 0, 0, 100) == 0u);
        /* only the chosen steps; a half-way move */
        pattern_clear(&A);
        A.mel[3][5].flags = SF_TRIG, A.mel[3][5].vel = 100;
        A.mel[3][9].flags = SF_TRIG, A.mel[3][9].vel = 100;
        {
            uint8_t sel[GROOVE_MAX_STEPS] = {0};
            sel[9] = 1;
            CHECK(pattern_quantize(&A, 3, 16, sel, 4, 50) == 1u);
        }
        CHECK((A.mel[3][5].flags & SF_TRIG) && (A.mel[3][8].flags & SF_TRIG) && A.mel[3][8].micro == 12);
    }
}
