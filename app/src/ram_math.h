/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* fastmath.h's one-line helpers, forced inline, for a unit with RAM code (groove.h GRV_RAM): fastmath.h's own are
 * static inline, which the compiler may keep out of line (in flash: RAM code may not call it; the link refuses the
 * jump). Included after fastmath.h, the same names then mean these: the same expressions, the same results. */
#pragma once
#include "fastmath.h"
#include "groove.h"

GRV_INLINE float grv_fabsf(float x)
{
    fm_bits_t b;
    b.f = x;
    b.u &= 0x7FFFFFFFu;
    return b.f;
}
GRV_INLINE float grv_minf(float a, float b) { return a < b ? a : b; }
GRV_INLINE float grv_maxf(float a, float b) { return a > b ? a : b; }
GRV_INLINE float grv_clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
GRV_INLINE float grv_floorf(float x)
{
    int32_t i = (int32_t)x;
    float f = (float)i;
    return f > x ? f - 1.0f : f;
}
GRV_INLINE float grv_flush(float x) { return grv_fabsf(x) < 1e-20f ? 0.0f : x; }
#define fm_fabsf grv_fabsf
#define fm_minf grv_minf
#define fm_maxf grv_maxf
#define fm_clampf grv_clampf
#define fm_floorf grv_floorf
#define fm_flush grv_flush
