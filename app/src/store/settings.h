/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The saved settings: the store's first object, and the pattern every record follows: a magic + version, a validate
 * step that rejects anything out of range, defaults when it fails. Version 2 (slice 6): the tempo moved into the
 * project (store/projfile.h); this keeps which project slot loads at boot. Saved only while stopped (a flash erase
 * silences the audio for 8-17 ms), and only when it changes. */
#pragma once
#include <stdint.h>

#define SETTINGS_MAGIC 0x32475231u   /* "1RG2" little-endian: r10.groove settings, version 2 */

typedef struct {
    uint32_t magic;
    uint8_t slot;                    /* the project slot that loads at boot, 0 .. FMAP_PRJ_SLOTS - 1 */
    uint8_t level;                   /* test click level, 0..100 % */
    uint8_t rsv[2];
} settings_t;

void settings_defaults(settings_t *s);
int settings_valid(const settings_t *s, int len);   /* len: the bytes loaded (plat_store_load) */
