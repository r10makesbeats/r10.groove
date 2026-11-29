/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "click.h"
#include "../groove.h"
#include "fastmath.h"

void click_init(click_t *c)
{
    c->phase = c->inc = c->env = 0.0f;
    c->decay = 0.0f;
}

void click_trigger(click_t *c, float hz, float amp, float decay_ms)
{
    c->phase = 0.0f;                  /* starts at the zero crossing: no step at the onset */
    c->inc = hz / GROOVE_SR;
    c->env = amp;
    /* -60 dB over decay_ms: exp(ln(0.001) / frames) */
    c->decay = fm_expf(-6.9077553f / (decay_ms * 0.001f * GROOVE_SR));
}

void click_render(click_t *c, float *out, uint32_t n)
{
    uint32_t i;
    float ph = c->phase, env = c->env;
    if (env < 1e-5f) {
        c->env = 0.0f;
        return;
    }
    for (i = 0; i < n; i++) {
        out[i] += fm_sin_turns(ph) * env;
        ph += c->inc;
        if (ph >= 1.0f)
            ph -= 1.0f;
        env *= c->decay;
    }
    c->phase = ph;
    c->env = fm_flush(env);
}
