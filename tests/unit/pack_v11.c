/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The pattern packer of PATTERN_VERSION 11 as firmware 0.4.0 and 0.4.1 had it: the tests' source of version 11
 * bytes (a PROJECT_VERSION 18 bank's patterns, each with its sounds behind it), which every later reader must still
 * unpack to the same pattern (fixture.h fx_pattern_v11). Version 11 changed nothing in a pattern's own bytes ("the
 * pattern's bytes as 10's": seq/pattern.h; what it added sits behind them in the bank, seq/sset.h), and the packer in
 * seq/pattern.c at 0.4.1 is pack_v10.c's line for line but for the number it writes (compared when this file was
 * made, 0.4.2). So this is that frozen packer with 11 in the version byte, not a second copy of its 700 lines.
 * Never bring it up to date: it is here to stay as it was. */
#include "fixture.h"
#include "seq/pattern.h"

uint32_t fx_pattern_v11(const pattern_t *p, uint8_t *out, uint32_t max)
{
    uint32_t n = fx_pattern_v10(p, out, max);
    if (n >= 3u)
        out[2] = 11u;
    return n;
}
