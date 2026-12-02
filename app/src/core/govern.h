/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The governor's correction (docs/DESIGN.md § CPU budget, "The device's own numbers"): the voice and FX cost tables
 * come from a host bench and read about half of what the chip takes (the first 0.1.3 reading: core 1 measured 56-61 %
 * against an estimate of 26-30 %). So the main loop keeps, per core, a slow ratio of the measured load to the
 * estimate while playing, and the render scales its estimate by it before it sheds or splits: the governor acts on
 * the chip's reality even before the tables are recalibrated.
 *
 *   gov_feed      one measurement (a quarter second's averages, per mille of a core): the ratio moves a step of
 *                 dt / (GOV_TAU_S + dt) towards measured / estimate, that target held to GOV_LO .. GOV_HI. Not fed
 *                 (held as it is) below GOV_MIN_PM of estimate, where the platform's fixed costs swamp the ratio
 *   gov_scale     an estimate scaled by a core's ratio (the render)
 *
 * Three ratios since 0.2.9 (docs/DESIGN.md § Render, "The split"): what decides an underrun with two cores is the
 * longer of the two parallel legs plus the first core's serial work after the join, so each of the three is corrected
 * on its own measurement: GOV_C1 the first core's parallel part (begin to its wait: timed by the render's clock; on
 * one core, or with no clock, its whole block as before), GOV_C2 the second core's job, GOV_SER the first core's
 * serial part (the faders, and in LOW LAT the sends and the master; the platform's own work in it).
 *
 * Pure arithmetic: the host tests feed it measurements (it has no real timing). Main loop writes, render reads one
 * float per ratio (single writer). */
#pragma once
#include <stdint.h>

#define GOV_LO 0.7f                   /* the ratio's bounds: a wrong reading never makes the governor reckless (low) */
#define GOV_HI 3.0f                   /* .. or silence a pattern that plays (high) */
#define GOV_TAU_S 4.0f                /* its time constant: seconds of playing to move most of the way */
#define GOV_MIN_PM 60u                /* an estimate under 6 % of a core: not fed */

enum { GOV_C1, GOV_C2, GOV_SER, GOV_N };

typedef struct {
    volatile float ratio[GOV_N];      /* measured / estimate, per part, smoothed and bounded (1: none yet) */
    uint32_t fed[GOV_N];              /* measurements taken (telemetry, tests) */
} gov_t;

void gov_init(gov_t *g);
void gov_feed(gov_t *g, uint32_t part, float meas_pm, float est_pm, float dt_s);
uint32_t gov_scale(const gov_t *g, uint32_t part, uint32_t est_pm);
