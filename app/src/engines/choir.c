/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The CHOIR engine (choir.h). Per sample: up to four polyBLEP saws (the singers), the aspiration noise, the tilt's
 * one-pole, four TPT band-passes in parallel. Per call (at most a control tick): the live values ease toward the
 * hook's targets; the singers' pitches (detune, vibrato) and entry gains are ramped across the call; the formants'
 * centres, widths and levels come from the eased vowel and gender and are set as the call's coefficients. */
#include "choir.h"
#include "osc.h"
#include "dsp_kit.h"

#define CR_MAX_SLOTS 8u
#define CR_SILENT 1e-4f
#define CR_VOWELS 6u

const param_def_t CHOIR_PARAMS[CHOIR_NPARAMS] = {
    {"VOWEL", 0, 100, 40, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},      /* OO OH AH EH EE MM */
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
    {"GENDER", 0, 100, 40, PF_PCT, PC_LIN, 71, 0, 0, 0.0f, 1.0f},     /* low male .. high female formants */
    {"SIZE", 1, 4, 3, PF_INT, PC_LIN, 0, 0, 0, 1.0f, 4.0f},           /* singers */
    {"SPREAD", 0, 100, 45, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},      /* their detune and entry spread */
    {"BREATH", 0, 100, 20, PF_PCT, PC_LIN, 2, 0, 0, 0.0f, 1.0f},
    {"VIB", 0, 100, 30, PF_PCT, PC_LIN, 1, 0, 0, 0.0f, 1.0f},         /* vibrato depth: to +-100 cents */
    {"V RATE", 0, 100, 45, PF_HZ, PC_LIN, 0, 0, 0, 0.625f, 10.625f},  /* (5.125 Hz at the default, as before) */
    {"SOFT", 0, 100, 40, PF_PCT, PC_LIN, 73, 0, 0, 0.0f, 1.0f},       /* the onset: 20 .. 350 ms */
    {"TONE", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* the source's brightness */
};

/* the vowels (OO OH AH EH EE MM), formants 1..4: centre (Hz), bandwidth (Hz), level (dB) of a bass section and of a
 * soprano one (published phonetic measurements of sung vowels, widened a little for a section) */
typedef struct { float f[CHOIR_FORMANTS], b[CHOIR_FORMANTS], g[CHOIR_FORMANTS]; } cr_vowel_t;

static const cr_vowel_t MALE[CR_VOWELS] = {
    {{350.0f, 600.0f, 2400.0f, 2675.0f}, {60.0f, 100.0f, 140.0f, 160.0f}, {0.0f, -20.0f, -32.0f, -28.0f}},
    {{400.0f, 750.0f, 2400.0f, 2600.0f}, {60.0f, 100.0f, 140.0f, 160.0f}, {0.0f, -11.0f, -21.0f, -20.0f}},
    {{600.0f, 1040.0f, 2250.0f, 2450.0f}, {80.0f, 100.0f, 150.0f, 160.0f}, {0.0f, -7.0f, -9.0f, -9.0f}},
    {{400.0f, 1620.0f, 2400.0f, 2800.0f}, {60.0f, 110.0f, 140.0f, 160.0f}, {0.0f, -12.0f, -9.0f, -12.0f}},
    {{250.0f, 1750.0f, 2600.0f, 3050.0f}, {70.0f, 120.0f, 140.0f, 160.0f}, {0.0f, -30.0f, -16.0f, -22.0f}},
    {{250.0f, 1100.0f, 2300.0f, 3000.0f}, {80.0f, 180.0f, 240.0f, 280.0f}, {0.0f, -30.0f, -40.0f, -46.0f}},
};
static const cr_vowel_t FEMALE[CR_VOWELS] = {
    {{325.0f, 700.0f, 2700.0f, 3800.0f}, {70.0f, 90.0f, 200.0f, 220.0f}, {0.0f, -16.0f, -35.0f, -40.0f}},
    {{450.0f, 800.0f, 2830.0f, 3800.0f}, {90.0f, 110.0f, 140.0f, 170.0f}, {0.0f, -11.0f, -22.0f, -22.0f}},
    {{800.0f, 1150.0f, 2900.0f, 3900.0f}, {100.0f, 120.0f, 160.0f, 170.0f}, {0.0f, -6.0f, -32.0f, -20.0f}},
    {{350.0f, 2000.0f, 2800.0f, 3600.0f}, {80.0f, 130.0f, 160.0f, 190.0f}, {0.0f, -20.0f, -15.0f, -40.0f}},
    {{270.0f, 2140.0f, 2950.0f, 3900.0f}, {80.0f, 120.0f, 140.0f, 160.0f}, {0.0f, -12.0f, -26.0f, -26.0f}},
    {{300.0f, 1300.0f, 2700.0f, 3600.0f}, {90.0f, 190.0f, 260.0f, 300.0f}, {0.0f, -30.0f, -42.0f, -48.0f}},
};

/* the singers: detune at full SPREAD (cents), entry at full SPREAD (ms), vibrato rate and depth */
static const float SG_DET[CHOIR_SINGERS] = {0.0f, 7.0f, -6.0f, 11.0f};
static const float SG_LATE[CHOIR_SINGERS] = {0.0f, 15.0f, 28.0f, 40.0f};
static const float SG_VRATE[CHOIR_SINGERS] = {1.0f, 1.07f, 0.93f, 1.13f};
static const float SG_VDEPTH[CHOIR_SINGERS] = {1.0f, 0.8f, 1.15f, 0.9f};

typedef struct {
    uint32_t gen;
    uint8_t slot, live, rsv[2];
} choir_voice_t;

typedef char grv_choir_voice_fits[sizeof(choir_voice_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

static choir_slot_t *grv_cr_slot;
static uint32_t grv_cr_n, grv_cr_clock, grv_cr_gen;

void choir_attach(void *mem, uint32_t bytes)
{
    uint32_t i;
    grv_cr_slot = (choir_slot_t *)mem;
    grv_cr_n = mem ? bytes / CHOIR_SLOT_BYTES : 0u;
    if (grv_cr_n > CR_MAX_SLOTS)
        grv_cr_n = CR_MAX_SLOTS;
    grv_cr_clock = grv_cr_gen = 0;
    for (i = 0; i < grv_cr_n; i++) {
        grv_cr_slot[i].gen = 0;
        grv_cr_slot[i].busy = 0;
        grv_cr_slot[i].stamp = 0;
    }
}

uint32_t choir_slots(void) { return grv_cr_n; }

void choir_register(void) { params_register(PG_ENGINE, ENG_CHOIR, CHOIR_PARAMS, CHOIR_NPARAMS); }

static float cp(const engine_note_t *n, uint32_t i)
{
    return params_phys(&CHOIR_PARAMS[i], params_clamp(&CHOIR_PARAMS[i], n->get(n->ctx, PID_ENGINE + i)));
}

static float cpf(const engine_note_t *n, uint32_t i)
{
    return n->getf ? params_physf(&CHOIR_PARAMS[i], n->getf(n->ctx, PID_ENGINE + i)) : cp(n, i);
}

static choir_slot_t *slot_of(const choir_voice_t *v)
{
    if (!v->live || v->slot >= grv_cr_n || grv_cr_slot[v->slot].gen != v->gen)
        return 0;
    return &grv_cr_slot[v->slot];
}

static uint32_t slot_pick(void)
{
    uint32_t i, best = 0;
    for (i = 0; i < grv_cr_n; i++)
        if (!grv_cr_slot[i].busy)
            return i;
    for (i = 1; i < grv_cr_n; i++)
        if (grv_cr_slot[i].stamp < grv_cr_slot[best].stamp)
            best = i;
    return best;
}

/* a widened knob (0.2.23): x as it always was up to its default d, then on to top at x = 1 (a quadratic that keeps
 * the default's slope): the default sounds as before, the range's top reaches much further */
static float kw(float x, float d, float top)
{
    float u = x - d;
    return u > 0.0f ? d + u * (1.0f + ((top - d) / (1.0f - d) - 1.0f) / (1.0f - d) * u) : x;
}

static void targets(choir_slot_t *S, const engine_note_t *n)
{
    S->tvow = fm_clampf(cpf(n, CHR_VOWEL), 0.0f, 1.0f);
    S->tgnd = fm_clampf(cpf(n, CHR_GENDER), 0.0f, 1.0f);
    S->tbr = kw(cpf(n, CHR_BREATH), 0.20f, 2.4f);   /* (to a whispered, airy section at the top) */
    S->tvib = kw(cpf(n, CHR_VIB), 0.30f, 3.33f);    /* 9 cents at the default, 100 at the top */
    S->tvr = cpf(n, CHR_VRATE);
    S->tspr = kw(cpf(n, CHR_SPREAD), 0.45f, 3.0f);  /* (to +-33 cents and 120 ms of entries at the top) */
    S->ttone = cpf(n, CHR_TONE);
}

void choir_formants(float v, float g, float f0, float *fc, float *bw, float *lv)
{
    float x = fm_clampf(v, 0.0f, 1.0f) * (float)(CR_VOWELS - 1u), fr;
    uint32_t i = (uint32_t)x, k;
    if (i >= CR_VOWELS - 1u)
        i = CR_VOWELS - 2u;
    fr = x - (float)i;
    g = fm_clampf(g, 0.0f, 1.0f);
    for (k = 0; k < CHOIR_FORMANTS; k++) {
        float fm = MALE[i].f[k] + fr * (MALE[i + 1u].f[k] - MALE[i].f[k]);
        float ff = FEMALE[i].f[k] + fr * (FEMALE[i + 1u].f[k] - FEMALE[i].f[k]);
        float bm = MALE[i].b[k] + fr * (MALE[i + 1u].b[k] - MALE[i].b[k]);
        float bf = FEMALE[i].b[k] + fr * (FEMALE[i + 1u].b[k] - FEMALE[i].b[k]);
        float gm = MALE[i].g[k] + fr * (MALE[i + 1u].g[k] - MALE[i].g[k]);
        float gf = FEMALE[i].g[k] + fr * (FEMALE[i + 1u].g[k] - FEMALE[i].g[k]);
        fc[k] = fm * fm_powf(ff / fm, g);   /* (in log frequency: the vowel's shape kept) */
        bw[k] = bm + g * (bf - bm);
        lv[k] = fm_db2lin(gm + g * (gf - gm));
    }
    /* a high note: the first formant tuned over it (a trained singer opens the vowel, the note stays full) */
    if (fc[0] < 1.1f * f0) {
        fc[0] = fm_minf(1.1f * f0, 1500.0f);
        bw[0] = fm_maxf(bw[0], 0.12f * fc[0]);
    }
    if (fc[1] < fc[0] * 1.25f)
        fc[1] = fc[0] * 1.25f;
}

/* the call's formant coefficients from the eased vowel and gender. The source falls with frequency (a saw, tilted):
 * each level is lifted by its centre over the first's (to the 0.8: a section sounds a little darker than one
 * voice) so the output's peaks sit where the vowel puts them */
static void formants(choir_slot_t *S)
{
    float fc[CHOIR_FORMANTS], bw[CHOIR_FORMANTS], lv[CHOIR_FORMANTS], sum = 0.0f, top = 0.42f * S->sr;
    uint32_t k;
    if (S->fvow == S->vow && S->fgnd == S->gnd && S->ff0 == S->f0)
        return;                       /* (0.4.4: the eased vowel and gender at rest, the pitch held: the same
                                       * coefficients; the rate is the note's, and cr_on clears fvow) */
    S->fvow = S->vow, S->fgnd = S->gnd, S->ff0 = S->f0;
    choir_formants(S->vow, S->gnd, S->f0, fc, bw, lv);
    for (k = 0; k < CHOIR_FORMANTS; k++) {
        float f = fm_minf(fc[k], top), q, g, kk, a1;
        float fade = fm_clampf((top - fc[k]) * (1.0f / 600.0f) + 1.0f, 0.0f, 1.0f);   /* near Nyquist: out */
        float lift = fm_powf(f / fc[0], 0.8f);
        q = fm_maxf(f / fm_maxf(bw[k], 40.0f), 0.7f);
        q = fm_minf(q, 14.0f);        /* never a whistle */
        g = fm_tanf(FM_PI * f * S->dt);
        kk = 1.0f / q;
        a1 = 1.0f / (1.0f + g * (g + kk));
        S->a1[k] = a1;
        S->a2[k] = g * a1;
        S->a3[k] = g * g * a1;
        S->gk[k] = lv[k] * lift * fade * kk;   /* (k v1: the band-pass at a 0 dB peak) */
        sum += lv[k] * lift * fade;
    }
    (void)sum;                        /* (one gain for every vowel: measured, their peaks sit close) */
    for (k = 0; k < CHOIR_FORMANTS; k++)
        S->gk[k] *= 0.45f;
}

/* the note's pitch: note + OCT octaves folded into 65 Hz .. 1.4 kHz, the track's tuning on top (engine.h) */
static float choir_hz(const engine_note_t *n)
{
    float hz = 440.0f * fm_exp2f(((float)n->note - 69.0f + 12.0f * cp(n, CHR_OCT)) * (1.0f / 12.0f));
    while (hz < 65.0f)
        hz *= 2.0f;
    while (hz > 1400.0f)
        hz *= 0.5f;
    if (n->pitch != 0.0f)
        hz = fm_clampf(hz * fm_exp2f(n->pitch * (1.0f / 12.0f)), 40.0f, 2800.0f);
    return hz;
}

static void cr_on(void *vv, const engine_note_t *n)
{
    choir_voice_t *v = (choir_voice_t *)vv;
    choir_slot_t *S = slot_of(v);
    float hz, soft, vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f);
    uint32_t k;
    v->live = 0;
    if (!grv_cr_n)
        return;
    v->slot = (uint8_t)(S ? v->slot : slot_pick());
    S = &grv_cr_slot[v->slot];
    if (++grv_cr_gen == 0)
        grv_cr_gen = 1;
    v->gen = S->gen = grv_cr_gen;
    v->live = 1;
    S->stamp = ++grv_cr_clock;
    S->busy = 1;
    S->gate = 1;
    S->size = (uint8_t)cp(n, CHR_SIZE);
    hz = choir_hz(n);
    S->sr = n->sr;
    S->dt = n->dt;
    S->f0 = hz;
    S->vel = vel;
    targets(S, n);
    S->vow = S->tvow;
    S->gnd = S->tgnd;
    S->br = S->tbr;
    S->vib = S->tvib;
    S->vr = S->tvr;
    S->spr = S->tspr;
    S->tone = S->ttone;
    soft = cp(n, CHR_SOFT);
    S->kon = 1.0f - dsp_tau((20.0f + 330.0f * soft) * (1.0f / 3.0f), S->sr);   /* ~95 % in the onset */
    S->koff = 1.0f - dsp_tau(ENGINE_REL_MS(n, 150.0f) * (1.0f / 6.0f), S->sr);   /* (never ahead of the amp REL) */
    S->e = 0.0f;
    S->vt = 0;
    S->quiet = 0;
    S->rng = 0x6C8E9CF5u ^ (grv_cr_gen * 2654435761u);
    for (k = 0; k < CHOIR_SINGERS; k++) {
        float r = dsp_rand01(&S->rng);
        S->ph[k] = k ? dsp_rand01(&S->rng) : 0.0f;
        S->vph[k] = dsp_rand01(&S->rng);
        S->det[k] = SG_DET[k] * (0.8f + 0.4f * r);   /* every note a slightly different section */
        S->inc[k] = hz * S->dt;
        S->gp[k] = 0.0f;
        S->ic1[k] = S->ic2[k] = 0.0f;
    }
    S->tl = 0.0f;
    S->tc = 0.0f;
    S->fvow = -1.0f;                  /* (no vowel is: the coefficients worked out for this note's rate) */
    formants(S);
}

void choir_control(void *vv, const engine_note_t *n)
{
    choir_slot_t *S = slot_of((const choir_voice_t *)vv);
    if (S) {
        S->f0 = choir_hz(n);          /* (the track's tuning: the singers' increments ramp there each call) */
        targets(S, n);
    }
}

static void cr_off(void *vv)
{
    choir_slot_t *S = slot_of((const choir_voice_t *)vv);
    if (S)
        S->gate = 0;
}

static int cr_render(void *vv, float *out, uint32_t n)
{
    choir_voice_t *v = (choir_voice_t *)vv;
    choir_slot_t *S = slot_of(v);
    float fn, ph[CHOIR_SINGERS], inc[CHOIR_SINGERS], dinc[CHOIR_SINGERS], inv[CHOIR_SINGERS], gp[CHOIR_SINGERS];
    float dg[CHOIR_SINGERS], ic1[CHOIR_FORMANTS], ic2[CHOIR_FORMANTS], a1[CHOIR_FORMANTS], a2[CHOIR_FORMANTS];
    float a3[CHOIR_FORMANTS], gk[CHOIR_FORMANTS], e, k, tgt, tl, tc, dtc, tc1, nz, peak = 0.0f, fade, sg;
    float xs[GROOVE_CTL], ys[GROOVE_CTL], p0[GROOVE_CTL];   /* (n <= GROOVE_CTL: the pool's chunk) */
    uint32_t i, p, np, rng;
    if (!S) {
        v->live = 0;
        return 0;
    }
    S->stamp = ++grv_cr_clock;
    fn = 1.0f / (float)n;
    S->vow += 0.25f * (S->tvow - S->vow);
    S->gnd += 0.25f * (S->tgnd - S->gnd);
    S->br += 0.3f * (S->tbr - S->br);
    S->vib += 0.3f * (S->tvib - S->vib);
    S->vr += 0.3f * (S->tvr - S->vr);
    S->spr += 0.3f * (S->tspr - S->spr);
    S->tone += 0.3f * (S->ttone - S->tone);
    formants(S);
    np = S->size;
    fade = fm_clampf(((float)S->vt - 0.25f * S->sr) * (1.0f / (0.5f * S->sr)), 0.0f, 1.0f);   /* (vibrato) */
    sg = 1.0f / fm_sqrtf((float)np);
    for (p = 0; p < np; p++) {
        float cents, t, gt;
        S->vph[p] += S->vr * SG_VRATE[p] * (float)n * S->dt;
        S->vph[p] -= fm_floorf(S->vph[p]);
        cents = 30.0f * S->vib * SG_VDEPTH[p] * fade * osc_sin(S->vph[p]) + S->det[p] * S->spr;
        t = fm_minf(S->f0 * fm_exp2f(cents * (1.0f / 1200.0f)) * S->dt, 0.45f);
        ph[p] = S->ph[p];
        inc[p] = S->inc[p];
        dinc[p] = (t - inc[p]) * fn;
        inv[p] = 1.0f / (inc[p] + 0.5f * (t - inc[p]));
        gt = (float)S->vt >= SG_LATE[p] * S->spr * 0.001f * S->sr ? sg : 0.0f;   /* a singer is in once due */
        gp[p] = S->gp[p];
        dg[p] = (gt - gp[p]) * fm_minf(1.0f, (float)n / (0.02f * S->sr)) * fn;   /* (an entry over ~20 ms) */
    }
    S->vt += n;
    /* the tilt: the source darker while the voices come in, TONE and velocity open it */
    {   /* (0.2.23: wider both ways, the default as before: under it the floor falls to a quarter, a hummed, muffled
         * section; over it the top goes on to an open, bright one) */
        float t = S->tone, lo = t < 0.5f ? 1.0f - 1.5f * (0.5f - t) : 1.0f, hi = t > 0.5f ? kw(t, 0.5f, 1.8f) : t;
        tc1 = dsp_lp1((900.0f * lo + 3600.0f * hi * hi + 900.0f * S->vel * lo) * (0.45f + 0.55f * S->e), S->sr);
    }
    tc = S->tc > 0.0f ? S->tc : tc1;
    dtc = (tc1 - tc) * fn;
    for (p = 0; p < CHOIR_FORMANTS; p++) {
        ic1[p] = S->ic1[p];
        ic2[p] = S->ic2[p];
        a1[p] = S->a1[p];
        a2[p] = S->a2[p];
        a3[p] = S->a3[p];
        gk[p] = S->gk[p];
    }
    e = S->e;
    k = S->gate ? S->kon : S->koff;
    tgt = S->gate ? 1.0f : 0.0f;
    tl = S->tl;
    rng = S->rng;
    nz = S->br * 0.5f;
    /* (0.4.4) the frame's work as passes, as the bowed STRINGS' (0.2.15): each singer over the call into xs (their sum
     * in the same order: singer 0 first, each added in turn), the first singer's phase kept for the breath; then the
     * tilt, the breath and the onset; then each formant over the call into ys (summed in order). The same
     * arithmetic as one frame at a time, with a few live values a pass where the frame held some forty */
    for (i = 0; i < n; i++)
        xs[i] = 0.0f, ys[i] = 0.0f;
    for (p = 0; p < np; p++) {
        float q = ph[p], c = inc[p], dc = dinc[p], iv = inv[p], g = gp[p], d = dg[p];
        for (i = 0; i < n; i++) {
            g += d;
            xs[i] += g * (2.0f * q - 1.0f - osc_blep(q, c, iv));
            q = osc_wrap(q + c);
            c += dc;
            if (!p)
                p0[i] = q;
        }
        ph[p] = q, inc[p] = c, gp[p] = g;
    }
    for (i = 0; i < n; i++) {
        float z;
        e += k * (tgt - e);
        tc += dtc;
        tl += tc * (xs[i] - tl);
        z = dsp_noise(&rng) * nz * (0.55f + 0.45f * (np ? p0[i] : ph[0]));   /* the breath, pulsing with the voice */
        xs[i] = (tl * 2.2f + z) * e;
    }
    for (p = 0; p < CHOIR_FORMANTS; p++) {
        float c1 = ic1[p], c2 = ic2[p], b1 = a1[p], b2 = a2[p], b3 = a3[p], g = gk[p];
        for (i = 0; i < n; i++) {
            float v3 = xs[i] - c2, v1 = b1 * c1 + b2 * v3, v2 = c2 + b2 * c1 + b3 * v3;
            c1 = 2.0f * v1 - c1;
            c2 = 2.0f * v2 - c2;
            ys[i] += g * v1;
        }
        ic1[p] = c1, ic2[p] = c2;
    }
    for (i = 0; i < n; i++) {
        float y = ys[i];
        out[i] += y;
        peak = fm_maxf(peak, fm_fabsf(y));
    }
    for (p = 0; p < np; p++) {
        S->gp[p] = gp[p];
        S->ph[p] = ph[p];
        S->inc[p] = inc[p];
    }
    for (p = 0; p < CHOIR_FORMANTS; p++) {
        S->ic1[p] = fm_flush(ic1[p]);
        S->ic2[p] = fm_flush(ic2[p]);
    }
    S->e = fm_flush(e);
    S->tl = fm_flush(tl);
    S->tc = tc;
    S->rng = rng;
    S->quiet = !S->gate && e < 1e-4f && peak < CR_SILENT ? S->quiet + n : 0u;
    if (S->quiet > 1024u) {
        S->busy = 0;
        v->live = 0;
        return 0;
    }
    return 1;
}

const engine_ops_t CHOIR_OPS = {"CHOIR", cr_on, cr_off, cr_render};
