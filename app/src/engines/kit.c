/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT engine (kit.h): note-on turns a model's parameters into a 72-byte voice; the render runs that model's
 * family loop. Constants that set a model's character (mode ratios, levels) live in note-on tables; the loops use
 * only what the voice holds, so a block touches no table.
 *
 * Velocity: the voice chain scales the level (voice/pool.h), so here it only shapes the hit: a harder hit has more
 * click, crack and stick. The accent (which the chain leaves to the engine) is +1.7 dB. Levels: an accent peaks
 * about 0.9 for the kick, 0.5..0.8 for the rest (the unit tests sweep every knob to both ends and random mixes of
 * them, and hold every peak under 1). */
#include "kit_voice.h"
#include "../ram_math.h"   /* (after every header: this unit has RAM code) */

enum { FAM_KICK, FAM_SNARE, FAM_CLAP, FAM_HAT, FAM_NOISE, FAM_MODAL };
static const uint8_t FAMILY[DRUM_CLASSIC_N] = {
    FAM_KICK, FAM_SNARE, FAM_CLAP, FAM_HAT, FAM_HAT, FAM_NOISE, FAM_MODAL, FAM_MODAL, FAM_MODAL, FAM_MODAL, FAM_MODAL,
    FAM_MODAL, FAM_MODAL, FAM_MODAL, FAM_NOISE, FAM_MODAL, FAM_NOISE, FAM_NOISE, FAM_MODAL, FAM_MODAL, FAM_NOISE,
};

#define KIT_SEED0 0x9E3779B9u
static uint32_t grv_kit_seed = KIT_SEED0;      /* advances per hit: VARY and the noise differ hit to hit */

void kit_seed_reset(void)
{
    grv_kit_seed = KIT_SEED0;
    kci_reset();                      /* (0.5.9: the CIRCUIT hats' shared blocks all free: a fresh machine's hits alike) */
}

#define kp kit_kp

static float wrap1(float ph) { return ph >= 1.0f ? ph - 1.0f : ph; }

/* pitch-envelope decays stored in 16 bits: (1 - k) * 2^20 (time constants 2..300 ms fit) */
static uint16_t k_pack(float k)
{
    float d = (1.0f - k) * 1048576.0f;
    return (uint16_t)fm_clampf(d + 0.5f, 1.0f, 65535.0f);
}
static float k_unpack(uint16_t u) { return 1.0f - (float)u * (1.0f / 1048576.0f); }

/* ---- KICK ---- */
static void kick_on(kit_voice_t *v, const engine_note_t *n, float g, float hv)
{
    kick_t *s = &v->u.kick;
    float hz = kp(n, DRUM_KICK, 0), tone = kit_kw(n, DRUM_KICK, 5, 0.6f, 0.4f), click = kit_kw(n, DRUM_KICK, 4, 0.0f, 1.5f);
    float knock = kit_kw(n, DRUM_KICK, 7, 0.0f, 2.0f), ck = 0.99140f;   /* the click: a 2.6 ms time constant */
    /* TONE's widened part (x: none near the default, growing to the ends) also sets the click's length, from a
     * 20 ms thump at the dark end to a 1 ms tick at the bright one, and brings it forward (so TONE is heard at any
     * CLICK); x^2 and x^3 so the settings near the default keep their click */
    float x = tone - kp(n, DRUM_KICK, 5), x2 = x * fm_fabsf(x);
    if (x != 0.0f)
        ck = kit_pow(ck, kit_exp2(x2 * 8.3f));
    s->cek = dsp_kpow(ck, v->rsh);
    s->inc = hz / v->sr;
    /* (every pitch drop held under 0.45 of the voice's rate at its start: a high TUNE, the track's PITCH, a low rate) */
    s->pamt = fm_minf(fm_exp2f(kp(n, DRUM_KICK, 2) * (1.0f / 12.0f)) - 1.0f, 0.45f / s->inc - 1.0f);
    s->pe = 1.0f;
    s->pk = dsp_tau(kp(n, DRUM_KICK, 3), v->sr);
    s->clc = dsp_lp1(500.0f * fm_powf(28.0f, tone), v->sr);
    s->ce = 1.0f;
    /* a dark click is quieter through the low-pass: give part of that back so CLICK stays audible at any TONE */
    s->clvl = click * click * 0.5f * g * hv * fm_minf(fm_rsqrtf(s->clc) * 0.35f, 2.0f) * (1.0f + 170.0f * fm_fabsf(x2 * x));
    s->knock = knock * 0.6f;
    s->hold = (uint32_t)(kp(n, DRUM_KICK, 6) * 0.150f * v->sr);
    /* a long hold and a big knock add level: trim the body so the peak stays put */
    v->env = g * 0.85f / (1.0f + 0.35f * s->knock + 0.25f * fm_minf(click * click, 1.0f));
    /* the worst case: both sines' peaks and the click's (a low-passed noise peaks lower the darker it is) */
    x = v->env * (1.0f + s->knock) + s->clvl * fm_minf(3.0f * kit_sqrt(s->clc), 1.0f);
    if (x > 1.05f * g) {              /* (the widened ends only: no registered setting gets here) */
        v->env *= 1.05f * g / x;
        s->clvl *= 1.05f * g / x;
    }
    v->k = dsp_t60(kp(n, DRUM_KICK, 1), v->sr);
}

GRV_INLINE int kick_run(kit_voice_t *v, float *out, uint32_t n)
{
    kick_t *s = &v->u.kick;
    float ph = s->ph, pe = s->pe, env = v->env, ce = s->ce, clp = s->clp;
    const float inc = s->inc, pk = s->pk, pamt = s->pamt, clc = s->clc, clvl = s->clvl, kn = s->knock, k = v->k;
    const float cek = s->cek;
    uint32_t hold = s->hold, r = v->rng, i;
    if (ce * clvl > 1e-6f) {          /* the click still sounds (its first ~60 ms) */
        for (i = 0; i < n; i++) {
            float body;
            ph = wrap1(ph + inc * (1.0f + pamt * pe));
            body = dsp_sin01(ph);
            if (kn > 0.0f && pe > 1e-3f)
                body += kn * pe * dsp_sin01(wrap1(ph + ph));
            clp += clc * (dsp_noise(&r) - clp);
            out[i] += body * env + clp * ce * clvl;
            ce *= cek;
            pe *= pk;
            if (hold)
                hold--;
            else
                env *= k;
        }
    } else {                          /* the body alone: the click is under -120 dB, its noise not made */
        ce = 0.0f;
        for (i = 0; i < n; i++) {
            float body;
            ph = wrap1(ph + inc * (1.0f + pamt * pe));
            body = dsp_sin01(ph);
            if (kn > 0.0f && pe > 1e-3f)
                body += kn * pe * dsp_sin01(wrap1(ph + ph));
            out[i] += body * env;
            pe *= pk;
            if (hold)
                hold--;
            else
                env *= k;
        }
    }
    s->ph = ph;
    s->pe = fm_flush(pe);
    s->ce = fm_flush(ce);
    s->clp = fm_flush(clp);
    s->hold = hold;
    v->env = fm_flush(env);
    v->rng = r;
    return hold > 0 || env > KIT_SILENT;
}

/* ---- SNARE ---- */
static void snare_on(kit_voice_t *v, const engine_note_t *n, float g, float hv)
{
    snare_t *s = &v->u.sn;
    float body = kp(n, DRUM_SNARE, 2), hp = 300.0f * fm_powf(16.67f, kp(n, DRUM_SNARE, 3));
    float lp = 1500.0f * fm_powf(9.33f, kit_kw(n, DRUM_SNARE, 4, 0.7f, 0.15f)), share;
    s->inc = kp(n, DRUM_SNARE, 0) / v->sr;
    s->pamt = fm_exp2f(kit_kw(n, DRUM_SNARE, 6, 0.5f, 1.0f) * (1.0f / 12.0f)) - 1.0f;   /* (under 0: a rise) */
    s->pamt = fm_minf(s->pamt, 0.45f / (s->inc * 1.594f) - 1.0f);
    s->pe = 1.0f;
    s->hc = dsp_lp1(hp, v->sr);
    s->lc = dsp_lp1(lp, v->sr);
    s->bk = dsp_t60(kp(n, DRUM_SNARE, 5), v->sr);
    s->crack = kit_kw(n, DRUM_SNARE, 7, 0.0f, 2.0f) * 1.6f * hv;
    /* the wires' band share of the spectrum: a narrow band gets louder so SNAP and TONE change colour, not level */
    share = fm_clampf((fm_maxf(lp - hp, 400.0f)) / (0.5f * v->sr), 0.02f, 1.0f);
    v->env = g * 0.62f * (1.0f - 0.75f * body) * fm_minf(fm_rsqrtf(share), 3.0f) * 0.55f
             / (1.0f + 0.45f * s->crack);
    s->be = g * 0.62f * (0.15f + 0.85f * body);
    v->k = dsp_t60(kp(n, DRUM_SNARE, 1), v->sr);
}

GRV_INLINE int snare_run(kit_voice_t *v, float *out, uint32_t n)
{
    snare_t *s = &v->u.sn;
    float ph1 = s->ph1, ph2 = s->ph2, be = s->be, pe = s->pe, hs = s->hs, ls = s->ls, env = v->env;
    const float inc = s->inc, bk = s->bk, pamt = s->pamt, hc = s->hc, lc = s->lc, cr = s->crack, k = v->k;
    const float pk = dsp_kpow(0.99774f, v->rsh);   /* 10 ms: the pitch drop and the crack */
    uint32_t r = v->rng, i;
    if (be > KIT_SILENT * 1e-2f || cr * pe * pe > 1e-6f) {   /* the shell still rings, or the crack */
        for (i = 0; i < n; i++) {
            float f = inc * (1.0f + pamt * pe), x, h;
            ph1 = wrap1(ph1 + f);
            ph2 = wrap1(ph2 + f * 1.594f);        /* the membrane's (1,1) mode over its (0,1) */
            x = dsp_noise(&r);
            hs += hc * (x - hs);
            h = x - hs;
            ls += lc * (h - ls);
            out[i] += (dsp_sin01(ph1) + 0.42f * dsp_sin01(ph2)) * be + ls * env * (1.0f + cr * pe * pe);
            be *= bk;
            env *= k;
            pe *= pk;
        }
    } else {                          /* the wires alone (the shell under -120 dB, its modes not made) */
        be = 0.0f;
        for (i = 0; i < n; i++) {
            float x = dsp_noise(&r), h;
            hs += hc * (x - hs);
            h = x - hs;
            ls += lc * (h - ls);
            out[i] += ls * env;
            env *= k;
        }
        pe = 0.0f;
    }
    s->ph1 = ph1;
    s->ph2 = ph2;
    s->be = fm_flush(be);
    s->pe = fm_flush(pe);
    s->hs = fm_flush(hs);
    s->ls = fm_flush(ls);
    v->env = fm_flush(env);
    v->rng = r;
    return env > KIT_SILENT || be > KIT_SILENT;
}

/* ---- CLAP ---- */
static void clap_on(kit_voice_t *v, const engine_note_t *n, float g, float hv)
{
    clap_t *s = &v->u.clap;
    float hz = kp(n, DRUM_CLAP, 0), q = kp(n, DRUM_CLAP, 4);
    int32_t cnt = n->get(n->ctx, PID_DRUM + 3);
    dsp_bp_set(&s->bp, hz, q, v->sr);
    s->gain = g * 0.36f * dsp_bp_noise_gain(hz, q, v->sr) / (1.0f + 0.6f * kp(n, DRUM_CLAP, 6));
    s->be = 0.0f;
    float bms = kit_kw(n, DRUM_CLAP, 7, 0.5f, 0.8f);
    s->bk = dsp_tau(bms, v->sr);
    if (bms > 12.0f)                  /* (BURST past its old top: a long burst rings the band up, so less of it) */
        s->gain *= kit_rsqrt(bms * (1.0f / 12.0f));
    s->cnt = 0;                       /* the first burst at once */
    s->snap = kp(n, DRUM_CLAP, 6) * 0.2f * hv / fm_maxf(s->gain, 1e-3f) * g;
    s->tail = 0.15f + 0.6f * kp(n, DRUM_CLAP, 5);
    v->aux = (uint8_t)(cnt < 1 ? 1 : cnt > 6 ? 6 : cnt);
    v->u16 = (uint16_t)(kp(n, DRUM_CLAP, 2) * 0.001f * v->sr);
    v->env = 0.0f;                    /* the tail starts at the last burst */
    v->k = dsp_t60(kp(n, DRUM_CLAP, 1), v->sr);
}

GRV_INLINE int clap_run(kit_voice_t *v, float *out, uint32_t n)
{
    clap_t *s = &v->u.clap;
    float be = s->be, env = v->env, prev = s->prev;
    const float bk = s->bk, k = v->k, gain = s->gain, snap = s->snap;
    uint32_t cnt = s->cnt, r = v->rng, i;
    for (i = 0; i < n; i++) {
        float x, a;
        if (v->aux && cnt == 0) {     /* a burst: hands slightly apart, each a little different */
            v->aux--;
            be = 0.8f + 0.2f * dsp_rand01(&r);
            cnt = (uint32_t)((float)v->u16 * (0.8f + 0.4f * dsp_rand01(&r))) + 1u;
            if (!v->aux)
                env = s->tail;
        }
        if (cnt)
            cnt--;
        x = dsp_noise(&r);
        a = be + env;
        out[i] += (dsp_bp(&s->bp, x) + (x - prev) * snap) * a * gain;
        prev = x;
        be *= bk;
        env *= k;
    }
    dsp_bp_flush(&s->bp);
    s->be = fm_flush(be);
    s->cnt = cnt;
    s->prev = prev;
    v->env = fm_flush(env);
    v->rng = r;
    return v->aux || env > KIT_SILENT || be > KIT_SILENT;
}

/* ---- HATS ---- */
/* the metal: two sets of six ratios (Q10) that SPREAD blends, from the classic inharmonic cluster to a wider one */
static const uint16_t HAT_RA[6] = {1024, 1518, 1843, 2607, 2693, 3990};
static const uint16_t HAT_RB[6] = {1024, 1751, 2396, 3246, 3871, 5243};

#define vary kit_vary

static void hat_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    hat_t *s = &v->u.hat;
    float vy = kp(n, m, 7), hz = kp(n, m, 3) * vary(&v->rng, vy * 0.12f), q = kp(n, m, 4), base;
    float sp = kit_kw(n, m, 6, 1.5f, 3.0f);   /* SPREAD: under 0 the cluster closes (beating), over 1 it opens */
    uint32_t b16, j;
    base = 205.0f * fm_exp2f(kit_kw(n, m, 0, 1.0f, 1.0f) * (1.0f / 12.0f)) * vary(&v->rng, vy * 0.04f);
    base = fm_minf(base, 0.2f * v->sr);   /* (a 16-bit increment: TUNE's top with the track's PITCH at a low rate) */
    b16 = (uint16_t)(base * 65536.0f / v->sr + 0.5f);
    for (j = 0; j < 6u; j++) {        /* (the registered range in the integer blend it always had: same metal) */
        int in = sp >= 0.0f && sp <= 1.0f;   /* (the weight is converted in range only: C leaves the rest open) */
        uint32_t ra = HAT_RA[j], rb = HAT_RB[j], a = in ? (uint32_t)(sp * 255.0f + 0.5f) : 0u;
        s->inc[j] = (uint16_t)(in ? (b16 * ((ra * (255u - a) + rb * a) / 255u)) >> 10
                            : (uint32_t)((float)b16 * ((float)ra + sp * (float)((int32_t)rb - (int32_t)ra))
                                         * (1.0f / 1024.0f)));
    }
    dsp_bp_set(&s->bp, hz, q, v->sr);
    /* the squares carry little energy up in the band: the metal is lifted to sit with the noise; only the noise
     * gets the narrow band's make-up gain (a metal partial in a narrow band would run away with it) */
    s->mg = kp(n, m, 2) * (3.2f / 6.0f);
    s->ng = (1.0f - kp(n, m, 2)) * dsp_bp_noise_gain(hz, q, v->sr);
    s->te = kp(n, m, 5) * 2.2f * hv;
    v->env = g * 0.40f * vary(&v->rng, vy * 0.4f) / (1.0f + 0.65f * s->te);
    v->k = dsp_t60(kp(n, m, 1) * vary(&v->rng, vy * 0.3f), v->sr);
}

GRV_INLINE int hat_run(kit_voice_t *v, float *out, uint32_t n)
{
    hat_t *s = &v->u.hat;
    uint32_t inc[6], j, i, r = v->rng;
    uint16_t ph[6];
    float hs = s->hs, te = s->te, env = v->env;
    const float mg = s->mg, ng = s->ng, k = v->k;
    const float hc = dsp_c1(0.30f, v->rsh), tk = dsp_kpow(0.99250f, v->rsh);   /* the high-pass, the stick: 3 ms */
    for (j = 0; j < 6; j++) {
        inc[j] = s->inc[j];
        ph[j] = s->ph[j];
    }
    for (i = 0; i < n; i++) {
        int32_t sum = 0;
        float x, y;
        for (j = 0; j < 6; j++) {
            ph[j] = (uint16_t)(ph[j] + inc[j]);
            sum += (ph[j] & 0x8000u) ? 1 : -1;
        }
        x = (float)sum * mg + dsp_noise(&r) * ng;
        y = dsp_bp(&s->bp, x);
        hs += hc * (y - hs);          /* a one-pole high-pass at about 2.5 kHz under the band */
        out[i] += (y - hs) * env * (1.0f + te);
        te *= tk;
        env *= k;
    }
    for (j = 0; j < 6; j++)
        s->ph[j] = ph[j];
    dsp_bp_flush(&s->bp);
    s->hs = fm_flush(hs);
    s->te = fm_flush(te);
    v->env = fm_flush(env);
    v->rng = r;
    return env > KIT_SILENT;
}

/* ---- NOISE family ---- */
static void noise_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    noise_t *s = &v->u.nz;
    float vy = kp(n, m, 7), hz = kp(n, m, 0) * vary(&v->rng, vy * 0.10f), q = kp(n, m, 2);
    float rate = kit_kw(n, m, 5, 0.0f, 0.0f), gr = kit_kw(n, m, 4, 0.0f, 1.5f), tone = kit_kw(n, m, 6, 0.0f, 3.0f);
    float sparse = fm_maxf(gr - 1.0f, 0.0f);   /* GRAIN past full: fewer and shorter beads (a crackle) */
    dsp_bp_set(&s->bp, hz, q, v->sr);
    s->ak = dsp_tau(kit_kw(n, m, 3, 0.4f, 0.6f) * 0.4f, v->sr);   /* ATTACK is the time to about 92 % */
    s->ae = 1.0f;
    s->grain = gr > 1.0f ? 0.97f : gr;   /* (sparse beads over a trace of the noise: never quite silent) */
    /* a model that shakes at random by default: its tick train gates the noise at least as deep as RATE is up (so
     * the ticks are heard at any GRAIN) */
    if (rate >= 0.005f && KIT_TABLES[m][5].def == 0)
        s->grain = fm_maxf(s->grain, fm_minf(1.2f * rate, 1.0f));
    s->bead = 0.0f;
    s->cnt = 1;
    s->bk = dsp_kpow(sparse > 0.0f ? kit_pow(0.9813f, 1.0f + 6.0f * sparse) : 0.9813f, v->rsh);   /* a bead: 1.2 ms */
    s->bch = 0.012f * (float)(1u << v->rsh) / (1.0f + 12.0f * sparse);   /* about 530 a second */
    s->air = tone * 0.25f * hv / dsp_bp_noise_gain(hz, q, v->sr);
    v->u16 = rate < 0.005f ? 0 : (uint16_t)(v->sr / (6.0f * fm_powf(26.7f, (rate - 0.01f) / 0.99f)));
    /* the beads gate the noise: more grain, fewer samples sound, so lift it to keep the level */
    v->env = g * 0.28f * dsp_bp_noise_gain(hz, q, v->sr) * (1.0f + 0.5f * s->grain) * vary(&v->rng, vy * 0.4f)
             * (1.0f + 1.5f * sparse) / (1.0f + 0.35f * fm_maxf(tone - 1.0f, 0.0f));
    v->k = dsp_t60(kp(n, m, 1) * vary(&v->rng, vy * 0.3f), v->sr);
}

GRV_INLINE int noise_run(kit_voice_t *v, float *out, uint32_t n)
{
    noise_t *s = &v->u.nz;
    float ae = s->ae, bead = s->bead, prev = s->prev, env = v->env;
    const float ak = s->ak, gr = s->grain, air = s->air, k = v->k;
    const float bk = s->bk, bp = s->bch;
    uint32_t cnt = s->cnt, per = v->u16, r = v->rng, i;
    for (i = 0; i < n; i++) {
        float x;
        if (per) {
            if (--cnt == 0) {
                cnt = per;
                bead = 0.6f + 0.4f * dsp_rand01(&r);
            }
        } else if (dsp_rand01(&r) < bp) {   /* random beads, about 530 a second */
            bead = 0.4f + 0.6f * dsp_rand01(&r);
        }
        x = dsp_noise(&r) * ((1.0f - gr) + gr * bead * 1.4f);
        out[i] += (dsp_bp(&s->bp, x) + (x - prev) * air) * env * (1.0f - ae);
        prev = x;
        bead *= bk;
        ae *= ak;
        if (ae < 0.3f)                /* the decay starts once the swell is mostly in: a long ATTACK still sounds */
            env *= k;
    }
    dsp_bp_flush(&s->bp);
    s->ae = fm_flush(ae);
    s->bead = fm_flush(bead);
    s->prev = prev;
    s->cnt = cnt;
    v->env = fm_flush(env);
    v->rng = r;
    return env > KIT_SILENT;
}

/* ---- MODAL family ---- */
typedef struct {
    float ra[2], rb[2];               /* modes 2 and 3 over mode 1: SHAPE blends set a into set b */
    float l2, l3;                     /* their levels at TONE 50 % */
    float ptau, damp;                 /* pitch-drop time constant (ms); how much DAMP can shorten modes 2-3 */
} modal_def_t;

static const modal_def_t MODAL[DRUM_CLASSIC_N] = {
    [DRUM_LTOM] = {{1.594f, 2.136f}, {1.50f, 2.00f}, 0.50f, 0.28f, 45.0f, 0.85f},
    [DRUM_MTOM] = {{1.594f, 2.136f}, {1.50f, 2.00f}, 0.50f, 0.28f, 35.0f, 0.85f},
    [DRUM_HTOM] = {{1.594f, 2.136f}, {1.50f, 2.00f}, 0.50f, 0.28f, 28.0f, 0.85f},
    [DRUM_CONGA] = {{1.594f, 2.296f}, {1.50f, 1.98f}, 0.42f, 0.22f, 14.0f, 0.85f},
    [DRUM_BONGO] = {{1.594f, 2.296f}, {1.50f, 1.98f}, 0.42f, 0.22f, 10.0f, 0.85f},
    [DRUM_COWBELL] = {{1.480f, 2.620f}, {1.50f, 3.00f}, 0.85f, 0.22f, 4.0f, 0.70f},
    [DRUM_CLAVE] = {{2.756f, 5.404f}, {2.00f, 3.90f}, 0.25f, 0.10f, 3.0f, 0.80f},
    [DRUM_RIM] = {{2.300f, 4.100f}, {2.70f, 5.20f}, 0.70f, 0.45f, 3.0f, 0.80f},
    [DRUM_TIMBALE] = {{1.594f, 2.910f}, {1.72f, 3.40f}, 0.50f, 0.45f, 8.0f, 0.80f},
    [DRUM_WOODBLOCK] = {{2.600f, 4.900f}, {3.00f, 5.50f}, 0.30f, 0.12f, 3.0f, 0.80f},
    [DRUM_TRIANGLE] = {{2.756f, 5.404f}, {3.21f, 6.85f}, 0.70f, 0.55f, 3.0f, 0.70f},
};

static void modal_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    modal_t *s = &v->u.md;
    const modal_def_t *d = &MODAL[m];
    float vy = kp(n, m, 7), hz = kp(n, m, 0) * vary(&v->rng, vy * 0.06f), dec = kp(n, m, 1) * vary(&v->rng, vy * 0.3f);
    float tone = kit_kw(n, m, 4, 0.0f, 1.5f) * 2.0f, sh = kit_kw(n, m, 6, 1.0f, 1.0f), r2, r3, a2, a3, lvl;
    float ck = kit_kw(n, m, 3, 0.0f, 2.0f);
    /* DAMP under 0: the upper modes outlast the first (a lingering overtone); at the top they all but vanish */
    float damp = fm_minf(kit_kw(n, m, 5, 2.0f, 0.3f) * d->damp, 0.97f), c = fm_clampf(sh, 0.0f, 1.0f);
    r2 = d->ra[0] + c * (d->rb[0] - d->ra[0]);
    r3 = d->ra[1] + c * (d->rb[1] - d->ra[1]);
    if (sh > 1.0f) {                  /* SHAPE past set b: the modes spread out (wooden, then metallic) */
        r2 *= 1.0f + 1.2f * (sh - 1.0f);
        r3 *= 1.0f + 1.2f * (sh - 1.0f);
    } else if (sh < 0.0f) {           /* .. under set a: they close in on the first (a beating cluster) */
        r2 = 1.0f + (r2 - 1.0f) * (1.0f + 0.9f * fm_maxf(sh, -1.0f));
        r3 = 1.0f + (r3 - 1.0f) * (1.0f + 0.9f * fm_maxf(sh, -1.0f));
    }
    s->inc1 = hz / v->sr;
    s->inc2 = s->inc1 * r2;
    s->inc3 = s->inc1 * r3;
    /* a mode the pitch drop would push past Nyquist is left out (aliasing) */
    s->pamt = fm_clampf(fm_exp2f(kp(n, m, 2) * (1.0f / 12.0f)) - 1.0f, -0.5f, 0.45f / s->inc1 - 1.0f);
    a2 = s->inc2 * (1.0f + s->pamt) < 0.45f ? d->l2 * tone : 0.0f;
    a3 = s->inc3 * (1.0f + s->pamt) < 0.45f ? d->l3 * tone : 0.0f;
    lvl = g * 0.62f * vary(&v->rng, vy * 0.4f) / (1.0f + 0.85f * (a2 + a3) + 0.6f * ck);
    v->env = lvl;
    s->e2 = lvl * a2;
    s->e3 = lvl * a3;
    v->k = dsp_t60(dec, v->sr);
    /* (DAMP under 0 lets the upper modes outlast the first, at most to 2.5 s past a short one) */
    s->k2 = dsp_t60(fm_minf(dec * (1.0f - damp) * 0.8f, fm_maxf(dec, 2500.0f)), v->sr);
    s->k3 = dsp_t60(fm_minf(dec * (1.0f - damp) * 0.55f, fm_maxf(dec, 2500.0f)), v->sr);
    s->pe = 1.0f;
    v->u16 = k_pack(dsp_tau(d->ptau, v->sr));
    v->aux = (uint8_t)(fm_minf(ck, 1.0f) * hv * 255.0f + 0.5f);
    s->cg = (float)v->aux * (1.0f / 255.0f) * 1.1f * fm_maxf(ck, 1.0f);   /* (CLICK past its old top: louder still) */
    s->ph1 = s->ph2 = s->ph3 = 0.0f;
}

GRV_INLINE int modal_run(kit_voice_t *v, float *out, uint32_t n)
{
    modal_t *s = &v->u.md;
    float ph1 = s->ph1, ph2 = s->ph2, ph3 = s->ph3, e1 = v->env, e2 = s->e2, e3 = s->e3, pe = s->pe;
    const float i1 = s->inc1, i2 = s->inc2, i3 = s->inc3, k1 = v->k, k2 = s->k2, k3 = s->k3, pamt = s->pamt;
    const float pk = k_unpack(v->u16), cg = s->cg;
    uint32_t r = v->rng, i = 0;
    if (e2 <= KIT_SILENT && e3 <= KIT_SILENT && pe <= 1e-3f && pe * fm_fabsf(pamt) < 1e-6f) {
        /* mode 1 alone: the others under -80 dB, the drop and the stick over (their sines and noise not made) */
        for (i = 0; i < n; i++) {
            ph1 = wrap1(ph1 + i1);
            out[i] += e1 * dsp_sin01(ph1);
            e1 *= k1;
        }
        e2 = e3 = pe = 0.0f;
    }
    for (; i < n; i++) {              /* (the whole hit: every part) */
        float mlt = 1.0f + pamt * pe, y;
        ph1 = wrap1(ph1 + i1 * mlt);
        ph2 = wrap1(ph2 + i2 * mlt);
        ph3 = wrap1(ph3 + i3 * mlt);
        y = e1 * dsp_sin01(ph1);
        if (e2 > KIT_SILENT)
            y += e2 * dsp_sin01(ph2);
        if (e3 > KIT_SILENT)
            y += e3 * dsp_sin01(ph3);
        if (pe > 1e-3f)               /* the stick: noise under the fastest part of the drop */
            y += dsp_noise(&r) * pe * pe * pe * cg * e1;
        out[i] += y;
        e1 *= k1;
        e2 *= k2;
        e3 *= k3;
        pe *= pk;
    }
    s->ph1 = ph1;
    s->ph2 = ph2;
    s->ph3 = ph3;
    s->e2 = fm_flush(e2);
    s->e3 = fm_flush(e3);
    s->pe = fm_flush(pe);
    v->env = fm_flush(e1);
    v->rng = r;
    return e1 > KIT_SILENT || e2 > KIT_SILENT || e3 > KIT_SILENT;
}

/* ---- the contract ---- */
static void kit_on(void *vv, const engine_note_t *n)
{
    kit_voice_t *v = (kit_voice_t *)vv;
    int32_t m = n->get(n->ctx, KP_MODEL);
    float hv = (float)n->vel * (1.0f / 127.0f), g = n->accent ? 1.0f : 0.82f;
    uint32_t i;
    for (i = 0; i < sizeof *v / 4u; i++)
        ((uint32_t *)vv)[i] = 0;
    m = m < 0 || m >= DRUM_COUNT ? DRUM_KICK : m;
    hv = 0.45f + 0.55f * fm_clampf(hv, 0.0f, 1.0f);   /* how hard: scales the attack parts, not the level */
    grv_kit_seed = grv_kit_seed * 747796405u + 2891336453u + n->lane;
    v->rng = grv_kit_seed | 1u;
    v->model = (uint8_t)m;
    v->rsh = (uint8_t)n->rsh;
    v->sr = n->sr;
    if (m >= DRUM_CIRC0) {
        kci_on(v, n, (uint32_t)m, g, hv);
        return;
    }
    if (m >= DRUM_FX0) {
        kfx_on(v, n, (uint32_t)m, g, hv);
        return;
    }
    if (m >= DRUM_MODAL0) {
        kmd_on(v, n, (uint32_t)m, g, hv);
        return;
    }
    if (m >= DRUM_FM0) {
        kfm_on(v, n, (uint32_t)m, g, hv);
        return;
    }
    if (m >= DRUM_ANALOG0) {
        kan_on(v, n, (uint32_t)m, g, hv);
        return;
    }
    switch (FAMILY[m]) {
    case FAM_KICK: kick_on(v, n, g, hv); break;
    case FAM_SNARE: snare_on(v, n, g, hv); break;
    case FAM_CLAP: clap_on(v, n, g, hv); break;
    case FAM_HAT: hat_on(v, n, (uint32_t)m, g, hv); break;
    case FAM_NOISE: noise_on(v, n, (uint32_t)m, g, hv); break;
    default: modal_on(v, n, (uint32_t)m, g, hv); break;
    }
}

/* one-shots: a drum plays out its decay. But the FX family's held models (SIREN, AIRHORN: 0.4.0), which sound until
 * the note is let go: their release begins here */
static void kit_off(void *vv)
{
    kit_voice_t *v = (kit_voice_t *)vv;
    if (v->model >= DRUM_FX0 && v->model < DRUM_FX_END)
        kfx_off(v);
}

/* CLASSIC's loops run from RAM (groove.h GRV_RAM); the newer families' from flash (their first device bench
 * decides whether any earns RAM: docs/DESIGN.md § CPU budget) */
GRV_RAM static int kit_render_classic(void *vv, float *out, uint32_t n)
{
    kit_voice_t *v = (kit_voice_t *)vv;
    switch (FAMILY[v->model]) {
    case FAM_KICK: return kick_run(v, out, n);
    case FAM_SNARE: return snare_run(v, out, n);
    case FAM_CLAP: return clap_run(v, out, n);
    case FAM_HAT: return hat_run(v, out, n);
    case FAM_NOISE: return noise_run(v, out, n);
    default: return modal_run(v, out, n);
    }
}

static int kit_render(void *vv, float *out, uint32_t n)
{
    kit_voice_t *v = (kit_voice_t *)vv;
    if (v->model < DRUM_CLASSIC_N)
        return GRV_FAR(kit_render_classic)(vv, out, n);
    if (v->model < DRUM_FM0)
        return kan_run(v, out, n);
    if (v->model < DRUM_MODAL0)
        return kfm_run(v, out, n);
    if (v->model < DRUM_FX0)
        return kmd_run(v, out, n);
    if (v->model < DRUM_FX_END)
        return kfx_run(v, out, n);
    if (v->model < DRUM_COUNT)
        return kci_run(v, out, n);
    return 0;
}

float kit_fall(const void *voice)
{
    const kit_voice_t *v = (const kit_voice_t *)voice;
    return v->model >= DRUM_FX0 && v->model < DRUM_FX_END ? v->k : -1.0f;
}

const engine_ops_t KIT_OPS = {"KIT", kit_on, kit_off, kit_render};
