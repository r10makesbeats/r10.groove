/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The TEXTURE engine: a lo-fi bed you play on a track, behind the voice contract (docs/DESIGN.md § Engines). A note
 * starts the bed and a held note keeps it running; the chain's envelope fades it in and out (one voice a track:
 * VPOOL_CAP 1, a new note crossfades over the steal's fade). Six beds, each a few cheap noise processes:
 *
 *   VINYL  crackle (sparse clicks, some loud), surface hiss, the platter's rumble
 *   TAPE   hiss with a slow wow in its level and colour, the machine's hum (a mains fundamental and harmonics)
 *   RAIN   a wash of fine drops (dense tiny pings at random pitches) over a soft roar
 *   ROOM   the air of a room: a soft, dark pink-ish noise, a little high air, a low hum
 *   RADIO  static between stations: band-limited hiss, bursts of crackle, a faint heterodyne whistle drifting
 *   FIRE   a low roar with crackles in clusters and the odd pop
 *
 *   DENSITY  how many events (clicks, drops, crackles); TONE dark .. bright; LEVEL the bed's level; MOTION how much
 *            it changes on its own (a slow random walk in level, colour and density); MIX the bed's balance (its
 *            events against its noise: crackle vs hiss, drops vs wash, hum vs hiss ...)
 *
 * The note's pitch moves the colour a little (+-1 octave of the TONE corner over +-2 octaves from C4). Velocity:
 * none (the chain's). Bounded: every event's level is capped, the noise filters are one-poles and a resonator held
 * stable, so no setting runs away. The control hook (texture_control) reads every knob live; the render ramps them.
 * A voice fits ENGINE_VOICE_BYTES: no attached memory, no shared state. Like VA, a voice sounds until the chain's
 * amp envelope ends it. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

enum { TX_MODEL, TX_DENSITY, TX_TONE, TX_LEVEL, TX_MOTION, TX_MIX, TX_NPARAMS };
enum { TX_VINYL, TX_TAPE, TX_RAIN, TX_ROOM, TX_RADIO, TX_FIRE, TX_MODELS };

extern const engine_ops_t TEXTURE_OPS;
extern const param_def_t TEXTURE_PARAMS[TX_NPARAMS];
void texture_register(void);          /* params_register(PG_ENGINE, ENG_TEXTURE, TEXTURE_PARAMS, TX_NPARAMS) */
void texture_control(void *voice, const engine_note_t *n);   /* engine_control(ENG_TEXTURE) */
