/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Live chords and the live arp's shared maths (docs/DESIGN.md § Live chords and arp): the chord a key makes from the
 * track's settings (project_live_t), the arp's rates on the step grid and the order it plays its notes in. Used by
 * the main loop (nav: the chord of a key; core: live record) and the render (seq.c: the arp itself). Pure C, float
 * only, no platform calls. */
#pragma once
#include <stdint.h>
#include "project.h"

#define LIVE_CHORD_MAX GROOVE_CHORD   /* notes a chord makes: 6, what a step holds (4 until 0.4.2) */

/* the chord the key note root makes on the track (CHORD OFF: the note alone), low to high, no repeats: the count.
 * NOTES (project.h live_notes) keeps the chord's first notes from the root up, before INVERT and VOICING turn it:
 * NOTES 1 is the root alone */
uint32_t live_chord(const project_t *p, uint32_t track, int32_t root, uint8_t out[LIVE_CHORD_MAX]);
/* (0.5.5) the pitch classes of chord type `chord` (CHD_*; OFF: the root alone) on root 0..11: bit i, pitch class i;
 * the IN KEY types stacked in the project's scale (the conductor's chords: seq/follow.h) */
uint32_t live_chord_pcs(const project_t *p, uint32_t root, uint32_t chord);
/* STRUM (0.4.2, docs/DESIGN.md § Strum; seq/params.h PID_STRUM): where a chord's note starts and how loud it is.
 * time: the chord's spread from its first note to its last, frames; shape, taper -1..1; human 0..1; mode STM_* */
typedef struct {
    float time, shape, human, taper;
    uint8_t mode;
} live_strum_t;
#define LIVE_TAPER 0.6f               /* TAPER at an end: the far note at 40 % of the chord's velocity */
#define LIVE_HUMAN_FRAMES 441.0f      /* HUMAN 100 %: a note up to 10 ms early or late (never before the chord) */
#define LIVE_HUMAN_LVL 0.25f          /* .. and up to a quarter softer */
/* note `rank` (0: the lowest) of a chord of n notes: *off its start, frames after the chord's (0 or more), *lvl its
 * level, 0..1 of the chord's velocity (never over it). down: the chord goes high note first (the caller's: DOWN,
 * or ALT's turn); RANDOM takes the chord's order from seed, HUMAN the note's throws (the same seed for every note of
 * one chord). The place along the chord u (0 first .. 1 last) is bent by SHAPE (+: u to 1 - (1 - u)^3, the gaps
 * closing up; -: to u^3, the gaps opening out), the level falls with u (TAPER -) or rises to it (TAPER +) */
void live_strum(const live_strum_t *p, uint32_t rank, uint32_t n, int down, uint32_t seed, float *off, float *lvl);
float live_rate_steps(uint32_t rate);   /* steps between the arp's notes (AR_*): 4 2 4/3 1 2/3 1/2 */
/* the step arp's rate (seq/pattern.h) that plays a rate faster than a step (1/16T, 1/32) back; 0xFF: a slower one,
 * recorded note by note */
uint32_t live_rate_step_arp(uint32_t rate);
/* .. on a track whose step is `ticks` of 1/24 16th long (its SPEED; 24: the same as above): the step arp's rate
 * that plays the live arp's rate back there, 0xFF when a step holds one note or fewer, or a count no step arp has */
uint32_t live_rate_step_arp_at(uint32_t rate, uint32_t ticks);
/* the arp's place in its list for its i-th note (the step arp's orders: UP and ORDER i % n, DOWN, UPDOWN without
 * repeating the ends, RANDOM from rng; 0.5.3: CONVERGE, DIVERGE, PINKY, THUMB by i, WALK one place up or down from
 * prev, the place before (prev >= n: a run's first note, the bottom), an end turning back), n notes. A draw steps
 * rng once, only where the order takes one (live_arp_draws) */
uint32_t live_arp_pick(uint32_t *rng, uint32_t mode, uint32_t i, uint32_t n, uint32_t prev);
int live_arp_draws(uint32_t mode, uint32_t n, uint32_t prev);   /* 1: this place takes a draw of the dice */
/* .. the place with the draw x already made (the sequencer's: its dice are the track's, seq.c rnd_t) */
uint32_t live_arp_place(uint32_t mode, uint32_t i, uint32_t n, uint32_t prev, uint32_t x);
uint32_t live_arp_cycle(uint32_t mode, uint32_t n);   /* notes before the order repeats (UPDOWN, PINKY, THUMB 2n - 2) */
#define LIVE_ARP_RANDOM(m) ((m) == ARP_RANDOM || (m) == ARP_WALK)   /* an order of the dice, not of the cycle */
/* a place on the global step grid moved by the swing (sw 50..75 %): the off-beat 16ths later, as the seq plays
 * them, the places between stretched to match */
float live_swing(float pos, uint32_t sw);
float live_floor(float x);            /* (no libm) */
/* KEYS SCALE (project_perf_t.keys, docs/DESIGN.md § Controls): the note white key w (0..15) plays on a melodic track
 * in play mode: the project's scale (OFF, chromatic: the major scale) in order from its root in octave 3 (the lowest
 * root at or above C3, MIDI 48), white 1 the root, each next key the next degree; oct the keys' octave shift */
int32_t live_scale_key(const project_t *p, uint32_t w, int32_t oct);
