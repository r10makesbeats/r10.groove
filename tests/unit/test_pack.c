/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The pattern pack, PATTERN_VERSION 6 (seq/pattern.c, docs/DESIGN.md § Storage): exact round trips (a fuzz of
 * random steps, chords, locks, lengths and step-FX), never bigger than version 5's bytes (fixture.c fx_pattern_v5,
 * the packer of 0.2.x / 0.3.0), every older version still read, refusals of cut or broken bytes, the sizes of a busy
 * pattern, and a bank of older patterns repacked in place (project_bank_repack). */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "seq/pattern.h"
#include "seq/params.h"
#include "seq/project.h"
#include "fx/fx.h"

static pattern_t A, B;
static uint8_t pk[GROOVE_BANK_BYTES], pk5[GROOVE_BANK_BYTES], pk2[GROOVE_BANK_BYTES];
static uint32_t rs = 12345u;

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
        for (k = 0; k < GROOVE_CHORD; k++)
            n[k] = rnd(2) ? (uint8_t)rnd(128) : GROOVE_NOTE_NONE;
    } else {                          /* a list of 1..4 */
        uint32_t m = dense ? GROOVE_CHORD : 1u + rnd(GROOVE_CHORD);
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

/* pack, sizes agree, unpack equal, packed again the same bytes, no bigger than version 5's (which reads back the
 * same pattern too, but its RESETs: version 5 has none; a RESET adds its byte and, the first, the mask's 2); a pattern
 * without RESET packs as version 6 did (its bytes with the version byte 6 read back the same); returns the bytes */
static int round_trip(const pattern_t *p, int *v5)
{
    static pattern_t q;
    int n = pattern_pack(p, pk, sizeof pk), m;
    uint32_t n5, t, nr = 0;
    q = *p;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (q.trk[t].reset)
            q.trk[t].reset = 0, nr++;
    n5 = fx_pattern_v5(&q, pk5, sizeof pk5);
    CHECK(n > 0 && n == pattern_packed_size(p) && pk[2] == PATTERN_VERSION);
    CHECK(pattern_unpack(&B, pk, (uint32_t)n) == 0 && !memcmp(&B, p, sizeof B));
    m = pattern_pack(&B, pk2, sizeof pk2);
    CHECK(m == n && !memcmp(pk, pk2, (size_t)n));
    CHECK(n5 > 0u && (uint32_t)n <= n5 + (nr ? 2u + nr : 0u));
    CHECK(pattern_unpack(&B, pk5, n5) == 0 && !memcmp(&B, &q, sizeof B));
    if (!nr) {                        /* (version 6: the same bytes; with a RESET part, 6 refuses them) */
        pk[2] = 6u;
        CHECK(pattern_unpack(&B, pk, (uint32_t)n) == 0 && !memcmp(&B, p, sizeof B));
    } else {
        pk[2] = 6u;
        CHECK(pattern_unpack(&B, pk, (uint32_t)n) == -1);
    }
    pk[2] = PATTERN_VERSION;
    if (v5)
        *v5 = (int)n5;
    return n;
}

static void test_busy(void)
{
    int n, n5, n1, t;
    busy(&A, 1);
    CHECK(A.nlock == 50u);
    n = round_trip(&A, &n5);
    busy(&A, 0);
    n1 = round_trip(&A, &t);
    printf("  pack: a busy pattern (11 kit lanes, 5 melodic tracks of 16 steps, 50 locks): %d B at version 5, %d B "
           "now (%d B with single notes), %u copies in the bank (%u at version 5)\n",
           n5, n, n1, GROOVE_BANK_BYTES / (uint32_t)n, GROOVE_BANK_BYTES / (uint32_t)n5);
    CHECK(n5 == 2098 && n <= 600 && n1 <= 500);
    CHECK(GROOVE_BANK_BYTES / (uint32_t)n >= 40u);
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
        round_trip(&A, 0);
        A.trk[2].reset = 12;          /* a RESET: its mask and a byte (0.3.2) */
        CHECK(pattern_packed_size(&A) == (int)PATTERN_PACK_EMPTY + 2 + 2 + 2 + 1 + 2 + 4 + 2 + 3);
        round_trip(&A, 0);
        A.trk[5].reset = 64;
        CHECK(pattern_packed_size(&A) == (int)PATTERN_PACK_EMPTY + 2 + 2 + 2 + 1 + 2 + 4 + 2 + 4);
        round_trip(&A, 0);
    }
}

static void test_fuzz(void)
{
    uint32_t it, worst = 0, sum6 = 0, sum5 = 0;
    for (it = 0; it < 1500u; it++) {
        int n5, n;
        rnd_pattern(&A, 1u + rnd(100), it % 50u == 7u);
        n = round_trip(&A, &n5);
        sum6 += (uint32_t)n, sum5 += (uint32_t)n5;
        worst = (uint32_t)n * 1000u / (uint32_t)n5 > worst ? (uint32_t)n * 1000u / (uint32_t)n5 : worst;
    }
    printf("  pack: 1500 random patterns: %u B at version 5, %u B now; the worst %u per mille of its version 5 bytes\n",
           sum5, sum6, worst);
    CHECK(worst <= 1000u);
}

/* cut short, a step past the lanes, broken bytes: refused (and the pattern left empty), never read past the end */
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
    {   /* RESET's part: a mask with no track, a track past 12, a RESET of 0 or 65: refused */
        static const uint8_t BAD[4][7] = {{'G', 'P', 7, 0x80, 0, 0, 0}, {'G', 'P', 7, 0x80, 0, 0x10, 5},
                                          {'G', 'P', 7, 0x80, 1, 0, 0}, {'G', 'P', 7, 0x80, 1, 0, 65}};
        static const uint8_t OK[6] = {'G', 'P', 7, 0x80, 2, 0};
        uint8_t ok[7];
        for (i = 0; i < 4u; i++)
            CHECK(pattern_unpack(&B, BAD[i], i ? 7u : 6u) == -1);
        memcpy(ok, OK, 6), ok[6] = 3;
        CHECK(pattern_unpack(&B, ok, 7) == 0 && B.trk[1].reset == 3u && B.trk[0].reset == 0u && B.trk[1].len == 16u);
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
        CHECK(b[2] == (i == 5u ? 5u : PATTERN_VERSION));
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
    CHECK(pk[0] == 'G' && pk[1] == 'P' && pk[2] == PATTERN_VERSION && PATTERN_VERSION == 7u && pk[3] == 0u);
    CHECK(pattern_unpack(&B, pk, PATTERN_PACK_EMPTY) == 0 && !memcmp(&A, &B, sizeof A));
    CHECK(pattern_pack(&A, 0, 100) == -1);
    test_busy();
    test_fuzz();
    test_refusals();
    test_old();
    test_repack();
}
