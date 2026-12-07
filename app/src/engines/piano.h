/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The PIANO engine: a felt upright (docs/DESIGN.md § Engines): soft, close, a little dark, the piano of lo-fi and
 * boom-bap loops. A struck string is its partials ringing down, so a voice is a bank of damped rotating phasors (the
 * MALLETS form: z *= r e^jw, exact pitch and decay in one complex multiply, no table, no delay line), up to twelve:
 *
 *   the partials   k f0 sqrt((1 + B k^2) / (1 + B)): a stiff string's, stretched by its inharmonicity B (the first
 *                  stays on the note). Ten in the bass, eight, six and four going up; the eighth is never one (the
 *                  hammer strikes an eighth of the way along: that partial's node)
 *   the twins      a second string of the note's two or three, a little off the first and ringing three times as
 *                  long: the slow beat and the two-stage decay (fast at first, then the long tail) of a real unison
 *   the thump      two short low modes of the case, the hammer's knock (HAMMER)
 *
 * The numbers (B and the decay by register, the partials' levels) are tuned to two public-domain recordings of
 * upright pianos, by tools/piano_timbre.py; docs/DESIGN.md has the tables and what was measured.
 *
 * FELT is the practice felt between the hammers and the strings: the strike's low-pass comes down (18 dB an octave,
 * from 810 Hz to 270 Hz at middle C; it follows the key), the onset rounds (2 .. 10 ms) and the ring shortens (to
 * 0.6 x). TONE tilts the strike (close and dark .. open: -6 .. +6 dB an octave). DECAY scales every ring (x0.4 ..
 * x2.5). The damper at note-off is the amp REL's (engine.h engine_rel_q: a T60 of 150 ms in the middle at the
 * track's start REL, 517 ms, scaled by it; the bass strings take longer to stop, the top octave and a half has no
 * dampers at all, as on the instrument). STRIKE (0.5.0) is where the hammer meets the string: an eighth of the way
 * along at its default (that partial's node: the instrument's own tone), near the end a thin, bright, glassy strike,
 * toward the middle a hollow, dark one (the even partials go). AGE is an old instrument: the twins louder (-24
 * .. -6 dB under their string) and further off (0.2 .. 12 cents), and each key a little out (up to 6 cents),
 * always the same key the same way. HAMMER brings the action's knock and the felt's noise in at the strike, PEDAL
 * the damper's and the key's at the note-off: both are mix-ins, silent at 0. VEL is how much velocity opens the
 * felt (timbre only: the chain sets the level). No sustain pedal, no width (a voice is mono: the track has a
 * widener).
 *
 * Everything is the strike's (read at the note-on); PEDAL is read as the key goes up, and the track's tuning turns
 * the partials under a held note (piano_control). The amp envelope is the chain's and REL is the release: it sets the
 * damper and fades over it; a track that gets the engine starts with REL at 517 ms (PIANO_START, engine.h
 * engine_start), room for the damper and PEDAL's noise.
 *
 * Memory: a voice is a handle and the strike's values; its twelve phasors (piano_slot_t, 200 B) come from memory
 * the app hands in once with piano_attach, as CHOIR's sections do (a class in voice/pool.c ENG_CLASS). Without it
 * PIANO is silent. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { PNO_FELT, PNO_TONE, PNO_DECAY, PNO_STRIKE, PNO_AGE, PNO_HAMMER, PNO_PEDAL, PNO_VEL, PNO_OCT,
       PIANO_NPARAMS };                /* (stored: append; STRIKE is RELEASE's old place, 0.5.0) */
#define PIANO_MODES 12u

typedef struct { float c, s, kr, ki; } piano_mode_t;   /* a mode: its phasor and its rotation */
typedef struct {
    uint32_t gen, stamp;              /* the owner's ticket; when it was last heard (0: free) */
    piano_mode_t m[PIANO_MODES];      /* live modes packed at the front */
} piano_slot_t;
#define PIANO_SLOT_BYTES ((uint32_t)sizeof(piano_slot_t))
typedef char grv_piano_slot_pin[sizeof(piano_slot_t) == 200u ? 1 : -1];

extern const engine_ops_t PIANO_OPS;
extern const param_def_t PIANO_PARAMS[PIANO_NPARAMS];
#define PIANO_NSTART 1u
extern const engine_start_t PIANO_START[PIANO_NSTART];
extern const param_def_t PIANO_DAMP_OLD;
float piano_ring(const int16_t *p);   /* the first partial's T60 at C4 (ms), from the track's values p (engine_damp) */   /* RELEASE as it was stored until 0.5.0 (engine.h engine_damp) */   /* the chain's start on a PIANO track: the amp REL 517 ms */
void piano_register(void);            /* params_register(PG_ENGINE, ENG_PIANO, PIANO_PARAMS, PIANO_NPARAMS) */
void piano_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_PIANO) */
/* the voices' memory: room for bytes / PIANO_SLOT_BYTES slots (at most 8; 0: PIANO is silent). Main loop, init */
void piano_attach(void *mem, uint32_t bytes);
uint32_t piano_slots(void);
/* the instrument's tables at a note (A0 21 .. C8 108; the tests', the docs'): the string's inharmonicity B, the
 * first partial's T60 in s at the defaults with no felt, and how many partials and twins a voice has there */
float piano_inharm(float note);
float piano_t60(float note);
uint32_t piano_partials(float note, uint32_t *twins);
/* a voice's live modes (the tests', the picture's: 0 once it is silent or its slot went to another) */
uint32_t piano_voice_modes(const void *voice);
