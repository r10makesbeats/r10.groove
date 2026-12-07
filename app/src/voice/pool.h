/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The voice pool and the per-track voice chain (docs/DESIGN.md § Voices, § Per-track voice chain).
 *
 * GROOVE_VOICES voices shared by every track. A track may hold at most its engine's cap (VPOOL_CAP: the heavy
 * engines 4-6, from the CPU bench); a kit sound at most 2 (a third hit of the same sound takes the older one).
 * Stealing: in the track (or sound) at its cap, else in the pool when it is full: the oldest released voice, then
 * the oldest. A stolen voice's last output fades out over ~5 ms under the new note (no step, no click).
 * A melodic note struck again while its own last voice is released takes that voice over the same way (not a steal):
 * one voice a note, so a repeated note re-strikes under a long release instead of piling up tails.
 * A kit hit also fades out its own sound's previous hit (one drum struck again: the per-sound limit is then only
 * the fade's overlap). Legato (engines/engine.h ENGINE_LEGATO_*): on BASS (its GLIDE above 0), SUB LEGATO and FLUTE
 * LEGATO the new note goes to the track's newest held voice, not zeroed, its envelopes running on (SLIDE: the engine
 * slides without a new attack); SUB RETRIG takes the newest sounding voice, held or releasing, and restarts its
 * envelopes from their level (RETRIG: a new attack, the glide from the pitch it had). SUB and FLUTE hold one voice but
 * in POLY; TEXTURE always one. A fresh voice comes as HELD while another note of the track is held and sounding
 * (ORGAN's single-trigger percussion). Choke: a kit hit of a model in a
 * choke group (engine.h DRUM_CHOKE: the closed and the open hat) fades the track's other voices of that group out
 * over VPOOL_CHOKE_MS.
 *
 * Each voice: the engine (engines/engine.h), then the SVF (LP / BP / HP; cutoff, resonance, key tracking,
 * velocity, and its own ADSR with a +- amount), then the amp ADSR times the velocity, then a kit sound's own level,
 * pan and sends; it adds into its track's buffer (vpool_bus_t: mono, or a kit track's stereo pair once a panned
 * sound plays), and the core's mix runs the track's inserts, volume, pan and sends after that. A kit voice's amp ADSR is one-shot (the note-off does not release it: a drum model ends itself;
 * A D S still shape the hit). The filter is bypassed while it would do nothing (LP, open, no resonance), and warms
 * up on the input when it comes in, so kit voices stay cheap and an opening filter does not click.
 *
 * Control ticks (GROOVE_CTL frames): the LFOs run, then each voice reads its lane's live values (seq_value: the
 * base or the lock, plus the LFOs: never written back), runs its envelopes and sets the targets of its filter
 * coefficients, amp and pan gains, which it reaches by a straight ramp over the tick: no zipper from knobs, locks or
 * LFOs. The engine's control hook runs on the same tick. Notes land on their exact frame (render splits there).
 * The render goes engine by engine (0.2.8, pool.c render_span, docs/DESIGN.md § Render): one engine's voices through
 * the whole span between two events, each ticking on the same frames, then the next engine's (the code cache).
 *
 * The lo-fi rate (docs/DESIGN.md § Lo-fi rate): a voice takes its track's RATE and GRIT at its note-on (vc_rate:
 * the lane's value, a lock applied; GLOBAL reads the project's) and keeps them for its life. At 22 or 11 kHz the
 * engine and the chain (filter, gains) render a half or a quarter of the frames (engines/engine.h's rate contract;
 * the envelopes and LFOs tick on the full-rate clock, so their times hold); a tick's ramps step per voice frame.
 * GRIT voices write each frame 2 or 4 times into the track's buffer (sample repeat: no image filter). CLEAN voices
 * of a track at one rate sum into the group's scratch (vc_grp_t.lo) and come back through the track's interpolator
 * (vc_set_t: a 16-tap polyphase halfband per factor of 2; 11 kHz: that, then a 6-tap one), mono, or for a kit
 * track the stereo pair and the kit sounds' sends (vc_setx_t, by its kit slot); a set runs on VPOOL_FLUSH frames
 * after its last voice so the filters' tails come out. A voice's frames land on the rate's grid: a note-on rounds
 * down to 2 or 4 frames. The cost estimate counts each voice at its rate (VPOOL_RATE_PCT, from the bench).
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
    uint8_t choke, cpm, rsh, grit;    /* choked: fading out over VPOOL_CHOKE_MS; cpm: the voice's cost estimate
                                       * (at note-on, at its rate); rsh, grit: its rate (engine.h) and GRIT */
    float chk;                        /* the choke's gain, 1 -> 0 */
    uint32_t age;
    env_t aenv, fenv;
    float amp, damp;                  /* amp envelope x velocity, and its step a frame over the tick */
    float gl, gr, dgl, dgr;           /* a kit sound's level x pan (melodic: 1, 1), and their steps */
    float sa, sb;                     /* a kit sound's own sends (0: none) */
    svf_t f;
    svf_coef_t c, dc;                 /* filter coefficients, and their steps */
    float xin;                        /* the engine's last sample (the filter's warm start) */
    float ol, orr;                    /* the last frame out (left, right): a steal fades it */
    float tl, tr;                     /* a stolen voice's fading tail */
    uint32_t cgen;                    /* the lane's engine values its control hook last ran on (0: run it) */
    /* the pitch envelope (0.3.13, chain.h CH_PE_*), the note's own: pe_amt its AMOUNT in semitones (0: off or over,
     * nothing runs), pe_x its place (0..1 the attack, 1..2 the decay), pe_ra / pe_rd a frame's share of each (pe_ra
     * 0: no attack), pe_k the curve's bend */
    float pe_amt, pe_x, pe_ra, pe_rd, pe_k;
    uint32_t st[ENGINE_VOICE_BYTES / 4u];
} vc_voice_t;

#define VPOOL_RAWS 23u                /* (the last 4 are a kit sound's: LEVEL PAN DLY SEND REV SEND) */                /* the chain's inputs of a lane (pool.c RAW_IDS) */

#define VPOOL_ERAW 18u                /* the values a pure control hook depends on (pool.c eng_gen) */
typedef struct {                      /* a lane's chain values on this tick (resolved once a tick per lane) */
    uint32_t stamp;
    float raw[VPOOL_RAWS];            /* the live values they came from: unchanged, nothing is mapped again */
    float cut_oct, k, comp, keytrk, envamt, velamt;
    float velsens, gl, gr, sa, sb;
    env_par_t aenv, fenv;
    uint8_t type, open;
    uint8_t lk;                       /* a lock was active on the lane when they were read (a note-on on the same
                                       * tick reads again only then, or when one is now: pool.c vpool_note_on) */
    uint8_t feng;                     /* .. and the engine that figure is for */
    uint16_t fpm, rsv;                /* a note's cost at the full rate (full_pm), worked out once a block and lane */
    uint32_t fblk;                    /* .. the block (vpool_t.blk) it was worked out in */
    uint32_t estamp, egen;            /* the engine's values (eraw) checked on tick estamp; egen: bumped when they move */
    int8_t eraw[VPOOL_ERAW];          /* (PID_ENGINE .. + 15 as the hooks read them, then the track's PITCH and FINE
                                       * (engine_note_t.pitch); locks in, LFOs apart. A byte each: only a change
                                       * key, and every registered range of these ids is inside one, unit suite
                                       * params) */
} vc_lane_t;

typedef struct {
    int16_t dest;                     /* the parameter id it moves, -1 none */
    uint8_t on, rsv;
    float amt, lo, hi;                /* the offset in raw units this tick, the destination's range */
} vc_mod_t;

/* A render group (docs/DESIGN.md § Render: the two cores): the voices it may touch this block (mask), and the state
 * its render walks on its own: the tick and its place in it, the age counter, a scratch block, its voices' stats.
 * Without vpool_split every track is in group 0 and its mask holds every voice (one core: the old pool) */
#define VPOOL_GROUPS 2u
#define VPOOL_LO (GROOVE_CTL / 2u)    /* a lowered set's frames in one pass, at most (a tick at 22 kHz) */
#define VPOOL_SPAN 5u                 /* the chunks (ticks) a render span holds at most: a 256-frame block from
                                       * anywhere in a tick crosses 5 (pool.c render_span) */
enum { VPOOL_LO_L, VPOOL_LO_R, VPOOL_LO_SA, VPOOL_LO_SB = VPOOL_LO_SA + 2, VPOOL_LO_N = VPOOL_LO_SB + 2 };
typedef struct {
    uint32_t mask;                    /* a bit per voice (GROOVE_VOICES <= 32) */
    uint32_t busy;                    /* the voices that may sound or fade (a superset: set at a note-on, worked out
                                       * again each tick): the render walks mask & busy only */
    uint32_t tick, vage, steals, pm;  /* pm: its voices' estimate at its last tick, per mille */
    uint32_t spans;                   /* spans rendered (render_span calls: the core zeroes it a block; the bench's
                                       * live rows count a block's, 0.2.10) */
    float tmp[GROOVE_CTL];
    float lo[VPOOL_LO];               /* a CLEAN set's sum at its rate: left (mono). A kit set's other channels are
                                       * the pool's (vpool_t.lo_kit), the span's LFO values too (samt, son) */
    uint8_t pos, ticked, was_playing, active;
} vc_grp_t;

/* a track's CLEAN voices at 22 or 11 kHz (a set), back to 44.1 kHz: the interpolators' histories (the halfband's
 * last VPOOL_UPA inputs; 11 kHz: then the second stage's VPOOL_UPB) of its mono or left channel, and frames left to
 * run after its last voice (and after its last panned voice, its last send) */
#define VPOOL_UPA 16u
#define VPOOL_UPB 6u
#define VPOOL_UPH (VPOOL_UPA + VPOOL_UPB)
#define VPOOL_FLUSH 20u               /* frames at 11 kHz (16 + 6 / 2) or 22 kHz (16) that empty the histories */
typedef struct {
    uint8_t live, rlive, slive, rsv;
} vc_set_t;                           /* (the histories: vpool_t h22 / h11, x22 / x11, each rate at its own length) */

typedef struct {
    const seq_t *seq;
    vc_voice_t v[GROOVE_VOICES];
    lfo_t lfo[GROOVE_TRACKS][VPOOL_LFOS];
    vc_mod_t mod[GROOVE_TRACKS][VPOOL_LFOS];
    vc_lane_t lc[GROOVE_LANES];
    vc_grp_t g[VPOOL_GROUPS];
    /* a kit set's right, send A, send B (L R) at its rate. One copy, not one a group: only a KIT track's set writes
     * them, and every KIT track renders in one group (pool.c ENG_CLASS: the kits are one unit) */
    float lo_kit[VPOOL_LO_N - 1u][VPOOL_LO];
    /* the span's LFOs (0.2.8, the voice-major render: pool.c render_span), by chunk: each track's offsets and which
     * are on (a bit per LFO), as each tick left them; the voices of one engine tick through the span before the
     * next engine's do, so each puts its tick's back. One copy: a group reads and writes only its own tracks' rows */
    float samt[VPOOL_SPAN][GROOVE_TRACKS][VPOOL_LFOS];
    uint8_t son[VPOOL_SPAN][GROOVE_TRACKS];
    vc_set_t set[GROOVE_TRACKS][ENGINE_RATES - 1u];        /* [track][rsh - 1] */
    /* the sets' interpolator histories, each rate at the length it reads (pool.c up_add): a 22 kHz set the
     * halfband's 16, an 11 kHz set both stages' 22; then a kit track's right and sends, by its kit slot */
    float h22[GROOVE_TRACKS][VPOOL_UPA];
    float h11[GROOVE_TRACKS][VPOOL_UPH];
    float x22[GROOVE_KIT_SLOTS][VPOOL_LO_N - 1u][VPOOL_UPA];
    float x11[GROOVE_KIT_SLOTS][VPOOL_LO_N - 1u][VPOOL_UPH];
    uint32_t trk_pm[GROOVE_TRACKS];   /* each track's voices' estimate at its group's last tick (the split's weights) */
    uint8_t grp[GROOVE_TRACKS];       /* each track's group this block (vpool_split) */
    /* the per-track voice time (0.2.7, the stage profile: core.h core_prof_t): with a clock (the core sets it a block;
     * NULL: none read), each track's voices' ticks this block, a clock read after each voice a chunk (its group's core
     * writes its tracks'; the core zeroes them at the block's start) */
    uint32_t (*ticks)(void);
    uint32_t trk_tk[GROOVE_TRACKS];
    /* the export's (tools/render.c; 0 on the FM-1, vpool_init): a bit per lane whose voices play but add nothing (a
     * stem of another kit sound), and whose own sends add nothing (a stem of another track): the voices run as they
     * do in the full mix, so every pass plays the same notes, steals and envelopes */
    uint32_t quiet[2], nosend[2];     /* (34 lanes: lanes 0..31, 32..) */
    volatile uint8_t active;          /* voices sounding (the UI) */
    volatile uint16_t cpu_pm;         /* estimated load of the voices, per mille of one core (docs/DESIGN.md) */
    volatile uint32_t steals;         /* (tests) */
    volatile uint32_t sheds;          /* voices the CPU governor faded out (vpool_shed) */
    volatile uint32_t cuts;           /* voices the governor stole (vpool_cut: its admission, the debt valve) */
    uint32_t blk;                     /* the block's number (the core counts it, never 0; 0: no core, nothing is
                                       * kept from call to call): what holds for a block is worked out once in it
                                       * (a lane's note cost: the split asks it, then each note-on of a chord) */
} vpool_t;

/* per-track voice caps by engine, and the estimated cost of a voice, its filter bypassed (per mille of one 360 MHz
 * core; the filter on adds about 28): VPOOL_COST_PM the engine's dearest model, vpool_voice_pm a note's own (KEYS
 * and STRINGS by the track's model / mode at the note, ORGAN by its top drawbar, CHOIR by SIZE, WAVETABLE by UNISON,
 * MIRROR and SUB, every other engine its VPOOL_COST_PM). VPOOL_CAP[ENG_SUB] is its POLY cap (one voice in LEGATO, RETRIG) */
extern const uint8_t VPOOL_CAP[ENG_COUNT];
extern const uint16_t VPOOL_COST_PM[ENG_COUNT];
/* a voice's cost at 22 and 11 kHz by engine, % of its full-rate cost (the bench: the engine and the chain at that
 * rate, the set's interpolator shared out); vpool_voice_pm counts it, at the rate the note would take */
extern const uint8_t VPOOL_RATE_PCT[ENG_COUNT][ENGINE_RATES];
extern const uint8_t VPOOL_SET_PM[ENGINE_RATES];   /* a track's lowered set (its interpolators), per rate */
uint32_t vpool_voice_pm(const seq_t *s, uint32_t track, uint32_t lane, uint32_t engine);
/* the same figure for this block's note on the lane, kept for the block (vpool_t.blk; the render only) */
uint32_t vpool_note_pm(vpool_t *p, uint32_t track, uint32_t lane, uint32_t engine);

/* The bench's stage profile (core/bench.c BK_STAGE, BK_MIXST; docs/REMOTE.md § The bench): while vpool_prof is set
 * (only by the bench, one core, stopped) the render adds each stage's ticks (and how many intervals) here; NULL
 * otherwise (a test a voice-chunk: free). Voices: the buffer's clear, the engine, the filter, the gains into the
 * track, the control tick (envelopes, targets, the engine's hook) and the tick as a whole (the LFOs and the walk
 * too); the machine: the output's clear, mix_begin, the sequencer, the voices, the mix's tracks, its sends, the
 * master (its punch-ins, slots, EQ, COMP, LIMITER) and the rest (the meter, the click, the estimate) */
enum { PF_ZERO, PF_ENG, PF_SVF, PF_ADD, PF_CTL, PF_TICK, PF_CLEAR, PF_BEGIN, PF_SEQ, PF_VOICES, PF_TRACKS, PF_SENDS,
       PF_MASTER, PF_TAIL,
       /* a note-on's parts (0.2.10, the bench's noteon rows; vpool_note_on, a fresh voice): the scans (legato,
        * restrike or choke, the track's count and cap, a victim or a free voice, held), the voice's clear, its rate
        * and cost (RATE, GRIT, the tables' figure), the LFOs' retrig, the envelopes' start and the engine's note_on,
        * the lane's chain values read again (lane_values), and the first control (the filter, the gains, the hook) */
       PF_NO_SCAN, PF_NO_ZERO, PF_NO_COST, PF_NO_LFO, PF_NO_ENG, PF_NO_LANE, PF_NO_CTL,
       /* a lowered rate's set (0.4.4, the bench's "stage ... r22" rows: why one voice at 22 kHz costs more than at
        * 44): render_set's own work before its voices (the two scans, the histories' starts, the channels' clear),
        * its voices' gains into the channels (render_lo past voice_src: PF_ADD is the full rate's), and the
        * interpolators (up_add: the halfbands with their histories' copies, the sum into the track) */
       PF_SET, PF_LOADD, PF_UP, PF_N };
typedef struct {
    uint32_t (*ticks)(void);
    uint32_t t[PF_N], n[PF_N];
} vpool_prof_t;
extern vpool_prof_t *vpool_prof;
#define PROF_T() (vpool_prof ? vpool_prof->ticks() : 0u)
#define PROF_ADD(k, t0)                                                                                        \
    do {                                                                                                       \
        if (vpool_prof) {                                                                                      \
            vpool_prof->t[k] += vpool_prof->ticks() - (t0);                                                    \
            vpool_prof->n[k]++;                                                                                \
        }                                                                                                      \
    } while (0)
/* the rate a note on the lane takes (rsh, engines/engine.h) and whether it is GRIT: its RATE / GRIT (base or lock),
 * GLOBAL the project's (seq/project.h project_lofi_t). The project's RATE is a ceiling (0.2.4): the lower of the
 * track's and the project's; GRIT stays an override (the track's, or GLOBAL the project's) */
uint32_t vpool_rate(const seq_t *s, uint32_t track, uint32_t lane, uint32_t *grit);

void vpool_init(vpool_t *p, const seq_t *s);
void vpool_note_on(vpool_t *p, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel, uint32_t accent);
void vpool_note_off(vpool_t *p, uint32_t track, uint32_t lane, uint32_t note);
/* where the voices add their output, a block at a time (the core's mix owns the buffers): each track's mono buffer,
 * a kit track's right one (NULL: the track stays mono), the send buses (a kit sound's own sends, stereo). A track's
 * buffers are zeroed at its first write of the block (used: a bit per track); a panned voice turns its track stereo
 * (the mono part copied right: stereo, a bit per track). The core clears used and stereo at each block start */
typedef struct {
    float *x[GROOVE_TRACKS], *y[GROOVE_TRACKS];
    float *sa[2], *sb[2];
    uint32_t n;                       /* the block's frames */
    uint16_t used, stereo;            /* a bit per track */
    uint8_t sends, rsv; /* sends: the buses were written this block */
} vpool_bus_t;
void vpool_render(vpool_t *p, vpool_bus_t *b, uint32_t from, uint32_t n);   /* frames from..from + n - 1 */
/* The split (docs/DESIGN.md § Render), at a block's start, before either group renders: each track's group (grp[t]
 * 0 or 1: tracks that share an engine's slots or state are in one group, the caller's job: vpool_units), and the
 * voices each group may take this block: those sounding stay with their track's group, the free ones go where this
 * block's note-ons are (need[g]); a group with notes and no voice to take: -1, every track in group 0. Then each group renders on its own (vpool_render_grp, vpool_note_on / off of its
 * tracks), on either core: they touch no voice, lane, LFO or buffer of the other's. vpool_join after both: the
 * stats summed, the counters in step. vpool_unsplit: every track back in group 0 (one core) */
int vpool_split(vpool_t *p, const uint8_t grp[GROOVE_TRACKS], const uint32_t need[VPOOL_GROUPS]);   /* -1: unsplit */
void vpool_unsplit(vpool_t *p);
void vpool_render_grp(vpool_t *p, uint32_t g, vpool_bus_t *b, uint32_t from, uint32_t n);
void vpool_join(vpool_t *p);
/* the units the split may not cut: a bit per engine class with state shared across its voices (the KEYS and MALLETS
 * tremolos, the KIT's noise seed, the BASS lines, the STRINGS and BRASS slots): unit[t] the lowest track of the tracks
 * that share one with track t (its engine's or a voice's still sounding there); link (NULL: none): link[t] a track
 * whose unit joins track t's (0xFF none: the mix's FOLLOW DUCK and its source, core/mix.h mix_duck_link) */
void vpool_units(const vpool_t *p, uint8_t unit[GROOVE_TRACKS], uint8_t cls[GROOVE_TRACKS], const uint8_t *link);
#define VPOOL_CLASS_KIT 1u            /* cls: the unit holds kit voices (their own sends write the send buses) */
/* the CPU governor: the oldest released voice fades out fast (VPOOL_CHOKE_MS); 0 when none was left to shed.
 * _grp: only among the voices of group g this block (the core that is over) */
int vpool_shed(vpool_t *p);
int vpool_shed_grp(vpool_t *p, uint32_t g);
/* The governor's steal (0.2.13, core/core.c: the admission before a block, the debt valve after one). vpool_cut:
 * the voice among mask's that goes first, off at once as a note-on's steal takes one (its last output fades under
 * TAIL_K, about 5 ms; nothing more of it renders, where a shed voice renders its 5 ms fade): released ones first,
 * melodic before kit, the oldest of each; then (held: 1) the held ones the same way. Returns its estimate + 1 (per
 * mille, as its tick counted it); 0: none. vpool_tracks_mask: the sounding voices of the tracks whose bit is set.
 * vpool_note_adds: 1 when a note-on takes a voice more (0: it takes over one that sounds: a legato slide, its own
 * note or drum struck again, a track at its cap with the block's more notes before it counted), so the steady load
 * moves by it. vpool_mute: every voice off, no
 * tail (the valve's last resort; the block's output is faded by the caller) */
uint32_t vpool_cut(vpool_t *p, uint32_t mask, int held);
uint32_t vpool_tracks_mask(const vpool_t *p, uint32_t tracks);
int vpool_note_adds(const vpool_t *p, uint32_t track, uint32_t lane, uint32_t note, uint32_t engine, uint32_t more);
void vpool_mute(vpool_t *p);
/* a parameter's live value on a lane: the base or the lock, plus the track's LFOs (clamped to its range) */
float vpool_value(const vpool_t *p, uint32_t track, uint32_t lane, uint32_t pid);
uint32_t vpool_voices(const vpool_t *p);
uint32_t vpool_cpu_pm(const vpool_t *p);
