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
    /* the block's events are handed out in place (0.3.3): the core's list is the seq's queue head, which is where
     * the voices' render reads them (core.c grp_voices), and the count is what the seq left there */
    CHECK(F_core.ev == F_core.seq.q && F_core.blk_ev == F_core.seq.nout);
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
    core_copy_page(&F_core, 1, 1, 0);
    CHECK(core_paste(&F_core, 1, 1, 0, 1) == 0 && (p->mel[1][25].flags & SF_TRIG) && (p->mel[1][16].flags & SF_TRIG));
    fx_trig(GROOVE_TRACKS + 2, 4, 100);
    core_copy_page(&F_core, 0, project_lane0(&F_prj, 0), 0);   /* a kit page onto another kit track */
    core_set_engine(&F_core, 5, ENG_KIT);
    CHECK(core_paste(&F_core, 5, 0, 0, 2) == 0 && (p->kit[1][2][36].flags & SF_TRIG));
    CHECK(core_copy_pattern(&F_core) == 0);
    core_clear_track(&F_core, 1);
    CHECK(!(p->mel[1][0].flags & SF_TRIG) && pattern_lock_count(p, 1, -1) == 0u);
    CHECK(core_paste(&F_core, 1, 1, 0, 0) == 0 && (p->mel[1][0].flags & SF_TRIG) && pattern_lock_count(p, 1, -1) == 4u);
    /* double (0.3.2): one track (SCOPE TRACK), the others as they were; then every track up to 32 (SCOPE ALL) */
    core_set_reset(&F_core, 2, 128);  /* (a RESET goes to 128 since 0.3.13, a LEN to 64) */
    CHECK(p->trk[2].reset == 128u);
    core_set_reset(&F_core, 2, 200);
    core_set_len(&F_core, 3, 200);
    CHECK(p->trk[2].reset == 128u && p->trk[3].len == 64u);
    core_set_len(&F_core, 3, 16);
    p->trk[2].reset = 12;
    CHECK(core_double(&F_core, 2) == 1u && p->trk[2].len == 32u && p->trk[2].reset == 12u && p->trk[1].len == 32u
          && p->trk[3].len == 16u);
    p->trk[2].len = 16;
    CHECK(core_double(&F_core, GROOVE_TRACKS) == GROOVE_TRACKS);
    CHECK(p->trk[1].len == 64u && p->trk[2].len == 32u && p->trk[3].len == 32u && (p->mel[1][32].flags & SF_TRIG));
    CHECK(core_double(&F_core, 1) == 0u && p->trk[1].len == 64u);   /* (over 32: nothing) */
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

static int near(uint32_t a, float b) { return (float)a > b - 2.0f && (float)a < b + 2.0f; }

/* the count-in: REC armed, PLAY from stopped: a bar of clicks, then step 0, recording from it; a note in the last
 * half step is early for step 0 */
static void countin(void)
{
    const fx_ev_t *e;
    pattern_t *p;
    float spp;
    int32_t m;
    fx_reset();
    p = fx_pat();
    F_prj.quant = QG_OFF;
    core_set_rec(&F_core, 1);
    core_play(&F_core);
    spp = fx_spp();
    fx_run((uint32_t)(12.4f * spp), GROOVE_BLOCK);
    CHECK(F_core.seq.tp.playing && F_core.seq.counting && fx_count(EV_STEP, -1) == 0u && fx_count(EV_START, -1) == 0u);
    CHECK(fx_count(EV_CLICK, -1) == 4u && fx_count(EV_NOTE_ON, -1) == 0u);
    e = fx_nth(EV_CLICK, -1, 0);
    CHECK(e->t == 0u && e->e.pid == 1u);                /* the bar's first beat: accented */
    e = fx_nth(EV_CLICK, -1, 3);
    CHECK(near(e->t, 12.0f * spp) && e->e.pid == 0u);
    CHECK(core_count_beat(&F_core) == 1u && core_rec_step(&F_core, 2) == -1);
    CHECK(core_record(&F_core, 2, 0, 60, 100) == -1);   /* earlier than the last half step: not recorded */
    fx_run((uint32_t)(3.3f * spp), GROOVE_BLOCK);       /* 0.3 of a step before the downbeat */
    CHECK(F_core.seq.counting && core_record(&F_core, 2, 0, 62, 100) == 0);
    m = p->mel[2][0].micro;
    CHECK((p->mel[2][0].flags & SF_TRIG) && p->note[2][0][0] == 62u && m >= -8 && m <= -6);   /* early, as played */
    F_prj.quant = QG_16;
    CHECK(core_record(&F_core, 0, 0, 0, 90) == 0 && (pattern_step(p, project_lane0(&F_prj, 0), 0)->flags & SF_TRIG)
          && pattern_step(p, project_lane0(&F_prj, 0), 0)->micro == 0);   /* on the grid: step 0 */
    fx_run((uint32_t)(1.0f * spp), GROOVE_BLOCK);
    CHECK(!F_core.seq.counting && core_count_beat(&F_core) == 0u && fx_count(EV_STEP, -1) == 1u);
    CHECK(near(fx_nth(EV_STEP, -1, 0)->t, 16.0f * spp) && near(fx_nth(EV_START, -1, 0)->t, 16.0f * spp));
    e = fx_nth(EV_CLICK, -1, 4);                        /* recording: the click goes on, from step 0 */
    CHECK(e && near(e->t, 16.0f * spp) && e->e.pid == 1u);
    fx_run((uint32_t)(16.0f * spp), GROOVE_BLOCK);    /* the next pass plays the early note early (this one: live) */
    e = fx_nth(EV_NOTE_ON, 2, 0);
    CHECK(e && e->t < (uint32_t)(32.0f * spp) && e->t > (uint32_t)(31.5f * spp));
    /* 2 bars: 8 clicks first; no REC, or COUNT-IN OFF, or an EXT clock: no count-in */
    fx_reset();
    F_prj.rec.count_in = CI_2BARS;
    core_set_rec(&F_core, 1);
    core_play(&F_core);
    fx_run((uint32_t)(31.0f * fx_spp()), GROOVE_BLOCK);
    CHECK(fx_count(EV_CLICK, -1) == 8u && fx_count(EV_STEP, -1) == 0u && core_count_beat(&F_core) == 1u);
    core_play(&F_core);                                 /* PLAY again during it: stopped */
    fx_run(GROOVE_BLOCK, GROOVE_BLOCK);
    CHECK(!F_core.seq.tp.playing && !F_core.seq.counting && core_count_beat(&F_core) == 0u);
    fx_reset();
    core_play(&F_core);
    fx_run(GROOVE_BLOCK, GROOVE_BLOCK);
    CHECK(fx_count(EV_STEP, -1) == 1u && fx_nth(EV_STEP, -1, 0)->t == 0u && fx_count(EV_CLICK, -1) == 0u);
    fx_reset();
    F_prj.rec.count_in = CI_OFF;
    core_set_rec(&F_core, 1);
    core_play(&F_core);
    fx_run(GROOVE_BLOCK, GROOVE_BLOCK);
    CHECK(fx_count(EV_STEP, -1) == 1u && !F_core.seq.counting && fx_count(EV_CLICK, -1) == 1u);
    fx_reset();
    F_prj.clock = CLOCK_EXT;
    core_set_rec(&F_core, 1);
    core_play(&F_core);
    CHECK(F_core.seq.tp.req_pre == 0u);
}

/* the click: an output of its own after the master chain; never a note, a MIDI message or a step */
static void click(void)
{
    uint32_t nmidi, sz, k;
    for (k = 0; k < 2u; k++) {
        fx_reset();
        F_prj.rec.click = k ? CK_ALWAYS : CK_OFF;
        fx_trig(7, 0, 100);                            /* track 8: MIDI */
        fx_trig(7, 4, 100);
        sz = (uint32_t)pattern_packed_size(fx_pat());
        fx_play();
        mix_meter_reset(&F_core.mix);
        if (k) {
            CHECK(render((uint32_t)(8.5f * fx_spp())) > 0.05f);   /* heard */
            CHECK(F_core.mix.click.hits == 3u && F_core.mix.click.peak > 0.05f && F_core.mix.out_peak == 0.0f);
            CHECK(F_nmidi == nmidi && F_core.int_notes == 0u && (uint32_t)pattern_packed_size(fx_pat()) == sz);
        } else {
            CHECK(render((uint32_t)(8.5f * fx_spp())) == 0.0f && F_core.mix.click.hits == 0u);
            nmidi = F_nmidi;
        }
    }
    /* REC ONLY: with REC armed */
    fx_reset();
    fx_play();
    render(GROOVE_BLOCK);
    CHECK(F_core.mix.click.hits == 0u);
    core_set_rec(&F_core, 1);
    render((uint32_t)(4.5f * fx_spp()));
    CHECK(F_core.mix.click.hits == 1u);
}

/* quantize after the fact: the grid + strength on every lane of a kit track, then UNDO */
static void quantize(void)
{
    pattern_t *p;
    uint32_t l0;
    uint8_t held[1] = {9};
    fx_reset();
    p = fx_pat();
    l0 = project_lane0(&F_prj, 0);
    fx_trig(l0, 1, 100);
    fx_trig(l0 + 3u, 9, 100);
    fx_trig(1, 5, 100);                                /* another track's: untouched */
    core_lock_set(&F_core, l0 + 3u, 9, KP_LEVEL, 50);
    F_prj.quant = QG_OFF;
    CHECK(core_quantize(&F_core, 0, 0, 0) == -1);
    F_prj.quant = QG_4;
    core_undo_mark(&F_core);
    CHECK(core_quantize(&F_core, 0, 0, 0) == 2);
    CHECK((pattern_step(p, l0, 0)->flags & SF_TRIG) && (pattern_step(p, l0 + 3u, 8)->flags & SF_TRIG));
    CHECK(pattern_lock_find(p, l0 + 3u, 8, KP_LEVEL) >= 0 && (pattern_step(p, 1, 5)->flags & SF_TRIG));
    CHECK(core_undo(&F_core) == 0);
    CHECK((pattern_step(p, l0, 1)->flags & SF_TRIG) && (pattern_step(p, l0 + 3u, 9)->flags & SF_TRIG));
    CHECK(!(pattern_step(p, l0, 0)->flags & SF_TRIG) && pattern_lock_find(p, l0 + 3u, 9, KP_LEVEL) >= 0);
    /* held steps only: step 10 moves, step 2 stays */
    CHECK(core_quantize(&F_core, 0, held, 1) == 1);
    CHECK((pattern_step(p, l0, 1)->flags & SF_TRIG) && (pattern_step(p, l0 + 3u, 8)->flags & SF_TRIG));
}

void test_core(void)
{
    midi_out();
    audio();
    patterns();
    edits();
    record();
    countin();
    click();
    quantize();
}
