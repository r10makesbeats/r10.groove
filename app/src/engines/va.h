/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* VA: a two-oscillator virtual analog (docs/DESIGN.md § Engines). Each oscillator SAW, PULSE, TRI or SINE, and one
 * SHAPE knob that every wave answers: the pulse's width, a second saw slid against the first (thick at the middle of
 * its travel, an octave up at the ends), the triangle's skew toward a ramp, the sine's phase bend. Saw and pulse
 * are polyBLEP band-limited. OSC 2 has its own octave, semitone and fine detune, and can be hard-synced to OSC 1
 * (the restart's step band-limited too). A sub square one or two octaves under OSC 1, and white noise. The filter,
 * envelopes and velocity are the voice chain's (voice/pool.h). Parameters: VA_* (engine ids 0..12); every
 * continuous one ramps to its new value over the control tick (va_control), so locks and LFOs do not zipper.
 * GLIDE (0.2.18): at 0 the engine is polyphonic as ever, bit for bit. Above 0 the track plays one voice (the pool:
 * cap_of, legato_voice) that slides to each new note: its pitch offset from the note falls to 0.25 % in GLIDE ms
 * whatever the interval (the same law as SUB's and BASS's), both oscillators and the sub with it, the phases
 * running on, stepped once a render call (a control tick at most) and ramped across it; the chain's key tracking
 * reads the same offset (va_t.goff, voice/pool.c). G MODE says how a new note takes the voice: LEGATO slides only
 * from a note still held, the envelopes carrying on (a note played after a gap starts on its own pitch); RETRIG
 * slides from whatever still sounds, held or releasing, and starts the envelopes again from their level.
 * Prior art: the ANALOG engine of Felucca-Engines (MIT), redone in float for this chain. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { VA_WAVE1, VA_WAVE2, VA_MIX, VA_DETUNE, VA_OCT2, VA_SEMI2, VA_SHAPE, VA_SUB, VA_NOISE, VA_SYNC, VA_SUBOCT,
       VA_OCT, VA_FINE, VA_GLIDE, VA_GMODE, VA_NPARAMS };   /* (ids are stored: append) */
enum { VA_SAW, VA_PULSE, VA_TRI, VA_SINE, VA_WAVES };
enum { VA_LEGATO, VA_RETRIG, VA_GMODES };

typedef struct {
    float p1, p2, ps;                 /* phases: OSC 1, OSC 2, the sub */
    float i1, i2, t1, t2;             /* increments now, and their targets */
    float sh, tsh;                    /* SHAPE 0.05..0.95 */
    float g1, g2, gs, gn;             /* OSC 1, OSC 2, sub, noise gains */
    float tg1, tg2, tgs, tgn;
    float pend;                       /* sync: the step residual left for OSC 2's next sample */
    uint32_t rng;
    uint8_t w1, w2, sync, subo;
    uint8_t note, acc, live, rsv;     /* live: the state runs (a gliding note keeps it) */
    float b1, b2;                     /* the increments at the note's own pitch (t1, t2: with the glide's offset) */
    float goff, glg;                  /* GLIDE: the pitch's offset from the note now (semitones; 0: there), and its
                                       * log2 rate a frame */
} va_t;

extern const engine_ops_t VA_OPS;
extern const param_def_t VA_PARAMS[VA_NPARAMS];
void va_register(void);
void va_control(void *voice, const engine_note_t *n);   /* engine_control */
