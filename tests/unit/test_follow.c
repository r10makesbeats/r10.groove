/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* 0.5.5, chord follow and the conductor (docs/DESIGN.md § Chord follow and the conductor; shared spec § 3). The
 * maths (a chord's root, the nearest way, the nearest tone); a bass (track 2) following a chord track (track 3,
 * after it in the order: the leaders are judged first) with FIT ROOT and TONES, the leader resting on its last
 * chord; FOLLOW OFF the notes as written; the conductor looping on 48 steps over a 16-step pattern; the pattern pack
 * with a conductor and the version 12 reader; a version 22 project loading with FOLLOW OFF and playing the same; the
 * MIDI out (what the export's pattern.mid takes) as heard. */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "seq/follow.h"
#include "seq/live.h"
#include "store/projfile.h"

void test_follow(void);

#define BASS 1u                       /* the default project's track 2 (BASS) */
#define CHORDS 2u                     /* .. track 3 (KEYS) */
#define MT 7u                         /* .. track 8 (MIDI) */

static void maths(void)
{
    uint8_t n[GROOVE_CHORD] = {60, 64, 67, 64};
    fol_chord_t c;
    CHECK(fol_root(1u << 0 | 1u << 4 | 1u << 7, 60) == 0u);     /* C E G: C */
    CHECK(fol_root(1u << 9 | 1u << 0 | 1u << 4, 57) == 9u);     /* A C E: A */
    CHECK(fol_root(1u << 4 | 1u << 7 | 1u << 0, 64) == 0u);     /* E G C (an inversion): C */
    CHECK(fol_shift(0, 5) == 5 && fol_shift(0, 7) == -5 && fol_shift(7, 0) == 5 && fol_shift(0, 6) == 6
          && fol_shift(2, 2) == 0);
    CHECK(fol_fit(62, 1u << 0 | 1u << 4) == 60u);              /* D between C and E: the lower */
    CHECK(fol_fit(63, 1u << 0 | 1u << 4) == 64u && fol_fit(66, 1u << 7) == 67u && fol_fit(60, 1u) == 60u);
    fol_of_notes(n, 3, &c);
    CHECK(c.pc == (1u << 0 | 1u << 4 | 1u << 7) && c.root == 0u);
    c.pc = (uint16_t)(1u << 5 | 1u << 9 | 1u << 0), c.root = 5;   /* F A C */
    CHECK(fol_apply(n, 3, 0, &c, FIT_ROOT) == 3u && n[0] == 65u && n[1] == 69u && n[2] == 72u);
    n[0] = 60, n[1] = 62, n[2] = 64;  /* C D E -> F G A, TONES: F, F (G folds down), A: two left */
    CHECK(fol_apply(n, 3, 0, &c, FIT_TONES) == 2u && n[0] == 65u && n[1] == 69u);
    n[0] = 125;                       /* (past MIDI's range: down an octave) */
    c.root = 6;
    CHECK(fol_apply(n, 1, 0, &c, FIT_ROOT) == 1u && n[0] == 119u);
}

static void note(uint32_t lane, uint32_t step, uint32_t a, uint32_t b, uint32_t k)
{
    uint8_t *nt = pattern_notes(fx_pat(), lane, step);
    fx_trig(lane, step, 100);
    nt[0] = (uint8_t)a;
    nt[1] = (uint8_t)(b ? b : GROOVE_NOTE_NONE);
    nt[2] = (uint8_t)(k ? k : GROOVE_NOTE_NONE);
}

/* the n-th note-on on lane, its note (-1 none) */
static int32_t on(uint32_t lane, uint32_t n)
{
    const fx_ev_t *e = fx_nth(EV_NOTE_ON, (int)lane, n);
    return e ? e->e.note : -1;
}

/* the bass: C on 1, D on 5 (not a tone of C), C on 9, E on 13; the chords: C E G on 1, F A C on 9 (resting on 13) */
static void song(uint32_t follow, uint32_t fit)
{
    fx_reset();
    F_prj.clock_out = 0;
    note(BASS, 0, 36, 0, 0);
    note(BASS, 4, 38, 0, 0);
    note(BASS, 8, 36, 0, 0);
    note(BASS, 12, 40, 0, 0);
    note(CHORDS, 0, 60, 64, 67);
    note(CHORDS, 8, 65, 69, 72);
    F_prj.trk[BASS].p[PID_FOLLOW] = (int16_t)follow;
    F_prj.trk[BASS].p[PID_FIT] = (int16_t)fit;
    fx_play();
    fx_run((uint32_t)(fx_spp() * 32.5f), 256);
}

static void follow_track(void)
{
    song(0, FIT_ROOT);                /* OFF: as written */
    CHECK(!project_is_kit(&F_prj, BASS) && !project_is_kit(&F_prj, CHORDS));
    CHECK(on(BASS, 0) == 36 && on(BASS, 1) == 38 && on(BASS, 2) == 36 && on(BASS, 3) == 40 && on(BASS, 4) == 36);
    song(CHORDS + 1u, FIT_ROOT);      /* ROOT: the F chord moves the second half up a fourth (the leader resting on
                                       * 13 keeps F); the next pass starts on C again */
    CHECK(on(BASS, 0) == 36 && on(BASS, 1) == 38 && on(BASS, 2) == 41 && on(BASS, 3) == 45 && on(BASS, 4) == 36);
    CHECK(on(CHORDS, 3) == 65 && F_core.seq.lead_root[CHORDS] == 0u);   /* (the leader as written; ended on C) */
    song(CHORDS + 1u, FIT_TONES);     /* TONES: D to the nearer tone of C E G (C and E tie: C), E + 5 = A is F's */
    CHECK(on(BASS, 0) == 36 && on(BASS, 1) == 36 && on(BASS, 2) == 41 && on(BASS, 3) == 45);
    /* the note-offs match what sounded */
    {
        const fx_ev_t *o = fx_nth(EV_NOTE_OFF, (int)BASS, 2);
        CHECK(o && o->e.note == 41u);
    }
    /* a follow onto itself or a KIT, and a loop of two: as written */
    song(BASS + 1u, FIT_ROOT);
    CHECK(on(BASS, 2) == 36);
    song(1u, FIT_ROOT);               /* (track 1: the KIT) */
    CHECK(on(BASS, 2) == 36);
    fx_reset();
    note(BASS, 8, 36, 0, 0);
    note(CHORDS, 8, 65, 69, 72);
    F_prj.trk[BASS].p[PID_FOLLOW] = CHORDS + 1u, F_prj.trk[CHORDS].p[PID_FOLLOW] = BASS + 1u;
    fx_play();
    fx_run((uint32_t)(fx_spp() * 12.5f), 256);
    CHECK(on(BASS, 0) == 36 && on(CHORDS, 0) == 65);
    /* a leader that has not played yet: its lane's last chord stands in (the F on 9), so the first pass sounds as the
     * others; a chain: the MIDI track follows the bass, which follows the chords */
    fx_reset();
    note(BASS, 0, 36, 0, 0);
    note(CHORDS, 8, 65, 69, 72);
    note(MT, 0, 48, 0, 0);
    F_prj.trk[BASS].p[PID_FOLLOW] = CHORDS + 1u;
    F_prj.trk[MT].p[PID_FOLLOW] = BASS + 1u;
    fx_play();
    fx_run((uint32_t)(fx_spp() * 4.5f), 256);
    CHECK(on(BASS, 0) == 41 && on(MT, 0) == 53);
}

static void conductor(void)
{
    pcond_t *c;
    uint32_t i;
    fx_reset();
    F_prj.scale = SCALE_MAJOR, F_prj.root = 0;
    note(BASS, 0, 36, 0, 0);
    c = &fx_pat()->cnd;
    CHECK(core_cnd_set(&F_core, 0, 0, CHD_TRIAD, 16) == 0 && core_cnd_set(&F_core, 1, 5, CHD_MAJ7, 16) == 0
          && core_cnd_set(&F_core, 2, 7, CHD_DOM7, 16) == 0 && core_cnd_set(&F_core, 4, 0, CHD_MAJ, 16) == -1);
    CHECK(c->n == 3u && cnd_total(c) == 48u && cnd_at(c, 0) == 0 && cnd_at(c, 17) == 1 && cnd_at(c, 47) == 2
          && cnd_at(c, 48) == 0);
    F_prj.trk[BASS].p[PID_FOLLOW] = FOL_COND;
    fx_play();
    fx_run((uint32_t)(fx_spp() * 64.5f), 256);
    /* the pattern is 16 steps, the conductor 48: C, F (+5), G (the nearest way: -5), C */
    CHECK(on(BASS, 0) == 36 && on(BASS, 1) == 41 && on(BASS, 2) == 31 && on(BASS, 3) == 36);
    /* IN KEY's TRIAD on D in C major is D minor: TONES puts an F# on F */
    CHECK(live_chord_pcs(&F_prj, 2, CHD_TRIAD) == (1u << 2 | 1u << 5 | 1u << 9));
    CHECK(live_chord_pcs(&F_prj, 0, CHD_DOM7) == (1u << 0 | 1u << 4 | 1u << 7 | 1u << 10));
    /* removed in the middle: the rest close up; empty: off */
    core_cnd_del(&F_core, 1);
    CHECK(c->n == 2u && cnd_root(c, 1) == 7u && cnd_type(c, 1) == CHD_DOM7 && !c->c[2][0] && !c->c[2][1]);
    for (i = 0; i < 2u; i++)
        core_cnd_del(&F_core, 0);
    CHECK(!c->n && cnd_at(c, 5) == -1);
    /* a length kept in fours, 4..64 */
    cnd_put(c, 0, 3, CHD_MIN, 3);
    CHECK(cnd_len(c, 0) == 4u);
    cnd_put(c, 0, 3, CHD_MIN, 200);
    CHECK(cnd_len(c, 0) == 64u && cnd_root(c, 0) == 3u);
}

static void pack(void)
{
    static pattern_t A, B;
    static uint8_t pk[GROOVE_BANK_BYTES];
    int n, m;
    uint32_t k;
    fx_reset();
    note(BASS, 0, 36, 0, 0);
    A = *fx_pat();
    n = pattern_pack(&A, pk, sizeof pk);
    CHECK(n > 0 && pk[2] == 13u);
    cnd_put(&A.cnd, 0, 9, CHD_MIN7, 32);
    cnd_put(&A.cnd, 1, 2, CHD_DOM9, 8);
    A.cnd.n = 2;
    m = pattern_pack(&A, pk, sizeof pk);
    CHECK(m == n + 3 + 5 && pattern_unpack(&B, pk, (uint32_t)m) == 0 && !memcmp(&A, &B, sizeof A));
    /* a conductor alone is content (the bank keeps it) */
    pattern_clear(&A);
    CHECK(pattern_blank(&A));
    cnd_put(&A.cnd, 0, 0, CHD_TRIAD, 16);
    A.cnd.n = 1;
    CHECK(!pattern_blank(&A));
    m = pattern_pack(&A, pk, sizeof pk);
    CHECK(m > 0 && pattern_unpack(&B, pk, (uint32_t)m) == 0 && B.cnd.n == 1u && cnd_len(&B.cnd, 0) == 16u);
    /* a 12 has no conductor: its bit refused; so are a root past B and the type OFF */
    pk[2] = 12;
    CHECK(pattern_unpack(&B, pk, (uint32_t)m) == -1);
    pk[2] = 13;
    for (k = 0; k + 1u < (uint32_t)m && !(pk[k] == 1u && pk[k + 1u] == (0x30u | 0u) && pk[k + 2u] == CHD_TRIAD); k++)
        ;
    CHECK(k + 2u < (uint32_t)m);
    pk[k + 1u] = 0x3C;                /* (a root of 12) */
    CHECK(pattern_unpack(&B, pk, (uint32_t)m) == -1);
    pk[k + 1u] = 0x30, pk[k + 2u] = CHD_OFF;
    CHECK(pattern_unpack(&B, pk, (uint32_t)m) == -1);
}

static void run(uint32_t blocks)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t i;
    for (i = 0; i < blocks; i++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        core_poll(&F_core);
    }
}

static int32_t midi_on(uint32_t n)    /* the n-th MIDI note-on on MT's channel, its note */
{
    uint32_t i;
    for (i = 0; i < F_nmidi; i++)
        if ((F_midi[i] >> 8 & 0xFFu) == (0x90u | MT) && (F_midi[i] >> 24) && !n--)
            return (int32_t)(F_midi[i] >> 16 & 127u);
    return -1;
}

static void v22(void)
{
    static uint8_t b[sizeof(project_t)];
    static uint32_t mid[1024];
    uint32_t len, n;
    /* a 0.5.4 project: the MIDI track's line under the chords; it loads with FOLLOW OFF and plays the same */
    fx_reset();
    F_prj.clock_out = 0;
    note(MT, 0, 48, 0, 0);
    note(MT, 8, 50, 0, 0);
    note(CHORDS, 8, 65, 69, 72);
    CHECK(core_commit(&F_core) == 0);
    len = projfile_len(&F_prj);
    memcpy(b, &F_prj, len);
    b[4] = 22, b[5] = 0;
    fx_play();
    run(200);
    n = F_nmidi;
    memcpy(mid, F_midi, n * sizeof mid[0]);
    CHECK(n > 0 && midi_on(0) == 48 && midi_on(1) == 50);
    fx_reset();
    CHECK(projfile_read(&F_prj, b, len) == 0);
    core_reload(&F_core);
    CHECK(F_prj.version == PROJECT_VERSION && PROJECT_VERSION == 23u && !F_prj.trk[MT].p[PID_FOLLOW]);
    fx_play();
    run(200);
    CHECK(F_nmidi == n && !memcmp(F_midi, mid, n * sizeof mid[0]));
    /* a 22 that says otherwise in the spare ids (never written so): read as 0 */
    b[offsetof(project_t, trk) + MT * sizeof(track_t) + offsetof(track_t, p) + 2u * PID_FOLLOW] = 3;
    fx_reset();
    CHECK(projfile_read(&F_prj, b, len) == 0 && !F_prj.trk[MT].p[PID_FOLLOW]);
    /* this version's: FOLLOW T3, TONES and a conductor kept through a save and a load; the MIDI out as heard */
    F_prj.trk[MT].p[PID_FOLLOW] = CHORDS + 1u, F_prj.trk[MT].p[PID_FIT] = FIT_TONES;
    core_reload(&F_core);
    CHECK(core_cnd_set(&F_core, 0, 7, CHD_DOM7, 16) == 0);
    CHECK(core_commit(&F_core) == 0);
    len = projfile_len(&F_prj);
    memcpy(b, &F_prj, len);
    fx_reset();
    CHECK(projfile_read(&F_prj, b, len) == 0);
    core_reload(&F_core);
    CHECK(F_prj.trk[MT].p[PID_FOLLOW] == (int16_t)(CHORDS + 1u) && F_prj.trk[MT].p[PID_FIT] == FIT_TONES
          && fx_pat()->cnd.n == 1u && cnd_root(&fx_pat()->cnd, 0) == 7u && cnd_type(&fx_pat()->cnd, 0) == CHD_DOM7);
    fx_play();
    run(200);
    /* C on 1 (the chords' lane's last, the F, stands in before it plays: C + 5 = F), D on 9 under F A C: G is no
     * tone of it, F and A tie: F */
    CHECK(midi_on(0) == 53 && midi_on(1) == 53);
}

void test_follow(void)
{
    maths();
    follow_track();
    conductor();
    pack();
    v22();
}
