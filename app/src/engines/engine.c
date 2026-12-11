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
#include "acid.h"
#include "texture.h"
#include "../voice/chain.h"
#include "../voice/env.h"

const char *const DRUM_NAMES[DRUM_COUNT] = {"KICK", "SNARE", "CLAP", "C HAT", "O HAT", "SHAKER", "LO TOM", "MD TOM",
                                            "HI TOM", "CONGA", "BONGO", "COWBEL", "CLAVE", "RIM", "TAMB", "TIMBAL",
                                            "GUIRO", "CABASA", "TRIANG", "WOODBL", "SNAP",
                                            "THUMP", "BOOM", "KNOCK", "SMACK", "HANDS", "TOCK", "THUD", "CLANG",
                                            "CLACK", "RATTLE", "TIGHT", "LOOSE", "WASH",
                                            "ZAP", "BEND", "SPARK", "CHIP", "GLASS", "SHEEN",
                                            "SKIN", "SHELL", "TAUT", "SEEDS", "EDGE", "BRONZE",
                                            "LASER", "SIREN", "AIRHORN", "RISER", "ARCADE", "ALARM", "IMPACT",
                                            "PUNCH", "BITE", "SLAP", "SWOOP", "STICK", "PUCK", "SNIP",
                                            "BONK", "BLOOM", "SHOT", "CROWD", "DONK", "PLUNK", "PALM",
                                            "SNICK", "FIZZ", "CHICK", "SWISH"};
const char *const DRUM_GROUP_NAMES[DRUM_GROUPS] = {"CLASSIC", "ANALOG", "FM DRUM", "MODAL", "FX", "CIRCUIT"};
const uint8_t DRUM_GM_NOTE[DRUM_COUNT] = {36, 38, 39, 42, 46, 70, 45, 47, 50, 63, 60, 56, 75, 37, 54, 65, 73, 69, 81,
                                          76, 39,
                                          36, 35, 36, 38, 39, 37, 45, 56, 75, 70, 42, 46, 51,
                                          36, 45, 40, 42, 46, 49,
                                          35, 47, 38, 70, 37, 51,
                                          27, 72, 71, 52, 32, 34, 41,
                                          36, 38, 39, 45, 37, 35, 40,
                                          43, 36, 38, 39, 56, 47, 63,
                                          42, 46, 42, 46};
const uint8_t KIT_DEFAULT_MODELS[11] = {DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_CHAT, DRUM_OHAT, DRUM_LTOM,
                                        DRUM_MTOM, DRUM_HTOM, DRUM_RIM, DRUM_COWBELL, DRUM_SHAKER};
const uint8_t DRUM_CHOKE[DRUM_COUNT] = {[DRUM_CHAT] = 1, [DRUM_OHAT] = 1, [DRUM_TIGHT] = 1, [DRUM_LOOSE] = 1,
                                        [DRUM_CHIP] = 1, [DRUM_GLASS] = 1, [DRUM_SNICK] = 1, [DRUM_FIZZ] = 1,
                                        [DRUM_CHICK] = 1, [DRUM_SWISH] = 1};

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
    case ENG_TEXTURE:
        return &TEXTURE_OPS;
    case ENG_PIANO:
        return &PIANO_OPS;
    case ENG_HORN:
        return &HORN_OPS;
    case ENG_ACID:
        return &ACID_OPS;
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
    case ENG_TEXTURE:
        return texture_control;
    case ENG_PIANO:
        return piano_control;
    case ENG_HORN:
        return horn_control;
    case ENG_ACID:
        return acid_control;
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
    if (engine == ENG_ACID) {
        *n = ACID_NSTART;
        return ACID_START;
    }
    *n = engine == ENG_PIANO ? PIANO_NSTART : 0u;
    return PIANO_START;
}

/* the amp REL a track of the engine starts with, ms (engine_start's, else the registry's) */
static float rel_start(uint32_t engine)
{
    uint32_t n, i;
    const engine_start_t *s = engine_start(engine, &n);
    int32_t raw = CH_AENV[CH_REL].def;
    for (i = 0; i < n; i++)
        if (s[i].pid == PID_AENV + CH_REL)
            raw = s[i].raw;
    return params_physf(&CH_AENV[CH_REL], (float)raw);   /* (as voice/pool.c works out the note's rel) */
}

float engine_rel_q(const engine_note_t *n, uint32_t engine)
{
    return n->rel > 0.0f ? n->rel / rel_start(engine) : 1.0f;   /* (at the start REL: 1, exactly) */
}

int engine_damp(uint32_t engine, const int16_t *p, engine_damp_t *d)
{
    d->old = 0;
    d->slot = 0;
    d->cap = 1e9f;
    switch (engine) {
    case ENG_BASS:                    /* (cap: the instrument's own ring, which no damper outlasts) */
        d->old = &BASS_DAMP_OLD, d->slot = BASS_BODY, d->cap = bass_ring(p);
        break;
    case ENG_KEYS:
        d->old = &KEYS_DAMP_OLD, d->slot = KEYS_RING, d->cap = keys_ring(p);
        break;
    case ENG_PIANO:
        d->old = &PIANO_DAMP_OLD, d->slot = PNO_STRIKE, d->cap = piano_ring(p);
        break;
    case ENG_MALLETS:
        d->old = &MALLETS_DAMP_OLD, d->slot = MAL_SPREAD, d->cap = mallets_ring(p);
        break;
    case ENG_STRINGS:
        if (!strings_damp(p, &d->t_def, &d->cap))
            return 0;
        break;
    default:
        return 0;
    }
    if (d->old)
        d->t_def = params_phys(d->old, d->old->def);
    d->rel_def = rel_start(engine);
    return 1;
}

/* the release's energy: the chain's envelope from 1 over r ms (bend, its curve's k) under a damper of T60 t ms, at
 * most cap; 64 points over the envelope or the damper's first 60 dB, the shorter (a level, not a sound: the ratio
 * of two of these is what counts) */
static float rel_energy(float r, float t, float cap, float k)
{
    float tt = fm_maxf(fm_minf(t, cap), 0.1f), q = -6.0f * 3.321928f / tt, h = fm_minf(r, tt), dt = h * (1.0f / 64.0f);
    float e = 0.0f;
    uint32_t i;
    for (i = 0; i < 64u; i++) {
        float u = ((float)i + 0.5f) * dt, x = 1.0f - u / r, a = x / (x + k * (1.0f - x));
        e += a * a * fm_exp2f(q * u);   /* (amplitude^2: 10^(-6 u / T60)) */
    }
    return e * dt;
}

int32_t engine_rel_match(const engine_damp_t *d, float ra_ms, float t_old, float dcrv)
{
    float k = env_k(dcrv), want = rel_energy(ra_ms, t_old, d->cap, k), best = 1e30f;
    int32_t lo = 0, hi = 127, r = CH_AENV[CH_REL].def, i;
    while (lo < hi) {                 /* the energy grows with REL (the envelope and the damper both longer) */
        int32_t m = (lo + hi) / 2;
        float rm = params_phys(&CH_AENV[CH_REL], m);
        if (rel_energy(rm, d->t_def * rm / d->rel_def, d->cap, k) < want)
            lo = m + 1;
        else
            hi = m;
    }
    for (i = lo - 1; i <= lo; i++) {  /* the nearer of the two either side, in dB (a ratio) */
        float rm, e, x;
        if (i < 0 || i > 127)
            continue;
        rm = params_phys(&CH_AENV[CH_REL], i);
        e = rel_energy(rm, d->t_def * rm / d->rel_def, d->cap, k);
        x = e > want ? e / fm_maxf(want, 1e-30f) : want / fm_maxf(e, 1e-30f);
        if (x < best)
            best = x, r = i;
    }
    return r;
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
    texture_register();
    piano_register();
    horn_register();
    acid_register();
}
