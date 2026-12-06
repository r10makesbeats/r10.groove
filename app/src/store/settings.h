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
 * CPU MODE (0.2.5) took the reserved byte: no new version (0.2.6: its 0 reads LOW LAT, the default; above).
 *
 * CLK OFS (0.2.14) had no byte left, so the record grew from 8 to 12 bytes (the store's object holds any length:
 * the flash layout is as it was). A record of the old 8 is still valid and reads CLK OFS 0 (settings_take); a
 * firmware from before 0.2.14 reads the first 8 of a new one as it always did.
 *
 * The player's defaults (0.4.1, seq/udefs.h) ride behind it the same way: the record is 48 bytes, its last 36 the
 * defaults' own record (ud[0] 0: none set). A record of 12 is still valid and has none; a firmware from before
 * reads the first 12 of a new one, and the defaults go when it saves its settings. */
#pragma once
#include <stdint.h>
#include "jstore.h"

#define SETTINGS_MAGIC 0x32475231u   /* "1RG2" little-endian: r10.groove settings, version 2 */
#define SETTINGS_OLD_SLOTS 8u        /* the project slots a record from before 0.1.6 may name */

#define SETTINGS_UD 36u              /* (seq/udefs.h UDEFS_BYTES: app.c checks they agree) */
typedef struct {
    uint32_t magic;
    uint8_t slot;                    /* the project slot that loads at boot, 0 .. FMAP_PRJ_SLOTS - 1 */
    uint8_t level;                   /* test click level, 0..100 % */
    uint8_t layout;                  /* FMAP_LAYOUT once the project area of this layout was set up (0: not yet) */
    uint8_t cpu;                     /* CPU MODE, the device's (not a project's): SETTINGS_CPU_* below */
    int8_t clk_ofs;                  /* CLK OFS, ms, -SETTINGS_CLK_OFS .. + (core/core.h core_t.clk_ofs) */
    uint8_t prg;                     /* PRG CHG (0.2.21; core.h CORE_PRG_*): 0 OFF, 1 IN, 2 OUT, 3 BOTH. The byte was
                                      * a reserved 0: a record from before reads OFF */
    uint8_t rsv[2];                  /* 0 */
    uint8_t ud[SETTINGS_UD];         /* the player's defaults (seq/udefs.h: its record as it is; ud[0] 0: none).
                                      * Checked where it is used (udefs_fix), not here: a later version's record
                                      * this firmware cannot read costs no settings */
} settings_t;
#define SETTINGS_BYTES_V1 8          /* the record before 0.2.14: up to cpu */
#define SETTINGS_BYTES_V2 12         /* .. and before 0.4.1: up to rsv */
#define SETTINGS_CLK_OFS 50

/* settings_t.cpu: a reserved 0 before 0.2.5; 0.2.5 wrote 0 for POWER (its default) and 1 for LOW LAT. 0.2.6 makes LOW
 * LAT the default (0.2.5's POWER gained nothing on the device), so 0 now reads LOW LAT (an older record, or a 0.2.5
 * one left at POWER, is LOW LAT once and from then on) and a deliberate POWER is written as 2, which sticks */
enum { SETTINGS_CPU_OLD = 0, SETTINGS_CPU_LOWLAT = 1, SETTINGS_CPU_POWER = 2 };

void settings_defaults(settings_t *s);   /* (layout 0: a first start checks the project area) */
int settings_valid(const settings_t *s, int len);   /* len: the bytes loaded (plat_store_load): a whole record */
/* what was loaded made whole: a record of SETTINGS_BYTES_V1 gets what came later at its defaults (CLK OFS 0), one
 * of SETTINGS_BYTES_V2 no player's defaults, then
 * settings_valid. 1: use it; 0: take the defaults */
int settings_take(settings_t *s, int len);
/* boot, stopped, before the audio: the first start of this flash layout (layout != FMAP_LAYOUT). When the project
 * store (scanned) holds no copy of this layout, every sector of its area that is not erased is erased (what an older
 * firmware or another app left there), then scanned again; a store that holds one is left alone (a settings record
 * lost later never costs a project). Then layout is set and the slot taken into range. 1: save s now (something was
 * erased, or the slot moved); 0: nothing to save (an area already blank costs no write: layout is set in s, and the
 * next save of the settings keeps it; until then each start finds the area blank again, a read of 140 KB). *erased:
 * the sectors erased (-1: an erase failed: nothing marked, the next start goes on) */
int settings_layout(settings_t *s, jstore_t *prj, int *erased);
