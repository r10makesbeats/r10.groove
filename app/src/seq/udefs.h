/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The player's own defaults (0.4.1, docs/DESIGN.md § Player defaults): what a new project and a pattern never used
 * start from, set from the site's DEFAULTS pad and kept with the device's settings (store/settings.h), outside any
 * project. A record of UDEFS_BYTES, a byte a field (the tempo two, low first), each held to its range (UDEFS_FIELDS:
 * the one table the firmware clamps by and the site's encoder is checked against, tests/web/defaults).
 *
 * The stock defaults (project_set_defaults, pattern_clear) are part of the project format (seq/sset.h SSET_BASE) and
 * never change: the record is a layer put on top of them where a default is taken (core.c), and a pattern stores
 * what it really holds, so a project made under a player's defaults plays the same on a device without them.
 * Pure: no platform calls. */
#pragma once
#include <stdint.h>
#include "project.h"

#define UDEFS_VERSION 1u
#define UDEFS_BYTES 36u
/* the record's bytes */
enum { UD_VER, UD_KEYVEL, UD_KEYLVL, UD_RATE, UD_GRIT, UD_BPM, UD_BPM_HI, UD_SWING, UD_SCALE, UD_ROOT, UD_LEN, UD_BEATS,
       UD_UNIT, UD_COUNTIN, UD_CLICK, UD_CLICKLVL, UD_MUTETM, UD_QUANT, UD_QSTR, UD_MUTES, UD_KEYS,
       UD_ENG,                        /* 12 bytes: each track's engine (engines/engine.h ids; two KITs at most) */
       UD_RSV = UD_ENG + GROOVE_TRACKS };   /* 0 to the end */
typedef struct { uint8_t off, size; int16_t min, max, def; } udefs_field_t;
#define UDEFS_NFIELDS 31u
extern const udefs_field_t UDEFS_FIELDS[UDEFS_NFIELDS];

void udefs_stock(uint8_t *r);         /* version 1 with every field at the stock default */
/* a record as it came in, made one this firmware can use: -1 a version it does not know (r untouched); else the
 * fields it had to change (out of range: to the nearest end; a third KIT: the track's stock engine, or VA; the
 * spare bytes: 0) */
int udefs_fix(uint8_t *r);
/* onto a project (or a head) that holds the stock defaults: what the project keeps for all its patterns (KEY VEL,
 * the click and count-in, QUANT, MUTE AT, MUTES, KEYS: not on a head); the sound set's part (tempo, swing, key, the
 * lo-fi globals, the tracks' engines); a pattern never used (every track's LEN; sig: its time signature too) */
void udefs_project(const uint8_t *r, project_t *p);
void udefs_set(const uint8_t *r, project_t *head);
void udefs_pattern(const uint8_t *r, pattern_t *p, int sig);
