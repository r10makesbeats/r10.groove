/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ORGAN engine: a drawbar tonewheel-style organ for gospel, soul and jazz chords (docs/DESIGN.md § Engines).
 *
 * Nine drawbars (16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1'), 0..8 each like the real ones (about 3 dB a
 * step, 0 off), are sine partials: harmonics 1, 3, 2, 4, 6, 8, 10, 12 and 16 of half the note's frequency, so one
 * unit phasor at f / 2 and the sine recurrence make all of them (band-limited by construction, no table, no
 * aliasing). Partials above the generator's top (about 5.9 kHz) fold back an octave as the wheels do, and any still
 * near the voice's Nyquist fade out. The drawbars are mixed at control rate (a weight per harmonic, ramped across a
 * block when they move: LFOs and locks glide, never step) and normalised by their sum, so all nine out never run
 * away (more drawbars: a fuller, not a louder, tone, as the swell pedal would leave it).
 *
 *   PERC   the percussion: the 4' (2ND) or the 2 2/3' (3RD) struck and decaying (P DEC FAST about 0.3 s, SLOW about
 *          1.2 s to -60 dB) at P LVL, single trigger: only a note that starts with no other note of the track held
 *          (engine_note_t.legato NONE: every note of one chord counts) gets it; with it on the drawbars sit a little
 *          lower (the real one's level drop), so the strike reads.
 *   CLICK  the key contacts' burst at note-on (a few ms of filtered noise; softer on a soft hit) and a quieter one at
 *          note-off.
 *   LEAK   the crosstalk of the neighbouring wheels: the harmonics no drawbar plays, faintly (0: clean).
 *   VIB    the scanner, in the post hook (ORGAN_POST, per track on the voices' sum: the real scanner works on the
 *          whole organ too): a short delay line swept at 6.9 Hz, V1-V3 the vibrato alone (the delay's swing 0.3 ..
 *          1.0 ms), C1-C3 the same mixed with the dry (the chorus), OFF the dry untouched.
 *
 * No velocity on the level (an organ has none: the voice chain's AMP ENV VEL does it if wanted), no envelope of its
 * own: a held note sounds until the chain's amp envelope ends it (the factory sounds set a short, organ-like one).
 * No statics: a voice is its ENGINE_VOICE_BYTES. organ_control reads the drawbars and LEAK live (locks and LFOs). */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { ORGAN_DB16, ORGAN_DB513, ORGAN_DB8, ORGAN_DB4, ORGAN_DB223, ORGAN_DB2, ORGAN_DB135, ORGAN_DB113, ORGAN_DB1,
       ORGAN_PERC, ORGAN_PDEC, ORGAN_PLVL, ORGAN_CLICK, ORGAN_LEAK, ORGAN_VIB, ORGAN_OCT, ORGAN_NPARAMS };
#define ORGAN_DRAWBARS 9u
enum { ORGAN_PERC_OFF, ORGAN_PERC_2ND, ORGAN_PERC_3RD };
enum { ORGAN_PDEC_FAST, ORGAN_PDEC_SLOW };
enum { ORGAN_VIB_OFF, ORGAN_VIB_V1, ORGAN_VIB_V2, ORGAN_VIB_V3, ORGAN_VIB_C1, ORGAN_VIB_C2, ORGAN_VIB_C3,
       ORGAN_VIBS };

extern const engine_ops_t ORGAN_OPS;
extern const param_def_t ORGAN_PARAMS[ORGAN_NPARAMS];
extern const engine_post_t ORGAN_POST;
void organ_register(void);            /* params_register(PG_ENGINE, ENG_ORGAN, ORGAN_PARAMS, ORGAN_NPARAMS) */
void organ_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_ORGAN) */
