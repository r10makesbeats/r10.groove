/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Mutes and solos (docs/DESIGN.md § Mutes): MUTE TIMING (a change lands at once, on the next bar or at the pattern's
 * start, on the boundary step's frame), a re-tap cancels, SEQ the opposite timing for a tap, the kit sounds' mutes
 * and solos (no trigs, the live notes still play), the SOUNDS page's gestures and blink, KEY VEL. */
#include "t.h"
#include "fixture.h"
#include "plat.h"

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
    N.bank[PAGE_GLO] = NAV_GLO_PERF;
    {
        nav_cell_t c[4];
        nav_cells(&N, c);
        CHECK(c[0].value[0] == 'N' && c[1].value[0] == 'F' && c[2].value[0] == '7' && c[2].unit > 150);
        nav_turn(&N, EN_K1, 1);
        nav_turn(&N, EN_K3, 60);
        CHECK(F_prj.perf.mute_tm == MT_BAR && F_prj.perf.key_lvl == 127u);
        nav_turn(&N, EN_K2, -1);
        CHECK(F_prj.perf.key_vel == KV_ON);
    }
    /* MIDI in keeps its own velocity */
    F_prj.perf.key_vel = KV_FIXED;
    core_midi_in(&F_core, 0x90u << 8 | 48u << 16 | 50u << 24);
    fx_run(256, 256);
    for (i = 0; i < F_nev; i++)
        got += F_ev[i].e.type == ON && F_ev[i].e.lane == 1u && F_ev[i].e.vel == 50u;
    CHECK(got == 1u);
}

void test_mutes(void)
{
    timing();
    kit_sounds();
    gestures();
    key_vel();
}
