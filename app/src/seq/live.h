/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Live chords and the live arp's shared maths (docs/DESIGN.md § Live chords and arp): the chord a key makes from the
 * track's settings (project_live_t), the arp's rates on the step grid and the order it plays its notes in. Used by
 * the main loop (nav: the chord of a key; core: live record) and the render (seq.c: the arp itself). Pure C, float
 * only, no platform calls. */
#pragma once
#include <stdint.h>
#include "project.h"

#define LIVE_CHORD_MAX 4u             /* notes a chord makes (a step holds 4: a 9th leaves out its 5th) */

/* the chord the key note root makes on the track (CHORD OFF: the note alone), low to high, no repeats: the count */
uint32_t live_chord(const project_t *p, uint32_t track, int32_t root, uint8_t out[LIVE_CHORD_MAX]);
float live_rate_steps(uint32_t rate);   /* steps between the arp's notes (AR_*): 4 2 4/3 1 2/3 1/2 */
/* the step arp's rate (seq/pattern.h) that plays a rate faster than a step (1/16T, 1/32) back; 0xFF: a slower one,
 * recorded note by note */
uint32_t live_rate_step_arp(uint32_t rate);
/* .. on a track whose step is `ticks` of 1/24 16th long (its SPEED; 24: the same as above): the step arp's rate
 * that plays the live arp's rate back there, 0xFF when a step holds one note or fewer, or a count no step arp has */
uint32_t live_rate_step_arp_at(uint32_t rate, uint32_t ticks);
/* the arp's place in its list for its i-th note (the step arp's orders: UP and ORDER i % n, DOWN, UPDOWN without
 * repeating the ends, RANDOM from rng), n notes */
uint32_t live_arp_pick(uint32_t *rng, uint32_t mode, uint32_t i, uint32_t n);
uint32_t live_arp_cycle(uint32_t mode, uint32_t n);   /* notes before the order repeats (UPDOWN 2n - 2) */
/* a place on the global step grid moved by the swing (sw 50..75 %): the off-beat 16ths later, as the seq plays
 * them, the places between stretched to match */
float live_swing(float pos, uint32_t sw);
float live_floor(float x);            /* (no libm) */
/* KEYS SCALE (project_perf_t.keys, docs/DESIGN.md § Controls): the note white key w (0..15) plays on a melodic track
 * in play mode: the project's scale (OFF, chromatic: the major scale) in order from its root in octave 3 (the lowest
 * root at or above C3, MIDI 48), white 1 the root, each next key the next degree; oct the keys' octave shift */
int32_t live_scale_key(const project_t *p, uint32_t w, int32_t oct);
