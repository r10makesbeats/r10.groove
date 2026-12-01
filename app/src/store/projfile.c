/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include <stddef.h>
#include "projfile.h"
#include "jstore.h"
#include "flash_map.h"
#include "../fx/fx.h"

/* A field added to project_t, track_t or ksound_t without a version bump fails here: bump PROJECT_VERSION and
 * PROJECT_BYTES (seq/project.h) and the offsets pinned in tests/unit/test_store.c */
typedef char grv_prj_bump_version[sizeof(project_t) == PROJECT_BYTES ? 1 : -1];
/* the save writes the struct up to the bank's used bytes: the bank must stay last */
typedef char grv_prj_bank_last[offsetof(project_t, bank) + GROOVE_BANK_BYTES == sizeof(project_t) ? 1 : -1];
/* the biggest project fits a slot's region (store/flash_map.h): grow FMAP_PRJ_REGION when it no longer does */
typedef char grv_prj_fits[sizeof(project_t) + JSTORE_HEAD <= FMAP_PRJ_REGION ? 1 : -1];

/* the fields after fx sit together just before bank_len, in the order they came: version 7 (and 6) lacks the
 * punch-ins' values, version 5 project_live_t too,
 * version 4 project_perf_t too, version 3 project_lofi_t too, version 2 project_rec_t too. An older blob is the same
 * bytes up to the first field it lacks (its _AT), the rest that many bytes (its _GAP) earlier */
#define V7_AT ((uint32_t)offsetof(project_t, pin))
#define V5_AT ((uint32_t)offsetof(project_t, live))
#define V4_AT ((uint32_t)offsetof(project_t, perf))
#define V3_AT ((uint32_t)offsetof(project_t, lofi))
#define V2_AT ((uint32_t)offsetof(project_t, rec))
#define V_GAP(at) ((uint32_t)offsetof(project_t, bank_len) - (at))
typedef char grv_prj_v7_gap[offsetof(project_t, bank_len) - offsetof(project_t, pin)
                                    == PRJ_PINS * PRJ_PIN_VALS ? 1 : -1];
typedef char grv_prj_v5_gap[offsetof(project_t, pin) - offsetof(project_t, live)
                                    == sizeof(project_live_t) * GROOVE_TRACKS ? 1 : -1];
typedef char grv_prj_v4_gap[offsetof(project_t, live) - offsetof(project_t, perf) == sizeof(project_perf_t) ? 1 : -1];
typedef char grv_prj_v3_gap[offsetof(project_t, perf) - offsetof(project_t, lofi) == sizeof(project_lofi_t) ? 1 : -1];
typedef char grv_prj_v2_gap[offsetof(project_t, lofi) - offsetof(project_t, rec) == sizeof(project_rec_t) ? 1 : -1];

uint32_t projfile_len(const project_t *p) { return PROJFILE_HEAD_BYTES + project_bank_used(p); }

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

/* where an older version's blob first lacks a field (this version's: sizeof, no gap); 0 another version */
static uint32_t at_of(uint32_t v)
{
    return v == PROJECT_VERSION || v == 8u ? (uint32_t)offsetof(project_t, bank_len) : v == 7u || v == 6u ? V7_AT
           : v == 5u ? V5_AT : v == 4u ? V4_AT
           : v == 3u ? V3_AT : v == 2u ? V2_AT : 0u;
}

/* how many bytes short of this version's layout the blob is (0 this version's), -2 another version or size */
static int gap_of(const uint8_t *b)
{
    uint32_t v = rd16(b + offsetof(project_t, version)), sz = rd16(b + offsetof(project_t, size)), at = at_of(v);
    if (!at || sz != ((sizeof(project_t) - V_GAP(at)) & 0xFFFFu))
        return -2;
    return (int)V_GAP(at);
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
    uint32_t i, gap, at, ver;
    int r = projfile_check(b, len);
    if (r)
        return r;
    ver = rd16(b + offsetof(project_t, version));
    gap = (uint32_t)gap_of(b);
    at = (uint32_t)offsetof(project_t, bank_len) - gap;
    for (i = 0; i < len && i < at; i++)
        d[i] = b[i];
    for (; i < len; i++)              /* (an older version: everything after the missing fields' place moves up) */
        d[i + gap] = b[i];
    for (i += gap; i < (uint32_t)sizeof *p; i++)
        d[i] = 0;
    for (i = 0; gap && i < gap; i++)  /* the missing fields: zero, then their defaults below */
        d[at + i] = 0;
    if (at == V2_AT) {                /* a version 2 project: the grid it had (1: to the step, 0: OFF) at 100 % */
        uint8_t q = p->quant ? QG_16 : QG_OFF;
        project_rec_defaults(p);
        p->quant = q;
    }
    if (at <= V3_AT) {                /* version 2 or 3: the lo-fi globals at 44 kHz, CLEAN (project_lofi_t's 0s);
                                       * every track's RATE and GRIT were spare ids (0: GLOBAL) */
        p->lofi.rate = LR_44;
        p->lofi.grit = LG_CLEAN;
    }
    if (at <= V4_AT)                  /* version 2 to 4: no kit sound muted, MUTE TIMING NOW, KEY VEL ON at 127 */
        project_perf_defaults(p);
    if (at <= V5_AT)                  /* version 2 to 5: every track's CHORD OFF and ARP OFF */
        project_live_defaults(p);
    if (gap)                          /* version 2 to 7: every punch-in's values at their defaults */
        project_pin_defaults(p);
    if (ver == 8u)                    /* version 8: the punch-ins whose knobs changed at their defaults (its
                                       * patterns' step-FX entries migrate as they unpack); KEYS was spare: PIANO */
        for (i = 0; i < FXP_COUNT; i++)
            if (FXP_V4_IDS >> i & 1u)
                fxp_defaults(i, p->pin[i]);
    if (ver < 7u)                     /* version 2 to 6: BEND RANGE 2 (its byte was spare: 0); every track's PITCH
                                       * and FINE were spare ids (0: in tune) */
        p->bend = PROJECT_BEND_DEFAULT;
    if (ver != PROJECT_VERSION) {
        p->version = PROJECT_VERSION;
        p->size = (uint16_t)(sizeof *p & 0xFFFFu);
    }
    if (!project_valid(p))
        return -3;
    project_clamp(p);
    return 0;
}
