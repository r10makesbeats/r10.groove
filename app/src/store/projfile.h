/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* A project as saved: project_t's bytes as they are, up to the bank's used bytes (the bank is already packed, and
 * the last field: seq/project.h), so a typical project is a few KB and the biggest PROJECT_BYTES. A load checks the
 * magic, the version and the size (sizeof (project_t) at that version) against this build's, and the length
 * against the bank's lengths, before it copies anything; then the ranges (project_valid) and the parameter values
 * (project_clamp). Versions 2 to 9 are migrated (docs/DESIGN.md § Projects: read in version 9's layout, then moved up
 * in place: tracks 9-12 and patterns 17-64 come in empty). Version 10 gets the empty chain. Versions 11 to 13
 * have a shorter bank (PROJFILE_V13_BANK bytes). All versions before 25 get an empty name. The bank moves last
 * byte first to allow a version 14-24 file in two extents to load in place. core_reload repacks older patterns.
 * Unknown versions are refused.
 * Pure: the bytes come from the slot store (store/jstore.h) or a test. */
#pragma once
#include <stdint.h>
#include "../seq/project.h"

#define PROJFILE_V13_BANK 24576u      /* the bank up to version 13 (0.3.4): GROOVE_BANK_BYTES then */
#define PROJFILE_V13_BYTES 28572u     /* .. and sizeof (project_t) at versions 11 to 13 */

/* Version 9's layout (8 tracks, 16 patterns, 8-bit mutes), frozen: what versions 2 to 9 are read as before they are
 * moved up into this version's (in place: no copy of it is ever made). The tests build old blobs with it */
typedef struct {
    uint32_t magic;
    uint16_t version, size;
    uint16_t bpm;
    uint8_t swing, scale, root, clock, clock_out, quant, pattern, mute, solo, bend;
    uint32_t seed;
    track_t trk[8];
    ksound_t ks[GROOVE_KIT_SLOTS][GROOVE_KIT_SOUNDS];
    project_fx_t fx;
    project_rec_t rec;
    project_lofi_t lofi;
    project_perf_t perf;
    project_live_t live[8];
    uint8_t pin[PRJ_PINS][PRJ_PIN_VALS];
    uint16_t bank_len[16];
    uint8_t bank[PROJFILE_V13_BANK];
} project_v9_t;

#define PROJFILE_HEAD_BYTES ((uint32_t)(sizeof(project_t) - GROOVE_BANK_BYTES))   /* everything before the bank */
#define PROJFILE_MAX ((uint32_t)sizeof(project_t))

uint32_t projfile_len(const project_t *p);   /* the bytes a save writes */
/* The picker shows this summary only for a readable saved project. */
typedef struct {
    char name[PROJECT_NAME + 1u];
    uint8_t pat, count;
    uint16_t bpm, free;
} projfile_info_t;
/* The same migrated header and range checks used on load, before replacing a slot.
 * Only the first extent is read here. The journal checks the CRC of both extents. Main loop only. */
int projfile_validate(const uint8_t *b, uint32_t len, projfile_info_t *info);
/* 0 for a supported layout, -1 corrupt or -2 another version or size. */
int projfile_check(const uint8_t *b, uint32_t len);
/* projfile_check, then the copy (the bank's tail zeroed), project_valid and project_clamp. 0 loaded; -1 / -2 as
 * projfile_check (p untouched); -3 out of range (p overwritten: load the factory project). projfile_check reads
 * the bytes before the bank only (PROJFILE_HEAD_BYTES at most), and b may be p itself for a version 11 or later
 * (a pre-25 bank moves up from the end), which is how a saved project in two flash extents loads: checked in place, copied
 * into the project, read there */
int projfile_read(project_t *p, const uint8_t *b, uint32_t len);
