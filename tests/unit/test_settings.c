/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "groove.h"
#include "store/settings.h"
#include "store/flash_map.h"
#include "core/core.h"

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
    /* CPU MODE (0.2.5) in the old reserved byte: a record from before (0 there) loads as POWER; LOW LAT keeps */
    {
        static const uint8_t old[8] = {0x31, 0x52, 0x47, 0x32, 2, 80, FMAP_LAYOUT, 0};   /* (0.2.4's bytes) */
        uint32_t i;
        uint8_t *b = (uint8_t *)&s;
        for (i = 0; i < 8u; i++)
            b[i] = old[i];
        CHECK(settings_valid(&s, (int)sizeof s) && s.slot == 2u && s.cpu == CORE_CPU_POWER);
    }
    settings_defaults(&s);
    CHECK(s.cpu == CORE_CPU_POWER);
    s.cpu = CORE_CPU_LOWLAT;
    CHECK(settings_valid(&s, (int)sizeof s));
    s.cpu = 2;
    CHECK(!settings_valid(&s, (int)sizeof s));
}
