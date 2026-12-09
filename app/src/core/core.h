/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The groovebox core: the project, the two unpacked pattern slots, the sequencer and the voices, with the render's
 * dispatch (events to engines or MIDI out) and the main loop's model operations (pattern pick and queue, commit,
 * undo, copy / paste, double, record). Pure C: the platform comes in through hooks (core_hooks_t) the app sets, so
 * the whole machine runs in the unit tests.
 *
 * Memory: the app owns the big buffers (in the pool on the device) and hands them in: the project (with its bank),
 * two pattern_t slots, and two GROOVE_UNDO_BYTES buffers (undo, the clipboard). docs/DESIGN.md § RAM and flash.
 *
 * Threads: core_render and core_midi_in run in the render; everything else is the main loop's. The main loop's
 * multi-field edits of the playing pattern run inside the lock hook (the render held off for a few microseconds). */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "../seq/seq.h"
#include "../seq/sset.h"
#include "../seq/gen.h"
#include "../engines/engine.h"
#include "../voice/pool.h"
#include "mix.h"
#include "govern.h"

#define CORE_NONE 0xFFu
#define CORE_CHAIN_PAUSED 0xFEu       /* core_t.chain_pos: the chain is on but a pattern outside it plays */
/* core_t.mem, the bank's room (0.3.6): MEMORY FULL is to be said (core_take_full); the spare slot holds the pattern
 * queued as its edits left it, which the bank had no room for (nothing else may take the slot until it has); the
 * chain's next was refused for room on the pass chain_ends counts (it tries again a pass later) */
#define CORE_MEM_SAY 1u
#define CORE_MEM_OWED 2u
#define CORE_MEM_HELD 4u
enum { CORE_PRG_IN = 1, CORE_PRG_OUT = 2 };   /* core_t.prg (settings_t.prg): PRG CHG OFF, IN, OUT, BOTH */
#define CORE_PRG_CHAN 15u             /* program changes go out on channel 16: no track's own (a new track's is 1 ..
                                       * 12), so no synth a MIDI track plays has its patch changed by a pattern */
#define CORE_MNOTES 16u               /* a MIDI track's notes held at once that keep their own transposition */
#define CORE_BEND_BLOCKS 2u           /* a MIDI track's pitch bend follows its LFO every this many blocks (11.6 ms) */
/* CPU MODE (the device's setting, store/settings.h; docs/DESIGN.md § Render): POWER runs the mix's tail (core/mix.h)
 * a block late on the second core (+5.8 ms on everything heard); LOW LAT runs it in the block, on the first */
enum { CORE_CPU_POWER, CORE_CPU_LOWLAT };

typedef struct {
    uint32_t (*lock)(void);           /* hold the render off (plat_lock); NULL in the tests */
    void (*unlock)(uint32_t f);
    void (*midi)(uint32_t pkt);       /* a USB-MIDI packet out to USB and BLE (render or main loop) */
    /* the second core (docs/DESIGN.md § Render; plat_cpu2_*): NULL, or cpu2_on 0, is one core */
    int (*cpu2_on)(void);             /* it takes jobs now (plat_cpu2_on) */
    int (*cpu2_run)(void (*fn)(uint32_t), uint32_t arg);   /* 1: it has fn(arg); 0: do it here */
    int (*cpu2_wait)(void);           /* 0: done; -1: it was given up and the job dropped: do it here */
    uint32_t (*ticks)(void);          /* a free-running clock (plat_ticks, read by the first core only) to time the
                                       * job; NULL: not timed */
} core_hooks_t;

/* the render's sums for the governor's correction (core_govern): blocks, each core's raw estimate (per mille), the
 * first core's wait for the second (ticks); over the blocks the first core waited (the job's time then exact:
 * core_render), the job's ticks and the second core's estimate; and over the blocks split and on the clock (0.2.9),
 * the first core's parallel part (the block's start to its wait, ticks) and that part's estimate (mix_t.pre_pm) */
typedef struct {
    volatile uint32_t n, est[2], wait, jobn, job, jest, pren, pre, pest;
    volatile uint32_t mute;           /* muted blocks (the debt valve): a window with one in it is no reading (the
                                       * platform's load averaged them in, the estimate has none of them) */
} core_acc_t;

/* The debt valve (0.2.13; docs/DESIGN.md § CPU budget): the governor's estimate may be wrong, the clock is not. On
 * the device the audio interrupt renders a block every half of its buffer; a render that ends after the next half
 * is due is entered again at once, so while renders keep running long the main loop gets no time at all: no
 * screen, no keys, no USB, and no watchdog feed (fm1-base resets the FM-1 after about 8 s: 0.2.12 with a project
 * far over the machine). The valve keeps each render's time on the clock (hk.ticks) as a debt, per mille of a block:
 * debt = max(0, debt + the render's time - CORE_BLOCK_PM): what the renders are behind, 0 exactly when the main
 * loop runs again; and "run", the blocks in a row with a debt. From them, after each block:
 *   FAST  debt >= CORE_DEBT_FAST, or run >= CORE_RUN_FAST: an eighth of the debt is to come back a block; what the
 *         steady block's own margin under the budget does not give of that is stolen (vpool_cut: released first,
 *         then the oldest held, either group; up to CORE_FAST_VOICES a block). A steady block at the governor's
 *         line gives 80, so a chord block's planned debt (mix.h MIX_CHORD_PM: 540) repays itself and costs no
 *         voice; 16 blocks (93 ms) is the longest the main loop goes without time before the valve looks
 *   DEEP  debt >= CORE_DEBT_DEEP (the block render-ahead absorbs is used up: a dropout now): voices stolen until
 *         the steady block is down to CORE_DEEP_PM (half a block: the debt gone in two or three blocks)
 *   MUTE  debt >= CORE_DEBT_MUTE, or run >= CORE_RUN_MUTE (0.37 s without the main loop): stealing did not help
 *         (nothing left to steal: the load is the FX, or the estimate is far out). This block's output fades to
 *         silence, every voice ends, and for CORE_MUTE_BLOCKS the render runs the sequencer and MIDI out only (no
 *         voices, inserts, sends or master: a block of a few per cent), then plays on from there (new notes; the
 *         first block fades in). The hold doubles each time it comes again within CORE_MUTE_CALM (to
 *         CORE_MUTE_MAX), so a project the machine cannot play leaves the main loop most of the time whatever it
 *         holds. A measure, not an estimate: it works the same on one core, in POWER and when nothing is shed
 *         (mix_t.noshed, the bench's livex: FAST and DEEP off, the mute armed).
 * Armed (on) by the app on the device and by the tests; off, nothing is measured (the host's clock is the
 * computer's: a block there takes a hundredth of the device's, and a stall of the process is not the render's) */
#define CORE_BLOCK_PM 960u            /* a render's budget: the block less the platform's own around it (the output
                                       * stage and the copy: about 20 per mille, docs/CPU-STATUS.md) and a little
                                       * for the main loop */
#define CORE_DEBT_FAST 600u
#define CORE_DEBT_DEEP 1000u
#define CORE_DEBT_MUTE 2000u
#define CORE_DEBT_MAX 4000u           /* (the debt's cap: what is dropped is not owed) */
#define CORE_RUN_FAST 16u
#define CORE_RUN_MUTE 64u
#define CORE_FAST_VOICES 4u
#define CORE_DEEP_PM 500u
#define CORE_MUTE_BLOCKS 43u          /* 0.25 s */
#define CORE_MUTE_MAX 344u            /* 2 s */
#define CORE_MUTE_CALM 689u           /* 4 s */
typedef struct {
    uint8_t on;                       /* armed */
    uint8_t fadein;                   /* render: the next block fades in (the first after a mute) */
    uint16_t debt, run;               /* render: above */
    uint16_t hold;                    /* render: blocks left of a mute */
    uint16_t next;                    /* render: the last mute's length (the next one's doubles it) */
    uint16_t calm;                    /* render: blocks since the last mute ended */
    /* render -> the UI's log, the bench, tests */
    volatile uint16_t debt_max;       /* the highest debt since it was last zeroed */
    volatile uint32_t fast, deep;     /* voices stolen at each step */
    volatile uint32_t mutes;          /* mutes begun */
} core_valve_t;

/* the split's units of tracks (voice/pool.h vpool_units) as the last walk left them, with what they hold for: each
 * track's engine and FOLLOW link; stale: a voice of an engine its track has left still sounds (core.c split_units) */
typedef struct {
    uint8_t unit[GROOVE_TRACKS], cls[GROOVE_TRACKS], eng[GROOVE_TRACKS], link[GROOVE_TRACKS];
    uint8_t ok, stale, rsv[2];
} core_units_t;

/* MIDI out held back (0.2.14; docs/DESIGN.md § Render "what moves later"). The render sends a block's MIDI as it
 * renders it, and the block is heard later: one block with the old output path, two with fm1-base's render-ahead.
 * So with render-ahead the MIDI of a block waits one block (hold: GROOVE_BLOCK frames, the app's; 0 in the export
 * and the unit fixtures), and MIDI against the sound is where 0.2.10 had it. CLK OFS (core_t.clk_ofs, ms) adds to
 * the wait while the clock is INT (+ later; - earlier, as far as the hold goes: nothing is sent before its block
 * is rendered). Each packet (notes, note-offs, CCs, bends, clock, start, stop: everything hk.midi sends) carries
 * its due frame (its place in its block + the wait) and leaves at the end of the render whose block holds that
 * frame, in the order it was queued: with a whole block's wait that is "the block after", and a wait of some ms
 * moves the mean by that much though a packet still leaves on a block's edge (the platform sends between renders).
 * Full (a wait of 50 ms under a storm of notes): the oldest goes early, in order; nothing is dropped. No wait and
 * nothing queued: sent at once, as before. The queue empties as the render runs on (stopped, muted by the debt
 * valve: mute_block runs it too); a load sends what is left first (core_reload), so no note-off is lost */
#define CORE_MQ 96u
typedef struct {
    uint32_t pkt[CORE_MQ];
    uint16_t due[CORE_MQ];            /* on now's clock, wrapping (compared within half its range) */
    uint16_t r, w;                    /* packets sent and queued, wrapping: w - r wait */
    uint16_t now;                     /* the block's first frame, wrapping */
    uint16_t delay;                   /* this block's wait, frames (the hold and CLK OFS) */
    uint16_t hold;                    /* the app's: the output path's extra block, frames (0: none) */
    uint16_t rsv;
    volatile uint32_t early;          /* packets that left before their frame (the queue was full) */
} core_mq_t;
#define CORE_CLK_OFS_MAX 50           /* CLK OFS's range, +- ms */

enum { CLIP_NONE, CLIP_STEP, CLIP_PAGE, CLIP_PATTERN };

/* The render's stage profile (0.2.6, docs/REMOTE.md § Telemetry, docs/DESIGN.md § CPU budget): every block, on the
 * device's clock (hk.ticks; none: all 0), each stage's ticks; per window (the main loop's quarter second) their sums
 * and the worst block's. The first core's: the output's clear and mix_begin, the sequencer, the split (DUCK / RING
 * keys, the balancer, the job's hand-over call), the events' dispatch, its voices, its tracks (post hooks, inserts),
 * the wait for the second, the faders, then the tail's sends (with the MASTER's send punch-ins and the slots' values),
 * the master's punch-ins, the master chain (slots, EQ, COMP, LIMITER, meter), the click, a stashed tail run here (POWER
 * when no job took it) and the whole block. The second core's job: its hand-over (core_render's call to the job's
 * first instruction), voices, tracks, the stashed tail, the whole job. A refused or dropped job's work counts on the
 * first core's voices and tracks */
enum { CP_BEGIN, CP_SEQ, CP_SPLIT, CP_DISPATCH, CP_VOICES, CP_TRACKS, CP_WAIT, CP_FADERS, CP_SENDS, CP_PINS, CP_MASTER,
       CP_CLICK, CP_TAIL1, CP_TOTAL, CP_J_HAND, CP_J_VOICES, CP_J_TRACKS, CP_J_TAIL, CP_J_TOTAL, CP_N };
#define CP_CORE1 14u                  /* the first core's stages: CP_BEGIN .. CP_TOTAL */
#define CORE_T(c) ((c)->hk.ticks ? (c)->hk.ticks() : 0u)
typedef struct {
    uint32_t n;                       /* blocks */
    uint32_t sum[CP_N], max[CP_N];    /* ticks: summed, the worst block's */
    /* each track's voices (0.2.7, voice/pool.h trk_tk: on either core): ticks summed and the worst block's, voices
     * sounding summed over the blocks and the most */
    uint32_t trk_sum[GROOVE_TRACKS], trk_max[GROOVE_TRACKS], vsum[GROOVE_TRACKS];
    uint8_t vmax[GROOVE_TRACKS];
} core_prof_win_t;
typedef struct {
    uint32_t blk[CP_N];               /* render: this block's (the first core's; the job's below until the wait) */
    uint32_t pad[8];                  /* (the job's words on a cache line of their own) */
    uint32_t job[CP_N - CP_CORE1];    /* the second core's job: CP_J_HAND .. CP_J_TOTAL */
    uint32_t pad2[8];
    uint32_t t_run;                   /* the first core's clock at the job's hand-over call */
    core_prof_win_t win;              /* render: the window so far */
    core_prof_win_t out;              /* the last window handed over (render writes it at a take) */
    volatile uint8_t take;            /* main loop 1: hand the window over; render 0: out holds it */
    volatile uint8_t seq;             /* windows handed over (wrapping) */
    uint8_t rsv[2];
} core_prof_t;

typedef struct core {
    project_t *prj;
    pattern_t *slot[2];
    uint8_t *undo, *clip;             /* GROOVE_UNDO_BYTES each (word aligned) */
    core_hooks_t hk;
    seq_t seq;
    const seq_ev_t *ev;               /* this block's events, in place at the seq's queue head (seq_block_view:
                                       * blk_ev of them, good until the render's next seq call) */
    vpool_t vp;                       /* the voices (voice/pool.h) */
    mix_t mix;                        /* the inserts, sends, master and punch-ins (core/mix.h) */
    void *fxmem;                      /* the FX lines (MIX_MEM_BYTES) and the block buffers: core_attach */
    uint32_t fxbytes;
    mix_bufs_t *bufs;
    uint8_t sfx_at[FXP_COUNT];        /* step-FX record (main loop): the step each held punch-in went on (0xFF) */
    uint32_t sfx_t0[FXP_COUNT];       /* .. and the seq's frame count at its press */
    /* main loop */
    uint8_t pat_cur, pat_queued;      /* the pattern playing, the one queued (CORE_NONE) */
    /* the pattern chain (prj->chain, 0.2.21; core_poll runs it): the entry playing (CORE_NONE: not followed:
     * stopped, or CHAIN off; CORE_CHAIN_PAUSED: a pattern it does not hold was picked), the entry the armed
     * hand-over is (CORE_NONE: none of the chain's), seq.ends when a pattern that follows itself was armed */
    uint8_t chain_pos, chain_to, chain_ends;
    uint8_t pc_quiet;                 /* a pattern + 1 a program change in picked: its start is not sent back */
    uint8_t clip_kind, clip_track;
    uint8_t undo_whole;               /* the edit after the undo's snapshot replaced the whole pattern (CLEAR
                                       * PATTERN, a pattern's paste): UNDO brings its mutes back too (§ Mutes) */
    uint16_t undo_len, clip_len;
    uint8_t gen_pend;                 /* a GEN preview (nav.c) is pending, the undo's snapshot its base: UNDO, a pick
                                       * or a hand-over takes it back (core_gen_back); any other edit's mark keeps it */
    uint8_t rec_lane, rec_step;       /* live record: the last step written, and when */
    uint32_t rec_gstep;
    uint32_t rec_at;                  /* .. its frame (seq_t.frames): STRUM's join records onto that step */
    uint8_t arec_on, arec_track, arec_step;   /* live record of a fast arp: the step its run went on */
    uint8_t mem;                      /* the bank's room (0.3.6; CORE_MEM_*: core_poll, core_take_full) */
    /* the patterns' sound sets (0.4.0, seq/sset.h; docs/DESIGN.md § The pattern's sounds). prj's sound fields are
     * the playing pattern's set. stage: a head with the queued pattern's set; at the hand-over the render exchanges
     * the two (stage_on 1 -> 0) and the stage then holds the set of the pattern left, for core_poll to put in the
     * bank. defs: the default set (an empty pattern's) */
    project_t *stage, *defs;
    volatile uint8_t stage_on;        /* main loop 1: the stage's set takes over with the queued pattern; render 0 */
    uint8_t q_set;                    /* the pattern queued has a set of its own (the stage's): stage_on as queued */
    uint8_t legacy;                   /* the bank holds patterns from before 0.4.0 it had no room to give sounds:
                                       * they play with the sounds at hand and are written as that firmware's */
    uint16_t rel_moved, rel_dropped;  /* the last load's release carry-over (0.5.0, core.c old_migrate): locks moved
                                       * to REL, locks dropped (a step whose STRINGS MODE is locked: which release
                                       * it had is not known); app.c logs them */
    volatile uint8_t set_gen;         /* times the working set was replaced whole (wraps): the UI follows it */
    uint8_t undo_set;                 /* the undo's snapshot has the sounds behind it (a pattern's paste) */
    volatile uint8_t set_hold;        /* main loop 1: a knob's turn is being worked out from the working set's values
                                       * (read, stepped, written back): the render's hand-over of the sounds waits
                                       * for the next block, so no value read from one pattern's set is written into
                                       * another's (the app sets it round nav_turn; the hold is the turn's few
                                       * microseconds, the wait a block at most a turn) */
    uint16_t undo_slen, clip_slen;    /* .. their bytes; the clipboard's pattern's sounds' (0: the default set) */
    int32_t arec_tick0;               /* .. and that run's first note (1/24 steps in the track's loop) */
    /* the render's view of the main loop's choices */
    volatile uint8_t sel_track;       /* MIDI in plays it */
    /* program change (0.2.21): PRG CHG, the device's (CORE_PRG_*: main loop -> render); one in, pattern + 1
     * (render -> main loop: core_take_pc); the render's: the pattern last told out, the slot last seen playing */
    volatile uint8_t prg, pc_in;
    uint8_t pc_at, pc_slot;
    uint8_t pc_pat[2];                /* the pattern queued into each slot (main loop, before the queue request): the
                                       * render reads the one that took over, on its first step */
    volatile uint8_t sel_sound;
    /* MIDI notes in, for the main loop to record (render writes rin, main reads) */
    volatile uint32_t rin[16];
    volatile uint8_t rin_w;
    uint8_t rin_r;
    /* counters (tests, the screen) */
    volatile uint32_t int_notes, midi_notes, midi_ccs, midi_bends;
    /* a MIDI track's tuning (render: docs/DESIGN.md § Tracks): each sounding note as played and as sent (its note-off
     * goes to the note it went out as: PITCH may move meanwhile; 0xFF free), the bend last sent (8192: centred) */
    uint8_t mnote[GROOVE_TRACKS][CORE_MNOTES][2];
    uint8_t mchan[GROOVE_TRACKS];     /* .. and the channel the track's last note went out on (0xFF: none yet): its
                                       * note-offs go there (CHAN may move meanwhile), and a reload's (0.2.18) */
    uint16_t mbend[GROOVE_TRACKS];
    uint8_t mbend_blk, rsv_m[3];
    /* the render split (core_render): this block's frames and events, whether group 1 went to the second core */
    uint32_t blk_n, blk_ev;
    uint8_t split, rsv_s;
    volatile uint8_t cpu_mode;        /* main loop -> render: CORE_CPU_* (core_init: LOW LAT, the export's and tests') */
    /* CLK OFS (0.2.14), the device's setting, ms, -CORE_CLK_OFS_MAX .. +: INT clock: the FM-1's MIDI out against
     * its sound (+ later; - earlier down to the hold: core_mq_t); EXT clock: its steps against the clock in (+
     * later, - earlier down to half a step: seq_t.ext_ofs) */
    volatile int8_t clk_ofs;
    core_mq_t mq;                     /* render: MIDI out held back (above) */
    uint8_t pmode;                    /* render: the mode this block runs in (cpu_mode read once at its start) */
    uint8_t rsv_p[2];
    int16_t bias;                     /* the split's trim from the legs' timing, per mille of a block: what the
                                       * first core's leg takes over its estimate, against the job's (+ moves work
                                       * to the second core, - back) */
    int32_t split_d;                  /* render: the legs' estimated difference this block (first core's less the
                                       * job's, the trim in it), per mille */
    uint32_t split_sum;               /* .. and their sum */
    core_units_t units;               /* render: the split's units, kept while nothing changes them */
    /* render: this block's note-ons as the admission counted them (core.c core_split, 0.2.13), per mille: their own
     * cost on each leg, raw (one core: [0]; the governor's sums take it); the block's path at the measured ratios
     * without them and with them (the valve's share of a late block that is the notes'); and their own cost a block
     * on the path, averaged over 64 blocks, x 16 (the steady line counts it: a dense passage has it every block) */
    uint16_t non_pm[2];
    uint16_t adm_st, adm_ch;
    uint16_t non_avg;
    volatile uint32_t admits;         /* voices the admission stole (of vpool_t.cuts) */
    core_valve_t vlv;                 /* the debt valve (above) */
    volatile uint32_t jobs2;          /* blocks group 1 rendered on the second core */
    volatile uint32_t redo2;          /* .. it would not take, or dropped: rendered here instead */
    volatile uint32_t job_ticks;      /* the last job's time on the second core at most (hk.ticks units; 0: none) */
    volatile uint32_t wait_ticks;     /* .. of it, the first core's wait for it (0: it was done first) */
    /* the governor's correction (core/govern.h): the main loop's ratios, which the render's shedding and split
     * scale their estimate by; and the render's running sums the main loop takes them from (core_govern) */
    gov_t gov;
    core_acc_t acc;                   /* render: summed since boot (wrapping) */
    core_acc_t acc_seen;              /* main loop: the sums at its last look */
    core_prof_t prof;                 /* the stage profile (above) */
} core_t;

void core_register_params(void);      /* the registry from scratch: the engines', the mixer's, the kit's */
void core_init(core_t *c, project_t *prj, pattern_t *a, pattern_t *b, uint8_t *undo, uint8_t *clip,
               const core_hooks_t *hk);
void core_demo(core_t *c);            /* a starter beat in pattern 1 (a fresh project) */
/* after the project was replaced whole (a load: stopped, the render held off by the app): the core from scratch on
 * the same buffers, the playing pattern unpacked, the saved mutes and solos back */
void core_reload(core_t *c);
void core_store_mutes(core_t *c);     /* the mutes and solos into the project (before a save) */
/* MUTES (docs/DESIGN.md § Mutes): MM_PROJECT or MM_PATTERN. To PATTERN: the mutes on now become the playing
 * pattern's; to PROJECT: they stay as the project's set, the patterns' own kept as they are */
void core_set_mutes(core_t *c, uint32_t mode);
/* the FX memory (MIX_MEM_BYTES, word aligned: the pool) and the mix's block buffers (.bss): after core_init, once;
 * a core_reload keeps them. Without them the render outputs silence */
void core_attach(core_t *c, void *fxmem, uint32_t bytes, mix_bufs_t *bufs);
void core_overload(core_t *c);
/* what the MIDI hold still has, sent now, in order (stopped, the render held off: before the core is rebuilt; the
 * bench, before it takes MIDI out away) */
void core_midi_flush(core_t *c);
/* main loop, a few times a second: the governor's correction (core/govern.h) from the measured load (cpu_pct: the
 * platform's, core 1's whole time in the render, the wait for core 2 included) against the render's estimate since the
 * last call, dt seconds apart; fed only while playing (stopped: the ratios hold) */
void core_govern(core_t *c, uint32_t cpu_pct, float dt, int playing);        /* the platform: the last render ran long (the governor sheds voices) */
/* punch-ins (main loop): a key held down / let go; while REC is on and playing they go into the step-FX lane */
void core_punch(core_t *c, uint32_t id, int on, int rec);
/* a punch-in's value k (fx/fx.h FXP_PARAMS) to raw: into the project (saved with it), and live if it sounds */
void core_pin_value(core_t *c, uint32_t id, uint32_t k, int32_t raw);
int32_t core_pin_raw(const core_t *c, uint32_t id, uint32_t k);
/* track 12: the master's. 0; -2: the bank has no room for its patterns' locks under the new type's ids (MEMORY
 * FULL: nothing changed, as core_set_engine) */
int core_set_insert(core_t *c, uint32_t track, uint32_t slot, uint32_t type);
void core_sfx_clear(core_t *c);       /* the playing pattern's step-FX lane emptied (the lane's punch-ins let go) */
/* the step-FX lane editor (docs/DESIGN.md § Punch-in and step FX; nav: FX layer + SEQ). Steps are the pattern's
 * (0..63, on its master length). core_sfx_find: the step whose entry of punch-in id plays at step (it starts there,
 * or the nearest one of id before it lasts over it), -1 none. core_sfx_put: an entry (id, len quarter steps, values;
 * NULL: the project's) at step, the one there replaced, the entries of id it now lasts over taken out (the render
 * held off). core_sfx_del: the entry at step out. core_sfx_value: its value k (raw), the bytes raw - min.
 * core_sfx_cover: masks of 16 steps from step0 that an entry of id plays over (mine) and another one (other) */
int core_sfx_find(const core_t *c, uint32_t id, uint32_t step);
void core_sfx_put(core_t *c, uint32_t step, uint32_t id, uint32_t len, const uint8_t *v);
void core_sfx_del(core_t *c, uint32_t step);
void core_sfx_value(core_t *c, uint32_t step, uint32_t k, int32_t raw);
void core_sfx_cover(const core_t *c, uint32_t id, uint32_t step0, uint16_t *mine, uint16_t *other);
uint32_t core_lock(core_t *c);        /* the render held off around a multi-field edit (a preset applied) */
void core_unlock(core_t *c, uint32_t f);

/* render */
void core_render(core_t *c, float *l, float *r, uint32_t n);
/* the last block's voice events (the render's, after core_render: the bench's live rows, 0.2.10): note-ons of the
 * first core's group and the second's, then note-offs likewise (one core: all in the first) */
void core_block_events(const core_t *c, uint8_t n[4]);
void core_midi_in(core_t *c, uint32_t pkt);
/* the render's, after each block of the sequencer: a queued pattern's sounds take over on its first step (core_render
 * does it itself; a harness that runs seq_block alone calls it after each) */
void core_sets_take(core_t *c);

/* main loop */
pattern_t *core_pat(core_t *c);       /* the pattern being played and edited */
/* every frame: a queued pattern that took over gets the old one committed, the chain's next is armed. No room in the
 * bank (0.3.6) loses nothing: the chain waits on its pattern, a pattern left that outgrew the bank after it was
 * queued stays in the spare slot, queued to come back; either way core_take_full says so once */
void core_poll(core_t *c);
int core_take_full(core_t *c);        /* 1 once: MEMORY FULL to say (core_poll's, a remap's) */
/* 0 now, 1 queued, -1 refused (no room in the bank for the pattern playing as it is: it stays, stopped or playing,
 * and what was queued stays queued) */
int core_pick_pattern(core_t *c, uint32_t idx);
void core_chain_changed(core_t *c);   /* prj->chain was edited: a running chain arms its next entry anew */
uint32_t core_picked(const core_t *c);   /* the pattern PRESETS stands on: one queued by hand, else the one playing
                                          * (a running chain's own queued next is not a pick) */
int core_take_pc(core_t *c);          /* a program change in: the pattern it asks for (-1: none); it stays quiet out */
int core_commit(core_t *c);           /* the playing pattern and its sounds into the bank (and one waiting in the spare slot for
                                       * room, CORE_MEM_OWED): 0, -1 no room */
void core_play(core_t *c);            /* toggle; from stopped with REC armed (core_set_rec): the count-in first */
void core_set_rec(core_t *c, int on); /* REC armed: the count-in and CK_REC's click follow it */
uint32_t core_count_beat(const core_t *c);   /* a count-in runs: the beats left (1 the last), else 0 */
/* the count-in's beats in all (COUNT-IN bars of the selected pattern's signature); *bar (NULL: not wanted): a bar's */
uint32_t core_count_beats(const core_t *c, uint32_t *bar);
void core_set_bpm(core_t *c, int32_t bpm);
void core_toggle_mute(core_t *c, uint32_t track);   /* at once (no MUTE TIMING: the app's and the tests') */
void core_toggle_solo(core_t *c, uint32_t track);
/* a mute or solo tapped (docs/DESIGN.md § Mutes): word SM_* (seq/seq.h), bit; at MUTE TIMING, inv (SEQ held): the
 * opposite for this tap (NOW: waits for the pattern's start; NEXT BAR or PATTERN START: now). A change still waiting
 * is cancelled instead. Stopped: at once. CORE_MT_NOW (or the next step), CORE_MT_QUEUED, CORE_MT_CANCEL */
enum { CORE_MT_NOW, CORE_MT_QUEUED, CORE_MT_CANCEL };
int core_mute_tap(core_t *c, uint32_t word, uint32_t bit, int inv);
uint32_t core_mute_view(const core_t *c, uint32_t word);   /* what to show: what plays, a change at once as done */
uint32_t core_mute_waiting(const core_t *c, uint32_t word);   /* the bits whose change waits for its boundary */
uint32_t core_lane(const core_t *c, uint32_t track, uint32_t sound);
void core_live(core_t *c, uint32_t track, uint32_t sound, uint32_t note, uint32_t vel);   /* vel 0: off */
/* a note held into (vel 0: let go from) the track's live arp, which the render plays (docs § Live chords and arp) */
/* .. note k (0: the lowest) of a live chord of n notes on a melodic track, sent in a row from k = 0: the track's
 * STRUM places each (seq.h seq_live_chord). Its note-offs: core_live */
void core_live_chord(core_t *c, uint32_t track, uint32_t note, uint32_t vel, uint32_t k, uint32_t n);
void core_live_arp(core_t *c, uint32_t track, uint32_t note, uint32_t vel);
/* -1: no kit slot left. 0.4.0: the engine is the playing pattern's own (seq/sset.h), so only that pattern's locks
 * move and no other pattern is touched. -2 only in a bank of patterns from before 0.4.0 that could not be given
 * sounds yet (core_t.legacy: they all play with this one set, as 0.3.6 had it): no room for their locks under the
 * new engine's ids (MEMORY FULL; checked before anything changes: nothing did). A new engine (or an insert's new type,
 * core_set_insert) remaps the track's LFO DESTs and its
 * locks by name (core.c remap_id; docs/DESIGN.md § Per-track voice chain); UNDO's snapshot goes when locks moved */
int core_set_engine(core_t *c, uint32_t track, uint32_t engine);
/* The edit-time CPU warning (docs/DESIGN.md § CPU budget): the fixed cost of the project's FX (every sounding track's
 * post hook, inserts and fader at their types' figures, the send buses if any track sends, the master chain and its
 * slots, the machine) on the render's model (0.2.9): the tracks dealt as the split would between the first core's
 * parallel part (the machine) and the second core's job (POWER: the sends and the master in it), then the first
 * core's serial part after the join (the faders; LOW LAT: the sends and the master) on both, each part at its
 * measured ratio: pm[0] the path through the first core's part, pm[1] through the job (per mille; one core: all in
 * pm[0], pm[1] 0). With a change in view: track t's insert slot (0, 1; t GROOVE_TRACKS: the master's) at type value,
 * or (slot -1) track t's engine at value; t CORE_NONE: as it is. core_cpu_high: either path over CORE_FIXED_HIGH_PM */
#define CORE_FIXED_HIGH_PM 700u
void core_fixed_pm(const core_t *c, uint32_t t, int32_t slot, int32_t value, uint32_t pm[2]);
int core_cpu_high(const core_t *c, uint32_t t, int32_t slot, int32_t value);
int core_set_kit_size(core_t *c, uint32_t track, uint32_t sounds);   /* a KIT's SIZE 11 / 22; -1 KIT SLOTS FULL */
/* the LFO destinations (DEST) a track offers now: the parameters its engine, inserts and (a KIT) its sound have, in
 * the picklist's order (TRACK's PITCH FINE RATE GRIT first, then ENGINE .. MIXER, a KIT's DRUM and KIT); grouped by
 * core_dest_group (CD_*: CORE_DEST_GROUPS' headings). A KIT track's DRUM / KIT id moves that parameter of each of its
 * sounds (the range of sound: the screen's); ids: PID_COUNT bytes */
enum { CD_TRACK, CD_ENGINE, CD_FILTER, CD_FENV, CD_AENV, CD_LFO1, CD_LFO2, CD_LFO3, CD_INS1, CD_INS2, CD_MIX, CD_DRUM,
       CD_KIT, CD_GROUPS };
extern const char *const CORE_DEST_GROUPS[CD_GROUPS];
uint32_t core_dest_group(uint32_t id);
int core_dest_ok(const project_t *p, uint32_t track, uint32_t sound, int32_t id);
uint32_t core_dests(const project_t *p, uint32_t track, uint32_t sound, uint8_t *ids);

/* edits of the playing pattern */
void core_undo_mark(core_t *c);       /* before an edit: what UNDO goes back to */
int core_undo(core_t *c);             /* 0 done, -1 nothing to undo */
void core_step_toggle(core_t *c, uint32_t track, uint32_t lane, uint32_t step, uint32_t vel);
/* what a held step's knob shows and a new lock starts from: the base, but for NOTE the step's own (lowest) note */
int32_t core_lock_base(core_t *c, uint32_t track, uint32_t lane, uint32_t step, uint32_t pid);
int core_lock_set(core_t *c, uint32_t lane, uint32_t step, uint32_t pid, int32_t v);
uint32_t core_lock_clear(core_t *c, uint32_t lane, int step, uint32_t pid);   /* step -1: the whole lane */
void core_copy_step(core_t *c, uint32_t lane, uint32_t step);
void core_copy_page(core_t *c, uint32_t track, uint32_t lane, uint32_t page);   /* a KIT: lane's section's 11 */
int core_copy_pattern(core_t *c);
/* -1 nothing / no fit; a page onto a KIT: lane's section */
int core_paste(core_t *c, uint32_t track, uint32_t lane, uint32_t step, uint32_t page);
/* DOUBLE (0.3.2: GLO's SCOPE): track GROOVE_TRACKS: every track of 32 steps or fewer, else that track. The tracks
 * doubled (0: none was 32 or fewer) */
uint32_t core_double(core_t *c, uint32_t track);
void core_clear_track(core_t *c, uint32_t track);
/* RESET ALL (HOME + black 11, stopped only, asked once; 0.3.11): the pattern in hand as one never used (steps, locks, step FX, the
 * tracks' LEN RESET SPEED and swings, 4/4, its own mutes), every mute and solo off, and every track's engine, sound,
 * mixer strip, inserts and LFOs, the live chords and arps, the DELAY, the REVERB, the master chain, the punch-ins'
 * values and target and the lo-fi rates as a new project has them, and (0.4.0: the pattern's own too) the tempo, the
 * swing and the key: a pattern never used, no bytes in the bank. Kept: the other patterns with their own sounds, the
 * chain and the rest of what the project sets for playing and recording, the device's settings. No UNDO after it and nothing to PASTE (both held the old
 * engines' ids). 0; -2: no room in the bank for another pattern's locks under the new ids (the pattern is emptied,
 * the engines changed up to there) */
int core_reset_all(core_t *c);
/* the player's defaults (0.4.1, seq/udefs.h; docs/DESIGN.md § Player defaults), the device's: one set a process, kept
 * over a load. put: rec the record (UDEFS_BYTES; fixed here: udefs_fix), NULL none (the stock defaults again). 0;
 * -1 a queued pattern's sounds are waiting (stopped, nothing queued: never); -2 a version this firmware does not
 * know. From then on a pattern never used, RESET ALL and core_udefs_new start from them */
int core_udefs_put(core_t *c, const uint8_t *rec);
const uint8_t *core_udefs(void);      /* the record in use, NULL: none */
void core_udefs_new(core_t *c);       /* a new project (project_defaults, then core_reload): the player's defaults on
                                       * it: what the project keeps, the first pattern's sounds, its LEN and time */
void core_clear_pattern(core_t *c);   /* every lane's steps, locks and the step-FX lane, the pattern's own mutes;
                                       * lengths, swings and the pattern's sounds kept */
/* the sound set of a pattern in the bank, for the tools and the tests: its kind (seq/sset.h SSK_*), in *bytes (NULL:
 * not wanted) the bytes its sounds take there, in *ref the pattern an SSK_REF names */
uint32_t core_set_kind(const core_t *c, uint32_t idx, uint32_t *bytes, uint32_t *ref);
void core_set_len(core_t *c, uint32_t track, uint32_t len);
void core_set_reset(core_t *c, uint32_t track, uint32_t reset);   /* RESET: 0 OFF, 1..128 (PTRACK_RESET_MAX) */
void core_set_route(core_t *c, uint32_t track, uint32_t route);   /* OUT: ROUTE_*; the notes sounding end first */
int core_pattern_empty(const core_t *c, uint32_t idx);
int core_dup_pattern(core_t *c);      /* the clipboard's pattern into the next empty one: its index; -1 none, -2 full */
void core_set_speed(core_t *c, uint32_t track, uint32_t speed);   /* SPEED: SPD_* (seq/pattern.h) */
/* LOCK (0.5.3, docs/DESIGN.md § Sequencer): on keeps the dice of the track's loop playing (the render's lk_cap; the
 * last loop heard when stopped, the first loop's before anything played) as its seed, from its next loop on; off
 * lets its dice roll fresh at once (the seed goes). core_lock_seed: the seed LOCK turned on now takes */
void core_set_lock(core_t *c, uint32_t track, int on);
uint32_t core_lock_seed(const core_t *c, uint32_t track);
/* the pattern's time signature (BEATS 1..16, UNIT SIG_*): the tracks' LENs and RESETs of whole bars keep their bar
 * count (pattern_set_sig). The caller marks the undo first */
void core_set_sig(core_t *c, uint32_t beats, uint32_t unit);
/* COND (0.5.5, docs/DESIGN.md § Chord follow and the conductor): the playing pattern's conductor's chord i set to
 * root (0..11), type (CHD_*, never OFF), len (4..64 steps in fours); i at the count adds one after the last (-1: full,
 * or past it). core_cnd_del removes chord i, the ones after it closing up */
int core_cnd_set(core_t *c, uint32_t i, uint32_t root, uint32_t type, uint32_t len);
void core_cnd_del(core_t *c, uint32_t i);
/* the project's grid + strength on the track's trigs (every lane of a KIT), with their data and p-locks; steps: only
 * those (nsteps 0: all). The trigs moved, -1 the grid is OFF (nothing done) */
int core_quantize(core_t *c, uint32_t track, const uint8_t *steps, uint32_t nsteps);
/* a GEN tool (seq/gen.h, EDIT's GEN banks) on lane (the track's, or its kit sound's) over the track's LEN, with the
 * track's note, the project's SCALE and KEY; MAP and BREAK on their parts' lanes (core_gen_parts). The caller marks
 * the undo first. gen_run's answer: 0 nothing, 1 done, 2 LEARN played LOOP */
int core_gen(core_t *c, uint32_t track, uint32_t lane, gen_t *g);
/* MAP's and BREAK's lane for each part (to[GP_*], GROOVE_LANES: none) with lane selected; the selected lane's part */
uint32_t core_gen_parts(const core_t *c, uint32_t track, uint32_t lane, uint8_t *to);
/* a pending GEN preview taken back (the pattern as before it): 1 done, 0 none pending */
int core_gen_back(core_t *c);
/* live record: a note at the playing position of the track (quantised, or with micro-timing) -> its step */
int core_record(core_t *c, uint32_t track, uint32_t sound, uint32_t note, uint32_t vel);
void core_record_len(core_t *c, uint32_t lane, uint32_t step, uint32_t frames);   /* the note's length, held */
int core_rec_step(const core_t *c, uint32_t track);   /* the step a lock goes on while recording (nearest) */
int core_take_midi_note(core_t *c, uint32_t *note, uint32_t *vel);   /* a MIDI note in, for recording */
/* live record of the arp (main loop, each frame): the arp notes the render played while recording, each onto its
 * step (QUANT / STRENGTH) at GATE's length; a rate faster than a step (1/16T, 1/32) becomes one step's own arp (the
 * held notes as its chord, the mode, x1.5 / x2) as long as the run. The arp notes taken */
uint32_t core_record_arps(core_t *c);
