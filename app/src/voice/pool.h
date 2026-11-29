/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The voice pool and the per-track voice chain (docs/DESIGN.md § Voices, § Per-track voice chain).
 *
 * GROOVE_VOICES voices shared by every track. A track may hold at most its engine's cap (VPOOL_CAP: the heavy
 * engines 4-6, from the CPU bench); a kit sound at most 2 (a third hit of the same sound takes the older one).
 * Stealing: in the track (or sound) at its cap, else in the pool when it is full: the oldest released voice, then
 * the oldest. A stolen voice's last output fades out over ~5 ms under the new note (no step, no click).
 * A kit hit also fades out its own sound's previous hit (one drum struck again: the per-sound limit is then only
 * the fade's overlap). Legato on BASS (its GLIDE above 0 and its newest voice still held): the new note goes to that voice, not zeroed,
 * its envelopes running on, so the engine slides the string without a new pluck. Choke: a kit hit of a model in a
 * choke group (engine.h DRUM_CHOKE: the closed and the open hat) fades the track's other voices of that group out
 * over VPOOL_CHOKE_MS.
 *
 * Each voice: the engine (engines/engine.h), then the SVF (LP / BP / HP; cutoff, resonance, key tracking,
 * velocity, and its own ADSR with a +- amount), then the amp ADSR times the velocity, then volume and pan (track
 * and kit sound). A kit voice's amp ADSR is one-shot (the note-off does not release it: a drum model ends itself;
 * A D S still shape the hit). The filter is bypassed while it would do nothing (LP, open, no resonance), and warms
 * up on the input when it comes in, so kit voices stay cheap and an opening filter does not click.
 *
 * Control ticks (GROOVE_CTL frames): the LFOs run, then each voice reads its lane's live values (seq_value: the
 * base or the lock, plus the LFOs: never written back), runs its envelopes and sets the targets of its filter
 * coefficients, amp and pan gains, which it reaches by a straight ramp over the tick: no zipper from knobs, locks or
 * LFOs. The engine's control hook runs on the same tick. Notes land on their exact frame (render splits there).
 *
 * The render only: no allocation, no locks; vpool_* run in the render (vpool_voices / vpool_cpu are volatile
 * reads for the UI). Pure C, float only. */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "../seq/seq.h"
#include "../engines/engine.h"
#include "env.h"
#include "lfo.h"
#include "svf.h"

#define VPOOL_LFOS 3u
#define VPOOL_PER_SOUND 2u            /* voices per kit sound */
#define VPOOL_CHOKE_MS 5.0f           /* a choked kit voice's fade (engine.h DRUM_CHOKE) */

typedef struct {
    uint8_t on, gate, track, lane, note, vel, accent, engine;
    uint8_t kit, ftype, fbyp, model;  /* model: a kit voice's drum model (its choke group) */
    uint8_t choke, rsv[3];            /* choked: fading out over VPOOL_CHOKE_MS */
    float chk;                        /* the choke's gain, 1 -> 0 */
    uint32_t age;
    env_t aenv, fenv;
    float amp, damp;                  /* amp envelope x velocity, and its step a frame over the tick */
    float gl, gr, dgl, dgr;           /* volume x pan, and their steps */
    svf_t f;
    svf_coef_t c, dc;                 /* filter coefficients, and their steps */
    float xin;                        /* the engine's last sample (the filter's warm start) */
    float ol, orr;                    /* the last frame out (left, right): a steal fades it */
    float tl, tr;                     /* a stolen voice's fading tail */
    uint32_t st[ENGINE_VOICE_BYTES / 4u];
} vc_voice_t;

#define VPOOL_RAWS 23u                /* the chain's inputs of a lane (pool.c RAW_IDS) */

typedef struct {                      /* a lane's chain values on this tick (resolved once a tick per lane) */
    uint32_t stamp;
    float raw[VPOOL_RAWS];            /* the live values they came from: unchanged, nothing is mapped again */
    float cut_oct, k, comp, keytrk, envamt, velamt;
    float velsens, gl, gr;
    env_par_t aenv, fenv;
    uint8_t type, open, rsv[2];
} vc_lane_t;

typedef struct {
    int16_t dest;                     /* the parameter id it moves, -1 none */
    uint8_t on, rsv;
    float amt, lo, hi;                /* the offset in raw units this tick, the destination's range */
} vc_mod_t;

typedef struct {
    const seq_t *seq;
    vc_voice_t v[GROOVE_VOICES];
    lfo_t lfo[GROOVE_TRACKS][VPOOL_LFOS];
    vc_mod_t mod[GROOVE_TRACKS][VPOOL_LFOS];
    vc_lane_t lc[GROOVE_LANES];
    float tmp[GROOVE_CTL];
    uint32_t tick, vage, seed;
    uint8_t pos, ticked, was_playing, rsv;
    volatile uint8_t active;          /* voices sounding (the UI) */
    volatile uint16_t cpu_pm;         /* estimated load of the voices, per mille of one core (docs/DESIGN.md) */
    volatile uint32_t steals;         /* (tests) */
} vpool_t;

/* per-track voice caps by engine, and the estimated cost of a voice, its filter bypassed (per mille of one 360 MHz
 * core; the filter on adds about 28) */
extern const uint8_t VPOOL_CAP[ENG_COUNT];
extern const uint16_t VPOOL_COST_PM[ENG_COUNT];

void vpool_init(vpool_t *p, const seq_t *s);
void vpool_note_on(vpool_t *p, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel, uint32_t accent);
void vpool_note_off(vpool_t *p, uint32_t track, uint32_t lane, uint32_t note);
void vpool_render(vpool_t *p, float *l, float *r, uint32_t n);   /* adds n frames into l, r */
/* a parameter's live value on a lane: the base or the lock, plus the track's LFOs (clamped to its range) */
float vpool_value(const vpool_t *p, uint32_t track, uint32_t lane, uint32_t pid);
uint32_t vpool_voices(const vpool_t *p);
uint32_t vpool_cpu_pm(const vpool_t *p);
