/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Where the saves live in the flash (docs/DESIGN.md § Storage). Pure constants: app.c checks them against plat.h's
 * windows at compile time, the store modules use them, the unit tests fake a flash at the same offsets.
 *
 * With the default app slot (fm1.toml has no app_end: the app area ends at 0x93000, the image is about 237 KB of its
 * 581 KB), the data area is 0x97000..0xDFFFF. The store's objects take its top (OBJ_PANEL 0xDC000, OBJ_BLE 0xDE000:
 * a sector pair each; OBJ_SETTINGS sits at 0xFC000), which leaves 0x97000..0xDBFFF: 69 sectors.
 *
 *   projects  0x97000..0xD5FFF  9 regions of 7 sectors (28 KiB): 8 slots + 1 spare (store/jstore.h)
 *   (free)    0xD6000..0xDBFFF  6 sectors, unused
 *   presets   0xE5000..0xF4FFF  16 regions of 1 sector in PLAT_XDATA1: 15 banks (one per engine id but MIDI: 0..6 the
 *                               KIT and the first six sound engines, 7..14 engines 8..15, store/preset.h
 *                               preset_bank_of) + 1 spare. Slice 6A had 8 regions (0xE5000..0xECFFF) for 7 banks: the
 *                               store grew in place (the same base, magic and head format; the old regions' copies are
 *                               found by the scan where they are), so the banks saved before survive an update. The
 *                               update loader treats bytes 0xF00..0xF07 of a sector there as its record, so a bank
 *                               keeps to bytes 0..0xEFF of its sector and the rest stays erased.
 *   (free)    0xF5000..0xFBFFF  7 sectors of PLAT_XDATA1, unused
 *
 * Moving app_end up (a bigger app slot) moves PLAT_DATA_LO up past 0x97000: the project regions would then have to
 * shrink or move (app.c's checks fail the build first). */
#pragma once

#define FMAP_SECTOR 0x1000u
#define FMAP_PRJ_BASE 0x97000u        /* PLAT_DATA_LO at the default app_end */
#define FMAP_PRJ_REGION 0x7000u       /* 7 sectors: the biggest project_t (27.2 KB) + the head + room to grow */
#define FMAP_PRJ_REGIONS 9u
#define FMAP_PRJ_SLOTS (FMAP_PRJ_REGIONS - 1u)   /* one region always free: a save never overwrites the copy it replaces */
#define FMAP_PRJ_END (FMAP_PRJ_BASE + FMAP_PRJ_REGIONS * FMAP_PRJ_REGION)
#define FMAP_STORE_LO 0xDC000u        /* the lowest store object (app.h APP_STORE_MAP: OBJ_PANEL) */

#define FMAP_PRE_BASE 0xE5000u        /* PLAT_XDATA1_LO */
#define FMAP_PRE_REGION 0x1000u
#define FMAP_PRE_ROOM 0xF00u          /* the head + the bank, bytes 0..0xEFF of the sector (above) */
#define FMAP_PRE_REGIONS 16u          /* (jstore.h JSTORE_MAXREG: the most a slot store has) */
#define FMAP_PRE_SLOTS (FMAP_PRE_REGIONS - 1u)
#define FMAP_PRE_END (FMAP_PRE_BASE + FMAP_PRE_REGIONS * FMAP_PRE_REGION)

#define FMAP_PRJ_MAGIC 0x4A505247u    /* "GRPJ": a project region's head */
#define FMAP_PRE_MAGIC 0x42505247u    /* "GRPB": a preset bank region's head */
