/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The voice chain's parameters (docs/DESIGN.md § Parameters, § Per-track voice chain): FILTER, FILTER ENV,
 * AMP ENV and LFO 1-3, one table each, registered by chain_register (core_register_params). Their positions in the
 * group are the CH_* below; the stored ids are PID_<group> + that. Append only (ids are stored in projects). */
#pragma once
#include <stdint.h>
#include "../seq/params.h"

enum { CH_CUTOFF, CH_RESO, CH_TYPE, CH_KEYTRK, CH_ENVAMT, CH_VELAMT, CH_FILTER_N };
enum { CH_ATK, CH_DEC, CH_SUS, CH_REL, CH_ACRV, CH_DCRV, CH_AVEL, CH_FENV_N = CH_AVEL, CH_AENV_N };
enum { CH_SHAPE, CH_RATE, CH_DEPTH, CH_DEST, CH_SYNC, CH_MODE, CH_PHASE, CH_LFO_N };

#define CH_ENV_OCT 7.0f               /* FILTER ENV +-100 %: +-7 octaves of cutoff */
#define CH_VEL_OCT 4.0f               /* FILTER VEL +-100 %: velocity 1 is 4 octaves from velocity 127 */

extern const param_def_t CH_FILTER[CH_FILTER_N];
extern const param_def_t CH_FENV[CH_FENV_N];
extern const param_def_t CH_AENV[CH_AENV_N];
extern const param_def_t CH_LFO[3][CH_LFO_N];   /* one per LFO: the default destinations differ */

void chain_register(void);
