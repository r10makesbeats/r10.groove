/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "fixture.h"

static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];

static float render(uint32_t frames)   /* core_render for frames; the peak */
{
    float peak = 0.0f;
    while (frames) {
        uint32_t n = frames < GROOVE_BLOCK ? frames : GROOVE_BLOCK, i;
        core_render(&F_core, L, R, n);
        for (i = 0; i < n; i++) {
            float a = L[i] < 0.0f ? -L[i] : L[i], b = R[i] < 0.0f ? -R[i] : R[i];
            peak = a > peak ? a : peak;
            peak = b > peak ? b : peak;
        }
        frames -= n;
    }
    return peak;
}

static int sent(uint32_t pkt)
{
    uint32_t i;
    for (i = 0; i < F_nmidi; i++)
        if (F_midi[i] == pkt)
            return (int)i + 1;
    return 0;
}

#define PKT(st, d1, d2) ((uint32_t)(st) >> 4 | (uint32_t)(st) << 8 | (uint32_t)(d1) << 16 | (uint32_t)(d2) << 24)

static void midi_out(void)
{
    pattern_t *p;
    int on, cc, start, clk;
    fx_reset();
    p = fx_pat();
    fx_trig(7, 0, 100);                                /* track 8: MIDI, channel 8 */
    pattern_lock_set(p, 7, 0, PID_VOL, 64);            /* a lock of a parameter with a CC: the CC first */
    fx_play();
    render(GROOVE_BLOCK);
    start = sent(0x0Fu | 0xFAu << 8);
    clk = sent(0x0Fu | 0xF8u << 8);
    cc = sent(PKT(0xB7, 7, 64));
    on = sent(PKT(0x97, 60, 100));
    CHECK(start && clk && cc && on && start < clk && cc < on);
    CHECK(!sent(PKT(0x87, 60, 0)));
    render((uint32_t)(0.8f * fx_spp()));
    CHECK(sent(PKT(0x87, 60, 0)));                     /* the note-off at its length */
    CHECK(F_core.midi_notes == 1u && F_core.midi_ccs == 1u && F_core.int_notes == 0u);
    fx_play();
    render(GROOVE_BLOCK);
    CHECK(sent(0x0Fu | 0xFCu << 8));
    /* no clock out when it is off; a kit on MIDI sends its sounds' percussion notes */
    fx_reset();
    F_prj.clock_out = 0;
    F_prj.trk[0].route = ROUTE_MIDI;
    fx_trig(GROOVE_TRACKS + 1, 0, 90);                 /* snare */
    fx_play();
    render(GROOVE_BLOCK);
    CHECK(sent(PKT(0x90, 38, 90)) && !sent(0x0Fu | 0xF8u << 8) && !sent(0x0Fu | 0xFAu << 8));
}

static void audio(void)
{
    float pk;
    fx_reset();
    core_demo(&F_core);                                /* the starter beat */
    CHECK(render(4410) == 0.0f);                       /* stopped: silence */
    fx_play();
    pk = render(44100);
    CHECK(pk > 0.1f && pk < 1.0f);
    CHECK(F_core.int_notes >= 7u && F_core.seq.drops == 0u);   /* steps 0-7: 2 kicks, a snare, 4 hats */
    /* a melodic test voice follows the note and the velocity (a louder note, a louder peak) */
    fx_reset();
    core_live(&F_core, 2, 0, 69, 40);
    pk = render(2048);
    fx_reset();
    core_live(&F_core, 2, 0, 69, 120);
    CHECK(render(2048) > pk * 2.0f);
    /* a lock of VOL on a trig: quieter */
    fx_reset();
    fx_trig(2, 0, 100);
    fx_play();
    pk = render(2048);
    fx_reset();
    fx_trig(2, 0, 100);
    pattern_lock_set(fx_pat(), 2, 0, PID_VOL, 25);
    fx_play();
    CHECK(render(2048) < pk * 0.4f);
}

static void patterns(void)
{
    pattern_t *p;
    fx_reset();
    fx_trig(1, 5, 99);
    /* stopped: a pick changes now, the old one into the bank */
    CHECK(core_pick_pattern(&F_core, 3) == 0 && F_core.pat_cur == 3u && F_prj.pattern == 3u);
    CHECK(!(pattern_step(fx_pat(), 1, 5)->flags & SF_TRIG));
    fx_trig(2, 1, 98);
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    CHECK(pattern_step(fx_pat(), 1, 5)->flags & SF_TRIG);
    /* playing: queued, the spare slot ready; it takes over at the end; poll commits the old one */
    fx_play();
    render(GROOVE_BLOCK);
    CHECK(core_pick_pattern(&F_core, 3) == 1 && F_core.pat_queued == 3u && F_core.pat_cur == 0u);
    fx_trig(1, 6, 97);                                 /* an edit of the playing pattern meanwhile */
    render((uint32_t)(16.5f * fx_spp()));
    core_poll(&F_core);
    CHECK(F_core.pat_cur == 3u && F_core.pat_queued == CORE_NONE);
    p = fx_pat();
    CHECK(p == F_core.slot[1] && (p->mel[2][1].flags & SF_TRIG));
    fx_play();
    render(GROOVE_BLOCK);
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    CHECK((pattern_step(fx_pat(), 1, 6)->flags & SF_TRIG) && pattern_step(fx_pat(), 1, 6)->vel == 97);
}

static void edits(void)
{
    pattern_t *p;
    fx_reset();
    p = fx_pat();
    /* undo: one level */
    CHECK(core_undo(&F_core) == -1);
    fx_trig(1, 0, 100);
    core_undo_mark(&F_core);
    core_step_toggle(&F_core, 1, 1, 0, 100);
    core_step_toggle(&F_core, 1, 1, 3, 100);
    CHECK(!(p->mel[1][0].flags & SF_TRIG) && (p->mel[1][3].flags & SF_TRIG));
    CHECK(p->note[1][3][0] == F_prj.trk[1].note);      /* a new trig plays the track's note */
    CHECK(core_undo(&F_core) == 0);
    CHECK((p->mel[1][0].flags & SF_TRIG) && !(p->mel[1][3].flags & SF_TRIG));
    CHECK(core_undo(&F_core) == -1);
    /* copy / paste a step, a page, a pattern */
    core_lock_set(&F_core, 1, 0, PID_PAN, 7);
    core_copy_step(&F_core, 1, 0);
    CHECK(core_paste(&F_core, 1, 1, 9, 0) == 0 && (p->mel[1][9].flags & SF_TRIG) && pattern_lock_find(p, 1, 9, PID_PAN) >= 0);
    core_set_len(&F_core, 1, 32);
    core_copy_page(&F_core, 1, 0);
    CHECK(core_paste(&F_core, 1, 1, 0, 1) == 0 && (p->mel[1][25].flags & SF_TRIG) && (p->mel[1][16].flags & SF_TRIG));
    fx_trig(GROOVE_TRACKS + 2, 4, 100);
    core_copy_page(&F_core, 0, 0);                     /* a kit page onto another kit track */
    core_set_engine(&F_core, 5, ENG_KIT);
    CHECK(core_paste(&F_core, 5, 0, 0, 2) == 0 && (p->kit[1][2][36].flags & SF_TRIG));
    CHECK(core_copy_pattern(&F_core) == 0);
    core_clear_track(&F_core, 1);
    CHECK(!(p->mel[1][0].flags & SF_TRIG) && pattern_lock_count(p, 1, -1) == 0u);
    CHECK(core_paste(&F_core, 1, 1, 0, 0) == 0 && (p->mel[1][0].flags & SF_TRIG) && pattern_lock_count(p, 1, -1) == 4u);
    /* double: every track up to 32 doubles */
    core_double(&F_core);
    CHECK(p->trk[1].len == 64u && p->trk[2].len == 32u && (p->mel[1][32].flags & SF_TRIG));
    CHECK(core_lock_clear(&F_core, 1, -1, PID_PAN) == 8u);
}

static void record(void)
{
    pattern_t *p;
    float spp;
    fx_reset();
    p = fx_pat();
    CHECK(core_record(&F_core, 2, 0, 60, 100) == -1);   /* stopped: nothing */
    fx_play();
    spp = fx_spp();
    render((uint32_t)(4.3f * spp));                     /* 30 % into step 4 */
    CHECK(core_record(&F_core, 2, 0, 62, 90) == 4);     /* quantised: step 4 */
    CHECK((p->mel[2][4].flags & SF_TRIG) && p->mel[2][4].micro == 0 && p->note[2][4][0] == 62 && p->mel[2][4].vel == 90);
    CHECK(core_record(&F_core, 2, 0, 65, 90) == 4 && p->note[2][4][1] == 65);   /* a chord grows */
    core_record_len(&F_core, 2, 4, (uint32_t)(2.0f * spp));
    CHECK(p->mel[2][4].len == 16u);
    F_prj.quant = 0;
    render((uint32_t)(2.4f * spp));                     /* 70 % into step 6: step 7, early */
    CHECK(core_record(&F_core, 3, 0, 60, 100) == 7 && p->mel[3][7].micro < -5 && p->mel[3][7].micro > -9);
    CHECK(core_record(&F_core, 0, 2, 2, 100) == 7 && (p->kit[0][2][7].flags & SF_TRIG));   /* a kit sound's lane */
    CHECK(core_rec_step(&F_core, 3) == 7);
    /* MIDI in: plays the selected track now, and waits for the main loop to record it */
    {
        uint32_t note, vel, before = F_core.int_notes;
        F_core.sel_track = 3;
        core_midi_in(&F_core, PKT(0x92, 67, 101));
        render(GROOVE_BLOCK);
        CHECK(F_core.int_notes == before + 1u);
        CHECK(core_take_midi_note(&F_core, &note, &vel) && note == 67u && vel == 101u);
        CHECK(!core_take_midi_note(&F_core, &note, &vel));
    }
}

void test_core(void)
{
    midi_out();
    audio();
    patterns();
    edits();
    record();
}
