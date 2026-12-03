/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The bank at its end (0.3.6; docs/DESIGN.md § Storage, The bank at its end). Three ways a pattern's bytes found no
 * room and something was lost without a word, each reproduced here as it was and held as it is now:
 *  - an engine change remaps every pattern's locks to the new engine's ids, and locks under other ids can take
 *    more bytes: a pattern of the bank that outgrew it kept the old engine's ids under the new engine. Now the
 *    change is checked against the bank's room first and refused whole (-2: MEMORY FULL), nothing touched;
 *  - while playing, the pattern left at a hand-over went back to the bank with the result ignored: edits the bank
 *    had no room for were gone. Now the pattern playing goes to the bank when the next one is picked (or the chain
 *    arms it), and no room means the pick is refused as it is while stopped: the pattern plays on with its edits.
 *    Edits made after that, between the pick and the hand-over, that outgrow the bank: the pattern left stays in
 *    the spare slot as it is, queued to come back at the end of the next one, MEMORY FULL is said, and nothing
 *    else may take that slot until the bank has room for it;
 *  - an empty pattern visited takes no bytes (a bare 4-byte header before). */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "seq/params.h"

void test_bankfull(void);

static pattern_t keep, got;
static project_t prj0;
static uint8_t junk[GROOVE_BANK_BYTES];

static void run(uint32_t blocks)      /* the render and the main loop's poll, a block each */
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t i;
    for (i = 0; i < blocks; i++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        core_poll(&F_core);
    }
}

/* the bank's last entry made bytes no pattern has (never unpacked: skipped), so that `leave` bytes are free */
static void fill(uint32_t leave)
{
    uint32_t used;
    CHECK(project_bank_put(&F_prj, GROOVE_PATTERNS - 1u, junk, 0) == 0);
    used = project_bank_used(&F_prj);
    CHECK(used + leave <= GROOVE_BANK_BYTES);
    CHECK(project_bank_put(&F_prj, GROOVE_PATTERNS - 1u, junk, GROOVE_BANK_BYTES - used - leave) == 0);
    CHECK(project_bank_used(&F_prj) == GROOVE_BANK_BYTES - leave);
}

static void pattern_of(uint32_t idx, uint32_t steps)   /* pattern idx: every track that long, a kick (stopped) */
{
    uint32_t t;
    CHECK(core_pick_pattern(&F_core, idx) == 0);
    for (t = 0; t < GROOVE_TRACKS; t++)
        core_pat(&F_core)->trk[t].len = (uint8_t)steps;
    pattern_step(core_pat(&F_core), GROOVE_TRACKS, 0)->flags |= SF_TRIG;
    CHECK(core_commit(&F_core) == 0);
}

/* edits that take more bytes: n hits on a kit lane, each its own velocity */
static void grow(uint32_t lane, uint32_t n)
{
    uint32_t s;
    for (s = 0; s < n; s++) {
        step_t *st = pattern_step(core_pat(&F_core), lane, s);
        st->flags |= SF_TRIG;
        st->vel = (uint8_t)(20u + 3u * s + lane);
    }
}

static int bank_is(uint32_t idx, const pattern_t *p)
{
    uint32_t len;
    const uint8_t *b = project_bank_get(&F_prj, idx, &len);
    return !pattern_unpack(&got, b, len) && !memcmp(&got, p, sizeof got);
}

/* track 2 MIDI, pattern 2 with 16 steps and a lock of each of MIDI's lockable knobs on every one, pattern 1
 * playing: pattern 2 lives in the bank only. Its bytes there */
static uint32_t midi_locks(void)
{
    uint32_t s, id;
    param_sel_t sel;
    fx_reset();
    CHECK(core_set_engine(&F_core, 1, ENG_MIDI) == 0);
    sel = project_sel(&F_prj, 1, 0);
    CHECK(core_pick_pattern(&F_core, 1) == 0);
    for (s = 0; s < 16u; s++) {
        core_step_toggle(&F_core, 1, 1, s, 100);
        for (id = 0; id < 16u; id++) {
            const param_def_t *d = params_def(&sel, id);
            if (d && !(d->flags & PF_NOLOCK))
                CHECK(core_lock_set(&F_core, 1, s, id, d->min) == 0);
        }
    }
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    return F_prj.bank_len[1];
}

static void t_remap(void)
{
    uint32_t before, after, more, e;
    /* with room: the pattern in the bank is remapped, and takes more bytes than it did */
    before = midi_locks();
    CHECK(core_set_engine(&F_core, 1, ENG_BASS) == 0);
    after = F_prj.bank_len[1];
    CHECK(before > 0u && after > before);
    more = after - before;
    CHECK(pattern_unpack(&got, project_bank_get(&F_prj, 1, &e), F_prj.bank_len[1]) == 0 && got.nlock == 48u);
    printf("  bankfull: MIDI -> BASS, a pattern's 48 locks under the new ids: %u -> %u B in the bank\n", before, after);
    /* one byte short of that: refused whole. The engine, the track, the bank and the pattern playing as they were */
    CHECK(midi_locks() == before);
    fill(more - 1u);
    memcpy(&prj0, &F_prj, sizeof prj0);
    memcpy(&keep, core_pat(&F_core), sizeof keep);
    CHECK(core_set_engine(&F_core, 1, ENG_BASS) == -2);
    CHECK(F_prj.trk[1].engine == ENG_MIDI && !memcmp(&prj0, &F_prj, sizeof prj0));
    CHECK(!memcmp(&keep, core_pat(&F_core), sizeof keep));
    /* .. and with exactly that room it goes through */
    CHECK(midi_locks() == before);
    fill(more);
    CHECK(core_set_engine(&F_core, 1, ENG_BASS) == 0 && F_prj.trk[1].engine == ENG_BASS);
    CHECK(F_prj.bank_len[1] == after && project_bank_used(&F_prj) == GROOVE_BANK_BYTES);
    /* the selectors the check works from are the ones the change leaves, for every engine from every engine */
    for (e = 0; e < ENG_COUNT; e++) {
        uint32_t to;
        for (to = 0; to < ENG_COUNT; to++) {
            param_sel_t want, is;
            fx_reset();
            if (core_set_engine(&F_core, 3, e))
                continue;
            want = project_sel_engine(&F_prj, 3, to);
            if (core_set_engine(&F_core, 3, to))
                continue;
            is = project_sel(&F_prj, 3, 0);
            CHECK(want.engine == is.engine && want.drum == is.drum && want.ins[0] == is.ins[0] && want.ins[1] == is.ins[1]);
        }
    }
    /* a third KIT is still refused as that (-1), full bank or not */
    fx_reset();
    CHECK(core_set_engine(&F_core, 1, ENG_KIT) == 0);
    fill(0);
    CHECK(core_set_engine(&F_core, 2, ENG_KIT) == -1);
    /* an insert's type: the same check (0 here: nothing to remap) */
    CHECK(core_set_insert(&F_core, 2, 0, 1) == 0);
}

static void t_handover(void)
{
    uint32_t i, used;
    /* the pick while playing, the bank with no room for the pattern playing's edits: refused, the pattern plays on */
    fx_reset();
    pattern_of(1, 4);
    pattern_of(0, 4);
    fill(0);
    grow(GROOVE_TRACKS + 1u, 4);
    memcpy(&keep, core_pat(&F_core), sizeof keep);
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, 1) == -1 && F_core.pat_queued == CORE_NONE && !seq_queued(&F_core.seq));
    run(400);
    CHECK(F_core.pat_cur == 0u && !memcmp(&keep, core_pat(&F_core), sizeof keep) && !core_take_full(&F_core));
    /* a pattern already queued stays queued when a later pick is refused */
    fx_reset();
    pattern_of(2, 4);
    pattern_of(1, 4);
    pattern_of(0, 4);
    fill(0);
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    grow(GROOVE_TRACKS + 1u, 4);
    CHECK(core_pick_pattern(&F_core, 2) == -1 && F_core.pat_queued == 1u && seq_queued(&F_core.seq));

    /* edits after the pick that outgrow the bank: at the hand-over the pattern left stays in the spare slot,
     * queued to come back, and MEMORY FULL is to be said once */
    fx_reset();
    pattern_of(2, 4);
    pattern_of(1, 4);
    pattern_of(0, 4);
    fill(0);
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    grow(GROOVE_TRACKS + 1u, 4);
    memcpy(&keep, core_pat(&F_core), sizeof keep);
    used = project_bank_used(&F_prj);
    for (i = 0; i < 400u && F_core.pat_cur == 0u; i++)
        run(1);
    CHECK(F_core.pat_cur == 1u && F_core.pat_queued == 0u && seq_queued(&F_core.seq));
    CHECK(core_take_full(&F_core) == 1 && core_take_full(&F_core) == 0);
    CHECK(project_bank_used(&F_prj) == used && !bank_is(0, &keep));   /* (the bank: as before the edits) */
    /* while it waits there nothing else takes the slot: another pick, a commit (a SAVE's) and the pattern playing
     * picked again (which would drop the one queued) are refused; the one queued picked: it is already */
    CHECK(core_pick_pattern(&F_core, 2) == -1 && core_commit(&F_core) == -1 && core_pick_pattern(&F_core, 1) == -1);
    CHECK(core_pick_pattern(&F_core, 0) == 1 && F_core.pat_queued == 0u);
    for (i = 0; i < 400u && F_core.pat_cur == 1u; i++)
        run(1);
    CHECK(F_core.pat_cur == 0u && F_core.pat_queued == CORE_NONE && !core_take_full(&F_core));
    CHECK(!memcmp(&keep, core_pat(&F_core), sizeof keep));   /* back on it, every edit there */
    /* room made (here: the filler shorter): the pick goes through and the bank has the edits */
    fill(64);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    for (i = 0; i < 400u && F_core.pat_cur == 0u; i++)
        run(1);
    CHECK(F_core.pat_cur == 1u && F_core.pat_queued == CORE_NONE && bank_is(0, &keep) && !core_take_full(&F_core));

    /* the same, stopped while it waits: picking it takes the spare slot's copy; with room the bank gets it */
    fx_reset();
    pattern_of(2, 4);
    pattern_of(1, 4);
    pattern_of(0, 4);
    fill(0);
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    grow(GROOVE_TRACKS + 1u, 4);
    memcpy(&keep, core_pat(&F_core), sizeof keep);
    for (i = 0; i < 400u && F_core.pat_cur == 0u; i++)
        run(1);
    CHECK(F_core.pat_cur == 1u && core_take_full(&F_core) == 1);
    core_play(&F_core);
    run(8);
    CHECK(!F_core.seq.tp.playing && F_core.pat_cur == 1u && F_core.pat_queued == 0u);
    CHECK(core_pick_pattern(&F_core, 2) == -1);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_core.pat_cur == 0u && F_core.pat_queued == CORE_NONE);
    CHECK(!memcmp(&keep, core_pat(&F_core), sizeof keep));
    CHECK(core_pick_pattern(&F_core, 2) == -1);   /* (stopped, no room: as ever) */
    fill(64);
    CHECK(core_pick_pattern(&F_core, 2) == 0 && bank_is(0, &keep));

    /* the chain: it waits on the pattern the bank has no room for (one try a pass), says so once, and goes on
     * when there is room */
    fx_reset();
    pattern_of(1, 4);
    pattern_of(0, 4);
    F_prj.chain.n = 2, F_prj.chain.on = 1, F_prj.chain.pat[0] = 0, F_prj.chain.pat[1] = 1;
    core_chain_changed(&F_core);
    fill(0);
    grow(GROOVE_TRACKS + 1u, 4);
    memcpy(&keep, core_pat(&F_core), sizeof keep);
    core_play(&F_core);
    used = 0;
    for (i = 0; i < 400u; i++) {
        run(1);
        used += (uint32_t)core_take_full(&F_core);
    }
    CHECK(F_core.pat_cur == 0u && used == 1u && F_core.seq.ends >= 3u);
    CHECK(!memcmp(&keep, core_pat(&F_core), sizeof keep));
    fill(64);
    for (i = 0; i < 400u && F_core.pat_cur == 0u; i++)
        run(1);
    CHECK(F_core.pat_cur == 1u && bank_is(0, &keep) && !core_take_full(&F_core));
}

static void t_empty(void)
{
    /* an empty pattern visited: no bytes in the bank, and it loads as empty */
    fx_reset();
    pattern_of(0, 16);
    CHECK(core_pick_pattern(&F_core, 5) == 0 && core_pick_pattern(&F_core, 6) == 0 && core_pick_pattern(&F_core, 0) == 0);
    CHECK(F_prj.bank_len[5] == 0u && F_prj.bank_len[6] == 0u && F_prj.bank_len[0] > 0u);
    CHECK(project_bank_used(&F_prj) == F_prj.bank_len[0]);
    pattern_clear(&keep);
    CHECK(bank_is(5, &keep));
    /* .. and one emptied again gives its bytes back */
    CHECK(core_pick_pattern(&F_core, 5) == 0);
    grow(GROOVE_TRACKS, 4);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.bank_len[5] > PATTERN_PACK_EMPTY);
    CHECK(core_pick_pattern(&F_core, 5) == 0);
    core_clear_pattern(&F_core);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.bank_len[5] == 0u);
    /* the other ways a pattern with nothing in it goes to the bank: an empty pattern pasted over one with hits, an
     * empty one left at a hand-over while playing (each 0 bytes), an empty one doubled (its lengths are something:
     * a few bytes, which read back) */
    CHECK(core_pick_pattern(&F_core, 6) == 0 && core_copy_pattern(&F_core) == 0);
    CHECK(core_pick_pattern(&F_core, 5) == 0);
    grow(GROOVE_TRACKS, 4);
    CHECK(core_pick_pattern(&F_core, 6) == 0 && F_prj.bank_len[5] > PATTERN_PACK_EMPTY);
    CHECK(core_pick_pattern(&F_core, 5) == 0 && core_paste(&F_core, 0, 0, 0, 0) == 0);
    CHECK(core_pick_pattern(&F_core, 6) == 0 && F_prj.bank_len[5] == 0u && bank_is(5, &keep));
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, 0) == 1);
    run(400);
    CHECK(F_core.pat_cur == 0u && F_prj.bank_len[6] == 0u && !core_take_full(&F_core));
    core_play(&F_core);
    run(8);
    CHECK(core_pick_pattern(&F_core, 7) == 0 && core_double(&F_core, GROOVE_TRACKS) == GROOVE_TRACKS);
    memcpy(&keep, core_pat(&F_core), sizeof keep);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.bank_len[7] > 0u && bank_is(7, &keep));
    CHECK(fx_bank_old(&F_prj) == 0u);
}

void test_bankfull(void)
{
    t_remap();
    t_handover();
    t_empty();
}
