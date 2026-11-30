/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The master chain (docs/DESIGN.md § FX): two free insert slots, then a fixed 3-band EQ (shelves at 100 Hz and
 * 8 kHz, a peak between), the glue COMP (RMS, stereo-linked, slow attack, a MIX for parallel glue) and the LIMITER,
 * always last: a brickwall with a 32-frame (0.73 ms) lookahead. The limiter's gain is the sliding minimum over the
 * lookahead (plus one) of the gain each frame needs to sit under CEIL, with a release, then averaged over the
 * lookahead: by the time a peak leaves the delay the gain has ramped down to what it needs, with no step (a box
 * average of gains that are each at most the peak's). A last clamp at CEIL holds against rounding. */
#include "fx.h"
#include "../voice/cost_tables.h"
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
    m->rest = 0u;
    m->ran = 1u;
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

/* RAM code (groove.h GRV_RAM): every frame of every block goes through it. The queue, the window and the delay in
 * locals (the stores to l and r alias the struct's fields: the in-order core reloaded them every frame) */
GRV_RAM static void limiter(fxm_t *m, mst_t *s, float *l, float *r, uint32_t n)
{
    const uint32_t M = 63u;           /* (the queue's mask: 64 entries, at most FXM_LOOK + 1 used) */
    float ceil = s->ceil, inv = 1.0f / (float)FXM_LOOK, rl = s->rl, sum = s->sum, krel = s->krel;
    float *dqv = m->dqv, *lbox = m->lbox, *b0 = m->lbuf[0], *b1 = m->lbuf[1];
    uint32_t *dqt = m->dqt, dqh = m->dqh, dqn = m->dqn, lt = m->lt, li = m->li, i, k;
    for (i = 0; i < n; i++) {
        float al = l[i] < 0.0f ? -l[i] : l[i], ar = r[i] < 0.0f ? -r[i] : r[i];
        float pk = al > ar ? al : ar, req = pk > ceil ? ceil / pk : 1.0f, h, g, ol, orr;
        uint32_t t = lt++;
        while (dqn && dqv[(dqh + dqn - 1u) & M] >= req)   /* the queue keeps rising values */
            dqn--;
        dqv[(dqh + dqn) & M] = req;
        dqt[(dqh + dqn) & M] = t;
        dqn++;
        while (t - dqt[dqh] > FXM_LOOK) {   /* older than the lookahead + 1: out */
            dqh = (dqh + 1u) & M;
            dqn--;
        }
        h = dqv[dqh];
        rl = h < rl ? h : rl + krel * (h - rl);
        sum += rl - lbox[li];
        lbox[li] = rl;
        g = sum * inv;
        ol = b0[li] * g;
        orr = b1[li] * g;
        b0[li] = l[i];
        b1[li] = r[i];
        li = li + 1u == FXM_LOOK ? 0u : li + 1u;
        l[i] = ol < -ceil ? -ceil : ol > ceil ? ceil : ol;
        r[i] = orr < -ceil ? -ceil : orr > ceil ? ceil : orr;
    }
    sum = 0.0f;                       /* the running sum, exact again once a block (no drift) */
    for (k = 0; k < FXM_LOOK; k++)
        sum += lbox[k];
    s->rl = rl, s->sum = sum;
    m->dqh = dqh, m->dqn = dqn, m->lt = lt, m->li = li;
}

/* 1: every frame of l and r is 0 */
GRV_RAM static uint32_t fxm_silent(const float *l, const float *r, uint32_t n)
{
    uint32_t i, any = 0;
    for (i = 0; i < n; i++)
        any |= (l[i] != 0.0f) | (r[i] != 0.0f);
    return !any;
}

/* the chain's state a silent block could move (the limiter's queue and window positions aside: at rest every entry
 * in them is the same, so where they stand cannot be heard) */
typedef struct { float comp[4], z[12], rl, sum; } mst_snap_t;
static __attribute__((noinline)) void snap(const fxm_t *m, mst_snap_t *q)
{
    const mst_t *s = MS(m);
    uint32_t b, c;
    q->comp[0] = s->comp.gs, q->comp[1] = s->comp.gs2, q->comp[2] = s->comp.ms, q->comp[3] = s->comp.g;
    for (b = 0; b < 3u; b++)
        for (c = 0; c < 2u; c++)
            q->z[4u * b + 2u * c] = s->eq.z[b][c][0], q->z[4u * b + 2u * c + 1u] = s->eq.z[b][c][1];
    q->rl = s->rl, q->sum = s->sum;
}
static __attribute__((noinline)) int snap_same(const mst_snap_t *a, const mst_snap_t *b)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        if (a->comp[i] != b->comp[i])
            return 0;
    for (i = 0; i < 12u; i++)
        if (a->z[i] != b->z[i])
            return 0;
    return a->rl == b->rl && a->sum == b->sum;
}

/* the limiter's delay silent and its window all 1 */
static __attribute__((noinline)) int at_rest(const fxm_t *m)
{
    uint32_t i;
    for (i = 0; i < FXM_LOOK; i++)
        if (m->lbuf[0][i] != 0.0f || m->lbuf[1][i] != 0.0f || m->lbox[i] != 1.0f)
            return 0;
    return 1;
}

void fxm_process(fxm_t *m, float *l, float *r, uint32_t n)
{
    mst_t *s = MS(m);
    mst_snap_t before, after;
    uint32_t quiet;
    if (m->dirty) {
        targets(m);
        m->dirty = 0;
        m->rest = 0;
    }
    /* at rest (docs/DESIGN.md § CPU budget): a silent block through a chain whose last silent block changed
     * nothing gives silence and changes nothing again, so it is skipped (the empty machine's biggest fixed cost) */
    quiet = m->ins[0].type == FX_NONE && m->ins[1].type == FX_NONE && GRV_FAR(fxm_silent)(l, r, n);
    m->ran = 1;
    if (quiet && m->rest) {
        m->ran = 0;
        return;
    }
    if (quiet)
        snap(m, &before);
    fxi_process(&m->ins[0], l, r, n);
    fxi_process(&m->ins[1], l, r, n);
    fxk_eq_run(&s->eq, l, r, n);
    if (s->comp.mix > 0.0f)
        fxk_comp_run(&s->comp, l, r, n);
    GRV_FAR(limiter)(m, s, l, r, n);
    m->rest = 0;
    if (quiet && s->rl == 1.0f && GRV_FAR(fxm_silent)(l, r, n)) {
        snap(m, &after);
        m->rest = (uint32_t)(snap_same(&before, &after) && at_rest(m));
    }
}

uint32_t fxm_cost_pm(const fxm_t *m)    /* (the bench: fx.h) */
{
    const mst_t *s = MS(m);
    if (!m->ran)                      /* (skipped at rest) */
        return 0u;
    return CT_FXM_BASE_PM + (uint32_t)(s->eq.on[0] + s->eq.on[1] + s->eq.on[2]) * CT_FXM_BAND_PM + fxi_cost_pm(&m->ins[0], 1) +
           fxi_cost_pm(&m->ins[1], 1);
}
