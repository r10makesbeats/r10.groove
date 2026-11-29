/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "lfo.h"
#include "fastmath.h"

const char *const LFO_SHAPE_NAMES[LFO_SHAPES] = {"SINE", "TRI", "SAW", "SQUARE", "S&H", "SMOOTH"};
const char *const LFO_MODE_NAMES[LFO_MODES] = {"FREE", "RETRIG", "1 SHOT"};
const char *const LFO_SYNC_NAMES[LFO_SYNCS] = {"FREE", "8 BAR", "4 BAR", "2 BAR", "1 BAR", "1/2", "1/4.", "1/4",
                                               "1/4T", "1/8.", "1/8", "1/8T", "1/16", "1/32", "1/64"};
const float LFO_SYNC_STEPS[LFO_SYNCS] = {0.0f, 128.0f, 64.0f, 32.0f, 16.0f, 8.0f, 6.0f, 4.0f, 8.0f / 3.0f, 3.0f,
                                         2.0f, 4.0f / 3.0f, 1.0f, 0.5f, 0.25f};

static float rnd(lfo_t *l)
{
    l->rng ^= l->rng << 13;
    l->rng ^= l->rng >> 17;
    l->rng ^= l->rng << 5;
    return (float)(int32_t)l->rng * (1.0f / 2147483648.0f);
}

void lfo_init(lfo_t *l, uint32_t seed)
{
    l->ph = 0.0f;
    l->rng = seed | 1u;
    l->r0 = rnd(l);
    l->r1 = rnd(l);
    l->out = 0.0f;
    l->done = 0;
}

void lfo_restart(lfo_t *l, float phase)
{
    l->ph = fm_clampf(phase, 0.0f, 0.999f);
    l->done = 0;
}

float lfo_shape(uint32_t shape, float ph, float r0, float r1)
{
    switch (shape) {
    case LFO_TRI:                     /* starts at 0 going up, like the sine */
        return ph < 0.25f ? 4.0f * ph : ph < 0.75f ? 2.0f - 4.0f * ph : 4.0f * ph - 4.0f;
    case LFO_SAW:
        return 2.0f * ph - 1.0f;
    case LFO_SQUARE:
        return ph < 0.5f ? 1.0f : -1.0f;
    case LFO_SH:
        return r1;
    case LFO_SMOOTH: {
        float s = ph * ph * (3.0f - 2.0f * ph);
        return r0 + (r1 - r0) * s;
    }
    default:
        return fm_sin_turns(ph);
    }
}

float lfo_run(lfo_t *l, uint32_t shape, uint32_t mode, float inc)
{
    if (l->done)
        return l->out;
    l->out = lfo_shape(shape, l->ph, l->r0, l->r1);
    l->ph += inc;
    if (l->ph >= 1.0f) {
        if (mode == LFO_ONESHOT) {   /* one cycle: hold where it ended */
            l->done = 1;
            l->out = lfo_shape(shape, shape == LFO_SQUARE ? 0.999f : 1.0f, l->r0, l->r1);
            return l->out;
        }
        l->ph -= fm_floorf(l->ph);
        l->r0 = l->r1;
        l->r1 = rnd(l);
    }
    return l->out;
}
