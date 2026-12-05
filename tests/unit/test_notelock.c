/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* NOTE as a p-lock (0.2.22, docs/DESIGN.md § Sequencer, § Controls): the TRACK group's NOTE (id 92) is lockable, not
 * an LFO destination, and its base is the track's note (one copy: track_t.note); a lock moves the trig's chord so
 * its lowest note is the lock's, the shape kept (ratchets and arps play the moved chord); SEL's TUNE bank K3 sets the
 * track's note with no step held, locks the held steps from their own notes (along the scale in in-key mode), hears
 * the new note while stopped and ends it; SAVE + turn clears it; a KIT has no NOTE. */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "voice/chain.h"
#include "plat.h"

#define ON EV_NOTE_ON

static nav_t N;
static const uint8_t W[16] = PLAT_WHITE_KEYS;
static uint32_t ms;

static uint8_t nth_note(uint32_t lane, uint32_t i)
{
    const fx_ev_t *e = fx_nth(ON, (int)lane, i);
    return e ? e->e.note : 0xFFu;
}

static int32_t nlock(uint32_t lane, uint32_t step)
{
    int i = pattern_lock_find(fx_pat(), lane, step, PID_NOTE);
    return i < 0 ? -1 : lock_value(fx_pat()->lock[i]);
}

static void registry(void)
{
    param_sel_t sel;
    uint8_t ids[PID_COUNT];
    uint32_t n, i;
    const param_def_t *d;
    fx_reset();
    sel = project_sel(&F_prj, 2, 0);
    d = params_def(&sel, PID_NOTE);
    CHECK(PID_NOTE == 92 && d && !strcmp(d->name, "NOTE") && d->min == 0 && d->max == 127 && d->fmt == PF_NOTE);
    CHECK(!(d->flags & PF_NOLOCK) && (d->flags & PF_NOMOD) && (d->flags & PF_INKEY) && !d->cc);
    CHECK(!core_dest_ok(&F_prj, 2, 0, PID_NOTE) && core_dest_ok(&F_prj, 2, 0, PID_PITCH));   /* not an LFO's */
    n = core_dests(&F_prj, 2, 0, ids);
    for (i = 0; i < n; i++)
        CHECK(ids[i] != PID_NOTE);
    /* one copy: the base is the track's note, a new track's own (36 on the BASS), never a registered default */
    CHECK(F_prj.trk[1].note == 36 && project_base(&F_prj, 1, 0, PID_NOTE) == 36 && F_prj.trk[1].p[PID_NOTE] == 0);
    project_set_base(&F_prj, 1, 0, PID_NOTE, 41);
    CHECK(F_prj.trk[1].note == 41 && project_lane_base(&F_prj, 1, 1, PID_NOTE) == 41 && F_prj.trk[1].p[PID_NOTE] == 0);
    project_set_base(&F_prj, 1, 0, PID_NOTE, 300);
    CHECK(F_prj.trk[1].note == 127);
    CHECK(project_set_engine(&F_prj, 1, ENG_KEYS) == 0 && F_prj.trk[1].note == 127);   /* (an engine keeps it) */
}

static void chords(void)
{
    uint8_t a[4] = {64, 60, 67, 71}, b[2] = {100, 120}, c[3] = {12, 5, 9};
    notes_move(a, 4, 62);             /* lowest 60 -> 62: the shape and the order kept */
    CHECK(a[0] == 66 && a[1] == 62 && a[2] == 69 && a[3] == 73);
    notes_move(b, 2, 120);            /* clamped into 0..127 */
    CHECK(b[0] == 120 && b[1] == 127);
    notes_move(c, 3, 0);
    CHECK(c[0] == 7 && c[1] == 0 && c[2] == 4);
    fx_reset();
    fx_trig(2, 3, 90);
    pattern_notes(fx_pat(), 2, 3)[0] = 67;
    pattern_notes(fx_pat(), 2, 3)[1] = 60;
    CHECK(pattern_low_note(fx_pat(), 2, 3) == 60 && pattern_low_note(fx_pat(), 2, 4) == -1);
    CHECK(pattern_low_note(fx_pat(), GROOVE_TRACKS, 3) == -1);
    CHECK(core_lock_base(&F_core, 2, 2, 3, PID_NOTE) == 60 && core_lock_base(&F_core, 2, 2, 4, PID_NOTE) == 60);
    F_prj.trk[2].note = 50;
    CHECK(core_lock_base(&F_core, 2, 2, 4, PID_NOTE) == 50 && core_lock_base(&F_core, 2, 2, 3, PID_PITCH) == 0);
}

/* the render: a locked chord, ratchets and an arp play the moved notes; a NOTE lock is the trig's only */
static void playback(void)
{
    step_t *s;
    uint8_t *nt;
    uint32_t i;
    fx_reset();
    fx_trig(2, 0, 100);
    fx_trig(2, 1, 100);
    nt = pattern_notes(fx_pat(), 2, 0);
    nt[0] = 64, nt[1] = 60, nt[2] = 67;
    pattern_notes(fx_pat(), 2, 1)[0] = 48;
    pattern_lock_set(fx_pat(), 2, 0, PID_NOTE, 65);
    pattern_lock_set(fx_pat(), 2, 0, PID_PITCH, 2);
    fx_play();
    fx_run((uint32_t)(0.5f * fx_spp()), 256);
    CHECK(seq_value(&F_core.seq, 2, 2, PID_PITCH) == 2);   /* (PITCH stacks on top: its lock held as before) */
    CHECK(seq_value(&F_core.seq, 2, 2, PID_NOTE) == F_prj.trk[2].note);   /* (NOTE's: the trig's only) */
    fx_run((uint32_t)fx_spp(), 256);
    CHECK(fx_count(ON, 2) == 4u);
    CHECK(nth_note(2, 0) == 69 && nth_note(2, 1) == 65 && nth_note(2, 2) == 72 && nth_note(2, 3) == 48);
    for (i = 0; i < F_nev; i++)
        CHECK(F_ev[i].e.type != EV_LOCK || F_ev[i].e.pid != PID_NOTE);
    /* ratchet x3: each hit the moved note */
    fx_reset();
    fx_trig(3, 0, 100);
    step_set_ratchet(pattern_step(fx_pat(), 3, 0), 3);
    pattern_notes(fx_pat(), 3, 0)[0] = 60;
    pattern_lock_set(fx_pat(), 3, 0, PID_NOTE, 55);
    fx_play();
    fx_run((uint32_t)(0.95f * fx_spp()), 256);
    CHECK(fx_count(ON, 3) == 3u && nth_note(3, 0) == 55 && nth_note(3, 2) == 55);
    /* arp UP x4 of a chord: the moved chord's notes in turn */
    fx_reset();
    fx_trig(2, 0, 100);
    s = pattern_step(fx_pat(), 2, 0);
    s->len = 8;
    s->arp = ARP_MAKE(ARP_UP, 3);
    nt = pattern_notes(fx_pat(), 2, 0);
    nt[0] = 67, nt[1] = 60, nt[2] = 64;
    pattern_lock_set(fx_pat(), 2, 0, PID_NOTE, 57);
    fx_play();
    fx_run((uint32_t)(0.95f * fx_spp()), 256);
    CHECK(fx_count(ON, 2) == 4u && nth_note(2, 0) == 57 && nth_note(2, 1) == 61 && nth_note(2, 2) == 64
          && nth_note(2, 3) == 57);
}

/* EDIT's first knob (0.3.11; SEL's TUNE bank K3 until then) */
static void knob(void)
{
    nav_cell_t cells[4];
    uint8_t r;
    fx_reset();
    nav_init(&N, &F_core);
    N.page = PAGE_EDIT;
    N.bank[PAGE_EDIT] = 0;
    N.track = 0;                      /* a KIT: its sounds have no note, K1 is ACCENT */
    CHECK(nav_slot(&N, 0).kind == NV_STEP && nav_slot(&N, 0).id == SV_ACCENT);
    nav_cells(&N, cells);
    CHECK(!strcmp(cells[0].label, "ACCENT"));
    N.track = 2;                      /* KEYS: K1 NOTE, no step held: the selected step's (step 1), a NOTE lock and no
                                       * trig made for it; heard; and the note the next tapped step gets */
    CHECK(nav_slot(&N, 0).kind == NV_PARAM && nav_slot(&N, 0).id == PID_NOTE && nav_slot(&N, 1).id == SV_VEL);
    nav_turn(&N, EN_K1, 2);
    CHECK(F_prj.trk[2].note == 62 && nlock(2, 0) == 62 && !(fx_pat()->mel[2][0].flags & SF_TRIG) && N.aud_note == 62);
    nav_cells(&N, cells);
    CHECK(!strcmp(cells[0].label, "NOTE") && !strcmp(cells[0].value, "D4") && cells[0].locked);
    nav_time(&N, ms += NAV_AUD_MS + 10u);
    nav_frame(&N);
    nav_key(&N, W[0], 1, 100, ms += 50);
    nav_key(&N, W[0], 0, 0, ms += 50);
    CHECK((fx_pat()->mel[2][0].flags & SF_TRIG) && pattern_notes(fx_pat(), 2, 0)[0] == 62);
    nav_key(&N, W[1], 1, 100, ms += 50);               /* (a second tap: the last note chosen) */
    nav_key(&N, W[1], 0, 0, ms += 50);
    CHECK((fx_pat()->mel[2][1].flags & SF_TRIG) && pattern_notes(fx_pat(), 2, 1)[0] == 62 && nlock(2, 1) == -1);
    /* a chord step held: the knob shows its lowest note, the first detent starts there; heard while stopped */
    fx_trig(2, 4, 90);
    pattern_notes(fx_pat(), 2, 4)[0] = 64;
    pattern_notes(fx_pat(), 2, 4)[1] = 57;
    nav_time(&N, ms += 10);
    nav_key(&N, W[4], 1, 100, ms += 50);
    nav_cells(&N, cells);
    CHECK(!strcmp(cells[0].value, "A3") && !cells[0].locked);
    r = F_core.seq.live_w;
    nav_turn(&N, EN_K1, 1);
    CHECK(nlock(2, 4) == 58 && F_prj.trk[2].note == 58);
    CHECK(N.aud_note == 58 && N.aud_track == 2 && (uint8_t)(F_core.seq.live_w - r) == 1u);   /* (a note-on) */
    nav_cells(&N, cells);
    CHECK(!strcmp(cells[0].value, "A#3") && cells[0].locked);
    nav_turn(&N, EN_K1, 1);           /* the next value ends the last one first */
    CHECK(nlock(2, 4) == 59 && N.aud_note == 59 && (uint8_t)(F_core.seq.live_w - r) == 3u);
    nav_time(&N, ms += NAV_AUD_MS + 10u);
    nav_frame(&N);                    /* and it ends by itself */
    CHECK(N.aud_note == 0xFF && (uint8_t)(F_core.seq.live_w - r) == 4u);
    /* in key: A MINOR, a detent the next scale note (B3 -> C4 -> D4) */
    F_prj.scale = SCALE_MINOR;
    F_prj.root = 9;
    nav_turn(&N, EN_K1, 2);
    CHECK(nlock(2, 4) == 62);
    nav_turn(&N, EN_K1, -1);
    CHECK(nlock(2, 4) == 60);
    /* SAVE + turn: the lock goes */
    nav_buttons(&N, 1u << B_SAVE);
    nav_turn(&N, EN_K1, 1);
    nav_buttons(&N, 0);
    CHECK(nlock(2, 4) == -1 && pattern_notes(fx_pat(), 2, 4)[1] == 57);
    nav_key(&N, W[4], 0, 0, ms += 50);
    nav_time(&N, ms += NAV_AUD_MS);
    nav_frame(&N);
    CHECK((fx_pat()->mel[2][4].flags & SF_TRIG) && N.aud_note == 0xFF);   /* (a turn: the release toggles nothing) */
    /* playing: no audition */
    nav_key(&N, W[4], 1, 100, ms += 50);
    F_core.seq.tp.playing = 1;
    r = F_core.seq.live_w;
    nav_turn(&N, EN_K1, 1);
    CHECK(nlock(2, 4) == 59 && F_core.seq.live_w == r && N.aud_note == 0xFF);   /* (from its own A3 again, in key) */
    F_core.seq.tp.playing = 0;
    nav_key(&N, W[4], 0, 0, ms += 50);
}

void test_notelock(void)
{
    registry();
    chords();
    playback();
    knob();
}
