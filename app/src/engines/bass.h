/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The BASS engine: a plucked string bass built from scratch (a waveguide string), behind the voice contract.
 *
 * The string is one delay line with a one-pole loop filter and a cubic Lagrange read: the loop's delay is the
 * period minus the filter's phase delay at the fundamental, so every note stays in tune (unit-tested to +-5 cents
 * E1..G3, good past the top of a bass's range). The pluck is a shaped pulse fed into the loop twice (the second
 * inverted, a pluck position apart: the pluck-position comb, for free); the pickup reads two points of the line (the
 * pickup comb) into a tone low-pass. FINGER is a soft rounded pulse; PICK a narrow one with a scrape; SLAP a thump
 * plus a pop, with a bright, very slightly sharp attack that settles. Palm mute damps harder and darker; note-off
 * mutes the string as the amp REL says (engine.h engine_rel_q: 71 ms at the track's start REL, scaled by it). BODY
 * (0.5.0) puts the string in a hollow wooden body: a resonance about 110 Hz under the pickup's sound. A legato note on a held voice slides (GLIDE) without a new pluck.
 *
 * Every knob maps into the clean region of a pro player: no buzz, no choke, no out-of-tune state.
 *
 * Memory: a voice is a 64-byte handle; the string (an 8 KB delay line and its state, bass_line_t) comes from memory
 * the app hands in once with bass_attach (in the pool on the device). Each sounding bass voice holds one line; with
 * every line busy a new note takes the least recently heard one. Without bass_attach the engine is silent. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

#define BASS_LINE_FRAMES 2048u        /* a power of two: the lowest note (27.5 Hz) needs 1,605 samples */

enum { BASS_STYLE, BASS_OCT, BASS_DECAY, BASS_BRIGHT, BASS_PLUCK, BASS_PICKUP, BASS_TONE, BASS_MUTE, BASS_NOISE,
       BASS_GLIDE, BASS_BODY, BASS_VELO, BASS_NPARAMS };   /* (stored: BODY is RELEASE's old place,
                                                                    * 0.5.0: engine.h engine_damp) */
enum { BASS_FINGER, BASS_PICK, BASS_SLAP };

typedef struct {
    uint32_t gen, stamp;              /* the owner's ticket; when it was last heard */
    uint8_t busy, style, gate, rsh;   /* rsh: the voice's rate (engine.h: GROOVE_SR / 2^rsh), sr in Hz */
    float sr;
    uint32_t w;                       /* write index */
    float nt, n, gk;                  /* the period now and its target (samples), the glide coefficient */
    float pdc, pdt;                   /* the loop filter's phase delay: compensated now, and its target */
    float f0, w0;                     /* target pitch (Hz) and its angle (radians a sample) */
    float c, s;                       /* loop low-pass coefficient (settled) and state */
    float cr;                         /* the loop low-pass coefficient the last sample ran at (ramped to c) */
    float gper, gcur;                 /* the gain a period should have (sets the decay), the loop gain now */
    float rel;                        /* the per-period gain after note-off */
    float be, bboost;                 /* the bright attack: envelope, depth */
    float pe, sharp;                  /* the slap's sharp attack: envelope, depth (fraction of the period) */
    uint32_t t, wlen, wlen2, wscr;    /* samples since the pluck; the shape's length, the pop's, the scrape's */
    float n0, ec, es;                 /* the period the shape is cut to; its rounding low-pass */
    uint32_t quiet;                   /* samples the output has been silent */
    float amp, amp2, scrape;          /* shape, pop and scrape levels */
    float beta;                       /* pluck position (fraction of the string) */
    float pfrac, pnorm;               /* pickup position (fraction), its level correction */
    float tc, tct, ts;                /* tone low-pass: coefficient, its target (the control hook), state */
    float op;                         /* the pickup's last displacement (it hears the velocity) */
    float fe, fk, fh, fl, flev;       /* fret / finger noise: envelope, decay, band states, level */
    float out;                        /* output gain */
    float hk;                         /* the loop's harmonics' note-on factor (velocity, style): BRIGHT and MUTE on top */
    float kb, km, kd;                 /* BRIGHT, MUTE, DECAY as the control hook last set the loop from them */
    float bd, bdt;                    /* BODY now and its target (the control hook); 0: no body */
    float b1, b2, ba1, ba2, ba3, bk;  /* the body's resonance: a trapezoidal SVF's states, coefficients, its 1 / Q */
    uint32_t rng;
    float buf[BASS_LINE_FRAMES];
} bass_line_t;

#define BASS_LINE_BYTES ((uint32_t)sizeof(bass_line_t))
extern const param_def_t BASS_DAMP_OLD;
float bass_ring(const int16_t *p);    /* the string's T60 while held (ms), from the track's values p (engine_damp) */   /* RELEASE as it was stored until 0.5.0 (engine.h engine_damp) */

extern const engine_ops_t BASS_OPS;
extern const param_def_t BASS_PARAMS[BASS_NPARAMS];
void bass_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_BASS): TONE, live */
void bass_register(void);             /* params_register(PG_ENGINE, ENG_BASS, BASS_PARAMS, BASS_NPARAMS) */
/* the string memory: room for bytes / BASS_LINE_BYTES lines (at most 8; 0 lines: BASS is silent). Main loop, at
 * init, before the render starts */
void bass_attach(void *mem, uint32_t bytes);
uint32_t bass_lines(void);            /* how many lines are attached */
