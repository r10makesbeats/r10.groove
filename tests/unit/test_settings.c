/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "groove.h"
#include "store/settings.h"

void test_settings(void)
{
    settings_t s;
    settings_defaults(&s);
    CHECK(settings_valid(&s, (int)sizeof s));
    CHECK(s.bpm == GROOVE_BPM_DEFAULT);
    CHECK(!settings_valid(&s, -1));                    /* nothing saved */
    CHECK(!settings_valid(&s, (int)sizeof s - 1));     /* a short record */
    s.bpm = GROOVE_BPM_MAX + 1;
    CHECK(!settings_valid(&s, (int)sizeof s));
    settings_defaults(&s);
    s.level = 101;
    CHECK(!settings_valid(&s, (int)sizeof s));
    settings_defaults(&s);
    s.magic ^= 1u;
    CHECK(!settings_valid(&s, (int)sizeof s));
}
