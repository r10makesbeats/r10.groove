/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "engine.h"
#include "testvoice.h"

const char *const DRUM_NAMES[DRUM_COUNT] = {"KICK", "SNARE", "CLAP", "C HAT", "O HAT", "SHAKER", "LO TOM", "MD TOM",
                                            "HI TOM", "CONGA", "BONGO", "COWBEL", "CLAVE", "RIM", "TAMB", "TIMBAL",
                                            "GUIRO", "CABASA", "TRIANG", "WOODBL", "SNAP"};
const uint8_t DRUM_GM_NOTE[DRUM_COUNT] = {36, 38, 39, 42, 46, 70, 45, 47, 50, 63, 60, 56, 75, 37, 54, 65, 73, 69, 81,
                                          76, 39};
const uint8_t KIT_DEFAULT_MODELS[11] = {DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_CHAT, DRUM_OHAT, DRUM_LTOM,
                                        DRUM_MTOM, DRUM_HTOM, DRUM_RIM, DRUM_COWBELL, DRUM_SHAKER};

const engine_ops_t *engine_ops(uint32_t engine)
{
    (void)engine;                     /* slice 2: the test voice for all of them (slice 3: a table by id) */
    return &TESTVOICE_OPS;
}

void engine_register_params(void) { testvoice_register(); }
