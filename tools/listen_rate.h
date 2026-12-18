/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Optional project ceiling for the three listening suites. The output file
 * remains at the DAC rate, as on the FM-1. */
#pragma once
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "fixture.h"

static void listen_reset(void)
{
    const char *rate = getenv("GROOVE_RATE");
    fx_reset();
    if (!rate || !strcmp(rate, "44"))
        F_prj.lofi.rate = LR_44;
    else if (!strcmp(rate, "22"))
        F_prj.lofi.rate = LR_22;
    else if (!strcmp(rate, "11"))
        F_prj.lofi.rate = LR_11;
    else {
        fprintf(stderr, "GROOVE_RATE must be 44, 22 or 11\n");
        exit(2);
    }
}
