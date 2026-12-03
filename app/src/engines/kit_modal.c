/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's MODAL family (kit.h, engine.h DRUM_SKIN .. DRUM_BRONZE): physical drums as decaying modes, written in our
 * own float code from the plain-word fit notes of an MIT-licensed open-source project's physical drum voices (NOTICE:
 * "two head modes, f and 1.595 f ... a tension that stretches both at the strike, relaxing in 27 ms ..."). Sound-alike,
 * not ported.
 *
 * Three loops: BANK (SKIN, SHELL, TAUT, EDGE: up to six sine modes in two decay groups, a strike bend, a noise band
 * for the strike, the wires or the crack), SEEDS (seeds striking at random, each a ringing two-pole band) and BRONZE
 * (ten partials on 16-bit phases from the sine table, struck afresh every hit, over a noise layer). Levels: each
 * note-on divides the parts' worst-case peaks into about 0.9. Flash code (see kit.c). */
#include "kit_voice.h"
#include "osc.h"

#define S_ KIT_SILENT

const param_def_t KMD_TABLES[DRUM_COUNT - DRUM_MODAL0][KIT_PARAMS] = {
    /* SKIN: a kick of two head modes (f, 1.595 f): TUNE, DECAY, TENS stretches both at the strike (up to 2.7 x), TTIME
     * their relaxing, HAMMER lowers the strike's burst, STRIKE its level, MODE2 the upper mode, DAMP how much sooner
     * it dies */
    {
        HZ("TUNE", 41, 29.0f, 160.0f), MS("DECAY", 70, 60.0f, 4000.0f), PCT("TENS", 40),
        MS("TTIME", 58, 5.0f, 200.0f), PCT("HAMMER", 40), PCT("STRIKE", 45), PCT("MODE2", 50), PCT("DAMP", 30),
    },
    /* SHELL: a tom: head modes at 1, 1.1, 1.99 f and one more (RATIO 1.01-2.09 f, POS its level), over the shell's two
     * tube modes (SIZE, SHELL, DAMP); HARD the strike */
    {
        HZ("TUNE", 41, 60.0f, 400.0f), MS("DECAY", 59, 80.0f, 4000.0f), PCT("RATIO", 50), PCT("POS", 40),
        PCT("SIZE", 40), PCT("SHELL", 40), PCT("DAMP", 30), PCT("HARD", 40),
    },
    /* TAUT: a snare: head modes at 1, 1.21, 1.77, 3 f, TENS a strike bend, RING a mode at 2.75 f ringing longer, WIRES
     * and WDECAY the wires, HARD the strike, TONE the wires' low-pass */
    {
        HZ("TUNE", 73, 86.0f, 340.0f), MS("DECAY", 75, 20.0f, 600.0f), PCT("TENS", 30), PCT("RING", 30),
        PCT("WIRES", 60), MS("WDECAY", 92, 20.0f, 700.0f), PCT("HARD", 50), PCT("TONE", 50),
    },
    /* SEEDS: a shaker: seeds strike at random and ring in the shell's band (TUNE; GLEN how long), GRAINS how many,
     * DECAY the shake, HARD darker, ATTACK its rise, HISS plain noise under it, VARY a per-hit humanise */
    {
        HZ("TUNE", 68, 2000.0f, 9000.0f), MS("DECAY", 65, 30.0f, 1500.0f), PCT("GRAINS", 50), PCT("GLEN", 40),
        PCT("HARD", 30), MS("ATTACK", 50, 0.5f, 100.0f), PCT("HISS", 15), PCT("VARY", 20),
    },
    /* EDGE: a rim: four rim modes (TUNE the lowest, SPREAD their ratios, DAMP the upper two sooner, RIM their level)
     * over a head mode (HEAD), CRACK a burst of noise in a band (CTONE) */
    {
        HZ("TUNE", 59, 144.0f, 700.0f), MS("DECAY", 48, 200.0f, 1700.0f), PCT("CRACK", 60),
        HZ("CTONE", 62, 600.0f, 5000.0f), PCT("RIM", 60), PCT("HEAD", 35), PCT("SPREAD", 30), PCT("DAMP", 40),
    },
    /* BRONZE: a cymbal of ten partials struck afresh each hit: TUNE, DECAY, BRIGHT the upper partials, RING how long
     * they ring, SPREAD their ratios, NOISE a noise layer, GRAB a hand grabbing it (40-300 ms in), STRIKE the stick */
    {
        HZ("TUNE", 63, 200.0f, 900.0f), MS("DECAY", 79, 400.0f, 8000.0f), PCT("BRIGHT", 50), PCT("RING", 50),
        PCT("SPREAD", 30), PCT("NOISE", 25), PCT("GRAB", 0), PCT("STRIKE", 40),
    },
};

static float wrap1(float ph) { return ph >= 1.0f ? ph - 1.0f : ph; }

/* the strike bend's decay in 16 bits (kit.c's packing: (1 - k) * 2^20) */
static uint16_t k_pack(float k) { return (uint16_t)fm_clampf((1.0f - k) * 1048576.0f + 0.5f, 1.0f, 65535.0f); }
static float k_unpack(uint16_t u) { return 1.0f - (float)u * (1.0f / 1048576.0f); }

/* ---------------------------------------------------------------- BANK --- */
#define KB_N 6u
typedef struct {
    float ph[KB_N], inc[KB_N], a[KB_N];   /* the modes: phase, increment, amplitude */
    float kA, kB;                     /* the two groups' decays (aux: a bit per mode in group B) */
    float hs, hc, ls, lc;             /* the noise's band: a one-pole high-pass, then a low-pass */
    float pe, pamt;                   /* the strike's bend (also the strike burst's envelope: rsv[0] its level) */
} kb_t;
typedef char grv_kb_fits[sizeof(kb_t) <= KIT_U_BYTES ? 1 : -1];

/* a mode: ratio r of f (Hz), amplitude, group B or not; one the bend would push past Nyquist is left out */
static void kb_mode(kit_voice_t *v, kb_t *s, float f, float r, float amp, int b)
{
    uint32_t j = v->rsv[1];
    float inc = f * r / v->sr;
    if (j >= KB_N || inc * (1.0f + s->pamt) >= 0.45f || amp <= 0.0f)
        return;
    s->inc[j] = inc;
    s->a[j] = amp;
    s->ph[j] = 0.0f;
    if (b)
        v->aux |= (uint8_t)(1u << j);
    v->rsv[1] = (uint8_t)(j + 1u);
}

static void kb_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kb_t *s = (kb_t *)v->u.f;
    const float sr = v->sr;
    float f = kit_kp(n, m, 0), dec = kit_kp(n, m, 1), lvl, nz, burst = 0.0f, hp, lp, nk;
    if (m == DRUM_SKIN) {             /* two head modes, stretched at the strike; a burst of the upper modes */
        float mode2 = kit_kw(n, m, 6, 0.0f, 2.0f), str = kit_kw(n, m, 5, 0.0f, 2.0f) * hv, ham = kit_kw(n, m, 4, 2.0f, 1.5f);
        /* (HAMMER under 0 lifts the upper mode and the burst: their share of the peak) */
        lvl = 0.9f * g / (1.0f + 0.8f * mode2 + 1.0f * str + fm_maxf(-ham, 0.0f) * (0.5f * mode2 + 1.0f * str));
        s->pamt = 1.7f * kit_kw(n, m, 2, 0.0f, 1.5f);
        v->u16 = k_pack(kit_tau(kit_kp(n, m, 3), sr));
        kb_mode(v, s, f, 1.0f, lvl, 0);
        /* (a softer hammer excites the upper mode less; under 0 a metal one, more) */
        kb_mode(v, s, f, 1.595f, 0.8f * mode2 * fm_maxf(1.0f - 0.6f * ham, 0.0f) * lvl, 1);
        s->kA = kit_t60(dec, sr);
        /* DAMP under 0: the upper mode outlasts the first */
        s->kB = kit_t60(fm_minf(dec * (1.0f - 0.85f * kit_kw(n, m, 7, 2.0f, 0.14f)), fm_maxf(dec, 2500.0f)), sr);
        /* (HAMMER: a softer hammer, a lower, longer burst; at the top a felt thud, under 0 a louder metal tick) */
        nz = 1.2f * str * lvl * (1.0f + 0.8f * fm_maxf(-ham, 0.0f));
        hp = 400.0f;
        lp = 7000.0f * kit_pow(0.08f, ham);
        nk = kit_tau(1.5f + 2.5f * ham, sr);
    } else if (m == DRUM_SHELL) {     /* head modes, one more by RATIO / POS, the shell's tube modes (SIZE) */
        float pos = kit_kw(n, m, 3, 0.0f, 3.0f), sh = kit_kp(n, m, 5), hard = kit_kw(n, m, 7, 0.0f, 2.0f) * hv;
        float fs = 1.0f / (1.063e-3f + 33.1e-6f * 127.0f * kit_kp(n, m, 4));
        lvl = 0.9f * g / (1.85f + 0.63f * pos + 0.9f * sh + 0.6f * hard);
        s->pamt = 0.05f + 0.05f * hard;
        v->u16 = k_pack(kit_tau(30.0f, sr));
        kb_mode(v, s, f, 1.0f, lvl, 0);
        kb_mode(v, s, f, 1.1f, 0.5f * lvl, 0);
        kb_mode(v, s, f, 1.99f, 0.35f * lvl, 0);
        /* (RATIO past its old ends: from a mode under the first to one past four times it) */
        kb_mode(v, s, f, 1.01f + 1.08f * kit_kw(n, m, 2, 0.45f, 2.0f), (0.2f + 0.43f * pos) * lvl, 0);
        kb_mode(v, s, fs, 1.0f, 0.6f * sh * lvl, 1);
        kb_mode(v, s, fs, 2.0f, 0.3f * sh * lvl, 1);
        s->kA = kit_t60(dec, sr);
        s->kB = kit_t60(dec * 1.43f * (1.0f - 0.85f * kit_kp(n, m, 6)), sr);
        nz = 0.6f * hard * lvl;
        hp = 500.0f;
        lp = 5000.0f;
        nk = kit_tau(2.0f, sr);
    } else if (m == DRUM_TAUT) {      /* head modes, RING's longer one, the wires; a strike burst */
        float ring = kit_kw(n, m, 3, 0.0f, 2.0f), w = kit_kp(n, m, 4), hard = kit_kw(n, m, 6, 0.0f, 2.0f) * hv;
        w *= w;
        lvl = 0.9f * g / (1.0f + 0.6f + 0.45f + 0.25f * (0.5f + hard) + 0.6f * ring + 1.5f * w + 0.5f * hard);
        float tn = kit_kw(n, m, 2, 0.0f, 4.0f);
        s->pamt = 0.12f * tn;         /* past the old top: a bend of up to 60 %, relaxing slower (to 75 ms) */
        v->u16 = k_pack(kit_tau(15.0f * (1.0f + (tn - kit_kp(n, m, 2))), sr));
        kb_mode(v, s, f, 1.0f, lvl, 0);
        kb_mode(v, s, f, 1.21f, 0.6f * lvl, 0);
        kb_mode(v, s, f, 1.77f, 0.45f * lvl, 0);
        kb_mode(v, s, f, 3.0f, 0.25f * (0.5f + hard) * lvl, 0);
        kb_mode(v, s, f, 2.75f, 0.6f * ring * lvl, 1);
        s->kA = kit_t60(dec, sr);
        s->kB = kit_t60(dec * 2.5f, sr);
        nz = 1.5f * w * lvl;
        burst = 0.5f * hard * lvl;
        hp = 1500.0f;
        lp = 2000.0f * kit_pow(7.0f, kit_kw(n, m, 7, 1.0f, 0.5f));
        nk = kit_t60(kit_kp(n, m, 5), sr);
    } else {                          /* EDGE: four rim modes over a head mode, a crack */
        float rim = kit_kp(n, m, 4), head = kit_kp(n, m, 5), sp = kit_kp(n, m, 6), cr = kit_kp(n, m, 2) * hv;
        float ct = kit_kp(n, m, 3);
        lvl = 0.9f * g / (rim * 2.4f + head + 1.8f * cr + 0.05f);
        kb_mode(v, s, f, 0.62f, (head + 0.05f) * lvl, 0);
        kb_mode(v, s, f, 1.0f, rim * lvl, 0);
        kb_mode(v, s, f, 1.47f + 0.15f * sp, 0.6f * rim * lvl, 0);
        kb_mode(v, s, f, 2.09f + 0.41f * sp, 0.5f * rim * lvl, 1);
        kb_mode(v, s, f, 3.2f + 0.8f * sp, 0.3f * rim * lvl, 1);
        s->kA = kit_t60(dec, sr);
        s->kB = kit_t60(fm_minf(dec * (1.0f - 0.8f * kit_kw(n, m, 7, 2.0f, 0.21f)), fm_maxf(dec, 2500.0f)), sr);   /* (under 0: the upper ring on) */
        nz = 1.8f * cr * lvl;
        hp = 0.7f * ct;
        lp = 1.4f * ct;
        nk = kit_tau(5.0f, sr);
    }
    s->pe = 1.0f;
    s->hc = kit_lp1(hp, sr);
    s->lc = kit_lp1(lp, sr);
    /* the band takes some of the noise's level: give it back by its width (as dsp_bp_noise_gain) */
    nz *= fm_minf(kit_rsqrt(fm_maxf((fm_minf(lp, 0.45f * sr) - hp) / (0.5f * sr), 0.02f)), 3.0f) * 0.5f;
    burst *= fm_minf(kit_rsqrt(fm_maxf((fm_minf(lp, 0.45f * sr) - hp) / (0.5f * sr), 0.02f)), 3.0f) * 0.5f;
    v->env = nz;
    v->k = nk;
    v->rsv[0] = (uint8_t)fm_clampf(burst * (255.0f / 0.8f) + 0.5f, 0.0f, 255.0f);
}

static int kb_run(kit_voice_t *v, float *out, uint32_t n)
{
    kb_t *s = (kb_t *)v->u.f;
    float ph[KB_N], a[KB_N], kk[KB_N];
    float hs = s->hs, ls = s->ls, pe = s->pe, env = v->env;
    const float hc = s->hc, lc = s->lc, pamt = s->pamt, k = v->k, pk = k_unpack(v->u16);
    const float bg = (float)v->rsv[0] * (0.8f / 255.0f);
    uint32_t nm = v->rsv[1], r = v->rng, i, j, live = 0;
    for (j = 0; j < nm; j++) {
        ph[j] = s->ph[j], a[j] = s->a[j];
        kk[j] = (v->aux >> j) & 1u ? s->kB : s->kA;
    }
    for (i = 0; i < n; i++) {
        float mlt = 1.0f + pamt * pe, y = 0.0f, x, h;
        for (j = 0; j < nm; j++) {
            ph[j] = wrap1(ph[j] + s->inc[j] * mlt);
            y += a[j] * dsp_sin01(ph[j]);
            a[j] *= kk[j];
        }
        if (env > 1e-6f || bg * pe > 1e-6f) {
            x = dsp_noise(&r);
            hs += hc * (x - hs);
            h = x - hs;
            ls += lc * (h - ls);
            y += ls * (env + pe * pe * bg);
        }
        out[i] += y;
        pe *= pk;
        env *= k;
    }
    for (j = 0; j < nm; j++) {
        s->ph[j] = ph[j];
        s->a[j] = fm_flush(a[j]);
        live |= a[j] > S_;
    }
    s->hs = fm_flush(hs), s->ls = fm_flush(ls), s->pe = fm_flush(pe);
    v->env = fm_flush(env);
    v->rng = r;
    return live || env > S_;
}

/* --------------------------------------------------------------- SEEDS --- */
typedef struct {
    dsp_bp_t bp;                      /* the shell's band: each seed rings in it (GLEN its Q) */
    float ae, ak, gp, ig, lp, lc, hl; /* the shake's rise; a seed's chance a frame, its impulse; HARD; HISS */
} ks_t;
typedef char grv_ks_fits[sizeof(ks_t) <= KIT_U_BYTES ? 1 : -1];

static void ks_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    ks_t *s = (ks_t *)v->u.f;
    const float sr = v->sr;
    float vy = kit_kp(n, m, 7), hz = kit_kp(n, m, 0) * kit_vary(&v->rng, 0.2f * vy);
    float rate = 200.0f * kit_pow(30.0f, kit_kp(n, m, 2)) * kit_vary(&v->rng, 0.4f * vy);
    float q = 2.0f * kit_pow(20.0f, kit_kp(n, m, 3)), ring;
    hz = fm_minf(hz, 0.4f * sr);
    kit_bp_set(&s->bp, hz, q, sr);
    ring = q / (FM_PI * hz) * sr;     /* a seed's ring, frames */
    s->gp = rate / sr;
    /* an impulse of 1 rings at about b0 in the band: lift it to 0.5, then share it among the seeds overlapping */
    s->ig = 0.5f / s->bp.b0 * kit_rsqrt(1.0f + s->gp * ring);
    s->ae = 1.0f;
    s->ak = kit_tau(kit_kp(n, m, 5) * 0.4f, sr);
    s->lc = kit_lp1(16000.0f * kit_pow(0.156f, kit_kw(n, m, 4, 0.0f, 1.0f)), sr);
    s->hl = 0.6f * kit_kp(n, m, 6) * kit_bp_gain(hz, q, sr) / (1.0f + 3.0f * s->ig * s->bp.b0);
    v->env = g * 0.75f * (0.8f + 0.2f * hv) * kit_vary(&v->rng, 0.4f * vy) / (1.0f + kit_kp(n, m, 6));
    v->k = kit_t60(kit_kp(n, m, 1) * kit_vary(&v->rng, 0.3f * vy), sr);
}

static int ks_run(kit_voice_t *v, float *out, uint32_t n)
{
    ks_t *s = (ks_t *)v->u.f;
    float ae = s->ae, lp = s->lp, env = v->env;
    const float ak = s->ak, gp = s->gp, ig = s->ig, lc = s->lc, hl = s->hl, k = v->k;
    uint32_t r = v->rng, i;
    for (i = 0; i < n; i++) {
        float x = dsp_noise(&r) * hl;
        if (dsp_rand01(&r) < gp)      /* a seed strikes the shell: a random-height impulse */
            x += (dsp_rand01(&r) - 0.5f) * 2.0f * ig;
        lp += lc * (dsp_bp(&s->bp, x) - lp);
        out[i] += lp * env * (1.0f - ae);
        ae *= ak;
        if (ae < 0.3f)                /* the shake falls once it is mostly in */
            env *= k;
    }
    dsp_bp_flush(&s->bp);
    s->ae = fm_flush(ae), s->lp = fm_flush(lp);
    v->env = fm_flush(env);
    v->rng = r;
    return env > S_;
}

/* -------------------------------------------------------------- BRONZE --- */
#ifndef KZ_N
#define KZ_N 10u                      /* partials: 6 / 8 / 10 benched (docs/DESIGN.md § CPU budget) */
#endif
typedef struct {
    uint16_t ph[KZ_N], inc[KZ_N];     /* the partials (16-bit phases: the sine table's 1024 steps) */
    float a[KZ_N];
    float kA, kB, hs, hc, se;         /* the lower and upper partials' decays; the noise's high-pass; the stick */
    uint32_t grab;                    /* frames to GRAB's hand (0: none) */
} kz_t;
typedef char grv_kz_fits[sizeof(kz_t) <= KIT_U_BYTES ? 1 : -1];

static const float KZ_RA[10] = {1.0f, 1.47f, 1.93f, 2.38f, 2.81f, 3.29f, 3.77f, 4.24f, 4.81f, 5.31f};
static const float KZ_RB[10] = {1.0f, 1.59f, 2.14f, 2.72f, 3.39f, 4.03f, 4.67f, 5.43f, 6.12f, 6.98f};

static void kz_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kz_t *s = (kz_t *)v->u.f;
    const float sr = v->sr;
    float f = kit_kp(n, m, 0), dec = kit_kp(n, m, 1), br = kit_kw(n, m, 2, 2.0f, 0.15f), sp = kit_kw(n, m, 4, 1.0f, 2.0f);
    float nz = kit_kp(n, m, 5), st = kit_kw(n, m, 7, 0.0f, 3.0f) * hv, gr = kit_kp(n, m, 6), w[KZ_N], sum = 0.0f, lvl;
    uint32_t j;
    for (j = 0; j < KZ_N; j++) {      /* struck afresh: each partial's level and tuning a little different */
        float rt = (KZ_RA[j] + sp * (KZ_RB[j] - KZ_RA[j])) * kit_vary(&v->rng, 0.02f), hz = f * rt;
        w[j] = hz < 0.45f * sr ? (0.6f + 0.4f * dsp_rand01(&v->rng)) / (1.0f + (float)j * (1.2f - br)) : 0.0f;
        s->inc[j] = (uint16_t)fm_minf(hz * 65536.0f / sr + 0.5f, 32767.0f);
        s->ph[j] = (uint16_t)(v->rng >> 16);
        v->rng = v->rng * 1664525u + 1013904223u;
        sum += w[j];
    }
    lvl = 0.85f * g / (0.85f * sum + 0.6f * nz + 0.6f * st);
    for (j = 0; j < KZ_N; j++)
        s->a[j] = w[j] * lvl;
    s->kA = kit_t60(dec, sr);
    s->kB = kit_t60(dec * (0.25f + 0.75f * kit_kw(n, m, 3, 0.3f, 2.0f)), sr);
    s->hc = kit_lp1(3000.0f, sr);
    s->se = 1.2f * st * lvl;
    s->grab = gr > 0.005f ? (uint32_t)((40.0f + 260.0f * (1.0f - gr)) * 0.001f * sr) : 0u;
    v->env = 0.7f * nz * lvl;
    v->k = kit_t60(dec * 0.5f, sr);
}

static int kz_run(kit_voice_t *v, float *out, uint32_t n)
{
    kz_t *s = (kz_t *)v->u.f;
    uint16_t ph[KZ_N];
    float a[KZ_N];
    float hs = s->hs, se = s->se, env = v->env, kA = s->kA, kB = s->kB, k = v->k;
    const float hc = s->hc, sk = dsp_kpow(0.95564f, v->rsh);   /* the stick: 0.5 ms */
    uint32_t r = v->rng, grab = s->grab, i, j, live = 0;
    for (j = 0; j < KZ_N; j++)
        ph[j] = s->ph[j], a[j] = s->a[j];
    for (i = 0; i < n; i++) {
        float y = 0.0f, x, h;
        if (grab && --grab == 0)      /* a hand on the cymbal: everything dies in ~70 ms */
            kA = kB = k = dsp_kpow(0.99777f, v->rsh);
        for (j = 0; j < KZ_N / 2u; j++) {
            ph[j] = (uint16_t)(ph[j] + s->inc[j]);
            y += a[j] * OSC_SINE[ph[j] >> 6];
            a[j] *= kA;
        }
        for (; j < KZ_N; j++) {
            ph[j] = (uint16_t)(ph[j] + s->inc[j]);
            y += a[j] * OSC_SINE[ph[j] >> 6];
            a[j] *= kB;
        }
        x = dsp_noise(&r);
        hs += hc * (x - hs);
        h = x - hs;
        out[i] += y + h * (env + se);
        se *= sk;
        env *= k;
    }
    for (j = 0; j < KZ_N; j++) {
        s->ph[j] = ph[j];
        s->a[j] = fm_flush(a[j]);
        live |= a[j] > S_;
    }
    s->kA = kA, s->kB = kB, s->hs = fm_flush(hs), s->se = fm_flush(se), s->grab = grab;
    v->k = k;
    v->env = fm_flush(env);
    v->rng = r;
    return live || env > S_ || grab > 0;
}

/* ------------------------------------------------------------ dispatch --- */
void kmd_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    if (m == DRUM_SEEDS)
        ks_on(v, n, m, g, hv);
    else if (m == DRUM_BRONZE)
        kz_on(v, n, m, g, hv);
    else
        kb_on(v, n, m, g, hv);
}

int kmd_run(kit_voice_t *v, float *out, uint32_t n)
{
    if (v->model == DRUM_SEEDS)
        return ks_run(v, out, n);
    if (v->model == DRUM_BRONZE)
        return kz_run(v, out, n);
    return kb_run(v, out, n);
}
