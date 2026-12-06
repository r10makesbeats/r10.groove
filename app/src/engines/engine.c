/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "engine.h"
#include "testvoice.h"
#include "va.h"
#include "fm2.h"
#include "osc.h"
#include "kit.h"
#include "bass.h"
#include "keys.h"
#include "strings.h"
#include "brass.h"
#include "sub.h"
#include "organ.h"
#include "mallets.h"
#include "ensemble.h"
#include "flute.h"
#include "choir.h"
#include "piano.h"
#include "horn.h"
#include "wavetable.h"
#include "texture.h"

const char *const DRUM_NAMES[DRUM_COUNT] = {"KICK", "SNARE", "CLAP", "C HAT", "O HAT", "SHAKER", "LO TOM", "MD TOM",
                                            "HI TOM", "CONGA", "BONGO", "COWBEL", "CLAVE", "RIM", "TAMB", "TIMBAL",
                                            "GUIRO", "CABASA", "TRIANG", "WOODBL", "SNAP",
                                            "THUMP", "BOOM", "KNOCK", "SMACK", "HANDS", "TOCK", "THUD", "CLANG",
                                            "CLACK", "RATTLE", "TIGHT", "LOOSE", "WASH",
                                            "ZAP", "BEND", "SPARK", "CHIP", "GLASS", "SHEEN",
                                            "SKIN", "SHELL", "TAUT", "SEEDS", "EDGE", "BRONZE",
                                            "LASER", "SIREN", "AIRHORN", "RISER", "ARCADE", "ALARM", "IMPACT"};
const char *const DRUM_GROUP_NAMES[DRUM_GROUPS] = {"CLASSIC", "ANALOG", "FM DRUM", "MODAL", "FX"};
const uint8_t DRUM_GM_NOTE[DRUM_COUNT] = {36, 38, 39, 42, 46, 70, 45, 47, 50, 63, 60, 56, 75, 37, 54, 65, 73, 69, 81,
                                          76, 39,
                                          36, 35, 36, 38, 39, 37, 45, 56, 75, 70, 42, 46, 51,
                                          36, 45, 40, 42, 46, 49,
                                          35, 47, 38, 70, 37, 51,
                                          27, 72, 71, 52, 32, 34, 41};
const uint8_t KIT_DEFAULT_MODELS[11] = {DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_CHAT, DRUM_OHAT, DRUM_LTOM,
                                        DRUM_MTOM, DRUM_HTOM, DRUM_RIM, DRUM_COWBELL, DRUM_SHAKER};
const uint8_t DRUM_CHOKE[DRUM_COUNT] = {[DRUM_CHAT] = 1, [DRUM_OHAT] = 1, [DRUM_TIGHT] = 1, [DRUM_LOOSE] = 1,
                                        [DRUM_CHIP] = 1, [DRUM_GLASS] = 1};

const float ENGINE_SR[ENGINE_RATES] = {GROOVE_SR, GROOVE_SR * 0.5f, GROOVE_SR * 0.25f};
const float ENGINE_DT[ENGINE_RATES] = {1.0f / GROOVE_SR, 2.0f / GROOVE_SR, 4.0f / GROOVE_SR};

void engine_note_rate(engine_note_t *n, uint32_t rsh)
{
    rsh = rsh < ENGINE_RATES ? rsh : ENGINE_RATES - 1u;
    n->rsh = rsh;
    n->sr = ENGINE_SR[rsh];
    n->dt = ENGINE_DT[rsh];
}

/* every engine but MIDI (no sound); an unknown id plays the test voice (slice 3's ids: append a case each) */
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
    case ENG_STRINGS:
        return &STRINGS_OPS;
    case ENG_BRASS:
        return &BRASS_OPS;
    case ENG_KEYS:
        return &KEYS_OPS;
    case ENG_SUB:
        return &SUB_OPS;
    case ENG_ORGAN:
        return &ORGAN_OPS;
    case ENG_MALLETS:
        return &MALLETS_OPS;
    case ENG_ENSEMBLE:
        return &ENSEMBLE_OPS;
    case ENG_FLUTE:
        return &FLUTE_OPS;
    case ENG_CHOIR:
        return &CHOIR_OPS;
    case ENG_WAVETABLE:
        return &WAVETABLE_OPS;
    case ENG_TEXTURE:
        return &TEXTURE_OPS;
    case ENG_PIANO:
        return &PIANO_OPS;
    case ENG_HORN:
        return &HORN_OPS;
    default:
        return &TESTVOICE_OPS;
    }
}

engine_control_fn engine_control(uint32_t engine)
{
    switch (engine) {
    case ENG_BASS:
        return bass_control;
    case ENG_VA:
        return va_control;
    case ENG_FM2:
        return fm2_control;
    case ENG_STRINGS:
        return strings_control;
    case ENG_BRASS:
        return brass_control;
    case ENG_KEYS:
        return keys_control;
    case ENG_SUB:
        return sub_control;
    case ENG_ORGAN:
        return organ_control;
    case ENG_MALLETS:
        return mallets_control;
    case ENG_ENSEMBLE:
        return ensemble_control;
    case ENG_FLUTE:
        return flute_control;
    case ENG_CHOIR:
        return choir_control;
    case ENG_WAVETABLE:
        return wavetable_control;
    case ENG_TEXTURE:
        return texture_control;
    case ENG_PIANO:
        return piano_control;
    case ENG_HORN:
        return horn_control;
    default:
        return 0;
    }
}

const engine_post_t *engine_post(uint32_t engine)
{
    switch (engine) {
    case ENG_ORGAN:
        return &ORGAN_POST;
    case ENG_ENSEMBLE:
        return &ENSEMBLE_POST;
    default:
        return 0;
    }
}

const engine_start_t *engine_start(uint32_t engine, uint32_t *n)
{
    *n = engine == ENG_PIANO ? PIANO_NSTART : 0u;
    return PIANO_START;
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
    strings_register();
    brass_register();
    keys_register();
    sub_register();
    organ_register();
    mallets_register();
    ensemble_register();
    flute_register();
    choir_register();
    wavetable_register();
    texture_register();
    piano_register();
    horn_register();
}
