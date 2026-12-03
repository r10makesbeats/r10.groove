/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The TEXTURE engine (texture.h). Per sample: white noise through two one-poles (the bed's hiss: the TONE corner
 * less a low corner) and a third (the rumble), events (a click, a drop, a crackle) struck at random into one damped
 * rotating phasor retuned per event, the hum's and the whistle's unit phasors where the bed has them. Per call (at
 * most a control tick): the live values ease to the hook's targets, MOTION's two slow random walks move on, the bed's
 * clusters (RADIO's bursts, FIRE's crackles) start and decay, the corners and the levels are worked out (each
 * noise's level normalised by its bandwidth, so the bed sits the same at every rate and colour). */
#include "texture.h"
#include "osc.h"
#include "dsp_kit.h"

static const char *const MODELS[TX_MODELS] = {"VINYL", "TAPE", "RAIN", "ROOM", "RADIO", "FIRE"};

const param_def_t TEXTURE_PARAMS[TX_NPARAMS] = {
    {"MODEL", 0, TX_MODELS - 1, TX_VINYL, PF_ENUM, PC_LIN, 0, 0, MODELS, 0.0f, 0.0f},
    {"DENSTY", 0, 100, 40, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},     /* events: clicks, drops, crackles */
    {"TONE", 0, 100, 50, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},       /* dark .. bright */
    {"LEVEL", 0, 100, 70, PF_PCT, PC_LIN, 7, 0, 0, 0.0f, 1.0f},
    {"MOTION", 0, 100, 30, PF_PCT, PC_LIN, 1, 0, 0, 0.0f, 1.0f},      /* how much it changes on its own */
    {"MIX", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* its events against its noise */
};

/* a bed: the hiss (level, corner Hz, the low corner it loses), the rumble's level, the events (rate per second at
 * DENSITY 0 and 1, level, pitch range Hz, ring ms; pops: one in pop_n at pop Hz ringing pop_ms), the hum's level, the
 * whistle's, whether events come in clusters, MOTION's speed (Hz) */
typedef struct {
    float hiss, hz, low, rum, r0, r1, ev, flo, fhi, ems, pop_hz, pop_ms, hum, whis, mhz;
    uint8_t pop_n, cluster, rsv[2];
} tx_model_t;

static const tx_model_t MODEL[TX_MODELS] = {
    {0.030f, 6000.0f, 200.0f, 0.10f, 2.0f, 360.0f, 0.55f, 2500.0f, 7000.0f, 0.35f, 900.0f, 3.0f, 0.0f, 0.0f, 0.15f,
     6, 0, {0, 0}},   /* vinyl */
    {0.055f, 9000.0f, 120.0f, 0.02f, 0.0f, 3.0f, 0.12f, 1500.0f, 4000.0f, 0.6f, 0.0f, 0.0f, 0.012f, 0.0f, 0.9f,
     0, 0, {0, 0}},   /* tape */
    {0.040f, 2500.0f, 150.0f, 0.05f, 150.0f, 3200.0f, 0.14f, 1500.0f, 6000.0f, 4.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.12f,
     0, 0, {0, 0}},   /* rain */
    {0.035f, 900.0f, 40.0f, 0.05f, 0.0f, 0.0f, 0.0f, 1000.0f, 1000.0f, 1.0f, 0.0f, 0.0f, 0.004f, 0.0f, 0.08f,
     0, 0, {0, 0}},   /* room */
    {0.050f, 3200.0f, 350.0f, 0.0f, 6.0f, 220.0f, 0.38f, 1000.0f, 3000.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.020f, 0.3f,
     0, 1, {0, 0}},   /* radio */
    {0.050f, 450.0f, 60.0f, 0.07f, 4.0f, 160.0f, 0.60f, 1200.0f, 4500.0f, 1.5f, 400.0f, 12.0f, 0.0f, 0.0f, 0.4f,
     8, 1, {0, 0}},   /* fire */
};

typedef struct {
    uint32_t rng;
    float lpt, lpl, rum;              /* the hiss's two one-poles, the rumble's */
    float re, im, kr, ki;             /* the event resonator (a damped phasor), its rotation */
    float hc, hs, wc, ws, wf;         /* the hum's and the whistle's unit phasors, the whistle's pitch (Hz) */
    float m1, m1t, m2, m2t, cl;       /* MOTION's walks (level / density, colour) and their targets; a cluster */
    float den, tden, tone, ttone, lvl, tlvl, mot, tmot, mix, tmix;   /* live values, targets */
    float pf;                         /* the note's colour factor */
    uint8_t live, gate, model, rsh;
} texture_t;

typedef char grv_texture_fits[sizeof(texture_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

void texture_register(void) { params_register(PG_ENGINE, ENG_TEXTURE, TEXTURE_PARAMS, TX_NPARAMS); }

static float fpar(const engine_note_t *n, uint32_t id)
{
    float r = n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
    return params_physf(&TEXTURE_PARAMS[id], r);
}

static void targets(texture_t *v, const engine_note_t *n)
{
    /* DENSTY and TONE widened (osc.h): the defaults as ever; DENSTY x2.6 the events at 100 %, TONE +-4 octaves */
    v->tden = osc_wide_u(fm_clampf(fpar(n, TX_DENSITY), 0.0f, 1.0f), 0.4f, 0.0f, 1.5f);
    v->ttone = osc_wide_u(fm_clampf(fpar(n, TX_TONE), 0.0f, 1.0f), 0.5f, 1.0f, 1.0f);
    v->tlvl = fm_clampf(fpar(n, TX_LEVEL), 0.0f, 1.0f);
    v->tmot = fm_clampf(fpar(n, TX_MOTION), 0.0f, 1.0f);
    v->tmix = fm_clampf(fpar(n, TX_MIX), 0.0f, 1.0f);
}

/* the note's colour: +-1 octave over +-2 octaves from C4, the track's tuning moving it as a note would */
static float tx_pf(const engine_note_t *n)
{
    return fm_clampf(fm_exp2f(((float)n->note + n->pitch - 60.0f) * (1.0f / 24.0f)), 0.5f, 2.0f);
}

static void tx_on(void *vv, const engine_note_t *n)
{
    texture_t *v = (texture_t *)vv;
    int keep = v->live;               /* (a voice the pool hands back running: the bed goes on) */
    v->model = (uint8_t)params_clamp(&TEXTURE_PARAMS[TX_MODEL], n->get(n->ctx, PID_ENGINE + TX_MODEL));
    v->rsh = (uint8_t)n->rsh;
    v->pf = tx_pf(n);
    v->gate = 1;
    targets(v, n);
    if (keep)
        return;
    v->rng = 0xA5F1523Du ^ ((uint32_t)n->note * 2654435761u);
    v->lpt = v->lpl = v->rum = 0.0f;
    v->re = v->im = 0.0f;
    v->kr = 0.9f;
    v->ki = 0.0f;
    v->hc = v->wc = 1.0f;
    v->hs = v->ws = 0.0f;
    v->wf = 1500.0f;
    v->m1 = v->m1t = v->m2 = v->m2t = 0.0f;
    v->cl = 0.0f;
    v->den = v->tden;
    v->tone = v->ttone;
    v->lvl = v->tlvl;
    v->mot = v->tmot;
    v->mix = v->tmix;
    v->live = 1;
}

static void tx_off(void *vv) { ((texture_t *)vv)->gate = 0; }

void texture_control(void *vv, const engine_note_t *n)
{
    texture_t *v = (texture_t *)vv;
    if (v->live) {
        v->pf = tx_pf(n);             /* (the colour's corners follow it each call) */
        targets(v, n);
    }
}

/* a walk: eased toward its target; a new target, anywhere in -1..1, once it is near */
static void walk(float *m, float *mt, float k, uint32_t *rng)
{
    *m += k * (*mt - *m);
    if (fm_fabsf(*mt - *m) < 0.05f)
        *mt = 2.0f * dsp_rand01(rng) - 1.0f;
}

static int tx_render(void *vv, float *out, uint32_t n)
{
    texture_t *v = (texture_t *)vv;
    const tx_model_t *M;
    float sr, dt, fn, ct, cl, cr, hg, rg, eg, p, tf, lvl0, dl, hum, whis, km, rr, rp, re, im, kr, ki;
    float lpt, lpl, rum, hc, hs, wc, ws, hr, hi, wr, wi, ng, flo, fspan, emix, me;
    uint32_t i, rng, popn, pc = 0;
    if (!v->live || !n)
        return v->live;
    M = &MODEL[v->model];
    sr = ENGINE_SR[v->rsh];
    dt = ENGINE_DT[v->rsh];
    fn = 1.0f / (float)n;
    lvl0 = v->lvl * (1.0f + 0.35f * v->mot * v->m1);
    v->den += 0.2f * (v->tden - v->den);
    v->tone += 0.2f * (v->ttone - v->tone);
    v->lvl += 0.2f * (v->tlvl - v->lvl);
    v->mot += 0.2f * (v->tmot - v->mot);
    v->mix += 0.2f * (v->tmix - v->mix);
    /* MOTION: two slow walks (the second, the colour, twice as quick: TAPE's wow). Past its default (30 %) they
     * also run faster and the colour swings further: x8 and +-3 octaves at 100 % (a drift heard within a note) */
    me = fm_maxf(v->mot - 0.3f, 0.0f) * (1.0f / 0.7f);
    me *= me;
    km = 1.0f - fm_expf(-FM_TWO_PI * M->mhz * (me > 0.0f ? fm_exp2f(3.0f * me) : 1.0f) * (float)n * dt);
    rng = v->rng;
    walk(&v->m1, &v->m1t, km, &rng);
    walk(&v->m2, &v->m2t, fm_minf(2.0f * km, 0.5f), &rng);
    if (M->cluster) {                 /* bursts: one starts now and then, each decays over ~150 ms */
        if (dsp_rand01(&rng) < (0.6f + 2.5f * v->den) * (float)n * dt)
            v->cl = fm_minf(v->cl + 0.6f + 0.4f * dsp_rand01(&rng), 1.0f);
        v->cl *= fm_expf(-(float)n * dt * (1.0f / 0.15f));
    }
    cl = M->cluster ? 0.15f + 3.0f * v->cl : 1.0f;
    /* the colour: TONE (+-2 octaves), the note, MOTION's colour walk (+-1 octave) */
    tf = fm_exp2f((v->tone - 0.5f) * 4.0f + v->mot * (1.0f + 2.0f * me) * v->m2) * v->pf;
    ct = dsp_lp1(M->hz * tf, sr);
    cr = dsp_lp1(fm_minf(M->low * fm_sqrtf(tf), 0.2f * sr), sr);
    /* each noise's level, normalised by its band (white noise's rms through a one-pole goes as sqrt(c / 2)) */
    emix = v->mix;
    ng = fm_minf(2.0f * (1.0f - emix), 1.0f);
    hg = M->hiss * ng * fm_rsqrtf(fm_maxf(0.5f * ct, 1e-6f)) * (1.0f + 0.3f * v->mot * v->m2);   /* (TAPE's wow) */
    rg = M->rum * ng * fm_rsqrtf(fm_maxf(0.5f * dsp_lp1(45.0f, sr), 1e-7f)) * 0.25f;
    eg = M->ev * fm_minf(2.0f * emix, 1.0f);
    hum = M->hum * ng;
    whis = M->whis * fm_minf(2.0f * emix, 1.0f);
    p = (M->r0 + (M->r1 - M->r0) * v->den * v->den) * cl * fm_maxf(1.0f + 0.6f * v->mot * v->m1, 0.1f) * dt;
    p = fm_minf(p, 0.25f);
    if (v->den > 1.0f && M->r1 > 0.0f) {   /* past the old top (DENSTY widened): busier, each event softer: at the
                                            * same energy, a clustered bed's at the same level (its bursts pile up in
                                            * the one resonator) */
        float q = M->r1 / (M->r0 + (M->r1 - M->r0) * v->den * v->den);
        eg *= M->cluster ? q : fm_sqrtf(q);
    }
    rr = fm_expf(-1.0f / (M->ems * 0.001f * sr));
    rp = M->pop_n ? fm_expf(-1.0f / (M->pop_ms * 0.001f * sr)) : rr;
    flo = M->flo * fm_sqrtf(tf);
    fspan = (M->fhi - M->flo) * fm_sqrtf(tf);
    popn = M->pop_n;
    dl = (v->lvl * (1.0f + 0.35f * v->mot * v->m1) - lvl0) * fn;
    /* the whistle drifts with the colour walk; the hum is a mains fundamental */
    v->wf = 600.0f + 1450.0f * (1.0f + v->m2);
    wr = fm_sin_turns(fm_minf(v->wf, 0.4f * sr) * dt + 0.25f);
    wi = fm_sin_turns(fm_minf(v->wf, 0.4f * sr) * dt);
    hr = fm_sin_turns(60.0f * dt + 0.25f);
    hi = fm_sin_turns(60.0f * dt);
    lpt = v->lpt;
    lpl = v->lpl;
    rum = v->rum;
    re = v->re;
    im = v->im;
    kr = v->kr;
    ki = v->ki;
    hc = v->hc;
    hs = v->hs;
    wc = v->wc;
    ws = v->ws;
    {
        float rl = dsp_lp1(45.0f, sr);
        for (i = 0; i < n; i++) {
            float z = dsp_noise(&rng), y, t;
            lpt += ct * (z - lpt);
            lpl += cr * (lpt - lpl);
            rum += rl * (z - rum);
            y = hg * (lpt - lpl) + rg * rum;
            if (p > 0.0f && dsp_rand01(&rng) < p) {   /* an event: struck into the resonator, retuned */
                float u = dsp_rand01(&rng), a = eg * u * u * u, f, w, r = rr;
                if (popn && ++pc % popn == 0u) {
                    f = M->pop_hz * (0.7f + 0.6f * u);
                    r = rp;
                    a = eg * (0.5f + 0.5f * u);
                } else {
                    f = flo + fspan * dsp_rand01(&rng);
                }
                w = FM_TWO_PI * fm_minf(f, 0.42f * sr) * dt;
                kr = r * fm_cosf(w);
                ki = r * fm_sinf(w);
                im += (z > 0.0f ? a : -a);
            }
            t = kr * re - ki * im;
            im = ki * re + kr * im;
            re = t;
            y += im;
            if (hum > 0.0f) {
                float u = hr * hc - hi * hs, x2;   /* (harmonics 2 and 3 by the sine recurrence) */
                hs = hi * hc + hr * hs;
                hc = u;
                x2 = 2.0f * hc * hs;
                y += hum * (hs + 0.5f * x2 + 0.3f * (2.0f * hc * x2 - hs));
            }
            if (whis > 0.0f) {
                float u = wr * wc - wi * ws;
                ws = wi * wc + wr * ws;
                wc = u;
                y += whis * ws;
            }
            lvl0 += dl;
            out[i] += y * lvl0 * 1.5f;
        }
    }
    v->lpt = fm_flush(lpt);
    v->lpl = fm_flush(lpl);
    v->rum = fm_flush(rum);
    v->re = fm_flush(re);
    v->im = fm_flush(im);
    v->kr = kr;
    v->ki = ki;
    {   /* back on the unit circle (rounding would drift them) */
        float a = fm_rsqrtf(hc * hc + hs * hs), b = fm_rsqrtf(wc * wc + ws * ws);
        v->hc = hc * a, v->hs = hs * a, v->wc = wc * b, v->ws = ws * b;
    }
    v->rng = rng;
    return 1;                         /* the amp envelope ends the voice */
}

const engine_ops_t TEXTURE_OPS = {"TEXTURE", tx_on, tx_off, tx_render};
