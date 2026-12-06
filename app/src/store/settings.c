/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "settings.h"
#include "flash_map.h"

static void no_ud(settings_t *s)
{
    uint32_t i;
    for (i = 0; i < SETTINGS_UD; i++)
        s->ud[i] = 0;
}

void settings_defaults(settings_t *s)
{
    s->magic = SETTINGS_MAGIC;
    s->slot = 0;
    s->level = 80;
    s->layout = 0;
    s->cpu = SETTINGS_CPU_LOWLAT;
    s->clk_ofs = 0;
    s->prg = s->rsv[0] = s->rsv[1] = 0;
    no_ud(s);
}

int settings_valid(const settings_t *s, int len)
{
    return len == (int)sizeof *s && s->magic == SETTINGS_MAGIC && s->slot < SETTINGS_OLD_SLOTS && s->level <= 100u
           && s->cpu <= SETTINGS_CPU_POWER && s->clk_ofs >= -SETTINGS_CLK_OFS && s->clk_ofs <= SETTINGS_CLK_OFS
           && s->prg <= 3u;
}

int settings_take(settings_t *s, int len)
{
    if (len == SETTINGS_BYTES_V1) {  /* from before 0.2.14: the rest as it would have been */
        s->clk_ofs = 0;
        s->prg = s->rsv[0] = s->rsv[1] = 0;
        len = SETTINGS_BYTES_V2;
    }
    if (len == SETTINGS_BYTES_V2) {  /* from before 0.4.1: no player's defaults */
        no_ud(s);
        len = (int)sizeof *s;
    }
    return settings_valid(s, len);
}

int settings_layout(settings_t *s, jstore_t *prj, int *erased)
{
    int n = 0, moved = s->slot >= FMAP_PRJ_SLOTS;
    if (s->layout == FMAP_LAYOUT && !moved) {
        *erased = 0;
        return 0;
    }
    if (s->layout != FMAP_LAYOUT && !jstore_used(prj)) {
        n = jstore_wipe(prj);
        jstore_scan(prj);
    }
    *erased = n;
    if (n < 0)
        return 0;                    /* (not marked: the next start tries again) */
    s->layout = FMAP_LAYOUT;
    if (moved)
        s->slot = 0;
    return n > 0 || moved;           /* (an area already blank needs no write: the next save of the settings marks it) */
}
