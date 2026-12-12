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
 *   INSERT   fxi_t: one slot, any insert type (SAT .. CODEC); 2 per track (parameter ids 64-71 and 72-79, the slot's
 *            TYPE in the first: fxi_control reads them), 2 free on the master (fxm_t holds them).
 *   SEND     fxd_t DELAY and fxr_t REVERB: one each, on the send buses, 100 % wet (the bus in, the return out).
 *   MASTER   fxm_t: its 2 insert slots, then a fixed EQ3, glue COMP and LIMITER (always last).
 *   PUNCH-IN fxp_t: 32 momentary FX (two pages of 16) on one shared capture buffer, engage / release, up to 4
 *            values each (fxp_sends: the three that play through the send buses)
 *
 * Memory (the pool on the device; docs/DESIGN.md § RAM and flash has the table):
 *   FXI_MEM_BYTES     512 B an insert slot (CHORUS's and TAPE's short lines; the other types use none: their state
 *                     fits fxi_t.st)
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
 *             (a slot that widens, fxi_widens: CHORUS, PHASER's STEREO, GATE's PAN: copy x to a right buffer and run
 *             it, and the slots after it, with fxi_process(&ins[s], x, r, n); the pan then balances the pair)
 *             (GATE, PHASER, RING: fxi_clock(&ins[s], ...) first, the transport's place and the track's last note)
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
    FX_PHASER,                        /* (2026-11-30: the six below) */
    FX_GATE,                          /* GATE / TREMOLO / AUTOPAN, on the transport's grid */
    FX_FUZZ,                          /* FUZZ / RECTIFY / FOLD */
    FX_SAMPLER,                       /* the vintage sampler's colour */
    FX_TRANSIENT,
    FX_RING,                          /* RING MOD / AM */
    FX_CODEC,                         /* lossy bands and packet dropouts */
    FX_INSERT_COUNT
} fx_insert_t;

#define FX_INSERT_NAMES {"NONE", "SAT", "CLIP", "COMP", "CHORUS", "EQ3", "DJ FILTER", "CRUSH", "TAPE", "VINYL", "DUCK", \
                         "PHASER", "GATE/TREM", "FUZZ/FOLD", "SAMPLER", "TRANSIENT", "RING MOD", "CODEC"}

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
enum { PH_RATE, PH_DEPTH, PH_CENTER, PH_FDBK, PH_STAGES, PH_STEREO, PH_MIX, PH_N };
enum { GT_MODE, GT_RATE, GT_PATTERN, GT_SHAPE, GT_DEPTH, GT_SWING, GT_SMOOTH, GT_N };
enum { FZ_MODE, FZ_DRIVE, FZ_SHAPE, FZ_TONE, FZ_GATE, FZ_MIX, FZ_LEVEL, FZ_N };
enum { VS_BITS, VS_RATE, VS_SPEED, VS_DRIVE, VS_NOISE, VS_MIX, VS_N };
enum { TR_ATTACK, TR_SUSTAIN, TR_SPEED, TR_CLIP, TR_MIX, TR_OUT, TR_N };
enum { RM_FREQ, RM_FINE, RM_KEY, RM_MODE, RM_SHAPE, RM_SWEEP, RM_MIX, RM_N };
enum { CX_AMOUNT, CX_GLITCH, CX_MIX, CX_N };
enum { SAT_TAPE, SAT_TUBE };          /* SAT MODE */
enum { CLIP_SMOOTH, CLIP_GRIT };      /* CLIP MODE: antiderivative anti-aliasing, or the raw clip (aliasing grit) */
enum { COMP_PEAK, COMP_RMS, COMP_PUNCH };   /* COMP MODE (PUNCH: peak with a dual release) */
enum { DUCK_TRIG, DUCK_FOLLOW };      /* DUCK MODE: a hit envelope per key note, or the key's level */
/* PHASER RATE (PF_RATE): raw -PH_SYNCS..-1 a tempo division (4 BAR .. 1/32, slow to fast), 0..100 free Hz */
#define PH_SYNCS 9
enum { PH_4, PH_6, PH_8, PH_12 };     /* PHASER STAGES */
enum { GT_GATE, GT_TREM, GT_PAN };    /* GATE MODE: the step pattern; a tremolo; an autopan (it widens) */
#define GT_RATES 9                    /* GATE RATE: 1 BAR .. 1/32 */
#define GT_PATTERNS 16                /* GATE PATTRN (GATE mode): 16-step patterns, the last RANDOM */
#define GT_SWING_TRACK 49             /* GATE SWING at its minimum: the track's (the project's on the master) */
enum { FZ_FUZZ, FZ_RECT, FZ_FOLD };   /* FUZZ MODE */
#define VS_RATES 7                    /* SAMPLER RATE: 39 .. 8 kHz */
enum { RM_RING, RM_AM };              /* RING MODE */
enum { RM_SINE, RM_TRI, RM_SQUARE };  /* RING SHAPE */
#define RM_KEYS 7                     /* RING KEY: FREE, then ratios to the track's last note */
/* DUCK SOURCE (wired at integration): 0 OFF, 1..12 track 1..12, 13..23 kit slot 1's sounds 1..11, 24..34 slot 2's
 * (a SIZE 22 kit in slot 1: its sounds 12-22 are slot 2's). Before PROJECT_VERSION 10 (8 tracks): 9..30 the kit
 * sounds (store/projfile.c moves them up 4) */
#define DUCK_SOURCES 35
#define DUCK_SRC_KIT 13               /* kit slot 1's first sound (the default: the kick) */
#define DUCK_SRC_KIT_V9 9             /* .. before version 10 */

extern const param_def_t *const FXI_PARAMS[FX_INSERT_COUNT];   /* each type's table: TYPE first, then its own */
extern const uint8_t FXI_COUNT[FX_INSERT_COUNT];               /* entries in each table (TYPE included) */
void fx_register_params(void);        /* every insert table into PG_INS1 and PG_INS2 (boot, from core) */

#define FXI_MEM_BYTES 512u
#define FXI_STATE_WORDS 49u            /* the biggest type's state to the word (PHASER, SAMPLER: 196 B; fx_insert.c's
                                       * fits-check): a slot more of it costs 26 slots' worth */

/* Idle (docs/DESIGN.md § FX, 2026-12-01; 0.2.4's rule): a slot whose input has been silent (under FXI_SILENT,
 * -90 dBFS) for FXI_IDLE_FRAMES while its own output stayed under FXI_SILENT and its hidden state settled (COMP's
 * gain reduction, DUCK's envelope, TRANSIENT's followers) sleeps: a call then leaves its (near) silence as it is and
 * costs nothing (fxi_cost_pm 0); the first frame of input over the line wakes it, in that call. A DUCK also wakes for
 * its key (a note of its source, or its source's audio). A slot starts asleep (fxi_init, fxi_type, fxi_reset: a
 * fresh state is silent), unless a type change has an output step to fade out. TAPE's HISS, VINYL's noises and
 * SAMPLER's NOISE hold for FXI_NZ_HOLD frames of silent input, then fade out over FXI_NZ_FADE (gone at 1.5 s: their
 * floor no longer runs forever) and come back with the input */
#define FXI_IDLE_FRAMES 11025u        /* 0.25 s: an insert's own lines are a few ms (CHORUS 512 B, TAPE 2.9 ms) */
#define FXI_NZ_HOLD 33075u            /* 0.75 s */
#define FXI_NZ_FADE 33075u            /* .. then 0.75 s to silence */
#define FXI_SILENT 3.1623e-5f         /* -90 dBFS (the send buses' and the master's idle line too) */

typedef struct {
    uint8_t type, dirty, nhit, rsv;
    uint8_t sleep;                    /* asleep (above): the calls skip it while the input stays silent (2: fresh, no
                                       * silence met yet; 1: slept on silence, its wake snaps to its values) */
    uint8_t ran;                      /* the last call processed (0: it slept, or NONE with nothing to fade) */
    uint8_t rsv2[2];
    uint32_t qin, quiet;              /* frames of silent input; of silent input, silent output and a settled state */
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
/* the same from the values themselves (v: the TYPE, then its 7 values, as a track holds them from PID_INS1 or
 * PID_INS2): for a track with no lock and no LFO in play, where the getter would return just these (core/mix.c) */
void fxi_values(fxi_t *f, const int16_t *v);
void fxi_process(fxi_t *f, float *l, float *r, uint32_t n);
/* the mono path (the default on a track: inserts run before the pan, on the track's mono buffer); about half the
 * stereo path's cost. A type that widens (fxi_widens: CHORUS) choruses its left side only here: for its width,
 * copy the buffer to a right one at that slot and run it, and every slot after it, through fxi_process */
void fxi_process_mono(fxi_t *f, float *x, uint32_t n);
/* the slots that widen: CHORUS always; PHASER with STEREO up (and for a second after it went to 0: the sides meet
 * again first); GATE in PAN mode */
int fxi_widens(const fxi_t *f);
void fxi_reset(fxi_t *f);
/* the transport for the next process call (GATE, PHASER's and RING's synced rates; kept in their state, so a slot
 * costs no more memory): pos the grid's place at its first frame in 16ths (seq: gnext - next / spp), spp frames a
 * 16th, bar the playing pattern's bar in 16ths (0.3.8: the rates named in bars, RING's SWEEP, GATE's RANDOM draw;
 * 16: 4/4), playing (stopped: they run on at the tempo), swing 50..75 (the track's), transpose the track's PITCH
 * (semitones, on RING KEY's note). Not called: 120 BPM, 4/4, free-running, no swing. Other types: ignored */
void fxi_clock(fxi_t *f, float pos, float spp, uint32_t bar, uint32_t playing, uint32_t swing, int32_t transpose);
void fxi_note(fxi_t *f, uint32_t note);   /* RING KEY: a note-on of the track (C3 until one comes) */
/* the CPU meter (docs/DESIGN.md § CPU budget): costs in per mille of one device core a 256-frame block, by the bench's
 * calibration at the defaults (like VPOOL_COST_PM). fx_cost_est: an insert type's on the mono path; fxi_cost_pm: a
 * slot's now (0 at a neutral setting: DJ FILTER centred, SAT MIX 0, EQ3 flat; EQ3 by its bands; stereo: the stereo
 * path's). fxd_ / fxr_ / fxm_ / fxp_cost_pm: the sends', the master's, the punch-ins' sounding now */
uint32_t fx_cost_est(uint32_t type);
uint32_t fx_cost_est2(uint32_t type, int stereo);   /* .. on either path (the edit-time warning: core_cpu_high) */
uint32_t fxi_cost_pm(const fxi_t *f, int stereo);
void fxi_duck_hit(fxi_t *f, uint32_t at);          /* DUCK TRIG: a key note at frame at of the next call */
void fxi_duck_key(fxi_t *f, const float *key);     /* DUCK FOLLOW: n frames of the key (mono) for the next call */
uint32_t fxi_duck_source(const fxi_t *f);          /* DUCK_SOURCE's value (0: OFF) */
/* asleep (above): the next call with silent input leaves it as it is, unless a DUCK's key moves (fxi_duck_hit, or
 * fxi_duck_key: the mix asks first, and skips a voiceless track whose slots all sleep) */
static inline int fxi_asleep(const fxi_t *f) { return f->sleep != 0u; }

/* ---- DELAY send ----------------------------------------------------------------------------------------------- */
enum { DLY_TIME, DLY_MS, DLY_FDBK, DLY_HP, DLY_LP, DLY_MODE, DLY_MOD, DLY_LOFI, DLY_N };
enum { DLY_FREE, DLY_1_32, DLY_1_16T, DLY_1_16, DLY_1_16D, DLY_1_8T, DLY_1_8, DLY_1_8D, DLY_1_4T, DLY_1_4, DLY_1_4D,
       DLY_1_2, DLY_1_2D, DLY_1_1, DLY_TIMES };    /* TIME: free ms, or a division (a longer one than fits halves) */
enum { DLY_MONO, DLY_PING, DLY_WIDE };   /* MODE: one tap both sides; left at T, right at 2T (a 2T loop: T is
                                            * half the line); WIDE: the right tap at 3/4 T */
extern const param_def_t FXD_PARAMS[DLY_N];
#define FXD_SAMPLES 27304u            /* one line at GROOVE_SR / 2, 12 bits a sample (two in 3 bytes): 1.24 s */
#define FXD_MEM_BYTES (FXD_SAMPLES / 2u * 3u)
#define FXD_STATE_WORDS 44u            /* (dly_t to the word: fx_send.c's fits-check; 0.3.8: the bar, 43 before) */
typedef struct {
    uint8_t *buf;
    uint32_t len, w, ph, dirty;
    float p[DLY_N];
    uint32_t st[FXD_STATE_WORDS];
} fxd_t;
void fxd_init(fxd_t *d, void *mem, uint32_t bytes);
void fxd_set(fxd_t *d, uint32_t i, float v);
/* the bus in, the wet out. lag (0.2.12): the frames late the bus's block reaches it (GROOVE_BLOCK in LOW LAT: the
 * sends run a block behind; 0: none), taken back out of what is heard (fx_send.c) */
void fxd_process(fxd_t *d, float *l, float *r, uint32_t n, float spstep, uint32_t lag);
void fxd_reset(fxd_t *d);
float fxd_time(const fxd_t *d, float spstep);   /* the delay the settings give, in frames (after halving) */
/* render, a block (before fxd_process, with its tempo): the playing pattern's bar in 16ths (TIME's 1 BAR; 16: 4/4) */
void fxd_bar(fxd_t *d, uint32_t bar);
uint32_t fxd_cost_pm(const fxd_t *d);

/* ---- REVERB send ---------------------------------------------------------------------------------------------- */
enum { REV_SIZE, REV_DECAY, REV_PRE, REV_DAMP, REV_WIDTH, REV_TYPE, REV_LOCUT, REV_N };
enum { REV_ROOM, REV_PLATE, REV_HALL };
extern const param_def_t FXR_PARAMS[REV_N];
#define FXR_LINES 8u
#define FXR_MEM_BYTES 14868u
#define FXR_STATE_WORDS 62u            /* (rev_t to the word: fx_send.c's fits-check) */
typedef struct {
    int16_t *buf;
    uint32_t ok, ph, dirty;
    float p[REV_N];
    uint32_t st[FXR_STATE_WORDS];
} fxr_t;
void fxr_init(fxr_t *v, void *mem, uint32_t bytes);
void fxr_set(fxr_t *v, uint32_t i, float val);
void fxr_process(fxr_t *v, float *l, float *r, uint32_t n, uint32_t lag);   /* the bus in, the wet out; lag: as the
                                                                             * DELAY's, out of its pre-delay */
void fxr_reset(fxr_t *v);
uint32_t fxr_cost_pm(const fxr_t *v);

/* ---- MASTER: 2 insert slots, then EQ3, glue COMP, LIMITER ------------------------------------------------------ */
enum { MST_LOW, MST_MID, MST_MFREQ, MST_HIGH, MST_THRESH, MST_RATIO, MST_ATTACK, MST_RELEASE, MST_MAKEUP, MST_CMIX,
       MST_CEIL, MST_LREL, MST_N };
extern const param_def_t FXM_PARAMS[MST_N];
#define FXM_LOOK 32u                  /* the limiter's lookahead (0.73 ms): its latency, and the frames it holds */
#define FXM_STATE_WORDS 47u            /* (mst_t to the word: fx_master.c's fits-check) */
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
typedef enum {                        /* stored in step-FX lanes and projects: append only. Page 1 (white 1-16): */
    FXP_STUTTER,                      /* RATE (1/4 .. 1/32, triplets), DECAY, PITCH (st a repeat), MIX */
    FXP_TAPESTOP,                     /* TIME (1/8 .. 1 bar), CURVE, DARK, MIX */
    FXP_SWEEPLP,                      /* LP FILTER: CUTOFF, RESO, DRIVE, MIX (PATTERN_VERSION 3: a sweep, TIME DEPTH
                                       * RESO MODE) */
    FXP_SWEEPHP,                      /* HP FILTER: CUTOFF, RESO, DRIVE, MIX */
    FXP_CRUSH,                        /* BITS, RATE, JITTER, MIX */
    FXP_BRAKE,                        /* TIME (1/16 .. 1/2), DARK, WOW, MIX */
    FXP_CHOP,                         /* RATE, DUTY, EDGE, DEPTH */
    FXP_PITCHDROP,                    /* TIME (the glide), DROP (1 .. 24 st), CURVE, MIX */
    FXP_FREEZE,                       /* SIZE, LEVEL (the loop's), DARKEN, DRY */
    FXP_REVERSE,                      /* SIZE, SWELL, TONE, MIX */
    FXP_RADIO,                        /* BAND, DRIVE, NOISE, MIX */
    FXP_PUMP,                         /* RATE, SHAPE, OFFSET, DEPTH */
    FXP_OCTDOWN,                      /* LEVEL, TONE, OCT (-1 -2), DRY */
    FXP_WOBBLE,                       /* RATE, DEPTH, SHAPE (SINE TRI RANDOM), MIX */
    FXP_HALFTIME,                     /* SPEED (1/2 1/3 1/4), TONE, MIX (an 8th from each beat line) */
    FXP_ROLL,                         /* PATTRN (BUILD STEADY TRIPLT SWING RANDOM), START, RISE, FADE */
    /* page 2 (FX + OCT+: white 1-16 again) */
    FXP_SCRATCH,                      /* RATE, DEPTH, STYLE (BABY CHIRP TRANS), MIX: back and forth over the last audio */
    FXP_BACKSPIN,                     /* TIME, SPEED, CURVE, MIX: the last audio spun back to a stop */
    FXP_SPINUP,                       /* TIME, MODE (ENGAGE RELEASE), DARK, MIX: from a stop up to speed */
    FXP_THROW,                        /* SEND, FDBK, TONE, TIME: DUB THROW, the target into the DELAY */
    FXP_WASH,                         /* SEND, DECAY, DAMP, DRY: the target into the REVERB */
    FXP_ECHOOUT,                      /* TAIL, THROW, SPACE, CUT: the dry cut, only the tails ring */
    FXP_RISER,                        /* TIME, NOISE, PITCH, FILTER: a noise + filter + pitch build */
    FXP_KILLLO,                       /* FREQ, DEPTH, RESO: the isolator's low kill */
    FXP_KILLMID,                      /* LOW, HIGH, DEPTH: the mid kill */
    FXP_KILLHI,                       /* FREQ, DEPTH, RESO: the high kill */
    FXP_JET,                          /* RATE, DEPTH, FDBK, MIX: a flanger sweep */
    FXP_VOWEL,                        /* VOWEL (A E I O U, by hand), RESO, SHIFT (the throat), MIX: formants */
    FXP_RING,                         /* FREQ, SWEEP, SHAPE, MIX: ring mod */
    FXP_GRAIN,                        /* SIZE, SPREAD, PITCH (jitter), MIX: a granular smear */
    FXP_OCTUP,                        /* LEVEL, TONE, OCT (+1 +2), DRY */
    FXP_DOUBLE,                       /* TONE, MIX: DOUBLE TIME, each 8th at double speed, in time */
    FXP_COUNT
} fxp_id_t;
#define FXP_PAGE 16u                  /* punch-ins a page of white keys */
/* (one spelling a punch-in, 7 letters at most and 6 for every fourth, the overlay's last column: the overlay's 4 x 4,
 * the lane editor, the step strip, the messages and the guide all say these: 0.3.11) */
#define FXP_NAMES {"STUTTER", "TAPSTOP", "LOWPASS", "HIPASS", "CRUSH", "BRAKE", "CHOP", "DROP", "FREEZE", "REVERSE", \
                   "RADIO", "PUMP", "OCT DN", "WOBBLE", "HALF", "ROLL", "SCRATCH", "BK SPIN", "SPIN-UP", "THROW",    \
                   "WASH", "ECH OUT", "RISER", "KILL L", "KILL M", "KILL H", "JET", "VOWEL", "RING", "GRAIN",        \
                   "OCT UP", "DOUBLE"}
/* Each punch-in's knobs (K1-K4 in the punch-in layer, docs/DESIGN.md § Punch-in and step FX): up to FXP_NPAR raw
 * values in their tables' ranges (a span of 255 at most: stored as a byte, raw - min, in the project and in a
 * step-FX entry). FXP_NP: how many a punch-in has (the rest are 0-name entries) */
#define FXP_NPAR 4u
extern const param_def_t FXP_PARAMS[FXP_COUNT][FXP_NPAR];
extern const uint8_t FXP_NP[FXP_COUNT];
void fxp_defaults(uint32_t id, uint8_t *v);   /* a punch-in's default bytes (FXP_NPAR) */
/* value k of punch-in id is a knob: inside its count and not an empty slot (0.3.8: where LP / HP FILTER's and LOFI
 * RADIO's DRIVE was; no punch-in has a DRIVE, GAIN or boost knob: docs/DESIGN.md § Punch-in and step FX). An empty
 * slot shows "--", a turn does nothing, a stored value there is ignored */
static inline int fxp_has(uint32_t id, uint32_t k)
{
    return id < FXP_COUNT && k < FXP_NP[id] && FXP_PARAMS[id][k].name[0] != 0;
}
/* a recorded entry of PATTERN_VERSION 2 (two depths, 0..255 each, the 16 of page 1) as this version's bytes */
void fxp_from_v2(uint32_t id, uint32_t a, uint32_t b, uint8_t *v);
/* a recorded entry of PATTERN_VERSION 3 (fxp_from_v2's too) as this version's, in place: the sweeps became LP / HP
 * FILTER (CUTOFF from the old DEPTH, RESO kept, MIX 100), HALF TIME and DOUBLE TIME lost SIZE (the rest
 * shifted down), VOWEL its defaults */
void fxp_from_v3(uint32_t id, uint8_t *v);
#define FXP_V4_IDS ((1u << FXP_SWEEPLP) | (1u << FXP_SWEEPHP) | (1u << FXP_HALFTIME) | (1u << FXP_VOWEL)       \
                    | (1u << FXP_DOUBLE))   /* the punch-ins whose knobs changed at PATTERN_VERSION 4 */
#define FXP_CAP_FRAMES 8192u
#define FXP_MEM_BYTES (FXP_CAP_FRAMES * 3u)
#define FXP_STATE_WORDS 273u            /* (0.3.8: the bar, then the guard's fourteen words; 258 before) */
typedef struct {
    uint8_t *cap;
    uint32_t capn;
    volatile uint32_t req_on, req_off;   /* the main loop's engage / release bits (the render applies them) */
    volatile uint32_t arm;            /* main loop: the punch-in layer is open (the capture keeps a pre-roll) */
    uint32_t arm_lane;                /* render: frames the step-FX lane wants the pre-roll for (SCRATCH, BACKSPIN) */
    int8_t v[FXP_COUNT][FXP_NPAR];    /* the raw values, as last set (whole knob steps: every FXP_PARAMS range is
                                       * inside a byte, fx_punch.c's check and unit suite fx) */
    uint32_t st[FXP_STATE_WORDS];
} fxp_t;
/* the send punch-ins' work for the mix (THROW, WASH, ECHO OUT): what the target adds into each send bus, what its
 * dry keeps, what the buses' other input keeps, and the sends' values while they play (fxp_sends, a block) */
typedef struct {
    float thr[2], thr0[2];            /* the target into the DELAY, the REVERB bus: this block's end, its start */
    float dry, dry0;                  /* the target's dry (ECHO OUT, WASH DRY): end, start */
    float bus, bus0;                  /* the buses' other input (ECHO OUT on the MASTER: cut too) */
    float wd, fdbk, lp;               /* the DELAY's FDBK and LP (raw 0..100) at weight wd (0: the project's) */
    int32_t dtime;                    /* the DELAY's TIME while it plays (-1: the project's) */
    float wr, decay, damp;            /* the REVERB's DECAY and DAMP (raw) at weight wr */
} fxp_send_t;
void fxp_init(fxp_t *p, void *mem, uint32_t bytes);
/* main loop (or the render, for the lane): start, with its values (FXP_NPAR bytes, raw - min; NULL: as set) */
void fxp_engage(fxp_t *p, uint32_t id, const uint8_t *v);
void fxp_values(fxp_t *p, uint32_t id, const uint8_t *v);   /* all its values (bytes), live */
void fxp_set(fxp_t *p, uint32_t id, uint32_t k, float raw); /* one value (raw), live: it ramps */
void fxp_release(fxp_t *p, uint32_t id);
void fxp_process(fxp_t *p, float *l, float *r, uint32_t n, float spstep);
/* render: the grid's place (steps, the global grid) at the next fxp_process call's first frame, < 0 stopped (no
 * grid). HALF TIME and DOUBLE TIME start their chunks on a beat line from it (not called: at once) */
void fxp_clock(fxp_t *p, float pos);
/* render (before fxp_process, with its tempo): the playing pattern's bar in 16ths (the BAR times and the sweeps
 * over a bar; 16: 4/4, what a reset leaves) */
void fxp_bar(fxp_t *p, uint32_t bar);
void fxp_sends(fxp_t *p, uint32_t n, float spstep, fxp_send_t *o);   /* render, a block (the mix's start) */
void fxp_reset(fxp_t *p);
uint32_t fxp_sounding(const fxp_t *p);   /* a bit per FX still sounding (fading out and tails included) */
uint32_t fxp_cost_pm(const fxp_t *p);
