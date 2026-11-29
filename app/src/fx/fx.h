/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The FX catalogue (docs/DESIGN.md § FX). Slice 1 fixes the ids only. Ids are stored in projects: append only. */
#pragma once

typedef enum {                       /* insert slots: 2 per track, 2 free on the master */
    FX_NONE,
    FX_SAT,
    FX_CLIP,
    FX_COMP,
    FX_CHORUS,
    FX_EQ3,
    FX_DJFILTER,
    FX_CRUSH,
    FX_TAPE,
    FX_VINYL,
    FX_DUCK,
    FX_INSERT_COUNT
} fx_insert_t;

#define FX_INSERT_NAMES {"NONE", "SAT", "CLIP", "COMP", "CHORUS", "EQ3", "DJ FILTER", "CRUSH", "TAPE", "VINYL", "DUCK"}

typedef enum { FX_SEND_DELAY, FX_SEND_REVERB, FX_SEND_COUNT } fx_send_t;   /* the two send buses */
