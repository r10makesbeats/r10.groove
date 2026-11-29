/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "engine.h"
#include "testvoice.h"
#include "va.h"
#include "fm2.h"
#include "osc.h"
#include "kit.h"
#include "bass.h"

const char *const DRUM_NAMES[DRUM_COUNT] = {"KICK", "SNARE", "CLAP", "C HAT", "O HAT", "SHAKER", "LO TOM", "MD TOM",
                                            "HI TOM", "CONGA", "BONGO", "COWBEL", "CLAVE", "RIM", "TAMB", "TIMBAL",
                                            "GUIRO", "CABASA", "TRIANG", "WOODBL", "SNAP"};
const uint8_t DRUM_GM_NOTE[DRUM_COUNT] = {36, 38, 39, 42, 46, 70, 45, 47, 50, 63, 60, 56, 75, 37, 54, 65, 73, 69, 81,
                                          76, 39};
const uint8_t KIT_DEFAULT_MODELS[11] = {DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_CHAT, DRUM_OHAT, DRUM_LTOM,
                                        DRUM_MTOM, DRUM_HTOM, DRUM_RIM, DRUM_COWBELL, DRUM_SHAKER};
const uint8_t DRUM_CHOKE[DRUM_COUNT] = {[DRUM_CHAT] = 1, [DRUM_OHAT] = 1};

/* slice 3: KIT, BASS, VA, FM2; STRINGS, BRASS, KEYS (slice 4) and anything unknown play the test voice */
const engine_ops_t *engine_ops(uint32_t engine)
{
    switch (engine) {
    case ENG_KIT:
        return &KIT_OPS;
    case ENG_BASS:
        return &BASS_OPS;
    case ENG_VA:
        return &VA_OPS;
    case ENG_FM2:
        return &FM2_OPS;
    default:
        return &TESTVOICE_OPS;
    }
}

engine_control_fn engine_control(uint32_t engine)
{
    return engine == ENG_VA ? va_control : engine == ENG_FM2 ? fm2_control : engine == ENG_BASS ? bass_control : 0;
}

void engine_register_params(void)
{
    osc_init();                       /* (boot: the sine table the engines read) */
    testvoice_register();             /* first: the real engines' tables replace its ENGINE tables */
    kit_register();
    kit_seed_reset();                 /* every fresh machine: the same hits sound the same */
    bass_register();
    va_register();
    fm2_register();
}
