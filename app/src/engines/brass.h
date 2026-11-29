/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The BRASS engine: trumpet, horn, trombone, low brass and a sax-like reed, solo or a section, behind the voice
 * contract (docs/DESIGN.md § Engines).
 *
 * The cheap convincing model, not a lip-reed waveguide: up to three polyBLEP saws (the players, a few cents apart,
 * entering a few ms apart) into a 12 dB low-pass whose cutoff rides an internal breath envelope. That is what makes
 * brass sound like brass: a note opens from dark to bright as the breath comes up and closes again as it goes, and
 * a harder note (velocity, DYN) is brighter as well as louder. A short brightness overshoot at the start is the lip's
 * attack (ATTACK; kept clean: no growl, no split note), the pitch settles up from a few cents flat (SCOOP), breath
 * noise rides the attack, and a bell formant per instrument gives its colour; a mute (straight, cup, harmon) filters
 * after the bell. Note-off stops the breath: a short, darkening release, the instrument's own.
 *
 * Every knob maps into the clean region: no squeak, no choked or split note, no out-of-tune state (the scoop always
 * settles, the vibrato is at most +-25 cents, the section's detune at most +-6 cents around the note). Velocity
 * colours the tone, never the level: the chain does that.
 *
 * Memory: a voice is a small handle; the player state (brass_slot_t, a few hundred bytes) comes from memory the app
 * hands in once with brass_attach, as BASS does. Without brass_attach it is silent. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "dsp_kit.h"
#include "../seq/params.h"

enum { BR_INSTR, BR_OCT, BR_BRIGHT, BR_DYN, BR_ATTACK, BR_BREATH, BR_SCOOP, BR_VIB, BR_VRATE, BR_VDELAY, BR_MUTE,
       BR_ENSEM, BR_NPARAMS };
enum { BR_TRUMPET, BR_HORN, BR_TROMBONE, BR_TUBA, BR_SAX, BR_NINSTR };
enum { BR_OPEN, BR_STRAIGHT, BR_CUP, BR_HARMON, BR_NMUTES };

typedef struct {
    uint32_t gen, stamp;              /* the owner's ticket; when it was last heard */
    uint8_t busy, instr, gate, mute;
    float sr;                         /* the voice's rate (engine.h) */
    uint32_t vt, quiet, rng;          /* samples since note-on, silent samples, noise */
    float f0, vel;                    /* pitch (Hz), velocity 0..1 */
    float br, tbr, dyn, tdyn, bn, tbn, vib, tvib, vr, tvr, ens, tens;   /* live values, their targets */
    float vdel;                       /* vibrato delay (samples) */
    float e1, e2, kon, koff;          /* the breath: two cascaded one-poles, per-sample rates (attack, release) */
    float blat, kblat;                /* the lip's attack: brightness overshoot, its per-call decay */
    float scoop, kscoop;              /* the pitch's settle (cents, negative: flat), its per-call decay */
    float ph[3], inc[3], vph[3], gp[3];   /* the players: saw phase, increment, vibrato phase, gain */
    float ic1, ic2, a1, a2, a3;       /* the breath low-pass (trapezoidal SVF) and its coefficients now */
    dsp_bp_t form, mbp, nbp;          /* the bell formant, the mute's band, the breath noise's band */
    float hp, hpc;                    /* the mute's one-pole (high-pass for straight / harmon, low-pass for cup) */
    float og;                         /* output gain */
} brass_slot_t;

#define BRASS_SLOT_BYTES ((uint32_t)sizeof(brass_slot_t))

extern const engine_ops_t BRASS_OPS;
extern const param_def_t BRASS_PARAMS[BR_NPARAMS];
void brass_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_BRASS) */
void brass_register(void);            /* params_register(PG_ENGINE, ENG_BRASS, BRASS_PARAMS, BR_NPARAMS) */
/* the players' memory: room for bytes / BRASS_SLOT_BYTES slots (at most 8; 0: BRASS is silent). Main loop, at init */
void brass_attach(void *mem, uint32_t bytes);
uint32_t brass_slots(void);
