/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The battery's % (core/batt.h): the curve's points, the 5 % steps, the first readings, the latch under a cell that
 * sags, USB power and the minute after it, a reading that never comes, LOW BATTERY's single edge. Every reading is
 * made from volts by the scale (BATT_RAW_FULL), at the middle of a 5 % step: the suite holds when the scale is
 * measured and the constant replaced. */
#include "t.h"
#include "core/batt.h"

static int32_t raw_of(uint32_t mv) { return (int32_t)((mv * BATT_RAW_FULL + BATT_FULL_MV / 2u) / BATT_FULL_MV); }

/* n readings a BATT_STEP_MS apart; returns how many of them asked for LOW BATTERY */
static int feed(batt_t *b, uint32_t *now, uint32_t mv, int usb, uint32_t n)
{
    int said = 0;
    uint32_t i;
    for (i = 0; i < n; i++) {
        said += batt_sample(b, *now, mv ? raw_of(mv) : 0, usb);
        *now += BATT_STEP_MS;
    }
    return said;
}

void test_batt(void)
{
    static const uint16_t PT[8][2] = {{3400, 0}, {3550, 5}, {3650, 15}, {3720, 30},
                                      {3800, 50}, {3900, 70}, {4000, 85}, {4100, 100}};
    batt_t b;
    uint32_t now = 1000u, i, mv, last;

    /* the curve: its points, flat past both ends, linear between, never falling */
    for (i = 0; i < 8u; i++)
        CHECK(batt_pct10(PT[i][0]) == PT[i][1] * 10u);
    CHECK(batt_pct10(0) == 0 && batt_pct10(3300) == 0 && batt_pct10(3399) == 0);
    CHECK(batt_pct10(4101) == 1000u && batt_pct10(4180) == 1000u && batt_pct10(6000) == 1000u);
    CHECK(batt_pct10(3850) == 600u && batt_pct10(3600) == 100u && batt_pct10(4050) == 925u);
    for (last = 0, mv = 3300; mv <= 4200u; mv++) {
        CHECK(batt_pct10(mv) >= last && batt_pct10(mv) <= 1000u);
        last = batt_pct10(mv);
    }
    /* the 5 % steps: the nearest, 0 .. 100 */
    CHECK(batt_step(0) == 0 && batt_step(24) == 0 && batt_step(25) == 5u && batt_step(74) == 5u);
    CHECK(batt_step(974) == 95u && batt_step(975) == 100u && batt_step(1000) == 100u);
    for (i = 0; i <= 1000u; i++)
        CHECK(batt_step(i) % 5u == 0 && batt_step(i) <= 100u);
    CHECK(BATT_LOW == 15u && BATT_SAY == 10u && BATT_HOLD_MS == 60000u);
    /* the scale: BATT_RAW_FULL counts are a full cell's 4.18 V; a count is 6 to 7 mV */
    batt_init(&b);
    CHECK(b.shown == BATT_NONE && batt_mv(&b) == 0);
    b.acc = BATT_RAW_FULL * 256u;
    CHECK(batt_mv(&b) == BATT_FULL_MV);
    b.acc = (BATT_RAW_FULL + 1u) * 256u;
    CHECK(batt_mv(&b) - BATT_FULL_MV >= 6u && batt_mv(&b) - BATT_FULL_MV <= 7u);

    /* not read yet (the platform's 0 or -1, the emulator for ever): no number, never a wrong one */
    batt_init(&b);
    CHECK(feed(&b, &now, 0, 0, 400) == 0 && b.shown == BATT_NONE);
    CHECK(batt_sample(&b, now, -1, 0) == 0 && b.shown == BATT_NONE);
    /* the first %: after BATT_BOOT_N readings, their mean (one reading alone would set the latch) */
    batt_init(&b);
    feed(&b, &now, 4180, 0, BATT_BOOT_N - 1u);
    CHECK(b.shown == BATT_NONE);
    feed(&b, &now, 4180, 0, 1);
    CHECK(b.shown == 100u && batt_mv(&b) >= 4177u && batt_mv(&b) <= 4183u);
    for (i = 0; i < 8u; i++) {        /* each point of the curve, at rest: its % */
        batt_init(&b);
        feed(&b, &now, PT[i][0], 0, 80);
        CHECK(b.shown == PT[i][1]);
        CHECK_NEAR((int)batt_mv(&b), (int)PT[i][0], 4);
    }
    /* a reading that jumps a count or two either way: the number stands */
    batt_init(&b);
    feed(&b, &now, 3900, 0, 80);
    for (i = 0; i < 400u; i++) {
        static const int8_t JUMP[4] = {1, -2, 2, -1};
        batt_sample(&b, now, raw_of(3900) + JUMP[i & 3u], 0);
        now += BATT_STEP_MS;
        CHECK(b.shown == 70u);
    }

    /* the latch. A short sag (2 s of a loud speaker, 60 mV) does not move it; a long one does, and when the cell
     * comes back up the number does not: on the cell it only falls */
    batt_init(&b);
    feed(&b, &now, 3910, 0, 120);
    CHECK(b.shown == 70u);
    feed(&b, &now, 3850, 0, 8);
    CHECK(b.shown == 70u);
    feed(&b, &now, 3910, 0, 240);
    CHECK(b.shown == 70u);
    for (last = 70, i = 0; i < 240u; i++) {   /* a minute at 3.80 V: down in steps, never up on the way */
        feed(&b, &now, 3800, 0, 1);
        CHECK(b.shown <= last);
        last = b.shown;
    }
    CHECK(b.shown == 50u);
    feed(&b, &now, 3910, 0, 1200);    /* five minutes back at 3.91 V */
    CHECK(b.shown == 50u && batt_mv(&b) >= 3900u);
    feed(&b, &now, 4180, 0, 1200);
    CHECK(b.shown == 50u);

    /* USB power: the mark at once (before any reading too), whatever the converter says, and no LOW BATTERY */
    batt_init(&b);
    CHECK(feed(&b, &now, 0, 1, 1) == 0 && b.shown == BATT_USB);
    CHECK(feed(&b, &now, 3500, 1, 400) == 0 && b.shown == BATT_USB);
    /* .. the reading is still averaged, for the log (a full FM-1 on its cable is where the scale is measured);
     * none of it is the cell's: it goes when the plug does, as the cell's went when the plug came */
    batt_init(&b);
    feed(&b, &now, 3800, 0, 80);
    feed(&b, &now, 4180, 1, 1);
    CHECK(b.n == 1u && batt_mv(&b) == BATT_FULL_MV);
    feed(&b, &now, 4180, 1, 79);
    CHECK(b.shown == BATT_USB && batt_mv(&b) == BATT_FULL_MV && b.acc == BATT_RAW_FULL * 256u);
    feed(&b, &now, 4180, 0, 1);
    CHECK(b.shown == BATT_NONE && b.n == 0u && batt_mv(&b) == 0);
    /* the plug pulled: no number for a minute (the cell just off the charger reads high: 4.15 V here for the first
     * 44 s, which must not count), then the % of the minute's last 16 s; the latch started over (it showed 50) */
    batt_init(&b);
    feed(&b, &now, 3800, 0, 80);
    CHECK(b.shown == 50u);
    feed(&b, &now, 4180, 1, 40);
    CHECK(b.shown == BATT_USB);
    feed(&b, &now, 4150, 0, 1);       /* (the reading that sees the plug gone: the minute starts here) */
    CHECK(b.shown == BATT_NONE);
    feed(&b, &now, 4150, 0, 175);
    CHECK(b.shown == BATT_NONE);
    feed(&b, &now, 3900, 0, 64);      /* .. to a quarter second before the minute */
    CHECK(b.shown == BATT_NONE);
    feed(&b, &now, 3900, 0, 1);
    CHECK(b.shown == 70u);
    CHECK_NEAR((int)batt_mv(&b), 3900, 4);
    /* USB in again inside the minute: the mark, and a whole new minute after it */
    feed(&b, &now, 4180, 1, 4);
    feed(&b, &now, 3900, 0, 200);
    CHECK(b.shown == BATT_NONE);
    feed(&b, &now, 4180, 1, 4);
    CHECK(b.shown == BATT_USB);
    feed(&b, &now, 3900, 0, 240);
    CHECK(b.shown == BATT_NONE);
    feed(&b, &now, 3900, 0, 1);
    CHECK(b.shown == 70u);
    /* the clock's wrap inside the minute */
    batt_init(&b);
    now = 0xFFFFFFFFu - 20000u;
    feed(&b, &now, 4180, 1, 2);
    feed(&b, &now, 3800, 0, 240);
    CHECK(b.shown == BATT_NONE && now < 60000u);
    feed(&b, &now, 3800, 0, 1);
    CHECK(b.shown == 50u);

    /* LOW BATTERY: once, when the number first reaches 10 %; not at 15, not again at 5 or 0 */
    batt_init(&b);
    now = 5000u;
    CHECK(feed(&b, &now, 3650, 0, 400) == 0 && b.shown == 15u && !b.said);
    CHECK(feed(&b, &now, 3600, 0, 400) == 1 && b.shown == 10u && b.said);
    CHECK(feed(&b, &now, 3550, 0, 400) == 0 && b.shown == 5u);
    CHECK(feed(&b, &now, 3300, 0, 400) == 0 && b.shown == 0u);
    CHECK(feed(&b, &now, 3650, 0, 400) == 0 && b.shown == 0u);
    /* a start on a low cell says it with the first number; after USB power it may be said again, once */
    batt_init(&b);
    CHECK(feed(&b, &now, 3550, 0, BATT_BOOT_N - 1u) == 0);
    CHECK(feed(&b, &now, 3550, 0, 1) == 1 && b.shown == 5u);
    CHECK(feed(&b, &now, 3550, 0, 400) == 0);
    CHECK(feed(&b, &now, 4180, 1, 8) == 0 && !b.said);
    CHECK(feed(&b, &now, 3600, 0, 240) == 0 && b.shown == BATT_NONE);
    CHECK(feed(&b, &now, 3600, 0, 400) == 1 && b.shown == 10u);
}
