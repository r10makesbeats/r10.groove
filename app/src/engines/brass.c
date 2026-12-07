/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The BRASS engine (brass.h). Per sample: the breath's two one-poles, up to three band-limited saws, the breath
 * low-pass, the breath noise, the bell formant and the mute. Per call (at most a control tick): the live values ease
 * toward the hook's targets, the lip's attack and the scoop decay, the vibrato and the pitches, the low-pass's
 * coefficients from the breath (ramped across the call). */
#include "brass.h"
#include "osc.h"

#define BR_MAX_SLOTS 8u
#define BR_SILENT 1e-4f
#define BR_LEVEL 0.36f

static const char *const INSTRS[BR_NINSTR] = {"TRUMPT", "HORN", "TROMB", "TUBA", "SAX"};
static const char *const MUTES[BR_NMUTES] = {"OPEN", "STRAIT", "CUP", "HARMON"};

const param_def_t BRASS_PARAMS[BR_NPARAMS] = {
    {"INSTR", 0, BR_NINSTR - 1, BR_TRUMPET, PF_ENUM, PC_LIN, 0, 0, INSTRS, 0.0f, 0.0f},
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
    {"BRIGHT", 0, 100, 30, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},     /* how open the tone is */
    {"DYN", 0, 100, 60, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* how much a harder note brightens */
    {"ATTACK", 0, 100, 35, PF_PCT, PC_LIN, 73, 0, 0, 0.0f, 1.0f},     /* soft tongue .. a crisp lip attack */
    {"BREATH", 0, 100, 25, PF_PCT, PC_LIN, 2, 0, 0, 0.0f, 1.0f},      /* breath noise */
    {"SCOOP", 0, 100, 15, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},       /* the pitch settles up into the note */
    {"VIB", 0, 100, 20, PF_PCT, PC_LIN, 1, 0, 0, 0.0f, 1.0f},         /* vibrato depth: 0..+-100 cents */
    {"V RATE", 0, 100, 50, PF_HZ, PC_LIN, 0, 0, 0, 1.0f, 10.0f},      /* (5.5 Hz at the default, as before) */
    {"V DLY", 0, 127, 70, PF_MS, PC_SQR, 0, 0, 0, 0.0f, 1500.0f},
    {"MUTE", 0, BR_NMUTES - 1, BR_OPEN, PF_ENUM, PC_LIN, 0, 0, MUTES, 0.0f, 0.0f},
    {"ENSEM", 0, 100, 55, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},       /* solo .. a section of three */
};

/* an instrument: harmonics the low-pass keeps at the softest and the most open, its top cutoff, the breath's attack
 * and release (ms: the release's T60), the bell formant, the breath noise's band, how far it scoops, its level, and
 * where its mutes sit (a bigger bell's mute is bigger and lower) */
typedef struct {
    float hmin, hmax, fcmax, att, rel, fhz, fq, fg, nhz, scoop, lvl, msc;
} brass_instr_t;

static const brass_instr_t INSTR[BR_NINSTR] = {
    {2.5f, 28.0f, 9000.0f, 22.0f, 90.0f, 1300.0f, 1.3f, 0.55f, 2800.0f, 1.0f, 0.70f, 1.0f},   /* trumpet */
    {1.7f, 11.0f, 3200.0f, 45.0f, 140.0f, 420.0f, 1.0f, 0.6f, 1400.0f, 0.7f, 0.81f, 0.65f},   /* horn */
    {2.0f, 20.0f, 6000.0f, 32.0f, 110.0f, 620.0f, 1.1f, 0.5f, 2000.0f, 0.9f, 0.56f, 0.75f},   /* trombone */
    {1.7f, 12.0f, 2400.0f, 55.0f, 170.0f, 260.0f, 1.0f, 0.5f, 900.0f, 0.6f, 0.56f, 0.4f},   /* low brass */
    {2.6f, 24.0f, 7000.0f, 28.0f, 90.0f, 1600.0f, 2.2f, 0.75f, 3500.0f, 1.0f, 0.75f, 1.0f},   /* sax-like reed */
};

/* a mute: its one-pole (Hz; > 0 a high-pass, < 0 a low-pass), its band (Hz, Q), the dry and band levels, make-up */
typedef struct { float pole, bhz, bq, dry, wet, lvl; } brass_mute_t;

static const brass_mute_t MUTE[BR_NMUTES] = {
    {0.0f, 1000.0f, 1.0f, 1.0f, 0.0f, 1.0f},        /* open */
    {500.0f, 1900.0f, 1.6f, 0.45f, 1.2f, 1.1f},     /* straight: thin, nasal, bright */
    {-1100.0f, 850.0f, 1.1f, 0.55f, 1.0f, 1.25f},    /* cup: soft, dark, round */
    {900.0f, 1500.0f, 4.5f, 0.25f, 1.6f, 1.6f},     /* harmon: hollow, focused, buzzy */
};

/* the section's players: detune (of +-6 cents), entry delay (ms at full ENSEM), vibrato rate and depth */
static const float PL_DET[3] = {0.0f, 1.0f, -0.85f};
static const float PL_LATE[3] = {0.0f, 9.0f, 16.0f};
static const float PL_VRATE[3] = {1.0f, 1.06f, 0.95f};
static const float PL_VDEPTH[3] = {1.0f, 0.75f, 1.2f};

typedef struct {
    uint32_t gen;
    uint8_t slot, live, rsv[2];
} brass_voice_t;

typedef char grv_brass_voice_fits[sizeof(brass_voice_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

static brass_slot_t *grv_br_slot;
static uint32_t grv_br_n, grv_br_clock, grv_br_gen;

void brass_attach(void *mem, uint32_t bytes)
{
    uint32_t i;
    grv_br_slot = (brass_slot_t *)mem;
    grv_br_n = mem ? bytes / BRASS_SLOT_BYTES : 0u;
    if (grv_br_n > BR_MAX_SLOTS)
        grv_br_n = BR_MAX_SLOTS;
    grv_br_clock = grv_br_gen = 0;        /* a fresh machine: the same notes sound the same */
    for (i = 0; i < grv_br_n; i++) {
        grv_br_slot[i].gen = 0;
        grv_br_slot[i].busy = 0;
        grv_br_slot[i].stamp = 0;
    }
}

uint32_t brass_slots(void) { return grv_br_n; }

void brass_register(void) { params_register(PG_ENGINE, ENG_BRASS, BRASS_PARAMS, BR_NPARAMS); }

static float bp(const engine_note_t *n, uint32_t i)
{
    return params_phys(&BRASS_PARAMS[i], n->get(n->ctx, PID_ENGINE + i));
}

static float bpf(const engine_note_t *n, uint32_t i)
{
    return n->getf ? params_physf(&BRASS_PARAMS[i], n->getf(n->ctx, PID_ENGINE + i)) : bp(n, i);
}

static uint32_t benum(const engine_note_t *n, uint32_t i)
{
    return (uint32_t)params_clamp(&BRASS_PARAMS[i], n->get(n->ctx, PID_ENGINE + i));
}

GRV_INLINE brass_slot_t *slot_of(const brass_voice_t *v)
{
    if (!v->live || v->slot >= grv_br_n || grv_br_slot[v->slot].gen != v->gen)
        return 0;
    return &grv_br_slot[v->slot];
}

static uint32_t slot_pick(void)
{
    uint32_t i, best = 0;
    for (i = 0; i < grv_br_n; i++)
        if (!grv_br_slot[i].busy)
            return i;
    for (i = 1; i < grv_br_n; i++)
        if (grv_br_slot[i].stamp < grv_br_slot[best].stamp)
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

static void targets(brass_slot_t *S, const engine_note_t *n)
{
    S->tbr = bpf(n, BR_BRIGHT);
    S->tdyn = kw(bpf(n, BR_DYN), 0.60f, 2.0f);      /* (a hard note opens far more at the top) */
    S->tbn = kw(bpf(n, BR_BREATH), 0.25f, 12.0f);   /* (a breathy, airy tone at the top) */
    S->tvib = kw(bpf(n, BR_VIB), 0.20f, 4.0f);      /* 5 cents at the default, 100 at the top */
    S->tvr = bpf(n, BR_VRATE);
    S->tens = kw(bpf(n, BR_ENSEM), 0.55f, 2.5f);    /* (to +-15 cents and 40 ms late at the top) */
}

static void svf_coef(float fc, float sr, float *a1, float *a2, float *a3)
{
    float g = fm_tanf(FM_PI * fm_clampf(fc, 40.0f, 0.42f * sr) / sr);
    *a1 = 1.0f / (1.0f + g * (g + 1.1f));   /* Q 0.9: a touch of the bell's edge at the cutoff */
    *a2 = g * *a1;
    *a3 = g * *a2;
}

/* the breath low-pass's cutoff: the knob, how hard the note was played (DYN), and the breath now, with the lip's
 * overshoot on top. Dark when the breath is low, opening as it comes up: the heart of a brass tone */
static float breath_cutoff(const brass_slot_t *S)
{
    const brass_instr_t *I = &INSTR[S->instr];
    float hx = (0.12f + 0.6f * S->br + 0.7f * S->dyn * (S->vel - 0.55f)) * (0.25f + 0.75f * S->e2) + 0.35f * S->blat;
    hx = fm_clampf(hx, 0.0f, 1.2f);
    return fm_minf(S->f0 * I->hmin * fm_powf(I->hmax / I->hmin, hx), I->fcmax);
}

/* the note's pitch: note + OCT octaves folded into 25 Hz .. 4.2 kHz, the track's tuning on top (engine.h) */
static float brass_hz(const engine_note_t *n)
{
    float hz = 440.0f * fm_exp2f(((float)n->note - 69.0f + 12.0f * bp(n, BR_OCT)) * (1.0f / 12.0f));
    while (hz < 25.0f)
        hz *= 2.0f;
    while (hz > 4200.0f)
        hz *= 0.5f;
    if (n->pitch != 0.0f)
        hz = fm_clampf(hz * fm_exp2f(n->pitch * (1.0f / 12.0f)), 20.0f, 6000.0f);
    return hz;
}

static void br_on(void *vv, const engine_note_t *n)
{
    brass_voice_t *v = (brass_voice_t *)vv;
    brass_slot_t *S = slot_of(v);
    const brass_instr_t *I;
    const brass_mute_t *M;
    float hz, vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f), att, g;
    uint32_t k;
    v->live = 0;
    if (!grv_br_n)
        return;
    v->slot = (uint8_t)(S ? v->slot : slot_pick());
    S = &grv_br_slot[v->slot];
    if (++grv_br_gen == 0)
        grv_br_gen = 1;
    v->gen = S->gen = grv_br_gen;
    v->live = 1;
    S->stamp = ++grv_br_clock;
    S->busy = 1;
    S->gate = 1;
    S->instr = (uint8_t)benum(n, BR_INSTR);
    S->mute = (uint8_t)benum(n, BR_MUTE);
    I = &INSTR[S->instr];
    M = &MUTE[S->mute];
    hz = brass_hz(n);
    S->sr = n->sr;
    S->f0 = hz;
    S->vel = vel;
    targets(S, n);
    S->br = S->tbr;
    S->dyn = S->tdyn;
    S->bn = S->tbn;
    S->vib = S->tvib;
    S->vr = S->tvr;
    S->ens = S->tens;
    S->vdel = bp(n, BR_VDELAY) * 0.001f * S->sr;
    S->vt = 0;
    S->quiet = 0;
    S->rng = 0x7F4A7C15u ^ (grv_br_gen * 2654435761u);
    att = bp(n, BR_ATTACK);
    /* the breath: a crisper attack is quicker, and a harder note too; under the default it slows on to a soft swell
     * (a quarter second at 0), over it the lip's attack goes on to a brassy blat (0.2.23) */
    g = att < 0.2f ? 1.7f - 1.2f * att + 150.0f * (0.2f - att) * (0.2f - att) : 1.7f - 1.2f * fm_minf(att, 1.0f);
    S->kon = 1.0f - dsp_tau(0.5f * I->att * g * (1.25f - 0.5f * vel), S->sr);
    att = kw(att, 0.35f, 2.0f);
    S->koff = 1.0f - dsp_tau(ENGINE_REL_MS(n, I->rel) * (1.0f / 6.0f), S->sr);   /* rel: about the release's T60;
                                                                                    * never ahead of the amp REL */
    S->e1 = S->e2 = 0.0f;
    S->blat = att * (0.4f + 0.6f * vel) * 0.6f;
    S->kblat = fm_expf(-(float)GROOVE_CTL / (0.030f * S->sr));   /* (per GROOVE_CTL of the voice's frames) */
    g = kw(bp(n, BR_SCOOP), 0.15f, 5.0f);   /* (to a rip of 3.5 semitones up into the note at the top) */
    S->scoop = -(6.0f + 70.0f * g * I->scoop);   /* a hint of the lip settling, always */
    S->kscoop = fm_expf(-(float)GROOVE_CTL / ((0.018f + 0.045f * fm_minf(g, 1.4f)) * S->sr));   /* (in tune by 0.4 s) */
    for (k = 0; k < 3u; k++) {
        S->ph[k] = k ? dsp_rand01(&S->rng) : 0.0f;
        S->vph[k] = dsp_rand01(&S->rng);
        S->inc[k] = hz * fm_exp2f(S->scoop * (1.0f / 1200.0f)) * n->dt;
        S->gp[k] = 0.0f;
    }
    S->gp[0] = 1.0f;
    S->ic1 = S->ic2 = 0.0f;
    svf_coef(breath_cutoff(S), S->sr, &S->a1, &S->a2, &S->a3);
    dsp_bp_set(&S->form, I->fhz, I->fq, S->sr);
    dsp_bp_set(&S->mbp, M->bhz * I->msc, M->bq, S->sr);
    dsp_bp_set(&S->nbp, I->nhz, 0.9f, S->sr);
    S->form.s1 = S->form.s2 = S->mbp.s1 = S->mbp.s2 = S->nbp.s1 = S->nbp.s2 = 0.0f;
    S->hp = 0.0f;
    S->hpc = dsp_lp1(fm_fabsf(M->pole) * I->msc + 1.0f, S->sr);
    g = n->accent ? 1.0f : 0.85f;     /* the chain scales the level by velocity; the accent is the engine's */
    S->og = BR_LEVEL * g * I->lvl * MUTE[S->mute].lvl;
}

void brass_control(void *vv, const engine_note_t *n)
{
    brass_slot_t *S = slot_of((const brass_voice_t *)vv);
    if (S) {
        targets(S, n);
        S->f0 = brass_hz(n);          /* (the track's tuning: each call's increments ramp there) */
    }
}

static void br_off(void *vv)
{
    brass_slot_t *S = slot_of((const brass_voice_t *)vv);
    if (S)
        S->gate = 0;
}

/* the frames after the players (br_render): the breath and its low-pass, the noise, the bell, the mute (muted, its
 * one-pole a high-pass when hpos) */
typedef struct {
    float e1, e2, k, tgt, a1, a2, a3, da1, da2, da3, ic1, ic2, nA, nB, lift, fg, hp, hpc, dry, wet, og, peak;
    uint32_t rng;
} br_tail_t;
static inline __attribute__((always_inline)) void br_tail(br_tail_t *w, const float *xs, float *out, uint32_t n,
                                                          dsp_bp_t *fp, dsp_bp_t *mp, dsp_bp_t *np_, int hpos,
                                                          const int muted)
{
    float e1 = w->e1, e2 = w->e2, k = w->k, tgt = w->tgt, a1 = w->a1, a2 = w->a2, a3 = w->a3, da1 = w->da1;
    float da2 = w->da2, da3 = w->da3, ic1 = w->ic1, ic2 = w->ic2, nA = w->nA, nB = w->nB, lift = w->lift, fg = w->fg;
    float hp = w->hp, hpc = w->hpc, dry = w->dry, wet = w->wet, og = w->og, peak = w->peak;
    uint32_t i, rng = w->rng;
    dsp_bp_t form = *fp, mbp = *mp, nbp = *np_;   /* (local copies: kept in registers, out cannot alias them) */
    for (i = 0; i < n; i++) {
        float x = xs[i], v1, v2, v3, y, z;
        e1 += k * (tgt - e1);
        e2 += k * (e1 - e2);
        a1 += da1;
        a2 += da2;
        a3 += da3;
        v3 = x - ic2;
        v1 = a1 * ic1 + a2 * v3;
        v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        z = dsp_bp(&nbp, dsp_noise(&rng)) * (nA * e2 + nB * fm_maxf(e1 - e2, 0.0f));
        y = v2 * e2 * lift + z;
        y += fg * dsp_bp(&form, y);   /* the bell */
        if (muted) {
            float d;
            hp += hpc * (y - hp);
            d = hpos ? y - hp : hp;
            y = dry * d + wet * dsp_bp(&mbp, y);
        }
        y *= og;
        out[i] += y;
        peak = fm_maxf(peak, fm_fabsf(y));
    }
    *fp = form, *mp = mbp, *np_ = nbp;
    w->e1 = e1, w->e2 = e2, w->a1 = a1, w->a2 = a2, w->a3 = a3, w->ic1 = ic1, w->ic2 = ic2, w->hp = hp, w->peak = peak;
    w->rng = rng;
}

static int br_render(void *vv, float *out, uint32_t n)
{
    brass_voice_t *v = (brass_voice_t *)vv;
    brass_slot_t *S = slot_of(v);
    const brass_instr_t *I;
    const brass_mute_t *M;
    float fn, fade, dinc[3], inv[3], dg[3], gp[3], a1, a2, a3, da1, da2, da3, b1, e1, e2, k, tgt, ic1, ic2, og;
    float nA, nB, peak = 0.0f, hp, hpc, fg, dry, wet, lift, ph[3], inc[3];
    float xs[GROOVE_CTL];             /* (n <= GROOVE_CTL: the pool's chunk) */
    uint32_t i, p, np, rng, mute;
    dsp_bp_t form, mbp, nbp;          /* local copies: kept in registers (out cannot alias them) */
    if (!S) {
        v->live = 0;
        return 0;
    }
    S->stamp = ++grv_br_clock;
    I = &INSTR[S->instr];
    M = &MUTE[S->mute];
    fn = 1.0f / (float)n;
    S->br += 0.3f * (S->tbr - S->br);
    S->dyn += 0.3f * (S->tdyn - S->dyn);
    S->bn += 0.3f * (S->tbn - S->bn);
    S->vib += 0.3f * (S->tvib - S->vib);
    S->vr += 0.3f * (S->tvr - S->vr);
    S->ens += 0.3f * (S->tens - S->ens);
    /* (0.4.4: once settled at 0 they stay there: 0 x the power, flushed, is 0; the two powers skipped) */
    S->blat = S->blat != 0.0f ? fm_flush(S->blat * fm_powf(S->kblat, (float)n * (1.0f / (float)GROOVE_CTL))) : 0.0f;
    S->scoop = S->scoop != 0.0f ? fm_flush(S->scoop * fm_powf(S->kscoop, (float)n * (1.0f / (float)GROOVE_CTL))) : 0.0f;
    fade = fm_clampf(((float)S->vt - S->vdel) * (1.0f / (0.4f * S->sr)), 0.0f, 1.0f);
    b1 = fm_clampf(S->ens * 4.0f, 0.0f, 1.0f);
    np = b1 > 0.0f || S->gp[1] > 0.0f || S->gp[2] > 0.0f ? 3u : 1u;
    for (p = 0; p < np; p++) {
        float vph, cents, t, gt;
        S->vph[p] += S->vr * PL_VRATE[p] * (float)n * (1.0f / S->sr);
        S->vph[p] -= fm_floorf(S->vph[p]);
        vph = osc_sin(S->vph[p]);
        cents = 25.0f * S->vib * PL_VDEPTH[p] * fade * vph + PL_DET[p] * 6.0f * S->ens + S->scoop;
        t = fm_minf(S->f0 * fm_exp2f(cents * (1.0f / 1200.0f)) * (1.0f / S->sr), 0.45f);
        ph[p] = S->ph[p];
        inc[p] = S->inc[p];
        dinc[p] = (t - inc[p]) * fn;
        inv[p] = 1.0f / (inc[p] + 0.5f * (t - inc[p]));
        /* a player is in once its entry has passed (the section does not tongue as one) */
        gt = p == 0u ? 1.0f : (float)S->vt >= PL_LATE[p] * S->ens * 0.001f * S->sr ? b1 : 0.0f;
        gp[p] = S->gp[p];
        dg[p] = (gt - gp[p]) * fn;
    }
    S->vt += n;
    og = S->og * (1.0f / (1.0f + 0.9f * b1));
    svf_coef(breath_cutoff(S), S->sr, &a1, &a2, &a3);
    da1 = (a1 - S->a1) * fn;
    da2 = (a2 - S->a2) * fn;
    da3 = (a3 - S->a3) * fn;
    a1 = S->a1;
    a2 = S->a2;
    a3 = S->a3;
    e1 = S->e1;
    e2 = S->e2;
    k = S->gate ? S->kon : S->koff;
    tgt = S->gate ? 1.0f : 0.0f;
    ic1 = S->ic1;
    ic2 = S->ic2;
    rng = S->rng;
    hp = S->hp;
    hpc = S->hpc;
    fg = I->fg;
    dry = M->dry;
    wet = M->wet;
    mute = S->mute;
    form = S->form;
    mbp = S->mbp;
    nbp = S->nbp;
    /* breath noise: a little under the tone, more as the air starts (e1 ahead of e2) and with the lip's attack */
    nA = S->bn * (0.015f + 0.08f * S->blat);
    nB = fm_minf(S->bn, 1.5f) * 0.30f;   /* (a widened BREATH is more air under the tone, never a bigger chuff) */
    lift = 1.0f + 0.2f * S->blat;     /* the lip's attack is a touch louder too */
    /* (0.4.4) the players as passes, as CHOIR's: each over the call into xs (their sum in the same order), then the
     * breath's filter, the noise, the bell and the mute a frame at a time (open or muted: a loop each) */
    for (i = 0; i < n; i++)
        xs[i] = 0.0f;
    for (p = 0; p < np; p++) {
        float q = ph[p], c = inc[p], dc = dinc[p], iv = inv[p], g = gp[p], d = dg[p];
        for (i = 0; i < n; i++) {
            g += d;
            xs[i] += g * (2.0f * q - 1.0f - osc_blep(q, c, iv));
            q = osc_wrap(q + c);
            c += dc;
        }
        ph[p] = q, inc[p] = c, gp[p] = g;
    }
    {
        br_tail_t w;
        w.e1 = e1, w.e2 = e2, w.k = k, w.tgt = tgt, w.a1 = a1, w.a2 = a2, w.a3 = a3, w.da1 = da1, w.da2 = da2;
        w.da3 = da3, w.ic1 = ic1, w.ic2 = ic2, w.nA = nA, w.nB = nB, w.lift = lift, w.fg = fg, w.hp = hp;
        w.hpc = hpc, w.dry = dry, w.wet = wet, w.og = og, w.peak = peak, w.rng = rng;
        if (mute != BR_OPEN)
            br_tail(&w, xs, out, n, &form, &mbp, &nbp, M->pole > 0.0f, 1);
        else
            br_tail(&w, xs, out, n, &form, &mbp, &nbp, 0, 0);
        e1 = w.e1, e2 = w.e2, a1 = w.a1, a2 = w.a2, a3 = w.a3, ic1 = w.ic1, ic2 = w.ic2, hp = w.hp, peak = w.peak;
        rng = w.rng;
    }
    for (p = 0; p < np; p++) {
        S->gp[p] = gp[p];
        S->ph[p] = ph[p];
        S->inc[p] = inc[p];
    }
    S->a1 = a1;
    S->a2 = a2;
    S->a3 = a3;
    S->e1 = fm_flush(e1);
    S->e2 = fm_flush(e2);
    S->ic1 = fm_flush(ic1);
    S->ic2 = fm_flush(ic2);
    S->hp = fm_flush(hp);
    dsp_bp_flush(&form);
    dsp_bp_flush(&mbp);
    dsp_bp_flush(&nbp);
    S->form = form;
    S->mbp = mbp;
    S->nbp = nbp;
    S->rng = rng;
    S->quiet = !S->gate && e2 < 1e-4f && peak < BR_SILENT ? S->quiet + n : 0u;
    if (S->quiet > 1024u) {
        S->busy = 0;
        v->live = 0;
        return 0;
    }
    return 1;
}

const engine_ops_t BRASS_OPS = {"BRASS", br_on, br_off, br_render};
