/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The HORN engine (0.4.0, id 17; docs/DESIGN.md § Engines): a horn section as a synth, the KIT's old horn sound
 * effect (0.3.12's drum model 48, which became the AIRHORN) pitched from the note. One to three band-limited reeds:
 *
 *   SPREAD  the reeds from a unison to a chord (the second up to a fifth over the note, the third up to a fourth
 *           under it), DETUNE how far they beat against each other.
 *   REED    each reed from a saw to a narrow pulse (turned over, so its fundamental adds to the saw's).
 *   VOICES  one, two or three reeds (the note's: read at the note-on).
 *   BODY    the horn's band (a resonance two octaves or so over the note) mixed over the reeds: the honk.
 *   BRIGHT  a low-pass over everything.
 *   BLOOM   the attack: the pitch rises from just under the note while the tone opens.
 *   DROOP   the release: the pitch falls and the tone closes while the chain's amp envelope lets the note go.
 *
 * The level, the filter, the velocity and the pan are the chain's (voice/). SPREAD, DETUNE, REED, VOICES, BLOOM and
 * DROOP are the note's; BRIGHT, BODY and the track's tuning are read in the control hook and ramped. The level is
 * normalised by the reeds' count and the band's share: no setting runs away. A voice fits ENGINE_VOICE_BYTES: no
 * attached memory, no shared state. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { HORN_SPREAD, HORN_BRIGHT, HORN_REED, HORN_VOICES, HORN_BLOOM, HORN_DROOP, HORN_BODY, HORN_DETUNE,
       HORN_NPARAMS };

extern const engine_ops_t HORN_OPS;
extern const param_def_t HORN_PARAMS[HORN_NPARAMS];
void horn_register(void);             /* params_register(PG_ENGINE, ENG_HORN, HORN_PARAMS, HORN_NPARAMS) */
void horn_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_HORN) */
/* a reed, added to t: a saw (g[0]) and a pulse (g[1], its width g[2], its offset g[3] taken out) at inc, n frames;
 * the phase after (the KIT's AIRHORN plays the same reeds: engines/kit_fx.c) */
float horn_reed(float *t, uint32_t n, float ph, float inc, const float *g);
