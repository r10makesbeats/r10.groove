/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The MALLETS engine (mallets.h). A voice is up to five damped rotating phasors (z *= r e^jw), each a mode: the
 * output is the sum of their imaginary parts (each starts at 0: no click but the one the mallet makes). At the
 * strike each mode gets its level from the model's table, the mallet (a low-pass in mode space whose corner rises
 * with HARDNESS and velocity), the strike position and the RESONATOR; a mode over the voice's Nyquist fades out.
 * Live modes are kept packed at the front (a dead one, under -120 dB, takes the last one's place), so the render
 * runs one fully unrolled loop per count of live modes, with or without the soft mallet's onset. */
#include "mallets.h"
#include "osc.h"
#include "dsp_kit.h"

typedef struct { float c, s, kr, ki; } mal_mode_t;   /* a mode: its phasor and its rotation */

#define MAL_NM 5u                     /* the bar's 3 modes, the resonator, the click */

typedef struct {
    mal_mode_t m[MAL_NM];
    float tph, tinc, tdep, ttdep;     /* tremolo: phase (cycles), increment, depth now and target */
    float lvl;                        /* output level (the normalisation; the chain sets the loudness) */
    float f0;                         /* pitch (Hz) */
    float relt;                       /* the damper's T60 (ms) */
    float at, ka;                     /* the mallet's onset (0 -> 1) and its one-pole coefficient */
    uint8_t model, gate, nm, rsh;     /* nm: live modes (packed at the front); rsh: the voice's rate */
    uint16_t src;                     /* which of the model's modes each live one is (3 bits each, MAL_SRC): a retune
                                       * finds its ratio, a new DECAY its ring */
    uint16_t spread;                  /* raw SPREAD in Q8, including fractional modulation */
    float kd;                         /* DECAY (0..1) the modes' rings were set from */
} mal_t;
#define MAL_SRC(v, i) (((v)->src >> (3u * (i))) & 7u)
#define MAL_SRC_SET(v, i, k) ((v)->src = (uint16_t)(((v)->src & ~(7u << (3u * (i)))) | (uint32_t)(k) << (3u * (i))))

typedef char grv_mal_fits[sizeof(mal_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

/* a model: the bar's modes (ratio of f0, level at the defaults before the mallet, T60 at C4 in s), the resonator
 * (its ratio: 1, or the pan's shell a few cents off; T60 at C4; level at RESON 100 %), the click (its frequency in
 * f0s, its level at the hardest mallet), the mallet's corner (in f0s at HARD 40 % and a firm hit), the level. cdec
 * (the bells): the fifth phasor is a partial of the instrument, not the mallet's click: cratio its ratio, clvl its
 * level under a hard mallet (40 % of it under the softest), cdec its T60 at C4; 0: the click */
typedef struct {
    float ratio[3], lvl[3], dec[3];
    float rratio, rdec, rlvl;
    float cratio, clvl;
    float hc;
    float level;
    float cdec;
} mal_model_t;

static const mal_model_t grv_mal_models[MAL_MODELS] = {
    /* MARIMBA: rosewood, the second mode tuned near two octaves, the third near three and a bit; warm and short,
     * the tube carries the fundamental on */
    {{1.0f, 3.93f, 9.2f}, {1.0f, 0.30f, 0.10f}, {1.1f, 0.30f, 0.10f}, 1.0f, 2.6f, 0.70f, 12.0f, 0.25f, 1.4f, 0.42f, 0.0f},
    /* VIBES: aluminium, tuned 1 : 4 : 10; a long ring, a long tube */
    {{1.0f, 4.0f, 10.0f}, {1.0f, 0.40f, 0.15f}, {5.0f, 1.4f, 0.45f}, 1.0f, 7.0f, 0.45f, 14.0f, 0.30f, 2.2f, 0.40f, 0.0f},
    /* KALIMBA: a clamped tine (1 : 5.93 : 16.4: far apart, metallic), a short ring, a bright contact, the box */
    {{1.0f, 5.93f, 16.4f}, {1.0f, 0.35f, 0.12f}, {1.9f, 0.22f, 0.05f}, 1.0f, 0.9f, 0.50f, 9.0f, 0.45f, 2.5f, 0.42f, 0.0f},
    /* STEELPN: a tuned pan note, near-harmonic (the octave and the twelfth tuned in, a hair stretched); the shell's
     * twin of the fundamental 7 cents up: the slow beat, the shimmer */
    {{1.0f, 2.003f, 2.996f}, {1.0f, 0.55f, 0.32f}, {2.4f, 1.6f, 0.9f}, 1.0042f, 2.0f, 0.45f, 8.0f, 0.20f, 2.6f, 0.36f, 0.0f},
    /* GLOCK: a steel bar, untuned modes (a bell), bright and long */
    {{1.0f, 2.76f, 5.40f}, {1.0f, 0.55f, 0.35f}, {4.2f, 1.5f, 0.55f}, 1.0f, 1.5f, 0.25f, 7.0f, 0.55f, 4.0f, 0.40f, 0.0f},
    /* XYLO: a hard wooden bar tuned to the twelfth (1 : 3 : 6), short and hard */
    {{1.0f, 3.0f, 6.0f}, {1.0f, 0.55f, 0.35f}, {0.55f, 0.16f, 0.07f}, 1.0f, 1.3f, 0.65f, 10.0f, 0.50f, 3.0f, 0.40f, 0.0f},
    /* CHIMES: a tubular bell's modes 4, 5, 6 (81 : 121 : 169 of (2n + 1)^2) against the strike note an octave under
     * mode 4: 2 : 2.988 : 4.173; the "resonator" is mode 3 (49: 1.210), the tube's hum under the note; the fifth
     * phasor mode 7 (225: 5.556). A long ring, the low ones longest (mallets.h: the sources) */
    {{2.0f, 2.988f, 4.173f}, {1.0f, 0.80f, 0.55f}, {6.5f, 5.0f, 3.6f}, 1.210f, 8.0f, 0.45f, 5.556f, 0.40f, 2.6f, 0.34f,
     2.2f},
    /* BELL: a small cast bell, the minor-third bell: prime 1, tierce 1.2, nominal 2; the "resonator" is the hum (0.5),
     * the longest ring; the fifth phasor the quint (1.5), the weakest of the five */
    {{1.0f, 1.2f, 2.0f}, {1.0f, 0.70f, 0.85f}, {3.6f, 3.0f, 2.0f}, 0.5f, 7.0f, 0.60f, 1.5f, 0.30f, 1.3f, 0.34f, 1.6f},
};

#define MAL_PEAK 0.80f                /* the normalisation's ceiling for a voice */
#define MAL_CLICK_MS 5.0f             /* the contact click's T60 */

static const char *const grv_mal_names[MAL_MODELS] = {"MARIMBA", "VIBES", "KALIMBA", "STEELPN", "GLOCK", "XYLO",
                                                      "CHIMES", "BELL"};

const param_def_t MALLETS_PARAMS[MAL_NPARAMS] = {
    {"MODEL", 0, MAL_MODELS - 1, MAL_MARIMBA, PF_ENUM, PC_LIN, 0, 0, grv_mal_names, 0.0f, 0.0f},
    {"HARD", 0, 100, 40, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},       /* the mallet: soft yarn .. hard plastic */
    {"POS", 0, 100, 25, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* strike: the centre .. near the end */
    {"DECAY", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},       /* x0.25 .. x4 the model's own */
    /* SPREAD (0.5.0, where DAMP was: its default byte, 90, is the model's own tuning, so the stock sound set keeps
     * its bytes: seq/sset.h SSET_BASE): the upper modes' ratios to the first ^0.35 at 0 .. ^1.8 at the top */
    {"SPREAD", 0, 127, 90, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"RESON", 0, 100, 50, PF_PCT, PC_LIN, 71, 0, 0, 0.0f, 1.0f},      /* the tube / box / shell */
    {"TREM", 0, 100, 0, PF_PCT, PC_LIN, 92, 0, 0, 0.0f, 1.0f},        /* the motor's tremolo depth */
    {"T RATE", 0, 127, 70, PF_HZ, PC_EXP, 0, 0, 0, 0.3f, 26.65463f},  /* its rate (3.56 Hz: to a flutter) */
    {"VEL", 0, 100, 70, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* how much velocity hardens the mallet */
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
};

/* the motor's phase, shared by every MALLETS voice (a new note joins it: a chord moves as one). Written by the
 * render only (every MALLETS track renders in one group: the class in voice/pool.c ENG_CLASS); a torn read would
 * be one stale float */
static float grv_mal_tph;

/* DAMP until 0.5.0, the damper at note-off (T60, 1.05 s at its default): the amp REL is the release now, the damper
 * this time scaled by it (engine.h engine_rel_q); an old project's value is read through this (core.c) */
const param_def_t MALLETS_DAMP_OLD = {"DAMP", 0, 127, 90, PF_MS, PC_EXP, 0, 0, 0, 3.0f, 11628.02f};

/* SPREAD's power on a mode's ratio to the first (1: the model's tuning, exactly at the default) */
static float mal_spread(float raw)
{
    float d = (float)MALLETS_PARAMS[MAL_SPREAD].def;
    return raw < d ? 1.0f - 0.65f * (d - raw) / d : raw > d ? 1.0f + 0.8f * (raw - d) / (127.0f - d) : 1.0f;
}

/* a mode's ratio under SPREAD's power e (against the model's first mode: CHIMES' strike note stays) */
static float mal_ratio(const mal_model_t *M, float r, float e)
{
    return e == 1.0f ? r : M->ratio[0] * fm_powf(r / M->ratio[0], e);
}

void mallets_register(void)
{
    params_register(PG_ENGINE, ENG_MALLETS, MALLETS_PARAMS, MAL_NPARAMS);
    grv_mal_tph = 0.0f;
}

static float fraw(const engine_note_t *n, uint32_t id)
{
    return n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
}
static uint16_t spread_q8(const engine_note_t *n)
{
    return (uint16_t)(fm_clampf(fraw(n, MAL_SPREAD), 0.0f, 127.0f) * 256.0f);
}
static float fpar(const engine_note_t *n, uint32_t id) { return params_physf(&MALLETS_PARAMS[id], fraw(n, id)); }
static float ipar(const engine_note_t *n, uint32_t id)
{
    return params_phys(&MALLETS_PARAMS[id], params_clamp(&MALLETS_PARAMS[id], n->get(n->ctx, PID_ENGINE + id)));
}

/* a mode at f Hz ringing for t60 s, struck to amp: its rotation r e^jw normalised to |r| (fm_sinf's error would grow
 * or shrink a long ring) */
static void mode_set(mal_mode_t *m, float f, float t60, float amp, const engine_note_t *n)
{
    float w = FM_TWO_PI * f * n->dt, cw = fm_cosf(w), sw = fm_sinf(w);
    float r = dsp_t60(t60 * 1000.0f, n->sr) / fm_sqrtf(cw * cw + sw * sw);
    m->kr = r * cw;
    m->ki = r * sw;
    m->c = amp;                       /* the output is the imaginary part: it starts at 0 */
    m->s = 0.0f;
}

/* the note's pitch in semitones: note + OCT octaves folded into A0 .. C8, the track's tuning on top (engine.h) */
static float mal_note(const engine_note_t *n)
{
    float p = (float)n->note + 12.0f * ipar(n, MAL_OCT);
    while (p > 108.0f)                /* A0 .. C8 (OCT folds by octaves) */
        p -= 12.0f;
    while (p < 21.0f)
        p += 12.0f;
    return p + n->pitch;
}

static void mal_on(void *vv, const engine_note_t *n)
{
    mal_t *v = (mal_t *)vv;
    uint32_t model = (uint32_t)params_clamp(&MALLETS_PARAMS[MAL_MODEL], n->get(n->ctx, PID_ENGINE + MAL_MODEL)), k;
    const mal_model_t *M = &grv_mal_models[model];
    float p = mal_note(n), vel, vt, hard, he, hc, pos, dmul, kf, t0, res, amp[MAL_NM];
    float fr[MAL_NM], dec[MAL_NM], top = 0.4307f * n->sr, iw = 1.0f / (0.0907f * n->sr), coh, rest, tau, fund;
    float h1, sp;
    v->src = 0;
    v->model = (uint8_t)model;
    v->gate = 1;
    v->rsh = (uint8_t)n->rsh;
    v->f0 = 440.0f * fm_exp2f((p - 69.0f) * (1.0f / 12.0f));
    vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f);
    vt = 1.0f - ipar(n, MAL_VEL) * (1.0f - vel) + (n->accent ? 0.15f : 0.0f);
    /* HARD widened (osc.h): 40 % as ever, -0.8 .. 2.5 at the ends (the corner x1/28 .. x360: a pure fundamental ..
     * every mode full) */
    hard = osc_wide_u(ipar(n, MAL_HARD), 0.4f, 2.0f, 2.5f);
    he = fm_clampf(hard + 0.35f * (vt - 0.8f), 0.0f, 1.0f);   /* the mallet as the hand plays it */
    hc = M->hc * fm_exp2f(4.0f * (hard - 0.4f)) * fm_exp2f(2.5f * (vt - 0.8f));
    pos = ipar(n, MAL_POS);
    v->kd = ipar(n, MAL_DECAY);
    dmul = fm_exp2f(4.0f * (v->kd - 0.5f));
    kf = fm_exp2f(-(p - 60.0f) * (1.0f / 15.0f));     /* higher bars ring shorter */
    res = ipar(n, MAL_RESON);
    v->relt = params_phys(&MALLETS_DAMP_OLD, MALLETS_DAMP_OLD.def) * engine_rel_q(n, ENG_MALLETS);   /* (note-off's) */
    v->spread = spread_q8(n);
    sp = mal_spread((float)v->spread / 256.0f);
    v->tdep = v->ttdep = fpar(n, MAL_TREM);
    v->tinc = fpar(n, MAL_TRATE) * n->dt;
    v->tph = grv_mal_tph;
    t0 = fm_clampf(M->dec[0] * dmul * kf, 0.05f, 40.0f);
    /* the bar's modes: the mallet's low-pass (the fundamental's own share taken out: it stays at 1) and the strike
     * position (the centre: the fundamental full, the upper modes low; toward the end the fundamental falls to half
     * and the upper modes come up) */
    h1 = 1.0f / hc;
    h1 = 1.0f + h1 * h1;
    for (k = 0; k < 3u; k++) {
        float rk = mal_ratio(M, M->ratio[k], sp), r = rk / hc, pw = k == 0u ? 1.0f - 0.5f * pos
                                         : k == 1u ? 0.35f + 0.9f * pos
                                                   : 0.45f + 0.75f * fm_sin_pi(FM_PI * pos);
        fr[k] = v->f0 * rk;
        amp[k] = M->lvl[k] * pw * (k ? h1 / (1.0f + r * r) : 1.0f);
        /* (a mode SPREAD moves rings as a mode there would: the damping grows with the frequency) */
        dec[k] = fm_clampf(M->dec[k] * dmul * kf * (sp == 1.0f ? 1.0f : M->ratio[k] / rk), 0.008f, t0);
    }
    /* the resonator: a mode at the fundamental (the shell a few cents off) with a longer decay */
    fr[3] = v->f0 * M->rratio;
    amp[3] = M->rlvl * res * (1.0f - 0.5f * pos);
    dec[3] = fm_clampf(M->rdec * dmul * kf, 0.05f, 40.0f);
    /* the click: the mallet's contact, a hard one only (its frequency held under the top) */
    fr[4] = fm_clampf(v->f0 * M->cratio, 1500.0f, 0.35f * n->sr);
    amp[4] = M->clvl * he * he * he;
    dec[4] = MAL_CLICK_MS * 0.001f;
    if (M->cdec > 0.0f) {             /* a bell: the fifth phasor is one of its partials (a harder strike: more) */
        fr[4] = v->f0 * mal_ratio(M, M->cratio, sp);
        amp[4] = M->clvl * (0.4f + 0.6f * he);
        dec[4] = fm_clampf(M->cdec * dmul * kf, 0.008f, t0);
    }
    /* the level: the fundamental and the resonator add in phase; the rest start at 0 at unrelated frequencies and
     * decay, so they count at 0.7 (the unit test's loudest voice checks it). The same at every velocity: the chain's
     * velocity sets the loudness */
    coh = 0.0f;
    rest = 0.0f;
    v->nm = 0;
    for (k = 0; k < MAL_NM; k++) {
        float a = amp[k] * fm_clampf((top - fr[k]) * iw, 0.0f, 1.0f);   /* (over the Nyquist: faded out) */
        if (a <= 1e-4f)
            continue;
        if (k == 0u || k == 3u)
            coh += a;
        else
            rest += a;
        MAL_SRC_SET(v, v->nm, k);
        mode_set(&v->m[v->nm++], fr[k], dec[k], a, n);
    }
    fund = coh + 0.7f * rest;
    v->lvl = M->level * (n->accent ? 1.1f : 1.0f);
    if (v->lvl * fund > MAL_PEAK)
        v->lvl = MAL_PEAK / fund;
    /* the soft mallet's onset: about 0.15 ms (hard) .. 3 ms (yarn) */
    tau = 0.15f + 2.8f * (1.0f - he) * (1.0f - he);
    v->ka = 1.0f - fm_expf(-1.0f / (tau * 0.001f * n->sr));
    v->at = 0.0f;
}

static void mal_off(void *vv)
{
    mal_t *v = (mal_t *)vv;
    uint32_t sh = v->rsh < ENGINE_RATES ? v->rsh : 0u, k;
    float sr = ENGINE_SR[sh], w0 = FM_TWO_PI * v->f0 * ENGINE_DT[sh];
    if (!v->gate)
        return;
    v->gate = 0;
    /* the damper: the fundamental dies in DAMP, an upper mode sooner (1 / sqrt of its ratio); never slower than it
     * was dying already */
    for (k = 0; k < v->nm; k++) {
        mal_mode_t *m = &v->m[k];
        float r = fm_sqrtf(m->kr * m->kr + m->ki * m->ki), w, rr;
        if (r <= 0.0f)
            continue;
        w = m->kr > 0.0f ? dsp_atanf(m->ki / m->kr) : FM_PI - dsp_atanf(m->ki / -fm_minf(m->kr, -1e-30f));
        rr = dsp_t60(fm_maxf(v->relt * fm_rsqrtf(fm_maxf(w / w0, 1.0f)), 4.0f), sr);
        if (rr < r) {
            m->kr *= rr / r;
            m->ki *= rr / r;
        }
    }
}

void mallets_control(void *vv, const engine_note_t *n)
{
    mal_t *v = (mal_t *)vv;
    float f0 = 440.0f * fm_exp2f((mal_note(n) - 69.0f) * (1.0f / 12.0f)), kd = fpar(n, MAL_DECAY);
    uint16_t spread = spread_q8(n);
    float sp = mal_spread((float)spread / 256.0f);
    int retune = spread != v->spread;
    v->spread = spread;
    v->ttdep = fpar(n, MAL_TREM);
    v->tinc = fpar(n, MAL_TRATE) * n->dt;
    if (v->gate && v->nm && (kd != v->kd || retune)) {   /* DECAY under a held bar: each mode's ring from now on (its phase and
                                              * level kept); the mallet's click is its own */
        const mal_model_t *M = &grv_mal_models[v->model];
        float dmul = fm_exp2f(4.0f * (kd - 0.5f)), kf = fm_exp2f(-(mal_note(n) - 60.0f) * (1.0f / 15.0f));
        float t0 = fm_clampf(M->dec[0] * dmul * kf, 0.05f, 40.0f);
        uint32_t i;
        v->kd = kd;
        for (i = 0; i < v->nm; i++) {
            mal_mode_t *m = &v->m[i];
            uint32_t k = MAL_SRC(v, i);
            float t60, r, rr;
            if (k > 3u && M->cdec <= 0.0f)
                continue;
            if (k == 3u)
                t60 = fm_clampf(M->rdec * dmul * kf, 0.05f, 40.0f);
            else {
                float damp = k >= 3u || sp == 1.0f ? 1.0f : M->ratio[k] / mal_ratio(M, M->ratio[k], sp);
                t60 = fm_clampf((k > 3u ? M->cdec : M->dec[k]) * dmul * kf * damp, 0.008f, t0);
            }
            r = fm_sqrtf(m->kr * m->kr + m->ki * m->ki);
            rr = dsp_t60(t60 * 1000.0f, n->sr);
            if (r > 0.0f) {
                m->kr *= rr / r;
                m->ki *= rr / r;
            }
        }
    }
    if (v->nm && (retune || fm_fabsf(f0 - v->f0) > 1e-4f * v->f0)) {   /* the track's tuning moved: the modes turn at the new
                                                             * pitch, their decays and phases kept (the click is the
                                                             * mallet's, not the bar's: it stays) */
        const mal_model_t *M = &grv_mal_models[v->model];
        uint32_t i;
        v->f0 = f0;
        for (i = 0; i < v->nm; i++) {
            mal_mode_t *m = &v->m[i];
            uint32_t k = MAL_SRC(v, i);
            float f, w, cw, sw, r;
            if (k > 3u && M->cdec <= 0.0f)
                continue;
            f = f0 * (k == 3u ? M->rratio : mal_ratio(M, k > 3u ? M->cratio : M->ratio[k], sp));
            if (f > 0.43f * n->sr) {  /* pushed over the top: gone (the render drops it) */
                m->c = m->s = m->kr = m->ki = 0.0f;
                continue;
            }
            r = fm_sqrtf(m->kr * m->kr + m->ki * m->ki);
            w = FM_TWO_PI * f * n->dt;
            cw = fm_cosf(w);
            sw = fm_sinf(w);
            r /= fm_sqrtf(cw * cw + sw * sw);
            m->kr = r * cw;
            m->ki = r * sw;
        }
    }
}

/* the tremolo's gain at a phase and depth (1 at phase 0: a note starts at full level) */
static float trem_gain(float ph, float d) { return 1.0f - d * 0.5f * (1.0f - osc_sin(ph + 0.25f)); }

/* one loop per count of live modes, with the onset (ONSET: at *) or without: the modes' rotations, their sum, the
 * level ramped across the block */
#define MAL_LOOP(NAME, NM, ONSET, STEP)                                                                            \
    static void NAME(mal_t *v, float *out, uint32_t n, float gr, float dg)                                         \
    {                                                                                                              \
        float pc[MAL_NM], ps[MAL_NM], pr[MAL_NM], pq[MAL_NM], at = v->at, ka = v->ka;                             \
        uint32_t i, k;                                                                                             \
        for (k = 0; k < (NM); k++)                                                                                 \
            pc[k] = v->m[k].c, ps[k] = v->m[k].s, pr[k] = v->m[k].kr, pq[k] = v->m[k].ki;                         \
        for (i = 0; i < n; i++) {                                                                                  \
            float q = 0.0f;                                                                                        \
            for (k = 0; k < (NM); k++) {                                                                           \
                float u = pr[k] * pc[k] - pq[k] * ps[k];                                                           \
                ps[k] = pq[k] * pc[k] + pr[k] * ps[k];                                                             \
                pc[k] = u;                                                                                         \
                q += ps[k];                                                                                        \
            }                                                                                                      \
            out[i] += ONSET gr * q;                                                                                \
            STEP;                                                                                                  \
            gr += dg;                                                                                              \
        }                                                                                                          \
        for (k = 0; k < (NM); k++)                                                                                 \
            v->m[k].c = pc[k], v->m[k].s = ps[k];                                                                  \
        v->at = at;                                                                                                \
        (void)ka;                                                                                                  \
    }

#define MAL_ON at *
#define MAL_RISE at += ka * (1.0f - at)
MAL_LOOP(loop1, 1u, , (void)0)
MAL_LOOP(loop2, 2u, , (void)0)
MAL_LOOP(loop3, 3u, , (void)0)
MAL_LOOP(loop4, 4u, , (void)0)
MAL_LOOP(loop5, 5u, , (void)0)
MAL_LOOP(loop1_on, 1u, MAL_ON, MAL_RISE)
MAL_LOOP(loop2_on, 2u, MAL_ON, MAL_RISE)
MAL_LOOP(loop3_on, 3u, MAL_ON, MAL_RISE)
MAL_LOOP(loop4_on, 4u, MAL_ON, MAL_RISE)
MAL_LOOP(loop5_on, 5u, MAL_ON, MAL_RISE)

static int mallets_render(void *vv, float *out, uint32_t n)
{
    mal_t *v = (mal_t *)vv;
    float ph1, ga, gb, dg;
    uint32_t k;
    if (!v->nm || !n)
        return v->nm != 0;
    ph1 = v->tph + v->tinc * (float)n;
    ga = v->lvl * trem_gain(v->tph, v->tdep);
    gb = v->lvl * trem_gain(ph1, v->ttdep);
    dg = (gb - ga) / (float)n;
    /* direct calls, not through a pointer (tools/target_budget.sh follows calls, not pointers) */
    if (v->at < 0.9999f) {
        switch (v->nm) {
        case 1: loop1_on(v, out, n, ga, dg); break;
        case 2: loop2_on(v, out, n, ga, dg); break;
        case 3: loop3_on(v, out, n, ga, dg); break;
        case 4: loop4_on(v, out, n, ga, dg); break;
        default: loop5_on(v, out, n, ga, dg); break;
        }
    } else {
        v->at = 1.0f;
        switch (v->nm) {
        case 1: loop1(v, out, n, ga, dg); break;
        case 2: loop2(v, out, n, ga, dg); break;
        case 3: loop3(v, out, n, ga, dg); break;
        case 4: loop4(v, out, n, ga, dg); break;
        default: loop5(v, out, n, ga, dg); break;
        }
    }
    for (k = 0; k < v->nm;) {         /* a mode under -120 dB is gone: the last live one takes its place */
        mal_mode_t *m = &v->m[k];
        if (m->c * m->c + m->s * m->s < 1e-12f) {
            *m = v->m[--v->nm];
            MAL_SRC_SET(v, k, MAL_SRC(v, v->nm));
            continue;
        }
        k++;
    }
    v->tph += v->tinc * (float)n;
    v->tph -= fm_floorf(v->tph);
    v->tdep = v->ttdep;
    grv_mal_tph = v->tph;
    return v->nm != 0;
}

float mallets_ring(const int16_t *p)
{
    int32_t m = params_clamp(&MALLETS_PARAMS[MAL_MODEL], p[PID_ENGINE + MAL_MODEL]);
    float dk = params_phys(&MALLETS_PARAMS[MAL_DECAY], params_clamp(&MALLETS_PARAMS[MAL_DECAY], p[PID_ENGINE + MAL_DECAY]));
    return grv_mal_models[m].dec[0] * fm_exp2f(4.0f * (dk - 0.5f)) * 1000.0f;   /* (mal_on's, at C4) */
}

const engine_ops_t MALLETS_OPS = {"MALLETS", mal_on, mal_off, mallets_render};
