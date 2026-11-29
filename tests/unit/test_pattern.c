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
    CHECK(arp_rate_hits(5) == 8u);

    /* the empty pattern */
    pattern_clear(&A);
    CHECK(A.trk[3].len == 16 && A.nlock == 0 && pattern_master_len(&A) == 16u);
    CHECK(!pattern_notes(&A, 8, 0) && pattern_notes(&A, 2, 0)[0] == 60u);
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
    CHECK(pattern_lock_set(&A, 3, 10, PID_ENGINE, -8192) == 0);
    CHECK(pattern_lock_set(&A, 3, 10, PID_VOL, 41) == 0);   /* replaces */
    CHECK(A.nlock == 4u);
    for (i = 1; i < A.nlock; i++)
        CHECK(LOCK_KEY(A.lock[i - 1u]) < LOCK_KEY(A.lock[i]));
    CHECK(lock_value(A.lock[pattern_lock_find(&A, 3, 10, PID_VOL)]) == 41);
    CHECK(lock_value(A.lock[pattern_lock_find(&A, 3, 10, PID_ENGINE)]) == -8192);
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
    CHECK(pattern_double_track(&A, 1, 1, 1) == 1 && A.trk[1].len == 24);
    CHECK((A.mel[1][12].flags & SF_TRIG) && (A.mel[1][23].flags & SF_TRIG) && A.note[1][23][0] == 72);
    CHECK(lock_value(A.lock[pattern_lock_find(&A, 1, 12, PID_VOL)]) == 10);
    CHECK(lock_value(A.lock[pattern_lock_find(&A, 1, 23, PID_VOL)]) == 11 && A.nlock == 4u);
    A.trk[1].len = 40;
    CHECK(pattern_double_track(&A, 1, 1, 1) == 0 && A.trk[1].len == 40);
    pattern_clear_lane(&A, 1);
    CHECK(!(A.mel[1][0].flags & SF_TRIG) && pattern_lock_count(&A, 1, -1) == 0u);
}
