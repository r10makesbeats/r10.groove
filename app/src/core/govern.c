/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "govern.h"

void gov_init(gov_t *g)
{
    g->ratio[0] = g->ratio[1] = 1.0f;
    g->fed[0] = g->fed[1] = 0;
}

void gov_feed(gov_t *g, uint32_t core, float meas_pm, float est_pm, float dt_s)
{
    float t, a, r;
    core &= 1u;
    if (!(est_pm >= (float)GOV_MIN_PM) || !(meas_pm >= 0.0f) || !(dt_s > 0.0f))
        return;                       /* (too little to read, or a reading that is not a number) */
    t = meas_pm / est_pm;
    t = t < GOV_LO ? GOV_LO : t > GOV_HI ? GOV_HI : t;
    a = dt_s / (GOV_TAU_S + dt_s);
    r = g->ratio[core];
    r += (t - r) * a;
    g->ratio[core] = r < GOV_LO ? GOV_LO : r > GOV_HI ? GOV_HI : r;
    g->fed[core]++;
}

uint32_t gov_scale(const gov_t *g, uint32_t core, uint32_t est_pm)
{
    float v = (float)est_pm * g->ratio[core & 1u] + 0.5f;
    return v >= 65535.0f ? 65535u : (uint32_t)v;
}
