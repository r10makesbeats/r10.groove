/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The load-test projects (docs/FIRST-PLAY.md § Export and backup, "Load-test projects"): eight projects built through
 * the firmware's own model calls (project_defaults, core_set_engine, core_set_insert, core_step_toggle,
 * core_lock_set, core_sfx_put, core_pick_pattern / core_commit), so their bytes are what a save on the FM-1 writes.
 * tools/mkload.c writes them as .r10g backups; tests/unit/test_loadtests.c loads them back. Host only, but kept
 * float-free and warning-clean so the unit build (-Werror -Wdouble-promotion) takes it as it is. */
#pragma once
#include <stdint.h>
#include "core/core.h"

enum { LT_CPU_MAX, LT_DENSE_BEAT, LT_64_PATTERNS, LT_SEQ_TORTURE, LT_LOFI, LT_TRAP, LT_SOUL, LT_STRESS, LT_COUNT };
extern const char *const LT_NAMES[LT_COUNT];   /* "CPU MAX", "DENSE BEAT", "64 PATTERNS", "SEQ TORTURE", "LOFI" ... */
extern const char *const LT_FILES[LT_COUNT];   /* file names without .r10g: "cpu-max" ... */

/* project `which` into c's project from scratch (project_defaults, core_reload), every pattern committed, the
 * mutes stored, pattern 1 (A1) playing: what SAVE would write next. 0 ok; -1 a model call refused (a parameter
 * name that no longer exists, a full lock pool, MEMORY FULL): the reason on stderr */
int lt_build(core_t *c, uint32_t which);
