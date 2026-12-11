/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's parameter tables, one per drum model (kit.h). Wide ranges: every knob is audible end to end; the render
 * blocks only instability and runaway level. Defaults are a hip-hop kit: a deep round kick with a little knock, a
 * cracking snare with body, a wide clap, crisp hats. Exponential knobs have 128 steps (0..127); a default's raw value
 * is 127 * ln(def / lo) / ln(hi / lo). */
#include "kit_voice.h"

typedef char grv_kit_keys[DRUM_COUNT <= PARAM_KEYS ? 1 : -1];   /* (the registry keys tables by model) */

/* KICK: TUNE the tail's pitch, DECAY its T60, PITCH and PTIME the sweep (start interval, time constant), CLICK and
 * TONE the beater click (level, low-pass 500 Hz..14 kHz), PUNCH a hold at full level (0..150 ms) before the decay,
 * KNOCK a second harmonic that rides the sweep (the mid knock) */
static const param_def_t KICK[] = {
    HZ("TUNE", 47, 28.0f, 120.0f), MS("DECAY", 71, 40.0f, 4000.0f), ST("PITCH", 0, 48, 22),
    MS("PTIME", 58, 2.0f, 300.0f), PCT("CLICK", 40), PCT("TONE", 45), PCT("PUNCH", 10), PCT("KNOCK", 20),
};
/* SNARE: TUNE the shell, DECAY the wires' T60, BODY shell against wires, SNAP the wires' high-pass (300 Hz..5 kHz),
 * TONE their low-pass (1.5..14 kHz), BDECAY the shell's T60, PITCH its drop, CRACK the attack's boost */
static const param_def_t SNARE[] = {
    HZ("TUNE", 64, 110.0f, 420.0f), MS("DECAY", 62, 50.0f, 1500.0f), PCT("BODY", 45), PCT("SNAP", 35),
    PCT("TONE", 40), MS("BDECAY", 60, 30.0f, 900.0f), STW("PITCH", 0, 24, 4), PCT("CRACK", 40),
};
/* CLAP: TUNE the band, DECAY the tail's T60, SPREAD the burst spacing, COUNT the bursts, RES the band's Q, TAIL the
 * tail's level, SNAP the unfiltered top, BURST each burst's length */
static const param_def_t CLAP[] = {
    HZ("TUNE", 54, 500.0f, 3500.0f), MS("DECAY", 73, 40.0f, 2000.0f), MS("SPREAD", 61, 3.0f, 30.0f),
    INT("COUNT", 1, 6, 4), QX("RES", 61, 0.6f, 6.0f), PCT("TAIL", 60), PCT("SNAP", 25), MSW("BURST", 64, 1.0f, 12.0f),
};
/* HATS: TUNE the metal (semitones), DECAY, METAL metal against noise, COLOR the band, RES its Q, TICK the stick's
 * attack, SPREAD the metal's inharmonicity, VARY a per-hit humanise (level, tune, decay) */
static const param_def_t CHAT[] = {
    STW("TUNE", -12, 12, 0), MS("DECAY", 80, 15.0f, 700.0f), PCT("METAL", 55), HZ("COLOR", 87, 3000.0f, 15000.0f),
    QX("RES", 43, 0.5f, 5.0f), PCT("TICK", 35), PCT("SPREAD", 20), PCT("VARY", 15),
};
static const param_def_t OHAT[] = {
    STW("TUNE", -12, 12, 0), MS("DECAY", 65, 100.0f, 5000.0f), PCT("METAL", 55), HZ("COLOR", 72, 3000.0f, 15000.0f),
    QX("RES", 43, 0.5f, 5.0f), PCT("TICK", 20), PCT("SPREAD", 20), PCT("VARY", 15),
};
/* NOISE family: TUNE the band, DECAY, RES its Q, ATTACK a swell, GRAIN how much the noise comes in beads / ticks,
 * RATE 0 random beads, else a tick train 6..160 Hz (the guiro's scrape), TONE the unfiltered air, VARY a humanise */
#define NOISE_TAB(t, tl, th, d, dl, dh, q, ql, qh, a, al, ah, g, rt, tn, vy)                                    \
    {HZ("TUNE", t, tl, th), MS("DECAY", d, dl, dh), QX("RES", q, ql, qh), MSW("ATTACK", a, al, ah), PCT("GRAIN", g), \
     PCT("RATE", rt), PCT("TONE", tn), PCT("VARY", vy)}
static const param_def_t SHAKER[] = NOISE_TAB(77, 2000.0f, 14000.0f, 65, 30.0f, 900.0f, 38, 0.5f, 5.0f, 80, 0.5f,
                                              80.0f, 35, 0, 30, 25);
static const param_def_t TAMB[] = NOISE_TAB(82, 3000.0f, 15000.0f, 67, 60.0f, 2000.0f, 72, 0.5f, 8.0f, 42, 0.3f,
                                            40.0f, 65, 0, 35, 20);
static const param_def_t GUIRO[] = NOISE_TAB(72, 1000.0f, 9000.0f, 75, 80.0f, 1500.0f, 59, 0.5f, 6.0f, 94, 2.0f,
                                             200.0f, 90, 55, 20, 15);
static const param_def_t CABASA[] = NOISE_TAB(91, 3000.0f, 15000.0f, 58, 30.0f, 900.0f, 32, 0.5f, 5.0f, 55, 0.5f,
                                              60.0f, 45, 0, 45, 20);
static const param_def_t SNAP[] = NOISE_TAB(67, 800.0f, 5000.0f, 64, 20.0f, 600.0f, 59, 0.5f, 6.0f, 30, 0.2f, 20.0f,
                                            10, 0, 25, 15);
/* MODAL family: TUNE the first mode, DECAY its T60, PITCH the drop at the hit, CLICK the stick, TONE the upper
 * modes' level, DAMP how much sooner they die, SHAPE the mode ratios (between two sets per model), VARY */
#define MODAL_TAB(t, tl, th, d, dl, dh, p, c, tn, dm, sh)                                                         \
    {HZ("TUNE", t, tl, th), MS("DECAY", d, dl, dh), ST("PITCH", 0, 24, p), PCT("CLICK", c), PCT("TONE", tn),     \
     PCT("DAMP", dm), PCT("SHAPE", sh), PCT("VARY", 10)}
static const param_def_t LTOM[] = MODAL_TAB(45, 50.0f, 250.0f, 71, 80.0f, 3000.0f, 7, 25, 35, 45, 20);
static const param_def_t MTOM[] = MODAL_TAB(46, 70.0f, 350.0f, 66, 80.0f, 2500.0f, 7, 25, 35, 45, 20);
static const param_def_t HTOM[] = MODAL_TAB(52, 90.0f, 450.0f, 67, 60.0f, 2000.0f, 6, 25, 35, 45, 20);
static const param_def_t CONGA[] = MODAL_TAB(72, 150.0f, 600.0f, 62, 50.0f, 1500.0f, 3, 40, 30, 50, 30);
static const param_def_t BONGO[] = MODAL_TAB(65, 250.0f, 900.0f, 59, 40.0f, 1000.0f, 3, 45, 30, 50, 30);
static const param_def_t COWBELL[] = MODAL_TAB(55, 300.0f, 1200.0f, 64, 50.0f, 2000.0f, 0, 20, 60, 30, 30);
static const param_def_t CLAVE[] = MODAL_TAB(73, 1200.0f, 4000.0f, 65, 15.0f, 500.0f, 0, 25, 20, 40, 20);
static const param_def_t RIM[] = MODAL_TAB(67, 300.0f, 2000.0f, 62, 10.0f, 400.0f, 0, 60, 55, 30, 30);
static const param_def_t TIMBALE[] = MODAL_TAB(61, 200.0f, 900.0f, 77, 80.0f, 2500.0f, 2, 35, 45, 20, 30);
static const param_def_t WOODBL[] = MODAL_TAB(60, 400.0f, 2500.0f, 63, 15.0f, 500.0f, 1, 40, 25, 40, 20);
static const param_def_t TRIANGLE[] = MODAL_TAB(58, 600.0f, 3500.0f, 82, 200.0f, 6000.0f, 0, 15, 65, 25, 20);

const param_def_t *const KIT_TABLES[DRUM_COUNT] = {
    KICK, SNARE, CLAP, CHAT, OHAT, SHAKER, LTOM, MTOM, HTOM, CONGA, BONGO, COWBELL, CLAVE, RIM, TAMB, TIMBALE, GUIRO,
    CABASA, TRIANGLE, WOODBL, SNAP,
    KAN_TABLES[0], KAN_TABLES[1], KAN_TABLES[2], KAN_TABLES[3], KAN_TABLES[4], KAN_TABLES[5], KAN_TABLES[6],
    KAN_TABLES[7], KAN_TABLES[8], KAN_TABLES[9], KAN_TABLES[10], KAN_TABLES[11], KAN_TABLES[12],
    KFM_TABLES[0], KFM_TABLES[1], KFM_TABLES[2], KFM_TABLES[3], KFM_TABLES[4], KFM_TABLES[5],
    KMD_TABLES[0], KMD_TABLES[1], KMD_TABLES[2], KMD_TABLES[3], KMD_TABLES[4], KMD_TABLES[5],
    KFX_LASER, KFX_SIREN, KFX_AIRHORN, KFX_RISER, KFX_ARCADE, KFX_ALARM, KFX_IMPACT,
    KCI_TABLES[0], KCI_TABLES[1], KCI_TABLES[2], KCI_TABLES[3], KCI_TABLES[4], KCI_TABLES[5], KCI_TABLES[6],
    KCI_TABLES[7], KCI_TABLES[8], KCI_TABLES[9], KCI_TABLES[10], KCI_TABLES[11], KCI_TABLES[12], KCI_TABLES[13],
    KCI_TABLES[14], KCI_TABLES[15], KCI_TABLES[16], KCI_TABLES[17],
};
typedef char grv_kit_tables[DRUM_COUNT - DRUM_CIRC0 == 18 && DRUM_FX_END - DRUM_FX0 == 7 && DRUM_FX0 - DRUM_MODAL0 == 6 && DRUM_MODAL0 - DRUM_FM0 == 6 && DRUM_FM0 - DRUM_ANALOG0 == 13
                            ? 1 : -1];

float kit_tune(const param_def_t *d, float x, float st)
{
    if (d->fmt == PF_ST)
        return fm_clampf(x + st, d->lo - 24.0f, d->hi);
    if (d->fmt == PF_HZ)
        return fm_clampf(x * fm_exp2f(st * (1.0f / 12.0f)), d->lo * 0.25f, d->hi);
    return x;
}

float kit_kp(const engine_note_t *n, uint32_t m, uint32_t i)
{
    float x = params_phys(&KIT_TABLES[m][i], kit_raw(n, i));
    return i == 0u && n->pitch != 0.0f ? kit_tune(&KIT_TABLES[m][0], x, n->pitch) : x;   /* the track's tuning */
}

/* A widened knob (0.2.23): the registered range's fraction re-curved past both ends, u - lo t^2 under the default
 * and u + hi t^2 over it (t: the way from the default to that end, 0..1), then mapped by the table's curve without
 * its clamp. So the default is exactly what it was (the same value: a factory sound at its defaults renders as
 * before), the steps beside it barely move, and the ends reach lo / hi of the range further out. */
float kit_kw(const engine_note_t *n, uint32_t m, uint32_t i, float lo, float hi)
{
    const param_def_t *d = &KIT_TABLES[m][i];
    int32_t raw = kit_raw(n, i);
    float span = (float)(d->max - d->min), u, ud, t;
    if (raw == d->def || span <= 0.0f)
        return kit_kp(n, m, i);
    u = fm_clampf((float)(raw - d->min) / span, 0.0f, 1.0f);
    ud = (float)(d->def - d->min) / span;
    if (u > ud) {
        t = (u - ud) / (1.0f - ud);
        u += hi * t * t;
    } else {
        t = (ud - u) / ud;
        u -= lo * t * t;
    }
    u = d->curve == PC_EXP ? d->lo * fm_powf(d->hi / d->lo, u) : d->lo + (d->hi - d->lo) * u;
    if (i == 0u && n->pitch != 0.0f)  /* the track's tuning on a widened TUNE: not clamped back into the range */
        u = d->fmt == PF_ST ? u + n->pitch : fm_clampf(u * fm_exp2f(n->pitch * (1.0f / 12.0f)), 5.0f, 0.45f * n->sr);
    return u;
}

float kit_t60(float ms, float sr) { return dsp_t60(ms, sr); }
float kit_tau(float ms, float sr) { return dsp_tau(ms, sr); }
float kit_lp1(float hz, float sr) { return dsp_lp1(hz, sr); }
void kit_bp_set(dsp_bp_t *f, float hz, float q, float sr) { dsp_bp_set(f, hz, q, sr); }
float kit_bp_gain(float hz, float q, float sr) { return dsp_bp_noise_gain(hz, q, sr); }

uint32_t kit_params(uint32_t model)
{
    /* (the third kit's kick has six knobs, its snare, tom and conga seven: they have no more to turn) */
    if (model == DRUM_BLOOM || model == DRUM_SNICK || model == DRUM_FIZZ)   /* (0.5.9: the first kit's hats, six) */
        return KIT_PARAMS - 2u;
    if (model == DRUM_SHOT || model == DRUM_PLUNK || model == DRUM_PALM)
        return KIT_PARAMS - 1u;
    return model >= DRUM_COUNT ? 0u : model < DRUM_FX0 || model >= DRUM_FX_END ? KIT_PARAMS : KFX_N[model - DRUM_FX0];
}

void kit_register(void)
{
    uint32_t m;
    for (m = 0; m < DRUM_COUNT; m++)
        params_register(PG_DRUM, m, KIT_TABLES[m], kit_params(m));
}
