/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* r10.groove: constants shared by every module (pure C99, float only, no platform calls).
 * The hardware budgets behind these numbers are in docs/DESIGN.md and CLAUDE.md. */
#pragma once
#include <stdint.h>

/* The render's hottest loops run from RAM on the FM-1 (docs/DESIGN.md § CPU budget, "RAM code"): fm1-base's
 * PLAT_RAM_CODE section (.app_ram, 32 KB shared with the platform's), out of the flash cache's misses. Such a function
 * may call only RAM code (the build checks it: fm1-base tools/ramcode.py), so it calls nothing but GRV_INLINE helpers
 * and plain arithmetic (no struct copies: memcpy; no 64-bit divides); flash code calls it through GRV_FAR (a direct
 * call does not reach RAM). On the host both are plain. GRV_INLINE: a helper the compiler must not keep out of line
 * (a loop's per-sample call costs the in-order core its registers; RAM code may not call it at all). */
#if defined(__PI32V2__) || defined(__pi32v2__)
#define GRV_RAM __attribute__((section(".app_ram"), noinline))
static inline __attribute__((always_inline)) void *grv_far_ptr(void *fn)
{
    void *volatile held = fn;         /* read back from memory: the compiler no longer knows the target */
    return held;
}
#define GRV_FAR(fn) ((__typeof__(&(fn)))grv_far_ptr((void *)&(fn)))
#else
#define GRV_RAM
#define GRV_FAR(fn) (&(fn))
#endif
#define GRV_INLINE static inline __attribute__((always_inline))

#define GROOVE_SR 44117.647f          /* the FM-1's real output rate (fm1-base's I2S clock), Hz */
#define GROOVE_BLOCK 256u             /* frames per render block (app.h APP_BLOCK): 5.8 ms */
#define GROOVE_TRACKS 12u             /* tracks per project (8 before 2026-12-01) */
#define GROOVE_MAX_STEPS 64u          /* steps per track, at most */
/* a track index kept in range (a stored or event byte; was "& 7u" with 8 tracks) */
#define GROOVE_TRK(t) ((uint32_t)(t) < GROOVE_TRACKS ? (uint32_t)(t) : 0u)
#define GROOVE_PAGE_STEPS 16u         /* steps per page (the 16 white keys) */
#define GROOVE_PAGES (GROOVE_MAX_STEPS / GROOVE_PAGE_STEPS)
#define GROOVE_BPM_MIN 30
#define GROOVE_BPM_MAX 300
#define GROOVE_BPM_DEFAULT 120
#define GROOVE_PATTERNS 64u           /* patterns per project: banks A-D of 16 (16 before 2026-12-01) */
#define GROOVE_PAT_BANK 16u           /* patterns a bank letter (A1-A16 .. D1-D16) */
#define GROOVE_KIT_SOUNDS 11u         /* sounds per KIT track: one per black key */
#define GROOVE_KIT_SLOTS 2u           /* KIT tracks per project, at most (docs/DESIGN.md § Kit track: RAM); a 22-sound
                                       * kit takes both */
#define GROOVE_KIT_MAX (GROOVE_KIT_SLOTS * GROOVE_KIT_SOUNDS)   /* a KIT track's sounds at most (SIZE 22) */
#define GROOVE_CHORD 6u               /* notes per step, at most (4 until 0.4.2: PATTERN_VERSION 12) */
/* lanes: one per track (its melodic steps), then GROOVE_KIT_SOUNDS per kit slot. A lane is one row of steps (34: a
 * p-lock keeps 6 bits of lane, seq/pattern.h) */
#define GROOVE_LANES (GROOVE_TRACKS + GROOVE_KIT_SLOTS * GROOVE_KIT_SOUNDS)
#define GROOVE_LOCKS 384u             /* p-locks per pattern (the sparse pool) */
#define GROOVE_BANK_BYTES 40000u      /* the packed patterns of the project (seq/project.h); 24,576 up to 0.3.4
                                       * (project version 13: store/projfile.h PROJFILE_V13_BANK) */
#define GROOVE_UNDO_BYTES 8192u       /* one packed pattern for undo, one for the clipboard */
#define GROOVE_NOTE_NONE 0xFFu        /* an unused chord note */
#define GROOVE_VOICES 24u             /* the shared voice pool (voice/pool.h) */
#define GROOVE_BASS_LINES 2u          /* BASS strings in the pool (engines/bass.h: ~8.4 KB each); its voice cap */
#define GROOVE_STRINGS_SLOTS 4u       /* STRINGS voices (engines/strings.h: ~4.4 KB a slot, 16-bit lines); its cap.
                                       * Still 4 at 0.4.2, when the other chord engines went to 6: two more slots
                                       * are 8,872 B, more than the SRAM left above the 8 KB kept spare (docs/DESIGN.md
                                       * § RAM and flash); a chord's fifth and sixth notes take its oldest voices */
#define GROOVE_CHOIR_SLOTS 6u         /* CHOIR voices (engines/choir.h: a section a slot); its cap */
#define GROOVE_BRASS_SLOTS 6u         /* BRASS voices (engines/brass.h: 256 B a slot); its cap */
#define GROOVE_PIANO_SLOTS 6u         /* PIANO voices (engines/piano.h: 200 B a slot, its twelve modes); its cap */
#define GROOVE_CTL 64u                /* frames per control tick: envelopes, LFOs, parameter ramps (1.45 ms) */
/* fm1-base's render-ahead (app/fm1.toml audio_ahead; docs/DESIGN.md § Render): the block rendered last time goes
 * out first, so one render may run up to a block late without a dropout. The governor's lines follow it (core/mix.h
 * MIX_CORE_PM, MIX_CHORD_PM). The device's build says which it is (fm1-base passes FM1B_AUDIO_AHEAD when the line is
 * there); the host's tools and tests take what app/fm1.toml ships with (tools/test.sh checks the two agree) */
#ifndef GROOVE_AHEAD
#if defined(FM1B_AUDIO_AHEAD)
#define GROOVE_AHEAD FM1B_AUDIO_AHEAD
#elif defined(FM1B_BUILD) && !defined(PLAT_HOST) && !defined(__EMSCRIPTEN__)
#define GROOVE_AHEAD 0                /* (a device build without the line) */
#else
#define GROOVE_AHEAD 1
#endif
#endif
