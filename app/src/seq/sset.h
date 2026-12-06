/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* A pattern's sound set (0.4.0, docs/DESIGN.md § The pattern's sounds): every pattern has its own engines, kits,
 * track values, FX, master, punch-in values, lo-fi rates, live chords and arps, tempo, swing and key. The set is
 * the bytes of project_t that hold them (sset_is): project_t keeps its layout, and those fields are the working copy
 * of the playing pattern's set, which the render reads as it always did.
 *
 * A head is project_t's first SSET_HEAD bytes (all before bank_len): room for one set outside a project (the core's
 * staging buffer, the default set). The project_* calls that touch no bank work on a head.
 *
 * Packed, a set is what differs from the default set (project_set_defaults): a byte SSET_BASE, then runs: a skip
 * from the end of the run before (a byte below 128, else two: 0x80 | high 7 bits, low 8), a count 1..255, the bytes;
 * positions are offsets in project_t, and a run lies wholly in the set's bytes. The default set packs to nothing. The
 * packer is exact (one set, one string of bytes), so two packed sets are the same set when their bytes are.
 *
 * A bank entry (PATTERN_VERSION 11) is the pattern's pack (none: no steps) and then its sounds, read from the end:
 *   a last byte 0..63    the sounds of that pattern (which holds them written out: never another reference)
 *   a last byte 0x40     the default set
 *   a last byte 0x80     written out: before it its length (16 bits, low first), before that its bytes
 * An entry of no bytes is an empty pattern with the default set. An entry that starts 'G' 'P' and a version up to
 * 10 is a pattern from before 0.4.0, with no sounds of its own (SSK_NONE: it plays with the sounds at hand, as it
 * did; core.c gives it the project's set when it loads). Pure: no platform calls. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "project.h"

#define SSET_HEAD ((uint32_t)offsetof(project_t, bank_len))
#define SSET_BASE 1u                  /* the default set the runs are against: its bytes are part of the format
                                       * (tests/unit/test_sset.c pins them). A firmware that changes a default the
                                       * set holds takes the next number and reads this one against the old bytes */
#define SSET_DEFAULT_CHECK 0x429C40B3u         /* (the default set's bytes summed: tests/unit/test_sset.c) */
#define SSET_REF_MAX 63u
#define SSET_T_DEFAULT 0x40u
#define SSET_T_LIT 0x80u
#define PATTERN_LEGACY 10u            /* the last PATTERN_VERSION with no sounds behind the pattern */

int sset_is(uint32_t off);            /* 1: project_t's byte off is the set's */
void sset_copy(project_t *dst, const project_t *src);
void sset_swap(project_t *a, project_t *b);   /* (the render's, at a hand-over: words, no call out) */
int sset_equal(const project_t *a, const project_t *b);
/* w against the default set d: the bytes (0: w is d), -1 over max. sset_same: 1 when w packs to exactly in[0..len) */
int sset_size(const project_t *w, const project_t *d);
int sset_pack(const project_t *w, const project_t *d, uint8_t *out, uint32_t max);
int sset_same(const project_t *w, const project_t *d, const uint8_t *in, uint32_t len);
/* in[0..len) onto d's set, into w: 0; -1 refused (w is d's set). fix: bytes that came from a file: the set's ranges
 * checked (project_set_valid) and every value clamped into its parameter's (project_clamp). Never reads past len,
 * never writes outside w's set */
int sset_unpack(project_t *w, const project_t *d, const uint8_t *in, uint32_t len, int fix);

/* a bank entry's parts */
enum { SSK_NONE, SSK_DEFAULT, SSK_REF, SSK_LIT, SSK_BAD };
typedef struct {
    uint32_t plen;                    /* the pattern's pack: the entry's first plen bytes */
    uint32_t slen;                    /* SSK_LIT: the set's bytes, at the entry's byte plen */
    uint8_t kind, ref;                /* SSK_*; SSK_REF: the pattern whose sounds these are */
} sentry_t;
void sentry_parse(const uint8_t *b, uint32_t len, sentry_t *e);
/* entry idx of the bank, its length and its parts (lengths that run past the bank: an entry of no bytes) */
const uint8_t *sset_bank_entry(const project_t *p, uint32_t idx, uint32_t *len, sentry_t *e);
/* pattern idx's pack in the bank (its entry without the sounds behind it): its bytes, *plen of them */
const uint8_t *sset_bank_pattern(const project_t *p, uint32_t idx, uint32_t *plen);
