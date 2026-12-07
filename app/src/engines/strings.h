/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The STRINGS engine: bowed and plucked strings behind the voice contract (docs/DESIGN.md § Engines).
 *
 * BOWED is a section (or a solo player) built the cheap way, not as a friction waveguide: up to three polyBLEP saws
 * (a bowed string's Helmholtz motion is a saw), each player a few cents apart with its own vibrato, a bow-position
 * comb (the harmonics a bow at that point cannot excite), a 12 dB low-pass whose cutoff follows the bow (pressure,
 * velocity, and the onset: a bow catching the string is darker), bow-hair noise loudest while the bow bites, and a
 * body of three resonances (air, wood, the bridge hill) that SIZE slides from a violin's through a viola's and a
 * cello's to a double bass's. The onset is the bow's (ONSET: a quick bite to a slow swell); note-off lifts the bow
 * and the string rings down over a short, DECAY-scaled tail. A friction waveguide was set aside: it costs more per
 * player and its squeak and pitch-flattening regions would need fencing off for the pro-playing rule.
 *
 * PLUCKED is a Karplus-Strong string (the waveguide BASS uses: one line, a one-pole loop filter whose phase delay is
 * compensated, a cubic Lagrange read, so it stays in tune), plucked with a rounded triangle at POS, through the same
 * body: harp, pizzicato and nylon-guitar ground. ENSEM adds a second string a few cents off (a doubled section).
 * Note-off damps the string (a pizzicato player's hand) to at most a few hundred ms.
 *
 * Every knob maps into the clean region: no scratch, no squeak, no out-of-tune state (vibrato at most +-30 cents
 * around the note, the ensemble's detune at most +-9 cents around it). Velocity colours (bow pressure, the pluck's
 * hardness), never the level: the chain does that.
 *
 * Memory: a voice is a small handle; the player (strings_slot_t, two 4 KB lines and the state) comes from memory the
 * app hands in once with strings_attach (in the pool on the device), as BASS does. Each sounding voice holds one
 * slot; with every slot busy a new note takes the least recently heard one. Without strings_attach it is silent. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "dsp_kit.h"
#include "../seq/params.h"

#define STR_LINE_FRAMES 1024u         /* a power of two: 43.5 Hz (F1) and up (lower notes fold up an octave) */

enum { STR_MODE, STR_OCT, STR_SIZE, STR_ONSET, STR_BRIGHT, STR_POS, STR_VIB, STR_VRATE, STR_VDELAY, STR_ENSEM,
       STR_NOISE, STR_DECAY,
       STR_NPARAMS };                 /* (ids 12 and 13 were its own STRUM and DIR, 0.2.15 to 0.4.1: the track's
                                       * STRUM now, every engine's; seq/project.h project_strum_old carries them) */
/* MODE (stored: appended only). STR_PLUCKED is the orchestral pizzicato ("PIZZ"), as it always was; 0.2.15 adds the
 * plucked instruments on the same string model (strings.c PL): a nylon-string guitar, a steel-string acoustic, a
 * clean electric, a harp, a koto */
enum { STR_BOWED, STR_PLUCKED, STR_NYLON, STR_STEEL, STR_ELEC, STR_HARP, STR_KOTO, STR_MODES };

typedef struct {
    uint32_t gen, stamp;              /* the owner's ticket; when it was last heard */
    uint8_t busy, mode, gate, rsh;    /* rsh: the voice's rate (engine.h), sr in Hz */
    float sr;
    uint32_t w;                       /* write index */
    uint16_t t, rsv;                  /* samples since the pluck (it stops at the pluck's end); spare (the old
                                       * STRUM's wait: the slot's size is pinned) */
    uint32_t quiet, rng, vt;          /* silent samples, noise, since note-on */
    float f0, vel;                    /* the note's pitch (Hz), velocity 0..1 */
    float br, tbr, pos, tpos, vib, tvib, vr, tvr, ens, tens, nz, tnz, size, tsize;   /* live values, targets */
    float vdel;                       /* vibrato delay (samples) */
    float e1, e2, kon, koff;          /* the bow: two cascaded one-poles (an S-shaped onset), per-sample rates */
    float ph[3], inc[3], vph[3];      /* the players: saw phase, increment now, vibrato phase */
    float ic1, ic2, a1, a2, a3;       /* the bow's low-pass (trapezoidal SVF) and its coefficients now */
    float pg;                         /* the comb's fundamental make-up gain */
    dsp_bp_t body[3];                 /* air, wood, bridge hill */
    float bsize;                      /* the size the body was last tuned to */
    dsp_bp_t nbp;                     /* the bow hair's band */
    /* plucked */
    float rd[2], c, s[2];             /* the loops' read delays now (samples; 0: set at the first call), the
                                       * loop low-pass (at the pluck), its states */
    float gper, gcur, rel, decay;     /* gain a period should have, the loop gain now, note-off T60, held T60 */
    float n0, ec, es, es2, amp, beta, nlev;   /* the pluck: its period, rounding low-pass (two strings), level,
                                               * position, finger noise */
    float dc, op;                     /* plucked: the output's DC blocker, its last sample (the bridge's slope) */
    float og;                         /* output gain */
    /* plucked: the two lines, 16-bit floats (strings.c q16): half the RAM. Bowed (0.2.15): the same 4 KB as
     * floats: the bow-position comb's line (STR_BOW_LINE: a quarter period at most) and, behind it, the scratch its
     * per-frame passes hand each other (strings.c) */
    union {
        int16_t q[2][STR_LINE_FRAMES];
        float f[STR_LINE_FRAMES];
    } buf;
} strings_slot_t;
#define STR_BOW_LINE 512u             /* the comb's line, floats (a power of two): buf.f[0 .. 511] */

#define STRINGS_SLOT_BYTES ((uint32_t)sizeof(strings_slot_t))
typedef char grv_strings_slot_size[sizeof(strings_slot_t) == 4436u ? 1 : -1];   /* (x GROOVE_STRINGS_SLOTS in the pool:
                                                                                  * a field more is RAM) */

extern const engine_ops_t STRINGS_OPS;
extern const param_def_t STRINGS_PARAMS[STR_NPARAMS];
void strings_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_STRINGS) */
/* a plucked MODE's note-off (engine.h engine_damp): its longest ring after the hand at the track's start REL, and
 * the string's own at 220 Hz (p: the track's values). 0: BOWED */
int strings_damp(const int16_t *p, float *t_def, float *cap);
void strings_register(void);          /* params_register(PG_ENGINE, ENG_STRINGS, STRINGS_PARAMS, STR_NPARAMS) */
/* the players' memory: room for bytes / STRINGS_SLOT_BYTES slots (at most 8; 0: STRINGS is silent). Main loop, at
 * init, before the render starts */
void strings_attach(void *mem, uint32_t bytes);
uint32_t strings_slots(void);         /* how many slots are attached */
