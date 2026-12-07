/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "fm2.h"
#include "osc.h"
#include "../seq/params.h"
#include "../ram_math.h"   /* (after every header: this unit has RAM code) */

typedef char fm2_fits[sizeof(fm2_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

static const char *const C_RATIOS[13] = {"0.5", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12"};
static const char *const M_RATIOS[18] = {"0.25", "0.5", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11",
                                         "12", "13", "14", "15", "16"};
static const float C_RATIO_V[13] = {0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f, 12.0f};
static const float M_RATIO_V[18] = {0.25f, 0.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 11.0f,
                                    12.0f, 13.0f, 14.0f, 15.0f, 16.0f};
static const char *const MWAVES[FM2_WAVES] = {"SINE", "HALF", "ABS"};

const param_def_t FM2_PARAMS[FM2_NPARAMS] = {
    {"C RAT", 0, 12, 1, PF_ENUM, PC_LIN, 0, 0, C_RATIOS, 0.0f, 0.0f},
    {"M RAT", 0, 17, 2, PF_ENUM, PC_LIN, 0, 0, M_RATIOS, 0.0f, 0.0f},
    {"M FINE", 0, 99, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 0.99f},
    {"INDEX", 0, 100, 25, PF_PCT, PC_SQR, 70, 0, 0, 0.0f, 1.6f},   /* cycles of carrier phase: ~10 rad at 100 % */
    {"ENV", 0, 100, 40, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.6f},
    {"E ATK", 0, 127, 0, PF_MS, PC_EXP, 0, 0, 0, 0.5f, 5000.0f},
    {"E DEC", 0, 127, 70, PF_MS, PC_EXP, 0, 0, 0, 5.0f, 10000.0f},
    {"E SUS", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"FEEDBK", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 0.22f},
    {"M WAVE", 0, FM2_WAVES - 1, FM2_SINE, PF_ENUM, PC_LIN, 0, 0, MWAVES, 0.0f, 0.0f},
    {"OCT", -3, 3, 0, PF_BIP, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"FINE", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},
    {"VEL", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"KEY", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},
};

void fm2_register(void) { params_register(PG_ENGINE, ENG_FM2, FM2_PARAMS, FM2_NPARAMS); }

#define FM2_LEVEL 0.45f

static float fraw(const engine_note_t *n, uint32_t id)
{
    return n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
}
static float fpar(const engine_note_t *n, uint32_t id) { return params_physf(&FM2_PARAMS[id], fraw(n, id)); }
static uint32_t ienum(const engine_note_t *n, uint32_t id, uint32_t top)
{
    int32_t v = n->get(n->ctx, PID_ENGINE + id);
    return v < 0 ? 0u : (uint32_t)v > top ? top : (uint32_t)v;
}

/* the targets; frames: how far the index envelope moves for them (0 at the note-on) */
static void fm2_targets(fm2_t *v, const engine_note_t *n, float frames)
{
    float pitch = (float)v->note + 12.0f * fraw(n, FM2_OCT) + fpar(n, FM2_FINE) + n->pitch;   /* (+ the track's) */
    float hz = 440.0f * fm_exp2f((pitch - 69.0f) * (1.0f / 12.0f));
    float cr = C_RATIO_V[ienum(n, FM2_CRATIO, 12)], mr = M_RATIO_V[ienum(n, FM2_MRATIO, 17)] + fpar(n, FM2_MFINE);
    float fc = hz * cr, fmod = hz * mr, e, idx, vs, top;
    v->mw = (uint8_t)ienum(n, FM2_MWAVE, FM2_WAVES - 1);
    v->tic = fm_minf(fc * n->dt, 0.45f);   /* (the voice's rate: engine.h) */
    v->tim = fm_minf(fmod * n->dt, 0.45f);
    float ra = fraw(n, FM2_EATK), rd = fraw(n, FM2_EDEC), rs = fraw(n, FM2_ESUS);
    if (ra != v->ier[0] || rd != v->ier[1] || rs != v->ier[2] || v->iep.ra == 0.0f) {
        float dec = params_physf(&FM2_PARAMS[FM2_EDEC], rd);
        env_set(&v->iep, params_physf(&FM2_PARAMS[FM2_EATK], ra), dec, params_physf(&FM2_PARAMS[FM2_ESUS], rs), dec,
                20.0f, 50.0f);
        v->ier[0] = ra;
        v->ier[1] = rd;
        v->ier[2] = rs;
    }
    v->still = (uint8_t)(frames > 0.0f && v->ie.stage == ENV_SUSTAIN);   /* (env_run returns the sustain's level,
                                                                          * the same while the values stay) */
    e = frames > 0.0f ? env_run(&v->ie, &v->iep, frames) : v->ie.lvl;
    vs = fpar(n, FM2_VEL);
    idx = (fpar(n, FM2_INDEX) + fpar(n, FM2_ENVAMT) * e) * (1.0f - vs * (1.0f - (float)v->vel * (1.0f / 127.0f)));
    /* +-1 octave of index a 2 octaves at +-50 %, widened (osc.h osc_wide) to +-3 at the ends */
    idx *= fm_exp2f(-osc_wide(&FM2_PARAMS[FM2_KEY], fraw(n, FM2_KEY), 2.0f, 2.0f) * ((float)v->note - 60.0f)
                    * (1.0f / 24.0f));
    if (v->acc)
        idx *= 1.3f;
    /* sidebands up to fc + (I + 1) fm (I in radians) stay under 19 kHz (0.43 of the voice's rate) */
    top = fm_maxf(0.3f, (19000.0f / (float)(1u << n->rsh) - fc) / fm_maxf(fmod, 1.0f) - 1.0f) * (1.0f / FM_TWO_PI);
    v->tidx = fm_minf(idx, top);
    v->tfb = fpar(n, FM2_FEEDBK);
}

static void fm2_on(void *vv, const engine_note_t *n)
{
    fm2_t *v = (fm2_t *)vv;
    v->note = n->note;
    v->vel = n->vel;
    v->acc = n->accent;
    v->gate = 1;
    v->lvl = FM2_LEVEL * (n->accent ? 1.15f : 1.0f);
    env_start(&v->ie);
    fm2_targets(v, n, 1.0f);
    v->ic = v->tic;
    v->im = v->tim;
    v->idx = v->tidx;
    v->fb = v->tfb;
    v->pc = v->pm = 0.0f;             /* sine carrier from 0: the attack starts at zero */
}

static void fm2_off(void *vv)
{
    fm2_t *v = (fm2_t *)vv;
    v->gate = 0;
    env_release(&v->ie);
}

void fm2_control(void *vv, const engine_note_t *n) { fm2_targets((fm2_t *)vv, n, (float)GROOVE_CTL); }

GRV_RAM static int fm2_render(void *vv, float *out, uint32_t n)   /* (RAM code: groove.h GRV_RAM) */
{
    fm2_t *v = (fm2_t *)vv;
    float pc = v->pc, pm = v->pm, ic = v->ic, im = v->im, idx = v->idx, fb = v->fb, y1 = v->y1, y2 = v->y2;
    float fn = 1.0f / (float)n, lvl = v->lvl;
    float dic = (v->tic - ic) * fn, dim = (v->tim - im) * fn, didx = (v->tidx - idx) * fn, dfb = (v->tfb - fb) * fn;
    uint32_t mw = v->mw, k;
    if (fb == 0.0f && dfb == 0.0f && mw == FM2_SINE) {
        /* no feedback: nothing chains one sample's modulator to the next (the common case, four times faster) */
        for (k = 0; k < n; k++) {
            ic += dic;
            im += dim;
            idx += didx;
            out[k] += lvl * osc_sin(pc + idx * osc_sin(pm));
            pc = osc_wrap(pc + ic);
            pm = osc_wrap(pm + im);
        }
        y1 = y2 = 0.0f;
    } else {
        for (k = 0; k < n; k++) {
            float m;
            ic += dic;
            im += dim;
            idx += didx;
            fb += dfb;
            m = osc_sin(pm + fb * 0.5f * (y1 + y2));
            if (mw == FM2_HALF)
                m = m > 0.0f ? m : 0.0f;
            else if (mw == FM2_ABS)
                m = fm_fabsf(m);
            y2 = y1;
            y1 = m;
            out[k] += lvl * osc_sin(pc + idx * m);
            pc = osc_wrap(pc + ic);
            pm = osc_wrap(pm + im);
        }
    }
    v->pc = pc;
    v->pm = pm;
    v->ic = v->tic;
    v->im = v->tim;
    v->idx = v->tidx;
    v->fb = v->tfb;
    v->y1 = fm_flush(y1);
    v->y2 = fm_flush(y2);
    return 1;
}

const engine_ops_t FM2_OPS = {"FM2", fm2_on, fm2_off, fm2_render};
