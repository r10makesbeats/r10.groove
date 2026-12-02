/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "govern.h"

void gov_init(gov_t *g)
{
    uint32_t k;
    for (k = 0; k < GOV_N; k++) {
        g->ratio[k] = 1.0f;
        g->fed[k] = 0;
    }
}

void gov_feed(gov_t *g, uint32_t part, float meas_pm, float est_pm, float dt_s)
{
    float t, a, r;
    if (part >= GOV_N || !(est_pm >= (float)GOV_MIN_PM) || !(meas_pm >= 0.0f) || !(dt_s > 0.0f))
        return;                       /* (too little to read, or a reading that is not a number) */
    t = meas_pm / est_pm;
    t = t < GOV_LO ? GOV_LO : t > GOV_HI ? GOV_HI : t;
    a = dt_s / (GOV_TAU_S + dt_s);
    r = g->ratio[part];
    r += (t - r) * a;
    g->ratio[part] = r < GOV_LO ? GOV_LO : r > GOV_HI ? GOV_HI : r;
    g->fed[part]++;
}

uint32_t gov_scale(const gov_t *g, uint32_t part, uint32_t est_pm)
{
    float v = (float)est_pm * g->ratio[part < GOV_N ? part : 0u] + 0.5f;
    return v >= 65535.0f ? 65535u : (uint32_t)v;
}
