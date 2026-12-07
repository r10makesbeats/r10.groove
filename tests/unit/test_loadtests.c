/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The load-test projects (tools/loadtests.c, tools/make_loadtests.sh): each builds through the model calls, and its
 * bytes load back through projfile as the same project (a save right after writes them again), every pattern
 * unpacks and packs back to its bytes; what each one promises is there (64 full patterns near the bank's end, the
 * DENSE BEAT's punch-ins and locks, the SEQ TORTURE's lengths, conditions and MIDI notes on channel 12, the everyday
 * songs' 12 internal tracks all played, their keys, tempos and insert counts). */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "store/projfile.h"
#include "voice/chain.h"
#include "loadtests.h"
#include "seq/sset.h"

static project_t back;
static pattern_t pt;
static uint8_t pk[GROOVE_UNDO_BYTES];

static uint32_t patterns_ok(const project_t *p, uint32_t *locks, uint32_t *sfx, uint32_t *conds)
{
    uint32_t i, n = 0, l, s;
    *locks = *sfx = *conds = 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t len;
        const uint8_t *b = sset_bank_pattern(p, i, &len);
        uint8_t seen[COND_COUNT];
        if (!len)
            continue;
        CHECK(pattern_unpack(&pt, b, len) == 0);
        CHECK(pattern_pack(&pt, pk, sizeof pk) == (int)len && !memcmp(pk, b, len));
        *locks += pt.nlock;
        *sfx += pattern_sfx_count(&pt);
        memset(seen, 0, sizeof seen);
        for (l = 0; l < GROOVE_LANES; l++)
            for (s = 0; s < GROOVE_MAX_STEPS; s++) {
                const step_t *st = pattern_step_c(&pt, l, s);
                if ((st->flags & SF_TRIG) && st->cond < COND_COUNT && !seen[st->cond]) {
                    seen[st->cond] = 1;
                    (*conds)++;
                }
            }
        n++;
    }
    return n;
}

/* the everyday songs' promises: all 12 tracks internal and played somewhere, 4-6 inserts (the master's slots too) */
static uint32_t song_inserts(const project_t *p)
{
    uint32_t t, n = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        n += (p->trk[t].p[PID_INS1] != 0) + (p->trk[t].p[PID_INS2] != 0);
    return n + (p->fx.mins[0][0] != 0) + (p->fx.mins[1][0] != 0);
}

static uint32_t song_tracks_played(const project_t *p)
{
    uint32_t i, t, s, k, used = 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t len;
        const uint8_t *b = sset_bank_pattern(p, i, &len);
        if (!len || pattern_unpack(&pt, b, len))
            continue;
        for (t = 0; t < GROOVE_TRACKS; t++)
            for (s = 0; s < project_lanes(p, t); s++)
                for (k = 0; k < GROOVE_MAX_STEPS; k++)
                    if (pattern_step_c(&pt, project_track_lane(p, t, s), k)->flags & SF_TRIG)
                        used |= 1u << t;
    }
    return used;
}

static void song_checks(const project_t *p, uint32_t locks)
{
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++)
        CHECK(p->trk[t].engine != ENG_MIDI && p->trk[t].route == ROUTE_INT);
    CHECK(song_tracks_played(p) == (1u << GROOVE_TRACKS) - 1u);
    CHECK(song_inserts(p) >= 3u && song_inserts(p) <= 6u);
    CHECK(locks >= 80u && locks <= 400u);
}

void test_loadtests(void)
{
    uint32_t w;
    for (w = 0; w < LT_COUNT; w++) {
        uint32_t n, np, locks, sfx, conds;
        const uint8_t *b;   /* (taken before its length is read: the order of a call's arguments is the compiler's) */
        fx_reset();
        CHECK(lt_build(&F_core, w) == 0);
        n = projfile_len(&F_prj);
        CHECK(projfile_check((const uint8_t *)&F_prj, n) == 0);
        memset(&back, 0, sizeof back);
        CHECK(projfile_read(&back, (const uint8_t *)&F_prj, n) == 0);
        CHECK(projfile_len(&back) == n && !memcmp(&back, &F_prj, n));
        np = patterns_ok(&back, &locks, &sfx, &conds);
        CHECK(back.pattern == 0);
        switch (w) {
        case LT_CPU_MAX:
            CHECK(np == 1 && back.bpm == 95);
            CHECK(back.trk[0].kit22 == 1);
            for (n = 0; n < GROOVE_TRACKS; n++)
                CHECK(back.trk[n].engine != ENG_MIDI && back.trk[n].p[PID_INS1] && back.trk[n].p[PID_INS2]);
            break;
        case LT_DENSE_BEAT:
            CHECK(np == 4 && back.bpm == 90 && back.swing == 58 && back.scale == SCALE_MINOR);
            CHECK(sfx >= 6u && sfx <= 8u);
            CHECK(locks >= 900u);
            break;
        case LT_64_PATTERNS:
            CHECK(np == GROOVE_PATTERNS);
            CHECK(project_bank_used(&back) > GROOVE_BANK_BYTES - 64u);
            break;
        case LT_LOFI:
            CHECK(np == 2 && back.bpm == 86 && back.swing == 60 && back.scale == SCALE_MINOR && back.root == 2);
            CHECK(back.trk[2].p[PID_TRACK] == TRATE_22 && back.trk[2].p[PID_TRACK + 1] == TGRIT_GRIT);   /* the keys */
            song_checks(&back, locks);
            break;
        case LT_TRAP:
            CHECK(np == 2 && back.bpm == 140 && back.scale == SCALE_HARMMINOR && back.root == 5);
            CHECK(back.trk[1].engine == ENG_SUB && sfx == 2u);
            song_checks(&back, locks);
            break;
        case LT_STRESS: {             /* (0.4.4) three patterns, each its own sounds; both pages' step FX, a track
                                       * target in the third; 22 sounds in the first and third, two kits in the second */
            sentry_t e;
            CHECK(np == 3 && back.bpm == 88 && back.scale == SCALE_MINOR && back.root == 5);
            CHECK(back.trk[0].kit22 == 1 && back.trk[8].engine == ENG_WAVETABLE && back.trk[7].engine == ENG_HORN);
            CHECK(sfx >= 12u);
            for (n = 0; n < 3u; n++) {
                uint32_t len;
                (void)sset_bank_entry(&back, n, &len, &e);
                CHECK(e.kind == SSK_LIT);
            }
            for (n = 0; n < GROOVE_TRACKS; n++)
                CHECK(back.trk[n].engine != ENG_MIDI && back.trk[n].route == ROUTE_INT && back.trk[n].p[PID_INS1]);
            CHECK(song_tracks_played(&back) == (1u << GROOVE_TRACKS) - 1u);
            break;
        }
        case LT_SOUL:
            CHECK(np == 3 && back.bpm == 92 && back.scale == SCALE_MAJOR && back.root == 3);
            b = sset_bank_pattern(&back, 0, &n);
            CHECK(pattern_unpack(&pt, b, n) == 0 && pattern_master_len(&pt) == 64u);
            song_checks(&back, locks);
            break;
        default: {
            static const uint8_t LEN[GROOVE_TRACKS] = {5, 7, 9, 11, 13, 15, 16, 17, 23, 31, 48, 64};
            static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
            uint32_t t, k, on12 = 0;
            CHECK(np == 1 && back.bpm == 170);
            CHECK(conds == COND_COUNT);   /* none, and every condition */
            b = sset_bank_pattern(&back, 0, &n);
            CHECK(pattern_unpack(&pt, b, n) == 0);
            for (t = 0; t < GROOVE_TRACKS; t++)
                CHECK(pt.trk[t].len == LEN[t]);
            /* it plays: MIDI notes out on channel 12 */
            core_reload(&F_core);
            core_play(&F_core);
            for (k = 0; k < 100u; k++)
                core_render(&F_core, l, r, GROOVE_BLOCK);
            for (k = 0; k < F_nmidi; k++)
                on12 += ((F_midi[k] >> 8) & 0xFFu) == 0x9Bu;
            CHECK(on12 > 10u);
            break;
        }
        }
    }
}
