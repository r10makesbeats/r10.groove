/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's FX family (kit.h, engine.h DRUM_LASER .. DRUM_IMPACT): sound effects as kit sounds, written new for
 * r10.groove. A kit sound is a one-shot, so each has its length in DECAY: a time for the short ones (LASER, ARCADE,
 * IMPACT), a count of beats for the long ones (SIREN, HORN, RISER, ALARM: 1/16 .. 2 BAR at the tempo and the bar the
 * note-on is told, kx_len; a RISER's top is its length's last frame, so a step a bar before a downbeat lands on it).
 *
 * Three loops, each in passes of a few values over segments of 16 frames (the chip has 16 registers): TONE (LASER,
 * SIREN, ARCADE, ALARM: one sine / pulse oscillator, a ring partner, a low-pass), REEDS (HORN: up to three saw /
 * pulse reeds through a band and a low-pass) and NOISE (RISER, IMPACT: noise through a state-variable filter beside
 * a sine). What makes a model (its pitch's path, its gate, its sweep) is worked out once a segment (kt_ctl, kh_ctl,
 * kn_ctl): the pitch steps there, phase continuous, the level ramps a frame. Levels: each note-on divides its
 * parts' worst-case peaks into about 0.9. No saturation anywhere. Flash code (see kit.c). */
#include "kit_voice.h"
#include "osc.h"
#include "../voice/svf.h"

#define S_ KIT_SILENT
#define KX_SEG 16u                    /* frames between a model's control points */
#define KX_60DB 9.966f                /* 2^-9.966: -60 dB */

static const char *const KX_LEN[8] = {"1/16", "1/8", "1/4", "3/8", "1/2", "3/4", "1 BAR", "2 BAR"};
static const char *const KX_SHAPE[4] = {"RISE", "FALL", "TRI", "2TONE"};
static const char *const KX_PAT[5] = {"COIN", "JUMP", "POWER", "FALL", "RANDOM"};
#define BEATS(d) {"DECAY", 0, 7, d, PF_ENUM, PC_LIN, 0, 0, KX_LEN, 0.0f, 7.0f}
#define PICK(nm, mx, d, lab) {nm, 0, mx, d, PF_ENUM, PC_LIN, 0, 0, lab, 0.0f, (float)(mx)}

const param_def_t KFX_TABLES[DRUM_COUNT - DRUM_FX0][KIT_PARAMS] = {
    /* LASER: a tone diving to TUNE from DIVE above it (under 0: rising to it), SPEED how soon it is there, CURVE from
     * a straight line to a fast-then-slow fall, TONE sine to pulse, FLUTTR a fast wobble of the pitch, TICK a noise
     * tick at the start */
    {
        HZ("TUNE", 38, 60.0f, 2400.0f), MS("DECAY", 55, 30.0f, 3000.0f), ST("DIVE", -24, 72, 48), PCT("SPEED", 55),
        PCT("CURVE", 50), PCT("TONE", 25), PCT("FLUTTR", 0), PCT("TICK", 20),
    },
    /* SIREN: a tone swept by its own LFO: RATE, DEPTH (about TUNE), SHAPE, TONE sine to a square through a low-pass,
     * DRIFT the pitch's way over the length, FADE how far the level falls by its end */
    {
        HZ("TUNE", 70, 100.0f, 2000.0f), BEATS(4), HZ("RATE", 77, 0.2f, 40.0f), ST("DEPTH", 0, 36, 12),
        PICK("SHAPE", 3, 0, KX_SHAPE), PCT("TONE", 45), ST("DRIFT", -24, 24, 0), PCT("FADE", 25),
    },
    /* HORN: VOICES reeds (saw to a narrow pulse: REED) SPREAD from a unison to a chord (a fifth over, a fourth
     * under), through the horn's band and a low-pass (BRIGHT); BLOOM its attack (a rise from just under the pitch),
     * DROOP the pitch falling at its end */
    {
        HZ("TUNE", 59, 80.0f, 800.0f), BEATS(2), PCT("SPREAD", 57), PCT("BRIGHT", 55), PCT("REED", 40),
        PCT("DROOP", 30), PCT("BLOOM", 30), INT("VOICES", 1, 3, 3),
    },
    /* RISER: a band of noise (RES) and a tone (TONE: their balance) sweeping RANGE up to TUNE across the length
     * (under 0: down to it), a tremolo (TREM) that speeds up to TRATE, SWELL the level growing to the end */
    {
        HZ("TUNE", 89, 300.0f, 8000.0f), BEATS(6), ST("RANGE", -48, 48, 36), QX("RES", 74, 0.7f, 14.0f),
        PCT("TONE", 30), PCT("TREM", 50), HZ("TRATE", 91, 1.0f, 48.0f), PCT("SWELL", 70),
    },
    /* ARCADE: a run of pulse notes (WIDTH) SPEED a second by PATTRN: COIN two notes a STEP apart, JUMP a slide up,
     * POWER an arpeggio climbing, FALL a run down, RANDOM; VIB a vibrato, BLIP each note dying in its slot */
    {
        HZ("TUNE", 80, 100.0f, 2000.0f), MS("DECAY", 64, 40.0f, 3000.0f), PICK("PATTRN", 4, 0, KX_PAT),
        HZ("SPEED", 70, 2.0f, 60.0f), PCT("WIDTH", 50), ST("STEP", 1, 12, 5), PCT("VIB", 0), PCT("BLIP", 0),
    },
    /* ALARM: two tones INTERV apart taking turns RATE a second, DUTY each turn's sounding part, TONE sine to square
     * and brighter, BUZZ a ring partner mixed in, CHIRP each turn sliding */
    {
        HZ("TUNE", 65, 200.0f, 3000.0f), BEATS(4), ST("INTERV", -12, 12, 4), HZ("RATE", 72, 1.0f, 40.0f),
        PCT("TONE", 55), PCT("BUZZ", 0), PCT("DUTY", 80), ST("CHIRP", -12, 12, 0),
    },
    /* IMPACT: a sub (TUNE, falling DROP to it, the noise's corner a little with it) under a burst of low-passed noise
     * (COLOR; NOISE their balance) with DECAY's tail, SLAM a bright crack at the hit, RUMBLE the tail closing and
     * shaking, SWELL the noise rising before the hit (which then comes up to 0.6 s late) */
    {
        HZ("TUNE", 36, 22.0f, 220.0f), MS("DECAY", 94, 200.0f, 6000.0f), ST("DROP", 0, 60, 18),
        HZ("COLOR", 72, 150.0f, 12000.0f), PCT("NOISE", 40), PCT("SLAM", 40), PCT("RUMBLE", 30), PCT("SWELL", 0),
    },
};

/* ------------------------------------------------------- the beat lengths --- */
static const uint8_t KX_STEPS[6] = {1, 2, 4, 6, 8, 12};

uint32_t kit_len_steps(int32_t raw, uint32_t bar)
{
    bar = bar >= 1u && bar <= 64u ? bar : 16u;
    return raw < 6 ? KX_STEPS[raw < 0 ? 0 : raw] : raw == 6 ? bar : 2u * bar;
}

int kit_decay_beats(uint32_t model) { return model < DRUM_COUNT && KIT_TABLES[model][1].fmt == PF_ENUM; }

/* DECAY's beats in frames at the voice's rate: the pool answers ENGINE_Q_STEP / ENGINE_Q_BAR with the tempo (the
 * project's while stopped) and the playing pattern's bar; a caller that knows neither (a test's bare note) gets
 * 120 BPM in 4/4 */
static float kx_len(const engine_note_t *n)
{
    float spp = n->getf ? n->getf(n->ctx, ENGINE_Q_STEP) : (float)n->get(n->ctx, ENGINE_Q_STEP);
    int32_t bar = n->get(n->ctx, ENGINE_Q_BAR);
    if (!(spp >= 500.0f && spp <= 70000.0f))
        spp = 5514.7f;
    return (float)kit_len_steps(kit_raw(n, 1), (uint32_t)(bar > 0 ? bar : 0)) * spp / (float)(1u << n->rsh);
}

/* a level 2^oct (oct <= 0) that is plain 0 once it is far under the voice's end (a render called on after it: no
 * denormal) */
static float kx_env(float oct) { return oct > -20.0f ? kit_exp2(oct) : 0.0f; }

/* -------------------------------------------------------------- passes --- */
/* a sine (gs) and a pulse (gp, its width pw, its offset dc taken out) at inc into t; the phase after */
__attribute__((noinline)) static float kx_osc(float *t, uint32_t n, float ph, float inc, const float *g)
{
    const float gs = g[0], gp = g[1], pw = g[2], dc = g[3], inv = 1.0f / inc;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float p = (ph < pw ? 1.0f : -1.0f) - dc + osc_blep(ph, inc, inv) - osc_blep(osc_wrap(ph + 1.0f - pw), inc, inv);
        t[i] = gs * dsp_sin01(ph) + gp * p;
        ph = osc_wrap(ph + inc);
    }
    return ph;
}

/* a reed: a saw (g[0]) and a pulse added to t */
__attribute__((noinline)) static float kx_reed(float *t, uint32_t n, float ph, float inc, const float *g)
{
    const float gw = g[0], gp = g[1], pw = g[2], dc = g[3], inv = 1.0f / inc;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float b = osc_blep(ph, inc, inv);
        float p = (ph < pw ? 1.0f : -1.0f) - dc + b - osc_blep(osc_wrap(ph + 1.0f - pw), inc, inv);
        t[i] += gw * (ph + ph - 1.0f - b) + gp * p;
        ph = osc_wrap(ph + inc);
    }
    return ph;
}

/* t through the low-pass into out, the level ramping from a by da a frame; the low-pass's state after */
__attribute__((noinline)) static float kx_out(float *out, const float *t, uint32_t n, float lp, float lc, float a,
                                              float da)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        lp += lc * (t[i] - lp);
        out[i] += lp * a;
        a += da;
    }
    return lp;
}

/* ---------------------------------------------------------------- TONE --- */
typedef struct {
    float ph, inc, ph2, inc2, rm;     /* the tone; its partner (ALARM's ring, ARCADE's vibrato) and BUZZ's mix */
    float amp, lp, lc;                /* the level now (each segment ramps to its own); the low-pass */
    float g[4];                       /* kx_osc's: the sine's level, the pulse's, its width, its offset */
    float f0, top, lfo;               /* TUNE and the highest pitch, cycles a frame; the model's slow phase */
    float tk;                         /* TICK's level now */
    float pos, len, dk;               /* frames since the hit; the beats' length (0: DECAY is a time); the level's
                                       * fall, octaves a frame (the long models': after the length) */
    float a, b, c, d, e;              /* the model's own (kt_on) */
} kt_t;
typedef char grv_kt_fits[sizeof(kt_t) <= KIT_U_BYTES ? 1 : -1];

static void kt_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kt_t *s = (kt_t *)v->u.f;
    const float sr = v->sr;
    float tone = 1.0f, pw = 0.5f, lp = 9000.0f, tick = 0.0f, lvl;
    s->f0 = kit_kp(n, m, 0) / sr;
    s->top = fm_minf(0.4f, 10000.0f / sr);
    if (m == DRUM_LASER || m == DRUM_ARCADE) {
        s->dk = KX_60DB / (kit_kp(n, m, 1) * 0.001f * sr);
    } else {
        s->len = kx_len(n);
        s->dk = KX_60DB / (0.05f * sr);
    }
    if (m == DRUM_LASER) {            /* a: DIVE in octaves, b: 1 / the dive's frames, c: CURVE, d e: FLUTTR */
        float fl = kit_kp(n, m, 6);
        s->a = kit_kp(n, m, 2) * (1.0f / 12.0f);
        s->b = s->dk * (1.0f / KX_60DB) * kit_pow(50.0f, kit_kp(n, m, 3));
        s->c = 2.0f * kit_kp(n, m, 4) - 1.0f;
        s->d = 0.4f * fl;
        s->e = (12.0f + 50.0f * fl) / sr;
        tone = kit_kp(n, m, 5);
        pw = 0.5f - 0.3f * tone;
        lp = 3500.0f * kit_pow(5.0f, tone);
        tick = kit_kp(n, m, 7) * hv;
    } else if (m == DRUM_ARCADE) {    /* a: STEP in octaves, b: notes a frame, c: PATTRN, d: VIB, e: BLIP */
        s->a = kit_kp(n, m, 5) * (1.0f / 12.0f);
        s->b = kit_kp(n, m, 3) / sr;
        s->c = kit_kp(n, m, 2);
        s->d = 0.33f * kit_kp(n, m, 6);
        s->e = kit_kp(n, m, 7);
        s->inc2 = (6.0f + 8.0f * kit_kp(n, m, 6)) / sr;
        pw = 0.5f - 0.44f * kit_kp(n, m, 4);
        v->aux = 2;                   /* (RANDOM's first note: TUNE) */
    } else if (m == DRUM_SIREN) {     /* a: DEPTH, b: the LFO, c: SHAPE, d: DRIFT, e: FADE */
        s->a = kit_kp(n, m, 3) * (1.0f / 12.0f);
        s->b = kit_kp(n, m, 2) / sr;
        s->c = kit_kp(n, m, 4);
        s->d = kit_kp(n, m, 6) * (1.0f / 12.0f);
        s->e = kit_kp(n, m, 7);
        tone = kit_kp(n, m, 5);
        lp = 900.0f * kit_pow(18.0f, tone);
    } else {                          /* ALARM. a: INTERV, b: turns a frame, c: DUTY, d: CHIRP */
        s->a = kit_kp(n, m, 2) * (1.0f / 12.0f);
        s->b = kit_kp(n, m, 3) / sr;
        s->c = 0.08f + 0.92f * kit_kp(n, m, 6);
        s->d = kit_kp(n, m, 7) * (1.0f / 12.0f);
        s->rm = kit_kp(n, m, 5);
        s->inc2 = 0.19f * s->f0;
        tone = kit_kp(n, m, 4);
        lp = 1000.0f * kit_pow(14.0f, tone);
    }
    s->g[0] = 1.0f - tone;
    s->g[1] = tone * 0.5f / fm_maxf(pw, 1.0f - pw);   /* (the pulse about its mean: 2 max(pw, 1 - pw) high) */
    s->g[2] = pw;
    s->g[3] = pw + pw - 1.0f;
    s->lc = kit_lp1(lp, sr);
    lvl = 0.9f * g / (1.15f + 1.2f * tick);
    s->tk = 1.2f * tick * lvl;
    s->inc = s->f0;
    v->env = lvl;
    v->k = 1.0f;
}

/* the segment ending len frames on: the pitch it plays at (s->inc), the level it ramps to */
__attribute__((noinline)) static float kt_ctl(kit_voice_t *v, kt_t *s, float len)
{
    const uint32_t m = v->model;
    float t = s->pos + len, oct, env, gate = 1.0f, w;
    s->pos = t;
    s->lfo += len * (m == DRUM_LASER ? s->e : s->b);
    if (s->lfo >= 1.0f) {             /* the slow phase came round: the next note, the other tone */
        s->lfo -= 1.0f;
        v->u16 = (uint16_t)(v->u16 + 1u);
        v->rng = v->rng * 1664525u + 1013904223u;
        v->aux = (uint8_t)(v->rng >> 24);
    }
    w = s->lfo;
    if (m == DRUM_LASER) {
        float x = t * s->b, lin = fm_maxf(1.0f - x, 0.0f);
        /* CURVE: a straight line at its middle; under it the pitch holds, then plunges; over it a fast fall first */
        float bend = s->c < 0.0f ? (x < 1.0f ? 1.0f - x * x * x * x : 0.0f) : kx_env(-9.0f * x);
        oct = s->a * (lin + fm_fabsf(s->c) * (bend - lin)) + s->d * dsp_sin01(w);
    } else if (m == DRUM_ARCADE) {
        const uint32_t i = v->u16, pat = (uint32_t)(s->c + 0.5f);
        if (pat == 0u)
            oct = i ? s->a : 0.0f;
        else if (pat == 1u)
            oct = fm_minf(s->a * ((float)i + w), 3.0f);
        else if (pat == 2u)
            oct = s->a * (float)(i & 3u) + (float)((i >> 2) % 3u);
        else if (pat == 3u)
            oct = -fm_minf(s->a * (float)i, 3.0f);
        else
            oct = s->a * ((float)(v->aux & 7u) - 2.0f);
        s->ph2 = osc_wrap(s->ph2 + len * s->inc2);
        oct += s->d * dsp_sin01(s->ph2);
        gate = 1.0f - s->e * (1.0f - (1.0f - w) * (1.0f - w) * (1.0f - w));   /* BLIP: each note dying in its slot */
    } else if (m == DRUM_SIREN) {
        const uint32_t sh = (uint32_t)(s->c + 0.5f);
        float u = fm_minf(t / s->len, 1.0f);
        w = sh == 1u ? 1.0f - w : sh == 2u ? 1.0f - fm_fabsf(w + w - 1.0f) : sh == 3u ? (w < 0.5f ? 0.0f : 1.0f) : w;
        oct = s->a * (w - 0.5f) + s->d * u;
        gate = 1.0f - s->e * u;
    } else {
        oct = (v->u16 & 1u ? s->a : 0.0f) + s->d * w;
        gate = w < s->c ? 1.0f : 0.0f;
    }
    env = kx_env(s->len > 0.0f ? (t > s->len ? (s->len - t) * s->dk : 0.0f) : -t * s->dk);
    v->k = env;
    s->inc = fm_minf(s->f0 * kit_exp2(oct), s->top);
    return v->env * env * gate;
}

static int kt_run(kit_voice_t *v, float *out, uint32_t n)
{
    kt_t *s = (kt_t *)v->u.f;
    const float tkk = dsp_kpow(0.9955f, v->rsh);  /* the tick: 5 ms */
    uint32_t i = 0, j;
    while (i < n) {
        uint32_t len = n - i < KX_SEG ? n - i : KX_SEG;
        float t[KX_SEG], a1 = kt_ctl(v, s, (float)len);
        s->ph = kx_osc(t, len, s->ph, s->inc, s->g);
        if (s->rm > 0.0f) {           /* BUZZ: the tone times its partner */
            float ph2 = s->ph2;
            const float rm = s->rm, c0 = 1.0f - rm, i2 = s->inc2;
            for (j = 0; j < len; j++) {
                ph2 = osc_wrap(ph2 + i2);
                t[j] *= c0 + rm * dsp_sin01(ph2);
            }
            s->ph2 = ph2;
        }
        s->lp = kx_out(out + i, t, len, s->lp, s->lc, s->amp, (a1 - s->amp) / (float)len);
        s->amp = a1;
        if (s->tk > 1e-4f) {          /* TICK */
            float tk = s->tk;
            uint32_t r = v->rng;
            for (j = 0; j < len; j++) {
                out[i + j] += dsp_noise(&r) * tk;
                tk *= tkk;
            }
            s->tk = tk;
            v->rng = r;
        }
        i += len;
    }
    s->lp = fm_flush(s->lp);
    return s->pos < s->len || v->k > S_;
}

/* --------------------------------------------------------------- REEDS --- */
typedef struct {
    float ph[3], rt[3];               /* the reeds' phases, their intervals (times the pitch) */
    float amp, lp, lc, fg;            /* the level now; the low-pass; the band's share */
    dsp_bp_t bp;                      /* the horn's band */
    float g[4];                       /* kx_reed's: the saw's level, the pulse's, its width, its offset */
    float f0, pos, len;
    float a, b, c, dk;                /* 1 / BLOOM's frames, its dip (octaves); DROOP (octaves); the release */
} kh_t;
typedef char grv_kh_fits[sizeof(kh_t) <= KIT_U_BYTES ? 1 : -1];

static void kh_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g)
{
    kh_t *s = (kh_t *)v->u.f;
    const float sr = v->sr;
    float f = kit_kp(n, m, 0), sp = kit_kp(n, m, 2), br = kit_kp(n, m, 3), reed = kit_kp(n, m, 4);
    float bl = kit_kp(n, m, 6), pw = 0.5f - 0.45f * reed, nv = fm_clampf(kit_kp(n, m, 7), 1.0f, 3.0f);
    v->aux = (uint8_t)(nv + 0.5f);
    s->f0 = f / sr;
    s->len = kx_len(n);
    s->rt[0] = 1.0f;                  /* (7 cents apart at a unison) */
    s->rt[1] = kit_exp2(sp * (7.0f / 12.0f) + 0.006f);
    s->rt[2] = kit_exp2(sp * (-5.0f / 12.0f) - 0.006f);
    s->ph[1] = 0.37f, s->ph[2] = 0.71f;
    s->g[0] = 1.0f - reed;
    s->g[1] = -reed * 0.5f / (1.0f - pw);   /* (turned over: its fundamental with the saw's, not against it) */
    s->g[2] = pw;
    s->g[3] = pw + pw - 1.0f;
    s->lc = kit_lp1(450.0f * kit_pow(28.0f, br), sr);
    s->fg = 0.5f + 1.6f * reed;       /* (a reedier horn honks more in its band) */
    kit_bp_set(&s->bp, fm_minf(f * 2.0f + 500.0f + 900.0f * br, 0.4f * sr), 2.2f, sr);
    s->a = 1.0f / ((3.0f + 140.0f * bl * bl) * 0.001f * sr);
    s->b = 0.14f * bl;
    s->c = kit_kp(n, m, 5);
    s->dk = KX_60DB / ((0.08f + 0.25f * s->c) * sr);   /* (a drooping horn lets go slower) */
    v->env = 0.9f * g / ((0.75f + 0.5f * s->fg) * nv + 0.3f);
    v->k = 1.0f;
}

/* the segment ending len frames on: the reeds' common pitch (cycles a frame), the level it ramps to (*a1) */
__attribute__((noinline)) static float kh_ctl(kit_voice_t *v, kh_t *s, float len, float *a1)
{
    float t = s->pos + len, att = fm_minf(t * s->a, 1.0f), u = t / s->len, oct, env = 1.0f;
    s->pos = t;
    oct = -s->b * (1.0f - att) * (1.0f - att);
    if (u > 0.5f) {                   /* DROOP: from half the length on (an octave by its end), and on through
                                       * the release */
        float x = fm_minf(u + u - 1.0f, 1.5f);
        oct -= s->c * x * x;
    }
    if (t > s->len)
        env = kx_env((s->len - t) * s->dk);
    v->k = env;
    *a1 = v->env * env * att;
    return s->f0 * kit_exp2(oct);
}

static int kh_run(kit_voice_t *v, float *out, uint32_t n)
{
    kh_t *s = (kh_t *)v->u.f;
    const float fg = s->fg, lc = s->lc;
    uint32_t i = 0, j;
    while (i < n) {
        uint32_t len = n - i < KX_SEG ? n - i : KX_SEG;
        float t[KX_SEG], a1, inc = kh_ctl(v, s, (float)len, &a1), a = s->amp, da = (a1 - a) / (float)len, lp = s->lp;
        for (j = 0; j < len; j++)
            t[j] = 0.0f;
        for (j = 0; j < v->aux; j++)
            s->ph[j] = kx_reed(t, len, s->ph[j], fm_minf(inc * s->rt[j], 0.4f), s->g);
        for (j = 0; j < len; j++) {
            float x = t[j];
            x += fg * dsp_bp(&s->bp, x);
            lp += lc * (x - lp);
            out[i + j] += lp * a;
            a += da;
        }
        s->lp = lp;
        s->amp = a1;
        i += len;
    }
    dsp_bp_flush(&s->bp);
    s->lp = fm_flush(s->lp);
    return s->pos < s->len || v->k > S_;
}

/* --------------------------------------------------------------- NOISE --- */
typedef struct {
    svf_t sf;
    svf_coef_t sc;
    float ph, inc;                    /* the tone (RISER's sweep, IMPACT's sub) */
    float ng, tg;                     /* the noise's and the tone's levels now (each segment ramps to its own) */
    float f0, lfo, pos, len, dk;      /* TUNE; the tremolo's / the rumble's phase; the length; the fall */
    float a, b, c, d, e, f, g, h;     /* the model's own (kn_on) */
} kn_t;
typedef char grv_kn_fits[sizeof(kn_t) <= KIT_U_BYTES ? 1 : -1];

/* (out of line: fm_tanf inline at each call site costs flash, not speed) */
__attribute__((noinline)) static void kn_svf(svf_coef_t *c, float hz, float k, float sr)
{
    svf_coef_sr(c, hz, k, sr, 1.0f / sr);
}

static void kn_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kn_t *s = (kn_t *)v->u.f;
    const float sr = v->sr;
    s->f0 = kit_kp(n, m, 0);          /* (Hz: kn_ctl's filter wants it) */
    if (m == DRUM_RISER) {            /* a: RANGE in octaves, b: the band's damping, c: TONE, d: TREM, e: TRATE,
                                       * f: SWELL, g: 1 / the length */
        s->len = kx_len(n);
        s->dk = KX_60DB / (0.04f * sr);
        s->a = kit_kp(n, m, 2) * (1.0f / 12.0f);
        s->b = 1.0f / kit_kp(n, m, 3);
        s->c = kit_kp(n, m, 4);
        s->d = kit_kp(n, m, 5);
        s->d = s->d * (2.0f - s->d);  /* (the gate's depth: deep early in the knob) */
        s->e = kit_kp(n, m, 6) / sr;
        s->f = kit_kp(n, m, 7);
        s->g = 1.0f / s->len;
        /* the tremolo's cycles over the length (its rate grows with the square of the way): it ends on a peak */
        s->lfo = s->len * s->e * 0.41667f;
        s->lfo = 1.0f - (s->lfo - fm_floorf(s->lfo));
        v->env = 0.9f * g / (1.0f + 1.3f * (1.0f - s->c));
    } else {                          /* IMPACT. a: DROP, b: the drop's halving a frame, c: COLOR, d: NOISE,
                                       * e: SLAM, f: RUMBLE, g: SWELL's frames, h: the sub's fall */
        float dec = kit_kp(n, m, 1) * 0.001f * sr;
        s->dk = KX_60DB / dec;
        s->a = kit_kp(n, m, 2) * (1.0f / 12.0f);
        s->b = 1.0f / (0.07f * sr);
        s->c = kit_kp(n, m, 3);
        s->d = kit_kp(n, m, 4);
        s->e = kit_kp(n, m, 5) * hv;
        s->f = kit_kp(n, m, 6);
        s->g = kit_kp(n, m, 7) * 0.6f * sr;
        s->h = KX_60DB / (0.6f * dec + 0.12f * sr);
        v->env = 0.9f * g / (1.0f - 0.5f * s->d + 1.3f * s->d * (1.0f + 0.6f * s->f) + 1.9f * s->e);
    }
    v->k = 1.0f;
}

/* the segment ending len frames on: the filter and the tone's pitch set, the levels it ramps to (o[0] the noise's,
 * o[1] the tone's) */
__attribute__((noinline)) static void kn_ctl(kit_voice_t *v, kn_t *s, float len, float *o)
{
    const float sr = v->sr, lvl = v->env, top = fm_minf(0.4f * sr, 14000.0f);
    float t = s->pos + len, hz, env = 1.0f;
    s->pos = t;
    if (v->model == DRUM_RISER) {
        float u = fm_minf(t * s->g, 1.0f), amp;
        hz = fm_clampf(s->f0 * kit_exp2(-s->a * (1.0f - u)), 30.0f, top);
        s->lfo = osc_wrap(s->lfo + len * s->e * (0.125f + 0.875f * u * u));
        if (t > s->len)
            env = kx_env((s->len - t) * s->dk);
        /* (the tremolo: a rounded gate, open on the phase's turn) */
        amp = lvl * env * (1.0f - s->f + s->f * u * u)
              * (1.0f - s->d * fm_clampf(0.5f - 1.5f * dsp_sin01(osc_wrap(s->lfo + 0.25f)), 0.0f, 1.0f));
        kn_svf(&s->sc, hz, s->b, sr);
        s->inc = 0.5f * hz / sr;      /* (the tone an octave under the band) */
        o[0] = amp * (1.0f - s->c) * 0.6f * s->sc.k * kit_bp_gain(hz, 1.0f / s->sc.k, sr);
        o[1] = amp * s->c;
    } else {
        float th = t - s->g;
        if (th < 0.0f) {              /* SWELL: the noise rising to the hit */
            hz = s->c;
            o[0] = lvl * 0.7f * (0.3f + s->d) * kit_exp2(7.0f * th / s->g);
            o[1] = 0.0f;
            s->inc = s->f0 / sr;
        } else {
            float ne = kx_env(-th * s->dk), sl = s->e * kx_env(-th * s->b * 5.0f), te = kx_env(-th * s->h);
            float pe = s->a * kx_env(-th * s->b);   /* the drop left, octaves (the noise's corner falls with it) */
            s->lfo = osc_wrap(s->lfo + len * 9.0f / sr);
            hz = s->c * kit_exp2(-3.0f * s->f * (1.0f - ne)) * (1.0f + 5.0f * sl + 0.4f * pe);
            o[0] = lvl * (s->d * ne * (1.0f + 0.6f * s->f * (1.0f - ne) * dsp_sin01(s->lfo)) + 1.6f * sl);
            o[1] = lvl * (1.0f - 0.5f * s->d) * te;
            s->inc = fm_minf(s->f0 * kit_exp2(pe) / sr, 0.4f);
            env = fm_maxf(ne, te);
        }
        hz = fm_clampf(hz, 30.0f, top);
        kn_svf(&s->sc, hz, 1.5f, sr);
        /* (the low-pass takes the noise's level with its corner: give it back, as the band's gain does) */
        o[0] *= 0.6f * fm_minf(kit_rsqrt(2.0f * hz / sr), 5.0f);
    }
    v->k = env;
}

static int kn_run(kit_voice_t *v, float *out, uint32_t n)
{
    kn_t *s = (kn_t *)v->u.f;
    const uint32_t type = v->model == DRUM_RISER ? SVF_BP : SVF_LP;
    float ph = s->ph, ng = s->ng, tg = s->tg;
    uint32_t r = v->rng, i = 0, j;
    while (i < n) {
        uint32_t len = n - i < KX_SEG ? n - i : KX_SEG;
        float o[2], dn, dt, inc;
        kn_ctl(v, s, (float)len, o);
        dn = (o[0] - ng) / (float)len;
        dt = (o[1] - tg) / (float)len;
        inc = s->inc;
        for (j = 0; j < len; j++, i++) {
            float y = svf_tick(&s->sf, &s->sc, dsp_noise(&r), type);
            ph = osc_wrap(ph + inc);
            out[i] += y * ng + dsp_sin01(ph) * tg;
            ng += dn;
            tg += dt;
        }
        ng = o[0], tg = o[1];
    }
    s->sf.ic1 = fm_flush(s->sf.ic1);
    s->sf.ic2 = fm_flush(s->sf.ic2);
    s->ph = ph, s->ng = ng, s->tg = tg;
    v->rng = r;
    return s->pos < s->len || s->pos < s->g * (type == SVF_LP ? 1.0f : 0.0f) || v->k > S_;
}

/* ------------------------------------------------------------ dispatch --- */
void kfx_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    if (m == DRUM_HORN)
        kh_on(v, n, m, g);
    else if (m == DRUM_RISER || m == DRUM_IMPACT)
        kn_on(v, n, m, g, hv);
    else
        kt_on(v, n, m, g, hv);
}

int kfx_run(kit_voice_t *v, float *out, uint32_t n)
{
    if (v->model == DRUM_HORN)
        return kh_run(v, out, n);
    if (v->model == DRUM_RISER || v->model == DRUM_IMPACT)
        return kn_run(v, out, n);
    return kt_run(v, out, n);
}
