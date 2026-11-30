/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The STRINGS engine (strings.h). BOWED per sample: the bow's two one-poles, up to three band-limited saws, the
 * bow-position comb, the bow's low-pass, the bow-hair noise and the body's three resonances. PLUCKED per sample: one
 * or two loop reads (cubic Lagrange), the loop low-pass and gain, the pluck written in, the finger noise, the body.
 * Per call (at most a control tick): the live values ease toward the hook's targets, the vibrato and the pitches, the
 * filters' coefficients (ramped across the call), the loop's phase delay and gain. The string loop (the read, the
 * phase-delay compensation, the triangle pluck) follows bass.c. */
#include "strings.h"
#include "osc.h"

#define STR_MASK (STR_LINE_FRAMES - 1u)
#define STR_MAX_SLOTS 8u
/* the lines hold 16-bit floats of our own: a sign, 4 bits of exponent (2^-13 .. 2^1: under 4, the bowed ensemble's
 * sum fits) and 11 of mantissa: 12 bits of precision at every level, so a dying high string keeps its pitch (a
 * linear 16 bits did not: 50 cents out once it fell 40 dB). The store truncates toward zero, so a string can never
 * hang on one value (a rounding deadband) and falls to exact zero under 2^-13 (-78 dB). Half the RAM of floats. */
static inline int16_t q16(float x)
{
    fm_bits_t b;
    int32_t e;
    b.f = x;
    e = (int32_t)(b.u >> 23 & 0xFFu) - 127;
    if (e < -13)
        return 0;
    if (e > 1)                        /* (never in use: the largest under 4) */
        return (int16_t)((b.u >> 16 & 0x8000u) | 0x7FFFu);
    return (int16_t)((b.u >> 16 & 0x8000u) | (uint32_t)(e + 14) << 11 | (b.u >> 12 & 0x7FFu));
}

static inline float uq(int16_t v)
{
    fm_bits_t b;
    uint32_t c = (uint16_t)v, e = c >> 11 & 15u;
    if (!e)
        return 0.0f;
    b.u = (c & 0x8000u) << 16 | (e + 113u) << 23 | (c & 0x7FFu) << 12;   /* 113 = 127 - 14 */
    return b.f;
}
#define STR_SILENT 1e-4f
#define STR_BOW_LEVEL 0.25f           /* a player's saw level before the body (three players and the body: < 1) */
#define STR_PLUCK_LEVEL 0.65f
/* the plucked bridge's slope term: 1 / (2 sin(pi 1 kHz / sr)), at each voice rate (engine.h) */
static const float STR_SHELF[ENGINE_RATES] = {7.0f, 3.52f, 1.78f};
#define STR_COMB 0.75f                /* how deep the bow-position notches go (a real bow does not null them) */

static const char *const MODES[] = {"BOWED", "PLUCK"};

const param_def_t STRINGS_PARAMS[STR_NPARAMS] = {
    {"MODE", 0, 1, 0, PF_ENUM, PC_LIN, 0, 0, MODES, 0.0f, 1.0f},
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
    {"SIZE", 0, 100, 40, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* body: violin, viola, cello, bass */
    {"ONSET", 0, 127, 60, PF_MS, PC_EXP, 73, 0, 0, 8.0f, 900.0f},      /* bow: bite .. swell; pluck: nail .. finger */
    {"BRIGHT", 0, 100, 35, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},      /* bow pressure; the loop's brightness */
    {"POS", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},          /* near the bridge .. toward the board */
    {"VIB", 0, 100, 35, PF_PCT, PC_LIN, 1, 0, 0, 0.0f, 1.0f},          /* vibrato depth: 0..+-30 cents */
    {"V RATE", 0, 100, 45, PF_HZ, PC_LIN, 0, 0, 0, 4.0f, 7.0f},
    {"V DLY", 0, 127, 64, PF_MS, PC_SQR, 0, 0, 0, 0.0f, 1500.0f},      /* straight tone first, then the vibrato */
    {"ENSEM", 0, 100, 65, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* solo .. a section of three, +-9 cents */
    {"NOISE", 0, 100, 25, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* bow hair; the finger on the string */
    {"DECAY", 0, 127, 80, PF_MS, PC_EXP, 0, 0, 0, 150.0f, 12000.0f},   /* plucked T60; bowed: the ring after the lift */
};

typedef struct {                      /* the voice: a handle on its slot */
    uint32_t gen;
    uint8_t slot, live, rsv[2];
} strings_voice_t;

typedef char grv_strings_voice_fits[sizeof(strings_voice_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

static strings_slot_t *grv_str_slot;
static uint32_t grv_str_n, grv_str_clock, grv_str_gen;

/* the players of a section: detune (of ENSEM's +-9 cents), vibrato rate and depth, each a little their own */
static const float PL_DET[3] = {0.0f, 1.0f, -0.85f};
static const float PL_VRATE[3] = {1.0f, 1.07f, 0.93f};
static const float PL_VDEPTH[3] = {1.0f, 0.8f, 1.15f};

/* the body's resonances at SIZE 0, 1/3, 2/3, 1 (violin, viola, cello, double bass): air, the main wood mode, the
 * bridge hill. The hill moves less than the air: it is the bridge's own, and a bigger bridge is not much bigger */
static const float BODY_HZ[3][4] = {{275.0f, 220.0f, 105.0f, 62.0f},
                                    {470.0f, 380.0f, 200.0f, 120.0f},
                                    {2600.0f, 2200.0f, 1400.0f, 900.0f}};
static const float BODY_Q[3] = {7.0f, 4.0f, 1.3f};
static const float BODY_G[3] = {0.45f, 0.6f, 0.55f};
#define BODY_DRY 0.6f

void strings_attach(void *mem, uint32_t bytes)
{
    uint32_t i;
    grv_str_slot = (strings_slot_t *)mem;
    grv_str_n = mem ? bytes / STRINGS_SLOT_BYTES : 0u;
    if (grv_str_n > STR_MAX_SLOTS)
        grv_str_n = STR_MAX_SLOTS;
    grv_str_clock = grv_str_gen = 0;        /* a fresh machine: the same notes sound the same */
    for (i = 0; i < grv_str_n; i++) {
        grv_str_slot[i].gen = 0;
        grv_str_slot[i].busy = 0;
        grv_str_slot[i].stamp = 0;
    }
}

uint32_t strings_slots(void) { return grv_str_n; }

void strings_register(void) { params_register(PG_ENGINE, ENG_STRINGS, STRINGS_PARAMS, STR_NPARAMS); }

static float sp(const engine_note_t *n, uint32_t i)
{
    return params_phys(&STRINGS_PARAMS[i], n->get(n->ctx, PID_ENGINE + i));
}

static float spf(const engine_note_t *n, uint32_t i)   /* the live value, finer than a raw step */
{
    return n->getf ? params_physf(&STRINGS_PARAMS[i], n->getf(n->ctx, PID_ENGINE + i)) : sp(n, i);
}

static float lp_delay(float c, float w)   /* the one-pole loop low-pass's phase delay (samples) at angle w */
{
    float a = 1.0f - c;
    return dsp_atanf(a * fm_sinf(w) / (1.0f - a * fm_cosf(w))) / w;
}

static float lp_gain(float c, float w)
{
    float a = 1.0f - c, re = 1.0f - a * fm_cosf(w), im = a * fm_sinf(w);
    return c * fm_rsqrtf(re * re + im * im);
}

static float per_period(float f0, float t60)   /* the gain per period that decays 60 dB in t60 ms */
{
    return fm_exp2f(-9.965784f * 1000.0f / (f0 * fm_maxf(t60, 1.0f)));
}

/* the note's pitch: note + OCT octaves, folded by octaves into the line's range (plucked) or a sane one (bowed) */
static float note_hz(const engine_note_t *n)
{
    float hz = 440.0f * fm_exp2f(((float)n->note - 69.0f + 12.0f * sp(n, STR_OCT)) * (1.0f / 12.0f));
    while (hz < 43.5f)
        hz *= 2.0f;
    while (hz > 4200.0f)
        hz *= 0.5f;
    if (n->pitch != 0.0f)             /* the track's tuning on top (engine.h) */
        hz = fm_clampf(hz * fm_exp2f(n->pitch * (1.0f / 12.0f)), 30.0f, 6000.0f);
    return hz;
}

static strings_slot_t *slot_of(const strings_voice_t *v)
{
    if (!v->live || v->slot >= grv_str_n || grv_str_slot[v->slot].gen != v->gen)
        return 0;
    return &grv_str_slot[v->slot];
}

static uint32_t slot_pick(void)       /* a free slot, else the least recently heard */
{
    uint32_t i, best = 0;
    for (i = 0; i < grv_str_n; i++)
        if (!grv_str_slot[i].busy)
            return i;
    for (i = 1; i < grv_str_n; i++)
        if (grv_str_slot[i].stamp < grv_str_slot[best].stamp)
            best = i;
    return best;
}

static void body_tune(strings_slot_t *S)
{
    float x = fm_clampf(S->size, 0.0f, 1.0f) * 3.0f, f;
    uint32_t i, j = (uint32_t)x;
    j = j > 2u ? 2u : j;
    f = x - (float)j;
    for (i = 0; i < 3u; i++)
    {
        dsp_bp_set(&S->body[i], BODY_HZ[i][j] * fm_powf(BODY_HZ[i][j + 1u] / BODY_HZ[i][j], f), BODY_Q[i], S->sr);
        S->body[i].b0 *= BODY_G[i];   /* each resonance's gain folded into its filter (its states scale with it) */
    }
    S->bsize = S->size;
}

/* the live values the hook (and the note-on) reads: targets the render eases to */
static void targets(strings_slot_t *S, const engine_note_t *n)
{
    S->tbr = spf(n, STR_BRIGHT);
    S->tpos = spf(n, STR_POS);
    S->tvib = spf(n, STR_VIB);
    S->tvr = spf(n, STR_VRATE);
    S->tens = spf(n, STR_ENSEM);
    S->tnz = spf(n, STR_NOISE);
    S->tsize = spf(n, STR_SIZE);
}

/* the trapezoidal SVF low-pass's coefficients (Q 0.71) for a cutoff */
static void svf_coef(float fc, float sr, float *a1, float *a2, float *a3)
{
    float g = fm_tanf(FM_PI * fm_clampf(fc, 20.0f, 0.42f * sr) / sr);
    *a1 = 1.0f / (1.0f + g * (g + 1.41421356f));
    *a2 = g * *a1;
    *a3 = g * *a2;
}

/* the bow's cutoff: pressure (BRIGHT), velocity, and the bow's grip (a catching bow is darker); toward the board
 * (POS) a little darker too */
static float bow_cutoff(const strings_slot_t *S)
{
    float h = 3.5f * fm_powf(14.0f, S->br) * (0.65f + 0.7f * S->vel) * (0.5f + 0.5f * S->e2) * (1.15f - 0.4f * S->pos);
    return fm_clampf(S->f0 * h, 150.0f, 12000.0f);
}

/* the plucked loop's low-pass: harmonics the loop keeps, brighter for a harder pluck, darker once damped */
static float pluck_c(const strings_slot_t *S)
{
    float h = 3.0f * fm_powf(20.0f, S->br) * (0.7f + 0.6f * S->vel), fc = S->f0 * fm_maxf(h, 2.5f), c;
    /* past 0.3 SR the one-pole runs out of top: open it on toward no filter at all, so a high string (whose loop
     * the filter would otherwise empty in a few hundred periods) still rings */
    c = dsp_lp1(fm_minf(fc, 0.3f * S->sr), S->sr);
    if (fc > 0.3f * S->sr)
        c += (1.0f - c) * fm_minf((fc - 0.3f * S->sr) * (1.0f / (0.7f * S->sr)), 1.0f);
    return c * (S->gate ? 1.0f : 0.6f);
}

static void str_on(void *vv, const engine_note_t *n)
{
    strings_voice_t *v = (strings_voice_t *)vv;
    strings_slot_t *S = slot_of(v);
    float hz = note_hz(n), vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f), g, onset, decay;
    uint32_t mode = (uint32_t)params_clamp(&STRINGS_PARAMS[STR_MODE], n->get(n->ctx, PID_ENGINE + STR_MODE)), i, k;
    v->live = 0;
    if (!grv_str_n)
        return;
    v->slot = (uint8_t)(S ? v->slot : slot_pick());   /* a voice played again restarts its own slot */
    S = &grv_str_slot[v->slot];
    if (++grv_str_gen == 0)
        grv_str_gen = 1;
    v->gen = S->gen = grv_str_gen;
    v->live = 1;
    S->stamp = ++grv_str_clock;
    S->busy = 1;
    S->gate = 1;
    S->mode = (uint8_t)mode;
    S->rsh = (uint8_t)n->rsh;
    S->sr = n->sr;
    S->f0 = hz;
    S->vel = vel;
    targets(S, n);
    S->br = S->tbr;
    S->pos = S->tpos;
    S->vib = S->tvib;
    S->vr = S->tvr;
    S->ens = S->tens;
    S->nz = S->tnz;
    S->size = S->tsize;
    S->vdel = sp(n, STR_VDELAY) * 0.001f * S->sr;
    S->vt = 0;
    S->w = 0;
    S->t = 0;
    S->quiet = 0;
    S->rng = 0x9E3779B9u ^ (grv_str_gen * 2654435761u);
    for (k = 0; k < 2u; k++)
        for (i = 0; i < STR_LINE_FRAMES; i++)
            S->buf[k][i] = 0;
    for (k = 0; k < 3u; k++) {
        S->ph[k] = k ? dsp_rand01(&S->rng) : 0.0f;    /* the players do not start in phase */
        S->vph[k] = dsp_rand01(&S->rng);
        S->inc[k] = hz * n->dt;
        S->body[k].s1 = S->body[k].s2 = 0.0f;
    }
    body_tune(S);
    dsp_bp_set(&S->nbp, 3200.0f, 0.7f, S->sr);
    S->nbp.s1 = S->nbp.s2 = 0.0f;
    S->ic1 = S->ic2 = 0.0f;
    S->e1 = S->e2 = 0.0f;
    g = n->accent ? 1.0f : 0.85f;     /* the chain scales the level by velocity; the accent is the engine's */
    onset = sp(n, STR_ONSET);
    decay = sp(n, STR_DECAY);
    S->decay = decay;
    if (mode == STR_BOWED) {
        onset *= 1.25f - 0.5f * vel;  /* a firmer bow bites sooner */
        S->kon = 1.0f - dsp_tau(onset * 0.5f, S->sr);   /* two stages, each half the time */
        /* the lift: the string and the body ring down 60 dB in 70 ms .. 1 s (DECAY); each stage a sixth of it */
        S->koff = 1.0f - dsp_tau((60.0f + 0.08f * decay) * (1.0f / 6.0f), S->sr);
        svf_coef(bow_cutoff(S), S->sr, &S->a1, &S->a2, &S->a3);
        S->og = STR_BOW_LEVEL * g;
        return;
    }
    /* plucked: the loop at this pitch; the second string (ENSEM) a few cents up, plucked a moment later */
    S->c = pluck_c(S);
    for (k = 0; k < 2u; k++) {
        float f = hz * fm_exp2f(PL_DET[k] * 7.0f * S->ens * (1.0f / 1200.0f));
        (void)f;
        S->rd[k] = 0.0f;
        S->s[k] = 0.0f;
    }
    S->gper = per_period(hz, decay);
    S->gcur = fm_minf(S->gper / lp_gain(S->c, FM_TWO_PI * hz / S->sr), 0.99995f);
    S->rel = fm_minf(decay, 320.0f);  /* the hand on the string */
    S->beta = 0.06f + 0.40f * S->pos;
    S->n0 = S->sr / hz;
    /* the rounding of the pluck: a soft finger (slow ONSET) .. a nail; a harder pluck is sharper */
    S->ec = dsp_lp1(8000.0f * fm_powf(0.08f, params_unit(&STRINGS_PARAMS[STR_ONSET],
                                                         n->get(n->ctx, PID_ENGINE + STR_ONSET)))
                    * (0.6f + 0.8f * vel), S->sr);
    S->es = S->es2 = S->dc = S->op = 0.0f;
    S->amp = g * S->beta / (S->beta + 0.1f) * 1.53f;   /* a pluck near the bridge is steep: even it out */
    S->nlev = S->nz * 0.08f * g;
    /* the bridge's slope shelf lifts a high note's fundamental too (|1 + j f0 / 1 kHz|): take it back */
    S->og = STR_PLUCK_LEVEL * (S->ens > 0.01f ? 1.0f / (1.0f + 0.7f * S->ens) : 1.0f)
            * fm_rsqrtf(1.0f + hz * hz * (1.0f / (1000.0f * 1000.0f)));
    S->ens = S->ens > 0.01f ? S->ens : 0.0f;   /* the second string is decided at the pluck */
}

void strings_control(void *vv, const engine_note_t *n)
{
    strings_slot_t *S = slot_of((const strings_voice_t *)vv);
    if (S) {
        float f0 = note_hz(n), d;
        targets(S, n);
        if (S->mode == STR_PLUCKED && S->gate && ((d = spf(n, STR_DECAY)) != S->decay || f0 != S->f0)) {
            S->decay = d;             /* DECAY follows a held string (the render eases the loop gain: ~10 ms) */
            S->gper = per_period(f0, d);
            S->rel = fm_minf(d, 320.0f);
        }
        S->f0 = f0;                   /* (the track's tuning: each call's pitches and the loop's delay ease there) */
    }
}

static void str_off(void *vv)
{
    strings_slot_t *S = slot_of((const strings_voice_t *)vv);
    if (!S || !S->gate)
        return;
    S->gate = 0;
    if (S->mode == STR_PLUCKED)
        S->gper = per_period(S->f0, S->rel);
}

/* the live values ease toward the targets (about 4 ms) */
static void ease(strings_slot_t *S)
{
    S->br += 0.3f * (S->tbr - S->br);
    S->pos += 0.3f * (S->tpos - S->pos);
    S->vib += 0.3f * (S->tvib - S->vib);
    S->vr += 0.3f * (S->tvr - S->vr);
    S->nz += 0.3f * (S->tnz - S->nz);
    S->size += 0.3f * (S->tsize - S->size);
    if (S->mode == STR_BOWED)
        S->ens += 0.3f * (S->tens - S->ens);
    if (fm_fabsf(S->size - S->bsize) > 0.002f)
        body_tune(S);
}

/* the vibrato now, in cents, for player k (advances its phase by n frames); it fades in after V DLY */
static float vibrato(strings_slot_t *S, uint32_t k, uint32_t n, float fade)
{
    S->vph[k] += S->vr * PL_VRATE[k] * (float)n * (1.0f / S->sr);
    S->vph[k] -= fm_floorf(S->vph[k]);
    return 30.0f * S->vib * PL_VDEPTH[k] * fade * osc_sin(S->vph[k]);
}

/* the body on a local copy of its filters (locals: the compiler keeps them in registers, out cannot alias them) */
static inline float body(dsp_bp_t *bd, float x)
{
    return BODY_DRY * x + dsp_bp(&bd[0], x) + dsp_bp(&bd[1], x) + dsp_bp(&bd[2], x);   /* (BODY_G: in b0) */
}

static void body_load(const strings_slot_t *S, dsp_bp_t *bd, dsp_bp_t *nb)
{
    bd[0] = S->body[0];
    bd[1] = S->body[1];
    bd[2] = S->body[2];
    *nb = S->nbp;
}

static void body_store(strings_slot_t *S, dsp_bp_t *bd, dsp_bp_t *nb)
{
    uint32_t i;
    for (i = 0; i < 3u; i++) {
        dsp_bp_flush(&bd[i]);
        S->body[i] = bd[i];
    }
    dsp_bp_flush(nb);
    S->nbp = *nb;
}

static int bowed_render(strings_slot_t *S, float *out, uint32_t n)
{
    float fn = 1.0f / (float)n, fade, dinc[3], inv[3], b1, b2, a1, a2, a3, da1, da2, da3, D, Df, m, re, im;
    float e1 = S->e1, e2 = S->e2, k = S->gate ? S->kon : S->koff, tgt = S->gate ? 1.0f : 0.0f;
    float ic1 = S->ic1, ic2 = S->ic2, og = S->og, nA, nB, peak = 0.0f, ph[3], inc[3];
    int16_t *buf = S->buf[0];
    uint32_t i, p, np, w = S->w, rng = S->rng, Di;
    dsp_bp_t bd[3], nb;
    ease(S);
    body_load(S, bd, &nb);
    for (p = 0; p < 3u; p++) {
        ph[p] = S->ph[p];
        inc[p] = S->inc[p];
    }
    fade = fm_clampf(((float)S->vt - S->vdel) * (1.0f / (0.5f * S->sr)), 0.0f, 1.0f);
    S->vt += n;
    /* the second and third players come in over the first quarter of ENSEM's travel, then spread */
    b1 = fm_clampf(S->ens * 4.0f, 0.0f, 1.0f);
    np = b1 > 0.0f ? 3u : 1u;
    og *= 1.0f / (1.0f + 0.9f * b1);
    for (p = 0; p < np; p++) {
        float cents = vibrato(S, p, n, fade) + PL_DET[p] * 9.0f * S->ens;
        float t = fm_minf(S->f0 * fm_exp2f(cents * (1.0f / 1200.0f)) * (1.0f / S->sr), 0.45f);
        dinc[p] = (t - inc[p]) * fn;
        inv[p] = 1.0f / (inc[p] + 0.5f * (t - inc[p]));
    }
    b2 = b1;
    /* the bow's low-pass, ramped across the call to where the bow will be */
    svf_coef(bow_cutoff(S), S->sr, &a1, &a2, &a3);
    da1 = (a1 - S->a1) * fn;
    da2 = (a2 - S->a2) * fn;
    da3 = (a3 - S->a3) * fn;
    a1 = S->a1;
    a2 = S->a2;
    a3 = S->a3;
    /* the bow-position comb a fraction beta of the period back; the fundamental's loss given back */
    {
        float beta = 0.07f + 0.18f * S->pos;
        D = beta * S->sr / S->f0;
        re = 1.0f - STR_COMB * fm_cosf(FM_TWO_PI * beta);
        im = STR_COMB * fm_sinf(FM_TWO_PI * beta);
        m = fm_powf(re * re + im * im, -0.35f);
    }
    D = fm_clampf(D, 1.0f, (float)(STR_LINE_FRAMES - 4u));
    Di = (uint32_t)D;
    Df = D - (float)Di;
    /* bow hair: a hiss while the bow moves, more while it bites (e1 ahead of e2) */
    nA = S->nz * 0.012f;
    nB = S->nz * 0.25f;
    for (i = 0; i < n; i++) {
        float x, y, v1, v2, v3, z;
        e1 += k * (tgt - e1);
        e2 += k * (e1 - e2);
        x = 2.0f * ph[0] - 1.0f - osc_blep(ph[0], inc[0], inv[0]);
        ph[0] = osc_wrap(ph[0] + inc[0]);
        inc[0] += dinc[0];
        if (np > 1u) {
            float s = 2.0f * ph[1] - 1.0f - osc_blep(ph[1], inc[1], inv[1]);
            s += 2.0f * ph[2] - 1.0f - osc_blep(ph[2], inc[2], inv[2]);
            ph[1] = osc_wrap(ph[1] + inc[1]);
            ph[2] = osc_wrap(ph[2] + inc[2]);
            inc[1] += dinc[1];
            inc[2] += dinc[2];
            x += b2 * s;
        }
        buf[w & STR_MASK] = q16(x);
        y = (x - STR_COMB * (uq(buf[(w - Di) & STR_MASK]) * (1.0f - Df) + uq(buf[(w - Di - 1u) & STR_MASK]) * Df)) * m;
        a1 += da1;
        a2 += da2;
        a3 += da3;
        v3 = y - ic2;
        v1 = a1 * ic1 + a2 * v3;
        v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        z = dsp_bp(&nb, dsp_noise(&rng)) * (nA * e2 + nB * fm_maxf(e1 - e2, 0.0f));
        y = body(bd, v2 * e2 + z) * og;
        out[i] += y;
        peak = fm_maxf(peak, fm_fabsf(y));
        w++;
    }
    S->a1 = a1;
    S->a2 = a2;
    S->a3 = a3;
    S->e1 = fm_flush(e1);
    S->e2 = fm_flush(e2);
    S->ic1 = fm_flush(ic1);
    S->ic2 = fm_flush(ic2);
    for (p = 0; p < 3u; p++) {
        S->ph[p] = ph[p];
        S->inc[p] = inc[p];
    }
    body_store(S, bd, &nb);
    S->w = w & STR_MASK;
    S->rng = rng;
    S->quiet = !S->gate && e2 < 1e-4f && peak < STR_SILENT ? S->quiet + n : 0u;
    return S->quiet <= 1024u;
}

/* a cubic Lagrange read of line b, d samples behind w (d >= 3.5), in the Farrow form. The four points it reads
 * slide one place a sample (w moves on, d barely does), so a read keeps them decoded (lag_t) and decodes only the
 * new one; a jump of d's whole part (rare: the vibrato, a slide) reads all four again. Every point it holds sits
 * behind the write index, so nothing it keeps is overwritten under it */
typedef struct { uint32_t ip; float x0, x1, x2, x3; } lag_t;

/* the four Lagrange weights of a read at fraction f (the same polynomial as lag_read's) */
static void lag_w(float f, float *h)
{
    float fm1 = f - 1.0f, fm2 = f - 2.0f, fp1 = f + 1.0f;
    h[0] = -f * fm1 * fm2 * (1.0f / 6.0f);
    h[1] = fp1 * fm1 * fm2 * 0.5f;
    h[2] = -fp1 * f * fm2 * 0.5f;
    h[3] = fp1 * f * fm1 * (1.0f / 6.0f);
}

GRV_INLINE float lag_read(lag_t *r, const int16_t *b, uint32_t w, float d)
{
    uint32_t di = (uint32_t)d, ip = w - di - 1u;
    float f = 1.0f - (d - (float)di), c1, c2, c3;
    if (ip == r->ip + 1u) {
        r->x0 = r->x1, r->x1 = r->x2, r->x2 = r->x3;
        r->x3 = uq(b[(ip + 2u) & STR_MASK]);
    } else if (ip != r->ip) {
        r->x0 = uq(b[(ip - 1u) & STR_MASK]);
        r->x1 = uq(b[ip & STR_MASK]);
        r->x2 = uq(b[(ip + 1u) & STR_MASK]);
        r->x3 = uq(b[(ip + 2u) & STR_MASK]);
    }
    r->ip = ip;
    c3 = (r->x3 - r->x0) * (1.0f / 6.0f) + 0.5f * (r->x1 - r->x2);
    c2 = 0.5f * (r->x0 + r->x2) - r->x1;
    c1 = r->x2 - r->x0 * (1.0f / 3.0f) - 0.5f * r->x1 - r->x3 * (1.0f / 6.0f);
    return ((c3 * f + c2) * f + c1) * f + r->x1;
}

static int plucked_render(strings_slot_t *S, float *out, uint32_t n)
{
    float fn = 1.0f / (float)n, fade, d0[2], dd[2], gl, c, g2 = S->ens, og = S->og, peak = 0.0f;
    float s0 = S->s[0], s1 = S->s[1], es = S->es, es2 = S->es2, ec = S->ec, nl = S->nlev, beta = S->beta;
    float dc = S->dc, op = S->op, amp = S->amp, n0 = S->n0;
    uint32_t i, k, nl2 = S->ens > 0.0f ? 2u : 1u, w = S->w, t = S->t, rng = S->rng;
    uint32_t wlen = (uint32_t)S->n0 + 64u, toff = (uint32_t)(0.010f * S->sr * S->ens);
    const uint32_t sh = S->rsh < ENGINE_RATES ? S->rsh : 0u;
    const float kdc = dsp_c1(0.003f, sh), knl = dsp_kpow(0.9975f, sh), shelf = STR_SHELF[sh];
    int16_t *b0 = S->buf[0], *b1 = S->buf[1];
    dsp_bp_t bd[3], nb;
    lag_t r0, r1;
    ease(S);
    body_load(S, bd, &nb);
    r0.ip = r1.ip = w - 0x8000u;      /* (no point held yet: the first read decodes all four) */
    r0.x0 = r0.x1 = r0.x2 = r0.x3 = r1.x0 = r1.x1 = r1.x2 = r1.x3 = 0.0f;
    fade = fm_clampf(((float)S->vt - S->vdel) * (1.0f / (0.5f * S->sr)), 0.0f, 1.0f);
    S->vt += n;
    c = pluck_c(S);
    gl = fm_minf(S->gper / lp_gain(c, FM_TWO_PI * S->f0 / S->sr), 0.99995f);
    S->gcur += 0.5f * (gl - S->gcur); /* about 10 ms to a new loop gain: the damping does not click */
    gl = S->gcur;
    /* the loop's read delay: the period (with the vibrato, a third as deep: a plucked note is barely bent) minus
     * the loop filter's phase delay, ramped across the call */
    for (k = 0; k < nl2; k++) {
        float cents = vibrato(S, k, n, fade) * 0.33f + PL_DET[k] * 7.0f * S->ens;
        float f = S->f0 * fm_exp2f(cents * (1.0f / 1200.0f)), w0 = FM_TWO_PI * f / S->sr;
        float tgt = fm_clampf(S->sr / f - lp_delay(c, w0), 3.5f, (float)(STR_LINE_FRAMES - 8u));
        d0[k] = S->rd[k] > 0.0f ? S->rd[k] : tgt;
        dd[k] = (tgt - d0[k]) * fn;
    }
    /* two loops: the pluck's first period (the shape written in) and the string ringing on its own (most of a
     * note: without the pluck's branches the loop keeps its state in registers, about 40 % less a sample) */
#define STR_PLUCK_STEP(E, E2, RD0, RD1)                                                                              \
    do {                                                                                                           \
        float x, o, z;                                                                                             \
        int16_t q;                                                                                                 \
        x = RD0;                                                                                                   \
        s0 += c * (x - s0) + 1e-18f;                                                                               \
        q = q16(gl * s0 + (E));                                                                                    \
        b0[w & STR_MASK] = q;                                                                                      \
        o = uq(q);                                                                                                 \
        d0[0] += dd[0];                                                                                            \
        if (nl2 > 1u) {                                                                                            \
            x = RD1;                                                                                               \
            s1 += c * (x - s1) + 1e-18f;                                                                           \
            z = gl * s1 + (E2);                                                                                    \
            q = q16(z);                                                                                            \
            b1[w & STR_MASK] = q;                                                                                  \
            o += g2 * uq(q);                                                                                       \
            d0[1] += dd[1];                                                                                        \
        }                                                                                                          \
        if (nl > 1e-6f) {             /* the finger leaving the string: a short band of noise */                  \
            z = dsp_bp(&nb, dsp_noise(&rng)) * nl;                                                                 \
            o += z;                                                                                                \
            nl *= knl;                                                                                             \
        }                                                                                                          \
        dc += kdc * (o - dc);         /* the loop keeps DC longer than the tone (its low-pass spares it) */       \
        o -= dc;                                                                                                   \
        /* the bridge feels the string's slope as well as its place: a rising shelf from about 1 kHz (the line   \
         * holds displacement, whose triangle-pluck spectrum falls 12 dB an octave: too dull alone) */             \
        z = o + shelf * (o - op);                                                                                  \
        op = o;                                                                                                    \
        o = body(bd, z) * og;                                                                                      \
        out[i] += o;                                                                                               \
        peak = fm_maxf(peak, fm_fabsf(o));                                                                         \
        w++;                                                                                                       \
    } while (0)
    for (i = 0; i < n && t < wlen + toff; i++) {   /* the pluck: one period of the triangle, rounded */
        float e = 0.0f;
        uint32_t tk;
        for (k = 0; k < nl2; k++) {
            float u, sh = 0.0f;
            if (t < (tk = k ? toff : 0u))
                continue;
            u = (float)(t - tk) / n0;
            if (u < 1.0f) {
                float xx = u < 0.5f ? 2.0f * u : 2.0f - 2.0f * u;
                float bb = k ? fm_minf(beta * 1.3f, 0.5f) : beta;   /* the other player plucks elsewhere */
                sh = xx < bb ? xx / bb : (1.0f - xx) / (1.0f - bb);
                sh = u < 0.5f ? sh : -sh;
            }
            if (!k) {
                es += ec * (sh * amp - es);
                e = es;
            } else {
                es2 += ec * (sh * amp * 0.8f - es2);
            }
        }
        t++;
        STR_PLUCK_STEP(e, t < wlen + toff ? es2 : 0.0f, lag_read(&r0, b0, w, d0[0]), lag_read(&r1, b1, w, d0[1]));
    }
    if (i < n) {
        /* ringing on: while the read's whole part holds over the call (it nearly always does: the delay moves by
         * the vibrato's hundredths of a sample), the Lagrange weights ramp straight from the first frame's to the
         * last's and the four points slide a place a frame (the weights' cubic over a few hundredths of a sample:
         * straight to a part in 10^5) */
        float dl0 = d0[0] + dd[0] * (float)(n - 1u - i), dl1 = d0[1] + dd[1] * (float)(n - 1u - i);
        int fast = (uint32_t)d0[0] == (uint32_t)dl0 && (nl2 < 2u || (uint32_t)d0[1] == (uint32_t)dl1);
        if (fast) {
            float h[2][4], hd[2][4], y[2][4], m = n - i > 1u ? 1.0f / (float)(n - 1u - i) : 0.0f;
            uint32_t ip[2];
            for (k = 0; k < nl2; k++) {
                float he[4], ds = d0[k], de = k ? dl1 : dl0;
                uint32_t j, di = (uint32_t)ds;
                const int16_t *bk = k ? b1 : b0;
                lag_w(1.0f - (ds - (float)di), h[k]);
                lag_w(1.0f - (de - (float)di), he);
                ip[k] = w - di - 1u;
                for (j = 0; j < 4u; j++)
                    hd[k][j] = (he[j] - h[k][j]) * m;
                y[k][1] = uq(bk[(ip[k] - 1u) & STR_MASK]);   /* (shifted down before the first read) */
                y[k][2] = uq(bk[ip[k] & STR_MASK]);
                y[k][3] = uq(bk[(ip[k] + 1u) & STR_MASK]);
            }
            for (; k < 2u; k++)       /* (a single string: the second's weights stand still) */
                for (ip[k] = 0; ip[k] < 4u; ip[k]++)
                    h[k][ip[k]] = hd[k][ip[k]] = y[k][ip[k]] = 0.0f;
#define STR_FAST_READ(K, B)                                                                                       \
    (y[K][0] = y[K][1], y[K][1] = y[K][2], y[K][2] = y[K][3], y[K][3] = uq(B[(ip[K] + 2u) & STR_MASK]), ip[K]++,   \
     h[K][0] * y[K][0] + h[K][1] * y[K][1] + h[K][2] * y[K][2] + h[K][3] * y[K][3])
            for (; i < n; i++) {
                STR_PLUCK_STEP(0.0f, 0.0f, STR_FAST_READ(0, b0), STR_FAST_READ(1, b1));
                h[0][0] += hd[0][0], h[0][1] += hd[0][1], h[0][2] += hd[0][2], h[0][3] += hd[0][3];
                h[1][0] += hd[1][0], h[1][1] += hd[1][1], h[1][2] += hd[1][2], h[1][3] += hd[1][3];
            }
#undef STR_FAST_READ
        } else {
            for (; i < n; i++)
                STR_PLUCK_STEP(0.0f, 0.0f, lag_read(&r0, b0, w, d0[0]), lag_read(&r1, b1, w, d0[1]));
        }
    }
#undef STR_PLUCK_STEP
    S->rd[0] = d0[0];
    S->rd[1] = nl2 > 1u ? d0[1] : 0.0f;
    S->s[0] = fm_flush(s0);
    S->s[1] = fm_flush(s1);
    S->es = fm_flush(es);
    S->es2 = fm_flush(es2);
    S->dc = fm_flush(dc);
    S->op = fm_flush(op);
    S->nlev = fm_flush(nl);
    body_store(S, bd, &nb);
    S->w = w & STR_MASK;
    S->t = t;
    S->rng = rng;
    S->quiet = peak < STR_SILENT && t >= wlen + toff ? S->quiet + n : 0u;
    return (float)S->quiet <= S->n0 + 1024.0f;
}

static int str_render(void *vv, float *out, uint32_t n)
{
    strings_voice_t *v = (strings_voice_t *)vv;
    strings_slot_t *S = slot_of(v);
    int alive;
    if (!S) {
        v->live = 0;
        return 0;
    }
    S->stamp = ++grv_str_clock;
    alive = S->mode == STR_BOWED ? bowed_render(S, out, n) : plucked_render(S, out, n);
    if (!alive) {
        S->busy = 0;
        v->live = 0;
    }
    return alive;
}

const engine_ops_t STRINGS_OPS = {"STRINGS", str_on, str_off, str_render};
