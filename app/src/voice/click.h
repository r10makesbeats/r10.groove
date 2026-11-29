/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Slice 1's test voice: a short pitched click (a sine blip with a fast exponential decay), so the transport can be
 * heard and the host tests can check the output. It goes once the voice pool and the KIT engine land; the pool keeps
 * its shape: trigger at a frame offset, render adds into a float buffer. */
#pragma once
#include <stdint.h>

typedef struct {
    float phase, inc;                /* turns, turns per frame */
    float env, decay;                /* amplitude, per-frame multiplier */
} click_t;

void click_init(click_t *c);
void click_trigger(click_t *c, float hz, float amp, float decay_ms);
/* adds n frames of the voice to out (mono) */
void click_render(click_t *c, float *out, uint32_t n);
