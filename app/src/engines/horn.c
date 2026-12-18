/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The HORN engine (horn.h). The reeds are polyBLEP saws and pulses in passes of 16 frames (the chip has 16
 * registers), summed, then the band over them and the low-pass; the pitch (the note, the track's tuning, BLOOM's
 * rise, DROOP's fall) steps once a pass, phase continuous; the band's share and the low-pass corner ramp a frame
 * to the control hook's targets. Flash code. */
#include "horn.h"
#include "osc.h"
#include "dsp_kit.h"

#define HORN_SEG 16u

typedef struct {
    float ph[3], rt[3];               /* the reeds' phases, their intervals (times the pitch) */
    float lp, lc, tlc;                /* the low-pass: its state, its coefficient now and the hook's target */
    float fg, tfg;                    /* the band's share now, the target */
    dsp_bp_t bp;                      /* the horn's band */
    float g[4];                       /* horn_reed's: the saw's level, the pulse's, its width, its offset */
    float inc;                        /* the note with the track's tuning, cycles a frame */
    float pos, rel;                   /* frames since the note-on; since the note-off */
    float bl, blr, dr, drr;           /* BLOOM: its dip (octaves), 1 / its frames; DROOP: its fall, 1 / its frames */
    float lvl, sr;
    uint8_t nv, gate, note, rsv;
} horn_t;

typedef char grv_horn_fits[sizeof(horn_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

const param_def_t HORN_PARAMS[HORN_NPARAMS] = {
    {"SPREAD", 0, 100, 57, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"BRIGHT", 0, 100, 55, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},
    {"REED", 0, 100, 40, PF_PCT, PC_LIN, 70, 0, 0, 0.0f, 1.0f},
    {"VOICES", 1, 3, 3, PF_INT, PC_LIN, 0, 0, 0, 1.0f, 3.0f},
    {"BLOOM", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"DROOP", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"BODY", 0, 100, 50, PF_PCT, PC_LIN, 71, 0, 0, 0.0f, 1.0f},
    {"DETUNE", 0, 100, 20, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};

void horn_register(void) { params_register(PG_ENGINE, ENG_HORN, HORN_PARAMS, HORN_NPARAMS); }

static float fpar(const engine_note_t *n, uint32_t id)
{
    return params_physf(&HORN_PARAMS[id], n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id));
}

__attribute__((noinline)) float horn_reed(float *t, uint32_t n, float ph, float inc, const float *g)
{
    const float gw = g[0], gp = g[1], pw = g[2], dc = g[3], inv = 1.0f / inc;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float b = osc_blep(ph, inc, inv);
        float p = (ph < pw ? 1.0f : -1.0f) - dc + b - osc_blep(osc_wrap(ph + 1.0f - pw), inc, inv);
        t[i] += gw * (ph + ph - 1.0f - b) + gp * p;
        ph = osc_wrap(ph + inc);
    }
    return ph;
}

/* BRIGHT, BODY and the tuning: the hook's targets (the note-on's too) */
void horn_control(void *vv, const engine_note_t *n)
{
    horn_t *v = (horn_t *)vv;
    float body = fpar(n, HORN_BODY);
    v->inc = osc_inc((float)v->note + n->pitch, n->dt);
    v->tlc = dsp_lp1(450.0f * fm_powf(28.0f, fpar(n, HORN_BRIGHT)), n->sr);
    v->tfg = 3.0f * body;
    /* (the reeds' sum and the band over it, brought to about full scale: the level follows BODY with the share) */
    v->lvl = 0.8f / ((0.75f + 0.5f * v->tfg) * (float)v->nv + 0.3f);
}

static void horn_on(void *vv, const engine_note_t *n)
{
    horn_t *v = (horn_t *)vv;
    float sp = fpar(n, HORN_SPREAD), reed = fpar(n, HORN_REED), bl = fpar(n, HORN_BLOOM), dr = fpar(n, HORN_DROOP);
    float dt = 0.002f + 0.05f * fpar(n, HORN_DETUNE), pw = 0.5f - 0.45f * reed, hz;   /* (2 to 62 cents) */
    uint32_t i;
    for (i = 0; i < sizeof *v / 4u; i++)
        ((uint32_t *)vv)[i] = 0;
    v->sr = n->sr;
    v->note = n->note;
    v->gate = 1;
    v->nv = (uint8_t)fm_clampf(fpar(n, HORN_VOICES) + 0.5f, 1.0f, 3.0f);
    v->rt[0] = 1.0f;
    v->rt[1] = fm_exp2f(sp * (7.0f / 12.0f) + dt);
    v->rt[2] = fm_exp2f(sp * (-5.0f / 12.0f) - dt);
    v->ph[1] = 0.37f, v->ph[2] = 0.71f;
    v->g[0] = 1.0f - reed;
    v->g[1] = -reed * 0.5f / (1.0f - pw);   /* (turned over: its fundamental with the saw's, not against it) */
    v->g[2] = pw;
    v->g[3] = pw + pw - 1.0f;
    v->bl = 0.14f * bl;
    v->blr = 1.0f / ((3.0f + 140.0f * bl * bl) * 0.001f * n->sr);
    v->dr = 0.5f * dr;
    /* At large DROOP the bend must arrive before the amp envelope dies away.
     * Keep the original trajectory through the default (30 %). */
    v->drr = (1.0f + 3.0f * fm_maxf(dr - 0.30f, 0.0f)) / (ENGINE_REL_MS(n, 150.0f) * 0.001f * n->sr);
    horn_control(vv, n);
    hz = v->inc * n->sr;
    dsp_bp_set(&v->bp, fm_minf(hz * 2.0f + 500.0f + 900.0f * fpar(n, HORN_BRIGHT), 0.4f * n->sr), 2.2f, n->sr);
    v->lc = v->tlc;
    v->fg = v->tfg;
}

static void horn_off(void *vv) { ((horn_t *)vv)->gate = 0; }

static int horn_render(void *vv, float *out, uint32_t n)
{
    horn_t *v = (horn_t *)vv;
    const float dlc = (v->tlc - v->lc) / (float)n, dfg = (v->tfg - v->fg) / (float)n, lvl = v->lvl;
    float lp = v->lp, lc = v->lc, fg = v->fg;
    uint32_t i = 0, j;
    while (i < n) {
        uint32_t len = n - i < HORN_SEG ? n - i : HORN_SEG;
        float t[HORN_SEG], att, oct, x = 0.0f, open, inc;
        v->pos += (float)len;
        att = fm_minf(v->pos * v->blr, 1.0f);
        oct = -v->bl * (1.0f - att) * (1.0f - att);   /* BLOOM: up from under the note, the tone opening */
        if (!v->gate) {               /* DROOP: down and darker through the release */
            v->rel += (float)len;
            x = fm_minf(v->rel * v->drr, 1.5f);
            oct -= v->dr * x * x;
        }
        open = (1.0f - 0.7f * v->bl * (1.0f / 0.14f) * (1.0f - att)) * (1.0f - 1.2f * v->dr * fm_minf(x, 1.0f));
        inc = v->inc * fm_exp2f(oct);
        for (j = 0; j < len; j++)
            t[j] = 0.0f;
        for (j = 0; j < v->nv; j++)
            v->ph[j] = horn_reed(t, len, v->ph[j], fm_minf(inc * v->rt[j], 0.4f), v->g);
        for (j = 0; j < len; j++) {
            float y = t[j];
            y += fg * dsp_bp(&v->bp, y);
            lp += lc * open * (y - lp);
            out[i + j] += lp * lvl;
            lc += dlc;
            fg += dfg;
        }
        i += len;
    }
    dsp_bp_flush(&v->bp);
    v->lp = fm_flush(lp);
    v->lc = v->tlc;
    v->fg = v->tfg;
    return 1;                         /* the amp envelope ends the voice */
}

const engine_ops_t HORN_OPS = {"HORN", horn_on, horn_off, horn_render};
