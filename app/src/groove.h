/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* r10.groove: constants shared by every module (pure C99, float only, no platform calls).
 * The hardware budgets behind these numbers are in docs/DESIGN.md and CLAUDE.md. */
#pragma once
#include <stdint.h>

#define GROOVE_SR 44117.647f          /* the FM-1's real output rate (fm1-base's I2S clock), Hz */
#define GROOVE_BLOCK 256u             /* frames per render block (app.h APP_BLOCK): 5.8 ms */
#define GROOVE_TRACKS 8u              /* tracks per project */
#define GROOVE_MAX_STEPS 64u          /* steps per track, at most */
#define GROOVE_PAGE_STEPS 16u         /* steps per page (the 16 white keys) */
#define GROOVE_PAGES (GROOVE_MAX_STEPS / GROOVE_PAGE_STEPS)
#define GROOVE_BPM_MIN 30
#define GROOVE_BPM_MAX 300
#define GROOVE_BPM_DEFAULT 120
#define GROOVE_PATTERNS 16u           /* patterns per project */
#define GROOVE_KIT_SOUNDS 11u         /* sounds per KIT track: one per black key */
#define GROOVE_KIT_SLOTS 2u           /* KIT tracks per project, at most (docs/DESIGN.md § Sequencer: RAM) */
#define GROOVE_CHORD 4u               /* notes per step, at most */
/* lanes: one per track (its melodic steps), then GROOVE_KIT_SOUNDS per kit slot. A lane is one row of steps */
#define GROOVE_LANES (GROOVE_TRACKS + GROOVE_KIT_SLOTS * GROOVE_KIT_SOUNDS)
#define GROOVE_LOCKS 384u             /* p-locks per pattern (the sparse pool) */
#define GROOVE_BANK_BYTES 24576u      /* the packed patterns of the project (seq/project.h) */
#define GROOVE_UNDO_BYTES 8192u       /* one packed pattern for undo, one for the clipboard */
#define GROOVE_NOTE_NONE 0xFFu        /* an unused chord note */
#define GROOVE_VOICES 24u             /* the shared voice pool (voice/pool.h) */
#define GROOVE_BASS_LINES 2u          /* BASS strings in the pool (engines/bass.h: ~8.4 KB each); its voice cap */
#define GROOVE_STRINGS_SLOTS 4u       /* STRINGS voices (engines/strings.h: ~4.4 KB a slot, 16-bit lines); its cap */
#define GROOVE_CHOIR_SLOTS 6u         /* CHOIR voices (engines/choir.h: a section a slot); its cap */
#define GROOVE_BRASS_SLOTS 6u         /* BRASS voices (engines/brass.h: 256 B a slot); its cap */
#define GROOVE_CTL 64u                /* frames per control tick: envelopes, LFOs, parameter ramps (1.45 ms) */
