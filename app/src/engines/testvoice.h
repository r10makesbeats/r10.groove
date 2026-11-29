/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Slice 2's test voice, behind the engine contract (engine.h) until slice 3's engines land: a sine blip whose pitch
 * follows the note and whose level follows the velocity, with a decay; on a KIT track each sound is a blip at its
 * model's pitch, the hats and shakers a burst of noise. Parameters (ENGINE ids): PITCH (semitones), DECAY, TONE (a
 * second harmonic); kit sounds: TUNE, DECAY, TONE. Enough for the tests to hear notes, chords, locks and kit lanes. */
#pragma once
#include <stdint.h>
#include "engine.h"

typedef struct {
    float phase, inc, env, decay, rel, tone, amp;
    uint32_t noise;                   /* LCG state: >0 on a noise sound */
    uint8_t gate, rsv[3];
} testvoice_t;

extern const engine_ops_t TESTVOICE_OPS;
void testvoice_register(void);        /* its tables: ENGINE for every melodic engine, DRUM for every model */
