/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include <stddef.h>
#include "projfile.h"
#include "jstore.h"
#include "flash_map.h"

/* A field added to project_t, track_t or ksound_t without a version bump fails here: bump PROJECT_VERSION and
 * PROJECT_BYTES (seq/project.h) and the offsets pinned in tests/unit/test_store.c */
typedef char grv_prj_bump_version[sizeof(project_t) == PROJECT_BYTES ? 1 : -1];
/* the save writes the struct up to the bank's used bytes: the bank must stay last */
typedef char grv_prj_bank_last[offsetof(project_t, bank) + GROOVE_BANK_BYTES == sizeof(project_t) ? 1 : -1];
/* the biggest project fits a slot's region (store/flash_map.h): grow FMAP_PRJ_REGION when it no longer does */
typedef char grv_prj_fits[sizeof(project_t) + JSTORE_HEAD <= FMAP_PRJ_REGION ? 1 : -1];

/* version 3 is version 4 without project_lofi_t, version 2 without project_rec_t too: the same bytes up to the
 * gap, the rest that many bytes earlier (rec then lofi sit together just before bank_len) */
#define V3_AT ((uint32_t)offsetof(project_t, lofi))
#define V3_GAP ((uint32_t)sizeof(project_lofi_t))
#define V2_AT ((uint32_t)offsetof(project_t, rec))
#define V2_GAP ((uint32_t)(sizeof(project_rec_t) + sizeof(project_lofi_t)))
typedef char grv_prj_v3_gap[offsetof(project_t, bank_len) - offsetof(project_t, lofi) == sizeof(project_lofi_t) ? 1
                                                                                                            : -1];
typedef char grv_prj_v2_gap[offsetof(project_t, lofi) - offsetof(project_t, rec) == sizeof(project_rec_t) ? 1 : -1];

uint32_t projfile_len(const project_t *p) { return PROJFILE_HEAD_BYTES + project_bank_used(p); }

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

/* how many bytes short of this version's layout the blob is (0, V3_GAP for version 3, V2_GAP for 2), -2 another
 * version */
static int gap_of(const uint8_t *b)
{
    uint32_t v = rd16(b + offsetof(project_t, version)), sz = rd16(b + offsetof(project_t, size));
    if (v == PROJECT_VERSION && sz == (sizeof(project_t) & 0xFFFFu))
        return 0;
    if (v == 3u && sz == ((sizeof(project_t) - V3_GAP) & 0xFFFFu))
        return (int)V3_GAP;
    if (v == 2u && sz == ((sizeof(project_t) - V2_GAP) & 0xFFFFu))
        return (int)V2_GAP;
    return -2;
}

int projfile_check(const uint8_t *b, uint32_t len)
{
    uint32_t i, used = 0, head;
    const uint8_t *bl;
    int gap;
    if (!b || len < 8u || (b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24) != PROJECT_MAGIC)
        return -1;
    gap = gap_of(b);
    if (gap < 0)
        return -2;
    head = PROJFILE_HEAD_BYTES - (uint32_t)gap;
    if (len < head || len > PROJFILE_MAX - (uint32_t)gap)
        return -1;
    bl = b + offsetof(project_t, bank_len) - (uint32_t)gap;
    for (i = 0; i < GROOVE_PATTERNS; i++)
        used += rd16(bl + 2u * i);
    return used <= GROOVE_BANK_BYTES && len == head + used ? 0 : -1;
}

int projfile_read(project_t *p, const uint8_t *b, uint32_t len)
{
    uint8_t *d = (uint8_t *)p;
    uint32_t i, gap, at;
    int r = projfile_check(b, len);
    if (r)
        return r;
    gap = (uint32_t)gap_of(b);
    at = gap == V2_GAP ? V2_AT : V3_AT;
    for (i = 0; i < len && i < at; i++)
        d[i] = b[i];
    for (; i < len; i++)              /* (an older version: everything after the missing fields' place moves up) */
        d[i + gap] = b[i];
    for (i += gap; i < (uint32_t)sizeof *p; i++)
        d[i] = 0;
    for (i = 0; gap && i < gap; i++)  /* the missing fields: zero, then their defaults below */
        d[at + i] = 0;
    if (gap == V2_GAP) {              /* a version 2 project: the grid it had (1: to the step, 0: OFF) at 100 % */
        uint8_t q = p->quant ? QG_16 : QG_OFF;
        project_rec_defaults(p);
        p->quant = q;
    }
    if (gap) {                        /* version 2 or 3: the lo-fi globals at 44 kHz, CLEAN (project_lofi_t's 0s);
                                       * every track's RATE and GRIT were spare ids (0: GLOBAL) */
        p->lofi.rate = LR_44;
        p->lofi.grit = LG_CLEAN;
        p->version = PROJECT_VERSION;
        p->size = (uint16_t)(sizeof *p & 0xFFFFu);
    }
    if (!project_valid(p))
        return -3;
    project_clamp(p);
    return 0;
}
