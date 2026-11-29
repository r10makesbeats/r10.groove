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

uint32_t projfile_len(const project_t *p) { return PROJFILE_HEAD_BYTES + project_bank_used(p); }

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

int projfile_check(const uint8_t *b, uint32_t len)
{
    uint32_t i, used = 0;
    const uint8_t *bl;
    if (!b || len < 8u || (b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24) != PROJECT_MAGIC)
        return -1;
    if (rd16(b + offsetof(project_t, version)) != PROJECT_VERSION
        || rd16(b + offsetof(project_t, size)) != (sizeof(project_t) & 0xFFFFu))
        return -2;
    if (len < PROJFILE_HEAD_BYTES || len > PROJFILE_MAX)
        return -1;
    bl = b + offsetof(project_t, bank_len);
    for (i = 0; i < GROOVE_PATTERNS; i++)
        used += rd16(bl + 2u * i);
    return used <= GROOVE_BANK_BYTES && len == PROJFILE_HEAD_BYTES + used ? 0 : -1;
}

int projfile_read(project_t *p, const uint8_t *b, uint32_t len)
{
    uint8_t *d = (uint8_t *)p;
    uint32_t i;
    int r = projfile_check(b, len);
    if (r)
        return r;
    for (i = 0; i < len; i++)
        d[i] = b[i];
    for (; i < (uint32_t)sizeof *p; i++)
        d[i] = 0;
    if (!project_valid(p))
        return -3;
    project_clamp(p);
    return 0;
}
