/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The FLUTE engine: the breath-driven flute family, behind the voice contract (docs/DESIGN.md § Engines). Five
 * models, each by its harmonic recipe, its breath and its attack:
 *
 *   FLUTE    the concert flute: a strong fundamental, soft upper harmonics, a fair amount of air
 *   ALTO     the low flute: darker and breathier, a slower, rounder speech
 *   PAN      the pan pipe: a closed pipe (the odd harmonics over the even), much air, a hard "chuff" at the start
 *   RECORDER a fipple flute: little air, a quick, clean speech, a reedier upper spectrum
 *   WHISTLE  the tin whistle: bright, quick, a little air
 *
 * The cheap model that sounds right per cycle, not a bore waveguide (no delay line, no slot memory): a source-filter
 * flute. The tone is eight harmonics of one unit phasor (the sine recurrence: band-limited by construction, each
 * harmonic faded out before 0.4 of the voice's rate), their weights from the model, TONE (a spectral tilt) and the
 * breath pressure (a harder, fuller breath is brighter); the jet's noise is white noise through a resonant band-pass
 * at the sounding pitch (the bore picks its note out of the air), pulsing with the tone, plus a little broadband air.
 * The breath is an internal pressure envelope (two cascaded one-poles: the air leads the tone, so a note speaks with
 * a breath before it), so a note starts and ends like a flute; the chain's envelope still shapes the level.
 *
 *   BREATH   the air in the tone (the jet's noise)
 *   TONE     dark .. bright (the tilt over the model's recipe)
 *   OVERBL   overblowing: the tone moves to the octave register (the even harmonics), always clean (a straight blend
 *            of the two registers: no squeal, no split note is reachable)
 *   CHIFF    the attack transient: a burst of noise at the pipe's pitch and the upper harmonics spitting in
 *   VIB      breath vibrato: mostly the level (+-18 %), a little the pitch (+-15 cents), after V DLY, at V RATE
 *   MODE     LEGATO (one voice: an overlapping note slurs there over SLUR, no new chiff) or POLY (up to 4)
 *
 * Velocity colours the tone (brighter, more chiff, a quicker speech), never the level: the chain does that. The
 * control hook (flute_control) reads BREATH, TONE, OVERBL, VIB and V RATE live (locks and LFOs) and the render eases
 * to them; the rest is the note's. A voice fits ENGINE_VOICE_BYTES: no attached memory, no shared state. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { FL_MODEL, FL_OCT, FL_MODE, FL_BREATH, FL_TONE, FL_OVER, FL_CHIFF, FL_VIB, FL_VRATE, FL_VDELAY, FL_SLUR,
       FL_NPARAMS };
enum { FL_FLUTE, FL_ALTO, FL_PAN, FL_RECORDER, FL_WHISTLE, FL_MODELS };
enum { FL_LEGATO, FL_POLY, FL_MODES };

extern const engine_ops_t FLUTE_OPS;
extern const param_def_t FLUTE_PARAMS[FL_NPARAMS];
void flute_register(void);            /* params_register(PG_ENGINE, ENG_FLUTE, FLUTE_PARAMS, FL_NPARAMS) */
void flute_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_FLUTE) */
