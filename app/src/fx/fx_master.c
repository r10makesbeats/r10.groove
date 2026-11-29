/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The master chain (docs/DESIGN.md § FX): two free insert slots, then a fixed 3-band EQ (shelves at 100 Hz and
 * 8 kHz, a peak between), the glue COMP (RMS, stereo-linked, slow attack, a MIX for parallel glue) and the LIMITER,
 * always last: a brickwall with a 32-frame (0.73 ms) lookahead. The limiter's gain is the sliding minimum over the
 * lookahead (plus one) of the gain each frame needs to sit under CEIL, with a release, then averaged over the
 * lookahead: by the time a peak leaves the delay the gain has ramped down to what it needs, with no step (a box
 * average of gains that are each at most the peak's). A last clamp at CEIL holds against rounding. */
#include "fx.h"
#include "fx_dsp.h"

#define SR GROOVE_SR

const param_def_t FXM_PARAMS[MST_N] = {
    {"LOW", -12, 12, 0, PF_BIP, PC_LIN, 0, 0, 0, -12.0f, 12.0f},
    {"MID", -12, 12, 0, PF_BIP, PC_LIN, 0, 0, 0, -12.0f, 12.0f},
    {"MFREQ", 0, 100, 50, PF_HZ, PC_EXP, 0, 0, 0, 200.0f, 5000.0f},
    {"HIGH", -12, 12, 0, PF_BIP, PC_LIN, 0, 0, 0, -12.0f, 12.0f},
    {"THRESH", -36, 0, -10, PF_BIP, PC_LIN, 0, 0, 0, -36.0f, 0.0f},
    {"RATIO", 1, 10, 2, PF_INT, PC_LIN, 0, 0, 0, 1.0f, 10.0f},
    {"ATTACK", 0, 100, 60, PF_MS, PC_EXP, 0, 0, 0, 1.0f, 50.0f},
    {"RELEAS", 0, 100, 55, PF_MS, PC_EXP, 0, 0, 0, 50.0f, 1500.0f},
    {"MAKEUP", 0, 12, 0, PF_BIP, PC_LIN, 0, 0, 0, 0.0f, 12.0f},
    {"GLUE", 0, 100, 100, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"CEIL", -12, 0, -1, PF_BIP, PC_LIN, 0, 0, 0, -12.0f, 0.0f},
    {"LIM RL", 0, 100, 40, PF_MS, PC_EXP, 0, 0, 0, 10.0f, 500.0f},
};

typedef struct {
    fxk_eq_t eq;
    fxk_comp_t comp;
    float ceil, krel, rl, sum;
} mst_t;
typedef char grv_mst_fits[sizeof(mst_t) <= FXM_STATE_WORDS * 4u ? 1 : -1];
#define MS(m) ((mst_t *)(void *)(m)->st)

static float mpar(const fxm_t *m, uint32_t i) { return params_physf(&FXM_PARAMS[i], m->p[i]); }

static void targets(fxm_t *m)
{
    mst_t *s = MS(m);
    fxk_eq_set(&s->eq, mpar(m, MST_LOW), 100.0f, mpar(m, MST_MID), mpar(m, MST_MFREQ), 0.7f, mpar(m, MST_HIGH),
               8000.0f);
    fxk_comp_set(&s->comp, mpar(m, MST_THRESH), mpar(m, MST_RATIO), mpar(m, MST_ATTACK), mpar(m, MST_RELEASE),
                 mpar(m, MST_MAKEUP), mpar(m, MST_CMIX), COMP_RMS);
    s->ceil = fm_db2lin(mpar(m, MST_CEIL));
    s->krel = fxu_tc(mpar(m, MST_LREL), SR);
}

void fxm_reset(fxm_t *m)
{
    mst_t *s = MS(m);
    uint32_t i;
    for (i = 0; i < FXM_STATE_WORDS; i++)
        m->st[i] = 0u;
    for (i = 0; i < FXM_LOOK; i++) {
        m->lbuf[0][i] = m->lbuf[1][i] = 0.0f;
        m->lbox[i] = 1.0f;
    }
    m->li = m->dqh = m->dqn = m->lt = 0u;
    targets(m);
    fxk_comp_reset(&s->comp);
    s->rl = 1.0f;
    s->sum = (float)FXM_LOOK;
    fxi_reset(&m->ins[0]);
    fxi_reset(&m->ins[1]);
    m->dirty = 0;
}

void fxm_init(fxm_t *m, void *mem0, void *mem1, uint32_t bytes)
{
    uint32_t i;
    fxi_init(&m->ins[0], mem0, bytes);
    fxi_init(&m->ins[1], mem1, bytes);
    for (i = 0; i < MST_N; i++)
        m->p[i] = (float)FXM_PARAMS[i].def;
    fxm_reset(m);
}

void fxm_set(fxm_t *m, uint32_t i, float v)
{
    if (i < MST_N && m->p[i] != v) {
        m->p[i] = v;
        m->dirty = 1;
    }
}

float fxm_gr_db(const fxm_t *m) { return fm_maxf(MS(m)->comp.gs, MS(m)->comp.gs2); }

static void limiter(fxm_t *m, float *l, float *r, uint32_t n)
{
    mst_t *s = MS(m);
    const uint32_t M = 63u;           /* (the queue's mask: 64 entries, at most FXM_LOOK + 1 used) */
    float ceil = s->ceil, inv = 1.0f / (float)FXM_LOOK;
    uint32_t i, k;
    for (i = 0; i < n; i++) {
        float pk = fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])), req = pk > ceil ? ceil / pk : 1.0f, h, g, ol, orr;
        uint32_t t = m->lt++;
        while (m->dqn && m->dqv[(m->dqh + m->dqn - 1u) & M] >= req)   /* the queue keeps rising values */
            m->dqn--;
        m->dqv[(m->dqh + m->dqn) & M] = req;
        m->dqt[(m->dqh + m->dqn) & M] = t;
        m->dqn++;
        while (t - m->dqt[m->dqh] > FXM_LOOK) {   /* older than the lookahead + 1: out */
            m->dqh = (m->dqh + 1u) & M;
            m->dqn--;
        }
        h = m->dqv[m->dqh];
        s->rl = h < s->rl ? h : s->rl + s->krel * (h - s->rl);
        s->sum += s->rl - m->lbox[m->li];
        m->lbox[m->li] = s->rl;
        g = s->sum * inv;
        ol = m->lbuf[0][m->li] * g;
        orr = m->lbuf[1][m->li] * g;
        m->lbuf[0][m->li] = l[i];
        m->lbuf[1][m->li] = r[i];
        m->li = m->li + 1u == FXM_LOOK ? 0u : m->li + 1u;
        l[i] = fm_clampf(ol, -ceil, ceil);
        r[i] = fm_clampf(orr, -ceil, ceil);
    }
    s->sum = 0.0f;                    /* the running sum, exact again once a block (no drift) */
    for (k = 0; k < FXM_LOOK; k++)
        s->sum += m->lbox[k];
}

void fxm_process(fxm_t *m, float *l, float *r, uint32_t n)
{
    mst_t *s = MS(m);
    if (m->dirty) {
        targets(m);
        m->dirty = 0;
    }
    fxi_process(&m->ins[0], l, r, n);
    fxi_process(&m->ins[1], l, r, n);
    fxk_eq_run(&s->eq, l, r, n);
    if (s->comp.mix > 0.0f)
        fxk_comp_run(&s->comp, l, r, n);
    limiter(m, l, r, n);
}

uint32_t fxm_cost_pm(const fxm_t *m)    /* (the bench: fx.h) */
{
    const mst_t *s = MS(m);
    return 22u + (uint32_t)(s->eq.on[0] + s->eq.on[1] + s->eq.on[2]) * 5u + fxi_cost_pm(&m->ins[0], 1) +
           fxi_cost_pm(&m->ins[1], 1);
}
