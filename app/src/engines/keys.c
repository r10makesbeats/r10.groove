/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KEYS engine (keys.h). Struck models: per sample four phasor rotations (z *= r e^jw: the partial's pitch and
 * decay in one complex multiply, exact, no table, no denormals since a partial is dropped under -120 dB), the
 * pickup's harmonics from the fundamental's phasor, the tremolo gain. Once the partials have rung out only the
 * fundamental runs (a held chord costs one rotation a voice). Plucked model: three polyBLEP saws (two pulses, the
 * pickups' combs) into a trapezoidal low-pass whose corner snaps at the pluck and follows the decay. Per block: the
 * ramps' end values (harmonic weights, the low-pass corner, the tremolo gain). */
#include "keys.h"
#include "osc.h"
#include "dsp_kit.h"

typedef struct { float c, s, kr, ki; } keys_mode_t;   /* a partial: its phasor and its rotation */

typedef struct {
    float tph, tinc, tdep, ttdep;     /* tremolo: phase (cycles), increment, depth now and target */
    float lvl;                        /* output level (the normalisation; the chain sets the loudness) */
    float relt;                       /* the damper's T60 (ms) */
    float f0;                         /* pitch (Hz) */
    float gf, gv;                     /* pickup drive at BARK 0, and what BARK adds, at this velocity and key (the
                                       * clav: gv scales its Q) */
    uint8_t model, gate, mask, acc;   /* mask: the partials still ringing (struck); bit 0 the voice (plucked) */
    union {
        struct {
            keys_mode_t m[4];         /* the fundamental, then three partials */
            float g, tg;              /* pickup drive now, target */
            float tn, ttn;            /* TONE now, target */
        } s;
        struct {
            float ph, inc;            /* the string's phase and increment */
            float s1, s2;             /* the low-pass's states */
            float gc, q, tq;          /* its corner (tan form) now; damping 1 / Q now, target */
            float tn, ttn;            /* the pickup blend now, target */
            float fcs, snap, e;       /* the sustained corner (Hz), the pluck's snap depth, its envelope */
            float a, ar;              /* the string's level, its per-sample decay */
            float at;                 /* the pluck's onset (0 -> 1 in about a millisecond: a pulse would click) */
        } p;
    } u;
} keys_t;

typedef char grv_keys_fits[sizeof(keys_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

/* a struck model: its partials, the fundamental's decay, the pickup, the hammer */
typedef struct {
    float ratio[3], lvl[3], dec[3];   /* the partials: ratio to f0, strike level at BELL 50 %, T60 (s, at C4) */
    float t60;                        /* the fundamental's T60 at C4 (s) at DECAY 50 % */
    float c[4];                       /* the pickup's harmonics 2..5 at full drive and TONE 50 % (of the fund.) */
    float gfloor, gspan;              /* pickup drive at BARK 0; what full BARK at full velocity adds */
    float hc;                         /* the hammer's corner at HAMMER 0, in harmonics of f0 */
    float level;
} keys_model_t;

static const keys_model_t grv_keys_models[KEYS_MODELS] = {
    /* TINE: the tine's bell partials, an even-rich pickup that barks on a hard hit */
    {{4.21f, 7.13f, 12.6f}, {0.38f, 0.22f, 0.12f}, {0.80f, 0.22f, 0.05f}, 5.0f,
     {0.60f, 0.18f, 0.15f, 0.06f}, 0.16f, 0.84f, 1.6f, 0.30f},
    /* REED: a reed's cantilever partials, an odd-rich pickup, nasal even when soft */
    {{6.27f, 17.55f, 34.4f}, {0.28f, 0.10f, 0.04f}, {0.35f, 0.08f, 0.025f}, 3.2f,
     {0.30f, 0.45f, 0.08f, 0.20f}, 0.42f, 0.58f, 2.0f, 0.30f},
    /* CLAV: plucked (its own path; the table's level only) */
    {{1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, {0.1f, 0.1f, 0.1f}, 1.4f,
     {0.0f, 0.0f, 0.0f, 0.0f}, 0.0f, 0.0f, 3.0f, 0.20f},
    /* TOY: struck rods, an octave partial and two bell partials, a nearly clean pickup */
    {{2.0f, 5.40f, 8.93f}, {0.30f, 0.20f, 0.09f}, {1.4f, 0.35f, 0.09f}, 3.0f,
     {0.24f, 0.09f, 0.03f, 0.0f}, 0.20f, 0.50f, 2.4f, 0.30f},
};

/* the clav's two pickups: where they sit (a fraction of the string: the comb each one hears), and the gain that
 * evens them out (sin(pi p) ^ -0.8 for the warm one; the bright one, a narrow pulse, ^ -0.5: its peak stays put) */
#define KEYS_PU_WARM 0.23f
#define KEYS_PU_BRIGHT 0.085f
#define KEYS_PU_WARM_G 1.392f
#define KEYS_PU_BRIGHT_G 1.95f
#define KEYS_SNAP_MS 30.0f            /* the clav's pluck snap: time constant */
#define KEYS_PEAK 0.80f               /* the normalisation's ceiling for a voice */

static const char *const grv_keys_names[KEYS_MODELS] = {"TINE", "REED", "CLAV", "TOY"};

const param_def_t KEYS_PARAMS[KEYS_NPARAMS] = {
    {"MODEL", 0, KEYS_MODELS - 1, KEYS_TINE, PF_ENUM, PC_LIN, 0, 0, grv_keys_names, 0.0f, 0.0f},
    {"TONE", 0, 100, 40, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},       /* pickup: mellow .. bright (clav: blend) */
    {"BARK", 0, 100, 30, PF_PCT, PC_LIN, 71, 0, 0, 0.0f, 1.0f},       /* pickup drive (clav: its bite) */
    {"HAMMER", 0, 100, 35, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},      /* strike hardness: attack brightness */
    {"BELL", 0, 100, 45, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* tine / bell partials (clav: snap) */
    {"DECAY", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},       /* x0.25 .. x4 the model's own decay */
    {"RELEAS", 0, 127, 61, PF_MS, PC_EXP, 0, 0, 0, 15.0f, 2000.0f},   /* the damper at note-off (T60) */
    {"TREM", 0, 100, 25, PF_PCT, PC_LIN, 92, 0, 0, 0.0f, 1.0f},       /* tremolo depth */
    {"T RATE", 0, 127, 88, PF_HZ, PC_EXP, 0, 0, 0, 0.5f, 12.0f},      /* tremolo rate */
    {"KEYTRK", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},      /* how far brightness follows the key */
    {"VEL", 0, 100, 70, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* how much velocity changes the timbre */
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
};

/* the tremolo's phase, shared by every KEYS voice (a new note joins the one that sounds: the chord moves as one,
 * like the instrument's own tremolo). Written by the render only (every KEYS track renders in one group: the split
 * keeps them on one core); a torn read would be one stale float */
static float grv_keys_tph;

void keys_register(void)
{
    params_register(PG_ENGINE, ENG_KEYS, KEYS_PARAMS, KEYS_NPARAMS);
    grv_keys_tph = 0.0f;              /* a fresh machine: the tremolo from its start */
}

static float fraw(const engine_note_t *n, uint32_t id)
{
    return n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
}
static float fpar(const engine_note_t *n, uint32_t id) { return params_physf(&KEYS_PARAMS[id], fraw(n, id)); }
static float ipar(const engine_note_t *n, uint32_t id)
{
    return params_phys(&KEYS_PARAMS[id], params_clamp(&KEYS_PARAMS[id], n->get(n->ctx, PID_ENGINE + id)));
}

/* the pickup's harmonic weights (2..5) for a drive and a TONE: TONE moves the pickup off the tine's centre, which
 * trades odd harmonics for even ones; the drive's power per harmonic is what a polynomial pickup gives a sine
 * (harmonic k of the fundamental at amplitude A comes in at (gA)^(k-1)), so the bark fades as the note does. A
 * harmonic over 18 kHz is left out (no aliasing at the top) */
static void harm_w(const keys_model_t *M, float g, float tone, float f0, float *e)
{
    float ev = 0.3f + 1.4f * tone, od = 0.8f + 0.4f * tone, gk = g;
    uint32_t k;
    for (k = 0; k < 4u; k++) {
        float w = M->c[k] * (k & 1u ? od : ev) * gk;
        e[k] = (float)(k + 2u) * f0 < 18000.0f ? fm_minf(w, 0.70f) : 0.0f;
        gk *= g;
    }
}

/* how loud the partials are heard for a TONE: a pickup moved off centre hears more of the tine's higher modes */
static float bell_w(float tone) { return 0.4f + 1.2f * tone; }

/* a partial at f Hz ringing for t60 s, struck to amplitude amp: the rotation r e^jw, normalised so that its
 * magnitude is r to float precision (fm_sinf's error would otherwise grow or shrink a 40 s ring) */
static void mode_set(keys_mode_t *m, float f, float t60, float amp)
{
    float w = FM_TWO_PI * f * (1.0f / GROOVE_SR), cw = fm_cosf(w), sw = fm_sinf(w);
    float r = dsp_t60(t60 * 1000.0f) / fm_sqrtf(cw * cw + sw * sw);
    m->kr = r * cw;
    m->ki = r * sw;
    m->c = amp;                       /* the phasor's imaginary part is the output: it starts at 0 (no click) */
    m->s = 0.0f;
}

static void keys_on(void *vv, const engine_note_t *n)
{
    keys_t *v = (keys_t *)vv;
    uint32_t model = (uint32_t)params_clamp(&KEYS_PARAMS[KEYS_MODEL], n->get(n->ctx, PID_ENGINE + KEYS_MODEL)), k;
    const keys_model_t *M = &grv_keys_models[model];
    float p = (float)n->note + 12.0f * ipar(n, KEYS_OCT), vel, vt, kt, oc, kfac, hard, dmul, bell, tone, bark;
    while (p > 108.0f)                /* the playable range: A0 .. C8 (OCT folds by octaves) */
        p -= 12.0f;
    while (p < 21.0f)
        p += 12.0f;
    v->model = (uint8_t)model;
    v->gate = 1;
    v->acc = n->accent;
    v->f0 = 440.0f * fm_exp2f((p - 69.0f) * (1.0f / 12.0f));
    vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f);
    vt = 1.0f - ipar(n, KEYS_VEL) * (1.0f - vel) + (n->accent ? 0.15f : 0.0f);   /* the timbre's velocity */
    kt = ipar(n, KEYS_KEYTRK);
    oc = (p - 60.0f) * (1.0f / 12.0f);
    kfac = fm_clampf(fm_exp2f(-(1.0f - kt) * oc), 0.2f, 5.0f);   /* KEYTRK 0: a fixed corner in Hz (dark highs) */
    hard = ipar(n, KEYS_HAMMER);
    dmul = fm_exp2f(4.0f * (ipar(n, KEYS_DECAY) - 0.5f));
    bell = ipar(n, KEYS_BELL);
    tone = fpar(n, KEYS_TONE);
    bark = fpar(n, KEYS_BARK);
    v->relt = ipar(n, KEYS_RELEASE);
    v->tdep = v->ttdep = fpar(n, KEYS_TREM);
    v->tinc = fpar(n, KEYS_TRATE) * (1.0f / GROOVE_SR);
    v->tph = grv_keys_tph;
    v->lvl = M->level * (n->accent ? 1.1f : 1.0f);

    if (model == KEYS_CLAV) {
        float hc = M->hc * fm_exp2f(3.5f * hard) * fm_exp2f(1.5f * (vt - 0.75f)) * kfac;
        float t60 = fm_clampf(M->t60 * dmul * fm_exp2f(-(p - 60.0f) * (1.0f / 15.0f)), 0.1f, 12.0f);
        v->gv = 0.5f + 0.5f * fm_minf(vt, 1.0f);
        v->u.p.ph = 0.5f;             /* mid-cycle: the three saws' sum starts near its middle */
        v->u.p.inc = v->f0 * (1.0f / GROOVE_SR);
        v->u.p.s1 = v->u.p.s2 = 0.0f;
        v->u.p.fcs = fm_clampf(v->f0 * hc, 250.0f, 15000.0f);
        v->u.p.snap = bell * 5.0f * (0.5f + 0.5f * fm_minf(vt, 1.0f));
        v->u.p.e = 1.0f;
        v->u.p.gc = fm_tanf(FM_PI * fm_minf(v->u.p.fcs * (1.0f + v->u.p.snap), 0.38f * GROOVE_SR) / GROOVE_SR);
        v->u.p.q = v->u.p.tq = 1.0f / (0.55f + 2.2f * bark * v->gv);
        v->u.p.tn = v->u.p.ttn = tone;
        v->u.p.a = 1.0f;
        v->u.p.at = 0.0f;
        v->u.p.ar = dsp_t60(t60 * 1000.0f);
        v->mask = 1u;
        return;
    }

    {
        /* the hammer: a low-pass on the strike levels, its corner in harmonics: harder, faster, and (by KEYTRK)
         * following the key */
        float hc = M->hc * fm_exp2f(4.5f * hard) * fm_exp2f(1.6f * (vt - 0.75f)) * kfac;
        float t0 = fm_clampf(M->t60 * dmul * fm_exp2f(-(p - 60.0f) * (1.0f / 15.0f)), 0.2f, 40.0f);
        float dk = fm_sqrtf(dmul) * fm_minf(fm_exp2f(-(p - 60.0f) * (1.0f / 24.0f)), 1.6f), e[4], sum, gmax;
        float kd = fm_clampf(fm_sqrtf(kfac), 0.5f, 1.25f);   /* KEYTRK: the drive follows the key too */
        v->mask = 1u;
        mode_set(&v->u.s.m[0], v->f0, t0, 1.0f);
        sum = 0.0f;
        for (k = 0; k < 3u; k++) {
            float r = M->ratio[k], fk = v->f0 * r, h = r / hc;
            float amp = M->lvl[k] * 2.0f * bell / (1.0f + h * h) * fm_clampf((19000.0f - fk) * (1.0f / 4000.0f),
                                                                              0.0f, 1.0f);
            keys_mode_t *m = &v->u.s.m[k + 1u];
            if (amp > 1e-4f) {
                mode_set(m, fk, fm_clampf(M->dec[k] * dk, 0.008f, t0), amp);
                v->mask |= (uint8_t)(2u << k);
                sum += amp;
            } else {
                m->c = m->s = m->kr = m->ki = 0.0f;
            }
        }
        /* a hard hit swings the tine further past the pickup: velocity drives the bark even at BARK 0, and BARK
         * sets how far a full swing goes */
        v->gf = M->gfloor * (0.5f + 0.5f * fm_minf(vt, 1.0f)) * kd;
        v->gv = M->gspan * vt * vt * kd;
        v->u.s.g = v->u.s.tg = v->gf + v->gv * (0.25f + 0.75f * bark);
        v->u.s.tn = v->u.s.ttn = tone;
        /* the level: the sum of what can sound at once with BARK and TONE anywhere (an LFO may take them there)
         * kept under the ceiling */
        gmax = v->gf + v->gv;
        harm_w(M, gmax, 1.0f, v->f0, e);
        sum = 1.0f + e[0] + e[1] + e[2] + e[3] + sum * bell_w(1.0f);
        if (v->lvl * sum > KEYS_PEAK)
            v->lvl = KEYS_PEAK / sum;
    }
}

static void keys_off(void *vv)
{
    keys_t *v = (keys_t *)vv;
    uint32_t k;
    if (!v->gate)
        return;
    v->gate = 0;
    if (v->model == KEYS_CLAV) {      /* the felt damper: quick */
        v->u.p.ar = fm_minf(v->u.p.ar, dsp_t60(0.5f * v->relt));
        return;
    }
    /* the damper: each partial dies in RELEASE, the higher ones sooner (1 / sqrt of the ratio); never slower than
     * it was already dying */
    for (k = 0; k < 4u; k++) {
        keys_mode_t *m = &v->u.s.m[k];
        float r = fm_sqrtf(m->kr * m->kr + m->ki * m->ki), ratio, rr;
        if (!(v->mask & (1u << k)) || r <= 0.0f)
            continue;
        ratio = k ? grv_keys_models[v->model].ratio[k - 1u] : 1.0f;
        rr = dsp_t60(fm_maxf(v->relt * fm_rsqrtf(ratio), 4.0f));
        if (rr < r) {
            m->kr *= rr / r;
            m->ki *= rr / r;
        }
    }
}

void keys_control(void *vv, const engine_note_t *n)
{
    keys_t *v = (keys_t *)vv;
    float bark = fpar(n, KEYS_BARK);
    v->ttdep = fpar(n, KEYS_TREM);
    v->tinc = fpar(n, KEYS_TRATE) * (1.0f / GROOVE_SR);
    if (v->model == KEYS_CLAV) {
        v->u.p.tq = 1.0f / (0.55f + 2.2f * bark * v->gv);
        v->u.p.ttn = fpar(n, KEYS_TONE);
    } else {
        v->u.s.tg = v->gf + v->gv * (0.25f + 0.75f * bark);
        v->u.s.ttn = fpar(n, KEYS_TONE);
    }
}

/* the tremolo's gain at a phase and depth (1 at phase 0: a note starts at full level) */
static float trem_gain(float ph, float d) { return 1.0f - d * 0.5f * (1.0f - osc_sin(ph + 0.25f)); }

static int render_struck(keys_t *v, float *out, uint32_t n)
{
    const keys_model_t *M = &grv_keys_models[v->model];
    keys_mode_t *m = v->u.s.m;
    float e0[4], e1[4], fn = 1.0f / (float)n, ph1 = v->tph + v->tinc * (float)n;
    float ga = v->lvl * trem_gain(v->tph, v->tdep), gb = v->lvl * trem_gain(ph1, v->ttdep);
    float wa = bell_w(v->u.s.tn), wbe = bell_w(v->u.s.ttn);
    float e2, e3, e4, e5, d2, d3, d4, d5, gr, dg, wb, dwb;
    float c0 = m[0].c, s0 = m[0].s, kr0 = m[0].kr, ki0 = m[0].ki;
    uint32_t k, i;
    harm_w(M, v->u.s.g, v->u.s.tn, v->f0, e0);
    harm_w(M, v->u.s.tg, v->u.s.ttn, v->f0, e1);
    e2 = e0[0], e3 = e0[1], e4 = e0[2], e5 = e0[3];
    d2 = (e1[0] - e2) * fn, d3 = (e1[1] - e3) * fn, d4 = (e1[2] - e4) * fn, d5 = (e1[3] - e5) * fn;
    gr = ga, dg = (gb - ga) * fn;
    wb = wa, dwb = (wbe - wa) * fn;
    if (v->mask & 0x0Eu) {            /* the partials still ring */
        float c1 = m[1].c, s1 = m[1].s, c2 = m[2].c, s2 = m[2].s, c3 = m[3].c, s3 = m[3].s;
        float kr1 = m[1].kr, ki1 = m[1].ki, kr2 = m[2].kr, ki2 = m[2].ki, kr3 = m[3].kr, ki3 = m[3].ki;
        for (i = 0; i < n; i++) {
            float t, a, b, pq, h;
            t = kr0 * c0 - ki0 * s0, s0 = ki0 * c0 + kr0 * s0, c0 = t;
            t = kr1 * c1 - ki1 * s1, s1 = ki1 * c1 + kr1 * s1, c1 = t;
            t = kr2 * c2 - ki2 * s2, s2 = ki2 * c2 + kr2 * s2, c2 = t;
            t = kr3 * c3 - ki3 * s3, s3 = ki3 * c3 + kr3 * s3, c3 = t;
            e2 += d2, e3 += d3, e4 += d4, e5 += d5, gr += dg, wb += dwb;
            a = c0 * c0, b = s0 * s0, pq = c0 * s0;
            /* Im z^2 .. Im z^5 of the fundamental's phasor: its harmonics at A^k, all starting from 0 */
            h = e2 * 2.0f * pq + e3 * s0 * (3.0f * a - b) + e4 * 4.0f * pq * (a - b)
                + e5 * s0 * (5.0f * a * a - 10.0f * a * b + b * b);
            out[i] += gr * (s0 + h + wb * (s1 + s2 + s3));
        }
        m[1].c = c1, m[1].s = s1, m[2].c = c2, m[2].s = s2, m[3].c = c3, m[3].s = s3;
    } else {
        for (i = 0; i < n; i++) {
            float t, a, b, pq, h;
            t = kr0 * c0 - ki0 * s0, s0 = ki0 * c0 + kr0 * s0, c0 = t;
            e2 += d2, e3 += d3, e4 += d4, e5 += d5, gr += dg;
            a = c0 * c0, b = s0 * s0, pq = c0 * s0;
            h = e2 * 2.0f * pq + e3 * s0 * (3.0f * a - b) + e4 * 4.0f * pq * (a - b)
                + e5 * s0 * (5.0f * a * a - 10.0f * a * b + b * b);
            out[i] += gr * (s0 + h);
        }
    }
    m[0].c = c0, m[0].s = s0;
    for (k = 0; k < 4u; k++)          /* a partial under -120 dB is gone: no denormal tail, less work */
        if ((v->mask & (1u << k)) && m[k].c * m[k].c + m[k].s * m[k].s < 1e-12f) {
            v->mask &= (uint8_t)~(1u << k);
            m[k].c = m[k].s = m[k].kr = m[k].ki = 0.0f;
        }
    if (!(v->mask & 1u))              /* the fundamental is the note: once it is gone, so is the voice */
        v->mask = 0;
    v->u.s.g = v->u.s.tg;
    v->u.s.tn = v->u.s.ttn;
    return v->mask != 0;
}

static int render_plucked(keys_t *v, float *out, uint32_t n)
{
    float fn = 1.0f / (float)n, ph1 = v->tph + v->tinc * (float)n;
    float ga = v->lvl * trem_gain(v->tph, v->tdep), gb = v->lvl * trem_gain(ph1, v->ttdep);
    float ph = v->u.p.ph, inc = v->u.p.inc, inv = 1.0f / inc, s1 = v->u.p.s1, s2 = v->u.p.s2;
    float a = v->u.p.a, ar = v->u.p.ar, at = v->u.p.at, e1 = v->u.p.e * fm_expf(-(float)n / (KEYS_SNAP_MS * 0.001f * GROOVE_SR));
    /* the corner: the snap's at the pluck, then a little darker as the string dies (high harmonics go first) */
    float fc = fm_minf(v->u.p.fcs * (0.55f + 0.45f * a) * (1.0f + v->u.p.snap * e1), 0.38f * GROOVE_SR);
    float g0 = v->u.p.gc, g1 = fm_tanf(FM_PI * fc / GROOVE_SR), q0 = v->u.p.q, q1 = v->u.p.tq;
    float h0 = 1.0f / (1.0f + g0 * (g0 + q0)), h1 = 1.0f / (1.0f + g1 * (g1 + q1));
    float g = g0, dgc = (g1 - g0) * fn, q = q0, dq = (q1 - q0) * fn, h = h0, dh = (h1 - h0) * fn;
    /* the resonance lifts the harmonics at the corner: take back what Q adds, so BARK is bite, not level */
    float tn = v->u.p.tn, dtn = (v->u.p.ttn - tn) * fn, gr = ga * fm_sqrtf(q0), dg = (gb * fm_sqrtf(q1) - gr) * fn;
    float peak = 0.0f;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float x, t1, t2, sa, sw, sb, gw, gbr, v1, v2, v3;
        ph = osc_wrap(ph + inc);
        tn += dtn, g += dgc, q += dq, h += dh, gr += dg;
        t1 = osc_wrap(ph - KEYS_PU_WARM + 1.0f);
        t2 = osc_wrap(ph - KEYS_PU_BRIGHT + 1.0f);
        sa = 2.0f * ph - 1.0f - osc_blep(ph, inc, inv);
        sw = 2.0f * t1 - 1.0f - osc_blep(t1, inc, inv);
        sb = 2.0f * t2 - 1.0f - osc_blep(t2, inc, inv);
        gw = (1.0f - tn) * KEYS_PU_WARM_G;
        gbr = tn * KEYS_PU_BRIGHT_G;
        /* each pickup is a pulse as wide as its place on the string (saw - delayed saw): the comb it hears */
        x = a * at * ((gw + gbr) * sa - gw * sw - gbr * sb);
        a *= ar;
        at += 0.04f * (1.0f - at);
        v3 = x - s2;                  /* trapezoidal SVF, low-pass out */
        v1 = h * (s1 + g * v3);
        v2 = s2 + g * v1;
        s1 = 2.0f * v1 - s1;
        s2 = 2.0f * v2 - s2;
        x = gr * v2;
        out[i] += x;
        peak = fm_maxf(peak, fm_fabsf(x));
    }
    v->u.p.ph = ph;
    v->u.p.s1 = fm_flush(s1);
    v->u.p.s2 = fm_flush(s2);
    v->u.p.a = a;
    v->u.p.at = at;
    v->u.p.e = fm_flush(e1);
    v->u.p.gc = g1;
    v->u.p.q = q1;
    v->u.p.tn = v->u.p.ttn;
    if (a < 1e-5f && peak < 1e-5f) {
        v->mask = 0;
        return 0;
    }
    return 1;
}

static int keys_render(void *vv, float *out, uint32_t n)
{
    keys_t *v = (keys_t *)vv;
    int alive;
    if (!v->mask || !n)
        return v->mask != 0;
    alive = v->model == KEYS_CLAV ? render_plucked(v, out, n) : render_struck(v, out, n);
    v->tph += v->tinc * (float)n;
    v->tph -= fm_floorf(v->tph);
    v->tdep = v->ttdep;
    grv_keys_tph = v->tph;
    return alive;
}

const engine_ops_t KEYS_OPS = {"KEYS", keys_on, keys_off, keys_render};
