/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "settings.h"
#include "flash_map.h"

void settings_defaults(settings_t *s)
{
    s->magic = SETTINGS_MAGIC;
    s->slot = 0;
    s->level = 80;
    s->rsv[0] = s->rsv[1] = 0;
}

int settings_valid(const settings_t *s, int len)
{
    return len == (int)sizeof *s && s->magic == SETTINGS_MAGIC && s->slot < FMAP_PRJ_SLOTS && s->level <= 100u;
}
