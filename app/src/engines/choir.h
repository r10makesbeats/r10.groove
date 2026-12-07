/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The CHOIR engine: a small section of formant voices singing one note, behind the voice contract (docs/DESIGN.md
 * § Engines).
 *
 * Each singer is a band-limited glottal-ish source (a polyBLEP saw through the section's spectral tilt: a voice's
 * source falls off with frequency, softer and darker as it starts), a few cents off the note and entering a few ms
 * late, with its own vibrato; the section's sum, with its breath (aspiration noise, pulsing with the voice), goes
 * through four parallel formant band-passes (TPT state-variable filters, their coefficients worked out at the control
 * rate from the eased VOWEL and GENDER: no zipper) whose centres, widths and levels are a sung vowel's.
 *
 *   VOWEL   a morph through OO, OH, AH, EH, EE and MM (a closed-mouth hum: the low formant alone)
 *   GENDER  the formants from a low male section (bass) to a high female one (soprano): the vowel's size, not the
 *           pitch (the note is the pitch); a high note lifts the first formant to sit over it, as a trained singer
 *           tunes it
 *   SIZE    1 .. 4 singers; SPREAD their detune (to +-11 cents) and how loosely they enter (to 40 ms)
 *   BREATH  the air in the voices; VIB / V RATE the vibrato (to +-30 cents, each singer its own rate)
 *   SOFT    the onset: how slowly the voices come in and brighten (20 .. 350 ms); TONE the source's brightness
 *
 * Pros only: the widths never go so narrow that a formant whistles, the levels are normalised (no vowel or size runs
 * away), the vibrato and the spread stay in a good section's range. Velocity brightens the source a little, never
 * the level: the chain does that.
 *
 * Memory: a voice is a small handle; the section's state (choir_slot_t, a few hundred bytes) comes from memory the
 * app hands in once with choir_attach, as BRASS does (a class in voice/pool.c ENG_CLASS). Without it CHOIR is
 * silent. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { CHR_VOWEL, CHR_OCT, CHR_GENDER, CHR_SIZE, CHR_SPREAD, CHR_BREATH, CHR_VIB, CHR_VRATE, CHR_SOFT, CHR_TONE,
       CHOIR_NPARAMS };
#define CHOIR_SINGERS 4u
#define CHOIR_FORMANTS 4u

typedef struct {
    uint32_t gen, stamp;              /* the owner's ticket; when it was last heard */
    uint8_t busy, gate, size, rsv;
    float sr, dt;                     /* the voice's rate (engine.h) */
    uint32_t vt, quiet, rng;          /* frames since note-on, silent frames, noise */
    float f0, vel;
    float vow, tvow, gnd, tgnd, br, tbr, vib, tvib, vr, tvr, spr, tspr, tone, ttone;   /* live values, targets */
    float e, kon, koff;               /* the onset / release */
    float ph[CHOIR_SINGERS], inc[CHOIR_SINGERS], vph[CHOIR_SINGERS], gp[CHOIR_SINGERS];
    float det[CHOIR_SINGERS];         /* each singer's detune at full SPREAD (cents) */
    float tl, tc;                     /* the tilt's one-pole state and coefficient now */
    float ic1[CHOIR_FORMANTS], ic2[CHOIR_FORMANTS];   /* the formants' states */
    float a1[CHOIR_FORMANTS], a2[CHOIR_FORMANTS], a3[CHOIR_FORMANTS], gk[CHOIR_FORMANTS];   /* coefficients now */
    float fvow, fgnd, ff0;            /* what they were worked out from (0.4.4: unchanged, they are not again) */
} choir_slot_t;

#define CHOIR_SLOT_BYTES ((uint32_t)sizeof(choir_slot_t))

extern const engine_ops_t CHOIR_OPS;
extern const param_def_t CHOIR_PARAMS[CHOIR_NPARAMS];
void choir_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_CHOIR) */
void choir_register(void);            /* params_register(PG_ENGINE, ENG_CHOIR, CHOIR_PARAMS, CHOIR_NPARAMS) */
/* the sections' memory: room for bytes / CHOIR_SLOT_BYTES slots (at most 8; 0: CHOIR is silent). Main loop, init */
void choir_attach(void *mem, uint32_t bytes);
uint32_t choir_slots(void);
/* a vowel's formants (for the tests): the morph position v (0..1), gender g (0..1), the sounding pitch f0; centres
 * (Hz), bandwidths (Hz) and linear levels */
void choir_formants(float v, float g, float f0, float *fc, float *bw, float *lv);
