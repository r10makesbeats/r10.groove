/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "udefs.h"
#include "../engines/engine.h"

/* off, size, min, max, stock default: numbers, not names, so the site's test reads this table as it stands
 * (tests/web/defaults/test_defaults.mjs); the checks below hold them to the firmware's own constants */
const udefs_field_t UDEFS_FIELDS[UDEFS_NFIELDS] = {
    {1, 1, 0, 1, 0},       /* key_vel */
    {2, 1, 1, 127, 127},   /* key_lvl */
    {3, 1, 0, 2, 0},       /* rate */
    {4, 1, 0, 1, 0},       /* grit */
    {5, 2, 30, 300, 120},  /* bpm */
    {7, 1, 50, 75, 50},    /* swing */
    {8, 1, 0, 9, 0},       /* scale */
    {9, 1, 0, 11, 0},      /* root */
    {10, 1, 1, 64, 16},    /* len */
    {11, 1, 1, 16, 4},     /* beats */
    {12, 1, 0, 2, 0},      /* unit */
    {13, 1, 0, 2, 1},      /* count_in */
    {14, 1, 0, 2, 1},      /* click */
    {15, 1, 0, 100, 60},   /* click_lvl */
    {16, 1, 0, 2, 0},      /* mute_at */
    {17, 1, 0, 3, 1},      /* quant */
    {18, 1, 0, 100, 100},  /* quant_str */
    {19, 1, 0, 1, 0},      /* mutes */
    {20, 1, 0, 1, 0},      /* keys */
    {21, 1, 0, 17, 0},     /* engine_1 */
    {22, 1, 0, 17, 1},     /* engine_2 */
    {23, 1, 0, 17, 6},     /* engine_3 */
    {24, 1, 0, 17, 2},     /* engine_4 */
    {25, 1, 0, 17, 3},     /* engine_5 */
    {26, 1, 0, 17, 4},     /* engine_6 */
    {27, 1, 0, 17, 5},     /* engine_7 */
    {28, 1, 0, 17, 7},     /* engine_8 */
    {29, 1, 0, 17, 9},     /* engine_9 */
    {30, 1, 0, 17, 10},    /* engine_10 */
    {31, 1, 0, 17, 15},    /* engine_11 */
    {32, 1, 0, 17, 7},     /* engine_12 */
};
typedef char udefs_c0[UD_ENG == 21 && UD_RSV == 33 && UD_RSV <= UDEFS_BYTES && GROOVE_TRACKS == 12 ? 1 : -1];
typedef char udefs_c1[ENG_COUNT == 18 && SCALE_COUNT == 10 && LR_COUNT == 3 && LG_COUNT == 2 && KV_COUNT == 2 ? 1 : -1];
typedef char udefs_c2[CI_COUNT == 3 && CK_COUNT == 3 && MT_COUNT == 3 && QG_COUNT == 4 && MM_COUNT == 2 && KK_COUNT == 2
                      && SIG_UNITS == 3 && SIG_BEATS_MAX == 16 && GROOVE_MAX_STEPS == 64 ? 1 : -1];
typedef char udefs_c3[GROOVE_BPM_MIN == 30 && GROOVE_BPM_MAX == 300 && GROOVE_BPM_DEFAULT == 120
                      && KEY_LVL_DEFAULT == 127 ? 1 : -1];

static int32_t fget(const uint8_t *r, const udefs_field_t *f)
{
    return f->size == 2u ? (int32_t)(r[f->off] | (uint32_t)r[f->off + 1u] << 8) : (int32_t)r[f->off];
}

static void fput(uint8_t *r, const udefs_field_t *f, int32_t v)
{
    r[f->off] = (uint8_t)(v & 0xFF);
    if (f->size == 2u)
        r[f->off + 1u] = (uint8_t)(v >> 8 & 0xFF);
}

void udefs_stock(uint8_t *r)
{
    uint32_t i;
    for (i = 0; i < UDEFS_BYTES; i++)
        r[i] = 0;
    r[UD_VER] = (uint8_t)UDEFS_VERSION;
    for (i = 0; i < UDEFS_NFIELDS; i++)
        fput(r, &UDEFS_FIELDS[i], UDEFS_FIELDS[i].def);
}

int udefs_fix(uint8_t *r)
{
    uint32_t i, kits = 0;
    int n = 0;
    if (r[UD_VER] != UDEFS_VERSION)
        return -1;
    for (i = 0; i < UDEFS_NFIELDS; i++) {
        const udefs_field_t *f = &UDEFS_FIELDS[i];
        int32_t v = fget(r, f), w = v < f->min ? f->min : v > f->max ? f->max : v;
        if (w != v) {
            fput(r, f, w);
            n++;
        }
    }
    for (i = 0; i < GROOVE_TRACKS; i++) {   /* the kit slots are two (seq/project.h project_set_engine) */
        if (r[UD_ENG + i] == ENG_RETIRED14) {   /* (0.5.2: WAVETABLE's id, retired: VA, as a project's track) */
            r[UD_ENG + i] = ENG_VA;
            n++;
        }
        if (r[UD_ENG + i] != ENG_KIT || kits++ < GROOVE_KIT_SLOTS)
            continue;
        r[UD_ENG + i] = (uint8_t)(project_default_engine(i) != ENG_KIT ? project_default_engine(i) : ENG_VA);
        n++;
    }
    for (i = UD_RSV; i < UDEFS_BYTES; i++)
        if (r[i]) {
            r[i] = 0;
            n++;
        }
    return n;
}

void udefs_project(const uint8_t *r, project_t *p)
{
    p->perf.key_vel = r[UD_KEYVEL];
    p->perf.key_lvl = r[UD_KEYLVL];
    p->perf.mute_tm = r[UD_MUTETM];
    p->perf.keys = r[UD_KEYS];
    p->rec.count_in = r[UD_COUNTIN];
    p->rec.click = r[UD_CLICK];
    p->rec.click_lvl = r[UD_CLICKLVL];
    p->rec.qstr = r[UD_QSTR];
    p->quant = r[UD_QUANT];
    p->mutes = r[UD_MUTES];
}

void udefs_set(const uint8_t *r, project_t *p)
{
    uint32_t t, pass;
    p->bpm = (uint16_t)(r[UD_BPM] | (uint32_t)r[UD_BPM_HI] << 8);
    p->swing = r[UD_SWING];
    p->scale = r[UD_SCALE];
    p->root = r[UD_ROOT];
    p->lofi.rate = r[UD_RATE];
    p->lofi.grit = r[UD_GRIT];
    for (pass = 0; pass < 2u; pass++)   /* (the tracks that stop being a KIT first: a slot free for the one that is) */
        for (t = 0; t < GROOVE_TRACKS; t++) {
            uint32_t e = r[UD_ENG + t];
            if ((e == ENG_KIT) == (pass != 0u) && e != p->trk[t].engine)
                project_set_engine(p, t, e);
        }
}

void udefs_pattern(const uint8_t *r, pattern_t *p, int sig)
{
    uint32_t t;
    if (sig)                          /* (first: a change of bar scales the lengths) */
        pattern_set_sig(p, r[UD_BEATS], r[UD_UNIT]);
    for (t = 0; t < GROOVE_TRACKS; t++)
        p->trk[t].len = r[UD_LEN];
}
