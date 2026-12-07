/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KEYS engine: electric pianos, a plucked keys and a toy piano, for chords (docs/DESIGN.md § Engines). Four
 * models, each its own instrument:
 *
 *   TINE  a struck tine piano: a round near-sine with a strong 2nd harmonic (an asymmetric pickup), a bell ping at a
 *         slightly stretched 7th and a tick at the strike that ring out in a fraction of a second, and a bark on a
 *         hard hit (the pickup's upper harmonics, fading as the note does); a long sustain (T60 6.5 s at C4).
 *   REED  a struck reed piano: odd-rich (square-ish, hollow, nasal) even when soft, a growl on a hard hit (harmonics
 *         7 and 9 come up 10 dB and more), the reed's bending mode as a clank, a quick first decay over a shorter
 *         sustain (2.8 s).
 *   CLAV  a plucked, bright keyed string (clavichord-like): a band-limited string spectrum heard through two
 *         pickups (TONE blends them, warm and hollow to bright and thin), a brightness snap at the pluck, a short
 *         decay, a quick damper.
 *   TOY   struck metal bars: no harmonics, the bar's own modes (x2.756, x5.404) bright and short, a twin a few cents
 *         sharp for the clang, almost no body (1.1 s).
 *
 * TINE, REED and TOY are modal: the fundamental a unit phasor with its own decay, the pickup's harmonics made from
 * it by the sine recurrence (band-limited by construction: no DC, no aliasing) at weights from the model's pickup
 * table, and up to three strike partials as damped rotating phasors (exact in pitch and decay, no table). The drive
 * (velocity, BARK, HAMMER) moves each harmonic between its soft and full-bark level; TONE tilts the series; the
 * harmonics fade as the note decays. The hammer is a low-pass on the partials' strike levels whose corner rises with
 * HAMMER and velocity (and follows the key by KEYTRK). Velocity drives timbre only: the voice chain sets the level.
 * A note-off engages the damper, which takes the top partials first: its time is the amp REL's (engine.h
 * engine_rel_q: 157 ms at the track's start REL, scaled by it). RING (0.5.0) is how long the strike rings against the
 * note: the bell and the tick (the clav: its snap) x1/8 .. x16 of the model's.
 *
 * Every knob maps into the clean region: harmonic k never passes 2 / k of the fundamental, the clav's resonance stays
 * under Q 3, nothing folds or clips (the bark and the growl are the instrument's own tone; dirt is the FX inserts');
 * the level is normalised so no setting runs away. TREM is an amplitude tremolo (one shared phase for every KEYS
 * voice, so a chord moves together); a stereo pan tremolo needs a stereo engine output (the contract is mono):
 * until then, LFO 3 on PAN does it for the track.
 *
 * A voice fits ENGINE_VOICE_BYTES: no attached memory. The control hook (keys_control) reads TONE, BARK, TREM and
 * T RATE live (locks and LFOs) and the render ramps them. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { KEYS_MODEL, KEYS_TONE, KEYS_BARK, KEYS_HAMMER, KEYS_BELL, KEYS_DECAY, KEYS_RING, KEYS_TREM, KEYS_TRATE,
       KEYS_KEYTRK, KEYS_VEL, KEYS_OCT, KEYS_NPARAMS };   /* (stored: RING is RELEASE's old place, 0.5.0) */
enum { KEYS_TINE, KEYS_REED, KEYS_CLAV, KEYS_TOY, KEYS_MODELS };

extern const engine_ops_t KEYS_OPS;
extern const param_def_t KEYS_PARAMS[KEYS_NPARAMS];
void keys_register(void);             /* params_register(PG_ENGINE, ENG_KEYS, KEYS_PARAMS, KEYS_NPARAMS) */
void keys_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_KEYS) */
extern const param_def_t KEYS_DAMP_OLD;   /* RELEASE as it was stored until 0.5.0 (engine.h engine_damp) */
float keys_ring(const int16_t *p);    /* the note's T60 at C4 (ms), from the track's values p (engine_damp) */
