/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT engine: 21 synthesized drum models (engine.h drum_model_t), written new for r10.groove, behind the voice
 * contract. A kit note's sound picks its model with KP_MODEL; the model's 8 parameters are ids 112..119 (PID_DRUM),
 * one table per model (kit_tables.c); LEVEL and PAN are the kit sound's own (KP_LEVEL, KP_PAN, applied by the
 * core). Parameter 0 is always TUNE and 1 always DECAY.
 *
 * Six families share the render code, each with its own constants per model:
 *   KICK     a swept sine with a hold, a filtered noise click and a second-harmonic knock
 *   SNARE    two membrane modes with a pitch drop, high-passed and low-passed noise (the wires), a crack
 *   CLAP     bandpassed noise in 1-6 spaced bursts and a tail
 *   HAT      six square oscillators at inharmonic ratios plus noise, bandpassed and high-passed (closed, open)
 *   NOISE    bandpassed noise with an attack, bead grains or a tick train (shaker, tambourine, guiro, cabasa, snap)
 *   MODAL    three decaying modes with a pitch drop and a noise click (toms, conga, bongo, cowbell, clave, rim,
 *            timbale, woodblock, triangle)
 * A voice is 72 bytes (of ENGINE_VOICE_BYTES) and costs a few sines or one biquad per sample. Kit voices are one-shots:
 * note_off does nothing. */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

#define KIT_PARAMS 8u                 /* per model: ids PID_DRUM .. PID_DRUM + 7 */

extern const engine_ops_t KIT_OPS;
extern const param_def_t *const KIT_TABLES[DRUM_COUNT];   /* each model's KIT_PARAMS definitions */
void kit_register(void);              /* params_register(PG_DRUM, model, KIT_TABLES[model], 8) for every model */
/* the hit-to-hit noise / VARY seed back to its start (engine_register_params does it): hits then repeat exactly */
void kit_seed_reset(void);
