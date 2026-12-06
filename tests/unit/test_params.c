/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "seq/params.h"
#include "core/core.h"
#include "voice/chain.h"

static int streq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

void test_params(void)
{
    static const param_def_t FILT[] = {
        {"CUT", 0, 100, 80, PF_HZ, PC_EXP, 74, 0, 0, 20.0f, 20000.0f},
        {"RES", 0, 100, 0, PF_PCT, PC_LIN, 71, 0, 0, 0.0f, 1.0f},
    };
    static const param_def_t BIG[9] = {{0}};
    static const char *const ABC[] = {"A", "B", "C"};
    static const param_def_t E[] = {{"MODE", 0, 2, 1, PF_ENUM, PC_LIN, 0, 0, ABC, 0.0f, 0.0f}};
    param_sel_t sel = {ENG_MIDI, DRUM_SNARE, {0, 0}};
    const param_def_t *d;
    char t[8];

    core_register_params();
    /* every registered range fits what the render keeps of a value (0.3.3): a live lock's 9 bits (seq_t.act), and for
     * an engine's 16 values and the track's PITCH and FINE the lane cache's change key, a byte (vc_lane_t.eraw).
     * The groups are keyed apart, so each key walks alone */
    {
        uint32_t key, id, bad = 0, n = 0;
        for (key = 0; key < PARAM_KEYS; key++)
            for (id = 0; id < PID_COUNT; id++) {
                uint8_t fx = (uint8_t)(key < FX_INSERT_COUNT ? key : 0u);
                param_sel_t k = {(uint8_t)(key < ENG_COUNT ? key : 0u), (uint8_t)(key < DRUM_COUNT ? key : 0u),
                                 {fx, fx}};
                int byte = id < PID_ENGINE + 16u || id == PID_PITCH || id == PID_FINE;
                int32_t lo, hi;
                d = params_def(&k, id);
                if (!d)
                    continue;
                n++;
                /* (int32_t locals: a def's range is a byte since 0.3.4, so the type holds these by itself today, and
                 * gcc refuses the always-false compares on the field, cast or not; the checks stay for the day it
                 * widens) */
                lo = d->min, hi = d->max;
                if (lo < SEQ_ACT_VMIN || hi > SEQ_ACT_VMAX || lo > hi || (byte && (lo < -128 || hi > 127))) {
                    printf("     param %u (key %u, %s): range %d..%d does not fit\n", (unsigned)id, (unsigned)key,
                           d->name, (int)lo, (int)hi);
                    bad++;
                }
            }
        CHECK(n > 1000u && !bad);
    }
    /* the test voice (on MIDI, which plays nothing: every other engine has its own), the mixer, the kit, the chain */
    CHECK(params_def(&sel, PID_ENGINE) && streq(params_def(&sel, PID_ENGINE)->name, "PITCH"));
    CHECK(params_def(&sel, PID_VOL) && params_def(&sel, PID_VOL)->cc == 7u);
    CHECK(params_def(&sel, PID_DRUM + 1) && streq(params_def(&sel, PID_DRUM + 1)->name, "DECAY"));
    CHECK(params_def(&sel, KP_MODEL) && (params_def(&sel, KP_MODEL)->flags & PF_NOLOCK));
    CHECK(params_def(&sel, PID_FILTER) && streq(params_def(&sel, PID_FILTER)->name, "CUTOFF"));
    CHECK(params_def(&sel, PID_LFO2 + 3) && params_def(&sel, PID_LFO2 + 3)->fmt == PF_DEST);
    CHECK(params_def(&sel, PID_RATE) && streq(params_def(&sel, PID_RATE)->name, "RATE"));   /* the lo-fi rate */
    CHECK(params_def(&sel, PID_PITCH) && streq(params_def(&sel, PID_PITCH)->name, "PITCH"));   /* the tuning */
    CHECK(params_def(&sel, PID_FINE) && streq(params_def(&sel, PID_FINE)->name, "FINE"));
    CHECK(params_def(&sel, PID_NOTE) && streq(params_def(&sel, PID_NOTE)->name, "NOTE"));   /* 0.2.22's note lock */
    /* PITCH ENV (0.3.13): ids 93..96, a stored 0 inside every range (a project from before holds 0 there, and
     * project_clamp must leave it), 0 DECAY's default; no LFO destinations, lockable */
    {
        static const char *const PE[4] = {"AMOUNT", "ATTACK", "DECAY", "CURVE"};
        uint32_t k;
        CHECK(PID_PENV == 93u);
        for (k = 0; k < 4u; k++) {
            const param_def_t *d = params_def(&sel, PID_PENV + k);
            CHECK(d && streq(d->name, PE[k]) && d->min <= 0 && d->max >= 0 && (d->flags & PF_NOMOD)
                  && !(d->flags & PF_NOLOCK));
        }
        CHECK(CH_TRACK[CH_PE_AMT].def == 0 && CH_TRACK[CH_PE_ATK].def == 0 && CH_TRACK[CH_PE_DEC].def == 0
              && CH_TRACK[CH_PE_CRV].def == 50 && CH_TRACK[CH_PE_AMT].min == -48 && CH_TRACK[CH_PE_AMT].max == 48);
        /* DECAY on the amp DEC's map (1 ms .. 20 s over 127 steps), its 0 where DEC's 64 is: about 150 ms */
        CHECK(params_phys(&CH_TRACK[CH_PE_DEC], 0) == params_phys(&CH_AENV[CH_DEC], 64)
              && params_phys(&CH_TRACK[CH_PE_DEC], 0) > 140.0f && params_phys(&CH_TRACK[CH_PE_DEC], 0) < 160.0f
              && params_phys(&CH_TRACK[CH_PE_DEC], -64) == 1.0f);
    }
    {   /* STRUM (0.4.2): ids 97..101, every default 0 (an older project's spare 0s: no strum), TIME's 125 steps
         * of 2 ms, MODE's four; none an LFO destination, all lockable */
        uint32_t k;
        CHECK(PID_STRUM == 97u && ST_N == 5u);
        for (k = 0; k < ST_N; k++) {
            const param_def_t *d = params_def(&sel, PID_STRUM + k);
            CHECK(d == &CH_TRACK[CH_ST_TIME + k] && d->def == 0 && (d->flags & PF_NOMOD) && !(d->flags & PF_NOLOCK));
        }
        CHECK(CH_TRACK[CH_ST_TIME].max == 125 && params_phys(&CH_TRACK[CH_ST_TIME], 30) == 60.0f
              && params_phys(&CH_TRACK[CH_ST_TIME], 125) == 250.0f && CH_TRACK[CH_ST_MODE].max == STM_COUNT - 1
              && CH_TRACK[CH_ST_SHAPE].min == -100 && CH_TRACK[CH_ST_TAPER].min == -100
              && CH_TRACK[CH_ST_HUMAN].max == 100);
    }
    CHECK(!params_def(&sel, PID_TRACK + 14));          /* nothing there until a later slice registers it */
    sel.engine = ENG_KIT;
    CHECK(!params_def(&sel, PID_ENGINE));              /* the KIT engine's sounds use 112..127, not 0..15 */

    /* a later slice registers a group: its ids appear, nothing else moves */
    CHECK(params_register(PG_FILTER, 0, FILT, 2) == 0);
    d = params_def(&sel, PID_FILTER + 1);
    CHECK(d && streq(d->name, "RES"));
    CHECK(!params_def(&sel, PID_FILTER + 2));
    CHECK(params_register(PG_FILTER, 0, BIG, 9) == -1);   /* more than the group holds */
    CHECK(params_register(PG_COUNT, 0, FILT, 1) == -1);
    CHECK(params_register(PG_ENGINE, PARAM_KEYS, FILT, 1) == -1);
    /* keyed: per FX id, the slot's type picks the table */
    CHECK(params_register(PG_INS1, 3, E, 1) == 0 && params_register(PG_INS2, 3, E, 1) == 0);
    sel.ins[1] = 3;
    CHECK(params_def(&sel, PID_INS1) != &E[0] && params_def(&sel, PID_INS2) == &E[0]);   /* (slot 1: NONE's TYPE) */

    /* groups, ids */
    CHECK(params_group(0) == PG_ENGINE && params_group(PID_LFO2 + 3) == PG_LFO2 && params_group(KP_LEVEL) == PG_KIT
          && params_group(127) == PG_DRUM && params_group(PID_KIT) == PG_DRUM);   /* (a model's 9-12: 120, 125-127) */
    CHECK(params_group(PID_DRUM) == PG_DRUM && params_first(PG_MIX) == PID_MIX && params_size(PG_TRACK) == 24u);

    /* values: clamp, step, unit, phys, cc, text */
    d = &FILT[0];
    CHECK(params_clamp(d, 2000) == 100 && params_clamp(d, -5) == 0);
    CHECK(params_step(d, 50, 1) == 51);                /* (a def's range is a byte since 0.3.4: no wide range left) */
    CHECK(params_step(&FILT[1], 50, -3) == 47);
    CHECK_NEAR(params_unit(d, 50), 0.5f, 1e-6f);
    CHECK_NEAR(params_phys(d, 0), 20.0f, 0.01f);
    CHECK_NEAR(params_phys(d, 100), 20000.0f, 2.0f);
    CHECK_NEAR(params_phys(d, 50), 632.5f, 2.0f);     /* exponential: the geometric middle */
    CHECK(params_cc_value(d, 100) == 127u && params_cc_value(d, 0) == 0u);
    params_format(d, 100, t);
    CHECK(streq(t, "20.0k"));
    params_format(&FILT[1], 50, t);
    CHECK(streq(t, "50%"));
    params_format(&E[0], 2, t);
    CHECK(streq(t, "C"));
    sel.engine = ENG_MIDI;
    params_format(params_def(&sel, PID_PAN), -20, t);
    CHECK(streq(t, "L20"));
    params_format(params_def(&sel, PID_PAN), 0, t);
    CHECK(streq(t, "C"));
    params_format(params_def(&sel, PID_ENGINE), 7, t);
    CHECK(streq(t, "+7"));
    params_note_text(60, t);
    CHECK(streq(t, "C4"));
    params_note_text(61, t);
    CHECK(streq(t, "C#4"));
    core_register_params();                            /* back to slice 2's tables for the other suites */
}
