/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The MALLETS engine: modal struck bars and tines, for lo-fi and boom-bap melodies (docs/DESIGN.md § Engines). Six
 * models, each its own instrument by its modes (ratios of the fundamental) and their decays:
 *
 *   MARIMBA  a tuned wooden bar (1 : 3.93 : 9.2), warm and short above a tube that carries the fundamental on
 *   VIBES    a tuned metal bar (1 : 4 : 10), a long sustain, a motor tremolo (TREM, T RATE)
 *   KALIMBA  a plucked metal tine (1 : 5.93 : 16.4), short and metallic, a sharp contact, its box under it
 *   STEELPN  a hammered steel pan note (near-harmonic 1 : 2 : 3, octave and twelfth tuned in), a shimmer: the shell's
 *            twin of the fundamental a few cents off, beating slowly
 *   GLOCK    a steel bar, untuned (1 : 2.76 : 5.40), bright and long: the music-box bell
 *   XYLO     a hard wooden bar tuned to the twelfth (1 : 3 : 6), short and hard
 *
 * Each voice is up to five damped rotating phasors (z *= r e^jw: exact pitch and decay in one complex multiply, no
 * table): the bar's three modes, the RESONATOR (a mode at the fundamental with its own longer decay: the tube, the
 * box, the shell; at 0 a dry bar) and the mallet's contact click (a mode high up, a few ms long). HARDNESS is the
 * mallet: a low-pass on the modes' strike levels in mode space (soft yarn: the fundamental, a rounded onset of up to
 * 3 ms; hard plastic: every mode up and the click); velocity hardens it too (timbre only: the chain sets the level).
 * POSITION is where the bar is struck: the centre round and full, toward the end thinner and brighter (the
 * fundamental never falls below half). DECAY scales the model's decays (x0.25 .. x4), higher notes ring shorter.
 * DAMP is the damper at note-off (its T60; the upper modes go first). Modes above the voice's Nyquist fade out; a
 * mode under -120 dB is dropped (less work, no denormals). Every setting stays in the played-well region: nothing
 * folds or clips, and the level is normalised so no setting runs away.
 *
 * TREM is an amplitude tremolo on every model (the vibes' motor; on the others a lo-fi wobble): one phase shared by
 * every MALLETS voice (one motor turns every bar's disc: a chord moves as one), so the engine has a class in
 * voice/pool.c ENG_CLASS. A voice fits ENGINE_VOICE_BYTES: no attached memory. The control hook (mallets_control)
 * reads TREM and T RATE live (locks and LFOs); everything else is the strike's (note-on). */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { MAL_MODEL, MAL_HARD, MAL_POS, MAL_DECAY, MAL_DAMP, MAL_RESON, MAL_TREM, MAL_TRATE, MAL_VEL, MAL_OCT,
       MAL_NPARAMS };
enum { MAL_MARIMBA, MAL_VIBES, MAL_KALIMBA, MAL_STEELPAN, MAL_GLOCK, MAL_XYLO, MAL_MODELS };

extern const engine_ops_t MALLETS_OPS;
extern const param_def_t MALLETS_PARAMS[MAL_NPARAMS];
void mallets_register(void);          /* params_register(PG_ENGINE, ENG_MALLETS, MALLETS_PARAMS, MAL_NPARAMS) */
void mallets_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_MALLETS) */
