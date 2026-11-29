/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "testvoice.h"
#include "../groove.h"
#include "../seq/params.h"
#include "fastmath.h"

enum { TV_PITCH, TV_DECAY, TV_TONE };

static const param_def_t TV_ENGINE[] = {
    {"PITCH", -24, 24, 0, PF_ST, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"DECAY", 0, 127, 60, PF_MS, PC_EXP, 0, 0, 0, 20.0f, 2000.0f},
    {"TONE", 0, 100, 0, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},
};
static const param_def_t TV_DRUM[] = {
    {"TUNE", -24, 24, 0, PF_ST, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"DECAY", 0, 127, 50, PF_MS, PC_EXP, 0, 0, 0, 10.0f, 1500.0f},
    {"TONE", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};

void testvoice_register(void)
{
    uint32_t e;
    for (e = 0; e < ENG_COUNT; e++)
        if (e != ENG_KIT)
            params_register(PG_ENGINE, e, TV_ENGINE, sizeof TV_ENGINE / sizeof TV_ENGINE[0]);
    for (e = 0; e < DRUM_COUNT; e++)
        params_register(PG_DRUM, e, TV_DRUM, sizeof TV_DRUM / sizeof TV_DRUM[0]);
}

/* each model's pitch (Hz) and whether it is noise */
static const struct { float hz; uint8_t noise; } MODEL[DRUM_COUNT] = {
    {55.0f, 0}, {190.0f, 1}, {900.0f, 1}, {6000.0f, 1}, {6000.0f, 1}, {8000.0f, 1}, {90.0f, 0}, {130.0f, 0},
    {180.0f, 0}, {220.0f, 0}, {330.0f, 0}, {560.0f, 0}, {2500.0f, 0}, {1700.0f, 0}, {7000.0f, 1}, {260.0f, 0},
    {3000.0f, 1}, {9000.0f, 1}, {4200.0f, 0}, {1200.0f, 0}, {2000.0f, 1},
};

static float decay_coef(float ms, float sr) { return fm_expf(-6.9077553f / (ms * 0.001f * sr)); }

static void tv_on(void *vv, const engine_note_t *n)
{
    testvoice_t *v = (testvoice_t *)vv;
    float hz, ms;
    if (n->kit) {
        int32_t m = n->get(n->ctx, KP_MODEL);
        m = m < 0 || m >= DRUM_COUNT ? 0 : m;
        hz = MODEL[m].hz * fm_exp2f((float)n->get(n->ctx, PID_DRUM + TV_PITCH) / 12.0f);
        ms = 10.0f * fm_powf(150.0f, (float)n->get(n->ctx, PID_DRUM + TV_DECAY) / 127.0f);
        v->tone = (float)n->get(n->ctx, PID_DRUM + TV_TONE) * 0.01f;
        v->noise = MODEL[m].noise ? 0x1234567u + n->note : 0u;
        if (m == DRUM_OHAT)
            ms *= 4.0f;
    } else {
        hz = 440.0f * fm_exp2f(((float)n->note - 69.0f + (float)n->get(n->ctx, PID_ENGINE + TV_PITCH)) / 12.0f);
        ms = 20.0f * fm_powf(100.0f, (float)n->get(n->ctx, PID_ENGINE + TV_DECAY) / 127.0f);
        v->tone = (float)n->get(n->ctx, PID_ENGINE + TV_TONE) * 0.01f;
        v->noise = 0;
    }
    v->phase = 0.0f;                  /* starts at the zero crossing: no click at the onset */
    v->inc = fm_minf(hz, 18000.0f / (float)(1u << n->rsh)) / n->sr;   /* (the voice's rate: engine.h) */
    v->amp = (n->accent ? 1.0f : 0.8f) * 0.5f;   /* the velocity: the voice chain's (voice/pool.c) */
    v->env = 1.0f;
    v->decay = decay_coef(ms, n->sr);
    v->rel = decay_coef(30.0f, n->sr);
    v->gate = 1;
}

static void tv_off(void *vv)
{
    testvoice_t *v = (testvoice_t *)vv;
    v->gate = 0;
}

static int tv_render(void *vv, float *out, uint32_t n)
{
    testvoice_t *v = (testvoice_t *)vv;
    uint32_t i;
    float ph = v->phase, env = v->env, k = v->gate ? v->decay : fm_minf(v->decay, v->rel);
    float a = v->amp, tone = v->tone;
    if (env < 1e-4f) {
        v->env = 0.0f;
        return 0;
    }
    if (v->noise) {
        uint32_t r = v->noise;
        for (i = 0; i < n; i++) {
            float s;
            r = r * 1664525u + 1013904223u;
            s = (float)(int32_t)r * (1.0f / 2147483648.0f);
            out[i] += (s * (0.4f + 0.6f * tone) + fm_sin_turns(ph) * (1.0f - tone) * 0.5f) * env * a;
            ph += v->inc;
            if (ph >= 1.0f)
                ph -= 1.0f;
            env *= k;
        }
        v->noise = r | 1u;
    } else {
        for (i = 0; i < n; i++) {
            float p2 = ph + ph;
            if (p2 >= 1.0f)
                p2 -= 1.0f;
            out[i] += (fm_sin_turns(ph) * (1.0f - 0.5f * tone) + fm_sin_turns(p2) * 0.5f * tone) * env * a;
            ph += v->inc;
            if (ph >= 1.0f)
                ph -= 1.0f;
            env *= k;
        }
    }
    v->phase = ph;
    v->env = fm_flush(env);
    return v->env > 1e-4f;
}

const engine_ops_t TESTVOICE_OPS = {"TEST", tv_on, tv_off, tv_render};
