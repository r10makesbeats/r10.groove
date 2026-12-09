/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* A pattern's sound set (0.4.0, seq/sset.h, core.c): the pack and its reader, the bank's references and their
 * integrity, an older project's migration, the hand-over while playing, copy / paste / duplicate / CLEAR / RESET ALL /
 * UNDO, MEMORY FULL from sounds, and the hand-over's time */
#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "t.h"
#include "fixture.h"
#include "seq/sset.h"
#include "store/projfile.h"
#include "engines/engine.h"
#include "fx/fx.h"
#include "v17_project.h"

static project_t HD[2];   /* whole projects: only their heads (SSET_HEAD) are used */
#define W (&HD[0])
#define D (&HD[1])
static uint8_t pk[8192], junk[GROOVE_BANK_BYTES];
static project_t KEEP;
static uint32_t rs = 0x1234567u;
static uint32_t rnd(uint32_t n) { rs = rs * 1664525u + 1013904223u; return (rs >> 8) % n; }

static void run(uint32_t blocks)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t i;
    for (i = 0; i < blocks; i++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        core_poll(&F_core);
    }
}

static uint32_t kind(uint32_t i, uint32_t *bytes, uint32_t *ref) { return core_set_kind(&F_core, i, bytes, ref); }

static void t_pack(void)
{
    uint32_t i, t, off, n0 = 0, crc = 0;
    int n, m;
    const uint8_t *d;
    fx_reset();
    memset(HD, 0, sizeof HD);
    project_set_defaults(D);
    /* the default set: a new project's, RESET ALL's, and nothing to pack. Its bytes are part of the format
     * (SSET_BASE): a default changed without a new base changes every saved pattern that held it */
    CHECK(sset_equal(&F_prj, D) && sset_equal(F_core.defs, D) && sset_size(&F_prj, D) == 0);
    for (i = 0, d = (const uint8_t *)D; i < SSET_HEAD; i++) {
        n0 += (uint32_t)sset_is(i);
        if (sset_is(i))
            crc = (crc << 5 | crc >> 27) ^ (d[i] + i);
    }
    printf("  sset: a set is %u of a head's %u B; the default set's check %08X\n", n0, SSET_HEAD, crc);
    CHECK(n0 == 3773u && SSET_HEAD == 3848u);
    CHECK(crc == SSET_DEFAULT_CHECK);
    CHECK(!sset_is(offsetof(project_t, trk) + 1u) && !sset_is(offsetof(project_t, trk) + 2u)   /* OUT, the channel */
          && !sset_is(offsetof(project_t, trk) + 4u) && !sset_is(offsetof(project_t, clock))
          && !sset_is(offsetof(project_t, rec)) && !sset_is(offsetof(project_t, perf)) && !sset_is(SSET_HEAD));
    /* one knob: a handful of bytes, and back */
    sset_copy(W, D);
    W->trk[3].p[PID_FILTER] = (int16_t)(D->trk[3].p[PID_FILTER] - 5);
    n = sset_pack(W, D, pk, sizeof pk);
    CHECK(n == 5 && n == sset_size(W, D) && pk[0] == SSET_BASE && sset_same(W, D, pk, 5) && !sset_same(D, D, pk, 5));
    memset(W, 0x5A, SSET_HEAD);
    CHECK(sset_unpack(W, D, pk, 5, 1) == 0 && W->trk[3].p[PID_FILTER] == D->trk[3].p[PID_FILTER] - 5);
    W->trk[3].p[PID_FILTER] = D->trk[3].p[PID_FILTER];
    CHECK(sset_equal(W, D));
    /* the tempo and the key; an engine on every track; a kit of the FX family; the master and the punch-ins */
    sset_copy(W, D);
    W->bpm = 87, W->swing = 61, W->scale = SCALE_DORIAN, W->root = 7;
    printf("  sset: tempo + swing + key %d B", sset_size(W, D));
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (t != 0u)
            project_set_engine(W, t, t % 2u ? ENG_VA : ENG_KEYS);
    printf(", + 11 tracks' engines %d B", sset_size(W, D));
    for (i = 0; i < GROOVE_KIT_SOUNDS; i++)
        project_reset_sound(W, 0, i, DRUM_FX0 + i % (DRUM_FX_END - DRUM_FX0));
    printf(", + a kit of FX sounds %d B", sset_size(W, D));
    W->fx.dly[0] = (int16_t)(D->fx.dly[0] + 3), W->fx.mst[2] = (int16_t)(D->fx.mst[2] + 1), W->pin[4][1] ^= 3u;
    project_set_insert(W, GROOVE_TRACKS, 0, 2);
    W->lofi.rate = LR_22, W->live[5].chord = CHD_MIN7, W->fx.pin_target = 3;
    n = sset_pack(W, D, pk, sizeof pk);
    printf(", + FX, master, punch-ins %d B\n", n);
    CHECK(n > 100 && n < 1200 && project_set_valid(W));
    memcpy(&KEEP, W, SSET_HEAD);
    memset(W, 0, SSET_HEAD);
    CHECK(sset_unpack(W, D, pk, (uint32_t)n, 1) == 0 && sset_equal(W, &KEEP) && sset_same(W, D, pk, (uint32_t)n));
    CHECK(sset_pack(&KEEP, D, pk, (uint32_t)n - 1u) == -1);
    /* every byte of the set changed (no real set: the reader's worst case): it still packs and reads back, raw */
    for (off = 0; off < SSET_HEAD; off++)
        if (sset_is(off))
            ((uint8_t *)W)[off] = (uint8_t)(((const uint8_t *)D)[off] ^ 0xFFu);
    n = sset_pack(W, D, pk, sizeof pk);
    memcpy(&KEEP, W, SSET_HEAD);
    CHECK(n > 3773 && n < 3900 && sset_unpack(W, D, pk, (uint32_t)n, 0) == 0 && sset_equal(W, &KEEP));
    printf("  sset: the largest a set can pack to: %d B\n", n);
    CHECK(sset_unpack(W, D, pk, (uint32_t)n, 1) == -1 && sset_equal(W, D));   /* (from a file: its ranges refused) */
    /* 400 random sets: exact both ways, and each cut refused or read as a valid set, never past its bytes */
    for (i = 0; i < 400u; i++) {
        uint32_t k, edits = 1u + rnd(60);
        sset_copy(W, D);
        for (k = 0; k < edits; k++) {
            uint32_t tr = rnd(GROOVE_TRACKS), id = rnd(PID_TRACK_COUNT);
            const param_sel_t sel = project_sel(W, tr, 0);
            const param_def_t *pd = params_def(&sel, id);
            if (rnd(9) == 0u && tr)
                project_set_engine(W, tr, 1u + rnd(ENG_COUNT - 1u) == ENG_KIT ? ENG_VA : 1u + rnd(ENG_COUNT - 1u));
            else if (pd && id != PID_INS1 && id != PID_INS2 && id != PID_NOTE)
                W->trk[tr].p[id] = (int16_t)(pd->min + (int32_t)rnd((uint32_t)(pd->max - pd->min + 1)));
        }
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (W->trk[t].engine == ENG_KIT && t)
                project_set_engine(W, t, ENG_VA);
        W->bpm = (uint16_t)(GROOVE_BPM_MIN + rnd(100));
        n = sset_pack(W, D, pk, sizeof pk);
        memcpy(&KEEP, W, SSET_HEAD);
        if (!n) {                     /* (the edits all landed on the default: 0 bytes, w is d) */
            CHECK(sset_equal(W, D));
            continue;
        }
        CHECK(n > 0 && sset_unpack(W, D, pk, (uint32_t)n, 1) == 0 && sset_equal(W, &KEEP));
        for (k = 1; k < (uint32_t)n; k += 1u + rnd(7)) {
            m = sset_unpack(W, D, pk, k, 1);
            CHECK(m == -1 ? sset_equal(W, D) : project_set_valid(W));
        }
    }
    /* 20,000 strings of random bytes, each in a block of exactly its size (the sanitizers' run reads no byte past
     * it): refused with the default set left, or a set whose every range and value holds */
    for (i = 0; i < 20000u; i++) {
        uint32_t len = 1u + rnd(i % 50u ? 40u : 4000u), k;
        uint8_t *b = (uint8_t *)malloc(len);
        for (k = 0; k < len; k++)
            b[k] = (uint8_t)rnd(256);
        if (i & 1u)
            b[0] = SSET_BASE;
        memset(W, 0xA5, SSET_HEAD);
        m = sset_unpack(W, D, b, len, 1);
        CHECK(m == -1 ? sset_equal(W, D) : project_set_valid(W));
        for (k = 0; k < SSET_HEAD; k++)   /* (nothing written outside the set) */
            if (!sset_is(k) && ((const uint8_t *)W)[k] != 0xA5u)
                break;
        CHECK(k == SSET_HEAD);
        {   /* .. and as a bank entry: its parts lie inside it */
            sentry_t e;
            sentry_parse(b, len, &e);
            CHECK(e.plen <= len && e.slen <= len - e.plen && e.kind <= SSK_BAD);
        }
        free(b);
    }
    /* a head is all a set's calls may touch (the core's two are SSET_HEAD bytes): nothing above wrote past one */
    for (t = 0; t < 2u; t++) {
        const uint8_t *h = (const uint8_t *)&HD[t];
        uint32_t k;
        for (k = SSET_HEAD; k < (uint32_t)sizeof HD[t] && !h[k]; k++)
            ;
        CHECK(k == (uint32_t)sizeof HD[t]);
    }
}

/* patterns A1 .. (index 0 ..) with a kick each; A1's sounds changed */
static void two(void)
{
    fx_reset();
    fx_trig(GROOVE_TRACKS, 0, 100);
    CHECK(core_set_engine(&F_core, 3, ENG_KEYS) == 0 && core_set_insert(&F_core, 1, 0, 2) == 0);
    core_set_bpm(&F_core, 91);
    F_prj.scale = SCALE_MINOR, F_prj.root = 4;
    F_prj.fx.dly[1] = (int16_t)(F_prj.fx.dly[1] + 2);
    F_prj.trk[1].p[PID_VOL] = 33;
}

static void t_patterns(void)
{
    uint32_t sb, ref, i;
    /* A1 changed, A2 never used: every sound a new project's, the tempo and key too; A1 as it was on the way back */
    two();
    memcpy(&KEEP, &F_prj, SSET_HEAD);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && sset_equal(&F_prj, F_core.defs) && F_prj.bpm == GROOVE_BPM_DEFAULT);
    CHECK(F_core.seq.tp.bpm == (float)GROOVE_BPM_DEFAULT && F_prj.trk[3].engine == ENG_VA && F_prj.scale == SCALE_OFF);
    CHECK(kind(0, &sb, &ref) == SSK_LIT && sb > 20u && sb < 200u && core_pattern_empty(&F_core, 1));
    CHECK(core_pick_pattern(&F_core, 0) == 0 && sset_equal(&F_prj, &KEEP) && F_core.seq.tp.bpm == 91.0f);
    CHECK(F_prj.bank_len[1] == 0u);   /* (visited, untouched: no bytes) */
    /* a copy and a paste, a duplicate: the sounds go with the steps; the duplicate names the pattern it came from */
    CHECK(core_copy_pattern(&F_core) == 0 && core_dup_pattern(&F_core) == 1);
    CHECK(kind(1, &sb, &ref) == SSK_REF && ref == 0u && sb == 1u);   /* (A1 is in the bank with this very set) */
    CHECK(core_pick_pattern(&F_core, 1) == 0 && sset_equal(&F_prj, &KEEP) && (fx_pat()->kit[0][0][0].flags & SF_TRIG));
    CHECK(kind(0, &sb, &ref) == SSK_LIT);
    CHECK(core_pick_pattern(&F_core, 2) == 0 && sset_equal(&F_prj, F_core.defs));
    core_undo_mark(&F_core);
    CHECK(core_paste(&F_core, 0, 0, 0, 0) == 0 && sset_equal(&F_prj, &KEEP) && F_core.seq.tp.bpm == 91.0f);
    /* UNDO of the paste: the steps and the sounds it replaced */
    CHECK(core_undo(&F_core) == 0 && sset_equal(&F_prj, F_core.defs) && pattern_blank(fx_pat()));
    CHECK(F_core.seq.tp.bpm == (float)GROOVE_BPM_DEFAULT);
    CHECK(core_paste(&F_core, 0, 0, 0, 0) == 0 && core_pick_pattern(&F_core, 0) == 0);
    CHECK(kind(2, &sb, &ref) == SSK_REF && ref == 0u && kind(1, &sb, &ref) == SSK_REF && ref == 0u);
    /* copy-on-write, and the pattern others name edited: A (index 0) holds the set B and C name. A's cutoff moves:
     * B and C keep the old sounds (the first of them holds the set now, the other names it), A has its own; the
     * bank is not a byte bigger for the hand-on than A's new set */
    i = project_bank_used(&F_prj);
    F_prj.trk[2].p[PID_FILTER] = (int16_t)(F_prj.trk[2].p[PID_FILTER] - 9);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && sset_equal(&F_prj, &KEEP));
    CHECK(kind(1, &sb, &ref) == SSK_LIT && kind(2, &sb, &ref) == SSK_REF && ref == 1u && kind(0, &sb, &ref) == SSK_LIT);
    CHECK(project_bank_used(&F_prj) == i + sb - 1u);
    CHECK(core_pick_pattern(&F_core, 2) == 0 && sset_equal(&F_prj, &KEEP) && (fx_pat()->kit[0][0][0].flags & SF_TRIG));
    CHECK(core_pick_pattern(&F_core, 0) == 0 && !sset_equal(&F_prj, &KEEP)
          && F_prj.trk[2].p[PID_FILTER] == KEEP.trk[2].p[PID_FILTER] - 9 && (fx_pat()->kit[0][0][0].flags & SF_TRIG));
    /* .. cleared: CLEAR PATTERN empties the steps and keeps the pattern's sounds; RESET ALL makes it a pattern never
     * used (no bytes), and the pattern that named its sounds still has them */
    CHECK(core_pick_pattern(&F_core, 1) == 0);
    core_undo_mark(&F_core);
    core_clear_pattern(&F_core);
    CHECK(pattern_blank(fx_pat()) && sset_equal(&F_prj, &KEEP) && !core_pattern_empty(&F_core, 1));
    CHECK(core_undo(&F_core) == 0 && (fx_pat()->kit[0][0][0].flags & SF_TRIG) && sset_equal(&F_prj, &KEEP));
    core_clear_pattern(&F_core);
    CHECK(core_pick_pattern(&F_core, 5) == 0 && kind(1, &sb, &ref) == SSK_LIT && F_prj.bank_len[1] == sb);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && core_reset_all(&F_core) == 0 && sset_equal(&F_prj, F_core.defs));
    CHECK(F_prj.bpm == GROOVE_BPM_DEFAULT && core_pattern_empty(&F_core, 1));
    CHECK(core_pick_pattern(&F_core, 2) == 0 && F_prj.bank_len[1] == 0u && sset_equal(&F_prj, &KEEP));
    CHECK(kind(2, &sb, &ref) == SSK_LIT);
    /* the same hand-on with the naming pattern before the named one in the bank (the other way the bytes move) */
    CHECK(core_copy_pattern(&F_core) == 0 && core_pick_pattern(&F_core, 1) == 0 && core_paste(&F_core, 0, 0, 0, 0) == 0);
    CHECK(core_pick_pattern(&F_core, 2) == 0 && kind(1, &sb, &ref) == SSK_REF && ref == 2u);
    F_prj.trk[2].p[PID_FILTER] = (int16_t)(F_prj.trk[2].p[PID_FILTER] - 3);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && sset_equal(&F_prj, &KEEP) && (fx_pat()->kit[0][0][0].flags & SF_TRIG));
    CHECK(kind(1, &sb, &ref) == SSK_LIT && kind(2, &sb, &ref) == SSK_LIT && project_valid(&F_prj));
    CHECK(core_pick_pattern(&F_core, 2) == 0 && F_prj.trk[2].p[PID_FILTER] == KEEP.trk[2].p[PID_FILTER] - 3
          && (fx_pat()->kit[0][0][0].flags & SF_TRIG));
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.trk[2].p[PID_FILTER] == KEEP.trk[2].p[PID_FILTER] - 9);
    /* OUT and the MIDI channel are the project's: a pattern change leaves them, but OUT follows a track that
     * becomes a MIDI engine or stops being one, as a change of engine by hand does */
    fx_reset();
    core_set_route(&F_core, 2, ROUTE_MIDI);
    F_prj.trk[2].chan = 9;
    CHECK(core_set_engine(&F_core, 7, ENG_VA) == 0 && F_prj.trk[7].route == ROUTE_INT);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && F_prj.trk[2].route == ROUTE_MIDI && F_prj.trk[2].chan == 9u);
    CHECK(F_prj.trk[7].engine == ENG_MIDI && F_prj.trk[7].route == ROUTE_MIDI);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.trk[7].engine == ENG_VA && F_prj.trk[7].route == ROUTE_INT);
    /* save and load: several sets, each pattern its own after the load */
    two();
    CHECK(core_copy_pattern(&F_core) == 0 && core_dup_pattern(&F_core) == 1 && core_pick_pattern(&F_core, 3) == 0);
    fx_trig(1, 2, 90);
    CHECK(core_set_engine(&F_core, 1, ENG_SUB) == 0);
    core_set_bpm(&F_core, 140);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && core_commit(&F_core) == 0);
    i = projfile_len(&F_prj);
    memcpy(&KEEP, &F_prj, i);
    fx_reset();
    CHECK(projfile_read(&F_prj, (const uint8_t *)&KEEP, i) == 0);
    core_reload(&F_core);
    CHECK(!F_core.legacy && !memcmp(&F_prj, &KEEP, i) && F_prj.bpm == 91u && F_prj.trk[3].engine == ENG_KEYS);
    CHECK(core_pick_pattern(&F_core, 3) == 0 && F_prj.bpm == 140u && F_prj.trk[1].engine == ENG_SUB
          && F_prj.trk[3].engine == ENG_VA);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && F_prj.bpm == 91u && F_prj.trk[3].engine == ENG_KEYS);
    CHECK(core_pick_pattern(&F_core, 9) == 0 && sset_equal(&F_prj, F_core.defs));
    CHECK(core_pick_pattern(&F_core, 0) == 0 && core_commit(&F_core) == 0 && !memcmp(&F_prj, &KEEP, i));
    /* a bank whose reference names a pattern with no set, a set that does not read: the default sounds, the steps
     * as they are; nothing read past the entry */
    {
        static const uint8_t REF9[1] = {9}, BADLIT[6] = {SSET_BASE, 0xFF, 0xFF, 3, 0, SSET_T_LIT};
        CHECK(project_bank_put(&F_prj, 20, REF9, 1) == 0 && project_bank_put(&F_prj, 21, BADLIT, 6) == 0);
        CHECK(core_pick_pattern(&F_core, 20) == 0 && sset_equal(&F_prj, F_core.defs));
        CHECK(core_pick_pattern(&F_core, 21) == 0 && sset_equal(&F_prj, F_core.defs) && project_valid(&F_prj));
    }
}

/* the hand-over while playing: the sounds and the tempo change with the queued pattern's first step, not before */
static void t_takeover(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK], ref[64 * GROOVE_BLOCK], got[64 * GROOVE_BLOCK];
    uint32_t i, k, t, gen, blk = 0, took_at = 0;
    two();                            /* A1: KEYS on track 4, 91 bpm; A2: the defaults, a note on track 4 */
    for (t = 0; t < GROOVE_TRACKS; t++)
        fx_pat()->trk[t].len = 4;
    CHECK(core_pick_pattern(&F_core, 1) == 0);
    for (t = 0; t < GROOVE_TRACKS; t++)
        fx_pat()->trk[t].len = 4;
    core_step_toggle(&F_core, 3, 3, 0, 110);
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    memcpy(&KEEP, &F_prj, SSET_HEAD);
    core_play(&F_core);
    run(4);
    gen = F_core.set_gen;
    CHECK(core_pick_pattern(&F_core, 1) == 1 && F_core.stage_on && sset_equal(&F_prj, &KEEP));
    F_prj.trk[1].p[PID_VOL] = 44;     /* an edit after the pick: the pattern still playing's, and it keeps it */
    for (i = 0; i < 400u && F_core.pat_cur == 0u; i++) {
        int flipped = F_core.seq.queue_done == F_core.seq.queue_gen;
        if (flipped && !took_at)
            took_at = i;              /* (the render took the pattern over: half a step before it sounds) */
        if (flipped && F_core.stage_on)   /* .. and until its first step the sounds are still the old pattern's */
            CHECK(F_prj.trk[3].engine == ENG_KEYS && F_prj.bpm == 91u && F_core.seq.tp.bpm == 91.0f);
        run(1);
    }
    blk = i;
    CHECK(took_at && blk > took_at + 2u && F_core.pat_cur == 1u && F_core.set_gen != gen);
    CHECK(sset_equal(&F_prj, F_core.defs) && F_core.seq.tp.bpm == (float)GROOVE_BPM_DEFAULT && !F_core.stage_on);
    CHECK(F_core.seq.now_pstep == 0u && F_core.seq.now_frames <= GROOVE_BLOCK);   /* on its first step's block */
    /* the pattern left is in the bank with the edit made after the pick */
    CHECK(core_set_kind(&F_core, 0, 0, 0) == SSK_LIT);
    core_play(&F_core);
    run(8);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.trk[1].p[PID_VOL] == 44 && F_prj.trk[3].engine == ENG_KEYS);
    /* the audio after the hand-over is the new pattern's: A2 played from a start against A2 after A1 (the old
     * pattern's voices ring out, so the comparison starts a pattern's length later: its second pass) */
    CHECK(core_pick_pattern(&F_core, 1) == 0);
    core_reload(&F_core);
    core_play(&F_core);
    for (i = 0; i < 64u; i++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        memcpy(ref + i * GROOVE_BLOCK, l, sizeof l);
    }
    core_play(&F_core);
    run(8);
    {
        float peak = 0.0f, diff = 0.0f;
        uint32_t first = 0;
        CHECK(core_pick_pattern(&F_core, 0) == 0);
        core_reload(&F_core);
        core_play(&F_core);
        run(4);
        CHECK(core_pick_pattern(&F_core, 1) == 1);
        for (i = 0; i < 400u && F_core.pat_cur == 0u; i++)
            run(1);
        /* (the first step of A2 began in the block before this one: line the two up on a note's onset) */
        for (k = 0; k < 64u; k++) {
            core_render(&F_core, l, r, GROOVE_BLOCK);
            core_poll(&F_core);
            memcpy(got + k * GROOVE_BLOCK, l, sizeof l);
        }
        for (i = 0; i < 64u * GROOVE_BLOCK; i++)
            peak = ref[i] > peak ? ref[i] : -ref[i] > peak ? -ref[i] : peak;
        CHECK(peak > 0.02f);
        /* the same notes at the same tempo: both hold A2's note on track 4 every 4 steps at 120 bpm; the level of
         * what sounds agrees within the old voices' tails */
        for (i = 0; i < 64u * GROOVE_BLOCK; i++)
            if (got[i] > 0.5f * peak || -got[i] > 0.5f * peak) {
                first = i;
                break;
            }
        for (i = 0; i < 64u * GROOVE_BLOCK; i++)
            diff = got[i] > diff ? got[i] : -got[i] > diff ? -got[i] : diff;
        CHECK(diff > 0.5f * peak && diff < 2.0f * peak && first < 8u * GROOVE_BLOCK);
        CHECK(F_prj.trk[3].engine == ENG_VA && F_core.seq.tp.bpm == (float)GROOVE_BPM_DEFAULT);
    }
    /* a knob's turn in progress (core_t.set_hold): the sounds wait for the block after it, and nothing else does */
    two();
    for (t = 0; t < GROOVE_TRACKS; t++)
        fx_pat()->trk[t].len = 4;
    CHECK(core_pick_pattern(&F_core, 1) == 0 && core_pick_pattern(&F_core, 0) == 0);
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    F_core.set_hold = 1;
    run(400);
    CHECK(F_core.pat_cur == 0u && F_core.stage_on && F_prj.trk[3].engine == ENG_KEYS && F_prj.bpm == 91u);
    F_core.set_hold = 0;
    run(1);
    CHECK(F_core.pat_cur == 1u && !F_core.stage_on && F_prj.trk[3].engine == ENG_VA && F_prj.bpm == GROOVE_BPM_DEFAULT);
    core_play(&F_core);
    run(8);
    /* queued, queued again, taken back: the stage follows the last pick, and nothing changes when it is taken back */
    two();
    CHECK(core_pick_pattern(&F_core, 1) == 0 && core_set_engine(&F_core, 3, ENG_ORGAN) == 0);
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    memcpy(&KEEP, &F_prj, SSET_HEAD);
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, 1) == 1 && F_core.stage->trk[3].engine == ENG_ORGAN);
    CHECK(core_pick_pattern(&F_core, 2) == 1 && F_core.stage->trk[3].engine == ENG_VA && F_core.pat_queued == 2u);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && !F_core.stage_on && F_core.pat_queued == CORE_NONE);
    run(300);
    CHECK(F_core.pat_cur == 0u && sset_equal(&F_prj, &KEEP));
    /* stopped before the hand-over: the pick still stands, and a pick while stopped loads at once */
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    core_play(&F_core);
    run(8);
    CHECK(!F_core.seq.tp.playing && sset_equal(&F_prj, &KEEP));
    CHECK(core_pick_pattern(&F_core, 1) == 0 && F_prj.trk[3].engine == ENG_ORGAN && !F_core.stage_on);
    /* the chain over three patterns with their own engines and tempos */
    two();
    for (i = 0; i < 3u; i++) {
        CHECK(core_pick_pattern(&F_core, i) == 0);
        for (t = 0; t < GROOVE_TRACKS; t++)
            fx_pat()->trk[t].len = 4;
        fx_trig(GROOVE_TRACKS, 0, 100);
        CHECK(core_set_engine(&F_core, 5, i == 0u ? ENG_KEYS : i == 1u ? ENG_ORGAN : ENG_SUB) == 0);
        core_set_bpm(&F_core, (int32_t)(100u + 20u * i));
    }
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    F_prj.chain.n = 3, F_prj.chain.on = 1, F_prj.chain.pat[0] = 0, F_prj.chain.pat[1] = 1, F_prj.chain.pat[2] = 2;
    core_chain_changed(&F_core);
    core_play(&F_core);
    for (i = 0, k = 0; i < 3000u && k < 7u; i++) {
        uint32_t was = F_core.pat_cur;
        run(1);
        if (F_core.pat_cur != was) {
            static const uint8_t ENG[3] = {ENG_KEYS, ENG_ORGAN, ENG_SUB};
            uint32_t p = F_core.pat_cur;
            CHECK(p == (was + 1u) % 3u && F_prj.trk[5].engine == ENG[p] && F_prj.bpm == 100u + 20u * p);
            CHECK(F_core.seq.tp.bpm == (float)(100u + 20u * p));
            k++;
        }
    }
    CHECK(k == 7u && !core_take_full(&F_core));
    core_play(&F_core);
    run(8);
}

/* MEMORY FULL from sounds: refused whole, nothing lost */
static void fill(uint32_t leave)
{
    uint32_t used;
    CHECK(project_bank_put(&F_prj, GROOVE_PATTERNS - 1u, junk, 0) == 0);
    used = project_bank_used(&F_prj);
    CHECK(used + leave <= GROOVE_BANK_BYTES);
    CHECK(project_bank_put(&F_prj, GROOVE_PATTERNS - 1u, junk, GROOVE_BANK_BYTES - used - leave) == 0);
}

static void t_full(void)
{
    uint32_t i, sb, ref, need;
    fx_reset();
    fx_trig(GROOVE_TRACKS, 0, 100);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && core_pick_pattern(&F_core, 0) == 0);
    fill(0);
    CHECK(core_set_engine(&F_core, 3, ENG_KEYS) == 0);   /* a sound edit: now the pattern needs room for its set */
    memcpy(&KEEP, &F_prj, SSET_HEAD);
    need = (uint32_t)sset_size(&F_prj, F_core.defs) + 2u;
    CHECK(core_pick_pattern(&F_core, 1) == -1 && F_core.pat_cur == 0u && sset_equal(&F_prj, &KEEP));
    CHECK(core_commit(&F_core) == -1 && (fx_pat()->kit[0][0][0].flags & SF_TRIG));
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, 1) == -1 && F_core.pat_queued == CORE_NONE && !F_core.stage_on);
    run(200);
    CHECK(F_core.pat_cur == 0u && sset_equal(&F_prj, &KEEP));
    /* an edit after the pick that outgrows the bank: at the hand-over the pattern left waits in the spare slot and
     * its sounds in the stage; MEMORY FULL once; it comes back with every edit */
    core_play(&F_core);
    run(8);
    fill(need);
    CHECK(core_commit(&F_core) == 0 && kind(0, &sb, &ref) == SSK_LIT && sb == need + 1u);   /* (to the byte) */
    fill(64);
    for (i = 0; i < GROOVE_TRACKS; i++)
        fx_pat()->trk[i].len = 4;
    CHECK(core_commit(&F_core) == 0);
    fill(0);
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    CHECK(core_set_engine(&F_core, 4, ENG_ORGAN) == 0);
    memcpy(&KEEP, &F_prj, SSET_HEAD);
    for (i = 0; i < 400u && F_core.pat_cur == 0u; i++)
        run(1);
    CHECK(F_core.pat_cur == 1u && F_core.pat_queued == 0u && core_take_full(&F_core) == 1 && !core_take_full(&F_core));
    CHECK(sset_equal(&F_prj, F_core.defs) && sset_equal(F_core.stage, &KEEP));
    CHECK(core_pick_pattern(&F_core, 2) == -1 && core_commit(&F_core) == -1);
    for (i = 0; i < 400u && F_core.pat_cur == 1u; i++)
        run(1);
    CHECK(F_core.pat_cur == 0u && sset_equal(&F_prj, &KEEP) && F_prj.trk[4].engine == ENG_ORGAN);
    fill(200);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    for (i = 0; i < 400u && F_core.pat_cur == 0u; i++)
        run(1);
    CHECK(F_core.pat_cur == 1u && F_core.pat_queued == CORE_NONE && !core_take_full(&F_core));
    core_play(&F_core);
    run(8);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && sset_equal(&F_prj, &KEEP));
    /* a duplicate with no room for its sounds: refused, nothing changed */
    fill(0);
    CHECK(core_copy_pattern(&F_core) == 0);
    memcpy(pk, F_prj.bank_len, sizeof F_prj.bank_len);
    CHECK(core_dup_pattern(&F_core) == -2 && !memcmp(pk, F_prj.bank_len, sizeof F_prj.bank_len));
}

/* a project from before 0.4.0: its one sound set to every pattern that holds anything, so it plays as it did */
static uint32_t evs(fx_ev_t *out)
{
    uint32_t i;
    F_nev = 0;
    fx_play();
    for (i = 0; i < 400u; i++) {
        fx_run(256, 256);
        core_poll(&F_core);
    }
    fx_play();
    fx_run(512, 256);
    for (i = 0; i < F_nev; i++) {     /* (times from the run's first event) */
        out[i] = F_ev[i];
        out[i].t -= F_ev[0].t;
    }
    return F_nev;
}

static void t_migrate(void)
{
    static project_t P;
    static fx_ev_t e0[FX_EVS], e1[FX_EVS];
    uint32_t i, n0, n1, used = 0, sb, ref, lit = GROOVE_PATTERNS;
    /* 0.3.13's own file: the sound fields it saved are the working set, every pattern that holds anything has that
     * set (the first written out, the rest naming it), an empty one the defaults */
    fx_reset();
    CHECK(projfile_read(&P, V17_PROJECT, V17_PROJECT_BYTES) == 0);
    memcpy(&F_prj, &P, sizeof P);
    core_reload(&F_core);
    CHECK(!F_core.legacy && sset_equal(&F_prj, &P) && fx_bank_old(&F_prj) == 0u);
    CHECK(!memcmp(&F_prj, &P, offsetof(project_t, bank_len)));   /* (the load changed no field before the bank) */
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t k = kind(i, &sb, &ref);
        if (!P.bank_len[i]) {
            CHECK(k == SSK_DEFAULT && F_prj.bank_len[i] == 0u);
            continue;
        }
        used++;
        if (lit == GROOVE_PATTERNS) {
            CHECK(k == SSK_LIT && F_prj.bank_len[i] == P.bank_len[i] + sb);
            lit = i;
            printf("  sset: 0.3.13's project (v17_project.h): its sound set %u B written out once", sb - 3u);
        } else {
            CHECK(k == SSK_REF && ref == lit && F_prj.bank_len[i] == P.bank_len[i] + 1u);
        }
    }
    printf(", named by %u more patterns; bank %u -> %u B\n", used - 1u, project_bank_used(&P),
           project_bank_used(&F_prj));
    CHECK(used >= 2u);
    /* every used pattern plays the events it played with the project's one set: its sounds are that set */
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        if (!P.bank_len[i] || i == P.pattern)
            continue;
        memcpy(&F_prj, &P, sizeof P);
        core_reload(&F_core);
        CHECK(core_pick_pattern(&F_core, i) == 0 && F_core.pat_cur == i);
        sset_copy(&F_prj, &P);        /* (as the firmware before: whatever was picked, the project's one set) */
        n0 = evs(e0);
        memcpy(&F_prj, &P, sizeof P);
        core_reload(&F_core);
        CHECK(core_pick_pattern(&F_core, i) == 0 && sset_equal(&F_prj, &P));
        n1 = evs(e1);
        CHECK(n0 > 4u && n0 == n1 && !memcmp(e0, e1, n0 * sizeof e0[0]));
    }
    /* .. and an empty one is a pattern never used: the default sounds (the intended change) */
    memcpy(&F_prj, &P, sizeof P);
    core_reload(&F_core);
    for (i = 0; i < GROOVE_PATTERNS && P.bank_len[i]; i++)
        ;
    CHECK(core_pick_pattern(&F_core, i) == 0 && sset_equal(&F_prj, F_core.defs) && !sset_equal(&P, F_core.defs));
    CHECK(core_pick_pattern(&F_core, lit) == 0 && sset_equal(&F_prj, &P));
    /* a version-18 file of 0.4.0's first slice (patterns in version 10, no sounds behind them): the same */
    memcpy(&F_prj, &P, sizeof P);
    core_reload(&F_core);
    CHECK(F_prj.version == PROJECT_VERSION && core_commit(&F_core) == 0);
    for (i = 0; i < GROOVE_PATTERNS; i++) {   /* (its bank as that slice wrote it) */
        uint32_t l;
        const uint8_t *b = sset_bank_pattern(&F_prj, i, &l);
        static uint8_t tmp[GROOVE_UNDO_BYTES];
        memcpy(tmp, b, l);
        if (l)
            tmp[2] = 10u;
        CHECK(project_bank_put(&F_prj, i, tmp, l) == 0);
    }
    n0 = projfile_len(&F_prj);
    memcpy(&KEEP, &F_prj, n0);
    fx_reset();
    CHECK(projfile_check((const uint8_t *)&KEEP, n0) == 0 && projfile_read(&F_prj, (const uint8_t *)&KEEP, n0) == 0);
    core_reload(&F_core);
    CHECK(!F_core.legacy && kind(lit, &sb, &ref) == SSK_LIT && sset_equal(&F_prj, &P));
    /* a bank with no room for the set (an older firmware's, filled to its end): the patterns stay as they were, play
     * with the sounds at hand as they did, and are written as that firmware's; an empty pattern, a paste and a
     * duplicate are refused (MEMORY FULL) until there is room, then every pattern gets the set */
    memcpy(&F_prj, &KEEP, n0);
    used = project_bank_used(&F_prj);
    CHECK(project_bank_put(&F_prj, 60, junk, GROOVE_BANK_BYTES - used - 10u) == 0);
    core_reload(&F_core);
    CHECK(F_core.legacy && kind(lit, &sb, &ref) == SSK_NONE && sset_equal(&F_prj, &P));
    for (i = 0; i < GROOVE_PATTERNS; i++)
        if (P.bank_len[i] && i != F_core.pat_cur)
            break;
    CHECK(core_pick_pattern(&F_core, i) == 0 && sset_equal(&F_prj, &P) && F_core.legacy);
    CHECK(core_pick_pattern(&F_core, 40) == -1 && F_core.pat_cur == i && sset_equal(&F_prj, &P));
    CHECK(core_copy_pattern(&F_core) == 0 && core_dup_pattern(&F_core) == -2);
    CHECK(core_paste(&F_core, 0, 0, 0, 0) == -1 && core_take_full(&F_core) == 1 && sset_equal(&F_prj, &P));
    core_play(&F_core);
    run(4);
    CHECK(core_pick_pattern(&F_core, lit == i ? P.pattern : lit) == 1 && !F_core.stage_on);
    core_play(&F_core);
    run(8);
    CHECK(project_bank_put(&F_prj, 60, junk, 0) == 0);
    CHECK(core_pick_pattern(&F_core, 40) == 0 && !F_core.legacy && sset_equal(&F_prj, F_core.defs));
    CHECK(core_pick_pattern(&F_core, i) == 0 && sset_equal(&F_prj, &P) && kind(i, &sb, &ref) != SSK_NONE);
}

/* the hand-over's own work in the render: the exchange of two sets, routes and tempo (core_sets_take) */
static void t_time(void)
{
    uint32_t i, n = 20000u;
    clock_t t0;
    double us;
    two();
    CHECK(core_pick_pattern(&F_core, 1) == 0 && core_pick_pattern(&F_core, 0) == 0);
    t0 = clock();
    for (i = 0; i < n; i++)
        sset_swap(&F_prj, F_core.stage);
    us = (double)(clock() - t0) * 1e6 / (double)CLOCKS_PER_SEC / (double)n;
    printf("  sset: the hand-over's exchange of two sets (3,773 B each way): %.2f us here\n", us);
    CHECK(us < 50.0);
}

void test_sset(void)
{
    memset(junk, 0xEE, sizeof junk);
    t_pack();
    t_patterns();
    t_takeover();
    t_full();
    t_migrate();
    t_time();
}
