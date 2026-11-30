/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The SUB engine: a tonal sub bass for real bass lines on a melodic track (the boom a kit's kick cannot pitch;
 * docs/DESIGN.md § Engines). One oscillator built from its first seven harmonics:
 *
 *   WAVE   sine -> triangle (odd harmonics at 1 / k^2) -> a rounded square (odd harmonics at 1 / k, Lanczos-rounded
 *          over nine harmonics: square-ish, never a buzz). Band-limited by construction: the harmonics come from one
 *          phase by the sine recurrence, each faded out before 0.4 of the voice's rate (no aliasing at any rate).
 *   HARM   adds the 2nd and 3rd harmonics (an octave and a twelfth over the note), so the line reads on small speakers.
 *   DROP   a pitch drop on the attack: the note starts DROP semitones (0..24) high and settles to it, exponentially
 *          over D TIME (the tuned kick's boom; with DROP 0 nothing).
 *   GLIDE  the portamento time. The pool decides the voicing by MODE (voice/pool.c, engine.h ENGINE_LEGATO_*):
 *          LEGATO one voice, an overlapping note slides there (no new attack); RETRIG one voice, every note a new
 *          attack that glides from the pitch before (GLIDE above 0); POLY up to 4 voices, no glide. The engine only
 *          obeys the note's legato field: the oscillator's phase never resets on a held voice (no click).
 *   CLICK  the attack transient's level (a damped sine at C TONE, a few ms long; velocity raises it by VELO).
 *   DRIVE  a mix-in of a level-matched soft saturation (exactly the clean path at 0: saturation is never baked in).
 *   TONE   a gentle one-pole low-pass over everything (the oscillator, the click, the drive).
 *
 * Velocity only moves the click (the voice chain sets the level). The level is normalised: the oscillator's own
 * peak (scanned whenever WAVE or HARM move) sits at 0.7, the click adds at most 0.25, and the drive and the low-pass
 * never raise a peak, so no setting runs away. A voice fits ENGINE_VOICE_BYTES: no attached memory, no shared state.
 * The control hook (sub_control) reads WAVE, HARM, DRIVE and TONE live (locks and LFOs) and the render ramps them;
 * DROP, D TIME, GLIDE, CLICK, C TONE and VELO are the note's. Like VA, a voice sounds until the chain's amp envelope
 * ends it (note-off only clears the gate). */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { SUB_MODE, SUB_OCT, SUB_WAVE, SUB_HARM, SUB_DROP, SUB_DTIME, SUB_GLIDE, SUB_CLICK, SUB_CTONE, SUB_DRIVE,
       SUB_TONE, SUB_VELO, SUB_NPARAMS };
enum { SUB_LEGATO, SUB_RETRIG, SUB_POLY, SUB_MODES };

extern const engine_ops_t SUB_OPS;
extern const param_def_t SUB_PARAMS[SUB_NPARAMS];
void sub_register(void);              /* params_register(PG_ENGINE, ENG_SUB, SUB_PARAMS, SUB_NPARAMS) */
void sub_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_SUB) */
