/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Where the saves live in the flash (docs/DESIGN.md § Storage). Pure constants: app.c checks them against plat.h's
 * windows at compile time, the store modules use them, the unit tests fake a flash at the same offsets.
 *
 * Firmware 0.1.6 raised the app slot (fm1.toml app_end = 0xB9000: 737,212 B of code) and moved the projects up to
 * meet it: the data area is now 0xB9000..0xDFFFF (PLAT_DATA_LO is app_end). The store's objects take its top
 * (OBJ_PANEL 0xDC000, OBJ_BLE 0xDE000: a sector pair each; OBJ_SETTINGS sits at 0xFC000), which leaves
 * 0xB9000..0xDBFFF: 35 sectors, all of them the projects'.
 *
 *   projects  0xB9000..0xDBFFF  5 regions of 7 sectors (28 KiB): 4 slots + 1 spare (store/jstore.h). Up to 0.1.5 they
 *                               were 9 regions at 0x97000..0xD5FFF (8 slots) and 0xD6000..0xDBFFF was free; the first
 *                               start of 0.1.6 erases this area once (FMAP_LAYOUT, store/settings.h settings_layout),
 *                               and the heads carry a new magic, so an old copy never loads as anything
 *   presets   0xE5000..0xF4FFF  16 regions of 1 sector in PLAT_XDATA1: 15 banks (one per engine id but MIDI: 0..6 the
 *                               KIT and the first six sound engines, 7..14 engines 8..15, store/preset.h
 *                               preset_bank_of) + 1 spare. Slice 6A had 8 regions (0xE5000..0xECFFF) for 7 banks: the
 *                               store grew in place (the same base, magic and head format; the old regions' copies are
 *                               found by the scan where they are), so the banks saved before survive an update. The
 *                               update loader treats bytes 0xF00..0xF07 of a sector there as its record, so a bank
 *                               keeps to bytes 0..0xEFF of its sector and the rest stays erased. Not moved by 0.1.6.
 *   (free)    0xF5000..0xFBFFF  7 sectors of PLAT_XDATA1, unused
 *
 * The app slot cannot grow again without moving the projects (app.c's checks fail the build first): the next room is
 * XDATA1's 28 KB, which a project region fits only split around each sector's 0xF00 bytes. */
#pragma once

#define FMAP_SECTOR 0x1000u
#define FMAP_PRJ_BASE 0xB9000u        /* PLAT_DATA_LO: fm1.toml app_end */
#define FMAP_PRJ_REGION 0x7000u       /* 7 sectors: the biggest project_t (27.2 KB) + the head + room to grow */
#define FMAP_PRJ_REGIONS 5u
#define FMAP_PRJ_SLOTS (FMAP_PRJ_REGIONS - 1u)   /* one region always free: a save never overwrites the copy it replaces */
#define FMAP_PRJ_END (FMAP_PRJ_BASE + FMAP_PRJ_REGIONS * FMAP_PRJ_REGION)
#define FMAP_STORE_LO 0xDC000u        /* the lowest store object (app.h APP_STORE_MAP: OBJ_PANEL) */

#define FMAP_PRE_BASE 0xE5000u        /* PLAT_XDATA1_LO */
#define FMAP_PRE_REGION 0x1000u
#define FMAP_PRE_ROOM 0xF00u          /* the head + the bank, bytes 0..0xEFF of the sector (above) */
#define FMAP_PRE_REGIONS 16u          /* (jstore.h JSTORE_MAXREG: the most a slot store has) */
#define FMAP_PRE_SLOTS (FMAP_PRE_REGIONS - 1u)
#define FMAP_PRE_END (FMAP_PRE_BASE + FMAP_PRE_REGIONS * FMAP_PRE_REGION)

#define FMAP_PRJ_MAGIC 0x34505247u    /* "GRP4": a project region's head (0.1.6's layout; "GRPJ" before it) */
#define FMAP_LAYOUT 2u                /* the flash layout (settings_t.layout): 2 the 0.1.6 one; 0 before it */
#define FMAP_PRE_MAGIC 0x42505247u    /* "GRPB": a preset bank region's head */
