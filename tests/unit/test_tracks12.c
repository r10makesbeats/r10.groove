/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* 12 tracks, 64 patterns and the 22-sound kit (docs/DESIGN.md § Tracks, § Sequencer, § Kit track, § Controls):
 * tracks 9-12 play (on either core of the split; track 12's MIDI on channel 12), mute and solo; patterns A1-D16 pick,
 * copy, paste and queue; a SIZE 22 kit takes both kit slots, its sections play, record, lock (sound 20 and 22: the
 * lock's 6-bit lane), mute and solo on the SOUNDS page's two sections, and a kit preset loads into the selected one;
 * MIDI out sends every sound's General MIDI note */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "plat.h"
#include "store/preset.h"

#define ON EV_NOTE_ON

static const uint8_t W[16] = PLAT_WHITE_KEYS, BK[11] = PLAT_BLACK_KEYS;
static nav_t N;
static uint32_t ms;

static void press(uint32_t b) { nav_buttons(&N, N.btn | 1u << b); }
static void release(uint32_t b) { nav_buttons(&N, N.btn & ~(1u << b)); }
static void tapb(uint32_t b) { press(b), release(b); }
static void tapk(uint32_t key)
{
    nav_key(&N, key, 1, 100, ms += 50);
    nav_key(&N, key, 0, 0, ms += 50);
}

static int run2(void (*fn)(uint32_t), uint32_t arg)
{
    fn(arg);
    return 1;
}
static int on2(void) { return 1; }
static int wait2(void) { return 0; }

/* tracks 9-12: their notes play, on the second core too; track 12's go out as MIDI on channel 12 */
static void new_tracks(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t b, t, in1 = 0, i, midi12 = 0;
    fx_reset();
    F_prj.clock_out = 0;
    for (t = 8; t < GROOVE_TRACKS; t++) {
        fx_trig(t, 0, 110);
        fx_trig(t, 8, 110);
    }
    fx_trig(1, 0, 100);
    F_core.hk.cpu2_on = on2, F_core.hk.cpu2_run = run2, F_core.hk.cpu2_wait = wait2;
    mix_meter_reset(&F_core.mix);
    fx_play();
    for (b = 0; b < 200u; b++) {
        core_render(&F_core, l, r, GROOVE_BLOCK);
        if (F_core.split)
            for (t = 8; t < GROOVE_TRACKS; t++)
                in1 |= (uint32_t)F_core.vp.grp[t] << t;
    }
    for (t = 8; t < 11u; t++)
        CHECK(F_core.mix.trk_peak[t] > 0.001f);   /* ORGAN, MALLETS, TEXTURE sound */
    CHECK(F_core.jobs2 > 0u && in1 != 0u);        /* (split: some of them on the second core) */
    for (i = 0; i < F_nmidi; i++)
        if ((F_midi[i] >> 8 & 0xFFu) == 0x9Bu)  /* a note-on on channel 12 */
            midi12++;
    CHECK(midi12 >= 2u && F_core.mix.trk_peak[11] == 0.0f);
}

/* the mutes and solos of tracks 9-12 */
static void mutes12(void)
{
    float spp;
    uint32_t t;
    fx_reset();
    F_prj.clock_out = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        fx_trig(t < 1u ? GROOVE_TRACKS : t, 0, 100);   /* (track 1 a KIT: its first sound) */
    spp = transport_samples_per_step(120.0f);
    CHECK(core_mute_tap(&F_core, SM_MUTE, 11, 0) == CORE_MT_NOW);
    CHECK(core_mute_tap(&F_core, SM_SOLO, 9, 0) == CORE_MT_NOW);
    CHECK(core_mute_tap(&F_core, SM_SOLO, 11, 0) == CORE_MT_NOW);
    fx_play();
    fx_run((uint32_t)(4.0f * spp), 256);
    CHECK(fx_count(ON, 9) == 1u && fx_count(ON, 11) == 0u && fx_count(ON, 10) == 0u && fx_count(ON, 2) == 0u);
    core_store_mutes(&F_core);
    CHECK(F_prj.mute == 1u << 11 && F_prj.solo == (1u << 9 | 1u << 11) && project_valid(&F_prj));
}

/* 64 patterns: picked by PRESETS (shown A1 .. D16), copied, pasted, queued */
static void patterns64(void)
{
    uint32_t i;
    char t[4];
    fx_reset();
    nav_init(&N, &F_core);
    for (i = 0; i < 70u; i++)
        nav_turn(&N, EN_PRESET, 1);   /* (stopped: each at once) */
    CHECK(F_core.pat_cur == 63u && F_prj.pattern == 63u && !strcmp(N.msg[0], "PATTERN D16") && !strcmp(N.msg[1], "EMPTY"));
    fx_trig(3, 5, 99);
    nav_turn(&N, EN_PRESET, -23);
    CHECK(F_core.pat_cur == 40u && !strcmp(N.msg[0], "PATTERN C9") && !strcmp(N.msg[1], "EMPTY") && !(fx_pat()->mel[3][5].flags & SF_TRIG));
    nav_turn(&N, EN_PRESET, 23);
    CHECK(F_core.pat_cur == 63u && (fx_pat()->mel[3][5].flags & SF_TRIG));
    CHECK(core_copy_pattern(&F_core) == 0);
    CHECK(core_pick_pattern(&F_core, 47) == 0 && core_paste(&F_core, 0, 0, 0, 0) == 0);
    CHECK(fx_pat()->mel[3][5].flags & SF_TRIG);
    project_pattern_name(47, t);
    CHECK(!strcmp(t, "C16"));
    /* playing: queued, it takes over at the pattern's end */
    fx_play();
    fx_run(256, 256);
    CHECK(core_pick_pattern(&F_core, 62) == 1 && F_core.pat_queued == 62u);
    fx_run((uint32_t)(17.0f * fx_spp()), 256);
    core_poll(&F_core);
    CHECK(F_core.pat_cur == 62u && F_core.pat_queued == CORE_NONE);
    CHECK(F_prj.bank_len[47] > PATTERN_PACK_EMPTY && project_valid(&F_prj));
}

/* the 22-sound kit */
static void kit22(void)
{
    pattern_t *p;
    uint32_t i, s, before;
    int li;
    fx_reset();
    F_prj.clock_out = 0;
    nav_init(&N, &F_core);
    /* SEL's KIT bank (MODEL PITCH FINE SIZE), the last of a KIT's four: SIZE 22 */
    tapb(B_SEL);                      /* (the SOUND page already: a press, its next section: MIX, then KIT) */
    tapb(B_SEL);
    CHECK(N.page == PAGE_SOUND && N.bank[PAGE_SOUND] == NAV_KIT_BANKS - 1u && nav_slot(&N, 3).kind == NV_TRACK
          && nav_banks(&N) == NAV_KIT_BANKS);
    nav_turn(&N, EN_K4, 1);
    CHECK(project_lanes(&F_prj, 0) == 22u && F_prj.trk[0].kit22 == 1u);
    /* no second KIT now: KIT SLOTS FULL */
    N.track = 5;
    N.page = PAGE_GLO, N.bank[PAGE_GLO] = NAV_GLO_ENGINE;
    for (i = 0; i < 20u; i++)
        nav_turn(&N, EN_K1, -1);      /* (ENGINE: KIT is the list's first) */
    tapb(B_GLO);                      /* (the confirm) */
    CHECK(F_prj.trk[5].engine != ENG_KIT && !strcmp(N.msg[0], "KIT SLOTS FULL"));
    N.track = 0;
    N.page = PAGE_SOUND;
    /* step entry: OCT- + OCT+ together flip the section (the first one's page move undone) */
    core_set_len(&F_core, 0, 32);
    press(B_OCTUP);
    CHECK(N.steppage == 1u);
    press(B_OCTDN);
    release(B_OCTDN);
    release(B_OCTUP);
    CHECK(N.steppage == 0u && nav_section(&N) == 1u && N.sound[0] == 11u && nav_kit_slot(&N) == 1u);
    /* black 9 in section B: sound 20, lane 12 + 19; a tap on white 3 and a lock while holding it */
    nav_key(&N, BK[8], 1, 100, ms += 50);
    nav_key(&N, BK[8], 0, 0, ms += 50);
    CHECK(N.sound[0] == 19u && nav_lane(&N) == GROOVE_TRACKS + 19u);
    tapk(W[2]);
    p = fx_pat();
    CHECK(pattern_step_c(p, GROOVE_TRACKS + 19u, 2)->flags & SF_TRIG);
    N.bank[PAGE_SOUND] = 0;           /* (DRUM 1-4: K2 the model's DECAY) */
    nav_key(&N, W[2], 1, 100, ms += 50);
    nav_turn(&N, EN_K2, 5);
    nav_key(&N, W[2], 0, 0, ms += 50);
    li = pattern_lock_find(p, GROOVE_TRACKS + 19u, 2, PID_DRUM + 1);
    CHECK(li >= 0 && LOCK_LANE(p->lock[li]) == GROOVE_TRACKS + 19u && (pattern_step_c(p, GROOVE_TRACKS + 19u, 2)->flags
                                                                        & SF_TRIG));
    CHECK(core_lock_set(&F_core, GROOVE_TRACKS + 21u, 7, PID_DRUM + 2, PARAM_VMIN) == 0);   /* sound 22: lane 33 */
    fx_trig(GROOVE_TRACKS + 21u, 7, 90);
    {   /* both packed and back */
        static uint8_t pk[GROOVE_UNDO_BYTES];
        static pattern_t q;
        int n = pattern_pack(p, pk, sizeof pk);
        CHECK(n > 0 && pattern_unpack(&q, pk, (uint32_t)n) == 0);
        li = pattern_lock_find(&q, GROOVE_TRACKS + 21u, 7, PID_DRUM + 2);
        CHECK(li >= 0 && lock_value(q.lock[li]) == PARAM_VMIN && pattern_lock_find(&q, GROOVE_TRACKS + 19u, 2,
                                                                                    PID_DRUM + 1) >= 0);
    }
    /* they play, with their locks */
    fx_run(256, 256);                 /* (stopped: the auditions' notes out first) */
    before = fx_count(ON, GROOVE_TRACKS + 19);
    fx_play();
    fx_run((uint32_t)(9.0f * fx_spp()), 256);
    CHECK(fx_count(ON, GROOVE_TRACKS + 19) == before + 1u && fx_count(ON, GROOVE_TRACKS + 21) == 1u);
    CHECK(fx_count(EV_LOCK, GROOVE_TRACKS + 19) >= 1u && fx_count(EV_LOCK, GROOVE_TRACKS + 21) >= 1u);
    CHECK(fx_nth(ON, GROOVE_TRACKS + 19, 0) && fx_nth(ON, GROOVE_TRACKS + 19, 0)->e.note == 19u
          && fx_nth(ON, GROOVE_TRACKS + 19, 0)->e.track == 0u);
    fx_play();                        /* (stop) */
    fx_run(512, 256);
    /* play mode: OCT- / OCT+ the sections on the black keys */
    tapb(B_SEQ);
    CHECK(!N.stepmode);
    tapb(B_OCTDN);
    CHECK(nav_section(&N) == 0u);
    nav_key(&N, BK[0], 1, 100, ms += 50);
    nav_key(&N, BK[0], 0, 0, ms += 50);
    tapb(B_OCTUP);
    nav_key(&N, BK[0], 1, 100, ms += 50);
    nav_key(&N, BK[0], 0, 0, ms += 50);
    nav_key(&N, W[10], 1, 100, ms += 50);   /* (white 11 in B: sound 22) */
    nav_key(&N, W[10], 0, 0, ms += 50);
    before = F_nev;
    fx_run(256, 256);
    for (i = before, s = 0; i < F_nev; i++)
        if (F_ev[i].e.type == ON)
            s |= F_ev[i].e.lane == GROOVE_TRACKS ? 1u : F_ev[i].e.lane == GROOVE_TRACKS + 11u ? 2u
                 : F_ev[i].e.lane == GROOVE_TRACKS + 21u ? 4u : 8u;
    CHECK(s == 7u);
    tapb(B_SEQ);
    /* the SOUNDS page: section A, OCT+ section B (sounds 12-22): black 9 mutes sound 20, slot 2's word, bit 8 */
    press(B_HOME);
    tapb(B_OCTUP);
    CHECK(N.home_page == NH_SOUNDS && N.home_sec == 0u);
    tapb(B_OCTUP);
    CHECK(N.home_sec == 1u);
    tapk(BK[8]);
    CHECK(F_core.seq.want[SM_KMUTE + 1] == 1u << 8 && F_core.seq.want[SM_KMUTE] == 0u);
    tapb(B_OCTDN);
    CHECK(N.home_page == NH_SOUNDS && N.home_sec == 0u);
    tapk(W[0]);                       /* solo sound 1 (section A): section B's sounds are out too */
    CHECK(F_core.seq.want[SM_KSOLO] == 1u);
    release(B_HOME);
    CHECK(N.home_page == NH_HOME && N.home_sec == 0u);
    fx_trig(GROOVE_TRACKS, 0, 100);
    fx_trig(GROOVE_TRACKS + 12u, 0, 100);
    {
        uint32_t c0 = fx_count(ON, GROOVE_TRACKS), c12 = fx_count(ON, GROOVE_TRACKS + 12);
        uint32_t c19 = fx_count(ON, GROOVE_TRACKS + 19);
        fx_play();
        fx_run((uint32_t)(9.0f * fx_spp()), 256);
        CHECK(fx_count(ON, GROOVE_TRACKS) == c0 + 1u && fx_count(ON, GROOVE_TRACKS + 12) == c12
              && fx_count(ON, GROOVE_TRACKS + 19) == c19);
        CHECK(core_mute_tap(&F_core, SM_KSOLO, 0, 0) == CORE_MT_NOW);   /* no solo: sound 13 plays, 20 still muted */
        fx_run((uint32_t)(32.0f * fx_spp()), 256);
        CHECK(fx_count(ON, GROOVE_TRACKS + 12) >= c12 + 1u && fx_count(ON, GROOVE_TRACKS + 19) == c19);
    }
    fx_play();
    fx_run(512, 256);
    /* a kit preset loads into the selected sound's section: slot 2 (B), slot 1 untouched */
    {
        static ksound_t a[GROOVE_KIT_SOUNDS];
        kit_preset_t k;
        CHECK(nav_section(&N) == 1u);
        memcpy(a, F_prj.ks[0], sizeof a);
        press(B_SEL);
        nav_turn(&N, EN_PRESET, 1);
        release(B_SEL);
        CHECK(preset_get_kit(0, 0, &k) == 0 && !memcmp(a, F_prj.ks[0], sizeof a));
        for (s = 0; s < GROOVE_KIT_SOUNDS; s++)
            CHECK(F_prj.ks[1][s].p[KP_MODEL - PID_DRUM] == k.p[s][KP_MODEL - PID_DRUM]);
    }
    /* MIDI out: every sound's General MIDI note (sound 20's from slot 2's ninth) */
    F_prj.trk[0].route = ROUTE_MIDI;
    F_nmidi = 0;
    F_core.seq.want[SM_KMUTE + 1] = 0;
    fx_play();
    for (i = 0; i < 200u; i++) {    /* (past step 3: sound 20's trig) */
        static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
        core_render(&F_core, l, r, GROOVE_BLOCK);
    }
    {
        int32_t m = F_prj.ks[1][8].p[KP_MODEL - PID_DRUM];
        uint32_t want = DRUM_GM_NOTE[m >= 0 && m < DRUM_COUNT ? m : 0], got = 0;
        for (i = 0; i < F_nmidi; i++)
            if ((F_midi[i] >> 8 & 0xF0u) == 0x90u && (F_midi[i] >> 16 & 127u) == want)
                got++;
        CHECK(got >= 1u);
    }
    /* back to SIZE 11: the second slot free again, the selected sound in section A */
    N.page = PAGE_SOUND, N.bank[PAGE_SOUND] = NAV_KIT_BANKS - 1u;
    nav_turn(&N, EN_K4, -1);
    CHECK(project_lanes(&F_prj, 0) == 11u && project_kit_used(&F_prj) == 1u && N.sound[0] < 11u);
    CHECK(project_valid(&F_prj));
}

/* every registered parameter's range inside what a lock keeps (13 bits since 2026-12-01) */
static void lock_range(void)
{
    param_sel_t s;
    uint32_t e, k, id;
    int ok = 1;
    core_register_params();
    for (e = 0; e < PARAM_KEYS; e++)
        for (k = 0; k < PARAM_KEYS; k++) {
            s.engine = (uint8_t)e, s.drum = (uint8_t)e, s.ins[0] = s.ins[1] = (uint8_t)k;
            for (id = 0; id < PID_COUNT; id++) {
                const param_def_t *d = params_def(&s, id);
                /* (int32_t locals: a def's range is a byte since 0.3.4, as test_params.c says) */
                int32_t lo = d ? d->min : 0, hi = d ? d->max : 0;
                if (d && (lo < PARAM_VMIN || hi > PARAM_VMAX || d->def < d->min || d->def > d->max))
                    ok = 0;
            }
        }
    CHECK(ok && PARAM_VMIN == -4096 && PARAM_VMAX == 4095);
    CHECK(LOCK_LANE(LOCK_MAKE(GROOVE_LANES - 1u, 63, 127, PARAM_VMIN)) == GROOVE_LANES - 1u);
    CHECK(lock_value(LOCK_MAKE(33, 63, 127, PARAM_VMIN)) == PARAM_VMIN && lock_value(LOCK_MAKE(0, 0, 0, PARAM_VMAX))
                                                                           == PARAM_VMAX);
}

/* a SIZE 22 kit in slot 2 (its section B is slot 1's lanes, the kit lanes on round): a track-level value locked on its
 * sound lanes reaches the fader from the first of its sounds in their order (section A's first, lane 23, before
 * section B's, lane 12), as project_track_lane orders them (core/mix.c kit_locked walks the lanes without it) */
static float kit22_peak(int32_t vol_a, int32_t vol_b)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t a, b, i;
    fx_reset();
    F_prj.trk[0].kit = 1;             /* (the default KIT, moved to slot 2) */
    CHECK(core_set_kit_size(&F_core, 0, 22) == 0 && project_lanes(&F_prj, 0) == 22u);
    a = project_track_lane(&F_prj, 0, 0);
    b = project_track_lane(&F_prj, 0, 11);
    CHECK(a == GROOVE_TRACKS + 11u && b == GROOVE_TRACKS);
    fx_trig(a, 0, 100);
    fx_trig(b, 0, 100);
    CHECK(core_lock_set(&F_core, a, 0, PID_VOL, vol_a) == 0 && core_lock_set(&F_core, b, 0, PID_VOL, vol_b) == 0);
    fx_play();
    mix_meter_reset(&F_core.mix);
    for (i = 0; i < 8u; i++)
        core_render(&F_core, l, r, GROOVE_BLOCK);
    return F_core.mix.trk_peak[0];
}

static void kit22_locks(void)
{
    CHECK(kit22_peak(0, 127) == 0.0f);   /* section A's lock first: VOL 0 */
    CHECK(kit22_peak(127, 0) > 0.01f);
}

void test_tracks12(void)
{
    lock_range();
    new_tracks();
    mutes12();
    patterns64();
    kit22();
    kit22_locks();
}
