/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The SUB engine (sub.h). The fundamental is a unit phasor (z *= e^jw, its rotation set once a block from the
 * block's mean increment, so a glide or a drop steps its pitch per block with the phase continuous); harmonics 2..7 by
 * the sine recurrence (sin k th = 2 cos th sin (k-1) th - sin (k-2) th: two operations a harmonic, no aliasing),
 * each at a weight from WAVE and HARM (with no odd harmonics, at WAVE 0, only 2 and 3 run). The weights, the level,
 * the drive's mix and the low-pass corner are worked out at a block's two ends (the current values and the control
 * hook's targets) and ramped straight across it; the pitch (the note, the glide's and the drop's offsets in
 * semitones, each decaying exponentially) is turned into an increment at both ends. The click is a damped rotating phasor (pitch and decay in one complex
 * multiply), dropped under -100 dB. */
#include "sub.h"
#include "osc.h"
#include "dsp_kit.h"

#define SUB_NH 7u                     /* harmonics 1..7 */
#define SUB_PEAK 0.70f                /* the oscillator's peak (the click adds at most SUB_CLICK_MAX) */
#define SUB_CLICK_MAX 0.25f
#define SUB_CLICK_MS 10.0f            /* the click's T60 at the defaults */
#define SUB_SAT_K 3.5f                /* the drive's saturator: tanh(k x), matched to the clean peak */

typedef struct {
    float c, s, inc, dt;              /* the fundamental's unit phasor; increment (cycles a frame); sample period */
    float note, goff, glg, doff, dlg; /* target pitch (semitones); glide and drop offsets and their log2 rates a frame */
    float wv, hv, twv, thv;           /* WAVE, HARM now and their targets (0..1) */
    float g, tg;                      /* level now, target (the normalisation) */
    float dr, tdr;                    /* the drive's mix now, target */
    float tc, ttc, ts;                /* the low-pass coefficient now, target; its state */
    float kr, ki, cc, cs;             /* the click's rotation and phasor (the output is cs) */
    float f0;                         /* the note's pitch in Hz (the band limit) */
    float pit;                        /* the track's tuning (semitones, engine.h) on top of note, glide and drop */
    uint8_t live, gate, click, rsh;   /* live: the state runs (a legato note keeps it) */
} sub_t;

typedef char grv_sub_fits[sizeof(sub_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

static const char *const grv_sub_modes[SUB_MODES] = {"LEGATO", "RETRIG", "POLY"};

const param_def_t SUB_PARAMS[SUB_NPARAMS] = {
    {"MODE", 0, SUB_MODES - 1, SUB_LEGATO, PF_ENUM, PC_LIN, 0, PF_NOLOCK, grv_sub_modes, 0.0f, 0.0f},
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
    {"WAVE", 0, 100, 0, PF_PCT, PC_LIN, 70, 0, 0, 0.0f, 1.0f},        /* sine .. triangle .. rounded square */
    {"HARM", 0, 100, 20, PF_PCT, PC_LIN, 71, 0, 0, 0.0f, 1.0f},       /* the 2nd and 3rd harmonics */
    {"DROP", 0, 24, 0, PF_ST, PC_LIN, 0, 0, 0, 0.0f, 24.0f},          /* the attack's pitch drop (semitones) */
    {"D TIME", 0, 127, 64, PF_MS, PC_EXP, 0, 0, 0, 5.0f, 500.0f},     /* how long the drop takes to settle */
    {"GLIDE", 0, 127, 0, PF_MS, PC_SQR, 5, 0, 0, 0.0f, 500.0f},       /* portamento (0: none) */
    {"CLICK", 0, 100, 25, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},       /* the attack transient */
    {"C TONE", 0, 127, 76, PF_HZ, PC_EXP, 0, 0, 0, 40.0f, 17668.39f}, /* the click's pitch (1.53 kHz kept) */
    {"DRIVE", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* saturation, mixed in */
    {"TONE", 0, 127, 100, PF_HZ, PC_EXP, 74, 0, 0, 25.0f, 12218.70f}, /* the low-pass corner (3.28 kHz kept) */
    {"VELO", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* how much velocity raises the click */
};

void sub_register(void) { params_register(PG_ENGINE, ENG_SUB, SUB_PARAMS, SUB_NPARAMS); }

static float fraw(const engine_note_t *n, uint32_t id)
{
    return n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id);
}
static float fpar(const engine_note_t *n, uint32_t id) { return params_physf(&SUB_PARAMS[id], fraw(n, id)); }
static float ipar(const engine_note_t *n, uint32_t id)
{
    return params_phys(&SUB_PARAMS[id], params_clamp(&SUB_PARAMS[id], n->get(n->ctx, PID_ENGINE + id)));
}

/* the harmonics' weights (1..7) for a WAVE and a HARM, harmonics above top Hz faded out over the 1.5 kHz under it.
 * WAVE 0..0.5: sine to triangle (odd k at +-1 / k^2), 0.5..1: triangle to the rounded square (odd k at sigma_k / k,
 * the Lanczos sigma over nine harmonics); HARM adds the 2nd (to 0.55) and the 3rd (to 0.3) */
static void weights(float wave, float harm, float f0, float top, float *w)
{
    static const float TRI[SUB_NH] = {1.0f, 0.0f, -1.0f / 9.0f, 0.0f, 1.0f / 25.0f, 0.0f, -1.0f / 49.0f};
    static const float SQ[SUB_NH] = {1.0f, 0.0f, 0.2757f, 0.0f, 0.1129f, 0.0f, 0.0376f};
    uint32_t k;
    float a = wave < 0.5f ? 2.0f * wave : 1.0f, b = wave < 0.5f ? 0.0f : 2.0f * wave - 1.0f;
    for (k = 0; k < SUB_NH; k++) {
        float x = a * (TRI[k] + b * (SQ[k] - TRI[k]));
        if (k == 0u)
            x = 1.0f;
        else if (k == 1u)
            x = 0.55f * harm;
        else if (k == 2u)
            x += 0.3f * harm;
        w[k] = k ? x * fm_clampf((top - (float)(k + 1u) * f0) * (1.0f / 1500.0f), 0.0f, 1.0f) : x;
    }
}

/* the waveform's peak at weights w (32 phases and a margin for between them) */
static float wpeak(const float *w)
{
    float pk = 0.05f;
    uint32_t j, k;
    for (j = 0; j < 32u; j++) {
        float ph = ((float)j + 0.5f) * (1.0f / 32.0f), x = osc_sin(ph), c2 = 2.0f * osc_sin(ph + 0.25f), xm = 0.0f;
        float y = x;
        for (k = 1; k < SUB_NH; k++) {
            float xn = c2 * x - xm;
            xm = x;
            x = xn;
            y += w[k] * xn;
        }
        pk = fm_maxf(pk, fm_fabsf(y));
    }
    return pk * 1.06f;
}

static float top_of(const sub_t *v) { return 0.4f / v->dt; }   /* the band limit: 0.4 of the voice's rate */

static float level_of(const sub_t *v, float wave, float harm)
{
    float w[SUB_NH];
    weights(wave, harm, v->f0, top_of(v), w);
    return SUB_PEAK / wpeak(w);
}

static void targets(sub_t *v, const engine_note_t *n)
{
    float wv = fpar(n, SUB_WAVE), hv = fpar(n, SUB_HARM);
    if (wv != v->twv || hv != v->thv) {   /* the peak scan only when the shape moved */
        v->twv = wv;
        v->thv = hv;
        v->tg = level_of(v, wv, hv);
    }
    v->tdr = fpar(n, SUB_DRIVE);
    /* (TONE's widened low end held at 0.12 of the note: a high note under the lowest TONE stays heard, -18 dB) */
    v->ttc = dsp_lp1(fm_maxf(fpar(n, SUB_TONE), 0.12f * v->f0), n->sr);
}

/* the attack: the click (added to one still ringing: no step) and the drop */
static void attack(sub_t *v, const engine_note_t *n)
{
    float vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f), vs = ipar(n, SUB_VELO);
    float amp = SUB_CLICK_MAX * ipar(n, SUB_CLICK) * (1.0f - vs * (1.0f - vel)) * (n->accent ? 1.0f : 0.85f);
    float ct = ipar(n, SUB_CTONE), cd = params_phys(&SUB_PARAMS[SUB_CTONE], SUB_PARAMS[SUB_CTONE].def);
    float ck = ipar(n, SUB_CLICK) - 0.25f, t60 = SUB_CLICK_MS;
    float w = FM_TWO_PI * fm_minf(ct, 0.4f * n->sr) * n->dt, cw = fm_cosf(w), sw = fm_sinf(w), r, dtime;
    /* the click rings longer the lower its pitch (a low one a thump, the same cycles as at the default's 1.5 kHz
     * a sqrt), and past CLICK's default longer still (x32 at 100 %: a knock, then a ping): at the defaults 10 ms */
    if (ct != cd)
        t60 *= fm_sqrtf(cd / ct);
    if (ck > 0.0f)
        t60 *= fm_exp2f(5.0f * ck * ck * (1.0f / (0.75f * 0.75f)));
    r = dsp_t60(t60, n->sr) / fm_sqrtf(cw * cw + sw * sw);
    dtime = ipar(n, SUB_DTIME);
    v->kr = r * cw;
    v->ki = r * sw;
    /* During fast retriggers a low click can still be ringing. Keep its output
     * (the imaginary part) continuous, limiting only the new excitation. */
    v->cc += amp;
    if (v->cc > 0.0f && v->cc * v->cc + v->cs * v->cs > SUB_CLICK_MAX * SUB_CLICK_MAX)
        v->cc = fm_sqrtf(fm_maxf(0.0f, SUB_CLICK_MAX * SUB_CLICK_MAX - v->cs * v->cs));
    v->click = amp > 0.0f || v->click;
    v->doff = ipar(n, SUB_DROP);
    /* the drop settles to 5 % in D TIME (three time constants), as log2 a frame */
    v->dlg = -3.0f * FM_LOG2E / (dtime * 0.001f * n->sr);
}

static void sub_on(void *vv, const engine_note_t *n)
{
    sub_t *v = (sub_t *)vv;
    int keep = v->live && (n->legato == ENGINE_LEGATO_SLIDE || n->legato == ENGINE_LEGATO_RETRIG);
    float p = (float)n->note + 12.0f * ipar(n, SUB_OCT), glide = ipar(n, SUB_GLIDE), from = v->note + v->goff;
    while (p > 96.0f)                 /* C0 .. C7 (OCT folds by octaves) */
        p -= 12.0f;
    while (p < 12.0f)
        p += 12.0f;
    v->dt = n->dt;
    v->rsh = (uint8_t)n->rsh;
    v->gate = 1;
    v->pit = n->pitch;
    v->f0 = 440.0f * fm_exp2f((p + v->pit - 69.0f) * (1.0f / 12.0f));
    if (keep) {                       /* the voice that sounds: from the pitch it has, its phase kept */
        v->goff = glide > 0.5f ? from - p : 0.0f;
        v->glg = glide > 0.5f ? -6.0f * FM_LOG2E / (glide * 0.001f * n->sr) : 0.0f;   /* 0.25 % in GLIDE */
        v->note = p;
        if (n->legato == ENGINE_LEGATO_RETRIG)
            attack(v, n);
        targets(v, n);                /* (the band limit follows the new note) */
        v->tg = level_of(v, v->twv, v->thv);
        return;
    }
    v->c = 1.0f;                      /* the output is the imaginary part: it starts at 0 (no click) */
    v->s = 0.0f;
    v->note = p;
    v->goff = v->glg = 0.0f;
    v->cc = v->cs = 0.0f;
    v->click = 0;
    v->ts = 0.0f;
    v->live = 1;
    v->twv = -1.0f;                   /* (forces the level's scan) */
    attack(v, n);
    targets(v, n);
    v->wv = v->twv;
    v->hv = v->thv;
    v->g = v->tg;
    v->dr = v->tdr;
    v->tc = v->ttc;
    v->inc = osc_inc(v->note + v->doff + v->pit, v->dt);
}

static void sub_off(void *vv) { ((sub_t *)vv)->gate = 0; }

void sub_control(void *vv, const engine_note_t *n)
{
    sub_t *v = (sub_t *)vv;
    if (!v->live)
        return;
    if (n->pitch != v->pit) {         /* the track's tuning: the next block's pitch (as the glide steps) */
        v->pit = n->pitch;
        v->f0 = 440.0f * fm_exp2f((v->note + v->pit - 69.0f) * (1.0f / 12.0f));
    }
    targets(v, n);
}

/* the saturator: a rational tanh (exact enough to |x| 3, held there), one divide; ~1 at small x, 1 at 3 */
static inline float sub_sat(float x)
{
    x = fm_clampf(x, -3.0f, 3.0f);
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

/* the frame loop, one per (harmonics, drive, click) so each is unrolled: the fundamental a unit phasor (pitch held
 * across the block, the glide and the drop step per block with the phase continuous), harmonics 2..NH by the sine
 * recurrence, DRIVE 0 skips the saturator (the clean path exactly), no click skips its phasor */
#define SUB_LOOP(NAME, NH, DRIVE, CLICK)                                                                           \
    static void NAME(sub_t *v, float *out, uint32_t n, const float *w0, const float *dw, float rr, float ri,       \
                     float dg, float ddr, float dtc, float sn)                                                     \
    {                                                                                                              \
        float c = v->c, s = v->s, g = v->g, dr = v->dr, tc = v->tc, ts = v->ts;                                    \
        float kr = v->kr, ki = v->ki, cc = v->cc, cs = v->cs;                                                      \
        float w1 = w0[1], w2 = w0[2], w3 = w0[3], w4 = w0[4], w5 = w0[5], w6 = w0[6];                              \
        uint32_t i;                                                                                                \
        for (i = 0; i < n; i++) {                                                                                  \
            float t = rr * c - ri * s, c2, x2, x3, y;                                                              \
            s = ri * c + rr * s;                                                                                   \
            c = t;                                                                                                 \
            c2 = c + c;                                                                                            \
            x2 = c2 * s;                                                                                           \
            x3 = c2 * x2 - s;                                                                                      \
            w1 += dw[1], w2 += dw[2];                                                                              \
            g += dg;                                                                                               \
            y = s + w1 * x2 + w2 * x3;                                                                             \
            if ((NH) > 3) {                                                                                        \
                float x4 = c2 * x3 - x2, x5 = c2 * x4 - x3, x6 = c2 * x5 - x4, x7 = c2 * x6 - x5;                  \
                w3 += dw[3], w4 += dw[4], w5 += dw[5], w6 += dw[6];                                                \
                y += w3 * x4 + w4 * x5 + w5 * x6 + w6 * x7;                                                        \
            }                                                                                                      \
            y *= g;                                                                                                \
            if (CLICK) {                                                                                           \
                float u = kr * cc - ki * cs;                                                                       \
                cs = ki * cc + kr * cs;                                                                            \
                cc = u;                                                                                            \
                y += cs;                                                                                           \
            }                                                                                                      \
            if (DRIVE) {                                                                                           \
                dr += ddr;                                                                                         \
                y += dr * (sn * sub_sat(SUB_SAT_K * y) - y);                                                       \
            }                                                                                                      \
            tc += dtc;                                                                                             \
            ts += tc * (y - ts);                                                                                   \
            out[i] += ts;                                                                                          \
        }                                                                                                          \
        g = fm_rsqrtf(c * c + s * s); /* back on the unit circle (rounding would drift it) */                      \
        v->c = c * g, v->s = s * g, v->ts = fm_flush(ts), v->cc = cc, v->cs = cs;                                  \
        (void)kr, (void)ki, (void)dr, (void)ddr, (void)sn, (void)w3, (void)w4, (void)w5, (void)w6;                 \
    }

SUB_LOOP(loop_3, 3, 0, 0)
SUB_LOOP(loop_3_c, 3, 0, 1)
SUB_LOOP(loop_3_d, 3, 1, 0)
SUB_LOOP(loop_3_dc, 3, 1, 1)
SUB_LOOP(loop_7, 7, 0, 0)
SUB_LOOP(loop_7_c, 7, 0, 1)
SUB_LOOP(loop_7_d, 7, 1, 0)
SUB_LOOP(loop_7_dc, 7, 1, 1)

static int sub_render(void *vv, float *out, uint32_t n)
{
    sub_t *v = (sub_t *)vv;
    float w0[SUB_NH], w1[SUB_NH], dw[SUB_NH], fn, top, inc1, p1, sn, rr, ri, ia;
    uint32_t k;
    int odd, drive;
    if (!v->live || !n)
        return v->live;
    fn = 1.0f / (float)n;
    top = top_of(v);
    /* the pitch at the block's end: both offsets decay (a glide inside 0.2 cents, a drop inside 0.2: done); the
     * block runs at the mean of its two ends' increments */
    v->goff *= fm_exp2f(v->glg * (float)n);
    v->doff *= fm_exp2f(v->dlg * (float)n);
    if (fm_fabsf(v->goff) < 0.002f)
        v->goff = 0.0f;
    if (fm_fabsf(v->doff) < 0.002f)
        v->doff = 0.0f;
    p1 = v->note + v->goff + v->doff + v->pit;
    inc1 = osc_inc(p1, v->dt);
    ia = 0.5f * (v->inc + inc1);
    rr = fm_sin_turns(ia + 0.25f);
    ri = fm_sin_turns(ia);
    weights(v->wv, v->hv, v->f0, top, w0);
    weights(v->twv, v->thv, v->f0, top, w1);
    odd = 0;
    for (k = 0; k < SUB_NH; k++) {
        dw[k] = (w1[k] - w0[k]) * fn;
        odd |= k >= 3u && (w0[k] != 0.0f || w1[k] != 0.0f);
    }
    /* the saturator's gain that holds the clean peak (a louder click on top is squashed: it can only come down) */
    sn = SUB_PEAK / sub_sat(SUB_SAT_K * SUB_PEAK);
    drive = v->dr > 0.0f || v->tdr > 0.0f;
    {
        float dg = (v->tg - v->g) * fn, ddr = (v->tdr - v->dr) * fn, dtc = (v->ttc - v->tc) * fn;
        /* direct calls, not through a pointer (tools/target_budget.sh follows calls, not pointers) */
        if (odd) {
            if (drive)
                v->click ? loop_7_dc(v, out, n, w0, dw, rr, ri, dg, ddr, dtc, sn)
                         : loop_7_d(v, out, n, w0, dw, rr, ri, dg, ddr, dtc, sn);
            else
                v->click ? loop_7_c(v, out, n, w0, dw, rr, ri, dg, ddr, dtc, sn)
                         : loop_7(v, out, n, w0, dw, rr, ri, dg, ddr, dtc, sn);
        } else {
            if (drive)
                v->click ? loop_3_dc(v, out, n, w0, dw, rr, ri, dg, ddr, dtc, sn)
                         : loop_3_d(v, out, n, w0, dw, rr, ri, dg, ddr, dtc, sn);
            else
                v->click ? loop_3_c(v, out, n, w0, dw, rr, ri, dg, ddr, dtc, sn)
                         : loop_3(v, out, n, w0, dw, rr, ri, dg, ddr, dtc, sn);
        }
    }
    v->inc = inc1;
    v->g = v->tg;
    v->dr = v->tdr;
    v->tc = v->ttc;
    v->wv = v->twv;
    v->hv = v->thv;
    if (v->click && v->cc * v->cc + v->cs * v->cs < 1e-10f) {   /* the click has rung out */
        v->click = 0;
        v->cc = v->cs = 0.0f;
    }
    return 1;                         /* the amp envelope ends the voice */
}

const engine_ops_t SUB_OPS = {"SUB", sub_on, sub_off, sub_render};
