/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The battery's charge in % (0.3.8; docs/DESIGN.md § UI, The battery): the maths between the converter's reading
 * and what the header shows. Pure: app.c reads the platform (the battery's divider, whether USB power is in) a few
 * times a second in the main loop and hands the reading and the time here; the screen draws batt_t.shown.
 *
 *   reading (10-bit counts) -> an average of it x 256 (the mean of what came so far, then a time constant of 16 s:
 *   a single reading is 7 mV a count and jumps by a count or two) -> mV by BATT_RAW_FULL -> % by one cell's curve
 *   under a light load -> 5 % steps -> shown, which only falls on the cell (a loud speaker sags the cell by tens
 *   of mV: the number must not come back up when it stops) until the FM-1 starts again or USB power was in.
 *
 * On USB power (as app.c can tell it: on an FM-1, plugged into a computer; a wall charger is not seen) the reading
 * is the charger's, not the cell's: the header shows the USB mark (never "charging": nothing has proven the
 * charger's state on an FM-1), and the % comes back BATT_HOLD_MS after the plug is pulled,
 * from the readings of that minute's last 16 s (a cell just off the charger reads high while it settles). The
 * average goes on meanwhile, apart from the cell's own, so that the log can say what a full cell reads.
 * This module reads nothing and writes nothing of the chip's: no charger or power register is touched anywhere. */
#pragma once
#include <stdint.h>

/* THE SCALE. The converter's counts for a full cell (4.18 V): the one number that turns counts into volts
 * (mV = counts x BATT_FULL_MV / BATT_RAW_FULL; 6.6 mV a count).
 * 630: measured on one FM-1 (2026-12-03: a full cell, the cable in for minutes, the log's "groove batt raw 629
 * avg10 6295"). One unit only: units spread a few % (the converter's reference, the divider's resistors), and 10
 * counts are 10 to 16 points of %. To measure another: the log is read over USB, so with the cable in; the charger
 * done, the cell stands at its full voltage with no load on it, and the average kept meanwhile is that count: the
 * "avg10" of the log's line "groove batt raw R avg10 A mv M", divided by 10, once the cable has been in 20 s or
 * more (docs/REMOTE.md § The battery's reading). */
#define BATT_RAW_FULL 630u
#define BATT_FULL_MV 4180u            /* what a full cell is taken to stand at, its charger done */

#define BATT_STEP_MS 250u             /* the app samples this often (4 a second) */
#define BATT_AVG_N 64u                /* the average's length in samples: 16 s */
#define BATT_BOOT_N 8u                /* samples before the first % (2 s: one reading alone would set the latch) */
#define BATT_HOLD_MS 60000u           /* after USB power: no % until the cell has settled */
#define BATT_LOW 15u                  /* at this % and under the header shows it in the warning colour */
#define BATT_SAY 10u                  /* .. and reaching this one says LOW BATTERY, once */

#define BATT_NONE 0xFFu               /* shown: not read yet (the icon empty, no number) */
#define BATT_USB 0xFEu                /* shown: on USB power (the USB mark, no number) */

typedef struct {
    uint32_t acc;                     /* the average, counts x 256 (0: none yet): the cell's, or on USB power the
                                       * charger's end of it (for the log only) */
    uint32_t cell_at;                 /* (ms) when USB power left */
    uint8_t n;                        /* the samples in the average, to BATT_AVG_N */
    uint8_t shown;                    /* 0 .. 100 in 5s, BATT_NONE, BATT_USB */
    uint8_t hold;                     /* USB power left less than BATT_HOLD_MS ago */
    uint8_t said;                     /* LOW BATTERY was said since the start or the last USB power */
} batt_t;

void batt_init(batt_t *b);
/* one reading: now in ms, raw the converter's counts (0 or less: not read), usb whether USB power is in.
 * Returns 1 when LOW BATTERY is to be said (once each time the shown % first reaches BATT_SAY) */
int batt_sample(batt_t *b, uint32_t now, int32_t raw, int usb);
uint32_t batt_mv(const batt_t *b);    /* the average as the cell's mV (0: none yet) */
uint32_t batt_pct10(uint32_t mv);     /* the curve: mV -> tenths of a %, 0 .. 1000 */
uint32_t batt_step(uint32_t pct10);   /* .. -> the nearest 5 %, 0 .. 100 */
