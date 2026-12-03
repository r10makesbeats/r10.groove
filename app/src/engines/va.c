/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "va.h"
#include "osc.h"
#include "../seq/params.h"
#include "../ram_math.h"   /* (after every header: this unit has RAM code) */

typedef char va_fits[sizeof(va_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

static const char *const WAVES[VA_WAVES] = {"SAW", "PULSE", "TRI", "SINE"};
static const char *const SUBOCT[2] = {"-1 OCT", "-2 OCT"};
static const char *const GMODES[VA_GMODES] = {"LEGATO", "RETRIG"};

const param_def_t VA_PARAMS[VA_NPARAMS] = {
    {"WAVE 1", 0, VA_WAVES - 1, VA_SAW, PF_ENUM, PC_LIN, 0, 0, WAVES, 0.0f, 0.0f},
    {"WAVE 2", 0, VA_WAVES - 1, VA_SAW, PF_ENUM, PC_LIN, 0, 0, WAVES, 0.0f, 0.0f},
    {"MIX", 0, 100, 40, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"DETUNE", -100, 100, 8, PF_BIP, PC_LIN, 94, 0, 0, -0.5f, 0.5f},   /* +-50 cents, widened to -3..+3 st */
    {"OCT 2", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"SEMI 2", -12, 12, 0, PF_ST, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"SHAPE", 0, 100, 50, PF_PCT, PC_LIN, 70, 0, 0, 0.05f, 0.95f},
    {"SUB", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"NOISE", 0, 100, 0, PF_PCT, PC_SQR, 0, 0, 0, 0.0f, 1.0f},
    {"SYNC", 0, 1, 0, PF_ONOFF, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"SUB OC", 0, 1, 0, PF_ENUM, PC_LIN, 0, 0, SUBOCT, 0.0f, 0.0f},
    {"OCT", -3, 3, 0, PF_BIP, PC_LIN, 0, 0, 0, 0.0f, 0.0f},
    {"FINE", -100, 100, 0, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f},   /* +-1 semitone: the vibrato target */
    {"GLIDE", 0, 127, 0, PF_MS, PC_SQR, 5, 0, 0, 0.0f, 1000.0f},    /* portamento (0: off, polyphonic as ever) */
    {"G MODE", 0, VA_GMODES - 1, VA_LEGATO, PF_ENUM, PC_LIN, 0, PF_NOLOCK, GMODES, 0.0f, 0.0f},   /* (the pool's) */
};

void va_register(void) { params_register(PG_ENGINE, ENG_VA, VA_PARAMS, VA_NPARAMS); }

#define VA_LEVEL 0.45f                /* a voice's peak: room for chords before the master */

static uint32_t ienum(const engine_note_t *n, uint32_t id, uint32_t top)
{
    int32_t v = n->get(n->ctx, PID_ENGINE + id);
    return v < 0 ? 0u : (uint32_t)v > top ? top : (uint32_t)v;
}

static float fpar(const engine_note_t *n, uint32_t id)
{
    float v = n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
    return params_physf(&VA_PARAMS[id], v);
}

static float fraw(const engine_note_t *n, uint32_t id)
{
    return n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
}

/* the targets from the live values */
static void va_targets(va_t *v, const engine_note_t *n)
{
    float base = (float)v->note + 12.0f * fraw(n, VA_OCT) + fpar(n, VA_FINE) + n->pitch;   /* (+ the track's) */
    /* DETUNE widened (osc.h osc_wide): the default's +4 cents as ever, the ends a sour +-3 semitones */
    float o2 = base + 12.0f * fraw(n, VA_OCT2) + fraw(n, VA_SEMI2)
               + osc_wide(&VA_PARAMS[VA_DETUNE], fraw(n, VA_DETUNE), 4.6f, 5.4f);
    float mix = fpar(n, VA_MIX), lvl = VA_LEVEL * (v->acc ? 1.25f : 1.0f);
    v->w1 = (uint8_t)ienum(n, VA_WAVE1, VA_WAVES - 1);
    v->w2 = (uint8_t)ienum(n, VA_WAVE2, VA_WAVES - 1);
    v->sync = (uint8_t)ienum(n, VA_SYNC, 1);
    v->subo = (uint8_t)ienum(n, VA_SUBOCT, 1);
    v->t1 = v->b1 = osc_inc(base, n->dt);   /* (the voice's rate: engine.h; a glide's offset: va_glide, a call) */
    v->t2 = v->b2 = osc_inc(o2, n->dt);
    v->tsh = fpar(n, VA_SHAPE);
    v->tg1 = (1.0f - mix) * lvl;
    v->tg2 = mix * lvl;
    v->tgs = fpar(n, VA_SUB) * lvl * 0.8f;
    v->tgn = fpar(n, VA_NOISE) * lvl * 0.7f;
}

/* a glide's step, once a render call of n frames (flash code: fm_exp2f; va_render, RAM code, calls it through a
 * pointer while a glide runs: fm1.toml ram_code_allow): the offset falls, inside 0.2 cents it is there; the
 * oscillators' targets for the call's end are the note's own increments at that offset */
static __attribute__((noinline)) void va_glide(va_t *v, uint32_t n)
{
    float m;
    v->goff *= fm_exp2f(v->glg * (float)n);
    if (fm_fabsf(v->goff) < 0.002f)
        v->goff = 0.0f;
    m = fm_exp2f(v->goff * (1.0f / 12.0f));
    v->t1 = v->b1 * m;
    v->t2 = v->b2 * m;
}

static void va_on(void *vv, const engine_note_t *n)
{
    va_t *v = (va_t *)vv;
    if (v->live && (n->legato == ENGINE_LEGATO_SLIDE || n->legato == ENGINE_LEGATO_RETRIG)) {
        /* GLIDE: the voice that sounds goes on to the new note from the pitch it has now, its phases and its
         * noise running on; the pitch's offset falls to 0.25 % in GLIDE ms, whatever the interval */
        float ms = fpar(n, VA_GLIDE), from = (float)v->note + v->goff;
        v->note = n->note;
        v->acc = n->accent;
        va_targets(v, n);
        v->goff = ms > 0.5f ? from - (float)n->note : 0.0f;
        v->glg = ms > 0.5f ? -6.0f * FM_LOG2E / (ms * 0.001f * n->sr) : 0.0f;
        return;
    }
    v->live = 1;
    v->goff = v->glg = 0.0f;
    v->note = n->note;
    v->acc = n->accent;
    v->rng = 0x6C078965u * ((uint32_t)n->note + 1u) + 0x1234567u;
    va_targets(v, n);
    v->i1 = v->t1;
    v->i2 = v->t2;
    v->sh = v->tsh;
    v->g1 = v->tg1;
    v->g2 = v->tg2;
    v->gs = v->tgs;
    v->gn = v->tgn;
    v->p1 = v->ps = 0.0f;
    v->p2 = (float)(v->rng >> 8) * (1.0f / 16777216.0f);   /* OSC 2 free: detuned voices do not start in phase */
    v->pend = 0.0f;
}

static void va_off(void *vv) { (void)vv; }

void va_control(void *vv, const engine_note_t *n) { va_targets((va_t *)vv, n); }

/* the wave without its band-limiting (the sync's step size) */
GRV_INLINE float naive(uint32_t w, float t, float sh)
{
    switch (w) {
    case VA_PULSE:
        return (t < sh ? 1.0f : -1.0f) - (2.0f * sh - 1.0f);
    case VA_TRI:
        return t < sh ? 2.0f * t / sh - 1.0f : 1.0f - 2.0f * (t - sh) / (1.0f - sh);
    case VA_SINE:
        return osc_sin(t < sh ? 0.5f * t / sh : 0.5f + 0.5f * (t - sh) / (1.0f - sh));
    default: {
        float o = fm_fabsf(sh - 0.5f) * (1.0f / 0.9f), t2 = osc_wrap(t + o);   /* (as wave: below) */
        return t + t2 - 1.0f;         /* (2t - 1 + 2 t2 - 1) / 2 */
    }
    }
}

/* one sample of a wave; edge: 0 when the phase was just restarted by sync (its own wrap step is not one) */
GRV_INLINE float wave(uint32_t w, float t, float dt, float inv, float sh, float ish, float ish2, int edge)
{
    switch (w) {
    case VA_PULSE: {
        float s = (t < sh ? 1.0f : -1.0f) - (2.0f * sh - 1.0f);   /* DC-free at any width */
        if (edge)
            s += osc_blep(t, dt, inv);
        return s - osc_blep(osc_wrap(t - sh + 1.0f), dt, inv);
    }
    case VA_TRI:
        return t < sh ? 2.0f * t * ish - 1.0f : 1.0f - 2.0f * (t - sh) * ish2;
    case VA_SINE:
        return osc_sin(t < sh ? 0.5f * t * ish : 0.5f + 0.5f * (t - sh) * ish2);
    default: {
        /* the second saw's offset: SHAPE's ends reach half a cycle (0.45 / 0.9: the saw an octave up) */
        float o = fm_fabsf(sh - 0.5f) * (1.0f / 0.9f), t2, s;
        if (o < 1e-4f)                /* SHAPE at the middle: one saw */
            return edge ? 2.0f * t - 1.0f - osc_blep(t, dt, inv) : 2.0f * t - 1.0f;
        t2 = osc_wrap(t + o);
        s = t + t2 - 1.0f - 0.5f * osc_blep(t2, dt, inv);
        if (edge)
            s -= 0.5f * osc_blep(t, dt, inv);
        return s;
    }
    }
}

/* the voice's loop, inlined into each of its forms (va_render): W1 / W2 the waves (constants in the default's form,
 * so its switches fold away), full: sync, sub and noise may sound (0 only when all three are off and their gains sit
 * at 0 across the call: then their branches could never be taken, and the form leaves them out). The same
 * arithmetic in every form: they render alike to the bit */
GRV_INLINE void va_run(va_t *v, float *out, uint32_t n, uint32_t w1, uint32_t w2, int full, int still)
{
    float p1 = v->p1, p2 = v->p2, ps = v->ps, i1 = v->i1, i2 = v->i2, sh = v->sh;
    float g1 = v->g1, g2 = v->g2, gs = v->gs, gn = v->gn, pend = v->pend;
    float fn = 1.0f / (float)n;
    float di1 = (v->t1 - i1) * fn, di2 = (v->t2 - i2) * fn, dsh = (v->tsh - sh) * fn;
    float dg1 = (v->tg1 - g1) * fn, dg2 = (v->tg2 - g2) * fn, dgs = (v->tgs - gs) * fn, dgn = (v->tgn - gn) * fn;
    float mid = sh + 0.5f * dsh * (float)n;   /* the shape's divisions once a call, at its middle */
    float ish = 1.0f / mid, ish2 = 1.0f / (1.0f - mid);
    float inv1 = 1.0f / (i1 + 0.5f * di1 * (float)n), inv2 = 1.0f / (i2 + 0.5f * di2 * (float)n);
    float subk = v->subo ? 0.25f : 0.5f, invs = inv1 / subk;
    uint32_t sync = full ? v->sync : 0u, rng = v->rng, k;
    int edge2 = 1;
    for (k = 0; k < n; k++) {
        float a, b, y;
        if (!still) {                 /* (still: every step 0, adding it would change nothing) */
            i1 += di1;
            i2 += di2;
            sh += dsh;
            g1 += dg1;
            g2 += dg2;
        }
        if (full) {
            gs += dgs;
            gn += dgn;
        }
        a = wave(w1, p1, i1, inv1, sh, ish, ish2, 1);
        b = wave(w2, p2, i2, inv2, sh, ish, ish2, full ? edge2 : 1) + pend;
        pend = 0.0f;
        edge2 = 1;
        y = g1 * a;
        if (full && sync && p1 + i1 >= 1.0f) {
            /* OSC 1 wraps before the next sample: OSC 2 restarts there. The step it makes, band-limited across
             * the two samples around it (the residual's halves: now, and kept for the next sample) */
            float f = (p1 + i1 - 1.0f) * inv1, q = osc_wrap(p2 + i2 * (1.0f - f));
            float j = naive(w2, 0.0f, sh) - naive(w2, q, sh);
            b += j * 0.5f * f * f;
            pend = -j * 0.5f * (1.0f - f) * (1.0f - f);
            p2 = i2 * f;
            edge2 = 0;
        } else {
            p2 = osc_wrap(p2 + i2);
        }
        y += g2 * b;
        if (full && gs > 0.0f) {
            float s = (ps < 0.5f ? 1.0f : -1.0f) + osc_blep(ps, i1 * subk, invs)
                      - osc_blep(osc_wrap(ps + 0.5f), i1 * subk, invs);
            y += gs * s;
        }
        ps = osc_wrap(ps + i1 * subk);
        if (full && gn > 0.0f)
            y += gn * osc_noise(&rng);
        p1 = osc_wrap(p1 + i1);
        out[k] += y;
    }
    v->p1 = p1;
    v->p2 = p2;
    v->ps = ps;
    v->i1 = v->t1;
    v->i2 = v->t2;
    v->sh = v->tsh;
    v->g1 = v->tg1;
    v->g2 = v->tg2;
    v->gs = v->tgs;
    v->gn = v->tgn;
    v->pend = pend;
    v->rng = rng;
}

/* RAM code (groove.h GRV_RAM): the dearest voice loop of the starter's synths. Four forms: the default (two saws,
 * nothing else) held still (no ramp: its steps are all 0, so the pitches, shape and gains are the call's constants and
 * fewer values live in registers a frame), the default, any two waves with sync, sub and noise off, and everything */
GRV_RAM static int va_render(void *vv, float *out, uint32_t n)
{
    va_t *v = (va_t *)vv;
    int lean = !v->sync && v->gs == 0.0f && v->tgs == 0.0f && v->gn == 0.0f && v->tgn == 0.0f;
    int still;
    if (v->goff != 0.0f)              /* a glide under way: this call's step (flash; off: nothing here) */
        GRV_FAR(va_glide)(v, n);
    still = v->t1 == v->i1 && v->t2 == v->i2 && v->tsh == v->sh && v->tg1 == v->g1 && v->tg2 == v->g2;
    if (lean && still && v->w1 == VA_SAW && v->w2 == VA_SAW)
        va_run(v, out, n, VA_SAW, VA_SAW, 0, 1);   /* (a held note: nothing ramps; the usual call) */
    else if (lean && v->w1 == VA_SAW && v->w2 == VA_SAW)
        va_run(v, out, n, VA_SAW, VA_SAW, 0, 0);
    else if (lean)
        va_run(v, out, n, v->w1, v->w2, 0, 0);
    else
        va_run(v, out, n, v->w1, v->w2, 1, 0);
    return 1;                         /* the amp envelope ends the voice */
}

const engine_ops_t VA_OPS = {"VA", va_on, va_off, va_render};
