/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Mutes and solos (docs/DESIGN.md § Mutes): MUTE TIMING (a change lands at once, on the next bar or at the pattern's
 * start, on the boundary step's frame), a re-tap cancels, SEQ the opposite timing for a tap, the kit sounds' mutes
 * and solos (no trigs, the live notes still play), the SOUNDS page's gestures and blink, KEY VEL. MUTES PATTERN
 * (0.3.9): a pattern taking over lands its own mutes on its first step's frame, a tap edits only the playing
 * pattern, a waiting tap lands on top of the new pattern's, the kit sounds' mutes follow and the solos do not,
 * both switches of the mode, a pick while stopped, an empty pattern, paste / CLEAR PATTERN / UNDO, a chain, a save
 * and a load, MUTE AT's and MUTES' knobs (GLO's PERFORM bank). */
#include <stddef.h>
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "plat.h"
#include "store/projfile.h"

#define ON EV_NOTE_ON

static const uint8_t W[16] = PLAT_WHITE_KEYS, BK[11] = PLAT_BLACK_KEYS;
static nav_t N;
static uint32_t ms;
static float spp;

static void press(uint32_t b) { nav_buttons(&N, N.btn | 1u << b); }
static void release(uint32_t b) { nav_buttons(&N, N.btn & ~(1u << b)); }
static void tapk(uint32_t key)
{
    nav_key(&N, key, 1, 100, ms += 50);
    nav_key(&N, key, 0, 0, ms += 50);
}

/* track 1 (lane 1) at len, a trig on every step; every other track at other (the master length: the longest) */
static void every_step(uint32_t len, uint32_t other)
{
    uint32_t t, s;
    fx_reset();
    F_prj.clock_out = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        fx_pat()->trk[t].len = (uint8_t)other;
    fx_pat()->trk[1].len = (uint8_t)len;
    for (s = 0; s < len; s++)
        fx_trig(1, s, 100);
    fx_play();
    spp = transport_samples_per_step(120.0f);
}

static void run_to(float steps) { fx_run((uint32_t)(steps * spp) - fx_now(), 256); }

/* the last note-on of a lane (-1: none) */
static int32_t last_on(int lane)
{
    uint32_t n = fx_count(ON, lane);
    return n ? (int32_t)fx_nth(ON, lane, n - 1u)->t : -1;
}

static void timing(void)
{
    /* NEXT BAR: tapped on step 3 of a 5-step track (the master 7): its last note is step 15's, none from 16 on */
    every_step(5, 7);
    F_prj.perf.mute_tm = MT_BAR;
    run_to(3.5f);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 0) == CORE_MT_QUEUED);
    CHECK(core_mute_waiting(&F_core, SM_MUTE) == 2u && core_mute_view(&F_core, SM_MUTE) == 0u);
    run_to(15.2f);
    CHECK(F_core.seq.shown[SM_MUTE] == 0u && core_mute_waiting(&F_core, SM_MUTE) == 2u);
    run_to(24.0f);
    CHECK(fx_count(ON, 1) == 16u);
    CHECK_NEAR(last_on(1), (int32_t)(15.0f * spp), 1);
    CHECK(F_core.seq.shown[SM_MUTE] == 2u && !core_mute_waiting(&F_core, SM_MUTE));
    /* .. and back on at the next bar: the first note again exactly on step 32's frame */
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 0) == CORE_MT_QUEUED);
    run_to(40.0f);
    CHECK(fx_count(ON, 1) == 16u + 8u);
    CHECK_NEAR((int32_t)fx_nth(ON, 1, 16)->t, (int32_t)(32.0f * spp), 1);

    /* PATTERN START: the master length is 12 (the longest track), so it lands on step 12, then 24 */
    every_step(5, 12);
    F_prj.perf.mute_tm = MT_PAT;
    run_to(3.5f);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 0) == CORE_MT_QUEUED);
    run_to(20.0f);
    CHECK(fx_count(ON, 1) == 12u);
    CHECK_NEAR(last_on(1), (int32_t)(11.0f * spp), 1);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 0) == CORE_MT_QUEUED);   /* unmuted again at the next start, 24 */
    run_to(26.0f);
    CHECK(fx_count(ON, 1) == 12u + 2u && fx_nth(ON, 1, 12));
    CHECK_NEAR((int32_t)fx_nth(ON, 1, 12)->t, (int32_t)(24.0f * spp), 1);
    /* a solo at PATTERN START, from step 13: only track 1 from 24 (track 2's trigs stop there) */
    every_step(5, 12);
    fx_trig(2, 0, 100);
    F_prj.perf.mute_tm = MT_PAT;
    run_to(13.5f);
    CHECK(core_mute_tap(&F_core, SM_SOLO, 1, 0) == CORE_MT_QUEUED);
    run_to(40.0f);
    CHECK(fx_count(ON, 2) == 2u && fx_count(ON, 1) == 40u);   /* track 2 on steps 0 and 12 only */

    /* a re-tap before it lands cancels: nothing happens */
    every_step(5, 7);
    F_prj.perf.mute_tm = MT_BAR;
    run_to(3.5f);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 0) == CORE_MT_QUEUED);
    run_to(9.5f);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 0) == CORE_MT_CANCEL);
    CHECK(!core_mute_waiting(&F_core, SM_MUTE) && !F_core.seq.want[SM_MUTE]);
    run_to(24.0f);
    CHECK(fx_count(ON, 1) == 24u && !F_core.seq.shown[SM_MUTE]);

    /* SEQ held: NOW waits for the pattern's start (7 here); NEXT BAR lands now (the next step not yet judged) */
    every_step(5, 7);
    run_to(3.5f);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 1) == CORE_MT_QUEUED);
    run_to(12.0f);
    CHECK(fx_count(ON, 1) == 7u);
    every_step(5, 7);
    F_prj.perf.mute_tm = MT_BAR;
    run_to(3.5f);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 1) == CORE_MT_NOW);
    CHECK(core_mute_view(&F_core, SM_MUTE) == 2u && !core_mute_waiting(&F_core, SM_MUTE));
    run_to(12.0f);
    CHECK(fx_count(ON, 1) == 4u || fx_count(ON, 1) == 5u);   /* steps 0-3 (4 if already judged half a step on) */
    /* stopped: at once, whatever MUTE TIMING says */
    fx_reset();
    F_prj.perf.mute_tm = MT_PAT;
    CHECK(core_mute_tap(&F_core, SM_MUTE, 3, 0) == CORE_MT_NOW);
    fx_run(256, 256);
    CHECK(F_core.seq.shown[SM_MUTE] == 8u && F_core.seq.on[SM_MUTE] == 8u);
}

static void kit_sounds(void)
{
    uint32_t s, k0 = GROOVE_TRACKS, i;
    const fx_ev_t *e;
    /* the kick muted: its lane fires nothing, the snare plays; a key on the kick still sounds it */
    fx_reset();
    F_prj.clock_out = 0;
    for (s = 0; s < 16u; s++) {
        fx_trig(k0 + 0, s, 100);
        fx_trig(k0 + 1, s, 100);
        fx_trig(k0 + 3, s, 100);
    }
    CHECK(core_mute_tap(&F_core, SM_KMUTE + 0, 0, 0) == CORE_MT_NOW);
    fx_play();
    spp = transport_samples_per_step(120.0f);
    run_to(4.0f);
    CHECK(fx_count(ON, (int)k0) == 0u && fx_count(ON, (int)k0 + 1) == 4u && fx_count(ON, (int)k0 + 3) == 4u);
    core_live(&F_core, 0, 0, 0, 90);   /* the key (step entry's audition, play mode's key): heard */
    run_to(5.0f);
    e = fx_nth(ON, (int)k0, 0);
    CHECK(fx_count(ON, (int)k0) == 1u && e && e->e.vel == 90u && e->e.note == 0u);
    /* kit solos: the snare and the hat soloed, the kick unmuted: only those two; both cleared: all three */
    CHECK(core_mute_tap(&F_core, SM_KMUTE + 0, 0, 0) == CORE_MT_NOW);
    CHECK(core_mute_tap(&F_core, SM_KSOLO + 0, 1, 0) == CORE_MT_NOW);
    CHECK(core_mute_tap(&F_core, SM_KSOLO + 0, 3, 0) == CORE_MT_NOW);
    run_to(6.0f);
    i = fx_count(ON, (int)k0);
    run_to(10.0f);
    CHECK(fx_count(ON, (int)k0) == i && fx_count(ON, (int)k0 + 1) >= 8u);
    core_mute_tap(&F_core, SM_KSOLO + 0, 1, 0);
    core_mute_tap(&F_core, SM_KSOLO + 0, 3, 0);
    run_to(11.0f);
    i = fx_count(ON, (int)k0);
    run_to(15.0f);
    CHECK(fx_count(ON, (int)k0) == i + 4u);
    /* the other kit slot's masks leave this kit alone; a second kit (track 6) on its own word */
    fx_reset();
    F_prj.clock_out = 0;
    project_set_engine(&F_prj, 5, ENG_KIT);
    fx_trig(k0 + 0, 0, 100);
    fx_trig(k0 + 11, 0, 100);
    core_mute_tap(&F_core, SM_KMUTE + 1, 0, 0);
    fx_play();
    run_to(2.0f);
    CHECK(fx_count(ON, (int)k0) == 1u && fx_count(ON, (int)k0 + 11) == 0u);
}

static void gestures(void)
{
    nav_leds_t l;
    pattern_t *p;
    fx_reset();
    nav_init(&N, &F_core);
    /* HOME + OCT+: the SOUNDS page; black 1 mutes the kick, white 2 solos the snare */
    press(B_HOME);
    press(B_OCTUP);
    release(B_OCTUP);
    CHECK(N.home_page == NH_SOUNDS && N.steppage == 0u && nav_sounds_track(&N) == 0);
    tapk(BK[0]);
    tapk(W[1]);
    fx_run(256, 256);
    CHECK(F_core.seq.shown[SM_KMUTE] == 1u && F_core.seq.shown[SM_KSOLO] == 2u && N.dirty);
    nav_leds(&N, &l);
    /* a sound soloed: the mute keys show what is heard (the snare lit; the muted kick and the rest dark, not dim) */
    CHECK(!(l.dim_keys >> BK[0] & 1u) && !(l.keys >> BK[0] & 1u) && (l.keys >> BK[1] & 1u) && (l.keys >> W[1] & 1u));
    CHECK(!(l.keys >> W[0] & 1u) && !(l.keys >> BK[2] & 1u) && !(l.dim_keys >> BK[2] & 1u));
    core_mute_tap(&F_core, SM_KSOLO + 0, 1, 0);   /* no solo: playing lit, the muted kick dim again */
    nav_leds(&N, &l);
    CHECK((l.dim_keys >> BK[0] & 1u) && (l.keys >> BK[1] & 1u) && (l.keys >> BK[2] & 1u) && !(l.keys >> W[1] & 1u));
    core_mute_tap(&F_core, SM_KSOLO + 0, 1, 0);
    CHECK(l.btn >> B_OCTDN & 1u);
    /* OCT-: back to HOME (white 1 mutes track 1 again) */
    press(B_OCTDN);
    release(B_OCTDN);
    CHECK(N.home_page == NH_HOME);
    press(B_OCTUP);
    release(B_OCTUP);
    release(B_HOME);
    CHECK(N.home_page == NH_HOME);    /* letting HOME go: the next HOME starts on the tracks */
    press(B_HOME);
    tapk(W[0]);
    release(B_HOME);
    CHECK(F_core.seq.want[SM_MUTE] == 1u && F_core.seq.want[SM_KMUTE] == 1u);
    /* playing at NEXT BAR: a waiting mute blinks (lit, dark); SEQ held lands it now; SEQ pressed before HOME has its
     * step mode flip put back */
    F_prj.perf.mute_tm = MT_BAR;
    fx_play();
    fx_run((uint32_t)(3.5f * transport_samples_per_step(120.0f)), 256);
    press(B_HOME);
    tapk(W[2]);
    CHECK(core_mute_waiting(&F_core, SM_MUTE) == 4u);
    N.tick = 0;
    nav_leds(&N, &l);
    CHECK(!(l.keys >> W[2] & 1u) && !(l.dim_keys >> W[2] & 1u));
    N.tick = NAV_BLINK_FRAMES;
    nav_leds(&N, &l);
    CHECK(l.keys >> W[2] & 1u);
    tapk(W[2]);                       /* cancelled */
    CHECK(!core_mute_waiting(&F_core, SM_MUTE) && F_core.seq.want[SM_MUTE] == 1u);
    press(B_SEQ);
    CHECK(N.stepmode == 1u);          /* (HOME held: SEQ is the timing's opposite, no step mode flip) */
    tapk(W[2]);
    release(B_SEQ);
    CHECK(!core_mute_waiting(&F_core, SM_MUTE) && F_core.seq.want[SM_MUTE] == 5u);
    release(B_HOME);
    press(B_SEQ);                     /* SEQ first (the step mode flips), then HOME and a mute: put back */
    CHECK(N.stepmode == 0u);
    press(B_HOME);
    tapk(W[2]);
    CHECK(N.stepmode == 1u && F_core.seq.want[SM_MUTE] == 1u);
    release(B_HOME);
    release(B_SEQ);
    /* no kit: the page says NO KIT, the keys do nothing */
    fx_reset();
    nav_init(&N, &F_core);
    project_set_engine(&F_prj, 0, ENG_BASS);
    press(B_HOME);
    press(B_OCTUP);
    CHECK(N.home_page == NH_SOUNDS && nav_sounds_track(&N) < 0 && N.msg[0][0] == 'N');
    tapk(BK[0]);
    release(B_OCTUP);
    release(B_HOME);
    CHECK(!F_core.seq.want[SM_KMUTE] && !F_core.seq.want[SM_KMUTE + 1]);
    /* a muted kick still records live (the steps go in) */
    fx_reset();
    nav_init(&N, &F_core);
    p = fx_pat();
    core_mute_tap(&F_core, SM_KMUTE, 0, 0);
    press(B_SEQ);
    release(B_SEQ);                   /* play keys */
    press(B_REC);
    release(B_REC);
    fx_play();
    fx_run((uint32_t)(2.0f * transport_samples_per_step(120.0f)), 256);
    nav_key(&N, W[0], 1, 60, ms += 50);
    CHECK(p->kit[0][0][2].flags & SF_TRIG || p->kit[0][0][1].flags & SF_TRIG || p->kit[0][0][3].flags & SF_TRIG);
    nav_key(&N, W[0], 0, 0, ms += 50);
}

static void key_vel(void)
{
    uint32_t i, got = 0;
    fx_reset();
    nav_init(&N, &F_core);
    N.track = 1;                      /* the bass, play keys */
    F_core.sel_track = 1;
    press(B_SEQ);
    release(B_SEQ);
    nav_key(&N, W[3], 1, 40, ms += 50);
    CHECK(N.key_vel[W[3]] == 40u);    /* ON: the touch */
    nav_key(&N, W[3], 0, 0, ms += 50);
    F_prj.perf.key_vel = KV_FIXED;
    F_prj.perf.key_lvl = 77;
    nav_key(&N, W[3], 1, 40, ms += 50);
    CHECK(N.key_vel[W[3]] == 77u);    /* FIXED: LEVEL, live play and record alike */
    nav_key(&N, W[3], 0, 0, ms += 50);
    N.page = PAGE_GLO;
    N.bank[PAGE_GLO] = NAV_GLO_PERF;  /* (0.3.11: MUTE AT, MUTES, KEY VEL, KEYS: no free knob. KEY VEL is one knob
                                       * over the two stored fields: PLAYED, then every key at 1 .. 127) */
    {
        nav_cell_t c[4];
        nav_cells(&N, c);
        CHECK(!strcmp(c[2].label, "KEY VEL") && !strcmp(c[2].value, "77") && c[2].unit > 150 && c[3].value[0] == 'P');
        CHECK(nav_slot(&N, 2).id == GV_KEYVEL && nav_slot(&N, 3).id == GV_KEYS);
        nav_turn(&N, EN_K3, 60);
        CHECK(F_prj.perf.mute_tm == MT_NOW && F_prj.perf.key_lvl == 127u && F_prj.perf.key_vel == KV_FIXED);
        nav_turn(&N, EN_K3, -126);
        CHECK(F_prj.perf.key_lvl == 1u && F_prj.perf.key_vel == KV_FIXED);
        nav_turn(&N, EN_K3, -1);      /* under 1: PLAYED (the keys' own touch), and it stays there */
        nav_cells(&N, c);
        CHECK(F_prj.perf.key_vel == KV_ON && !strcmp(c[2].value, "PLAYED") && c[2].unit < 0);
        nav_turn(&N, EN_K3, -9);
        CHECK(F_prj.perf.key_vel == KV_ON);
        nav_key(&N, W[3], 1, 40, ms += 50);
        CHECK(N.key_vel[W[3]] == 40u);
        nav_key(&N, W[3], 0, 0, ms += 50);
        nav_turn(&N, EN_K3, 100);     /* PLAYED is 0 on the knob: 100 clicks on, every key at 100 */
        nav_key(&N, W[3], 1, 40, ms += 50);
        CHECK(F_prj.perf.key_vel == KV_FIXED && F_prj.perf.key_lvl == 100u && N.key_vel[W[3]] == 100u);
        nav_key(&N, W[3], 0, 0, ms += 50);
        nav_turn(&N, EN_K3, -100);
        nav_turn(&N, EN_K4, 1);
        CHECK(F_prj.perf.key_vel == KV_ON && F_prj.perf.keys == KK_SCALE);
        F_prj.perf.keys = KK_PIANO;
        nav_cells(&N, c);             /* K1 MUTE AT, K2 MUTES on the same bank */
        CHECK(c[0].value[0] == 'N' && c[0].value[1] == 'O' && !strcmp(c[1].value, "PROJECT"));
        nav_turn(&N, EN_K1, 1);
        CHECK(F_prj.perf.mute_tm == MT_BAR && F_prj.mutes == MM_PROJECT);
        nav_turn(&N, EN_K2, 1);
        nav_cells(&N, c);
        CHECK(F_prj.mutes == MM_PATTERN && !strcmp(c[1].value, "PATTERN") && !strcmp(c[0].value, "NEXT BAR"));
        nav_turn(&N, EN_K2, 3);
        CHECK(F_prj.mutes == MM_PATTERN);
        nav_turn(&N, EN_K2, -1);
        CHECK(F_prj.mutes == MM_PROJECT && NAV_GLO_BANKS == 17u && NAV_GLO_PERF == NAV_GLO_KEYTIME + 1u);
        F_prj.perf.mute_tm = MT_NOW;
    }
    /* MIDI in keeps its own velocity */
    F_prj.perf.key_vel = KV_FIXED;
    core_midi_in(&F_core, 0x90u << 8 | 48u << 16 | 50u << 24);
    fx_run(256, 256);
    for (i = 0; i < F_nev; i++)
        got += F_ev[i].e.type == ON && F_ev[i].e.lane == 1u && F_ev[i].e.vel == 50u;
    CHECK(got == 1u);
}

/* ---- MUTES PATTERN (0.3.9) ---- */
/* the seq and the main loop's poll, a block each, to a step */
static void runp(float steps)
{
    while (fx_now() < (uint32_t)(steps * spp)) {
        fx_run(256, 256);
        core_poll(&F_core);
    }
}

/* the first note-on of a lane at or after frame t (-1: none) */
static int32_t first_on(int lane, uint32_t t)
{
    uint32_t i;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == ON && F_ev[i].e.lane == (uint32_t)lane && F_ev[i].t >= t)
            return (int32_t)F_ev[i].t;
    return -1;
}

/* note-ons of a lane in the steps [a, b) */
static uint32_t ons_in(int lane, float a, float b)
{
    uint32_t i, n = 0;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == ON && F_ev[i].e.lane == (uint32_t)lane && (float)F_ev[i].t >= a * spp - 2.0f
            && (float)F_ev[i].t < b * spp - 2.0f)
            n++;
    return n;
}

/* pattern idx's own track mutes as the bank holds it (0xFFFF: it does not unpack); k: 1, 2 a kit slot's */
static uint32_t bank_mutes(uint32_t idx, uint32_t k)
{
    static pattern_t x;
    uint32_t len;
    const uint8_t *b = sset_bank_pattern(&F_prj, idx, &len);
    if (pattern_unpack(&x, b, len))
        return 0xFFFFu;
    return k ? x.kmute[k - 1u] : x.mute;
}

/* patterns 1 and 2 (A, B; 8 steps): tracks 2, 3 and 4 and the first KIT's kick and snare on every step; stopped
 * on A, MUTES as asked */
static void two_patterns(uint32_t mode)
{
    uint32_t i, t, s;
    fx_reset();
    F_prj.clock_out = 0;
    spp = transport_samples_per_step(120.0f);
    for (i = 2; i-- > 0;) {
        CHECK(core_pick_pattern(&F_core, i) == 0);
        for (t = 0; t < GROOVE_TRACKS; t++)
            fx_pat()->trk[t].len = 8;
        for (s = 0; s < 8u; s++) {
            fx_trig(1, s, 100), fx_trig(2, s, 100), fx_trig(3, s, 100);
            fx_trig(GROOVE_TRACKS, s, 100), fx_trig(GROOVE_TRACKS + 1u, s, 100);
        }
        CHECK(core_commit(&F_core) == 0);
    }
    core_set_mutes(&F_core, mode);
    CHECK(F_core.pat_cur == 0u && F_prj.mutes == mode);
}

static void pattern_mutes_play(void)
{
    const int K0 = (int)GROOVE_TRACKS;
    /* PROJECT -> PATTERN: the mutes on now become the playing pattern's; the other pattern has none */
    two_patterns(MM_PROJECT);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 0) == CORE_MT_NOW && !fx_pat()->mute);   /* (PROJECT: not the pattern's) */
    CHECK(core_mute_tap(&F_core, SM_KMUTE, 0, 0) == CORE_MT_NOW && !fx_pat()->kmute[0]);
    CHECK(core_mute_tap(&F_core, SM_SOLO, 2, 0) == CORE_MT_NOW && core_mute_tap(&F_core, SM_SOLO, 2, 0) == CORE_MT_NOW);
    core_set_mutes(&F_core, MM_PATTERN);
    CHECK(fx_pat()->mute == 2u && fx_pat()->kmute[0] == 1u && !fx_pat()->kmute[1] && F_core.seq.want[SM_MUTE] == 2u);
    CHECK(bank_mutes(1, 0) == 0u && bank_mutes(1, 1) == 0u);
    /* A plays with track 2 and the kick muted. B, queued, takes over on step 8: its own mutes (none) land on that
     * step's frame, before its trigs are judged: track 2's and the kick's first notes are step 8's */
    fx_play();
    runp(3.5f);
    CHECK(core_pick_pattern(&F_core, 1) == 1 && F_core.seq.shown[SM_MUTE] == 2u);
    runp(11.0f);
    CHECK(F_core.pat_cur == 1u && ons_in(1, 0.0f, 8.0f) == 0u && ons_in(K0, 0.0f, 8.0f) == 0u);
    CHECK_NEAR(first_on(1, 0), (int32_t)(8.0f * spp), 1);
    CHECK_NEAR(first_on(K0, 0), (int32_t)(8.0f * spp), 1);
    CHECK(ons_in(2, 0.0f, 11.0f) == 11u && ons_in(K0 + 1, 0.0f, 11.0f) == 11u);
    CHECK(!F_core.seq.want[SM_MUTE] && !F_core.seq.shown[SM_MUTE] && !F_core.seq.want[SM_KMUTE]);
    CHECK(!core_mute_waiting(&F_core, SM_MUTE) && !core_mute_view(&F_core, SM_MUTE) && !fx_pat()->mute);
    CHECK(bank_mutes(0, 0) == 2u && bank_mutes(0, 1) == 1u);   /* (A, left: its own, in the bank) */
    /* a tap edits only the playing pattern (B: track 3); the kit's too (the snare) */
    CHECK(core_mute_tap(&F_core, SM_MUTE, 2, 0) == CORE_MT_NOW && core_mute_tap(&F_core, SM_KMUTE, 1, 0) == CORE_MT_NOW);
    CHECK(fx_pat()->mute == 4u && fx_pat()->kmute[0] == 2u && bank_mutes(0, 0) == 2u && bank_mutes(0, 1) == 1u);
    runp(12.5f);
    /* back to A on step 16: track 2 and the kick muted from that step's frame, track 3 and the snare play again */
    CHECK(core_pick_pattern(&F_core, 0) == 1);
    runp(20.0f);
    CHECK(F_core.pat_cur == 0u && F_core.seq.shown[SM_MUTE] == 2u && F_core.seq.want[SM_MUTE] == 2u);
    CHECK(F_core.seq.shown[SM_KMUTE] == 1u && fx_pat()->mute == 2u && fx_pat()->kmute[0] == 1u);
    CHECK(bank_mutes(1, 0) == 4u && bank_mutes(1, 1) == 2u);
    CHECK_NEAR(last_on(K0), (int32_t)(15.0f * spp), 1);
    CHECK_NEAR(last_on(1), (int32_t)(15.0f * spp), 1);
    CHECK_NEAR(first_on(K0 + 1, (uint32_t)(13.0f * spp)), (int32_t)(16.0f * spp), 1);
    CHECK_NEAR(first_on(2, (uint32_t)(13.0f * spp)), (int32_t)(16.0f * spp), 1);
    CHECK(ons_in(K0, 16.0f, 20.0f) == 0u && ons_in(K0 + 1, 16.0f, 20.0f) == 4u);
    CHECK(ons_in(1, 16.0f, 20.0f) == 0u && ons_in(2, 16.0f, 20.0f) == 4u);
    /* the solos are the project's: a track's and a kit sound's stay through the change of pattern (B does not
     * mute track 2, but track 4's solo leaves only track 4 and, soloed with it, the KIT's snare) */
    CHECK(core_mute_tap(&F_core, SM_SOLO, 3, 0) == CORE_MT_NOW && core_mute_tap(&F_core, SM_SOLO, 0, 0) == CORE_MT_NOW);
    CHECK(core_mute_tap(&F_core, SM_KSOLO, 1, 0) == CORE_MT_NOW && !fx_pat()->kmute[1] && fx_pat()->mute == 2u);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    runp(28.0f);
    CHECK(F_core.pat_cur == 1u && F_core.seq.shown[SM_MUTE] == 4u && F_core.seq.shown[SM_KMUTE] == 2u);
    CHECK(F_core.seq.want[SM_SOLO] == 9u && F_core.seq.shown[SM_SOLO] == 9u && F_core.seq.shown[SM_KSOLO] == 2u);
    CHECK(ons_in(3, 24.0f, 28.0f) == 4u && ons_in(1, 24.0f, 28.0f) == 0u && ons_in(K0, 24.0f, 28.0f) == 0u);

    /* a tap still waiting when another pattern takes over: its value lands on top of that pattern's mutes on its
     * first step and is stored with it; the pattern left keeps what it ended with. A: track 2 muted; B: tracks 2
     * and 3. At MUTE AT PATTERN in A: track 2 unmuted, track 4 muted, the kick muted: B starts with 3 and 4 */
    two_patterns(MM_PATTERN);
    CHECK(core_pick_pattern(&F_core, 1) == 0);
    core_mute_tap(&F_core, SM_MUTE, 1, 0), core_mute_tap(&F_core, SM_MUTE, 2, 0);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && !F_core.seq.want[SM_MUTE] && bank_mutes(1, 0) == 6u);
    core_mute_tap(&F_core, SM_MUTE, 1, 0);
    F_prj.perf.mute_tm = MT_PAT;
    fx_play();
    runp(2.5f);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 1, 0) == CORE_MT_QUEUED && core_mute_tap(&F_core, SM_MUTE, 3, 0) == CORE_MT_QUEUED);
    CHECK(core_mute_tap(&F_core, SM_KMUTE, 0, 0) == CORE_MT_QUEUED);
    CHECK(core_mute_waiting(&F_core, SM_MUTE) == 10u && F_core.seq.shown[SM_MUTE] == 2u);
    runp(12.0f);
    CHECK(F_core.pat_cur == 1u && F_core.seq.shown[SM_MUTE] == 12u && F_core.seq.want[SM_MUTE] == 12u);
    CHECK(!core_mute_waiting(&F_core, SM_MUTE) && !core_mute_waiting(&F_core, SM_KMUTE));
    CHECK(fx_pat()->mute == 12u && fx_pat()->kmute[0] == 1u && F_core.seq.shown[SM_KMUTE] == 1u);
    CHECK(bank_mutes(0, 0) == 2u && bank_mutes(0, 1) == 0u);   /* (A: the taps never sounded there) */
    CHECK(ons_in(1, 0.0f, 8.0f) == 0u && ons_in(1, 8.0f, 12.0f) == 4u);
    CHECK(ons_in(3, 0.0f, 8.0f) == 8u && ons_in(3, 8.0f, 12.0f) == 0u && ons_in(2, 8.0f, 12.0f) == 0u);
    CHECK(ons_in(K0, 0.0f, 8.0f) == 8u && ons_in(K0, 8.0f, 12.0f) == 0u);
    /* .. and with nothing queued the waiting tap lands in the pattern it was tapped in, as ever (its next start) */
    CHECK(core_mute_tap(&F_core, SM_MUTE, 3, 0) == CORE_MT_QUEUED && fx_pat()->mute == 4u);
    runp(18.0f);
    CHECK(F_core.pat_cur == 1u && F_core.seq.shown[SM_MUTE] == 4u && ons_in(3, 16.0f, 18.0f) == 2u);

    /* PATTERN -> PROJECT: the mutes on stay as the project's set; the patterns keep theirs, unread and unwritten;
     * a pattern taking over changes nothing. Back to PATTERN: the mutes on become the playing pattern's, the
     * other's are still there */
    core_set_mutes(&F_core, MM_PROJECT);
    F_prj.perf.mute_tm = MT_NOW;
    CHECK(F_core.seq.want[SM_MUTE] == 4u && fx_pat()->mute == 4u);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 5, 0) == CORE_MT_NOW && fx_pat()->mute == 4u);
    CHECK(core_pick_pattern(&F_core, 0) == 1);
    runp(27.0f);
    CHECK(F_core.pat_cur == 0u && F_core.seq.shown[SM_MUTE] == 36u && F_core.seq.want[SM_MUTE] == 36u);
    CHECK(fx_pat()->mute == 2u && bank_mutes(1, 0) == 4u && F_core.seq.mtake == F_core.seq.mseen);
    CHECK(ons_in(2, 24.0f, 27.0f) == 0u && ons_in(1, 24.0f, 27.0f) == 3u);
    core_set_mutes(&F_core, MM_PATTERN);
    CHECK(fx_pat()->mute == 36u && bank_mutes(1, 0) == 4u);
    CHECK(core_pick_pattern(&F_core, 1) == 1);
    runp(35.0f);
    CHECK(F_core.pat_cur == 1u && F_core.seq.shown[SM_MUTE] == 4u && bank_mutes(0, 0) == 36u);
}

static void pattern_mutes_edit(void)
{
    static project_t saved;
    static uint8_t blob[sizeof(project_t)];
    static const uint8_t CH[2] = {0, 1};
    uint32_t len, i;
    /* stopped: a pick lands the pattern's own at once; an empty pattern starts with nothing muted (it does not take
     * the mutes of the pattern left) */
    two_patterns(MM_PATTERN);
    core_mute_tap(&F_core, SM_MUTE, 1, 0), core_mute_tap(&F_core, SM_KMUTE + 1, 4, 0);
    core_mute_tap(&F_core, SM_SOLO, 0, 0);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && !F_core.seq.want[SM_MUTE] && !F_core.seq.want[SM_KMUTE + 1]);
    fx_run(256, 256);
    CHECK(!F_core.seq.shown[SM_MUTE] && F_core.seq.shown[SM_SOLO] == 1u && !core_mute_view(&F_core, SM_MUTE));
    core_mute_tap(&F_core, SM_MUTE, 7, 0);
    CHECK(core_pick_pattern(&F_core, 5) == 0 && !F_core.seq.want[SM_MUTE] && !fx_pat()->mute);
    CHECK(core_pick_pattern(&F_core, 0) == 0 && F_core.seq.want[SM_MUTE] == 2u && F_core.seq.want[SM_KMUTE + 1] == 16u);
    fx_run(256, 256);
    CHECK(F_core.seq.shown[SM_MUTE] == 2u && F_core.seq.on[SM_KMUTE + 1] == 16u);
    /* a pattern that is blank but for its mutes is no bytes in the bank: left, its mutes are gone */
    CHECK(core_pick_pattern(&F_core, 5) == 0);
    core_mute_tap(&F_core, SM_MUTE, 3, 0);
    CHECK(fx_pat()->mute == 8u && pattern_blank(fx_pat()));
    CHECK(core_pick_pattern(&F_core, 0) == 0 && !F_prj.bank_len[5]);
    CHECK(core_pick_pattern(&F_core, 5) == 0 && !F_core.seq.want[SM_MUTE]);
    /* copy / paste of a pattern brings its mutes; UNDO of the paste puts the whole pattern back, its mutes too */
    CHECK(core_pick_pattern(&F_core, 0) == 0 && core_copy_pattern(&F_core) == 0);
    CHECK(core_pick_pattern(&F_core, 5) == 0);
    core_mute_tap(&F_core, SM_MUTE, 9, 0);
    core_undo_mark(&F_core);
    CHECK(core_paste(&F_core, 0, 0, 0, 0) == 0 && fx_pat()->mute == 2u && F_core.seq.want[SM_MUTE] == 2u);
    CHECK(fx_pat()->kmute[1] == 16u && F_core.seq.want[SM_KMUTE + 1] == 16u);
    CHECK(core_undo(&F_core) == 0 && fx_pat()->mute == 512u && F_core.seq.want[SM_MUTE] == 512u && !fx_pat()->kmute[1]);
    /* CLEAR PATTERN clears the pattern's mutes; its UNDO brings them back with the steps */
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    core_undo_mark(&F_core);
    core_clear_pattern(&F_core);
    CHECK(!fx_pat()->mute && !fx_pat()->kmute[1] && !F_core.seq.want[SM_MUTE] && !F_core.seq.want[SM_KMUTE + 1]);
    CHECK(F_core.seq.want[SM_SOLO] == 1u && !(pattern_step_c(fx_pat(), 1, 0)->flags & SF_TRIG));
    core_mute_tap(&F_core, SM_MUTE, 6, 0);
    CHECK(core_undo(&F_core) == 0 && fx_pat()->mute == 2u && F_core.seq.want[SM_MUTE] == 2u);
    CHECK(F_core.seq.want[SM_KMUTE + 1] == 16u && (pattern_step_c(fx_pat(), 1, 0)->flags & SF_TRIG));
    /* .. but the mutes are not an edit's to undo: a step's UNDO leaves a mute tapped after the edit as it is */
    core_undo_mark(&F_core);
    core_step_toggle(&F_core, 5, 5, 3, 100);
    core_mute_tap(&F_core, SM_MUTE, 4, 0);
    CHECK(core_undo(&F_core) == 0 && fx_pat()->mute == 18u && F_core.seq.want[SM_MUTE] == 18u);
    CHECK(!(pattern_step_c(fx_pat(), 5, 3)->flags & SF_TRIG));
    /* PROJECT: CLEAR PATTERN clears the pattern's own (kept, unread) and leaves the project's mutes alone */
    core_set_mutes(&F_core, MM_PROJECT);
    core_undo_mark(&F_core);
    core_clear_pattern(&F_core);
    CHECK(!fx_pat()->mute && F_core.seq.want[SM_MUTE] == 18u);
    CHECK(core_undo(&F_core) == 0 && fx_pat()->mute == 18u && F_core.seq.want[SM_MUTE] == 18u);
    core_set_mutes(&F_core, MM_PATTERN);

    /* a chain: each step's pattern brings its mutes (A: track 2 muted; B: track 3) */
    two_patterns(MM_PATTERN);
    core_mute_tap(&F_core, SM_MUTE, 1, 0);
    CHECK(core_pick_pattern(&F_core, 1) == 0);
    core_mute_tap(&F_core, SM_MUTE, 2, 0);
    F_prj.chain.n = 2, F_prj.chain.on = 1;
    F_prj.chain.pat[0] = CH[0], F_prj.chain.pat[1] = CH[1];
    core_chain_changed(&F_core);
    core_play(&F_core);               /* (the chain's first entry: A, picked at once, its mutes with it) */
    CHECK(F_core.pat_cur == 0u && F_core.seq.want[SM_MUTE] == 2u);
    runp(36.0f);
    for (i = 0; i < 4u; i++) {        /* A B A B: 8 steps each */
        float a = (float)(i * 8u), b = a + 8.0f;
        CHECK(ons_in(1, a, b) == (i & 1u ? 8u : 0u) && ons_in(2, a, b) == (i & 1u ? 0u : 8u) && ons_in(3, a, b) == 8u);
    }
    core_play(&F_core);
    fx_run(512, 256);
    core_poll(&F_core);
    CHECK(!F_core.seq.tp.playing && F_core.pat_cur == 0u && F_core.seq.shown[SM_MUTE] == 2u);
    /* a save and a load: the mode, the playing pattern's mutes at once, the other's when it is picked; the solos */
    core_mute_tap(&F_core, SM_SOLO, 3, 0);
    CHECK(core_commit(&F_core) == 0);
    core_store_mutes(&F_core);
    len = projfile_len(&F_prj);
    memcpy(blob, &F_prj, len);
    saved = F_prj;
    fx_reset();
    CHECK(F_prj.mutes == MM_PROJECT && projfile_read(&F_prj, blob, len) == 0);
    core_reload(&F_core);
    CHECK(F_prj.mutes == MM_PATTERN && F_core.seq.want[SM_MUTE] == 2u && F_core.seq.on[SM_MUTE] == 2u);
    CHECK(F_core.seq.shown[SM_MUTE] == 2u && F_core.seq.want[SM_SOLO] == 8u && saved.mute == 2u);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && F_core.seq.want[SM_MUTE] == 4u && F_core.seq.want[SM_SOLO] == 8u);
    /* .. and the same file with MUTES PROJECT: the project's saved set, whatever the patterns hold */
    blob[offsetof(project_t, mutes)] = MM_PROJECT, blob[offsetof(project_t, mute)] = 32;
    fx_reset();
    CHECK(projfile_read(&F_prj, blob, len) == 0);
    core_reload(&F_core);
    CHECK(F_core.seq.want[SM_MUTE] == 32u && fx_pat()->mute == 2u);
    CHECK(core_pick_pattern(&F_core, 1) == 0 && F_core.seq.want[SM_MUTE] == 32u && fx_pat()->mute == 4u);
    blob[offsetof(project_t, mutes)] = MM_COUNT;   /* (out of range: not a project) */
    CHECK(projfile_read(&saved, blob, len) == -3);
}

void test_mutes(void)
{
    timing();
    kit_sounds();
    gestures();
    key_vel();
    pattern_mutes_play();
    pattern_mutes_edit();
}
