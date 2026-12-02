/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The on-device bench (core/bench.h) run whole on the host, with a stand-in clock and second core: it refuses while
 * playing, runs every item to its end in bounded blocks, keeps the output silent throughout, answers one row an item
 * in the format the tools parse, and puts the project, the hooks and the pool's counters back as they were. */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "core/bench.h"
#include "core/remote.h"

static uint32_t clk;
static uint32_t ticks(void) { return clk += 700u; }   /* (every timed span 700 ticks: 5.0 per mille) */
static int on2(void) { return 1; }
static int run2(void (*fn)(uint32_t), uint32_t arg)
{
    fn(arg);
    return 1;
}
static int wait2(void) { return 0; }

static bench_t B;
static uint8_t snap[BENCH_SNAP_BYTES], before[BENCH_SNAP_BYTES];

static int starts(const char *t, const char *p) { return !strncmp(t, p, strlen(p)); }

void test_bench(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    bench_res_t res;
    char row[64];
    uint32_t calls = 0, rows = 0, loud = 0, bad = 0, c2rows = 0, i, total = bench_items(), mixv = 0;
    int seen_va = 0, seen_kit = 0, seen_fx = 0, seen_mix = 0, seen_c2 = 0, seen_st = 0, seen_mi = 0, seen_ms = 0;
    int seen_cont = 0, seen_song = 0, seen_mixd = 0, seen_cache = 0, mix_sends = 0;
    fx_reset();
    core_demo(&F_core);
    F_core.hk.ticks = ticks;
    F_core.hk.cpu2_on = on2;
    F_core.hk.cpu2_run = run2;
    F_core.hk.cpu2_wait = wait2;
    F_core.vp.sheds = 36;
    CHECK(total > 300u && total < 800u);
    fx_play();
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, BENCH_CORE2) == BENCH_PLAYING);   /* refused while playing */
    CHECK(!B.active);
    fx_play();
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(bench_start(&B, &F_core, snap, 16, BENCH_CORE2) == BENCH_NOROOM);
    memcpy(before, &F_prj, sizeof before);
    for (i = 0; i < GROOVE_TRACKS; i++)   /* the faders as a song with sends leaves them (a silent track's stay) */
        F_core.mix.g[i][2] = F_core.mix.g[i][3] = 0.5f;
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, BENCH_CORE2) == BENCH_OK);
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, BENCH_CORE2) == BENCH_BUSY);
    CHECK(B.total == total);
    while ((B.active || B.rr != B.rw) && calls < 100000u) {
        for (i = 0; i < GROOVE_BLOCK; i++)
            l[i] = r[i] = 1.0f;
        bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
        calls++;
        if (B.active && !B.fresh && B.it.kind == BK_MIX && B.it.id && vpool_voices(&F_core.vp) > mixv)
            mixv = vpool_voices(&F_core.vp);   /* ("mix 8va": 8 voices, whatever the track count) */
        if (B.active && !B.fresh && (B.it.kind == BK_MIX || B.it.kind == BK_MIXQ) && B.it.id
            && (F_core.mix.idle[0] < MIX_SEND_IDLE || F_core.mix.idle[1] < MIX_SEND_IDLE))
            mix_sends++;              /* (the mix rows' sends stay asleep: 0.2.5-0.2.7's "mix 8va" ran them, woken
                                       * by the faders' old send levels, and read 1.37 x its own blocks in mixq) */
        for (i = 0; i < GROOVE_BLOCK; i++)
            if (l[i] != 0.0f || r[i] != 0.0f) {
                loud++;
                break;
            }
        if (calls % 3u)               /* (the main loop a little behind now and then: the ring waits) */
            continue;
        while (bench_pop(&B, &res)) {
            bench_row(&res, row, sizeof row);
            rows++;
            if (!(starts(row, "pool ") || starts(row, "c2 job") || starts(row, "eng ") || starts(row, "post ") ||
                  starts(row, "fx ") || starts(row, "send ") || starts(row, "master ") || starts(row, "pin ") ||
                  starts(row, "mix ") || starts(row, "micro ") || starts(row, "stage ") || starts(row, "mixst ") || starts(row, "cont ") || starts(row, "song") ||
                  starts(row, "mixq ") || starts(row, "mixp ") || starts(row, "mixn ") || starts(row, "mixcp ") || starts(row, "cache ")) ||
                strlen(row) > RG_TEXT_MAX ||
                !(strstr(row, " pm ") || strstr(row, " off") || strstr(row, " none")))
                bad++;
            if (strstr(row, " c2 "))
                c2rows++;
            seen_va |= starts(row, "eng VA m0 r44 v1 pm ") && strstr(row, " c2 ") != 0;
            seen_kit |= starts(row, "eng KIT m20 r11 v4 pm ");
            seen_fx |= !strcmp(row, "fx TAPE max st pm 5.0");
            seen_mix |= starts(row, "mix 8va pm ");   /* (the stage profile reads the clock inside the render) */
            seen_c2 |= !strcmp(row, "c2 job pm 5.0");
            seen_st |= starts(row, "stage VA m0 v4 eng pm ") || starts(row, "stage VA m0 v4 eng none");
            seen_mi |= starts(row, "micro CONV24 pm ") && strstr(row, " cyc ") != 0;
            seen_ms |= starts(row, "mixst 8va master pm ");
            seen_cont += (starts(row, "cont 4va c1 pm ") || starts(row, "cont REVERB c2 pm ")) && strstr(row, " busy ")
                         && strstr(row, " x");   /* (the contention: alone, beside the hog, the factor) */
            if (starts(row, "cont ") || starts(row, "cache ") || starts(row, "song") || starts(row, "mixq "))
                printf("  bench: %s (the stand-in clock)\n", row);
            seen_song += starts(row, "song pm ") || (starts(row, "song T") && strstr(row, " max ") && strstr(row, " v"));
            seen_mixd += starts(row, "mixq 8va pm ") || starts(row, "mixp 8va pm ") || starts(row, "mixn 8va pm ")
                         || starts(row, "mixcp 8va voices pm ");
            seen_cache += starts(row, "cache ") && strstr(row, " sum ") && strstr(row, " x");
        }
    }
    CHECK(calls < 100000u && !B.active && B.done);
    CHECK(rows == total + GROOVE_TRACKS && bad == 0u && loud == 0u);   /* (the song: 13 rows, one item) */
    CHECK(seen_song == 1 + GROOVE_TRACKS && seen_mixd == 4 && seen_cache == BC_COUNT);
    CHECK(seen_va && seen_kit && seen_fx && seen_mix && seen_c2 && seen_st && seen_mi && seen_ms && seen_cont == 2);
    CHECK(c2rows > 40u);              /* the 44 kHz engine rows */
    CHECK(mix_sends == 0);
    CHECK(mixv == BENCH_MIX_VOICES && BENCH_MIX_VOICES == 8u && GROOVE_TRACKS > BENCH_MIX_VOICES);
    CHECK(!memcmp(before, &F_prj, sizeof before));        /* the project as it was */
    CHECK(F_core.hk.cpu2_on == on2 && F_core.vp.sheds == 36u && vpool_voices(&F_core.vp) == 0u);
    CHECK(!F_core.seq.tp.playing);
    {   /* the second core gone: no c2 figures, the job's row says so */
        bench_item_t it;
        CHECK(bench_item(0, &it) && it.kind == BK_POOL && bench_item(total - 1u, &it) && it.kind == BK_CACHE);
        CHECK(!bench_item(total, &it));
    }
    B.done = 0;                       /* the default: core 1 only, though the second core runs */
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, 0) == BENCH_OK);
    c2rows = 0;
    seen_c2 = 0;
    for (calls = 0; (B.active || B.rr != B.rw) && calls < 100000u; calls++) {
        bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
        while (bench_pop(&B, &res)) {
            bench_row(&res, row, sizeof row);
            c2rows += strstr(row, " c2 ") != 0 && !starts(row, "c2 job") && !starts(row, "cont ");
            seen_c2 |= !strcmp(row, "c2 job off");
        }
    }
    CHECK(!B.active && c2rows == 0u && seen_c2);
    CHECK(F_core.hk.cpu2_on == on2);
    CHECK(!memcmp(before, &F_prj, sizeof before));
}
