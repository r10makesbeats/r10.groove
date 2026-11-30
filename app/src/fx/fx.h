/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The FX (docs/DESIGN.md § FX, § Punch-in and step FX): the catalogue (ids stored in projects: append only) and one
 * small contract for every placement. Pure DSP: float only, no platform calls, no allocation; every process call is
 * bounded work on a block (any n; the render's 256). Signals are floats about +-1 full scale, stereo, in place.
 *
 * The contract (the same shape for each kind):
 *   X_init(x, mem, bytes)     once at boot (or a reset): the state, and the big buffer it needs, if any, from the
 *                             pool (mem may be NULL: an FX that needs memory then passes its input through)
 *   X_set(x, i, v)            parameter i (the FX's own index, below) to the raw value v (a float: an LFO's value
 *                             between raw steps is fine); cheap, call it on every control tick or block for the
 *                             live value (base / lock + LFO); the FX ramps its own targets inside the next block
 *   X_process(x, l, r, n ...) n stereo frames in place
 *   X_reset(x)                silence the state (clear the lines) and keep the parameters and the memory
 *
 * Placements:
 *   INSERT   fxi_t: one slot, any insert type (SAT .. DUCK); 2 per track (parameter ids 64-71 and 72-79, the slot's
 *            TYPE in the first: fxi_control reads them), 2 free on the master (fxm_t holds them).
 *   SEND     fxd_t DELAY and fxr_t REVERB: one each, on the send buses, 100 % wet (the bus in, the return out).
 *   MASTER   fxm_t: its 2 insert slots, then a fixed EQ3, glue COMP and LIMITER (always last).
 *   PUNCH-IN fxp_t: 16 momentary FX on one shared capture buffer, engage / release, two depths each.
 *
 * Memory (the pool on the device; docs/DESIGN.md § RAM and flash has the table):
 *   FXI_MEM_BYTES     512 B an insert slot (CHORUS's and TAPE's short lines; the other types use none)
 *   FXD_MEM_BYTES  40,956 B the DELAY (one 12-bit line at half rate, 27,304 samples: 1.24 s; stereo taps)
 *   FXR_MEM_BYTES  14,868 B the REVERB (8-line FDN, 16-bit at a third of the rate, 100 ms pre-delay)
 *   FXP_MEM_BYTES  24,576 B the punch-in capture (8,192 frames of 12-bit stereo, rate chosen per engage)
 *   the states themselves: sizeof(fxi_t) etc. (a few hundred bytes each, the limiter's 32-frame lookahead in fxm_t)
 *
 * Integration (the render, docs/DESIGN.md § Render step 4), per block:
 *   at boot   fx_register_params();   (both insert groups, every FX id: params_register(PG_INS1 / PG_INS2, ...))
 *             fxi_init(&trk_ins[t][s], mem_ts, FXI_MEM_BYTES); fxd_init(&dly, dly_mem, FXD_MEM_BYTES);
 *             fxr_init(&rev, rev_mem, FXR_MEM_BYTES); fxm_init(&mst, mem_m0, mem_m1, FXI_MEM_BYTES);
 *             fxp_init(&pin, cap_mem, FXP_MEM_BYTES);
 *   a track   (its mono buffer x after its voices, before the pan)
 *             fxi_control(&ins[0], getf, ctx, PID_INS1); fxi_control(&ins[1], getf, ctx, PID_INS2);
 *             (DUCK: fxi_duck_hit(&ins[s], frame) for each note of its key source this block, or
 *             fxi_duck_key(&ins[s], key_buf) with the source's audio; the source is fxi_duck_source(&ins[s]))
 *             fxi_process_mono(&ins[0], x, n); fxi_process_mono(&ins[1], x, n);
 *             (a slot that widens, fxi_widens: CHORUS: copy x to a right buffer and run it, and the slots after it,
 *             with fxi_process(&ins[s], x, r, n); the pan then balances the pair)
 *             then the track's volume / pan, the sends into the bus buffers, the rest into the master buffer
 *   the meter fxi_cost_pm, fxd_cost_pm, fxr_cost_pm, fxm_cost_pm, fxp_cost_pm: per mille of a core, a block
 *   the sends fxd_set / fxr_set when a value moved; fxd_process(&dly, al, ar, n, spstep); fxr_process(&rev, bl, br,
 *             n); add both returns into the master buffer (spstep: transport_t.samples_per_step)
 *   punch-in  fxp_process(&pin, l, r, n, spstep) on the target (the master buffer, or a chosen track's after its
 *             inserts); fxp_engage / fxp_release from the main loop's key events (single writer: the render
 *             reads them at the next block)
 *   master    fxm_set for its own values; fxi_control / fxi_set on mst.ins[0..1]; fxm_process(&mst, l, r, n); then
 *             the MASTER pot and the 24-bit conversion
 *
 * Symbol prefixes fxi_ fxd_ fxr_ fxm_ fxp_: the unit tests' fixture owns fx_reset, fx_run and friends. */
#pragma once
#include <stdint.h>
#include "../seq/params.h"

typedef enum {                       /* insert slots: 2 per track, 2 free on the master */
    FX_NONE,
    FX_SAT,
    FX_CLIP,
    FX_COMP,
    FX_CHORUS,
    FX_EQ3,
    FX_DJFILTER,
    FX_CRUSH,
    FX_TAPE,
    FX_VINYL,
    FX_DUCK,
    FX_INSERT_COUNT
} fx_insert_t;

#define FX_INSERT_NAMES {"NONE", "SAT", "CLIP", "COMP", "CHORUS", "EQ3", "DJ FILTER", "CRUSH", "TAPE", "VINYL", "DUCK"}

typedef enum { FX_SEND_DELAY, FX_SEND_REVERB, FX_SEND_COUNT } fx_send_t;   /* the two send buses */

/* ---- insert parameters: each FX's own index i (its parameter id is the slot's first id + 1 + i) ---------------- */
#define FXI_NPARAMS 7u                /* a slot's 8 ids: TYPE, then 7 */
enum { SAT_DRIVE, SAT_TONE, SAT_BIAS, SAT_MODE, SAT_MIX, SAT_LEVEL, SAT_N };
enum { CLIP_DRIVE, CLIP_CEIL, CLIP_KNEE, CLIP_MODE, CLIP_MIX, CLIP_N };
enum { COMP_THRESH, COMP_RATIO, COMP_ATTACK, COMP_RELEASE, COMP_MAKEUP, COMP_MIX, COMP_MODE, COMP_N };
enum { CHO_RATE, CHO_DEPTH, CHO_WIDTH, CHO_VOICES, CHO_FDBK, CHO_MIX, CHO_N };
enum { EQ_LOW, EQ_LFREQ, EQ_MID, EQ_MFREQ, EQ_MQ, EQ_HIGH, EQ_HFREQ, EQ_N };
enum { DJ_FILTER, DJ_RESO, DJ_N };
enum { CR_BITS, CR_RATE, CR_MIX, CR_N };
enum { TAPE_WOW, TAPE_FLUTTER, TAPE_SAT, TAPE_HISS, TAPE_AGE, TAPE_MIX, TAPE_N };
enum { VIN_CRACKLE, VIN_POPS, VIN_WEAR, VIN_RUMBLE, VIN_HISS, VIN_N };
enum { DUCK_SOURCE, DUCK_DEPTH, DUCK_ATTACK, DUCK_HOLD, DUCK_RELEASE, DUCK_CURVE, DUCK_MODE, DUCK_N };
enum { SAT_TAPE, SAT_TUBE };          /* SAT MODE */
enum { CLIP_SMOOTH, CLIP_GRIT };      /* CLIP MODE: antiderivative anti-aliasing, or the raw clip (aliasing grit) */
enum { COMP_PEAK, COMP_RMS, COMP_PUNCH };   /* COMP MODE (PUNCH: peak with a dual release) */
enum { DUCK_TRIG, DUCK_FOLLOW };      /* DUCK MODE: a hit envelope per key note, or the key's level */
/* DUCK SOURCE (wired at integration): 0 OFF, 1..8 track 1..8, 9..19 kit slot 1's sounds 1..11, 20..30 slot 2's */
#define DUCK_SOURCES 31

extern const param_def_t *const FXI_PARAMS[FX_INSERT_COUNT];   /* each type's table: TYPE first, then its own */
extern const uint8_t FXI_COUNT[FX_INSERT_COUNT];               /* entries in each table (TYPE included) */
void fx_register_params(void);        /* every insert table into PG_INS1 and PG_INS2 (boot, from core) */

#define FXI_MEM_BYTES 512u
#define FXI_STATE_WORDS 72u

typedef struct {
    uint8_t type, dirty, nhit, rsv;
    float p[FXI_NPARAMS];             /* the raw values, as set */
    float dcl[2], last[2];            /* a type change: the output's step, faded out over ~1.5 ms (no click) */
    int16_t *mem;                     /* FXI_MEM_BYTES or NULL */
    const float *key;                 /* DUCK FOLLOW: the key's audio for the next process call */
    uint16_t hit[4];                  /* DUCK TRIG: the frames of the next call's key notes */
    uint32_t st[FXI_STATE_WORDS];     /* the type's state (fx_insert.c) */
} fxi_t;

void fxi_init(fxi_t *f, void *mem, uint32_t bytes);
void fxi_type(fxi_t *f, uint32_t type);   /* a new type: its defaults, a fresh state, a declicked switch */
void fxi_set(fxi_t *f, uint32_t i, float v);
/* the live values from a getter (the engines' getf): first = PID_INS1 or PID_INS2 (its TYPE, then 7 values) */
void fxi_control(fxi_t *f, float (*getf)(const void *ctx, uint32_t pid), const void *ctx, uint32_t first);
void fxi_process(fxi_t *f, float *l, float *r, uint32_t n);
/* the mono path (the default on a track: inserts run before the pan, on the track's mono buffer); about half the
 * stereo path's cost. A type that widens (fxi_widens: CHORUS) choruses its left side only here: for its width,
 * copy the buffer to a right one at that slot and run it, and every slot after it, through fxi_process */
void fxi_process_mono(fxi_t *f, float *x, uint32_t n);
int fxi_widens(const fxi_t *f);
void fxi_reset(fxi_t *f);
/* the CPU meter (docs/DESIGN.md § CPU budget): costs in per mille of one device core a 256-frame block, by the bench's
 * calibration at the defaults (like VPOOL_COST_PM). fx_cost_est: an insert type's on the mono path; fxi_cost_pm: a
 * slot's now (0 at a neutral setting: DJ FILTER centred, SAT MIX 0, EQ3 flat; EQ3 by its bands; stereo: the stereo
 * path's). fxd_ / fxr_ / fxm_ / fxp_cost_pm: the sends', the master's, the punch-ins' sounding now */
uint32_t fx_cost_est(uint32_t type);
uint32_t fxi_cost_pm(const fxi_t *f, int stereo);
void fxi_duck_hit(fxi_t *f, uint32_t at);          /* DUCK TRIG: a key note at frame at of the next call */
void fxi_duck_key(fxi_t *f, const float *key);     /* DUCK FOLLOW: n frames of the key (mono) for the next call */
uint32_t fxi_duck_source(const fxi_t *f);          /* DUCK_SOURCE's value (0: OFF) */

/* ---- DELAY send ----------------------------------------------------------------------------------------------- */
enum { DLY_TIME, DLY_MS, DLY_FDBK, DLY_HP, DLY_LP, DLY_MODE, DLY_MOD, DLY_LOFI, DLY_N };
enum { DLY_FREE, DLY_1_32, DLY_1_16T, DLY_1_16, DLY_1_16D, DLY_1_8T, DLY_1_8, DLY_1_8D, DLY_1_4T, DLY_1_4, DLY_1_4D,
       DLY_1_2, DLY_1_2D, DLY_1_1, DLY_TIMES };    /* TIME: free ms, or a division (a longer one than fits halves) */
enum { DLY_MONO, DLY_PING, DLY_WIDE };   /* MODE: one tap both sides; left at T, right at 2T (a 2T loop: T is
                                            * half the line); WIDE: the right tap at 3/4 T */
extern const param_def_t FXD_PARAMS[DLY_N];
#define FXD_SAMPLES 27304u            /* one line at GROOVE_SR / 2, 12 bits a sample (two in 3 bytes): 1.24 s */
#define FXD_MEM_BYTES (FXD_SAMPLES / 2u * 3u)
#define FXD_STATE_WORDS 48u
typedef struct {
    uint8_t *buf;
    uint32_t len, w, ph, dirty;
    float p[DLY_N];
    uint32_t st[FXD_STATE_WORDS];
} fxd_t;
void fxd_init(fxd_t *d, void *mem, uint32_t bytes);
void fxd_set(fxd_t *d, uint32_t i, float v);
void fxd_process(fxd_t *d, float *l, float *r, uint32_t n, float spstep);   /* the bus in, the wet out */
void fxd_reset(fxd_t *d);
float fxd_time(const fxd_t *d, float spstep);   /* the delay the settings give, in frames (after halving) */
uint32_t fxd_cost_pm(const fxd_t *d);

/* ---- REVERB send ---------------------------------------------------------------------------------------------- */
enum { REV_SIZE, REV_DECAY, REV_PRE, REV_DAMP, REV_WIDTH, REV_TYPE, REV_LOCUT, REV_N };
enum { REV_ROOM, REV_PLATE, REV_HALL };
extern const param_def_t FXR_PARAMS[REV_N];
#define FXR_LINES 8u
#define FXR_MEM_BYTES 14868u
#define FXR_STATE_WORDS 96u
typedef struct {
    int16_t *buf;
    uint32_t ok, ph, dirty;
    float p[REV_N];
    uint32_t st[FXR_STATE_WORDS];
} fxr_t;
void fxr_init(fxr_t *v, void *mem, uint32_t bytes);
void fxr_set(fxr_t *v, uint32_t i, float val);
void fxr_process(fxr_t *v, float *l, float *r, uint32_t n);   /* the bus in, the wet out */
void fxr_reset(fxr_t *v);
uint32_t fxr_cost_pm(const fxr_t *v);

/* ---- MASTER: 2 insert slots, then EQ3, glue COMP, LIMITER ------------------------------------------------------ */
enum { MST_LOW, MST_MID, MST_MFREQ, MST_HIGH, MST_THRESH, MST_RATIO, MST_ATTACK, MST_RELEASE, MST_MAKEUP, MST_CMIX,
       MST_CEIL, MST_LREL, MST_N };
extern const param_def_t FXM_PARAMS[MST_N];
#define FXM_LOOK 32u                  /* the limiter's lookahead (0.73 ms): its latency, and the frames it holds */
#define FXM_STATE_WORDS 64u
typedef struct {
    fxi_t ins[2];
    uint32_t dirty;
    float p[MST_N];
    uint32_t st[FXM_STATE_WORDS];
    float lbuf[2][FXM_LOOK];          /* the limiter's delayed audio */
    float dqv[64];                    /* its gains: the sliding minimum (a monotonic queue: values, frame stamps; */
    uint32_t dqt[64];                 /* a power of two above FXM_LOOK + 1, the index masked) */
    float lbox[FXM_LOOK];             /* .. and the averaging window */
    uint32_t li, dqh, dqn, lt;
    uint32_t rest;                    /* a silent block left the chain as it was: the next silent one is skipped */
    uint32_t ran;                     /* the last block ran (0: skipped at rest; fxm_cost_pm is then 0) */
} fxm_t;
void fxm_init(fxm_t *m, void *mem0, void *mem1, uint32_t bytes);   /* the two insert slots' memory */
void fxm_set(fxm_t *m, uint32_t i, float v);
void fxm_process(fxm_t *m, float *l, float *r, uint32_t n);
void fxm_reset(fxm_t *m);
float fxm_gr_db(const fxm_t *m);      /* the glue COMP's gain reduction now (dB, >= 0): a meter */
uint32_t fxm_cost_pm(const fxm_t *m);   /* its fixed chain and its two slots (stereo) */

/* ---- PUNCH-IN / step FX --------------------------------------------------------------------------------------- */
typedef enum {                        /* stored in step-FX lanes: append only */
    FXP_STUTTER,                      /* a: 1/4 1/8 1/16 1/32, b: repeats fade */
    FXP_TAPESTOP,                     /* a: time 1/8 .. 1 bar, b: curve */
    FXP_SWEEPLP,                      /* a: sweep time, b: how low */
    FXP_SWEEPHP,                      /* a: sweep time, b: how high */
    FXP_CRUSH,                        /* a: bits, b: rate */
    FXP_BRAKE,                        /* a: time 1/16 .. 1/2, b: darkening */
    FXP_CHOP,                         /* a: 1/8 1/16 1/32, b: duty */
    FXP_PITCHDROP,                    /* a: glide time, b: drop 1 .. 24 semitones */
    FXP_FREEZE,                       /* a: 1/8 3/16 1/4, b: hold (repeats' level) */
    FXP_REVERSE,                      /* a: 1/4 1/8 1/16, b: wet */
    FXP_RADIO,                        /* a: band, b: drive */
    FXP_PUMP,                         /* a: 1/4 1/8, b: depth */
    FXP_OCTDOWN,                      /* a: level, b: tone */
    FXP_WOBBLE,                       /* a: 1/2 .. 1/16, b: depth */
    FXP_HALFTIME,                     /* a: 1/4 1/8 1/16, b: wet */
    FXP_ROLL,                         /* a: start 1/4 1/8, b: build speed */
    FXP_COUNT
} fxp_id_t;
#define FXP_NAMES {"STUTTR", "TAPSTP", "SWP LP", "SWP HP", "CRUSH", "BRAKE", "CHOP", "PDROP", "FREEZE", "REVRSE", \
                   "RADIO", "PUMP", "OCT DN", "WOBBLE", "HALF T", "ROLL"}
extern const float FXP_DEF_A[FXP_COUNT], FXP_DEF_B[FXP_COUNT];   /* good first depths (0..1) */
#define FXP_CAP_FRAMES 8192u
#define FXP_MEM_BYTES (FXP_CAP_FRAMES * 3u)
#define FXP_STATE_WORDS 160u
typedef struct {
    uint8_t *cap;
    uint32_t capn;
    volatile uint32_t req_on, req_off;   /* the main loop's engage / release bits (the render applies them) */
    float ra[FXP_COUNT], rb[FXP_COUNT];  /* the depths, as last set */
    uint32_t st[FXP_STATE_WORDS];
} fxp_t;
void fxp_init(fxp_t *p, void *mem, uint32_t bytes);
void fxp_engage(fxp_t *p, uint32_t id, float a, float b);   /* main loop: start (a, b: 0..1) */
void fxp_depth(fxp_t *p, uint32_t id, float a, float b);    /* main loop or render: new depths while it plays */
void fxp_release(fxp_t *p, uint32_t id);
void fxp_process(fxp_t *p, float *l, float *r, uint32_t n, float spstep);
void fxp_reset(fxp_t *p);
uint32_t fxp_sounding(const fxp_t *p);   /* a bit per FX still sounding (fading out included) */
uint32_t fxp_cost_pm(const fxp_t *p);
