/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The FLUTE engine (flute.h). Per sample: the fundamental's unit phasor (its rotation set once a call from the
 * call's pitch: the note, the slur's decaying offset and the vibrato), harmonics 2..8 by the sine recurrence at
 * weights ramped across the call, the breath's two one-poles, the jet noise through a two-integrator state-variable
 * band-pass at the sounding pitch (its high-pass output the broadband air). Per call (at most a control tick): the
 * live values ease toward the hook's targets, the chiff decays, the weights are worked out at the call's two ends. */
#include "flute.h"
#include "osc.h"
#include "dsp_kit.h"

#define FL_NH 8u
#define FL_SILENT 1e-4f

static const char *const MODELS[FL_MODELS] = {"FLUTE", "ALTO", "PAN", "RECORD", "WHISTL"};
static const char *const MODES[FL_MODES] = {"LEGATO", "POLY"};

const param_def_t FLUTE_PARAMS[FL_NPARAMS] = {
    {"MODEL", 0, FL_MODELS - 1, FL_FLUTE, PF_ENUM, PC_LIN, 0, 0, MODELS, 0.0f, 0.0f},
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
    {"MODE", 0, FL_MODES - 1, FL_LEGATO, PF_ENUM, PC_LIN, 0, PF_NOLOCK, MODES, 0.0f, 0.0f},
    {"BREATH", 0, 100, 30, PF_PCT, PC_LIN, 2, 0, 0, 0.0f, 1.0f},       /* the air in the tone */
    {"TONE", 0, 100, 50, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},        /* dark .. bright */
    {"OVERBL", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* toward the octave register */
    {"CHIFF", 0, 100, 40, PF_PCT, PC_LIN, 73, 0, 0, 0.0f, 1.0f},       /* the attack transient */
    {"VIB", 0, 100, 25, PF_PCT, PC_LIN, 1, 0, 0, 0.0f, 1.0f},          /* breath vibrato depth: to +-100 cents */
    {"V RATE", 0, 100, 50, PF_HZ, PC_LIN, 0, 0, 0, 1.0f, 10.0f},      /* (5.5 Hz at the default, as before) */
    {"V DLY", 0, 127, 60, PF_MS, PC_SQR, 0, 0, 0, 0.0f, 1500.0f},      /* the vibrato's onset */
    {"SLUR", 0, 127, 50, PF_MS, PC_SQR, 5, 0, 0, 15.0f, 300.0f},       /* LEGATO: the slur's time */
};

/* a model: harmonics 1..8, the jet noise's amount and band-pass Q, the breath's attack and release (ms), the chiff's
 * strength and length (ms), the octaves it folds a note into (Hz), its level */
typedef struct {
    float hw[FL_NH];
    float nb, nq, att, rel, chf, chms, lo, hi, lvl;
} fl_model_t;

static const fl_model_t MODEL[FL_MODELS] = {
    {{1.0f, 0.40f, 0.20f, 0.10f, 0.06f, 0.035f, 0.02f, 0.012f}, 0.50f, 9.0f, 45.0f, 70.0f, 1.0f, 28.0f, 180.0f,
     3600.0f, 1.0f},   /* flute */
    {{1.0f, 0.25f, 0.10f, 0.05f, 0.025f, 0.012f, 0.006f, 0.003f}, 0.62f, 7.0f, 60.0f, 90.0f, 0.7f, 34.0f, 110.0f,
     2000.0f, 1.08f},  /* alto */
    {{1.0f, 0.10f, 0.16f, 0.03f, 0.05f, 0.012f, 0.012f, 0.004f}, 1.0f, 5.0f, 35.0f, 60.0f, 1.6f, 24.0f, 150.0f,
     2600.0f, 1.02f},  /* pan pipe: a closed pipe */
    {{1.0f, 0.30f, 0.28f, 0.08f, 0.07f, 0.03f, 0.02f, 0.01f}, 0.25f, 12.0f, 20.0f, 45.0f, 0.8f, 18.0f, 250.0f,
     3600.0f, 0.95f},  /* recorder */
    {{1.0f, 0.55f, 0.32f, 0.18f, 0.12f, 0.07f, 0.045f, 0.03f}, 0.35f, 10.0f, 15.0f, 40.0f, 0.9f, 16.0f, 300.0f,
     4200.0f, 0.88f},  /* whistle */
};

typedef struct {
    float c, s;                       /* the fundamental's unit phasor */
    float note, goff, glg;            /* pitch (semitones), the slur's offset and its log2 rate a frame */
    float br, tbr, tone, ttone, ob, tob, vib, tvib, vr;   /* live values (eased per call), targets; vibrato rate */
    float e1, e2, k, koff;            /* the breath: two cascaded one-poles, their per-sample rate now, and once
                                       * the note is let go (the model's release, never ahead of the amp REL) */
    float ch, kch;                    /* the chiff's level, its decay a frame */
    float vph, vdel;                  /* the vibrato's phase, its onset (frames) */
    uint32_t vt, rng;                 /* frames since the note-on; noise */
    float lp, bp, sf, sq;             /* the jet's band-pass (two integrators): states, frequency, damping */
    float vel;
    float pit;                        /* the track's tuning (semitones, engine.h) on top of the note and the slur */
    uint8_t live, gate, model, rsh;
} flute_t;

typedef char grv_flute_fits[sizeof(flute_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

void flute_register(void) { params_register(PG_ENGINE, ENG_FLUTE, FLUTE_PARAMS, FL_NPARAMS); }

static float fraw(const engine_note_t *n, uint32_t id)
{
    return n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
}
static float fpar(const engine_note_t *n, uint32_t id) { return params_physf(&FLUTE_PARAMS[id], fraw(n, id)); }
static float ipar(const engine_note_t *n, uint32_t id)
{
    return params_phys(&FLUTE_PARAMS[id], params_clamp(&FLUTE_PARAMS[id], n->get(n->ctx, PID_ENGINE + id)));
}

/* a widened knob (0.2.23): x as it always was up to its default d, then on to top at x = 1 (a quadratic that keeps
 * the default's slope): the default sounds as before, the range's top reaches much further */
static float kw(float x, float d, float top)
{
    float u = x - d;
    return u > 0.0f ? d + u * (1.0f + ((top - d) / (1.0f - d) - 1.0f) / (1.0f - d) * u) : x;
}

static void targets(flute_t *v, const engine_note_t *n)
{
    v->tbr = kw(fpar(n, FL_BREATH), 0.30f, 2.0f);   /* (to a breathy, airy tone at the top) */
    v->ttone = fpar(n, FL_TONE);
    v->tob = fm_clampf(fpar(n, FL_OVER), 0.0f, 1.0f);
    v->tvib = kw(fpar(n, FL_VIB), 0.25f, 6.67f);   /* 3.75 cents at the default, 100 at the top */
    v->vr = fpar(n, FL_VRATE);
}

/* the harmonics' weights for the live values, the breath's pressure e and the chiff ch, the level normalised: the
 * model's recipe blended toward its octave register (harmonic 2j takes the recipe's j), tilted by TONE and the breath
 * (velocity adds to it), the chiff's spit on harmonics 2..4, every harmonic faded out under 0.4 of the rate */
static void weights(const flute_t *v, float f0, float sr, float e, float ch, float *w)
{
    const fl_model_t *M = &MODEL[v->model];
    float tilt = (0.45f + 1.1f * v->tone) * (0.78f + 0.3f * e * (0.55f + 0.45f * v->vel)), g = 1.0f, sum = 0.0f;
    float top = 0.4f * sr, fade = 1.0f / (0.06f * sr), lvl;
    uint32_t k;
    for (k = 0; k < FL_NH; k++) {
        uint32_t h = k + 1u;
        float oct = (h & 1u) ? 0.0f : M->hw[h / 2u - 1u], x = (1.0f - v->ob) * M->hw[k] + v->ob * oct;
        x *= g;
        if (k >= 1u && k <= 3u)
            x *= 1.0f + 3.0f * ch;
        x = fm_minf(x, 1.2f) * fm_clampf((top - (float)h * f0) * fade, 0.0f, 1.0f);
        w[k] = x;
        sum += x;
        g *= tilt;
    }
    lvl = M->lvl * 0.6f / (0.35f + 0.65f * sum);
    for (k = 0; k < FL_NH; k++)
        w[k] *= lvl;
}

static float fold(float hz, const fl_model_t *M)
{
    while (hz < M->lo)
        hz *= 2.0f;
    while (hz > M->hi)
        hz *= 0.5f;
    return hz;
}

static void fl_on(void *vv, const engine_note_t *n)
{
    flute_t *v = (flute_t *)vv;
    const fl_model_t *M;
    float vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f), hz, p, from = v->note + v->goff;
    int slide = v->live && n->legato == ENGINE_LEGATO_SLIDE;
    if (!slide)
        v->model = (uint8_t)params_clamp(&FLUTE_PARAMS[FL_MODEL], n->get(n->ctx, PID_ENGINE + FL_MODEL));
    M = &MODEL[v->model];
    hz = fold(440.0f * fm_exp2f(((float)n->note - 69.0f + 12.0f * ipar(n, FL_OCT)) * (1.0f / 12.0f)), M);
    p = 69.0f + 12.0f * fm_log2f(hz * (1.0f / 440.0f));
    v->rsh = (uint8_t)n->rsh;
    v->gate = 1;
    v->pit = n->pitch;
    v->k = 1.0f - dsp_tau(0.5f * M->att * (1.3f - 0.6f * vel), n->sr);
    v->koff = 1.0f - dsp_tau(ENGINE_REL_MS(n, M->rel) * (1.0f / 6.0f), n->sr);   /* rel: about the T60 */
    targets(v, n);
    if (slide) {                      /* a slur: the breath and the phase run on, the pitch moves over SLUR */
        float slur = ipar(n, FL_SLUR);
        v->goff = from - p;
        v->glg = -6.0f * FM_LOG2E / (slur * 0.001f * n->sr);
        v->note = p;
        v->vel = 0.7f * v->vel + 0.3f * vel;
        return;
    }
    v->c = 1.0f;
    v->s = 0.0f;
    v->note = p;
    v->goff = v->glg = 0.0f;
    v->vel = vel;
    v->br = v->tbr;
    v->tone = v->ttone;
    v->ob = v->tob;
    v->vib = v->tvib;
    v->e1 = v->e2 = 0.0f;
    v->ch = ipar(n, FL_CHIFF) * M->chf * (0.45f + 0.55f * vel);
    v->kch = fm_expf(-1.0f / (M->chms * 0.001f * n->sr));
    v->vph = 0.0f;
    v->vdel = ipar(n, FL_VDELAY) * 0.001f * n->sr;
    v->vt = 0;
    v->rng = 0x2545F491u ^ ((uint32_t)n->note * 2654435761u);
    v->lp = v->bp = 0.0f;
    v->live = 1;
}

static void fl_off(void *vv)
{
    flute_t *v = (flute_t *)vv;
    v->gate = 0;
    v->k = v->koff;
}

void flute_control(void *vv, const engine_note_t *n)
{
    flute_t *v = (flute_t *)vv;
    if (v->live) {
        v->pit = n->pitch;            /* (the next call's pitch, as the slur steps) */
        targets(v, n);
    }
}

static int fl_render(void *vv, float *out, uint32_t n)
{
    flute_t *v = (flute_t *)vv;
    const fl_model_t *M;
    float sr, dt, fn, w0[FL_NH], w1[FL_NH], dw[FL_NH], e1, e2, k, tgt, c, s, rr, ri, ia, f0, fade, vs, cents, am;
    float lp, bp, sf, sq, ch0, ch1, nA, nB, dnA, dnB, nH, peak = 0.0f, kn, e1end, cent, nsc;
    uint32_t i, j, rng;
    if (!v->live || !n)
        return v->live;
    M = &MODEL[v->model];
    sr = ENGINE_SR[v->rsh];
    dt = ENGINE_DT[v->rsh];
    fn = 1.0f / (float)n;
    /* the vibrato: its phase on, faded in after V DLY over 0.4 s */
    v->vph += v->vr * (float)n * dt;
    v->vph -= fm_floorf(v->vph);
    fade = fm_clampf(((float)v->vt - v->vdel) * (1.0f / (0.4f * sr)), 0.0f, 1.0f);
    v->vt += n;
    vs = osc_sin(v->vph) * fade;
    /* the pitch at the call: the slur's offset decaying, the vibrato's cents */
    v->goff *= fm_exp2f(v->glg * (float)n);
    if (fm_fabsf(v->goff) < 0.002f)
        v->goff = 0.0f;
    cents = 15.0f * v->vib * vs;
    cent = v->note + v->goff + v->pit + cents * 0.01f;
    ia = osc_inc(cent, dt);
    f0 = ia * sr;
    rr = fm_sin_turns(ia + 0.25f);
    ri = fm_sin_turns(ia);
    /* the breath's pressure at the call's end (for the brightness: the leading pole, exactly) */
    k = v->k;
    tgt = v->gate ? 1.0f : 0.0f;
    kn = fm_powf(1.0f - k, (float)n);
    e1end = tgt + (v->e1 - tgt) * kn;
    ch0 = v->ch;
    ch1 = fm_flush(ch0 * fm_powf(v->kch, (float)n));
    weights(v, f0, sr, v->e1, ch0, w0);
    v->br += 0.3f * (v->tbr - v->br);
    v->tone += 0.3f * (v->ttone - v->tone);
    v->ob += 0.3f * (v->tob - v->ob);
    v->vib += 0.3f * (v->tvib - v->vib);
    weights(v, f0, sr, e1end, ch1, w1);
    for (j = 0; j < FL_NH; j++)
        dw[j] = (w1[j] - w0[j]) * fn;
    /* the jet's band-pass at the sounding pitch (the octave register's as OVERBL comes in), held in its stable
     * region (the two-integrator form: f under 0.16 of the rate) */
    {   /* (the band-pass's gain at its peak is its Q: white noise through it comes out at about
         * sqrt(pi Q fc / sr) of its rms, which nsc takes back out: the air sits the same at every pitch and rate) */
        float fc = fm_minf(f0 * (1.0f + v->ob), 0.16f * sr);
        v->sf = 2.0f * fm_sin_turns(0.5f * fc * dt);
        v->sq = 1.0f / M->nq;
        nsc = 0.5f * fm_rsqrtf(FM_PI * M->nq * fc * dt + 1e-4f);
    }
    /* the noise's levels: under the tone, more as the air starts (e1 ahead of e2), the chiff's burst on top */
    nA = v->br * M->nb * 0.16f * nsc;
    nB = (v->br * M->nb * 0.9f + 0.25f) * nsc;
    dnA = ch0 * 1.6f * nsc;
    dnB = (ch1 - ch0) * 1.6f * nsc * fn;
    nH = fm_minf(v->br, 1.0f) * M->nb * 0.05f;   /* (the broadband air at its old most: more is pitched air) */
    am = 0.18f * fm_minf(v->vib, 1.0f) * vs;   /* the breath vibrato's level swing (held at its old most) */
    c = v->c;
    s = v->s;
    e1 = v->e1;
    e2 = v->e2;
    lp = v->lp;
    bp = v->bp;
    sf = v->sf;
    sq = v->sq;
    rng = v->rng;
    for (i = 0; i < n; i++) {
        float t = rr * c - ri * s, c2, x2, x3, x4, x5, x6, x7, x8, y, z, hp, air;
        s = ri * c + rr * s;
        c = t;
        c2 = c + c;
        x2 = c2 * s;
        x3 = c2 * x2 - s;
        x4 = c2 * x3 - x2;
        x5 = c2 * x4 - x3;
        x6 = c2 * x5 - x4;
        x7 = c2 * x6 - x5;
        x8 = c2 * x7 - x6;
        for (j = 0; j < FL_NH; j++)
            w0[j] += dw[j];
        y = w0[0] * s + w0[1] * x2 + w0[2] * x3 + w0[3] * x4 + w0[4] * x5 + w0[5] * x6 + w0[6] * x7 + w0[7] * x8;
        e1 += k * (tgt - e1);
        e2 += k * (e1 - e2);
        z = dsp_noise(&rng);
        lp += sf * bp;
        hp = z - lp - sq * bp;
        bp += sf * hp;
        dnA += dnB;
        air = fm_maxf(e1 - e2, 0.0f);
        z = (bp * (nA * e2 + nB * air * 0.3f + dnA * (e1 + 0.2f)) + hp * nH * e2) * (0.65f + 0.35f * s);
        y = (y * e2 + z) * (1.0f + am);
        out[i] += y;
        peak = fm_maxf(peak, fm_fabsf(y));
    }
    {
        float g = fm_rsqrtf(c * c + s * s);   /* back on the unit circle */
        v->c = c * g;
        v->s = s * g;
    }
    v->e1 = fm_flush(e1);
    v->e2 = fm_flush(e2);
    v->lp = fm_flush(lp);
    v->bp = fm_flush(bp);
    v->rng = rng;
    v->ch = ch1;
    if (!v->gate && e2 < FL_SILENT && peak < FL_SILENT) {
        v->live = 0;
        return 0;
    }
    return 1;
}

const engine_ops_t FLUTE_OPS = {"FLUTE", fl_on, fl_off, fl_render};
