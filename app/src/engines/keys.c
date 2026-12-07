/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KEYS engine (keys.h). Struck models: the fundamental is a unit phasor (z *= e^jw: exact pitch, no table)
 * times a decaying amplitude, and the pickup's harmonics are made from it by the sine recurrence (sin k th =
 * 2 cos th sin (k-1) th - sin (k-2) th: two operations a harmonic, band-limited, no DC), each at its own weight; the
 * strike's partials are damped rotating phasors (z *= r e^jw: pitch and decay in one complex multiply, dropped
 * under -120 dB, so no denormals). Per block: each harmonic's weight in dB from the model's pickup table (soft,
 * full bark), the drive (velocity and BARK), TONE's tilt and how far the note has decayed (a^p: the bark fades as
 * the note does), ramped across the block. Once the partials have rung out only the fundamental and its harmonics
 * run. Plucked model: three polyBLEP saws (two pulses, the pickups' combs) into a trapezoidal low-pass whose corner
 * snaps at the pluck and follows the decay. */
#include "keys.h"
#include "osc.h"
#include "dsp_kit.h"

typedef struct { float c, s, kr, ki; } keys_mode_t;   /* a partial: its phasor and its rotation */

#define KEYS_NH 8u                    /* harmonics 2..9 at most (REED) */
#define KEYS_NP 3u                    /* strike partials at most (TOY) */

typedef struct {
    float tph, tinc, tdep, ttdep;     /* tremolo: phase (cycles), increment, depth now and target */
    float lvl;                        /* output level (the normalisation; the chain sets the loudness) */
    float relt;                       /* the damper's T60 (ms) */
    float f0;                         /* pitch (Hz) */
    float gf, gv;                     /* the pickup's drive at BARK 0, and what BARK adds, at this velocity and key
                                       * (the clav: gv scales its Q) */
    uint8_t model, gate, mask, rsh;   /* mask: bit 0 the fundamental (plucked: the voice), bits 1..3 the partials;
                                       * rsh: the voice's rate (engine.h) */
    union {
        struct {
            float c, s, kr, ki;       /* the fundamental's unit phasor and its rotation (magnitude 1) */
            float a, ar;              /* its amplitude and per-sample decay */
            keys_mode_t m[KEYS_NP];   /* the strike's partials */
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
            float sms;                /* the snap's time constant (ms): KEYS_SNAP_MS x RING */
        } p;
    } u;
} keys_t;

typedef char grv_keys_fits[sizeof(keys_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

/* a struck model. The pickup: harmonic k (2..nh+1) of the fundamental at lo[k] dB soft, hi[k] dB at full drive (in
 * between by the drive, in dB), fading as a^p[k] while the note decays. The strike: partials at ratio[] of f0,
 * lvl[] at BELL 50 %, T60 dec[] (s, at C4), under the hammer's low-pass (corner hc harmonics at the defaults) */
typedef struct {
    uint8_t nh, np;                   /* harmonics, partials */
    float lo[KEYS_NH], hi[KEYS_NH], p[KEYS_NH];
    float ratio[KEYS_NP], lvl[KEYS_NP], dec[KEYS_NP];
    float t60;                        /* the fundamental's T60 at C4 (s) at DECAY 50 % */
    float hc;                         /* the hammer's corner, in harmonics of f0, at HAMMER 35 % and a firm hit */
    float bark;                       /* what BARK and velocity do to the partials (TOY: the clang), 0: nothing */
    float level;
} keys_model_t;

static const keys_model_t grv_keys_models[KEYS_MODELS] = {
    /* TINE: a round near-sine with a strong 2nd harmonic (the pickup sits off the tine's centre: asymmetric), odd
     * and upper harmonics only when hit hard (the bark), fading fast as the swing narrows; a bell ping at a slightly
     * stretched 7th and a short tick at the strike; a long sustain */
    {5, 2, {-12.0f, -34.0f, -36.0f, -48.0f, -52.0f}, {-3.0f, -6.0f, -9.0f, -13.0f, -17.0f},
     {0.3f, 1.0f, 1.5f, 2.0f, 2.5f}, {6.96f, 14.2f}, {0.80f, 0.40f}, {0.22f, 0.035f}, 6.5f, 10.0f, 0.0f, 0.30f},
    /* REED: odd-rich (a square-ish, hollow, nasal tone) even when soft; a hard hit brightens it sharply (the upper
     * odd harmonics come up by 12-15 dB: the growl); the reed's first bending mode as a clank; a fast first decay
     * (an in-phase body partial that dies in a quarter second) over a shorter sustain */
    {8, 2, {-24.0f, -9.0f, -32.0f, -18.0f, -40.0f, -28.0f, -46.0f, -36.0f},
     {-13.0f, -4.0f, -15.0f, -5.5f, -18.0f, -8.0f, -21.0f, -11.0f},
     {0.2f, 0.25f, 0.3f, 0.35f, 0.4f, 0.45f, 0.5f, 0.55f}, {1.0f, 6.27f}, {0.70f, 0.30f}, {0.28f, 0.05f}, 2.8f, 9.0f,
     0.0f, 0.30f},
    /* CLAV: plucked (its own path; the table's level only) */
    {0, 0, {0.0f}, {0.0f}, {0.0f}, {1.0f}, {0.0f}, {0.1f}, 1.4f, 3.0f, 0.0f, 0.20f},
    /* TOY: struck metal bars: no harmonics, a bar's own modes (x2.756, x5.404: clearly not harmonics) bright and
     * short, a twin a few cents sharp (the clang's slow beat), a short ring with almost no body */
    {0, 3, {0.0f}, {0.0f}, {0.0f}, {1.0035f, 2.756f, 5.404f}, {0.45f, 1.0f, 0.70f}, {0.80f, 0.45f, 0.20f}, 1.1f, 16.0f,
     0.5f, 0.34f},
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
    /* RING (0.5.0, where RELEASE was: its default byte, 61, is the model's own ring, so the stock sound set keeps its
     * bytes: seq/sset.h SSET_BASE): the strike's partials (the clav: its snap) x1/8 at 0 .. x16 at the top */
    {"RING", 0, 127, 61, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"TREM", 0, 100, 25, PF_PCT, PC_LIN, 92, 0, 0, 0.0f, 1.0f},       /* tremolo depth */
    {"T RATE", 0, 127, 88, PF_HZ, PC_EXP, 0, 0, 0, 0.1f, 24.48793f},  /* tremolo rate (4.5 Hz: to a flutter) */
    {"KEYTRK", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},      /* how far brightness follows the key */
    {"VEL", 0, 100, 70, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* how much velocity changes the timbre */
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
};

/* RELEASE until 0.5.0, the damper at note-off (T60, 157 ms at its default): the amp REL is the release now, the
 * damper this time scaled by it (engine.h engine_rel_q); an old project's value is read through this (core.c) */
const param_def_t KEYS_DAMP_OLD = {"RELEASE", 0, 127, 61, PF_MS, PC_EXP, 0, 0, 0, 3.0f, 11410.18f};

/* RING's factor on the strike's rings: 1 at its default (exactly: the model as it was), x1/8 at 0, x16 at 127 */
static float ring_of(int32_t raw)
{
    int32_t d = KEYS_PARAMS[KEYS_RING].def;
    if (raw == d)
        return 1.0f;
    return raw < d ? fm_exp2f(-3.0f * (float)(d - raw) / (float)d) : fm_exp2f(4.0f * (float)(raw - d) / (float)(127 - d));
}

/* the tremolo's phase, shared by every KEYS voice (a new note joins the one that sounds: the chord moves as one,
 * like the instrument's own tremolo). Written by the render only (every KEYS track renders in one group: the split
 * keeps them on one core); a torn read would be one stale float */
static float grv_keys_tph;
static float grv_keys_peak[KEYS_MODELS];   /* each model's loudest harmonic sum (harm_peak; 0: not worked out yet) */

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

/* the pickup's harmonic weights (harmonics 2..nh+1, of the fundamental) for a drive, a TONE and how far the note
 * has decayed (adb, dB): the drive moves each harmonic from its soft level to its full-bark level, TONE tilts the
 * series (1.2 dB a harmonic about 40 %: the pickup moved off centre hears more of the upper ones), and each fades
 * as a^p as the note dies (a narrower swing, a cleaner pickup). Harmonic k never passes 2 / k of the fundamental
 * (a saw's slope: bright, never a buzz past it, whatever the knobs). A harmonic over 14 kHz fades out by 18 kHz
 * (no aliasing at the top; at a voice's lower rate the same shares of it: top 18 kHz / 2^rsh, iw 2^rsh / 4 kHz) */
static const float KEYS_HCAP[KEYS_NH] = {0.9f, 2.0f / 3.0f, 2.0f / 4.0f, 2.0f / 5.0f, 2.0f / 6.0f, 2.0f / 7.0f,
                                         2.0f / 8.0f, 2.0f / 9.0f};   /* min(2 / k, 0.9), k = 2..9 */

static float harm_tilt(const keys_model_t *M, float g, float tl, float adb, float f0, float top, float iw, float *w)
{
    float sum = 0.0f;
    uint32_t k;
    g = fm_minf(g, 1.0f);
    for (k = 0; k < M->nh; k++) {
        float h = (float)(k + 2u);
        float db = M->lo[k] + g * (M->hi[k] - M->lo[k]) + tl * (h - 1.0f) + M->p[k] * adb;
        w[k] = fm_minf(fm_db2lin(fm_maxf(db, -200.0f)), KEYS_HCAP[k])
               * fm_clampf((top - h * f0) * iw, 0.0f, 1.0f);
        sum += w[k];
    }
    return sum;
}

/* TONE widened (osc.h, 2026-12-02): 40 % flat as ever, the ends -1.4 .. +2.9 dB a harmonic, under the caps. Past the
 * old top (100 % then: +0.72 dB a harmonic) the weights are held to that tilt's sum: brighter, not louder (the
 * level's guard, worked out at the old top, stays true) */
static void harm_w(const keys_model_t *M, float g, float tone, float adb, float f0, float top, float iw, float *w)
{
    float tw = osc_wide_u(tone, 0.4f, 3.0f, 3.0f), s = harm_tilt(M, g, 1.2f * (tw - 0.4f), adb, f0, top, iw, w);
    if (tw > 1.0f) {
        float w1[KEYS_NH], s1 = harm_tilt(M, g, 1.2f * (1.0f - 0.4f), adb, f0, top, iw, w1);
        uint32_t k;
        if (s > s1)
            for (k = 0; k < M->nh; k++)
                w[k] *= s1 / s;
    }
}

/* how loud the strike's partials are heard for a TONE and a drive: TONE as for the harmonics; the drive only where
 * the model says (TOY: a harder strike clangs more) */
static float part_w(const keys_model_t *M, float tone, float g)
{
    return (0.55f + 0.9f * tone) * (1.0f + M->bark * (fm_minf(g, 1.0f) - 0.3f));
}

/* BARK widened (osc.h) for the struck models: 30 % as ever, 0 % a little cleaner, full bark reached by about 70 %
 * (the drive is held at full bark: harm_w). The clav's BARK (its filter's Q) stays as it was */
static float keys_bark(float b) { return osc_wide_u(b, 0.3f, 1.0f, 1.5f); }

/* the peak of the fundamental with its harmonics at weights w (all sines: they start together, so this is the
 * waveform's own peak, sampled at 96 phases plus a margin for between them) */
static float harm_peak(const float *w, uint32_t nh)
{
    float pk = 1.0f;
    uint32_t j, k;
    for (j = 0; j < 96u; j++) {
        float th = FM_TWO_PI * ((float)j + 0.5f) * (1.0f / 96.0f), c2 = 2.0f * fm_cosf(th), xm = 0.0f;
        float x = fm_sinf(th), y = x;
        for (k = 0; k < nh; k++) {
            float xn = c2 * x - xm;
            xm = x;
            x = xn;
            y += w[k] * xn;
        }
        pk = fm_maxf(pk, fm_fabsf(y));
    }
    return pk * 1.08f;
}

/* a partial at f Hz ringing for t60 s, struck to amplitude amp: the rotation r e^jw, normalised so that its
 * magnitude is r to float precision (fm_sinf's error would otherwise grow or shrink a 40 s ring) */
static void mode_set(keys_mode_t *m, float f, float t60, float amp, const engine_note_t *n)
{
    float w = FM_TWO_PI * f * n->dt, cw = fm_cosf(w), sw = fm_sinf(w);
    float r = dsp_t60(t60 * 1000.0f, n->sr) / fm_sqrtf(cw * cw + sw * sw);
    m->kr = r * cw;
    m->ki = r * sw;
    m->c = amp;                       /* the phasor's imaginary part is the output: it starts at 0 (no click) */
    m->s = 0.0f;
}

/* the note's pitch in semitones: note + OCT octaves folded into A0 .. C8, then the track's tuning on top */
static float keys_note(const engine_note_t *n)
{
    float p = (float)n->note + 12.0f * ipar(n, KEYS_OCT);
    while (p > 108.0f)                /* the playable range: A0 .. C8 (OCT folds by octaves) */
        p -= 12.0f;
    while (p < 21.0f)
        p += 12.0f;
    return p + n->pitch;
}

static void keys_on(void *vv, const engine_note_t *n)
{
    keys_t *v = (keys_t *)vv;
    uint32_t model = (uint32_t)params_clamp(&KEYS_PARAMS[KEYS_MODEL], n->get(n->ctx, PID_ENGINE + KEYS_MODEL)), k;
    const keys_model_t *M = &grv_keys_models[model];
    float p = keys_note(n), vel, vt, kt, oc, kfac, hard, hw, dmul, bell, tone, bark;
    float sc = (float)(1u << n->rsh);   /* the partials' Nyquist guard at the voice's rate */
    float ring = ring_of(params_clamp(&KEYS_PARAMS[KEYS_RING], n->get(n->ctx, PID_ENGINE + KEYS_RING)));
    v->model = (uint8_t)model;
    v->gate = 1;
    v->rsh = (uint8_t)n->rsh;
    v->f0 = 440.0f * fm_exp2f((p - 69.0f) * (1.0f / 12.0f));
    vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f);
    vt = 1.0f - ipar(n, KEYS_VEL) * (1.0f - vel) + (n->accent ? 0.15f : 0.0f);   /* the timbre's velocity */
    kt = ipar(n, KEYS_KEYTRK);
    oc = (p - 60.0f) * (1.0f / 12.0f);
    kfac = fm_clampf(fm_exp2f(-(1.0f - kt) * oc), 0.2f, 5.0f);   /* KEYTRK 0: a fixed corner in Hz (dark highs) */
    hard = ipar(n, KEYS_HAMMER);
    hw = osc_wide_u(hard, 0.35f, 1.0f, 1.5f);   /* HAMMER widened (osc.h): the corner x1/4 .. x30, the swing */
    dmul = fm_exp2f(4.0f * (ipar(n, KEYS_DECAY) - 0.5f));
    bell = osc_wide_u(ipar(n, KEYS_BELL), 0.45f, 0.0f, 1.5f);   /* (widened: osc.h; x1.8 at 100 %) */
    tone = fpar(n, KEYS_TONE);
    bark = fpar(n, KEYS_BARK);
    v->relt = params_phys(&KEYS_DAMP_OLD, KEYS_DAMP_OLD.def) * engine_rel_q(n, ENG_KEYS);   /* (the note-off's damper) */
    v->tdep = v->ttdep = fpar(n, KEYS_TREM);
    v->tinc = fpar(n, KEYS_TRATE) * n->dt;
    v->tph = grv_keys_tph;
    v->lvl = M->level * (n->accent ? 1.1f : 1.0f);

    if (model == KEYS_CLAV) {
        /* (the clav's HAMMER widened upward only: its soft end already closes the string to its fundamental) */
        float hc = M->hc * fm_exp2f(3.5f * (hard > 0.35f ? hw : hard)) * fm_exp2f(1.5f * (vt - 0.75f)) * kfac;
        float t60 = fm_clampf(M->t60 * dmul * fm_exp2f(-(p - 60.0f) * (1.0f / 15.0f)), 0.1f, 12.0f);
        v->gv = 0.5f + 0.5f * fm_minf(vt, 1.0f);
        v->u.p.ph = 0.5f;             /* mid-cycle: the three saws' sum starts near its middle */
        v->u.p.inc = v->f0 * n->dt;
        v->u.p.s1 = v->u.p.s2 = 0.0f;
        v->u.p.fcs = fm_clampf(v->f0 * hc, 250.0f, 15000.0f);
        v->u.p.snap = bell * 5.0f * (0.5f + 0.5f * fm_minf(vt, 1.0f));
        v->u.p.e = 1.0f;
        v->u.p.sms = KEYS_SNAP_MS * ring;
        v->u.p.gc = fm_tanf(FM_PI * fm_minf(v->u.p.fcs * (1.0f + v->u.p.snap), 0.38f * n->sr) / n->sr);
        v->u.p.q = v->u.p.tq = 1.0f / (0.55f + 2.2f * bark * v->gv);
        v->u.p.tn = v->u.p.ttn = tone;
        v->u.p.a = 1.0f;
        v->u.p.at = 0.0f;
        v->u.p.ar = dsp_t60(t60 * 1000.0f, n->sr);
        v->mask = 1u;
        return;
    }

    {
        /* the hammer: a low-pass on the strike levels, its corner in harmonics: harder, faster, and (by KEYTRK)
         * following the key */
        float hc = M->hc * fm_exp2f(3.0f * (hw - 0.35f)) * fm_exp2f(1.6f * (vt - 0.85f)) * kfac;
        float t0 = fm_clampf(M->t60 * dmul * fm_exp2f(-(p - 60.0f) * (1.0f / 15.0f)), 0.35f, 40.0f);
        float dk = fm_sqrtf(dmul) * fm_minf(fm_exp2f(-(p - 60.0f) * (1.0f / 24.0f)), 1.6f), w[KEYS_NH], sum;
        float kd = fm_clampf(fm_sqrtf(kfac), 0.5f, 1.25f);   /* KEYTRK: the drive follows the key too */
        float wn = FM_TWO_PI * v->f0 * n->dt, cw = fm_cosf(wn), sw = fm_sinf(wn);
        float nrm = 1.0f / fm_sqrtf(cw * cw + sw * sw), vt2 = fm_minf(vt, 1.15f);
        v->u.s.c = 1.0f;              /* the output is the imaginary part: it starts at 0 (no click) */
        v->u.s.s = 0.0f;
        v->u.s.kr = cw * nrm;
        v->u.s.ki = sw * nrm;
        v->u.s.a = 1.0f;
        v->u.s.ar = dsp_t60(t0 * 1000.0f, n->sr);
        v->mask = 1u;
        sum = 0.0f;
        for (k = 0; k < KEYS_NP; k++) {
            keys_mode_t *m = &v->u.s.m[k];
            float r = M->ratio[k], fk = v->f0 * r, h = r / hc, amp = 0.0f;
            if (k < M->np)
                amp = M->lvl[k] * 2.0f * bell / (1.0f + h * h)
                      * fm_clampf((19000.0f / sc - fk) * (sc * (1.0f / 4000.0f)), 0.0f, 1.0f);
            if (amp > 1e-4f) {
                mode_set(m, fk, fm_clampf(M->dec[k] * dk * ring, 0.008f, t0), amp, n);
                v->mask |= (uint8_t)(2u << k);
                sum += amp;
            } else {
                m->c = m->s = m->kr = m->ki = 0.0f;
            }
        }
        /* a hard hit swings the tine (the reed) further past the pickup: velocity drives the bark even at BARK 0,
         * and BARK sets how far a full swing goes; a harder hammer swings it further too */
        vt2 *= vt2 * kd * (0.8f + 0.6f * hw);
        v->gf = 0.55f * vt2;
        v->gv = 0.45f * vt2;
        v->u.s.g = v->u.s.tg = v->gf + v->gv * keys_bark(bark);
        v->u.s.tn = v->u.s.ttn = tone;
        /* the level: the loudest the model can be with the hardest hit and BARK and TONE anywhere (an LFO may take
         * them there), kept under the ceiling; the same at every velocity (the chain's velocity sets the loudness).
         * The partials count at 0.7 of their sum: they start from 0 at unrelated frequencies and decay, so their
         * peaks never line up (the unit test's loudest voice anywhere checks it) */
        if (grv_keys_peak[model] <= 0.0f) {   /* (the model's own figure: worked out at its first note, 0.2.13;
                                               * every note-on ran its 96 phases x 8 harmonics before: half of a
                                               * warm note-on's 23 per mille) */
            harm_tilt(M, 1.0f, 1.2f * (1.0f - 0.4f), 0.0f, 0.0f, 18000.0f, 1.0f / 4000.0f, w);   /* (TONE's old top) */
            grv_keys_peak[model] = harm_peak(w, M->nh);
        }
        sum = grv_keys_peak[model] + 0.7f * sum * part_w(M, 1.0f, 1.0f);
        if (v->lvl * sum > KEYS_PEAK)
            v->lvl = KEYS_PEAK / sum;
    }
}

static void keys_off(void *vv)
{
    keys_t *v = (keys_t *)vv;
    float sr = ENGINE_SR[v->rsh < ENGINE_RATES ? v->rsh : 0u];
    uint32_t k;
    if (!v->gate)
        return;
    v->gate = 0;
    if (v->model == KEYS_CLAV) {      /* the felt damper: quick */
        v->u.p.ar = fm_minf(v->u.p.ar, dsp_t60(0.5f * v->relt, sr));
        return;
    }
    /* the damper: the note dies in RELEASE, the partials sooner (1 / sqrt of the ratio); never slower than it was
     * already dying */
    v->u.s.ar = fm_minf(v->u.s.ar, dsp_t60(fm_maxf(v->relt, 4.0f), sr));
    for (k = 0; k < KEYS_NP; k++) {
        keys_mode_t *m = &v->u.s.m[k];
        float r = fm_sqrtf(m->kr * m->kr + m->ki * m->ki), rr;
        if (!(v->mask & (2u << k)) || r <= 0.0f)
            continue;
        rr = dsp_t60(fm_maxf(v->relt * fm_rsqrtf(grv_keys_models[v->model].ratio[k]), 4.0f), sr);
        if (rr < r) {
            m->kr *= rr / r;
            m->ki *= rr / r;
        }
    }
}

/* a new pitch under a held note (the track's PITCH / FINE moved, an LFO on them): the fundamental's rotation and
 * the partials' (their decay kept: the damper's too) at the new frequency, phase continuous; a partial pushed past
 * the top goes (no aliasing). The clav: its increment and its corner */
static void keys_retune(keys_t *v, float f0, const engine_note_t *n)
{
    float ratio = f0 / v->f0, wn, cw, sw, nrm;
    uint32_t k;
    v->f0 = f0;
    if (v->model == KEYS_CLAV) {
        v->u.p.inc = f0 * n->dt;
        v->u.p.fcs = fm_clampf(v->u.p.fcs * ratio, 250.0f, 15000.0f);
        return;
    }
    wn = FM_TWO_PI * f0 * n->dt;
    cw = fm_cosf(wn);
    sw = fm_sinf(wn);
    nrm = 1.0f / fm_sqrtf(cw * cw + sw * sw);
    v->u.s.kr = cw * nrm;
    v->u.s.ki = sw * nrm;
    for (k = 0; k < KEYS_NP; k++) {
        keys_mode_t *m = &v->u.s.m[k];
        float fk = f0 * grv_keys_models[v->model].ratio[k], r;
        if (!(v->mask & (2u << k)))
            continue;
        if (fk > 0.45f * n->sr) {
            v->mask &= (uint8_t)~(2u << k);
            m->c = m->s = m->kr = m->ki = 0.0f;
            continue;
        }
        r = fm_sqrtf(m->kr * m->kr + m->ki * m->ki);
        wn = FM_TWO_PI * fk * n->dt;
        cw = fm_cosf(wn);
        sw = fm_sinf(wn);
        r /= fm_sqrtf(cw * cw + sw * sw);
        m->kr = r * cw;
        m->ki = r * sw;
    }
}

void keys_control(void *vv, const engine_note_t *n)
{
    keys_t *v = (keys_t *)vv;
    float p = keys_note(n), bark = fpar(n, KEYS_BARK), f0 = 440.0f * fm_exp2f((p - 69.0f) * (1.0f / 12.0f));
    if (v->mask && fm_fabsf(f0 - v->f0) > 1e-4f * v->f0)
        keys_retune(v, f0, n);
    if (v->gate && v->mask) {         /* DECAY under a held key: the note's own ring from now on (its level kept; the
                                       * strike's partials are short and keep theirs). Two exps a run of the hook */
        const keys_model_t *M = &grv_keys_models[v->model];
        float dk = M->t60 * fm_exp2f(4.0f * (fpar(n, KEYS_DECAY) - 0.5f)) * fm_exp2f(-(p - 60.0f) * (1.0f / 15.0f));
        if (v->model == KEYS_CLAV)
            v->u.p.ar = dsp_t60(fm_clampf(dk, 0.1f, 12.0f) * 1000.0f, n->sr);
        else
            v->u.s.ar = dsp_t60(fm_clampf(dk, 0.35f, 40.0f) * 1000.0f, n->sr);
    }
    v->ttdep = fpar(n, KEYS_TREM);
    v->tinc = fpar(n, KEYS_TRATE) * n->dt;
    if (v->model == KEYS_CLAV) {
        v->u.p.tq = 1.0f / (0.55f + 2.2f * bark * v->gv);
        v->u.p.ttn = fpar(n, KEYS_TONE);
    } else {
        v->u.s.tg = v->gf + v->gv * keys_bark(bark);
        v->u.s.ttn = fpar(n, KEYS_TONE);
    }
}

/* the tremolo's gain at a phase and depth (1 at phase 0: a note starts at full level) */
static float trem_gain(float ph, float d) { return 1.0f - d * 0.5f * (1.0f - osc_sin(ph + 0.25f)); }

/* a struck model's sample loop, one per (harmonics, partials) so each is fully unrolled: the fundamental's unit
 * phasor, its harmonics by the sine recurrence at ramped weights, the partials' rotations, the level and the
 * partials' weight ramped */
#define KEYS_LOOP(NAME, NH, NP)                                                                                    \
    static void NAME(keys_t *v, float *out, uint32_t n, const float *w0, const float *dw, float gr, float dg,      \
                     float wb, float dwb)                                                                          \
    {                                                                                                              \
        float c = v->u.s.c, s = v->u.s.s, kr = v->u.s.kr, ki = v->u.s.ki, a = v->u.s.a, ar = v->u.s.ar;            \
        float w[KEYS_NH + 1u], d[KEYS_NH + 1u], pc[KEYS_NP + 1u], ps[KEYS_NP + 1u], pr[KEYS_NP + 1u];             \
        float pq[KEYS_NP + 1u], a0;                                                                                \
        uint32_t i, k;                                                                                             \
        for (k = 0; (int32_t)k < (int32_t)(NH); k++)                                                               \
            w[k] = w0[k], d[k] = dw[k];                                                                            \
        for (k = 0; (int32_t)k < (int32_t)(NP); k++)                                                               \
            pc[k] = v->u.s.m[k].c, ps[k] = v->u.s.m[k].s, pr[k] = v->u.s.m[k].kr, pq[k] = v->u.s.m[k].ki;          \
        for (i = 0; i < n; i++) {                                                                                  \
            float t = kr * c - ki * s, c2, xm = 0.0f, x, y, q = 0.0f;                                              \
            s = ki * c + kr * s;                                                                                   \
            c = t;                                                                                                 \
            c2 = 2.0f * c;                                                                                         \
            x = y = s;                                                                                             \
            for (k = 0; (int32_t)k < (int32_t)(NH); k++) {                                                         \
                float xn = c2 * x - xm;                                                                            \
                xm = x;                                                                                            \
                x = xn;                                                                                            \
                w[k] += d[k];                                                                                      \
                y += w[k] * xn;                                                                                    \
            }                                                                                                      \
            for (k = 0; (int32_t)k < (int32_t)(NP); k++) {                                                         \
                float u = pr[k] * pc[k] - pq[k] * ps[k];                                                           \
                ps[k] = pq[k] * pc[k] + pr[k] * ps[k];                                                             \
                pc[k] = u;                                                                                         \
                q += ps[k];                                                                                        \
            }                                                                                                      \
            out[i] += gr * (a * y + wb * q);                                                                       \
            a *= ar;                                                                                               \
            gr += dg;                                                                                              \
            wb += dwb;                                                                                             \
        }                                                                                                          \
        /* back on the unit circle (rounding would drift it over a long ring) */                                  \
        a0 = fm_rsqrtf(c * c + s * s);                                                                             \
        v->u.s.c = c * a0, v->u.s.s = s * a0, v->u.s.a = a;                                                        \
        for (k = 0; (int32_t)k < (int32_t)(NP); k++)                                                               \
            v->u.s.m[k].c = pc[k], v->u.s.m[k].s = ps[k];                                                          \
        (void)w;                                                                                                   \
        (void)d;                                                                                                   \
        (void)pr;                                                                                                  \
        (void)pq;                                                                                                  \
    }

KEYS_LOOP(loop_tine, 5u, 2u)
KEYS_LOOP(loop_tine_body, 5u, 0u)
KEYS_LOOP(loop_reed, 8u, 2u)
KEYS_LOOP(loop_reed_body, 8u, 0u)
KEYS_LOOP(loop_toy, 0u, 3u)
KEYS_LOOP(loop_toy_body, 0u, 0u)

static int render_struck(keys_t *v, float *out, uint32_t n)
{
    const keys_model_t *M = &grv_keys_models[v->model];
    float fn = 1.0f / (float)n, ph1 = v->tph + v->tinc * (float)n;
    float ga = v->lvl * trem_gain(v->tph, v->tdep), gb = v->lvl * trem_gain(ph1, v->ttdep);
    float wa = part_w(M, v->u.s.tn, v->u.s.g), wbe = part_w(M, v->u.s.ttn, v->u.s.tg);
    float la = fm_log2f(fm_maxf(v->u.s.a, 1e-30f)), lr = fm_log2f(v->u.s.ar);
    float w0[KEYS_NH], w1[KEYS_NH], dw[KEYS_NH], dg, dwb;
    float top = 18000.0f / (float)(1u << v->rsh), iw = (1.0f / 4000.0f) * (float)(1u << v->rsh);
    int parts = (v->mask & 0x0Eu) != 0;
    uint32_t k;
    /* the weights at the block's two ends: the drive and TONE ramp to their targets, the note decays by ar^n */
    harm_w(M, v->u.s.g, v->u.s.tn, 6.0206f * la, v->f0, top, iw, w0);
    harm_w(M, v->u.s.tg, v->u.s.ttn, 6.0206f * (la + (float)n * lr), v->f0, top, iw, w1);
    for (k = 0; k < M->nh; k++)
        dw[k] = (w1[k] - w0[k]) * fn;
    /* direct calls, not through a pointer (tools/target_budget.sh follows calls, not pointers) */
    dg = (gb - ga) * fn;
    dwb = (wbe - wa) * fn;
    if (v->model == KEYS_TINE) {
        if (parts)
            loop_tine(v, out, n, w0, dw, ga, dg, wa, dwb);
        else
            loop_tine_body(v, out, n, w0, dw, ga, dg, wa, dwb);
    } else if (v->model == KEYS_REED) {
        if (parts)
            loop_reed(v, out, n, w0, dw, ga, dg, wa, dwb);
        else
            loop_reed_body(v, out, n, w0, dw, ga, dg, wa, dwb);
    } else if (parts) {
        loop_toy(v, out, n, w0, dw, ga, dg, wa, dwb);
    } else {
        loop_toy_body(v, out, n, w0, dw, ga, dg, wa, dwb);
    }
    for (k = 0; k < KEYS_NP; k++)     /* a partial under -120 dB is gone: no denormal tail, less work */
        if ((v->mask & (2u << k)) && v->u.s.m[k].c * v->u.s.m[k].c + v->u.s.m[k].s * v->u.s.m[k].s < 1e-12f) {
            keys_mode_t *m = &v->u.s.m[k];
            v->mask &= (uint8_t)~(2u << k);
            m->c = m->s = m->kr = m->ki = 0.0f;
        }
    if (v->u.s.a < 1e-6f)             /* the fundamental is the note: once it is gone, so is the voice */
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
    float sr = ENGINE_SR[v->rsh], ka = dsp_c1(0.04f, v->rsh);   /* the voice's rate; the onset's one-pole */
    float a = v->u.p.a, ar = v->u.p.ar, at = v->u.p.at, e1 = v->u.p.e * fm_expf(-(float)n / (v->u.p.sms * 0.001f * sr));
    /* the corner: the snap's at the pluck, then a little darker as the string dies (high harmonics go first) */
    float fc = fm_minf(v->u.p.fcs * (0.55f + 0.45f * a) * (1.0f + v->u.p.snap * e1), 0.38f * sr);
    float g0 = v->u.p.gc, g1 = fm_tanf(FM_PI * fc / sr), q0 = v->u.p.q, q1 = v->u.p.tq;
    float h0 = 1.0f / (1.0f + g0 * (g0 + q0)), h1 = 1.0f / (1.0f + g1 * (g1 + q1));
    float g = g0, dgc = (g1 - g0) * fn, h = h0, dh = (h1 - h0) * fn;
    /* the resonance lifts the harmonics at the corner: take back what Q adds, so BARK is bite, not level */
    float tn = v->u.p.tn, dtn = (v->u.p.ttn - tn) * fn, gr = ga * fm_sqrtf(q0), dg = (gb * fm_sqrtf(q1) - gr) * fn;
    /* the pickups' gains (TONE blends them), ramped as TONE is */
    float gw = (1.0f - tn) * KEYS_PU_WARM_G, dgw = -dtn * KEYS_PU_WARM_G, gbr = tn * KEYS_PU_BRIGHT_G;
    float dgb = dtn * KEYS_PU_BRIGHT_G, peak = 0.0f;
    uint32_t i;
    /* each pickup is a pulse as wide as its place on the string (saw - delayed saw: the comb it hears). The saws'
     * slopes cancel, so a sample is the two pulses' levels (2 (place - 1) before the pickup's point, 2 place after)
     * plus the polyBLEP residuals of the three steps, worked out only within a sample of a step. While the pluck's
     * onset (at) still rises its own loop; after (from a few ms) at is 1 */
#define KEYS_CLAV_STEP(ONSET)                                                                                      \
    do {                                                                                                           \
        float x, d, v1, y;                                                                                         \
        ph = osc_wrap(ph + inc);                                                                                   \
        g += dgc, h += dh, gr += dg, gw += dgw, gbr += dgb;                                                        \
        x = gw * (ph < KEYS_PU_WARM ? 2.0f * KEYS_PU_WARM - 2.0f : 2.0f * KEYS_PU_WARM)                            \
            + gbr * (ph < KEYS_PU_BRIGHT ? 2.0f * KEYS_PU_BRIGHT - 2.0f : 2.0f * KEYS_PU_BRIGHT)                   \
            - (gw + gbr) * osc_blep(ph, inc, inv);                                                                 \
        d = ph - KEYS_PU_WARM;                                                                                     \
        if (fm_fabsf(d) < inc)                                                                                     \
            x += gw * osc_blep(osc_wrap(d + 1.0f), inc, inv);                                                      \
        d = ph - KEYS_PU_BRIGHT;                                                                                   \
        if (fm_fabsf(d) < inc)                                                                                     \
            x += gbr * osc_blep(osc_wrap(d + 1.0f), inc, inv);                                                     \
        x *= ONSET a;                                                                                              \
        a *= ar;                                                                                                   \
        /* the trapezoidal SVF, low-pass out, its sums reordered so a sample's state hangs on fewer steps of the \
         * last (v1 = h (s1 + g (x - s2)), v2 = s2 + g v1, s1 = 2 v1 - s1, s2 = 2 v2 - s2 = s2 + 2 g v1) */         \
        v1 = h * s1 + (h * g) * (x - s2);                                                                          \
        y = s2 + g * v1;                                                                                           \
        s1 = 2.0f * v1 - s1;                                                                                       \
        s2 += (g + g) * v1;                                                                                        \
        x = gr * y;                                                                                                \
        out[i] += x;                                                                                               \
        peak = fm_maxf(peak, fm_fabsf(x));                                                                         \
    } while (0)
    if (at < 0.99999f) {
        for (i = 0; i < n; i++) {
            KEYS_CLAV_STEP(at *);
            at += ka * (1.0f - at);
        }
    } else {
        at = 1.0f;
        for (i = 0; i < n; i++)
            KEYS_CLAV_STEP();
    }
#undef KEYS_CLAV_STEP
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

float keys_ring(const int16_t *p)
{
    int32_t m = params_clamp(&KEYS_PARAMS[KEYS_MODEL], p[PID_ENGINE + KEYS_MODEL]);
    float dk = params_phys(&KEYS_PARAMS[KEYS_DECAY], params_clamp(&KEYS_PARAMS[KEYS_DECAY], p[PID_ENGINE + KEYS_DECAY]));
    return grv_keys_models[m].t60 * fm_exp2f(4.0f * (dk - 0.5f)) * 1000.0f;   /* (keys_on's, at C4) */
}

const engine_ops_t KEYS_OPS = {"KEYS", keys_on, keys_off, keys_render};
