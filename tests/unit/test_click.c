/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "groove.h"
#include "voice/click.h"

void test_click(void)
{
    static float buf[4410];
    click_t c;
    uint32_t i;
    float peak = 0.0f, tail = 0.0f;

    click_init(&c);
    click_render(&c, buf, 4410);                       /* idle: adds nothing */
    for (i = 0; i < 4410; i++)
        CHECK(buf[i] == 0.0f);

    click_trigger(&c, 1000.0f, 0.5f, 40.0f);
    CHECK(c.env == 0.5f);
    click_render(&c, buf, 4410);                       /* 100 ms */
    for (i = 0; i < 4410; i++) {
        float a = buf[i] < 0.0f ? -buf[i] : buf[i];
        if (a > peak)
            peak = a;
        if (i >= 4000 && a > tail)
            tail = a;
    }
    CHECK(buf[0] == 0.0f);                             /* starts at the zero crossing: no click at the onset */
    CHECK(peak > 0.4f && peak <= 0.5f);
    CHECK(tail < 0.0005f);                             /* -60 dB by 40 ms, long gone at 90 ms */
    CHECK(c.env < 1e-4f);
}
