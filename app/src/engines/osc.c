/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "osc.h"

float OSC_SINE[OSC_SINE_N + 1u];

void osc_init(void)
{
    uint32_t i;
    for (i = 0; i <= OSC_SINE_N; i++)
        OSC_SINE[i] = fm_sin_turns((float)i * (1.0f / (float)OSC_SINE_N));
}

float osc_wide(const param_def_t *d, float v, float klo, float khi)
{
    float span = (float)(d->max - d->min), u;
    if (span <= 0.0f)
        return params_physf(d, v);
    /* (the same steps as params_physf: at the default u is ud to the bit) */
    u = fm_clampf((v - (float)d->min) / span, 0.0f, 1.0f);
    u = osc_wide_u(u, ((float)d->def - (float)d->min) / span, klo, khi);
    if (d->curve == PC_EXP && d->lo > 0.0f && d->hi > 0.0f)
        return d->lo * fm_powf(d->hi / d->lo, u);
    if (d->curve == PC_SQR)
        u *= fm_fabsf(u);
    return d->lo + (d->hi - d->lo) * u;
}
