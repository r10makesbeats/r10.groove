/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The mix (docs/DESIGN.md § FX, § Mixer, § Render step 4): after the voices, per track and then for the whole.
 *
 *   voices ──> track t's mono buffer (a kit track's pair once a panned sound plays; a kit sound's own sends go
 *              straight to the buses)
 *   track t ─> [the engine's post hook: ENSEMBLE, ORGAN (engines/engine.h engine_post_t), stereo out] ─> INSERT 1 ─> INSERT 2 (mono; from a slot that widens, CHORUS, stereo) ─> [PUNCH-IN, its target]
 *           ─> VOL x PAN ─┬─> the master sum
 *                         ├─> x SEND A ─> the DELAY bus
 *                         └─> x SEND B ─> the REVERB bus
 *   DELAY, REVERB (100 % wet) ─> into the master sum
 *   master sum ─> [PUNCH-IN, target MASTER] ─> master INSERT 1 ─> INSERT 2 ─> EQ ─> glue COMP ─> LIMITER
 *              ─> + the CLICK (the metronome: after the whole chain, no FX, no meter) ─> (the app: MASTER volume,
 *              the 24-bit conversion)
 *
 * The track values (inserts, VOL PAN SEND A SEND B) are read live once a block: the base or a lock (a kit track:
 * any of its sounds' lanes with that lock active), plus the LFOs; the gains ramp across the block. A track with no
 * voice sounding and no insert awake costs nothing (an insert sleeps after 0.25 s under -90 dBFS in and out: fx.h
 * FXI_IDLE_FRAMES); a send bus whose input and return have been under -90 dBFS for 0.5 s is skipped. DUCK keys from fxi_duck_source: a track's or a kit sound's note-ons (TRIG; a kit sound in FOLLOW too),
 * or a track's audio (FOLLOW). The step-FX lane engages its punch-ins on their steps' grid frames.
 *
 * The two cores (0.2.4, docs/DESIGN.md § Render): the post hooks, the inserts and their meters run per group of tracks
 * (mix_tracks) on the core that rendered the group's voices; the faders, sends, punch-ins and the master after both,
 * on the first (mix_end). A FOLLOW DUCK keys from its source's buffer after the source's inserts if the source is a
 * lower track (before its fader: since 0.2.4), else before them; the split keeps the two on one core.
 *
 * Memory: the FX lines (MIX_MEM_BYTES, the pool on the device) and the block buffers (mix_bufs_t, 28 KB: .bss on
 * the device) are the app's, handed in by core_attach. The CPU estimate and its governor are here too. */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "../fx/fx.h"
#include "../voice/pool.h"
#include "../voice/cost_tables.h"

#define MIX_INS_SLOTS (2u * GROOVE_TRACKS + 2u)   /* every insert slot with a line: 24 tracks' and the master's 2 */
/* the FX lines, then each track's engine post-process block (engines/engine.h ENGINE_POST_BYTES: ENSEMBLE's
 * ensemble line, ORGAN's scanner; 12 x 576 B) */
#define MIX_POST_OFFSET (MIX_INS_SLOTS * FXI_MEM_BYTES + FXD_MEM_BYTES + FXR_MEM_BYTES + FXP_MEM_BYTES)
#define MIX_MEM_BYTES (MIX_POST_OFFSET + GROOVE_TRACKS * ENGINE_POST_BYTES)
#define MIX_SEND_IDLE 86u             /* blocks (0.5 s) of input and return under -90 dBFS: the bus is skipped */
#define MIX_BASE_PM CT_MIX_BASE_PM    /* the empty machine (seq, pool, mix), per mille (voice/cost_tables.h) */
#define MIX_CORE_PM 850u              /* a core's estimate over it: the governor sheds that core's released voices (the
                                       * estimate reads low for the dearest settings: docs/DESIGN.md § CPU budget) */
#define MIX_PEV 24u                   /* step-FX engages / releases in one block, at most */

typedef struct {
    float trk[GROOVE_TRACKS][GROOVE_BLOCK];      /* each track's mono (left) buffer */
    /* each track's right one: a kit track's pair, a melodic track's once it widens (a post hook, a slot), and the
     * fader's right output for the sends. One a track (0.2.4: the inserts run in the groups' jobs, the faders after
     * both on the first core, so a widened track holds its right side until then; before, one shared buffer) */
    float rt[GROOVE_TRACKS][GROOVE_BLOCK];
    float sa[2][GROOVE_BLOCK], sb[2][GROOVE_BLOCK];   /* the send buses */
} mix_bufs_t;

typedef struct { uint16_t at; uint8_t id, on, v[4]; } mix_pev_t;   /* v: the entry's values (raw - min) */

typedef struct {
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
    uint16_t trk_fx[GROOVE_TRACKS];   /* each track's post hook + inserts, per mille, its last block (the split) */
    uint16_t fx1_pm;                  /* the first core's own FX at the last block: sends, punch-ins, master */
    uint16_t idle[2];                 /* blocks each send bus has been silent */
    uint8_t pin_tgt;                  /* the punch-ins' target this block (0 the master, 1..12 a track) */
    /* the export's (tools/render.c; 0 on the FM-1, mix_init): a bit per track that runs its whole chain but reaches
     * neither the master sum nor the sends (a stem of another track); no_master: the master chain (its punch-ins,
     * slots, EQ, COMP, LIMITER, the click) skipped, l and r the sum before it */
    uint16_t quiet;
    uint8_t no_master, rsv;
    void *post_mem[GROOVE_TRACKS];    /* each track's ENGINE_POST_BYTES (NULL: not attached) */
    uint8_t post_eng[GROOVE_TRACKS];  /* the engine whose post state a block holds (another: reset first); 0xFF none */
    uint8_t post_live[GROOVE_TRACKS]; /* the post still sounds (its tail runs on after the voices) */
    /* step FX (render) */
    uint32_t lane_on;                 /* punch-ins the lane engaged */
    int32_t lane_left[FXP_COUNT];     /* frames from this block's start to each one's release */
    mix_pev_t pev[MIX_PEV];
    uint8_t npev, rsv2[3];
    fxp_send_t ps;                    /* the send punch-ins' work this block (fxp_sends, at mix_begin) */
    /* main loop -> render */
    volatile uint32_t key_on;         /* punch-ins held on the keys: the lane neither engages nor releases them */
    volatile uint8_t overload;        /* the platform's: the render ran over 90 % of its time */
    /* render -> UI, tests */
    volatile uint16_t fx_pm, total_pm;   /* the FX's estimated cost, and the whole render's (per mille of a core) */
    volatile uint16_t core_pm[2];     /* each core's share of the estimate (the second's 0 on one core) */
    volatile uint8_t cores;           /* the cores the last block ran on: 1 or 2 */
    volatile uint8_t over;            /* the estimate (or the platform) is over a core and nothing was left to shed */
    volatile uint8_t over_hold;       /* blocks the meter keeps flashing after an overload */
    float trk_peak[GROOVE_TRACKS];    /* each track's peak out (after its fader) since mix_meter_reset */
    float ins_gmin[GROOVE_TRACKS];    /* the lowest block's peak after the inserts / before them (1: untouched) */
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
/* a note-on: DUCK keys; a melodic lane's note (the track's) is RING KEY's. Every note of the block, before the voices
 * and the job (core_render): nothing writes a slot while the job runs */
void mix_note(struct core *c, uint32_t track, uint32_t lane, uint32_t at, uint32_t note);
void mix_step(struct core *c, uint32_t ring, uint32_t at);   /* a grid step (EV_STEP): the step-FX lane */
/* group g's tracks (vpool_t.grp; one core: every track is group 0): each one's post hook, inserts and meter, in place
 * on its buffers, on the core that rendered its voices (the second core's job for group 1). It touches only its
 * group's tracks' buffers, slots and post blocks; every note's DUCK / RING keys came first (mix_note, before the job) */
void mix_tracks(struct core *c, uint32_t g, uint32_t n);
/* after both groups (the first core): the punch-ins on their target, the faders into l, r, the sends, the master */
void mix_end(struct core *c, float *l, float *r, uint32_t n);
/* the track whose audio a FOLLOW DUCK on track t keys from (0xFF none): the split keeps the two on one core */
uint32_t mix_duck_link(const struct core *c, uint32_t t);
void mix_click(struct core *c, uint32_t at, uint32_t accent);   /* EV_CLICK: a beat's click from frame at */
void mix_meter_reset(mix_t *m);
