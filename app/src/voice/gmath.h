/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* fastmath.h's bigger functions out of line, one copy for the whole program (0.3.4, docs/DESIGN.md § RAM and flash).
 * fastmath's are static inline: right inside a per-sample loop, a copy of the polynomial at every use everywhere
 * else. The build's flash pass (tools/size_pass.py) sends a call here when it runs at most once a block's set-up, a
 * note-on or a control tick: fm_exp2f(x) becomes gm_exp2f(x), the same function, the same bits. Code may call these
 * by hand too, under the same rule: never from a sample loop (a call a sample costs the in-order core its
 * registers), never from RAM code (GRV_RAM may not call the flash), and not with constant arguments (inline, fm_*
 * folds to a number at compile time). */
#pragma once
#include <stdint.h>

float gm_exp2f(float x);
float gm_expf(float x);
float gm_log2f(float x);
float gm_logf(float x);
float gm_powf(float x, float y);
float gm_db2lin(float db);
float gm_tanhf(float x);
float gm_sinf(float x);
float gm_cosf(float x);
float gm_tanf(float x);
float gm_sin_turns(float ph);
float gm_sin_pi(float x);
float gm_wrap_pi(float x);
float gm_sqrtf(float x);
float gm_rsqrtf(float x);
float gm_exp2_nf(int32_t n, float f);
