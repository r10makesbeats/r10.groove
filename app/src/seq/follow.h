/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats
 * Chord follow's maths after Skiff's (illuminus5/skiff, firmware/src/follow.c, GPL-3.0-only): NOTICE */
/* Chord follow and the conductor (0.5.5, docs/DESIGN.md § Chord follow and the conductor). A melodic track with
 * FOLLOW (seq/params.h PID_FOLLOW) moves its written notes as they play: by the distance from its own reference root
 * (its first step's chord's root) to the leader's chord's root, the nearest way, and with FIT TONES then to the
 * nearest tone of that chord. The leader is another track (the notes of the last step it played: seq.c) or the
 * pattern's conductor (seq/pattern.h pcond_t). The pattern's notes never change. Pure: no platform calls */
#pragma once
#include <stdint.h>
#include "project.h"

typedef struct {
    uint16_t pc;                      /* the chord's pitch classes, bit i: i semitones above C (0: no chord) */
    uint8_t root, rsv;                /* its root, a pitch class */
} fol_chord_t;

/* the root of the pitch classes pc, lo its lowest note: the one with a fifth above it wins, then one with a third,
 * then a flat fifth; on a tie the first from the lowest note up (Skiff's rule) */
uint32_t fol_root(uint32_t pc, uint32_t lo);
/* the chord n notes make (n 0: none) */
void fol_of_notes(const uint8_t *notes, uint32_t n, fol_chord_t *out);
/* the nearest way from pitch class `from` to `to`: -5..+6 semitones */
int32_t fol_shift(uint32_t from, uint32_t to);
/* note to the nearest pitch class of pc (a tie: the lower), inside 0..127 */
uint32_t fol_fit(uint32_t note, uint32_t pc);
/* notes (n of them) moved for the leader's chord L from the reference root ref (a pitch class), FIT fit; the ones
 * that land on a note already there go (TONES folds two onto one): the count left, 1 at least */
uint32_t fol_apply(uint8_t *notes, uint32_t n, uint32_t ref, const fol_chord_t *L, uint32_t fit);
/* track lane's reference: the root of its first step with a trig and notes within len (from step 1). 0: none */
int fol_ref(const pattern_t *p, uint32_t lane, uint32_t len, uint32_t *root);
/* .. its last step with a trig and notes within len: the chord it would ring into its loop's start with. 0: none */
int fol_last(const pattern_t *p, uint32_t lane, uint32_t len, fol_chord_t *out);
/* the conductor's chord on pattern step ps (its root, its type's pitch classes in the project's scale). 0: none */
int fol_cond(const project_t *prj, const pattern_t *p, uint32_t ps, fol_chord_t *out);
/* the order the tracks are judged in on a 16th: those another follows first (by hops from a track that follows no
 * track), then the rest, each group in track order; *cyc the tracks in a loop of follows (they play as written).
 * Returns 1 when any track follows (ord then holds the order), 0 when none does (ord untouched) */
int fol_order(const project_t *prj, uint8_t ord[GROOVE_TRACKS], uint16_t *cyc);
/* the track track t follows (0..11), or -1: OFF, COND, itself, a KIT on either side */
int32_t fol_leader(const project_t *prj, uint32_t t);
