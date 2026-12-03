/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The shared out-of-line copies of fastmath.h's bigger functions (gmath.h). Each is the inline function and nothing
 * else, so a caller gets the bits it got inline. tools/size_pass.py names this unit: it is never given to the maths
 * pass (gm_exp2f would call itself) and never built for size (note-ons and control ticks run it). A function here
 * that nothing calls is dropped by the link. */
#include "gmath.h"
#include "fastmath.h"

float gm_exp2f(float x) { return fm_exp2f(x); }
float gm_expf(float x) { return fm_expf(x); }
float gm_log2f(float x) { return fm_log2f(x); }
float gm_logf(float x) { return fm_logf(x); }
float gm_powf(float x, float y) { return fm_powf(x, y); }
float gm_db2lin(float db) { return fm_db2lin(db); }
float gm_tanhf(float x) { return fm_tanhf(x); }
float gm_sinf(float x) { return fm_sinf(x); }
float gm_cosf(float x) { return fm_cosf(x); }
float gm_tanf(float x) { return fm_tanf(x); }
float gm_sin_turns(float ph) { return fm_sin_turns(ph); }
float gm_sin_pi(float x) { return fm_sin_pi(x); }
float gm_wrap_pi(float x) { return fm_wrap_pi(x); }
float gm_sqrtf(float x) { return fm_sqrtf(x); }
float gm_rsqrtf(float x) { return fm_rsqrtf(x); }
float gm_exp2_nf(int32_t n, float f) { return fm_exp2_nf(n, f); }
