/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ACID engine (0.5.6, id 18; docs/DESIGN.md § Engines): a squelchy mono bass synth. One oscillator (a saw, or a
 * square shaped from a saw as the classic circuit does it) into a resonant diode-ladder-style low-pass (four coupled
 * stages, about 18 dB an octave where it matters, its feedback through a high-pass), whose cutoff a decaying envelope
 * opens on each attack:
 *
 *   WAVE    SAW or SQR.
 *   CUTOFF  the filter's corner before the envelope (60 Hz .. 6 kHz).
 *   RES     the resonance, up to self-oscillation at the top (a soft clip inside the loop holds its level).
 *   ENVMOD  how far the envelope opens the filter (the depth grows with the cutoff, as on the circuit).
 *   DECAY   the filter envelope's decay (30 ms .. 3 s). The filter's only: the level's release is the chain's AMP ENV
 *           REL (r10's rule: no release knob of its own).
 *   ACCENT  what a step's ACCENT does: louder (the unaccented notes sit lower by up to 0.45), a short sharp filter
 *           envelope with a punch on the level, and a charge that pushes the cutoff up and stacks on accents that
 *           follow each other (the "wow"), draining over a quarter second.
 *   DRIVE   a mix-in of a soft clip matched to the clean peak (clean at 0: never louder).
 *   GLIDE   the slide's time (0 .. 500 ms, 60 ms at the start): constant whatever the interval.
 *   MODE    how notes take the voice (voice/pool.c): LEGATO one voice, a note over a held one slides there with no new
 *           attack (a step's SLIDE does that), a note after a gap is a new attack on the same voice (so the filter and
 *           the accent's charge carry on); RETRIG one voice, every note a new attack that glides from the last pitch;
 *           POLY up to 6 voices, no glide.
 *
 * After fm1-x0x's bass engine (GPL-3.0-only) and the MIT model it ports (both in NOTICE): the ladder's coefficients,
 * its feedback high-pass and the envelope-to-cutoff mapping are theirs; the oscillator, the accent's charge, the clip
 * and the drive are this engine's. The level, the velocity, the pan and the amp envelope are the chain's (voice/).
 * CUTOFF, RES, ENVMOD, DRIVE and WAVE are read in the control hook (locks and LFOs); DECAY, ACCENT and GLIDE are the
 * note's. A voice fits ENGINE_VOICE_BYTES: no attached memory, no shared state. Flash code. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { ACID_WAVE, ACID_CUTOFF, ACID_RES, ACID_ENVMOD, ACID_DECAY, ACID_ACCENT, ACID_DRIVE, ACID_GLIDE, ACID_MODE,
       ACID_NPARAMS };
enum { ACID_SAW, ACID_SQR, ACID_WAVES };
enum { ACID_LEGATO, ACID_RETRIG, ACID_POLY, ACID_MODES };

/* a track that gets the engine starts with the amp REL at 10 ms (raw 30): short notes stay apart, a step's SLIDE is
 * what joins two (engine.h engine_start; the REL stays the player's knob) */
#define ACID_NSTART 1u
extern const engine_start_t ACID_START[ACID_NSTART];
extern const engine_ops_t ACID_OPS;
extern const param_def_t ACID_PARAMS[ACID_NPARAMS];
void acid_register(void);             /* params_register(PG_ENGINE, ENG_ACID, ACID_PARAMS, ACID_NPARAMS) */
void acid_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_ACID) */
