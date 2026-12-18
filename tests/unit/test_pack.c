/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The pattern pack, PATTERN_VERSION 10 (seq/pattern.c, docs/DESIGN.md § Storage): a pattern with no mutes of its
 * own packs to version 9's very bytes but for the version (pack_v9.c, the packer of 0.3.8), version 10's mutes by
 * hand, in a fuzz and refused when broken (test_v10); a pattern whose tracks are all 1x
 * in 4/4 packs to version 8's very bytes but for the version (pack_v8.c, the packer of 0.3.6 / 0.3.7), version 9's
 * time part (SPEEDs, the time signature) by hand, in a fuzz and refused when broken (test_v9); exact round trips (a fuzz of
 * random steps, chords, locks, lengths and step-FX, and one of patterns as a hand plays them: a velocity and a
 * length most steps share, micro-timing on most, bars that come again, tracks doubled), never bigger than version
 * 7's bytes (pack_v7.c, the packer of 0.3.2 to 0.3.5) nor version 5's (fixture.c fx_pattern_v5, the packer of 0.2.x
 * / 0.3.0), every older version still read as the same pattern, refusals of cut or broken bytes, version 8's bytes
 * by hand, the sizes of a busy pattern and of a played one, what DOUBLE costs, a bank of older patterns repacked in
 * place (project_bank_repack) and a project as 0.3.5 saved it (v14_project.h). */
#include <stddef.h>
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "seq/pattern.h"
#include "seq/params.h"
#include "seq/project.h"
#include "store/projfile.h"
#include "fx/fx.h"
#include "loadtests.h"
#include "v14_project.h"

#define DOUBLE_LOFI_PC 175             /* DOUBLE on the LOFI song's first pattern: x1.71 measured (its 56 locks
                                        * double too, and locks are packed as before); x1.92 at version 7 */
static pattern_t A, B;
static uint8_t pk[GROOVE_BANK_BYTES], pk5[GROOVE_BANK_BYTES], pk2[GROOVE_BANK_BYTES], pk7[GROOVE_BANK_BYTES];
static uint8_t pk8[GROOVE_BANK_BYTES], pk9[GROOVE_BANK_BYTES], pk11[GROOVE_BANK_BYTES];

/* n bytes of this version's pack against a reference written with another version's byte: the same but that byte */
static int same_but_version(const uint8_t *now, const uint8_t *ref, uint32_t n)
{
    return n >= 3u && now[2] == PATTERN_VERSION && !memcmp(now, ref, 2) && !memcmp(now + 3, ref + 3, n - 3u);
}
static uint32_t rs = 12345u;
static uint32_t parts[5];             /* version 8's parts in the packs made: base length, velocity, length, common
                                       * fields, back-references */

static uint32_t rnd(uint32_t n)
{
    rs = rs * 1664525u + 1013904223u;
    return n ? (rs >> 8) % n : 0u;
}

/* 11 kit lanes of a 16-step KIT (every other step, some louder, an accent), 5 melodic tracks of 16 steps (track 2
 * single notes of length 4, 3 and 5 single notes, 4 three-note chords, 5 four-note chords; some velocities, some
 * micro-timing; chords: 0 makes 4 and 5 single notes too), 50 locks over four lanes (one of them wide values) */
static void busy(pattern_t *p, int chords)
{
    uint32_t k, s, t;
    pattern_clear(p);
    for (k = 0; k < 11u; k++)
        for (s = 0; s < 16u; s++)
            if ((s + k) % 2u == 0u) {
                step_t *st = &p->kit[0][k][s];
                st->flags = SF_TRIG;
                if (s % 4u == 0u)
                    st->vel = (uint8_t)(70u + k);
                if (k == 2u && s == 6u)
                    st->flags |= SF_ACCENT;
            }
    for (t = 1; t <= 5u; t++)
        for (s = 0; s < 16u; s++) {
            step_t *st = &p->mel[t][s];
            uint8_t *n = p->note[t][s];
            st->flags = SF_TRIG;
            n[0] = (uint8_t)(36u + t * 7u + (s * 5u) % 12u);
            if (chords && t == 3u)
                n[1] = (uint8_t)(n[0] + 4u), n[2] = (uint8_t)(n[0] + 7u);
            if (chords && t == 4u)
                n[1] = (uint8_t)(n[0] + 3u), n[2] = (uint8_t)(n[0] + 7u), n[3] = (uint8_t)(n[0] + 10u);
            if (t == 1u)
                st->len = 4u;
            if (t == 5u && s % 3u == 0u)
                st->micro = 3;
            if (s % 5u == 0u)
                st->vel = 90u;
        }
    for (s = 0; s < 16u; s += 2u)
        pattern_lock_set(p, GROOVE_TRACKS + 3u, s, PID_DRUM + 1u, (int32_t)(s * 3u));
    for (s = 0; s < 16u; s++)
        pattern_lock_set(p, 1u, s, PID_FILTER, (int32_t)(20u + s * 6u));
    for (s = 0; s < 16u; s += 2u) {
        pattern_lock_set(p, 3u, s, PID_FILTER, 60);
        pattern_lock_set(p, 3u, s, PID_PAN, -(int32_t)s);
    }
    for (s = 0; s < 10u; s++)
        pattern_lock_set(p, 5u, s, PID_VOL, (int32_t)(300u + s * 20u));
}

/* a random step in range (dense: every field away from its default) */
static void rnd_step(step_t *st, int dense)
{
    uint32_t f = (rnd(4) ? SF_TRIG : 0u) | (rnd(3) ? 0u : SF_ACCENT) | (rnd(3) ? 0u : rnd(8) << SF_RAT_SH);
    if (!rnd(40))
        f |= 0x40u << rnd(2);         /* (bits no flag uses: kept as they are) */
    st->flags = (uint8_t)f;
    if (dense || !rnd(3))
        st->vel = (uint8_t)(1u + rnd(127));
    if (dense || !rnd(3))
        st->len = (uint8_t)(1u + rnd(STEP_LEN_MAX));
    if (dense || !rnd(5))
        st->micro = (int8_t)((int32_t)rnd(2u * STEP_MICRO_MAX + 1u) - STEP_MICRO_MAX);
    if (dense || !rnd(5))
        st->prob = (uint8_t)rnd(101);
    if (dense || !rnd(6))
        st->cond = (uint8_t)rnd(COND_COUNT);
    if (dense || !rnd(6))
        st->ramp = (int8_t)((int32_t)rnd(201) - 100);
    if (dense || !rnd(6))
        st->arp = ARP_MAKE(rnd(ARP_MODES), rnd(ARP_RATES));
}

/* a step's notes: in its first `places` places (4: what a step held until 0.4.1, and what the older versions'
 * packers here know; 6: this version's), the rest NONE */
static uint32_t note_places = 4u;
static void rnd_notes(uint8_t *n, const uint8_t *prev, int dense)
{
    uint32_t k, c = dense ? 9u : rnd(10);
    for (k = 0; k < GROOVE_CHORD; k++)
        n[k] = GROOVE_NOTE_NONE;
    if (c == 0u) {                    /* the default */
        n[0] = 60;
    } else if (c == 1u && prev) {     /* the step before's */
        for (k = 0; k < GROOVE_CHORD; k++)
            n[k] = prev[k];
    } else if (c == 2u) {             /* none at all */
    } else if (c == 3u) {             /* a gap in the chord */
        for (k = 0; k < note_places; k++)
            n[k] = rnd(2) ? (uint8_t)rnd(128) : GROOVE_NOTE_NONE;
    } else {                          /* a list of 1..4 (1..6) */
        uint32_t m = dense ? note_places : 1u + rnd(note_places);
        for (k = 0; k < m; k++)
            n[k] = (uint8_t)rnd(128);
    }
}

/* a random pattern: dens 0..100 % of each used lane's steps, some lanes, locks and step-FX */
static void rnd_pattern(pattern_t *p, uint32_t dens, int dense)
{
    uint32_t l, s, t, i, nl;
    pattern_clear(p);
    for (t = 0; t < GROOVE_TRACKS; t++) {
        if (!rnd(3))
            p->trk[t].len = (uint8_t)(1u + rnd(GROOVE_MAX_STEPS));
        if (!rnd(4))
            p->trk[t].swing = (uint8_t)(50u + rnd(26));
        if (!rnd(4))                  /* (RESET, 0.3.2: 1..64) */
            p->trk[t].reset = (uint8_t)(1u + rnd(GROOVE_MAX_STEPS));
    }
    for (l = 0; l < GROOVE_LANES; l++) {
        uint32_t span;
        const uint8_t *prev = 0;
        if (!dense && rnd(3))
            continue;
        span = l < GROOVE_TRACKS && rnd(4) ? p->trk[l].len : GROOVE_MAX_STEPS;   /* (now and then past the end) */
        for (s = 0; s < span; s++) {
            if (!dense && rnd(100) >= dens)
                continue;
            rnd_step(pattern_step(p, l, s), dense);
            if (l < GROOVE_TRACKS) {
                rnd_notes(p->note[l][s], prev, dense);
                prev = p->note[l][s];
            }
        }
    }
    nl = dense ? GROOVE_LOCKS * 2u : rnd(4) ? rnd(120) : rnd(GROOVE_LOCKS + 40u);
    for (i = 0; i < nl && p->nlock < GROOVE_LOCKS; i++) {
        int32_t v = rnd(3) ? (int32_t)rnd(256) - 128 : (int32_t)rnd(PARAM_VMAX - PARAM_VMIN + 1) + PARAM_VMIN;
        uint32_t lane = rnd(GROOVE_LANES), step = rnd(GROOVE_MAX_STEPS);
        if (dense)
            v = (int32_t)rnd(PARAM_VMAX - PARAM_VMIN + 1) + PARAM_VMIN;
        pattern_lock_set(p, lane, step, rnd(128), v);
        if (rnd(2))                   /* (runs: the next step, the same id) */
            pattern_lock_set(p, lane, (step + 1u + rnd(3)) & 63u, LOCK_PID(p->lock[0]), v / 2);
    }
    if (dense || !rnd(3))
        for (s = 0; s < GROOVE_MAX_STEPS; s++) {
            uint32_t id, k;
            if (!dense && rnd(6))
                continue;
            id = rnd(FXP_COUNT);
            p->sfx[s].id = (uint8_t)(id + 1u);
            p->sfx[s].len = (uint8_t)(1u + rnd(255));
            for (k = 0; k < 4u; k++)
                p->sfx[s].v[k] = (uint8_t)rnd((uint32_t)(FXP_PARAMS[id][k].max - FXP_PARAMS[id][k].min) + 1u);
        }
}

/* the back-references in a pack's lanes are not told from its bytes without reading it: a pattern that packs
 * smaller than version 7 with none of the track word's parts has them */
static void parts_of(const uint8_t *b, int n, uint32_t n7)
{
    uint32_t tm = b[3] & 1u ? (uint32_t)b[4] | (uint32_t)b[5] << 8 : 0u, k, any = 0;
    for (k = 0; k < 4u; k++)
        if (tm >> (15u - k) & 1u)
            parts[k]++, any = 1;
    if (!any && (uint32_t)n < n7)
        parts[4]++;
}

/* pack, sizes agree, unpack equal, packed again the same bytes; never bigger than version 7's bytes (pack_v7.c), and
 * the same bytes but for the version when no smaller (none of version 8's parts used: each only where it is
 * smaller); version 7's bytes read back as the same pattern, and as version 6 when no RESET is on (with one, 6
 * refuses them); no bigger than version 5's (which reads back the same pattern too, but its RESETs: version 5 has
 * none; a RESET adds its byte and, the first, the mask's 2). Returns the bytes; v5, v7: those versions' */
static int round_trip(const pattern_t *p, int *v5, int *v7)
{
    static pattern_t q;
    int n = pattern_pack(p, pk, sizeof pk), m;
    uint32_t n5, n7, t, nr = 0;
    q = *p;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (q.trk[t].reset)
            q.trk[t].reset = 0, nr++;
    n5 = fx_pattern_v5(&q, pk5, sizeof pk5);
    n7 = fx_pattern_v7(p, pk7, sizeof pk7);
    CHECK(n > 0 && n == pattern_packed_size(p) && pk[2] == PATTERN_VERSION);
    CHECK(pattern_unpack(&B, pk, (uint32_t)n) == 0 && !memcmp(&B, p, sizeof B));
    {   /* (1x in 4/4, as every pattern here is: version 8's very bytes but for the version byte, never one more;
         * version 8's bytes read back as the same pattern) */
        uint32_t n8 = fx_pattern_v8(p, pk8, sizeof pk8);
        CHECK(n8 == (uint32_t)n && pk8[2] == 8u && !memcmp(pk, pk8, 2) && !memcmp(pk + 3, pk8 + 3, n8 - 3u));
        CHECK(pattern_unpack(&B, pk8, n8) == 0 && !memcmp(&B, p, sizeof B));
    }
    {   /* (no mutes of its own, as every pattern here: version 9's very bytes too) */
        uint32_t n9 = fx_pattern_v9(p, pk9, sizeof pk9);
        CHECK(n9 == (uint32_t)n && pk9[2] == 9u && same_but_version(pk, pk9, n9));
        CHECK(pattern_unpack(&B, pk9, n9) == 0 && !memcmp(&B, p, sizeof B));
    }
    {   /* (no fifth or sixth note, as every pattern here: version 11's very bytes, 0.4.1's, which read back as
         * the same pattern: pack_v11.c) */
        uint32_t n11 = fx_pattern_v11(p, pk11, sizeof pk11);
        CHECK(n11 == (uint32_t)n && pk11[2] == 11u && same_but_version(pk, pk11, n11));
        CHECK(pattern_unpack(&B, pk11, n11) == 0 && !memcmp(&B, p, sizeof B));
    }
    m = pattern_pack(&B, pk2, sizeof pk2);
    CHECK(m == n && !memcmp(pk, pk2, (size_t)n));
    CHECK(pattern_pack(p, pk2, (uint32_t)n) == n && (n < 2 || pattern_pack(p, pk2, (uint32_t)n - 1u) == -1));
    CHECK(n7 > 0u && (uint32_t)n <= n7 && pk7[2] == 7u);
    CHECK((uint32_t)n < n7 || (!memcmp(pk, pk7, 2) && !memcmp(pk + 3, pk7 + 3, n7 - 3u)));
    parts_of(pk, n, n7);
    CHECK(pattern_unpack(&B, pk7, n7) == 0 && !memcmp(&B, p, sizeof B));
    pk7[2] = 6u;
    if (!nr)
        CHECK(pattern_unpack(&B, pk7, n7) == 0 && !memcmp(&B, p, sizeof B));
    else
        CHECK(pattern_unpack(&B, pk7, n7) == -1);
    pk[2] = 7u;                       /* (version 8's parts in an older version's pack: refused, or, with none
                                       * of them in it, the same pattern) */
    CHECK(pattern_unpack(&B, pk, (uint32_t)n) == ((uint32_t)n < n7 ? -1 : 0));
    pk[2] = PATTERN_VERSION;
    CHECK(n5 > 0u && (uint32_t)n <= n5 + (nr ? 2u + nr : 0u));
    CHECK(pattern_unpack(&B, pk5, n5) == 0 && !memcmp(&B, &q, sizeof B));
    if (v5)
        *v5 = (int)n5;
    if (v7)
        *v7 = (int)n7;
    return n;
}

/* a pattern as a hand plays it (the shape of the busiest real one measured for 0.3.6: 4 bars, drums on 4 kit
 * sounds, a bass line, two melodic lines; nearly every hit at one velocity, nearly every one off the grid): every
 * track bars * 16 steps long; vary: how many hits in 16 get another velocity, and another length on the melodic lanes;
 * repeat: bars 3 and 4 are bars 1 and 2 again (a loop played twice, or DOUBLE) but for a hit in 8 */
static void played(pattern_t *p, uint32_t bars, uint32_t vary, int repeat)
{
    static const uint8_t SCALE[7] = {0, 2, 3, 5, 7, 8, 10};
    uint32_t t, s, k, len = bars * 16u, half = repeat && bars >= 2u ? len / 2u : len;
    pattern_clear(p);
    for (t = 0; t < GROOVE_TRACKS; t++)
        p->trk[t].len = (uint8_t)len;
    for (k = 0; k < 4u; k++)          /* the kit: kick, snare, two hats */
        for (s = 0; s < half; s++) {
            step_t *st = &p->kit[0][k][s];
            if (rnd(100) >= (k == 3u ? 45u : k == 2u ? 30u : 14u))
                continue;
            st->flags = SF_TRIG;
            st->vel = (uint8_t)(rnd(16) < vary ? 40u + rnd(80) : 127u);
            st->micro = (int8_t)(rnd(10) ? (int32_t)rnd(2u * STEP_MICRO_MAX) - STEP_MICRO_MAX + 1 : 0);
        }
    for (t = 1; t <= 3u; t++)         /* a bass line, two melodic lines */
        for (s = 0; s < half; s++) {
            step_t *st = &p->mel[t][s];
            if (rnd(100) >= (t == 1u ? 32u : 16u))
                continue;
            st->flags = SF_TRIG;
            st->vel = (uint8_t)(rnd(16) < vary ? 40u + rnd(80) : 127u);
            st->len = (uint8_t)(rnd(16) < vary + 4u ? 1u + rnd(40) : t == 1u ? 8u : 16u);
            st->micro = (int8_t)(rnd(10) ? (int32_t)rnd(2u * STEP_MICRO_MAX) - STEP_MICRO_MAX + 1 : 0);
            p->note[t][s][0] = (uint8_t)(24u + 12u * t + SCALE[rnd(7)]);
            if (t == 3u && !rnd(3))
                p->note[t][s][1] = (uint8_t)(p->note[t][s][0] + 7u);
        }
    if (half < len)
        for (t = 0; t < GROOVE_LANES; t++)
            for (s = 0; s < half; s++) {
                *pattern_step(p, t, s + half) = *pattern_step(p, t, s);
                if (t < GROOVE_TRACKS)
                    memcpy(p->note[t][s + half], p->note[t][s], GROOVE_CHORD);
                if (!rnd(8) && (pattern_step(p, t, s)->flags & SF_TRIG))
                    pattern_step(p, t, s + half)->vel = (uint8_t)(60u + rnd(60));
            }
}

static void test_busy(void)
{
    int n, n5, n7, n1, t, t7;
    busy(&A, 1);
    CHECK(A.nlock == 50u);
    n = round_trip(&A, &n5, &n7);
    busy(&A, 0);
    n1 = round_trip(&A, &t, &t7);
    printf("  pack: a busy pattern (11 kit lanes, 5 melodic tracks of 16 steps, 50 locks): %d B at version 5, %d B at "
           "version 7, %d B now (%d B with single notes; %d at version 7), %u copies in the bank (%u at version 7)\n",
           n5, n7, n, n1, t7, GROOVE_BANK_BYTES / (uint32_t)n, GROOVE_BANK_BYTES / (uint32_t)n7);
    CHECK(n5 == 2098 && n7 == 565 && n == 492 && t7 == 483 && n1 == 420);
    CHECK(GROOVE_BANK_BYTES / (uint32_t)n >= 64u);
    {   /* the common steps: a plain trig 1 byte, a melodic note 2 (its map 2 per 16 steps) */
        pattern_clear(&A);
        A.kit[0][0][0].flags = SF_TRIG;
        CHECK(pattern_packed_size(&A) == (int)PATTERN_PACK_EMPTY + 2 + 1 + 1);   /* (slot word, map, step) */
        pattern_clear(&A);
        A.mel[2][0].flags = SF_TRIG;
        A.note[2][0][0] = 48;
        CHECK(pattern_packed_size(&A) == (int)PATTERN_PACK_EMPTY + 2 + 2 + 2);   /* (lane word, map, step) */
        A.mel[2][1] = A.mel[2][0];
        A.note[2][1][0] = 48;         /* (the same note again: no note byte) */
        CHECK(pattern_packed_size(&A) == (int)PATTERN_PACK_EMPTY + 2 + 2 + 2 + 1);
        pattern_lock_set(&A, 2, 0, PID_FILTER, 30);
        pattern_lock_set(&A, 2, 1, PID_FILTER, 40);
        CHECK(pattern_packed_size(&A) == (int)PATTERN_PACK_EMPTY + 2 + 2 + 2 + 1 + 2 + 4 + 2);   /* (+ count, locks) */
        round_trip(&A, 0, 0);
        A.trk[2].reset = 12;          /* a RESET: its mask and a byte (0.3.2) */
        CHECK(pattern_packed_size(&A) == (int)PATTERN_PACK_EMPTY + 2 + 2 + 2 + 1 + 2 + 4 + 2 + 3);
        round_trip(&A, 0, 0);
        A.trk[5].reset = 64;
        CHECK(pattern_packed_size(&A) == (int)PATTERN_PACK_EMPTY + 2 + 2 + 2 + 1 + 2 + 4 + 2 + 4);
        round_trip(&A, 0, 0);
        A.trk[7].reset = 128;         /* (0.3.13: up to 128, the same byte: no bigger, and version 7's own bytes) */
        A.trk[9].reset = 97;
        CHECK(pattern_packed_size(&A) == (int)PATTERN_PACK_EMPTY + 2 + 2 + 2 + 1 + 2 + 4 + 2 + 6);
        round_trip(&A, 0, 0);
    }
}

static void test_fuzz(void)
{
    uint32_t it, worst = 0, sum8 = 0, sum7 = 0, sum5 = 0, k;
    for (it = 0; it < 1500u; it++) {
        int n5, n7, n;
        rnd_pattern(&A, 1u + rnd(100), it % 50u == 7u);
        n = round_trip(&A, &n5, &n7);
        sum8 += (uint32_t)n, sum7 += (uint32_t)n7, sum5 += (uint32_t)n5;
        worst = (uint32_t)n * 1000u / (uint32_t)n7 > worst ? (uint32_t)n * 1000u / (uint32_t)n7 : worst;
    }
    printf("  pack: 1500 random patterns: %u B at version 5, %u B at version 7, %u B now; the worst %u per mille of "
           "its version 7 bytes\n", sum5, sum7, sum8, worst);
    CHECK(worst <= 1000u && sum8 <= sum7);
    /* patterns as a hand plays them, 1 to 4 bars, with and without bars that come again, some with random steps,
     * locks and lengths on top: every part of version 8 is used, and often */
    for (k = 0; k < 5u; k++)
        parts[k] = 0;
    sum8 = sum7 = worst = 0;
    for (it = 0; it < 600u; it++) {
        int n7, n;
        uint32_t t, s;
        played(&A, 1u + rnd(4), rnd(6), (int)rnd(2));
        if (it % 3u == 1u) {          /* (odd lengths, a swing, a RESET, steps of every kind, some locks) */
            for (t = 0; t < 4u; t++)
                A.trk[rnd(GROOVE_TRACKS)].len = (uint8_t)(1u + rnd(GROOVE_MAX_STEPS));
            A.trk[rnd(GROOVE_TRACKS)].swing = (uint8_t)(50u + rnd(26));
            if (rnd(2))
                A.trk[rnd(GROOVE_TRACKS)].reset = (uint8_t)(1u + rnd(GROOVE_MAX_STEPS));
            for (t = 0; t < 12u; t++) {
                uint32_t l = rnd(GROOVE_LANES);
                s = rnd(GROOVE_MAX_STEPS);
                rnd_step(pattern_step(&A, l, s), !rnd(6));
                if (l < GROOVE_TRACKS)
                    rnd_notes(A.note[l][s], s ? A.note[l][s - 1u] : 0, 0);
            }
            for (t = 0; t < 20u; t++)
                pattern_lock_set(&A, rnd(GROOVE_LANES), rnd(GROOVE_MAX_STEPS), rnd(128), (int32_t)rnd(256) - 128);
        }
        if (it % 3u == 2u)            /* (every step carries a condition or a chance: the common fields' other bits) */
            for (t = 0; t < GROOVE_LANES; t++)
                for (s = 0; s < GROOVE_MAX_STEPS; s++)
                    if (pattern_step(&A, t, s)->flags & SF_TRIG) {
                        if (it % 2u)
                            pattern_step(&A, t, s)->prob = (uint8_t)(50u + rnd(50));
                        else
                            pattern_step(&A, t, s)->cond = (uint8_t)(1u + rnd(COND_COUNT - 1u));
                    }
        n = round_trip(&A, 0, &n7);
        sum8 += (uint32_t)n, sum7 += (uint32_t)n7;
        worst = (uint32_t)n * 1000u / (uint32_t)n7 > worst ? (uint32_t)n * 1000u / (uint32_t)n7 : worst;
    }
    printf("  pack: 600 played patterns: %u B at version 7, %u B now (%u per mille; the worst %u); the track base "
           "length in %u, a base velocity in %u, a base length in %u, common fields in %u\n",
           sum7, sum8, sum8 * 1000u / sum7, worst, parts[0], parts[1], parts[2], parts[3]);
    CHECK(worst <= 1000u && sum8 * 100u <= sum7 * 75u);
    CHECK(parts[0] >= 400u && parts[1] >= 400u && parts[2] >= 400u && parts[3] >= 400u);
}

/* what the busiest kind of real pattern takes, and what DOUBLE costs (0.3.6: a doubled pattern was twice the bytes
 * at version 7) */
static void test_played(void)
{
    uint8_t lanes[GROOVE_KIT_SOUNDS];
    int n, n7, d, d7, m, m7;
    uint32_t t, k;
    rs = 2026u;
    played(&A, 4, 2, 0);              /* 4 bars played through */
    n = round_trip(&A, 0, &n7);
    played(&A, 2, 2, 0);              /* 2 bars, then DOUBLE on every track: 4 bars */
    m = round_trip(&A, 0, &m7);
    for (t = 0; t < GROOVE_TRACKS; t++) {
        if (t == 0u) {
            for (k = 0; k < GROOVE_KIT_SOUNDS; k++)
                lanes[k] = (uint8_t)(GROOVE_TRACKS + k);
            CHECK(pattern_double_track(&A, t, lanes, GROOVE_KIT_SOUNDS) == 1);
        } else {
            lanes[0] = (uint8_t)t;
            CHECK(pattern_double_track(&A, t, lanes, 1) == 1);
        }
    }
    d = round_trip(&A, 0, &d7);
    printf("  pack: a played pattern of 4 bars: %d B at version 7, %d B now (%u in the bank, %u at version 7); 2 bars "
           "%d -> %d B, doubled to 4: %d -> %d B (x%.2f; version 7: %d -> %d, x%.2f)\n",
           n7, n, GROOVE_BANK_BYTES / (uint32_t)n, GROOVE_BANK_BYTES / (uint32_t)n7, m7, m, d7, d,
           (double)((float)d / (float)m), m7, d7, (double)((float)d7 / (float)m7));
    CHECK(n * 100 <= n7 * 70 && GROOVE_BANK_BYTES / (uint32_t)n >= 64u);
    /* (version 7: nearly twice. Now x1.45: a byte for each step that comes again, and the lanes' longer maps) */
    CHECK(d7 * 10 >= m7 * 19 && d * 100 <= m * 150 && d == 295 && m == 203);
    /* the LOFI load-test song's first pattern (32 steps), every track doubled: 438 -> 840 B at version 7 */
    fx_reset();
    CHECK(lt_build(&F_core, LT_LOFI) == 0);
    A = *core_pat(&F_core);
    m = round_trip(&A, 0, &m7);
    CHECK(core_double(&F_core, GROOVE_TRACKS) == GROOVE_TRACKS);
    A = *core_pat(&F_core);
    d = round_trip(&A, 0, &d7);
    printf("  pack: the LOFI song's first pattern (32 steps, 56 locks) %d -> %d B, every track doubled (112 locks) "
           "%d -> %d B: x%.2f now, x%.2f at version 7\n", m7, m, d7, d, (double)((float)d / (float)m),
           (double)((float)d7 / (float)m7));
    CHECK(m7 == 438 && d7 == 840 && d * 100 <= m * DOUBLE_LOFI_PC);
}

/* version 8's bytes by hand: what each part means, and what is refused */
static void test_v8_bytes(void)
{
    /* the tracks' base length: every track 32 long in 3 bytes (version 7: the word and 12 bytes) */
    static const uint8_t BASE9[7] = {'G', 'P', 13, 0x01, 0x00, 0x80, 32};   /* (what this version writes for it) */
    static const uint8_t BASE19[9] = {'G', 'P', 13, 0x01, 0x02, 0x80, 32, 0x80 | 12, 60};
    static const uint8_t BASE[7] = {'G', 'P', 8, 0x01, 0x00, 0x80, 32};
    /* .. and one track listed beside it: track 2, 12 steps with swing 60 */
    static const uint8_t BASE1[9] = {'G', 'P', 8, 0x01, 0x02, 0x80, 32, 0x80 | 12, 60};
    /* a base velocity 127 and micro on every step: kit slot 1's first lane, steps 1, 3 and 4: a hit at 127 with micro
     * +5; one at 90 with micro -3; the first one again (one byte: the fields of the step 2 before it) */
    static const uint8_t KIT[18] = {'G', 'P', 8, 0x09, 0x00, 0x50, 127, 0x01, 0x01, 0x00, 0x0D,
                                    0x01, 5, 0x05, 90, 0xFD, 0x22, 0};
    /* a base length 16 on a melodic lane (track 3), three notes: 48 at length 16; 50 at length 16 with a chance of 50
     * (PS_MORE: not one of the common fields); the first note's fields again with the note of the step named */
    static const uint8_t MEL[21] = {'G', 'P', 8, 0x03, 0x00, 0x20, 16, 0x04, 0x00, 0x07, 0x00,
                                    0x41, 0x80 | 48, 0x51, 0x02, 50, 0x80 | 50, 0xA2, 0, 0, 0};
    uint32_t t, i;
    uint8_t b[24];
    CHECK(pattern_unpack(&B, BASE, 7) == 0);
    for (t = 0; t < GROOVE_TRACKS; t++)
        CHECK(B.trk[t].len == 32u && !B.trk[t].swing);
    CHECK(pattern_pack(&B, pk, sizeof pk) == 7 && !memcmp(pk, BASE9, 7) && fx_pattern_v7(&B, pk7, sizeof pk7) == 18u);
    CHECK(pattern_unpack(&B, BASE1, 9) == 0 && B.trk[1].len == 12u && B.trk[1].swing == 60u && B.trk[0].len == 32u);
    CHECK(pattern_pack(&B, pk, sizeof pk) == 9 && !memcmp(pk, BASE19, 9));
    CHECK(pattern_unpack(&B, KIT, 17) == 0);
    CHECK(B.kit[0][0][0].flags == SF_TRIG && B.kit[0][0][0].vel == 127u && B.kit[0][0][0].micro == 5);
    CHECK(B.kit[0][0][2].flags == SF_TRIG && B.kit[0][0][2].vel == 90u && B.kit[0][0][2].micro == -3);
    CHECK(!memcmp(&B.kit[0][0][3], &B.kit[0][0][0], sizeof(step_t)) && B.kit[0][0][1].vel == STEP_VEL_DEFAULT);
    CHECK(pattern_unpack(&B, MEL, 18) == 0);
    CHECK(B.mel[2][0].len == 16u && B.note[2][0][0] == 48u && B.mel[2][0].prob == 100u);
    CHECK(B.mel[2][1].len == 16u && B.note[2][1][0] == 50u && B.mel[2][1].prob == 50u);
    CHECK(!memcmp(&B.mel[2][2], &B.mel[2][0], sizeof(step_t)) && B.note[2][2][0] == 48u && B.mel[2][3].len == 6u);
    /* refused, whole (the pattern left empty): */
    memcpy(b, BASE, 7), b[4] = b[5] = 0;          /* a track word of 0: kept for a later version */
    CHECK(pattern_unpack(&B, b, 7) == -1 && B.trk[0].len == 16u);
    memcpy(b, BASE, 7), b[6] = 0;                 /* a base track length of 0, of 65 */
    CHECK(pattern_unpack(&B, b, 7) == -1);
    b[6] = 65;
    CHECK(pattern_unpack(&B, b, 7) == -1);
    memcpy(b, BASE, 7), b[2] = 7;                 /* version 7 with a bit of 8's in its track word */
    CHECK(pattern_unpack(&B, b, 7) == -1);
    CHECK(pattern_unpack(&B, BASE, 6) == -1);     /* (cut before the byte) */
    for (i = 0; i < 4u; i++) {                    /* a base velocity of 0 or 128; common fields: none, a bit past */
        static const uint8_t AT[4] = {6, 6, 7, 7}, V[4] = {0, 128, 0, 0x20};
        memcpy(b, KIT, 17), b[AT[i]] = V[i];
        CHECK(pattern_unpack(&B, b, 17) == -1);
    }
    memcpy(b, MEL, 18), b[6] = 0;                 /* a base length of 0, of 129 */
    CHECK(pattern_unpack(&B, b, 18) == -1);
    b[6] = 129;
    CHECK(pattern_unpack(&B, b, 18) == -1);
    memcpy(b, KIT, 17), b[11] = 0x21;             /* a back-reference with no step before it */
    CHECK(pattern_unpack(&B, b, 17) == -1);
    memcpy(b, KIT, 17), b[16] = 0x23;             /* .. to the third before, of two */
    CHECK(pattern_unpack(&B, b, 17) == -1);
    memcpy(b, KIT, 17), b[16] = 0x62;             /* .. with notes on a kit lane */
    CHECK(pattern_unpack(&B, b, 17) == -1);
    memcpy(b, KIT, 17), b[2] = 7, b[5] = 0;       /* .. in a version 7 pack (its track word of 0: refused anyway) */
    CHECK(pattern_unpack(&B, b, 17) == -1);
    memcpy(b, MEL, 18), b[17] = 0xA1;             /* (the step just before it named instead: its fields, its note) */
    CHECK(pattern_unpack(&B, b, 18) == 0 && B.note[2][2][0] == 50u && B.mel[2][2].prob == 50u);
    memcpy(b, KIT, 17), b[13] = 0x15, b[14] = 0x01;   /* PS_MORE naming a field the common mask already carries */
    CHECK(pattern_unpack(&B, b, 17) == -1);
    /* a back-reference in an older pack: version 7's reader refused that presence byte, and this one still does */
    {
        static const uint8_t OLD[10] = {'G', 'P', 7, 0x08, 0x01, 0x00, 0x03, 0x01, 0x21, 0};
        CHECK(pattern_unpack(&B, OLD, 9) == -1);
        memcpy(b, OLD, 9), b[2] = 8;
        CHECK(pattern_unpack(&B, b, 9) == 0 && B.kit[0][0][1].flags == SF_TRIG);
    }
}

/* an empty pattern's bytes as PATTERN_VERSION ver wrote them when it was visited: 4 B at 6 and 7 (the bare header),
 * 42 at 5, 44 at 4 and before (an 8-track header: what a project of 0.2.x holds for every pattern looked at) */
static uint32_t empty_as(uint32_t ver, uint8_t *out)
{
    static pattern_t e;
    uint32_t n;
    pattern_clear(&e);
    if (ver >= 6u) {
        n = fx_pattern_v7(&e, out, 64);
    } else {
        n = fx_pattern_v5(&e, out, 64);
        if (ver < 5u)
            n = fx_pattern_v4(out, n, pk2), memcpy(out, pk2, n);
    }
    out[2] = (uint8_t)ver;
    return n;
}

/* a version 2 pattern that is nothing but nsfx step-FX entries (5 bytes each then, 7 now): the one kind of older
 * pattern that takes more bytes in this version (from 21 entries on) */
static uint32_t sfx_v2(uint32_t nsfx, uint8_t *out)
{
    uint32_t n = empty_as(2, out), i;
    for (i = 0; i < nsfx; i++) {
        out[n++] = (uint8_t)(2u * i), out[n++] = (uint8_t)(1u + i % 16u), out[n++] = 4;
        out[n++] = 100, out[n++] = 128;
    }
    out[4] = (uint8_t)n, out[5] = (uint8_t)(n >> 8);
    out[8] = (uint8_t)nsfx, out[9] = 0;
    return n;
}

/* The bank of an older project with patterns that were visited and left empty, beside ones with content (0.3.6's
 * first build left every such empty one as it was, 4 to 44 B in its old version: the repack asked the packer for
 * 0 bytes, which it refuses. Found on a real project of 0.2.x, 15 of its 16 patterns visited and empty). Through
 * the repack alone, then as a version 14 file and as a version 10 file through the load: every empty one takes no
 * bytes, every entry is this version's, each pattern is the one it was and packs back to its bytes (what
 * r10.groove_mkload --check asks), the tail is zero and a second repack finds nothing. And the pattern that grows:
 * packed again when the bank has room, left as it is (still read) when it has none */
static void test_repack_empty(void)
{
    static project_t P, Q;
    static pattern_t pat[3], x;
    static uint8_t blob[sizeof(project_t)];
    static const uint8_t EMPTY[8][2] = {{1, 7}, {2, 6}, {3, 5}, {4, 4}, {5, 3}, {6, 2}, {40, 4}, {63, 4}};
    static const uint8_t LEN[8] = {4, 4, 42, 44, 44, 44, 44, 44};
    static const uint8_t FULL[3] = {0, 7, 9};
    uint32_t i, k, n, len, used0, pass, way;
    busy(&pat[0], 1);                 /* (as version 7 wrote it) */
    rnd_pattern(&pat[1], 30u, 0);     /* (as version 5) */
    busy(&pat[2], 0);                 /* (as version 4: 8 tracks) */
    for (k = 0; k < GROOVE_TRACKS; k++)
        pat[1].trk[k].reset = 0;
    for (way = 0; way < 3u; way++) {  /* the repack alone; a version 14 file loaded; a version 10 file loaded */
        project_defaults(&P);
        CHECK(project_bank_put(&P, FULL[0], pk7, fx_pattern_v7(&pat[0], pk7, sizeof pk7)) == 0);
        CHECK(project_bank_put(&P, FULL[1], pk5, fx_pattern_v5(&pat[1], pk5, sizeof pk5)) == 0);
        n = fx_pattern_v4(pk5, fx_pattern_v5(&pat[2], pk5, sizeof pk5), pk2);
        CHECK(n > 0u && project_bank_put(&P, FULL[2], pk2, n) == 0);
        for (i = 0; i < 8u; i++) {
            n = empty_as(EMPTY[i][1], pk);
            CHECK(n == LEN[i] && pk[2] == EMPTY[i][1] && pattern_unpack(&x, pk, n) == 0);
            CHECK(project_bank_put(&P, EMPTY[i][0], pk, n) == 0);
        }
        n = sfx_v2(30, pk);           /* 194 B then, 215 now */
        CHECK(n == 194u && pattern_unpack(&x, pk, n) == 0 && pattern_packed_size(&x) == 215);
        CHECK(project_bank_put(&P, 20, pk, n) == 0);
        used0 = project_bank_used(&P);
        CHECK(fx_bank_old(&P) == 12u);
        if (way == 0u) {
            CHECK(project_bank_repack(&P, &B) == 12u);
        } else {
            P.version = 14u;
            len = projfile_len(&P);
            memcpy(blob, &P, len);
            if (way == 2u) {          /* (version 10: this layout without the chain, the bank its bytes lower) */
                n = (uint32_t)sizeof(project_chain_t);
                memmove(blob + offsetof(project_t, chain), blob + offsetof(project_t, bank), used0);
                len -= n + PROJECT_NAME;
                blob[offsetof(project_t, version)] = 10;
                blob[offsetof(project_t, size)] = (uint8_t)((PROJFILE_V13_BYTES - n) & 255u);
                blob[offsetof(project_t, size) + 1] = (uint8_t)((PROJFILE_V13_BYTES - n) >> 8);
            } else {
                uint32_t size = PROJECT_BYTES - PROJECT_NAME;
                blob[offsetof(project_t, size)] = (uint8_t)size;
                blob[offsetof(project_t, size) + 1] = (uint8_t)(size >> 8);
                memmove(blob + offsetof(project_t, name), blob + offsetof(project_t, bank), used0);
                len -= PROJECT_NAME;
            }
            CHECK(projfile_check(blob, len) == 0 && projfile_read(&Q, blob, len) == 0);
            CHECK(Q.version == PROJECT_VERSION && project_bank_used(&Q) == used0 && fx_bank_old(&Q) == 12u);
            fx_reset();
            memcpy(&F_prj, &Q, sizeof Q);
            core_reload(&F_core);
            memcpy(&P, &F_prj, sizeof P);
            CHECK(project_valid(&P));
        }
        CHECK(fx_bank_old(&P) == 0u);
        for (i = 0; i < 8u; i++)
            CHECK(P.bank_len[EMPTY[i][0]] == 0u);
        for (i = 0, n = 0; i < GROOVE_PATTERNS; i++) {   /* (every entry: this version's, the bytes it packs to) */
            /* (0.4.0: the repack alone leaves the last version with no sounds behind the pattern, 10, this one's
             * bytes but for the number; a load then gives each its sounds and makes it this version's) */
            const uint8_t *b = sset_bank_pattern(&P, i, &len);
            if (!len)
                continue;
            n++;
            CHECK(b[2] == (way ? PATTERN_VERSION : PATTERN_LEGACY) && pattern_unpack(&x, b, len) == 0);
            CHECK(pattern_pack(&x, pk, sizeof pk) == (int)len && !memcmp(pk, b, 2) && !memcmp(pk + 3, b + 3, len - 3u));
            for (k = 0; k < 3u; k++)
                if (i == FULL[k])
                    CHECK(!memcmp(&x, &pat[k], sizeof x));
            if (i == 20u)
                CHECK(pattern_sfx_count(&x) == 30u && len == 215u);
        }
        CHECK(n == 4u && project_bank_used(&P) < used0);
        for (k = project_bank_used(&P); k < used0; k++)
            if (P.bank[k])
                break;
        CHECK(k == used0);
        CHECK(project_bank_repack(&P, &B) == 0u);
        if (!way)
            printf("  pack: an older bank with 8 visited empty patterns (4 to 44 B each) repacked: %u -> %u B\n", used0,
                   project_bank_used(&P));
    }
    /* the one that grows, the bank with no room for it: it stays as it is and still reads; with room, it is packed */
    for (pass = 0; pass < 2u; pass++) {
        project_defaults(&P);
        n = sfx_v2(30, pk);
        CHECK(project_bank_put(&P, 3, pk, n) == 0);
        memset(pk2, 0, sizeof pk2);   /* (bytes no pattern has: kept) */
        CHECK(project_bank_put(&P, 9, pk2, GROOVE_BANK_BYTES - n - (pass ? 21u : 20u)) == 0);
        CHECK(project_bank_repack(&P, &B) == pass);
        CHECK(P.bank_len[3] == (pass ? 215u : 194u) && fx_bank_old(&P) == 1u - pass);
        {   /* (the entry first, then its length read: in one argument list the order is the compiler's choice, and
             * gcc on x86-64 read the length before the call that sets it) */
            const uint8_t *b = project_bank_get(&P, 3, &len);
            CHECK(len == P.bank_len[3] && pattern_unpack(&x, b, len) == 0 && pattern_sfx_count(&x) == 30u);
        }
        CHECK(P.bank_len[9] == GROOVE_BANK_BYTES - n - (pass ? 21u : 20u) && !P.bank[P.bank_len[3]]);
    }
}

/* a project as 0.3.5 saved it (v14_project.h: SOUL, version 14, its patterns in version 7): it loads as this version's,
 * the bank repacked by the load, each pattern the one it was and no entry bigger; older firmware's reader refuses
 * this version's file (the check 0.3.5 makes, which this build makes the same way for a version after its own) */
static void test_v14(void)
{
    static project_t P, Q;
    static pattern_t x, y;
    uint32_t i, used7, l1, l2, n = 0, pl[3] = {0, 0, 0}, sets = 0;
    CHECK(V14_PROJECT[4] == 14u && !V14_PROJECT[5] && projfile_check(V14_PROJECT, V14_PROJECT_BYTES) == 0);
    CHECK(projfile_read(&P, V14_PROJECT, V14_PROJECT_BYTES) == 0 && P.version == PROJECT_VERSION);
    CHECK(P.size == sizeof P && projfile_len(&P) == V14_PROJECT_BYTES + PROJECT_NAME);   /* (the bank as it was: the load repacks) */
    used7 = project_bank_used(&P);
    CHECK(used7 == 1915u && P.bank[2] == 7u);
    fx_reset();
    memcpy(&F_prj, &P, sizeof P);
    core_reload(&F_core);
    CHECK(project_valid(&F_prj) && fx_bank_old(&F_prj) == 0u && !F_core.legacy);
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        /* (0.4.0: the pattern's bytes; behind them its sounds, the project's one set: the first pattern holds it
         * written out, the others name that pattern) */
        const uint8_t *a = project_bank_get(&P, i, &l1), *b = sset_bank_pattern(&F_prj, i, &l2);
        uint32_t sb, ref, kind = core_set_kind(&F_core, i, &sb, &ref);
        CHECK(l2 <= l1 && (!l1) == (!l2));
        if (!l1)
            continue;
        pl[n < 3u ? n : 2u] = l2;
        CHECK(a[2] == 7u && b[2] == PATTERN_VERSION);
        CHECK(pattern_unpack(&x, a, l1) == 0 && pattern_unpack(&y, b, l2) == 0 && !memcmp(&x, &y, sizeof x));
        CHECK(n ? kind == SSK_REF && ref == 0u && sb == 1u : kind == SSK_LIT && sb > 100u);
        if (!n)
            sets = sb;
        n++;
    }
    CHECK(n == 3u && pl[0] < 725u && pl[1] < 793u && pl[2] < 397u);
    printf("  pack: a project 0.3.5 saved (SOUL): bank %u B, repacked %u B (its patterns 725, 793, 397 -> %u, %u, "
           "%u; its one sound set written out once, %u B, and named twice, 1 B each)\n", used7,
           project_bank_used(&F_prj), pl[0], pl[1], pl[2], sets);
    /* saved again it is this version's, which reads back the same; with the version one more (a later firmware's
     * file, as this one's is to 0.3.5) it is refused as another version's: -2, "OLD PROJECT", nothing loaded */
    l1 = projfile_len(&F_prj);
    CHECK(((const uint8_t *)&F_prj)[4] == PROJECT_VERSION && projfile_read(&Q, (const uint8_t *)&F_prj, l1) == 0);
    CHECK(!memcmp(&Q, &F_prj, l1));
    memcpy(&Q, &F_prj, l1);
    Q.version = PROJECT_VERSION + 1u;
    CHECK(projfile_check((const uint8_t *)&Q, l1) == -2);
    Q.version = 14u, Q.size = (uint16_t)(sizeof Q - 1u);   /* (a 14 of another size: refused too) */
    CHECK(projfile_check((const uint8_t *)&Q, l1) == -2);
}

/* Version 9's time part (0.3.8): the tracks' SPEEDs and the time signature behind a zero track word, by hand, in a
 * fuzz against version 8's packer (the same pattern without them: its bytes and the part's own, never more), and
 * what the reader refuses */
static void test_v9(void)
{
    /* 7/8 alone: the zero track word, x = XT_SIG, BEATS - 1 = 6 | UNIT /8 (1) << 4 */
    static const uint8_t SIG[8] = {'G', 'P', 9, 0x01, 0, 0, 0x02, 0x16};
    /* track 3 at 2x (id 6) alone: x = XT_SPD, the mask, the id */
    static const uint8_t SPD[10] = {'G', 'P', 9, 0x01, 0, 0, 0x04, 0x04, 0x00, 6};
    /* 3/4, tracks 1 and 12 at 1/2x (3) and 3/2x (5), and a track word after them: track 2 is 12 steps long */
    static const uint8_t ALL[16] = {'G', 'P', 9, 0x01, 0, 0, 0x07, 0x02, 0x01, 0x08, 3, 5, 0x02, 0x00, 12, 0};
    static const uint8_t BAD[][12] = {
        {'G', 'P', 8, 0x01, 0, 0, 0x02, 0x16},             /* a zero track word at version 8: refused as ever */
        {'G', 'P', 9, 0x01, 0, 0, 0x00, 0x16},             /* x of nothing */
        {'G', 'P', 9, 0x01, 0, 0, 0x0A, 0x16},             /* a bit of x version 9 has not (10's mutes) */
        {'G', 'P', 9, 0x01, 0, 0, 0x02, 0x36},             /* UNIT 3 */
        {'G', 'P', 9, 0x01, 0, 0, 0x02, 0x56},             /* the signature's top bits */
        {'G', 'P', 9, 0x01, 0, 0, 0x04, 0x00, 0x00, 6},    /* a speed mask of no track */
        {'G', 'P', 9, 0x01, 0, 0, 0x04, 0x00, 0x10, 6},    /* .. of a track past 12 */
        {'G', 'P', 9, 0x01, 0, 0, 0x04, 0x04, 0x00, 0},    /* speed id 0 (1x is never written) */
        {'G', 'P', 9, 0x01, 0, 0, 0x04, 0x04, 0x00, 7},    /* .. past the last */
        {'G', 'P', 9, 0x01, 0, 0, 0x03, 0x16, 0x00, 0x00}, /* XT_TRK and a zero track word again */
    };
    static const uint8_t BADN[] = {8, 8, 8, 8, 8, 10, 10, 10, 10, 10};
    static pattern_t C;
    uint32_t i, t, k, more = 0, tot8 = 0, tot9 = 0;
    int n;
    CHECK(pattern_unpack(&B, SIG, 8) == 0 && B.beats == 7u && B.unit == SIG_8 && pattern_bar(&B) == 14u);
    CHECK(pattern_pack(&B, pk, sizeof pk) == 8 && same_but_version(pk, SIG, 8) && pattern_packed_size(&B) == 8);
    CHECK(pattern_blank(&B));         /* (a signature alone: nothing written) */
    CHECK(pattern_unpack(&B, SPD, 10) == 0 && B.trk[2].speed == SPD_2 && !B.trk[1].speed && pattern_sig_plain(&B));
    CHECK(pattern_pack(&B, pk, sizeof pk) == 10 && same_but_version(pk, SPD, 10) && !pattern_blank(&B));
    CHECK(pattern_unpack(&B, ALL, 15) == 0 && B.beats == 3u && B.unit == SIG_4 && B.trk[0].speed == SPD_1_2
          && B.trk[11].speed == SPD_3_2 && B.trk[1].len == 12u && B.trk[0].len == 16u);
    CHECK(pattern_pack(&B, pk, sizeof pk) == 15 && same_but_version(pk, ALL, 15));
    for (k = 0; k < 15u; k++)         /* (every cut of it: refused) */
        CHECK(pattern_unpack(&B, ALL, k) == (k ? -1 : 0));
    for (i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
        CHECK(pattern_unpack(&B, BAD[i], BADN[i]) == -1 && pattern_blank(&B) && pattern_sig_plain(&B));
    pattern_clear(&A);
    CHECK(pattern_blank(&A) && pattern_bar(&A) == 16u && pattern_beat(&A) == 4u);
    A.trk[4].len = 12;
    CHECK(!pattern_blank(&A));
    /* the fuzz: random and played patterns with speeds on some tracks and a signature: exact round trips, the same
     * bytes packed again, and the size is version 8's for the pattern without them plus the part's own bytes (3,
     * a signature's 1, the speeds' 2 and 1 each) */
    for (i = 0; i < 500u; i++) {
        uint32_t ns = 0, sig = 0, n8;
        if (i & 1u)
            rnd_pattern(&A, 2u + rnd(40), 0);
        else
            played(&A, 1u + rnd(4), rnd(6), (int)rnd(2));
        C = A;                        /* (1x in 4/4: what version 8 knew) */
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (!rnd(3))
                A.trk[t].speed = (uint8_t)(1u + rnd(SPD_COUNT - 1u)), ns++;
        if (rnd(3)) {
            A.beats = (uint8_t)(1u + rnd(SIG_BEATS_MAX));
            A.unit = (uint8_t)rnd(SIG_UNITS);
            sig = !pattern_sig_plain(&A);
        }
        n = pattern_pack(&A, pk, sizeof pk);
        n8 = fx_pattern_v8(&C, pk8, sizeof pk8);
        CHECK(n > 0 && n == pattern_packed_size(&A) && n8 > 0u);
        CHECK((uint32_t)n == n8 + (ns || sig ? 3u + sig + (ns ? 2u + ns : 0u) : 0u));
        CHECK(pattern_unpack(&B, pk, (uint32_t)n) == 0 && !memcmp(&B, &A, sizeof B));
        CHECK(pattern_pack(&B, pk2, sizeof pk2) == n && !memcmp(pk, pk2, (size_t)n));
        CHECK(pattern_unpack(&B, pk8, n8) == 0 && !memcmp(&B, &C, sizeof B));   /* (version 8's: 1x, 4/4) */
        if (ns || sig) {              /* (an older reader refuses the part: never a 2x track read as 1x) */
            pk[2] = 8u;
            CHECK(pattern_unpack(&B, pk, (uint32_t)n) == -1);
            more++;
        }
        tot8 += n8, tot9 += (uint32_t)n;
    }
    CHECK(more > 300u);
    printf("  pack: 500 patterns, %u with a SPEED or a time signature: %u B at version 8 without them, %u B now\n",
           more, tot8, tot9);
}

/* version 10's mutes (0.3.9): by hand, what is refused, and a fuzz against the frozen packer of 0.3.8 (pack_v9.c) */
static void test_v10(void)
{
    /* track 3 muted alone: the zero track word, x = XT_MUT, the word */
    static const uint8_t TRK[9] = {'G', 'P', 13, 0x01, 0, 0, 0x08, 0x04, 0x00};
    /* 7/8; tracks 1 and 12 muted; kit slot 1's sounds 1 and 11, slot 2's sound 3 (the word's bits 12 and 13) */
    static const uint8_t ALL[14] = {'G', 'P', 13, 0x01, 0, 0, 0x0A, 0x16, 0x01, 0x38, 0x01, 0x04, 0x04, 0x00};
    /* kit slot 2's sound 1 alone (no track muted: the word is its bit 13), and a track word after it: track 2 is
     * 12 steps long */
    static const uint8_t KIT2[14] = {'G', 'P', 13, 0x01, 0, 0, 0x09, 0x00, 0x20, 0x01, 0x00, 0x02, 0x00, 12};
    static const uint8_t BAD[][12] = {
        {'G', 'P', 9, 0x01, 0, 0, 0x08, 0x04, 0x00},              /* the mutes in a version 9 pack */
        {'G', 'P', 10, 0x01, 0, 0, 0x08, 0x00, 0x00},             /* a word of nothing */
        {'G', 'P', 10, 0x01, 0, 0, 0x08, 0x04, 0x40},             /* its top bits */
        {'G', 'P', 10, 0x01, 0, 0, 0x08, 0x04, 0x80},
        {'G', 'P', 10, 0x01, 0, 0, 0x08, 0x00, 0x10, 0x00, 0x00}, /* a kit slot's word named and nothing in it */
        {'G', 'P', 10, 0x01, 0, 0, 0x08, 0x00, 0x10, 0x00, 0x08}, /* .. a sound past its 11 */
        {'G', 'P', 10, 0x01, 0, 0, 0x18, 0x04, 0x00},             /* a bit of x no version has */
        {'G', 'P', 10, 0x01, 0, 0, 0x08, 0x00, 0x30, 0x01, 0x00}, /* cut before the second kit word */
    };
    static const uint8_t BADN[] = {9, 9, 9, 9, 11, 11, 9, 11};
    static pattern_t C;
    uint32_t i, t, k, more = 0, tot9 = 0, tot10 = 0;
    int n;
    CHECK(pattern_unpack(&B, TRK, 9) == 0 && B.mute == 4u && !B.kmute[0] && !B.kmute[1] && pattern_sig_plain(&B));
    CHECK(pattern_pack(&B, pk, sizeof pk) == 9 && !memcmp(pk, TRK, 9) && pattern_packed_size(&B) == 9);
    CHECK(pattern_blank(&B));         /* (mutes alone: nothing written; the bank keeps no bytes for it) */
    CHECK(pattern_unpack(&B, ALL, 14) == 0 && B.mute == 0x801u && B.kmute[0] == 0x401u && B.kmute[1] == 4u);
    CHECK(B.beats == 7u && B.unit == SIG_8 && pattern_blank(&B));
    CHECK(pattern_pack(&B, pk, sizeof pk) == 14 && !memcmp(pk, ALL, 14));
    for (k = 0; k < 14u; k++)         /* (every cut of it: refused) */
        CHECK(pattern_unpack(&B, ALL, k) == (k ? -1 : 0));
    CHECK(pattern_unpack(&B, KIT2, 14) == 0 && !B.mute && !B.kmute[0] && B.kmute[1] == 1u && B.trk[1].len == 12u);
    CHECK(pattern_pack(&B, pk, sizeof pk) == 14 && !memcmp(pk, KIT2, 14) && !pattern_blank(&B));
    for (i = 0; i < sizeof BAD / sizeof BAD[0]; i++)
        CHECK(pattern_unpack(&B, BAD[i], BADN[i]) == -1 && pattern_blank(&B) && !B.mute && !B.kmute[0] && !B.kmute[1]);
    pattern_clear(&A);
    A.mute = 0xF000u, A.kmute[0] = 0x0800u;   /* (bits no track or sound has: not mutes, nothing written) */
    CHECK(pattern_pack(&A, pk, sizeof pk) == (int)PATTERN_PACK_EMPTY);
    /* the fuzz: random and played patterns, a third with speeds, most with a signature; without mutes: version
     * 9's very bytes but for the version byte. With mutes: exact round trips, the same bytes packed again, and
     * the size is version 9's plus the mutes' own bytes: 2 for the word (5 when the pattern had no time part: its
     * two zero bytes and x come with it), 2 for each kit slot's */
    for (i = 0; i < 600u; i++) {
        uint32_t n9, nk = 0, any, timed = 0;
        if (i & 1u)
            rnd_pattern(&A, 2u + rnd(40), 0);
        else
            played(&A, 1u + rnd(4), rnd(6), (int)rnd(2));
        if (!rnd(3))
            for (t = 0; t < GROOVE_TRACKS; t++)
                if (!rnd(3))
                    A.trk[t].speed = (uint8_t)(1u + rnd(SPD_COUNT - 1u)), timed = 1;
        if (rnd(2)) {
            A.beats = (uint8_t)(1u + rnd(SIG_BEATS_MAX));
            A.unit = (uint8_t)rnd(SIG_UNITS);
            timed |= !pattern_sig_plain(&A);
        }
        C = A;                        /* (no mutes of its own: what version 9 knew) */
        n9 = fx_pattern_v9(&C, pk9, sizeof pk9);
        n = pattern_pack(&C, pk, sizeof pk);
        CHECK(n9 > 0u && (uint32_t)n == n9 && pk9[2] == 9u && same_but_version(pk, pk9, n9));
        CHECK(pattern_unpack(&B, pk9, n9) == 0 && !memcmp(&B, &C, sizeof B));   /* (version 9's: no mutes) */
        if (rnd(4))
            A.mute = (uint16_t)(rnd(2) ? rnd(1u << GROOVE_TRACKS) : 1u << rnd(GROOVE_TRACKS));
        for (k = 0; k < GROOVE_KIT_SLOTS; k++)
            if (!rnd(3))
                A.kmute[k] = (uint16_t)(1u + rnd((1u << GROOVE_KIT_SOUNDS) - 1u)), nk++;
        any = A.mute || nk;
        n = pattern_pack(&A, pk, sizeof pk);
        CHECK(n > 0 && n == pattern_packed_size(&A));
        CHECK((uint32_t)n == n9 + (any ? (timed ? 2u : 5u) + 2u * nk : 0u));
        CHECK(pattern_unpack(&B, pk, (uint32_t)n) == 0 && !memcmp(&B, &A, sizeof B));
        CHECK(pattern_pack(&B, pk2, sizeof pk2) == n && !memcmp(pk, pk2, (size_t)n));
        CHECK(pattern_pack(&A, pk2, (uint32_t)n) == n && pattern_pack(&A, pk2, (uint32_t)n - 1u) == -1);
        CHECK(pattern_blank(&A) == pattern_blank(&C));   /* (the mutes do not make a pattern written) */
        if (any) {                    /* (0.3.8's reader refuses the part: never a pattern's mutes dropped unseen) */
            pk[2] = 9u;
            CHECK(pattern_unpack(&B, pk, (uint32_t)n) == -1);
            more++;
        }
        tot9 += n9, tot10 += (uint32_t)n;
    }
    CHECK(more > 400u);
    printf("  pack: 600 patterns, %u with mutes of their own: %u B at version 9 without them, %u B now\n", more,
           tot9, tot10);
}

/* cut short, a step past the lanes, broken bytes: refused (and the pattern left empty), never read past the end */
/* version 12 (0.4.2): a step's six notes. By hand: a list runs to 6, a gap in places 1..4 is the 4 raw bytes it
 * always was, a gap with a fifth or sixth note the mask byte and its notes; what is refused; then a fuzz of patterns
 * with up to six notes a step (the patterns of four are round_trip's, against version 11's bytes), and a version 11
 * pattern as 0.4.1 packed it read as this one: the same pattern, its fifth and sixth places empty */
static uint32_t notes_bytes(const uint8_t *six, uint8_t *out)
{
    int n;
    uint32_t k;
    pattern_clear(&A);
    A.mel[2][0].flags = SF_TRIG;
    memcpy(A.note[2][0], six, GROOVE_CHORD);
    n = pattern_pack(&A, pk, sizeof pk);
    CHECK(n >= 9 && pattern_unpack(&B, pk, (uint32_t)n) == 0 && !memcmp(&A, &B, sizeof A));
    /* 'G' 'P' 12 H, the lane word, the map's 2 bytes, the step's presence byte, then its notes */
    for (k = 9; k < (uint32_t)n; k++)
        out[k - 9u] = pk[k];
    return (uint32_t)n - 9u;
}

static void test_v12(void)
{
    static const uint8_t NN = GROOVE_NOTE_NONE;
    static const struct { uint8_t six[6], n, b[6]; } H[] = {
        {{48, 55, 60, 64, 67, NN}, 5, {48, 55, 60, 64, 67 | 0x80}},            /* a list of five */
        {{48, 55, 60, 64, 67, 72}, 6, {48, 55, 60, 64, 67, 72 | 0x80}},        /* .. of six */
        {{48, NN, 60, NN, NN, NN}, 4, {48, NN, 60, NN}},                       /* a gap: raw, as version 11 */
        {{NN, NN, NN, NN, NN, NN}, 4, {NN, NN, NN, NN}},                       /* none at all: raw too */
        {{48, NN, 60, NN, 67, NN}, 4, {0x80 | 0x15, 48, 60, 67}},              /* a gap and a fifth note: the mask */
        {{48, 55, 60, 64, NN, 72}, 6, {0x80 | 0x2F, 48, 55, 60, 64, 72}},      /* five with the gap at the fifth */
        {{NN, NN, NN, NN, NN, 72}, 2, {0x80 | 0x20, 72}}};
    uint8_t got[16];
    uint32_t i, it, k, sum = 0, six = 0;
    int n;
    CHECK(GROOVE_CHORD == 6u && PATTERN_VERSION == 13u && sizeof A.note[0][0] == 6u);
    for (i = 0; i < sizeof H / sizeof H[0]; i++) {
        k = notes_bytes(H[i].six, got);
        CHECK(k == H[i].n && !memcmp(got, H[i].b, k));
    }
    /* refused: a mask that names no fifth or sixth place (the 4 raw bytes say that), a note past 127 under it, a
     * mask cut short, a list of seven */
    {
        static const uint8_t BAD[4][8] = {{0x80 | 0x05, 48, 60}, {0x80 | 0x15, 48, 60, 200}, {0x80 | 0x15, 48, 60},
                                          {1, 2, 3, 4, 5, 6, 7 | 0x80}};
        static const uint8_t BN[4] = {3, 4, 3, 7}, CODE[4] = {3, 3, 3, 1};
        notes_bytes(H[4].six, got);
        for (i = 0; i < 4u; i++) {
            memcpy(pk2, pk, 9);
            pk2[8] = (uint8_t)((pk[8] & 0x3Fu) | CODE[i] << 6);
            memcpy(pk2 + 9, BAD[i], BN[i]);
            CHECK(pattern_unpack(&B, pk2, 9u + BN[i]) == -1);
        }
        memcpy(pk2 + 9, H[4].b, 4);   /* (.. and the good one in the same frame: read) */
        pk2[8] = pk[8];
        CHECK(pattern_unpack(&B, pk2, 13) == 0 && B.note[2][0][4] == 67 && B.note[2][0][1] == NN);
    }
    /* the fuzz, six places a step */
    note_places = GROOVE_CHORD;
    for (it = 0; it < 600u; it++) {
        uint32_t l, s;
        rnd_pattern(&A, 1u + rnd(100), it % 50u == 7u);
        for (l = 0; l < GROOVE_TRACKS; l++)
            for (s = 0; s < GROOVE_MAX_STEPS; s++)
                six += A.note[l][s][4] != NN || A.note[l][s][5] != NN;
        n = pattern_pack(&A, pk, sizeof pk);
        CHECK(n > 0 && n == pattern_packed_size(&A) && pk[2] == 13u);
        CHECK(pattern_unpack(&B, pk, (uint32_t)n) == 0 && !memcmp(&B, &A, sizeof B));
        CHECK(pattern_pack(&B, pk2, sizeof pk2) == n && !memcmp(pk, pk2, (size_t)n));
        CHECK(pattern_pack(&A, pk2, (uint32_t)n) == n && pattern_pack(&A, pk2, (uint32_t)n - 1u) == -1);
        for (k = 0; k < 6u && n > 8; k++)      /* (cut anywhere: refused, never read past) */
            CHECK(pattern_unpack(&B, pk, 4u + rnd((uint32_t)n - 4u)) == -1);
        sum += (uint32_t)n;
        /* what 0.4.1 would have held of it (the first four places): its bytes read as that pattern, and this
         * version packs that pattern to those bytes but for the number */
        B = A;
        for (l = 0; l < GROOVE_TRACKS; l++)
            for (s = 0; s < GROOVE_MAX_STEPS; s++)
                B.note[l][s][4] = B.note[l][s][5] = NN;
        k = fx_pattern_v11(&B, pk11, sizeof pk11);
        CHECK(k > 0u && pk11[2] == 11u && pattern_unpack(&A, pk11, k) == 0 && !memcmp(&A, &B, sizeof A));
        CHECK(pattern_pack(&B, pk2, sizeof pk2) == (int)k && same_but_version(pk2, pk11, k));
    }
    note_places = 4u;
    CHECK(six > 2000u);
    printf("  pack: 600 random patterns with up to six notes a step: %u B (%u steps with a fifth or sixth note)\n", sum,
           six);
    /* a bank entry of version 11 becomes this version by its number alone (project_bank_repack), the sounds behind
     * it where they were */
    {
        static project_t P;
        uint32_t len;
        const uint8_t *b;
        project_defaults(&P);
        busy(&A, 1);
        k = fx_pattern_v11(&A, pk11, sizeof pk11);
        pk11[k] = 0x40;               /* (its sounds: the default set, seq/sset.h) */
        CHECK(project_bank_put(&P, 3, pk11, k + 1u) == 0);
        CHECK(project_bank_repack(&P, &B) == 1u && project_bank_repack(&P, &B) == 0u);
        b = project_bank_get(&P, 3, &len);
        CHECK(len == k + 1u && b[2] == 13u && b[k] == 0x40 && !memcmp(b + 3, pk11 + 3, k - 3u));
        CHECK(pattern_unpack(&B, b, k) == 0 && !memcmp(&A, &B, sizeof A));
    }
}

static void test_refusals(void)
{
    uint32_t k, i, ok = 0;
    int n;
    busy(&A, 1);
    A.sfx[5].id = FXP_STUTTER + 1u, A.sfx[5].len = 4;
    n = pattern_pack(&A, pk, sizeof pk);
    CHECK(n > 0 && pattern_pack(&A, pk2, (uint32_t)n - 1u) == -1);   /* (too small: refused, not overrun) */
    for (k = 0; k < (uint32_t)n; k++)  /* (every cut: refused) */
        if (pattern_unpack(&B, pk, k) != (k ? -1 : 0))
            break;
    CHECK(k == (uint32_t)n);
    CHECK(B.nlock == 0u && !(B.mel[3][1].flags & SF_TRIG));
    pk2[0] = 'G', pk2[1] = 'P', pk2[2] = PATTERN_VERSION, pk2[3] = 0x80;   /* (a part no version has) */
    CHECK(pattern_unpack(&B, pk2, 4) == -1);
    pk2[2] = PATTERN_VERSION + 1u, pk2[3] = 0;   /* (a later version: refused) */
    CHECK(pattern_unpack(&B, pk2, 4) == -1);
    {   /* RESET's part: a mask with no track, a track past 12, a RESET of 0 or 129: refused (65 until 0.3.13: a
         * RESET goes to 128 now, in the same byte) */
        static const uint8_t BAD[4][7] = {{'G', 'P', 7, 0x80, 0, 0, 0}, {'G', 'P', 7, 0x80, 0, 0x10, 5},
                                          {'G', 'P', 7, 0x80, 1, 0, 0}, {'G', 'P', 7, 0x80, 1, 0, 129}};
        static const uint8_t OK[6] = {'G', 'P', 7, 0x80, 2, 0};
        uint8_t ok[7];
        for (i = 0; i < 4u; i++)
            CHECK(pattern_unpack(&B, BAD[i], i ? 7u : 6u) == -1);
        memcpy(ok, OK, 6), ok[6] = 3;
        CHECK(pattern_unpack(&B, ok, 7) == 0 && B.trk[1].reset == 3u && B.trk[0].reset == 0u && B.trk[1].len == 16u);
        ok[6] = 65;                   /* (past a LEN's 64: a RESET since 0.3.13) */
        CHECK(pattern_unpack(&B, ok, 7) == 0 && B.trk[1].reset == 65u);
        ok[6] = 128;
        CHECK(pattern_unpack(&B, ok, 7) == 0 && B.trk[1].reset == 128u && PTRACK_RESET_MAX == 128u);
        ok[2] = 6;
        CHECK(pattern_unpack(&B, ok, 7) == -1);   /* (version 6 has no RESET part) */
    }
    for (i = 0; i < 3000u; i++) {     /* (flipped bits: refused or a pattern that packs again) */
        memcpy(pk2, pk, (size_t)n);
        pk2[3u + rnd((uint32_t)n - 3u)] ^= (uint8_t)(1u << rnd(8));
        if (!pattern_unpack(&B, pk2, (uint32_t)n)) {
            ok++;
            CHECK(pattern_packed_size(&B) > 0 && pattern_pack(&B, pk5, sizeof pk5) == pattern_packed_size(&B));
        }
    }
    printf("  pack: 3000 broken packs of the busy pattern: %u read as another pattern, the rest refused\n", ok);
}

/* the older versions: 5 (0.2.x / 0.3.0), 4 and older (8 tracks: fixture.c fx_pattern_v4) */
static void test_old(void)
{
    uint32_t n5, n4;
    busy(&A, 1);
    n5 = fx_pattern_v5(&A, pk5, sizeof pk5);
    CHECK(n5 == 2098u && pk5[2] == 5u && pattern_unpack(&B, pk5, n5) == 0 && !memcmp(&A, &B, sizeof A));
    n4 = fx_pattern_v4(pk5, n5, pk2);
    CHECK(n4 == n5 + 2u && pk2[2] == 4u && pattern_unpack(&B, pk2, n4) == 0 && !memcmp(&A, &B, sizeof A));
    pk2[2] = 3u;
    CHECK(pattern_unpack(&B, pk2, n4) == 0 && B.nlock == 50u);
    pk5[4] ^= 1u;                     /* (version 5's size field still checked) */
    CHECK(pattern_unpack(&B, pk5, n5) == -1);
}

/* a bank of version 5 and 4 patterns (and one broken) repacked in place: each the same pattern, the bank smaller,
 * its tail zero, a second repack nothing */
static void test_repack(void)
{
    static project_t P;
    static pattern_t pat[6];
    uint32_t i, used0, len, n, k;
    project_defaults(&P);
    for (i = 0; i < 6u; i++) {
        if (i == 2u)
            busy(&pat[i], 1);
        else
            rnd_pattern(&pat[i], 30u, 0);
        for (k = 0; k < GROOVE_TRACKS; k++)   /* (version 5 has no RESET) */
            pat[i].trk[k].reset = 0;
        n = fx_pattern_v5(&pat[i], pk5, sizeof pk5);
        if (i == 4u) {                /* (an 8-track version 4 one: tracks 9-12 empty) */
            busy(&pat[i], 0);
            n = fx_pattern_v4(pk5, fx_pattern_v5(&pat[i], pk5, sizeof pk5), pk2);
            memcpy(pk5, pk2, n);
        }
        if (i == 5u)
            pk5[4] ^= 1u;             /* (broken: kept as it is) */
        CHECK(n > 0u && project_bank_put(&P, i * 9u, pk5, n) == 0);
    }
    used0 = project_bank_used(&P);
    CHECK(project_bank_repack(&P, &B) == 5u && project_bank_used(&P) < used0);
    for (i = 0; i < 6u; i++) {
        const uint8_t *b = project_bank_get(&P, i * 9u, &len);
        CHECK(b[2] == (i == 5u ? 5u : PATTERN_LEGACY));   /* (0.4.0: the repack's version, no sounds behind it) */
        if (i < 5u)
            CHECK(pattern_unpack(&B, b, len) == 0 && !memcmp(&B, &pat[i], sizeof B));
    }
    for (k = project_bank_used(&P); k < used0; k++)
        if (P.bank[k])
            break;
    CHECK(k == used0);
    CHECK(project_bank_repack(&P, &B) == 0u);
    printf("  pack: a bank of 6 older patterns repacked: %u -> %u B\n", used0, project_bank_used(&P));
}

void test_pack(void)
{
    uint8_t e[PATTERN_PACK_EMPTY];
    pattern_clear(&A);
    CHECK(pattern_pack(&A, pk, sizeof pk) == (int)PATTERN_PACK_EMPTY && PATTERN_PACK_EMPTY == 4u);
    CHECK(pattern_pack_empty(e) == PATTERN_PACK_EMPTY && !memcmp(e, pk, PATTERN_PACK_EMPTY));
    CHECK(pk[0] == 'G' && pk[1] == 'P' && pk[2] == PATTERN_VERSION && PATTERN_VERSION == 13u && pk[3] == 0u);
    CHECK(pattern_unpack(&B, pk, PATTERN_PACK_EMPTY) == 0 && !memcmp(&A, &B, sizeof A));
    CHECK(pattern_pack(&A, 0, 100) == -1);
    test_busy();
    test_fuzz();
    test_played();
    test_v8_bytes();
    test_v9();
    test_v10();
    test_v12();
    test_refusals();
    test_old();
    test_repack();
    test_repack_empty();
    test_v14();
}
