/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Build and run each actual bench selection on a host with a stand-in
 * clock. The regular unit suite runs the union (test_bench.c). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fixture.h"
#include "dev/bench.h"
#include "grv_dev.h"

int t_fail, t_checks;
static uint32_t ticks(void)
{
    static uint32_t clk;
    return clk += 700;
}
static uint8_t snapshot[BENCH_SNAP_BYTES], before[BENCH_SNAP_BYTES];

int main(void)
{
    uint32_t calls = 0, seen = 0, i, n = bench_items(0);
    float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    bench_res_t row;
    const uint32_t live = 1u << BK_SONG | 1u << BK_LIVE | BENCH_ONLY_LIVEX;
    const uint32_t lab = 1u << BK_CACHE | 1u << BK_CONT | 1u << BK_MICRO;
    const uint32_t cal = ((1u << BENCH_ONLY_BITS) - 1u) & ~(live | lab);
    uint32_t expected, missing;
#if defined(DEV_CAL)
    expected = cal, missing = live;
#elif defined(DEV_LIVE)
    expected = live, missing = cal | lab;
#else
    expected = lab, missing = cal;
    assert(bench_items(1u << BK_CACHE) == 1u + 9u + 8u + BC_COUNT);
#endif
    fx_reset();
    core_demo(&F_core);
    F_core.hk.ticks = ticks;
    memcpy(before, &F_prj, sizeof before);
    assert(n > 0 && bench_dev_built() && bench_dev_supports(expected));
    assert(!bench_dev_supports(expected | missing));
    assert(bench_dev_start(&F_core, snapshot, sizeof snapshot, 0, missing) == BENCH_ABSENT);
    assert(!bench_io.active && !memcmp(before, &F_prj, sizeof before));
    assert(bench_dev_start(&F_core, snapshot, sizeof snapshot, 0, 0) == BENCH_OK);
    while (bench_io.active && ++calls < 100000u) {
        bench_dev_render(&F_core, l, r, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK; i++)
            assert(l[i] == 0.0f && r[i] == 0.0f);
        while (bench_dev_pop(&row)) {
            char line[128];
            assert(bench_row(&row, line, sizeof line));
            seen |= row.kind == BK_LIVE && row.id ? BENCH_ONLY_LIVEX : 1u << row.kind;
        }
    }
    assert(!bench_io.active && bench_io.item == n);
    assert((seen & expected) == expected && !memcmp(before, &F_prj, sizeof before));
    printf("bench group: %u items, %u silent blocks, project restored\n", (unsigned)n, (unsigned)calls);
    return t_fail != 0;
}
