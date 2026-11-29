/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Slice 1's saved settings (tempo, test level): the first store object, and the pattern every later record follows:
 * a magic + version, a validate step that rejects anything out of range, defaults when it fails. Saved only while
 * stopped (a flash erase silences the audio for 8-17 ms). Projects, presets and kits come in slice 6. */
#pragma once
#include <stdint.h>

#define SETTINGS_MAGIC 0x31475231u   /* "1RG1" little-endian: r10.groove settings, version 1 */

typedef struct {
    uint32_t magic;
    uint16_t bpm;                    /* GROOVE_BPM_MIN .. GROOVE_BPM_MAX */
    uint8_t level;                   /* test click level, 0..100 % */
    uint8_t rsv[1];
} settings_t;

void settings_defaults(settings_t *s);
int settings_valid(const settings_t *s, int len);   /* len: the bytes loaded (plat_store_load) */
