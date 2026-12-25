/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 A Thousand Details
 * Copyright (c) 2026 Matthew Fecher (the second kit's vendored voices, MIT: NOTICE)
 * Copyright (C) 2026 r10makesbeats
 *
 * 9W9 by A Thousand Details - https://github.com/athousanddetails/schwung-9W9
 * 6W6 by A Thousand Details - https://github.com/athousanddetails/schwung-6W6
 * 8W8 by A Thousand Details - https://github.com/athousanddetails/schwung-8W8
 *
 * Modified by r10makesbeats, 2026: this is not the original, and it is not made or endorsed by A Thousand Details.
 * The KIT's CIRCUIT family (kit.h, engine.h DRUM_PUNCH .. DRUM_SWISH): component-level drum circuits ported from three
 * GPL-3.0 drum modules (their additional terms under section 7: the attribution above, kept in NOTICE too), the first
 * and the third through charlesvestal/fm1-x0x's C ports for the same chip (GPL-3.0-only). Their circuit models, fitted constants
 * and defaults are kept; what changed is the substrate: every coefficient from the voice's rate, the envelopes as
 * per-sample multipliers, the oscillators' diode rounding as a fitted odd polynomial and the drive stage's tanh as a
 * normalised cubic (no tanh table, no divide a frame), each voice in the KIT's 104 bytes, the panel's pots as the KIT's
 * eight knobs a model. The second kit's kick and snare voices come from the MIT-licensed drum voices that module
 * vendors (NOTICE); their closed forms (exp, pow a sample) are recursions here.
 *
 * Fifteen loops, one a model but the third kit's tom and conga and each kit's two hats (each its own function, so the
 * target budget reads each); the third kit's six and the four hats (0.5.9: the first kit's recording, the third kit's
 * circuit in shared blocks) are described at their sections. The first kit's PUNCH (a
 * diode-rounded triangle on an exponential sweep with a hold, a beater click), BITE (two triangle shells, high- and
 * low-passed noise gated by its own envelope), SLAP (band-passed noise in spaced bursts and a room tail), SWOOP (three
 * triangle partials on a sweep and a stick) and STICK (two resonators struck by a pulse); the second kit's PUCK (a
 * swept sine, a low-passed click and an impulse taken off the body's slope, soft-clipped) and SNIP (a bent shell
 * tone with a transient, an impact, and wires from two noise bands, gated) and BONK (a tone gliding onto its note, a
 * strike tone, two noise bands). No saturation but each circuit's own
 * stage: DRIVE at 0 is clean. Changed beyond the substrate, so that every knob is heard and no setting passes full
 * scale: PUNCH's and SWOOP's SUB are the module's second-oscillator mix an octave under (its click and stick bands
 * stay pinned, as the module pins them); SWOOP's STICK is twice the module's and lengthens with its level; STICK's
 * NOISE rings 8 ms past the pulse and partly bypasses the resonators, its DECAY sets the resonators' Q; SLAP's and
 * STICK's high-pass sits before the stage, PUCK's DC block before its soft clip (bounded); a little make-up comes off
 * as DRIVE rises. Levels: each note-on divides its parts' worst-case peaks into about 0.9. Flash code. */
#include "kit_voice.h"
#include "kit_hat_smp.h"

#define S_ KIT_SILENT
#define VT 0.0002f                    /* the first kit's VCA threshold (an envelope under it is silent) */
#define VT_N (1.0f / (1.0f - VT))

/* DRIVE: 0 clean, else the circuit's saturator at 0.85 .. 12 (the first kit's pot range) */
#define DRV(d) PCT("DRIVE", d)
/* the output levels a model, through its stage (LD: over the stage's make-up) or with DRIVE at 0 (LB), and SLAP's
 * band into the stage: set so each default hit peaks near 0.75 and every knob's ends stay under full scale */
#define SLAP_PRE 1.0f
#define SLAP_LD 1.05f
#define SLAP_LB 0.8f
#define TOM_LD 0.75f
#define TOM_LB 0.85f
#define RIM_LD 1.05f
#define RIM_LB 0.85f

const param_def_t KCI_TABLES[DRUM_COUNT - DRUM_CIRC0][KIT_PARAMS] = {
    /* PUNCH: TUNE the tail, DECAY after HOLD (to -100 dB), PTIME the sweep's time constant, PITCH its depth, CLICK
     * the beater (its low-pass pinned at 2.5 kHz, as the module's kick pins it), SUB the module's second oscillator an
     * octave under (its OSC2 mix), HOLD the full level before the decay, DRIVE */
    {
        HZ("TUNE", 45, 30.0f, 120.0f), MS("DECAY", 85, 100.0f, 5000.0f), MS("PTIME", 55, 4.0f, 60.0f), PCT("PITCH", 0),
        PCT("CLICK", 10), PCT("SUB", 0), MS("HOLD", 76, 2.0f, 300.0f), DRV(0),
    },
    /* BITE: TUNE the lower shell, DECAY the shells, SNAPPY the noise, TONE its decay, HPF its high-pass, BEND the
     * shells' fall at the hit, UPPER the upper shell's level, DRIVE */
    {
        HZ("TUNE", 54, 120.0f, 420.0f), MS("DECAY", 68, 60.0f, 1500.0f), PCT("SNAPPY", 50),
        MS("TONE", 76, 200.0f, 4000.0f), HZ("HPF", 60, 200.0f, 6000.0f), PCT("BEND", 10), PCT("UPPER", 40), DRV(28),
    },
    /* SLAP: TUNE the band, DECAY the room's tail, SPREAD the bursts' spacing, COUNT them, RES the band's Q, TAIL the
     * room's level, BURST each burst's decay, DRIVE */
    {
        HZ("TUNE", 55, 400.0f, 3000.0f), MS("DECAY", 54, 80.0f, 2500.0f), MS("SPREAD", 76, 2.0f, 40.0f),
        INT("COUNT", 1, 8, 4), QX("RES", 55, 0.7f, 8.0f), PCT("TAIL", 58), MS("BURST", 86, 5.0f, 150.0f), DRV(24),
    },
    /* SWOOP: TUNE the lowest partial, DECAY it, PITCH the sweep's depth, PTIME its time, STICK the stick's noise (its
     * band pinned at 1.2 kHz, as the module's), RING the two upper partials, SUB a second oscillator an octave under
     * (the module's OSC2 mix), DRIVE */
    {
        HZ("TUNE", 51, 50.0f, 300.0f), MS("DECAY", 84, 80.0f, 4000.0f), PCT("PITCH", 15), MS("PTIME", 95, 5.0f, 600.0f),
        PCT("STICK", 40), PCT("RING", 50), PCT("SUB", 0), DRV(32),
    },
    /* STICK: TUNE the low resonator, DECAY the ring (both resonators' Q and the gate), RATIO the high one's, LOW and
     * HIGH their levels, NOISE in the strike, HPF the output's high-pass, DRIVE */
    {
        HZ("TUNE", 53, 100.0f, 600.0f), MS("DECAY", 69, 30.0f, 1000.0f), PCT("RATIO", 26), PCT("LOW", 50),
        PCT("HIGH", 50), PCT("NOISE", 35), HZ("HPF", 50, 30.0f, 1000.0f), DRV(19),
    },
    /* PUCK: TUNE where the sweep ends, DECAY the body (T60), PITCH the sweep's start above TUNE, PTIME its time
     * constant, ATTACK the transient (and a soft onset under its default), CLICK the noise click, TONE the body's
     * low-pass, DRIVE the module's drive stage */
    {
        HZ("TUNE", 48, 25.0f, 120.0f), MS("DECAY", 37, 60.0f, 4000.0f), ST("PITCH", 0, 36, 14),
        MS("PTIME", 67, 2.0f, 120.0f), PCT("ATTACK", 63), PCT("CLICK", 63), PCT("TONE", 34), DRV(6),
    },
    /* SNIP: TUNE the shell, DECAY the whole drum's length, SNAPPY the wires, TONE their bands, BEND the shell's fall,
     * BODY the shell's tone, SNAP its transient, DRIVE */
    {
        HZ("TUNE", 68, 100.0f, 420.0f), MS("DECAY", 93, 15.0f, 600.0f), PCT("SNAPPY", 50), HZ("TONE", 62, 1200.0f, 6000.0f),
        PCT("BEND", 50), PCT("BODY", 50), PCT("SNAP", 50), DRV(6),
    },
    /* BONK: the second kit's low tom: TUNE its settled note, DECAY its ring (the whole drum's times with it), GLIDE how
     * far above TUNE it starts, GTIME how fast it falls, STRIKE the strike's tone, SNAP the noise strike, TONE the
     * noise bands' corners, DRIVE */
    {
        HZ("TUNE", 49, 60.0f, 400.0f), MS("DECAY", 78, 30.0f, 1500.0f), PCT("GLIDE", 50), MS("GTIME", 72, 5.0f, 300.0f),
        PCT("STRIKE", 50), PCT("SNAP", 50), PCT("TONE", 50), DRV(6),
    },
    /* BLOOM: the third kit's kick, a bridged-T resonator: TUNE, DECAY the loop's gain (the boom), TONE the output's
     * low-pass, ATTACK the strike's lift (and its click), BEND the pitch's sigh as it rings, DRIVE (six: the circuit
     * has no more to turn) */
    {
        HZ("TUNE", 61, 30.0f, 120.0f), PCT("DECAY", 69), PCT("TONE", 33), PCT("ATTACK", 19), PCT("BEND", 50), DRV(0),
        {0}, {0},
    },
    /* SHOT: its snare: TUNE the lower shell (the upper follows), DECAY the shells' ring and the noise, SNAPPY the
     * noise, TONE the shells' balance, HPF the noise's high-pass, BODY the shells' level, DRIVE (seven) */
    {
        HZ("TUNE", 61, 90.0f, 350.0f), PCT("DECAY", 85), PCT("SNAPPY", 70), PCT("TONE", 50), HZ("HPF", 64, 500.0f, 6000.0f),
        PCT("BODY", 50), DRV(0), {0},
    },
    /* CROWD: its clap: TUNE the band, DECAY the room, SPREAD the hands' spacing, COUNT them, RES the band's Q, TAIL
     * the room's floor, HPF the output's high-pass, DRIVE */
    {
        HZ("TUNE", 54, 400.0f, 2500.0f), MS("DECAY", 56, 100.0f, 1500.0f), MS("SPREAD", 66, 3.0f, 30.0f),
        INT("COUNT", 1, 6, 3), QX("RES", 48, 0.5f, 6.0f), PCT("TAIL", 50), HZ("HPF", 60, 200.0f, 3000.0f), DRV(0),
    },
    /* DONK: its cowbell, two square oscillators through a band: TUNE the upper square, DECAY the body's fall, CLANK the
     * strike's level, TONE the band, RES its Q, EDGE the squares' high-passed edge, DETUNE the lower square's
     * interval, DRIVE */
    {
        HZ("TUNE", 64, 400.0f, 1600.0f), MS("DECAY", 56, 30.0f, 1000.0f), PCT("CLANK", 50), HZ("TONE", 56, 400.0f, 2000.0f),
        QX("RES", 41, 3.0f, 20.0f), PCT("EDGE", 50), ST("DETUNE", -12, 12, 0), DRV(0),
    },
    /* PLUNK: its tom, a resonator with the ring in its loop: TUNE, DECAY the ring, PITCH the strike's bend, SKIN the
     * head's noise, STRIKE the pulse, TONE the strike's low-pass, DRIVE (seven) */
    {
        HZ("TUNE", 61, 50.0f, 400.0f), MS("DECAY", 63, 40.0f, 2000.0f), PCT("PITCH", 50), PCT("SKIN", 50),
        PCT("STRIKE", 50), PCT("TONE", 50), DRV(0), {0},
    },
    /* PALM: its conga: the same circuit without the head's noise (SKIN adds it), a smaller bend, a brighter strike */
    {
        HZ("TUNE", 66, 120.0f, 700.0f), MS("DECAY", 45, 40.0f, 2000.0f), PCT("PITCH", 50), PCT("SKIN", 0),
        PCT("STRIKE", 50), PCT("TONE", 50), DRV(0), {0},
    },
    /* (0.5.9) SNICK: the first kit's closed hat, its recording played short: TUNE the playback's pitch, DECAY the
     * envelope over it (to -100 dB), TONE darker under 50 % (a low-pass mixed in) and thinner over it (its lows taken
     * out), START how far into the recording the hit begins (a softer, later edge), HOLD full level before DECAY,
     * DRIVE (six: a recording has no more to turn). DECAY's default 70 ms (the module's 110: shorter, so the closed
     * and the open hat are told apart at their defaults once their levels are made up) */
    {
        ST("TUNE", -24, 24, 0), MS("DECAY", 63, 10.0f, 500.0f), PCT("TONE", 50), PCT("START", 0), PCT("HOLD", 0), DRV(0),
        {0}, {0},
    },
    /* FIZZ: its open hat, the same recording let ring: the same six knobs */
    {
        ST("TUNE", -24, 24, 0), MS("DECAY", 86, 20.0f, 2000.0f), PCT("TONE", 50), PCT("START", 0), PCT("HOLD", 0),
        DRV(0), {0}, {0},
    },
    /* CHICK: the third kit's closed hat (r10.beat's knobs, its names; TUNE two octaves each way, the bank's whole
     * range, where r10.beat's one was subtle: the same semitones a raw value): TUNE the six squares, DECAY the
     * envelope (its pot's seconds), TONE the flattening pole, HPF the wall under the voice, RES the wall's resonant top,
     * ATTACK the envelope's rise, BODY the coupling sections' corner (from above the band, the circuit's, down into it),
     * DRIVE */
    {
        ST("TUNE", -24, 24, 0), MS("DECAY", 47, 30.0f, 500.0f), PCT("TONE", 50), PCT("HPF", 50), PCT("RES", 50),
        MS("ATTACK", 0, 0.1f, 20.0f), PCT("BODY", 0), DRV(0),
    },
    /* SWISH: its open hat: TUNE, DECAY, TONE the five poles over its peak, HPF, RES, HOLD the plateau before the
     * discharge (the circuit's 30 % at 50), BODY, DRIVE */
    {
        ST("TUNE", -24, 24, 0), MS("DECAY", 74, 80.0f, 1500.0f), PCT("TONE", 50), PCT("HPF", 50), PCT("RES", 50),
        PCT("HOLD", 50), PCT("BODY", 0), DRV(0),
    },
};

/* ---- shared pieces ---- */

/* a ramp to -100 dB over ms (the first kit's exponentialRampToValueAtTime to 1e-5): a sample's multiplier */
static float kc_ramp(float ms, float sr) { return kit_pow(10.0f, -5.0f / fm_maxf(ms * 0.001f * sr, 1.0f)); }
/* a time constant in seconds: a sample's multiplier (the second kit's decayCoef) */
__attribute__((noinline)) static float kc_tau(float s, float sr) { return fm_expf(-1.0f / (fm_maxf(s, 0.0005f) * sr)); }

/* the saturator: a cubic over its knee at 1.5 (tanh's shape, no divide), normalised so full scale stays full scale */
GRV_INLINE float kc_cub(float u)
{
    u = fm_clampf(u, -1.5f, 1.5f);
    return u - 0.148148148f * u * u * u;
}
/* DRIVE's raw % into the stage's k (0: none) and its make-up g */
static void kc_drive(const engine_note_t *n, uint32_t m, float *k, float *g)
{
    float u = kit_kp(n, m, 7);
    *k = u <= 0.0f ? 0.0f : 0.85f * kit_pow(14.1176f, u);
    /* (the make-up, less a little as k rises: a hard-driven square's edges overshoot the filters after the stage) */
    *g = *k > 0.0f ? 1.0f / (kc_cub(fm_minf(*k, 1.5f)) * (1.0f + 0.06f * *k)) : 1.0f;
}
GRV_INLINE float kc_sat(float x, float k, float g) { return k > 0.0f ? kc_cub(k * x) * g : x; }

/* the first kit's oscillator: a triangle on a 32-bit phase (4p - 1, then 3 - 4p), rounded by back-to-back diodes
 * (tanh(1.6 x) / tanh(1.6) and tanh(2 x) / tanh(2) as odd polynomials, within 0.002 and 0.006) */
GRV_INLINE float kc_tri(uint32_t ph) { return (float)(int32_t)(ph ^ (uint32_t)((int32_t)ph >> 31)) * 9.31322575e-10f - 1.0f; }
GRV_INLINE float kc_d16(float x)
{
    float z = x * x;
    return x * (1.728819f + z * (-1.362362f + z * (0.9407732f - 0.309131f * z)));
}
GRV_INLINE float kc_d20(float x)
{
    float z = x * x;
    return x * (2.049f + z * (-2.3155f + z * (2.010342f - 0.7497006f * z)));
}

/* a two-pole low- or high-pass (RBJ, Q 0.707 unless given), transposed: b0, a1, a2 kept, b1 = +-2 b0, b2 = b0 */
typedef struct { float b0, a1, a2, z1, z2; } kc_bq_t;
static void kc_bq_set(kc_bq_t *f, float hz, float q, float sr, int hp)
{
    float w = FM_TWO_PI * fm_clampf(hz, 10.0f, 0.45f * sr) / sr, c = fm_cosf(w), al = fm_sinf(w) / (2.0f * q);
    float n = 1.0f / (1.0f + al);
    f->b0 = (hp ? 1.0f + c : 1.0f - c) * 0.5f * n;
    f->a1 = -2.0f * c * n;
    f->a2 = (1.0f - al) * n;
}
GRV_INLINE float kc_lp(kc_bq_t *f, float x)
{
    float y = f->b0 * x + f->z1;
    f->z1 = 2.0f * f->b0 * x - f->a1 * y + f->z2;
    f->z2 = f->b0 * x - f->a2 * y;
    return y;
}
GRV_INLINE float kc_hp(kc_bq_t *f, float x)
{
    float y = f->b0 * x + f->z1;
    f->z1 = -2.0f * f->b0 * x - f->a1 * y + f->z2;
    f->z2 = f->b0 * x - f->a2 * y;
    return y;
}
/* a band-pass whose peak is Q (the second kit's: b0 = sin(w) / 2), in dsp_bp_t's shape */
static void kc_bpq_set(dsp_bp_t *f, float hz, float q, float sr)
{
    float w = FM_TWO_PI * fm_clampf(hz, 20.0f, 0.45f * sr) / sr, s = fm_sinf(w), n = 1.0f / (1.0f + s / (2.0f * q));
    f->b0 = 0.5f * s * n;
    f->a1 = -2.0f * fm_cosf(w) * n;
    f->a2 = (1.0f - s / (2.0f * q)) * n;
}
static void kc_bq_flush(kc_bq_t *f) { f->z1 = fm_flush(f->z1), f->z2 = fm_flush(f->z2); }

/* ================================================================ PUNCH === */
typedef struct {
    uint32_t ph, phold, hold, imp;    /* the triangle's phase; the sweep's hold, the level's hold, the impulse (samples) */
    float base, df, mult, dk;         /* the tail's increment, the sweep's extra and its decay; the level's decay */
    float ce, ck, cg;                 /* the click's envelope, its decay, its level */
    kc_bq_t lp;                       /* the click's low-pass */
    float dx, dy, dr;                 /* the oscillator's DC block (x1, y1, R) */
    float sk, sg, gain, mix, im;      /* (mix: SUB, im its make-up) */
    uint32_t ph2;                     /* SUB's phase */
} kc_bd_t;
typedef char grv_kc_bd[sizeof(kc_bd_t) <= KIT_U_BYTES ? 1 : -1];

static void bd_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_bd_t *s = (kc_bd_t *)v->u.f;
    const float sr = v->sr, tau = kit_kw(n, m, 2, 0.3f, 0.6f), mod = kit_kw(n, m, 3, 0.0f, 1.0f) * 2.0f;
    const float clk = kit_kw(n, m, 4, 0.0f, 0.5f);
    float hz = kit_kw(n, m, 0, 0.3f, 0.3f), sc = 4294967296.0f / sr;
    s->ph = 0x40000000u;
    s->base = fm_clampf(hz, 10.0f, 0.2f * sr) * sc;
    s->df = fm_minf(4.6f * tau * (1.0f + 1.2f * mod), 0.25f * sr) * sc;   /* (the 9W9 sweep: Hz a ms of its tau) */
    s->mult = fm_expf(-1.0f / (tau * 0.001f * sr));
    s->phold = (uint32_t)(0.016f * sr);
    s->hold = (uint32_t)(kit_kw(n, m, 6, 0.3f, 0.0f) * 0.001f * sr) + 1u;
    s->dk = kc_ramp(kit_kw(n, m, 1, 0.2f, 0.0f), sr);
    v->env = 1.0f;
    v->k = 1.0f;
    s->imp = 2u >> v->rsh ? 2u >> v->rsh : 1u;
    s->ce = 1.0f;
    s->ck = kc_ramp(3.0f, sr);
    kc_bq_set(&s->lp, 2500.0f, 0.7071f, sr, 0);
    s->cg = clk * hv;
    s->mix = kit_kw(n, m, 5, 0.0f, 0.5f);
    s->im = 1.0f / (1.0f + s->mix);
    s->ph2 = 0x40000000u;
    s->dr = dsp_kpow(0.99715f, v->rsh);   /* (the 9W9's 20 Hz DC block) */
    kc_drive(n, m, &s->sk, &s->sg);
    s->gain = 1.0f * g / ((s->sk > 0.0f ? fm_maxf(s->sg, 1.0f) : 1.15f) + 2.0f * clk);   /* (the body's and the click's tops) */
}

__attribute__((noinline)) static int kc_bd_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_bd_t *s = (kc_bd_t *)v->u.f;
    const float mult = s->mult, base = s->base, ck = s->ck, sk = s->sk, sg = s->sg, gain = s->gain, cg = s->cg;
    const float dr = s->dr;
    float df = s->df, amp = v->env, k = v->k, ce = s->ce, dx = s->dx, dy = s->dy;
    const float mix = s->mix, im = s->im;
    uint32_t ph = s->ph, ph2 = s->ph2, i, r = v->rng;
    for (i = 0; i < n; i++) {
        float o, y, c = 0.0f;
        ph += (uint32_t)(base + df);
        ph2 += (uint32_t)(0.5f * (base + df));
        if (s->phold)
            s->phold--;
        else
            df *= mult;
        if (s->hold && !--s->hold)
            k = s->dk;
        o = (kc_d16(kc_tri(ph)) + mix * kc_d16(kc_tri(ph2))) * im;
        o += 0.05f * o * o;
        y = o - dx + dr * dy;         /* (DC out: the square's offset) */
        dx = o, dy = y;
        y = kc_sat(y, sk, sg) * amp;
        amp *= k;
        if (ce > 1e-5f) {             /* the beater's click: a pulse and low-passed noise for 3 ms */
            if (s->imp) {
                c = 1.0f;
                s->imp--;
            }
            c = (c + kc_lp(&s->lp, dsp_noise(&r))) * ce * cg;
            ce *= ck;
        }
        out[i] += (y + c) * gain;
    }
    s->ph = ph, s->ph2 = ph2, s->df = df, s->ce = ce, s->dx = dx, s->dy = fm_flush(dy);
    kc_bq_flush(&s->lp);
    v->env = fm_flush(amp), v->k = k, v->rng = r;
    return amp > S_ || ce > 1e-5f;
}

/* ================================================================= BITE === */
typedef struct {
    uint32_t ph1, ph2, pn, nh;        /* the shells' phases; the bend's samples left; the noise's hold */
    float inc, pm, pr;                /* the lower shell's increment; the bend (a factor falling to 1), its step */
    float ne, nk, snap;               /* the noise's envelope, its decay after the hold, its level */
    kc_bq_t hp, lp;                   /* the noise's high-pass (HPF) and its fixed 6.5 kHz low-pass */
    float mix, im, sk, sg, gain;      /* the upper shell's level, the shells' sum's make-up */
} kc_sd_t;
typedef char grv_kc_sd[sizeof(kc_sd_t) <= KIT_U_BYTES ? 1 : -1];

static void sd_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_sd_t *s = (kc_sd_t *)v->u.f;
    const float sr = v->sr, bend = kit_kw(n, m, 5, 0.0f, 1.0f), snap = kit_kw(n, m, 2, 0.0f, 0.5f);
    float dep = 1.0f + 5.0f * bend * bend;   /* (the 9W9 pot's 1 .. 6, squared: its 1.045 near the default) */
    float hz = fm_clampf(kit_kw(n, m, 0, 0.3f, 0.3f), 10.0f, 0.28f * sr);   /* (the upper shell under 0.45 sr) */
    dep = fm_minf(dep, 0.28f * sr / hz);     /* (the bend's top too) */
    s->ph1 = s->ph2 = 0x40000000u;
    s->inc = hz * (4294967296.0f / sr);
    s->pm = dep;
    s->pn = (uint32_t)(0.030f * sr);
    s->pr = kit_pow(1.0f / dep, 1.0f / (float)s->pn);
    v->env = 1.0f;
    v->k = kc_ramp(kit_kw(n, m, 1, 0.2f, 0.4f), sr);
    s->ne = 1.0f;
    s->nh = (uint32_t)(0.024f * sr);
    s->nk = kc_ramp(0.7f * kit_kw(n, m, 3, 0.3f, 0.4f), sr);
    s->snap = 1.95f * snap * (0.6f + 0.4f * hv);
    kc_bq_set(&s->hp, kit_kw(n, m, 4, 0.3f, 0.3f), 0.7071f, sr, 1);
    kc_bq_set(&s->lp, 6500.0f, 0.7071f, sr, 0);
    s->mix = kit_kw(n, m, 6, 0.0f, 1.5f);
    s->im = 1.0f / (1.0f + s->mix);
    kc_drive(n, m, &s->sk, &s->sg);
    s->gain = 0.9f * g / ((s->sk > 0.0f ? 1.0f : 1.05f) + 2.2f * snap);
}

__attribute__((noinline)) static int kc_sd_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_sd_t *s = (kc_sd_t *)v->u.f;
    const float inc = s->inc, pr = s->pr, mix = s->mix, im = s->im, sk = s->sk, sg = s->sg, gain = s->gain;
    const float snap = s->snap, nk = s->nk, k = v->k;
    float pm = s->pm, amp = v->env, ne = s->ne;
    uint32_t ph1 = s->ph1, ph2 = s->ph2, i, r = v->rng;
    for (i = 0; i < n; i++) {
        float a = amp > VT ? (amp - VT) * VT_N : 0.0f, o, y;
        float f = inc * pm;
        if (s->pn) {
            if (--s->pn)
                pm *= pr;
            else
                pm = 1.0f;
        }
        ph1 += (uint32_t)f;
        ph2 += (uint32_t)(f * 1.585f);
        o = (kc_d20(kc_tri(ph1)) + mix * kc_d20(kc_tri(ph2))) * im;
        y = kc_sat(o, sk, sg) * a;
        amp *= k;
        if (ne > 0.0f) {              /* the snappy noise: held 24 ms, then its own decay, gated at the threshold */
            float e = ne;
            if (s->nh) {
                s->nh--;
            } else {
                ne *= nk;
                e = ne > VT ? (ne - VT) * VT_N : 0.0f;
                if (e <= 0.0f)
                    ne = 0.0f;
            }
            y += kc_lp(&s->lp, kc_hp(&s->hp, dsp_noise(&r))) * e * snap;
        }
        out[i] += y * gain;
    }
    s->ph1 = ph1, s->ph2 = ph2, s->pm = pm, s->ne = ne;
    kc_bq_flush(&s->hp);
    kc_bq_flush(&s->lp);
    v->env = fm_flush(amp), v->rng = r;
    return amp > VT || ne > 0.0f;
}

/* ================================================================= SLAP === */
typedef struct {
    dsp_bp_t bp;                      /* the clap's band */
    kc_bq_t hp;                       /* its fixed 400 Hz high-pass */
    float be, bk, te, tk, tl;         /* the burst's envelope and decay, the tail's, the tail's level */
    uint32_t left, next, gap, idx;    /* bursts to come, samples to the next, the spacing, the burst's place */
    float sk, sg, gain, nrm, hv;      /* (nrm: the band's level evened over TUNE and RES; hv: the bursts' velocity) */
} kc_cp_t;
typedef char grv_kc_cp[sizeof(kc_cp_t) <= KIT_U_BYTES ? 1 : -1];

static void cp_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_cp_t *s = (kc_cp_t *)v->u.f;
    const float sr = v->sr, hz = kit_kw(n, m, 0, 0.3f, 0.3f), q = kit_kp(n, m, 4);
    float nrm = fm_clampf(kit_bp_gain(hz, q, sr) * (1.0f / 3.42f), 0.35f, 16.0f);   /* (950 Hz, Q 2: 1) */
    float lo = fm_maxf(500.0f / hz, 1.0f);   /* (a band under the 400 Hz high-pass: made up) */
    nrm *= fm_minf(1.0f + (lo * lo - 1.0f) * fm_minf(q * 0.125f, 1.0f), 8.0f);   /* (narrow bands only) */
    kit_bp_set(&s->bp, hz, q, sr);
    s->hv = 0.3f + 0.7f * hv;       /* (a soft hit softer: its bursts and its room) */
    kc_bq_set(&s->hp, 400.0f, 0.7071f, sr, 1);
    s->bk = kc_ramp(kit_kw(n, m, 6, 0.0f, 0.0f), sr);
    s->tk = kc_ramp(kit_kw(n, m, 1, 0.2f, 0.4f), sr);
    s->tl = kit_kw(n, m, 5, 0.0f, 0.5f);
    s->left = (uint32_t)kit_raw(n, 3);
    s->left = s->left < 1u ? 1u : s->left > 8u ? 8u : s->left;
    s->gap = (uint32_t)(kit_kw(n, m, 2, 0.3f, 0.4f) * 0.001f * sr) + 1u;
    s->next = 0u;
    s->idx = 0u;
    s->be = s->te = 0.0f;
    v->env = 1.0f;
    kc_drive(n, m, &s->sk, &s->sg);
    s->nrm = nrm * SLAP_PRE;
    s->gain = (s->sk > 0.0f ? SLAP_LD : SLAP_LB) * g * 1.68f / fm_maxf(1.68f, 1.0f + s->tl);
}

__attribute__((noinline)) static int kc_cp_run(kit_voice_t *v, float *out, uint32_t n)
{
    static const float AMP[3] = {1.22f, 1.35f, 1.68f};   /* (the bursts before the last; the last is 1 and the tail) */
    kc_cp_t *s = (kc_cp_t *)v->u.f;
    const float bk = s->bk, tk = s->tk, sk = s->sk, sg = s->sg, gain = s->gain, nrm = s->nrm;
    float be = s->be, te = s->te;
    uint32_t i, r = v->rng;
    for (i = 0; i < n; i++) {
        float y;
        if (s->left) {
            if (!s->next) {
                if (--s->left) {
                    be = AMP[s->idx % 3u] * s->hv;
                } else {
                    be = s->hv;
                    te = s->tl * s->hv;
                }
                s->idx++;
                s->next = s->gap;
            }
            s->next--;
        }
        y = dsp_bp(&s->bp, dsp_noise(&r)) * (be + te) * nrm;
        be *= bk;
        te *= tk;
        out[i] += kc_sat(kc_hp(&s->hp, y), sk, sg) * gain;   /* (the high-pass before the stage: bounded) */
    }
    s->be = fm_flush(be), s->te = fm_flush(te);
    dsp_bp_flush(&s->bp);
    kc_bq_flush(&s->hp);
    v->rng = r;
    v->env = be + te;
    return s->left || be > S_ || te > S_;
}

/* ================================================================ SWOOP === */
typedef struct {
    uint32_t ph[4], pn;               /* the partials' phases (1, 1.5, 2.75 x; SUB's 0.5 x); the sweep's samples left */
    float inc, pm, pr;                /* the lowest's increment, the sweep (a factor falling to 1), its step */
    float e1, k1, e2, k2;             /* the upper partials' envelopes (110, 70 ms) */
    float se, sek;                    /* the stick's envelope (from its level) and its 8 ms decay */
    dsp_bp_t bp;                      /* the stick's band */
    float dx, dy, sk, sg, gain, sub;
} kc_tom_t;
typedef char grv_kc_tom[sizeof(kc_tom_t) <= KIT_U_BYTES ? 1 : -1];

static void tom_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_tom_t *s = (kc_tom_t *)v->u.f;
    const float sr = v->sr, sw = kit_kw(n, m, 2, 0.0f, 0.6f), ring = kit_kw(n, m, 5, 0.0f, 1.5f) * 2.0f;
    const float stick = kit_kw(n, m, 4, 0.0f, 0.5f);
    float dep = 1.0f + 5.0f * sw * sw;      /* (1.12 at the default: the 9W9 toms') */
    s->ph[0] = s->ph[1] = s->ph[2] = s->ph[3] = 0x40000000u;
    float hz = fm_clampf(kit_kw(n, m, 0, 0.3f, 0.3f), 10.0f, 0.16f * sr);   /* (2.75 x under 0.45 sr) */
    dep = fm_minf(dep, 0.16f * sr / hz);
    s->inc = hz * (4294967296.0f / sr);
    s->pm = dep;
    s->pn = (uint32_t)(kit_kw(n, m, 3, 0.3f, 0.4f) * 0.001f * sr) + 1u;
    s->pr = kit_pow(1.0f / dep, 1.0f / (float)s->pn);
    v->env = 1.0f;
    v->k = kc_ramp(kit_kw(n, m, 1, 0.2f, 0.0f), sr);
    s->e1 = 0.55f * ring;
    s->e2 = 0.45f * ring;
    s->k1 = kc_ramp(110.0f, sr);
    s->k2 = kc_ramp(70.0f, sr);
    s->se = 3.0f * stick * hv;       /* (twice the module's, times the band's noise make-up below: heard) */
    s->sek = kc_ramp(8.0f * (1.0f + 3.0f * stick), sr);   /* (the module's 8 ms, longer as STICK rises: heard) */
    kit_bp_set(&s->bp, 1200.0f, 1.2f, sr);
    s->se *= 0.5f * kit_bp_gain(1200.0f, 1.2f, sr);
    s->sub = 0.55f * kit_kw(n, m, 6, 0.0f, 0.5f);   /* (in the partials' sum, as the first one's level) */
    s->dx = s->dy = 0.0f;
    kc_drive(n, m, &s->sk, &s->sg);
    s->gain = (s->sk > 0.0f ? TOM_LD : TOM_LB / (0.55f * (1.0f + ring) + s->sub + 2.0f * stick + 0.3f)) * g;
}

__attribute__((noinline)) static int kc_tom_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_tom_t *s = (kc_tom_t *)v->u.f;
    const float inc = s->inc, pr = s->pr, k = v->k, k1 = s->k1, k2 = s->k2, sek = s->sek;
    const float sk = s->sk, sg = s->sg, gain = s->gain, dr = dsp_kpow(0.99715f, v->rsh), sub = s->sub;
    float pm = s->pm, e0 = v->env, e1 = s->e1, e2 = s->e2, se = s->se, dx = s->dx, dy = s->dy;
    uint32_t i, r = v->rng;
    for (i = 0; i < n; i++) {
        float f = inc * pm, o, y;
        if (s->pn) {
            if (--s->pn)
                pm *= pr;
            else
                pm = 1.0f;
        }
        s->ph[0] += (uint32_t)f;
        s->ph[3] += (uint32_t)(0.5f * f);
        o = (kc_d20(kc_tri(s->ph[0])) + sub * kc_d20(kc_tri(s->ph[3]))) * e0;
        e0 *= k;
        if (e1 > 1e-5f) {             /* (the upper partials are the attack: skipped once under -100 dB) */
            s->ph[1] += (uint32_t)(f * 1.5f);
            s->ph[2] += (uint32_t)(f * 2.75f);
            o += kc_d20(kc_tri(s->ph[1])) * e1 + kc_d20(kc_tri(s->ph[2])) * e2;
            e1 *= k1;
            e2 *= k2;
        }
        o *= 0.55f;
        if (se > 1e-5f) {
            o += dsp_bp(&s->bp, dsp_noise(&r)) * se;
            se *= sek;
        }
        y = kc_sat(o, sk, sg);
        o = y - dx + dr * dy;         /* the 20 Hz DC block after the stage */
        dx = y, dy = o;
        out[i] += o * gain;
    }
    s->pm = pm, s->e1 = fm_flush(e1), s->e2 = fm_flush(e2), s->se = fm_flush(se), s->dx = dx, s->dy = fm_flush(dy);
    dsp_bp_flush(&s->bp);
    v->env = fm_flush(e0), v->rng = r;
    return e0 > S_ || e1 > S_;
}

/* ================================================================ STICK === */
typedef struct {
    dsp_bp_t b1, b2;                  /* the low and the high resonator */
    kc_bq_t hp;                       /* the output's high-pass */
    uint32_t imp;                     /* the strike's samples left */
    float nz, nk, g1, g2, sk, sg, gain;   /* the strike's noise and its decay, the resonators' levels */
} kc_rim_t;
typedef char grv_kc_rim[sizeof(kc_rim_t) <= KIT_U_BYTES ? 1 : -1];

static void rim_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_rim_t *s = (kc_rim_t *)v->u.f;
    const float sr = v->sr, hz = kit_kw(n, m, 0, 0.3f, 0.3f), dec = kit_kw(n, m, 1, 0.3f, 0.4f);
    const float r = 1.5f + 3.0f * kit_kw(n, m, 2, 0.15f, 0.5f), h2 = fm_minf(hz * r, 0.4f * sr);
    float q1 = fm_clampf(FM_PI * hz * dec * 0.0005f / 6.9077553f, 1.0f, 60.0f), c;   /* (DECAY 200 ms: Q 10) */
    /* (LOW and HIGH: 0 is -20 dB, never silent; 50 % is the 9W9's level) */
    float lo = 0.1f + 1.9f * kit_kw(n, m, 3, 0.0f, 0.5f), hi = 0.1f + 1.9f * kit_kw(n, m, 4, 0.0f, 0.5f);
    kit_bp_set(&s->b1, hz, q1, sr);
    kit_bp_set(&s->b2, h2, q1 * 1.1f, sr);
    s->imp = 2u >> v->rsh ? 2u >> v->rsh : 1u;
    c = (float)s->imp;
    /* the strike's peak through each resonator held where the 9W9's defaults put it, whatever TUNE and DECAY */
    {                                 /* (LOW, HIGH and NOISE evened out before the stage, so DRIVE sees one level) */
        float nz = kit_kw(n, m, 5, 0.0f, 1.0f), ev = 1.0f / ((0.2f + 0.4f * (lo + hi)) * (1.0f + 1.2f * nz));
        s->g1 = 0.18f * lo * ev / (c * s->b1.b0);
        s->g2 = 0.2f * hi * ev / (c * s->b2.b0);
        s->nz = nz * ev * (0.5f + 0.5f * hv);
    }
    s->nk = kc_ramp(8.0f, sr);   /* (NOISE rings on 4 ms past the pulse: the strike's crack, so the knob is heard) */
    v->env = 1.0f;
    v->k = kc_ramp(dec, sr);
    kc_bq_set(&s->hp, kit_kw(n, m, 6, 0.3f, 0.3f), 0.7071f, sr, 1);
    kc_drive(n, m, &s->sk, &s->sg);
    s->gain = (s->sk > 0.0f ? RIM_LD : RIM_LB) * g;
}

__attribute__((noinline)) static int kc_rim_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_rim_t *s = (kc_rim_t *)v->u.f;
    const float g1 = s->g1, g2 = s->g2, k = v->k, sk = s->sk, sg = s->sg, gain = s->gain;
    float amp = v->env;
    uint32_t i, r = v->rng;
    for (i = 0; i < n; i++) {
        float x = 0.0f, y, d = 0.0f;
        if (s->imp) {
            x = 1.0f;
            s->imp--;
        }
        if (s->nz > 1e-5f) {
            float z = dsp_noise(&r) * s->nz;
            x += z;
            d = 0.4f * z;            /* (and straight out: the crack the knob is heard by) */
            s->nz *= s->nk;
        }
        y = dsp_bp(&s->b1, x) * g1 + dsp_bp(&s->b2, x) * g2 + d;
        y = kc_sat(kc_hp(&s->hp, y * amp), sk, sg);   /* (the high-pass before the stage: bounded) */
        amp *= k;
        out[i] += y * gain;
    }
    dsp_bp_flush(&s->b1);
    dsp_bp_flush(&s->b2);
    kc_bq_flush(&s->hp);
    v->env = fm_flush(amp), v->rng = r;
    return amp > S_;
}

/* ================================================================= PUCK === */
/* the fixed filters at the voice's three rates: the click's 1.4 kHz and the impulse's 2.6 kHz one-poles, the
 * impulse's 1.35 kHz high-pass (RBJ, Q 0.707: b0, a1, a2) */
static const float PK_CLA[ENGINE_RATES] = {0.180767f, 0.328857f, 0.549567f};
static const float PK_ILA[ENGINE_RATES] = {0.309465f, 0.523162f, 0.772625f};
static const float PK_HP[ENGINE_RATES][3] = {{0.872850f, -1.729467f, 0.761932f},
                                              {0.761496f, -1.465276f, 0.580708f},
                                              {0.576015f, -0.963370f, 0.340689f}};
typedef struct {
    float ph, inc, end, pk;           /* the body's phase (cycles), its increment falling to end by pk a sample */
    float ce, ck, cz, ie, ik;         /* the click's envelope, its decay, its low-pass; the impulse's envelope, decay */
    float h1, h2, iz;                 /* the impulse's high-pass and low-pass states */
    float bz, ba, last;               /* the body's low-pass and its coefficient (TONE); the last body sample */
    float dx, dy;                     /* the DC block after the soft clip */
    float gb, gc, gi;                 /* body, click and impulse into the clip (its drive in them) */
    float dk, dg;                     /* the module's drive stage (0: none) */
    uint32_t fade;                    /* the soft onset's samples left (ATTACK under its default) */
    float fi;                         /* their step */
} kc_pk_t;
typedef char grv_kc_pk[sizeof(kc_pk_t) <= KIT_U_BYTES ? 1 : -1];

static void pk_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_pk_t *s = (kc_pk_t *)v->u.f;
    const float sr = v->sr, end = kit_kw(n, m, 0, 0.3f, 0.3f), dec = kit_kw(n, m, 1, 0.0f, 0.0f);
    /* (ATTACK and CLICK: the module's transient 0 .. 1.5, its 0.945 at 63 %) */
    const float tr = 1.5f * kit_kp(n, m, 4), ca = 0.1f + 0.75f * kit_kw(n, m, 5, 0.0f, 1.0f), drive = 0.18f;
    const float at = 0.1f + 0.5f * tr, ia = 0.1f + 0.5f * tr, sh = fm_clampf((at + ca + ia) * (1.0f / 3.0f), 0.0f, 1.5f);
    const float thud = sh * sh, pre = 1.12f + drive * 0.12f;
    float st = end * kit_exp2(kit_kw(n, m, 2, 0.0f, 0.4f) * (1.0f / 12.0f)) * (1.0f + thud * 0.28f), tone;
    s->ph = 0.8333333f;               /* (-0.33 pi: the body's start phase) */
    s->inc = fm_minf(st, 0.4f * sr) / sr;
    s->end = fm_minf(end, 0.4f * sr) / sr;
    s->pk = kc_tau(kit_kw(n, m, 3, 0.3f, 0.4f) * 0.001f, sr);
    v->env = 0.92f + thud * 0.22f + 0.08f * hv;
    v->k = kc_tau(dec * 0.001f * (1.0f / 6.9077553f), sr);
    s->ck = kc_tau(0.0020f + at * 0.0045f + ca * 0.0040f, sr);
    s->ce = (0.02f + at * 0.06f + ca * 0.28f) * hv + 0.02f;
    s->ik = kc_tau(0.0008f + ia * 0.0080f, sr);
    s->ie = (0.02f + ia * 0.55f + thud * 0.08f) * hv + 0.04f;
    tone = kit_kw(n, m, 6, 0.5f, 0.5f);   /* (widened down to 330 Hz: the body's low-pass is heard only low) */
    s->ba = kit_lp1(fm_maxf(620.0f + 580.0f * tone, 30.0f), sr);
    s->gb = (0.92f + drive * 0.10f) * pre;
    s->gc = (0.06f + ca * 0.90f) * pre;
    s->gi = (0.08f + ia * 2.20f) * pre;
    {                                 /* DRIVE: the module's stage, 0 none; the pot's 0.85 .. 12 */
        float u = kit_kp(n, m, 7);
        s->dk = u > 0.0f ? 0.85f * kit_pow(14.1176f, u) : 0.0f;
        s->dg = s->dk > 0.0f ? 1.0f / (kc_cub(fm_minf(s->dk, 1.5f)) * (1.0f + 0.06f * s->dk)) : 1.0f;
    }
    {                                 /* the soft onset: ATTACK under 120/127 of its pot fades the hit in over 20 ms */
        float soft = 1.0f - fm_clampf(tr * (127.0f / 120.0f), 0.0f, 1.0f);
        s->fade = (uint32_t)(sr * 0.020f * soft);
        s->fi = s->fade ? 1.0f / (float)s->fade : 0.0f;
    }
    v->aux = 0;
    s->last = s->bz = s->cz = s->h1 = s->h2 = s->iz = s->dx = s->dy = 0.0f;
    v->u16 = (uint16_t)(0.72f * g * 65535.0f);   /* (the level: the voice's trim, the hit's accent) */
}

__attribute__((noinline)) static int kc_pk_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_pk_t *s = (kc_pk_t *)v->u.f;
    const uint32_t rs = v->rsh < ENGINE_RATES ? v->rsh : 0u;
    const float cla = PK_CLA[rs], ila = PK_ILA[rs], b0 = PK_HP[rs][0], a1 = PK_HP[rs][1], a2 = PK_HP[rs][2];
    const float end = s->end, pk = s->pk, k = v->k, ck = s->ck, ik = s->ik, ba = s->ba, gb = s->gb, gc = s->gc;
    const float gi = s->gi, dk = s->dk, dg = s->dg, lvl = (float)v->u16 * (1.0f / 65535.0f), dr = dsp_kpow(0.995f, rs);
    float ph = s->ph, inc = s->inc, amp = v->env, ce = s->ce, ie = s->ie, cz = s->cz, h1 = s->h1, h2 = s->h2;
    float iz = s->iz, bz = s->bz, last = s->last, dx = s->dx, dy = s->dy;
    uint32_t i, r = v->rng;
    for (i = 0; i < n; i++) {
        float raw, x, y, hp;
        inc += (end - inc) * (1.0f - pk);
        ph += inc;
        ph -= ph >= 1.0f ? 1.0f : 0.0f;
        raw = dsp_sin01(ph) * amp;
        amp *= k;
        bz += ba * (raw - bz);
        cz += cla * (dsp_noise(&r) - cz);
        hp = b0 * (raw - last) + h1;  /* the impulse: the body's slope, high- then low-passed */
        h1 = -2.0f * b0 * (raw - last) - a1 * hp + h2;
        h2 = b0 * (raw - last) - a2 * hp;
        last = raw;
        iz += ila * (hp - iz);
        x = bz * gb + cz * ce * gc + iz * ie * gi;
        ce *= ck;
        ie *= ik;
        y = x - dx + dr * dy;         /* (the DC block before the soft clip, not after: bounded) */
        dx = x, dy = y;
        y = kc_cub(y);
        if (dk > 0.0f)
            y = kc_cub(dk * y) * dg;
        if (s->fade) {
            y *= 1.0f - (float)s->fade * s->fi;
            s->fade--;
        }
        out[i] += y * lvl;
    }
    s->ph = ph, s->inc = inc, s->ce = fm_flush(ce), s->ie = fm_flush(ie), s->cz = fm_flush(cz), s->h1 = fm_flush(h1);
    s->h2 = fm_flush(h2), s->iz = fm_flush(iz), s->bz = fm_flush(bz), s->last = last, s->dx = dx, s->dy = fm_flush(dy);
    v->env = fm_flush(amp), v->rng = r;
    return amp > S_ || ce > S_ || ie > S_ || fm_fabsf(dy) > S_;
}

/* ================================================================= SNIP === */
/* the fitted constants' multipliers a sample at 44.1 kHz (dsp_kpow moves them to the voice's rate): the bend's
 * 13.3 ms, the body's attack's 0.76 ms, the transient's 30 ms T60, the impact's 2.54 ms, the wires' 395 ms T60 */
#define SN_KB 0.998301f
#define SN_KA 0.970742f
#define SN_K2 0.994793f
#define SN_KI 0.991119f
#define SN_KW 0.999604f
typedef struct {
    float ph, inc, bend, bt;          /* the shell's phase, its settled increment, the bend's increment, its fall */
    float ae, e2, ie;                 /* the attack's (1 - exp), the transient, the impact (holding its level until it starts) */
    uint32_t fr, end;                 /* frames played, the drum's length */
    dsp_bp_t w1, w2;                  /* the wires' two bands */
    float lz, la, we;                 /* their low-pass and its coefficient; the wires' envelope (SNAPPY in it) */
    float gt, gk, bg, dk;             /* the gate's fade and its step; the level; DRIVE's k */
} kc_sn_t;
typedef char grv_kc_sn[sizeof(kc_sn_t) <= KIT_U_BYTES ? 1 : -1];

static void sn_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_sn_t *s = (kc_sn_t *)v->u.f;
    const float sr = v->sr, hz = kit_kw(n, m, 0, 0.3f, 0.3f), ratio = hz * (1.0f / 201.09442f);
    const float len = kit_kw(n, m, 1, 0.3f, 0.3f) * 0.001f, col = kit_kw(n, m, 3, 0.3f, 0.3f) * (1.0f / 2998.628f);
    const float full = 16323.0f / 44100.0f;
    float fade, hold, snap, body = kit_kw(n, m, 5, 0.0f, 0.5f) * 2.0f, snp = kit_kw(n, m, 6, 0.0f, 0.5f) * 2.0f;
    s->ph = 1.1711004f * (1.0f / FM_TWO_PI);
    s->inc = fm_minf(hz, 0.4f * sr) / sr;
    s->bend = 149.23143f * kit_kw(n, m, 4, 0.0f, 1.5f) * 2.0f / sr;
    s->bt = 1.0f;
    s->ae = 1.0f;
    v->env = 0.391f * body * 0.71f;   /* the shell's tone, its T60 0.243 s over the pitch's ratio */
    v->k = fm_expf(-6.9077553f * ratio / (0.243f * sr));
    s->e2 = 0.44f * snp * 0.71f * (0.55f + 0.45f * hv);
    s->ie = -0.3000014f * 0.71f * hv;
    /* the length: the decay's share of the wires' 0.37 s; past it the end is folded down, not cut (the gate) */
    fade = len < full ? fm_minf(len, full - len) : fm_minf(0.06f, len * 0.2f);
    hold = fm_maxf(len - fade, 0.0f);
    v->u16 = (uint16_t)fm_minf(hold * sr, 65535.0f);
    s->end = (uint32_t)(len * sr) + 1u;
    s->gt = 1.0f;
    s->gk = fade > 0.0f ? fm_expf(-11.05f / fm_maxf(fade * sr, 1.0f)) : 0.0f;
    s->fr = 0u;
    kc_bpq_set(&s->w1, fm_minf(2998.628f * col, 0.4f * sr), 1.2771896f, sr);
    kc_bpq_set(&s->w2, fm_minf(4596.2905f * col, 0.4f * sr), 0.30369505f, sr);
    s->la = kit_lp1(19677.396f * col, sr);
    s->lz = 0.0f;
    snap = kit_kw(n, m, 2, 0.0f, 0.4f);
    s->we = 1.28f * kit_sqrt(sr * (1.0f / 44100.0f)) * snap;
    {
        float u = kit_kp(n, m, 7);
        s->dk = u > 0.0f ? 0.85f * kit_pow(14.1176f, u) : 0.0f;
    }
    s->bg = 0.58f * g / fm_maxf(fm_maxf(0.3f, 0.64f * (0.391f * body + 0.44f * snp)), 1.0f * snap);   /* (the loudest part's top) */
}

__attribute__((noinline)) static int kc_sn_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_sn_t *s = (kc_sn_t *)v->u.f;
    const uint32_t rs = v->rsh, i0 = (uint32_t)(0.0002763f * v->sr), i1 = (uint32_t)(0.0013649f * v->sr) + 1u;
    const float kb = dsp_kpow(SN_KB, rs), ka = dsp_kpow(SN_KA, rs), k2 = dsp_kpow(SN_K2, rs), ki = dsp_kpow(SN_KI, rs);
    const float kw = dsp_kpow(SN_KW, rs), k = v->k, inc = s->inc, bend = s->bend, la = s->la;
    const float bg = s->bg, gk = s->gk, dk = s->dk, dg = dk > 0.0f ? 0.88f / kc_cub(fm_minf(dk, 1.5f)) : 1.0f;
    const float wa = 1.0f / (0.0031f * v->sr);
    const uint32_t hold = v->u16, end = s->end;
    float ph = s->ph, bt = s->bt, ae = s->ae, e1 = v->env, e2 = s->e2, ie = s->ie, lz = s->lz, we = s->we, gt = s->gt;
    uint32_t i, fr = s->fr, r = v->rng;
    for (i = 0; i < n && fr < end; i++, fr++) {
        float a = 1.0f - ae, att, y, w, p;
        att = a * a * a * (1.0f - 0.2748916f * ae);   /* ((1 - e)^3.27: the cube and the rest's first term) */
        ae *= ka;
        y = (e1 + e2) * att * dsp_sin01(ph);
        ph += inc + bend * bt;
        ph -= ph >= 1.0f ? 1.0f : 0.0f;
        bt *= kb;
        e1 *= k;
        e2 *= k2;
        if (fr >= i0 && fr < i1) {    /* the impact: a dip of 1 ms */
            y += ie;
            ie *= ki;
        }
        w = dsp_noise(&r);            /* the wires: two bands, the second taken off, then a gentle low-pass */
        w = dsp_bp(&s->w1, w) - 1.597958f * dsp_bp(&s->w2, w);
        lz += la * (w - lz);
        p = fm_minf((float)fr * wa, 1.0f);   /* (they open over 3.1 ms: 1 - (1 - p)^1.3, as (2 - p) p near enough) */
        y += lz * we * (2.0f - p) * p;
        we *= kw;
        if (fr >= hold) {             /* the gate's fold (its last 16 thousandths: to 0, and the drum ends) */
            y *= gt - 1.5881701e-5f;
            gt *= gk;
            if (gt <= 1.5881701e-5f)
                fr = end - 1u;
        }
        y *= bg;
        if (dk > 0.0f)
            y = kc_cub(dk * y) * dg;
        out[i] += y;
    }
    s->ph = ph, s->bt = fm_flush(bt), s->ae = fm_flush(ae), s->e2 = fm_flush(e2), s->ie = fm_flush(ie);
    s->lz = fm_flush(lz), s->we = fm_flush(we), s->gt = fm_flush(gt);
    s->fr = fr;
    dsp_bp_flush(&s->w1);
    dsp_bp_flush(&s->w2);
    v->env = fm_flush(e1), v->rng = r;
    return fr < end;
}

/* ================================================================= BONK === */
/* the second kit's low tom (its vendored voice's low-tom spec): a main sine gliding onto its note, a strike tone, a
 * band of noise and a focused noise strike, each on its own envelope; the spec's three quietest layers (a high noise
 * band 24 dB and a tail band 34 dB under the main noise, the main tone's 2nd and 3rd harmonics 40 dB under it) are
 * left out to fit the voice */
typedef struct {
    float ph, inc, gl, gk;            /* the main tone's phase (cycles), increment, glide (an extra increment) and its pole */
    float sp, si, se, sk;             /* the strike tone's phase, increment, envelope and pole */
    float br, nr, pr;                 /* the rises: the body's and the strike's (0.12 / 0.15 ms: one), the noise's, the snap's */
    float ne, nk, be, bk;             /* the snap's envelope and pole, the burst's */
    float ratio, sn, dk;              /* the noise corners' ratio (TUNE, TONE); SNAP; DRIVE's k */
    float z[8];                       /* the four filters' states: noise HP, LP; focused HP, LP */
} kc_bk_t;
typedef char grv_kc_bk[sizeof(kc_bk_t) <= KIT_U_BYTES ? 1 : -1];

static void bk_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_bk_t *s = (kc_bk_t *)v->u.f;
    const float sr = v->sr, hz = fm_minf(kit_kw(n, m, 0, 0.3f, 0.3f), 0.1f * sr), ratio = hz * (1.0f / 124.435f);
    const float dec = kit_kw(n, m, 1, 0.3f, 0.0f) * (1.0f / 327.6f);   /* (the spec's decay share: its T60s scaled) */
    float u;
    s->ph = 2.2826f * (1.0f / FM_TWO_PI);
    s->inc = hz / sr;
    s->gl = fm_minf(39.921f * ratio * kit_kw(n, m, 2, 0.0f, 1.0f) * 2.0f, 0.2f * sr) / sr;
    s->gk = kc_tau(kit_kw(n, m, 3, 0.3f, 0.3f) * 0.001f, sr);
    v->env = 1.0f;
    v->k = fm_expf(-6.9077553f / (0.3276f * dec * sr));
    s->sp = 0.2f * (1.0f / FM_TWO_PI);
    s->si = fm_minf(367.0f * ratio, 0.4f * sr) / sr;
    s->se = 1.05f * kit_kw(n, m, 4, 0.0f, 0.6f) * 2.0f * (0.5f + 0.5f * hv);
    s->sk = fm_expf(-6.9077553f / (fm_maxf(0.005f * dec, 0.0005f) * sr));
    s->br = s->nr = s->pr = 0.0f;
    s->ne = 1.0f;
    s->nk = fm_expf(-6.9077553f / (fm_maxf(0.012f * dec, 0.0005f) * sr));
    s->be = 1.0f;
    s->bk = fm_expf(-6.9077553f / (fm_maxf(0.080f * dec, 0.0005f) * sr));
    s->sn = kit_kw(n, m, 5, 0.0f, 0.6f) * 2.0f * hv;
    /* (the noise's level held as TONE opens its bands: a wider band is louder) */
    u = kit_kw(n, m, 6, 0.2f, 0.2f);  /* (TONE: the noise corners x 1/16 .. 16, 1 at 50 %) */
    s->ratio = ratio * kit_pow(16.0f, 2.0f * u - 1.0f);
    s->sn *= kit_pow(16.0f, -0.25f * fm_maxf(2.0f * u - 1.0f, 0.0f));
    u = kit_kp(n, m, 7);
    s->dk = u > 0.0f ? 0.85f * kit_pow(14.1176f, u) : 0.0f;
    /* (the level by the parts' tops: the body, the strike tone, the noise; x 2^-15) */
    v->u16 = (uint16_t)(fm_minf(0.82f * g / (0.8f + 0.5f * s->se + 0.4f * s->sn), 1.99f) * 32768.0f);
}

/* an RBJ low- or high-pass's b0, a1, a2 (Q 0.707) */
static void kc_bq3(float *c, float hz, float sr, int hp)
{
    kc_bq_t f;
    kc_bq_set(&f, fm_minf(hz, 0.45f * sr), 0.7071f, sr, hp);
    c[0] = f.b0, c[1] = f.a1, c[2] = f.a2;
}
GRV_INLINE float kc_run2(const float *c, float *z, float x, float sg)   /* sg: -2 a high-pass, +2 a low-pass */
{
    float y = c[0] * x + z[0];
    z[0] = sg * c[0] * x - c[1] * y + z[1];
    z[1] = c[0] * x - c[2] * y;
    return y;
}

__attribute__((noinline)) static int kc_bk_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_bk_t *s = (kc_bk_t *)v->u.f;
    const float sr = v->sr, k = v->k, gk = s->gk, sk = s->sk, nk = s->nk, bk = s->bk, sn = s->sn, dk = s->dk;
    const float dg = dk > 0.0f ? 1.0f / (kc_cub(fm_minf(dk, 1.5f)) * (1.0f + 0.06f * dk)) : 1.0f;
    const float rb = 1.0f - kc_tau(0.000135f, sr), rn = 1.0f - kc_tau(0.0015f, sr), rp = 1.0f - kc_tau(0.0004f, sr);
    const float lvl = (float)v->u16 * (1.0f / 32768.0f), inc = s->inc, si = s->si;
    float c[4][3], amp = v->env, ph = s->ph, gl = s->gl, sp = s->sp, se = s->se, br = s->br, nr = s->nr, pr = s->pr;
    float ne = s->ne, be = s->be;
    uint32_t i, r = v->rng;
    kc_bq3(c[0], 300.0f * s->ratio, sr, 1);   /* (the corners each block: they follow TUNE and TONE, no room to keep them) */
    kc_bq3(c[1], 3000.0f * s->ratio, sr, 0);
    kc_bq3(c[2], 700.0f * s->ratio, sr, 1);
    kc_bq3(c[3], 1100.0f * s->ratio, sr, 0);
    for (i = 0; i < n; i++) {
        float w = dsp_noise(&r), lo, fo, y, snap;
        ph += inc + gl;
        ph -= ph >= 1.0f ? 1.0f : 0.0f;
        sp += si;
        sp -= sp >= 1.0f ? 1.0f : 0.0f;
        br += (1.0f - br) * rb;
        nr += (1.0f - nr) * rn;
        pr += (1.0f - pr) * rp;
        lo = kc_run2(c[1], s->z + 2, kc_run2(c[0], s->z, w, -2.0f), 2.0f);
        fo = kc_run2(c[3], s->z + 6, kc_run2(c[2], s->z + 4, w, -2.0f), 2.0f);
        snap = pr * ne;
        y = (dsp_sin01(ph) * amp + dsp_sin01(sp) * se) * br + (lo * (0.5f * snap + 0.03f * nr * be) + fo * 1.1f * snap) * sn;
        amp *= k;
        gl *= gk;
        se *= sk;
        ne *= nk;
        be *= bk;
        y *= 0.8f * lvl;
        if (dk > 0.0f)
            y = kc_cub(dk * y) * dg;
        out[i] += y;
    }
    for (i = 0; i < 8u; i++)
        s->z[i] = fm_flush(s->z[i]);
    s->ph = ph, s->gl = fm_flush(gl), s->sp = sp, s->se = fm_flush(se), s->br = br, s->nr = nr, s->pr = pr;
    s->ne = fm_flush(ne), s->be = fm_flush(be);
    v->env = fm_flush(amp), v->rng = r;
    return amp > S_ || se > S_;
}

/* ======================================================= the third kit (BLOOM .. PALM) ===
 * A modified port of 8W8's circuits through fm1-x0x's C port of them: the trigger's pulse shaper, the
 * bridged-T resonators in their delta form, the op-amp rails and each circuit's constants, moved to the voice's
 * rate (the 44.1 kHz poles as powers, the corners from sr), the noise from the KIT's generator. The kit's hats (a
 * six-square metal bank under banks of filters) need more than a voice: theirs is a shared block (0.5.9, CHICK and
 * SWISH below); its cymbal is not here. */

/* the trigger pulse through the high shelf and the diode that holds its negative swing at one drop (PulseShaper) */
GRV_INLINE float k8_shaper(float *st, float gate, float a)
{
    float v;
    if (gate == 0.0f && *st == 0.0f)
        return 0.0f;                  /* (the pulse over and the shelf settled: most of a hit) */
    *st = gate + a * (*st - gate);
    if (gate == 0.0f && fm_fabsf(*st) < 1e-20f)
        *st = 0.0f;                   /* (8W8 carries a -400 dB tail here) */
    v = (gate - *st) + 4.489016237e-02f * *st;
    if (v < 0.0f)
        v = 0.71f * (fm_expf(v > -20.0f ? v : -20.0f) - 1.0f);
    return v;
}
#define K8_SH_A 7.140810433e-01f      /* the shelf's pole a sample at 44.1 kHz */

/* a constant-peak band-pass with its denominator as its distance from (1 - z^-1)^2 (low corners keep their digits) */
typedef struct { float b0, e1, e2, z1, z2; } k8_bp_t;
/* (out of line: the render's retune calls it; its maths stays out of the loops the flash pass must leave alone) */
__attribute__((noinline)) static void k8_bp_set(k8_bp_t *f, float hz, float q, float sr)
{
    float w, s, sh, al, inv;
    hz = fm_clampf(hz, 20.0f, 0.4f * sr);
    q = fm_clampf(q, 0.3f, 60.0f);
    w = FM_TWO_PI * hz / sr;
    s = fm_sinf(w);
    sh = fm_sinf(0.5f * w);
    al = s / (2.0f * q);
    inv = 1.0f / (1.0f + al);
    f->b0 = al * inv;
    f->e1 = (2.0f * al + 4.0f * sh * sh) * inv;
    f->e2 = -2.0f * al * inv;
}
GRV_INLINE float k8_bp(k8_bp_t *f, float x)
{
    float bx = f->b0 * x, y = bx + f->z1;
    f->z1 = (y + y + f->z2) - f->e1 * y;
    f->z2 = (-bx - y) - f->e2 * y;
    return y;
}
static void k8_flush(k8_bp_t *f) { f->z1 = fm_flush(f->z1), f->z2 = fm_flush(f->z2); }
/* the second-order Butterworth high-pass (prewarped) in the same form: b0 is n0 (n1 = -2 n0, n2 = n0) */
__attribute__((noinline)) static void k8_hp_set(k8_bp_t *f, float hz, float sr)
{
    float c = fm_tanf(FM_PI * fm_minf(hz, 0.45f * sr) / sr), c2 = c * c, s2c = c * 1.41421356f;
    float a0 = 1.0f / (1.0f + s2c + c2);
    f->b0 = a0;
    f->e1 = 2.0f * a0 * (s2c + 2.0f * c2);
    f->e2 = -2.0f * s2c * a0;
}
GRV_INLINE float k8_hp(k8_bp_t *f, float x)
{
    float y = f->b0 * x + f->z1;
    f->z1 = (-2.0f * f->b0 * x + (y + y + f->z2)) - f->e1 * y;
    f->z2 = (f->b0 * x - y) - f->e2 * y;
    return y;
}
/* the op-amp's rail: rail tanh(v / rail), tanh as its [3/2] Pade (within 2 % to 3, then the rail: one divide, no exp
 * a sample; fastmath's tanh took two thirds of a voice here) */
GRV_INLINE float k8_rail(float v, float rail, float ir)
{
    float x = fm_clampf(v * ir, -3.0f, 3.0f), z = x * x;
    if (z < 0.0225f)                  /* (under 0.15 of the rail, most samples: linear, within 0.75 %) */
        return v;
    return rail * x * (27.0f + z) / (27.0f + 9.0f * z);
}
/* the trigger's voltage: 4 V for a soft hit to 7.3 V at full (8W8's velocity line) */
static float k8_volts(float hv) { return 4.0f + 3.3f * fm_clampf((hv - 0.45f) * (1.0f / 0.55f), 0.0f, 1.0f); }
/* the trigger's 1 ms in samples (44 at 44.1 kHz) */
static uint32_t k8_pulse(float sr) { return (uint32_t)(0.001f * sr + 0.5f); }
static float k8_dk(const engine_note_t *n, uint32_t m)
{
    float u = kit_kp(n, m, kit_params(m) - 1u);   /* (DRIVE: the last knob) */
    return u > 0.0f ? 0.85f * kit_pow(14.1176f, u) : 0.0f;
}
/* the kit's output guard: a hit over 0.7 bends into 0.95, which only a few corners of the knobs reach (the defaults sit
 * under it: they play as they are); a runaway's block, not a sound */
GRV_INLINE float k8_guard(float y)
{
    float a = fm_fabsf(y), t;
    if (a <= 0.7f)
        return y;
    t = (a - 0.7f) * 4.0f;
    t = 0.7f + 0.25f * t / (1.0f + t);
    return y < 0.0f ? -t : t;
}
GRV_INLINE float k8_dg(float dk) { return dk > 0.0f ? 1.0f / (kc_cub(fm_minf(dk, 1.5f)) * (1.0f + 0.06f * dk)) : 1.0f; }
/* a voice ends 400 samples (at 44.1 kHz) under -90 dB of the circuit's scale, its pulse over (8W8's QUIET) */
GRV_INLINE int k8_quiet(kit_voice_t *v, float o, float thr)
{
    if (o > thr || o < -thr)
        v->u16 = 0;
    else if (v->u16 < 65535u)
        v->u16++;
    return v->u16 <= (400u >> v->rsh);
}
#define K8_BD_L 1.2f                 /* the output levels (each default hit near 0.75, every end under full scale) */
#define K8_SD_L 0.6f
#define K8_CP_L 2.4f
#define K8_CB_L 3.0f
#define K8_TM_L 8.3f

/* ================================================================ BLOOM === */
typedef struct {
    float f0, loop, fwd, trim, atk, ae, volts, fb;   /* the tune, the loop's gain, the forward gain and its trim, ATTACK */
    float tc, tz, dz, sigh, shp, bend, click, dk, lvl, cb;   /* TONE's pole and state, the DC block, the sigh, the shaper;
                                                          * cb: the resonator's level held over TUNE */
    k8_bp_t bt;                       /* the bridged T */
    uint32_t gate, age;               /* the pulse's samples left; samples to the next coefficients */
} kc_b8_t;
typedef char grv_kc_b8[sizeof(kc_b8_t) <= KIT_U_BYTES ? 1 : -1];

static void b8_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_b8_t *s = (kc_b8_t *)v->u.f;
    const float sr = v->sr, k = fm_clampf(kit_kw(n, m, 1, 0.0f, 0.0f), 0.0f, 1.0f);
    float w, vr, t_hz;
    s->f0 = fm_clampf(kit_kw(n, m, 0, 0.3f, 0.3f), 20.0f, fm_minf(400.0f, 0.1f * sr));
    w = FM_TWO_PI * s->f0;            /* the forward gain 1 + R167 / (2 Reff), Reff = 1 / (w^2 R167 C41 C42) */
    s->fwd = 1.0f + w * w * 1.125e-4f;
    s->trim = 1.210321549e+01f / s->fwd;
    vr = 500.0e3f * (k * 0.999f + 0.001f);
    s->loop = vr / (47.0e3f + vr);
    s->atk = kit_kw(n, m, 3, 0.0f, 0.0f);
    s->volts = k8_volts(hv);
    t_hz = 300.0f * kit_pow(20.0f, kit_kw(n, m, 2, 0.3f, 0.0f));
    s->tc = 1.0f - fm_expf(-FM_TWO_PI * fm_minf(t_hz, 0.45f * sr) / sr);
    s->bend = 0.16f * kit_kw(n, m, 4, 0.0f, 0.6f) * 2.0f;
    s->click = 0.16f;
    s->gate = k8_pulse(sr);
    s->ae = 1.0f;
    s->age = 0;
    k8_bp_set(&s->bt, s->f0, 2.356f, sr);
    s->dk = k8_dk(n, m);
    s->cb = kit_pow(58.27f / s->f0, 0.8f);
    s->lvl = K8_BD_L * 0.2964f * 1.522f * s->trim * g;
}

__attribute__((noinline)) static int kc_b8_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_b8_t *s = (kc_b8_t *)v->u.f;
    const float sr = v->sr, sa = dsp_kpow(K8_SH_A, v->rsh), ak = kc_tau(0.006f, sr), sc = dsp_c1(0.0016f, v->rsh);
    const float dc = dsp_c1(0.0009f, v->rsh), dg = k8_dg(s->dk), lvl = s->lvl, tc = s->tc;
    const uint32_t every = 16u >> v->rsh;
    float shp = s->shp, fb = s->fb, tz = s->tz, dz = s->dz, ae = s->ae, sigh = s->sigh;
    int alive = 1;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float gate = 0.0f, vp, x, y, o;
        if (s->gate) {
            gate = s->volts;
            s->gate--;
        }
        vp = k8_shaper(&shp, gate, sa);
        ae = ae < 1e-6f ? 0.0f : ae * ak;
        sigh += (fm_fabsf(fb) * (1.0f / 1.35f) - sigh) * sc;
        if (!s->age--) {              /* the bridged T retuned: the level's sigh, the strike's lift */
            float lift = 1.0f + 2.0f * s->atk * ae;
            s->age = every - 1u;
            k8_bp_set(&s->bt, s->f0 * (1.0f + s->bend * fm_minf(sigh, 1.0f)) * lift, 2.356f * lift, sr);
        }
        x = vp * s->fwd + s->loop * k8_rail(fb, 12.0f, 1.0f / 12.0f);
        y = k8_bp(&s->bt, x);
        fb = y;
        tz += ((y * s->cb + vp * s->atk * s->click) - tz) * tc;
        dz += (tz - dz) * dc;
        o = (tz - dz) * lvl;
        alive = k8_quiet(v, o, S_) || s->gate;
        o = k8_guard(o);
        if (s->dk > 0.0f)
            o = kc_cub(s->dk * o) * dg;
        out[i] += o;
    }
    if (!(fb > -1e4f && fb < 1e4f))  /* (8W8's reset of a voice gone wild, once a block: not in the loop's chain) */
        fb = tz = dz = 0.0f, s->bt.z1 = s->bt.z2 = 0.0f;
    s->shp = fm_flush(shp), s->fb = fm_flush(fb), s->tz = fm_flush(tz), s->dz = fm_flush(dz), s->ae = ae, s->sigh = sigh;
    k8_flush(&s->bt);
    return alive;
}

/* ================================================================= SHOT === */
typedef struct {
    float shp, m1, m2, volts;         /* the shaper; the shells' mix (TONE, BODY in it); the pulse's voltage */
    k8_bp_t b1, b2, nh, oh;           /* the two shells, the noise's high-pass, the output's 30 Hz high-pass */
    float dk, lvl;
} kc_s8_t;
typedef char grv_kc_s8[sizeof(kc_s8_t) <= KIT_U_BYTES ? 1 : -1];

static void s8_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_s8_t *s = (kc_s8_t *)v->u.f;
    const float sr = v->sr, r = fm_clampf(kit_kw(n, m, 0, 0.3f, 0.3f) * (1.0f / 173.3336385f), 0.05f, 8.0f);
    const float dq = 0.35f + 1.15f * fm_clampf(kit_kw(n, m, 1, 0.0f, 0.0f), 0.0f, 1.0f);
    const float t = fm_clampf(kit_kw(n, m, 3, 0.0f, 0.0f), 0.0f, 1.0f) * (0.5f * FM_PI);
    const float body = 0.1f + 1.9f * kit_kw(n, m, 5, 0.0f, 0.6f), snp = kit_kw(n, m, 2, 0.0f, 0.4f);   /* (BODY 0: -20 dB) */
    k8_bp_set(&s->b1, 173.3336385f * r, 17.3629084f * dq, sr);
    k8_bp_set(&s->b2, 335.9763482f * r, 10.66003582f * dq, sr);
    s->m1 = fm_sinf(0.5f * FM_PI - t) * 603.9411765f;
    s->m2 = fm_sinf(t) * 228.2727273f;
    s->volts = k8_volts(hv);
    s->shp = 0.0f;
    v->env = snp * s->volts * 0.25f * 1.4908f;   /* the noise's VCA, its level in it */
    v->k = fm_expf(-1.0f / (0.075f * dq / (0.35f + 1.15f * 0.850393713f) * sr));
    v->aux = (uint8_t)k8_pulse(sr);
    k8_hp_set(&s->nh, kit_kw(n, m, 4, 0.3f, 0.3f), sr);
    k8_hp_set(&s->oh, 30.0f, sr);
    s->dk = k8_dk(n, m);
    s->lvl = K8_SD_L * 0.1953f * g / (0.55f + 0.3f * body + 0.15f * snp);
    s->m1 *= body, s->m2 *= body;    /* (BODY: the shells' level, the module's at 50 %) */
}

__attribute__((noinline)) static int kc_s8_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_s8_t *s = (kc_s8_t *)v->u.f;
    const float sa = dsp_kpow(K8_SH_A, v->rsh), dg = k8_dg(s->dk), lvl = s->lvl, k = v->k, m1 = s->m1, m2 = s->m2;
    float shp = s->shp, ne = v->env;
    uint32_t i, r = v->rng;
    int alive = 1;
    for (i = 0; i < n; i++) {
        float gate = 0.0f, vp, sh, w, o;
        if (v->aux) {
            gate = s->volts;
            v->aux--;
        }
        vp = k8_shaper(&shp, gate, sa);
        sh = k8_bp(&s->b1, vp) * m1 + k8_bp(&s->b2, vp) * m2;
        sh = k8_rail(sh, 40.0f, 1.0f / 40.0f) * 0.1491f;
        ne *= k;
        w = dsp_noise(&r);
        o = k8_hp(&s->oh, sh + k8_hp(&s->nh, (w > 0.0f ? w : 0.0f) * ne)) * lvl;
        alive = k8_quiet(v, o, S_) || v->aux;
        o = k8_guard(o);
        if (s->dk > 0.0f)
            o = kc_cub(s->dk * o) * dg;
        out[i] += o;
    }
    s->shp = fm_flush(shp);
    k8_flush(&s->b1), k8_flush(&s->b2), k8_flush(&s->nh), k8_flush(&s->oh);
    v->env = fm_flush(ne), v->rng = r;
    return alive;
}

/* ================================================================ CROWD === */
typedef struct {
    float tooth, main, floor, md, fd, tail;   /* the hands' tooth, the main hand's envelope, the room's floor */
    k8_bp_t bp, hp;                   /* the clap's band and its high-pass */
    uint32_t gap, fired, count, age, open, rising;
    float dk, lvl;
} kc_c8_t;
typedef char grv_kc_c8[sizeof(kc_c8_t) <= KIT_U_BYTES ? 1 : -1];

static void c8_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_c8_t *s = (kc_c8_t *)v->u.f;
    const float sr = v->sr, dd = fm_clampf(kit_kw(n, m, 1, 0.3f, 0.0f) * (1.0f / 330.0f), 0.05f, 6.0f);
    int32_t c = kit_raw(n, 3);
    float hpf;
    k8_bp_set(&s->bp, kit_kw(n, m, 0, 0.3f, 0.3f), kit_kp(n, m, 4), sr);
    k8_hp_set(&s->hp, kit_kw(n, m, 6, 0.3f, 0.3f), sr);
    s->md = fm_expf(-1.0f / (0.0385f * dd * sr));
    s->fd = fm_expf(-1.0f / (0.330f * dd * sr));
    s->gap = (uint32_t)(kit_kw(n, m, 2, 0.3f, 0.3f) * 0.001f * sr + 0.5f) + 1u;
    s->count = (uint32_t)(c < 1 ? 1 : c > 6 ? 6 : c);
    s->tooth = 0.8f * (0.6f + 0.4f * hv);
    s->fired = 1u;
    s->age = 0u;
    s->open = (uint32_t)(((float)s->count - 0.2f) * (float)s->gap);   /* (the main hand 0.8 of a gap after the last) */
    s->rising = 1u;
    s->main = s->floor = 0.0f;
    s->tail = 0.030f * kit_kw(n, m, 5, 0.0f, 1.0f) * 2.0f;
    hpf = kit_kw(n, m, 6, 0.3f, 0.3f);
    s->dk = k8_dk(n, m);
    s->lvl = K8_CP_L * 3.964f * 0.62f * g * fm_clampf(kit_bp_gain(kit_kw(n, m, 0, 0.3f, 0.3f), kit_kp(n, m, 4), sr)
                                                        * (1.0f / 5.0f), 0.3f, 3.0f) / (1.0f + 6.0f * s->tail)
             * kit_pow(fm_minf(hpf * (1.0f / 720.0f), 1.0f), 0.35f)   /* (a lower HPF lets more through) */
             * fm_minf(fm_maxf(hpf / kit_kw(n, m, 0, 0.3f, 0.3f), 1.0f), 6.0f);   /* (a band under it: made up) */
    v->env = 1.0f;
}

__attribute__((noinline)) static int kc_c8_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_c8_t *s = (kc_c8_t *)v->u.f;
    const float td = dsp_kpow(9.949736221e-01f, v->rsh), atk = dsp_c1(7.530084766e-03f, v->rsh), md = s->md, fd = s->fd;
    const float dg = k8_dg(s->dk), lvl = s->lvl, t0 = s->tooth > 0.0f && s->fired == 1u ? s->tooth : 0.8f;
    float tooth = s->tooth, main = s->main, fl = s->floor;
    uint32_t i, r = v->rng;
    int alive = 1;
    for (i = 0; i < n; i++) {
        float w, y;
        if (s->fired < s->count && s->age >= s->fired * s->gap) {
            tooth = t0;
            s->fired++;
        }
        if (s->age == s->open) {
            s->rising = 2u;
            fl = s->tail;
        }
        s->age++;
        y = tooth + main + fl;
        tooth *= td;
        if (s->rising == 2u) {
            main += (1.0f - main) * atk;
            if (main > 0.98f)
                s->rising = 0u;
        } else {
            main *= md;
        }
        fl *= fd;
        w = dsp_noise(&r);
        y = k8_hp(&s->hp, k8_bp(&s->bp, (w > 0.0f ? w : 0.0f) * y)) * lvl;
        alive = k8_quiet(v, y, S_) || s->age <= s->open + 8u;
        y = k8_guard(y);
        if (s->dk > 0.0f)
            y = kc_cub(s->dk * y) * dg;
        out[i] += y;
    }
    s->tooth = fm_flush(tooth), s->main = fm_flush(main), s->floor = fm_flush(fl);
    k8_flush(&s->bp), k8_flush(&s->hp);
    v->rng = r;
    return alive;
}

/* ================================================================= DONK === */
/* the two squares the cowbell takes from the metal bank (its 5th and 6th: 803 and 542 Hz), each with the bank's slow
 * drift and the jitter it draws at every wrap; 2.5 V squares, their sum halved */
typedef struct {
    uint32_t ph[2], inc[2];           /* the squares' 32-bit phases and steps */
    float dr[2], jm[2];               /* their drift and this cycle's jitter */
    k8_bp_t bp;                       /* the band */
    float az, ay, bz, by, hz, hy;     /* the edge's two 1.4 kHz high-passes, the output's 200 Hz one (states) */
    float clank, body, bd, edge, dk, lvl;
} kc_k8_t;
typedef char grv_kc_k8[sizeof(kc_k8_t) <= KIT_U_BYTES ? 1 : -1];

static void k8c_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_k8_t *s = (kc_k8_t *)v->u.f;
    const float sr = v->sr, hz = fm_minf(kit_kw(n, m, 0, 0.3f, 0.3f), 0.3f * sr), r = hz * (1.0f / 803.1f);
    const float t = kit_kw(n, m, 1, 0.3f, 0.0f) * 0.001f, a = k8_volts(hv) * 0.125f;
    float lo = fm_minf(541.7f * r * kit_exp2(kit_kp(n, m, 6) * (1.0f / 12.0f)), 0.3f * sr);
    s->inc[0] = (uint32_t)(hz / sr * 4294967296.0f);
    s->inc[1] = (uint32_t)(lo / sr * 4294967296.0f);
    s->ph[0] = 0u, s->ph[1] = 0x40000000u;
    {
        const float fc = kit_kw(n, m, 3, 0.0f, 0.0f) * r, q = fm_minf(kit_kp(n, m, 4), 12.0f);
        float top, gx = 0.0f, f[2], x;
        uint32_t j;
        k8_bp_set(&s->bp, fc, q, sr);
        s->clank = 0.77f * a * kit_kw(n, m, 2, 0.0f, 0.0f) * 2.0f;
        s->body = 0.23f * a;
        s->bd = fm_expf(-1.0f / (t * sr));
        s->edge = 0.55f * kit_kw(n, m, 5, 0.0f, 0.6f) * 2.0f;
        s->dk = k8_dk(n, m);
        /* the level by the shaper's top, sv + 2 sv^2: the band's passing of the squares (their fundamentals, 1.6 V
         * each, by its response there; their upper harmonics a fixed share) and the edge's spikes (twice a step) */
        f[0] = hz, f[1] = lo;
        for (j = 0; j < 2u; j++) {
            x = q * (f[j] / fc - fc / f[j]);
            gx += 1.6f * kit_rsqrt(1.0f + x * x);
        }
        top = (gx + 3.0f / q + 5.0f * s->edge) * (s->clank + s->body);
        s->lvl = K8_CB_L * g / (1.9f * (top + 2.0f * top * top));
    }
    v->aux = 0;
}

__attribute__((noinline)) static int kc_k8_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_k8_t *s = (kc_k8_t *)v->u.f;
    const float sr = v->sr, cd = dsp_kpow(9.984894263e-01f, v->rsh), a14 = fm_expf(-FM_TWO_PI * 1400.0f / sr);
    const float a2 = fm_expf(-FM_TWO_PI * 200.0f / sr), dg = k8_dg(s->dk), lvl = s->lvl, edge = s->edge, bd = s->bd;
    float clank = s->clank, body = s->body, az = s->az, ay = s->ay, bz = s->bz, by = s->by, hz = s->hz, hy = s->hy;
    uint32_t i, j, r = v->rng;
    int alive = 1;
    for (i = 0; i < n; i++) {
        float pair = 0.0f, x, sv, y, env;
        if (!v->aux--) {              /* the bank's drift, every 256 samples at 44.1 kHz */
            v->aux = (uint8_t)((256u >> v->rsh) - 1u);
            for (j = 0; j < 2u; j++)
                s->dr[j] = (s->dr[j] + 2.5e-4f * dsp_noise(&r)) * 0.98f;
        }
        for (j = 0; j < 2u; j++) {
            uint32_t old = s->ph[j], dt = s->inc[j];
            float f = s->dr[j] + s->jm[j] + s->dr[j] * s->jm[j];
            s->ph[j] = old + dt + (uint32_t)(int32_t)((float)dt * f);
            if (s->ph[j] < old)       /* a wrap: the next cycle's jitter */
                s->jm[j] = 0.0052f * dsp_noise(&r);
            pair += s->ph[j] < 2060725309u ? 1.25f : -1.25f;   /* (2.5 V squares, the pair halved; duty 0.4798) */
        }
        x = k8_bp(&s->bp, pair);
        env = clank + body;
        clank *= cd;
        body *= bd;
        ay = a14 * (ay + pair - az), az = pair;
        by = a14 * (by + ay - bz), bz = ay;
        sv = (x + edge * by) * env;
        sv = sv + 2.0f * sv * sv;
        hy = a2 * (hy + sv * 1.9f - hz), hz = sv * 1.9f;
        y = hy * lvl;
        alive = k8_quiet(v, y, S_) || env > 1e-4f;
        y = k8_guard(y);
        if (s->dk > 0.0f)
            y = kc_cub(s->dk * y) * dg;
        out[i] += y;
    }
    s->clank = fm_flush(clank), s->body = fm_flush(body), s->az = az, s->ay = fm_flush(ay), s->bz = bz;
    s->by = fm_flush(by), s->hz = hz, s->hy = fm_flush(hy);
    k8_flush(&s->bp);
    v->rng = r;
    return alive;
}

/* ======================================================== PLUNK, PALM === */
typedef struct {
    float f0, loop, volts, fwd, pe, ske, slc, slz, stc, stz, fb, dz, shp;
    k8_bp_t bt;
    uint32_t gate, age;
    float pd, sg, kg, dk, lvl;        /* PITCH's depth, STRIKE's and SKIN's levels */
} kc_t8_t;
typedef char grv_kc_t8[sizeof(kc_t8_t) <= KIT_U_BYTES ? 1 : -1];

static void t8_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    kc_t8_t *s = (kc_t8_t *)v->u.f;
    const int conga = m == DRUM_PALM;
    const float sr = v->sr, ring = kit_kw(n, m, 1, 0.3f, 0.0f) * 0.001f, tone = kit_kw(n, m, 5, 0.4f, 0.4f);
    float gl, c2f, ton = kit_pow(4.0f, 2.0f * tone - 1.0f);   /* (TONE: the strike's corner x 0.25 .. 4) */
    s->f0 = fm_clampf(kit_kw(n, m, 0, 0.3f, 0.3f), 20.0f, 0.2f * sr);
    gl = 1.0f - 15.85726294f / (s->f0 * fm_maxf(ring, 0.02f));   /* (ln 100 Q / pi over f0 t: the ring in the loop) */
    s->loop = fm_clampf(gl, 0.0f, 0.993f);
    s->volts = k8_volts(hv);
    s->gate = k8_pulse(sr);
    s->pe = 1.0f;
    s->kg = 0.095f * (conga ? 1.0f : 2.0f) * kit_kw(n, m, 3, 0.0f, 0.6f) * (conga ? 2.0f : 1.0f);
    s->ske = s->kg > 0.0f ? 1.0f : 0.0f;
    c2f = 1.0f - fm_expf(-FM_TWO_PI * fm_minf(2.0f * s->f0, 0.45f * sr) / sr);
    s->slc = c2f;
    s->stc = 1.0f - fm_expf(-FM_TWO_PI * fm_minf((conga ? 2.0f * s->f0 : 90.0f) * ton, 0.45f * sr) / sr);
    s->fwd = conga ? kit_pow(120.0f / s->f0, 0.90f) * 6.7f : kit_pow(120.0f / s->f0, 0.224f) * 9.2f;
    s->pd = (conga ? 0.03f : 0.085f) * kit_kw(n, m, 2, 0.0f, 1.0f) * 2.0f;
    s->sg = 4.0f * (conga ? 0.8f : 1.0f) * (0.1f + 1.9f * kit_kw(n, m, 4, 0.0f, 0.3f));   /* (0: -20 dB) */
    /* (the strike's energy held over TONE and PULSE: its low-pass passes more as it opens, a longer pulse more) */
    s->sg *= 1.0f / ton;
    if (!conga)                       /* (a tom tuned up rings its strike's low-pass louder) */
        s->sg *= kit_rsqrt(fm_maxf(s->f0 * (1.0f / 135.27f), 1.0f));
    s->age = 0u;
    k8_bp_set(&s->bt, s->f0, 10.81763729f, sr);
    s->dk = k8_dk(n, m);
    s->lvl = K8_TM_L * (conga ? 0.3437f : 0.4199f) * g / (0.5f + s->sg + 4.0f * s->kg);
}

__attribute__((noinline)) static int kc_t8_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_t8_t *s = (kc_t8_t *)v->u.f;
    const float sr = v->sr, sa = dsp_kpow(K8_SH_A, v->rsh), pc = kc_tau(0.045f, sr), kc = kc_tau(0.012f, sr);
    const float dc = dsp_c1(0.0009f, v->rsh), dg = k8_dg(s->dk), lvl = s->lvl, sg = s->sg, kg = s->kg;
    const uint32_t every = 16u >> v->rsh;
    float shp = s->shp, fb = s->fb, dz = s->dz, pe = s->pe, ske = s->ske, slz = s->slz, stz = s->stz;
    uint32_t i, r = v->rng;
    int alive = 1;
    for (i = 0; i < n; i++) {
        float gate = 0.0f, st, sk = 0.0f, x, y, o;
        if (s->gate) {
            gate = s->volts;
            s->gate--;
        }
        st = k8_shaper(&shp, gate, sa) * sg;
        stz += (st - stz) * s->stc;
        if (ske > 1e-5f) {            /* the head's noise, for 12 ms */
            slz += (dsp_noise(&r) * ske * kg * s->volts - slz) * s->slc;
            sk = slz;
            ske *= kc;
        }
        pe = pe < 1e-5f ? 0.0f : pe * pc;
        if (pe > 0.0f && !s->age--) {   /* (the bend over: the resonator stays where it settled) */
            s->age = every - 1u;
            k8_bp_set(&s->bt, s->f0 * (1.0f + s->pd * pe), 10.81763729f, sr);
        }
        x = stz + sk + s->loop * k8_rail(fb, 12.0f, 1.0f / 12.0f);
        y = k8_bp(&s->bt, x);
        fb = y;
        o = y * s->fwd;
        dz += (o - dz) * dc;
        o = (o - dz) * lvl;
        alive = k8_quiet(v, o, S_) || s->gate;
        o = k8_guard(o);
        if (s->dk > 0.0f)
            o = kc_cub(s->dk * o) * dg;
        out[i] += o;
    }
    if (!(fb > -1e4f && fb < 1e4f))  /* (8W8's reset of a voice gone wild, once a block: not in the loop's chain) */
        fb = dz = 0.0f, s->bt.z1 = s->bt.z2 = 0.0f;
    s->shp = fm_flush(shp), s->fb = fm_flush(fb), s->dz = fm_flush(dz), s->pe = pe, s->ske = fm_flush(ske);
    s->slz = fm_flush(slz), s->stz = fm_flush(stz);
    k8_flush(&s->bt);
    v->rng = r;
    return alive;
}

/* ============================================================ SNICK, FIZZ (0.5.9) ===
 * The first kit's hats are a recording in the module, not a circuit (its sampled cymbals: ER-99's, as 9W9 ships them):
 * one hit (kit_hat_smp.c, 8-bit mu-law in flash, its first 395 ms: tools/gen_hat_sample.py), read at TUNE's rate with a linear step
 * between samples, under the module's envelope (an exponential to -100 dB over DECAY; the closed hat is the same
 * recording with a short DECAY, as the module's is). Changed so that every knob is heard: TONE (a one-pole mixed in
 * or taken out), START, HOLD; DRIVE through the family's cubic. Levels: the recording's peak into about 0.6. */
#define H9_L 0.62f                    /* the level a default accented hit peaks near (over the recording's peak) */

typedef struct {
    uint32_t pos, step, end, hold;    /* the place in the recording and its step (16.16), its last sample, HOLD left */
    float lz, lc, ta, tb;             /* TONE: a one-pole low-pass, and the mix of the input and it */
    float on, ok;                     /* START's onset (a 0.5 ms rise into a later place: no click) */
    float dk, dg, lvl, tg;            /* (tg: TONE's make-up, into lvl) */
} kc_h9_t;
typedef char grv_kc_h9[sizeof(kc_h9_t) <= KIT_U_BYTES ? 1 : -1];

/* a mu-law byte back to int16 units (G.711's expansion: a few integer steps, where a 512 B table took flash) */
GRV_INLINE float kc_mu(uint32_t u)
{
    int32_t x;
    u = ~u & 0xFFu;
    x = (int32_t)((((u & 0x0Fu) << 3) + 0x84u) << ((u >> 4) & 7u)) - 0x84;
    return (float)(u & 0x80u ? -x : x);
}

/* the hit's peak as it will play (in the recording's units, of 32768): the recording's window peaks (KCI_HH_ENV) under
 * the envelope where the playback meets them (from START, at its rate, after HOLD), so a short DECAY or a late START
 * is made up to the level a default hit has (by 18 dB at most: the recording's hiss is never brought up as a hit) */
__attribute__((noinline)) static float h9_peak(const kc_h9_t *s, float k, float rate)
{
    const float lk = fm_log2f(k), from = (float)(s->pos >> 16), ir = 1.0f / rate, hold = (float)s->hold;
    float best = -30.0f;
    uint32_t w;
    for (w = 0; w < KCI_HH_ENV_N; w++) {
        const float f = (float)((w + 1u) * KCI_HH_ENV_W);   /* (the window's end: its peak is reached by then) */
        float t, e;
        if (f <= from)
            continue;
        t = fm_maxf((f - (float)KCI_HH_ENV_W - from) * ir - hold, 0.0f);
        e = (float)KCI_HH_ENV[w] * 0.125f + t * lk;
        best = e > best ? e : best;
    }
    return fm_maxf(kit_exp2(best) * 32768.0f, 0.125f * KCI_HH_PEAK);   /* (in the recording's units) */
}

static void h9_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g)
{
    kc_h9_t *s = (kc_h9_t *)v->u.f;
    const float sr = v->sr, tone = kit_kp(n, m, 2), start = kit_kp(n, m, 3), hold = kit_kp(n, m, 4);
    /* (a sample a frame at the full rate, as the modules play it: at TUNE 0 the read stays on the samples, no
     * interpolation's dulling; the 44.1 kHz recording 0.04 % sharp) */
    const float rate = fm_clampf(kit_exp2(kit_kp(n, m, 0) * (1.0f / 12.0f)), 0.125f, 8.0f) * (ENGINE_SR[0] / sr);
    float d;
    s->step = (uint32_t)(rate * 65536.0f + 0.5f);
    s->pos = (uint32_t)(start * start * 0.6f * (float)KCI_HH_LEN) << 16;   /* (START squared: into its first 60 %) */
    s->end = (KCI_HH_LEN - 1u) << 16;
    s->hold = (uint32_t)(hold * hold * 0.25f * sr);   /* (HOLD: up to 250 ms) */
    v->env = 1.0f;
    v->k = kc_ramp(kit_kp(n, m, 1), sr);
    s->on = start > 0.0f ? 0.0f : 1.0f;
    s->ok = 1.0f - kc_tau(0.0005f, sr);
    if (tone < 0.5f) {                /* darker: a 1.5 kHz low-pass mixed in, all of it at 0 */
        d = (0.5f - tone) * 2.0f;
        s->lc = 1.0f - fm_expf(-FM_TWO_PI * 1500.0f / sr);
        s->ta = 1.0f - d, s->tb = d;
    } else {                          /* thinner: take out lows, with a lower corner on a lowered track */
        d = (tone - 0.5f) * 2.0f;
        s->lc = 1.0f - fm_expf(-FM_TWO_PI * fm_minf(5000.0f, 0.13f * sr) / sr);
        s->ta = 1.0f, s->tb = -d;
    }
    s->lz = 0.0f;
    s->tg = 1.0f / (1.0f - (tone < 0.5f ? 0.6f : 0.5f) * d);   /* (the level held over TONE, roughly: + 8 dB dark, + 6 thin) */
    s->dk = k8_dk(n, m);
    s->dg = k8_dg(s->dk);
    s->lvl = (m == DRUM_SNICK ? 0.95f : 0.85f) * H9_L * g * s->tg / h9_peak(s, v->k, rate);   /* (the module's 0.95, 0.85) */
}

__attribute__((noinline)) static int kc_h9_run(kit_voice_t *v, float *out, uint32_t n)
{
    kc_h9_t *s = (kc_h9_t *)v->u.f;
    const uint32_t step = s->step, end = s->end;
    const float k = v->k, lc = s->lc, ta = s->ta, tb = s->tb, ok = s->ok, dk = s->dk, dg = s->dg, lvl = s->lvl;
    uint32_t i, pos = s->pos, hold = s->hold;
    float env = v->env, lz = s->lz, on = s->on;
    for (i = 0; i < n && pos < end; i++) {
        const uint32_t j = pos >> 16;
        const float a = kc_mu(KCI_HH[j]), b = kc_mu(KCI_HH[j + 1u]);
        float x = a + (b - a) * (float)(pos & 0xFFFFu) * (1.0f / 65536.0f), y;
        pos += step;
        lz += (x - lz) * lc;
        y = (ta * x + tb * lz) * (env * on * lvl);
        on += (1.0f - on) * ok;
        if (hold)
            hold--;
        else
            env *= k;
        y = k8_guard(y);
        if (dk > 0.0f)
            y = kc_cub(dk * y) * dg;
        out[i] += y;
    }
    s->pos = pos, s->hold = hold, s->lz = fm_flush(lz), s->on = on;
    v->env = fm_flush(env);
    return env > S_ && pos < end;
}

/* =========================================================== CHICK, SWISH (0.5.9) ===
 * A modified port of 8W8's hats (its metal bank and hat circuit) through fm1-x0x's C port of them (drum808.c
 * d8_bank_t, bank_*, d8_hat_t, hat_init / hat_trigger / hat_choke / hat_tick), and r10.beat's port of that (its
 * CHICK and SWISH: the same knobs, the same names): a bank of six Schmitt squares (the module's measured
 * frequencies, duty 0.4798, two-sample band-limited edges, a bounded drift every 256 samples, a jitter at every
 * cycle), the circuit's two differentiators, the diode-gated envelope (a swing VCA's knee), the junk wall (two
 * Sallen-Key high-passes), the flattening poles and the 200 Hz coupling at the output. A voice runs a bank of its
 * own, started at the module's staggered phases plus a draw of the hit's (the module's bank never stops: no two
 * hits alike).
 *
 * Their state (about 200 bytes past what the KIT's 104-byte voice holds) is in a shared block (KC_H8_BLOCKS of them,
 * static: the KIT's tracks render on one core, pool.c VPOOL_CLASS_KIT), lent at the note-on and given back at the
 * hit's end. With none free the hit takes, in this order: one whose voice the pool has ended or reused, one of its
 * own track's (the hit has just choked it: every hat is in choke group 1), the one lent longest ago. A voice whose
 * block was taken plays out its last sample on a 1.5 ms fall (no step, no click) and ends.
 *
 * The cheaper maths for the FM-1 (each the same circuit; the measured difference to the source is in DESIGN):
 * DRIVE through the family's cubic (no tanh); the Sallen-Key high-passes in the 5-coefficient form whose numerator
 * is folded (n1 = -2 n0, n2 = n0: two multiplies fewer); the edge test as two wrapped compares (after Optimist,
 * a fork of fm1-x0x: one per edge); the KIT's one-word noise in place of the module's three-word generator; the
 * open hat's linear discharge as a running subtraction; every set-time constant in plain float (no float-float);
 * the output's guard (k8_guard) in place of r10.beat's knee. */
static const float K8_OSC[6] = {206.1f, 368.2f, 305.9f, 521.0f, 803.1f, 541.7f};
#define K8_DUTY 2060725309u           /* phase < 0.4798 */
#define K8_VON 0.5899f                /* the diode's forward drop */
#define KC_H8_BLOCKS 2u               /* the shared blocks (SRAM: about 210 B each) */
static const float H8_L[2] = {0.0035f, 0.067f};   /* (CHICK SWISH: each default accented hit near 0.6 into DRIVE) */
/* the output's level after DRIVE, 5 dB down (0.5.10, r10 on a 22 kHz project: "way too loud at their default 100, i
 * turned it down to 6"; most of that was the differences' rate bug, h8_on; the rest puts them among the other
 * families' hats). DRIVE's input keeps H8_L, so it bites as it did */
#define KC_H8_OUT 0.5623f

typedef struct {                      /* a block: the bank and the hat's filters */
    uint32_t ph[6], inc[6], dt[6];    /* the squares' phases, their steps at the tune, with the drift and jitter */
    float dr[6], jm[6];               /* their drift and this cycle's jitter */
    uint32_t dcnt;                    /* samples to the next drift */
    float h1, h2, bz1, bz2, dz, dy;   /* the differentiators (BODY's leaks), the 200 Hz coupling */
    k8_bp_t ska, skb;                 /* the junk wall */
    float lp[5];                      /* the flattening poles (the closed hat one, the open five) */
} kc_h8b_t;

typedef struct {                      /* a voice: its block, its envelope and constants */
    uint8_t slot, open;               /* the block + 1 (0: none); SWISH */
    uint16_t gen;                     /* the block's generation when lent */
    float lvl, dk, dg, lo;            /* the level, DRIVE, the last sample out (a taken block's fall) */
    float e, et, eu, ed;              /* CHICK: the envelope, its target, rise, fall; SWISH: the level, target, rise, step */
    uint32_t lhold, quiet;            /* SWISH's plateau left; samples in a row under the quiet line */
    float lpc, out, diff, bdc, dca;   /* the poles' coefficient, the output's scale, the differences', BODY's, 200 Hz */
} kc_h8v_t;
typedef char grv_kc_h8v[sizeof(kc_h8v_t) <= KIT_U_BYTES ? 1 : -1];

static kc_h8b_t kc_h8m[KC_H8_BLOCKS];
static struct {
    const kit_voice_t *own;           /* the voice lent it */
    uint32_t born;                    /* when (kc_h8_clk) */
    uint16_t gen;
    uint8_t busy, trk;                /* lent; its voice's track + 1 */
} kc_h8l[KC_H8_BLOCKS];
static uint32_t kc_h8_clk;

void kci_reset(void)
{
    uint32_t i;
    for (i = 0; i < KC_H8_BLOCKS; i++)
        kc_h8l[i].busy = 0, kc_h8l[i].own = 0;
    kc_h8_clk = 0;
}

static int kc_h8_mine(const kit_voice_t *v, uint32_t i)   /* the voice still holds block i */
{
    const kc_h8v_t *h = (const kc_h8v_t *)v->u.f;
    return (v->model == DRUM_CHICK || v->model == DRUM_SWISH) && h->slot == i + 1u && h->gen == kc_h8l[i].gen;
}

/* a block for voice v of track trk (+ 1), zeroed */
static kc_h8b_t *kc_h8_take(kit_voice_t *v, kc_h8v_t *h, uint32_t trk)
{
    uint32_t i, best = KC_H8_BLOCKS, rank = 4u;
    uint8_t *b;
    for (i = 0; i < KC_H8_BLOCKS; i++) {
        /* 0 free, 1 its voice gone (ended by the pool, or its memory a new note's), 2 its track's (choked by this
         * hit), 3 another's: the lowest rank, then the one lent first */
        const uint32_t r = !kc_h8l[i].busy ? 0u : !kc_h8l[i].own || !kc_h8_mine(kc_h8l[i].own, i) ? 1u
                         : trk && kc_h8l[i].trk == trk ? 2u : 3u;
        if (r < rank || (r == rank && kc_h8l[i].born < kc_h8l[best].born))
            best = i, rank = r;
    }
    b = (uint8_t *)&kc_h8m[best];
    for (i = 0; i < (uint32_t)sizeof kc_h8m[0]; i++)
        b[i] = 0;
    kc_h8l[best].gen = (uint16_t)(kc_h8l[best].gen + 1u ? kc_h8l[best].gen + 1u : 1u);
    kc_h8l[best].busy = 1, kc_h8l[best].own = v, kc_h8l[best].trk = (uint8_t)trk, kc_h8l[best].born = ++kc_h8_clk;
    h->slot = (uint8_t)(best + 1u), h->gen = kc_h8l[best].gen;
    return &kc_h8m[best];
}

/* the Sallen-Key high-pass (RBJ with its Q, unity gain) in k8_hp's form */
__attribute__((noinline)) static void k8_sk_set(k8_bp_t *f, float hz, float q, float sr)
{
    float w = FM_TWO_PI * fm_clampf(hz, 10.0f, 0.45f * sr) / sr, s = fm_sinf(w), sh = fm_sinf(0.5f * w);
    float al = s / (2.0f * q), inv = 1.0f / (1.0f + al);
    f->b0 = (2.0f - 2.0f * sh * sh) * 0.5f * inv;
    f->e1 = (2.0f * al + 4.0f * sh * sh) * inv;
    f->e2 = -2.0f * al * inv;
}
GRV_INLINE float k8_knee(float e)     /* the swing VCA's diode, knee 1.2 */
{
    float over = e - K8_VON;
    if (over <= 0.0f)
        return 0.0f;
    if (over < 1.2f)
        return over * over * (1.0f / 2.4f);
    return over - 0.6f;
}
/* the two-sample polyBLEP edge correction on 32-bit phases (out of line: an edge is a sample in hundreds) */
__attribute__((noinline)) static float k8_blep(uint32_t t, uint32_t dt)
{
    float x;
    uint32_t r;
    if (t < dt) {
        x = (float)t / (float)dt;
        return x + x - x * x - 1.0f;
    }
    r = 0u - t;
    if (t != 0u && r < dt) {
        x = -(float)r / (float)dt;
        return x * x + x + x + 1.0f;
    }
    return 0.0f;
}
/* a square's step with its drift and this cycle's jitter (made again only when either changes: out of line) */
__attribute__((noinline)) static uint32_t k8_dt(const kc_h8b_t *s, uint32_t i)
{
    const float f = s->dr[i] + s->jm[i] + s->dr[i] * s->jm[i];
    return s->inc[i] + (uint32_t)(int32_t)((float)s->inc[i] * f);
}

static void h8_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g)
{
    kc_h8v_t *h = (kc_h8v_t *)v->u.f;
    kc_h8b_t *s = kc_h8_take(v, h, n->rsv[0]);
    const uint32_t open = m == DRUM_SWISH;
    const float sr = v->sr, ratio = fm_clampf(kit_exp2(kit_kp(n, m, 0) * (1.0f / 12.0f)), 0.25f, 4.0f);
    const float t = kit_kp(n, m, 1) * 0.001f;
    const float tone = kit_pow(open ? 2.0f : 6.0f, 2.0f * kit_kp(n, m, 2) - 1.0f);   /* (x 1/6 .. 6 on the closed hat's
                                                                                     * one pole: r10.beat's x 0.5 .. 2 was
                                                                                     * subtle under 5 dB) */
    /* Scale the high-pass pair together before it runs into Nyquist. Keep
     * room above the closed hat's TONE midpoint for its bright settings. */
    const float band = v->rsh == 2u ? 0.45f : v->rsh == 1u ? 0.80f : 1.0f;
    const float wall = band * kit_pow(2.0f, 2.0f * kit_kp(n, m, 3) - 1.0f);
    const float res = kit_pow(4.0f, 2.0f * kit_kp(n, m, 4) - 1.0f);
    const float tt = fm_maxf(t, 0.02f), body = kit_kp(n, m, 6);
    uint32_t i, r = v->rng;
    for (i = 0; i < 6u; i++) {
        s->inc[i] = (uint32_t)(fm_minf(K8_OSC[i] * ratio, 0.45f * sr) / sr * 4294967296.0f);
        (void)dsp_noise(&r);
        s->ph[i] = 0x40000000u * i + r;
        s->dt[i] = s->inc[i];
    }
    v->rng = r;
    h->open = (uint8_t)open;
    if (!open) {
        k8_sk_set(&s->ska, 5200.0f * wall, 1.6f * res, sr);
        k8_sk_set(&s->skb, 2700.0f * wall, 0.75f, sr);
        h->et = 4.0f, h->e = 0.0f;    /* (the module's 8 V x 0.5: velocity is the chain's gain) */
        h->eu = fm_expf(-1.0f / (kit_kp(n, m, 5) * 0.001f * sr));
        h->ed = fm_expf(-1.0f / ((tt * 0.5f) * sr));
    } else {                          /* C62: a charge, a plateau (HOLD), a linear discharge */
        const float hold = 0.6f * kit_kp(n, m, 5);
        k8_sk_set(&s->ska, 6200.0f * wall, 0.9f * res, sr);
        k8_sk_set(&s->skb, 5200.0f * wall, 0.8f, sr);
        h->et = 4.0f, h->e = 0.0f;
        h->eu = 1.0f - fm_expf(-1.0f / (0.006f * sr));
        h->lhold = (uint32_t)(hold * tt * sr);
        h->ed = h->et / (fm_maxf(1.0f - hold, 0.2f) * tt * sr);
    }
    h->lpc = 1.0f - fm_expf(-FM_TWO_PI * fm_minf((open ? 5900.0f : 10500.0f) * tone * band, 0.45f * sr) / sr);
    h->out = open ? 5.0f : 8.0f;
    {   /* (two differences: the same slopes at any rate. A difference grows with the step between samples, so each
         * is scaled by sr / 44.1 kHz; until 0.5.10 by its inverse: 24 dB too loud at 22 kHz, 48 at 11, the guard
         * squashing it) */
        const float rr = sr * (1.0f / 44100.0f);
        h->diff = 30.0f * rr * rr;
    }
    h->bdc = body > 0.0f ? fm_expf(-FM_TWO_PI * 9000.0f * kit_pow(0.1f, body) / sr) : 0.0f;
    h->dca = fm_expf(-FM_TWO_PI * 200.0f / sr);
    h->quiet = 0u, h->lo = 0.0f;
    kc_drive(n, m, &h->dk, &h->dg);
    if (h->dk > 0.0f)                 /* (KC_H8_OUT after DRIVE: its input as before) */
        h->dk *= 1.0f / KC_H8_OUT, h->dg *= KC_H8_OUT;
    {   /* (the level held over TONE: the poles' passing of the metal's middle, 7 kHz, against the default's; else TONE's
         * dark end is 20 dB quieter on the open hat's five. The closed hat's one pole made up half: its TONE then
         * still darkens and quietens a little, as a knob a player hears) */
        const float f0 = open ? 5900.0f : 10500.0f, fc = fm_minf(f0 * tone, 0.45f * sr / band);
        const float np = open ? 5.0f : 1.0f;
        const float now = 1.0f + 49e6f / (fc * fc), def = 1.0f + 49e6f / (f0 * f0);   /* (|H|^-2 of one pole at 7 kHz) */
        /* The two differences and the anti-aliased bank lose much more top end
         * on CHICK than SWISH. Match each to its full-rate hit before DRIVE.
         * Keep the slope scaling above intact, including BODY at its extremes. */
        static const float level[2][ENGINE_RATES] = {{1.0f, 2.4f, 9.0f}, {1.0f, 1.3f, 3.5f}};
        h->lvl = H8_L[open] * KC_H8_OUT * g * kit_pow(now / def, open ? 0.5f * np : 0.25f) * level[open][v->rsh];
    }
}

/* the bank's drift, every 256 samples at 44.1 kHz */
__attribute__((noinline)) static void kc_h8_drift(kc_h8b_t *s, uint32_t per, uint32_t *r)
{
    uint32_t k;
    s->dcnt = per;
#ifdef __clang__
#pragma clang loop unroll(disable)    /* (once in 256 samples: its flash, not its speed) */
#endif
    for (k = 0; k < 6u; k++) {
        s->dr[k] = (s->dr[k] + 2.5e-4f * dsp_noise(r)) * 0.98f;
        s->dt[k] = k8_dt(s, k);
    }
}
/* the bank into bus, n samples on (no drift among them): square by square, each phase and step in registers (after
 * Optimist, as fm1-x0x's bank_run: the same squares, the edges' corrections and the jitter at each wrap) */
__attribute__((noinline)) static void kc_h8_bank(kc_h8b_t *s, float *bus, uint32_t n, uint32_t *r)
{
    uint32_t k, i;
    for (k = 0; k < 6u; k++) {
        uint32_t ph = s->ph[k], dt = s->dt[k];
        for (i = 0; i < n; i++) {
            const uint32_t old = ph, pd = (ph = old + dt) - K8_DUTY;
            float q = ph < K8_DUTY ? 2.5f : -2.5f;
            if (ph + dt < dt + dt || pd + dt < dt + dt) {   /* (within a step of an edge: rare) */
                q += 2.5f * (k8_blep(ph, dt) - k8_blep(pd, dt));
                if (ph < old) {       /* a wrap: the next cycle's jitter */
                    s->jm[k] = 0.0052f * dsp_noise(r);
                    dt = k8_dt(s, k);
                }
            }
            bus[i] += q;
        }
        s->ph[k] = ph, s->dt[k] = dt;
    }
}

__attribute__((noinline)) static int kc_h8_span(kit_voice_t *v, float *out, uint32_t n)   /* n <= GROOVE_CTL */
{
    kc_h8v_t *h = (kc_h8v_t *)v->u.f;
    const uint32_t b = (uint32_t)h->slot - 1u;
    kc_h8b_t *s;
    uint32_t i, r = v->rng, done = 0;
    if (!h->slot || b >= KC_H8_BLOCKS || !kc_h8l[b].busy || kc_h8l[b].gen != h->gen) {
        /* its block lent on: the last sample falls away over 1.5 ms */
        const float tk = kc_tau(0.0015f, v->sr);
        float lo = h->lo;
        if (lo < 1e-5f && lo > -1e-5f) {
            h->lo = 0.0f, h->slot = 0;
            return 0;
        }
        for (i = 0; i < n; i++) {
            out[i] += lo;
            lo *= tk;
        }
        h->lo = fm_flush(lo), h->slot = 0;
        return lo > 1e-5f || lo < -1e-5f;
    }
    s = &kc_h8m[b];
    {
        const uint32_t per = 256u >> v->rsh, qn = 400u >> v->rsh, open = h->open;
        const float lvl = h->lvl, dk = h->dk, dg = h->dg, lpc = h->lpc, sc = h->out, diff = h->diff, bdc = h->bdc;
        const float dca = h->dca, eu = h->eu, ed = h->ed;
        float e = h->e, et = h->et, y = h->lo;
        uint32_t lhold = h->lhold, quiet = h->quiet;
        float bus[GROOVE_CTL];        /* (n <= GROOVE_CTL: the pool's chunk) */
        uint32_t seg;
        for (i = 0; i < n; i++)
            bus[i] = 0.0f;
        /* the bank up to the next drift, then (n <= GROOVE_CTL <= 256 >> rsh: once at most) the rest after it */
        if (!s->dcnt)
            kc_h8_drift(s, per, &r);
        seg = n < s->dcnt ? n : s->dcnt;
        kc_h8_bank(s, bus, seg, &r);
        s->dcnt -= seg;
        if (seg < n) {
            kc_h8_drift(s, per, &r);
            kc_h8_bank(s, bus + seg, n - seg, &r);
            s->dcnt -= n - seg;
        }
        {
            float h1 = s->h1, h2 = s->h2, bz1 = s->bz1, bz2 = s->bz2, dz = s->dz, dy = s->dy;
            float l0 = s->lp[0], l1 = s->lp[1], l2 = s->lp[2], l3 = s->lp[3], l4 = s->lp[4];
            k8_bp_t fa = s->ska, fb = s->skb;
            for (i = 0; i < n; i++) {
                float sum = bus[i] * (1.0f / 21.0f), t1, hp, g, sv;   /* (the six through their 120 k legs into
                                                                     * the 1 k bus) */
                t1 = sum - h1;
                h1 = sum;
                if (bdc > 0.0f) {     /* BODY: the sections leak (a corner in the band, not above it) */
                    t1 = (bz1 = bdc * bz1 + t1);
                    hp = (bz2 = bdc * bz2 + (t1 - h2)) * diff;
                } else {
                    hp = (t1 - h2) * diff;
                }
                h2 = t1;
                if (!open) {
                    if (et > 0.0f) {
                        e = et + (e - et) * eu;
                        if (e >= et * 0.995f)
                            et = 0.0f;
                    } else {
                        e *= ed;
                    }
                    g = k8_knee(e);
                } else {
                    g = k8_knee(e);   /* (the level before this sample's move, as the module's) */
                    if (et > 0.0f) {
                        e += (et - e) * eu;
                        if (e > et * 0.99f)
                            et = 0.0f;
                    } else if (lhold) {
                        lhold--;
                    } else if (e > 0.0f) {
                        e -= ed;
                        if (e < 0.0f)
                            e = 0.0f;
                    }
                }
                sv = k8_hp(&fb, k8_hp(&fa, hp * g));
                l0 += (sv - l0) * lpc;
                sv = l0;
                if (open) {           /* (the open hat's four more poles) */
                    l1 += (sv - l1) * lpc;
                    l2 += (l1 - l2) * lpc;
                    l3 += (l2 - l3) * lpc;
                    l4 += (l3 - l4) * lpc;
                    sv = l4;
                }
                dy = dca * (dy + sv * sc - dz), dz = sv * sc;
                y = dy;
                if (y > 3.2e-5f || y < -3.2e-5f)
                    quiet = 0u;
                else if (++quiet > qn && (open ? e <= 0.0f && !lhold && et <= 0.0f : et <= 0.0f && e < K8_VON))
                    done = 1;         /* (the closed hat's gate shut: the module waits for half the drop, past a sound) */
                y = k8_guard(y * lvl);
                if (dk > 0.0f)
                    y = kc_cub(dk * y) * dg;
                out[i] += y;
                if (done)
                    break;
            }
            k8_flush(&fa), k8_flush(&fb);
            s->ska = fa, s->skb = fb;
            s->lp[0] = fm_flush(l0), s->lp[1] = fm_flush(l1), s->lp[2] = fm_flush(l2), s->lp[3] = fm_flush(l3);
            s->lp[4] = fm_flush(l4);
            s->h1 = h1, s->h2 = h2, s->bz1 = fm_flush(bz1), s->bz2 = fm_flush(bz2), s->dz = dz, s->dy = fm_flush(dy);
        }
        h->e = fm_flush(e), h->et = et, h->lhold = lhold, h->quiet = quiet, h->lo = y;
    }
    v->rng = r;
    if (done) {                       /* the hit's end: its block back */
        kc_h8l[b].busy = 0, kc_h8l[b].own = 0;
        h->slot = 0, h->lo = 0.0f;
        return 0;
    }
    return 1;
}

/* (the pool's chunks are GROOVE_CTL at most: a longer call, a tool's, in those) */
static int kc_h8_run(kit_voice_t *v, float *out, uint32_t n)
{
    uint32_t i, m;
    for (i = 0; i < n; i += m) {
        m = n - i < GROOVE_CTL ? n - i : GROOVE_CTL;
        if (!kc_h8_span(v, out + i, m))
            return 0;
    }
    return 1;
}

float kit_decay_ms(uint32_t model, float u)
{
    u = fm_clampf(u, 0.0f, 1.0f);
    return model == DRUM_BLOOM ? 120.0f + 1000.0f * u * fm_sqrtf(u) : 150.0f + 350.0f * u;
}

/* ---- the family's entry points (kit.c) ---- */
void kci_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv)
{
    switch (m) {
    case DRUM_PUNCH: bd_on(v, n, m, g, hv); break;
    case DRUM_BITE: sd_on(v, n, m, g, hv); break;
    case DRUM_SLAP: cp_on(v, n, m, g, hv); break;
    case DRUM_SWOOP: tom_on(v, n, m, g, hv); break;
    case DRUM_STICK: rim_on(v, n, m, g, hv); break;
    case DRUM_PUCK: pk_on(v, n, m, g, hv); break;
    case DRUM_SNIP: sn_on(v, n, m, g, hv); break;
    case DRUM_BONK: bk_on(v, n, m, g, hv); break;
    case DRUM_BLOOM: b8_on(v, n, m, g, hv); break;
    case DRUM_SHOT: s8_on(v, n, m, g, hv); break;
    case DRUM_CROWD: c8_on(v, n, m, g, hv); break;
    case DRUM_DONK: k8c_on(v, n, m, g, hv); break;
    case DRUM_SNICK: case DRUM_FIZZ: h9_on(v, n, m, g); break;
    case DRUM_CHICK: case DRUM_SWISH: h8_on(v, n, m, g); break;
    default: t8_on(v, n, m, g, hv); break;   /* PLUNK, PALM */
    }
}

int kci_run(kit_voice_t *v, float *out, uint32_t n)
{
    switch (v->model) {
    case DRUM_PUNCH: return kc_bd_run(v, out, n);
    case DRUM_BITE: return kc_sd_run(v, out, n);
    case DRUM_SLAP: return kc_cp_run(v, out, n);
    case DRUM_SWOOP: return kc_tom_run(v, out, n);
    case DRUM_STICK: return kc_rim_run(v, out, n);
    case DRUM_PUCK: return kc_pk_run(v, out, n);
    case DRUM_SNIP: return kc_sn_run(v, out, n);
    case DRUM_BONK: return kc_bk_run(v, out, n);
    case DRUM_BLOOM: return kc_b8_run(v, out, n);
    case DRUM_SHOT: return kc_s8_run(v, out, n);
    case DRUM_CROWD: return kc_c8_run(v, out, n);
    case DRUM_DONK: return kc_k8_run(v, out, n);
    case DRUM_SNICK: case DRUM_FIZZ: return kc_h9_run(v, out, n);
    case DRUM_CHICK: case DRUM_SWISH: return kc_h8_run(v, out, n);
    default: return kc_t8_run(v, out, n);
    }
}
