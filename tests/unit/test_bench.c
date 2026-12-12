/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The on-device bench (dev/bench.h) run whole on the host, with a stand-in clock and second core: it refuses while
 * playing, runs every item to its end in bounded blocks, keeps the output silent throughout, answers one row an item
 * in the format the tools parse, and puts the project, the hooks and the pool's counters back as they were. The live
 * rows (0.2.9): the project through the real render path on both cores, governed and as written, their fields sane;
 * a run of some kinds only (the request's mask) times just those and what they stand on. 0.2.10: the live rows'
 * worst block and late blocks' means (on a clock slow enough that every block is late), the noteon and span rows. */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "dev/bench.h"
#include "core/remote.h"

static uint32_t clk, step = 700u;
static uint32_t ticks(void) { return clk += step; }   /* (every timed span 700 ticks: 5.0 per mille) */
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
    uint32_t live_an = 0, seen_no = 0, seen_part = 0, seen_x = 0, seen_span = 0, over = 0;
    uint32_t codec = 0;
    int was_live;
    fx_reset();
    core_demo(&F_core);
    F_core.hk.ticks = ticks;
    F_core.hk.cpu2_on = on2;
    F_core.hk.cpu2_run = run2;
    F_core.hk.cpu2_wait = wait2;
    F_core.vp.sheds = 36;
    CHECK(total > 300u && total < 1200u);
    fx_play();
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, BENCH_CORE2, 0) == BENCH_PLAYING);   /* refused while playing */
    CHECK(!bench_io.active);
    fx_play();
    core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(bench_start(&B, &F_core, snap, 16, BENCH_CORE2, 0) == BENCH_NOROOM);
    memcpy(before, &F_prj, sizeof before);
    for (i = 0; i < GROOVE_TRACKS; i++)   /* the faders as a song with sends leaves them (a silent track's stay) */
        F_core.mix.g[i][2] = F_core.mix.g[i][3] = 0.5f;
    bench_io.plat.out = plat_out;            /* (the app's: kept across starts) */
    bench_io.plat.xruns = plat_xr;
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, BENCH_CORE2, 0) == BENCH_OK);
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, BENCH_CORE2, 0) == BENCH_BUSY);
    CHECK(bench_io.total == total && bench_io.plat.out == plat_out);
    while ((bench_io.active || bench_io.rr != bench_io.rw) && calls < 100000u) {
        for (i = 0; i < GROOVE_BLOCK; i++)
            l[i] = r[i] = 1.0f;
        outs = 0;
        was_live = bench_io.active && !B.fresh && B.it.kind == BK_LIVE && !B.lend;
        if (was_live) {               /* a live item plays: the governor is fed (app.c: bench_io.live), both cores render,
                                       * the output stage runs in the block */
            live_fed += bench_io.live;
            CHECK(F_core.mix.noshed == B.it.id && F_core.hk.cpu2_on == on2);
        } else {
            CHECK(!bench_io.live);
        }
        bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
        calls++;
        out_calls += outs;
        live_on2 += was_live && F_core.split;
        CHECK(outs == (was_live ? 1u : 0u));
        if (bench_io.active && !B.fresh && B.it.kind == BK_MIX && B.it.id && vpool_voices(&F_core.vp) > mixv)
            mixv = vpool_voices(&F_core.vp);   /* ("mix 8va": 8 voices, whatever the track count) */
        if (bench_io.active && !B.fresh && (B.it.kind == BK_MIX || B.it.kind == BK_MIXQ) && B.it.id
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
                  starts(row, "live ") || starts(row, "livex ") || starts(row, "noteon ") || starts(row, "span ")) ||
                strlen(row) > RG_TEXT_MAX ||
                !(strstr(row, " pm ") || strstr(row, " off") || strstr(row, " none")
                  || (starts(row, "live") && (strstr(row, " late ") || strstr(row, " gov ") || strstr(row, " worst ")
                                              || strstr(row, " lmean ") || strstr(row, " valve ")))))
                bad++;
            {   /* (0.2.10) "noteon KEYS pm 5.0 warm 5.0 cyc 10446", "noteon KEYS x4 pm ..", "noteon KEYS part scan pm .." */
                float a = -1.0f, w = -1.0f, s2 = -1.0f, s4 = -1.0f;
                int cyc = -1, nn = 0;
                char en[16], pn[8];
                if (sscanf(row, "noteon %15s pm %f warm %f cyc %d", en, &a, &w, &cyc) == 4) {
                    CHECK(a == 5.0f && w == 5.0f && cyc > 10000 && cyc < 11000);
                    seen_no++;
                } else if (sscanf(row, "noteon %15s x%d pm %f cyc %d", en, &nn, &a, &cyc) == 4) {
                    CHECK(nn >= 1 && nn <= 4 && a == 5.0f);
                    seen_x++;
                } else if (sscanf(row, "noteon %15s part %7s pm %f cyc %d", en, pn, &a, &cyc) == 4) {
                    CHECK(a >= 0.0f && a <= 5.0f);   /* (an interval's two reads, less one's own time) */
                    seen_part++;
                } else if (sscanf(row, "span mixed8 pm %f s2 %f s4 %f", &a, &s2, &s4) == 3) {
                    CHECK(a > 0.0f && s2 > 0.0f && s4 > 0.0f);
                    seen_span++;
                    printf("  bench: %s (the stand-in clock)\n", row);
                } else {
                    CHECK(!starts(row, "noteon ") && !starts(row, "span "));
                }
            }
            if (strstr(row, " c2 ") && !starts(row, "live"))
                c2rows++;
            /* (0.3.7) an engine row's median is of its own set of samples: while the second core's set filled, the
             * first core's went on past its end into that one (res.n: the samples the median came from) */
            over += res.kind == BK_ENG && res.n > BENCH_SAMPLES;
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
                } else if (sscanf(q, "valve debt %d admit %d fast %d deep %d mute %d", &g1, &g2, &g3, &n1, &n2) == 5) {
                    /* (0.2.13: the debt valve's row; not armed here: nothing measured; as written: none admitted) */
                    CHECK(g1 == 0 && g2 >= 0 && g3 == 0 && n1 == 0 && n2 == 0 && (!x || g2 == 0));
                    live_head++;
                } else if (starts(q, "worst ") || starts(q, "lmean ")) {   /* (0.2.10: the anatomy rows) */
                    int a2 = 0, b3 = 0, c4 = 0, d5 = 0, e6 = 0, f7 = 0;
                    if (sscanf(q, "worst blk %d pm %d on %d/%d off %d/%d", &a2, &b3, &c4, &d5, &e6, &f7) == 6)
                        CHECK(a2 >= 0 && a2 < (int)BENCH_LIVE_BLOCKS && b3 > 50);
                    else if (sscanf(q, "worst spans %d/%d voices %d>%d steal %d shed %d", &a2, &b3, &c4, &d5, &e6, &f7) == 6)
                        CHECK(a2 >= 1 && b3 >= 0 && c4 <= (int)GROOVE_VOICES && d5 <= (int)GROOVE_VOICES);
                    else if (sscanf(q, "lmean n %d", &a2) == 1)
                        CHECK(a2 == 0);   /* (this clock: no block over a whole block) */
                    else
                        CHECK(starts(q, "worst begin ") || starts(q, "worst voices ") || starts(q, "worst faders ")
                              || starts(q, "worst master ") || starts(q, "worst total ") || starts(q, "worst c2voices "));
                    live_an++;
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
            if (starts(row, "fx CODEC ")) {
                CHECK(res.kind == BK_INS && res.id == FX_CODEC);
                codec |= 1u << (2u * !!(res.flags & BR_MAX) + !!(res.flags & BR_STEREO));
            }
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
    CHECK(calls < 100000u && !bench_io.active && bench_io.done);
    /* (the song: 13 rows, one item; a live item: 3 rows and one a stage) */
    CHECK(rows == total + GROOVE_TRACKS + 2u * BENCH_LIVE_MEAN && bad == 0u && loud == 0u);
    CHECK(live_rows[0] == BENCH_LIVE_MEAN + 1u && live_rows[1] == live_rows[0] && live_head == 8u && live_st == 12u);
    CHECK(live_an == 2u * (2u + BENCH_LIVE_GROUPS + 1u));
    CHECK(seen_no == 17u && seen_x == 17u && seen_part == 17u * NP_N && seen_span == 1u);   /* (0.5.6: 17 engines) */
    CHECK(live_fed > 2u * BENCH_LIVE_BLOCKS - 8u && live_on2 > 200u && out_calls >= 2u * BENCH_LIVE_BLOCKS);
    CHECK(seen_song == 1 + GROOVE_TRACKS && seen_mixd == 4 && seen_cache == BC_COUNT);
    CHECK(seen_va && seen_kit && seen_fx && seen_mix && seen_c2 && seen_st && seen_mi && seen_ms && seen_cont == 2);
    CHECK(codec == 15u);              /* typical and maximum, mono and stereo */
    CHECK(c2rows > 40u);              /* the 44 kHz engine rows */
    CHECK(over == 0u);
    CHECK(mix_sends == 0);
    CHECK(mixv == BENCH_MIX_VOICES && BENCH_MIX_VOICES == 8u && GROOVE_TRACKS > BENCH_MIX_VOICES);
    CHECK(!memcmp(before, &F_prj, sizeof before));        /* the project as it was */
    CHECK(F_core.hk.cpu2_on == on2 && F_core.vp.sheds == 36u && vpool_voices(&F_core.vp) == 0u);
    CHECK(!F_core.seq.tp.playing);
    {   /* the second core gone: no c2 figures, the job's row says so */
        bench_item_t it;
        CHECK(bench_item(0, 0, &it) && it.kind == BK_POOL && bench_item(0, total - 1u, &it) && it.kind == BK_SPAN);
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
        bench_io.done = 0;
        CHECK(bench_start(&B, &F_core, snap, sizeof snap, 0, only) == BENCH_OK && bench_io.total == 4u);
        for (calls = 0; (bench_io.active || bench_io.rr != bench_io.rw) && calls < 100000u; calls++) {
            bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
            while (bench_pop(&B, &res)) {
                bench_row(&res, row, sizeof row);
                n++;
                other += !(starts(row, "live") || starts(row, "mix "));
            }
        }
        CHECK(!bench_io.active && n == 2u + 2u * (BENCH_LIVE_MEAN + 1u) && other == 0u && calls < 4200u);
        CHECK(!memcmp(before, &F_prj, sizeof before) && !F_core.seq.tp.playing && F_core.vp.sheds == 36u);
    }
    {   /* (0.2.10) a clock five times as slow: every live block is late, so the late blocks' means come too (their
         * count, the events and spans a block, each stage); and the noteon kind alone (its span row with it) */
        uint32_t n = 0, lm = 0, late_n = 0, with_on = 0, without = 0, no = 0;
        float on1 = -1.0f, on2 = -1.0f, of1 = -1.0f, of2 = -1.0f, sp1 = 0.0f, sp2 = 0.0f;
        step = 3500u;
        bench_io.done = 0;
        CHECK(bench_start(&B, &F_core, snap, sizeof snap, 0, 1u << BK_LIVE) == BENCH_OK && bench_io.total == 1u);
        for (calls = 0; (bench_io.active || bench_io.rr != bench_io.rw) && calls < 100000u; calls++) {
            bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
            while (bench_pop(&B, &res)) {
                int a = 0, b2 = 0;
                bench_row(&res, row, sizeof row);
                n++;
                CHECK(strlen(row) <= RG_TEXT_MAX && starts(row, "live LOWLAT "));
                lm += starts(row + 12, "lmean ");
                if (sscanf(row + 12, "lmean n %d on %f/%f off %f/%f", &a, &on1, &on2, &of1, &of2) == 5)
                    late_n = (uint32_t)a;
                if (sscanf(row + 12, "lmean spans %f/%f noteon %d none %d", &sp1, &sp2, &a, &b2) == 4)
                    with_on = (uint32_t)a, without = (uint32_t)b2;
                if (starts(row + 12, "lmean ") || starts(row + 12, "worst ") || starts(row + 12, "late "))
                    printf("  bench: %s (a slow stand-in clock)\n", row);
            }
        }
        step = 700u;
        CHECK(!bench_io.active && n == BENCH_LIVE_ROWS && lm == 2u + BENCH_LIVE_GROUPS);
        CHECK(late_n > 1500u && late_n <= BENCH_LIVE_BLOCKS && with_on + without == late_n && with_on > 20u
              && without > with_on);
        CHECK(on1 + on2 > 0.01f && on1 + on2 < 4.0f && of1 >= 0.0f && of2 >= 0.0f && sp1 >= 1.0f && sp2 >= 1.0f);
        bench_io.done = 0;
        CHECK(bench_items(1u << BK_NOTEON) == 17u * (2u + NP_N) + 1u);
        CHECK(bench_start(&B, &F_core, snap, sizeof snap, 0, 1u << BK_NOTEON) == BENCH_OK);
        for (calls = 0; (bench_io.active || bench_io.rr != bench_io.rw) && calls < 100000u; calls++) {
            bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
            while (bench_pop(&B, &res)) {
                bench_row(&res, row, sizeof row);
                no += starts(row, "noteon ") || starts(row, "span ");
                n++;
            }
        }
        CHECK(!bench_io.active && no == 17u * (2u + NP_N) + 1u && calls < 6000u);
        CHECK(!memcmp(before, &F_prj, sizeof before) && vpool_voices(&F_core.vp) == 0u && !vpool_prof);
    }
    {   /* (0.2.13) the debt valve armed, on the slow clock (every block late, whatever is stolen: this clock counts
         * reads, not work): the governed row plays to its end through the valve's steals and mutes, and says so; the
         * row as written ends at the first mute with a line of its own; neither can run on late for long; the valve
         * is back armed and at rest after */
        uint32_t n = 0, runmax = 0, run = 0;
        int debt = -1, adm = -1, fast = -1, deep = -1, mute = -1, ablk = -1, adebt = -1, xrows = 0;
        step = 3500u;
        bench_io.done = 0;
        F_core.vlv.on = 1;
        CHECK(bench_start(&B, &F_core, snap, sizeof snap, 0, 1u << BK_LIVE | BENCH_ONLY_LIVEX) == BENCH_OK);
        CHECK(!F_core.vlv.on);
        for (calls = 0; (bench_io.active || bench_io.rr != bench_io.rw) && calls < 100000u; calls++) {
            uint32_t t0 = clk;
            bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
            run = clk - t0 > 139265u ? run + 1u : 0u;   /* (a call over a whole block: the main loop got nothing) */
            runmax = run > runmax ? run : runmax;
            while (bench_pop(&B, &res)) {
                bench_row(&res, row, sizeof row);
                n++;
                CHECK(strlen(row) <= RG_TEXT_MAX);
                (void)sscanf(row, "live LOWLAT valve debt %d admit %d fast %d deep %d mute %d", &debt, &adm, &fast, &deep,
                             &mute);
                (void)sscanf(row, "livex LOWLAT abort blk %d debt %d", &ablk, &adebt);
                xrows += starts(row, "livex ");
                if (strstr(row, " valve ") || strstr(row, " abort ") || starts(row, "live LOWLAT late"))
                    printf("  bench: %s (a slow stand-in clock, the valve armed)\n", row);
            }
        }
        step = 700u;
        CHECK(!bench_io.active && debt >= (int)CORE_DEBT_FAST && mute >= 2 && fast + deep > 0 && adm >= 0);
        CHECK(ablk >= 0 && ablk < 80 && adebt >= (int)CORE_DEBT_FAST && xrows >= 1 && n > BENCH_LIVE_MEAN);
        CHECK(runmax <= CORE_RUN_MUTE + 2u);
        CHECK(F_core.vlv.on == 1 && !F_core.vlv.hold && !F_core.vlv.debt && !F_core.mix.noshed);
        CHECK(!memcmp(before, &F_prj, sizeof before) && !F_core.seq.tp.playing);
        F_core.vlv.on = 0;
    }
    bench_io.done = 0;                       /* the default: core 1 only, though the second core runs */
    CHECK(bench_start(&B, &F_core, snap, sizeof snap, 0, 0) == BENCH_OK);
    c2rows = 0;
    seen_c2 = 0;
    for (calls = 0; (bench_io.active || bench_io.rr != bench_io.rw) && calls < 100000u; calls++) {
        bench_render(&B, &F_core, l, r, GROOVE_BLOCK);
        while (bench_pop(&B, &res)) {
            bench_row(&res, row, sizeof row);
            c2rows += strstr(row, " c2 ") != 0 && !starts(row, "c2 job") && !starts(row, "cont ") && !starts(row, "live");
            seen_c2 |= !strcmp(row, "c2 job off");
        }
    }
    CHECK(!bench_io.active && c2rows == 0u && seen_c2);
    CHECK(F_core.hk.cpu2_on == on2);
    CHECK(!memcmp(before, &F_prj, sizeof before));
}
