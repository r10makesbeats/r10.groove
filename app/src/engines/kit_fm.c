/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2012-2026 Erica Synths
 * Copyright (C) 2026 r10makesbeats
 * Modified by r10makesbeats, 2026: float rewrite for r10.groove.
 *
 * (The first copyright line is the original files' own, kept verbatim: DrumVoice.c, Snare.c, HiHat.c,
 * CymbalVoice.c, snapEg.c, SlopeEg2.c, Decay.c, ResonantFilter.c, distortion.c; the project and its terms: NOTICE.)
 *
 * Modified: this is not the original. The KIT's FM DRUM family (kit.h, engine.h DRUM_ZAP .. DRUM_SHEEN) follows that
 * firmware's drum voices (its drum, snare, hi-hat and cymbal voices, its decay, snap and slope envelopes, its
 * zero-delay state-variable filter and its waveshaper), rewritten in float C99 for r10.groove's voice contract:
 * sines from our table (engines/osc.h) instead of its band-limited wavetables, the envelopes' block values as a
 * per-sample ramp, every coefficient from the voice's rate, our filter (voice/svf.h), and a procedural click (a
 * pitched snap and a noise tick) in place of its sampled transients, none of which is used. Licensed GPL-3.0-only
 * with the additional terms in NOTICE.
 *
 * Three loops: DRUM (ZAP kick, BEND tom: a sine carrier phase-modulated by a sine whose depth rides the pitch
 * envelope; ZAP through the waveshaper, BEND through a low-pass), SNARE (SPARK: a tone over noise through a
 * resonant band-pass) and METAL (CHIP, GLASS hats: a carrier modulated by a sine and by noise; SHEEN cymbal: by two
 * sines, noise mixed in; both through a resonant high-pass). The envelopes are the original's: a linear value
 * bent by a slope curve (1 + s) x / (1 + s x), worked out every 16 frames and ramped between. Flash code. */
#include "kit_voice.h"
#include "osc.h"
#include "../voice/svf.h"

#define S_ KIT_SILENT
#define KF_SEG 16u                    /* frames between the envelopes' curve points */

const param_def_t KFM_TABLES[DRUM_MODAL0 - DRUM_FM0][KIT_PARAMS] = {
    /* ZAP: an FM kick: TUNE the carrier, DECAY the slope envelope's length, PITCH and PTIME the pitch envelope (the FM
     * depth rides it too), FM the modulator's depth, RATIO its interval, CLICK a pitched snap and a noise tick, DRIVE
     * the waveshaper */
    {
        HZ("TUNE", 37, 30.0f, 200.0f), MS("DECAY", 75, 30.0f, 3000.0f), ST("PITCH", 0, 60, 30),
        MS("PTIME", 72, 2.0f, 400.0f), PCT("FM", 35), ST("RATIO", -24, 36, 0), PCT("CLICK", 40), PCT("DRIVE", 0),
    },
    /* BEND: an FM tom: as ZAP, through a low-pass (FILTER) instead of the waveshaper */
    {
        HZ("TUNE", 46, 60.0f, 500.0f), MS("DECAY", 70, 30.0f, 4000.0f), ST("PITCH", 0, 36, 12),
        MS("PTIME", 80, 5.0f, 800.0f), PCT("FM", 30), ST("RATIO", -24, 36, 7), PCT("CLICK", 30),
        HZW("FILTER", 93, 200.0f, 16000.0f),
    },
    /* SPARK: a tone with a pitch envelope over noise through a resonant band-pass: TUNE, DECAY, PITCH, PTIME, NOISE
     * the mix, FILTER the band, RES its resonance, CLICK */
    {
        HZ("TUNE", 45, 100.0f, 600.0f), MS("DECAY", 65, 30.0f, 2000.0f), STW("PITCH", 0, 36, 10),
        MSW("PTIME", 69, 2.0f, 300.0f), PCT("NOISE", 60), HZ("FILTER", 71, 500.0f, 16000.0f), PCT("RES", 20),
        PCT("CLICK", 35),
    },
    /* CHIP: a closed hat: one carrier frequency-modulated by a sine (FM, RATIO) and by noise (NOISE), through a
     * resonant high-pass (FILTER, RES): TUNE, DECAY, CLICK */
    {
        HZ("TUNE", 66, 200.0f, 3000.0f), MS("DECAY", 60, 10.0f, 600.0f), PCT("FM", 55), ST("RATIO", -12, 36, 19),
        PCT("NOISE", 35), HZ("FILTER", 94, 1000.0f, 14000.0f), PCT("RES", 15), PCT("CLICK", 30),
    },
    /* GLASS: the open hat: CHIP held longer */
    {
        HZ("TUNE", 66, 200.0f, 3000.0f), MS("DECAY", 65, 80.0f, 4000.0f), PCT("FM", 55), ST("RATIO", -12, 36, 19),
        PCT("NOISE", 35), HZ("FILTER", 86, 1000.0f, 14000.0f), PCT("RES", 15), PCT("CLICK", 20),
    },
    /* SHEEN: a three-operator cymbal: a carrier, two sine modulators (FM1 RATIO1, FM2 RATIO2), noise mixed in, a high-
     * pass: TUNE, DECAY */
    {
        HZ("TUNE", 63, 150.0f, 2000.0f), MS("DECAY", 83, 200.0f, 8000.0f), PCT("FM1", 60), ST("RATIO1", -12, 36, 17),
        PCT("FM2", 40), ST("RATIO2", -12, 36, 29), HZ("FILTER", 72, 500.0f, 12000.0f), PCT("NOISE", 20),
    },
};

typedef struct {
    float cph, ci, mph, mi, m2ph, m2i;   /* carrier, modulator 1, modulator 2 (phases in cycles, increments) */
    float f1, f2, nd, nm;             /* the FM depths (cycles of phase), the noise's FM depth, the noise mix */
    float pamt, pL, pd;               /* the pitch envelope: depth (x the pitch), its linear value, its step a frame */
    float aL;                         /* the amp envelope's linear value (its step a frame: the voice's k) */
    float sv, svd, sa, cn, cl;        /* CLICK: the snap's linear value, step, depth; the noise tick's env, level */
    float drk;                        /* DRIVE: the waveshaper's k (0: none) */
    svf_t sf;
    svf_coef_t sc;
} kf_t;
typedef char grv_kf_fits[sizeof(kf_t) <= KIT_U_BYTES ? 1 : -1];

/* (out of line: fm_tanf inline at each call site costs flash, not speed) */
__attribute__((noinline)) static void kf_svf(svf_coef_t *c, float hz, float k, float sr, float dt)
{
    svf_coef_sr(c, hz, k, sr, dt);
}

/* the slope curve: a linear value x in [0, 1] bent by s (s < 0 falls fast first, as a drum's pitch and level) */
static float kf_slope(float x, float s) { return (1.0f + s) * x / (1.0f + s * x); }

static void kf_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kf_t *s = (kf_t *)v->u.f;
    const float sr = v->sr, dt = n->dt;
    float hz = kit_kp(n, m, 0), dec = kit_kp(n, m, 1), click, peak = 1.0f;
    s->ci = fm_minf(hz, 0.45f * sr) * dt;
    s->aL = 1.0f;
    v->k = 1.0f / (dec * 0.001f * sr);
    s->pL = 1.0f;
    s->sv = 1.0f;
    s->svd = 1.0f / (0.004f * sr);    /* the snap: 4 ms */
    s->cn = 1.0f;
    if (m == DRUM_ZAP || m == DRUM_BEND) {
        float fm = kit_kw(n, m, 4, 0.0f, 0.39f);
        s->pamt = kit_exp2(kit_kp(n, m, 2) * (1.0f / 12.0f)) - 1.0f;
        s->pd = 1.0f / (kit_kp(n, m, 3) * 0.001f * sr);
        s->f1 = fm_minf(2.0f * fm * fm, 3.9f);   /* (kf_pm's 4 cycles) */
        s->mi = fm_minf(s->ci * kit_exp2(kit_kp(n, m, 5) * (1.0f / 12.0f)), 0.45f);
        click = kit_kw(n, m, 6, 0.0f, 2.0f) * hv;
        if (m == DRUM_ZAP) {
            float d = kit_kp(n, m, 7) * 0.95f;
            s->drk = 2.0f * d / (1.0f - d);
        } else {
            kf_svf(&s->sc, kit_kw(n, m, 7, 0.4f, 0.0f), 1.4f, sr, dt);
            peak = 1.15f;
        }
    } else if (m == DRUM_SPARK) {
        float res = kit_kp(n, m, 6), k = 2.0f - 1.9f * res;
        s->pamt = kit_exp2(kit_kw(n, m, 2, 0.0f, 0.6f) * (1.0f / 12.0f)) - 1.0f;
        s->pd = 1.0f / (kit_kw(n, m, 3, 0.5f, 0.5f) * 0.001f * sr);
        s->nm = kit_kp(n, m, 4);
        kf_svf(&s->sc, kit_kp(n, m, 5), k, sr, dt);
        s->nd = fm_minf(1.4f * kit_rsqrt(k), 3.0f);   /* (here: the band's make-up gain, its narrowness) */
        click = kit_kw(n, m, 7, 0.0f, 2.0f) * hv;
        peak = 1.3f;
    } else {                          /* CHIP, GLASS, SHEEN */
        float res;
        s->pd = 1.0f;                 /* (no pitch envelope: it ends at once) */
        s->f1 = 1.5f * kit_kp(n, m, 2);
        s->mi = fm_minf(s->ci * kit_exp2(kit_kp(n, m, 3) * (1.0f / 12.0f)), 0.45f);
        if (m == DRUM_SHEEN) {
            s->f2 = 1.5f * kit_kp(n, m, 4);
            s->m2i = fm_minf(s->ci * kit_exp2(kit_kp(n, m, 5) * (1.0f / 12.0f)), 0.45f);
            s->nm = kit_kp(n, m, 7);
            res = 0.25f;
            click = 0.25f * hv;
            kf_svf(&s->sc, kit_kp(n, m, 6), 1.4f, sr, dt);
        } else {
            float rs = kit_kw(n, m, 6, 0.0f, 0.35f);
            s->nd = 0.8f * kit_kp(n, m, 4);
            s->f1 = fm_minf(1.5f * kit_kw(n, m, 2, 0.0f, 1.2f), 3.9f - s->nd);   /* (kf_pm's 4 cycles) */
            res = rs + 0.2f;          /* (the noise's FM pushes the high-pass harder: more headroom) */
            click = kit_kw(n, m, 7, 0.0f, 2.0f) * hv;
            kf_svf(&s->sc, kit_kp(n, m, 5), 2.0f - 1.4f * rs, sr, dt);
        }
        /* the high-pass's peak at the corner (RES past its old top rings much harder: more headroom still) */
        peak = 1.15f + 1.5f * res + (m == DRUM_SHEEN ? 0.0f : 6.0f * fm_maxf(res - 1.2f, 0.0f));
    }
    s->sa = click;
    s->cl = 0.6f * click;
    v->env = 0.82f * g / (peak + 0.9f * s->cl);
}

/* the envelopes over a segment of len frames: the amp's, the pitch's and the snap's values now and their steps */
typedef struct { float a, da, p, dp, q, dq; } kf_seg_t;

static void kf_seg(kf_t *s, float ad, uint32_t len, float sa, float sp, kf_seg_t *o)
{
    float il = 1.0f / (float)len, a1, p1, q1;
    o->a = kf_slope(s->aL, sa);
    o->p = kf_slope(s->pL, sp);
    o->q = s->sv * s->sv;
    s->aL = fm_maxf(s->aL - ad * (float)len, 0.0f);
    s->pL = fm_maxf(s->pL - s->pd * (float)len, 0.0f);
    s->sv = fm_maxf(s->sv - s->svd * (float)len, 0.0f);
    a1 = kf_slope(s->aL, sa);
    p1 = kf_slope(s->pL, sp);
    q1 = s->sv * s->sv;
    o->da = (a1 - o->a) * il;
    o->dp = (p1 - o->p) * il;
    o->dq = (q1 - o->q) * il;
}

static float kf_wrap(float ph) { return ph >= 1.0f ? ph - 1.0f : ph; }

/* the sine table at a phase already in [0, 1) (a modulator's): osc_sin without its floor */
GRV_INLINE float kf_sin01(float ph)
{
    float x = ph * (float)OSC_SINE_N, f;
    uint32_t i = (uint32_t)x;
    i = i < OSC_SINE_N ? i : OSC_SINE_N - 1u;
    f = x - (float)i;
    return OSC_SINE[i] + f * (OSC_SINE[i + 1u] - OSC_SINE[i]);
}

/* a carrier's phase moved by its modulators (|mod| < 4 cycles: every depth here is) back into [0, 1) */
GRV_INLINE float kf_pm(float ph)
{
    ph += 4.0f;
    return ph - (float)(int32_t)ph;
}

static int kf_run(kit_voice_t *v, float *out, uint32_t n)
{
    kf_t *s = (kf_t *)v->u.f;
    const uint32_t m = v->model;
    const float lvl = v->env, ad = v->k, ck = dsp_kpow(0.94489f, v->rsh);   /* the tick: 0.4 ms */
    const float sa = m == DRUM_ZAP ? -0.7f : m == DRUM_BEND ? -0.6f : m == DRUM_SPARK ? -0.75f : -0.85f;
    const float snap = 24.0f * s->sa, cl = s->cl * lvl, ci = s->ci, mi = s->mi, m2i = s->m2i, pamt = s->pamt;
    const float f1 = s->f1, f2 = s->f2, nd = s->nd, nm = s->nm, drk = s->drk, bpg = s->sc.k * nd * nm;
    float cph = s->cph, mph = s->mph, m2ph = s->m2ph, cn = s->cn;
    uint32_t r = v->rng, i = 0, j;
    if (s->aL <= 0.0f)
        return 0;
    while (i < n) {                   /* (one loop a model's kind: no choice inside the frames) */
        uint32_t len = n - i < KF_SEG ? n - i : KF_SEG;
        kf_seg_t e;
        kf_seg(s, ad, len, sa, -0.9f, &e);
        if (m == DRUM_ZAP || m == DRUM_BEND) {
            const int lp = m == DRUM_BEND;
            for (j = 0; j < len; j++, i++) {
                float y = kf_sin01(kf_pm(cph + f1 * e.p * kf_sin01(mph)));
                mph = kf_wrap(mph + mi);
                cph = kf_wrap(cph + fm_minf(ci * (1.0f + pamt * e.p + snap * e.q), 0.45f));
                if (lp)
                    y = svf_tick(&s->sf, &s->sc, y, SVF_LP);
                else if (drk > 0.0f)
                    y = (1.0f + drk) * y / (1.0f + drk * fm_fabsf(y));
                out[i] += y * e.a * lvl + (cn > 1e-4f ? dsp_noise(&r) * cn * cl : 0.0f);
                cn *= ck;
                e.a += e.da, e.p += e.dp, e.q += e.dq;
            }
        } else if (m == DRUM_SPARK) {
            for (j = 0; j < len; j++, i++) {
                float x = dsp_noise(&r);
                float y = kf_sin01(cph) * (1.0f - nm) + svf_tick(&s->sf, &s->sc, x, SVF_BP) * bpg;
                cph = kf_wrap(cph + fm_minf(ci * (1.0f + pamt * e.p + snap * e.q), 0.45f));
                out[i] += y * e.a * lvl + x * cn * cl;
                cn *= ck;
                e.a += e.da, e.p += e.dp, e.q += e.dq;
            }
        } else if (f2 > 0.0f) {       /* SHEEN: two sine modulators, noise mixed in */
            for (j = 0; j < len; j++, i++) {
                float x = dsp_noise(&r), y;
                y = kf_sin01(kf_pm(cph + f1 * kf_sin01(mph) + f2 * kf_sin01(m2ph)));
                mph = kf_wrap(mph + mi);
                m2ph = kf_wrap(m2ph + m2i);
                cph = kf_wrap(cph + fm_minf(ci * (1.0f + snap * e.q), 0.45f));
                y = svf_tick(&s->sf, &s->sc, y * (1.0f - nm) + x * nm, SVF_HP);
                out[i] += y * e.a * lvl + x * cn * cl;
                cn *= ck;
                e.a += e.da, e.q += e.dq;
            }
        } else {                      /* CHIP, GLASS: a sine and the noise modulate */
            for (j = 0; j < len; j++, i++) {
                float x = dsp_noise(&r), y;
                y = kf_sin01(kf_pm(cph + f1 * kf_sin01(mph) + nd * x));
                mph = kf_wrap(mph + mi);
                cph = kf_wrap(cph + fm_minf(ci * (1.0f + snap * e.q), 0.45f));
                y = svf_tick(&s->sf, &s->sc, y, SVF_HP);
                out[i] += y * e.a * lvl + x * cn * cl;
                cn *= ck;
                e.a += e.da, e.q += e.dq;
            }
        }
    }
    s->sf.ic1 = fm_flush(s->sf.ic1);
    s->sf.ic2 = fm_flush(s->sf.ic2);
    s->cph = cph, s->mph = mph, s->m2ph = m2ph, s->cn = fm_flush(cn);
    v->rng = r;
    return s->aL > 0.0f || cn * cl > S_;
}

void kfm_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv) { kf_on(v, n, m, g, hv); }
int kfm_run(kit_voice_t *v, float *out, uint32_t n) { return kf_run(v, out, n); }
