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
 *   CHIMES   a tubular bell (0.2.18). A free tube's modes go as (2n + 1)^2: 9 : 25 : 49 : 81 : 121 : 169 : 225; its
 *            strike note is no mode at all but the pitch the ear makes of modes 4, 5 and 6 (81 : 121 : 169, nearly
 *            2 : 3 : 4), an octave under mode 4. So, against the note played: 2.00, 2.99 and 4.17, with mode 3
 *            (1.21) under them as the tube's low hum and mode 7 (5.56) above; it rings long
 *   BELL     a small cast bell (0.2.18), the minor-third bell: its five named partials against the note played
 *            (the prime, which a founder tunes to the strike note): hum 0.5, prime 1, tierce 1.2 (a minor third
 *            up), quint 1.5, nominal 2. The hum rings longest, the higher ones die sooner
 *
 * The bells' ratios are the textbook ones (T. D. Rossing, Science of Percussion Instruments, World Scientific 2000,
 * the chapters on chimes and on bells; N. H. Fletcher and T. D. Rossing, The Physics of Musical Instruments, 2nd
 * ed., Springer 1998, ch. 21). Their decays follow what those say of every bar and bell (damping grows with
 * frequency: the lowest partial rings longest) and are set by ear for a small instrument, not copied from a table.
 * Both use all five phasors as partials (the fifth is no mallet click on them: HARD brings it up, and the mallet's
 * low-pass still shapes the strike). Five is what a voice's 128 bytes hold (5 x 16 of them the phasors); a sixth
 * (a cast bell's twelfth at 3.0, a chime's mode 2) would take 16 bytes more a voice, which the voice limit does not
 * have, and a fifth more work a frame: left out, the five named ones being what makes each read as itself.
 *
 * Each voice is up to five damped rotating phasors (z *= r e^jw: exact pitch and decay in one complex multiply, no
 * table): the bar's three modes, the RESONATOR (a mode at the fundamental with its own longer decay: the tube, the
 * box, the shell; at 0 a dry bar) and the mallet's contact click (a mode high up, a few ms long). HARDNESS is the
 * mallet: a low-pass on the modes' strike levels in mode space (soft yarn: the fundamental, a rounded onset of up to
 * 3 ms; hard plastic: every mode up and the click); velocity hardens it too (timbre only: the chain sets the level).
 * POSITION is where the bar is struck: the centre round and full, toward the end thinner and brighter (the
 * fundamental never falls below half). DECAY scales the model's decays (x0.25 .. x4), higher notes ring shorter.
 * The damper at note-off is the amp REL's (engine.h engine_rel_q: a T60 of 1.05 s at the track's start REL, scaled
 * by it; the upper modes go first). SPREAD (0.5.0) moves the bar's upper modes against its first: drawn in toward it
 * (a rounder, nearly harmonic bar) or spread out (wider, a gong's or a gamelan bar's), the model's own tuning at the
 * default. Modes above the voice's Nyquist fade out; a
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

enum { MAL_MODEL, MAL_HARD, MAL_POS, MAL_DECAY, MAL_SPREAD, MAL_RESON, MAL_TREM, MAL_TRATE, MAL_VEL, MAL_OCT,
       MAL_NPARAMS };                 /* (stored: SPREAD is DAMP's old place, 0.5.0) */
enum { MAL_MARIMBA, MAL_VIBES, MAL_KALIMBA, MAL_STEELPAN, MAL_GLOCK, MAL_XYLO, MAL_CHIMES, MAL_BELL,
       MAL_MODELS };                  /* (stored: append) */

extern const engine_ops_t MALLETS_OPS;
extern const param_def_t MALLETS_PARAMS[MAL_NPARAMS];
void mallets_register(void);          /* params_register(PG_ENGINE, ENG_MALLETS, MALLETS_PARAMS, MAL_NPARAMS) */
void mallets_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_MALLETS) */
extern const param_def_t MALLETS_DAMP_OLD;
float mallets_ring(const int16_t *p);   /* the bar's first mode's T60 at C4 (ms), the track's values p (engine_damp) */   /* DAMP as it was stored until 0.5.0 (engine.h engine_damp) */
