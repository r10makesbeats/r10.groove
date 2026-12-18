/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Round Q (0.2.21). The pattern chain: PLAY starts at its first entry; each entry hands over at its pattern's end
 * (patterns of 4, 8 and 2 steps: on the step, not a bar), a pattern twice in a row plays twice, the end wraps to the
 * first; a pattern picked by hand plays next and the chain goes on from its place, one the chain does not hold
 * pauses it until one it holds is picked; CHAIN on while playing joins at the pattern playing; a stop lets go; a
 * save and load keep it, a version 10 file loads with it empty and off and its patterns as they were. Program change:
 * in picks a pattern only with PRG CHG IN, 0 .. 63, and is not sent back; out goes on channel 16 when the pattern
 * playing changes (stopped: the pick; playing: the hand-over), never for a pattern that follows itself, never with
 * PRG CHG off. An engine's own chain start: PIANO's REL, kept across an engine change once the user has moved it. */
#include <stddef.h>
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "store/projfile.h"
#include "voice/chain.h"
#include "engines/piano.h"

void test_chain(void);

static void run(uint32_t blocks)      /* the render and the main loop's poll, a block each */
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t i;
    for (i = 0; i < blocks; i++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        core_poll(&F_core);
    }
}

/* run until the pattern playing or the chain's entry changes (at most 400 blocks); the global step the sequencer
 * had just put out then (it works a little ahead of the sound: the hand-over is on that step) */
static uint32_t until_change(void)
{
    uint32_t pat = F_core.pat_cur, pos = F_core.chain_pos, i;
    for (i = 0; i < 400u && F_core.pat_cur == pat && F_core.chain_pos == pos; i++)
        run(1);
    return F_core.seq.gnext - 1u;
}

static void pattern_of(uint32_t idx, uint32_t steps)   /* pattern idx: every track that long (stopped) */
{
    uint32_t t;
    core_pick_pattern(&F_core, idx);
    for (t = 0; t < GROOVE_TRACKS; t++)
        core_pat(&F_core)->trk[t].len = (uint8_t)steps;
    pattern_step(core_pat(&F_core), GROOVE_TRACKS, 0)->flags |= SF_TRIG;   /* (a kick: it packs to something) */
    core_commit(&F_core);
}

static void chain_of(const uint8_t *pat, uint32_t n)
{
    uint32_t i;
    F_prj.chain.n = (uint8_t)n;
    F_prj.chain.on = 1;
    for (i = 0; i < n; i++)
        F_prj.chain.pat[i] = pat[i];
    core_chain_changed(&F_core);
}

static uint32_t pcs(uint32_t *last)   /* program changes in the MIDI out capture; the last one's pattern */
{
    uint32_t i, k = 0;
    for (i = 0; i < F_nmidi; i++)
        if ((F_midi[i] >> 8 & 0xFFu) == (0xC0u | CORE_PRG_CHAN)) {
            k++;
            *last = F_midi[i] >> 16 & 127u;
        }
    return k;
}

static void t_order(void)
{
    static const uint8_t CH[4] = {0, 1, 1, 2};
    uint32_t g;
    fx_reset();
    pattern_of(0, 4);
    pattern_of(1, 8);
    pattern_of(2, 2);
    pattern_of(5, 4);
    CHECK(F_core.pat_cur == 5u && F_core.chain_pos == CORE_NONE);
    chain_of(CH, 4);
    CHECK(F_core.chain_pos == CORE_NONE);             /* (stopped: not followed) */
    core_play(&F_core);               /* PLAY: the first entry, whatever was selected; the second is queued once
                                       * the first step is out (before it, it would take over at once) */
    CHECK(F_core.pat_cur == 0u && F_core.chain_pos == 0u && F_core.pat_queued == CORE_NONE);
    run(3);
    CHECK(F_core.pat_cur == 0u && F_core.chain_pos == 0u && F_core.pat_queued == 1u);
    g = until_change();               /* pattern 0 is 4 steps: pattern 1 on step 4 */
    CHECK(F_core.pat_cur == 1u && F_core.chain_pos == 1u && g == 4u && F_core.pat_queued == CORE_NONE);
    g = until_change();               /* .. twice: the entry moves on at its end, the pattern stays */
    CHECK(F_core.pat_cur == 1u && F_core.chain_pos == 2u && g == 12u && F_core.pat_queued == 2u);
    g = until_change();
    CHECK(F_core.pat_cur == 2u && F_core.chain_pos == 3u && g == 20u);
    g = until_change();               /* 2 steps on: round to the first entry */
    CHECK(F_core.pat_cur == 0u && F_core.chain_pos == 0u && g == 22u && F_prj.pattern == 0u);
    /* a pattern picked by hand while it runs: it plays next, the chain goes on from its place in the list */
    CHECK(core_pick_pattern(&F_core, 2) == 1);
    g = until_change();
    CHECK(F_core.pat_cur == 2u && F_core.chain_pos == 3u && g == 26u && F_core.pat_queued == 0u);
    until_change();
    CHECK(F_core.pat_cur == 0u && F_core.chain_pos == 0u);
    /* .. picked and taken back before the end: the chain's own next again */
    CHECK(core_pick_pattern(&F_core, 2) == 1 && core_pick_pattern(&F_core, 0) == 0);
    run(1);
    CHECK(F_core.pat_queued == 1u && F_core.chain_pos == 0u);
    until_change();
    CHECK(F_core.pat_cur == 1u && F_core.chain_pos == 1u);
    /* one the chain does not hold: it plays, the chain pauses (and stays on it) until one it holds is picked */
    CHECK(core_pick_pattern(&F_core, 5) == 1);
    until_change();
    CHECK(F_core.pat_cur == 5u && F_core.chain_pos == CORE_CHAIN_PAUSED && F_core.pat_queued == CORE_NONE);
    run(200);
    CHECK(F_core.pat_cur == 5u && F_core.chain_pos == CORE_CHAIN_PAUSED);
    CHECK(core_pick_pattern(&F_core, 2) == 1);
    until_change();
    CHECK(F_core.pat_cur == 2u && F_core.chain_pos == 3u && F_core.pat_queued == 0u);
    /* CHAIN off: not followed, its own hand-over taken back: the pattern playing stays; on again: from it */
    F_prj.chain.on = 0;
    run(1);
    CHECK(F_core.chain_pos == CORE_NONE && F_core.pat_queued == CORE_NONE);
    run(200);
    CHECK(F_core.pat_cur == 2u);
    F_prj.chain.on = 1;
    run(1);
    CHECK(F_core.chain_pos == 3u && F_core.pat_queued == 0u);
    until_change();
    CHECK(F_core.pat_cur == 0u && F_core.chain_pos == 0u && F_core.pat_queued == 1u);
    /* an edit while it runs: the next entry is what the list says now */
    F_prj.chain.pat[1] = 2;
    core_chain_changed(&F_core);
    run(1);
    CHECK(F_core.pat_queued == 2u);
    until_change();
    CHECK(F_core.pat_cur == 2u && F_core.chain_pos == 1u);
    core_play(&F_core);               /* stop: let go, nothing left queued */
    run(4);
    CHECK(!F_core.seq.tp.playing && F_core.chain_pos == CORE_NONE && F_core.pat_queued == CORE_NONE);
    /* one entry: its pattern, round and round */
    F_prj.chain.n = 1;
    F_prj.chain.pat[0] = 1;
    core_play(&F_core);
    run(300);
    CHECK(F_core.pat_cur == 1u && F_core.chain_pos == 0u && F_core.pat_queued == CORE_NONE);
    core_play(&F_core);
    run(4);
    /* an empty chain that is on: nothing (PLAY plays the pattern selected) */
    F_prj.chain.n = 0;
    core_pick_pattern(&F_core, 5);
    core_play(&F_core);
    run(100);
    CHECK(F_core.pat_cur == 5u && F_core.chain_pos == CORE_NONE);
    core_play(&F_core);
    run(4);
}

static void t_store(void)
{
    static const uint8_t CH[3] = {7, 0, 63};
    static uint8_t blob[PROJECT_BYTES];
    static project_t P2;
    uint32_t n, n10, used, i;
    fx_reset();
    pattern_of(0, 4);
    pattern_of(7, 8);
    chain_of(CH, 3);
    CHECK(project_valid(&F_prj));
    n = projfile_len(&F_prj);
    memcpy(blob, &F_prj, n);
    CHECK(projfile_check(blob, n) == 0 && projfile_read(&P2, blob, n) == 0);
    CHECK(P2.chain.n == 3u && P2.chain.on == 1u && P2.chain.pat[0] == 7u && P2.chain.pat[2] == 63u);
    CHECK(!memcmp(&P2, &F_prj, n));
    /* a chain past its bounds is no project */
    blob[offsetof(project_t, chain) + 2] = 64;
    CHECK(projfile_read(&P2, blob, n) != 0);
    blob[offsetof(project_t, chain) + 2] = 7;
    blob[offsetof(project_t, chain)] = PRJ_CHAIN + 1u;
    CHECK(projfile_read(&P2, blob, n) != 0);
    /* the same project as version 10 wrote it: no chain, the bank its 20 bytes lower */
    CHECK(sizeof(project_chain_t) == 20u && offsetof(project_t, chain) == 3976u);
    used = n - PROJFILE_HEAD_BYTES;
    memcpy(blob, &F_prj, offsetof(project_t, chain));
    memcpy(blob + offsetof(project_t, chain), F_prj.bank, used);
    blob[offsetof(project_t, version)] = 10;
    blob[offsetof(project_t, size)] = (uint8_t)(28552u & 255u);
    blob[offsetof(project_t, size) + 1] = (uint8_t)(28552u >> 8);
    n10 = n - 20u - PROJECT_NAME;
    memset(&P2, 0xA5, sizeof P2);
    CHECK(projfile_check(blob, n10) == 0 && projfile_read(&P2, blob, n10) == 0);
    CHECK(P2.version == PROJECT_VERSION && P2.size == sizeof P2 && P2.chain.n == 0u && P2.chain.on == 0u);
    for (i = 0; i < PRJ_CHAIN; i++)
        CHECK(P2.chain.pat[i] == 0u);
    CHECK(!memcmp(P2.bank_len, F_prj.bank_len, sizeof P2.bank_len) && !memcmp(P2.bank, F_prj.bank, used));
    CHECK(!memcmp(P2.trk, F_prj.trk, sizeof P2.trk) && !memcmp(P2.pin, F_prj.pin, sizeof P2.pin));
    CHECK(projfile_check(blob, n10 + 1u) != 0 && projfile_check(blob, n10 - 1u) != 0);
    CHECK(projfile_check(blob, n) != 0);   /* (version 10 with this version's length: no) */
}

static void t_prg(void)
{
    static const uint8_t CH[3] = {0, 0, 1};
    uint32_t last = 99, i;
    fx_reset();
    pattern_of(0, 4);
    pattern_of(1, 4);
    pattern_of(3, 4);
    core_pick_pattern(&F_core, 0);
    run(2);
    F_nmidi = 0;
    /* in: only with PRG CHG IN, 0 .. 63, any channel */
    core_midi_in(&F_core, 0x0Cu | 0xC3u << 8 | 3u << 16);
    CHECK(core_take_pc(&F_core) == -1);
    F_core.prg = CORE_PRG_IN;
    core_midi_in(&F_core, 0x0Cu | 0xC3u << 8 | 64u << 16);
    CHECK(core_take_pc(&F_core) == -1);
    core_midi_in(&F_core, 0x0Cu | 0xC3u << 8 | 3u << 16);
    CHECK(core_take_pc(&F_core) == 3 && core_take_pc(&F_core) == -1);
    /* out: stopped, the pick; with PRG CHG off, nothing */
    core_pick_pattern(&F_core, 3);
    run(2);
    CHECK(pcs(&last) == 0u);          /* (IN only; and this one was a program change's: quiet either way) */
    F_core.prg = CORE_PRG_IN | CORE_PRG_OUT;
    core_pick_pattern(&F_core, 1);
    run(2);
    CHECK(pcs(&last) == 1u && last == 1u);
    core_pick_pattern(&F_core, 1);    /* (the same again: nothing changed, nothing sent) */
    run(2);
    CHECK(pcs(&last) == 1u);
    /* a program change in is not sent back */
    core_midi_in(&F_core, 0x0Cu | 0xC0u << 8 | 3u << 16);
    CHECK(core_take_pc(&F_core) == 3 && core_pick_pattern(&F_core, 3) == 0);
    run(2);
    CHECK(pcs(&last) == 1u && F_core.pat_cur == 3u);
    /* playing: the chain's hand-overs, each once, on the block of its first step; a pattern that follows itself
     * sends nothing */
    chain_of(CH, 3);
    F_nmidi = 0;
    core_play(&F_core);
    run(2);
    CHECK(pcs(&last) == 1u && last == 0u);            /* PLAY went to the first entry: told */
    until_change();
    run(24);
    CHECK(F_core.chain_pos == 1u && pcs(&last) == 1u);   /* 0 again: quiet */
    for (i = 0; i < 400u && !(F_core.seq.queue_on && F_core.seq.queue_done == F_core.seq.queue_gen); i++)
        run(1);                       /* the render took the pattern over half a step before it sounds: nothing yet */
    CHECK(F_core.pat_cur == 0u && pcs(&last) == 1u);   /* (0.4.0: the main loop follows with the first step, when the
                                                         * pattern's sounds take over) */
    for (i = 0; i < 40u && pcs(&last) == 1u; i++)
        run(1);
    CHECK(F_core.pat_cur == 1u);
    CHECK(pcs(&last) == 2u && last == 1u && F_core.seq.tp.step == 8u);   /* .. then with its first step, step 8 */
    until_change();
    run(24);
    CHECK(F_core.pat_cur == 0u && pcs(&last) == 3u && last == 0u);
    F_core.prg = 0;
    until_change();
    until_change();
    run(24);
    CHECK(F_core.pat_cur == 1u && pcs(&last) == 3u);
    core_play(&F_core);
    run(4);
}

/* an engine's own start for the chain (engine.h engine_start) */
static void t_engine_start(void)
{
    const uint32_t rel = PID_AENV + CH_REL;
    int32_t reg;
    uint32_t n;
    fx_reset();
    reg = CH_AENV[CH_REL].def;
    CHECK(engine_start(ENG_PIANO, &n)[0].pid == rel && n == 1u && PIANO_START[0].raw == 80);
    engine_start(ENG_KEYS, &n);
    CHECK(n == 0u);
    for (n = 0; n < GROOVE_TRACKS; n++)               /* a new project: no PIANO, the registry's everywhere */
        CHECK(project_base(&F_prj, n, 0, rel) == reg);
    CHECK(core_set_engine(&F_core, 3, ENG_PIANO) == 0 && project_base(&F_prj, 3, 0, rel) == 80);
    CHECK(core_set_engine(&F_core, 3, ENG_VA) == 0 && project_base(&F_prj, 3, 0, rel) == reg);   /* back: its own */
    /* the user's REL is kept: moved on PIANO, then another engine; moved on VA, then PIANO */
    core_set_engine(&F_core, 3, ENG_PIANO);
    project_set_base(&F_prj, 3, 0, rel, 95);
    core_set_engine(&F_core, 3, ENG_KEYS);
    CHECK(project_base(&F_prj, 3, 0, rel) == 95);
    project_set_base(&F_prj, 3, 0, rel, 40);
    core_set_engine(&F_core, 3, ENG_PIANO);
    CHECK(project_base(&F_prj, 3, 0, rel) == 40);
    core_set_engine(&F_core, 3, ENG_PIANO);           /* (the same engine again: its start, nothing else) */
    CHECK(project_base(&F_prj, 3, 0, rel) == 40);
    /* a REL that happens to sit on the registry's default counts as untouched: PIANO's start */
    project_set_base(&F_prj, 3, 0, rel, reg);
    core_set_engine(&F_core, 3, ENG_VA);
    core_set_engine(&F_core, 3, ENG_PIANO);
    CHECK(project_base(&F_prj, 3, 0, rel) == 80 && project_valid(&F_prj));
}

void test_chain(void)
{
    t_order();
    t_store();
    t_prg();
    t_engine_start();
}
