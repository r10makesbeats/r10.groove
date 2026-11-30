/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "groove.h"
#include "store/settings.h"
#include "store/flash_map.h"

void test_settings(void)
{
    settings_t s;
    settings_defaults(&s);
    CHECK(settings_valid(&s, (int)sizeof s));
    CHECK(s.slot == 0);
    CHECK(!settings_valid(&s, -1));                    /* nothing saved */
    CHECK(!settings_valid(&s, (int)sizeof s - 1));     /* a short record */
    s.slot = FMAP_PRJ_SLOTS;          /* (a record from before 0.1.6 may name slots 5..8: settings_layout takes it back) */
    CHECK(settings_valid(&s, (int)sizeof s));
    s.slot = SETTINGS_OLD_SLOTS;
    CHECK(!settings_valid(&s, (int)sizeof s));
    CHECK(sizeof s == 8u && s.layout == 0u);
    settings_defaults(&s);
    s.level = 101;
    CHECK(!settings_valid(&s, (int)sizeof s));
    settings_defaults(&s);
    s.magic ^= 1u;
    CHECK(!settings_valid(&s, (int)sizeof s));
}
