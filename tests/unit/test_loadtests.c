/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The load-test projects (tools/loadtests.c, tools/make_loadtests.sh): each builds through the model calls, and its
 * bytes load back through projfile as the same project (a save right after writes them again), every pattern
 * unpacks and packs back to its bytes; what each one promises is there (64 full patterns near the bank's end, the
 * DENSE BEAT's punch-ins and locks, the SEQ TORTURE's lengths, conditions and MIDI notes on channel 12). */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "store/projfile.h"
#include "loadtests.h"

static project_t back;
static pattern_t pt;
static uint8_t pk[GROOVE_UNDO_BYTES];

static uint32_t patterns_ok(const project_t *p, uint32_t *locks, uint32_t *sfx, uint32_t *conds)
{
    uint32_t i, n = 0, l, s;
    *locks = *sfx = *conds = 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t len;
        const uint8_t *b = project_bank_get(p, i, &len);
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

void test_loadtests(void)
{
    uint32_t w;
    for (w = 0; w < LT_COUNT; w++) {
        uint32_t n, np, locks, sfx, conds;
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
        default: {
            static const uint8_t LEN[GROOVE_TRACKS] = {5, 7, 9, 11, 13, 15, 16, 17, 23, 31, 48, 64};
            static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
            uint32_t t, k, on12 = 0;
            CHECK(np == 1 && back.bpm == 170);
            CHECK(conds == COND_COUNT);   /* none, and every condition */
            CHECK(pattern_unpack(&pt, back.bank, back.bank_len[0]) == 0);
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
