/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The unit tests' machine: one project, two pattern slots, a core (with its seq), MIDI out captured; and a runner
 * that plays the seq block by block and keeps its events with absolute frame times. */
#pragma once
#include "groove.h"
#include "core/core.h"
#include "ctl/nav.h"

typedef struct { uint32_t t; seq_ev_t e; } fx_ev_t;
#define FX_EVS 4096u

extern project_t F_prj;
extern pattern_t F_pat[2];
extern core_t F_core;
extern uint32_t F_midi[1024], F_nmidi;
extern fx_ev_t F_ev[FX_EVS];
extern uint32_t F_nev;

void fx_reset(void);                  /* a fresh default project, both slots cleared, 120 BPM, playing nothing */
pattern_t *fx_pat(void);              /* the playing slot */
void fx_play(void);                   /* start (the next block's first frame is step 0's) */
/* run the seq alone for frames (blocks of blk), events appended to F_ev (absolute frames since fx_reset) */
void fx_run(uint32_t frames, uint32_t blk);
uint32_t fx_count(uint32_t type, int lane);   /* events of a type (on a lane, -1 any) */
const fx_ev_t *fx_nth(uint32_t type, int lane, uint32_t n);   /* the n-th such event, NULL */
uint32_t fx_now(void);
float fx_spp(void);
void fx_trig(uint32_t lane, uint32_t step, uint32_t vel);

/* older formats from this version's, for the migrations' tests: a packed pattern (PATTERN_VERSION 5 or 6) as version 4's
 * bytes (8 tracks: lanes 8-11 must be empty; the bytes written, 0 not possible), and a project as version 9's blob (its
 * first 8 tracks and 16 patterns; the bytes written; out: sizeof (project_v9_t)) */
uint32_t fx_pattern_v4(const uint8_t *in, uint32_t n, uint8_t *out);
/* a pattern as PATTERN_VERSION 5's bytes (the packer of 0.2.x / 0.3.0; the bytes written, 0 over max). fx_pattern_v4
 * also takes this version's bytes (made version 5's first) */
uint32_t fx_pattern_v5(const pattern_t *p, uint8_t *out, uint32_t max);
uint32_t fx_project_v9(const project_t *p, uint8_t *out);
/* the bank's entries that hold bytes of an older PATTERN_VERSION: none after a load's repack (core_reload), but one
 * that does not unpack or that the bank has no room to pack again */
uint32_t fx_bank_old(const project_t *p);
/* a pattern as PATTERN_VERSION 7's bytes (pack_v7.c: the packer of 0.3.2 to 0.3.5 as it was; a pattern with every
 * RESET OFF: version 6's bytes but for the version byte). The bytes written, 0 over max */
uint32_t fx_pattern_v7(const pattern_t *p, uint8_t *out, uint32_t max);
/* a pattern as PATTERN_VERSION 8's bytes (pack_v8.c: the packer of 0.3.6 and 0.3.7 as it was; it knows no SPEED and
 * no time signature: a pattern's as if every track were 1x in 4/4). The bytes written, 0 over max */
uint32_t fx_pattern_v8(const pattern_t *p, uint8_t *out, uint32_t max);
/* a pattern as PATTERN_VERSION 9's bytes (pack_v9.c: the packer of 0.3.8 as it was; it knows the SPEEDs and the
 * time signature and no mutes: a pattern's as if it had none of its own). The bytes written, 0 over max */
uint32_t fx_pattern_v9(const pattern_t *p, uint8_t *out, uint32_t max);
/* a pattern as PATTERN_VERSION 10's bytes (pack_v10.c: the packer of 0.3.9 to 0.3.13 as it was, a PROJECT_VERSION 17
 * bank's). The bytes written, 0 over max */
uint32_t fx_pattern_v10(const pattern_t *p, uint8_t *out, uint32_t max);
/* a pattern as PATTERN_VERSION 11's bytes (pack_v11.c: the packer of 0.4.0 and 0.4.1, version 10's with its number;
 * a step's fifth and sixth notes are not in it) */
uint32_t fx_pattern_v11(const pattern_t *p, uint8_t *out, uint32_t max);

/* Project versions 11–24 predate the name field immediately before the bank. */
uint32_t fx_unnamed(uint8_t *bytes, const project_t *p, uint8_t version);
