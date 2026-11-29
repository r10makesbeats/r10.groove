/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The project: the 8 tracks (engine, output, base parameter values), the kit sounds, the global settings, and the
 * bank: all 16 patterns, packed (seq/pattern.h pattern_pack) one after another. Plain POD with a magic + version,
 * so slice 6 can store it as it is (docs/DESIGN.md § Storage).
 *
 * Two patterns are unpacked at a time (core.h): the playing one and the queued one. The bank's copy of the playing
 * pattern is refreshed when another takes over and before a save (core_commit). Pure: no platform calls. */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "params.h"
#include "pattern.h"

#define PROJECT_MAGIC 0x50524731u     /* "1GRP" little-endian */
/* The one place to bump: any change to project_t (or to what it holds: track_t, ksound_t) changes PROJECT_VERSION
 * and PROJECT_BYTES together. store/projfile.c fails the build when sizeof (project_t) != PROJECT_BYTES, and
 * tests/unit/test_store.c pins the field offsets of this version. A saved project of another version or size is
 * refused cleanly (the factory project loads instead): no migration before 1.0. Keep the bank the last field (a save
 * writes the struct up to the bank's used bytes). */
#define PROJECT_VERSION 1u
#define PROJECT_BYTES 27192u          /* sizeof (project_t) at PROJECT_VERSION */
#define KIT_NONE 0xFFu

enum { ROUTE_INT, ROUTE_MIDI, ROUTE_COUNT };   /* a track plays its engine, or sends MIDI out (USB + BLE) */
enum { CLOCK_INT, CLOCK_EXT };                 /* the tempo: our own, or MIDI clock in */

typedef struct {
    uint8_t engine;                   /* engine_id_t */
    uint8_t route;                    /* ROUTE_* */
    uint8_t chan;                     /* MIDI channel 0..15 */
    uint8_t kit;                      /* the kit slot of a KIT track, else KIT_NONE */
    uint8_t note;                     /* the note a new step gets (the last one played) */
    uint8_t rsv[3];
    int16_t p[PID_TRACK_COUNT];       /* base values, ids 0..111 */
} track_t;

typedef struct { int16_t p[PID_KIT_N]; } ksound_t;   /* a kit sound's base values, ids 112..127 */

typedef struct {
    uint32_t magic;
    uint16_t version, size;
    uint16_t bpm;
    uint8_t swing;                    /* 50..75 %: the global swing */
    uint8_t scale, root;              /* in-key: SCALE_* (SCALE_OFF: chromatic) and its root 0..11 */
    uint8_t clock;                    /* CLOCK_* */
    uint8_t clock_out;                /* send MIDI clock (and start / stop) while it runs on its own */
    uint8_t quant;                    /* live record quantise: 1 to the step, 0 with micro-timing */
    uint8_t pattern;                  /* the pattern playing */
    uint8_t mute, solo;               /* the mutes and solos (seq_t's) as saved: a bit per track */
    uint8_t rsv;
    uint32_t seed;                    /* the probability dice's seed at each start: repeatable */
    track_t trk[GROOVE_TRACKS];
    ksound_t ks[GROOVE_KIT_SLOTS][GROOVE_KIT_SOUNDS];
    uint16_t bank_len[GROOVE_PATTERNS];
    uint8_t bank[GROOVE_BANK_BYTES];
} project_t;

/* in-key scales */
enum { SCALE_OFF, SCALE_MAJOR, SCALE_MINOR, SCALE_DORIAN, SCALE_PHRYGIAN, SCALE_MIXOLYDIAN, SCALE_HARMMINOR,
       SCALE_MINPENTA, SCALE_MAJPENTA, SCALE_BLUES, SCALE_COUNT };
extern const char *const SCALE_NAMES[SCALE_COUNT];
extern const char *const ROOT_NAMES[12];
int32_t scale_snap(uint32_t scale, uint32_t root, int32_t note);   /* the nearest note of the scale (ties down) */
int32_t scale_move(uint32_t scale, uint32_t root, int32_t note, int32_t steps);   /* steps along the scale */

/* the param selector of a track (sound: the kit sound, for ids >= 112) */
param_sel_t project_sel(const project_t *p, uint32_t track, uint32_t sound);
int32_t project_base(const project_t *p, uint32_t track, uint32_t sound, uint32_t pid);
void project_set_base(project_t *p, uint32_t track, uint32_t sound, uint32_t pid, int32_t v);
int project_is_kit(const project_t *p, uint32_t track);
uint32_t project_lane0(const project_t *p, uint32_t track);   /* a track's first lane */
uint32_t project_lanes(const project_t *p, uint32_t track);   /* 11 on a KIT track, else 1 */
uint32_t project_lane_track(const project_t *p, uint32_t lane);   /* the track a lane plays on (GROOVE_TRACKS: none) */

/* defaults (after the engines registered their parameters) */
void project_defaults(project_t *p);
void project_reset_engine(project_t *p, uint32_t track);   /* engine ids 0..15 to the engine's defaults */
void project_reset_sound(project_t *p, uint32_t slot, uint32_t sound, uint32_t model);
/* change a track's engine: a KIT takes a free kit slot (-1: none left, nothing changed) */
int project_set_engine(project_t *p, uint32_t track, uint32_t engine);
int project_valid(const project_t *p);   /* the ranges a load must hold (store/projfile.c) */
void project_clamp(project_t *p);     /* every base value into its parameter's range (a load from the flash) */

/* the bank: 0 ok, -1 no room (nothing changed) */
const uint8_t *project_bank_get(const project_t *p, uint32_t idx, uint32_t *len);
/* make entry idx len bytes long (the rest shifted), *at its bytes to write */
int project_bank_resize(project_t *p, uint32_t idx, uint32_t len, uint8_t **at);
int project_bank_put(project_t *p, uint32_t idx, const uint8_t *data, uint32_t len);
uint32_t project_bank_used(const project_t *p);
