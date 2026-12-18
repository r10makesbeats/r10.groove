/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The insert FX (docs/DESIGN.md § FX): one slot (fxi_t) runs any type. Parameters arrive raw (fxi_set /
 * fxi_control) and map through their own table's curve (params_physf), so the knob, a lock and an LFO all mean the
 * same thing; targets are recomputed once a block when one moved and ramped across the block. Saturation is never
 * baked in: SAT, CLIP and TAPE's SAT are mixed in, and every other type is clean at its defaults' drive. */
#include "fx.h"
#include "../voice/cost_tables.h"
#include "fx_dsp.h"
#include "../voice/svf.h"

#define SR GROOVE_SR
#define SRH_ (0.5f * GROOVE_SR)

/* ---- the tables ------------------------------------------------------------------------------------------------ */
static const char *const TYPES[FX_INSERT_COUNT] = {"NONE", "SAT",   "CLIP",   "COMP",  "CHORUS", "EQ3",
                                                   "DJFILT", "CRUSH", "TAPE", "VINYL", "DUCK", "PHASER",
                                                   "GATE",  "FUZZ",  "SAMPLR", "TRANS", "RING", "CODEC"};
static const char *const SATM[2] = {"TAPE", "TUBE"};
static const char *const CLIPM[2] = {"SMOOTH", "GRIT"};
static const char *const COMPM[3] = {"PEAK", "RMS", "PUNCH"};
static const char *const DUCKM[2] = {"TRIG", "FOLLOW"};
static const char *const DUCKSRC[DUCK_SOURCES] = {
    "OFF",   "TRK 1", "TRK 2", "TRK 3", "TRK 4", "TRK 5", "TRK 6", "TRK 7", "TRK 8", "TRK 9", "TRK 10", "TRK 11",
    "TRK 12", "K1 S1", "K1 S2", "K1 S3", "K1 S4", "K1 S5", "K1 S6", "K1 S7", "K1 S8", "K1 S9", "K1 S10", "K1 S11",
    "K2 S1", "K2 S2", "K2 S3", "K2 S4", "K2 S5", "K2 S6", "K2 S7", "K2 S8", "K2 S9", "K2 S10", "K2 S11"};

static const char *const PHSYNC[PH_SYNCS] = {"4 BAR", "2 BAR", "1 BAR", "1/2", "1/4", "1/8", "1/8T", "1/16", "1/32"};
static const float PH_SYNC_STEPS[PH_SYNCS] = {64.0f, 32.0f, 16.0f, 8.0f, 4.0f, 2.0f, 4.0f / 3.0f, 1.0f, 0.5f};
static const char *const PHST[4] = {"4", "6", "8", "12"};
static const char *const GTM[3] = {"GATE", "TREM", "PAN"};
static const char *const GTRATE[GT_RATES] = {"1 BAR", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const float GT_RATE_STEPS[GT_RATES] = {16.0f, 8.0f, 4.0f, 8.0f / 3.0f, 2.0f, 4.0f / 3.0f, 1.0f, 2.0f / 3.0f,
                                              0.5f};
static const char *const GTPAT[GT_PATTERNS] = {"ALL",    "8THS",  "OFFBEAT", "4THS", "DOTTED", "3-3-2",
                                               "GALLOP", "BOUNCE", "TRANCE1", "TRANCE2", "CHOP", "HALVES",
                                               "BUILD",  "SYNCO", "PUMP",    "RANDOM"};
/* the patterns' 16 steps, the first in the top bit (RANDOM: drawn a bar at a time) */
static const uint16_t GT_PAT[GT_PATTERNS] = {0xFFFFu, 0xAAAAu, 0x2222u, 0x8888u, 0x9249u, 0x9292u, 0xBBBBu, 0xDDDDu,
                                             0xEEEEu, 0xDADAu, 0xCCCCu, 0xFF00u, 0x88AFu, 0x9229u, 0x7777u, 0x0000u};
static const char *const GTSW[1] = {"TRACK"};
static const char *const FZM[3] = {"FUZZ", "RECTFY", "FOLD"};
static const char *const VSRATE[VS_RATES] = {"39K", "32K", "26K", "22K", "16K", "11K", "8K"};
static const float VS_RATE_HZ[VS_RATES] = {39062.0f, 32000.0f, 26040.0f, 22050.0f, 16000.0f, 11025.0f, 8000.0f};
static const char *const RMKEY[RM_KEYS] = {"FREE", "x1/2", "x1", "x3/2", "x2", "x3", "x4"};
static const float RM_KEY_X[RM_KEYS] = {0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f};
static const char *const RMM[2] = {"RING", "AM"};
static const char *const RMS[3] = {"SINE", "TRI", "SQUARE"};

#define TYPEDEF {"TYPE", 0, FX_INSERT_COUNT - 1, FX_NONE, PF_ENUM, PC_LIN, 0, PF_NOLOCK, TYPES, 0.0f, 0.0f}

static const param_def_t T_NONE[1] = {TYPEDEF};
static const param_def_t T_SAT[1 + SAT_N] = {
    TYPEDEF,
    {"DRIVE", 0, 100, 35, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 30.0f},        /* dB into the curve */
    {"TONE", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},       /* tilt: dark .. bright */
    {"BIAS", 0, 100, 20, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},          /* asymmetry: even harmonics */
    {"MODE", 0, 1, SAT_TAPE, PF_ENUM, PC_LIN, 0, 0, SATM, 0.0f, 0.0f},
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"LEVEL", -24, 12, 0, PF_BIP, PC_LIN, 0, 0, 0, -24.0f, 12.0f},      /* dB */
};
static const param_def_t T_CLIP[1 + CLIP_N] = {
    TYPEDEF,
    {"DRIVE", 0, 36, 6, PF_BIP, PC_LIN, 0, 0, 0, 0.0f, 36.0f},          /* dB */
    {"CEIL", -24, 0, 0, PF_BIP, PC_LIN, 0, 0, 0, -24.0f, 0.0f},         /* dB: where it clips, and its output */
    {"KNEE", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 0.9f},          /* hard .. round */
    {"MODE", 0, 1, CLIP_SMOOTH, PF_ENUM, PC_LIN, 0, 0, CLIPM, 0.0f, 0.0f},
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};
static const param_def_t T_COMP[1 + COMP_N] = {
    TYPEDEF,
    {"THRESH", -48, 0, -18, PF_BIP, PC_LIN, 0, 0, 0, -48.0f, 0.0f},
    {"RATIO", 1, 20, 4, PF_INT, PC_LIN, 0, 0, 0, 1.0f, 20.0f},
    {"ATTACK", 0, 100, 50, PF_MS, PC_EXP, 0, 0, 0, 0.1f, 100.0f},
    {"RELEASE", 0, 100, 40, PF_MS, PC_EXP, 0, 0, 0, 10.0f, 2000.0f},
    {"MAKEUP", 0, 24, 3, PF_BIP, PC_LIN, 0, 0, 0, 0.0f, 24.0f},
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},          /* parallel compression below 100 */
    {"MODE", 0, 2, COMP_PUNCH, PF_ENUM, PC_LIN, 0, 0, COMPM, 0.0f, 0.0f},
};
static const param_def_t T_CHO[1 + CHO_N] = {
    TYPEDEF,
    {"RATE", 0, 100, 30, PF_HZ, PC_EXP, 0, 0, 0, 0.05f, 8.0f},
    {"DEPTH", 0, 100, 50, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
    {"WIDTH", 0, 100, 70, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"VOICES", 1, 2, 2, PF_INT, PC_LIN, 0, PF_NOLOCK, 0, 1.0f, 2.0f},
    {"FDBK", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 0.7f},           /* towards a flanger */
    {"MIX", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};
static const param_def_t T_EQ[1 + EQ_N] = {
    TYPEDEF,
    {"LOW", -15, 15, 0, PF_BIP, PC_LIN, 0, 0, 0, -15.0f, 15.0f},
    {"LFREQ", 0, 100, 40, PF_HZ, PC_EXP, 0, 0, 0, 30.0f, 600.0f},
    {"MID", -15, 15, 0, PF_BIP, PC_LIN, 0, 0, 0, -15.0f, 15.0f},
    {"MFREQ", 0, 100, 50, PF_HZ, PC_EXP, 0, 0, 0, 100.0f, 8000.0f},
    {"MID Q", 0, 100, 40, PF_PCT, PC_EXP, 0, 0, 0, 0.3f, 6.0f},
    {"HIGH", -15, 15, 0, PF_BIP, PC_LIN, 0, 0, 0, -15.0f, 15.0f},
    {"HFREQ", 0, 100, 50, PF_HZ, PC_EXP, 0, 0, 0, 1500.0f, 16000.0f},
};
static const param_def_t T_DJ[1 + DJ_N] = {
    TYPEDEF,
    {"FILTER", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},     /* low-pass left, high-pass right */
    {"RESO", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};
static const param_def_t T_CRUSH[1 + CR_N] = {
    TYPEDEF,
    {"BITS", 1, 16, 8, PF_INT, PC_LIN, 0, 0, 0, 1.0f, 16.0f},
    {"RATE", 0, 100, 30, PF_HZ, PC_EXP, 0, 0, 0, 44100.0f, 300.0f},
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};
static const param_def_t T_TAPE[1 + TAPE_N] = {
    TYPEDEF,
    {"WOW", 0, 100, 25, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
    {"FLUTTR", 0, 100, 20, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
    {"SAT", 0, 100, 20, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"HISS", 0, 100, 10, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
    {"AGE", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};
static const param_def_t T_VINYL[1 + VIN_N] = {
    TYPEDEF,
    {"CRACKL", 0, 100, 40, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
    {"POPS", 0, 100, 20, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
    {"WEAR", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"RUMBLE", 0, 100, 20, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
    {"HISS", 0, 100, 20, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
};
static const param_def_t T_DUCK[1 + DUCK_N] = {
    TYPEDEF,
    {"SOURCE", 0, DUCK_SOURCES - 1, DUCK_SRC_KIT, PF_ENUM, PC_LIN, 0, PF_NOLOCK, DUCKSRC, 0.0f, 0.0f},   /* kit 1's kick */
    {"DEPTH", 0, 100, 70, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"ATTACK", 0, 100, 25, PF_MS, PC_EXP, 0, 0, 0, 0.1f, 50.0f},
    {"HOLD", 0, 100, 0, PF_MS, PC_LIN, 0, 0, 0, 0.0f, 300.0f},
    {"RELEASE", 0, 100, 50, PF_MS, PC_EXP, 0, 0, 0, 10.0f, 1500.0f},
    {"CURVE", -100, 100, 40, PF_BIP, PC_LIN, 0, 0, 0, -100.0f, 100.0f},
    {"MODE", 0, 1, DUCK_TRIG, PF_ENUM, PC_LIN, 0, PF_NOLOCK, DUCKM, 0.0f, 0.0f},
};

static const param_def_t T_PHASER[1 + PH_N] = {
    TYPEDEF,
    {"RATE", -PH_SYNCS, 100, -7, PF_RATE, PC_EXP, 0, 0, PHSYNC, 0.02f, 12.0f},   /* 1 BAR; 0..100 free Hz */
    {"DEPTH", 0, 100, 60, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 3.0f},         /* the sweep: +- octaves */
    {"CENTER", 0, 100, 50, PF_HZ, PC_EXP, 0, 0, 0, 120.0f, 5000.0f},
    {"FDBK", -100, 100, 30, PF_BIP, PC_LIN, 0, 0, 0, -0.9f, 0.9f},
    {"STAGES", 0, 3, PH_6, PF_ENUM, PC_LIN, 0, PF_NOLOCK, PHST, 0.0f, 0.0f},
    {"STEREO", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 0.5f},         /* the right sweep's phase offset (cycles) */
    {"MIX", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},           /* 50: the deepest notches; 100 vibrato */
};
static const param_def_t T_GATE[1 + GT_N] = {
    TYPEDEF,
    {"MODE", 0, 2, GT_GATE, PF_ENUM, PC_LIN, 0, 0, GTM, 0.0f, 0.0f},
    {"RATE", 0, GT_RATES - 1, 6, PF_ENUM, PC_LIN, 0, 0, GTRATE, 0.0f, 0.0f},   /* a step (GATE), a cycle: 1/16 */
    {"PATTRN", 0, GT_PATTERNS - 1, 8, PF_ENUM, PC_LIN, 0, 0, GTPAT, 0.0f, 0.0f},   /* TRANCE1 */
    {"SHAPE", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* square .. sine */
    {"DEPTH", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"SWING", GT_SWING_TRACK, 75, GT_SWING_TRACK, PF_INT, PC_LIN, 0, 0, GTSW, 49.0f, 75.0f},   /* TRACK, 50..75 % */
    {"SMOOTH", 0, 100, 25, PF_MS, PC_EXP, 0, 0, 0, 0.5f, 40.0f},       /* the edges (ms) */
};
static const param_def_t T_FUZZ[1 + FZ_N] = {
    TYPEDEF,
    {"MODE", 0, 2, FZ_FUZZ, PF_ENUM, PC_LIN, 0, 0, FZM, 0.0f, 0.0f},
    {"DRIVE", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},          /* FUZZ / RECTFY 0..48 dB; FOLD 1..8 folds */
    {"SHAPE", -100, 100, 20, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},     /* FUZZ, FOLD: the bias; RECTFY half .. full */
    {"TONE", -100, 100, -20, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},
    {"GATE", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},           /* the input's gate (OFF, -72 .. -12 dBFS) */
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"LEVEL", -24, 12, 0, PF_BIP, PC_LIN, 0, 0, 0, -24.0f, 12.0f},
};
static const param_def_t T_SAMPLER[1 + VS_N] = {
    TYPEDEF,
    {"BITS", 8, 16, 12, PF_INT, PC_LIN, 0, 0, 0, 8.0f, 16.0f},
    {"RATE", 0, VS_RATES - 1, 2, PF_ENUM, PC_LIN, 0, 0, VSRATE, 0.0f, 0.0f},   /* 26 kHz */
    {"SPEED", 0, 24, 0, PF_ST, PC_LIN, 0, 0, 0, 0.0f, 24.0f},           /* sampled +N st fast, played back down */
    {"DRIVE", 0, 100, 20, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"NOISE", 0, 100, 15, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};
static const param_def_t T_TRANS[1 + TR_N] = {
    TYPEDEF,
    {"ATTACK", -100, 100, 40, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},    /* +-15 dB on the onsets */
    {"SUSTN", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},      /* +-12 dB on the tails */
    {"SPEED", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* fast .. slow detectors */
    {"CLIP", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"OUT", -24, 12, 0, PF_BIP, PC_LIN, 0, 0, 0, -24.0f, 12.0f},
};
static const param_def_t T_RING[1 + RM_N] = {
    TYPEDEF,
    {"FREQ", 0, 100, 65, PF_HZ, PC_EXP, 0, 0, 0, 0.5f, 5000.0f},
    {"FINE", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},       /* +- a semitone */
    {"KEY", 0, RM_KEYS - 1, 0, PF_ENUM, PC_LIN, 0, 0, RMKEY, 0.0f, 0.0f},   /* FREE, or x the track's last note */
    {"MODE", 0, 1, RM_RING, PF_ENUM, PC_LIN, 0, 0, RMM, 0.0f, 0.0f},
    {"SHAPE", 0, 2, RM_SINE, PF_ENUM, PC_LIN, 0, 0, RMS, 0.0f, 0.0f},
    {"SWEEP", 0, 100, 0, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 2.0f},          /* +- octaves, a cycle a bar */
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};

static const param_def_t T_CODEC[1 + CX_N] = {
    TYPEDEF,
    {"AMOUNT", 0, 100, 60, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"GLITCH", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"MIX", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};

const param_def_t *const FXI_PARAMS[FX_INSERT_COUNT] = {T_NONE,   T_SAT,     T_CLIP,  T_COMP, T_CHO,    T_EQ,
                                                        T_DJ,     T_CRUSH,   T_TAPE,  T_VINYL, T_DUCK,  T_PHASER,
                                                        T_GATE,   T_FUZZ,    T_SAMPLER, T_TRANS, T_RING, T_CODEC};
const uint8_t FXI_COUNT[FX_INSERT_COUNT] = {1,           1 + SAT_N, 1 + CLIP_N, 1 + COMP_N, 1 + CHO_N, 1 + EQ_N,
                                            1 + DJ_N,    1 + CR_N,  1 + TAPE_N, 1 + VIN_N,  1 + DUCK_N, 1 + PH_N,
                                            1 + GT_N,    1 + FZ_N,  1 + VS_N,   1 + TR_N,   1 + RM_N, 1 + CX_N};

void fx_register_params(void)
{
    uint32_t t;
    for (t = 0; t < FX_INSERT_COUNT; t++) {
        params_register(PG_INS1, t, FXI_PARAMS[t], FXI_COUNT[t]);
        params_register(PG_INS2, t, FXI_PARAMS[t], FXI_COUNT[t]);
    }
}

/* ---- the shared kernels ---------------------------------------------------------------------------------------- */
#define DB_PER_LOG2 6.0206f
#define FXI_INL static inline __attribute__((always_inline))   /* force specialisation where it matters */

void fxk_comp_set(fxk_comp_t *c, float thr, float ratio, float att, float rel, float mk, float mix, uint32_t mode)
{
    float sr4;
    c->blk = 16u;                     /* the detector once every 16 frames (RMS from every other frame) */
    sr4 = SR / (float)c->blk;
    c->thr = thr;
    c->slope = 1.0f - 1.0f / fm_maxf(ratio, 1.0f);
    c->knee = 6.0f;
    c->ka = fxu_tc(att, sr4);
    c->kr = fxu_tc(mode == COMP_PUNCH ? rel * 0.25f : rel, sr4);
    c->ka2 = fxu_tc(att * 4.0f, sr4);
    c->kr2 = fxu_tc(rel * 2.0f, sr4);
    c->makeup = fm_db2lin(mk);
    c->mix = mix;
    c->mode = mode;
}

void fxk_comp_reset(fxk_comp_t *c)
{
    c->gs = c->gs2 = c->ms = 0.0f;
    c->g = c->makeup;
}

static float comp_curve(const fxk_comp_t *c, float lvl)
{
    float over = lvl - c->thr, h = 0.5f * c->knee;
    if (over <= -h)
        return 0.0f;
    if (over < h)
        return c->slope * (over + h) * (over + h) / (2.0f * c->knee);
    return c->slope * over;
}

FXI_INL void comp_core(fxk_comp_t *c, float *l, float *r, uint32_t n, const int st)
{
    uint32_t i, j, m, B = c->blk;
    float kms = fxu_tc(8.0f, SR / (float)B), mix = c->mix;
    for (i = 0; i < n; i += m) {
        float pk = 0.0f, sq = 0.0f, lvl, gr, gdb, gt, g, dg;
        m = n - i < B ? n - i : B;
        if (c->mode == COMP_RMS) {
            for (j = i; j < i + m; j += 2u)
                sq += st ? 0.5f * (l[j] * l[j] + r[j] * r[j]) : l[j] * l[j];
            c->ms += kms * (sq * 2.0f / (float)m - c->ms) + FXU_DN;
            lvl = 0.5f * DB_PER_LOG2 * fm_log2f(c->ms * 2.0f + 1e-12f);   /* a sine's RMS x sqrt 2: its peak */
        } else {
            float p1 = 0.0f, p2 = 0.0f, p3 = 0.0f;   /* (four running maxima: no chain a frame) */
            for (j = i; j + 3u < i + m; j += 4u) {
                pk = fm_maxf(pk, fm_fabsf(l[j]));
                p1 = fm_maxf(p1, fm_fabsf(l[j + 1u]));
                p2 = fm_maxf(p2, fm_fabsf(l[j + 2u]));
                p3 = fm_maxf(p3, fm_fabsf(l[j + 3u]));
                if (st) {
                    pk = fm_maxf(pk, fm_fabsf(r[j]));
                    p1 = fm_maxf(p1, fm_fabsf(r[j + 1u]));
                    p2 = fm_maxf(p2, fm_fabsf(r[j + 2u]));
                    p3 = fm_maxf(p3, fm_fabsf(r[j + 3u]));
                }
            }
            for (; j < i + m; j++)
                pk = fm_maxf(pk, st ? fm_maxf(fm_fabsf(l[j]), fm_fabsf(r[j])) : fm_fabsf(l[j]));
            pk = fm_maxf(fm_maxf(pk, p1), fm_maxf(p2, p3));
            lvl = DB_PER_LOG2 * fm_log2f(pk + 1e-9f);
        }
        gr = comp_curve(c, lvl);
        c->gs += (gr > c->gs ? c->ka : c->kr) * (gr - c->gs);
        gdb = c->gs;
        if (c->mode == COMP_PUNCH) {
            c->gs2 += (gr > c->gs2 ? c->ka2 : c->kr2) * (gr - c->gs2);
            gdb = fm_maxf(gdb, c->gs2);
        }
        gt = gdb < 1e-4f ? c->makeup : fm_exp2f(-gdb * (1.0f / DB_PER_LOG2)) * c->makeup;
        g = c->g;
        if (g == gt && gt == 1.0f) {  /* under the threshold and no makeup: nothing to do */
            continue;
        }
        dg = mix * (gt - g) / (float)m;
        g = 1.0f + mix * (g - 1.0f);  /* (the mixed gain, a straight line: each frame's from its index) */
        for (j = 0; j < m; j++) {
            float gm = g + dg * (float)(j + 1u);
            l[i + j] *= gm;
            if (st)
                r[i + j] *= gm;
        }
        c->g = gt;
    }
    c->gs = fm_flush(c->gs);
    c->gs2 = fm_flush(c->gs2);
}
void fxk_comp_run(fxk_comp_t *c, float *l, float *r, uint32_t n) { comp_core(c, l, r, n, 1); }
void fxk_comp_run1(fxk_comp_t *c, float *x, uint32_t n) { comp_core(c, x, x, n, 0); }

static void bq_shelf(fxk_bq_t *q, float db, float f, int high)
{
    float A = fm_db2lin(db * 0.5f), w = FM_TWO_PI * fm_clampf(f, 10.0f, 0.45f * SR) / SR;
    float cs = fm_cosf(w), al = fm_sinf(w) * 0.70710678f, sa = 2.0f * fm_sqrtf(A) * al;
    float b0, b1, b2, a0, a1, a2, s = high ? -1.0f : 1.0f;
    b0 = A * ((A + 1.0f) - s * (A - 1.0f) * cs + sa);
    b1 = s * 2.0f * A * ((A - 1.0f) - s * (A + 1.0f) * cs);
    b2 = A * ((A + 1.0f) - s * (A - 1.0f) * cs - sa);
    a0 = (A + 1.0f) + s * (A - 1.0f) * cs + sa;
    a1 = -s * 2.0f * ((A - 1.0f) + s * (A + 1.0f) * cs);
    a2 = (A + 1.0f) + s * (A - 1.0f) * cs - sa;
    q->b0 = b0 / a0, q->b1 = b1 / a0, q->b2 = b2 / a0, q->a1 = a1 / a0, q->a2 = a2 / a0;
}

static void bq_peak(fxk_bq_t *q, float db, float f, float Q)
{
    float A = fm_db2lin(db * 0.5f), w = FM_TWO_PI * fm_clampf(f, 10.0f, 0.45f * SR) / SR;
    float cs = fm_cosf(w), al = fm_sinf(w) / (2.0f * Q), a0 = 1.0f + al / A;
    q->b0 = (1.0f + al * A) / a0;
    q->b1 = -2.0f * cs / a0;
    q->b2 = (1.0f - al * A) / a0;
    q->a1 = q->b1;
    q->a2 = (1.0f - al / A) / a0;
}

static void bq_lp(fxk_bq_t *q, float f, float Q)
{
    float w = FM_TWO_PI * fm_clampf(f, 10.0f, 0.45f * SR) / SR, cs = fm_cosf(w), al = fm_sinf(w) / (2.0f * Q);
    float a0 = 1.0f + al, b = (1.0f - cs) * 0.5f / a0;
    q->b0 = b, q->b1 = 2.0f * b, q->b2 = b;
    q->a1 = -2.0f * cs / a0;
    q->a2 = (1.0f - al) / a0;
}

void fxk_eq_set(fxk_eq_t *e, float low, float lf, float mid, float mf, float mq, float high, float hf)
{
    bq_shelf(&e->q[0], low, lf, 0);
    bq_peak(&e->q[1], mid, mf, mq);
    bq_shelf(&e->q[2], high, hf, 1);
    e->on[0] = fm_fabsf(low) > 0.05f;
    e->on[1] = fm_fabsf(mid) > 0.05f;
    e->on[2] = fm_fabsf(high) > 0.05f;
}

FXI_INL void eq_loop(fxk_bq_t *q, float (*z)[4], float *l, float *r, uint32_t n, const int st, const uint32_t nb)
{
    uint32_t i, b;
    for (i = 0; i < n; i++) {         /* the bands in one pass (left and right interleaved: independent chains) */
        float x0 = l[i] + FXU_DN, x1 = st ? r[i] + FXU_DN : 0.0f;
        for (b = 0; b < nb; b++) {
            float y0 = q[b].b0 * x0 + z[b][0];   /* (the parts without y first: a shorter chain a sample) */
            z[b][0] = (q[b].b1 * x0 + z[b][1]) - q[b].a1 * y0;
            z[b][1] = q[b].b2 * x0 - q[b].a2 * y0;
            x0 = y0;
            if (st) {
                float y1 = q[b].b0 * x1 + z[b][2];
                z[b][2] = (q[b].b1 * x1 + z[b][3]) - q[b].a1 * y1;
                z[b][3] = q[b].b2 * x1 - q[b].a2 * y1;
                x1 = y1;
            }
        }
        l[i] = x0;
        if (st)
            r[i] = x1;
    }
}
FXI_INL void eq_core(fxk_eq_t *e, float *l, float *r, uint32_t n, const int st)
{
    uint32_t b, nb = 0;
    float z[3][4];
    fxk_bq_t q[3];
    for (b = 0; b < 3u; b++) {
        if (!e->on[b]) {              /* a flat band costs nothing; its state rests (it comes in from silence) */
            e->z[b][0][0] = e->z[b][0][1] = e->z[b][1][0] = e->z[b][1][1] = 0.0f;
            continue;
        }
        q[nb] = e->q[b];
        z[nb][0] = e->z[b][0][0], z[nb][1] = e->z[b][0][1], z[nb][2] = e->z[b][1][0], z[nb][3] = e->z[b][1][1];
        nb++;
    }
    if (nb == 1u)                     /* (a loop for each count: the bands' loop unrolled) */
        eq_loop(q, z, l, r, n, st, 1u);
    else if (nb == 2u)
        eq_loop(q, z, l, r, n, st, 2u);
    else if (nb == 3u)
        eq_loop(q, z, l, r, n, st, 3u);
    else
        return;
    for (b = 0, nb = 0; b < 3u; b++) {
        if (!e->on[b])
            continue;
        e->z[b][0][0] = fm_flush(z[nb][0]), e->z[b][0][1] = fm_flush(z[nb][1]);
        e->z[b][1][0] = fm_flush(z[nb][2]), e->z[b][1][1] = fm_flush(z[nb][3]);
        nb++;
    }
}
void fxk_eq_run(fxk_eq_t *e, float *l, float *r, uint32_t n) { eq_core(e, l, r, n, 1); }
void fxk_eq_run1(fxk_eq_t *e, float *x, uint32_t n) { eq_core(e, x, x, n, 0); }

/* ---- the types' states ----------------------------------------------------------------------------------------- */
typedef struct { float c, t; } ramp_t;   /* a value now and its target: stepped linearly across a block */
static inline float rstep(const ramp_t *r, float fn) { return (r->t - r->c) * fn; }

typedef struct {
    ramp_t g, out, mix, tone, bias;
    float b0;                         /* soft(bias): taken off, the curve stays centred */
    float hp[2], hq[2], hc[2], lp[2]; /* the DC: its two one-poles (a chunk's rate), the value ramping to it; TONE */
    float u1[2], x1[2];               /* the anti-aliasing's last input to the curve; the dry's last sample */
    uint32_t mode, live;              /* live: those hold a real last sample (a fresh state takes the first one) */
} sat_t;
typedef struct {
    ramp_t g, ceil, mix;
    float knee, x1[2];
    uint32_t mode;
} clip_t;
typedef struct { fxk_comp_t k; } comp_t;
typedef struct {
    float rate, depth, width, fb, mix, ph, lp[2], fbs, prev, xo[2];   /* xo: the dry's lows (kept dry) */
    float tap[6], dt[4];              /* the taps' delays (half-rate samples) and their steps; [4], [5] the wet */
    uint32_t voices, w, half, cnt;
} cho_t;
typedef struct { fxk_eq_t k; } eq_t;
typedef struct {
    float v, vt, reso, k, m[6];       /* m: the folded output gains and the SVF's coefficients, kept at rest */
    svf_t f[2];
    uint32_t ok;
} dj_t;
typedef struct {
    ramp_t bits, mix;
    float ratio, ph, hold[2];
} crush_t;
typedef struct {
    float wow, flut, sat, hiss, age, mix;
    float pw, pf, rnd, rt, jit, d, dd;   /* wow, flutter phases; the drift, its target; jitter; the delay, its step */
    float lp1[2], lp2[2], hp[2], hh;  /* age's filters; the hiss's high-pass */
    float su[2], sv[2];               /* SAT's anti-aliasing: the last input to the curve, the line's last sample */
    uint32_t w, cnt, rng;
} tape_t;
typedef struct {
    float pc, pp, wear, rum, hiss;
    float cst[2], cpr[2], pst, plp, rb, rbt, rbd, hp[2], lp1[2], lp2[2];
    uint32_t rng, cg[2], cact[2], pg;    /* frames to the next crackle / pop; a burst's frames left */
} vinyl_t;
typedef struct {
    float depth, att, hold, rel, k, e, rph, fol, fa, fr;   /* (fa, fr: FOLLOW's one-pole coefficients) */
    uint32_t stage, hcnt, mode;       /* 0 idle, 1 attack, 2 hold, 3 release */
} duck_t;

typedef struct {                      /* the transport (fxi_clock): the first member of PHASER's, GATE's, RING's */
    float pos, spp;
    uint8_t play, sw, note;           /* play: bit 7 playing, bits 0..6 the bar in 16ths (0: none given, 16; the
                                       * state has no word to spare: PHASER's is FXI_STATE_WORDS to the byte) */
    int8_t tr;
} fxclk_t;
#define CLK_PLAY 0x80u
static inline float clk_bar(const fxclk_t *k) { return (float)(k->play & 127u ? k->play & 127u : 16u); }
/* a rate's cycle in 16ths as it runs: the ones named in bars (16 and up in the tables) by the playing pattern's
 * bar (at 4/4 a factor of exactly 1), the note values as they are */
static inline float clk_steps(const fxclk_t *k, float steps)
{
    return steps >= 16.0f ? steps * (clk_bar(k) * (1.0f / 16.0f)) : steps;
}
typedef struct {
    fxclk_t clk;
    float s[2][12];                   /* the allpasses' states, left and right */
    float a[2], y1[2];                /* the stages' coefficient now (straight between control points); the last out */
    float ph, fpos;                   /* FREE's sweep phase (cycles); the transport's place while stopped */
    float hz, cyc, depth, lc, fb, in, off, mix, mixc, lcs, dps, fbc;   /* lcs, dps, fbc: CENTER, DEPTH, FDBK
                                                                        * where they are (eased, ramped) */   /* free Hz or a division's 16ths a cycle (0: free); log2
                                                         * centre; MIX, and where it is (ramped) */
    uint32_t ns, wide, hold, live;    /* stages; widened (held a second after STEREO went to 0) */
} phaser_t;
typedef struct {
    fxclk_t clk;
    float g[2], lin[2];               /* the gains now (smoothed) and the straight lines they follow */
    float fpos, shape, depth, k, steps, sw;   /* k: SMOOTH's one-pole; steps: RATE in 16ths; sw: own swing or 0 */
    uint32_t mode, pat, rbar, rbits, live;
} gate_t;
typedef struct {
    ramp_t g, out, mix, bias;
    float u1[2], x1[2], f1[2], hp[2], q[2], e[2], gg[2], pr[2];   /* pr: RECTFY's DC before the curve */   /* the curve's last input (FOLD: its antiderivative too);
                                                            * the dry's; DC; TONE; the gate's follower, gain */
    float tone, th, ka, kr, kg, h1, h2, b0;
    uint32_t mode, live;
} fuzz_t;
typedef struct {
    fxk_bq_t q[3];                    /* the anti-alias filter (two sections), the reconstruction filter */
    float z[2][3][2];                 /* [channel][section][state] */
    float hold[2], su[2], sx[2];      /* the held samples; DRIVE's anti-aliasing (the curve's last input, the dry's) */
    float ph, inc, L, iL, gd, gc, drive, noise, mix, mixc, drc, vr, vrt;   /* drc DRIVE, vr the rate: where they are */
    uint32_t rng, live, dlive;
} vsamp_t;
typedef struct {
    float e1, e2, e3, g;              /* the followers (fast, slow attack, slow release), the gain now */
    float k1, k2, kr, kr3, att, sus, clip, mix, out, mixc, outc, clipc, x1[2], c1[2];   /* (..c: ramped) */
    uint32_t live, clive;
} trans_t;
typedef struct {
    fxclk_t clk;
    float c, s, ph, fpos, mix, mixc, sweep, base, fine;   /* the carrier (a rotating pair, and its phase for TRI) */
    uint32_t mode, shape, key, live;
} ring_t;
typedef struct {
    float lp[2][3], peak[3];         /* the split on each side, and the loudest of either side in each upper band */
    float quantum, inv, grain[2];    /* granularity of the surviving detail above AMOUNT 60 */
    float loss[4], target[4];        /* the bands to subtract, then the whole packet */
    float amount, glitch, mix, mixc;
    uint32_t rng, left;
} codec_t;

typedef union {
    sat_t sat;
    clip_t clip;
    comp_t comp;
    cho_t cho;
    eq_t eq;
    dj_t dj;
    crush_t cr;
    tape_t tape;
    vinyl_t vin;
    duck_t duck;
    phaser_t ph;
    gate_t gt;
    fuzz_t fz;
    vsamp_t vs;
    trans_t tr;
    ring_t rm;
    codec_t cx;
} fxi_state_t;
typedef char grv_fxi_state_fits[sizeof(fxi_state_t) <= FXI_STATE_WORDS * 4u ? 1 : -1];

#define ST(f) ((fxi_state_t *)(void *)(f)->st)
static float P(const fxi_t *f, uint32_t i) { return params_physf(&FXI_PARAMS[f->type][1u + i], f->p[i]); }
static uint32_t PI_(const fxi_t *f, uint32_t i)
{
    int32_t v = (int32_t)(f->p[i] + 0.5f), top = FXI_PARAMS[f->type][1u + i].max;
    return v < 0 ? 0u : v > top ? (uint32_t)top : (uint32_t)v;
}

/* ---- the slot -------------------------------------------------------------------------------------------------- */
static void state_clear(fxi_t *f)
{
    uint32_t i;
    for (i = 0; i < FXI_STATE_WORDS; i++)
        f->st[i] = 0u;
    if (f->mem)
        for (i = 0; i < FXI_MEM_BYTES / 2u; i++)
            f->mem[i] = 0;
    if (f->type == FX_TAPE)
        ST(f)->tape.rng = 0x2545F491u;
    if (f->type == FX_VINYL)
        ST(f)->vin.rng = 0x9E3779B9u;
    if (f->type == FX_SAMPLER)
        ST(f)->vs.rng = 0x7F4A7C15u;
    if (f->type == FX_PHASER || f->type == FX_GATE || f->type == FX_RING)
        ST(f)->gt.clk.sw = 50u, ST(f)->gt.clk.note = 48u;   /* (the common first member) */
    /* a new type or a reset: a fresh state is silent, so it starts asleep (fx.h; a load costs nothing until sound
     * comes), unless a type change has an output step to fade out (the old type's last frame over the line, or a
     * declick still running): then awake, its silences counted again */
    f->sleep = (uint8_t)(f->dcl[0] != 0.0f || f->dcl[1] != 0.0f
                         || (f->rsv && (fm_fabsf(f->last[0]) >= FXI_SILENT || fm_fabsf(f->last[1]) >= FXI_SILENT))
                         ? 0u : 2u);   /* (2: fresh, no silence met yet: a wake by sound in its first call is a type
                                        * switched in under the audio, as when it started awake) */
    f->ran = f->sleep ? 0u : 1u;
    f->qin = f->quiet = 0;
}

static void recompute(fxi_t *f, int first);
static void vs_coefs(vsamp_t *a);
static uint32_t vin_gap(uint32_t *rng, float p);

void fxi_init(fxi_t *f, void *mem, uint32_t bytes)
{
    f->mem = mem && bytes >= FXI_MEM_BYTES ? (int16_t *)mem : 0;
    f->key = 0;
    f->nhit = 0;
    f->type = FX_NONE;
    f->dcl[0] = f->dcl[1] = f->last[0] = f->last[1] = 0.0f;
    fxi_type(f, FX_NONE);
}

void fxi_type(fxi_t *f, uint32_t type)
{
    uint32_t i;
    if (type >= FX_INSERT_COUNT)
        type = FX_NONE;
    f->rsv = f->type != type;         /* rsv: the next block measures its first frame's step and fades it out */
    f->type = (uint8_t)type;
    for (i = 0; i < FXI_NPARAMS; i++)
        f->p[i] = 1u + i < FXI_COUNT[type] ? (float)FXI_PARAMS[type][1u + i].def : 0.0f;
    state_clear(f);
    recompute(f, 1);
    f->dirty = 0;
}

void fxi_reset(fxi_t *f)
{
    state_clear(f);
    recompute(f, 1);
}

void fxi_set(fxi_t *f, uint32_t i, float v)
{
    if (i < FXI_NPARAMS && f->p[i] != v) {
        f->p[i] = v;
        f->dirty = 1;
    }
}

void fxi_control(fxi_t *f, float (*getf)(const void *ctx, uint32_t pid), const void *ctx, uint32_t first)
{
    uint32_t i, t = (uint32_t)(int32_t)(getf(ctx, first) + 0.5f);
    if (t != f->type)
        fxi_type(f, t);
    for (i = 0; i + 1u < FXI_COUNT[f->type]; i++)
        fxi_set(f, i, getf(ctx, first + 1u + i));
}

void fxi_values(fxi_t *f, const int16_t *v)
{
    uint32_t i, t = (uint32_t)(int32_t)((float)v[0] + 0.5f);   /* (fxi_control's reading of the TYPE) */
    if (t != f->type)
        fxi_type(f, t);
    for (i = 0; i + 1u < FXI_COUNT[f->type]; i++)
        fxi_set(f, i, (float)v[1u + i]);
}

void fxi_clock(fxi_t *f, float pos, float spp, uint32_t bar, uint32_t playing, uint32_t swing, int32_t transpose)
{
    fxclk_t *k = &ST(f)->gt.clk;
    if (f->type != FX_PHASER && f->type != FX_GATE && f->type != FX_RING)
        return;
    k->pos = pos;
    k->spp = spp;
    k->play = (uint8_t)((playing ? CLK_PLAY : 0u) | (bar >= 1u && bar <= 64u ? bar : 16u));
    k->sw = (uint8_t)(swing < 50u ? 50u : swing > 75u ? 75u : swing);
    k->tr = (int8_t)(transpose < -48 ? -48 : transpose > 48 ? 48 : transpose);
}
void fxi_note(fxi_t *f, uint32_t note)
{
    if (f->type == FX_RING)
        ST(f)->rm.clk.note = (uint8_t)(note & 127u);
}

void fxi_duck_hit(fxi_t *f, uint32_t at)
{
    if (f->nhit < 4u)
        f->hit[f->nhit++] = (uint16_t)(at > 0xFFFFu ? 0xFFFFu : at);
}
void fxi_duck_key(fxi_t *f, const float *key) { f->key = key; }
uint32_t fxi_duck_source(const fxi_t *f) { return f->type == FX_DUCK ? PI_(f, DUCK_SOURCE) : 0u; }

/* the targets from the values (first: start there, no ramp; 1 a fresh state, 2 a wake from sleep: fx.h, the lines
 * and filters at rest after the silence, so PHASER and SAMPLER do not fade their wet in and TAPE's read stays) */
static void recompute(fxi_t *f, int first)
{
    fxi_state_t *s = ST(f);
    switch (f->type) {
    case FX_SAT: {
        sat_t *a = &s->sat;
        float g = fm_db2lin(P(f, SAT_DRIVE));
        a->mode = PI_(f, SAT_MODE);
        a->g.t = g;
        a->out.t = fm_db2lin(P(f, SAT_LEVEL)) * fm_powf(g, -0.4f);   /* louder small signals, quieter peaks: denser */
        a->mix.t = P(f, SAT_MIX);
        a->tone.t = P(f, SAT_TONE);
        a->bias.t = P(f, SAT_BIAS) * (a->mode == SAT_TUBE ? 0.6f : 0.15f);
        if (first)
            a->g.c = a->g.t, a->out.c = a->out.t, a->mix.c = a->mix.t, a->tone.c = a->tone.t, a->bias.c = a->bias.t;
        break;
    }
    case FX_CLIP: {
        clip_t *a = &s->clip;
        float c = fm_db2lin(P(f, CLIP_CEIL));
        a->mode = PI_(f, CLIP_MODE);
        a->knee = fm_maxf(P(f, CLIP_KNEE), 0.001f);
        a->g.t = fm_db2lin(P(f, CLIP_DRIVE)) / c;
        a->ceil.t = c;
        a->mix.t = P(f, CLIP_MIX);
        if (first)
            a->g.c = a->g.t, a->ceil.c = a->ceil.t, a->mix.c = a->mix.t;
        break;
    }
    case FX_COMP:
        fxk_comp_set(&s->comp.k, P(f, COMP_THRESH), P(f, COMP_RATIO), P(f, COMP_ATTACK), P(f, COMP_RELEASE),
                     P(f, COMP_MAKEUP), P(f, COMP_MIX), PI_(f, COMP_MODE));
        if (first)
            fxk_comp_reset(&s->comp.k);
        break;
    case FX_CHORUS: {
        cho_t *a = &s->cho;
        a->rate = P(f, CHO_RATE);
        a->depth = P(f, CHO_DEPTH);
        a->width = P(f, CHO_WIDTH);
        a->voices = PI_(f, CHO_VOICES) >= 2u ? 2u : 1u;
        a->fb = P(f, CHO_FDBK);
        a->mix = P(f, CHO_MIX);
        break;
    }
    case FX_EQ3:
        fxk_eq_set(&s->eq.k, P(f, EQ_LOW), P(f, EQ_LFREQ), P(f, EQ_MID), P(f, EQ_MFREQ), P(f, EQ_MQ), P(f, EQ_HIGH),
                   P(f, EQ_HFREQ));
        break;
    case FX_DJFILTER:
        s->dj.vt = P(f, DJ_FILTER);
        s->dj.reso = P(f, DJ_RESO);
        if (first)
            s->dj.v = s->dj.vt;
        break;
    case FX_CRUSH: {
        crush_t *a = &s->cr;
        a->bits.t = P(f, CR_BITS);
        a->mix.t = P(f, CR_MIX);
        a->ratio = fm_minf(P(f, CR_RATE) / SR, 1.0f);
        if (first)
            a->bits.c = a->bits.t, a->mix.c = a->mix.t;
        break;
    }
    case FX_TAPE: {
        tape_t *a = &s->tape;
        a->wow = P(f, TAPE_WOW);
        a->flut = P(f, TAPE_FLUTTER);
        a->sat = P(f, TAPE_SAT);
        a->hiss = P(f, TAPE_HISS);
        a->age = P(f, TAPE_AGE);
        a->mix = P(f, TAPE_MIX);
        if (first == 1)
            a->d = 64.0f;
        break;
    }
    case FX_VINYL: {
        vinyl_t *a = &s->vin;
        a->pc = P(f, VIN_CRACKLE) * 0.03f;            /* hits a sample: up to ~1,300 a second */
        a->pp = P(f, VIN_POPS) * (5.0f / SR);         /* up to 5 pops a second */
        if (first != 2) {             /* (the next events from the new rates; a wake keeps its draws) */
            a->cg[0] = vin_gap(&a->rng, a->pc);
            a->cg[1] = vin_gap(&a->rng, a->pc);
            a->pg = vin_gap(&a->rng, a->pp);
        }
        a->wear = P(f, VIN_WEAR);
        a->rum = P(f, VIN_RUMBLE);
        a->hiss = P(f, VIN_HISS);
        break;
    }
    case FX_DUCK: {
        duck_t *a = &s->duck;
        a->depth = P(f, DUCK_DEPTH);
        a->att = 1.0f / fm_maxf(P(f, DUCK_ATTACK) * 0.001f * SR, 1.0f);
        a->hold = P(f, DUCK_HOLD) * 0.001f * SR;
        a->rel = 1.0f / fm_maxf(P(f, DUCK_RELEASE) * 0.001f * SR, 1.0f);
        a->k = fm_exp2f(P(f, DUCK_CURVE) * 0.05f);
        a->fa = fxu_tc(P(f, DUCK_ATTACK), SR);
        a->fr = fxu_tc(P(f, DUCK_RELEASE) * 0.5f, SR);
        a->mode = PI_(f, DUCK_MODE);
        break;
    }
    case FX_PHASER: {
        phaser_t *a = &s->ph;
        static const uint8_t NS[4] = {4u, 6u, 8u, 12u};
        float rv = f->p[PH_RATE];
        int32_t ri = (int32_t)fm_floorf(rv + 0.5f);
        a->cyc = ri < 0 ? PH_SYNC_STEPS[ri < -PH_SYNCS ? 0 : ri + PH_SYNCS] : 0.0f;
        a->hz = ri < 0 ? 0.0f : params_physf(&T_PHASER[1u + PH_RATE], rv);
        a->depth = P(f, PH_DEPTH);
        a->lc = fm_log2f(P(f, PH_CENTER));
        a->fb = P(f, PH_FDBK);
        a->in = 1.0f - 0.45f * fm_fabsf(a->fb);   /* (the resonance's peak held down) */
        a->off = P(f, PH_STEREO);
        a->mix = P(f, PH_MIX);
        a->ns = NS[PI_(f, PH_STAGES) & 3u];
        if (first)                    /* (a fresh slot fades its wet in: the allpasses start from rest) */
            a->mixc = first == 2 ? a->mix : 0.0f, a->lcs = a->lc, a->dps = a->depth, a->fbc = a->fb;
        if (a->off > 0.0f && a->mix > 0.0f)
            a->wide = 1u, a->hold = 172u;   /* (widened: a second after STEREO goes back to 0) */
        break;
    }
    case FX_GATE: {
        gate_t *a = &s->gt;
        float sw = f->p[GT_SWING];
        a->mode = PI_(f, GT_MODE);
        a->steps = GT_RATE_STEPS[PI_(f, GT_RATE) < GT_RATES ? PI_(f, GT_RATE) : 6u];
        a->pat = PI_(f, GT_PATTERN);
        a->shape = P(f, GT_SHAPE);
        a->depth = P(f, GT_DEPTH);
        a->sw = sw < (float)GT_SWING_TRACK + 0.5f ? 0.0f : fm_clampf(sw, 50.0f, 75.0f);
        a->k = fxu_tc(P(f, GT_SMOOTH), SR);
        break;
    }
    case FX_FUZZ: {
        fuzz_t *a = &s->fz;
        float u = P(f, FZ_DRIVE), sh = P(f, FZ_SHAPE), g, gt;
        a->mode = PI_(f, FZ_MODE);
        g = a->mode == FZ_FOLD ? 1.0f + 7.0f * u * fm_sqrtf(u) : fm_db2lin(48.0f * u);
        a->g.t = g;
        a->bias.t = a->mode == FZ_RECT ? 0.0f : 0.6f * sh;
        a->h1 = 0.25f * (1.0f - sh);  /* RECTFY: half-wave (-100) .. full-wave (+100) */
        a->h2 = 0.75f + 0.25f * sh;
        a->mix.t = P(f, FZ_MIX);
        a->out.t = fm_db2lin(P(f, FZ_LEVEL)) * (a->mode == FZ_FOLD ? 0.8f : fm_maxf(0.5f, fm_rsqrtf(g)));
        a->tone = P(f, FZ_TONE);
        gt = P(f, FZ_GATE);
        a->th = gt > 0.0f ? fm_db2lin(-72.0f + 60.0f * gt) : 0.0f;   /* -72 .. -12 dBFS */
        a->ka = fxu_tc(0.2f, SR);
        a->kr = fxu_tc(6.0f, SR);
        a->kg = fxu_tc(0.4f, SR);
        if (first)
            a->g.c = a->g.t, a->out.c = a->out.t, a->mix.c = a->mix.t, a->bias.c = a->bias.t;
        break;
    }
    case FX_SAMPLER: {
        vsamp_t *a = &s->vs;
        uint32_t ri = PI_(f, VS_RATE);
        float d;
        a->vrt = VS_RATE_HZ[ri < VS_RATES ? ri : 2u] * fm_exp2f(-P(f, VS_SPEED) * (1.0f / 12.0f));
        if (first) {
            a->vr = a->vrt;
            vs_coefs(a);
        }
        a->L = fm_exp2f(P(f, VS_BITS) - 1.0f);
        a->iL = 1.0f / a->L;
        d = P(f, VS_DRIVE);
        a->drive = d;
        a->gd = 4.0f;                 /* (12 dB into the curve, mixed in by DRIVE: no step when it moves) */
        a->gc = 0.5f;
        a->noise = P(f, VS_NOISE) * 0.006f;
        a->mix = P(f, VS_MIX);
        if (first)
            a->mixc = first == 2 ? a->mix : 0.0f, a->drc = d;   /* (a fresh slot fades its wet in: the filters
                                                                   * start from rest) */
        break;
    }
    case FX_TRANSIENT: {
        trans_t *a = &s->tr;
        float k = fm_exp2f((P(f, TR_SPEED) - 0.5f) * 3.0f), sr8 = SR / 8.0f;   /* x 0.35 .. 2.8 */
        a->k1 = fxu_tc(0.3f, sr8);
        a->k2 = fxu_tc(12.0f * k, sr8);
        a->kr = fxu_tc(40.0f * k, sr8);
        a->kr3 = fxu_tc(400.0f * k, sr8);
        a->att = P(f, TR_ATTACK) * 15.0f;
        a->sus = P(f, TR_SUSTAIN) * 12.0f;
        a->clip = P(f, TR_CLIP);
        a->mix = P(f, TR_MIX);
        a->out = fm_db2lin(P(f, TR_OUT));
        if (first)
            a->g = 1.0f, a->mixc = a->mix, a->outc = a->out, a->clipc = a->clip;
        break;
    }
    case FX_RING: {
        ring_t *a = &s->rm;
        a->base = P(f, RM_FREQ);
        a->fine = fm_exp2f(P(f, RM_FINE) * (1.0f / 12.0f));
        a->key = PI_(f, RM_KEY);
        a->mode = PI_(f, RM_MODE);
        a->shape = PI_(f, RM_SHAPE);
        a->sweep = P(f, RM_SWEEP);
        a->mix = P(f, RM_MIX);
        if (first)
            a->c = 1.0f, a->s = 0.0f, a->mixc = a->mix;
        break;
    }
    case FX_CODEC:
        s->cx.amount = P(f, CX_AMOUNT);
        s->cx.glitch = P(f, CX_GLITCH) * 0.25f;
        s->cx.mix = s->cx.amount > 0.0f || s->cx.glitch > 0.0f ? P(f, CX_MIX) : 0.0f;
        break;
    default:
        break;
    }
}

/* ---- the processes: each core is written once, for 1 or 2 channels (st), and specialised twice -------------- */
/* SAT's curve: fxu_soft, the low half bent sooner in TUBE (ng 1.6); Fs its antiderivative (continuous at 0) */
static inline float sat_f(float u, float ng, float ing) { return u > 0.0f ? fxu_soft(u) : fxu_soft(u * ng) * ing; }
static inline float sat_F(float u, float ng, float ing)
{
    return u > 0.0f ? fxu_soft_F(u) : fxu_soft_F(u * ng) * ing * ing;
}
/* the curve anti-aliased (fx_dsp.h fxu_soft_adaa): each half is the soft curve (the low one scaled by ng); a step
 * inside one half's cubic, or past its knee, is inline; a knee or 0 crossed (a few samples a cycle) is a call */
static __attribute__((noinline)) float sat_cross(float u0, float u1, float ng, float ing)
{
    float d = u1 - u0;
    if (u0 >= 0.0f && u1 >= 0.0f)
        return fxu_soft_knee(u0, u1);
    if (u0 <= 0.0f && u1 <= 0.0f)
        return fxu_soft_knee(u0 * ng, u1 * ng) * ing;
    if (fm_fabsf(d) < 1e-3f)
        return sat_f(0.5f * (u0 + u1), ng, ing);
    return (sat_F(u1, ng, ing) - sat_F(u0, ng, ing)) / d;
}
FXI_INL float sat_adaa(float u0, float u1, float ng, float ing)
{
    float v0 = u0 > 0.0f ? u0 : u0 * ng, v1 = u1 > 0.0f ? u1 : u1 * ng;   /* (the low half bent sooner) */
    if (v0 > -1.5f && v0 < 1.5f && v1 > -1.5f && v1 < 1.5f && (u0 > 0.0f) == (u1 > 0.0f)) {
        float m = (v0 + v1) * (0.5f - 0.037037037f * (v0 * v0 + v1 * v1));
        return u0 > 0.0f ? m : m * ing;
    }
    if (v0 >= 1.5f && v1 >= 1.5f)
        return 1.0f;
    if (v0 <= -1.5f && v1 <= -1.5f)
        return -ing;
    return sat_cross(u0, u1, ng, ing);
}

/* SAT: the curve anti-aliased (half a sample late: the dry too, so MIX does not comb), the bias's DC taken off (an
 * 8 Hz two-pole low-pass on each 32-frame chunk's mean, its output ramped straight across the next chunk: no
 * recursion a sample, no step; the second pole keeps the tone's own ripple out of it), TONE's tilt. Before 2026-11-29 the curve ran raw (a driven kick's harmonics folded back as
 * metallic partials) and the DC came off in 32-frame steps (a staircase at 1.38 kHz) */
FXI_INL void sat_core(sat_t *a, float *l, float *r, uint32_t n, const int st, const int rp, const int tn, const int tb)
{
    float fn = 1.0f / (float)n, cdc = fxu_lpc(8.0f, SR / 32.0f), clp = fxu_lpc(900.0f, SR);
    float dg = rstep(&a->g, fn), dout = rstep(&a->out, fn), dmix = rstep(&a->mix, fn), dtone = rstep(&a->tone, fn);
    float dbias = rstep(&a->bias, fn), ng = a->mode == SAT_TUBE ? 1.6f : 1.0f, ing = 1.0f / ng;
    float g = a->g.c, out = a->out.c, mix = a->mix.c, tone = a->tone.c, bias = a->bias.c;
    float b0 = fxu_soft(a->bias.c), db0 = (fxu_soft(a->bias.t) - b0) * fn;
    float h0 = a->hp[0], h1 = a->hp[1], k0 = a->hq[0], k1 = a->hq[1], c0 = a->hc[0], c1 = a->hc[1];
    float q0 = a->lp[0], q1 = a->lp[1], ua, ub, xa, xb;
    uint32_t i, j, m;
    if (!a->live && n) {              /* a fresh state: no step from silence into the first sample */
        a->live = 1u;
        a->u1[0] = g * l[0] + bias, a->u1[1] = g * r[0] + bias;
        a->x1[0] = l[0], a->x1[1] = r[0];
    }
    ua = a->u1[0], ub = a->u1[1], xa = a->x1[0], xb = a->x1[1];
    for (i = 0; i < n; i += m) {
        float s0 = 0.0f, s1 = 0.0f, im, e0, e1;   /* the chunk's sums; the DC's ramp a frame */
        m = n - i < 32u ? n - i : 32u;
        im = m == 32u ? (1.0f / 32.0f) : 1.0f / (float)m;
        e0 = (k0 - c0) * im, e1 = (k1 - c1) * im;
        for (j = i; j < i + m; j++) {
            float u0, y0, d0;
            if (rp)
                g += dg, out += dout, mix += dmix, tone += dtone, bias += dbias, b0 += db0;
            u0 = g * l[j] + bias;
            y0 = (tb ? sat_adaa(ua, u0, ng, ing) : fxu_soft_adaa(ua, u0)) - b0;   /* (tb 0: TAPE, symmetric) */
            ua = u0;
            s0 += y0;
            c0 += e0;
            y0 -= c0;
            if (tn) {                 /* TONE: a tilt about 900 Hz (none at 0) */
                q0 += clp * (y0 - q0) + FXU_DN;
                y0 += tone * (y0 - q0);
            }
            d0 = 0.5f * (l[j] + xa);
            xa = l[j];
            l[j] = d0 + mix * (out * y0 - d0);
            if (st) {
                float u1 = g * r[j] + bias, y1 = (tb ? sat_adaa(ub, u1, ng, ing) : fxu_soft_adaa(ub, u1)) - b0, d1;
                ub = u1;
                s1 += y1;
                c1 += e1;
                y1 -= c1;
                if (tn) {
                    q1 += clp * (y1 - q1) + FXU_DN;
                    y1 += tone * (y1 - q1);
                }
                d1 = 0.5f * (r[j] + xb);
                xb = r[j];
                r[j] = d1 + mix * (out * y1 - d1);
            }
        }
        c0 = k0, c1 = k1;             /* (the ramp lands exactly) */
        h0 += cdc * (s0 * im - h0) + FXU_DN;
        h1 += cdc * (s1 * im - h1) + FXU_DN;
        k0 += cdc * (h0 - k0) + FXU_DN;
        k1 += cdc * (h1 - k1) + FXU_DN;
    }
    a->hp[0] = fm_flush(h0), a->hp[1] = fm_flush(h1), a->hq[0] = fm_flush(k0), a->hq[1] = fm_flush(k1);
    a->hc[0] = fm_flush(c0), a->hc[1] = fm_flush(c1);
    a->lp[0] = fm_flush(q0), a->lp[1] = fm_flush(q1);
    a->u1[0] = ua, a->u1[1] = ub, a->x1[0] = xa, a->x1[1] = xb;
    a->g.c = a->g.t, a->out.c = a->out.t, a->mix.c = a->mix.t, a->tone.c = a->tone.t, a->bias.c = a->bias.t;
}
static int sat_steady(const sat_t *a)
{
    return a->g.c == a->g.t && a->out.c == a->out.t && a->mix.c == a->mix.t && a->tone.c == a->tone.t &&
           a->bias.c == a->bias.t;
}
/* the steady paths: TONE on, or off and then by MODE (TAPE's symmetric curve folded in: the common case); a moving
 * value takes the general one */
static __attribute__((noinline)) void p_sat(sat_t *a, float *l, float *r, uint32_t n)
{
    int tn = a->tone.c != 0.0f || a->tone.t != 0.0f;
    if (sat_steady(a)) {
        if (a->mix.t == 0.0f)         /* fully dry: free (its filters rest) */
            return;
        if (tn)
            sat_core(a, l, r, n, 1, 0, 1, 1);
        else if (a->mode == SAT_TUBE)
            sat_core(a, l, r, n, 1, 0, 0, 1);
        else
            sat_core(a, l, r, n, 1, 0, 0, 0);
    } else {
        sat_core(a, l, r, n, 1, 1, 1, 1);
    }
}
static __attribute__((noinline)) void p_sat1(sat_t *a, float *x, uint32_t n)
{
    int tn = a->tone.c != 0.0f || a->tone.t != 0.0f;
    if (sat_steady(a)) {
        if (a->mix.t == 0.0f)
            return;
        if (tn)
            sat_core(a, x, x, n, 0, 0, 1, 1);
        else if (a->mode == SAT_TUBE)
            sat_core(a, x, x, n, 0, 0, 0, 1);
        else
            sat_core(a, x, x, n, 0, 0, 0, 0);
    } else {
        sat_core(a, x, x, n, 0, 1, 1, 1);
    }
}

/* the clip curve: straight to 1 - k, a parabola to 1 + k, then flat (C1); F its antiderivative */
static inline float clip_f(float u, float k)
{
    float a = fm_fabsf(u), y, d;
    if (a <= 1.0f - k)
        return u;
    if (a >= 1.0f + k)
        y = 1.0f;
    else {
        d = a - (1.0f - k);
        y = a - d * d / (4.0f * k);
    }
    return u < 0.0f ? -y : y;
}
static inline float clip_F(float u, float k)
{
    float a = fm_fabsf(u), b = 1.0f + k, d;
    if (a <= 1.0f - k)
        return 0.5f * a * a;
    if (a < b) {
        d = a - (1.0f - k);
        return 0.5f * a * a - d * d * d / (12.0f * k);
    }
    return a - b + 0.5f * b * b - (2.0f / 3.0f) * k * k;
}
/* first-order antiderivative anti-aliasing: the mean of the curve between two inputs */
static inline float clip_adaa(float u0, float u1, float k)
{
    float d = u1 - u0, lim = 1.0f - k, a0 = fm_fabsf(u0), a1 = fm_fabsf(u1);
    if (a0 <= lim && a1 <= lim)
        return 0.5f * (u0 + u1);
    if (a0 >= 1.0f + k && a1 >= 1.0f + k && (u0 > 0.0f) == (u1 > 0.0f))
        return u1 > 0.0f ? 1.0f : -1.0f;
    if (fm_fabsf(d) < 1e-3f)
        return clip_f(0.5f * (u0 + u1), k);
    return (clip_F(u1, k) - clip_F(u0, k)) / d;
}

static __attribute__((noinline)) void clip_core(clip_t *a, float *l, float *r, uint32_t n, const int st)
{
    float fn = 1.0f / (float)n, dg = rstep(&a->g, fn), dc = rstep(&a->ceil, fn), dm = rstep(&a->mix, fn), k = a->knee;
    uint32_t c, i;
    for (c = 0; c < (st ? 2u : 1u); c++) {
        float *x = c ? r : l, g = a->g.c, ce = a->ceil.c, mix = a->mix.c, x1 = a->x1[c];
        if (a->mode == CLIP_GRIT) {
            for (i = 0; i < n; i++) {
                g += dg, ce += dc, mix += dm;
                x[i] += mix * (ce * clip_f(g * x[i], k) - x[i]);
            }
        } else {
            for (i = 0; i < n; i++) {
                float x0 = x[i], y;
                g += dg, ce += dc, mix += dm;
                y = ce * clip_adaa(g * x1, g * x0, k);
                x[i] = 0.5f * (x0 + x1) + mix * (y - 0.5f * (x0 + x1));   /* the dry half a sample late too */
                x1 = x0;
            }
        }
        a->x1[c] = x1;
    }
    a->g.c = a->g.t, a->ceil.c = a->ceil.t, a->mix.c = a->mix.t;
}

/* CHORUS: a mono line at half rate (11.6 ms in 256 samples: band-limited like a bucket-brigade chorus), two
 * voices half a cycle apart, each read at two phases (WIDTH) for left and right; only above ~160 Hz (the lows
 * stay dry: a chorused bass would cancel itself at 6 ms). On a mono path: the left taps alone (no width). */
#define CHO_LEN 256u
#define CHO_BASE 143.0f               /* 6.5 ms at half rate */
#define CHO_SWING 95.0f
/* Keep a constant channel count in the inner loops that benefit from it.
 * Each out-of-line wrapper selects the variant once per block. */
FXI_INL void cho_loop(cho_t *a, int16_t *m, float *l, float *r, uint32_t n, const int st)
{
    float inc = a->rate * 32.0f / SRH_, norm = a->voices == 2u ? 0.7f : 1.0f, mix = a->mix, cx = fxu_lpc(160.0f, SR);
    float x0 = a->xo[0], x1 = a->xo[1], prev = a->prev, fbs = a->fbs, fb = a->fb;
    float wl0 = a->lp[0], wr0 = a->lp[1], wl1 = a->tap[4], wr1 = a->tap[5], tp[4], td[4];
    uint32_t i, v, k, step = st ? 1u : 2u, nv = 2u * a->voices, w = a->w, half = a->half, cnt = a->cnt;
    for (k = 0; k < 4u; k++)          /* (locals: the output's stores could alias the state) */
        tp[k] = a->tap[k], td[k] = a->dt[k];
    for (i = 0; i < n; i++) {
        float hl, hr = 0.0f, x, ol, orr = 0.0f;
        x0 += cx * (l[i] - x0) + FXU_DN;   /* the lows stay dry and centred: no bass cancelling, mono-safe */
        hl = l[i] - x0;
        if (st) {
            x1 += cx * (r[i] - x1) + FXU_DN;
            hr = r[i] - x1;
        }
        x = st ? 0.5f * (hl + hr) : hl;
        if (half) {                   /* a half-rate tick: one sample in (the pair's mean), the taps read */
            float wl = 0.0f, wr = 0.0f;
            if (cnt == 0u) {          /* the LFO every 32 ticks (stepped between) */
                float ph = a->ph, wq = 0.25f * a->width, sw = CHO_SWING * a->depth, t[4];
                t[0] = CHO_BASE + sw * fm_sin_turns(ph + inc);
                t[1] = st ? CHO_BASE + sw * fm_sin_turns(ph + inc + wq) : 0.0f;
                t[2] = CHO_BASE + sw * fm_sin_turns(ph + inc + 0.5f);
                t[3] = st ? CHO_BASE + sw * fm_sin_turns(ph + inc + 0.5f + wq) : 0.0f;
                for (k = 0; k < 4u; k++)
                    td[k] = (t[k] - tp[k]) * (1.0f / 32.0f);
                a->ph += inc;
                if (a->ph >= 1.0f)
                    a->ph -= 1.0f;
            }
            cnt = (cnt + 1u) & 31u;
            m[w] = fxu_to16(0.5f * (x + prev) + fb * fbs);
            for (v = 0; v < nv; v += step) {
                float pos, fr, y, s0;
                uint32_t ip;
                tp[v] += td[v];
                pos = (float)(w + CHO_LEN) - tp[v];
                ip = (uint32_t)(int32_t)pos;
                fr = pos - (float)ip;
                s0 = fxu_from16(m[ip & (CHO_LEN - 1u)]);
                y = s0 + fr * (fxu_from16(m[(ip + 1u) & (CHO_LEN - 1u)]) - s0);
                if (v & 1u)
                    wr += y;
                else
                    wl += y;
                if (v == 0u)
                    fbs = y;
            }
            w = (w + 1u) & (CHO_LEN - 1u);
            wl0 = wl1, wr0 = wr1;     /* (the tick before's wet) */
            wl1 = wl * norm, wr1 = wr * norm;
            ol = 0.5f * (wl0 + wl1);
            orr = 0.5f * (wr0 + wr1);
        } else {
            ol = wl1;
            orr = wr1;
        }
        prev = x;
        half ^= 1u;
        l[i] += mix * (ol - hl);
        if (st)
            r[i] += mix * (orr - hr);
    }
    for (k = 0; k < 4u; k++)
        a->tap[k] = tp[k], a->dt[k] = td[k];
    a->tap[4] = wl1, a->tap[5] = wr1, a->lp[0] = wl0, a->lp[1] = wr0;
    a->prev = prev, a->fbs = fbs, a->w = w, a->half = half, a->cnt = cnt;
    a->xo[0] = fm_flush(x0);
    a->xo[1] = fm_flush(x1);
}

static __attribute__((noinline)) void cho_core(cho_t *a, int16_t *m, float *l, float *r, uint32_t n, const int st)
{
    if (st)
        cho_loop(a, m, l, r, n, 1);
    else
        cho_loop(a, m, l, r, n, 0);
}

/* DJ FILTER: one SVF; the knob's left half low-passes 20 kHz -> 40 Hz, the right high-passes 12 Hz -> 9 kHz; the
 * middle fades to dry (the type flips there with both ends transparent) and costs nothing once settled. The
 * coefficients move every 32 frames while the knob moves, and are kept while it rests. */
FXI_INL void dj_loop(dj_t *a, float *l, float *r, uint32_t n, const int st)
{
    uint32_t i, j, m;
    float k = 2.0f - 1.85f * a->reso, ing = 0.55f + 0.225f * k;
    if (a->vt == 0.0f && fm_fabsf(a->v) < 1e-4f) {   /* the middle, settled: dry, and free */
        a->v = 0.0f;
        a->f[0].ic1 = a->f[0].ic2 = a->f[1].ic1 = a->f[1].ic2 = 0.0f;
        a->ok = 0;
        return;
    }
    for (i = 0; i < n; i += m) {
        float b1 = a->f[0].ic1, b2 = a->f[0].ic2, c1 = a->f[1].ic1, c2 = a->f[1].ic2, m0, m1, m2, a1, a2, a3;
        m = n - i < 32u ? n - i : 32u;
        if (!a->ok || a->v != a->vt || a->k != k) {
            svf_coef_t q;
            float v, u, w, hz;
            a->v += 0.35f * (a->vt - a->v);
            if (fm_fabsf(a->vt - a->v) < 1e-5f)
                a->v = a->vt;
            v = a->v;
            u = fm_fabsf(v);
            w = fm_clampf(u * 20.0f, 0.0f, 1.0f);
            hz = v < 0.0f ? 20000.0f * fm_exp2f(u * -8.966f) : 12.0f * fm_exp2f(u * 9.551f);
            svf_coef(&q, hz, k);
            /* the tap and the dry fade folded into three gains: y = m0 x + m1 band + m2 low (LP: low; HP: x -
             * k band - low; the filter runs on the input times ing), the result x + w (y - x) */
            a->m[0] = v < 0.0f ? 1.0f - w : 1.0f - w + w * ing;
            a->m[1] = v < 0.0f ? 0.0f : -w * q.k;
            a->m[2] = v < 0.0f ? w : -w;
            a->m[3] = q.a1, a->m[4] = q.a2, a->m[5] = q.a3;
            a->k = k;
            a->ok = 1;
        }
        m0 = a->m[0], m1 = 0.5f * a->m[1], m2 = 0.5f * a->m[2], a1 = a->m[3], a2 = a->m[4], a3 = a->m[5];
        {
            /* the SVF (voice/svf.h's) rewritten for a short chain a sample: with v3 = x - s2, the new states are
             * s1' = (2 a1 - 1) s1 + 2 a2 v3, s2' = s2 + 2 a2 s1 + 2 a3 v3, and the taps band = (s1 + s1') / 2,
             * low = (s2 + s2') / 2 (the same filter, the same numbers up to rounding) */
            float k1 = 2.0f * a1 - 1.0f, k2 = 2.0f * a2, k3 = 2.0f * a3;
            for (j = i; j < i + m; j++) {
                float x0 = l[j], v3 = x0 * ing + FXU_DN - b2, n1 = k1 * b1 + k2 * v3, n2 = (b2 + k2 * b1) + k3 * v3;
                l[j] = m0 * x0 + m1 * (b1 + n1) + m2 * (b2 + n2);
                b1 = n1, b2 = n2;
                if (st) {
                    float x1 = r[j], w3 = x1 * ing + FXU_DN - c2, o1 = k1 * c1 + k2 * w3, o2 = (c2 + k2 * c1) + k3 * w3;
                    r[j] = m0 * x1 + m1 * (c1 + o1) + m2 * (c2 + o2);
                    c1 = o1, c2 = o2;
                }
            }
        }
        a->f[0].ic1 = b1, a->f[0].ic2 = b2, a->f[1].ic1 = c1, a->f[1].ic2 = c2;
    }
    for (i = 0; i < 2u; i++) {
        a->f[i].ic1 = fm_flush(a->f[i].ic1);
        a->f[i].ic2 = fm_flush(a->f[i].ic2);
    }
}

static __attribute__((noinline)) void dj_core(dj_t *a, float *l, float *r, uint32_t n, const int st)
{
    if (st)
        dj_loop(a, l, r, n, 1);
    else
        dj_loop(a, l, r, n, 0);
}

static __attribute__((noinline)) void crush_core(crush_t *a, float *l, float *r, uint32_t n, const int st)
{
    float fn = 1.0f / (float)n, db = rstep(&a->bits, fn), dm = rstep(&a->mix, fn), bits = a->bits.c, mix = a->mix.c;
    float L = fm_exp2f(bits - 1.0f), iL = 1.0f / L, ph = a->ph, ratio = a->ratio, h0 = a->hold[0], h1 = a->hold[1];
    uint32_t i;
    for (i = 0; i < n; i++) {
        bits += db, mix += dm;
        ph += ratio;
        if (ph >= 1.0f) {             /* a new held sample: the rate's aliasing is the point */
            if (db != 0.0f)
                L = fm_exp2f(bits - 1.0f), iL = 1.0f / L;
            ph -= 1.0f;
            h0 = fm_floorf(fm_clampf(l[i], -2.0f, 2.0f) * L + 0.5f) * iL;
            if (st)
                h1 = fm_floorf(fm_clampf(r[i], -2.0f, 2.0f) * L + 0.5f) * iL;
        }
        l[i] += mix * (h0 - l[i]);
        if (st)
            r[i] += mix * (h1 - r[i]);
    }
    a->ph = ph, a->hold[0] = h0, a->hold[1] = h1;
    a->bits.c = a->bits.t, a->mix.c = a->mix.t;
}

/* TAPE: a 128-frame stereo line (2.9 ms) read 1.45 ms back, moved by wow (a sine plus a slow drift) and flutter
 * (both at control rate, every 32 frames, the head moving straight between); the dry of MIX comes off the same
 * line at the centre (no comb); SAT mixed in; AGE band-limits; HISS. Mono: the line's left half. */
#define TAPE_LEN 128u
FXI_INL void tape_loop(tape_t *a, int16_t *m, float *l, float *r, uint32_t n, const int st, float ng)
{
    float aw = 50.0f * a->wow, af = 5.0f * a->flut, fw = (0.45f + 0.9f * a->wow) * 32.0f / SR;
    float ff = 6.5f * 32.0f / SR, g = 1.0f + 9.0f * a->sat, gc = fm_rsqrtf(g), sat = a->sat, mix = a->mix;
    float clp = fxu_lpc(20000.0f * fm_exp2f(-3.0f * a->age), SR), chp = fxu_lpc(5.0f + 115.0f * a->age * a->age, SR);
    float hiss = a->hiss * 0.022f * ng, d0 = a->d, dd = a->dd, hh = a->hh;   /* (ng: the idle fade, fx.h) */
    float p0 = a->lp1[0], p1 = a->lp1[1], q0 = a->lp2[0], q1 = a->lp2[1], h0 = a->hp[0], h1 = a->hp[1];
    float su0 = a->su[0], su1 = a->su[1], sv0 = a->sv[0], sv1 = a->sv[1];
    uint32_t i, rng = a->rng, w = a->w, cnt = a->cnt;   /* (the head and the count in locals: 0.4.4) */
    for (i = 0; i < n; i++) {
        float pos, fr, v0, s0, dv0, w1 = 0.0f;
        uint32_t ip, i0, i1, dry;
        if (cnt == 0u) {              /* the control point every 32 frames: where the read head goes next */
            float dt;
            a->pw += fw;
            a->pf += ff;
            if (a->pw >= 1.0f)
                a->pw -= 1.0f;
            if (a->pf >= 1.0f)
                a->pf -= 1.0f;
            if ((fxu_rng(&rng) & 255u) == 0u)   /* a new drift target about every 0.2 s */
                a->rt = fxu_noise(&rng);
            a->rnd += 0.02f * (a->rt - a->rnd);
            a->jit += 0.45f * (fxu_noise(&rng) - a->jit);
            dt = 64.0f + aw * (0.7f * fm_sin_turns(a->pw) + 0.3f * a->rnd) +
                 af * (0.8f * fm_sin_turns(a->pf) + 0.2f * a->jit);
            dd = (dt - d0) * (1.0f / 32.0f);
        }
        cnt = (cnt + 1u) & 31u;
        m[2u * w] = fxu_to16(l[i]);
        if (st)
            m[2u * w + 1u] = fxu_to16(r[i]);
        d0 += dd;
        pos = (float)(w + TAPE_LEN) - d0;
        ip = (uint32_t)(int32_t)pos;
        fr = pos - (float)ip;
        i0 = 2u * (ip & (TAPE_LEN - 1u));
        i1 = 2u * ((ip + 1u) & (TAPE_LEN - 1u));
        dry = 2u * ((w + TAPE_LEN - 64u) & (TAPE_LEN - 1u));
        s0 = fxu_from16(m[i0]);
        v0 = s0 + fr * (fxu_from16(m[i1]) - s0);
        dv0 = fxu_from16(m[dry]);
        if (sat > 0.0f) {             /* SAT anti-aliased (fx_dsp.h fxu_soft_adaa), the line half a sample late with it */
            float u = g * v0, mid = 0.5f * (v0 + sv0);
            sv0 = v0;
            v0 = mid + sat * (fxu_soft_adaa(su0, u) * gc - mid);
            su0 = u;
        }
        if (hiss > 0.0f) {            /* the hiss: one draw, two halves */
            uint32_t z = fxu_rng(&rng);
            float w0 = (float)(int32_t)(z << 16) * (1.0f / 2147483648.0f);
            float wz = (float)(int32_t)z * (1.0f / 2147483648.0f);
            v0 += hiss * (w0 - hh);   /* white, differenced: a bright hiss without a filter */
            w1 = hiss * (wz - w0);
            hh = w0;
        }
        if (st) {
            float v1, dv1;
            s0 = fxu_from16(m[i0 + 1u]);
            v1 = s0 + fr * (fxu_from16(m[i1 + 1u]) - s0);
            dv1 = fxu_from16(m[dry + 1u]);
            if (sat > 0.0f) {
                float u = g * v1, mid = 0.5f * (v1 + sv1);
                sv1 = v1;
                v1 = mid + sat * (fxu_soft_adaa(su1, u) * gc - mid);
                su1 = u;
            }
            v1 += w1;
            p1 += clp * (v1 - p1) + FXU_DN;
            q1 += clp * (p1 - q1) + FXU_DN;
            h1 += chp * (q1 - h1) + FXU_DN;
            r[i] = dv1 + mix * (q1 - h1 - dv1);
        }
        p0 += clp * (v0 - p0) + FXU_DN;
        q0 += clp * (p0 - q0) + FXU_DN;
        h0 += chp * (q0 - h0) + FXU_DN;
        l[i] = dv0 + mix * (q0 - h0 - dv0);
        w = (w + 1u) & (TAPE_LEN - 1u);
    }
    a->w = w, a->cnt = cnt;
    a->d = d0;
    a->dd = dd;
    a->hh = fm_flush(hh);
    a->su[0] = su0, a->su[1] = su1, a->sv[0] = sv0, a->sv[1] = sv1;
    a->rng = rng;
    a->lp1[0] = fm_flush(p0), a->lp1[1] = fm_flush(p1), a->lp2[0] = fm_flush(q0), a->lp2[1] = fm_flush(q1);
    a->hp[0] = fm_flush(h0), a->hp[1] = fm_flush(h1);
}

static __attribute__((noinline)) void tape_core(tape_t *a, int16_t *m, float *l, float *r, uint32_t n, const int st, float ng)
{
    if (st)
        tape_loop(a, m, l, r, n, 1, ng);
    else
        tape_loop(a, m, l, r, n, 0, ng);
}

/* VINYL: crackle (sparse random clicks, each a tiny differentiated burst), pops (rare thumps), hiss, all on the
 * record so worn with it; WEAR band-limits (and, in stereo, narrows); RUMBLE (low noise at control rate) after,
 * like the motor's. The clicks are events: the gap to the next is drawn (exponential), a burst runs ~48 frames. */
#define VIN_BURST 48u
static uint32_t vin_gap(uint32_t *rng, float p)
{
    float u = ((float)(fxu_rng(rng) >> 8) + 1.0f) * (1.0f / 16777216.0f), g;
    if (p <= 0.0f)
        return 0xFFFFFFFFu;
    g = -fm_logf(u) / p;
    return g > 1e9f ? 1000000000u : 1u + (uint32_t)(int32_t)g;
}
FXI_INL void vinyl_loop(vinyl_t *a, float *l, float *r, uint32_t n, const int st, float ng)
{
    float clp = fxu_lpc(20000.0f * fm_exp2f(-2.85f * a->wear), SR), chp = fxu_lpc(10.0f + 170.0f * a->wear, SR);
    float crb = fxu_lpc(28.0f, SR / 32.0f), rum = a->rum * 0.55f * ng, hiss = a->hiss * 0.02f * ng;   /* (ng: the
                                                                                                    * idle fade) */
    float nar = 1.0f - 0.5f * a->wear;
    float rb = a->rb, rbd = a->rbd, pst = a->pst, plp = a->plp, pc = a->pc;
    float hp[2], q1[2], q2[2], cs[2], cp[2];  /* (locals: the output's stores could alias the state) */
    uint32_t i, c, rng = a->rng, cg[2], ca[2], pg = a->pg;
    for (c = 0; c < 2u; c++)
        hp[c] = a->hp[c], q1[c] = a->lp1[c], q2[c] = a->lp2[c], cs[c] = a->cst[c], cp[c] = a->cpr[c],
        cg[c] = a->cg[c], ca[c] = a->cact[c];
    for (i = 0; i < n; i++) {
        float y[2], pop = 0.0f;
        if ((i & 31u) == 0u) {        /* the rumble: low noise at control rate, straight between */
            float t = a->rbt + crb * ((float)(int32_t)fxu_rng(&rng) * (1.0f / 2147483648.0f) - a->rbt) + FXU_DN;
            rbd = (t - a->rbt) * (1.0f / 32.0f);
            a->rbt = t;
        }
        rb += rbd;
        if (--pg == 0u) {
            float u = fxu_uni(&rng);
            pst += (rng & 512u ? 0.25f : -0.25f) * (0.4f + u * u);
            pg = vin_gap(&rng, a->pp);
        }
        if (pst != 0.0f || plp != 0.0f) {
            pst *= 0.9965f;           /* a ~6 ms thump */
            plp += 0.2f * (pst - plp);
            if (fm_fabsf(pst) < 1e-6f && fm_fabsf(plp) < 1e-6f)
                pst = plp = 0.0f;
            pop = plp;
        }
        for (c = 0; c < (st ? 2u : 1u); c++) {
            float x = c ? r[i] : l[i];
            if (--cg[c] == 0u) {      /* a crackle: an event, then the gap to the next one */
                float u = fxu_uni(&rng);
                cs[c] += (rng & 256u ? 0.5f : -0.5f) * u * u * u;
                ca[c] = VIN_BURST;
                cg[c] = vin_gap(&rng, pc);
            }
            if (ca[c]) {              /* its burst: a decaying, differentiated click */
                float cr;
                cs[c] *= 0.55f;
                cr = cs[c] - cp[c];
                cp[c] = cs[c];
                if (--ca[c] == 0u)
                    cs[c] = cp[c] = 0.0f;
                x += cr * ng;
            }
            x += (c ? 0.8f : 1.0f) * pop * ng;
            if (hiss > 0.0f)
                x += hiss * (float)(int32_t)fxu_rng(&rng) * (1.0f / 2147483648.0f);
            hp[c] += chp * (x - hp[c]) + FXU_DN;
            x -= hp[c];
            q1[c] += clp * (x - q1[c]) + FXU_DN;
            q2[c] += clp * (q1[c] - q2[c]) + FXU_DN;
            y[c] = q2[c];
        }
        if (st) {
            float mid = 0.5f * (y[0] + y[1]), side = 0.5f * (y[0] - y[1]) * nar;
            l[i] = mid + side + rb * rum;
            r[i] = mid - side + rb * rum;
        } else {
            l[i] = y[0] + rb * rum;
        }
    }
    for (c = 0; c < 2u; c++)
        a->hp[c] = fm_flush(hp[c]), a->lp1[c] = fm_flush(q1[c]), a->lp2[c] = fm_flush(q2[c]), a->cst[c] = cs[c],
        a->cpr[c] = cp[c], a->cg[c] = cg[c], a->cact[c] = ca[c];
    a->rb = rb, a->rbd = rbd, a->pst = pst, a->plp = plp, a->rng = rng, a->pg = pg;
}

static __attribute__((noinline)) void vinyl_core(vinyl_t *a, float *l, float *r, uint32_t n, const int st, float ng)
{
    if (st)
        vinyl_loop(a, l, r, n, 1, ng);
    else
        vinyl_loop(a, l, r, n, 0, ng);
}

/* DUCK: TRIG runs an attack - hold - release envelope from each key note; FOLLOW reads the key's level (-12 dBFS
 * of key ducks fully); either way the gain is 1 - DEPTH x the envelope bent by CURVE. Idle (no key): free. */
static __attribute__((noinline)) void duck_core(duck_t *a, const uint16_t *hit, uint32_t nhit, const float *key, float *l, float *r,
                       uint32_t n, const int st)
{
    uint32_t i, h = 0;
    float fr = a->rel;
    if (a->mode == DUCK_TRIG && !nhit && a->stage == 0u && a->e == 0.0f)
        return;
    if (a->mode == DUCK_FOLLOW && !key && a->fol == 0.0f)
        return;
    for (i = 0; i < n; i++) {
        float e, g;
        if (a->mode == DUCK_FOLLOW) {
            float k = key ? fm_fabsf(key[i]) * 4.0f : 0.0f;
            k = k > 1.0f ? 1.0f : k;
            a->fol += (k > a->fol ? a->fa : a->fr) * (k - a->fol) + FXU_DN;
            e = a->fol;
        } else if (a->stage == 0u && h >= nhit) {   /* resting: the rest of the block at the last gain */
            g = 1.0f - a->depth * a->e;
            for (; i < n; i++) {
                l[i] *= g;
                if (st)
                    r[i] *= g;
            }
            break;
        } else {
            while (h < nhit && hit[h] <= i) {
                a->stage = 1u;
                h++;
            }
            if (a->stage == 1u) {
                a->e += a->att;
                if (a->e >= 1.0f) {
                    a->e = 1.0f;
                    a->stage = 2u;
                    a->hcnt = 0u;
                }
            } else if (a->stage == 2u) {
                if ((float)a->hcnt++ >= a->hold) {
                    a->stage = 3u;
                    a->rph = 1.0f;
                }
            } else if (a->stage == 3u) {
                a->rph -= fr;
                if (a->rph <= 0.0f) {
                    a->rph = 0.0f;
                    a->stage = 0u;
                }
                a->e = fxu_bend(a->rph, a->k);   /* the release's shape: CURVE up holds the dip longer */
            }
            e = a->e;
        }
        g = 1.0f - a->depth * e;
        l[i] *= g;
        if (st)
            r[i] *= g;
    }
    a->fol = a->fol < 1e-6f ? 0.0f : a->fol;
}

/* ---- 2026-11-30: PHASER, GATE, FUZZ, SAMPLER, TRANSIENT, RING (their state in fxi_t.st: no pool memory). The
 * channel count is a steady branch in the shared paths. ---------------------------------------------------------- */
/* the transport's place (16ths) at this call's first frame, frames a 16th (fxi_clock; none: 120 BPM); stopped, a
 * slot runs on from where it was at the tempo (fpos: its own place, kept while playing too) */
static float clk_at(const fxclk_t *k, float *fpos, uint32_t n, float *spp)
{
    float sp = k->spp > 1.0f ? k->spp : SR * 0.125f, p = k->play & CLK_PLAY ? k->pos : *fpos;
    *fpos = p + (float)n / sp;
    if (*fpos > 1048576.0f)           /* (2^20 16ths: a whole number of every division's cycles) */
        *fpos -= 1048576.0f;
    *spp = sp;
    return p;
}
static inline float frac1(float x) { return x - fm_floorf(x); }
/* the grid's place from the swung one (seq/live.c live_swing's inverse: the off-beat 16ths came d later) */
static inline float unswing(float p, float d, float i1, float i2)
{
    float k = 2.0f * fm_floorf(p * 0.5f), r = p - k;
    return r <= 1.0f + d ? k + r * i1 : k + 1.0f + (r - 1.0f - d) * i2;
}

/* PHASER: 4-12 first-order allpasses on one coefficient (all the stages' breaks together: stages / 2 notches), the
 * last stage fed back (FDBK +-0.9, the input lowered with it), mixed with the dry (MIX 50: the deepest notches). The
 * sweep moves the break exponentially about CENTER by DEPTH octaves, a sine at RATE (free, or a division locked to
 * the song's place while playing); the coefficient is worked out every 32 frames (one tan) and runs straight
 * between. STEREO offsets the right side's sweep (up to half a cycle): it widens the track. On the mono path the
 * right side's state follows the left (a widening starts from it, no step). */
#define PH_CHUNK 32u
static float ph_coef(float lc, float oct)
{
    float hz = fm_clampf(fm_exp2f(lc + oct), 20.0f, 0.42f * SR), t = fm_tanf(FM_PI * hz / SR);
    return (t - 1.0f) / (t + 1.0f);
}
static __attribute__((noinline)) void ph_core(phaser_t *a, float *l, float *r, uint32_t n, const int st)
{
    float spp, p = clk_at(&a->clk, &a->fpos, n, &spp), y0 = a->y1[0], y1 = a->y1[1], fb = a->fbc, dfb = (a->fb - fb) / (float)n;
    float mix = a->mixc, dm = (a->mix - a->mixc) / (float)n, in;
    float sl[12], sr[12], al = a->a[0], ar = a->a[1], cyc = clk_steps(&a->clk, a->cyc);
    uint32_t i, j, k, m, ns = a->ns;
    for (k = 0; k < 12u; k++)
        sl[k] = a->s[0][k], sr[k] = a->s[1][k];
    if (!a->live) {                   /* a fresh state: the coefficient starts where the sweep is */
        a->live = 1u;
        al = ar = ph_coef(a->lcs, 0.0f);
    }
    for (i = 0; i < n; i += m) {
        float ph, dal, dar = 0.0f;
        m = n - i < PH_CHUNK ? n - i : PH_CHUNK;
        if (cyc > 0.0f) {
            ph = frac1((p + (float)(i + m) / spp) / cyc);
        } else {
            a->ph = frac1(a->ph + a->hz * (float)m / SR);
            ph = a->ph;
        }
        a->lcs += 0.12f * (a->lc - a->lcs);   /* (CENTER and DEPTH eased, ~6 ms: a jump does not ring the stages) */
        a->dps += 0.12f * (a->depth - a->dps);
        dal = (ph_coef(a->lcs, a->dps * fm_sin_turns(ph)) - al) / (float)m;
        if (st)
            dar = (ph_coef(a->lcs, a->dps * fm_sin_turns(ph + a->off)) - ar) / (float)m;
        for (j = i; j < i + m; j++) {
            float x = l[j], v, y;
            fb += dfb;
            in = 1.0f - 0.45f * fm_fabsf(fb);
            v = x * in + fb * y0 + FXU_DN;
            al += dal;
            mix += dm;
            for (k = 0; k < ns; k++) {
                y = al * v + sl[k];
                sl[k] = v - al * y;
                v = y;
            }
            y0 = v;
            l[j] = x + mix * (v - x);
            if (st) {
                x = r[j];
                v = x * in + fb * y1 + FXU_DN;
                ar += dar;
                for (k = 0; k < ns; k++) {
                    y = ar * v + sr[k];
                    sr[k] = v - ar * y;
                    v = y;
                }
                y1 = v;
                r[j] = x + mix * (v - x);
            }
        }
    }
    for (k = 0; k < 12u; k++) {       /* (mono: the right side follows) */
        a->s[0][k] = fm_flush(sl[k]);
        a->s[1][k] = st ? fm_flush(sr[k]) : a->s[0][k];
    }
    a->a[0] = al, a->a[1] = st ? ar : al;
    a->mixc = a->mix, a->fbc = a->fb;
    a->y1[0] = fm_flush(y0), a->y1[1] = st ? fm_flush(y1) : a->y1[0];
}

/* GATE: a gain from the transport's grid (phase-locked to the song's place while playing, on at the tempo while
 * stopped), the swing (the track's, or its own) applied as the seq applies it. GATE: RATE a step, the PATTRN's 16
 * steps, each on step's shape square (legato: on steps join) .. a sine bump (each its own); TREM and PAN: RATE a
 * cycle, square .. sine (PAN: the gain balances the sides, equal power; it widens the track). Worked out every 16
 * frames (0.36 ms), straight between, then SMOOTH's one-pole: no click at any edge. DEPTH 0: free */
#define GT_CHUNK 16u
static uint32_t gt_bits(gate_t *a, int32_t bar)
{
    if (a->pat < GT_PATTERNS - 1u)
        return GT_PAT[a->pat];
    if ((uint32_t)bar != a->rbar || !a->live) {   /* RANDOM: a bar's steps from its number (the same each pass) */
        uint32_t h = (uint32_t)bar * 2654435761u ^ 0x5BD1E995u;
        h ^= h >> 15;
        h *= 2246822519u;
        h ^= h >> 13;
        a->rbits = (h | 0x8000u) & 0xFFFFu;
        a->rbar = (uint32_t)bar;
    }
    return a->rbits;
}
static __attribute__((noinline)) void gt_core(gate_t *a, float *l, float *r, uint32_t n, int st)
{
    float spp, p = clk_at(&a->clk, &a->fpos, n, &spp), sw = a->sw > 0.0f ? a->sw : (float)(a->clk.sw ? a->clk.sw : 50u);
    float d = (sw - 50.0f) * (1.0f / 50.0f), i1 = 1.0f / (1.0f + d), i2 = 1.0f / (1.0f - d);
    float is = 1.0f / clk_steps(&a->clk, a->steps);
    int32_t rb = (int32_t)clk_bar(&a->clk);   /* RANDOM: a new draw every bar's worth of steps (16 in 4/4) */
    float g0 = a->g[0], g1 = a->g[1], q0 = a->lin[0], q1 = a->lin[1], k = a->k, sh = a->shape, dep = a->depth;
    uint32_t i, j, m, pan = a->mode == GT_PAN;
    if (!a->live)                     /* (fresh: from where the gain is now, below) */
        g0 = g1 = q0 = q1 = 1.0f;
    for (i = 0; i < n; i += m) {
        float t = p + (float)(i + m) / spp, u, e, d0, d1;
        m = n - i < GT_CHUNK ? n - i : GT_CHUNK;
        t = p + (float)(i + m) / spp;
        u = (d != 0.0f ? unswing(t, d, i1, i2) : t) * is;
        if (a->mode == GT_GATE) {
            float id = fm_floorf(u), ph = u - id;
            int32_t ii = (int32_t)id, bar = ii >= 0 ? ii / 16 : -((15 - ii) / 16), at = ii - 16 * bar;
            if (rb != 16)             /* (the PATTRN's 16 steps stay; the draw's number is the song's bar) */
                bar = ii >= 0 ? ii / rb : -((rb - 1 - ii) / rb);
            e = gt_bits(a, bar) >> (15 - at) & 1u ? 1.0f - sh + sh * fm_sin_turns(0.5f * ph) : 0.0f;
        } else {
            float ph = frac1(u);
            e = (ph < 0.5f ? 1.0f - sh : 0.0f) + sh * (0.5f + 0.5f * fm_sin_turns(ph + 0.25f));
        }
        if (pan) {                    /* the balance, equal power: the centre 1 / 1, a side sqrt 2 / 0 */
            float pp = dep * (2.0f * e - 1.0f);
            d0 = (fm_sqrtf(1.0f - pp) - q0) / (float)m;
            d1 = (fm_sqrtf(1.0f + pp) - q1) / (float)m;
        } else {
            d0 = d1 = (1.0f - dep * (1.0f - e) - q0) / (float)m;
        }
        if (!a->live) {
            a->live = 1u;
            q0 += d0 * (float)m, q1 += d1 * (float)m, g0 = q0, g1 = q1, d0 = d1 = 0.0f;
        }
        for (j = i; j < i + m; j++) {
            q0 += d0;
            g0 += k * (q0 - g0) + FXU_DN;
            l[j] *= g0;
            if (st) {
                q1 += d1;
                g1 += k * (q1 - g1) + FXU_DN;
                r[j] *= g1;
            }
        }
    }
    if (q0 == 1.0f && fm_fabsf(g0 - 1.0f) < 1e-5f)   /* (settled at 1: exactly, so a DEPTH of 0 rests) */
        g0 = 1.0f;
    if (q1 == 1.0f && fm_fabsf(g1 - 1.0f) < 1e-5f)
        g1 = 1.0f;
    a->g[0] = g0, a->g[1] = st ? g1 : g0, a->lin[0] = q0, a->lin[1] = st ? q1 : q0;
}

/* FUZZ: MODE FUZZ the soft curve (fx_dsp.h fxu_soft, anti-aliased as SAT's) driven up to 48 dB, SHAPE its bias (even
 * harmonics); RECTFY the curve then rectified (SHAPE half-wave .. full-wave: the octave up); FOLD a triangle folder
 * (1..8 folds, SHAPE its offset) with first-order antiderivative anti-aliasing (a divide a sample). Then the DC off
 * (a 12 Hz one-pole), TONE's tilt, MIX with the dry half a sample late (no comb), LEVEL. GATE gates the input
 * before the curve with a fast follower (6 ms): a decaying note sputters near the threshold */
static inline float fold_T(float x)
{
    float w = x + 1.0f;
    w -= 4.0f * fm_floorf(w * 0.25f);
    return 1.0f - fm_fabsf(w - 2.0f);
}
static inline float fold_G(float x)   /* the triangle's antiderivative (periodic, continuous) */
{
    float w = x + 1.0f;
    w -= 4.0f * fm_floorf(w * 0.25f);
    return w <= 2.0f ? w * (0.5f * w - 1.0f) : w * (3.0f - 0.5f * w) - 4.0f;
}
FXI_INL void fz_chan(fuzz_t *a, float *x, uint32_t n, uint32_t c, const int mode, const int gate, const int rp)
{
    float fn = 1.0f / (float)n, dg = rstep(&a->g, fn), dout = rstep(&a->out, fn), dmix = rstep(&a->mix, fn);
    float dbias = rstep(&a->bias, fn), g = a->g.c, out = a->out.c, mix = a->mix.c, bias = a->bias.c;
    float u0 = a->u1[c], F0 = a->f1[c], x1 = a->x1[c], hp = a->hp[c], q = a->q[c], e = a->e[c], gg = a->gg[c];
    float pr = a->pr[c], cpr = fxu_lpc(20.0f, SR);
    float cdc = fxu_lpc(12.0f, SR), clp = fxu_lpc(900.0f, SR), tone = a->tone, b0 = a->b0, h1 = a->h1, h2 = a->h2;
    float th = a->th, ka = a->ka, kr = a->kr, kg = a->kg;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float xi = x[i], u, y, dd;
        if (rp)
            g += dg, out += dout, mix += dmix, bias += dbias;
        if (gate) {
            float ax = fm_fabsf(xi);
            e += (ax > e ? ka : kr) * (ax - e) + FXU_DN;
            gg += kg * ((e > th ? 1.0f : 0.0f) - gg);
            u = g * xi * gg + bias;
        } else {
            u = g * xi + bias;
        }
        if (mode == FZ_RECT) {        /* rectified first (half .. full wave: the octave), centred, then the curve */
            float v = h1 * xi + h2 * fm_fabsf(xi);
            pr += cpr * (v - pr) + FXU_DN;
            u = g * (v - pr) * (gate ? gg : 1.0f);
        }
        if (mode == FZ_FOLD) {
            float F1 = fold_G(u), du = u - u0;
            y = fm_fabsf(du) < 1e-3f ? fold_T(0.5f * (u + u0)) : (F1 - F0) / du;
            F0 = F1;
        } else {
            y = fxu_soft_adaa(u0, u);
            if (mode != FZ_RECT)
                y -= rp ? fxu_soft(bias) : b0;
        }
        u0 = u;
        hp += cdc * (y - hp) + FXU_DN;
        y -= hp;
        q += clp * (y - q) + FXU_DN;
        y += tone * (y - q);
        dd = 0.5f * (xi + x1);
        x1 = xi;
        x[i] = dd + mix * (out * y - dd);
    }
    a->u1[c] = u0, a->f1[c] = F0, a->x1[c] = x1, a->hp[c] = fm_flush(hp), a->q[c] = fm_flush(q);
    a->e[c] = fm_flush(e), a->gg[c] = fm_flush(gg), a->pr[c] = fm_flush(pr);
}
/* (three copies: a steady FUZZ and a steady FOLD, the common cases, and one for the rest: RECTFY, the gate on, a
 * value moving) */
static __attribute__((noinline)) void fz_fuzz(fuzz_t *a, float *x, uint32_t n, uint32_t c)
{
    fz_chan(a, x, n, c, FZ_FUZZ, 0, 0);
}
static __attribute__((noinline)) void fz_fold(fuzz_t *a, float *x, uint32_t n, uint32_t c)
{
    fz_chan(a, x, n, c, FZ_FOLD, 0, 0);
}
static __attribute__((noinline)) void fz_any(fuzz_t *a, float *x, uint32_t n, uint32_t c, int mode, int gate)
{
    if (mode == FZ_FOLD)
        fz_chan(a, x, n, c, FZ_FOLD, gate, 1);
    else
        fz_chan(a, x, n, c, mode == FZ_RECT ? FZ_RECT : FZ_FUZZ, gate, 1);
}
static void fz_run(fuzz_t *a, float *l, float *r, uint32_t n, int st)
{
    uint32_t c, nc = st ? 2u : 1u;
    int rp = !(a->g.c == a->g.t && a->out.c == a->out.t && a->mix.c == a->mix.t && a->bias.c == a->bias.t);
    if (!rp && a->mix.t == 0.0f) {    /* dry: free (and from scratch when it comes back: no stale last sample) */
        a->live = 0u;
        return;
    }
    a->b0 = fxu_soft(a->bias.t);
    if (!a->live) {                   /* fresh: the curve's history from the first sample (no step from 0) */
        a->live = 1u;
        for (c = 0; c < 2u; c++) {
            float x0 = c ? r[0] : l[0];
            a->pr[c] = a->h1 * x0 + a->h2 * fm_fabsf(x0);
            a->u1[c] = a->mode == FZ_RECT ? 0.0f : a->g.c * x0 + a->bias.c;
            a->f1[c] = fold_G(a->u1[c]);
            a->x1[c] = x0;
            a->e[c] = fm_fabsf(x0);
            a->gg[c] = 1.0f;
        }
    }
    for (c = 0; c < nc; c++) {
        float *x = c ? r : l;
        if (!rp && a->th <= 0.0f && a->mode == FZ_FUZZ)
            fz_fuzz(a, x, n, c);
        else if (!rp && a->th <= 0.0f && a->mode == FZ_FOLD)
            fz_fold(a, x, n, c);
        else
            fz_any(a, x, n, c, (int)a->mode, a->th > 0.0f);
    }
    a->g.c = a->g.t, a->out.c = a->out.t, a->mix.c = a->mix.t, a->bias.c = a->bias.t;
}

/* SAMPLER: an old sampler's colour, not CRUSH's raw aliasing: DRIVE (the curve mixed in, anti-aliased), a 4-pole
 * anti-alias filter at 0.42 x the rate, the sample taken at the rate (39 .. 8 kHz; SPEED: as if sampled N semitones
 * fast and played back down, the rate lowered by them: darker and grittier, the pitch kept) and held, quantised to
 * BITS with the converter's NOISE at that rate, then a 2-pole reconstruction filter (the hold's images partly left:
 * its grit). The filters' coefficients when a value moved (once a block at most) */
static void vs_coefs(vsamp_t *a)    /* a 4-pole Butterworth before, a 2-pole after: the old machines' darkness */
{
    float fc = fm_minf(0.42f * a->vr, 0.45f * SR);
    bq_lp(&a->q[0], fc, 0.54f);
    bq_lp(&a->q[1], fc, 1.31f);
    bq_lp(&a->q[2], fm_minf(0.45f * a->vr, 0.45f * SR), 0.707f);
    a->inc = a->vr / SR;
}
FXI_INL float bq1(const fxk_bq_t *q, float *z, float x)
{
    float y = q->b0 * x + z[0];
    z[0] = (q->b1 * x + z[1]) - q->a1 * y;
    z[1] = q->b2 * x - q->a2 * y;
    return y;
}
/* the frames: the filters' coefficients and states, DRIVE's history and the ramps in locals (no reload after each
 * store to l / r), and one copy for each of mono / stereo and DRIVE off / on (eq_loop's way); the same arithmetic,
 * in the same order, as one loop with the tests inside (0.4.4) */
typedef struct {
    float ph, mix, dr, h0, h1;
    uint32_t rng;
} vs_run_t;
FXI_INL void vs_loop(vsamp_t *a, vs_run_t *w, float *l, float *r, uint32_t n, const int st, const int drv, float inc,
                     float nz, float dm, float ddr)
{
    const fxk_bq_t q0 = a->q[0], q1 = a->q[1], q2 = a->q[2];
    const float L = a->L, iL = a->iL, gd = a->gd, gc = a->gc;
    float z0[3][2], z1[3][2], sx0 = a->sx[0], sx1 = a->sx[1], su0 = a->su[0], su1 = a->su[1];
    float ph = w->ph, mix = w->mix, dr = w->dr, h0 = w->h0, h1 = w->h1;
    uint32_t i, rng = w->rng;
    for (i = 0; i < 3u; i++) {
        z0[i][0] = a->z[0][i][0], z0[i][1] = a->z[0][i][1];
        z1[i][0] = a->z[1][i][0], z1[i][1] = a->z[1][i][1];
    }
    for (i = 0; i < n; i++) {
        float x0 = l[i], v0 = x0, x1 = 0.0f, v1 = 0.0f;
        mix += dm;
        dr += ddr;
        if (drv) {                    /* DRIVE: the soft curve mixed in, half a sample late with its dry */
            float u = gd * x0, md = 0.5f * (x0 + sx0);
            sx0 = x0;
            v0 = md + dr * (fxu_soft_adaa(su0, u) * gc - md);
            su0 = u;
        }
        v0 = bq1(&q1, z0[1], bq1(&q0, z0[0], v0 + FXU_DN));
        if (st) {
            x1 = v1 = r[i];
            if (drv) {
                float u = gd * x1, md = 0.5f * (x1 + sx1);
                sx1 = x1;
                v1 = md + dr * (fxu_soft_adaa(su1, u) * gc - md);
                su1 = u;
            }
            v1 = bq1(&q1, z1[1], bq1(&q0, z1[0], v1 + FXU_DN));
        }
        ph += inc;
        if (ph >= 1.0f) {             /* a new sample: quantised, with the converter's floor */
            ph -= 1.0f;
            h0 = fm_floorf(fm_clampf(v0 + nz * fxu_noise(&rng), -1.0f, 1.0f) * L + 0.5f) * iL;
            if (st)
                h1 = fm_floorf(fm_clampf(v1 + nz * fxu_noise(&rng), -1.0f, 1.0f) * L + 0.5f) * iL;
        }
        l[i] = x0 + mix * (bq1(&q2, z0[2], h0 + FXU_DN) - x0);
        if (st)
            r[i] = x1 + mix * (bq1(&q2, z1[2], h1 + FXU_DN) - x1);
    }
    for (i = 0; i < 3u; i++) {
        a->z[0][i][0] = z0[i][0], a->z[0][i][1] = z0[i][1];
        if (st)
            a->z[1][i][0] = z1[i][0], a->z[1][i][1] = z1[i][1];
    }
    if (drv)
        a->sx[0] = sx0, a->su[0] = su0;
    if (drv && st)
        a->sx[1] = sx1, a->su[1] = su1;
    w->ph = ph, w->mix = mix, w->dr = dr, w->h0 = h0, w->h1 = h1, w->rng = rng;
}
static __attribute__((noinline)) void vs_core(vsamp_t *a, float *l, float *r, uint32_t n, int st, int drv, float ng)
{
    float inc, gd = a->gd, nz = a->noise * ng;
    float ddr = (a->drive - a->drc) / (float)n;
    float dm = (a->mix - a->mixc) / (float)n;
    uint32_t i;
    vs_run_t w;
    if (a->vr != a->vrt) {            /* a new rate glides (~45 ms): the filters move a block at a time, no ring */
        a->vr += 0.12f * (a->vrt - a->vr);
        if (fm_fabsf(a->vrt - a->vr) < 0.002f * a->vrt)
            a->vr = a->vrt;
        vs_coefs(a);
    }
    inc = a->inc;
    if (!a->live || (drv && !a->dlive)) {   /* (DRIVE's history from here: no step from a stale one) */
        a->live = 1u;
        a->su[0] = gd * l[0], a->su[1] = gd * r[0], a->sx[0] = l[0], a->sx[1] = r[0];
    }
    a->dlive = (uint32_t)drv;
    w.ph = a->ph, w.mix = a->mixc, w.dr = a->drc, w.h0 = a->hold[0], w.h1 = a->hold[1], w.rng = a->rng;
    if (st) {
        if (drv)
            vs_loop(a, &w, l, r, n, 1, 1, inc, nz, dm, ddr);
        else
            vs_loop(a, &w, l, r, n, 1, 0, inc, nz, dm, ddr);
    } else {
        if (drv)
            vs_loop(a, &w, l, r, n, 0, 1, inc, nz, dm, ddr);
        else
            vs_loop(a, &w, l, r, n, 0, 0, inc, nz, dm, ddr);
    }
    for (i = 0; i < 6u; i++) {
        a->z[0][i >> 1][i & 1u] = fm_flush(a->z[0][i >> 1][i & 1u]);
        a->z[1][i >> 1][i & 1u] = st ? fm_flush(a->z[1][i >> 1][i & 1u]) : a->z[0][i >> 1][i & 1u];
    }
    a->ph = w.ph, a->hold[0] = w.h0, a->hold[1] = st ? w.h1 : w.h0, a->rng = w.rng, a->mixc = a->mix, a->drc = a->drive;
}

/* TRANSIENT: an envelope difference, stereo-linked, every 8 frames (0.18 ms) on the chunk's peak: a fast follower
 * against a slow-attack one finds the onsets (ATTACK +-15 dB on them), a slow-release one against the fast finds the
 * tails (SUSTAIN +-12 dB); SPEED scales the slow ones' times (x 0.35 .. 2.8). The gain runs straight across each
 * chunk; CLIP a soft clip after it (anti-aliased, mixed in), MIX parallel, OUT. Neutral (no ATTACK, SUSTAIN, CLIP) or
 * dry: free */
#define TR_CHUNK 8u
static __attribute__((noinline)) void tr_core(trans_t *a, float *l, float *r, uint32_t n, int st, int clp)
{
    float e1 = a->e1, e2 = a->e2, e3 = a->e3, g = a->g, k1 = a->k1, k2 = a->k2, kr = a->kr, kr3 = a->kr3;
    float att = a->att * (1.0f / DB_PER_LOG2), sus = a->sus * (1.0f / DB_PER_LOG2), mix = a->mixc, out = a->outc;
    float dm = (a->mix - mix) / (float)n, dout = (a->out - out) / (float)n;
    float cl = a->clipc, dcl = (a->clip - cl) / (float)n, c0, c1, x0, x1;
    uint32_t i, j, m;
    if (clp && !a->clive)             /* (CLIP's history from here) */
        a->c1[0] = a->x1[0] = l[0] * g, a->c1[1] = a->x1[1] = r[0] * g;
    a->clive = (uint32_t)clp;
    c0 = a->c1[0], c1 = a->c1[1], x0 = a->x1[0], x1 = a->x1[1];
    for (i = 0; i < n; i += m) {
        float pk = 0.0f, ta, ts, gt, dg;
        m = n - i < TR_CHUNK ? n - i : TR_CHUNK;
        for (j = i; j < i + m; j++)
            pk = fm_maxf(pk, st ? fm_maxf(fm_fabsf(l[j]), fm_fabsf(r[j])) : fm_fabsf(l[j]));
        e1 += (pk > e1 ? k1 : kr) * (pk - e1) + FXU_DN;
        e2 += (e1 > e2 ? k2 : 1.0f) * (e1 - e2) + FXU_DN;   /* (the fast one, slowly up, at once down) */
        e3 += (e1 > e3 ? 1.0f : kr3) * (e1 - e3) + FXU_DN;  /* (the fast one, at once up, slowly down) */
        ta = fm_maxf(e1 - e2, 0.0f) / (e1 + 1e-6f);
        ts = fm_maxf(e3 - e1, 0.0f) / (e3 + 1e-6f);
        gt = fm_exp2f(att * ta + sus * ts);
        dg = (gt - g) / (float)m;
        for (j = i; j < i + m; j++) {
            float y, w;
            g += dg;
            mix += dm, out += dout, cl += dcl;
            y = w = l[j] * g;
            if (clp) {                /* the clip half a sample late, its dry with it */
                float md = 0.5f * (w + x0);
                x0 = w;
                y = md + cl * (fxu_soft_adaa(c0, w) - md);
                c0 = w;
                w = md;
            }
            l[j] = out * (l[j] + mix * (y - l[j]));
            if (st) {
                y = w = r[j] * g;
                if (clp) {
                    float md = 0.5f * (w + x1);
                    x1 = w;
                    y = md + cl * (fxu_soft_adaa(c1, w) - md);
                    c1 = w;
                }
                r[j] = out * (r[j] + mix * (y - r[j]));
            }
        }
        g = gt;                       /* (the line lands exactly: 1 at rest) */
    }
    a->mixc = a->mix, a->outc = a->out, a->clipc = a->clip;
    a->e1 = fm_flush(e1), a->e2 = fm_flush(e2), a->e3 = fm_flush(e3), a->g = g;
    a->c1[0] = c0, a->c1[1] = c1, a->x1[0] = x0, a->x1[1] = x1;
}

/* RING: the input times a carrier (RING), or times 0.5 + 0.5 carrier (AM: the input kept); FREQ free (0.5 Hz: a
 * tremolo .. 5 kHz: metallic) or KEY x the track's last note, FINE +- a semitone, SWEEP +- 2 octaves a cycle a bar
 * (on the song's place while playing). The carrier a rotating pair (SINE; SQUARE its soft clip), TRI from its phase:
 * the frequency set once a block, no function a sample */
static __attribute__((noinline)) void rm_core(ring_t *a, float *l, float *r, uint32_t n, int st)
{
    float spp, p = clk_at(&a->clk, &a->fpos, n, &spp), hz, kc, ks, c = a->c, s = a->s, ph = a->ph, inc, mix = a->mixc;
    float dm = (a->mix - mix) / (float)n;
    float am = a->mode == RM_AM ? 0.5f : 0.0f, cm = 1.0f - am, nr;
    uint32_t i, shape = a->shape;
    hz = a->key ? 440.0f * fm_exp2f(((float)a->clk.note + (float)a->clk.tr - 69.0f) * (1.0f / 12.0f)) *
                      RM_KEY_X[a->key % RM_KEYS]
                : a->base;
    if (a->sweep > 0.0f)
        hz *= fm_exp2f(a->sweep * fm_sin_turns((p + 0.5f * (float)n / spp) * (1.0f / clk_bar(&a->clk))));
    hz = fm_clampf(hz * a->fine, 0.1f, 0.45f * SR);
    inc = hz / SR;
    ks = fm_sin_turns(inc);
    kc = fm_sin_turns(inc + 0.25f);
    for (i = 0; i < n; i++) {
        float car, c2 = c * kc - s * ks, g;
        mix += dm;
        s = s * kc + c * ks;
        c = c2;
        if (shape == RM_SINE) {
            car = s;
        } else if (shape == RM_TRI) {
            ph += inc;
            ph -= ph >= 1.0f ? 1.0f : 0.0f;
            car = 4.0f * fm_fabsf(ph - 0.5f) - 1.0f;
        } else {
            car = fxu_soft(1.5f * s);
        }
        g = 1.0f + mix * (am + cm * car - 1.0f);   /* (the carrier and MIX folded into one gain) */
        l[i] *= g;
        if (st)
            r[i] *= g;
    }
    nr = fm_rsqrtf(c * c + s * s + 1e-20f);   /* (the pair's rounding drift, a block's) */
    a->c = c * nr, a->s = s * nr, a->ph = ph, a->mixc = a->mix;
}

/* CODEC: the bass always gets through. Each 384-frame packet (8.7 ms) spends less on high bands and those masked
 * in the last packet. A one-bit decision per band, eased over the edge, so a steady sound shimmers. GLITCH loses
 * the entire packet. The same draws and edges on both sides, independent of the block boundaries.
 * Keep the 0.5.11 sound through 60%. Above that, let even the top band break through on some packets,
 * lift the two upper bands when they survive, and spend fewer levels on the remaining detail. */
static __attribute__((noinline)) void codec_core(codec_t *a, float *l, float *r, uint32_t n, int st)
{
    /* Parallel low passes at about 450 Hz, 2 kHz and 6 kHz. Adjacent differences and the bass sum to the input. */
    static const float K[3] = {0.062f, 0.248f, 0.575f};
    uint32_t i, b, ch;
    if (a->mix == 0.0f && a->mixc == 0.0f)
        return;
    for (i = 0; i < n; i++) {
        a->mixc += fm_clampf(a->mix - a->mixc, -1.0f / 64.0f, 1.0f / 64.0f);
        if (a->mixc == 0.0f) {        /* no frozen filter tail or lost packet follows the next fade-in */
            for (b = 0; b < 3u; b++)
                a->lp[0][b] = a->lp[1][b] = a->peak[b] = a->loss[b] = 0.0f;
            a->loss[3] = a->grain[0] = a->grain[1] = 0.0f;
            a->left = 0;
            return;
        }
        if (!a->left) {
            float weak = (a->peak[0] + a->peak[1] + a->peak[2]) * 0.18f;
            float depth = fm_minf(1.5f * a->amount, 1.0f);
            float extra = fm_maxf(0.0f, a->amount - 0.6f) * 2.5f;
            a->quantum = extra * 0.23f * (a->peak[1] + a->peak[2]);
            a->inv = 1.0f / (a->quantum + 1e-12f);
            for (b = 0; b < 3u; b++) {
                float p = 0.4f * (float)(b + 1u) + (a->peak[b] < weak ? 0.25f : 0.0f);
                float keep = b ? -0.20f * extra : 0.0f;   /* subtracted below, at most +1.59 dB */
                a->target[b] = fxu_uni(&a->rng) < fm_minf(a->amount * p, 0.92f) ? depth : keep;
                a->peak[b] = 0.0f;
            }
            a->target[3] = fxu_uni(&a->rng) < a->glitch ? 1.0f : 0.0f;
            a->left = 384u;
        }
        a->left--;
        if (a->left >= 192u)
            for (b = 0; b < 4u; b++)
                a->loss[b] += (a->target[b] - a->loss[b]) * 0.05f;
        else if (a->left == 191u)
            for (b = 0; b < 4u; b++)
                a->loss[b] = a->target[b];
        for (ch = 0; ch <= (uint32_t)st; ch++) {
            float *x = (ch ? r : l) + i, hi = *x, drop = 0.0f;
            for (b = 3u; b--;) {
                float *lp = &a->lp[ch][b], band;
                *lp = fm_flush(*lp + K[b] * (*x - *lp));
                band = hi - *lp;
                hi = *lp;
                a->peak[b] = fm_maxf(a->peak[b], fm_fabsf(band));
                drop += a->loss[b] * band;
            }
            if (a->quantum > 0.0f) {
                /* Leave the bass alone. Keep some of the quietest detail even in the dead zone, and
                 * pass a fresh attack after a very quiet packet without overflowing the conversion. */
                float detail = *x - a->lp[ch][0] - drop, z = detail * a->inv;
                float err = fm_fabsf(z) < 65536.0f ? detail - (float)(int32_t)z * a->quantum : 0.0f;
                a->grain[ch] = fm_flush(a->grain[ch] + 0.32f * (err - a->grain[ch]));
                drop += 0.55f * a->grain[ch];
            } else
                a->grain[ch] = 0.0f;
            *x -= a->mixc * (drop + a->loss[3] * (*x - drop));
        }
    }
    if (!st) {                        /* an earlier slot may widen the track on the next block */
        a->grain[1] = a->grain[0];
        for (b = 0; b < 3u; b++)
            a->lp[1][b] = a->lp[0][b];
    }
}

/* ---- idle (fx.h FXI_IDLE_FRAMES) ------------------------------------------------------------------------------ */
/* 1: every frame of l (and r) is under FXI_SILENT (-90 dBFS: silence, for the idle rule) */
static uint32_t slot_silent(const float *l, const float *r, uint32_t n, const int st)
{
    uint32_t i, any = 0;
    for (i = 0; i < n; i++)
        any |= (fm_fabsf(l[i]) >= FXI_SILENT) | (st ? fm_fabsf(r[i]) >= FXI_SILENT : 0);
    return !any;
}
static float slot_peak(const float *l, const float *r, uint32_t n, const int st)
{
    float p = 0.0f;
    uint32_t i;
    for (i = 0; i < n; i++)
        p = fm_maxf(p, st ? fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])) : fm_fabsf(l[i]));
    return p;
}
/* the hidden state that silence does not show (no output of its own) settled enough to sleep on: what a wake then
 * meets differs from a slot that never slept by an inaudible hair (COMP: under 0.01 dB of reduction left;
 * TRANSIENT: its followers under -60 dB) */
static int slot_settled(const fxi_t *f)
{
    const fxi_state_t *s = ST(f);
    switch (f->type) {
    case FX_COMP:
        return s->comp.k.gs < 0.01f && s->comp.k.gs2 < 0.01f;
    case FX_DUCK:
        return s->duck.stage == 0u && s->duck.e < 1e-4f && s->duck.fol < 1e-4f;
    case FX_TRANSIENT:
        return s->tr.e1 < 1e-3f && s->tr.e2 < 1e-3f && s->tr.e3 < 1e-3f;   /* (-60 dB: the slow release's
                                                                                * last steps only move the first 8
                                                                                * frames of the next onset) */
    default:
        return 1;
    }
}
/* falling asleep: that state where a long silence would have taken it (so a wake after any silence meets the same) */
static void slot_settle(fxi_t *f)
{
    fxi_state_t *s = ST(f);
    if (f->type == FX_COMP)
        fxk_comp_reset(&s->comp.k);
    else if (f->type == FX_DUCK)
        s->duck.e = s->duck.fol = 0.0f;
    else if (f->type == FX_TRANSIENT)
        s->tr.e1 = s->tr.e2 = s->tr.e3 = 0.0f, s->tr.g = 1.0f;
}
/* the noise floors' gain after qin frames of silent input: held, then a straight fade to 0 */
static float slot_noise_gain(uint32_t qin)
{
    if (qin <= FXI_NZ_HOLD)
        return 1.0f;
    if (qin >= FXI_NZ_HOLD + FXI_NZ_FADE)
        return 0.0f;
    return 1.0f - (float)(qin - FXI_NZ_HOLD) * (1.0f / (float)FXI_NZ_FADE);
}

/* a call's start (out of line: the per-type switch keeps its shape): 1 when there is nothing to run (NONE with nothing
 * to fade, or asleep with silence in: the signal stays as it is, free); else the slot is awake, *in0 says the input
 * is silent, *ng the noise floors' gain */
static __attribute__((noinline)) int slot_enter(fxi_t *f, const float *l, const float *r, uint32_t n, int st,
                                                uint32_t *in0, float *ng)
{
    if (f->type == FX_NONE && !f->rsv && f->dcl[0] == 0.0f && f->dcl[1] == 0.0f) {
        f->ran = 0;
        f->nhit = 0;
        f->key = 0;
        f->last[0] = l[n - 1u];
        f->last[1] = st ? r[n - 1u] : l[n - 1u];
        return 1;
    }
    *in0 = slot_silent(l, r, n, st);
    if (*in0 && f->sleep && !(f->type == FX_DUCK && (f->nhit || f->key))) {
        f->ran = 0;
        f->nhit = 0;
        f->key = 0;
        f->rsv = 0;                   /* (a type change asleep: no step to fade, the old type's end was silent) */
        f->sleep = 1;                 /* (it met silence: its wake starts at its values, its filters at rest) */
        f->last[0] = f->last[1] = 0.0f;
        return 1;
    }
    if (f->sleep == 1u) {             /* waking from silence: the values reached while asleep, at once (a long
                                       * silence would have ramped there; nothing sounded to step) */
        recompute(f, 2);
        f->dirty = 0;
    }
    f->sleep = 0;                     /* (awake: input, or a DUCK's key) */
    f->ran = 1;
    f->qin = *in0 ? (f->qin < 0x7FFFFFFFu - n ? f->qin + n : f->qin) : 0u;
    *ng = slot_noise_gain(f->qin);
    return 0;
}
/* a call's end: silent in, (nearly) silent out, settled, for FXI_IDLE_FRAMES: asleep from the next call */
static __attribute__((noinline)) void slot_leave(fxi_t *f, const float *l, const float *r, uint32_t n, int st,
                                                 uint32_t in0)
{
    if (in0 && f->dcl[0] == 0.0f && f->dcl[1] == 0.0f && slot_peak(l, r, n, st) < FXI_SILENT && slot_settled(f)) {
        f->quiet = f->quiet < 0x7FFFFFFFu - n ? f->quiet + n : f->quiet;
        if (f->quiet >= FXI_IDLE_FRAMES) {
            slot_settle(f);
            f->sleep = 1;
        }
    } else {
        f->quiet = 0;
    }
}

/* one process for 1 or 2 channels */
FXI_INL void slot_run(fxi_t *f, float *l, float *r, uint32_t n, const int st)
{
    fxi_state_t *s = ST(f);
    uint32_t i, in0 = 0;
    float ng = 1.0f;
    if (!n || slot_enter(f, l, r, n, st, &in0, &ng))
        return;
    if (f->dirty) {
        recompute(f, 0);
        f->dirty = 0;
    }
    switch (f->type) {
    case FX_SAT:
        if (st)
            p_sat(&s->sat, l, r, n);
        else
            p_sat1(&s->sat, l, n);
        break;
    case FX_CLIP:
        clip_core(&s->clip, l, r, n, st);
        break;
    case FX_COMP:
        if (st)
            fxk_comp_run(&s->comp.k, l, r, n);
        else
            fxk_comp_run1(&s->comp.k, l, n);
        break;
    case FX_CHORUS:
        if (f->mem)
            cho_core(&s->cho, f->mem, l, r, n, st);
        break;
    case FX_EQ3:
        if (st)
            fxk_eq_run(&s->eq.k, l, r, n);
        else
            fxk_eq_run1(&s->eq.k, l, n);
        break;
    case FX_DJFILTER:
        dj_core(&s->dj, l, r, n, st);
        break;
    case FX_CRUSH:
        crush_core(&s->cr, l, r, n, st);
        break;
    case FX_TAPE:
        if (f->mem)
            tape_core(&s->tape, f->mem, l, r, n, st, ng);
        break;
    case FX_VINYL:
        vinyl_core(&s->vin, l, r, n, st, ng);
        break;
    case FX_DUCK:
        duck_core(&s->duck, f->hit, f->nhit, f->key, l, r, n, st);
        break;
    case FX_PHASER:
        if (s->ph.mix > 0.0f || s->ph.mixc > 0.0f)
            ph_core(&s->ph, l, r, n, st);
        if (!(s->ph.off > 0.0f && s->ph.mix > 0.0f) && s->ph.hold && --s->ph.hold == 0u)
            s->ph.wide = 0u;          /* (a second on: the sides have met again) */
        break;
    case FX_GATE:
        if (s->gt.depth > 0.0f || s->gt.g[0] != 1.0f || s->gt.g[1] != 1.0f)
            gt_core(&s->gt, l, r, n, st);
        break;
    case FX_FUZZ:
        fz_run(&s->fz, l, r, n, st);
        break;
    case FX_SAMPLER:
        vs_core(&s->vs, l, r, n, st, s->vs.drive > 0.0f || s->vs.drc > 0.0f, ng);
        break;
    case FX_TRANSIENT:
        if ((s->tr.mix > 0.0f || s->tr.mixc > 0.0f) &&
            (s->tr.att != 0.0f || s->tr.sus != 0.0f || s->tr.clip > 0.0f || s->tr.clipc > 0.0f || s->tr.g != 1.0f)) {
            tr_core(&s->tr, l, r, n, st, s->tr.clip > 0.0f || s->tr.clipc > 0.0f);
        } else if (s->tr.out != 1.0f || s->tr.outc != 1.0f) {   /* (OUT alone: the gain, ramped) */
            float o = s->tr.outc, d = (s->tr.out - o) / (float)n;
            for (i = 0; i < n; i++) {
                o += d;
                l[i] *= o;
                if (st)
                    r[i] *= o;
            }
            s->tr.outc = s->tr.out;
        }
        break;
    case FX_RING:
        if (s->rm.mix > 0.0f || s->rm.mixc > 0.0f)
            rm_core(&s->rm, l, r, n, st);
        break;
    case FX_CODEC:
        codec_core(&s->cx, l, r, n, st);
        break;
    default:
        break;
    }
    f->nhit = 0;
    f->key = 0;
    if (f->rsv) {                     /* just switched: the step from the old type's last frame fades out */
        f->dcl[0] = f->last[0] - l[0];
        f->dcl[1] = st ? f->last[1] - r[0] : 0.0f;
        f->rsv = 0;
    }
    for (i = 0; i < n && (f->dcl[0] != 0.0f || f->dcl[1] != 0.0f); i++) {
        l[i] += f->dcl[0];
        f->dcl[0] *= 0.985f;          /* ~1.5 ms; done once under -120 dB */
        if (st) {
            r[i] += f->dcl[1];
            f->dcl[1] *= 0.985f;
        }
        if (fm_fabsf(f->dcl[0]) < 1e-6f && fm_fabsf(f->dcl[1]) < 1e-6f)
            f->dcl[0] = f->dcl[1] = 0.0f;
    }
    f->last[0] = l[n - 1u];
    f->last[1] = st ? r[n - 1u] : l[n - 1u];
    slot_leave(f, l, r, n, st, in0);
}

void fxi_process(fxi_t *f, float *l, float *r, uint32_t n) { slot_run(f, l, r, n, 1); }
void fxi_process_mono(fxi_t *f, float *x, uint32_t n) { slot_run(f, x, x, n, 0); }
int fxi_widens(const fxi_t *f)
{
    const fxi_state_t *s = ST(f);
    return f->type == FX_CHORUS || (f->type == FX_PHASER && s->ph.wide) ||
           (f->type == FX_GATE && s->gt.mode == GT_PAN && (s->gt.depth > 0.0f || s->gt.g[0] != s->gt.g[1]));
}

/* the cost estimates (per mille of one device core a block; docs/DESIGN.md § CPU budget) */
static const uint8_t COST_PM[2][FX_INSERT_COUNT] = CT_FXI_COST_PM;   /* mono, stereo: NONE SAT CLIP COMP CHORUS EQ3
                                                                      * DJ CRUSH TAPE VINYL DUCK PHASER GATE FUZZ
                                                                      * SAMPLER TRANSIENT RING CODEC (voice/cost_tables.h:
                                                                      * the on-device bench, tools/calibrate.py) */
static const uint8_t DRIVE_PM[2][2] = CT_FXI_DRIVE_PM;   /* SAT and CLIP at high gain, mono / stereo */
static const uint8_t EQ_BAND_PM[2] = CT_FXI_EQ_BAND_PM;   /* EQ3 a band on, mono / stereo */
uint32_t fx_cost_est(uint32_t type) { return type < FX_INSERT_COUNT ? COST_PM[0][type] : 0u; }
uint32_t fx_cost_est2(uint32_t type, int stereo) { return type < FX_INSERT_COUNT ? COST_PM[stereo ? 1 : 0][type] : 0u; }
uint32_t fxi_cost_pm(const fxi_t *f, int stereo)
{
    const fxi_state_t *s = ST(f);
    if (!f->ran)                      /* (asleep, or NONE: the last call did nothing) */
        return 0u;
    if (f->type == FX_PHASER && !(s->ph.mix == 0.0f && s->ph.mixc == 0.0f))   /* the table's: 12 stages; the
                                                                                 * rest a third (0.2.0's bench: 6
                                                                                 * stages 0.62 x 12's) */
        return COST_PM[stereo ? 1 : 0][FX_PHASER] * (s->ph.ns + 6u) / 18u;
    if (f->type == FX_EQ3)            /* about 4 a band on, either path */
        return (uint32_t)(s->eq.k.on[0] + s->eq.k.on[1] + s->eq.k.on[2]) * EQ_BAND_PM[stereo ? 1 : 0];
    if ((f->type == FX_DJFILTER && s->dj.vt == 0.0f && s->dj.v == 0.0f) ||
        (f->type == FX_SAT && s->sat.mix.t == 0.0f && s->sat.mix.c == 0.0f) ||
        (f->type == FX_PHASER && s->ph.mix == 0.0f && s->ph.mixc == 0.0f) ||
        (f->type == FX_GATE && s->gt.depth == 0.0f && s->gt.g[0] == 1.0f && s->gt.g[1] == 1.0f) ||
        (f->type == FX_FUZZ && s->fz.mix.t == 0.0f && s->fz.mix.c == 0.0f) ||
        (f->type == FX_SAMPLER && s->vs.mix == 0.0f && s->vs.mixc == 0.0f) ||
        (f->type == FX_TRANSIENT && ((s->tr.mix == 0.0f && s->tr.mixc == 0.0f) ||
                                     (s->tr.att == 0.0f && s->tr.sus == 0.0f && s->tr.clip == 0.0f && s->tr.g == 1.0f))) ||
        (f->type == FX_RING && s->rm.mix == 0.0f && s->rm.mixc == 0.0f) ||
        (f->type == FX_CODEC && s->cx.mix == 0.0f && s->cx.mixc == 0.0f))
        return 0u;                    /* at their neutral settings: free */
    /* More drive adds anti-aliasing crossings. Interpolate between the measured endpoints,
     * including CLIP's ceiling. TUBE and TONE leave the cheap steady SAT path. */
    if (f->type == FX_SAT || (f->type == FX_CLIP && s->clip.mode == CLIP_SMOOTH)) {
        int sat = f->type == FX_SAT;
        uint32_t lo = COST_PM[stereo ? 1 : 0][f->type], hi = DRIVE_PM[stereo ? 1 : 0][sat ? 0 : 1];
        const param_def_t *d = sat ? &T_SAT[1 + SAT_DRIVE] : &T_CLIP[1 + CLIP_DRIVE];
        float drive = sat ? f->p[SAT_DRIVE] : f->p[CLIP_DRIVE] - f->p[CLIP_CEIL];
        if (drive >= d->max || (sat && (s->sat.mode == SAT_TUBE || s->sat.tone.t != 0.0f)))
            return hi;
        if (drive > d->def)
            return lo + (uint32_t)((drive - d->def) * (float)(hi - lo) / (float)(d->max - d->def) + 0.5f);
        return lo;
    }
    return COST_PM[stereo ? 1 : 0][f->type < FX_INSERT_COUNT ? f->type : 0u];
}
