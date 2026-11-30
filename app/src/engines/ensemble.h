/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ENSEMBLE engine: a 70s divide-down string machine for pads (docs/DESIGN.md § Engines).
 *
 * A voice is two phase-locked bright saws (polyBLEP), the 8' at the note and the 4' an exact octave up from the same
 * phase (a top-octave divider's keyboard is phase-locked), through one gentle one-pole tone low-pass. The three
 * sections are a tone balance on those two saws: VIOLIN (bright, the 4' strong: thinner), VIOLA (in between), CELLO
 * (darker, mostly 8': fuller); their levels blend the saws' weights and the low-pass's corner (one filter a voice,
 * not one a section), TONE moves the corner, and the level is normalised so any blend sits at the same loudness. The
 * engine has no envelope (the chain's AMP ENV gives the slow swell and release; the factory sounds set it) and no
 * velocity of its own.
 *
 * The rest is per track, after the voices, in the post hook (ENSEMBLE_POST, engines/engine.h): BODY, a fixed
 * formant-ish EQ (two gentle resonant peaks, about 900 Hz and 2.6 kHz: the bowed body, linear, so once a track is
 * enough), then the built-in ensemble: the classic three-phase modulated short delay, three taps 120 degrees apart
 * on a slow (RATE, 0.15..0.8 Hz) and a fast (x9) sine, 2.3..7.8 ms, the left and the right taking different blends of
 * the three (the width); DEPTH sets the swing and the wet share (0: the dry voices, mono). The lows (below about
 * 180 Hz) stay dry and centred (no cancelling, mono-safe). The line is 240 16-bit samples at half rate (10.9 ms, the
 * bucket-brigade's band-limit for free) in the track's ENGINE_POST_BYTES. Every knob maps into the clean region: no
 * setting runs the level away (the taps' blends sum to 1; BODY's peaks are normalised).
 *
 * A voice fits ENGINE_VOICE_BYTES: no attached memory, no shared state. The control hook (ensemble_control) reads
 * VIOLIN, VIOLA, CELLO and TONE live (locks and LFOs) and the render ramps them; the post reads BODY, DEPTH and RATE
 * once a block and ramps them. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { ENS_VIOLIN, ENS_VIOLA, ENS_CELLO, ENS_TONE, ENS_DEPTH, ENS_RATE, ENS_BODY, ENS_OCT, ENS_NPARAMS };

extern const engine_ops_t ENSEMBLE_OPS;
extern const param_def_t ENSEMBLE_PARAMS[ENS_NPARAMS];
extern const engine_post_t ENSEMBLE_POST;
void ensemble_register(void);         /* params_register(PG_ENGINE, ENG_ENSEMBLE, ENSEMBLE_PARAMS, ENS_NPARAMS) */
void ensemble_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_ENSEMBLE) */
/* the hot loops, by name (tools/target_budget.sh follows direct calls): the voice's and the post's */
int ensemble_render(void *voice, float *out, uint32_t n);
int ens_post_run(void *mem, float *x, float *y, uint32_t n, engine_getf_fn get, const void *ctx);
void ens_post_reset(void *mem);
