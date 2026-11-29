/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "settings.h"
#include "../groove.h"

void settings_defaults(settings_t *s)
{
    s->magic = SETTINGS_MAGIC;
    s->bpm = GROOVE_BPM_DEFAULT;
    s->level = 80;
    s->rsv[0] = 0;
}

int settings_valid(const settings_t *s, int len)
{
    return len == (int)sizeof *s && s->magic == SETTINGS_MAGIC && s->bpm >= GROOVE_BPM_MIN
        && s->bpm <= GROOVE_BPM_MAX && s->level <= 100u;
}
