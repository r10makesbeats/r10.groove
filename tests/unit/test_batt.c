/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The battery's % (core/batt.h): the curve's points, the 5 % steps, the first readings, the latch under a cell that
 * sags, USB power (a number there too: it follows the reading, nothing warns), the plug pulled (the cell's own
 * number after 2 s, the latch from there), a reading that never comes, LOW BATTERY's single edge. Every reading is
 * made from volts by the scale (BATT_RAW_FULL), at the middle of a 5 % step: the suite holds for another unit's
 * constant. */
#include "t.h"
#include "core/batt.h"

static int32_t raw_of(uint32_t mv) { return (int32_t)((mv * BATT_RAW_FULL + BATT_FULL_MV / 2u) / BATT_FULL_MV); }

/* n readings (a BATT_STEP_MS apart on the FM-1); returns how many of them asked for LOW BATTERY */
static int feed(batt_t *b, uint32_t mv, int usb, uint32_t n)
{
    int said = 0;
    uint32_t i;
    for (i = 0; i < n; i++)
        said += batt_sample(b, mv ? raw_of(mv) : 0, usb);
    return said;
}

/* a settled average of exactly mv on USB power with `shown` on the screen, and one more reading of the same */
static uint32_t usb_at(uint32_t shown, uint32_t mv)
{
    batt_t b;
    batt_init(&b);
    b.usb = 1;
    b.n = (uint8_t)BATT_AVG_N;
    b.shown = (uint8_t)shown;
    b.acc = (mv * BATT_RAW_FULL * 256u + BATT_FULL_MV / 2u) / BATT_FULL_MV;
    CHECK(batt_sample(&b, (int32_t)((b.acc + 128u) / 256u), 1) == 0);
    return b.shown;
}

void test_batt(void)
{
    static const uint16_t PT[8][2] = {{3400, 0}, {3550, 5}, {3650, 15}, {3720, 30},
                                      {3800, 50}, {3900, 70}, {4000, 85}, {4100, 100}};
    batt_t b;
    uint32_t i, mv, last;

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
    CHECK(BATT_LOW == 15u && BATT_SAY == 10u);
    /* the scale: BATT_RAW_FULL counts are a full cell's 4.18 V; a count is 6 to 7 mV */
    batt_init(&b);
    CHECK(b.shown == BATT_NONE && batt_mv(&b) == 0 && batt_view(&b) == BATT_NONE);
    b.acc = BATT_RAW_FULL * 256u;
    CHECK(batt_mv(&b) == BATT_FULL_MV);
    b.acc = (BATT_RAW_FULL + 1u) * 256u;
    CHECK(batt_mv(&b) - BATT_FULL_MV >= 6u && batt_mv(&b) - BATT_FULL_MV <= 7u);
    /* what the header gets: the number or none, and the plug beside either (a number is never taken for a flag) */
    CHECK(BATT_NONE > 100u && !(BATT_NONE & BATT_PLUG) && !(100u & BATT_PLUG));

    /* not read yet (the platform's 0 or -1, the emulator for ever): no number, never a wrong one */
    batt_init(&b);
    CHECK(feed(&b, 0, 0, 400) == 0 && b.shown == BATT_NONE && batt_view(&b) == BATT_NONE);
    CHECK(batt_sample(&b, -1, 0) == 0 && b.shown == BATT_NONE);
    /* the first %: after BATT_BOOT_N readings, their mean (one reading alone would set the latch) */
    batt_init(&b);
    feed(&b, 4180, 0, BATT_BOOT_N - 1u);
    CHECK(b.shown == BATT_NONE);
    feed(&b, 4180, 0, 1);
    CHECK(b.shown == 100u && batt_view(&b) == 100u && batt_mv(&b) >= 4177u && batt_mv(&b) <= 4183u);
    for (i = 0; i < 8u; i++) {        /* each point of the curve, at rest: its % */
        batt_init(&b);
        feed(&b, PT[i][0], 0, 80);
        CHECK(b.shown == PT[i][1]);
        CHECK_NEAR((int)batt_mv(&b), (int)PT[i][0], 4);
    }
    /* a reading that jumps a count or two either way: the number stands */
    batt_init(&b);
    feed(&b, 3900, 0, 80);
    for (i = 0; i < 400u; i++) {
        static const int8_t JUMP[4] = {1, -2, 2, -1};
        batt_sample(&b, raw_of(3900) + JUMP[i & 3u], 0);
        CHECK(b.shown == 70u);
    }

    /* the latch. A short sag (2 s of a loud speaker, 60 mV) does not move it; a long one does, and when the cell
     * comes back up the number does not: on the cell it only falls */
    batt_init(&b);
    feed(&b, 3910, 0, 120);
    CHECK(b.shown == 70u);
    feed(&b, 3850, 0, 8);
    CHECK(b.shown == 70u);
    feed(&b, 3910, 0, 240);
    CHECK(b.shown == 70u);
    for (last = 70, i = 0; i < 240u; i++) {   /* a minute at 3.80 V: down in steps, never up on the way */
        feed(&b, 3800, 0, 1);
        CHECK(b.shown <= last);
        last = b.shown;
    }
    CHECK(b.shown == 50u);
    feed(&b, 3910, 0, 1200);          /* five minutes back at 3.91 V */
    CHECK(b.shown == 50u && batt_mv(&b) >= 3900u);
    feed(&b, 4180, 0, 1200);
    CHECK(b.shown == 50u);

    /* USB power: the plug at once (before any reading too), and a number there as well: the % of the reading with
     * USB power in, after its own first 2 s (the cell's 50 is not kept: it was another supply's) */
    batt_init(&b);
    CHECK(feed(&b, 0, 1, 1) == 0 && batt_view(&b) == (BATT_PLUG | BATT_NONE));
    batt_init(&b);
    feed(&b, 3800, 0, 80);
    CHECK(batt_view(&b) == 50u);
    feed(&b, 4180, 1, 1);
    CHECK(batt_view(&b) == (BATT_PLUG | BATT_NONE) && b.n == 1u && batt_mv(&b) == BATT_FULL_MV);
    feed(&b, 4180, 1, BATT_BOOT_N - 2u);
    CHECK(batt_view(&b) == (BATT_PLUG | BATT_NONE));
    feed(&b, 4180, 1, 1);
    CHECK(batt_view(&b) == (BATT_PLUG | 100u) && b.acc == BATT_RAW_FULL * 256u);
    /* .. it follows the reading up and down (no latch there: a cell that charges reads higher by the minute) */
    batt_init(&b);
    feed(&b, 3900, 1, 80);
    CHECK(b.shown == 70u);
    for (last = 70, i = 0; i < 480u; i++) {   /* two minutes at 4.10 V: up in steps, never down on the way */
        feed(&b, 4100, 1, 1);
        CHECK(b.shown >= last);
        last = b.shown;
    }
    CHECK(batt_view(&b) == (BATT_PLUG | 100u));
    feed(&b, 3800, 1, 480);
    CHECK(batt_view(&b) == (BATT_PLUG | 50u));
    /* .. a step only once the reading is half a point past the step's edge (70 | 72.5 | 75: 3.9167 V), so a
     * reading that sits on an edge does not flicker between two numbers */
    CHECK(usb_at(70, 3918) == 70u && usb_at(70, 3922) == 75u);
    CHECK(usb_at(75, 3918) == 75u && usb_at(75, 3912) == 70u);
    CHECK(usb_at(BATT_NONE, 3918) == 75u);    /* (the first number: the nearest) */
    /* .. and nothing warns there: no LOW BATTERY however low the reading */
    batt_init(&b);
    CHECK(feed(&b, 3550, 1, 400) == 0 && batt_view(&b) == (BATT_PLUG | 5u) && !b.said);
    CHECK(feed(&b, 3300, 1, 400) == 0 && batt_view(&b) == (BATT_PLUG | 0u) && !b.said);

    /* the plug pulled: the mark gone at once, and the cell's own number after its first 2 s of readings, not the
     * charger's 100 and not after a minute; the latch starts from that value */
    batt_init(&b);
    feed(&b, 4180, 1, 400);
    CHECK(batt_view(&b) == (BATT_PLUG | 100u));
    feed(&b, 3900, 0, 1);
    CHECK(batt_view(&b) == BATT_NONE && b.n == 1u);
    feed(&b, 3900, 0, BATT_BOOT_N - 2u);
    CHECK(batt_view(&b) == BATT_NONE);
    feed(&b, 3900, 0, 1);
    CHECK(batt_view(&b) == 70u);
    CHECK_NEAR((int)batt_mv(&b), 3900, 4);
    feed(&b, 4000, 0, 1200);
    CHECK(batt_view(&b) == 70u);
    /* .. a cell just off its charger reads a little high and settles: 100, then down to where it rests */
    batt_init(&b);
    feed(&b, 4180, 1, 80);
    feed(&b, 4110, 0, BATT_BOOT_N);
    CHECK(batt_view(&b) == 100u);
    feed(&b, 4000, 0, 480);
    CHECK(batt_view(&b) == 85u);
    /* .. and the plug in again: the latch is gone, the number is the reading's */
    feed(&b, 4180, 1, BATT_BOOT_N);
    CHECK(batt_view(&b) == (BATT_PLUG | 100u));

    /* LOW BATTERY: once, when the number first reaches 10 %; not at 15, not again at 5 or 0 */
    batt_init(&b);
    CHECK(feed(&b, 3650, 0, 400) == 0 && b.shown == 15u && !b.said);
    CHECK(feed(&b, 3600, 0, 400) == 1 && b.shown == 10u && b.said);
    CHECK(feed(&b, 3550, 0, 400) == 0 && b.shown == 5u);
    CHECK(feed(&b, 3300, 0, 400) == 0 && b.shown == 0u);
    CHECK(feed(&b, 3650, 0, 400) == 0 && b.shown == 0u);
    /* a start on a low cell says it with the first number; after USB power it may be said again, once */
    batt_init(&b);
    CHECK(feed(&b, 3550, 0, BATT_BOOT_N - 1u) == 0);
    CHECK(feed(&b, 3550, 0, 1) == 1 && b.shown == 5u);
    CHECK(feed(&b, 3550, 0, 400) == 0);
    CHECK(feed(&b, 3600, 1, 80) == 0 && !b.said && batt_view(&b) == (BATT_PLUG | 10u));
    CHECK(feed(&b, 3600, 0, BATT_BOOT_N - 1u) == 0 && b.shown == BATT_NONE);
    CHECK(feed(&b, 3600, 0, 400) == 1 && b.shown == 10u);
}
