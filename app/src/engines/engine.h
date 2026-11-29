/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The engine catalogue (docs/DESIGN.md § Engines) and the voice contract every engine meets. Engine and drum-model
 * ids are stored in projects: append only, never renumber.
 *
 * The contract: a voice is ENGINE_VOICE_BYTES of state the engine owns. note_on starts it (it reads the parameters
 * it needs through the note's get(), which gives the p-locked value when the step has one); note_off releases it;
 * render adds n frames (mono, about +-1 full scale) into out and returns 0 once it is silent. Slice 2 points every
 * engine at the test voice (engines/testvoice.h); slice 3 swaps real engines in at engine_ops() without touching
 * the sequencer. */
#pragma once
#include <stdint.h>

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

#define ENGINE_VOICE_BYTES 64u

typedef struct {
    uint8_t note, vel, accent;
    uint8_t kit, lane;                /* a kit sound (lane: which, 0..10), else a melodic note */
    uint8_t rsv[3];
    int32_t (*get)(const void *ctx, uint32_t pid);   /* a parameter's value for this note (locks applied) */
    const void *ctx;
} engine_note_t;

typedef struct {
    const char *name;
    void (*note_on)(void *voice, const engine_note_t *n);
    void (*note_off)(void *voice);
    int (*render)(void *voice, float *out, uint32_t n);
} engine_ops_t;

const engine_ops_t *engine_ops(uint32_t engine);   /* never NULL (an unknown id: the test voice) */
void engine_register_params(void);                 /* every engine's parameter tables into the registry */
