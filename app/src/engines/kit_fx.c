/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's FX family (kit.h, engine.h DRUM_LASER .. DRUM_IMPACT): sound effects as kit sounds, written new for
 * r10.groove; reworked in 0.4.0 around the parameter set of the classic retro game sound-effect generators (their
 * design, none of their code: a pitch path with its own attack and decay, a pitch jump after a time, a retrigger
 * that restarts the pitch path but not the level, a pulse's width and its sweep, a noise mix, a fast vibrato, a
 * punch, a sample-rate crush). Each model has up to twelve parameters (seq/params.h pid_drum; KFX_N).
 *
 * How long a sound lasts: LASER, ARCADE and IMPACT have DECAY as a time; RISER and ALARM as a count of beats (1/16 ..
 * 2 BAR at the tempo and the bar the note-on is told, kx_len; a RISER's top is its length's last frame, so a step a
 * bar before a downbeat lands on it); SIREN and AIRHORN are held by the note: they sound until the note-off (the
 * step's NOTE LEN, the key let go: kfx_off), then for their RELEASE, and KX_CAP_S at most when no note-off comes.
 *
 * Three loops, each in passes of a few values over segments of 16 frames (the chip has 16 registers): TONE (LASER,
 * SIREN, ARCADE, ALARM: one sine / pulse oscillator, pitched noise, a ring partner, a low-pass, the crush), REEDS
 * (AIRHORN: two or three saw / pulse reeds through the bell's resonance into an asymmetric soft clip, breath noise)
 * and NOISE (RISER, IMPACT: noise through a state-variable filter beside a sine, the crush). What makes a model (its
 * pitch's path, its gate, its sweep) is worked out once a segment (kt_ctl, ka_ctl, kn_ctl): the pitch steps there,
 * phase continuous, the level ramps a frame. Every pitch is held between KX_FLOOR Hz and 0.4 of the voice's rate.
 * Levels: each note-on divides its parts' worst-case peaks into about 0.9; the crush holds samples and the AIRHORN's
 * clip is bounded, so neither can raise a peak. Flash code (see kit.c). */
#include "kit_voice.h"
#include "horn.h"
#include "osc.h"
#include "../voice/svf.h"

#define S_ KIT_SILENT
#define KX_SEG 16u                    /* frames between a model's control points */
#define KX_60DB 9.966f                /* 2^-9.966: -60 dB */
#define KX_CAP_S 30.0f                /* a held model's longest note, seconds (a note-off that never came) */
#define KX_FLOOR 16.0f                /* the lowest pitch, Hz */
#define KX_HELD 1u                    /* kit_voice_t.rsv[0]: the note holds it (kfx_off lets it go) */

static const char *const KX_LEN[8] = {"1/16", "1/8", "1/4", "3/8", "1/2", "3/4", "1 BAR", "2 BAR"};
static const char *const KX_SHAPE[5] = {"RISE", "FALL", "TRI", "2TONE", "RANDOM"};
static const char *const KX_PAT[5] = {"COIN", "JUMP", "POWER", "FALL", "RANDOM"};
static const char *const KX_CHORD[5] = {"UNISON", "ROUGH", "THIRD", "FIFTH", "CHIME"};
static const char *const KX_OFF[1] = {"OFF"};
#define BEATS(d) {"DECAY", 0, 7, d, PF_ENUM, PC_LIN, 0, 0, KX_LEN, 0.0f, 7.0f}
#define PICK(nm, mx, d, lab) {nm, 0, mx, d, PF_ENUM, PC_LIN, 0, 0, lab, 0.0f, (float)(mx)}
#define BIP(nm, d) {nm, -100, 100, d, PF_BIP, PC_LIN, 0, 0, 0, -1.0f, 1.0f}

const uint8_t KFX_N[DRUM_FX_END - DRUM_FX0] = {12, 12, 11, 10, 12, 10, 10};

/* LASER: a tone whose pitch travels from TUNE out to DIVE semitones away over P ATK (at its lowest: it starts
 * there) and back over P DEC, CURVE from a hold-then-plunge through a straight line to a fast-then-slow fall;
 * WIDTH a sine, then a pulse from square to narrow, SWEEP the width moving along the fall; REPEAT restarts the
 * pitch's path (a stutter: the level keeps falling); FLUTTR a fast wobble of the pitch, TICK a noise tick at
 * the start, CRUSH the sample rate falling */
const param_def_t KFX_LASER[12] = {
    HZ("TUNE", 38, 60.0f, 2400.0f), MS("DECAY", 55, 30.0f, 3000.0f), ST("DIVE", -48, 48, 24),
    MS("P DEC", 60, 5.0f, 2000.0f), MS("P ATK", 0, 1.0f, 500.0f), PCT("CURVE", 50), PCT("WIDTH", 30),
    BIP("SWEEP", 0), PCT("REPEAT", 0), PCT("FLUTTR", 0), PCT("TICK", 20), PCT("CRUSH", 0),
};
/* SIREN, held by the note: a tone swept by its own LFO: RATE, DEPTH (about TUNE), SHAPE, SKEW (a ramp's bend, the
 * triangle's lean, the two tones' and the random steps' glide: a yelp at 0, a wail at the top); WAVE as WIDTH;
 * ATTACK and RELEASE its level's; SLIDE the rate speeding up or slowing while it is held, DRIFT the pitch's way
 * a second; CRUSH; NOISE pitched noise mixed in */
const param_def_t KFX_SIREN[12] = {
    HZ("TUNE", 70, 100.0f, 2000.0f), HZ("RATE", 64, 0.1f, 40.0f), ST("DEPTH", 0, 48, 12),
    PICK("SHAPE", 4, 2, KX_SHAPE), PCT("SKEW", 50), PCT("WAVE", 40), MS("ATTACK", 50, 1.0f, 2000.0f),
    MS("RELEASE", 72, 10.0f, 4000.0f), BIP("SLIDE", 0), ST("DRIFT", -24, 24, 0), PCT("CRUSH", 0), PCT("NOISE", 0),
};
/* AIRHORN, held by the note: a hand-held air horn. CHORD its reeds (two close together, a rough semitone, a
 * third apart, a pair with a fifth over them, three as a chime), DETUNE how far they beat; BLAT how hard the
 * bell clips (after its resonance: BRIGHT its frequency); SCOOP the pitch starting flat, DROOP falling as it is
 * let go; AIR breath noise, most at the start and the end; RELEASE; WOBBLE a slow unsteady pitch; REED saw to
 * pulse */
const param_def_t KFX_AIRHORN[11] = {
    HZ("TUNE", 76, 150.0f, 900.0f), PICK("CHORD", 4, 0, KX_CHORD), PCT("DETUNE", 30), PCT("BLAT", 50),
    ST("SCOOP", 0, 7, 2), ST("DROOP", 0, 12, 2), HZ("BRIGHT", 64, 700.0f, 3200.0f), PCT("AIR", 35),
    MS("RELEASE", 50, 30.0f, 1500.0f), PCT("WOBBLE", 30), PCT("REED", 30)
};
/* RISER: a band of noise (RES) and a tone (NOISE: their balance) sweeping RANGE up to TUNE across the length
 * (under 0: down to it), a tremolo (TREM) that speeds up to TRATE, SWELL the level growing to the end; REPEAT
 * the sweep in that many restarts, each a step higher; CRUSH */
const param_def_t KFX_RISER[10] = {
    HZ("TUNE", 89, 300.0f, 8000.0f), BEATS(6), ST("RANGE", -48, 48, 36), QX("RES", 74, 0.7f, 14.0f),
    PCT("NOISE", 70), PCT("TREM", 50), HZ("TRATE", 91, 1.0f, 48.0f), PCT("SWELL", 70),
    {"REPEAT", 0, 16, 0, PF_INT, PC_LIN, 0, 0, KX_OFF, 0.0f, 16.0f}, PCT("CRUSH", 0)
};
/* ARCADE: a run of pulse notes (WIDTH) SPEED a second by PATTRN: COIN two notes a STEP apart, JUMP a slide up,
 * POWER an arpeggio climbing, FALL a run down, RANDOM; VIB a vibrato, BLIP each note dying in its slot; JUMP the
 * whole run moving that far after J TIME; SWEEP the width moving along the decay; CRUSH */
const param_def_t KFX_ARCADE[12] = {
    HZ("TUNE", 80, 100.0f, 2000.0f), MS("DECAY", 64, 40.0f, 3000.0f), PICK("PATTRN", 4, 0, KX_PAT),
    HZ("SPEED", 70, 2.0f, 60.0f), PCT("WIDTH", 50), ST("STEP", 1, 12, 5), PCT("VIB", 0), PCT("BLIP", 0),
    ST("JUMP", -24, 24, 0), MS("J TIME", 64, 10.0f, 1000.0f), BIP("SWEEP", 0), PCT("CRUSH", 0),
};
/* ALARM: two tones INTERV apart taking turns RATE a second, DUTY each turn's sounding part, WAVE as WIDTH, BUZZ a
 * ring partner mixed in, CHIRP each turn sliding; SWEEP the width moving across each turn; CRUSH */
const param_def_t KFX_ALARM[10] = {
    HZ("TUNE", 65, 200.0f, 3000.0f), BEATS(4), ST("INTERV", -12, 12, 4), HZ("RATE", 72, 1.0f, 40.0f),
    PCT("WAVE", 60), PCT("BUZZ", 0), PCT("DUTY", 80), ST("CHIRP", -12, 12, 0), BIP("SWEEP", 0), PCT("CRUSH", 0),
};
/* IMPACT: a sub (TUNE, falling DROP to it, the noise's corner a little with it) under a burst of low-passed noise
 * (COLOR; NOISE their balance) with DECAY's tail, SLAM a bright crack at the hit, RUMBLE the tail closing and
 * shaking, SWELL the noise rising before the hit (which then comes up to 0.6 s late); PUNCH the hit held at full
 * level before it falls; CRUSH */
const param_def_t KFX_IMPACT[10] = {
    HZ("TUNE", 36, 22.0f, 220.0f), MS("DECAY", 94, 200.0f, 6000.0f), ST("DROP", 0, 60, 18),
    HZ("COLOR", 72, 150.0f, 12000.0f), PCT("NOISE", 40), PCT("SLAM", 40), PCT("RUMBLE", 30), PCT("SWELL", 0),
    PCT("PUNCH", 0), PCT("CRUSH", 0)
};
/* ROLL (kit_roll): each model's recipe, the raw range a roll draws each parameter from: the musical part of its
 * range, as the generators' category buttons do, not its whole width (an ENUM: every choice) */
static const int8_t KFX_ROLL[DRUM_FX_END - DRUM_FX0][PID_DRUM_N][2] = {
    /* LASER */ {{20, 95}, {35, 85}, {-36, 48}, {30, 95}, {0, 40}, {10, 90}, {0, 80}, {-70, 70}, {0, 45}, {0, 50},
                 {0, 50}, {0, 45}},
    /* SIREN */ {{40, 100}, {30, 105}, {3, 30}, {0, 4}, {10, 90}, {0, 80}, {10, 70}, {50, 95}, {-50, 50}, {-6, 6},
                 {0, 35}, {0, 25}},
    /* AIRHORN */ {{55, 100}, {0, 4}, {10, 80}, {25, 90}, {0, 4}, {1, 6}, {40, 100}, {10, 60}, {35, 75}, {10, 60},
                   {0, 70}, {0, 0}},
    /* RISER */ {{60, 115}, {4, 7}, {12, 48}, {40, 110}, {20, 100}, {0, 90}, {60, 120}, {40, 100}, {0, 8}, {0, 40},
                 {0, 0}, {0, 0}},
    /* ARCADE */ {{50, 110}, {40, 90}, {0, 4}, {40, 110}, {15, 85}, {1, 12}, {0, 50}, {0, 80}, {-12, 12}, {30, 90},
                  {-60, 60}, {0, 40}},
    /* ALARM */ {{40, 100}, {2, 6}, {-12, 12}, {40, 110}, {10, 90}, {0, 60}, {30, 95}, {-7, 7}, {-60, 60}, {0, 40},
                 {0, 0}, {0, 0}},
    /* IMPACT */ {{15, 80}, {60, 115}, {6, 48}, {40, 110}, {15, 80}, {10, 80}, {0, 70}, {0, 50}, {0, 60}, {0, 40},
                  {0, 0}, {0, 0}},
};

uint32_t kit_roll(uint32_t model, uint32_t *rng, int16_t *out)
{
    uint32_t k, n;
    if (model < DRUM_FX0 || model >= DRUM_FX_END)
        return 0;
    n = KFX_N[model - DRUM_FX0];
    for (k = 0; k < n; k++) {
        const int8_t *r = KFX_ROLL[model - DRUM_FX0][k];
        *rng = *rng * 1664525u + 1013904223u;
        out[k] = (int16_t)(r[0] + (int32_t)((*rng >> 16) % (uint32_t)(r[1] - r[0] + 1)));
    }
    return n;
}

int kit_held(uint32_t model) { return model == DRUM_SIREN || model == DRUM_HORN; }

/* ------------------------------------------------------- the beat lengths --- */
static const uint8_t KX_STEPS[6] = {1, 2, 4, 6, 8, 12};

uint32_t kit_len_steps(int32_t raw, uint32_t bar)
{
    bar = bar >= 1u && bar <= 64u ? bar : 16u;
    return raw < 6 ? KX_STEPS[raw < 0 ? 0 : raw] : raw == 6 ? bar : 2u * bar;
}

int kit_decay_beats(uint32_t model) { return model < DRUM_COUNT && KIT_TABLES[model][1].labels == KX_LEN; }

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

/* a parameter's place in its range, 0..1 (a stored value outside it: its nearest end) */
static float kx_u(const engine_note_t *n, uint32_t m, uint32_t i)
{
    return params_unit(&KIT_TABLES[m][i], kit_raw(n, i));
}
static uint8_t kx_q(float u) { return (uint8_t)(u * 255.0f + 0.5f); }

/* CRUSH (its place as a byte): the share of the voice's frames that take a new sample, 1 down to 1 in 90 of the full
 * rate's (490 Hz), whatever the voice's rate */
static float kx_crush(uint32_t q, uint32_t rsh)
{
    return q ? fm_minf(kit_exp2((float)rsh - (float)q * (6.5f / 255.0f)), 1.0f) : 1.0f;
}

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

/* ---------------------------------------------------------------- TONE --- */
typedef struct {
    float ph, inc, ph2;               /* the tone; its partner's phase (ALARM's ring, ARCADE's vibrato) */
    float amp, lp, lc;                /* the level now (each segment ramps to its own); the low-pass */
    float f0, lfo, tk;                /* TUNE, cycles a frame; the model's slow phase; TICK's level now */
    float pos, pt, len, dk;           /* frames since the hit, and since the pitch's path last began (REPEAT); the
                                       * beats' length or the hold's end (0: DECAY is a time); the level's fall,
                                       * octaves a frame (after the length, where there is one) */
    float hold, hph, nph, nval;       /* CRUSH: the sample held and its phase; NOISE: its phase and value */
    float a, b, c, d, e, f, g, x;     /* the model's own (kt_on) */
    uint8_t q[4];                     /* WAVE / WIDTH, SWEEP (128: none), CRUSH, NOISE: their places as bytes */
} kt_t;
typedef char grv_kt_fits[sizeof(kt_t) <= KIT_U_BYTES ? 1 : -1];

static void kt_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    /* where each tone model keeps WAVE / WIDTH, SWEEP, CRUSH and NOISE (12: it has none) */
    static const uint8_t IX[4][4] = {{6, 7, 11, 12}, {5, 12, 10, 11}, {4, 10, 11, 12}, {4, 8, 9, 12}};
    const uint8_t *ix = IX[m == DRUM_LASER ? 0 : m == DRUM_SIREN ? 1 : m == DRUM_ARCADE ? 2 : 3];
    kt_t *s = (kt_t *)v->u.f;
    const float sr = v->sr;
    float tick = 0.0f, lvl;
    uint32_t k;
    s->f0 = kit_kp(n, m, 0) / sr;
    for (k = 0; k < 4u; k++)
        s->q[k] = ix[k] < 12u ? kx_q(kx_u(n, m, ix[k])) : k == 1u ? 128u : 0u;
    if (m == DRUM_LASER) {            /* a: DIVE in octaves, b: P ATK's frames, c: 1 / P DEC's frames, d: CURVE,
                                       * e f: FLUTTR's depth and rate, g: REPEAT's frames (0: none) */
        float fl = kit_kp(n, m, 9), rp = kit_kp(n, m, 8);
        s->dk = KX_60DB / (kit_kp(n, m, 1) * 0.001f * sr);
        s->a = kit_kp(n, m, 2) * (1.0f / 12.0f);
        s->b = kit_raw(n, 4) > 0 ? kit_kp(n, m, 4) * 0.001f * sr : 0.0f;
        s->c = 1.0f / (kit_kp(n, m, 3) * 0.001f * sr);
        s->d = 2.0f * kit_kp(n, m, 5) - 1.0f;
        s->e = 0.6f * fl;
        s->f = (12.0f + 50.0f * fl) / sr;
        s->g = rp > 0.0f ? 0.5f * sr * kit_pow(0.03f, rp) : 0.0f;   /* (500 ms down to 15 ms) */
        tick = kit_kp(n, m, 10) * hv;
    } else if (m == DRUM_ARCADE) {    /* a: STEP in octaves, b: notes a frame, d: VIB, e: BLIP, f: JUMP in octaves,
                                       * g: J TIME's frames; rsv[1]: PATTRN */
        s->dk = KX_60DB / (kit_kp(n, m, 1) * 0.001f * sr);
        s->a = kit_kp(n, m, 5) * (1.0f / 12.0f);
        s->b = kit_kp(n, m, 3) / sr;
        s->d = 0.33f * kit_kp(n, m, 6);
        s->e = kit_kp(n, m, 7);
        s->f = kit_kp(n, m, 8) * (1.0f / 12.0f);
        s->g = kit_kp(n, m, 9) * 0.001f * sr;
        v->rsv[1] = (uint8_t)(kit_kp(n, m, 2) + 0.5f);
        v->aux = 2;                   /* (RANDOM's first note: TUNE) */
    } else if (m == DRUM_SIREN) {     /* a: DEPTH, b: the LFO, c: SKEW, d: DRIFT, octaves a frame, e: SLIDE, octaves
                                       * a frame, f: 1 / ATTACK's frames, x: the glide's state; rsv[1]: SHAPE */
        s->len = KX_CAP_S * sr;
        v->rsv[0] = KX_HELD;
        s->dk = KX_60DB / (kit_kp(n, m, 7) * 0.001f * sr);
        s->a = kit_kp(n, m, 2) * (1.0f / 12.0f);
        s->b = kit_kp(n, m, 1) / sr;
        s->c = kit_kp(n, m, 4);
        s->d = kit_kp(n, m, 9) * (1.0f / 12.0f) / sr;
        s->e = 1.5f * kit_kp(n, m, 8) / sr;
        s->f = 1.0f / (kit_kp(n, m, 6) * 0.001f * sr);
        s->x = 0.5f;
        v->rsv[1] = (uint8_t)(kit_kp(n, m, 3) + 0.5f);
    } else {                          /* ALARM. a: INTERV, b: turns a frame, c: DUTY, d: CHIRP, e: BUZZ */
        s->len = kx_len(n);
        s->dk = KX_60DB / (0.05f * sr);
        s->a = kit_kp(n, m, 2) * (1.0f / 12.0f);
        s->b = kit_kp(n, m, 3) / sr;
        s->c = 0.08f + 0.92f * kit_kp(n, m, 6);
        s->d = kit_kp(n, m, 7) * (1.0f / 12.0f);
        s->e = kit_kp(n, m, 5);
    }
    s->lc = kit_lp1(3000.0f + 9000.0f * (float)s->q[0] * (1.0f / 255.0f), sr);
    /* (a tone that sustains, SIREN and ALARM, 2 dB under the short ones: its loudest 100 ms stays within 3 dB of a
     * kick's at the same LEVEL) */
    lvl = (s->len > 0.0f ? 0.72f : 0.9f) * g / (1.15f + 1.2f * tick);
    s->tk = 1.2f * tick * lvl;
    s->inc = s->f0;
    v->env = lvl;
    v->k = 1.0f;
}

/* a ramp 0..1 bent by k (1: straight; over 1 it starts slow) */
static float kx_bend(float x, float k) { return x / (x + k * (1.0f - x) + 1e-9f); }

/* the segment ending len frames on: the pitch it plays at (s->inc), the oscillator's mix and width (gw: kx_osc's),
 * the level it ramps to */
__attribute__((noinline)) static float kt_ctl(kit_voice_t *v, kt_t *s, float len, float *gw)
{
    const uint32_t m = v->model;
    float t = s->pos + len, pt = s->pt + len, oct, env, gate = 1.0f, w, sw, rate = s->b;
    s->pos = t;
    if (m == DRUM_LASER) {
        if (s->g > 0.0f && pt >= s->g)   /* REPEAT: the pitch's path and the width's sweep from their start */
            pt -= s->g;
        rate = s->f;
    } else if (m == DRUM_SIREN) {     /* SLIDE: the rate's way while it is held, kept between 0.05 and 60 Hz */
        rate = fm_clampf(s->b * kit_exp2(fm_clampf(s->e * t, -12.0f, 12.0f)), 0.05f / v->sr, 60.0f / v->sr);
    }
    s->pt = pt;
    s->lfo += len * rate;
    if (s->lfo >= 1.0f) {             /* the slow phase came round: the next note, the other tone, a new step */
        s->lfo -= fm_floorf(s->lfo);
        v->u16 = (uint16_t)(v->u16 + 1u);
        v->rng = v->rng * 1664525u + 1013904223u;
        v->aux = (uint8_t)(v->rng >> 24);
    }
    w = s->lfo;
    env = kx_env(s->len > 0.0f ? (t > s->len ? (s->len - t) * s->dk : 0.0f) : -t * s->dk);
    v->k = env;
    sw = fm_minf(t * s->dk * (1.0f / KX_60DB), 1.0f);
    if (m == DRUM_LASER) {
        float e;
        if (pt < s->b) {              /* out to DIVE */
            e = pt / s->b;
        } else {                      /* .. and back. CURVE: a straight line at its middle; under it the pitch holds,
                                       * then plunges; over it a fast fall first */
            float x = (pt - s->b) * s->c, lin = fm_maxf(1.0f - x, 0.0f);
            float bend = s->d < 0.0f ? (x < 1.0f ? 1.0f - x * x * x * x : 0.0f) : kx_env(-9.0f * x);
            e = lin + fm_fabsf(s->d) * (bend - lin);
            sw = fm_minf(x, 1.0f);
        }
        oct = s->a * e + s->e * dsp_sin01(w);
    } else if (m == DRUM_ARCADE) {
        const uint32_t i = v->u16, pat = v->rsv[1];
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
        if (t >= s->g)                /* JUMP: the whole run moves */
            oct += s->f;
        s->ph2 = osc_wrap(s->ph2 + len * (6.0f + 24.0f * s->d) / v->sr);
        oct += s->d * dsp_sin01(s->ph2);
        gate = 1.0f - s->e * (1.0f - (1.0f - w) * (1.0f - w) * (1.0f - w));   /* BLIP: each note dying in its slot */
    } else if (m == DRUM_SIREN) {
        const uint32_t sh = v->rsv[1];
        float x;
        if (sh < 2u) {                /* RISE, FALL: a ramp, SKEW its bend */
            x = kx_bend(w, kit_exp2(2.0f - 4.0f * s->c));
            x = sh ? 1.0f - x : x;
        } else if (sh == 2u) {        /* TRI: SKEW where its top is */
            float p = 0.05f + 0.9f * s->c;
            x = w < p ? w / p : (1.0f - w) / (1.0f - p);
        } else {                      /* 2TONE, RANDOM: steps, SKEW how slowly the pitch gets there (a charging
                                       * curve: it never quite arrives at the top) */
            float to = sh == 3u ? (w < 0.5f ? 0.0f : 1.0f) : (float)v->aux * (1.0f / 255.0f);
            s->x += fm_minf(len * rate / (0.02f + 0.4f * s->c * s->c), 1.0f) * (to - s->x);
            x = s->x;
        }
        oct = s->a * (x - 0.5f) + fm_clampf(s->d * t, -3.0f, 3.0f);
        gate = fm_minf(fm_minf(t, s->len) * s->f, 1.0f);   /* ATTACK (the release starts from where it got to) */
        sw = 0.0f;
    } else {
        oct = (v->u16 & 1u ? s->a : 0.0f) + s->d * w;
        gate = w < s->c ? 1.0f : 0.0f;
        sw = w;
    }
    {   /* WAVE / WIDTH: under 15 % a sine fading into the square, from there the pulse narrowing to 5 %; SWEEP moves
         * the width along sw (the pulse about its mean: 2 max(pw, 1 - pw) high) */
        float wv = (float)s->q[0] * (1.0f / 255.0f), tone = fm_minf(wv * 6.667f, 1.0f);
        float pw = fm_clampf(0.5f - 0.53f * fm_maxf(wv - 0.15f, 0.0f) + sw * ((float)s->q[1] - 128.0f) * (0.45f / 127.0f),
                             0.05f, 0.95f);
        gw[0] = 1.0f - tone;
        gw[1] = tone * 0.5f / fm_maxf(pw, 1.0f - pw);
        gw[2] = pw;
        gw[3] = pw + pw - 1.0f;
    }
    s->inc = fm_clampf(s->f0 * kit_exp2(fm_clampf(oct, -8.0f, 8.0f)), KX_FLOOR / v->sr, fm_minf(0.4f, 10000.0f / v->sr));
    return v->env * env * gate;
}

/* t through the low-pass and the crush into out, the level ramping to a1 */
__attribute__((noinline)) static void kt_out(float *out, const float *t, uint32_t n, kt_t *s, float cr, float a1)
{
    float lp = s->lp, hold = s->hold, hph = s->hph, a = s->amp;
    const float lc = s->lc, da = (a1 - a) / (float)n;
    uint32_t i;
    for (i = 0; i < n; i++) {
        lp += lc * (t[i] - lp);
        hph += cr;
        if (hph >= 1.0f) {
            hph -= 1.0f;
            hold = lp;
        }
        out[i] += hold * a;
        a += da;
    }
    s->lp = lp, s->hold = hold, s->hph = hph, s->amp = a1;
}

static int kt_run(kit_voice_t *v, float *out, uint32_t n)
{
    kt_t *s = (kt_t *)v->u.f;
    const float tkk = dsp_kpow(0.9955f, v->rsh);  /* the tick: 5 ms */
    const float nz = (float)s->q[3] * (1.0f / 255.0f), cr = kx_crush(s->q[2], v->rsh);
    const float rm = v->model == DRUM_ALARM ? s->e : 0.0f;
    uint32_t i = 0, j;
    while (i < n) {
        uint32_t len = n - i < KX_SEG ? n - i : KX_SEG;
        float t[KX_SEG], gw[4], a1 = kt_ctl(v, s, (float)len, gw);
        s->ph = kx_osc(t, len, s->ph, s->inc, gw);
        if (rm > 0.0f) {              /* BUZZ: the tone times its partner */
            float ph2 = s->ph2;
            const float c0 = 1.0f - rm, i2 = 0.19f * s->f0;
            for (j = 0; j < len; j++) {
                ph2 = osc_wrap(ph2 + i2);
                t[j] *= c0 + rm * dsp_sin01(ph2);
            }
            s->ph2 = ph2;
        }
        if (nz > 0.0f) {              /* NOISE: a new random level eight times a cycle, mixed over the tone */
            float nph = s->nph, nv = s->nval;
            const float ni = fm_minf(8.0f * s->inc, 1.0f);
            uint32_t r = v->rng;
            for (j = 0; j < len; j++) {
                nph += ni;
                if (nph >= 1.0f) {
                    nph -= 1.0f;
                    nv = dsp_noise(&r);
                }
                t[j] += nz * (nv - t[j]);
            }
            s->nph = nph, s->nval = nv;
            v->rng = r;
        }
        kt_out(out + i, t, len, s, cr, a1);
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

/* ------------------------------------------------------------- AIRHORN --- */
typedef struct {
    float ph[3], rt[3];               /* the reeds' phases, their intervals (times the pitch) */
    float amp, pos, len, f0, dk;      /* the level now; frames since the hit; the hold's end; TUNE, cycles a frame;
                                       * the release, octaves a frame */
    dsp_bp_t bp;                      /* the bell's resonance */
    float hp, dc;                     /* the high-pass before the clip; the DC blocker after it */
    float nl, nh;                     /* AIR: the breath's band (a low-pass less a lower one) */
    float lfo, wob;                   /* WOBBLE: its phase, its random part */
    float drv, bias, air;             /* BLAT: the clip's drive and its offset; AIR's level */
    uint8_t q[4];                     /* SCOOP and DROOP in semitones, WOBBLE and REED as bytes */
} ka_t;
typedef char grv_ka_fits[sizeof(ka_t) <= KIT_U_BYTES ? 1 : -1];

#define KA_FG 3.5f                    /* the resonance's share over the reeds */

static void ka_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g)
{
    /* CHORD: the second and third reeds over the first, octaves, and how far DETUNE moves each */
    static const float RT[5][4] = {
        {5.0f / 1200.0f, 0.0f, 55.0f / 1200.0f, 0.0f},                   /* UNISON: 5 to 60 cents apart */
        {60.0f / 1200.0f, 0.0f, 80.0f / 1200.0f, 0.0f},                  /* ROUGH: about a semitone */
        {3.0f / 12.0f, 0.0f, 30.0f / 1200.0f, 0.0f},                     /* THIRD */
        {5.0f / 1200.0f, 7.0f / 12.0f, 55.0f / 1200.0f, -20.0f / 1200.0f},   /* FIFTH: a pair and a fifth over it */
        {3.0f / 12.0f, 5.0f / 12.0f, 20.0f / 1200.0f, -20.0f / 1200.0f},     /* CHIME */
    };
    ka_t *s = (ka_t *)v->u.f;
    const float sr = v->sr, det = kit_kp(n, m, 2), blat = kit_kp(n, m, 3);
    const float *rt = RT[(uint32_t)(kit_kp(n, m, 1) + 0.5f) % 5u];
    v->aux = rt[1] > 0.0f ? 3u : 2u;
    v->rsv[0] = KX_HELD;
    s->f0 = kit_kp(n, m, 0) / sr;
    s->len = KX_CAP_S * sr;
    s->rt[0] = 1.0f;
    s->rt[1] = kit_exp2(rt[0] + det * rt[2]);
    s->rt[2] = kit_exp2(rt[1] + det * rt[3]);
    s->ph[1] = 0.37f, s->ph[2] = 0.71f;
    kit_bp_set(&s->bp, kit_kp(n, m, 6), 3.0f, sr);
    s->dk = KX_60DB / (kit_kp(n, m, 8) * 0.001f * sr);
    s->drv = 1.2f + 13.0f * blat * blat;  /* (from nearly clean reeds to a hard blast: louder as it clips) */
    s->bias = 0.1f + 0.4f * blat;
    s->air = 0.16f * kit_kp(n, m, 7) * g;
    s->q[0] = (uint8_t)(kit_kp(n, m, 4) + 0.5f);
    s->q[1] = (uint8_t)(kit_kp(n, m, 5) + 0.5f);
    s->q[2] = kx_q(kx_u(n, m, 9));
    s->q[3] = kx_q(kx_u(n, m, 10));
    /* (the clip is within -1 - c .. 1 - c, c the offset's own clip: its worst peak at 0.8, less the room the breath
     * takes at its loudest) */
    v->env = (0.8f * g - 1.9f * s->air) / (1.0f + s->bias / (1.0f + s->bias));
    v->k = 1.0f;
}

/* the segment ending len frames on: the reeds' common pitch (cycles a frame); o: the level it ramps to, each reed's
 * share (its onset a little after the one before), the breath's level */
__attribute__((noinline)) static float ka_ctl(kit_voice_t *v, ka_t *s, float len, float *o)
{
    const float sr = v->sr, att = 1.0f / (0.012f * sr), stag = 0.009f * sr;
    float t = s->pos + len, rel = t > s->len ? (t - s->len) * s->dk : 0.0f, env = kx_env(-rel), up, oct, x;
    uint32_t j;
    s->pos = t;
    v->k = env;
    up = fm_minf(fm_minf(t, s->len) * att, 1.0f);
    o[0] = v->env * env * up;
    for (j = 0; j < 3u; j++)
        o[1 + j] = fm_clampf((t - (float)j * stag) * att, 0.0f, 1.0f) * (j == 2u ? 0.35f : 1.0f);
    /* the breath: most in the first 50 ms and as it is let go */
    o[4] = s->air * env * up * (1.0f + 1.5f * kx_env(-t * (4.3f / (0.05f * sr))) + (rel > 0.0f ? 1.0f : 0.0f));
    /* SCOOP: from flat up to the pitch in 30 ms and 20 more a semitone */
    x = fm_maxf(1.0f - t / ((0.03f + 0.02f * (float)s->q[0]) * sr), 0.0f);
    oct = -(float)s->q[0] * (1.0f / 12.0f) * x * x;
    /* WOBBLE: up to +-50 cents, a slow sine and a random part that moves on each cycle */
    s->lfo += len * 5.3f / sr;
    if (s->lfo >= 1.0f) {
        s->lfo -= 1.0f;
        v->rng = v->rng * 1664525u + 1013904223u;
        v->u16 = (uint16_t)(v->rng >> 16);
    }
    s->wob += 0.02f * ((float)v->u16 * (2.0f / 65535.0f) - 1.0f - s->wob);
    oct += (float)s->q[2] * (0.0417f / 255.0f) * (0.6f * dsp_sin01(s->lfo) + 0.8f * s->wob);
    /* DROOP: the pitch falling as the level goes, all the way by -24 dB */
    oct -= (float)s->q[1] * (1.0f / 12.0f) * fm_minf(rel * (2.5f / KX_60DB), 1.0f);
    return fm_maxf(s->f0 * kit_exp2(oct), KX_FLOOR / sr);
}

static int ka_run(kit_voice_t *v, float *out, uint32_t n)
{
    ka_t *s = (ka_t *)v->u.f;
    const float reed = (float)s->q[3] * (1.0f / 255.0f), drv = s->drv, bias = s->bias, fb = bias / (1.0f + bias);
    const float hc = dsp_c1(0.03498f, v->rsh), dcc = dsp_c1(0.002845f, v->rsh);   /* 250 Hz, 20 Hz */
    const float c4 = dsp_c1(0.4343f, v->rsh), c2 = dsp_c1(0.2479f, v->rsh);       /* 4 kHz, 2 kHz */
    const float wn = 1.0f / (v->aux > 2u ? 2.35f : 2.0f);
    float hp = s->hp, dc = s->dc, nl = s->nl, nh = s->nh;
    uint32_t i = 0, j, r = v->rng;
    while (i < n) {
        uint32_t len = n - i < KX_SEG ? n - i : KX_SEG;
        float t[KX_SEG], o[5], gr[4], inc, a, da, ag;
        v->rng = r;
        inc = ka_ctl(v, s, (float)len, o);
        r = v->rng;
        a = s->amp, da = (o[0] - a) / (float)len, ag = o[4];
        for (j = 0; j < len; j++)
            t[j] = 0.0f;
        gr[2] = 0.15f;                /* (REED: a saw, to a 15 % pulse turned over: its fundamental with the saw's) */
        gr[3] = 0.15f + 0.15f - 1.0f;
        for (j = 0; j < v->aux; j++) {
            gr[0] = (1.0f - reed) * o[1 + j] * wn;
            gr[1] = -reed * (0.5f / 0.85f) * o[1 + j] * wn;
            s->ph[j] = horn_reed(t, len, s->ph[j], fm_minf(inc * s->rt[j], 0.4f), gr);
        }
        for (j = 0; j < len; j++) {
            float x = t[j], u, z, nz = dsp_noise(&r);
            x += KA_FG * dsp_bp(&s->bp, x);
            hp += hc * (x - hp);
            u = drv * (x - hp) + bias;    /* the blat: a soft clip pushed off centre, after the resonance */
            z = u / (1.0f + fm_fabsf(u)) - fb;
            dc += dcc * (z - dc);
            nl += c4 * (nz - nl);
            nh += c2 * (nl - nh);
            out[i + j] += (z - dc) * a + (nl - nh) * 2.5f * ag;
            a += da;
        }
        s->amp = o[0];
        i += len;
    }
    dsp_bp_flush(&s->bp);
    s->hp = fm_flush(hp), s->dc = fm_flush(dc), s->nl = fm_flush(nl), s->nh = fm_flush(nh);
    v->rng = r;
    return s->pos < s->len || v->k > S_;
}

/* --------------------------------------------------------------- NOISE --- */
typedef struct {
    svf_t sf;
    svf_coef_t sc;
    float ph, inc;                    /* the tone (RISER's sweep, IMPACT's sub) */
    float ng, tg;                     /* the noise's and the tone's levels now (each segment ramps to its own) */
    float f0, lfo, pos, len, dk;      /* TUNE; the tremolo's / the rumble's phase; the length; the fall */
    float hold, hph;                  /* CRUSH: the sample held and its phase */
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
    v->rsv[1] = kx_q(kx_u(n, m, 9));  /* CRUSH */
    if (m == DRUM_RISER) {            /* a: RANGE in octaves, b: the band's damping, c: the tone's share, d: TREM,
                                       * e: TRATE, f: SWELL, g: 1 / the length; aux: REPEAT */
        s->len = kx_len(n);
        s->dk = KX_60DB / (0.04f * sr);
        s->a = kit_kp(n, m, 2) * (1.0f / 12.0f);
        s->b = 1.0f / kit_kp(n, m, 3);
        s->c = 1.0f - kit_kp(n, m, 4);
        s->d = kit_kp(n, m, 5);
        s->d = s->d * (2.0f - s->d);  /* (the gate's depth: deep early in the knob) */
        s->e = kit_kp(n, m, 6) / sr;
        s->f = kit_kp(n, m, 7);
        s->g = 1.0f / s->len;
        v->aux = (uint8_t)(kit_kp(n, m, 8) + 0.5f);
        /* the tremolo's cycles over the length (its rate grows with the square of the way): it ends on a peak */
        s->lfo = s->len * s->e * 0.41667f;
        s->lfo = 1.0f - (s->lfo - fm_floorf(s->lfo));
        v->env = 0.9f * g / (1.2f + 1.1f * (1.0f - s->c));   /* (the tone alone sustains: a little under) */
    } else {                          /* IMPACT. a: DROP, b: the drop's halving a frame, c: COLOR, d: NOISE,
                                       * e: SLAM, f: RUMBLE, g: SWELL's frames, h: the sub's fall; u16: PUNCH's
                                       * segments */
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
        v->u16 = (uint16_t)(kit_kp(n, m, 8) * 0.3f * sr * (1.0f / (float)KX_SEG));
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
        float u = fm_minf(t * s->g, 1.0f), amp, up = u;
        if (v->aux) {                 /* REPEAT: the sweep in aux restarts, each falling back a fifth of the whole
                                       * way (and its own step) and ending a step higher than the last */
            float n = (float)v->aux, k = fm_floorf(fm_minf(u * n, n - 1.0f));
            up = fm_clampf((k + 1.0f) / n - (1.0f - (u * n - k)) * (1.0f / n + 0.2f), 0.0f, 1.0f);
        }
        hz = fm_clampf(s->f0 * kit_exp2(-s->a * (1.0f - up)), 30.0f, top);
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
            /* PUNCH: the levels stay full that long before they fall (the drop and the crack run on) */
            float tp = fm_maxf(th - (float)v->u16 * (float)KX_SEG, 0.0f);
            float ne = kx_env(-tp * s->dk), sl = s->e * kx_env(-th * s->b * 5.0f), te = kx_env(-tp * s->h);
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
    const float cr = kx_crush(v->rsv[1], v->rsh);
    float ph = s->ph, ng = s->ng, tg = s->tg, hold = s->hold, hph = s->hph;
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
            hph += cr;
            if (hph >= 1.0f) {
                hph -= 1.0f;
                hold = y * ng + dsp_sin01(ph) * tg;
            }
            out[i] += hold;
            ng += dn;
            tg += dt;
        }
        ng = o[0], tg = o[1];
    }
    s->sf.ic1 = fm_flush(s->sf.ic1);
    s->sf.ic2 = fm_flush(s->sf.ic2);
    s->ph = ph, s->ng = ng, s->tg = tg, s->hold = fm_flush(hold), s->hph = hph;
    v->rng = r;
    return s->pos < s->len || s->pos < s->g * (type == SVF_LP ? 1.0f : 0.0f) || v->k > S_;
}

/* ------------------------------------------------------------ dispatch --- */
void kfx_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    if (m == DRUM_HORN)
        ka_on(v, n, m, g);
    else if (m == DRUM_RISER || m == DRUM_IMPACT)
        kn_on(v, n, m, g, hv);
    else
        kt_on(v, n, m, g, hv);
}

/* the note let go: a held model's release begins where it is (the hold's end: now) */
void kfx_off(kit_voice_t *v)
{
    if (v->rsv[0] & KX_HELD) {
        float *pos = v->model == DRUM_HORN ? &((ka_t *)v->u.f)->pos : &((kt_t *)v->u.f)->pos;
        float *len = v->model == DRUM_HORN ? &((ka_t *)v->u.f)->len : &((kt_t *)v->u.f)->len;
        if (*pos < *len)
            *len = fm_maxf(*pos, 1.0f);
    }
}

int kfx_run(kit_voice_t *v, float *out, uint32_t n)
{
    if (v->model == DRUM_HORN)
        return ka_run(v, out, n);
    if (v->model == DRUM_RISER || v->model == DRUM_IMPACT)
        return kn_run(v, out, n);
    return kt_run(v, out, n);
}
