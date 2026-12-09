/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The ACID engine (acid.h). The render runs in passes of up to ACID_SEG frames: at each pass's end the envelopes are
 * advanced in closed form (powers of their per-frame factors), the cutoff worked out from them and the ladder's
 * coefficients from the cutoff; inside the pass the coefficients and the level ramp straight from the last pass's.
 * Per frame: the oscillator (polyBLEP on its hard edge), a 44 Hz high-pass, the four coupled stages with their
 * feedback through a 150 Hz high-pass and a soft clip on the stages' input (what holds the self-oscillation's
 * level), the level, then DRIVE's mix-in. The ladder's coefficient fits and the envelope-to-cutoff mapping follow
 * fm1-x0x's bass engine (GPL-3.0-only) and the MIT model it ports: NOTICE. Flash code. */
#include "acid.h"
#include "osc.h"
#include "../voice/chain.h"

#define ACID_SEG 16u                  /* frames a pass: the envelopes' and the coefficients' step */
#define ACID_LEVEL 0.36f              /* the voice's level (the oscillator at 1, the ladder about unity below it) */
#define ACID_DRV_K0 2.0f              /* DRIVE's clip: its drive at 0 % and what 100 % adds */
#define ACID_DRV_K1 10.0f
#define ACID_DRV_M 0.72f               /* .. and its gain M / sqrt(drive) (knob_reach: no louder than clean) */
#define ACID_CEIL 0.85f               /* the voice's ceiling: a soft clip 1.5 x its own scale out (3 % at 0.4) */
#define ACID_UNACC 0.45f              /* ACCENT 100 %: an unaccented note sits this much lower */
#define ACID_PUNCH 0.55f              /* .. an accented one's level rises this much with its envelope */
#define ACID_WOW 1.6f                 /* the accent's charge: octaves it can add at ACCENT 100 % (before its knee) */
#define ACID_ACC_MS 180.0f            /* an accented note's filter decay (DECAY is the plain notes') */
#define ACID_SQ_DC 0.0624427f         /* the shaped square's mean over a cycle (the shaper below) */

/* each voice rate's constants (engine.h ENGINE_SR): the 44.486 Hz pre-filter high-pass's and the 150 Hz feedback
 * high-pass's pole (e^(-2 pi f / sr)), the 3 ms follower that rounds the envelope's attack, the 15 ms one that
 * rounds the accent's charge, and the charge's drain (250 ms), each a frame */
static const float ACID_K[ENGINE_RATES][5] = {
    {0.993684382f, 0.978863739f, 0.992472916f, 0.99849003f, 0.999909337f},
    {0.987408651f, 0.958174219f, 0.985002489f, 0.99698234f, 0.999818683f},
    {0.974975845f, 0.918097835f, 0.970229903f, 0.993973786f, 0.999637399f}};
enum { AK_HP, AK_FB, AK_RC1, AK_RC2, AK_Q };

typedef struct {
    float ph, inc;                    /* the oscillator: phase (cycles), increment now */
    float note, goff, glg, pit;       /* the note (semitones), the glide's offset and its log2 rate a frame; tuning */
    float env, envc, rc1;             /* the filter envelope, its factor a frame, its rounded copy */
    float q, qs;                      /* the accent's charge and its rounded copy */
    float y1, y2, y3, y4, fbx, fby;   /* the ladder's stages, its feedback high-pass */
    float hpx, hpy;                   /* the pre-filter high-pass */
    float b0, k, g2, a;               /* the ladder's coefficients and the level, as the last pass ended */
    float cut, sc, so, r;             /* the control hook's: CUTOFF (Hz), the envelope's scale and offset, RES */
    float acc, g;                     /* this note's accent (ACCENT's amount, 0 unaccented), its level */
    float dr, tdr;                    /* DRIVE's mix now, the target */
    uint8_t wave, live, rsh, rsv;
} acid_t;

typedef char grv_acid_fits[sizeof(acid_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

static const char *const grv_acid_waves[ACID_WAVES] = {"SAW", "SQR"};
static const char *const grv_acid_modes[ACID_MODES] = {"LEGATO", "RETRIG", "POLY"};

const param_def_t ACID_PARAMS[ACID_NPARAMS] = {
    {"WAVE", 0, ACID_WAVES - 1, ACID_SAW, PF_ENUM, PC_LIN, 0, 0, grv_acid_waves, 0.0f, 0.0f},
    {"CUTOFF", 0, 127, 64, PF_HZ, PC_EXP, 74, 0, 0, 60.0f, 6000.0f},       /* 612 Hz at the start */
    {"RES", 0, 100, 55, PF_PCT, PC_LIN, 71, 0, 0, 0.0f, 1.0f},             /* self-oscillates from about 95 % */
    {"ENVMOD", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"DECAY", 0, 127, 64, PF_MS, PC_EXP, 0, 0, 0, 30.0f, 3000.0f},         /* 304 ms at the start */
    {"ACCENT", 0, 100, 60, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"DRIVE", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},             /* a soft clip, mixed in */
    {"GLIDE", 0, 127, 44, PF_MS, PC_SQR, 5, 0, 0, 0.0f, 500.0f},           /* 60 ms at the start */
    {"MODE", 0, ACID_MODES - 1, ACID_LEGATO, PF_ENUM, PC_LIN, 0, PF_NOLOCK, grv_acid_modes, 0.0f, 0.0f},
};

const engine_start_t ACID_START[ACID_NSTART] = {{PID_AENV + CH_REL, 30}};   /* (raw 30: 10.4 ms) */

void acid_register(void) { params_register(PG_ENGINE, ENG_ACID, ACID_PARAMS, ACID_NPARAMS); }

static float fpar(const engine_note_t *n, uint32_t id)
{
    return params_physf(&ACID_PARAMS[id],
                        n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id));
}
static int32_t ipar(const engine_note_t *n, uint32_t id)
{
    return params_clamp(&ACID_PARAMS[id], n->get(n->ctx, PID_ENGINE + id));
}

/* the soft clip: x held to +-1.5, x - 4 x^3 / 27 (1 at 1.5 with no slope: no edge), no divide */
static inline float acid_clip(float x)
{
    x = fm_clampf(x, -1.5f, 1.5f);
    return x - 0.148148148f * x * x * x;
}

/* c^m for a pass's m frames (m <= ACID_SEG), by squaring */
static float acid_pow(float c, uint32_t m)
{
    float r = 1.0f;
    while (m) {
        if (m & 1u)
            r *= c;
        c *= c;
        m >>= 1;
    }
    return r;
}

/* CUTOFF, RES, ENVMOD, DRIVE, WAVE and the tuning: the hook's (the note-on's too). The envelope's depth follows the
 * cutoff as the circuit's does (the reference model's measured fit, its cutoff range spread wider here) */
void acid_control(void *vv, const engine_note_t *n)
{
    acid_t *v = (acid_t *)vv;
    float e = fpar(n, ACID_ENVMOD), res = fpar(n, ACID_RES), c;
    v->cut = fpar(n, ACID_CUTOFF);
    c = fm_log2f(v->cut * (1.0f / 313.8152786f)) * (1.0f / 2.931683907f);
    v->sc = (1.0f - c) * (3.773996325f * e + 0.736965594f) + c * (4.194548788f * e + 0.864344901f);
    v->so = 0.048292931f * c + 0.294391201f;
    /* the resonance's skew (more of the knob where it sings), then past 1 over the last 5 % to 1.6: the ladder sings
     * on its own from 96 % (above about 2.4 kHz, the envelope's peak; at 100 % above about 450 Hz: its feedback's
     * high-pass keeps the lowest cutoffs from it, as the circuit's does) */
    v->r = (1.0f - fm_expf(-3.0f * res)) * (1.0f / 0.950212932f) + 12.0f * fm_maxf(res - 0.95f, 0.0f);
    v->tdr = fpar(n, ACID_DRIVE);
    v->wave = (uint8_t)(ipar(n, ACID_WAVE) == ACID_SQR);
    v->pit = n->pitch;
}

/* a new attack: the filter envelope from the top (its decay the accent's or DECAY), and an accent's charge */
static void attack(acid_t *v, const engine_note_t *n)
{
    float ms = v->acc > 0.0f ? ACID_ACC_MS : fpar(n, ACID_DECAY);
    v->env = 1.0f;
    v->envc = fm_expf(-1000.0f / (ms * n->sr));
    if (v->acc > 0.0f)
        v->q += 1.0f;
}

static void acid_on(void *vv, const engine_note_t *n)
{
    acid_t *v = (acid_t *)vv;
    int keep = v->live && (n->legato == ENGINE_LEGATO_SLIDE || n->legato == ENGINE_LEGATO_RETRIG);
    int mode = (int)ipar(n, ACID_MODE);
    float p = (float)n->note, glide = fpar(n, ACID_GLIDE), from = v->note + v->goff, am = fpar(n, ACID_ACCENT);
    v->acc = n->accent ? am : 0.0f;
    v->g = ACID_LEVEL * (n->accent ? 1.0f : 1.0f - ACID_UNACC * am);
    v->rsh = (uint8_t)(n->rsh < ENGINE_RATES ? n->rsh : 0u);
    acid_control(vv, n);
    if (keep) {                       /* the voice that sounds: from the pitch it has, its phase and filter kept */
        /* a slide glides; a new attack glides only in RETRIG (LEGATO's note after a gap starts on its pitch) */
        int glides = glide > 0.5f && (n->legato == ENGINE_LEGATO_SLIDE || mode == ACID_RETRIG);
        v->goff = glides ? from - p : 0.0f;
        v->glg = glides ? -6.0f * FM_LOG2E / (glide * 0.001f * n->sr) : 0.0f;   /* 0.25 % left after GLIDE */
        v->note = p;
        if (n->legato == ENGINE_LEGATO_RETRIG)
            attack(v, n);
        return;
    }
    v->note = p;
    v->goff = v->glg = 0.0f;
    v->ph = 0.0f;
    v->live = 1;
    attack(v, n);
    v->rc1 = 0.0f;
    v->inc = osc_inc(v->note + v->pit, n->dt);
    v->b0 = -1.0f;                    /* (the first pass starts on its own coefficients: no ramp from nothing) */
    v->dr = v->tdr;
}

static void acid_off(void *vv) { (void)vv; }   /* (the chain's amp envelope lets the note go; the filter's runs on) */

/* the ladder's coefficients for a cutoff (fm1-x0x's fits of the diode ladder's, at the voice's rate) */
static void coefs(const acid_t *v, float fc, float sr, float *b0, float *k, float *g2)
{
    float fx = fm_clampf(fc, 20.0f, 0.45f * sr) * (0.707106781f / sr), r = v->r;
    float kk = fx * (fx * (fx * (fx * (fx * (fx + 7198.6997f) - 5837.7917f) - 476.47308f) + 614.95611f) + 213.87126f)
               + 16.998792f;
    *b0 = (0.00045522346f + 6.1922189f * fx) / (1.0f + 12.358354f * fx + 4.4156345f * (fx * fx));
    /* the output's gain against the resonance's loss in the pass band, and (1 + 2.3 sqrt r) more for what the bass
     * loses as RES rises (measured: RES as a level knob otherwise, -10 dB at 50 %); past 1 it comes down again (the
     * oscillation the clip holds is loud by itself) */
    *g2 = 2.0f * ((kk * (1.0f / 17.0f) - 1.0f) * fm_minf(r, 1.0f) + 1.0f) * (1.0f + fm_minf(r, 1.0f))
          * (1.0f + 2.3f * fm_sqrtf(fm_minf(r, 1.0f))) / (1.0f + 40.0f * fm_maxf(r - 1.0f, 0.0f));
    *k = kk * r;
}

/* A pass of m frames runs as two loops (the chip has 16 FPU registers: one loop for all of it spills every frame):
 * the oscillator and the pre-filter high-pass into the pass's buffer, then the ladder, the level, the drive and the
 * ceiling over it; each in a copy per wave / per DRIVE on or off (no test a frame) */
#define ACID_OSC(NAME, SQ)                                                                                             \
    static __attribute__((noinline)) void NAME(acid_t *v, float *x, uint32_t m, float inc, float dinc)              \
    {                                                                                                                  \
        const float *K = ACID_K[v->rsh];                                                                               \
        const float hx = K[AK_HP], hb = 0.5f * (1.0f + hx), inv = 1.0f / (inc + 0.5f * dinc * (float)m);           \
        float ph = v->ph, hpx = v->hpx, hpy = v->hpy;                                                                  \
        uint32_t i;                                                                                                    \
        for (i = 0; i < m; i++) {                                                                                      \
            float s;                                                                                                   \
            if (!(SQ)) {              /* the saw, falling (as the circuit's) */                                       \
                float t = osc_wrap(ph + 0.5f);                                                                         \
                s = -(t + t - 1.0f - osc_blep(t, inc, inv));                                                           \
            } else {                  /* the square shaped from the saw: a steep smooth rise, a hard fall */          \
                s = 0.5f * (acid_clip(0.42857143f * (69.9842f * (ph + ph - 1.0f) + 4.37f)) - ACID_SQ_DC              \
                            - osc_blep(ph, inc, inv));                                                                 \
            }                                                                                                          \
            ph = osc_wrap(ph + inc);                                                                                   \
            inc += dinc;                                                                                               \
            hpy = hb * (s - hpx) + hx * hpy;                                                                           \
            hpx = s;                                                                                                   \
            x[i] = hpy;                                                                                                \
        }                                                                                                              \
        v->ph = ph, v->hpx = hpx, v->hpy = fm_flush(hpy);                                                              \
    }
ACID_OSC(acid_saw, 0)
ACID_OSC(acid_sqr, 1)

/* the ladder over the pass's x (its feedback soft-clipped: what holds a self-oscillation, through its high-pass),
 * then the level (g2 x a, ramped as one), DRIVE (the clip driven harder as DRIVE rises, its gain matched: never
 * louder; mixed in) and the ceiling (a screaming RES held under it), added into out */
#define ACID_LAD(NAME, DRV)                                                                                            \
    static __attribute__((noinline)) void NAME(acid_t *v, const float *x, float *out, uint32_t m, const float *d)   \
    {                                                                                                                  \
        const float *K = ACID_K[v->rsh];                                                                               \
        const float fx = K[AK_FB], fb = 0.5f * (1.0f + fx), db0 = d[0], dk = d[1], dga = d[2];                      \
        const float ddr = d[4], kd = d[5], gd = d[6];                                                                  \
        float b0 = v->b0, k = v->k, ga = v->g2 * v->a, dr = v->dr;                                                     \
        float y1 = v->y1, y2 = v->y2, y3 = v->y3, y4 = v->y4, fbx = v->fbx, fby = v->fby;                              \
        uint32_t i;                                                                                                    \
        for (i = 0; i < m; i++) {                                                                                      \
            float t = k * 2.0f * acid_clip(0.5f * y4), s;                                                              \
            fby = fb * (t - fbx) + fx * fby;                                                                           \
            fbx = t;                                                                                                   \
            t = x[i] - fby;                                                                                            \
            y1 += 2.0f * b0 * (t - y1 + y2);                                                                           \
            y2 += b0 * (y1 - 2.0f * y2 + y3);                                                                          \
            y3 += b0 * (y2 - 2.0f * y3 + y4);                                                                          \
            y4 += b0 * (y3 - 2.0f * y4);                                                                               \
            s = ga * y4;                                                                                               \
            if (DRV) {                                                                                                 \
                s += dr * (gd * acid_clip(kd * s) - s);                                                                \
                dr += ddr;                                                                                             \
            }                                                                                                          \
            out[i] += ACID_CEIL * acid_clip(s * (1.0f / ACID_CEIL));                                                   \
            b0 += db0, k += dk, ga += dga;                                                                             \
        }                                                                                                              \
        v->y1 = fm_flush(y1), v->y2 = fm_flush(y2), v->y3 = fm_flush(y3), v->y4 = fm_flush(y4);                      \
        v->fbx = fbx, v->fby = fm_flush(fby);                                                                          \
        (void)ddr, (void)kd, (void)gd, (void)dr;                                                                       \
    }
ACID_LAD(acid_lad, 0)
ACID_LAD(acid_lad_drv, 1)

static int acid_render(void *vv, float *out, uint32_t n)
{
    acid_t *v = (acid_t *)vv;
    const float *K = ACID_K[v->rsh];
    const float sr = ENGINE_SR[v->rsh], dt = ENGINE_DT[v->rsh];
    uint32_t i = 0;
    if (!v->live)
        return 0;
    while (i < n) {
        uint32_t m = n - i < ACID_SEG ? n - i : ACID_SEG;
        float e0 = v->env, e1, w, fc, b0, k, g2, a, inc1, d[7], fm = 1.0f / (float)m, x[ACID_SEG];
        e1 = e0 * acid_pow(v->envc, m);
        v->env = fm_flush(e1);
        v->rc1 += (1.0f - acid_pow(K[AK_RC1], m)) * (0.5f * (e0 + e1) - v->rc1);
        v->q = fm_flush(v->q * acid_pow(K[AK_Q], m));
        v->qs += (1.0f - acid_pow(K[AK_RC2], m)) * (v->q - v->qs);
        if (v->goff != 0.0f) {        /* the glide: the offset falls exponentially (inside 0.2 cents: done) */
            v->goff *= fm_exp2f(v->glg * (float)m);
            if (fm_fabsf(v->goff) < 0.002f)
                v->goff = 0.0f;
        }
        inc1 = osc_inc(v->note + v->goff + v->pit, dt);
        /* the cutoff: the envelope through the circuit's mapping, plus the accent's charge past a knee (two in a row
         * reach higher than one, never without end) */
        w = v->sc * (v->rc1 - v->so) + ACID_WOW * v->acc * v->qs / (1.0f + 0.3f * v->qs);
        fc = v->cut * fm_exp2f(w);
        coefs(v, fc, sr, &b0, &k, &g2);
        a = v->g * (1.0f + ACID_PUNCH * v->acc * e1);
        if (v->b0 < 0.0f)             /* (a fresh voice: its first pass on its own values) */
            v->b0 = b0, v->k = k, v->g2 = g2, v->a = a;
        d[0] = (b0 - v->b0) * fm, d[1] = (k - v->k) * fm, d[2] = (g2 * a - v->g2 * v->a) * fm, d[3] = 0.0f;
        d[4] = (v->tdr - v->dr) * fm;
        d[5] = ACID_DRV_K0 + ACID_DRV_K1 * v->tdr;       /* (the clip's drive; its gain: the loudness matched) */
        d[6] = ACID_DRV_M / fm_sqrtf(d[5]);
        /* direct calls, not through a pointer (tools/target_budget.sh follows calls, not pointers) */
        if (v->wave)
            acid_sqr(v, x, m, v->inc, (inc1 - v->inc) * fm);
        else
            acid_saw(v, x, m, v->inc, (inc1 - v->inc) * fm);
        if (v->dr > 0.0f || v->tdr > 0.0f)
            acid_lad_drv(v, x, out + i, m, d);
        else
            acid_lad(v, x, out + i, m, d);
        v->inc = inc1;
        v->b0 = b0, v->k = k, v->g2 = g2, v->a = a, v->dr = v->tdr;
        i += m;
    }
    return 1;                         /* the amp envelope ends the voice */
}

const engine_ops_t ACID_OPS = {"ACID", acid_on, acid_off, acid_render};
