/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "chain.h"
#include "lfo.h"
#include "svf.h"

static const char *const TYPE_NAMES[SVF_TYPES] = {"LP", "BP", "HP"};

/* the defaults leave a sound as its engine made it: the filter open, sustain full, a short release */
const param_def_t CH_FILTER[CH_FILTER_N] = {
    {"CUTOFF", 0, 127, 127, PF_HZ, PC_EXP, 74, 0, 0, 20.0f, 18000.0f},
    {"RESO", 0, 100, 0, PF_PCT, PC_LIN, 71, 0, 0, 0.0f, 1.0f},
    {"TYPE", 0, SVF_TYPES - 1, SVF_LP, PF_ENUM, PC_LIN, 0, 0, TYPE_NAMES, 0.0f, 0.0f},
    {"KEYTRK", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"ENV", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},
    {"VEL", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},
};
const param_def_t CH_FENV[CH_FENV_N] = {
    {"ATK", 0, 127, 0, PF_MS, PC_EXP, 0, 0, 0, 0.5f, 10000.0f},
    {"DEC", 0, 127, 70, PF_MS, PC_EXP, 0, 0, 0, 1.0f, 20000.0f},
    {"SUS", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"REL", 0, 127, 64, PF_MS, PC_EXP, 0, 0, 0, 1.0f, 20000.0f},
    {"A CRV", -100, 100, 20, PF_BIP, PC_LIN, 0, 0, 0, -100.0f, 100.0f},
    {"D CRV", -100, 100, 50, PF_BIP, PC_LIN, 0, 0, 0, -100.0f, 100.0f},
};
const param_def_t CH_AENV[CH_AENV_N] = {
    {"ATK", 0, 127, 0, PF_MS, PC_EXP, 73, 0, 0, 0.5f, 10000.0f},
    {"DEC", 0, 127, 70, PF_MS, PC_EXP, 75, 0, 0, 1.0f, 20000.0f},
    {"SUS", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"REL", 0, 127, 64, PF_MS, PC_EXP, 72, 0, 0, 1.0f, 20000.0f},
    {"A CRV", -100, 100, 20, PF_BIP, PC_LIN, 0, 0, 0, -100.0f, 100.0f},
    {"D CRV", -100, 100, 50, PF_BIP, PC_LIN, 0, 0, 0, -100.0f, 100.0f},
    {"VEL", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};

#define LFO_DEFS(dest)                                                                                         \
    {                                                                                                          \
        {"SHAPE", 0, LFO_SHAPES - 1, LFO_SINE, PF_ENUM, PC_LIN, 0, 0, LFO_SHAPE_NAMES, 0.0f, 0.0f},           \
        {"RATE", 0, 127, 64, PF_HZ, PC_EXP, 76, 0, 0, 0.05f, 40.0f},                                          \
        {"DEPTH", -100, 100, 0, PF_BIP, PC_LIN, 77, 0, 0, -1.0f, 1.0f},                                       \
        {"DEST", -1, PID_COUNT - 1, (dest), PF_DEST, PC_LIN, 0, PF_NOLOCK, 0, 0.0f, 0.0f},                    \
        {"SYNC", 0, LFO_SYNCS - 1, 0, PF_ENUM, PC_LIN, 0, 0, LFO_SYNC_NAMES, 0.0f, 0.0f},                     \
        {"MODE", 0, LFO_MODES - 1, LFO_FREE, PF_ENUM, PC_LIN, 0, 0, LFO_MODE_NAMES, 0.0f, 0.0f},              \
        {"PHASE", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},                                            \
    }
/* LFO 1 on the cutoff, 2 on the volume (tremolo), 3 on the pan: DEPTH is audible from the start */
const param_def_t CH_LFO[3][CH_LFO_N] = {LFO_DEFS(PID_FILTER + CH_CUTOFF), LFO_DEFS(PID_VOL), LFO_DEFS(PID_PAN)};

/* RATE and GRIT: a voice takes them at its note-on (voice/pool.c vc_rate), so a lock plays that note lowered */
static const char *const VRATE_NAMES[TRATE_N] = {"GLB", "44K", "22K", "11K"};
static const char *const GRIT_NAMES[TGRIT_N] = {"GLB", "CLEAN", "GRIT"};
static const char *const STRUM_NAMES[STM_COUNT] = {"UP", "DOWN", "ALT", "RANDOM"};
static const char *const FOLLOW_NAMES[FOL_COND + 1] = {"OFF", "T1", "T2", "T3", "T4", "T5", "T6", "T7", "T8", "T9",
                                                       "T10", "T11", "T12", "COND"};
static const char *const FIT_NAMES[2] = {"ROOT", "TONES"};
const param_def_t CH_TRACK[CH_TRACK_N] = {
    {"RATE", 0, TRATE_N - 1, TRATE_GLOBAL, PF_ENUM, PC_LIN, 0, 0, VRATE_NAMES, 0.0f, 0.0f},
    {"GRIT", 0, TGRIT_N - 1, TGRIT_GLOBAL, PF_ENUM, PC_LIN, 0, 0, GRIT_NAMES, 0.0f, 0.0f},
    /* the track's tuning (every engine; a MIDI track: whole semitones transpose, the rest is pitch bend) */
    {"PITCH", -24, 24, 0, PF_ST, PC_LIN, 0, 0, 0, -24.0f, 24.0f},
    {"FINE", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},
    /* a trig's note (SEL TUNE K3, melodic and MIDI tracks): locked on a step it moves the step's chord; unlocked it is
     * the track's note (project_base: track_t.note); the scale's notes in in-key mode */
    {"NOTE", 0, 127, 60, PF_NOTE, PC_LIN, 0, PF_NOMOD | PF_INKEY, 0, 0.0f, 127.0f},
    /* PITCH ENV (chain.h): the times on the other envelopes' maps (ATK's, DEC's), DECAY's raw range moved so that
     * a stored 0 is its default */
    {"AMOUNT", -CH_PE_ST, CH_PE_ST, 0, PF_ST, PC_LIN, 0, PF_NOMOD, 0, -(float)CH_PE_ST, (float)CH_PE_ST},
    {"ATTACK", 0, 127, 0, PF_MS, PC_EXP, 0, PF_NOMOD, 0, 0.5f, 10000.0f},
    {"DECAY", -64, 63, 0, PF_MS, PC_EXP, 0, PF_NOMOD, 0, 1.0f, 20000.0f},
    {"CURVE", -100, 100, 50, PF_BIP, PC_LIN, 0, PF_NOMOD, 0, -100.0f, 100.0f},
    /* STRUM (chain.h): the chord's spread, 2 ms a step; which way; the gaps even (0), closing up (+) or opening
     * out (-) along the chord; small random differences in time and level; later notes softer (-) or the first
     * ones softer (+). Every default 0: no strum */
    {"TIME", 0, 125, 0, PF_MS, PC_LIN, 0, PF_NOMOD, 0, 0.0f, 250.0f},
    {"MODE", 0, STM_COUNT - 1, STM_UP, PF_ENUM, PC_LIN, 0, PF_NOMOD, STRUM_NAMES, 0.0f, 0.0f},
    {"SHAPE", -100, 100, 0, PF_BIP, PC_LIN, 0, PF_NOMOD, 0, -100.0f, 100.0f},
    {"HUMAN", 0, 100, 0, PF_PCT, PC_LIN, 0, PF_NOMOD, 0, 0.0f, 1.0f},
    {"TAPER", -100, 100, 0, PF_BIP, PC_LIN, 0, PF_NOMOD, 0, -100.0f, 100.0f},
    /* FOLLOW, FIT (0.5.5, params.h PID_FOLLOW; seq/follow.h): whose chords the track's notes move into, and how */
    {"FOLLOW", 0, FOL_COND, 0, PF_ENUM, PC_LIN, 0, PF_NOLOCK | PF_NOMOD, FOLLOW_NAMES, 0.0f, 0.0f},
    {"FIT", FIT_ROOT, FIT_TONES, FIT_ROOT, PF_ENUM, PC_LIN, 0, PF_NOLOCK | PF_NOMOD, FIT_NAMES, 0.0f, 0.0f},
};
typedef char ch_penv_id[PID_PENV == 93 && CH_TRACK_N == 16 ? 1 : -1];   /* (stored ids: 93 AMOUNT .. 96 CURVE) */
typedef char ch_strum_id[PID_STRUM == 97 && PID_TRACK + CH_ST_TIME == PID_STRUM && CH_ST_TAPER - CH_ST_TIME == ST_TAPER
                         && ST_N == 5 ? 1 : -1];   /* (stored ids: 97 TIME .. 101 TAPER) */
typedef char ch_note_id[PID_TRACK + CH_NOTE == PID_NOTE ? 1 : -1];
typedef char ch_follow_id[PID_TRACK + CH_FOLLOW == PID_FOLLOW && PID_FOLLOW == 102 && PID_FIT == 103 ? 1 : -1];   /* (params.h names it for the sequencer) */

void chain_register(void)
{
    params_register(PG_TRACK, 0, CH_TRACK, CH_TRACK_N);
    params_register(PG_FILTER, 0, CH_FILTER, CH_FILTER_N);
    params_register(PG_FENV, 0, CH_FENV, CH_FENV_N);
    params_register(PG_AENV, 0, CH_AENV, CH_AENV_N);
    params_register(PG_LFO1, 0, CH_LFO[0], CH_LFO_N);
    params_register(PG_LFO2, 0, CH_LFO[1], CH_LFO_N);
    params_register(PG_LFO3, 0, CH_LFO[2], CH_LFO_N);
}
