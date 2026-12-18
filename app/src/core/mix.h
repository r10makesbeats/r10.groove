/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The mix (docs/DESIGN.md § FX, § Mixer, § Render step 4): after the voices, per track and then for the whole.
 *
 *   voices ──> track t's mono buffer (a kit track's pair once a panned sound plays; a kit sound's own sends go
 *              straight to the buses)
 *   track t ─> [the engine's post hook: ENSEMBLE, ORGAN (engines/engine.h engine_post_t), stereo out] ─> INSERT 1 ─> INSERT 2 (mono; from a slot that widens, CHORUS, stereo) ─> [PUNCH-IN, its target]
 *           ─> LEVEL x PAN ─┬─> the master sum
 *                           ├─> x DLY SEND ─> the DELAY bus
 *                           └─> x REV SEND ─> the REVERB bus
 *   DELAY, REVERB (100 % wet) ─> into the master sum
 *   master sum ─> [PUNCH-IN, target MASTER] ─> master INSERT 1 ─> INSERT 2 ─> EQ ─> glue COMP ─> LIMITER
 *              ─> + the CLICK (the metronome: after the whole chain, no FX, no meter) ─> (the app: MASTER volume,
 *              the 24-bit conversion)
 *
 * The track values (inserts, LEVEL PAN DLY SEND REV SEND) are read live once a block: the base or a lock (a kit track:
 * any of its sounds' lanes with that lock active), plus the LFOs; the gains ramp across the block. A track with no
 * voice sounding and no insert awake costs nothing (an insert sleeps after 0.25 s under -90 dBFS in and out: fx.h
 * FXI_IDLE_FRAMES); a send bus whose input and return have been under -90 dBFS for 0.5 s is skipped. DUCK keys from fxi_duck_source: a track's or a kit sound's note-ons (TRIG; a kit sound in FOLLOW too),
 * or a track's audio (FOLLOW). The step-FX lane engages its punch-ins on their steps' grid frames.
 *
 * The two cores (0.2.4, docs/DESIGN.md § Render): the post hooks, the inserts and their meters run per group of tracks
 * (mix_tracks) on the core that rendered the group's voices; the faders (and the punch-ins on a track) after both, on
 * the first (mix_end). A FOLLOW DUCK keys from its source's buffer after the source's inserts if the source is a lower
 * track (before its fader: since 0.2.4), else before them; the split keeps the two on one core.
 *
 * The tail (0.2.5, CPU MODE): what follows the sum (the send punch-ins on the MASTER, the send buses, the master's
 * punch-ins, slots, EQ, COMP, LIMITER, its meter) runs on a mix_tail_t: one block's sum, send buses, timing and
 * master keys. LOW LAT: in mix_end, on the live buffers, as before. POWER: a block late on the second core: mix_end
 * stashes the block's sum and buses (mix_stash_t) and plays the last block's output; the next block's job runs the
 * stash's tail (mix_tail_job) beside its group's voices. The tail's core owns the send and master FX (and the
 * punch-ins while their target is the MASTER); the first core writes the stash only after the job is back.
 *
 * The sends a block behind, the faders in the legs (0.2.12, LOW LAT; docs/DESIGN.md § Render, § FX): what the first
 * core ran alone after the join was a third of a block on LOFI (faders 82, sends 135, master 119 per mille), and
 * serial work counts on both cores' paths. So in LOW LAT: each group's faders run in its own leg, right after its
 * tracks (mix_fade): the first core's into l, r and its set of send buses, the second's into a partial sum
 * (mix_bufs_t.st.l, r) and a set of its own, which the first core adds after the join. And the DELAY and REVERB run
 * a block behind, in the second core's job (mix_sends_job): on the block's merged send buses of the block before
 * (mix_snd_t: three sets of four buffers change roles a block: the stash the FX run on in place, the first group's,
 * the second's; no copy), their returns added to this block's sum before the master. The FX take the lag back out
 * (fx_send.c: the DELAY's echoes sound where they did, the REVERB's pre-delay is that much shorter). One core (no
 * second core, a job refused or dropped, the export, the host's tests): the same lag, the FX run by the first core.
 * POWER keeps its own path: the faders after the join, the whole tail (the sends in its block, no lag) a block late
 * in the job. The punch-ins' target track is faded after the join in either mode (the punch-ins are one machine,
 * fed by the block's events).
 *
 * Memory: the FX lines (MIX_MEM_BYTES, the pool on the device) and the block buffers (mix_bufs_t, 36 KB: .bss on
 * the device) are the app's, handed in by core_attach. The CPU estimate and its governor are here too. */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "../fx/fx.h"
#include "../voice/pool.h"
#include "../voice/cost_tables.h"

/* the tests' insert meter (mix_t.ins_gmin, the host's `expect insgainN`): two to four peak passes a block on every
 * track with an insert, for a number only the host's tests and tools read. Not in the device build (told from the
 * host's as groove.h tells it for GROOVE_AHEAD) */
#if defined(FM1B_BUILD) && !defined(PLAT_HOST) && !defined(__EMSCRIPTEN__)
#define MIX_INS_METER 0
#else
#define MIX_INS_METER 1
#endif

#define MIX_INS_SLOTS (2u * GROOVE_TRACKS + 2u)   /* every insert slot with a line: 24 tracks' and the master's 2 */
/* the FX lines, then each track's engine post-process block (engines/engine.h ENGINE_POST_BYTES: ENSEMBLE's
 * ensemble line, ORGAN's scanner; 12 x 568 B) */
#define MIX_POST_OFFSET (MIX_INS_SLOTS * FXI_MEM_BYTES + FXD_MEM_BYTES + FXR_MEM_BYTES + FXP_MEM_BYTES)
#define MIX_MEM_BYTES (MIX_POST_OFFSET + GROOVE_TRACKS * ENGINE_POST_BYTES)
#define MIX_SEND_IDLE 86u             /* blocks (0.5 s) of input and return under -90 dBFS: the bus is skipped */
#define MIX_BASE_PM CT_MIX_BASE_PM    /* the empty machine (seq, pool, mix), per mille (voice/cost_tables.h) */
#define MIX_FADER_PM CT_MIX_FADER_PM  /* a sounding track's fader, a block (the first core's serial part) */
/* The governor's two lines for a block's path (0.2.9: the longer of the cores' two parallel legs plus the first
 * core's serial part after the join; one core: its whole estimate), per mille of a block, at the measured ratios
 * (docs/DESIGN.md § CPU budget). MIX_CORE_PM: the steady path: over it the governor sheds released voices (mix_end)
 * and its admission steals before a block with new notes renders (core.c). MIX_CHORD_PM: one block with its
 * note-ons' own cost in it (cost_tables.h CT_NOTEON_*), which only the admission holds.
 * With render-ahead (GROOVE_AHEAD) a render may end up to a block late and nothing drops, so the steady line is what
 * pays a late block back: the render's budget is 960 (core.h CORE_BLOCK_PM: the block less the platform's output
 * stage), a steady block at 880 gives back 80, and a chord block at 1500 owes 540, repaid in 7 blocks (40 ms: a
 * sixteenth at 140 BPM is 18) and still 60 short of where the debt valve starts to steal (core.h CORE_DEBT_FAST).
 * Without it a late block is a dropout: the steady line as before 0.2.13, and a chord block may not pass the block */
#if GROOVE_AHEAD
#define MIX_CORE_PM 880u
#define MIX_CHORD_PM 1500u
#else
#define MIX_CORE_PM 850u
#define MIX_CHORD_PM 950u
#endif
#define MIX_METER_FALL 0.98673f       /* the meters' release: 20 dB a second, a 256-frame block's share */
#define MIX_OVER_BLOCKS 86u           /* display a measured overload for half a second */
#define MIX_SHED_BLOCKS 4u            /* force shedding for the first 23 ms after each report */
#define MIX_WARN_BLOCKS 43u           /* blocks (0.25 s) the CPU meter flashes after the governor stole or muted */
#define MIX_PEV 24u                   /* step-FX engages / releases in one block, at most */

typedef struct {
    float trk[GROOVE_TRACKS][GROOVE_BLOCK];      /* each track's mono (left) buffer */
    /* each track's right one: a kit track's pair, a melodic track's once it widens (a post hook, a slot), and the
     * fader's right output for the sends. One a track (0.2.4: the inserts run in the groups' jobs, the faders after
     * both on the first core, so a widened track holds its right side until then; before, one shared buffer) */
    float rt[GROOVE_TRACKS][GROOVE_BLOCK];
    float sa[2][GROOVE_BLOCK], sb[2][GROOVE_BLOCK];   /* the send buses (LOW LAT: one of the three sets, mix_snd_t) */
    float sh[2][GROOVE_BLOCK];        /* LOW LAT: the third set's bus B (its bus A: st.key; POWER: unused) */
    struct {                          /* CPU MODE POWER's stash: a block's tail inputs, copied (the second core runs
                                       * its tail while the first renders the next block into the live buffers).
                                       * LOW LAT (0.2.12): l, r the second group's partial sum, sa, sb and key sets
                                       * of send buses */
        float l[GROOVE_BLOCK], r[GROOVE_BLOCK];   /* the sum; the master's output once the tail ran */
        float sa[2][GROOVE_BLOCK], sb[2][GROOVE_BLOCK];
        float key[2][GROOVE_BLOCK];   /* a master FOLLOW DUCK's key track (faded) */
    } st;
} mix_bufs_t;

typedef struct { uint16_t at; uint8_t id, on, v[4]; } mix_pev_t;   /* v: the entry's values (raw - min) */

/* the master slots' keys from a block's notes (mix_note): RING KEY's last note (-1 none), DUCK TRIG's hit frames */
typedef struct { int16_t note; uint8_t nhit[2]; uint16_t hit[2][4]; } mix_mkey_t;

enum { MIX_ST_EMPTY, MIX_ST_PEND, MIX_ST_READY };   /* mix_tail_t.state */

/* a block's tail (above): its buffers (the live ones in LOW LAT, the stash's in POWER), the block's timing and the
 * work it carries (the punch-ins' engages when the MASTER is their target, the send punch-ins', the master keys) */
typedef struct {
    float *l, *r, *sa[2], *sb[2];
    const float *key[2];              /* each master slot's FOLLOW key (NULL: none this block) */
    fxp_send_t ps;                    /* the send punch-ins' work (a track their target; else the tail's own) */
    float spp, gpos;
    uint16_t n;
    uint8_t play, swing, tgt, pin_live, sends, npev;
    uint8_t state;                    /* POWER: EMPTY, PEND (its tail to run), READY (its output to play) */
    uint8_t bar;                      /* the block's bar in 16ths (seq_bar: the rates named in bars), with spp */
    uint8_t rsv[2];
    mix_pev_t pev[MIX_PEV];
    mix_mkey_t mk;
} mix_tail_t;

/* LOW LAT's send buses (0.2.12, above): three sets of four buffers (bus A left, right, bus B left, right), their
 * roles this block, and the block the stash holds for the send FX */
typedef struct {
    float *set[3][4];
    uint8_t is, iw[VPOOL_GROUPS];     /* the stash's set (the FX run on it in place: their returns), each group's */
    uint8_t pend;                     /* the stash holds a block to run (0: none yet, or POWER) */
    uint8_t sends;                    /* .. with something sent into it (0: nothing written: silence in; 2: zeroed) */
    volatile uint8_t ran;             /* this block's run is done (the job's, or the first core's when no job did) */
    volatile uint8_t wet;             /* .. and left a return to add: bit 0 the DELAY's, bit 1 the REVERB's */
    uint8_t job;                      /* .. on the second core (its estimate there) */
    uint16_t n;                       /* the stashed block's frames */
    volatile uint16_t pm;             /* the FX's cost the last run (per mille): the split's weight for the job */
    float spp;                        /* the stashed block's tempo (the DELAY's sync) */
    uint8_t bar, rsv[3];              /* .. and its bar in 16ths (the DELAY's 1 BAR) */
    fxp_send_t ps;                    /* .. and its send punch-ins' work (the FX's values under them) */
} mix_snd_t;

typedef struct {
    /* One aligned panel -> render word. Bits 0..7 type, 8..15 1 + track*2 + slot (0 off),
     * 16..23 sound set generation, bit 24 cancel on stop. The master follows the tracks. */
    volatile uint32_t audition;
    fxi_t ins[GROOVE_TRACKS][2];
    fxd_t dly;
    fxr_t rev;
    fxm_t mst;
    fxp_t pin;
    mix_bufs_t *buf;                  /* NULL: not attached (the render outputs silence) */
    vpool_bus_t bus;                  /* the voices' buffers (group 0's, and the whole when not split) */
    vpool_bus_t bus2;                 /* group 1's view of the same buffers (its own flags; core_render merges them) */
    float g[GROOVE_TRACKS][4];        /* the gains reached at the last block's end: L R, send A, send B */
    /* mix_tracks (each group's, on its core) -> mix_end: the tracks it ran, the ones it left stereo, its FX's cost */
    uint16_t live[VPOOL_GROUPS], wide[VPOOL_GROUPS];
    uint32_t fm_g[VPOOL_GROUPS];
    uint32_t fad_g[VPOOL_GROUPS];     /* each group's faders in its leg (LOW LAT: mix_fade), per mille */
    mix_snd_t snd;                    /* LOW LAT's send buses and the block the send FX run a block behind */
    uint8_t dry1;                     /* LOW LAT: the second group faded a track into its partial sum this block */
    uint32_t ducks;                   /* the tracks' slots that are a DUCK this block: bit 2 t + slot (mix_begin) */
    uint16_t trk_fx[GROOVE_TRACKS];   /* each track's post hook + inserts, per mille, its last block (the split) */
    uint16_t fx1_pm;                  /* the first core's own work at the last block's serial faders (POWER: every
                                       * sounding track's, MIX_FADER_PM each; LOW LAT: the punch-ins' target track's)
                                       * and the punch-ins on a track */
    /* the last block's estimate as the governor's model has it (mix_end, raw: before the ratios): the first core's
     * parallel part (its group's voices, tracks and, LOW LAT, faders; the machine) and its serial part after the join
     * (POWER: the faders; LOW LAT: the merge and the master, the sends when no job ran them); the second core's job
     * is core_pm[1] (LOW LAT: the send FX in it) */
    uint16_t pre_pm, ser_pm;
    uint16_t idle[2];                 /* blocks each send bus has been silent */
    uint8_t pin_tgt;                  /* the punch-ins' target this block (0 the master, 1..12 a track) */
    /* the export's (tools/render.c; 0 on the FM-1, mix_init): a bit per track that runs its whole chain but reaches
     * neither the master sum nor the sends (a stem of another track); no_master: the master chain (its punch-ins,
     * slots, EQ, COMP, LIMITER, the click) skipped, l and r the sum before it */
    uint16_t quiet;
    uint8_t no_master;
    uint8_t noshed;                   /* the bench's song rows (core/bench.h): the governor sheds nothing (0 in play) */
    void *post_mem[GROOVE_TRACKS];    /* each track's ENGINE_POST_BYTES (NULL: not attached) */
    uint8_t post_eng[GROOVE_TRACKS];  /* the engine whose post state a block holds (another: reset first); 0xFF none */
    uint8_t post_live[GROOVE_TRACKS]; /* the post still sounds (its tail runs on after the voices) */
    /* step FX (render) */
    uint32_t lane_on;                 /* punch-ins the lane engaged */
    int32_t lane_left[FXP_COUNT];     /* frames from this block's start to each one's release */
    mix_pev_t pev[MIX_PEV];
    uint8_t npev, rsv2[3];
    fxp_send_t ps;                    /* the send punch-ins' work this block on a track (fxp_sends, mix_end) */
    float throw_dry, throw_sum;      /* smoothed stereo energies before and after returns */
    float throw_peak, throw_gain;     /* MASTER send punch-ins, owned by the tail */
    mix_tail_t tl;                    /* the tail's block (LOW LAT: this one's; POWER: the last one's, stashed) */
    mix_mkey_t mk;                    /* this block's master keys so far (mix_note), until the tail takes them */
    uint32_t arm_req;                 /* the step-FX lane's pre-roll wish this block (mix_step; mix_end hands it on) */
    uint16_t tail_pm;                 /* the last tail's cost (per mille), on whichever core ran it */
    volatile uint16_t tail_c2;        /* the tail the second core's job ran this block (its cost; 0 none) */
    /* main loop -> render */
    volatile uint32_t key_on;         /* punch-ins held on the keys: the lane neither engages nor releases them */
    volatile uint8_t overload;        /* the platform's: the render ran over 90 % of its time */
    /* render -> UI, tests */
    volatile uint16_t fx_pm, total_pm;   /* the FX's estimated cost, and the whole render's (per mille of a core) */
    volatile uint16_t core_pm[2];     /* each core's share of the estimate (the second's 0 on one core) */
    volatile uint16_t path_pm;        /* the block's critical path at the measured ratios: the longer leg plus the
                                       * serial part (one core: the whole), what the governor holds to MIX_CORE_PM */
    volatile uint8_t cores;           /* the cores the last block ran on: 1 or 2 */
    volatile uint8_t over;            /* the estimate (or the platform) is over a core and nothing was left to shed */
    volatile uint8_t over_hold;       /* blocks the meter keeps flashing after an overload */
    volatile uint8_t warn;            /* blocks left of the meter's flash after a steal (admission, the debt valve)
                                       * or a mute (core.c): MIX_WARN_BLOCKS, counted down a block */
    float trk_peak[GROOVE_TRACKS];    /* each track's peak out (after its fader) since mix_meter_reset */
    float trk_lvl[GROOVE_TRACKS];     /* .. and now, for the mixer's meters (0.2.16): up at once with a block's peak,
                                       * down MIX_METER_FALL a block. The render's alone to write; the screen reads it
                                       * whenever it draws, so no block's peak is missed between two frames */
#if MIX_INS_METER
    float ins_gmin[GROOVE_TRACKS];    /* the lowest block's peak after the inserts / before them (1: untouched) */
#endif
    float send_in[2];                 /* each bus's input peak since mix_meter_reset */
    float out_peak;                   /* the master's peak (after the limiter) since mix_meter_reset */
    volatile uint32_t lane_hits;      /* punch-ins the step-FX lane engaged (tests) */
    struct {                          /* the click: a sine blip (a rotating phasor) under a fast decay */
        float c, s, kc, ks, env, dec;
        int32_t at;                   /* this block's frame it starts on (-1: none new) */
        volatile uint32_t hits;       /* clicks begun (tests) */
        float peak;                   /* its peak since mix_meter_reset */
    } click;
} mix_t;

struct core;
void mix_init(struct core *c);        /* the FX from scratch on the attached memory (boot, a load) */
void mix_begin(struct core *c, uint32_t n);   /* block start: the slots' live values, the buses cleared */
/* the debt valve's mute (core.c): nothing of the mix runs for some blocks. What a block hands the next is dropped
 * (POWER's stashed tail, LOW LAT's stashed sends and their returns, queued punch-in engages and master keys) and
 * the send buses rest, so the first block after it starts as after a load, the FX's own lines as they were */
void mix_hold(struct core *c);
/* a note-on: DUCK keys; a melodic lane's note (the track's) is RING KEY's. Every note of the block, before the voices
 * and the job (core_render): nothing writes a slot while the job runs. The master slots' keys are queued (mix_t.mk)
 * for the block's tail, which may run on the second core a block later (CPU MODE POWER) */
void mix_note(struct core *c, uint32_t track, uint32_t lane, uint32_t at, uint32_t note);
void mix_step(struct core *c, uint32_t ring, uint32_t at);   /* a grid step (EV_STEP): the step-FX lane */
/* group g's tracks (vpool_t.grp; one core: every track is group 0): each one's post hook, inserts and meter, in place
 * on its buffers, on the core that rendered its voices (the second core's job for group 1). It touches only its
 * group's tracks' buffers, slots and post blocks; every note's DUCK / RING keys came first (mix_note, before the job) */
void mix_tracks(struct core *c, uint32_t g, uint32_t n);
/* LOW LAT (0.2.12; POWER: nothing): group g's faders, after its tracks, on its core: each of its sounding tracks
 * but the punch-ins' target into the sum (g 0: l, r, the block's output so far; g 1: its partial sum, l and r not
 * read) and into its set of send buses */
void mix_fade(struct core *c, uint32_t g, float *l, float *r, uint32_t n);
/* LOW LAT's send FX on the stashed block (the block before's send buses), in place: the second core's job (job 1),
 * beside its group's voices; or the first core (job 0) when no job ran them (mix_end calls it then). Once a block */
void mix_sends_job(struct core *c, int job);
/* the split's buses (core_split, after vpool_split): the second group's view (bus2) from the first's, the send
 * buses' pointers only for the group with the kits (kit sounds' own sends write them): LOW LAT each group's own set */
void mix_split_buses(struct core *c, uint32_t kitg);
void mix_sends_rest(mix_t *m);        /* the send buses at rest: nothing stashed, both asleep (a load; the bench) */
/* after both groups (the first core): the punch-ins on a track, the faders, then the tail (above): LOW LAT this
 * block's into l, r; POWER (c->pmode) this block's stashed and the last one's output into l, r (the tail the job left
 * undone run here first), a switch of mode faded over a block. Then the click and the estimate */
void mix_end(struct core *c, float *l, float *r, uint32_t n);
/* the second core's job (after its group's tracks): the stashed tail, if one waits (POWER) */
void mix_tail_job(struct core *c);
/* the track whose audio a FOLLOW DUCK on track t keys from (0xFF none): the split keeps the two on one core */
uint32_t mix_duck_link(const struct core *c, uint32_t t);
void mix_click(struct core *c, uint32_t at, uint32_t accent);   /* EV_CLICK: a beat's click from frame at */
void mix_meter_reset(mix_t *m);
