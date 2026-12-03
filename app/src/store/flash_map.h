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
 *   tails     0xE5000..0xF8FFF  0.3.5: each project region's second extent, 4 sectors (region k's at 0xE5000 +
 *                               k * 0x4000) in PLAT_XDATA1, for the part of a project past its region's 28,640 B
 *                               (the 40,000-byte bank). A tail sector takes 4,016 B: its bytes 0xF00..0xF4F stay
 *                               erased (below). A region's room is 28,640 + 4 * 4,016 = 44,704 B, project_t 43,996.
 *                               Up to 0.3.4 nothing used these sectors but 0.2.2's preset store (its 16 regions of 1
 *                               sector at 0xE5000..0xF4FFF: a bank per engine id but MIDI, the KIT's slot 0, + 1
 *                               spare), which a start still reads once for the KIT's bank (store/preset.h
 *                               preset_migrate; FMAP_PRE_* keeps its geometry for that read) and never writes
 *   (free)    0xF9000..0xF9FFF  1 sector of PLAT_XDATA1
 *   kits      0xFA000..0xFBFFF  the kit store (2026-12-01): 2 regions of 1 sector, the KIT's user bank + 1 spare. A
 *                               bank keeps to bytes 0..0xEFF of its sector and the rest stays erased
 *
 * PLAT_XDATA1's rule (fm1-base plat.h, bsp/docs/FLASH.md): the update loader, at the end of an install, reads the 80
 * bytes at 0xF00 of each sector there and takes them for an update record when bytes 0xF06..0xF07 are "AT" and the
 * CRC-16 at 0xF00 holds; it then clears them in place. The rule asks for bytes 0xF00..0xF07 erased. The tails keep
 * all 80 (0xF00..0xF4F) erased: whatever a loader or the chip's own boot code reads at a record's place is what an
 * unused sector has there, for 72 bytes more a sector.
 *
 * The app slot cannot grow again without moving the projects (app.c's checks fail the build first). The tails'
 * first erase must stay behind preset_migrate's one read (app_init does it before anything can save: a 0.2.2 unit's
 * kits are there until a start of this firmware moved them). A tail's bytes never read as that old store's bank by
 * chance: its head needs the old magic and two CRC-32s. */
#pragma once

#define FMAP_SECTOR 0x1000u
#define FMAP_PRJ_BASE 0xB9000u        /* PLAT_DATA_LO: fm1.toml app_end */
#define FMAP_PRJ_REGION 0x7000u       /* 7 sectors: a region's first extent (the head + 28,640 B: all of a project
                                       * up to 0.3.4; the rest of a bigger one goes to the region's tail) */
#define FMAP_PRJ_REGIONS 5u
#define FMAP_PRJ_SLOTS (FMAP_PRJ_REGIONS - 1u)   /* one region always free: a save never overwrites the copy it replaces */
#define FMAP_PRJ_END (FMAP_PRJ_BASE + FMAP_PRJ_REGIONS * FMAP_PRJ_REGION)
#define FMAP_STORE_LO 0xDC000u        /* the lowest store object (app.h APP_STORE_MAP: OBJ_PANEL) */
#define FMAP_TAIL_BASE 0xE5000u       /* PLAT_XDATA1_LO: the project regions' second extents (jstore.h jstore_tail) */
#define FMAP_TAIL_REGION 0x4000u      /* 4 sectors a region */
#define FMAP_TAIL_END (FMAP_TAIL_BASE + FMAP_PRJ_REGIONS * FMAP_TAIL_REGION)
/* the most bytes a project region takes: both extents, less the head and the tail sectors' erased bytes */
#define FMAP_PRJ_ROOM (FMAP_PRJ_REGION - 32u + FMAP_TAIL_REGION / FMAP_SECTOR * (FMAP_SECTOR - 80u))

#define FMAP_PRE_BASE 0xE5000u        /* PLAT_XDATA1_LO: 0.2.2's preset store (read once: preset_migrate) */
#define FMAP_PRE_REGION 0x1000u
#define FMAP_PRE_ROOM 0xF00u          /* the head + the bank, bytes 0..0xEFF of the sector (above) */
#define FMAP_PRE_REGIONS 16u          /* (jstore.h JSTORE_MAXREG: the most a slot store has) */
#define FMAP_PRE_SLOTS (FMAP_PRE_REGIONS - 1u)
#define FMAP_PRE_END (FMAP_PRE_BASE + FMAP_PRE_REGIONS * FMAP_PRE_REGION)

#define FMAP_KIT_BASE 0xFA000u        /* the kit store: the top of PLAT_XDATA1, never used before 2026-12-01 */
#define FMAP_KIT_REGION 0x1000u
#define FMAP_KIT_REGIONS 2u
#define FMAP_KIT_SLOTS (FMAP_KIT_REGIONS - 1u)
#define FMAP_KIT_END (FMAP_KIT_BASE + FMAP_KIT_REGIONS * FMAP_KIT_REGION)
#define FMAP_FREE_LO FMAP_TAIL_END    /* XDATA1's free run: 0xF9000..0xF9FFF, 1 sector (21 before the tails) */
#define FMAP_FREE_HI FMAP_KIT_BASE

#define FMAP_PRJ_MAGIC 0x34505247u    /* "GRP4": a project region's head (0.1.6's layout; "GRPJ" before it) */
#define FMAP_LAYOUT 2u                /* the flash layout (settings_t.layout): 2 the 0.1.6 one; 0 before it */
#define FMAP_PRE_MAGIC 0x42505247u    /* "GRPB": a preset bank region's head (0.2.2's store) */
#define FMAP_KIT_MAGIC 0x4B505247u    /* "GRPK": the kit store's region head */
