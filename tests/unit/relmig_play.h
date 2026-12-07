/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The release carry-over's listening harness (0.5.0, test_relmig.c): one pattern of a saved project played in a
 * fresh machine with one of the five struck or plucked tracks sounding, its level window by window. The very same
 * code made v19_project.h's levels in the 0.5.0 part 2 tree (19519a3, before the change), so the two are the same
 * measurement of the same file: the old firmware's sound and this one's. Uses only calls both trees have. */
#pragma once
#include <math.h>
#include "fixture.h"
#include "store/projfile.h"

#define RM_TRACKS 5u
static const uint8_t RM_TRK[RM_TRACKS] = {1, 2, 3, 5, 9};   /* BASS, KEYS, PIANO, STRINGS (plucked), MALLETS */
#define RM_WIN 1024u                  /* a window: 23.2 ms */
#define RM_NWIN 88u                   /* 2.04 s: a bar at 120 BPM and a little more */

/* pattern pat of the file (blob, len), only RM_TRK[k] sounding (the others muted), no master: each window's energy,
 * dB (both sides summed) */
static void rm_play(const uint8_t *blob, uint32_t len, uint32_t pat, uint32_t k, float *db)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t i, w, f;
    fx_reset();
    F_core.mix.no_master = 1;
    if (projfile_read(&F_prj, blob, len))
        return;
    core_reload(&F_core);
    core_pick_pattern(&F_core, pat);
    for (i = 0; i < RM_TRACKS; i++)
        if (i != k)
            core_toggle_mute(&F_core, RM_TRK[i]);
    fx_play();
    for (w = 0; w < RM_NWIN; w++) {
        double acc = 0.0;
        for (f = 0; f < RM_WIN; f += GROOVE_BLOCK) {
            core_render(&F_core, l, r, GROOVE_BLOCK);
            for (i = 0; i < GROOVE_BLOCK; i++)
                acc += (double)l[i] * (double)l[i] + (double)r[i] * (double)r[i];
        }
        db[w] = (float)(10.0 * log10(acc + 1e-20));
    }
}
