/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT engine: 53 synthesized drum models (engine.h drum_model_t) in five families, behind the voice contract. A kit note's sound picks its model with KP_MODEL; the model's 8 parameters are ids 112..119 (PID_DRUM),
 * one table per model (kit_tables.c); LEVEL and PAN are the kit sound's own (KP_LEVEL, KP_PAN, applied by the
 * core). Parameter 0 is always TUNE and 1 always DECAY.
 *
 * CLASSIC (models 0-20, kit.c, written new for r10.groove): six loops share the render code, each with its own
 * constants per model:
 *   KICK     a swept sine with a hold, a filtered noise click and a second-harmonic knock
 *   SNARE    two membrane modes with a pitch drop, high-passed and low-passed noise (the wires), a crack
 *   CLAP     bandpassed noise in 1-6 spaced bursts and a tail
 *   HAT      six square oscillators at inharmonic ratios plus noise, bandpassed and high-passed (closed, open)
 *   NOISE    bandpassed noise with an attack, bead grains or a tick train (shaker, tambourine, guiro, cabasa, snap)
 *   MODAL    three decaying modes with a pitch drop and a noise click (toms, conga, bongo, cowbell, clave, rim,
 *            timbale, woodblock, triangle)
 * A CLASSIC voice is 72 bytes (of ENGINE_VOICE_BYTES) and costs a few sines or one biquad per sample.
 * ANALOG (21-33, kit_analog.c): circuit-style drums re-implemented from published fit notes of an MIT-licensed
 * project (NOTICE): kicks, a snare, a clap, a rim, a tom, a cowbell, a clave, maracas, hats and a cymbal.
 * FM DRUM (34-39, kit_fm.c): two-operator kick and tom, a tone-and-noise snare, FM hats and a three-operator
 * cymbal, ported from a GPL-3.0 drum firmware (NOTICE) and rewritten in float for this contract.
 * MODAL (40-45, kit_modal.c): decaying-mode drums (a two-mode kick, a tom with its shell, a snare with wires,
 * seeds ringing in a shell, a rim, a partial cymbal), re-implemented from the same MIT project's fit notes.
 * FX (46-52, kit_fx.c, written new): sound effects (a laser, a siren, a horn, a riser, game blips, an alarm, an
 * impact); the long ones' DECAY is a count of beats at the tempo (kit_len_steps).
 * Kit voices are one-shots: note_off does nothing. A voice never holds more than ENGINE_VOICE_BYTES (kit_voice.h). */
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
/* a model whose DECAY is a length in beats (FX's SIREN, HORN, RISER, ALARM), and such a DECAY's value in 16ths
 * (1/16 .. 3/4, then 1 BAR and 2 BAR of bar 16ths: the playing pattern's, pattern_bar) */
int kit_decay_beats(uint32_t model);
uint32_t kit_len_steps(int32_t raw, uint32_t bar);
