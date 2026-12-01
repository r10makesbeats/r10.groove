/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The saved settings: the store's first object, and the pattern every record follows: a magic + version, a validate
 * step that rejects anything out of range, defaults when it fails. Version 2 (slice 6): the tempo moved into the
 * project (store/projfile.h); this keeps which project slot loads at boot. Saved only while stopped (a flash erase
 * silences the audio for 8-17 ms), and only when it changes.
 *
 * The flash layout (0.1.6): layout says which project area the settings have seen (store/flash_map.h FMAP_LAYOUT; the
 * byte was a reserved 0 before). A record from before (0) is still valid, its slot taken back into the 4 slots: the
 * settings and the presets survive the move; only the projects start over.
 *
 * CPU MODE (0.2.5) took the reserved byte: no new version (an older record's 0 is POWER, the default). */
#pragma once
#include <stdint.h>
#include "jstore.h"

#define SETTINGS_MAGIC 0x32475231u   /* "1RG2" little-endian: r10.groove settings, version 2 */
#define SETTINGS_OLD_SLOTS 8u        /* the project slots a record from before 0.1.6 may name */

typedef struct {
    uint32_t magic;
    uint8_t slot;                    /* the project slot that loads at boot, 0 .. FMAP_PRJ_SLOTS - 1 */
    uint8_t level;                   /* test click level, 0..100 % */
    uint8_t layout;                  /* FMAP_LAYOUT once the project area of this layout was set up (0: not yet) */
    uint8_t cpu;                     /* CPU MODE (core/core.h CORE_CPU_*): 0 POWER, 1 LOW LAT. The device's, not a
                                      * project's; a reserved 0 before 0.2.5, so an older record reads POWER */
} settings_t;

void settings_defaults(settings_t *s);   /* (layout 0: a first start checks the project area) */
int settings_valid(const settings_t *s, int len);   /* len: the bytes loaded (plat_store_load) */
/* boot, stopped, before the audio: the first start of this flash layout (layout != FMAP_LAYOUT). When the project
 * store (scanned) holds no copy of this layout, every sector of its area that is not erased is erased (what an older
 * firmware or another app left there), then scanned again; a store that holds one is left alone (a settings record
 * lost later never costs a project). Then layout is set and the slot taken into range. 1: save s now (something was
 * erased, or the slot moved); 0: nothing to save (an area already blank costs no write: layout is set in s, and the
 * next save of the settings keeps it; until then each start finds the area blank again, a read of 140 KB). *erased:
 * the sectors erased (-1: an erase failed: nothing marked, the next start goes on) */
int settings_layout(settings_t *s, jstore_t *prj, int *erased);
