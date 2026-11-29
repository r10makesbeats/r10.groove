/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "fixture.h"
#include "engines/kit.h"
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

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

void test_nav(void)
{
    pattern_t *p;
    nav_cell_t c[4];
    nav_leds_t l;
    uint32_t kl, i;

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
    tapk(W[4]);
    CHECK((p->kit[0][1][4].flags & SF_TRIG) && !(p->kit[0][0][4].flags & SF_TRIG));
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
    nav_leds(&N, &l);                  /* a trig with p-locks: dim; a plain trig: the middle level */
    CHECK((l.dim_keys >> W[6] & 1u) && !(l.mid_keys >> W[6] & 1u) && (l.mid_keys >> W[4] & 1u));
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
    nav_turn(&N, EN_K1, -20);                          /* VEL of step 7 */
    CHECK(p->kit[0][1][6].vel == 80);
    nav_turn(&N, EN_SELECT, 1);                        /* bank 2: COND RATCH RAMP ACCENT */
    nav_turn(&N, EN_K2, 3);
    CHECK(step_ratchet(&p->kit[0][1][6]) == 4u);
    nav_turn(&N, EN_K1, (int32_t)COND_AB);             /* 1:2 */
    nav_cells(&N, c);
    CHECK(streq(c[0].value, "1:2") && streq(c[1].value, "x4"));
    tapb(B_EDIT);                                      /* the same page again: the next bank (wraps) */
    CHECK(N.bank[PAGE_EDIT] == 0u);

    /* UNDO (HOME + black 5): back to before the last gesture (the cond / ratchet turns) */
    press(B_HOME);
    tapk(BK[HK_UNDO]);
    release(B_HOME);
    CHECK(step_ratchet(&p->kit[0][1][6]) == 1u && p->kit[0][1][6].cond == COND_NONE);

    /* HOME: mutes on white 1-8, solos on 9-16, FILL */
    press(B_HOME);
    tapk(W[1]);
    tapk(W[10]);
    tapk(BK[HK_FILL]);
    nav_leds(&N, &l);
    release(B_HOME);
    CHECK(F_core.seq.mute == 2u && F_core.seq.solo == 4u && F_core.seq.fill);
    CHECK((l.dim_keys >> W[1] & 1u) && (l.keys >> W[0] & 1u) && (l.keys >> W[10] & 1u) && (l.btn >> B_HOME & 1u));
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

    /* the track's length (GLOBAL bank 2) and the step pages */
    tapb(B_GLO);
    nav_turn(&N, EN_SELECT, 1);
    nav_turn(&N, EN_K1, 16);
    CHECK(p->trk[0].len == 32u);
    tapb(B_OCTUP);
    CHECK(N.steppage == 1u);
    tapk(W[0]);
    CHECK(p->kit[0][1][16].flags & SF_TRIG);
    tapb(B_OCTUP);
    CHECK(N.steppage == 1u);                           /* (32 steps: two pages) */
    tapb(B_OCTDN);

    /* the engine: a third KIT is refused */
    nav_turn(&N, EN_ALGO, 4);
    CHECK(N.track == 4u && F_core.sel_track == 4u);
    nav_turn(&N, EN_K3, -4);                           /* FM2 -> KIT */
    CHECK(F_prj.trk[4].engine == ENG_KIT);
    nav_turn(&N, EN_ALGO, 1);
    nav_turn(&N, EN_K3, -5);
    CHECK(F_prj.trk[5].engine == ENG_STRINGS && N.msg_new);   /* (refused: it stays) */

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
    /* REC + playing: a played note lands on the step playing */
    tapb(B_REC);
    tapb(B_PLAY);
    seq_block(&F_core.seq, 256, F_core.ev, SEQ_QUEUE);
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
    /* ARP page on the melodic track: NOTE 2 on that step */
    tapb(B_ARP);
    nav_turn(&N, EN_K2, 2);
    CHECK(fx_pat()->note[2][0][1] != GROOVE_NOTE_NONE);
    /* REC + playing + a knob on a param page: a lock on the step playing */
    tapb(B_SEL);
    nav_turn(&N, EN_K1, 2);
    CHECK(pattern_lock_find(fx_pat(), 2, 0, PID_ENGINE) >= 0);
}
