/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The voice chain's parameters (docs/DESIGN.md § Parameters, § Per-track voice chain): FILTER, FILTER ENV,
 * AMP ENV and LFO 1-3, one table each, and the TRACK group's RATE and GRIT (§ Lo-fi rate: the rate a track's voices
 * render at, and how they come back to 44.1 kHz), registered by chain_register (core_register_params). Their
 * positions in the group are the CH_* below; the stored ids are PID_<group> + that. Append only (ids are stored in
 * projects). */
#pragma once
#include <stdint.h>
#include "../seq/params.h"

enum { CH_CUTOFF, CH_RESO, CH_TYPE, CH_KEYTRK, CH_ENVAMT, CH_VELAMT, CH_FILTER_N };
enum { CH_ATK, CH_DEC, CH_SUS, CH_REL, CH_ACRV, CH_DCRV, CH_AVEL, CH_FENV_N = CH_AVEL, CH_AENV_N };
enum { CH_SHAPE, CH_RATE, CH_DEPTH, CH_DEST, CH_SYNC, CH_MODE, CH_PHASE, CH_LFO_N };
/* the TRACK group (ids 88..): RATE (GLOBAL: the project's, or 44 / 22 / 11 kHz) and GRIT (GLOBAL, CLEAN: band-
 * limited back to 44.1 kHz, GRIT: sample repeat, the images kept), read at each note-on (a lock: that note's); PITCH
 * (-24..+24 semitones) and FINE (-100..+100 cents), every engine's tuning on top of its own: the pool hands their
 * sum, locks and LFOs in, to the engine as engine_note_t.pitch (semitones) at the note-on and every control tick */
/* NOTE (0.2.22, seq/params.h PID_NOTE): a trig's note as a p-lock, not an LFO destination; its base is track_t.note */
/* PITCH ENV (0.3.13, ids 93..96; voice/pool.c penv_*): a melodic voice's pitch starts on the note, goes AMOUNT
 * semitones away over ATTACK (at its minimum: the note starts there) and comes back over DECAY, CURVE bending both
 * as an envelope's curve does (env_k). Read at the note-on and kept for the note (a lock is that note's, like RATE);
 * AMOUNT 0 is off and costs nothing. Not LFO destinations. A project from before holds 0 in all four (the ids were
 * spare, project_clamp kept them 0): AMOUNT 0 off, ATTACK 0 its minimum, DECAY 0 the default (its raw range is
 * -64..63 for that: the amp DEC's 1 ms .. 20 s, 147 ms at 0), CURVE 0 straight (a new track's: +50) */
/* STRUM (0.4.2, ids 97..101; seq/params.h PID_STRUM, played by seq.c): TIME MODE SHAPE HUMAN TAPER. Read where the
 * chord is queued (a step's lock is that chord's); not LFO destinations */
enum { CH_VRATE, CH_GRIT, CH_PITCH, CH_FINE, CH_NOTE, CH_PE_AMT, CH_PE_ATK, CH_PE_DEC, CH_PE_CRV, CH_ST_TIME,
       CH_ST_MODE, CH_ST_SHAPE, CH_ST_HUMAN, CH_ST_TAPER, CH_FOLLOW, CH_FIT, CH_TRACK_N };
enum { PID_RATE = PID_TRACK + CH_VRATE, PID_GRIT = PID_TRACK + CH_GRIT, PID_PITCH = PID_TRACK + CH_PITCH,
       PID_FINE = PID_TRACK + CH_FINE, PID_PENV = PID_TRACK + CH_PE_AMT };
#define CH_PE_ST 48                   /* AMOUNT's reach, semitones either way */
enum { TRATE_GLOBAL, TRATE_44, TRATE_22, TRATE_11, TRATE_N };
enum { TGRIT_GLOBAL, TGRIT_CLEAN, TGRIT_GRIT, TGRIT_N };

#define CH_ENV_OCT 7.0f               /* FILTER ENV +-100 %: +-7 octaves of cutoff */
#define CH_VEL_OCT 4.0f               /* FILTER VEL +-100 %: velocity 1 is 4 octaves from velocity 127 */

extern const param_def_t CH_FILTER[CH_FILTER_N];
extern const param_def_t CH_FENV[CH_FENV_N];
extern const param_def_t CH_AENV[CH_AENV_N];
extern const param_def_t CH_LFO[3][CH_LFO_N];   /* one per LFO: the default destinations differ */
extern const param_def_t CH_TRACK[CH_TRACK_N];

void chain_register(void);
