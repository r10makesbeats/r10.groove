/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The on-device bench (core/bench.h) run whole on the host, with a stand-in clock and second core: it refuses while
 * playing, runs every item to its end in bounded blocks, keeps the output silent throughout, answers one row an item
 * in the format the tools parse, and puts the project, the hooks and the pool's counters back as they were. The live
 * rows (0.2.9): the project through the real render path on both cores, governed and as written, their fields sane;
 * a run of some kinds only (the request's mask) times just those and what they stand on. */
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

static uint32_t outs;                 /* the platform's output stage (a live item's blocks) */
static void plat_out(const float *l, const float *r, uint32_t n)
{
    (void)l, (void)r, (void)n;
    outs++;
}
static uint32_t xr;
static uint32_t plat_xr(void) { return xr += 7u; }   /* (read at a live item's start and end: 7 underruns in it) */

static bench_t B;
static uint8_t snap[BENCH_SNAP_BYTES], before[BENCH_SNAP_BYTES];

static int starts(const char *t, const char *p) { return !strncmp(t, p, strlen(p)); }

void test_bench(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    bench_res_t res;
    char row[64];
    uint32_t calls = 0, rows = 0, loud = 0, bad = 0, c2rows = 0, i, total = bench_items(0), mixv = 0;
    int seen_va = 0, seen_kit = 0, seen_fx = 0, seen_mix = 0, seen_c2 = 0, seen_st = 0, seen_mi = 0, seen_ms = 0;
    int seen_cont = 0, seen_song = 0, seen_mixd = 0, seen_cache = 0, mix_sends = 0;
    uint32_t live_rows[2] = {0, 0}, live_head = 0, live_st = 0, live_fed = 0, live_on2 = 0, out_calls = 0;
    int was_live;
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
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, BENCH_CORE2, 0) == BENCH_PLAYING);   /* refused while playing */
    CHECK(!B.active);
    fx_play();
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(bench_start(&B, &F_core, snap, 16, BENCH_CORE2, 0) == BENCH_NOROOM);
    memcpy(before, &F_prj, sizeof before);
    for (i = 0; i < GROOVE_TRACKS; i++)   /* the faders as a song with sends leaves them (a silent track's stay) */
        F_core.mix.g[i][2] = F_core.mix.g[i][3] = 0.5f;
    B.plat.out = plat_out;            /* (the app's: kept across starts) */
    B.plat.xruns = plat_xr;
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, BENCH_CORE2, 0) == BENCH_OK);
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, BENCH_CORE2, 0) == BENCH_BUSY);
    CHECK(B.total == total && B.plat.out == plat_out);
    while ((B.active || B.rr != B.rw) && calls < 100000u) {
        for (i = 0; i < GROOVE_BLOCK; i++)
            l[i] = r[i] = 1.0f;
        outs = 0;
        was_live = B.active && !B.fresh && B.it.kind == BK_LIVE && !B.lend;
        if (was_live) {               /* a live item plays: the governor is fed (app.c: B.live), both cores render,
                                       * the output stage runs in the block */
            live_fed += B.live;
            CHECK(F_core.mix.noshed == B.it.id && F_core.hk.cpu2_on == on2);
        } else {
            CHECK(!B.live);
        }
        bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
        calls++;
        out_calls += outs;
        live_on2 += was_live && F_core.split;
        CHECK(outs == (was_live ? 1u : 0u));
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
                  starts(row, "mixq ") || starts(row, "mixp ") || starts(row, "mixn ") || starts(row, "mixcp ") || starts(row, "cache ") ||
                  starts(row, "live ") || starts(row, "livex ")) ||
                strlen(row) > RG_TEXT_MAX ||
                !(strstr(row, " pm ") || strstr(row, " off") || strstr(row, " none")
                  || (starts(row, "live") && (strstr(row, " late ") || strstr(row, " gov ")))))
                bad++;
            if (strstr(row, " c2 ") && !starts(row, "live"))
                c2rows++;
            if (starts(row, "live")) {   /* "live LOWLAT pm 512.3 p50 500 p90 600 p99 700 max 750" and the rest */
                int x = starts(row, "livex ");
                const char *q = row + (x ? 6 : 5);
                float pm = 0.0f;
                int a = 0, b2 = 0, c3 = 0, d = 0, n1 = 0, n2 = 0, n3 = 0, g1 = 0, g2 = 0, g3 = 0;
                live_rows[x]++;
                CHECK(starts(q, "LOWLAT "));   /* (the fixture's CPU MODE) */
                q += 7;
                if (sscanf(q, "pm %f p50 %d p90 %d p99 %d max %d", &pm, &a, &b2, &c3, &d) == 5) {
                    CHECK(pm > 50.0f && pm < 5000.0f && a > 0 && a <= b2 && b2 <= c3 && c3 <= d + 1 && (float)d >= pm);
                    live_head++;
                } else if (sscanf(q, "late %d of %d xr %d", &n1, &n2, &n3) == 3) {
                    CHECK(n2 == (int)BENCH_LIVE_BLOCKS && n1 >= 0 && n1 <= n2 && n3 == 7);
                    live_head++;
                } else if (sscanf(q, "gov %d %d %d shed %d steal %d", &g1, &g2, &g3, &n1, &n2) == 5) {
                    CHECK(g1 == 100 && g2 == 100 && g3 == 100 && n1 >= 0 && n2 >= 0 && (!x || n1 == 0));
                    live_head++;
                } else {
                    float mx = 0.0f;
                    const char *v = strstr(q, " pm ");
                    CHECK(v && sscanf(v, " pm %f max %f", &pm, &mx) == 2 && pm >= 0.0f && mx >= pm);
                    live_st += starts(q, "voices pm ") || starts(q, "c2 voices pm ") || starts(q, "c2 total pm ")
                               || starts(q, "faders pm ") || starts(q, "wait pm ") || starts(q, "total pm ");
                    if (starts(q, "voices pm ") || starts(q, "c2 voices pm ") || starts(q, "faders pm "))
                        CHECK(pm > 0.0f);   /* (both cores carried voices; the faders ran) */
                }
                if (live_rows[x] <= BENCH_LIVE_HEAD)
                    printf("  bench: %s (the stand-in clock)\n", row);
            }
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
    /* (the song: 13 rows, one item; a live item: 3 rows and one a stage) */
    CHECK(rows == total + GROOVE_TRACKS + 2u * (BENCH_LIVE_HEAD + CP_N - 1u) && bad == 0u && loud == 0u);
    CHECK(live_rows[0] == BENCH_LIVE_HEAD + CP_N && live_rows[1] == live_rows[0] && live_head == 6u && live_st == 12u);
    CHECK(live_fed > 2u * BENCH_LIVE_BLOCKS - 8u && live_on2 > 200u && out_calls >= 2u * BENCH_LIVE_BLOCKS);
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
        CHECK(bench_item(0, 0, &it) && it.kind == BK_POOL && bench_item(0, total - 1u, &it) && it.kind == BK_CACHE);
        CHECK(!bench_item(0, total, &it));
        CHECK(bench_item(0, 2, &it) && it.kind == BK_SONG && bench_item(0, 3, &it) && it.kind == BK_LIVE && !it.id
              && bench_item(0, 4, &it) && it.kind == BK_LIVE && it.id == 1u);   /* (while the project is as it was) */
    }
    {   /* some kinds only (the request's mask): those, and what they stand on */
        uint32_t only = 1u << BK_LIVE | BENCH_ONLY_LIVEX | 1u << BK_MIX, n = 0, other = 0;
        bench_item_t it;
        CHECK(bench_items(only) == 4u && bench_items(1u << BK_SONG) == 1u && bench_items(BENCH_ONLY_LIVEX) == 1u);
        CHECK(bench_item(BENCH_ONLY_LIVEX, 0, &it) && it.kind == BK_LIVE && it.id == 1u);
        /* the cache rows: the empty pool, their 9 single-voice eng rows and 8 typ mono fx rows first */
        CHECK(bench_items(1u << BK_CACHE) == 1u + 9u + 8u + BC_COUNT);
        CHECK(bench_items(1u << BK_ENG) > 300u && bench_item(1u << BK_ENG, 0, &it) && it.kind == BK_POOL
              && bench_item(1u << BK_ENG, 1, &it) && it.kind == BK_C2JOB);
        B.done = 0;
        CHECK(bench_start(&B, &F_core, snap, sizeof snap, 0, only) == BENCH_OK && B.total == 4u);
        for (calls = 0; (B.active || B.rr != B.rw) && calls < 100000u; calls++) {
            bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
            while (bench_pop(&B, &res)) {
                bench_row(&res, row, sizeof row);
                n++;
                other += !(starts(row, "live") || starts(row, "mix "));
            }
        }
        CHECK(!B.active && n == 2u + 2u * (BENCH_LIVE_HEAD + CP_N) && other == 0u && calls < 4200u);
        CHECK(!memcmp(before, &F_prj, sizeof before) && !F_core.seq.tp.playing && F_core.vp.sheds == 36u);
    }
    B.done = 0;                       /* the default: core 1 only, though the second core runs */
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, 0, 0) == BENCH_OK);
    c2rows = 0;
    seen_c2 = 0;
    for (calls = 0; (B.active || B.rr != B.rw) && calls < 100000u; calls++) {
        bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
        while (bench_pop(&B, &res)) {
            bench_row(&res, row, sizeof row);
            c2rows += strstr(row, " c2 ") != 0 && !starts(row, "c2 job") && !starts(row, "cont ") && !starts(row, "live");
            seen_c2 |= !strcmp(row, "c2 job off");
        }
    }
    CHECK(!B.active && c2rows == 0u && seen_c2);
    CHECK(F_core.hk.cpu2_on == on2);
    CHECK(!memcmp(before, &F_prj, sizeof before));
}
