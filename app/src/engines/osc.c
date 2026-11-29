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
