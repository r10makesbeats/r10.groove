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
    CHECK(sizeof s == 12u && SETTINGS_BYTES_V1 == 8 && s.layout == 0u);
    settings_defaults(&s);
    s.level = 101;
    CHECK(!settings_valid(&s, (int)sizeof s));
    settings_defaults(&s);
    s.magic ^= 1u;
    CHECK(!settings_valid(&s, (int)sizeof s));
    /* CPU MODE: a record from before 0.2.5 (0 in the reserved byte) or 0.2.5's POWER (0) reads LOW LAT, the 0.2.6
     * default; 0.2.5's LOW LAT (1) stays; a deliberate POWER is 2 and sticks */
    {
        static const uint8_t old[8] = {0x31, 0x52, 0x47, 0x32, 2, 80, FMAP_LAYOUT, 0};   /* (0.2.4's and 0.2.5's) */
        uint32_t i;
        uint8_t *b = (uint8_t *)&s;
        for (i = 0; i < 8u; i++)
            b[i] = old[i];
        CHECK(settings_valid(&s, (int)sizeof s) && s.slot == 2u && s.cpu == SETTINGS_CPU_OLD);
        /* CLK OFS (0.2.14): the record grew from 8 bytes to 12. One of the old 8 (what plat_store_load gives of
         * it: 8 bytes, the rest of the struct whatever it held) is taken whole, CLK OFS 0; as a bare 8 bytes it is
         * not a whole record; 9 to 11 bytes are nothing */
        s.clk_ofs = 33;
        s.prg = s.rsv[0] = s.rsv[1] = 0xAA;
        CHECK(!settings_valid(&s, SETTINGS_BYTES_V1));
        CHECK(settings_take(&s, SETTINGS_BYTES_V1) && s.clk_ofs == 0 && !s.prg && !s.rsv[1] && s.slot == 2u);
        /* PRG CHG (0.2.21) in the byte that was reserved: 0 .. 3, an old record's 0 is OFF */
        s.prg = 3;
        CHECK(settings_valid(&s, (int)sizeof s));
        s.prg = 4;
        CHECK(!settings_valid(&s, (int)sizeof s));
        s.prg = 0;
        s.clk_ofs = 33;
        CHECK(!settings_take(&s, 9) && !settings_take(&s, 11) && !settings_take(&s, -1));
    }
    {   /* a new record: the offset round trips, both ends of its range; past them it is no record */
        settings_t t;
        uint32_t i;
        settings_defaults(&s);
        CHECK(s.clk_ofs == 0);
        s.clk_ofs = -SETTINGS_CLK_OFS;
        for (i = 0; i < (uint32_t)sizeof s; i++)
            ((uint8_t *)&t)[i] = ((const uint8_t *)&s)[i];
        CHECK(settings_take(&t, (int)sizeof t) && t.clk_ofs == -SETTINGS_CLK_OFS);
        t.clk_ofs = SETTINGS_CLK_OFS;
        CHECK(settings_take(&t, (int)sizeof t) && t.clk_ofs == SETTINGS_CLK_OFS);
        t.clk_ofs = SETTINGS_CLK_OFS + 1;
        CHECK(!settings_take(&t, (int)sizeof t));
        t.clk_ofs = -SETTINGS_CLK_OFS - 1;
        CHECK(!settings_valid(&t, (int)sizeof t));
        CHECK(SETTINGS_CLK_OFS == CORE_CLK_OFS_MAX);
    }
    settings_defaults(&s);
    CHECK(s.cpu == SETTINGS_CPU_LOWLAT);
    s.cpu = SETTINGS_CPU_POWER;
    CHECK(settings_valid(&s, (int)sizeof s));
    s.cpu = 3;
    CHECK(!settings_valid(&s, (int)sizeof s));
}
