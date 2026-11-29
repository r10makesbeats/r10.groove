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
#define GROOVE_BPM_MIN 30
#define GROOVE_BPM_MAX 300
#define GROOVE_BPM_DEFAULT 120
