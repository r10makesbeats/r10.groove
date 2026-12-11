/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT engine: 60 synthesized drum models (engine.h drum_model_t) in six families, behind the voice contract. A kit note's sound picks its model with KP_MODEL; the model's parameters are 8 (ids 112..119, PID_DRUM)
 * and, for the FX family, up to 12 (seq/params.h pid_drum; kit_params),
 * one table per model (kit_tables.c); LEVEL and PAN are the kit sound's own (KP_LEVEL, KP_PAN, applied by the
 * core). Parameter 0 is always TUNE; 1 is DECAY on every model but the FX family's held ones (SIREN's RATE,
 * AIRHORN's CHORD: kit_held; their length is the note's).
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
 * FX (46-52, kit_fx.c, written new; reworked in 0.4.0): sound effects (a laser, a siren, an air horn, a riser, game
 * blips, an alarm, an impact); RISER's and ALARM's DECAY is a count of beats at the tempo (kit_len_steps).
 * CIRCUIT (53-70, kit_circuit.c, 0.5.7): component-level drum circuits ported from three GPL-3.0 drum modules
 * (NOTICE): a first kit's kick, snare, clap, tom and rim, a second kit's kick, snare and tom, a third kit's kick, snare,
 * clap, cowbell, tom and conga; one loop a model (the tom and the conga share one); 0.5.9: the first kit's closed and
 * open hat (its recording: kit_hat_smp.c) and the third kit's (its circuit, in blocks the hits share).
 * Kit voices are one-shots: note_off does nothing, but on SIREN and AIRHORN, which the note holds (kit_held). A
 * voice never holds more than ENGINE_VOICE_BYTES (kit_voice.h). */
#pragma once
#include <stdint.h>
#include "engine.h"
#include "../seq/params.h"

#define KIT_PARAMS 8u                 /* per model: ids PID_DRUM .. PID_DRUM + 7 (the FX family's: kit_params) */

extern const engine_ops_t KIT_OPS;
extern const param_def_t *const KIT_TABLES[DRUM_COUNT];   /* each model's kit_params definitions */
uint32_t kit_params(uint32_t model);  /* a model's parameters: 8, an FX model's 10 to 12, six CIRCUIT models' 6 or 7 (0: none) */
void kit_register(void);              /* params_register(PG_DRUM, model, KIT_TABLES[model], kit_params) for every model */
/* the hit-to-hit noise / VARY seed back to its start (engine_register_params does it): hits then repeat exactly */
void kit_seed_reset(void);
/* a model whose DECAY is a length in beats (FX's RISER and ALARM), and such a DECAY's value in 16ths
 * (1/16 .. 3/4, then 1 BAR and 2 BAR of bar 16ths: the playing pattern's, pattern_bar) */
int kit_decay_beats(uint32_t model);
uint32_t kit_len_steps(int32_t raw, uint32_t bar);
/* a model the note holds (FX's SIREN and AIRHORN): it sounds until the note-off, then for its RELEASE */
int kit_held(uint32_t model);
/* what the screen's picture puts a sounding hit's dot by (app.c grv_view_pic; voice: the pool's state of a kit
 * voice): an FX model's level envelope now, 1 at full down to 0 (held, a length running, a swell before the hit:
 * 1); -1: a drum, which falls from its hit by its DECAY */
float kit_fall(const void *voice);
/* ROLL: a random sound for an FX model, each of its parameters drawn from the model's recipe range (out: kit_params
 * raw values, PID_DRUM_N at most; rng: the dice, moved on). The count written, 0: not an FX model */
uint32_t kit_roll(uint32_t model, uint32_t *rng, int16_t *out);
/* a DECAY that is not a time (the third kit's kick and snare: a loop's gain, a resonator's Q; u its 0..1) as the time
 * the picture's level curve takes to fall 60 dB, ms (measured on their renders at the defaults' neighbours) */
float kit_decay_ms(uint32_t model, float u);
