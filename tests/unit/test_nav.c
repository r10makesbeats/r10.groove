/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "engines/kit.h"
#include "engines/strings.h"
#include "voice/chain.h"
#include "plat.h"

static nav_t N;
static const uint8_t W[16] = PLAT_WHITE_KEYS, BK[11] = PLAT_BLACK_KEYS;
static uint32_t ms;

static void tapk(uint32_t key)
{
    nav_key(&N, key, 1, 100, ms += 50);
    nav_key(&N, key, 0, 0, ms += 50);
}
static void press(uint32_t b) { nav_buttons(&N, N.btn | 1u << b); }
static void release(uint32_t b) { nav_buttons(&N, N.btn & ~(1u << b)); }
static void tapb(uint32_t b)
{
    press(b);
    release(b);
}

static uint32_t kit_trigs(const pattern_t *p, uint32_t slot)   /* the trigs on a kit's 11 lanes */
{
    uint32_t snd, st, k = 0;
    for (snd = 0; snd < GROOVE_KIT_SOUNDS; snd++)
        for (st = 0; st < GROOVE_MAX_STEPS; st++)
            k += (p->kit[slot][snd][st].flags & SF_TRIG) != 0u;
    return k;
}

static uint32_t lane_trigs(uint32_t lane)   /* the trigs on a lane of the playing pattern, within its track's LEN */
{
    uint32_t st, k = 0;
    for (st = 0; st < core_pat(&F_core)->trk[N.track].len; st++)
        k += (pattern_step_c(core_pat(&F_core), lane, st)->flags & SF_TRIG) != 0u;
    return k;
}

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* the punch-in layer: the latch (FX held over 2 s), a tap to leave, OCT+ / OCT- the page, K1-K4 the values of the
 * one held or touched last (into the project, live), the cells and LEDs */
static void hold_fx(uint32_t for_ms)
{
    nav_time(&N, ms += 10);
    press(B_FX);
    nav_time(&N, ms += for_ms);
    nav_frame(&N);
    release(B_FX);
}
/* browse, then confirm: the ENGINE (GLO's K3, SEL + PRESETS, a KIT's ENGINE... entry) and an insert's TYPE (the
 * track's, the master's): a turn moves the cursor only; SEL, the page's button or a white key confirms; another knob,
 * another button or 8 s untouched cancels */
static void test_nav_browse(void)
{
    nav_cell_t c[4];
    nav_pick_t pk;
    uint32_t was;
    fx_reset();
    nav_init(&N, &F_core);
    N.stepmode = 0;
    nav_time(&N, ms += 10);
    /* SEL + PRESETS on track 2 (BASS): the ENGINE list, the cursor on SUB; SEL let go: it stays open */
    nav_turn(&N, EN_ALGO, 1);
    press(B_SEL);
    nav_turn(&N, EN_PRESET, 1);
    nav_pick(&N, &pk);
    CHECK(N.br == NB_ENGINE && pk.n && streq(pk.item[pk.sel], "SUB") && streq(pk.title, "ENGINE"));
    CHECK(F_prj.trk[1].engine == ENG_BASS && !N.msg_new);   /* (no NO PRESETS any more) */
    release(B_SEL);
    nav_turn(&N, EN_PRESET, 1);       /* (its knob moves it on, SEL up: no pattern pick): ACID (0.5.6), then the KEYS
                                       * group's first */
    nav_pick(&N, &pk);
    CHECK(N.br == NB_ENGINE && streq(pk.item[pk.sel], "ACID"));
    nav_turn(&N, EN_PRESET, 1);
    nav_pick(&N, &pk);
    CHECK(N.br == NB_ENGINE && streq(pk.item[pk.sel], "PIANO"));
    nav_turn(&N, EN_PRESET, 2);
    CHECK(N.br == NB_ENGINE && F_core.pat_cur == 0u && F_prj.trk[1].engine == ENG_BASS);
    was = N.bank[PAGE_SOUND];
    tapb(B_SEL);                      /* SEL confirms: ORGAN (its press steps no bank) */
    CHECK(!N.br && F_prj.trk[1].engine == ENG_ORGAN && N.bank[PAGE_SOUND] == was && streq(N.msg[1], "ORGAN"));
    /* cancel: another knob (it turns), another button (it does its own), 4 s untouched */
    press(B_SEL);
    nav_turn(&N, EN_PRESET, -1);
    release(B_SEL);
    nav_turn(&N, EN_SELECT, 1);
    CHECK(!N.br && F_prj.trk[1].engine == ENG_ORGAN && N.bank[PAGE_SOUND] == was + 1u);
    press(B_SEL);
    nav_turn(&N, EN_PRESET, -1);
    release(B_SEL);
    tapb(B_ENV);
    CHECK(!N.br && F_prj.trk[1].engine == ENG_ORGAN && N.page == PAGE_ENV);
    press(B_SEL);
    nav_turn(&N, EN_PRESET, -1);
    release(B_SEL);
    nav_time(&N, ms += NAV_BROWSE_MS - 100u);
    nav_frame(&N);
    nav_pick(&N, &pk);
    CHECK(N.br == NB_ENGINE && pk.n && streq(pk.item[pk.sel], "KEYS"));   /* (past the 1.5 s of a live list) */
    nav_time(&N, ms += 200);
    nav_frame(&N);
    nav_pick(&N, &pk);
    CHECK(!N.br && !pk.n && F_prj.trk[1].engine == ENG_ORGAN);
    /* the KIT track: SEL + PRESETS browses the kits; back past the first: ENGINE..., the list at KIT */
    nav_turn(&N, EN_ALGO, -1);
    press(B_SEL);
    nav_turn(&N, EN_PRESET, 1);
    CHECK(N.preset_idx[0] == 0u && !N.br);
    nav_turn(&N, EN_PRESET, -1);      /* (before the first kit: EDITED, the kit the browse began with; then the list) */
    CHECK(!N.br && N.kit_edit && N.preset_idx[0] == 0xFFu);
    nav_turn(&N, EN_PRESET, -1);
    nav_pick(&N, &pk);
    CHECK(N.br == NB_ENGINE && streq(pk.item[pk.sel], "KIT"));
    nav_turn(&N, EN_PRESET, 1);       /* BASS under the cursor */
    release(B_SEL);
    CHECK(F_prj.trk[0].engine == ENG_KIT);
    tapk(W[0]);                       /* (play mode: a white key confirms, no note) */
    CHECK(!N.br && F_prj.trk[0].engine == ENG_BASS && !N.keys);
    /* an insert's TYPE on the FX page (track 2): CRUSH under the cursor; FX confirms (no punch-in layer, no bank) */
    nav_turn(&N, EN_ALGO, 1);
    N.page = PAGE_FX, N.bank[PAGE_FX] = 0;
    was = (uint32_t)project_base(&F_prj, 1, 0, PID_INS1);
    nav_turn(&N, EN_K1, (int32_t)nav_fx_order(FX_CRUSH) - (int32_t)nav_fx_order(was));
    nav_pick(&N, &pk);
    CHECK(N.br == NB_TYPE && streq(pk.item[pk.sel], "CRUSH") && project_base(&F_prj, 1, 0, PID_INS1) == (int)was);
    press(B_FX);
    CHECK(!N.fx_held && !nav_pin_layer(&N) && project_base(&F_prj, 1, 0, PID_INS1) == FX_CRUSH);
    nav_time(&N, ms += 2500);         /* (held long: still no latch, its release does nothing) */
    nav_frame(&N);
    release(B_FX);
    CHECK(!N.fx_latched && N.page == PAGE_FX && N.bank[PAGE_FX] == 0u);
    /* the master's TYPE (GLO's M INS 1): GLO confirms */
    N.page = PAGE_GLO, N.bank[PAGE_GLO] = NAV_GLO_MASTER0;
    was = (uint32_t)F_prj.fx.mins[0][0];
    nav_turn(&N, EN_K1, 1);
    CHECK(N.br == NB_TYPE && (uint32_t)F_prj.fx.mins[0][0] == was);
    tapb(B_GLO);
    CHECK(!N.br && (uint32_t)F_prj.fx.mins[0][0] == nav_fx_at(nav_fx_order(was) + 1u)
          && N.bank[PAGE_GLO] == NAV_GLO_MASTER0);
    nav_turn(&N, EN_K1, -1);          /* (back as it was) */
    tapb(B_GLO);
    CHECK((uint32_t)F_prj.fx.mins[0][0] == was);
    /* The stored IDs and SAMPLER's place stay put. CODEC completes LO-FI, all three controls on the TYPE bank. */
    CHECK(FX_RING == 16 && FX_CODEC == 17 && nav_fx_at(16) == FX_SAMPLER && nav_fx_at(17) == FX_CODEC);
    nav_turn(&N, EN_K1, 17 - (int32_t)nav_fx_order(was));
    nav_pick(&N, &pk);
    CHECK(N.br == NB_TYPE && pk.sel >= 3u && streq(pk.group[pk.sel - 3u], "LO-FI") && streq(pk.item[pk.sel], "CODEC"));
    tapb(B_GLO);
    nav_cells(&N, c);
    CHECK(!N.br && F_prj.fx.mins[0][0] == FX_CODEC && streq(c[0].value, "CODEC"));
    CHECK(streq(c[1].label, "AMOUNT") && streq(c[1].value, "60%"));
    CHECK(streq(c[2].label, "GLITCH") && streq(c[2].value, "0%"));
    CHECK(streq(c[3].label, "MIX") && streq(c[3].value, "100%"));
    nav_turn(&N, EN_K2, 20);
    nav_turn(&N, EN_K3, 35);
    nav_turn(&N, EN_K4, -40);
    CHECK(F_prj.fx.mins[0][1 + CX_AMOUNT] == 80 && F_prj.fx.mins[0][1 + CX_GLITCH] == 35
          && F_prj.fx.mins[0][1 + CX_MIX] == 60);
}

/* the edit-time CPU warning (0.2.4, core_cpu_high): an insert TYPE under the cursor that would put a core's fixed cost
 * over CORE_FIXED_HIGH_PM shows CPU HIGH in the warning colour; it still confirms, and says so; a light one does not.
 * (The governor's ratio is set so the line falls between the project as it is and the dear choice) */
static void test_nav_cpu_high(void)
{
    nav_pick_t pk;
    uint32_t b[2], h[2];
    float r;
    fx_reset();
    nav_init(&N, &F_core);
    N.stepmode = 0;
    nav_time(&N, ms += 10);
    nav_turn(&N, EN_ALGO, 1);         /* track 2 */
    N.page = PAGE_FX, N.bank[PAGE_FX] = 0;
    core_fixed_pm(&F_core, CORE_NONE, 0, 0, b);
    core_fixed_pm(&F_core, 1, 0, FX_PHASER, h);
    CHECK(h[0] > b[0] + 30u && h[1] == 0u);   /* (one core here: no second core's hooks) */
    r = 2.0f * (float)CORE_FIXED_HIGH_PM / (float)(b[0] + h[0]);
    F_core.gov.ratio[0] = r;
    CHECK(!core_cpu_high(&F_core, CORE_NONE, 0, 0) && core_cpu_high(&F_core, 1, 0, FX_PHASER));
    CHECK(!core_cpu_high(&F_core, 1, 0, FX_GATE));
    nav_turn(&N, EN_K1, (int32_t)nav_fx_order(FX_GATE) - (int32_t)nav_fx_order(0u));
    nav_pick(&N, &pk);
    CHECK(N.br == NB_TYPE && !N.br_hot && !pk.warn && streq(pk.hint, "HEAR  SEL=OK") && F_core.mix.audition);
    nav_turn(&N, EN_K1, (int32_t)nav_fx_order(FX_PHASER) - (int32_t)nav_fx_order(FX_GATE));
    nav_pick(&N, &pk);
    CHECK(N.br == NB_TYPE && N.br_hot && !F_core.mix.audition && pk.warn && streq(pk.hint, "CPU HIGH") && streq(pk.item[pk.sel], "PHASER"));
    tapb(B_FX);                       /* still allowed: it confirms, and the message says CPU HIGH */
    CHECK(!N.br && project_base(&F_prj, 1, 0, PID_INS1) == FX_PHASER && streq(N.msg[0], "CPU HIGH")
          && streq(N.msg[1], "PHASER") && core_cpu_high(&F_core, CORE_NONE, 0, 0));
    F_core.gov.ratio[0] = 1.0f;
}

static void test_nav_punch(void)
{
    nav_cell_t c[4];
    nav_leds_t l;
    nav_pick_t pk;
    uint32_t id;
    N.stepmode = 0;
    N.mode = NM_NONE;
    /* 1.9 s: not latched (a press with nothing done: the FX page); 2.1 s: latched */
    N.page = PAGE_SOUND;
    hold_fx(1900u);
    CHECK(!N.fx_latched && !nav_pin_layer(&N) && N.page == PAGE_FX);
    N.page = PAGE_SOUND;              /* (the FX page would light FX itself) */
    hold_fx(2100u);
    CHECK(N.fx_latched && nav_pin_layer(&N) && !N.fx_held);
    nav_leds(&N, &l);
    CHECK((l.mid_btn >> B_FX & 1u) && !(l.btn >> B_FX & 1u) && !(l.dim_btn >> B_FX & 1u));
    CHECK(l.btn >> B_OCTUP & 1u);     /* page 2 is up there */
    /* latched: the keys play while held (hold-to-play), FX up */
    nav_key(&N, W[0], 1, 100, ms += 10);
    CHECK(F_core.mix.key_on == 1u << FXP_STUTTER && N.pin_sel == FXP_STUTTER);
    nav_key(&N, W[0], 0, 0, ms += 10);
    CHECK(F_core.mix.key_on == 0u);
    /* the knobs: the one touched last (STUTTER): RATE one step on (1/8 -> 1/8T), a picklist (7 choices) */
    nav_turn(&N, EN_K1, 1);
    CHECK(F_prj.pin[FXP_STUTTER][0] == 3u && F_core.mix.pin.v[FXP_STUTTER][0] == 3);
    nav_pick(&N, &pk);
    CHECK(pk.n > 0u && streq(pk.title, "RATE") && streq(pk.item[pk.sel], "1/8T"));
    nav_turn(&N, EN_K3, 5);           /* PITCH +5 */
    CHECK(core_pin_raw(&F_core, FXP_STUTTER, 2) == 5 && F_prj.pin[FXP_STUTTER][2] == 17u);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "RATE") && streq(c[0].value, "1/8T") && streq(c[2].label, "PITCH")
          && streq(c[2].value, "+5") && streq(c[3].label, "MIX") && c[3].used);
    /* OCT+: page 2; white 1 is SCRATCH; its knobs; the latch keeps the page */
    tapb(B_OCTUP);
    CHECK(N.pin_page == 1u && N.fx_latched);
    nav_leds(&N, &l);
    CHECK((l.btn >> B_OCTDN & 1u) && !(l.btn >> B_OCTUP & 1u));
    nav_key(&N, W[3], 1, 100, ms += 10);   /* white 4 on page 2: DUB THROW */
    id = FXP_THROW;
    CHECK(F_core.mix.key_on == 1u << id && N.pin_sel == id);
    nav_turn(&N, EN_K2, -30);         /* FDBK 80 -> 50, while it is held */
    CHECK(core_pin_raw(&F_core, id, 1) == 50 && F_core.mix.pin.v[id][1] == 50);
    tapb(B_OCTDN);                    /* a page flip while held: its key still lets the right one go */
    CHECK(N.pin_page == 0u);
    nav_key(&N, W[3], 0, 0, ms += 10);
    CHECK(F_core.mix.key_on == 0u);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "SEND") && streq(c[1].value, "50%"));
    /* KILL LOW has 3 values: K4 shows nothing and turns nothing */
    tapb(B_OCTUP);
    nav_key(&N, W[7], 1, 100, ms += 10);
    nav_key(&N, W[7], 0, 0, ms += 10);
    CHECK(N.pin_sel == FXP_KILLLO);
    nav_cells(&N, c);
    CHECK(!c[3].used && c[0].used && streq(c[0].label, "FREQ"));
    nav_turn(&N, EN_K4, 3);
    CHECK(F_prj.pin[FXP_KILLLO][3] == 0u);
    /* the empty slot (0.3.8: LP FILTER's third and LOFI RADIO's second value were DRIVE). 0.3.11: the knobs are
     * closed up over it (CUTOFF RESO MIX on K1-K3, BAND NOISE MIX), the UI's map only: MIX is still the stored slot 4
     * and NOISE slot 3, and the empty slot's byte is never touched (an older project's stays as stored), nor heard */
    tapb(B_OCTDN);
    F_prj.pin[FXP_SWEEPLP][2] = 80u, F_prj.pin[FXP_RADIO][1] = 40u;   /* (as an older project holds them) */
    nav_key(&N, W[2], 1, 100, ms += 10);
    CHECK(N.pin_sel == FXP_SWEEPLP && F_core.mix.pin.v[FXP_SWEEPLP][2] == 0);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "CUTOFF") && streq(c[1].label, "RESO") && streq(c[2].label, "MIX") && c[2].used
          && !c[3].used && !c[3].label[0] && !c[3].value[0]);
    nav_turn(&N, EN_K4, 9);           /* (the blank place: nothing) */
    CHECK(F_prj.pin[FXP_SWEEPLP][2] == 80u && F_prj.pin[FXP_SWEEPLP][3] == 100u);
    nav_turn(&N, EN_K3, -25);         /* K3 is MIX */
    CHECK(F_prj.pin[FXP_SWEEPLP][3] == 75u && F_core.mix.pin.v[FXP_SWEEPLP][3] == 75
          && F_prj.pin[FXP_SWEEPLP][2] == 80u && F_core.mix.pin.v[FXP_SWEEPLP][2] == 0);
    nav_key(&N, W[2], 0, 0, ms += 10);
    nav_key(&N, W[10], 1, 100, ms += 10);
    nav_key(&N, W[10], 0, 0, ms += 10);
    CHECK(N.pin_sel == FXP_RADIO);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "BAND") && streq(c[1].label, "NOISE") && streq(c[2].label, "MIX") && !c[3].used);
    {
        uint8_t noise = F_prj.pin[FXP_RADIO][2];
        nav_turn(&N, EN_K2, 4);       /* K2 is NOISE */
        CHECK(F_prj.pin[FXP_RADIO][2] == noise + 4u);
        nav_turn(&N, EN_K2, -4);
    }
    CHECK(F_prj.pin[FXP_RADIO][1] == 40u && F_core.mix.pin.v[FXP_RADIO][1] == 0);
    core_pin_value(&F_core, FXP_RADIO, 1, 90);         /* (the core's call too: nothing) */
    CHECK(F_prj.pin[FXP_RADIO][1] == 40u);
    F_prj.pin[FXP_SWEEPLP][2] = F_prj.pin[FXP_RADIO][1] = 0u;
    F_prj.pin[FXP_SWEEPLP][3] = 100u;
    tapb(B_OCTUP);
    /* a tap of FX leaves the latch (and opens nothing) */
    N.page = PAGE_SOUND;
    hold_fx(150u);
    CHECK(!N.fx_latched && !nav_pin_layer(&N) && N.page == PAGE_SOUND);
    nav_leds(&N, &l);
    CHECK(!(l.mid_btn >> B_FX & 1u));
    /* latched again, then a long hold (over 2 s) keeps it latched; FX + ALGORITHM still the target */
    hold_fx(2500u);
    CHECK(N.fx_latched);
    hold_fx(2500u);
    CHECK(N.fx_latched);
    nav_turn(&N, EN_ALGO, 2);
    CHECK(F_prj.fx.pin_target == 2u);
    nav_turn(&N, EN_ALGO, -2);
    hold_fx(100u);
    CHECK(!N.fx_latched);
    project_pin_defaults(&F_prj);
}

/* the MIXER (0.3.11): a tap of HOME opens it from anywhere and a second one goes back; a hold, HOME with a key, a
 * knob or another button, and the press that closes the picker do not. SELECT its row; K1-K4 the row's value of the
 * selected track's four; a held step + the selected track's knob is a p-lock, the other three refuse; SAVE + turn
 * clears it; REC lit while playing, each knob writes on its own track; a track out over MIDI has no strip */
static void tap_home(uint32_t for_ms)
{
    nav_time(&N, ms += 10);
    press(B_HOME);
    nav_time(&N, ms += for_ms);
    release(B_HOME);
}

static void test_nav_mixer(void)
{
    nav_cell_t c[4];
    nav_leds_t l;
    pattern_t *p;
    fx_reset();
    nav_init(&N, &F_core);
    p = fx_pat();
    N.page = PAGE_LFO, N.bank[PAGE_LFO] = 3;
    tap_home(100u);
    CHECK(N.page == PAGE_MIX && nav_banks(&N) == NAV_MIX_ROWS && streq(nav_page_name(&N), "MIXER"));
    nav_leds(&N, &l);
    CHECK((l.btn >> B_HOME & 1u) && !(l.btn >> B_LFO & 1u));
    tap_home(NAV_HOME_TAP_MS);        /* again: back where it was opened from, the bank kept */
    CHECK(N.page == PAGE_LFO && N.bank[PAGE_LFO] == 3u);
    /* not a tap: a hold; HOME with a key, a knob, another button; the press that closes the picker */
    tap_home(NAV_HOME_TAP_MS + 1u);
    CHECK(N.page == PAGE_LFO);
    nav_time(&N, ms += 10);
    press(B_HOME);
    CHECK(nav_home(&N) && !nav_home_shown(&N));   /* (the layer is the keys' at once, on the screen after a moment) */
    nav_time(&N, ms += NAV_HOME_SHOW_MS);
    CHECK(nav_home_shown(&N));
    release(B_HOME);
    CHECK(N.page == PAGE_MIX);        /* (200 ms: still a tap) */
    tap_home(50u);
    nav_time(&N, ms += 10);
    press(B_HOME);
    tapk(W[13]);                      /* (white 14: nothing of HOME's, a key all the same) */
    CHECK(nav_home_shown(&N));
    release(B_HOME);
    press(B_HOME);
    nav_turn(&N, EN_K1, 1);           /* HOME's K1: the tempo */
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "BPM") && F_prj.bpm == 121u);
    release(B_HOME);
    press(B_HOME);
    tapb(B_OCTDN);
    release(B_HOME);
    press(B_SAVE);                    /* (SAVE first, then HOME: the picker's chord) */
    press(B_HOME);
    release(B_SAVE);
    release(B_HOME);
    CHECK(N.page == PAGE_LFO && N.mode == NM_PROJECT);
    tap_home(50u);                    /* it closes the picker: no MIXER */
    CHECK(N.page == PAGE_LFO && N.mode == NM_NONE);
    F_prj.bpm = 120;
    /* a page button leaves it (the page's bank as it was); the MIXER keeps its row */
    tap_home(50u);
    nav_turn(&N, EN_SELECT, 1);
    tapb(B_ENV);
    CHECK(N.page == PAGE_ENV && N.bank[PAGE_ENV] == 0u);
    tap_home(50u);
    CHECK(N.page == PAGE_MIX && N.bank[PAGE_MIX] == NAV_MIX_PAN);
    nav_turn(&N, EN_SELECT, -3);
    /* LEVEL: the four tracks 1-4 by number and engine; K2 is track 2's */
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "1 KIT") && streq(c[1].label, "2 BAS") && streq(c[1].value, "100") && c[1].used
          && c[1].unit > 0);
    nav_turn(&N, EN_K2, -10);
    CHECK(project_base(&F_prj, 1, 0, PID_VOL) == 90 && project_base(&F_prj, 0, 0, PID_VOL) == 100 && N.dirty);
    /* ALGORITHM moves the four with the selected track: 5-8; track 8 (MIDI) has no strip, its knob does nothing */
    nav_turn(&N, EN_ALGO, 5);
    nav_cells(&N, c);
    CHECK(N.track == 5u && c[0].label[0] == '5' && c[3].label[0] == '8' && streq(c[3].value, "MIDI") && !c[3].used);
    CHECK(nav_mix_track(&N, 2) == 6u && nav_track_midi(&N, 7) && !nav_track_midi(&N, 6));
    N.msg_new = 0;
    nav_turn(&N, EN_K4, 9);
    CHECK(project_base(&F_prj, 7, 0, PID_VOL) == 100 && N.msg_new && streq(N.msg[0], "MIDI TRACK"));
    /* the rows: PAN, DLY SEND, REV SEND */
    nav_turn(&N, EN_SELECT, 1);
    nav_turn(&N, EN_K1, -20);
    CHECK(project_base(&F_prj, 4, 0, PID_PAN) == -20);
    nav_turn(&N, EN_SELECT, 1);
    nav_turn(&N, EN_K2, 30);
    nav_turn(&N, EN_SELECT, 5);       /* (the last row) */
    nav_turn(&N, EN_K3, 40);
    CHECK(N.bank[PAGE_MIX] == NAV_MIX_REV && project_base(&F_prj, 5, 0, PID_SEND_A) == 30
          && project_base(&F_prj, 6, 0, PID_SEND_B) == 40 && project_base(&F_prj, 6, 0, PID_SEND_A) == 0);
    /* a held step + the selected track's knob: a p-lock, shown in its cell; another track's knob refuses (the steps
     * on the keys are not its), and the step let go toggles nothing */
    nav_turn(&N, EN_ALGO, -4);        /* track 2 */
    N.msg_new = 0;
    nav_key(&N, W[2], 1, 100, ms += 50);
    nav_turn(&N, EN_K2, 20);
    nav_cells(&N, c);
    CHECK(c[1].locked && streq(c[1].value, "20") && !c[0].locked);
    CHECK(lock_value(p->lock[pattern_lock_find(p, 1, 2, PID_SEND_B)]) == 20 && project_base(&F_prj, 1, 0, PID_SEND_B) == 0);
    nav_turn(&N, EN_K1, 20);
    CHECK(streq(N.msg[0], "LOCK") && streq(N.msg[1], "TRACK 2 ONLY") && project_base(&F_prj, 0, 0, PID_SEND_B) == 0
          && pattern_lock_count(p, GROOVE_TRACKS, -1) == 0u);
    /* SAVE + the other knob: nothing, and no save on its release; SAVE + its own knob: the lock goes */
    press(B_SAVE);
    nav_turn(&N, EN_K3, 1);
    CHECK(pattern_lock_find(p, 1, 2, PID_SEND_B) >= 0);
    nav_turn(&N, EN_K2, 1);
    release(B_SAVE);
    nav_key(&N, W[2], 0, 0, ms += 50);
    CHECK(pattern_lock_find(p, 1, 2, PID_SEND_B) < 0 && !N.want_save && (p->mel[1][2].flags & SF_TRIG));
    /* REC lit while playing: each knob writes on its own track's step playing (a trig there) */
    fx_trig(0 + GROOVE_TRACKS, 0, 100);
    fx_trig(2, 0, 100);
    tapb(B_PLAY);
    tapb(B_REC);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
    CHECK(F_core.seq.tp.playing && N.rec && N.track == 1u);
    nav_turn(&N, EN_K3, 25);
    nav_turn(&N, EN_K1, 15);
    CHECK(lock_value(p->lock[pattern_lock_find(p, 2, 0, PID_SEND_B)]) == 25 && N.track == 1u
          && lock_value(p->lock[pattern_lock_find(p, GROOVE_TRACKS, 0, PID_SEND_B)]) == 15);
    tapb(B_REC);
    tapb(B_PLAY);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
}

/* REC and the keys (0.3.11): arming REC from step entry turns the keys into play keys (what REC records is what the
 * hands play) and REC off puts step entry back, unless SEQ was pressed meanwhile; a key held over the change ends.
 * REC lit while playing, a parameter's knob: locks on the steps with a trig the turn passes, never a new trig (a lock
 * is only read with its step's trig), one sweep a turn, said once, the knob strip's value in glow meanwhile */
static void test_nav_rec(void)
{
    nav_cell_t c[4];
    nav_leds_t l;
    pattern_t *p;
    uint32_t i, cut = PID_FILTER + CH_CUTOFF;
    int32_t base;
    fx_reset();
    nav_init(&N, &F_core);
    p = fx_pat();
    nav_time(&N, ms += 10);
    nav_turn(&N, EN_ALGO, 2);         /* track 3 (KEYS) */
    CHECK(N.stepmode);
    tapb(B_REC);
    nav_leds(&N, &l);
    CHECK(N.rec && !N.stepmode && N.rec_flip && streq(N.msg[0], "REC ON") && streq(N.msg[1], "PLAY KEYS"));
    CHECK(!(l.btn >> B_SEQ & 1u) && (l.btn >> B_REC & 1u));
    nav_key(&N, 7, 1, 90, ms += 10);  /* a note held .. */
    CHECK(N.live_keys >> 7 & 1u);
    tapb(B_REC);                      /* .. over REC off: step entry again, the note ended, its key's up nothing */
    CHECK(!N.rec && N.stepmode && !N.rec_flip && !N.live_keys && streq(N.msg[0], "REC OFF")
          && streq(N.msg[1], "STEP ENTRY"));
    nav_key(&N, 7, 0, 0, ms += 10);
    for (i = 0; i < 16u; i++)
        CHECK(!(p->mel[2][i].flags & SF_TRIG));
    tapb(B_SEQ);                      /* from play keys: they stay, armed and off */
    tapb(B_REC);
    CHECK(N.rec && !N.stepmode && !N.rec_flip);
    tapb(B_REC);
    CHECK(!N.rec && !N.stepmode && !N.msg[1][0]);
    tapb(B_SEQ);
    tapb(B_REC);                      /* armed from step entry, then SEQ: the player's choice, REC off leaves it */
    tapb(B_SEQ);
    CHECK(N.rec && N.stepmode && !N.rec_flip);
    tapb(B_REC);
    CHECK(!N.rec && N.stepmode);
    tapb(B_REC);
    tapb(B_SEQ);
    tapb(B_SEQ);                      /* (and to play keys again by SEQ: they stay play keys) */
    tapb(B_REC);
    CHECK(!N.rec && !N.stepmode);
    tapb(B_SEQ);
    /* REC lit, playing, ENV's CUTOFF turned on a lane with no trig: nothing to lock, nothing written, and it says so */
    N.page = PAGE_ENV, N.bank[PAGE_ENV] = 0;
    base = project_base(&F_prj, 2, 0, cut);
    tapb(B_PLAY);
    tapb(B_REC);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
    CHECK(F_core.seq.tp.playing && N.rec && core_rec_step(&F_core, 2) == 0);
    nav_time(&N, ms += 1000);
    nav_turn(&N, EN_K1, -5);
    CHECK(p->nlock == 0 && !(p->mel[2][0].flags & SF_TRIG) && streq(N.msg[0], "NO NOTES")
          && project_base(&F_prj, 2, 0, cut) == base);
    /* a trig on step 2 only. The turn begins on step 1 (no trig): REC LOCK and the name, the value in glow on the
     * strip, nothing written yet and no trig made .. */
    fx_trig(2, 1, 100);
    nav_time(&N, ms += 1000);
    nav_turn(&N, EN_K1, -5);
    nav_cells(&N, c);
    CHECK(streq(N.msg[0], "REC LOCK") && streq(N.msg[1], "CUTOFF") && c[0].locked && p->nlock == 0
          && !(p->mel[2][0].flags & SF_TRIG));
    /* .. and goes on as step 2 plays: the lock there is the sweep's value (10 under the base), said once */
    for (i = 0; i < 22u; i++)
        seq_block_view(&F_core.seq, 256, &F_core.ev);
    CHECK(core_rec_step(&F_core, 2) == 1);
    N.msg_new = 0;
    nav_time(&N, ms += 100);
    nav_turn(&N, EN_K1, -5);
    CHECK(p->nlock == 1 && lock_value(p->lock[pattern_lock_find(p, 2, 1, cut)]) == base - 10 && !N.msg_new
          && !(p->mel[2][0].flags & SF_TRIG) && project_base(&F_prj, 2, 0, cut) == base);
    nav_time(&N, ms += NAV_RECLOCK_MS + 10u);   /* the turn over: the strip shows the base again */
    nav_cells(&N, c);
    CHECK(!c[0].locked);
    nav_turn(&N, EN_K1, 3);           /* a new turn starts from the step's own lock, and says itself again */
    CHECK(lock_value(p->lock[pattern_lock_find(p, 2, 1, cut)]) == base - 7 && N.msg_new && streq(N.msg[0], "REC LOCK"));
    tapb(B_REC);
    tapb(B_PLAY);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
}

/* a kit sound's MODEL (0.3.11: the KIT bank's K1): a list like the ENGINE's and an insert's TYPE, chosen by ear. The
 * model under the cursor is the one that plays while the list is open (its own 8 values, the sound's mix kept); SEL
 * or a white key confirms it; another knob, another sound's black key or the time-out put back the old model and its
 * 8 values exactly as they were; a held step: NO LOCK */
static void test_nav_model(void)
{
    nav_pick_t pk;
    int32_t was, tune;
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    N.page = PAGE_SOUND, N.bank[PAGE_SOUND] = NAV_KIT_BANKS - 1u;
    tapk(BK[1]);                      /* the snare, its LEVEL and its first knob moved */
    project_set_base(&F_prj, 0, 1, KP_LEVEL, 50);
    tune = KIT_TABLES[DRUM_SNARE][0].def + 9;
    project_set_base(&F_prj, 0, 1, PID_DRUM, tune);
    was = project_base(&F_prj, 0, 1, KP_MODEL);
    CHECK(was == DRUM_SNARE && nav_slot(&N, 0).id == KP_MODEL);
    nav_turn(&N, EN_K1, 3);           /* the list: its cursor's model plays, with its own 8 values */
    nav_pick(&N, &pk);
    CHECK(N.br == NB_MODEL && pk.n && streq(pk.title, "MODEL") && streq(pk.item[pk.sel], DRUM_NAMES[was + 3])
          && streq(pk.hint, "SEL/KEY = OK"));
    CHECK(project_base(&F_prj, 0, 1, KP_MODEL) == was + 3
          && project_base(&F_prj, 0, 1, PID_DRUM) == KIT_TABLES[was + 3][0].def
          && project_base(&F_prj, 0, 1, KP_LEVEL) == 50);
    nav_turn(&N, EN_K1, -3);          /* the cursor back on the old one: as it was, its knob where it stood */
    CHECK(N.br == NB_MODEL && project_base(&F_prj, 0, 1, KP_MODEL) == was && project_base(&F_prj, 0, 1, PID_DRUM) == tune);
    nav_turn(&N, EN_K1, 2);
    nav_turn(&N, EN_K2, 1);           /* another knob: cancelled (the old model and its 8 values), and it turns */
    CHECK(!N.br && project_base(&F_prj, 0, 1, KP_MODEL) == was && project_base(&F_prj, 0, 1, PID_DRUM) == tune
          && F_prj.trk[0].p[PID_PITCH] == 1);
    nav_turn(&N, EN_K1, 2);
    tapk(BK[1]);                      /* its own black key: heard as the cursor has it, the list stays */
    CHECK(N.br == NB_MODEL && project_base(&F_prj, 0, 1, KP_MODEL) == was + 2);
    tapk(BK[3]);                      /* another sound's: the list was the snare's, gone, the snare as it was */
    CHECK(!N.br && N.sound[0] == 3u && project_base(&F_prj, 0, 1, KP_MODEL) == was
          && project_base(&F_prj, 0, 1, PID_DRUM) == tune);
    tapk(BK[1]);
    nav_turn(&N, EN_K1, 3);
    tapb(B_SEL);                      /* SEL confirms (its press steps no bank): it stays as heard */
    CHECK(!N.br && project_base(&F_prj, 0, 1, KP_MODEL) == was + 3 && N.bank[PAGE_SOUND] == NAV_KIT_BANKS - 1u
          && streq(N.msg[0], "MODEL") && streq(N.msg[1], DRUM_NAMES[was + 3]));
    CHECK(project_base(&F_prj, 0, 1, PID_DRUM) == KIT_TABLES[was + 3][0].def
          && project_base(&F_prj, 0, 1, KP_LEVEL) == 50);
    nav_turn(&N, EN_K1, -3);
    tapk(W[5]);                       /* a white key confirms (no trig): the snare again, at its own values */
    CHECK(!N.br && project_base(&F_prj, 0, 1, KP_MODEL) == was && !(fx_pat()->kit[0][1][5].flags & SF_TRIG)
          && project_base(&F_prj, 0, 1, PID_DRUM) == KIT_TABLES[DRUM_SNARE][0].def);
    project_set_base(&F_prj, 0, 1, PID_DRUM, tune);
    nav_turn(&N, EN_K1, 1);           /* untouched: the time-out, the old model and its knob back */
    nav_time(&N, ms += NAV_BROWSE_MS - 100u);
    nav_frame(&N);
    CHECK(N.br == NB_MODEL && project_base(&F_prj, 0, 1, KP_MODEL) == was + 1);
    nav_time(&N, ms += 200);
    nav_frame(&N);
    CHECK(!N.br && project_base(&F_prj, 0, 1, KP_MODEL) == was && project_base(&F_prj, 0, 1, PID_DRUM) == tune);
    nav_key(&N, W[2], 1, 100, ms += 50);   /* a held step: MODEL takes no lock */
    nav_turn(&N, EN_K1, 1);
    nav_key(&N, W[2], 0, 0, ms += 50);
    CHECK(!N.br && streq(N.msg[0], "NO LOCK") && fx_pat()->nlock == 0);
    /* No panel button on a remote stop. Undo the audition before the queued write. */
    nav_turn(&N, EN_K1, 2);
    N.save_wait = 1;
    nav_frame(&N);
    CHECK(N.want_save && !N.br && project_base(&F_prj, 0, 1, KP_MODEL) == was);
    CHECK(project_base(&F_prj, 0, 1, PID_DRUM) == tune);
    /* A sound set handover wins over the old picker's snapshot. */
    nav_turn(&N, EN_K1, 2);
    F_core.set_gen++;
    project_set_base(&F_prj, 0, 1, PID_DRUM, tune - 3);
    N.save_wait = 1;
    nav_frame(&N);
    CHECK(!N.br && project_base(&F_prj, 0, 1, PID_DRUM) == tune - 3);
}

/* 0.3.11's shortcuts and safety: HOME + white 13-16 the pattern's bank, SEL + white 1-12 a track on its SOUND page,
 * the punch-ins' target from MASTER to the selected track, what the messages say (PASTE STEP / PAGE / PATTERN, CLEAR
 * TRACK n, TAP and the tempo, OCTAVE), SAVE while playing (SAVES AT STOP), SAVE held for any turn (no save), the keys
 * under the project list (nothing), SEL + SAVE (SEL's bank step undone) */
static void test_nav_shortcuts(void)
{
    nav_leds_t l;
    pattern_t *p;
    uint32_t i;
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    /* HOME + white 15: bank C, the number kept (A5 -> C5); white 13: A5 again */
    nav_turn(&N, EN_PRESET, 4);
    CHECK(F_core.pat_cur == 4u);
    press(B_HOME);
    tapk(W[14]);
    nav_leds(&N, &l);
    CHECK(F_core.pat_cur == 36u && streq(N.msg[0], "PATTERN C5") && streq(N.msg[1], "EMPTY")   /* (0.3.13: it says so) */
          && (l.keys >> W[14] & 1u) && (l.dim_keys >> W[12] & 1u));
    tapk(W[14]);                      /* (the bank it is in: nothing) */
    tapk(W[12]);
    release(B_HOME);
    CHECK(F_core.pat_cur == 4u && N.page != PAGE_MIX);
    nav_turn(&N, EN_PRESET, -4);
    p = fx_pat();
    /* SEL + white 6: track 6 on its SOUND page; SEL's own bank step undone, no trig, no note, the key's up nothing */
    N.page = PAGE_SOUND, N.bank[PAGE_SOUND] = 1;
    press(B_SEL);
    nav_key(&N, W[5], 1, 100, ms += 10);
    CHECK(N.track == 5u && F_core.sel_track == 5u && N.page == PAGE_SOUND && N.bank[PAGE_SOUND] == 1u
          && streq(N.msg[0], "TRACK 6") && streq(N.msg[1], "STRINGS") && !N.live_keys && !N.held);
    nav_key(&N, W[5], 0, 0, ms += 10);
    nav_key(&N, W[0], 1, 100, ms += 10);   /* (and another while SEL is still down) */
    nav_key(&N, W[0], 0, 0, ms += 10);
    release(B_SEL);
    CHECK(N.track == 0u && N.bank[PAGE_SOUND] == 1u && nav_banks(&N) == NAV_KIT_BANKS);
    for (i = 0; i < 16u; i++)
        CHECK(!(p->mel[5][i].flags & SF_TRIG) && !(p->kit[0][0][i].flags & SF_TRIG));
    /* from the LFO page: SEL + a key lands on SOUND (its bank as it was left) */
    N.page = PAGE_LFO;
    press(B_SEL);
    tapk(W[2]);
    release(B_SEL);
    CHECK(N.track == 2u && N.page == PAGE_SOUND && N.bank[PAGE_SOUND] == 1u);
    /* the punch-ins' target: from MASTER the first click right is the selected track, on from there; left walks down
     * to TRACK 1, then MASTER */
    nav_turn(&N, EN_ALGO, 4);         /* track 7 */
    nav_time(&N, ms += 10);
    press(B_FX);
    nav_turn(&N, EN_ALGO, 1);
    CHECK(F_prj.fx.pin_target == 7u && N.track == 6u && streq(N.msg[1], "TRACK 7"));
    nav_turn(&N, EN_ALGO, 2);
    CHECK(F_prj.fx.pin_target == 9u);
    nav_turn(&N, EN_ALGO, -8);
    CHECK(F_prj.fx.pin_target == 1u);
    nav_turn(&N, EN_ALGO, -1);
    CHECK(F_prj.fx.pin_target == 0u && streq(N.msg[1], "MASTER"));
    nav_turn(&N, EN_ALGO, 3);         /* (three clicks at once: the selected track, then two on) */
    CHECK(F_prj.fx.pin_target == 9u);
    nav_turn(&N, EN_ALGO, -20);
    release(B_FX);
    /* the messages: PASTE says what went in, CLEAR which track, TAP the tempo, OCT the octave */
    nav_turn(&N, EN_ALGO, -6);
    N.page = PAGE_SOUND;
    tapk(W[3]);
    nav_key(&N, W[3], 1, 100, ms += 10);
    press(B_HOME);
    tapk(BK[HK_COPY]);
    release(B_HOME);
    nav_key(&N, W[3], 0, 0, ms += 10);
    press(B_HOME);
    tapk(BK[HK_PASTE]);
    CHECK(streq(N.msg[0], "PASTE") && streq(N.msg[1], "STEP"));
    tapk(BK[HK_COPY]);
    tapk(BK[HK_PASTE]);
    CHECK(streq(N.msg[0], "PASTE") && streq(N.msg[1], "PAGE"));
    tapk(BK[HK_COPY_PAT]);
    tapk(BK[HK_PASTE]);
    CHECK(streq(N.msg[0], "PASTE") && streq(N.msg[1], "PATTERN"));
    tapk(BK[HK_CLEAR]);
    CHECK(streq(N.msg[0], "CLEAR") && streq(N.msg[1], "TRACK 1"));
    nav_key(&N, BK[HK_TAP], 1, 100, ms += 3000);
    nav_key(&N, BK[HK_TAP], 0, 0, ms);
    CHECK(streq(N.msg[0], "TAP") && !N.msg[1][0]);   /* (one tap: no tempo yet) */
    nav_key(&N, BK[HK_TAP], 1, 100, ms += 652);
    nav_key(&N, BK[HK_TAP], 0, 0, ms);
    CHECK(F_prj.bpm == 92u && streq(N.msg[0], "TAP") && streq(N.msg[1], "92"));
    release(B_HOME);
    F_prj.bpm = 120;
    tapb(B_SEQ);
    tapb(B_OCTUP);
    CHECK(N.oct == 1 && streq(N.msg[0], "OCTAVE") && streq(N.msg[1], "+1"));
    tapb(B_OCTDN);
    tapb(B_OCTDN);
    CHECK(N.oct == -1 && streq(N.msg[1], "-1"));
    tapb(B_OCTUP);
    CHECK(N.oct == 0 && streq(N.msg[1], "0"));
    tapb(B_SEQ);
    /* SAVE while playing: SAVES AT STOP (nothing asked of the app yet); SAVE again: not after all; armed again, the
     * stop: the save. Stopped: at once */
    N.want_save = 0;
    F_core.seq.tp.playing = 1;
    tapb(B_SAVE);
    nav_frame(&N);
    CHECK(N.save_wait && !N.want_save && streq(N.msg[0], "SAVES AT STOP"));
    tapb(B_SAVE);
    CHECK(!N.save_wait && !N.want_save && streq(N.msg[0], "SAVE") && streq(N.msg[1], "CANCELLED"));
    tapb(B_SAVE);
    F_core.seq.tp.playing = 0;
    CHECK(N.save_wait && !N.want_save);
    nav_frame(&N);
    CHECK(!N.save_wait && N.want_save);
    N.want_save = 0;
    /* SAVE held for a turn on EDIT (a step value), on ARP, on GLO: the value turns, SAVE's release saves nothing
     * (until 0.3.11 only a parameter's lock clear cancelled the save) */
    N.page = PAGE_EDIT, N.bank[PAGE_EDIT] = 0;
    press(B_SAVE);
    nav_turn(&N, EN_K2, -7);
    release(B_SAVE);
    CHECK(!N.want_save && fx_pat()->kit[0][0][N.sel_step].vel != 0u);
    N.page = PAGE_GLO, N.bank[PAGE_GLO] = NAV_GLO_TEMPO;
    press(B_SAVE);
    nav_turn(&N, EN_K1, 3);
    release(B_SAVE);
    CHECK(!N.want_save && F_prj.bpm == 123u);
    F_prj.bpm = 120;
    tapb(B_SAVE);
    CHECK(N.want_save);
    N.want_save = 0;
    /* the project list: the keys do nothing under it (no trig, no note; a key still takes a question back) */
    N.page = PAGE_SOUND;
    p = fx_pat();
    press(B_HOME);
    tapb(B_SAVE);
    release(B_HOME);
    CHECK(N.mode == NM_PROJECT);
    tapk(W[9]);
    tapk(BK[4]);
    CHECK(N.mode == NM_PROJECT && !(p->kit[0][0][9].flags & SF_TRIG) && N.sound[0] == 0u && !N.keys && !N.aud_keys);
    tapb(B_ENV);
    /* SEL + SAVE (name a kit): SEL's bank step is undone, as a browse does */
    N.page = PAGE_SOUND, N.bank[PAGE_SOUND] = 0;
    press(B_SEL);
    CHECK(N.bank[PAGE_SOUND] == 2u);
    tapb(B_SAVE);
    release(B_SEL);
    CHECK(N.mode == NM_NAME && N.bank[PAGE_SOUND] == 0u);
    tapb(B_ENV);
    N.page = PAGE_SOUND;
}

/* RESET ALL (HOME + black 11): asked once, anything but black 11 takes the question back; then the playing pattern
 * is as one never used and every track's engine, sound, mixer strip, inserts, LFOs, live chord and arp, the kits, the
 * DELAY, REVERB, master chain, the punch-ins' values and target are a new project's. Kept: the other patterns, the
 * chain, the tempo, the scale and its root */
/* 0.3.13. ENV's PITCH ENV bank: a seventh bank on a melodic track that plays inside (its own section: ENV again
 * reaches it), AMOUNT ATTACK DECAY CURVE on ids 93..96, lockable from a held step; a KIT and a track out over MIDI
 * have ENV's six, and the bank on show follows the track. A step key: a tap (under NAV_STEP_TAP_MS) turns its trig
 * on / off; held longer and let go it changes nothing, on or off; hold + knob locks as before */
static void test_nav_penv_hold(void)
{
    pattern_t *p;
    nav_cell_t c[4];
    uint32_t k;
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    p = fx_pat();
    /* track 1, the KIT: ENV has six banks, SELECT stops at AMP ENV's second */
    tapb(B_ENV);
    CHECK(N.page == PAGE_ENV && nav_banks(&N) == 6u);
    nav_turn(&N, EN_SELECT, 20);
    CHECK(N.bank[PAGE_ENV] == 5u);
    /* track 3 (KEYS): seven, the last PITCH ENV */
    nav_turn(&N, EN_ALGO, 2);
    CHECK(nav_banks(&N) == 7u && N.bank[PAGE_ENV] == 5u);
    nav_turn(&N, EN_SELECT, 20);
    CHECK(N.bank[PAGE_ENV] == NAV_ENV_PITCH);
    for (k = 0; k < 4u; k++) {
        nav_slot_t s = nav_slot(&N, k);
        CHECK(s.kind == NV_PARAM && s.id == PID_PENV + k);
    }
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "AMOUNT") && streq(c[1].label, "ATTACK") && streq(c[2].label, "DECAY")
          && streq(c[3].label, "CURVE") && c[0].used && c[3].used);
    CHECK(streq(c[0].value, "0") && streq(c[3].value, "+50"));
    nav_turn(&N, EN_K1, 12);
    CHECK(F_prj.trk[2].p[PID_PENV] == 12);
    nav_turn(&N, EN_K1, 100);
    CHECK(F_prj.trk[2].p[PID_PENV] == 48);
    nav_turn(&N, EN_K1, -200);
    CHECK(F_prj.trk[2].p[PID_PENV] == -48);
    /* ENV again and again: FILTER, F ENV, AMP ENV, PITCH ENV, each a section */
    tapb(B_ENV);
    CHECK(N.bank[PAGE_ENV] == 0u);
    tapb(B_ENV), tapb(B_ENV), tapb(B_ENV);
    CHECK(N.bank[PAGE_ENV] == NAV_ENV_PITCH);
    /* back on the KIT: no such bank, AMP ENV's second on show; the MIDI track (8) has FILTER and AMP ENV only (0.5.0:
     * the banks whose locks send a CC), AMP ENV's first on show; a track sent out over MIDI the same at once */
    nav_turn(&N, EN_ALGO, -2);
    CHECK(nav_banks(&N) == 6u && N.bank[PAGE_ENV] == 5u);
    nav_turn(&N, EN_ALGO, 2);
    nav_turn(&N, EN_SELECT, 20);
    CHECK(N.bank[PAGE_ENV] == NAV_ENV_PITCH);
    nav_turn(&N, EN_ALGO, 5);
    CHECK(F_prj.trk[7].engine == ENG_MIDI && nav_banks(&N) == 2u && N.bank[PAGE_ENV] == 4u && nav_bank(&N) == 1u);
    {   /* SELECT walks the two; ENV again goes from one section to the other; TYPE and SUS send nothing: dimmed */
        nav_cell_t mc[4];
        nav_turn(&N, EN_SELECT, -5);
        CHECK(N.bank[PAGE_ENV] == 0u && nav_bank(&N) == 0u && nav_slot(&N, 0).id == PID_FILTER + CH_CUTOFF);
        nav_cells(&N, mc);
        CHECK(mc[0].used && mc[1].used && !mc[2].used && !mc[3].used);   /* (CUTOFF RESO live, TYPE KEYTRK not) */
        nav_turn(&N, EN_SELECT, 1);
        CHECK(N.bank[PAGE_ENV] == 4u && nav_slot(&N, 3).id == PID_AENV + CH_REL);
        nav_cells(&N, mc);
        CHECK(mc[0].used && mc[1].used && !mc[2].used && mc[3].used);    /* (ATK DEC REL live, SUS not) */
        nav_turn(&N, EN_SELECT, 1);
        CHECK(N.bank[PAGE_ENV] == 4u);
        tapb(B_ENV);
        CHECK(N.bank[PAGE_ENV] == 0u);
        tapb(B_ENV);
        CHECK(N.bank[PAGE_ENV] == 4u);
    }
    nav_turn(&N, EN_ALGO, -5);
    nav_turn(&N, EN_SELECT, 20);
    CHECK(N.bank[PAGE_ENV] == NAV_ENV_PITCH);
    F_prj.trk[2].route = ROUTE_MIDI;
    CHECK(nav_banks(&N) == 2u && nav_slot(&N, 0).id == PID_AENV + CH_ATK);   /* (set behind nav's back: AMP ENV) */
    F_prj.trk[2].route = ROUTE_INT;
    tapb(B_GLO);
    nav_turn(&N, EN_SELECT, -20);
    nav_turn(&N, EN_SELECT, (int32_t)NAV_GLO_ENGINE);
    nav_turn(&N, EN_K2, 1);           /* OUT: MIDI */
    CHECK(F_prj.trk[2].route == ROUTE_MIDI && N.bank[PAGE_ENV] == 4u);
    nav_turn(&N, EN_K2, -1);
    tapb(B_ENV);
    nav_turn(&N, EN_SELECT, 20);
    CHECK(N.bank[PAGE_ENV] == NAV_ENV_PITCH);
    {   /* the amp SUS (0.5.0): dimmed on an engine whose notes decay by themselves (KEYS here; BASS, plucked
         * STRINGS), live on one that holds (VA) and on bowed STRINGS; ATK, DEC and REL live everywhere */
        nav_cell_t mc[4];
        uint32_t was = N.track;
        nav_turn(&N, EN_SELECT, -20);
        nav_turn(&N, EN_SELECT, 4);   /* AMP ENV: ATK DEC SUS REL */
        nav_cells(&N, mc);
        CHECK(F_prj.trk[2].engine == ENG_KEYS && mc[0].used && mc[1].used && !mc[2].used && mc[3].used);
        N.track = 3;                  /* VA */
        nav_cells(&N, mc);
        CHECK(F_prj.trk[3].engine == ENG_VA && mc[2].used);
        N.track = 1;                  /* BASS */
        nav_cells(&N, mc);
        CHECK(F_prj.trk[1].engine == ENG_BASS && !mc[2].used && mc[3].used);
        N.track = 5;                  /* STRINGS: BOWED holds, a plucked MODE decays */
        nav_cells(&N, mc);
        CHECK(F_prj.trk[5].engine == ENG_STRINGS && mc[2].used);
        F_prj.trk[5].p[PID_ENGINE + STR_MODE] = 2;   /* NYLON */
        nav_cells(&N, mc);
        CHECK(!mc[2].used);
        F_prj.trk[5].p[PID_ENGINE + STR_MODE] = 0;
        N.track = (uint8_t)was;
        nav_turn(&N, EN_SELECT, 20);
    }

    /* the step keys (step mode, the KEYS track). A tap: on, then off */
    CHECK(N.stepmode && nav_lane(&N) == 2u);
    for (k = 0; k < GROOVE_MAX_STEPS; k++)
        p->mel[2][k].flags = 0;
    tapk(W[4]);
    CHECK(p->mel[2][4].flags & SF_TRIG);
    tapk(W[4]);
    CHECK(!(p->mel[2][4].flags & SF_TRIG));
    /* held past the tap time and let go, nothing turned: an off step stays off .. */
    nav_key(&N, W[4], 1, 100, ms += 50);
    nav_time(&N, ms += NAV_STEP_TAP_MS + 50u);
    nav_frame(&N);
    nav_key(&N, W[4], 0, 0, ms += 10);
    CHECK(!(p->mel[2][4].flags & SF_TRIG) && !N.held);
    /* .. and an on step on (with no frame between: the release's own clock says so too) */
    tapk(W[4]);
    CHECK(p->mel[2][4].flags & SF_TRIG);
    nav_key(&N, W[4], 1, 100, ms += 50);
    nav_key(&N, W[4], 0, 0, ms += NAV_STEP_TAP_MS + 1u);
    CHECK(p->mel[2][4].flags & SF_TRIG);
    nav_key(&N, W[4], 1, 100, ms += 50);   /* (right at the time: still a tap) */
    nav_key(&N, W[4], 0, 0, ms += NAV_STEP_TAP_MS);
    CHECK(!(p->mel[2][4].flags & SF_TRIG));
    /* a long hold of over a minute (the stamp's 16 bits go round: nav_frame marked it long before) */
    nav_key(&N, W[4], 1, 100, ms += 50);
    nav_time(&N, ms += 1000u);
    nav_frame(&N);
    nav_key(&N, W[4], 0, 0, ms += 65536u - 1000u + 100u);
    CHECK(!(p->mel[2][4].flags & SF_TRIG));
    /* one step held long, another tapped meanwhile: the tap toggles its own step, the held one stays */
    nav_key(&N, W[6], 1, 100, ms += 50);
    nav_time(&N, ms += 600u);
    nav_frame(&N);
    nav_key(&N, W[7], 1, 100, ms += 10);
    nav_key(&N, W[7], 0, 0, ms += 60);
    nav_key(&N, W[6], 0, 0, ms += 60);
    CHECK((p->mel[2][7].flags & SF_TRIG) && !(p->mel[2][6].flags & SF_TRIG));
    /* hold + a knob: the lock, and the trig it needs on an empty step, quick or long; the release toggles nothing */
    nav_key(&N, W[9], 1, 100, ms += 50);
    nav_turn(&N, EN_K1, 7);           /* (PITCH ENV's AMOUNT, from the track's -48) */
    nav_key(&N, W[9], 0, 0, ms += 50);
    CHECK((p->mel[2][9].flags & SF_TRIG) && pattern_lock_find(p, 2, 9, PID_PENV) >= 0
          && lock_value(p->lock[pattern_lock_find(p, 2, 9, PID_PENV)]) == -41 && F_prj.trk[2].p[PID_PENV] == -48);
    nav_key(&N, W[9], 1, 100, ms += 50);
    nav_time(&N, ms += 900u);
    nav_frame(&N);
    nav_turn(&N, EN_K3, -3);
    nav_key(&N, W[9], 0, 0, ms += 50);
    CHECK((p->mel[2][9].flags & SF_TRIG) && pattern_lock_find(p, 2, 9, PID_PENV + 2) >= 0);
    /* a kit lane's steps: the same keys, the same rule */
    nav_turn(&N, EN_ALGO, -2);
    CHECK(nav_lane(&N) >= GROOVE_TRACKS);
    k = (p->kit[0][N.sound[0]][11].flags & SF_TRIG) != 0u;
    nav_key(&N, W[11], 1, 100, ms += 50);
    nav_time(&N, ms += 500u);
    nav_frame(&N);
    nav_key(&N, W[11], 0, 0, ms += 10);
    CHECK(((p->kit[0][N.sound[0]][11].flags & SF_TRIG) != 0u) == k);
    tapk(W[11]);
    CHECK(((p->kit[0][N.sound[0]][11].flags & SF_TRIG) != 0u) == !k);
    /* the lane editor's steps (FX latched, SEQ): a tap places and removes, a long hold neither */
    hold_fx(NAV_LATCH_MS + 100u);
    tapb(B_SEQ);
    CHECK(N.sfx_edit);
    tapk(W[3]);
    CHECK(core_sfx_find(&F_core, N.pin_sel, 3) >= 0);
    nav_key(&N, W[3], 1, 100, ms += 50);
    nav_time(&N, ms += 500u);
    nav_frame(&N);
    nav_key(&N, W[3], 0, 0, ms += 10);
    CHECK(core_sfx_find(&F_core, N.pin_sel, 3) >= 0);
    nav_key(&N, W[5], 1, 100, ms += 50);
    nav_time(&N, ms += 500u);
    nav_frame(&N);
    nav_key(&N, W[5], 0, 0, ms += 10);
    CHECK(core_sfx_find(&F_core, N.pin_sel, 5) < 0);
    tapk(W[3]);
    CHECK(core_sfx_find(&F_core, N.pin_sel, 3) < 0);
}

/* 0.4.0: a KIT sound's DRUM 9-12 bank (an FX model's alone), ROLL and its way back, the models the note holds */
static uint32_t lane_voices(uint32_t lane, int held)   /* voices on a lane (held: with their note still down) */
{
    uint32_t i, n = 0;
    for (i = 0; i < GROOVE_VOICES; i++) {
        const vc_voice_t *v = &F_core.vp.v[i];
        n += v->on && !v->choke && v->lane == lane && (!held || v->gate);
    }
    return n;
}

static float run_blocks(uint32_t blocks)   /* render them; the last block's peak */
{
    static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
    float pk = 0.0f;
    uint32_t i;
    while (blocks--) {
        core_render(&F_core, L, R, GROOVE_BLOCK);
        for (pk = 0.0f, i = 0; i < GROOVE_BLOCK; i++)
            pk = L[i] > pk ? L[i] : -L[i] > pk ? -L[i] : pk;
    }
    return pk;
}

static void test_nav_040(void)
{
    uint8_t ids[NAV_HINTS];
    nav_cell_t c[4];
    int16_t a[PID_DRUM_N], b[PID_DRUM_N];
    uint32_t i, k, kl, moved, has;
    pattern_t *p;
    /* 1. the banks. A kick has four: DRUM 1-4, DRUM 5-8, MIX, KIT */
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    N.page = PAGE_SOUND;
    CHECK(nav_banks(&N) == NAV_KIT_BANKS && nav_bank(&N) == 0u);
    nav_turn(&N, EN_SELECT, 2);
    CHECK(nav_bank(&N) == 2u && nav_slot(&N, 0).id == KP_LEVEL);
    nav_turn(&N, EN_SELECT, 5);
    CHECK(nav_bank(&N) == 3u && nav_slot(&N, 0).id == KP_MODEL);
    nav_turn(&N, EN_SELECT, -1);
    /* sound 2 a LASER: five, DRUM 9-12 third; the bank on show stays MIX (now the fourth) */
    project_reset_sound(&F_prj, F_prj.trk[0].kit, 1, DRUM_LASER);
    tapk(BK[1]);
    CHECK(nav_banks(&N) == NAV_KIT_BANKS + 1u && nav_bank(&N) == 3u && nav_slot(&N, 0).id == KP_LEVEL);
    nav_turn(&N, EN_SELECT, -1);
    CHECK(nav_bank(&N) == 2u && N.bank[PAGE_SOUND] == NAV_KIT_WIDE);
    CHECK(nav_slot(&N, 0).id == 120u && nav_slot(&N, 1).id == 125u && nav_slot(&N, 3).id == 127u);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "REPEAT") && streq(c[1].label, "FLUTTR") && streq(c[3].label, "CRUSH") && c[3].used);
    nav_turn(&N, EN_K1, 7);           /* its knobs edit the model's 9-12; a held step takes a lock of one */
    nav_turn(&N, EN_K4, 9);
    CHECK(project_base(&F_prj, 0, 1, pid_drum(8)) == 7 && project_base(&F_prj, 0, 1, pid_drum(11)) == 9);
    CHECK(project_base(&F_prj, 0, 1, KP_MODEL) == DRUM_LASER && project_base(&F_prj, 0, 1, KP_LEVEL) == 100);
    kl = nav_lane(&N);
    nav_key(&N, W[3], 1, 100, ms += 10);
    nav_turn(&N, EN_K2, 4);
    nav_key(&N, W[3], 0, 0, ms += 10);
    CHECK(pattern_lock_find(fx_pat(), kl, 3, 125) >= 0 && project_base(&F_prj, 0, 1, 125) == 0);
    nav_turn(&N, EN_SELECT, -1);
    CHECK(nav_bank(&N) == 1u && nav_slot(&N, 0).id == PID_DRUM + 4u);
    nav_turn(&N, EN_SELECT, 1);
    /* the kick again: no such bank, DRUM 5-8 in its place, its dot gone; the LASER again: DRUM 9-12 as it was */
    tapk(BK[0]);
    CHECK(nav_banks(&N) == NAV_KIT_BANKS && nav_bank(&N) == 1u && nav_slot(&N, 0).id == PID_DRUM + 4u);
    nav_turn(&N, EN_SELECT, 1);
    CHECK(nav_bank(&N) == 2u && nav_slot(&N, 0).id == KP_LEVEL);
    N.bank[PAGE_SOUND] = NAV_KIT_WIDE;
    tapk(BK[1]);
    CHECK(nav_bank(&N) == 2u && nav_slot(&N, 0).id == 120u);
    /* SEL again walks the sections: DRUM (its three banks), MIX, KIT */
    N.bank[PAGE_SOUND] = 0;
    tapb(B_SEL);
    CHECK(nav_bank(&N) == 3u && nav_slot(&N, 0).id == KP_LEVEL);
    tapb(B_SEL);
    CHECK(nav_bank(&N) == 4u && nav_slot(&N, 0).id == KP_MODEL);
    tapb(B_SEL);
    CHECK(nav_bank(&N) == 0u);
    CHECK(nav_page_sections(PAGE_SOUND, 2) == (1u | 1u << 3 | 1u << 4));
    CHECK(nav_page_sections(PAGE_SOUND, 1) == (1u | 1u << 2 | 1u << 3));
    /* the MODEL list from a LASER to a kick and back out: the twelve values and the model as the list found them */
    N.bank[PAGE_SOUND] = NAV_KIT_BANKS - 1u;
    nav_turn(&N, EN_K1, -40);
    CHECK(N.br == NB_MODEL && project_base(&F_prj, 0, 1, KP_MODEL) < DRUM_LASER);
    CHECK(nav_banks(&N) == NAV_KIT_BANKS && nav_slot(&N, 0).id == KP_MODEL);   /* (the list's knob stays MODEL) */
    nav_turn(&N, EN_K2, 1);           /* another knob: cancelled */
    CHECK(!N.br && project_base(&F_prj, 0, 1, KP_MODEL) == DRUM_LASER && project_base(&F_prj, 0, 1, pid_drum(8)) == 7
          && project_base(&F_prj, 0, 1, pid_drum(11)) == 9 && nav_banks(&N) == NAV_KIT_BANKS + 1u);
    /* an AIRHORN has eleven: DRUM 9-12's fourth place is blank */
    project_reset_sound(&F_prj, F_prj.trk[0].kit, 2, DRUM_HORN);
    tapk(BK[2]);
    N.bank[PAGE_SOUND] = NAV_KIT_WIDE;
    nav_cells(&N, c);
    CHECK(nav_banks(&N) == NAV_KIT_BANKS + 1u && streq(c[0].label, "RELEASE") && c[2].used && !c[3].used);
    /* 2. ROLL. SEL held: the hint names it on an FX sound, not on a kick */
    tapk(BK[1]);
    N.bank[PAGE_SOUND] = 1;
    nav_time(&N, ms += 10);
    press(B_SEL);
    nav_time(&N, ms += NAV_HINT_MS + 10u);
    CHECK(nav_hint(&N, ids) == NAV_HINT_SEL);
    for (i = 0, has = 0; i < NAV_HINTS; i++)
        has += ids[i] == NI_ROLL;
    CHECK(has == 1u);
    for (k = 0; k < PID_DRUM_N; k++)
        a[k] = (int16_t)project_base(&F_prj, 0, 1, pid_drum(k));
    project_set_base(&F_prj, 0, 1, KP_PAN, -9);
    N.dirty = 0;
    press(B_OCTUP);                   /* SEL + OCT+: a new sound of the model, every value inside its range */
    release(B_OCTUP);
    CHECK(streq(N.msg[0], "ROLL") && streq(N.msg[1], "LASER") && N.dirty && N.roll);
    for (k = 0, moved = 0; k < PID_DRUM_N; k++) {
        b[k] = (int16_t)project_base(&F_prj, 0, 1, pid_drum(k));
        moved += b[k] != a[k];
        CHECK(b[k] >= KIT_TABLES[DRUM_LASER][k].min && b[k] <= KIT_TABLES[DRUM_LASER][k].max);
    }
    CHECK(moved > 6u && project_base(&F_prj, 0, 1, KP_MODEL) == DRUM_LASER && project_base(&F_prj, 0, 1, KP_PAN) == -9
          && project_base(&F_prj, 0, 1, KP_LEVEL) == 100 && N.bank[PAGE_SOUND] == 1u);
    CHECK(pattern_lock_find(fx_pat(), kl, 3, 125) >= 0);   /* (the pattern's locks are not the sound's values) */
    press(B_OCTDN);                   /* SEL + OCT-: the sound before it */
    release(B_OCTDN);
    for (k = 0, moved = 0; k < PID_DRUM_N; k++)
        moved += project_base(&F_prj, 0, 1, pid_drum(k)) != a[k];
    CHECK(!moved && streq(N.msg[0], "ROLL BACK"));
    press(B_OCTDN);                   /* .. and again: the roll */
    release(B_OCTDN);
    for (k = 0, moved = 0; k < PID_DRUM_N; k++)
        moved += project_base(&F_prj, 0, 1, pid_drum(k)) != b[k];
    CHECK(!moved);
    press(B_OCTUP);                   /* another roll: another sound; back: the one before it */
    release(B_OCTUP);
    for (k = 0, moved = 0; k < PID_DRUM_N; k++)
        moved += project_base(&F_prj, 0, 1, pid_drum(k)) != b[k];
    CHECK(moved > 4u);
    press(B_OCTDN);
    release(B_OCTDN);
    for (k = 0, moved = 0; k < PID_DRUM_N; k++)
        moved += project_base(&F_prj, 0, 1, pid_drum(k)) != b[k];
    CHECK(!moved);
    release(B_SEL);
    CHECK(N.page == PAGE_SOUND && N.bank[PAGE_SOUND] == 1u && !N.br);
    /* a MODEL list opened since: its keep is the list's, nothing to take back */
    N.bank[PAGE_SOUND] = NAV_KIT_BANKS - 1u;
    nav_turn(&N, EN_K1, 1);
    nav_turn(&N, EN_K2, 1);
    press(B_SEL);
    press(B_OCTDN);
    release(B_OCTDN);
    CHECK(streq(N.msg[0], "NO ROLL") && project_base(&F_prj, 0, 1, pid_drum(0)) == b[0]);
    release(B_SEL);
    /* a kick: SEL + OCT+ is no roll (the hint has no line for it, its values stay) */
    tapk(BK[0]);
    for (k = 0; k < 8u; k++)
        a[k] = (int16_t)project_base(&F_prj, 0, 0, pid_drum(k));
    nav_time(&N, ms += 10);
    press(B_SEL);
    nav_time(&N, ms += NAV_HINT_MS + 10u);
    CHECK(nav_hint(&N, ids) == NAV_HINT_SEL);
    for (i = 0, has = 0; i < NAV_HINTS; i++)
        has += ids[i] == NI_ROLL;
    press(B_OCTUP);
    release(B_OCTUP);
    release(B_SEL);
    for (k = 0, moved = 0; k < 8u; k++)
        moved += project_base(&F_prj, 0, 0, pid_drum(k)) != a[k];
    CHECK(!has && !moved);
    /* 3. held by the note. A SIREN on a key in play mode: it sounds while the key is down, however long, and ends
     * after the key's up (its RELEASE); a LASER is a one-shot: its key's up changes nothing */
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    project_reset_sound(&F_prj, F_prj.trk[0].kit, 4, DRUM_SIREN);
    project_reset_sound(&F_prj, F_prj.trk[0].kit, 5, DRUM_LASER);
    project_reset_sound(&F_prj, F_prj.trk[0].kit, 6, DRUM_HORN);
    project_set_base(&F_prj, 0, 4, PID_DRUM + 7, 30);   /* RELEASE 41 ms */
    project_set_base(&F_prj, 0, 4, PID_DRUM + 6, 0);
    project_set_base(&F_prj, 0, 5, PID_DRUM + 1, 127);  /* a LASER 3 s long */
    tapb(B_SEQ);
    CHECK(!N.stepmode);
    kl = core_lane(&F_core, 0, 4);
    nav_key(&N, BK[4], 1, 100, ms += 10);
    CHECK(run_blocks(8) > 0.05f && lane_voices(kl, 1) == 1u);
    CHECK(run_blocks(700) > 0.05f && lane_voices(kl, 1) == 1u);   /* 4 s on: still there */
    nav_key(&N, BK[4], 0, 0, ms += 10);
    CHECK(run_blocks(4) > 0.0f && lane_voices(kl, 1) == 0u);
    CHECK(run_blocks(120) == 0.0f && lane_voices(kl, 0) == 0u);
    nav_key(&N, BK[5], 1, 100, ms += 10);
    (void)run_blocks(4);
    nav_key(&N, BK[5], 0, 0, ms += 10);
    CHECK(run_blocks(170) > 0.001f && lane_voices(kl + 1u, 0) == 1u);   /* 1 s after its key's up: playing out */
    (void)run_blocks(600);
    /* in a pattern it sounds for the step's NOTE LEN: two steps, and eight; a step struck again over a long one is
     * not cut by that one's note-off (the AIRHORN's two short stabs and a long) */
    p = fx_pat();
    kl = core_lane(&F_core, 0, 6);
    fx_trig(kl, 0, 100), fx_trig(kl, 2, 100), fx_trig(kl, 4, 100);
    pattern_step(p, kl, 0)->len = 32;     /* (4 steps: its note-off lands inside the third hit) */
    pattern_step(p, kl, 2)->len = 4;
    pattern_step(p, kl, 4)->len = 64;     /* (8 steps) */
    project_set_base(&F_prj, 0, 6, pid_drum(8), 20);   /* RELEASE 55 ms */
    core_play(&F_core);
    (void)run_blocks(22);             /* step 1: the first, held */
    CHECK(lane_voices(kl, 1) == 1u);
    (void)run_blocks(28);             /* step 2.3: the second took over (the first let go and choked) */
    CHECK(lane_voices(kl, 1) == 1u);
    (void)run_blocks(15);             /* step 3: the short one let go at 2.5, gone or going */
    CHECK(lane_voices(kl, 1) == 0u);
    (void)run_blocks(43);             /* step 5: the long one, past where the first one's length ran out (step 4) */
    CHECK(lane_voices(kl, 1) == 1u && run_blocks(1) > 0.05f);
    (void)run_blocks(128);            /* step 11: still held */
    CHECK(lane_voices(kl, 1) == 1u);
    (void)run_blocks(43);             /* step 13: let go at 12 */
    CHECK(lane_voices(kl, 1) == 0u);
    core_play(&F_core);
    (void)run_blocks(40);
}

/* 0.3.13's fixes and small things (docs/DESIGN.md § Controls): the kit a browse goes over is kept whichever way the
 * SEL hold began; OUT flipped under a note ends it where it began; a step let go under FX is let go; steps held into
 * HOME are its targets; a kit's name survives SAVE while playing; the step page follows a shorter track; PASTE with
 * nothing keeps UNDO; DOUBLE says what it did; a take is one UNDO; black 3 twice duplicates; SEL's and SAVE's hints */
static void test_nav_0313(void)
{
    static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
    pattern_t *p;
    uint8_t ids[NAV_HINTS];
    uint32_t i, n0;
    int16_t was;
    /* 1. the KIT track: a sound edited, SEL + white 1 (the hold's first use), then PRESETS: the first kit goes on,
     * and one detent back is EDITED, the edit as it was */
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    project_set_base(&F_prj, 0, 0, PID_DRUM, 77);
    project_set_base(&F_prj, 0, 0, PID_DRUM + 1, 11);
    press(B_SEL);
    tapk(W[0]);
    nav_turn(&N, EN_PRESET, 1);
    CHECK(N.preset_idx[0] == 0u && N.kit_keep == 1u && !N.kit_edit);
    nav_turn(&N, EN_PRESET, 1);
    nav_turn(&N, EN_PRESET, -2);
    CHECK(N.kit_edit && streq(N.msg[1], "EDITED") && project_base(&F_prj, 0, 0, PID_DRUM) == 77
          && project_base(&F_prj, 0, 0, PID_DRUM + 1) == 11);
    nav_turn(&N, EN_PRESET, 2);       /* (left on the second kit) */
    release(B_SEL);
    /* .. a new hold never brings that old kit back: the kit as loaded is a preset, there is no EDITED entry, and
     * one detent before the first kit is the ENGINE list */
    was = (int16_t)project_base(&F_prj, 0, 0, PID_DRUM);
    press(B_SEL);
    CHECK(!N.kit_keep);
    nav_turn(&N, EN_PRESET, -1);
    CHECK(N.preset_idx[0] == 0u && !N.kit_edit && !N.br);
    nav_turn(&N, EN_PRESET, -1);
    CHECK(N.br == NB_ENGINE && project_base(&F_prj, 0, 0, PID_DRUM) != 77);
    release(B_SEL);
    nav_time(&N, ms += NAV_BROWSE_MS + 100u);
    nav_frame(&N);
    (void)was;
    /* 2. OUT flipped under a held note (track 4, VA): its voice is let go; flipped back under a MIDI note: its
     * note-off goes out on the channel it began on, nothing left in the track's list */
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    nav_turn(&N, EN_ALGO, 3);
    seq_live(&F_core.seq, 3, 3, 62, 100);
    core_render(&F_core, L, R, GROOVE_BLOCK);
    for (i = 0, n0 = 0; i < GROOVE_VOICES; i++)
        n0 += F_core.vp.v[i].on && F_core.vp.v[i].gate && F_core.vp.v[i].track == 3u;
    CHECK(n0 == 1u);
    tapb(B_GLO);
    nav_turn(&N, EN_SELECT, -20);
    nav_turn(&N, EN_SELECT, (int32_t)NAV_GLO_ENGINE);
    nav_turn(&N, EN_K2, 1);
    for (i = 0, n0 = 0; i < GROOVE_VOICES; i++)
        n0 += F_core.vp.v[i].on && F_core.vp.v[i].gate && F_core.vp.v[i].track == 3u;
    CHECK(F_prj.trk[3].route == ROUTE_MIDI && n0 == 0u);
    seq_live(&F_core.seq, 3, 3, 62, 0);   /* (the key's up: nothing left to end) */
    seq_live(&F_core.seq, 3, 3, 64, 100);
    core_render(&F_core, L, R, GROOVE_BLOCK);
    for (i = 0, n0 = 0; i < CORE_MNOTES; i++)
        n0 += F_core.mnote[3][i][0] != 0xFFu;
    CHECK(n0 == 1u);
    F_nmidi = 0;
    nav_turn(&N, EN_K2, -1);
    for (i = 0; i < 4u; i++)
        core_render(&F_core, L, R, GROOVE_BLOCK);
    for (i = 0, n0 = 0; i < CORE_MNOTES; i++)
        n0 += F_core.mnote[3][i][0] != 0xFFu;
    CHECK(F_prj.trk[3].route == ROUTE_INT && n0 == 0u);
    for (i = 0, n0 = 0; i < F_nmidi; i++)   /* (a note-off of 64 on the track's channel) */
        n0 += (F_midi[i] >> 8 & 0xF0u) == 0x80u && (F_midi[i] >> 16 & 127u) == 64u
              && (F_midi[i] >> 8 & 15u) == F_prj.trk[3].chan;
    CHECK(n0 == 1u);
    seq_live(&F_core.seq, 3, 3, 64, 0);
    core_render(&F_core, L, R, GROOVE_BLOCK);
    /* 3. a step held, FX down, the step let go under it: no longer held, nothing toggled */
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    p = fx_pat();
    nav_turn(&N, EN_ALGO, 8);         /* track 9 (ORGAN): empty */
    nav_key(&N, W[5], 1, 100, ms += 10);
    CHECK(N.held == 1u << 5);
    press(B_FX);
    nav_key(&N, W[5], 0, 0, ms += 10);
    release(B_FX);
    CHECK(!N.held && !(p->mel[8][5].flags & SF_TRIG));
    N.page = PAGE_SOUND;
    /* 4. a step held, HOME + black 2 (COPY: the step), HOME let go first, then the step: copied, not toggled */
    tapk(W[6]);
    CHECK(p->mel[8][6].flags & SF_TRIG);
    nav_key(&N, W[6], 1, 100, ms += 10);
    press(B_HOME);
    tapk(BK[HK_COPY]);
    CHECK(streq(N.msg[0], "COPY") && streq(N.msg[1], "STEP"));
    release(B_HOME);
    nav_key(&N, W[6], 0, 0, ms += 10);
    CHECK((p->mel[8][6].flags & SF_TRIG) && N.page != PAGE_MIX);
    /* 7. PASTE with nothing on the clipboard keeps what UNDO holds: the tap before it is still undone */
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    p = fx_pat();
    nav_turn(&N, EN_ALGO, 8);
    tapk(W[3]);
    CHECK((p->mel[8][3].flags & SF_TRIG) && F_core.clip_kind == CLIP_NONE);
    press(B_HOME);
    tapk(BK[HK_PASTE]);
    CHECK(streq(N.msg[0], "NOTHING") && (p->mel[8][3].flags & SF_TRIG));
    tapk(BK[HK_UNDO]);
    CHECK(streq(N.msg[0], "UNDO") && !(p->mel[8][3].flags & SF_TRIG));
    /* 8. DOUBLE with SCOPE ALL says what it did: every track, the ones of 32 steps or fewer, or none */
    F_prj.scope = SCOPE_ALL;
    tapk(BK[HK_DOUBLE]);
    CHECK(streq(N.msg[0], "DOUBLE") && streq(N.msg[1], "ALL") && p->trk[0].len == 32u);
    p->trk[4].len = 40, p->trk[5].len = 33;
    tapk(BK[HK_DOUBLE]);
    CHECK(streq(N.msg[0], "DOUBLE") && streq(N.msg[1], "10 TRACKS") && p->trk[0].len == 64u && p->trk[4].len == 40u);
    tapk(BK[HK_DOUBLE]);
    CHECK(streq(N.msg[0], "OVER 32") && streq(N.msg[1], "ALL"));
    F_prj.scope = SCOPE_TRACK;
    release(B_HOME);
    /* 6. the third step page, then the track made 16 steps under it (an UNDO, a paste, another pattern): the next
     * frame is back on its last page with nothing held */
    press(B_OCTUP), release(B_OCTUP);
    press(B_OCTUP), release(B_OCTUP);
    CHECK(N.steppage == 2u);
    nav_key(&N, W[1], 1, 100, ms += 10);
    p->trk[8].len = 16;
    nav_frame(&N);
    CHECK(N.steppage == 0u && !N.held);
    nav_key(&N, W[1], 0, 0, ms += 10);
    /* 5. a kit's name typed (SEL + SAVE), SAVE while playing: STOP FIRST, the name still there; stopped: it saves */
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    press(B_SEL);
    tapb(B_SAVE);
    release(B_SEL);
    CHECK(N.mode == NM_NAME);
    nav_turn(&N, EN_K2, 3);
    tapb(B_PLAY);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
    CHECK(F_core.seq.tp.playing);
    tapb(B_SAVE);
    CHECK(N.mode == NM_NAME && N.want == NW_NONE && streq(N.msg[0], "STOP FIRST") && streq(N.msg[1], "TO SAVE"));
    tapb(B_PLAY);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
    CHECK(!F_core.seq.tp.playing);
    tapb(B_SAVE);
    CHECK(N.mode == NM_NONE && N.want == NW_PRESET_SAVE);
    N.want = NW_NONE;
    /* A. a take is one UNDO: REC lit and playing, three notes on the keys (each its own press), then UNDO: all gone */
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    p = fx_pat();
    nav_turn(&N, EN_ALGO, 8);
    tapk(W[12]);                      /* (an edit before the take: it stays) */
    tapb(B_PLAY);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
    tapb(B_REC);                      /* (playing: a punch-in at once, no count-in) */
    for (i = 0; i < 3u; i++) {
        uint32_t b;
        for (b = 0; b < 40u; b++)
            seq_block_view(&F_core.seq, 256, &F_core.ev);
        nav_frame(&N);
        nav_key(&N, 7 + i, 1, 100, ms += 10);
        nav_key(&N, 7 + i, 0, 0, ms += 10);
    }
    for (i = 0, n0 = 0; i < 16u; i++)
        n0 += (p->mel[8][i].flags & SF_TRIG) != 0u;
    CHECK(F_core.seq.tp.playing && N.rec && N.take && n0 == 4u);
    press(B_HOME);
    tapk(BK[HK_UNDO]);
    release(B_HOME);
    for (i = 0, n0 = 0; i < 16u; i++)
        n0 += (p->mel[8][i].flags & SF_TRIG) != 0u;
    CHECK(n0 == 1u && (p->mel[8][12].flags & SF_TRIG));
    tapb(B_REC);
    nav_frame(&N);
    CHECK(!N.take);
    tapb(B_PLAY);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
    /* C. HOME + black 3: COPY PATTERN; again at once: the next empty pattern is a copy and is picked (stopped: at
     * once); anything between the two presses and the second only copies again */
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    fx_trig(3, 9, 101);
    press(B_HOME);
    tapk(BK[HK_COPY_PAT]);
    CHECK(streq(N.msg[0], "COPY") && streq(N.msg[1], "PATTERN") && N.dup_pat == 1u);
    tapk(BK[HK_FILL]);
    tapk(BK[HK_FILL]);
    CHECK(!N.dup_pat);
    tapk(BK[HK_COPY_PAT]);
    CHECK(streq(N.msg[0], "COPY") && F_core.pat_cur == 0u);
    tapk(BK[HK_COPY_PAT]);
    CHECK(F_core.pat_cur == 1u && streq(N.msg[0], "A2 = COPY OF") && streq(N.msg[1], "A1") && N.dirty
          && (fx_pat()->mel[3][9].flags & SF_TRIG) && fx_pat()->mel[3][9].vel == 101u);
    tapk(BK[HK_COPY_PAT]);            /* (A2 copied: it is not "again", the pattern is another) */
    CHECK(streq(N.msg[0], "COPY") && F_core.pat_cur == 1u);
    tapk(BK[HK_COPY_PAT]);            /* .. and again: A3, the next empty one */
    CHECK(F_core.pat_cur == 2u && streq(N.msg[0], "A3 = COPY OF") && streq(N.msg[1], "A2"));
    release(B_HOME);
    nav_turn(&N, EN_PRESET, -2);      /* A1 again: as it was; and an empty pattern says so */
    CHECK(F_core.pat_cur == 0u && (fx_pat()->mel[3][9].flags & SF_TRIG) && streq(N.msg[0], "PATTERN") && streq(N.msg[1], "A1"));
    nav_turn(&N, EN_PRESET, 3);
    CHECK(F_core.pat_cur == 3u && streq(N.msg[0], "PATTERN A4") && streq(N.msg[1], "EMPTY"));
    nav_turn(&N, EN_PRESET, -3);
    /* D. SEL held alone for NAV_HINT_MS: its hints, what works on this track; used: gone. SAVE the same */
    press(B_SEL);
    nav_time(&N, ms += NAV_HINT_MS - 100u);
    CHECK(nav_hint(&N, ids) == NAV_HINT_NONE);
    nav_time(&N, ms += 100u);
    CHECK(nav_hint(&N, ids) == NAV_HINT_SEL && ids[0] == NI_KITS && ids[1] == NI_TRACK && ids[2] == NI_KITSAVE
          && ids[3] == NI_END);
    tapk(W[2]);                       /* SEL + white 3: the KEYS track; used: no hints */
    CHECK(N.track == 2u && nav_hint(&N, ids) == NAV_HINT_NONE);
    release(B_SEL);
    press(B_SEL);
    nav_time(&N, ms += NAV_HINT_MS);
    CHECK(nav_hint(&N, ids) == NAV_HINT_SEL && ids[0] == NI_ENGINE && ids[1] == NI_TRACK && ids[2] == NI_END);
    press(B_HOME);                    /* (another button with it: none) */
    CHECK(nav_hint(&N, ids) == NAV_HINT_NONE);
    release(B_HOME);
    release(B_SEL);
    N.page = PAGE_ENV, N.bank[PAGE_ENV] = 0;
    press(B_SAVE);
    nav_time(&N, ms += NAV_HINT_MS);
    CHECK(nav_hint(&N, ids) == NAV_HINT_SAVE && ids[0] == NI_UNLOCK && ids[1] == NI_SAVE && ids[2] == NI_END);
    nav_turn(&N, EN_K1, 1);           /* (used: SAVE + a knob; no hints, and its release saves nothing) */
    CHECK(nav_hint(&N, ids) == NAV_HINT_NONE);
    release(B_SAVE);
    CHECK(!N.want_save);
    N.page = PAGE_GLO, N.bank[PAGE_GLO] = NAV_GLO_TEMPO;
    press(B_SAVE);
    nav_time(&N, ms += NAV_HINT_MS);
    CHECK(nav_hint(&N, ids) == NAV_HINT_SAVE && ids[0] == NI_SAVE && ids[1] == NI_END);   /* (no lockable knob here) */
    nav_turn(&N, EN_K1, 1);
    release(B_SAVE);
    N.dirty = 0;
}

static void test_nav_reset_all(void)
{
    static project_t ref;
    pattern_t *p;
    uint32_t t, cut = PID_FILTER + CH_CUTOFF;
    fx_reset();
    nav_init(&N, &F_core);
    nav_time(&N, ms += 10);
    project_defaults(&ref);
    /* a project worked on: engines, an insert, the mixer, a kit sound, the FX, a punch-in, the live chord; pattern
     * A2 with a trig and a lock on the bass; pattern A1 with steps, a lock, another length, 7/8 and a mute */
    CHECK(core_set_engine(&F_core, 2, ENG_FM2) == 0 && core_set_engine(&F_core, 4, ENG_KIT) == 0);
    CHECK(core_set_insert(&F_core, 1, 0, FX_SAT) == 0 && core_set_insert(&F_core, GROOVE_TRACKS, 1, FX_TAPE) == 0);
    project_set_base(&F_prj, 1, 0, PID_VOL, 31);
    project_set_base(&F_prj, 3, 0, PID_SEND_B, 77);
    project_set_base(&F_prj, 3, 0, PID_LFO1 + CH_DEPTH, 40);
    project_set_base(&F_prj, 0, 2, PID_DRUM, 99);
    project_set_base(&F_prj, 0, 2, KP_LEVEL, 12);
    core_set_kit_size(&F_core, 0, GROOVE_KIT_SOUNDS);
    F_prj.fx.dly[DLY_FDBK] = 90, F_prj.fx.rev[REV_SIZE] = 5, F_prj.fx.mst[MST_CEIL] = -6, F_prj.fx.pin_target = 3;
    F_prj.pin[FXP_STUTTER][0] = 1, F_prj.live[3].chord = CHD_MIN7, F_prj.lofi.rate = LR_11;
    F_prj.trk[6].route = ROUTE_MIDI, F_prj.trk[6].chan = 3;
    F_prj.bpm = 97, F_prj.scale = SCALE_MINOR, F_prj.root = 9;
    F_prj.chain.n = 2, F_prj.chain.pat[0] = 0, F_prj.chain.pat[1] = 1;
    nav_turn(&N, EN_PRESET, 1);
    fx_trig(1, 6, 100);
    CHECK(core_lock_set(&F_core, 1, 6, cut, 44) == 0);
    nav_turn(&N, EN_PRESET, -1);
    p = fx_pat();
    fx_trig(1, 2, 100);
    fx_trig(GROOVE_TRACKS + 1u, 4, 100);
    CHECK(core_lock_set(&F_core, 1, 2, cut, 20) == 0);
    core_set_len(&F_core, 3, 24);
    core_set_sig(&F_core, 7, SIG_8);
    p->sfx[3].id = 1, p->sfx[3].len = 4;
    core_toggle_mute(&F_core, 2);
    N.sound[0] = 5, N.preset_idx[0] = 3, N.dirty = 0;
    /* asked once; a knob, a key, HOME let go take the question back (and nothing is reset) */
    press(B_HOME);
    tapk(BK[HK_RESET]);
    CHECK(N.reset_ask && streq(N.msg[0], "RESET ALL?") && streq(N.msg[1], "BLACK 11 = YES")
          && F_prj.trk[2].engine == ENG_FM2);
    nav_turn(&N, EN_K1, 1);
    CHECK(!N.reset_ask);
    tapk(BK[HK_RESET]);
    tapk(BK[HK_FILL]);
    CHECK(!N.reset_ask && F_core.seq.fill);
    tapk(BK[HK_FILL]);
    tapk(BK[HK_RESET]);
    release(B_HOME);
    CHECK(!N.reset_ask);
    press(B_HOME);
    tapk(BK[HK_RESET]);
    tapb(B_OCTDN);
    CHECK(!N.reset_ask && F_prj.trk[2].engine == ENG_FM2 && F_prj.bpm == 98u && (p->mel[1][2].flags & SF_TRIG));
    tapb(B_OCTUP);
    F_prj.bpm = 97;
    /* playing: STOP FIRST, no question, nothing changed (stopped only: the bank is walked with the render held off) */
    F_core.seq.tp.playing = 1;
    tapk(BK[HK_RESET]);
    CHECK(!N.reset_ask && streq(N.msg[0], "STOP FIRST") && streq(N.msg[1], "TO RESET ALL"));
    tapk(BK[HK_RESET]);
    CHECK(!N.reset_ask && F_prj.trk[2].engine == ENG_FM2 && (p->mel[1][2].flags & SF_TRIG));
    F_core.seq.tp.playing = 0;
    tapk(BK[HK_RESET]);               /* (asked while stopped, PLAY, the second press: STOP FIRST too) */
    F_core.seq.tp.playing = 1;
    tapk(BK[HK_RESET]);
    CHECK(!N.reset_ask && F_prj.trk[2].engine == ENG_FM2 && streq(N.msg[0], "STOP FIRST"));
    F_core.seq.tp.playing = 0;
    /* stopped: asked, and black 11 again: done */
    tapk(BK[HK_RESET]);
    tapk(BK[HK_RESET]);
    release(B_HOME);
    CHECK(!N.reset_ask && streq(N.msg[0], "RESET ALL") && N.dirty && N.sound[0] == 0u && N.preset_idx[0] == 0xFFu);
    p = fx_pat();
    CHECK(pattern_blank(p) && p->nlock == 0u && pattern_sfx_count(p) == 0u && p->trk[3].len == 16u
          && pattern_sig_plain(p) && !(p->mel[1][2].flags & SF_TRIG));
    CHECK(!F_core.seq.want[SM_MUTE] && !F_core.seq.want[SM_SOLO] && core_undo(&F_core) != 0);
    for (t = 0; t < GROOVE_TRACKS; t++)
        CHECK(F_prj.trk[t].engine == project_default_engine(t));
    CHECK(!memcmp(F_prj.trk, ref.trk, sizeof ref.trk) && !memcmp(F_prj.ks, ref.ks, sizeof ref.ks));
    CHECK(!memcmp(&F_prj.fx, &ref.fx, sizeof ref.fx) && !memcmp(F_prj.live, ref.live, sizeof ref.live)
          && !memcmp(F_prj.pin, ref.pin, sizeof ref.pin) && !memcmp(&F_prj.lofi, &ref.lofi, sizeof ref.lofi));
    CHECK(project_lanes(&F_prj, 0) == GROOVE_KIT_SOUNDS && project_kit_used(&F_prj) == 1u && project_valid(&F_prj));
    /* (0.4.0) the tempo and the key are the pattern's too: a pattern never used has the defaults. Kept: the chain,
     * and the other patterns (A2's trig and its lock on the bass's CUTOFF, with A2's own sounds) */
    CHECK(F_prj.bpm == GROOVE_BPM_DEFAULT && F_prj.scale == SCALE_OFF && F_prj.root == 0u && F_prj.chain.n == 2u);
    nav_turn(&N, EN_PRESET, 1);
    p = fx_pat();
    CHECK((p->mel[1][6].flags & SF_TRIG) && pattern_lock_find(p, 1, 6, cut) >= 0
          && lock_value(p->lock[pattern_lock_find(p, 1, 6, cut)]) == 44);
    nav_turn(&N, EN_PRESET, -1);
}

/* HOME's latch (0.4.1): held over NAV_LATCH_MS the layer stays open with HOME up, whatever was used meanwhile, and is
 * HOME held in every way (the keys, K1-K4, OCT, SEQ, SAVE); a tap of HOME closes it and opens no MIXER; a page's
 * button or FX closes it and does its own. The punch-in latch ends the same ways: a page's button, HOME */
static void hold_home(uint32_t for_ms)
{
    nav_time(&N, ms += 10);
    press(B_HOME);
    nav_time(&N, ms += for_ms);
    nav_frame(&N);
    release(B_HOME);
}

static void test_nav_home_latch(void)
{
    nav_cell_t c[4];
    nav_leds_t l;
    uint8_t ids[NAV_HINTS];
    fx_reset();
    nav_init(&N, &F_core);
    N.page = PAGE_LFO, N.bank[PAGE_LFO] = 2;
    hold_home(NAV_LATCH_MS - 100u);   /* a hold, not yet a latch: the layer goes with HOME */
    CHECK(!N.home_latched && !nav_home(&N) && N.page == PAGE_LFO);
    hold_home(NAV_LATCH_MS + 100u);
    CHECK(N.home_latched == 1u && nav_home(&N) && nav_home_shown(&N) && !(N.btn >> B_HOME & 1u)
          && N.page == PAGE_LFO && streq(N.msg[1], "LATCHED"));
    nav_leds(&N, &l);                 /* HOME at the middle level, the layer's own lights */
    CHECK((l.mid_btn >> B_HOME & 1u) && !(l.btn >> B_HOME & 1u) && (l.btn >> B_OCTUP & 1u));
    /* as held: K1 the tempo, white 2 a mute, OCT- the SOLO page (kept: no release resets it), black 11 asks */
    nav_turn(&N, EN_K1, 3);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "BPM") && F_prj.bpm == 123u && streq(c[3].label, "RESET"));
    F_prj.bpm = 120;
    tapk(W[1]);
    CHECK(core_mute_view(&F_core, SM_MUTE) == 2u);
    tapk(W[1]);
    CHECK(core_mute_view(&F_core, SM_MUTE) == 0u);
    tapb(B_OCTDN);
    CHECK(N.home_page == NH_SOLO && N.home_latched);
    tapb(B_OCTUP);
    CHECK(N.home_page == NH_HOME);
    tapb(B_SEQ);                      /* (SEQ is the mute timing's, never the step mode's, in the layer) */
    CHECK(N.home_latched && !N.seq_flip);
    nav_time(&N, ms += 10);           /* SAVE held alone: no hints under the layer */
    press(B_SAVE);
    nav_time(&N, ms += NAV_HINT_MS + 100u);
    CHECK(nav_hint(&N, ids) == NAV_HINT_NONE);
    N.save_used = 1;                  /* (not the picker here: below) */
    release(B_SAVE);
    CHECK(N.home_latched && N.mode == NM_NONE);
    /* a long press while latched keeps it; a tap closes it: no MIXER, the next HOME on the tracks */
    hold_home(NAV_LATCH_MS + 500u);
    CHECK(N.home_latched == 1u);
    tapb(B_OCTUP);
    CHECK(N.home_page == NH_SOUNDS);
    hold_home(100u);
    CHECK(!N.home_latched && !nav_home(&N) && N.page == PAGE_LFO && N.home_page == NH_HOME
          && streq(N.msg[1], "CLOSED"));
    nav_leds(&N, &l);
    CHECK(!(l.mid_btn >> B_HOME & 1u));
    hold_home(100u);                  /* .. and the tap after it is the MIXER's again */
    CHECK(N.page == PAGE_MIX);
    /* latched over the MIXER: HOME's light is the latch's (the middle level), not the page's */
    hold_home(NAV_LATCH_MS + 100u);
    nav_leds(&N, &l);
    CHECK(N.home_latched && (l.mid_btn >> B_HOME & 1u) && !(l.btn >> B_HOME & 1u));
    hold_home(100u);
    CHECK(!N.home_latched && N.page == PAGE_MIX);
    hold_home(100u);
    CHECK(N.page == PAGE_LFO);
    /* latched even though keys and knobs were used meanwhile */
    nav_time(&N, ms += 10);
    press(B_HOME);
    nav_time(&N, ms += 800u);
    tapk(W[2]);
    nav_turn(&N, EN_K1, 1);
    nav_time(&N, ms += NAV_LATCH_MS);
    nav_frame(&N);
    CHECK(N.home_latched == 1u);      /* (shown as it latches, HOME still down) */
    release(B_HOME);
    CHECK(N.home_latched == 1u && core_mute_view(&F_core, SM_MUTE) == 4u);
    tapk(W[2]);
    F_prj.bpm = 120;
    /* a page's button closes it and opens its page as it was left (its own page: no step to the next section) */
    tapb(B_LFO);
    CHECK(!N.home_latched && N.page == PAGE_LFO && N.bank[PAGE_LFO] == 2u);
    hold_home(NAV_LATCH_MS + 100u);
    tapb(B_OCTDN);
    tapb(B_ENV);
    CHECK(!N.home_latched && N.page == PAGE_ENV && N.home_page == NH_HOME);
    /* FX closes it and is FX: a tap the FX page, a hold the punch-in layer */
    hold_home(NAV_LATCH_MS + 100u);
    hold_fx(100u);
    CHECK(!N.home_latched && !nav_home(&N) && N.page == PAGE_FX && !N.fx_latched);
    /* HOME + SAVE from the latch: the picker, and the latch is over */
    N.page = PAGE_LFO;
    hold_home(NAV_LATCH_MS + 100u);
    tapb(B_SAVE);
    CHECK(N.mode == NM_PROJECT && !N.home_latched);
    tapb(B_LFO);
    CHECK(N.mode == NM_NONE);
    /* a project loaded: both latches open */
    hold_home(NAV_LATCH_MS + 100u);
    nav_loaded(&N);
    CHECK(!N.home_latched && !nav_home(&N));
    /* the punch-in latch: a page's button closes it and opens the page; HOME closes it and is HOME (a tap: the MIXER) */
    N.page = PAGE_SOUND;
    hold_fx(NAV_LATCH_MS + 100u);
    CHECK(N.fx_latched);
    tapb(B_SEQ);                      /* (SEQ: the lane editor, the latch stays; OCT+ its page) */
    CHECK(N.fx_latched && N.sfx_edit);
    tapb(B_SEQ);
    tapb(B_OCTUP);
    CHECK(N.fx_latched && N.pin_page == 1u);
    tapb(B_OCTDN);
    N.bank[PAGE_ENV] = 1;
    tapb(B_ENV);
    CHECK(!N.fx_latched && !nav_pin_layer(&N) && N.page == PAGE_ENV && N.bank[PAGE_ENV] == 1u);
    hold_fx(NAV_LATCH_MS + 100u);
    tapb(B_SEQ);
    hold_home(100u);
    CHECK(!N.fx_latched && !N.sfx_edit && N.page == PAGE_MIX);
    hold_home(100u);
    CHECK(N.page == PAGE_ENV);
    hold_fx(NAV_LATCH_MS + 100u);
    hold_home(NAV_LATCH_MS + 100u);   /* .. a hold: its layer, and latched in its turn */
    CHECK(!N.fx_latched && N.home_latched == 1u);
    hold_home(100u);
    /* FX held and HOME held together: one layer at a time, HOME does not latch over it */
    nav_time(&N, ms += 10);
    press(B_FX);
    press(B_HOME);
    nav_time(&N, ms += NAV_LATCH_MS + 100u);
    nav_frame(&N);
    CHECK(!N.home_latched);
    release(B_HOME);
    release(B_FX);
    hold_fx(100u);
    CHECK(!N.fx_latched);
    N.bank[PAGE_ENV] = 0;
}

/* the ARP page (0.4.2): the CHORD list in its own order under its headings, NOTES, what is dimmed, STRUM's knobs as
 * the track's parameters (a held step: that chord's lock), and a key's chord sent with each note's place in it */
static void test_nav_arp(void)
{
    nav_cell_t c[4];
    nav_pick_t pk;
    project_live_t *L;
    uint32_t i;
    fx_reset();
    nav_init(&N, &F_core);
    press(B_SEL);
    tapk(W[2]);                       /* track 3: KEYS */
    release(B_SEL);
    L = &F_prj.live[2];
    CHECK(N.track == 2u);
    tapb(B_ARP);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "CHORD") && streq(c[0].value, "OFF") && streq(c[1].label, "NOTES")
          && streq(c[1].value, "6") && streq(c[2].label, "VOICING") && streq(c[3].label, "INVERT"));
    CHECK(c[0].used && !c[1].used && !c[2].used && !c[3].used);   /* (CHORD OFF: the three it switches off dimmed) */
    /* the knob walks the list's order, not the ids': OFF, IN KEY's five, then MAJ */
    nav_turn(&N, EN_K1, 1);
    CHECK(L->chord == CHD_TRIAD);
    nav_turn(&N, EN_K1, 4);
    CHECK(L->chord == CHD_13TH);
    nav_pick(&N, &pk);
    CHECK(pk.n == NAV_PICK_ROWS && streq(pk.item[pk.sel], "13TH") && streq(pk.item[pk.sel + 1u], "MAJ")
          && streq(pk.group[pk.sel + 1u], "TRIADS") && !pk.group[pk.sel][0] && streq(pk.item[pk.sel - 1u], "11TH"));
    nav_turn(&N, EN_K1, 1);
    CHECK(L->chord == CHD_MAJ);
    nav_turn(&N, EN_K1, 100);
    CHECK(L->chord == CHD_MIN13);
    nav_pick(&N, &pk);
    CHECK(streq(pk.item[pk.sel], "MIN13") && pk.sel == NAV_PICK_ROWS - 1u && streq(pk.group[pk.sel - 4u], "11 + 13"));
    {   /* every chord once in the list, each heading's chords together */
        uint32_t seen = 0, heads = 0;
        for (i = 0; i < CHD_COUNT; i++) {
            seen |= 1u << nav_chord_at(i);
            CHECK(nav_chord_order(nav_chord_at(i)) == i);
        }
        CHECK(seen == (1u << CHD_COUNT) - 1u && nav_chord_at(0) == CHD_OFF);
        for (i = 0; i + NAV_PICK_ROWS <= CHD_COUNT; i += NAV_PICK_ROWS) {
            uint32_t k;
            L->chord = (uint8_t)nav_chord_at(i + NAV_PICK_ROWS / 2u);
            N.pick_val = L->chord;
            nav_pick(&N, &pk);
            for (k = 0; k < pk.n; k++)
                heads += pk.group[k][0] != 0;
        }
        CHECK(heads == 6u);           /* (IN KEY; TRIADS; 6 + 7, 9THS; 9THS, 11 + 13: a window's first row names its own) */
    }
    L->chord = CHD_MIN11;
    nav_cells(&N, c);
    CHECK(streq(c[0].value, "MIN11") && c[1].used && c[2].used && c[3].used);
    nav_turn(&N, EN_K2, -2);
    nav_cells(&N, c);
    CHECK(live_notes(L) == 4u && streq(c[1].value, "4") && live_voicing(L) == CV_CLOSE);
    nav_turn(&N, EN_K3, 1);
    CHECK(live_voicing(L) == CV_SPREAD && live_notes(L) == 4u);
    nav_turn(&N, EN_K2, -9);
    CHECK(live_notes(L) == 1u);
    nav_turn(&N, EN_K2, 9);
    nav_turn(&N, EN_K3, -1);
    CHECK(live_notes(L) == 6u && L->voicing == 0u);
    /* STRUM: the track's parameters; SHAPE dimmed until there is a TIME, MODE until a TIME or a TAPER */
    tapb(B_ARP);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "TIME") && streq(c[1].label, "MODE") && streq(c[2].label, "SHAPE")
          && streq(c[3].label, "HUMAN"));
    CHECK(c[0].used && !c[1].used && !c[2].used && c[3].used && streq(c[1].value, "UP"));
    nav_turn(&N, EN_K1, 3);
    nav_turn(&N, EN_K2, 1);
    nav_cells(&N, c);
    CHECK(F_prj.trk[2].p[PID_STRUM + ST_TIME] > 0 && F_prj.trk[2].p[PID_STRUM + ST_MODE] == STM_DOWN);
    CHECK(c[1].used && c[2].used && streq(c[1].value, "DOWN"));
    /* a held step: the knob locks that chord's strum, the base stays */
    {
        int32_t base = F_prj.trk[2].p[PID_STRUM + ST_TIME];
        tapk(W[0]);
        nav_key(&N, W[0], 1, 100, ms += 50);
        nav_turn(&N, EN_K1, 4);
        nav_cells(&N, c);
        CHECK(c[0].locked);
        nav_key(&N, W[0], 0, 0, ms += 50);
        i = (uint32_t)pattern_lock_find(fx_pat(), 2, 0, PID_STRUM + ST_TIME);
        CHECK((int32_t)i >= 0 && lock_value(fx_pat()->lock[i]) > base && F_prj.trk[2].p[PID_STRUM + ST_TIME] == base);
        CHECK(fx_pat()->mel[2][0].flags & SF_TRIG);
    }
    /* ARP: its four with ARP OFF dimmed; GATE+TAPER: GATE dimmed with it, TAPER live, two blank places */
    tapb(B_ARP);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "ARP") && c[0].used && !c[1].used && !c[2].used && !c[3].used);
    nav_turn(&N, EN_K1, 1);
    nav_cells(&N, c);
    CHECK(L->arp == LA_ON && c[1].used && c[2].used && c[3].used);
    tapb(B_ARP);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "GATE") && c[0].used && streq(c[1].label, "TAPER") && c[1].used && !c[2].label[0]
          && !c[2].used && !c[3].label[0]);
    nav_turn(&N, EN_K1, -200);
    nav_turn(&N, EN_K2, -200);
    CHECK(L->gate == LIVE_GATE_MIN && F_prj.trk[2].p[PID_STRUM + ST_TAPER] == -100);
    L->arp = LA_OFF;
    nav_cells(&N, c);
    CHECK(!c[0].used && c[1].used);
    /* play mode: a key's chord goes to the render with each note's place in it (seq.h seq_live_chord) */
    {
        uint8_t w0;
        tapb(B_SEQ);
        CHECK(!N.stepmode);
        w0 = F_core.seq.live_w;
        nav_key(&N, W[0], 1, 100, ms += 50);
        CHECK(F_core.seq.live_w == (uint8_t)(w0 + 6u));
        for (i = 0; i < 6u; i++) {
            uint32_t e = F_core.seq.live[(uint8_t)(w0 + i) % SEQ_LIVE];
            CHECK((e >> 31) && (e >> 28 & 7u) == i && (e >> 4 & 7u) == 5u && (e & 15u) == 2u && (e >> 22 & 63u) == 2u);
        }
        nav_key(&N, W[0], 0, 0, ms += 50);
        CHECK(F_core.seq.live_w == (uint8_t)(w0 + 12u) && !(F_core.seq.live[(uint8_t)(w0 + 11u) % SEQ_LIVE] >> 31));
        tapb(B_SEQ);
    }
    fx_reset();
    nav_init(&N, &F_core);
}

/* Even a dense pattern can be edited by hand. A GEN preview needs a snapshot for cancel and UNDO. */
static void test_gen_full(void)
{
    static pattern_t keep;
    pattern_t *p;
    uint32_t lane, i;
    fx_reset();
    nav_init(&N, &F_core);
    p = fx_pat();
    for (lane = 0; lane < GROOVE_LANES; lane++)
        for (i = 0; i < GROOVE_MAX_STEPS; i++) {
            step_t *st = pattern_step(p, lane, i);
            st->flags = SF_TRIG;
            st->vel = (uint8_t)(i + 1u);
            st->len = (uint8_t)(64u - i);
            st->micro = (int8_t)((int32_t)(i % 25u) - 12);
            st->prob = (uint8_t)(i + 20u);
            st->ramp = (int8_t)i;
        }
    CHECK(pattern_packed_size(p) > (int)GROOVE_UNDO_BYTES);
    keep = *p;
    tapb(B_EDIT);
    nav_turn(&N, EN_SELECT, NAV_EDIT_GEN3);
    nav_turn(&N, EN_K2, -15);
    CHECK(streq(N.msg[0], "TOO BIG") && streq(N.msg[1], "NO PREVIEW"));
    CHECK(!N.dirty && !F_core.gen_pend && !F_core.undo_len && !memcmp(p, &keep, sizeof keep));
}

void test_nav(void)
{
    pattern_t *p;
    nav_cell_t c[4];
    nav_leds_t l;
    uint32_t kl, i;

    test_gen_full();
    fx_reset();
    nav_init(&N, &F_core);
    p = fx_pat();
    kl = GROOVE_TRACKS;                                /* track 1 (KIT): sound 1's lane */
    CHECK(N.stepmode && N.track == 0u && nav_lane(&N) == kl);

    /* step entry: a tap of white key 3 = step 3 of the kick */
    tapk(W[2]);
    CHECK(p->kit[0][0][2].flags & SF_TRIG);
    tapk(W[2]);
    CHECK(!(p->kit[0][0][2].flags & SF_TRIG));
    /* black key 2: the snare; its lane on the keys */
    tapk(BK[1]);
    CHECK(N.sound[0] == 1u && nav_lane(&N) == kl + 1u);
    /* the pick is an audition: black 3 sounds its lane at the key's velocity, the key's up is its off */
    {
        uint8_t w0 = F_core.seq.live_w;
        uint32_t e;
        nav_key(&N, BK[2], 1, 77, ms += 50);
        e = F_core.seq.live[w0 % SEQ_LIVE];
        CHECK(F_core.seq.live_w == (uint8_t)(w0 + 1u) && (e >> 31));
        CHECK((e >> 22 & 63u) == kl + 2u && (e >> 8 & 127u) == 77u);
        CHECK(N.sound[0] == 2u && kit_trigs(p, 0) == 0u);
        nav_key(&N, BK[2], 0, 0, ms += 50);
        e = F_core.seq.live[(uint8_t)(w0 + 1u) % SEQ_LIVE];
        CHECK(F_core.seq.live_w == (uint8_t)(w0 + 2u) && !(e >> 31) && (e >> 22 & 63u) == kl + 2u);
        tapk(BK[1]);
    }
    tapk(W[4]);
    CHECK((p->kit[0][1][4].flags & SF_TRIG) && !(p->kit[0][0][4].flags & SF_TRIG));
    CHECK(p->kit[0][1][4].vel == 127u);                /* a tapped trig: full velocity, whatever the key's */
    /* the LEDs: the trig lit (the middle level), the selected sound bright */
    nav_leds(&N, &l);
    CHECK((l.mid_keys >> W[4] & 1u) && !(l.dim_keys >> W[4] & 1u) && (l.keys >> BK[1] & 1u) && (l.btn >> B_SEQ & 1u) && (l.btn >> B_SEL & 1u));

    /* p-lock: hold step 7 and turn K1 (SOUND page, bank 1 on a kit: TUNE): a lock and a trig, no toggle on release */
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "TUNE") && streq(c[1].label, "DECAY") && c[0].used);
    nav_key(&N, W[6], 1, 100, ms += 50);
    nav_turn(&N, EN_K1, 3);
    nav_cells(&N, c);
    {
        char want[8];
        params_format(&KIT_TABLES[DRUM_SNARE][0], KIT_TABLES[DRUM_SNARE][0].def + 3, want);
        CHECK(c[0].locked && streq(c[0].value, want));
    }
    nav_key(&N, W[6], 0, 0, ms += 50);
    CHECK((p->kit[0][1][6].flags & SF_TRIG) && (p->kit[0][1][6].flags & SF_LOCKS));
    CHECK(lock_value(p->lock[pattern_lock_find(p, kl + 1u, 6, PID_DRUM)]) == KIT_TABLES[DRUM_SNARE][0].def + 3);
    CHECK(project_base(&F_prj, 0, 1, PID_DRUM) == KIT_TABLES[DRUM_SNARE][0].def);   /* the base did not move */
    nav_leds(&N, &l);                  /* a trig with p-locks lights as a plain trig: the middle level */
    CHECK(!(l.dim_keys >> W[6] & 1u) && (l.mid_keys >> W[6] & 1u) && (l.mid_keys >> W[4] & 1u));
    /* without a held step: the base */
    nav_turn(&N, EN_K1, -2);
    CHECK(project_base(&F_prj, 0, 1, PID_DRUM) == KIT_TABLES[DRUM_SNARE][0].def - 2);
    /* hold the step + SAVE + turn: that lock goes; SAVE released after a turn does not save */
    nav_key(&N, W[6], 1, 100, ms += 50);
    press(B_SAVE);
    nav_turn(&N, EN_K1, 1);
    release(B_SAVE);
    nav_key(&N, W[6], 0, 0, ms += 50);
    CHECK(pattern_lock_find(p, kl + 1u, 6, PID_DRUM) < 0 && !N.want_save);
    CHECK(p->kit[0][1][6].flags & SF_TRIG);
    tapb(B_SAVE);
    CHECK(N.want_save);
    N.want_save = 0;

    /* EDIT page: step options of the selected (last touched) step */
    tapb(B_EDIT);
    CHECK(N.page == PAGE_EDIT);
    nav_cells(&N, c);                                  /* a KIT: ACCENT VEL NOTE LEN MICRO (0.3.11) */
    CHECK(streq(c[0].label, "ACCENT") && streq(c[1].label, "VEL") && streq(c[2].label, "NOTE LEN")
          && streq(c[3].label, "MICRO"));
    nav_turn(&N, EN_K2, -20);                          /* VEL of step 7 */
    CHECK(p->kit[0][1][6].vel == 80);
    nav_turn(&N, EN_K1, 1);
    CHECK(p->kit[0][1][6].flags & SF_ACCENT);
    nav_turn(&N, EN_K1, -1);
    CHECK(!(p->kit[0][1][6].flags & SF_ACCENT));
    nav_turn(&N, EN_SELECT, 1);                        /* bank 2: PROB COND RATCH RAMP */
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "PROB") && streq(c[3].label, "RAMP") && !c[3].used);   /* (x1: nothing to ramp over) */
    nav_turn(&N, EN_K4, 4);
    CHECK(p->kit[0][1][6].ramp == 0);
    nav_turn(&N, EN_K3, 3);
    CHECK(step_ratchet(&p->kit[0][1][6]) == 4u);
    nav_turn(&N, EN_K4, 4);
    nav_cells(&N, c);
    CHECK(p->kit[0][1][6].ramp == 20 && c[3].used);
    nav_turn(&N, EN_K4, -4);
    nav_turn(&N, EN_K2, (int32_t)COND_AB);             /* 1:2 */
    nav_cells(&N, c);
    CHECK(streq(c[1].value, "1:2") && streq(c[2].value, "x4"));
    tapb(B_EDIT);                                      /* a KIT goes straight to GEN, with stable bank IDs */
    CHECK(N.bank[PAGE_EDIT] == NAV_EDIT_GEN && nav_bank(&N) == 2u && nav_banks(&N) == 5u);
    tapb(B_EDIT);
    CHECK(N.bank[PAGE_EDIT] == 0u);

    /* UNDO (HOME + black 5): back to before the last gesture (the cond / ratchet turns) */
    press(B_HOME);
    tapk(BK[HK_UNDO]);
    release(B_HOME);
    CHECK(step_ratchet(&p->kit[0][1][6]) == 1u && p->kit[0][1][6].cond == COND_NONE);

    /* GEN (EDIT 3-5): a turn plays a preview; SAVE commits it (no save) and UNDO takes the commit back; leaving with
     * one pending puts the lane back; a step tapped by hand keeps the preview; with none pending SAVE saves */
    {
        static pattern_t keep;
        uint32_t gl = nav_lane(&N), n0 = lane_trigs(gl);
        keep = *core_pat(&F_core);
        N.want_save = N.save_wait = 0;
        nav_turn(&N, EN_SELECT, (int32_t)NAV_EDIT_GEN - 1);
        nav_turn(&N, EN_K2, 1);                        /* EUCLID HITS 5 -> 6: a preview */
        CHECK(F_core.gen_pend && lane_trigs(gl) == 6u);
        tapb(B_SAVE);
        CHECK(!F_core.gen_pend && streq(N.msg[0], "COMMITTED") && !N.want_save && !N.save_wait);
        press(B_HOME);                                 /* UNDO: the commit taken back */
        tapk(BK[HK_UNDO]);
        release(B_HOME);
        CHECK(lane_trigs(gl) == n0);
        nav_turn(&N, EN_K2, 1);                        /* 7 (the values stay), pending */
        CHECK(F_core.gen_pend && lane_trigs(gl) == 7u);
        nav_turn(&N, EN_SELECT, 1);                    /* (GEN 2: the same visit, still pending) */
        nav_frame(&N);
        CHECK(F_core.gen_pend && lane_trigs(gl) == 7u);
        nav_turn(&N, EN_SELECT, -2);                   /* PROB: left, the preview goes back */
        nav_frame(&N);
        CHECK(!F_core.gen_pend && lane_trigs(gl) == n0 && streq(N.msg[0], "NOT COMMITTED"));
        nav_turn(&N, EN_SELECT, 1);
        nav_turn(&N, EN_K2, 1);                        /* (a new visit: HITS 5 -> 6) */
        CHECK(F_core.gen_pend && lane_trigs(gl) == 6u);
        tapk(W[1]);                                    /* a step by hand: the preview stays, committed */
        CHECK(!F_core.gen_pend && lane_trigs(gl) == 7u);
        nav_turn(&N, EN_SELECT, -2);
        nav_frame(&N);
        CHECK(lane_trigs(gl) == 7u);
        nav_turn(&N, EN_SELECT, 2);
        tapb(B_SAVE);                                  /* nothing pending: SAVE is the project's */
        CHECK(N.want_save || N.save_wait);
        N.want_save = N.save_wait = 0;
        nav_turn(&N, EN_SELECT, -(int32_t)NAV_EDIT_GEN);   /* (back to the first bank) */
        nav_frame(&N);
        *core_pat(&F_core) = keep;                     /* (the pattern as the tests below expect it) */
    }

    /* 0.5.4: GEN 1's TYPE MAP and BREAK write the KIT's kick, snare and hat lanes (the selected sound its own part):
     * a preview SAVE commits and one UNDO takes back whole; leaving or UNDO with one pending puts all three back */
    {
        static pattern_t keep;
        uint8_t to[GP_COUNT];
        uint32_t gl = nav_lane(&N), i, part = core_gen_parts(&F_core, N.track, gl, to);
        keep = *core_pat(&F_core);
        CHECK(to[part] == gl && to[GP_KICK] < GROOVE_LANES && to[GP_SNARE] < GROOVE_LANES && to[GP_HATS] < GROOVE_LANES);
        CHECK(to[0] != to[1] && to[1] != to[2] && to[0] != to[2]);
        nav_turn(&N, EN_SELECT, (int32_t)NAV_EDIT_GEN - 1);
        nav_turn(&N, EN_K1, (int32_t)GT_MAP);          /* TYPE MAP: X Y DENSITY at once (50 50 50 %) */
        nav_cells(&N, c);
        CHECK(F_core.gen_pend && streq(c[0].value, "MAP") && streq(c[1].label, "X") && streq(c[3].label, "DENSITY"));
        for (i = 0; i < GP_COUNT; i++)
            CHECK(lane_trigs(to[i]) > 0u);
        tapb(B_SAVE);
        CHECK(!F_core.gen_pend && streq(N.msg[0], "COMMITTED"));
        press(B_HOME);                                 /* one UNDO: all three lanes back */
        tapk(BK[HK_UNDO]);
        release(B_HOME);
        CHECK(!memcmp(core_pat(&F_core), &keep, sizeof keep));
        nav_turn(&N, EN_K1, 1);                        /* BREAK: STYLE BUSY GHOST, BOOM's backbeat on the snare */
        nav_cells(&N, c);
        CHECK(F_core.gen_pend && streq(c[0].value, "BREAK") && streq(c[1].value, "BOOM") && streq(c[3].label, "GHOST"));
        CHECK(pattern_step_c(core_pat(&F_core), to[GP_SNARE], 4)->flags & SF_TRIG);
        CHECK(!(pattern_step_c(core_pat(&F_core), to[GP_KICK], 4)->flags & SF_TRIG));
        nav_turn(&N, EN_K2, 2);                        /* STYLE HALF: the snare on 3 */
        CHECK(pattern_step_c(core_pat(&F_core), to[GP_SNARE], 8)->flags & SF_TRIG);
        nav_turn(&N, EN_SELECT, -2);                   /* left: all three back */
        nav_frame(&N);
        CHECK(!F_core.gen_pend && streq(N.msg[0], "NOT COMMITTED") && !memcmp(core_pat(&F_core), &keep, sizeof keep));
        nav_turn(&N, EN_SELECT, 2);                    /* a new visit: TYPE EUCLID; MAP again, then UNDO pending */
        nav_turn(&N, EN_K1, (int32_t)GT_MAP);
        CHECK(F_core.gen_pend && memcmp(core_pat(&F_core), &keep, sizeof keep));
        press(B_HOME);
        tapk(BK[HK_UNDO]);
        release(B_HOME);
        CHECK(!F_core.gen_pend && !memcmp(core_pat(&F_core), &keep, sizeof keep));
        nav_turn(&N, EN_SELECT, 2);                    /* GEN 3 HATS: only the selected lane */
        nav_cells(&N, c);
        CHECK(streq(c[0].label, "STRONG") && streq(c[0].value, "100"));
        CHECK(streq(c[1].label, "SOFT") && streq(c[1].value, "70"));
        CHECK(streq(c[2].label, "GHOST") && streq(c[2].value, "OFF"));
        CHECK(streq(c[3].label, "ACCENT") && c[0].used && c[1].used && c[2].used && c[3].used);
        nav_turn(&N, EN_K1, 150);
        nav_turn(&N, EN_K2, -150);
        CHECK(F_core.gen_pend && lane_trigs(gl) == 8u);
        CHECK(pattern_step_c(p, gl, 0)->vel == 127u && pattern_step_c(p, gl, 2)->vel == 1u);
        nav_turn(&N, EN_K3, 35);
        CHECK(lane_trigs(gl) == 16u && pattern_step_c(p, gl, 1)->vel == 35u);
        nav_turn(&N, EN_K4, 1);                        /* ACCENT is independent */
        CHECK((pattern_step_c(p, gl, 0)->flags & SF_ACCENT) && !(pattern_step_c(p, gl, 1)->flags & SF_ACCENT));
        tapb(B_SAVE);
        CHECK(!F_core.gen_pend && streq(N.msg[0], "COMMITTED"));
        CHECK(!core_undo(&F_core) && !memcmp(p, &keep, sizeof keep));
        nav_turn(&N, EN_K3, -100);
        CHECK(F_core.gen_pend && lane_trigs(gl) == 8u);
        nav_turn(&N, EN_ALGO, 1);                     /* no nav_frame before the next turn: cancel the KIT preview */
        nav_turn(&N, EN_K1, 1);
        CHECK(F_core.gen_pend && !memcmp(p->kit, keep.kit, sizeof p->kit));
        nav_turn(&N, EN_ALGO, -1);
        nav_frame(&N);
        CHECK(!F_core.gen_pend && !memcmp(p, &keep, sizeof keep));
        nav_turn(&N, EN_SELECT, -4);
        nav_frame(&N);
        *core_pat(&F_core) = keep;
    }

    /* CLEAR TRACK (HOME + black 7), then UNDO: the kit's lanes back with their locks */
    CHECK(core_lock_set(&F_core, kl + 1u, 4, PID_DRUM, 5) == 0);
    N.dirty = 0;
    press(B_HOME);
    tapk(BK[HK_CLEAR]);
    release(B_HOME);
    CHECK(kit_trigs(p, 0) == 0u && pattern_lock_count(p, kl + 1u, -1) == 0u && N.dirty);
    press(B_HOME);
    tapk(BK[HK_UNDO]);
    release(B_HOME);
    CHECK(kit_trigs(p, 0) == 2u && lock_value(p->lock[pattern_lock_find(p, kl + 1u, 4, PID_DRUM)]) == 5);
    /* CLEAR PATTERN (HOME + black 9): every lane, the locks, the step-FX lane; the lengths, swings and the
     * sounds stay; UNDO brings it all back */
    fx_trig(1, 3, 90);
    p->trk[1].len = 24;
    p->trk[1].swing = 60;
    p->sfx[2].id = 1;
    p->sfx[2].len = 4;
    {
        int32_t base = project_base(&F_prj, 0, 1, PID_DRUM);
        N.dirty = 0;
        press(B_HOME);
        tapk(BK[HK_CLEAR_PAT]);
        nav_leds(&N, &l);
        release(B_HOME);
        CHECK(l.dim_keys >> BK[HK_CLEAR_PAT] & 1u);
        CHECK(kit_trigs(p, 0) == 0u && !(p->mel[1][3].flags & SF_TRIG) && p->nlock == 0u && pattern_sfx_count(p) == 0u);
        CHECK(p->trk[1].len == 24u && p->trk[1].swing == 60u && project_base(&F_prj, 0, 1, PID_DRUM) == base);
        CHECK(N.dirty && streq(N.msg[0], "CLEAR") && streq(N.msg[1], "PATTERN"));
    }
    press(B_HOME);
    tapk(BK[HK_UNDO]);
    release(B_HOME);
    CHECK(kit_trigs(p, 0) == 2u && (p->mel[1][3].flags & SF_TRIG) && pattern_sfx_count(p) == 1u);
    CHECK(lock_value(p->lock[pattern_lock_find(p, kl + 1u, 4, PID_DRUM)]) == 5);
    /* QUANTIZE (HOME + black 10): OFF says so and does nothing; on 1/4 the snare's step 7 goes to step 5, where the
     * louder trig stays; UNDO brings it back */
    F_prj.quant = QG_OFF;
    press(B_HOME);
    tapk(BK[HK_QUANT]);
    release(B_HOME);
    CHECK(streq(N.msg[0], "QUANT OFF") && (p->kit[0][1][6].flags & SF_TRIG));
    F_prj.quant = QG_4;
    N.dirty = 0;
    press(B_HOME);
    tapk(BK[HK_QUANT]);
    release(B_HOME);
    CHECK(streq(N.msg[0], "QUANTIZE") && streq(N.msg[1], "1/4") && N.dirty);
    CHECK(!(p->kit[0][1][6].flags & SF_TRIG) && (p->kit[0][1][4].flags & SF_TRIG) && p->kit[0][1][4].vel == 127u);
    press(B_HOME);
    tapk(BK[HK_UNDO]);
    release(B_HOME);
    CHECK((p->kit[0][1][6].flags & SF_TRIG) && (p->kit[0][1][4].flags & SF_TRIG));
    /* a held step only: step 7 (alone) moves; letting it go after does not toggle it */
    p->kit[0][1][4].flags = (uint8_t)(p->kit[0][1][4].flags & ~SF_TRIG);
    nav_key(&N, W[6], 1, 100, ms += 50);
    press(B_HOME);
    tapk(BK[HK_QUANT]);
    release(B_HOME);
    nav_key(&N, W[6], 0, 0, ms += 50);
    CHECK((p->kit[0][1][4].flags & SF_TRIG) && !(p->kit[0][1][6].flags & SF_TRIG));
    press(B_HOME);
    tapk(BK[HK_UNDO]);
    release(B_HOME);
    p->kit[0][1][4].flags |= SF_TRIG;
    CHECK((p->kit[0][1][6].flags & SF_TRIG) && (p->kit[0][1][4].flags & SF_TRIG));
    F_prj.quant = QG_16;
    p->trk[1].len = 16;                                /* (back as it was for what follows) */
    p->trk[1].swing = 0;
    pattern_sfx_clear(p);
    p->mel[1][3].flags = (uint8_t)(p->mel[1][3].flags & ~SF_TRIG);

    /* HOME: mutes on white 1-12 (13-16 nothing); HOME + OCT- the SOLO page (white 1-12 solo; OCT+ back), FILL */
    press(B_HOME);
    tapk(W[1]);
    tapk(W[11]);
    CHECK(F_core.seq.want[SM_MUTE] == (2u | 1u << 11));
    tapk(W[11]);
    tapk(W[12]);                      /* (no track 13) */
    CHECK(F_core.seq.want[SM_MUTE] == 2u && F_core.seq.want[SM_SOLO] == 0u);
    press(B_OCTDN);
    release(B_OCTDN);
    CHECK(N.home_page == NH_SOLO);
    tapk(W[2]);
    nav_leds(&N, &l);
    CHECK((l.keys >> W[2] & 1u) && !(l.keys >> W[1] & 1u) && (l.btn >> B_OCTUP & 1u) && !(l.btn >> B_OCTDN & 1u));
    press(B_OCTUP);
    release(B_OCTUP);
    CHECK(N.home_page == NH_HOME);
    tapk(BK[HK_FILL]);
    nav_leds(&N, &l);
    release(B_HOME);
    CHECK(F_core.seq.want[SM_MUTE] == 2u && F_core.seq.want[SM_SOLO] == 4u && F_core.seq.fill);
    /* track 3 soloed: the mute keys show what is heard: only track 3's lit, the others dark (track 2's mute too) */
    CHECK(!(l.dim_keys >> W[1] & 1u) && !(l.keys >> W[1] & 1u) && !(l.keys >> W[0] & 1u) && !(l.dim_keys >> W[0] & 1u));
    CHECK((l.keys >> W[2] & 1u) && (l.btn >> B_HOME & 1u));
    /* (white 13-16: the pattern's bank, A lit, B C D dim; black 10 and 11, QUANTIZE and RESET ALL, dim) */
    CHECK((l.keys >> W[12] & 1u) && (l.dim_keys >> W[13] & 1u) && (l.dim_keys >> W[15] & 1u)
          && (l.dim_keys >> BK[HK_QUANT] & 1u) && (l.dim_keys >> BK[HK_RESET] & 1u));
    CHECK((l.btn >> B_OCTDN & 1u) && (l.btn >> B_OCTUP & 1u));   /* (SOLO one way, SOUNDS the other) */
    press(B_HOME);
    press(B_OCTDN);
    release(B_OCTDN);
    tapk(W[2]);                       /* the solo off: on the mutes again, playing lit, the muted track 2 dim */
    press(B_OCTUP);
    release(B_OCTUP);
    nav_leds(&N, &l);
    CHECK((l.dim_keys >> W[1] & 1u) && (l.keys >> W[0] & 1u) && (l.keys >> W[2] & 1u));
    press(B_OCTDN);
    release(B_OCTDN);
    tapk(W[2]);
    release(B_HOME);
    CHECK(N.home_page == NH_HOME && F_core.seq.want[SM_SOLO] == 4u);
    /* HOME + K1: the tempo; HOME + TAP x3 at 500 ms: 120 */
    press(B_HOME);
    nav_turn(&N, EN_K1, 5);
    CHECK(F_prj.bpm == 125u);
    for (i = 0; i < 3u; i++) {
        nav_key(&N, BK[HK_TAP], 1, 100, ms += 500);
        nav_key(&N, BK[HK_TAP], 0, 0, ms);
    }
    CHECK(F_prj.bpm == 120u);
    release(B_HOME);

    /* copy the page, go to pattern 2 (PRESETS, stopped: at once), paste it there */
    press(B_HOME);
    tapk(BK[HK_COPY]);
    release(B_HOME);
    nav_turn(&N, EN_PRESET, 1);
    CHECK(F_core.pat_cur == 1u);
    p = fx_pat();
    CHECK(!(p->kit[0][1][4].flags & SF_TRIG));
    press(B_HOME);
    tapk(BK[HK_PASTE]);
    release(B_HOME);
    CHECK(p->kit[0][1][4].flags & SF_TRIG);
    nav_turn(&N, EN_PRESET, -1);
    CHECK(F_core.pat_cur == 0u && (fx_pat()->kit[0][1][6].flags & SF_TRIG));
    p = fx_pat();

    /* the track's length (GLOBAL's first bank, TRACK, since the MIXER took MIX: 0.3.11) and the step pages */
    tapb(B_GLO);
    CHECK(N.bank[PAGE_GLO] == NAV_GLO_TRACK && NAV_GLO_TRACK == 0u);
    nav_turn(&N, EN_K1, 16);
    CHECK(p->trk[0].len == 32u);
    tapb(B_OCTUP);
    CHECK(N.steppage == 1u);
    tapk(W[0]);
    CHECK(p->kit[0][1][16].flags & SF_TRIG);
    tapb(B_OCTUP);
    CHECK(N.steppage == 1u);                           /* (32 steps: two pages) */
    tapb(B_OCTDN);

    /* RESET (K2) beside LEN, SCOPE (K4: TRACK, ALL) on the TRACK bank (0.3.2) */
    CHECK(nav_slot(&N, 1).kind == NV_TRACK && nav_slot(&N, 1).id == TV_RESET && nav_slot(&N, 3).id == GV_SCOPE);
    nav_turn(&N, EN_K2, 5);
    CHECK(p->trk[0].reset == 5u && p->trk[1].reset == 0u);
    nav_turn(&N, EN_K2, -9);
    CHECK(p->trk[0].reset == 0u);
    nav_turn(&N, EN_K4, 1);
    CHECK(F_prj.scope == SCOPE_ALL);
    {
        nav_cell_t cl[4];
        nav_cells(&N, cl);
        CHECK(streq(cl[0].label, "ALL LEN") && streq(cl[1].label, "ALL RST") && streq(cl[1].value, "OFF")
              && streq(cl[3].value, "ALL"));
    }
    nav_turn(&N, EN_K2, 16);
    nav_turn(&N, EN_K1, -1);                           /* (every track: the selected one's 31) */
    CHECK(p->trk[0].reset == 16u && p->trk[7].reset == 16u && p->trk[11].len == 31u && p->trk[0].len == 31u);
    nav_turn(&N, EN_K2, -20);
    nav_turn(&N, EN_K1, 1);
    nav_turn(&N, EN_K4, -1);
    CHECK(F_prj.scope == SCOPE_TRACK && p->trk[5].reset == 0u && p->trk[5].len == 32u);
    for (i = 1; i < GROOVE_TRACKS; i++)
        p->trk[i].len = 16;

    /* SPEED (0.3.8; 0.3.11: the TRACK bank's K3, beside LEN and RESET): along the knob's order (7 choices: a
     * picklist); SCOPE ALL: every track's speed */
    CHECK(N.bank[PAGE_GLO] == NAV_GLO_TRACK && nav_slot(&N, 2).kind == NV_TRACK && nav_slot(&N, 2).id == TV_SPEED);
    nav_turn(&N, EN_K3, 2);                            /* 1x -> 3/2x -> 2x */
    CHECK(p->trk[0].speed == SPD_2 && p->trk[1].speed == SPD_1);
    {
        nav_cell_t cl[4];
        nav_pick_t pk;
        nav_cells(&N, cl);
        nav_pick(&N, &pk);
        CHECK(streq(cl[2].label, "SPEED") && streq(cl[2].value, "2x") && streq(cl[0].label, "LEN") && cl[3].used);
        CHECK(pk.n >= 3u && !strcmp(pk.item[pk.sel], "2x"));
    }
    nav_turn(&N, EN_K3, 5);                            /* (its end) */
    CHECK(p->trk[0].speed == SPD_2);
    nav_turn(&N, EN_K3, -9);
    CHECK(p->trk[0].speed == SPD_1_8);
    nav_turn(&N, EN_K3, 3);
    CHECK(p->trk[0].speed == SPD_3_4);
    nav_turn(&N, EN_K3, 1);
    CHECK(p->trk[0].speed == SPD_1);
    F_prj.scope = SCOPE_ALL;
    nav_turn(&N, EN_K3, -2);
    {
        nav_cell_t cl[4];
        nav_cells(&N, cl);
        CHECK(streq(cl[2].label, "ALL SPD") && streq(cl[2].value, "1/2x"));
    }
    CHECK(p->trk[0].speed == SPD_1_2 && p->trk[11].speed == SPD_1_2 && pattern_master_len(p) == 64u);
    nav_turn(&N, EN_K3, 2);
    F_prj.scope = SCOPE_TRACK;
    CHECK(p->trk[7].speed == SPD_1 && p->trk[0].len == 32u && p->trk[1].len == 16u);
    /* the time signature (0.3.8; 0.3.11: the KEY+TIME bank, SCALE ROOT BEATS UNIT): a new one keeps the whole bars,
     * UNDO brings them back */
    N.bank[PAGE_GLO] = NAV_GLO_KEYTIME;
    {
        nav_cell_t cl[4];
        nav_cells(&N, cl);
        CHECK(streq(cl[0].label, "SCALE") && streq(cl[1].label, "ROOT") && streq(cl[2].label, "BEATS")
              && streq(cl[2].value, "4") && streq(cl[3].label, "UNIT") && streq(cl[3].value, "4"));
    }
    p->trk[3].len = 10, p->trk[2].reset = 16;
    N.undo_armed = 1;
    nav_turn(&N, EN_K3, -1);                           /* 4/4 -> 3/4: 2 bars stay 2 bars, 1 stays 1; 10 was no bar */
    CHECK(p->beats == 3u && pattern_bar(p) == 12u && p->trk[0].len == 24u && p->trk[1].len == 12u
          && p->trk[3].len == 10u && p->trk[2].reset == 12u);
    CHECK(core_undo(&F_core) == 0 && pattern_bar(p) == 16u && p->trk[0].len == 32u && p->trk[1].len == 16u
          && p->trk[2].reset == 16u);
    nav_turn(&N, EN_K4, 1);                            /* 4/8: a bar of 8 */
    CHECK(p->unit == SIG_8 && p->trk[0].len == 16u && p->trk[1].len == 8u);
    nav_turn(&N, EN_K3, 3);                            /* 7/8: 14 */
    CHECK(pattern_bar(p) == 14u && p->trk[0].len == 28u && p->trk[1].len == 14u);
    nav_turn(&N, EN_K4, -1);                           /* 7/4: 28 */
    CHECK(pattern_bar(p) == 28u && p->trk[0].len == 56u && p->trk[1].len == 28u);
    nav_turn(&N, EN_K3, 9);                            /* 16/4: 64, the most: 2 bars do not fit, 1 does */
    CHECK(pattern_bar(p) == 64u && p->trk[0].len == 64u && p->trk[1].len == 64u);
    nav_turn(&N, EN_K3, -12);                          /* back to 4/4: a bar each */
    nav_turn(&N, EN_K4, 5);                            /* (UNIT's end: 16) */
    CHECK(p->unit == SIG_16 && pattern_bar(p) == 4u && p->trk[0].len == 4u);
    nav_turn(&N, EN_K4, -2);
    CHECK(pattern_sig_plain(p) && p->trk[0].len == 16u && p->trk[1].len == 16u && p->trk[3].len == 10u);
    p->trk[0].len = 32, p->trk[3].len = 16, p->trk[2].reset = 0;

    N.bank[PAGE_GLO] = NAV_GLO_TRACK;
    /* the engine (the ENGINE bank after TRACK, K1): a third KIT is refused */
    nav_turn(&N, EN_SELECT, 1);
    CHECK(N.bank[PAGE_GLO] == NAV_GLO_ENGINE);
    nav_turn(&N, EN_ALGO, 4);
    CHECK(N.track == 4u && F_core.sel_track == 4u);
    nav_turn(&N, EN_K1, 3);                            /* the grouped list's order: FM2 -> HORN -> STRINGS ->
                                                        * ENSEMBLE, under the cursor only (browse, then confirm;
                                                        * WAVETABLE, between FM2 and HORN, went in 0.5.2) */
    CHECK(F_prj.trk[4].engine == ENG_FM2 && N.br == NB_ENGINE);
    {
        nav_pick_t pk;
        uint32_t i, heads = 0;
        nav_pick(&N, &pk);
        CHECK(pk.n == NAV_PICK_ROWS && !strcmp(pk.item[pk.sel], "ENSEMBLE") && streq(pk.hint, "SEL/KEY = OK"));
        for (i = 0; i < pk.n; i++)
            heads += pk.group[i][0] != 0;
        CHECK(heads >= 2u);                            /* (SYNTH, ORCH: headings over their engines) */
    }
    nav_turn(&N, EN_K1, -5);                           /* ENSEMBLE -> STRINGS HORN FM2 VA MALLETS */
    CHECK(F_prj.trk[4].engine == ENG_FM2);
    tapb(B_GLO);                                       /* the page's button confirms (its bank stays) */
    CHECK(F_prj.trk[4].engine == ENG_MALLETS && !N.br && N.page == PAGE_GLO && N.bank[PAGE_GLO] == NAV_GLO_ENGINE);
    nav_turn(&N, EN_K1, -15);                          /* -> KIT (the list's first) */
    tapk(W[5]);                                        /* a white key confirms (no trig) */
    CHECK(F_prj.trk[4].engine == ENG_KIT && !N.br && !(pattern_step_c(fx_pat(), nav_lane(&N), 5)->flags & SF_TRIG));
    nav_turn(&N, EN_ALGO, 1);
    nav_turn(&N, EN_K1, -12);
    tapb(B_GLO);
    CHECK(F_prj.trk[5].engine == ENG_STRINGS && streq(N.msg[0], "KIT SLOTS FULL"));   /* (refused: it stays) */

    /* play mode on a melodic track: notes on the keys, in key */
    nav_turn(&N, EN_ALGO, -3);                         /* track 3 (KEYS) */
    tapb(B_SEQ);
    CHECK(!N.stepmode);
    {
        uint8_t w0 = F_core.seq.live_w;
        nav_key(&N, 7, 1, 90, ms += 10);               /* key 7: C4 */
        CHECK(F_core.seq.live_w == (uint8_t)(w0 + 1u) && F_prj.trk[2].note == 60u);
        nav_key(&N, 7, 0, 0, ms += 10);
        F_prj.scale = SCALE_MAJOR;
        nav_key(&N, 8, 1, 90, ms += 10);               /* C#4 in C major: C4 */
        CHECK(F_prj.trk[2].note == 60u);
        nav_key(&N, 8, 0, 0, ms += 10);
        tapb(B_OCTUP);
        nav_key(&N, 7, 1, 90, ms += 10);
        CHECK(F_prj.trk[2].note == 72u);
        nav_key(&N, 7, 0, 0, ms += 10);
    }
    /* REC + playing: a played note lands on the step playing (REC pressed while playing: at once, no count-in) */
    tapb(B_PLAY);
    tapb(B_REC);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
    CHECK(F_core.seq.tp.playing && N.rec);
    nav_leds(&N, &l);                  /* PLAY: red while recording, green while only playing */
    CHECK((l.btn >> B_PLAY & 1u) && !(l.btn & LED_PLAY_GREEN));
    tapb(B_REC);
    nav_leds(&N, &l);
    CHECK(!(l.btn >> B_PLAY & 1u) && (l.btn & LED_PLAY_GREEN) && !(l.dim_btn >> B_PLAY & 1u));
    tapb(B_REC);
    nav_key(&N, 7, 1, 90, ms += 10);
    nav_key(&N, 7, 0, 0, ms += 10);
    CHECK((fx_pat()->mel[2][0].flags & SF_TRIG) && fx_pat()->note[2][0][0] == 72u);
    /* ARP page on the melodic track (0.4.2: four banks, each a section): CHORD, STRUM (the track's parameters),
     * ARP, GATE+TAPER (a step's own chord and arp come from live record, and play back; the page edits neither) */
    tapb(B_ARP);
    CHECK(nav_banks(&N) == NAV_ARP_BANKS && NAV_ARP_BANKS == 5u && nav_slot(&N, 0).kind == NV_LIVE);
    CHECK(nav_slot(&N, 0).id == LV_CHORD && nav_slot(&N, 1).id == LV_NOTES && nav_slot(&N, 2).id == LV_VOICING
          && nav_slot(&N, 3).id == LV_INVERT);
    tapb(B_ARP);
    for (i = 0; i < 4u; i++)
        CHECK(nav_slot(&N, i).kind == NV_PARAM && nav_slot(&N, i).id == PID_STRUM + i);
    tapb(B_ARP);
    CHECK(nav_slot(&N, 0).kind == NV_LIVE && nav_slot(&N, 0).id == LV_ARP && nav_slot(&N, 1).id == LV_MODE
          && nav_slot(&N, 2).id == LV_RATE && nav_slot(&N, 3).id == LV_OCT);
    nav_turn(&N, EN_K3, 2);
    CHECK(fx_pat()->note[2][0][1] == GROOVE_NOTE_NONE && F_prj.live[2].rate == AR_32);
    tapb(B_ARP);
    CHECK(nav_slot(&N, 0).kind == NV_LIVE && nav_slot(&N, 0).id == LV_GATE && nav_slot(&N, 1).kind == NV_PARAM
          && nav_slot(&N, 1).id == PID_STRUM + ST_TAPER && nav_slot(&N, 2).kind == NV_NONE
          && nav_slot(&N, 3).kind == NV_NONE);
    tapb(B_ARP);                      /* (0.5.5) FOLLOW: FOLLOW FIT, two blank places */
    CHECK(nav_slot(&N, 0).kind == NV_PARAM && nav_slot(&N, 0).id == PID_FOLLOW && nav_slot(&N, 1).kind == NV_PARAM
          && nav_slot(&N, 1).id == PID_FIT && nav_slot(&N, 2).kind == NV_NONE && nav_slot(&N, 3).kind == NV_NONE);
    tapb(B_ARP);
    CHECK(nav_bank(&N) == 0u);
    /* REC + playing + a knob on a param page: a lock on the step playing */
    tapb(B_SEL);
    nav_turn(&N, EN_K1, 2);
    CHECK(pattern_lock_find(fx_pat(), 2, 0, PID_ENGINE) >= 0);
    /* GLO again and again: the next section's first bank (TRACK > SONG > MASTER > CHAIN > DEVICE, then round); SELECT
     * walks every bank */
    tapb(B_GLO);
    N.bank[PAGE_GLO] = NAV_GLO_LOFI;
    tapb(B_GLO);
    CHECK(N.page == PAGE_GLO && N.bank[PAGE_GLO] == NAV_GLO_TEMPO);
    tapb(B_GLO);
    CHECK(N.bank[PAGE_GLO] == NAV_GLO_MASTER0);
    nav_turn(&N, EN_SELECT, 3);       /* (from inside a section too: MASTER 2's second bank) */
    tapb(B_GLO);
    CHECK(N.bank[PAGE_GLO] == NAV_GLO_CHAIN);
    tapb(B_GLO);
    CHECK(N.bank[PAGE_GLO] == NAV_GLO_DEVICE && NAV_GLO_DEVICE == NAV_GLO_BANKS - 1u);
    tapb(B_GLO);
    CHECK(N.bank[PAGE_GLO] == NAV_GLO_TRACK);
    CHECK(nav_page_sections(PAGE_ENV, 0) == 0x55u && nav_page_sections(PAGE_FX, 0) == 0x55u   /* (ENV: + PITCH ENV) */
          && nav_page_sections(PAGE_SOUND, 0) == (1u | 1u << NAV_SND_TUNE));
    /* GROOVE: SWING, TRK SWING, QUANT (a picklist: 4 choices), STRENGTH (dimmed while QUANT is OFF) */
    nav_turn(&N, EN_SELECT, (int32_t)NAV_GLO_GROOVE);
    nav_cells(&N, c);
    CHECK(streq(c[0].label, "SWING") && streq(c[1].label, "TRK SWING") && streq(c[1].value, "GLB"));
    CHECK(streq(c[2].label, "QUANT") && streq(c[2].value, "1/16") && streq(c[3].label, "STRENGTH")
          && streq(c[3].value, "100%") && c[3].used);
    nav_turn(&N, EN_K2, 11);          /* (49 stands for GLB: 60) */
    CHECK(fx_pat()->trk[N.track].swing == 60u);
    nav_turn(&N, EN_K2, -30);
    CHECK(fx_pat()->trk[N.track].swing == 0u);
    nav_turn(&N, EN_K3, 2);
    nav_turn(&N, EN_K4, -40);
    {
        nav_pick_t pk;
        nav_pick(&N, &pk);
        CHECK(pk.n == 4u && pk.sel == 3u && streq(pk.item[3], "1/4") && streq(pk.title, "QUANT") && !pk.hint[0]);
        /* a live list stays up NAV_PICK_MS by the clock, however often the input is polled between frames */
        nav_time(&N, ms += 1000);
        for (i = 0; i < 300u; i++)
            nav_frame(&N);
        nav_pick(&N, &pk);
        CHECK(pk.n == 4u);
        nav_time(&N, ms += 600);
        nav_frame(&N);
        nav_pick(&N, &pk);
        CHECK(pk.n == 0u);
    }
    CHECK(F_prj.quant == QG_4 && F_prj.rec.qstr == 60u);
    nav_turn(&N, EN_K3, -3);
    nav_cells(&N, c);
    CHECK(F_prj.quant == QG_OFF && !c[3].used && streq(c[3].value, "60%"));
    nav_turn(&N, EN_K3, 3);
    /* TEMPO, the bank before it: BPM, CLICK, the click's LEVEL (dimmed while CLICK is OFF), COUNT-IN */
    nav_turn(&N, EN_SELECT, -1);
    nav_cells(&N, c);
    CHECK(N.bank[PAGE_GLO] == NAV_GLO_TEMPO && streq(c[0].label, "BPM") && streq(c[1].label, "CLICK")
          && streq(c[1].value, "REC ONLY") && streq(c[2].label, "LEVEL") && c[2].used
          && streq(c[3].label, "COUNT-IN") && streq(c[3].value, "1 BAR"));
    nav_turn(&N, EN_K4, 1);
    nav_turn(&N, EN_K2, -5);
    nav_cells(&N, c);
    CHECK(F_prj.rec.click == CK_OFF && !c[2].used);
    nav_turn(&N, EN_K2, 5);
    nav_turn(&N, EN_K3, 100);
    CHECK(F_prj.rec.click == CK_ALWAYS && F_prj.rec.click_lvl == 100u && F_prj.rec.count_in == CI_2BARS);
    /* CPU MODE alone on the DEVICE bank, the last: the device's setting (the core's, which the app saves), not the
     * project's; the other three places are blank, not knobs */
    {
        uint8_t was = N.dirty;
        N.bank[PAGE_GLO] = NAV_GLO_DEVICE;
        N.dirty = 0;
        F_core.cpu_mode = CORE_CPU_POWER;
        nav_cells(&N, c);
        CHECK(streq(c[0].label, "CPU MODE") && streq(c[0].value, "POWER") && c[0].used);
        CHECK(nav_slot(&N, 1).kind == NV_NONE && !c[1].used && !c[1].label[0] && !c[1].value[0] && !c[3].label[0]);
        nav_turn(&N, EN_K1, 1);
        nav_cells(&N, c);
        CHECK(F_core.cpu_mode == CORE_CPU_LOWLAT && streq(c[0].value, "LOW LAT") && !N.dirty);
        nav_turn(&N, EN_K1, -1);
        nav_turn(&N, EN_K3, 4);       /* (a blank place: nothing) */
        CHECK(F_core.cpu_mode == CORE_CPU_POWER && !N.dirty);
        F_core.cpu_mode = CORE_CPU_LOWLAT;
        N.dirty = was;
    }
    project_rec_defaults(&F_prj);
    /* step entry on the kit, REC on and playing: a black key auditions its sound and records nothing */
    nav_turn(&N, EN_ALGO, -2);
    tapb(B_SEQ);
    seq_block_view(&F_core.seq, 256, &F_core.ev);
    CHECK(N.track == 0u && N.stepmode && N.rec && F_core.seq.tp.playing);
    {
        uint32_t k0 = kit_trigs(fx_pat(), 0), nl = fx_pat()->nlock;
        uint8_t w0 = F_core.seq.live_w;
        nav_key(&N, BK[0], 1, 64, ms += 10);
        CHECK(F_core.seq.live_w == (uint8_t)(w0 + 1u) && (F_core.seq.live[w0 % SEQ_LIVE] >> 8 & 127u) == 64u);
        seq_block_view(&F_core.seq, 256, &F_core.ev);
        nav_key(&N, BK[0], 0, 0, ms += 10);
        CHECK(F_core.seq.live_w == (uint8_t)(w0 + 2u));
        CHECK(kit_trigs(fx_pat(), 0) == k0 && fx_pat()->nlock == nl && N.sound[0] == 0u);
    }
    test_nav_punch();
    test_nav_browse();
    test_nav_cpu_high();
    test_nav_mixer();
    test_nav_home_latch();
    test_nav_rec();
    test_nav_model();
    test_nav_shortcuts();
    test_nav_reset_all();
    test_nav_penv_hold();
    test_nav_0313();
    test_nav_040();
    test_nav_arp();
}
