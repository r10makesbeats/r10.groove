/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The battery's charge in %: see batt.h. Integer maths only (the largest product, 1023 x 256 x 4180, fits 32 bits). */
#include "core/batt.h"

/* One Li-ion cell under a light load, linear between the points. Under about 3.3 V the converter's own reference
 * sags with the cell and the reading stops falling: 3.40 V and under is 0 */
#define BATT_PTS 8u
static const uint16_t BATT_MV[BATT_PTS] = {3400, 3550, 3650, 3720, 3800, 3900, 4000, 4100};
static const uint8_t BATT_PC[BATT_PTS] = {0, 5, 15, 30, 50, 70, 85, 100};

void batt_init(batt_t *b)
{
    b->acc = 0;
    b->cell_at = 0;
    b->n = 0;
    b->shown = BATT_NONE;
    b->hold = 0;
    b->said = 0;
}

uint32_t batt_mv(const batt_t *b)
{
    return (b->acc * BATT_FULL_MV + BATT_RAW_FULL * 128u) / (BATT_RAW_FULL * 256u);
}

uint32_t batt_pct10(uint32_t mv)
{
    uint32_t i;
    if (mv <= BATT_MV[0])
        return 0;
    if (mv >= BATT_MV[BATT_PTS - 1u])
        return 1000u;
    for (i = 1; mv > BATT_MV[i]; i++)
        ;
    return BATT_PC[i - 1u] * 10u + (mv - BATT_MV[i - 1u]) * (uint32_t)(BATT_PC[i] - BATT_PC[i - 1u]) * 10u
                                       / (uint32_t)(BATT_MV[i] - BATT_MV[i - 1u]);
}

uint32_t batt_step(uint32_t pct10) { return (pct10 + 25u) / 50u * 5u; }

/* the mean of the first BATT_AVG_N readings, then each one a BATT_AVG_N-th of the way to it */
static void batt_avg(batt_t *b, int32_t raw)
{
    if (raw > 0) {
        int32_t x = (raw > 1023 ? 1023 : raw) * 256;
        if (b->n < BATT_AVG_N)
            b->n++;
        b->acc = (uint32_t)((int32_t)b->acc + (x - (int32_t)b->acc) / (int32_t)b->n);
    }
}

int batt_sample(batt_t *b, uint32_t now, int32_t raw, int usb)
{
    uint32_t step;
    if ((usb != 0) != (b->shown == BATT_USB)) {   /* USB power came or went: the average so far was the other one's */
        b->acc = 0;
        b->n = 0;
    }
    if (usb) {                        /* the reading is the charger's end of the cell: averaged for the log (the
                                       * scale is measured there, batt.h), never shown; the latch starts over */
        b->shown = BATT_USB;
        b->hold = 0;
        b->said = 0;
        batt_avg(b, raw);
        return 0;
    }
    if (b->shown == BATT_USB) {       /* the plug was pulled: the cell settles for a minute before it is believed */
        b->shown = BATT_NONE;
        b->hold = 1;
        b->cell_at = now;
    }
    /* (its first three quarters are not averaged at all: the % is the mean of the minute's last 16 s) */
    if (b->hold && now - b->cell_at < BATT_HOLD_MS - BATT_AVG_N * BATT_STEP_MS)
        return 0;
    batt_avg(b, raw);
    if (b->n < BATT_BOOT_N || (b->hold && now - b->cell_at < BATT_HOLD_MS))
        return 0;
    b->hold = 0;
    step = batt_step(batt_pct10(batt_mv(b)));
    if (b->shown == BATT_NONE || step < b->shown)   /* on the cell it only falls */
        b->shown = (uint8_t)step;
    if (b->shown <= BATT_SAY && !b->said) {
        b->said = 1;
        return 1;
    }
    return 0;
}
