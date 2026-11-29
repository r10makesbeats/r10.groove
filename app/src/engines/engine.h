/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The engine catalogue (docs/DESIGN.md § Engines) and the voice contract every engine meets. Engine and drum-model
 * ids are stored in projects: append only, never renumber.
 *
 * The contract: a voice is ENGINE_VOICE_BYTES of state the engine owns. note_on starts it (it reads the parameters
 * it needs through the note's get(), which gives the p-locked value when the step has one); note_off releases it;
 * render adds n frames (mono, about +-1 full scale) into out and returns 0 once it is silent. Slice 2 points every
 * engine at the test voice (engines/testvoice.h); slice 3 swaps real engines in at engine_ops() without touching
 * the sequencer.
 *
 * Slice 3 (voice/pool.h) adds, both optional for an engine: a control hook (engine_control: kept out of
 * engine_ops_t so the four-field tables stand), called once per control tick (GROOVE_CTL frames)
 * while the voice sounds, with the same note (get / getf give the live value: the lock, plus the track's LFOs), so
 * a continuous parameter can move under a held note (set a target there, ramp to it in render: no zipper); and
 * getf, the value as a float before rounding (LFO moves finer than one raw step). render is called with n <=
 * ENGINE_CTL(rsh) frames. The amp envelope, filter, velocity and pan are the voice chain's (voice/), not the engine's.
 *
 * The voice's rate (docs/DESIGN.md § Lo-fi rate): a voice renders at GROOVE_SR / 2^rsh (rsh 0: 44.1 kHz, 1: 22 kHz,
 * 2: 11 kHz; the track's RATE at the note-on, fixed for the voice's life: a legato note keeps it). The note carries
 * it: n->rsh, n->sr (Hz) and n->dt (1 / sr). Every per-sample constant an engine makes (pitch increments, decays,
 * one-pole and filter coefficients, polyBLEP's dt, Nyquist guards, sample counts of ms, a Karplus-Strong period)
 * comes from n->sr / n->dt, never from GROOVE_SR; an engine whose render needs the rate keeps rsh or sr in its
 * state. render's n counts frames at that rate (a control tick is ENGINE_CTL(rsh) of them). Envelopes run on
 * env_run with the tick's full-rate frames (GROOVE_CTL: env.h's times are GROOVE_SR's), so they need nothing.
 * Times in ms, Hz and cents stay what they say at every rate; tests/unit/test_rate.c holds every engine in tune
 * at all three. The pool brings a lowered voice back to the full rate (CLEAN: halfband interpolation per track;
 * GRIT: sample repeat) before the track's inserts. */
#pragma once
#include <stdint.h>
#include "../groove.h"

typedef enum {
    ENG_KIT,                         /* 11 drum sounds, one per black key, each with its own sub-sequence */
    ENG_BASS,                        /* modelled string bass: finger / pick / slap */
    ENG_VA,                          /* two-oscillator virtual analog */
    ENG_FM2,                         /* two-operator FM */
    ENG_STRINGS,                     /* modelled bowed and plucked strings */
    ENG_BRASS,                       /* modelled trumpet / horn / trombone */
    ENG_KEYS,                        /* tine and reed electric pianos, clav-like keys */
    ENG_MIDI,                        /* no sound: the track's notes go out over USB and BLE MIDI */
    ENG_COUNT
} engine_id_t;

#define ENGINE_NAMES {"KIT", "BASS", "VA", "FM2", "STRINGS", "BRASS", "KEYS", "MIDI"}

/* the kit's drum models (a kit sound's MODEL), stored in projects: append only */
typedef enum {
    DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_CHAT, DRUM_OHAT, DRUM_SHAKER, DRUM_LTOM, DRUM_MTOM, DRUM_HTOM, DRUM_CONGA,
    DRUM_BONGO, DRUM_COWBELL, DRUM_CLAVE, DRUM_RIM, DRUM_TAMB, DRUM_TIMBALE, DRUM_GUIRO, DRUM_CABASA, DRUM_TRIANGLE,
    DRUM_WOODBLOCK, DRUM_SNAP, DRUM_COUNT
} drum_model_t;
extern const char *const DRUM_NAMES[DRUM_COUNT];   /* short names (6 characters) for the screen */
extern const uint8_t DRUM_GM_NOTE[DRUM_COUNT];     /* the General MIDI percussion note a MIDI kit sends */
extern const uint8_t KIT_DEFAULT_MODELS[11];       /* a new kit's sounds, black key 1..11 */
/* choke groups: a hit of a model in group g > 0 fades out (~5 ms) the ringing voices of the same kit in group g
 * (the closed hat cuts the open hat). 0: none */
extern const uint8_t DRUM_CHOKE[DRUM_COUNT];

#define ENGINE_VOICE_BYTES 128u           /* slice 3: 64 -> 128 (VA, FM2 keep ramp targets) */

#define ENGINE_RATES 3u              /* voice rates: GROOVE_SR >> rsh, rsh 0..2 (44.1, 22.05, 11.03 kHz) */
#define ENGINE_CTL(rsh) (GROOVE_CTL >> (rsh))   /* a control tick in a voice's frames at its rate */

typedef struct {
    uint8_t note, vel, accent;
    uint8_t kit, lane;                /* a kit sound (lane: which, 0..10), else a melodic note */
    uint8_t rsv[3];
    int32_t (*get)(const void *ctx, uint32_t pid);   /* a parameter's value for this note (locks applied) */
    const void *ctx;
    float (*getf)(const void *ctx, uint32_t pid);    /* the same unrounded (LFO moves between raw steps) */
    uint32_t rsh;                     /* the voice's rate: GROOVE_SR / 2^rsh (engine_note_rate sets these three) */
    float sr, dt;                     /* that rate in Hz, and its sample period 1 / sr */
} engine_note_t;

extern const float ENGINE_SR[ENGINE_RATES];   /* GROOVE_SR, its half, its quarter (exact: powers of two) */
extern const float ENGINE_DT[ENGINE_RATES];   /* 1 / each */
void engine_note_rate(engine_note_t *n, uint32_t rsh);   /* rsh (clamped to 0..2), sr, dt */

typedef struct {
    const char *name;
    void (*note_on)(void *voice, const engine_note_t *n);
    void (*note_off)(void *voice);
    int (*render)(void *voice, float *out, uint32_t n);
} engine_ops_t;

typedef void (*engine_control_fn)(void *voice, const engine_note_t *n);

const engine_ops_t *engine_ops(uint32_t engine);   /* never NULL (an unknown id: the test voice) */
engine_control_fn engine_control(uint32_t engine);   /* the engine's control hook (above), NULL: none */
void engine_register_params(void);                 /* every engine's parameter tables into the registry */
