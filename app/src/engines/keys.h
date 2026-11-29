/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KEYS engine: electric pianos and a plucked keys, for chords (docs/DESIGN.md § Engines). Four models:
 *
 *   TINE  a struck tine piano: a long, warm fundamental, a bell of inharmonic tine partials at the strike that rings
 *         out in a fraction of a second, and a magnetic pickup whose harmonics (even-rich) grow with how hard the
 *         tine swings past it: the bark of a hard hit.
 *   REED  a struck reed piano: a shorter, nasal tone (cantilever partials, x6.27 and x17.55) and an odd-rich pickup
 *         that growls on a hard hit.
 *   CLAV  a plucked, bright keyed string (clavichord-like): a band-limited string spectrum heard through two
 *         pickups (TONE blends them, warm and hollow to bright and thin), a brightness snap at the pluck, a short
 *         decay, a quick damper.
 *   TOY   a soft struck-rod bell keys: an octave partial and two bell partials over a pure fundamental.
 *
 * The three struck models are modal: four damped rotating phasors (the fundamental and three partials, exact in
 * pitch and decay, no table), and the pickup's harmonics 2..5 made from the fundamental's phasor (Im z^k: band-
 * limited by construction, they fade as the note decays, with no DC and no aliasing). The hammer is a low-pass on the
 * partials' strike levels whose corner rises with HAMMER and velocity (and follows the key by KEYTRK). Velocity
 * drives timbre only: the voice chain sets the level. A note-off engages the damper (RELEASE), which takes the top
 * partials first.
 *
 * Every knob maps into the clean region: the pickup's harmonics stay under the fundamental, the clav's resonance
 * under Q 3, nothing folds or clips; the level is normalised so no setting runs away. TREM is an amplitude tremolo
 * (one shared phase for every KEYS voice, so a chord moves together); a stereo pan tremolo needs a stereo engine
 * output (the contract is mono): until then, LFO 3 on PAN does it for the track.
 *
 * A voice fits ENGINE_VOICE_BYTES: no attached memory. The control hook (keys_control) reads TONE, BARK, TREM and
 * T RATE live (locks and LFOs) and the render ramps them. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { KEYS_MODEL, KEYS_TONE, KEYS_BARK, KEYS_HAMMER, KEYS_BELL, KEYS_DECAY, KEYS_RELEASE, KEYS_TREM, KEYS_TRATE,
       KEYS_KEYTRK, KEYS_VEL, KEYS_OCT, KEYS_NPARAMS };
enum { KEYS_TINE, KEYS_REED, KEYS_CLAV, KEYS_TOY, KEYS_MODELS };

extern const engine_ops_t KEYS_OPS;
extern const param_def_t KEYS_PARAMS[KEYS_NPARAMS];
void keys_register(void);             /* params_register(PG_ENGINE, ENG_KEYS, KEYS_PARAMS, KEYS_NPARAMS) */
void keys_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_KEYS) */
