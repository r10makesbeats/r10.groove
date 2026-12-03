/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ORGAN engine (organ.h). A voice is one unit phasor at half the note's frequency (z *= e^jw: exact pitch, no
 * table) and the sine recurrence (sin k th = 2 cos th sin (k-1) th - sin (k-2) th: two operations a harmonic) up to
 * harmonic 16, each at its weight: the drawbars' (harmonics 1 3 2 4 6 8 10 12 16), LEAK's (the ones no drawbar
 * plays) and the percussion's (4 or 6). The weights are worked out at control rate (organ_targets: the drawbars'
 * 3 dB steps, the foldback, the Nyquist fade, the normalisation by their sum) and ramped across a block when they
 * move (a drawbar under an LFO, the percussion's decay); a block where nothing moves runs the steady loop. The key
 * click is a few ms of low-passed noise in its own pass. The scanner is the post hook (ORGAN_POST): a 128-sample
 * float line at the full rate swept by a sine. */
#include "organ.h"
#include "../voice/cost_tables.h"
#include "osc.h"
#include "dsp_kit.h"

#define ORG_NH 16u                    /* harmonics of f / 2 */
#define ORG_Q 1024.0f                 /* the targets' fixed point */
#define ORG_FOLD_HZ 5920.0f           /* the top wheel: a partial above it folds back an octave */
#define ORG_PEAK 0.75f                /* the normalisation: a voice's weights sum to this at most */
#define ORG_CLICK_MS 8.0f             /* the key click's T60 */
#define ORG_CLICK_HZ 3000.0f          /* its low-pass */
#define ORG_CLICK_LVL 0.25f           /* its rms at CLICK 100 % and a full hit */
#define ORG_PERC_FAST 300.0f          /* the percussion's T60 (ms) */
#define ORG_PERC_SLOW 1200.0f

enum { OF_DIRTY = 1u, OF_SLOW = 2u };
enum { OQ_LEAK = ORGAN_DRAWBARS, OQ_PLVL, OQ_CLICK, OQ_N };

typedef struct {
    float c, s, kr, ki;               /* the unit phasor at f / 2 and its rotation */
    float w[ORG_NH];                  /* each harmonic's weight now (the normalisation in it) */
    int16_t q[OQ_N];                  /* the targets x ORG_Q: the 9 drawbars (0..8), LEAK, P LVL (0: PERC off), CLICK */
    uint8_t rsh, gate, perc, flags;   /* rsh: the voice's rate; perc: the struck harmonic (4, 6), 0 none */
    float f0;                         /* the 8' pitch (Hz) */
    float pe;                         /* the percussion's envelope (1 -> 0) */
    float ce, clp;                    /* the click's envelope and its low-pass state */
    uint32_t rng;
} organ_t;

typedef char grv_organ_fits[sizeof(organ_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

/* the drawbars' harmonics of f / 2: 16' 5 1/3' 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1' */
static const uint8_t ORG_HARM[ORGAN_DRAWBARS] = {1, 3, 2, 4, 6, 8, 10, 12, 16};
/* LEAK: the harmonics no drawbar plays, faintly (dB at LEAK 100 %): the neighbouring wheels' crosstalk */
static const uint8_t ORG_LEAK_H[7] = {5, 7, 9, 11, 13, 14, 15};
static const float ORG_LEAK_DB[7] = {-30.0f, -33.0f, -35.0f, -37.0f, -39.0f, -41.0f, -43.0f};

static const char *const grv_org_perc[3] = {"OFF", "2ND", "3RD"};
static const char *const grv_org_pdec[2] = {"FAST", "SLOW"};
static const char *const grv_org_vib[ORGAN_VIBS] = {"OFF", "V1", "V2", "V3", "C1", "C2", "C3"};

const param_def_t ORGAN_PARAMS[ORGAN_NPARAMS] = {
    {"16'", 0, 8, 8, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 8.0f},
    {"5 1/3'", 0, 8, 8, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 8.0f},
    {"8'", 0, 8, 8, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 8.0f},
    {"4'", 0, 8, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 8.0f},
    {"2 2/3'", 0, 8, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 8.0f},
    {"2'", 0, 8, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 8.0f},
    {"1 3/5'", 0, 8, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 8.0f},
    {"1 1/3'", 0, 8, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 8.0f},
    {"1'", 0, 8, 0, PF_INT, PC_LIN, 0, 0, 0, 0.0f, 8.0f},
    {"PERC", 0, 2, ORGAN_PERC_OFF, PF_ENUM, PC_LIN, 0, 0, grv_org_perc, 0.0f, 0.0f},
    {"P DEC", 0, 1, ORGAN_PDEC_FAST, PF_ENUM, PC_LIN, 0, 0, grv_org_pdec, 0.0f, 0.0f},
    {"P LVL", 0, 100, 60, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},     /* the percussion's level */
    {"CLICK", 0, 100, 35, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},     /* the key contacts' burst */
    {"LEAK", 0, 100, 15, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},      /* the neighbouring wheels' crosstalk */
    {"VIB", 0, ORGAN_VIBS - 1, ORGAN_VIB_C3, PF_ENUM, PC_LIN, 0, 0, grv_org_vib, 0.0f, 0.0f},   /* the scanner */
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
};

void organ_register(void) { params_register(PG_ENGINE, ENG_ORGAN, ORGAN_PARAMS, ORGAN_NPARAMS); }

static float fraw(const engine_note_t *n, uint32_t id)
{
    return n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
}
static int32_t iraw(const engine_note_t *n, uint32_t id)
{
    return params_clamp(&ORGAN_PARAMS[id], n->get(n->ctx, PID_ENGINE + id));
}

/* a drawbar's level: 3 dB a step down from 8, 0 off (between 0 and 1 a straight fade: an LFO crosses it smoothly) */
static float bar_lin(float d)
{
    d = fm_clampf(d, 0.0f, 8.0f);
    return d <= 0.0f ? 0.0f : fm_minf(d, 1.0f) * fm_db2lin(-3.0f * (8.0f - fm_maxf(d, 1.0f)));
}

/* each harmonic's weight (tw) for the targets and a percussion envelope pe: the drawbars (folded back an octave
 * above the top wheel), LEAK's faint ones, the percussion; normalised by their sum (the percussion's level counts
 * while PERC is on, struck or not: its drop of the drawbars); faded out near the voice's Nyquist */
static void organ_targets(const organ_t *v, float pe, float *tw)
{
    float sr = ENGINE_SR[v->rsh < ENGINE_RATES ? v->rsh : 0u], half = 0.5f * v->f0, sum = 0.0f, g, leak, top, iw;
    uint32_t i, k, hi = 0;
    for (k = 0; k < ORG_NH; k++)
        tw[k] = 0.0f;
    for (i = 0; i < ORGAN_DRAWBARS; i++) {
        float l = bar_lin((float)v->q[i] * (1.0f / ORG_Q));
        uint32_t h = ORG_HARM[i];
        while (!(h & 1u) && (float)h * half > ORG_FOLD_HZ)
            h >>= 1;
        tw[h - 1u] += l;
        sum += l;
        if (l > 0.0f && h > hi)
            hi = h;
    }
    /* (the leak reaches the wheels above 2' only when a drawbar above it is out: a low registration keeps its short
     * recurrence) */
    leak = (float)v->q[OQ_LEAK] * (1.0f / ORG_Q);
    if (leak > 0.151f) {              /* past its default (15 %) LEAK opens wide: x10 at 100 % (a worn console) */
        float e = (leak - 0.151f) * (1.0f / 0.849f);
        leak *= 1.0f + 9.0f * e * e;
    }
    if (leak > 0.0f)
        for (i = 0; i < 7u && (ORG_LEAK_H[i] < 8u || hi > 8u); i++) {
            float l = leak * fm_db2lin(ORG_LEAK_DB[i]);
            tw[ORG_LEAK_H[i] - 1u] += l;
            sum += l;
        }
    sum += (float)v->q[OQ_PLVL] * (1.0f / ORG_Q);
    g = ORG_PEAK / fm_maxf(sum, 1.0f);
    if (v->perc)
        tw[v->perc - 1u] += pe * (float)v->q[OQ_PLVL] * (1.0f / ORG_Q);
    top = 0.40f * sr;
    iw = 1.0f / (0.05f * sr);
    for (k = 0; k < ORG_NH; k++)
        tw[k] *= g * fm_clampf((top - (float)(k + 1u) * half) * iw, 0.0f, 1.0f);
}

/* the live targets: the drawbars and LEAK (P LVL and CLICK are the note-on's) */
static int read_live(organ_t *v, const engine_note_t *n)
{
    int ch = 0;
    uint32_t i;
    for (i = 0; i <= OQ_LEAK; i++) {
        float x = fraw(n, i < ORGAN_DRAWBARS ? i : ORGAN_LEAK);
        int16_t q;
        x = i < ORGAN_DRAWBARS ? fm_clampf(x, 0.0f, 8.0f) : fm_clampf(x * 0.01f, 0.0f, 1.0f);
        q = (int16_t)(x * ORG_Q + 0.5f);
        ch |= q != v->q[i];
        v->q[i] = q;
    }
    return ch;
}

/* the 8' pitch: note + OCT octaves folded into C1 .. C8, the track's tuning on top (engine.h) */
static float organ_hz(const engine_note_t *n)
{
    float p = (float)n->note + 12.0f * (float)iraw(n, ORGAN_OCT);
    while (p > 108.0f)                /* the playable range: C1 .. C8 (OCT folds by octaves) */
        p -= 12.0f;
    while (p < 24.0f)
        p += 12.0f;
    return 440.0f * fm_exp2f((p + n->pitch - 69.0f) * (1.0f / 12.0f));
}

/* the phasor's rotation at f / 2 (phase continuous: a retune under a held note only turns it faster or slower) */
static void organ_tune(organ_t *v, float f0, float dt)
{
    float wn = FM_TWO_PI * 0.5f * f0 * dt, cw = fm_cosf(wn), sw = fm_sinf(wn), nrm = 1.0f / fm_sqrtf(cw * cw + sw * sw);
    v->f0 = f0;
    v->kr = cw * nrm;
    v->ki = sw * nrm;
}

static void organ_on(void *vv, const engine_note_t *n)
{
    organ_t *v = (organ_t *)vv;
    float vel;
    int32_t perc = iraw(n, ORGAN_PERC);
    v->rsh = (uint8_t)n->rsh;
    v->gate = 1;
    organ_tune(v, organ_hz(n), n->dt);
    v->c = 1.0f;                      /* the output is the sines: they start at 0 (no click of their own) */
    v->s = 0.0f;
    read_live(v, n);
    /* P LVL widened (osc.h): 60 % as ever, x4 at 100 % (the percussion over the drawbars, which the sum then drops) */
    v->q[OQ_PLVL] = (int16_t)(perc != ORGAN_PERC_OFF
                                  ? osc_wide_u((float)iraw(n, ORGAN_PLVL) * 0.01f, 0.6f, 0.0f, 7.5f) * ORG_Q + 0.5f
                                  : 0.0f);
    v->q[OQ_CLICK] = (int16_t)((float)iraw(n, ORGAN_CLICK) * 0.01f * ORG_Q + 0.5f);
    /* single trigger: the percussion strikes only a note that starts the group (every note of a chord does) */
    v->perc = (uint8_t)(perc == ORGAN_PERC_OFF || n->legato != ENGINE_LEGATO_NONE ? 0u
                        : perc == ORGAN_PERC_2ND ? 4u : 6u);
    v->pe = v->perc ? 1.0f : 0.0f;
    v->flags = (uint8_t)(iraw(n, ORGAN_PDEC) == ORGAN_PDEC_SLOW ? OF_SLOW : 0u);
    vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f);
    v->ce = (float)v->q[OQ_CLICK] * (1.0f / ORG_Q) * (0.6f + 0.4f * vel);   /* a soft hit: a softer contact */
    v->clp = 0.0f;
    v->rng = 0x9E3779B9u ^ ((uint32_t)n->note * 2654435761u);
    organ_targets(v, v->pe, v->w);
}

static void organ_off(void *vv)
{
    organ_t *v = (organ_t *)vv;
    if (!v->gate)
        return;
    v->gate = 0;
    v->ce = fm_maxf(v->ce, 0.4f * (float)v->q[OQ_CLICK] * (1.0f / ORG_Q));   /* the contacts opening: softer */
}

void organ_control(void *vv, const engine_note_t *n)
{
    organ_t *v = (organ_t *)vv;
    float f0 = organ_hz(n);
    if (read_live(v, n))
        v->flags |= OF_DIRTY;
    if (fm_fabsf(f0 - v->f0) > 1e-4f * v->f0) {   /* the track's tuning moved: the wheels follow (the top fold too) */
        organ_tune(v, f0, n->dt);
        v->flags |= OF_DIRTY;
    }
}

/* the sample loops, one per top harmonic (4, 8, 12, 16: a registration with no high drawbars runs a shorter
 * recurrence) and per steady / ramped weights, each fully unrolled: the phasor, the recurrence to harmonic NH, the
 * weights fixed (STEADY) or ramped from w to tw across the block */
#define ORG_LOOP(NAME, NH, RAMP)                                                                                   \
    static void NAME(organ_t *v, float *out, uint32_t n, const float *tw)                                         \
    {                                                                                                              \
        float c = v->c, s = v->s, kr = v->kr, ki = v->ki, w[ORG_NH], d[ORG_NH], fn = 1.0f / (float)n, a0;         \
        uint32_t i, k;                                                                                             \
        for (k = 0; k < (NH); k++) {                                                                               \
            w[k] = v->w[k];                                                                                        \
            d[k] = (RAMP) ? (tw[k] - w[k]) * fn : 0.0f;                                                            \
        }                                                                                                          \
        for (i = 0; i < n; i++) {                                                                                  \
            float t = kr * c - ki * s, c2, xm = 0.0f, x, y;                                                        \
            s = ki * c + kr * s;                                                                                   \
            c = t;                                                                                                 \
            c2 = 2.0f * c;                                                                                         \
            x = s;                                                                                                 \
            if (RAMP)                                                                                              \
                w[0] += d[0];                                                                                      \
            y = w[0] * s;                                                                                          \
            for (k = 1; k < (NH); k++) {                                                                           \
                float xn = c2 * x - xm;                                                                            \
                xm = x;                                                                                            \
                x = xn;                                                                                            \
                if (RAMP)                                                                                          \
                    w[k] += d[k];                                                                                  \
                y += w[k] * xn;                                                                                    \
            }                                                                                                      \
            out[i] += y;                                                                                           \
        }                                                                                                          \
        /* back on the unit circle (rounding would drift a long held note) */                                    \
        a0 = fm_rsqrtf(c * c + s * s);                                                                             \
        v->c = c * a0;                                                                                             \
        v->s = s * a0;                                                                                             \
        if (RAMP)                                                                                                  \
            for (k = 0; k < ORG_NH; k++)                                                                           \
                v->w[k] = tw[k];                                                                                   \
        (void)d;                                                                                                   \
    }

ORG_LOOP(loop_steady4, 4u, 0)
ORG_LOOP(loop_steady8, 8u, 0)
ORG_LOOP(loop_steady12, 12u, 0)
ORG_LOOP(loop_steady16, 16u, 0)
ORG_LOOP(loop_ramp4, 4u, 1)
ORG_LOOP(loop_ramp8, 8u, 1)
ORG_LOOP(loop_ramp12, 12u, 1)
ORG_LOOP(loop_ramp16, 16u, 1)

/* the key click: low-passed noise under a fast decay, its rms the same at every rate */
static void loop_click(organ_t *v, float *out, uint32_t n, float sr)
{
    /* past CLICK's default (35 %) the burst lasts longer and opens up: x8 (64 ms) and 3 kHz -> 6 kHz at 100 %, its
     * level down as it lengthens (by its fourth root: a longer burst at full level would top the drawbars past full
     * scale) */
    float x = fm_maxf((float)v->q[OQ_CLICK] * (1.0f / ORG_Q) - 0.35f, 0.0f) * (1.0f / 0.65f), ms = ORG_CLICK_MS;
    float hz = ORG_CLICK_HZ, a, k, e = v->ce, lp = v->clp, g = ORG_CLICK_LVL;
    if (x > 0.0f) {
        float m = fm_exp2f(3.0f * x * x);
        ms *= m;
        hz *= fm_exp2f(x * x);
        g *= fm_rsqrtf(fm_sqrtf(m));
    }
    a = dsp_lp1(hz, sr);
    k = dsp_t60(ms, sr);
    g *= fm_sqrtf(3.0f * (2.0f - a) / a);
    uint32_t i, r = v->rng;
    for (i = 0; i < n; i++) {
        lp += a * (dsp_noise(&r) - lp);
        out[i] += g * e * lp;
        e *= k;
    }
    v->ce = e < 1e-5f ? 0.0f : e;
    v->clp = fm_flush(lp);
    v->rng = r;
}

static int organ_render(void *vv, float *out, uint32_t n)
{
    organ_t *v = (organ_t *)vv;
    float sr = ENGINE_SR[v->rsh < ENGINE_RATES ? v->rsh : 0u], tw[ORG_NH];
    int moving = (v->flags & OF_DIRTY) != 0;
    uint32_t k;
    if (!n)
        return 1;
    if (v->pe > 0.0f) {               /* the percussion decays across the block: its weight ramps */
        float t60 = (v->flags & OF_SLOW) ? ORG_PERC_SLOW : ORG_PERC_FAST;
        v->pe *= fm_expf(-6.9077553f * (float)n / (t60 * 0.001f * sr));
        if (v->pe < 1e-4f)
            v->pe = 0.0f;
        moving = 1;
    }
    if (moving) {
        float dmax = 0.0f;
        organ_targets(v, v->pe, tw);
        for (k = 0; k < ORG_NH; k++)
            dmax = fm_maxf(dmax, fm_fabsf(tw[k] - v->w[k]));
        v->flags &= (uint8_t)~OF_DIRTY;
        moving = dmax > 1e-7f;
    }
    {   /* the highest harmonic heard now or at the block's end, in fours */
        uint32_t top = 0;
        for (k = 0; k < ORG_NH; k++)
            if (v->w[k] != 0.0f || (moving && tw[k] != 0.0f))
                top = k + 1u;
        top = (top + 3u) >> 2;
        /* direct calls, not through a pointer (tools/target_budget.sh follows calls, not pointers) */
        if (moving) {
            if (top <= 1u)
                loop_ramp4(v, out, n, tw);
            else if (top == 2u)
                loop_ramp8(v, out, n, tw);
            else if (top == 3u)
                loop_ramp12(v, out, n, tw);
            else
                loop_ramp16(v, out, n, tw);
        } else if (top <= 1u) {
            loop_steady4(v, out, n, tw);
        } else if (top == 2u) {
            loop_steady8(v, out, n, tw);
        } else if (top == 3u) {
            loop_steady12(v, out, n, tw);
        } else {
            loop_steady16(v, out, n, tw);
        }
    }
    if (v->ce > 0.0f)
        loop_click(v, out, n, sr);
    return 1;                         /* a held organ sounds on: the amp envelope ends the voice */
}

const engine_ops_t ORGAN_OPS = {"ORGAN", organ_on, organ_off, organ_render};

/* ------------------------------------------------------------- the scanner --- */
/* a float line at the full rate (2.9 ms) swept by a sine around 0.6 ms: the vibrato's swing (peak to peak) V1 0.3,
 * V2 0.6, V3 1.0 ms; C1-C3 the same half and half with the dry. The depth and the dry / wet gains ramp across a
 * block (a mode change glides). The line is written in every mode, so a change from OFF starts clean */
#define ORG_LINE 128u
#define ORG_SCAN_HZ 6.9f
#define ORG_SCAN_MS 0.6f              /* the sweep's centre */
typedef struct {
    float ph, amp, dg, wg;            /* the scanner's phase (cycles), its swing now (samples, half), dry, wet */
    uint32_t w, quiet;                /* the write index; frames of silent input */
    float line[ORG_LINE];
} organ_post_t;

typedef char grv_organ_post_fits[sizeof(organ_post_t) <= ENGINE_POST_BYTES ? 1 : -1];

static void organ_post_reset(void *mem)
{
    organ_post_t *p = (organ_post_t *)mem;
    uint32_t i;
    p->ph = p->amp = p->wg = 0.0f;
    p->dg = 1.0f;
    p->w = 0;
    p->quiet = ORG_LINE * 2u;
    for (i = 0; i < ORG_LINE; i++)
        p->line[i] = 0.0f;
}

static int organ_post_run(void *mem, float *x, float *y, uint32_t n, engine_getf_fn get, const void *ctx)
{
    static const float SWING_MS[4] = {0.0f, 0.3f, 0.6f, 1.0f};
    organ_post_t *p = (organ_post_t *)mem;
    float sr = ENGINE_SR[0], fn = 1.0f / (float)(n ? n : 1u);
    int32_t mode = (int32_t)fm_clampf(get(ctx, PID_ENGINE + ORGAN_VIB) + 0.5f, 0.0f, (float)(ORGAN_VIBS - 1));
    uint32_t depth = mode == ORGAN_VIB_OFF ? 0u : mode <= ORGAN_VIB_V3 ? (uint32_t)mode : (uint32_t)mode - 3u;
    float ta = depth ? 0.5f * SWING_MS[depth] * 0.001f * sr : p->amp;   /* (OFF keeps the swing: a glide back) */
    float tdg = mode == ORGAN_VIB_OFF ? 1.0f : mode <= ORGAN_VIB_V3 ? 0.0f : 0.5f;
    float twg = mode == ORGAN_VIB_OFF ? 0.0f : mode <= ORGAN_VIB_V3 ? 1.0f : 0.5f;
    float a = p->amp, da = (ta - a) * fn, dg = p->dg, ddg = (tdg - dg) * fn, wg = p->wg, dwg = (twg - wg) * fn;
    float ph = p->ph, inc = ORG_SCAN_HZ / sr, d0 = ORG_SCAN_MS * 0.001f * sr, pk = 0.0f;
    uint32_t i, w = p->w;
    if (dg == 1.0f && tdg == 1.0f && wg == 0.0f && twg == 0.0f) {   /* OFF: the dry untouched, the line kept */
        for (i = 0; i < n; i++) {
            p->line[w] = x[i];
            w = (w + 1u) & (ORG_LINE - 1u);
            y[i] = x[i];
            pk = fm_maxf(pk, fm_fabsf(x[i]));
        }
        ph += inc * (float)n;
    } else {
        for (i = 0; i < n; i++) {
            float dl, pos, fr, s0, s1, o;
            uint32_t ip;
            a += da;
            dg += ddg;
            wg += dwg;
            ph += inc;
            ph = ph >= 1.0f ? ph - 1.0f : ph;
            p->line[w] = x[i];
            dl = d0 + a * osc_sin(ph);
            pos = (float)(w + ORG_LINE) - dl;
            ip = (uint32_t)pos;
            fr = pos - (float)ip;
            s0 = p->line[ip & (ORG_LINE - 1u)];
            s1 = p->line[(ip + 1u) & (ORG_LINE - 1u)];
            pk = fm_maxf(pk, fm_fabsf(x[i]));
            o = dg * x[i] + wg * (s0 + fr * (s1 - s0));
            x[i] = o;
            y[i] = o;
            w = (w + 1u) & (ORG_LINE - 1u);
        }
    }
    p->ph = ph - fm_floorf(ph);
    p->amp = ta;
    p->dg = tdg;
    p->wg = twg;
    p->w = w;
    p->quiet = pk > 1e-9f ? 0u : p->quiet + n;
    if (p->quiet > 4u * ORG_LINE)
        p->quiet = 4u * ORG_LINE;
    return p->quiet < 2u * ORG_LINE;  /* the line's tail has run out */
}

const engine_post_t ORGAN_POST = {organ_post_reset, organ_post_run, CT_ORGAN_POST_PM};   /* (the scanner at C3:
                                                                                         * voice/cost_tables.h) */
