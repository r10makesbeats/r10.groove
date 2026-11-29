/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "env.h"
#include "../groove.h"
#include "fastmath.h"

static float bend(float x, float k) { return x / (x + k * (1.0f - x) + 1e-30f); }

float env_k(float c) { return fm_exp2f(fm_clampf(c, -100.0f, 100.0f) * 0.05f); }

static float rate(float ms) { return 1.0f / (fm_maxf(ms, 0.1f) * 0.001f * GROOVE_SR); }

void env_set(env_par_t *p, float a, float d, float s, float r, float ac, float dc)
{
    p->ra = rate(a);
    p->rd = rate(d);
    p->rr = rate(r);
    p->s = fm_clampf(s, 0.0f, 1.0f);
    p->ka = env_k(ac);                /* a positive attack curve: a fast (convex) rise */
    p->kd = env_k(dc);
}

void env_start(env_t *e)
{
    e->stage = ENV_ATTACK;
    e->t = 0.0f;
    e->from = e->lvl;
}

void env_release(env_t *e)
{
    if (e->stage == ENV_IDLE || e->stage == ENV_RELEASE)
        return;
    e->stage = ENV_RELEASE;
    e->t = 0.0f;
    e->from = e->lvl;
}

float env_run(env_t *e, const env_par_t *p, float left)
{
    uint32_t guard;
    for (guard = 0; guard < 4u && left > 0.0f; guard++) {
        float r;
        switch (e->stage) {
        case ENV_ATTACK:
            r = p->ra;
            break;
        case ENV_DECAY:
            r = p->rd;
            break;
        case ENV_RELEASE:
            r = p->rr;
            break;
        case ENV_SUSTAIN:
            e->lvl = p->s;            /* follows the knob (the chain ramps it over the tick) */
            return e->lvl;
        default:
            e->lvl = 0.0f;
            return 0.0f;
        }
        e->t += left * r;
        if (e->t < 1.0f) {
            left = 0.0f;
        } else {
            left = (e->t - 1.0f) / r; /* the frames past the stage's end go on into the next */
            e->t = 1.0f;
        }
        switch (e->stage) {
        case ENV_ATTACK:
            e->lvl = e->from + (1.0f - e->from) * (1.0f - bend(1.0f - e->t, p->ka));
            if (e->t >= 1.0f) {
                e->stage = ENV_DECAY;
                e->t = 0.0f;
                e->lvl = 1.0f;
            }
            break;
        case ENV_DECAY:
            e->lvl = p->s + (1.0f - p->s) * bend(1.0f - e->t, p->kd);
            if (e->t >= 1.0f) {
                e->stage = ENV_SUSTAIN;
                e->lvl = p->s;
            }
            break;
        default:                      /* release */
            e->lvl = e->from * bend(1.0f - e->t, p->kd);
            if (e->t >= 1.0f) {
                e->stage = ENV_IDLE;
                e->lvl = 0.0f;
            }
            break;
        }
    }
    return e->lvl;
}
