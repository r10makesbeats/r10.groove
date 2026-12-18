/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The on-device bench (docs/DESIGN.md § CPU budget, docs/REMOTE.md § The bench): what each piece of the render costs
 * on the chip, timed with the platform's clock (core_hooks_t.ticks: plat_ticks24, 24 per microsecond), so the
 * governor's tables (voice/pool.c VPOOL_COST_PM, VPOOL_RATE_PCT, fx/ *_cost_pm) can be set from the device instead of
 * a host bench calibrated on one engine.
 *
 * Where it runs: in the render, in place of core_render, one bench block (256 frames) an audio block, while the
 * output is silent. So nothing cuts into a timing (the audio interrupt is the one it would be cut by), the main loop
 * runs between two timed blocks as it does between two real ones (the flash cache sees what it sees in play), and a
 * block never takes more than the piece it times. Only while stopped (bench_start refuses while playing); the main
 * loop ignores the panel and the render drops MIDI in until it ends (app.c).
 *
 * What it times, item by item, each a few warm-up blocks then BENCH_SAMPLES timed blocks, the median taken:
 *   pool      the voice pool's block with no voice (subtracted from every engine row)
 *   c2 job    a do-nothing job handed to the second core and waited for (subtracted from every c2 figure)
 *   eng       every engine and model / mode whose cost differs (KIT each drum model, BASS each style, VA and FM2
 *             default / worst (/ VA's filter), STRINGS bowed / plucked, BRASS each instrument, KEYS and MALLETS each
 *             model, SUB POLY / RETRIG worst, ORGAN default / full, ENSEMBLE, FLUTE POLY, CHOIR 1 / 4
 *             singers, TEXTURE each bed), at 44 / 22 / 11 kHz, 1 voice and 4
 *             (the engine's cap if lower): per voice, the engine and the chain (vpool_render). One-shots are struck
 *             again every BENCH_RESTRIKE blocks; a block's time is divided by the voices sounding in it. At 44 kHz
 *             a third of the blocks run on the second core too (the job, waited for), only when asked (BENCH_CORE2:
 *             its stack is the job's, unmeasured exactly), when it runs and the item is light enough never to near
 *             the job's 8 ms limit
 *   post      the engines' post hooks (ORGAN's scanner, ENSEMBLE's ensemble), typical and dearest, a track
 *   fx        every insert type, typical (its defaults; a moved setting where the default is free) and dearest,
 *             on the mono path and the stereo one, a block
 *   send      DELAY and REVERB, typical and dearest; master: the fixed chain, typical and EQ / COMP on
 *   pin       each punch-in while it sounds (master target, stereo)
 *   mix       the whole core_render with nothing sounding (seq, pool, mix, master chain), and with one VA voice on
 *             each of the first 8 tracks (BENCH_MIX_VOICES; the others empty; one core: the split held off; the
 *             master and the send buses from rest)
 *   cont      the cores' contention (0.2.6): a piece of work (4 VA voices; the master chain with a SAMPLER slot; the
 *             REVERB send) timed on one core alone, and while the other core runs a hog (a TAPE insert at its dearest
 *             on a spare track's buffer plus a stream over 8 KB of the pool, on the clock for BENCH_HOG_US), blocks
 *             in turn; on the first core (the hog the job) and on the second (the work the job, timed inside it).
 *             Whenever the second core runs (not only with BENCH_CORE2: the paths are the render's own)
 *   song      (0.2.7, first after the c2 job, while the project is as it was) the project in RAM played from its
 *             pattern's start for BENCH_SONG_BLOCKS blocks on one core (every other audio block: the main loop keeps
 *             its time), silent, no MIDI out, nothing shed: the whole render's mean and worst block, and each track's
 *             voices (voice/pool.h trk_tk), mean, worst, voices sounding on average
 *   mixq/mixp/mixcp  (0.2.7, after "mix 8va") the same item: its blocks' spread (p50 p90 max); its total with the
 *             bench's stage profile on (vpool_prof, as mixst runs); each of the render's own stages (core.h CP_*)
 *   cache     (0.2.7, last) the code cache: 8 voices of one engine (VA m1; KEYS m0) on 8 tracks, against 8 voices of
 *             8 engines (KEYS STRINGS CHOIR TEXTURE FLUTE BASS SUB MALLETS, each its m0), and those 8 with an insert
 *             each (TAPE SAT COMP CHORUS EQ3 DJFILT CRUSH PHASER, typical, mono); a block of vpool_render (and the
 *             inserts) less the empty pool, against the sum of the same run's single-voice eng rows (r44 v1; the
 *             inserts' typ mono rows). 0.2.12, "cache sends" and "cache master SAMPLER": the mix's send FX (DELAY and
 *             REVERB with their meters, as the mix runs them) and the master chain with a SAMPLER slot, on noise,
 *             right after a block of the 8 engines' voices (pm) against the same with no voices rendered before
 *             (their "sum"): what the caches cost the serial mix after the voices
 *   live      (0.2.9, right after the song: the project still as it was) the project in RAM through the render's
 *             real path, as the audio callback runs it: core_render every audio block with the second core's job,
 *             the split, the mix and the governor (the main loop feeds its correction meanwhile: bench_t.live), in
 *             the device's CPU MODE, then the platform's output stage (bench_plat_t.out: the 24-bit conversion),
 *             silent, no MIDI out, from the pattern's start for BENCH_LIVE_BLOCKS blocks (10 s). Each block's whole
 *             first-core time (what decides an underrun): mean, p50 p90 p99 from a histogram of BENCH_LIVE_BIN_PM
 *             bins, the worst, the blocks over a whole block ("late"), the platform's underruns meanwhile, the
 *             governor's three ratios after it, the voices shed and stolen; and every stage of the render's own
 *             profile on both cores (core.h CP_*), mean and worst block. Two items: "live" (the governor shedding
 *             as in play) and "livex" (mix_t.noshed: the project as written)
 *             0.2.10: the anatomy of its late blocks too: the worst block's own stages (one block's, where the
 *             stage rows' "max" are each stage's worst of any block), its place in the run, its note-ons and
 *             note-offs on each core, the spans each core rendered in it, the voices sounding before and after,
 *             the voices stolen and shed in it; and the same as means over the blocks over a whole block, with how
 *             many of those had a note-on
 *   noteon    (0.2.10, after the cache rows) what one note-on costs (vpool_note_on), for the engines a song leans on
 *             (NO_ENG, bench.c), on track 1 at its defaults beside eight other engines' held voices on tracks 2-9
 *             (the cache rows' eight; the one under test's replaced by VA): cold, the first note-on after a block of
 *             the others' rendering (as in a song: the note-on's code and data out of the caches), mid-tick (a
 *             note on a tick's first frame also ticks its whole group at once: that is the tick's cost, not the
 *             note's); warm, another right after it; a chord of 4 notes (the engine's cap if lower) at one frame,
 *             cold, its total; and the cold note-on's parts by the profile's clock (voice/pool.h PF_NO_*)
 *   span      (0.2.10, with noteon) the cache rows' 8 voices of 8 engines rendered as one span, as two (an event at
 *             frame 100) and as four (events at 40, 100, 190): what events on different frames cost the voice-major
 *             render (each span runs every engine's voices again); the empty pool not taken off
 * Noise is the input wherever an FX needs one (made before the clock starts).
 *
 * A run may be asked for some kinds only (bench_start's only: a bit a BK_* kind, BENCH_ONLY_LIVEX for livex; 0:
 * everything): the rows a wanted kind stands on run too (the empty pool for the eng and cache rows; the cache rows'
 * own single-voice eng rows and typ mono fx rows).
 *
 * Results: per mille of one core (a 5.8 ms block = 1000), as records the main loop takes (bench_pop) and turns into
 * the text rows (bench_row) app.c sends as SysEx. At the end the project's head (everything but the bank) comes back
 * from the copy bench_start took, the voices and the FX start from scratch (stopped: nothing is lost but tails), and
 * the hooks are put back. Pure C: no platform calls (the clock and the second core through the hooks). */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../core/core.h"

#define BENCH_MIX_VOICES 8u           /* "mix 8va": a VA voice on each of tracks 1-8 (whatever GROOVE_TRACKS is) */
#define BENCH_SAMPLES 64u             /* timed blocks an item (the median) */
#define BENCH_C2_SAMPLES 32u          /* .. on the second core, at 44 kHz */
#define BENCH_WARM 4u                 /* blocks before the timing starts */
#define BENCH_RESTRIKE 32u            /* one-shots struck again (186 ms) */
#define BENCH_RING 16u
#define BENCH_TICKS_PM 139.265f       /* plat_ticks24 ticks in a thousandth of a 256-frame block (5.803 ms) */
#define BENCH_C2_LIMIT 62000u         /* a core-1 block over this (2.6 ms): never handed to the second core */
#define BENCH_HOG_US1 7000u           /* the contention hog on the first core (the work the job: under 8 ms) */
#define BENCH_HOG_US2 4000u           /* .. on the second (a job: well under its 8 ms limit, also by count) */
#define BENCH_CONT_SAMPLES 32u        /* each way (alone, beside the hog) */
enum { BW_VOICES, BW_MASTER, BW_REVERB, BW_COUNT };   /* the contention's work (BK_CONT's id; var: 0 core 1, 1 core 2) */
#define BENCH_SONG_BLOCKS 344u        /* the song rows' timed blocks (2 s of the song) */
/* the cache rows (BK_CACHE's id). 0.2.12: BC_SENDS, BC_MASTER: the mix's send FX (as mix_sends_job runs them: their
 * values, the meters' peaks, the DELAY and the REVERB on a block of noise) and the master chain with a SAMPLER slot,
 * each right after a block of the eight engines' voices (as in a song) against the same with no voices before it */
enum { BC_VA8, BC_KEYS8, BC_MIXED8, BC_MIXED8FX, BC_SENDS, BC_MASTER, BC_COUNT };

#define BENCH_LIVE_BLOCKS 1723u       /* the live rows' timed blocks (10 s of the song) */
#define BENCH_LIVE_BINS 96u           /* their histogram: bins of BENCH_LIVE_BIN_PM, the last one everything above */
#define BENCH_LIVE_BIN_PM 25u
#define BENCH_LIVE_HEAD 4u            /* a live item's rows before its stages: the spread, late, the governor, the
                                       * debt valve (0.2.13) */
/* A bench's blocks run in the audio callback like any render: while every block runs late the main loop gets no
 * time (core.h core_valve_t). The live items play with the valve as the device has it (livex: its mute alone, and a
 * mute ends the item: its valve row is "livex LOWLAT abort blk N debt D"); every other item has it off (their loads
 * are the measurement), so the bench itself rests BENCH_REST blocks after BENCH_RUN late ones in a row */
#define BENCH_RUN 64u
#define BENCH_REST 8u
/* .. and after them (0.2.10): the worst block (its place and events; its spans, voices, steals, sheds; its stages in
 * BENCH_LIVE_GROUPS rows), then the late blocks' means (their count and events; their spans and how many had a
 * note-on; their stages): BENCH_LIVE_ROWS in all, the means' rows but the first left out when no block was late */
#define BENCH_LIVE_GROUPS 6u
#define BENCH_LIVE_WORST (BENCH_LIVE_HEAD + CP_N)
#define BENCH_LIVE_MEAN (BENCH_LIVE_WORST + 2u + BENCH_LIVE_GROUPS)
#define BENCH_LIVE_ROWS (BENCH_LIVE_MEAN + 2u + BENCH_LIVE_GROUPS)
#define BENCH_NO_SAMPLES 32u          /* the noteon and span rows' timed blocks a figure */
enum { NP_SCAN, NP_ZERO, NP_COST, NP_LFO, NP_ENG, NP_LANE, NP_CTL, NP_N };   /* a note-on's parts (PF_NO_*) */

enum { BK_POOL, BK_C2JOB, BK_ENG, BK_POST, BK_INS, BK_SEND, BK_MASTER, BK_PIN, BK_MIX, BK_MICRO, BK_STAGE, BK_MIXST,
       BK_CONT, BK_SONG, BK_MIXQ, BK_MIXP, BK_MIXCP, BK_CACHE, BK_LIVE, BK_KINDS, BK_NOTEON, BK_SPAN };
/* bench_start's only (docs/REMOTE.md § The bench: the request's mask, 7 bits a byte): bit k the rows of BK_k (BK_MIXP:
 * mixp and mixn; BK_LIVE: live), bit BK_KINDS livex; 0.2.10: bit BK_NOTEON the noteon and span rows */
#define BENCH_ONLY_LIVEX (1u << BK_KINDS)
#define BENCH_ONLY_BITS 21u
/* the chip's primitives (BK_MICRO, id): 256 of one operation in a loop, timed alone (docs/REMOTE.md § The bench) */
enum { MI_LOOP, MI_FADD, MI_FMUL, MI_FMAC, MI_FDIV, MI_F2I, MI_I2F, MI_LD16, MI_ST16, MI_STLD, MI_POOL, MI_BSS,
       MI_FLASH16, MI_DENORM, MI_BRANCH, MI_CALL, MI_EXP2, MI_SINT, MI_OSCSIN, MI_CONV24, MI_TICK, MI_COUNT };
/* (MI_TICK, 0.2.6: a read of the clock through the hook, what the stage profile pays ~30 times a block) */
#define BENCH_STAGES 8u               /* BK_MIXST's (BK_STAGE's: 6); an item a stage, its index in rate */
enum { BR_C2 = 1u, BR_STEREO = 2u, BR_MAX = 4u, BR_NONE = 8u, BR_ABORT = 16u };   /* pm2 holds the second core's;
                                                                                     * BR_NONE: no timing; BR_ABORT:
                                                                                     * a livex the valve muted */
#define BENCH_CORE2 1u               /* bench_start flags: time the engines on the second core too (opt-in) */
/* (ABSENT, 0.4.3: a build without the bench, below) */
enum { BENCH_OK = 0, BENCH_PLAYING = -1, BENCH_BUSY = -2, BENCH_NOROOM = -3, BENCH_ABSENT = -4 };

typedef struct {
    uint8_t kind, id, var, rate, voices, flags;   /* rate: rsh (0 44 kHz, 1 22, 2 11) */
    uint16_t n;                                   /* the samples the median came from */
    float pm, pm2;                                /* per mille of a core (a voice for eng), core 1 / core 2 */
    float pm3, pm4;                               /* (0.2.7) mixq: max; song: worst block, voices; cache: the sum */
    uint8_t b[4];                                 /* (0.2.10) a live item's small counts (below) */
} bench_res_t;
/* BK_LIVE's rows (id 0 live, 1 livex; var the CPU MODE, CORE_CPU_*; rate the row): 0 the spread (pm the mean, pm2
 * pm3 pm4 p50 p90 p99, n the worst block); 1 late (n the blocks over a whole block, pm the blocks timed, pm2 the
 * platform's underruns meanwhile, -1 unknown); 2 the governor (pm pm2 pm3 its ratios x 100, pm4 voices shed, n
 * stolen); 3 the debt valve (0.2.13, core.h core_valve_t: pm the highest debt, pm2 pm3 the voices its FAST and DEEP
 * steps stole, pm4 its mutes, n the voices the admission stole; BR_ABORT: a livex it muted, n the block it ended
 * on); BENCH_LIVE_HEAD + k: stage k of core.h CP_* (pm the mean, pm2 the worst block); BENCH_LIVE_WORST: the
 * worst block (n its place in the run, pm its time, b its note-ons on the first core and the second, its note-offs
 * likewise), + 1 (b: the spans each core rendered, the voices sounding before and after; pm stolen, pm2 shed), + 2 ..:
 * its stages, up to four a row (pm .. pm4: bench.c LIVE_GROUP); BENCH_LIVE_MEAN: the late blocks' means (n their
 * count, pm .. pm4 note-ons and note-offs a core), + 1 (pm pm2 spans a core, n the late blocks with a note-on), + 2
 * ..: their stages. BK_NOTEON's rows (id the engine; var 0: pm cold, pm2 warm; var 1: pm the chord's total, voices
 * its notes; var 2: rate the part NP_*, pm its time). BK_SPAN: pm one span, pm2 two, pm3 four */

/* the platform's part of a live item (app.c; NULL in the unit tests): its output stage on a rendered block (the
 * 24-bit conversion, silent), run inside the timed span as the audio callback runs it; its underrun counter */
typedef struct {
    void (*out)(const float *l, const float *r, uint32_t n);
    uint32_t (*xruns)(void);
} bench_plat_t;

typedef struct {
    uint8_t kind, id, var, rate, voices;
} bench_item_t;

/* what the app reads and sets of the bench (app.c), apart from the bench's own state so that a build without the
 * bench keeps only this: bench_io, dev/bench.c's, in every build (one bench at a time: the unit tests' too) */
typedef struct {
    bench_plat_t plat;                /* the app's, set once: bench_start keeps it */
    /* main loop -> render */
    volatile uint8_t active;          /* the render runs the bench instead of the machine */
    volatile uint8_t live;            /* render -> main loop: a live item plays (the governor's correction is fed as
                                       * in play: app.c) */
    /* render -> main loop */
    volatile uint8_t done;            /* finished and put back (the main loop clears it after the last row) */
    uint8_t c2ok;                     /* the second core takes jobs (cleared when it drops one) */
    volatile uint16_t item;           /* items done */
    uint16_t total;
    volatile uint32_t rw;             /* render writes */
    uint32_t rr;                      /* main loop reads */
    uint32_t only;                    /* the kinds asked for (0: all) */
} bench_io_t;
extern bench_io_t bench_io;

typedef struct {
    bench_res_t res[BENCH_RING];
    /* the render's own */
    void *snap;                       /* the project's head as it was */
    core_hooks_t hk;                  /* the hooks as they were (the mix rows hold the split off) */
    bench_item_t it;
    uint16_t blk, k1, k2, fresh;      /* this item's blocks, its samples on each core; fresh: set up next */
    uint8_t oneshot;                  /* the item's notes are struck again every BENCH_RESTRIKE blocks */
    uint8_t c2on;                     /* .. for the contention rows (whatever BENCH_CORE2 says) */
    uint32_t hog_it, hog_cap;         /* the hog: one pass's ticks on the first core, its passes at most */
    float eng1[ENG_COUNT][2];         /* this run's eng rows at r44 v1, variants 0 and 1 (the cache rows' sums) */
    float ins1[FX_INSERT_COUNT];      /* .. and the inserts' typ mono rows */
    union {                           /* an item's running sums, ticks (one item at a time) */
        struct { uint32_t sum, max, tsum[GROOVE_TRACKS], tmax[GROOVE_TRACKS], vsum[GROOVE_TRACKS]; } song;
        struct { uint32_t sum[CP_N], max[CP_N]; } live;   /* each stage's */
    } acc;
    /* a live item: its blocks' histogram, their sum and worst (ticks), the late ones, the rows sent; the platform's
     * underruns and the pool's counters at its start, then over it */
    uint16_t hist[BENCH_LIVE_BINS];
    uint32_t lsum, lmax, llate, lrow, lxr, lshed, lsteal;
    uint8_t lmode, lend;              /* its CPU MODE; lend: played out, its rows going */
    struct {                          /* (0.2.10) its worst block and its late blocks' sums: the stages (ticks), the
                                       * events (note-ons a core, note-offs a core), spans a core */
        uint32_t wst[CP_N], lst[CP_N], wblk, wsteal, wshed, lev[4], lsp[2], lon;
        uint8_t wev[4], wsp[2], wv[2];
    } an;
    uint16_t k3;                      /* the span row's third count of samples */
    uint8_t oneshot8;                 /* the cache rows: the tracks whose notes are one-shots (struck again) */
    uint32_t max1;                    /* the item's dearest core-1 block (ticks) */
    float base, base2;                /* the pool's empty block, the job's hand-over (ticks) */
    float s1[BENCH_SAMPLES], s2[BENCH_C2_SAMPLES];
    vpool_prof_t prof;                            /* their ticks a block (voice/pool.h) */
    float povh;                                   /* one profiled interval's own ticks (taken off each) */
    vpool_bus_t bus;
    uint32_t seed;                    /* the noise */
    uint32_t sheds, steals;           /* the pool's counters, kept across its fresh starts */
    /* (0.2.13) the debt valve: whether the machine had it armed (the live items play so, the others without); a live
     * item's counts of it; the bench's own late blocks in a row and its rest (BENCH_RUN, BENCH_REST) */
    uint8_t vlv, labort;
    uint16_t ldebt, lablk;
    uint32_t ladm, lfast, ldeep, lmute;
    uint16_t lrun, rest;
} bench_t;

/* main loop: start (stopped only): the project's head copied into snap (snap_bytes >= BENCH_SNAP_BYTES). BENCH_OK,
 * or PLAYING / BUSY (one runs) / NOROOM */
#define BENCH_SNAP_BYTES ((uint32_t)offsetof(project_t, bank_len))
/* only: the kinds to run (above; 0: everything) */
int bench_start(bench_t *b, core_t *c, void *snap, uint32_t snap_bytes, uint32_t flags, uint32_t only);
uint32_t bench_items(uint32_t only);  /* the items a run times */
int bench_item(uint32_t only, uint32_t idx, bench_item_t *it);   /* the idx-th item (0: past the end) */
/* render: one block of the bench (l, r: n frames, zeroed: the output stays silent) */
void bench_render(bench_t *b, core_t *c, float *l, float *r, uint32_t n);
/* main loop: the next result (0: none yet); a row of text for it ("eng VA m0 r44 v1 pm 33.1 c2 40.2") */
int bench_pop(bench_t *b, bench_res_t *r);
uint32_t bench_row(const bench_res_t *r, char *t, uint32_t max);

/* The device's one bench (app.c), dev/bench.c's own bench_t. Only a dev build has it (0.4.3: ./build.sh --dev, the
 * host's builds and the unit tests; docs/REMOTE.md § The bench): a release build's dev/bench.c is these with nothing
 * behind them (built 0, start BENCH_ABSENT, no rows), and bench_io stays zero. dev/bench.c is the last unit linked
 * (app/fm1.toml o2), so either way every other function sits at the same address: the bench times the layout that
 * ships */
int bench_dev_built(void);
int bench_dev_supports(uint32_t only);   /* check before picking any requested pattern */
int bench_dev_start(core_t *c, void *snap, uint32_t snap_bytes, uint32_t flags, uint32_t only);
void bench_dev_render(core_t *c, float *l, float *r, uint32_t n);
int bench_dev_pop(bench_res_t *r);
