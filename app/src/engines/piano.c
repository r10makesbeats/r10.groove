/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The PIANO engine (piano.h). A voice is up to twelve damped rotating phasors in its slot (z *= r e^jw), the output
 * the sum of their imaginary parts (each starts at 0: the strike's own shape, no click). The strike sets each one's
 * level (the hammer's place on the string, the felt's low-pass, TONE's tilt, the soundboard's low end) and its
 * rotation; after that the render only turns them, two at a time (a pass of two keeps its eight values in the
 * chip's sixteen registers: 17 instructions a frame; a pass of four spilled to 57), straight into the output once the
 * onset is over. Live modes are kept packed at the front: one under -100 dB is
 * dropped, the last taking its place.
 *
 * A note-on calls one sine and one cosine: the partials' rotations are the first one's powers (a complex multiply
 * each), turned on by the stiffness's small angle (a short series), each brought back to unit length by a Newton
 * step and shrunk by its decay (a series too: the exponent is tiny). */
#include "piano.h"
#include "dsp_kit.h"
#include "../voice/chain.h"
#include "../voice/gmath.h"

#define PN_NM PIANO_MODES
#define PN_MAX_SLOTS 8u
/* a mode's source: partial 0 .. 9 of the note's list, the twin of partial 0 .. 2, the case's two thumps */
enum { PN_TWIN = 10, PN_THUMP = 13, PN_SRCS = 15 };
#define PN_NP 10u

typedef struct {
    uint32_t gen;
    uint8_t slot, live, gate, nm;     /* nm: live modes */
    uint8_t rsh, j0, rsv[2];          /* the voice's rate; the list's first partial (1: the bottom's inaudible first
                                       * partial is left out for one higher up) */
    uint8_t src[PN_NM];               /* each live mode's source */
    float f0, B;                      /* the first partial (Hz), the string's inharmonicity */
    float key, cents;                 /* the key played (after OCT), its own offset (AGE) */
    float dcent;                      /* the twins' detune (cents) */
    float at, ka;                     /* the onset (0 -> 1) and its one-pole coefficient */
    float relt, ped;                  /* the damper's T60 (ms), PEDAL: as the key goes up */
    uint32_t rng;                     /* the mechanism's noise: a burst through a two-pole low-pass */
    float ne, nke, ng, z1, z2, g, r2, a1;
} pn_t;

typedef char grv_pn_fits[sizeof(pn_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

/* the partials a strike an eighth of the way along leaves (8 and 16 are its nodes), and each one's share of it:
 * sin(k pi / 8) / k */
static const uint8_t PN_K[PN_NP + 1u] = {1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12};
static const float PN_STRIKE[13] = {0.0f,      0.38268f,  0.35355f,  0.30796f,  0.25000f,  0.18478f, 0.11785f,
                                    0.05467f,  0.0f,      -0.04252f, -0.07071f, -0.08399f, -0.08333f};
static const float PN_LOG2K[13] = {0.0f,    0.0f,    1.0f, 1.5850f, 2.0f,    2.3219f, 2.5850f,
                                   2.8074f, 3.0f, 3.1699f, 3.3219f, 3.4594f, 3.5850f};
/* the instrument by register, an anchor an octave from A0 (log2 of each; between them a straight line in the
 * log, past A7 the last line carried on to C8):
 *   B     the inharmonicity:          6e-4  4e-4  2e-4  2.5e-4  6.5e-4  1.9e-3  6e-3  1.5e-2
 *   T60   the first partial's, s:     8     7     5     4       2.4     1.8     1.3   0.7
 * Both from the two uprights measured (docs/DESIGN.md § Engines, tools/piano_timbre.py) */
static const float PN_LB[8] = {-10.7027f, -11.2877f, -12.2877f, -11.9658f, -10.5873f, -9.0398f, -7.3808f, -6.0589f};
static const float PN_LT[8] = {3.0f, 2.8074f, 2.3219f, 2.0f, 1.2630f, 0.8480f, 0.3785f, -0.5146f};
static const float PN_TH_HZ[2] = {105.0f, 235.0f};   /* the case's knock: two short low modes .. */
static const float PN_TH_X[2] = {62.8f, 98.7f};      /* .. ln 1000 over their T60 (110 and 70 ms) .. */
static const float PN_TH_LV[2] = {0.29f, 0.17f};     /* .. and their level at HAMMER 100 %, a full strike */

#define PN_PEAK 0.60f                 /* the strings' ceiling for a voice .. */
#define PN_FULL 0.97f                 /* .. and the voice's with the thump and the noise on top */
#define PN_RMS 0.30f                  /* .. and their level where the ceiling is not reached */
#define PN_BODY_HZ 170.0f             /* under this the soundboard gives less and less (12 dB an octave) */
#define PN_TOP 0.43f                  /* modes over this share of the voice's rate are left out */

const param_def_t PIANO_PARAMS[PIANO_NPARAMS] = {
    {"FELT", 0, 100, 70, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},       /* bare hammers .. the practice felt */
    {"TONE", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* close and dark .. open */
    {"DECAY", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},       /* x0.4 .. x2.5 every ring */
    {"STRIKE", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},      /* the hammer's place: the end .. the middle */
    {"AGE", 0, 100, 25, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* the unisons and the keys drifting out */
    {"HAMMER", 0, 100, 50, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},      /* the knock and felt noise of the strike */
    {"PEDAL", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},       /* the damper and key noise of the note-off */
    {"VEL", 0, 100, 70, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* how much velocity opens the felt */
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
};

const engine_start_t PIANO_START[PIANO_NSTART] = {{PID_AENV + CH_REL, 80}};   /* (raw 80: 517 ms) */
/* RELEASE until 0.5.0, the damper at note-off (T60 150 ms in the middle at its default): the amp REL is the release
 * now, the damper this time scaled by it against the start's 517 ms (engine.h engine_rel_q); an old project's value
 * is read through this (core.c) */
const param_def_t PIANO_DAMP_OLD = {"RELEASE", 0, 127, 39, PF_MS, PC_EXP, 0, 0, 0, 25.0f, 8651.5f};

/* the slots (shared by every PIANO voice: the class in voice/pool.c ENG_CLASS keeps its tracks on one core). gen
 * counts note-ons, clock render calls */
static piano_slot_t *grv_pn_slot;
static uint32_t grv_pn_n, grv_pn_clock, grv_pn_gen;

void piano_attach(void *mem, uint32_t bytes)
{
    uint32_t i;
    grv_pn_slot = (piano_slot_t *)mem;
    grv_pn_n = mem ? bytes / PIANO_SLOT_BYTES : 0u;
    if (grv_pn_n > PN_MAX_SLOTS)
        grv_pn_n = PN_MAX_SLOTS;
    grv_pn_clock = grv_pn_gen = 0;
    for (i = 0; i < grv_pn_n; i++)
        grv_pn_slot[i].gen = grv_pn_slot[i].stamp = 0;
}

uint32_t piano_slots(void) { return grv_pn_n; }

void piano_register(void) { params_register(PG_ENGINE, ENG_PIANO, PIANO_PARAMS, PIANO_NPARAMS); }

static float fpar(const engine_note_t *n, uint32_t id)
{
    return params_physf(&PIANO_PARAMS[id],
                        n->getf ? n->getf(n->ctx, PID_ENGINE + id) : (float)n->get(n->ctx, PID_ENGINE + id));
}
static __attribute__((noinline)) float ipar(const engine_note_t *n, uint32_t id)
{
    return params_phys(&PIANO_PARAMS[id], params_clamp(&PIANO_PARAMS[id], n->get(n->ctx, PID_ENGINE + id)));
}

/* a widened knob (0.2.23): x as it always was at its default d, then on to bot at x = 0 and top at x = 1 (quadratics
 * that keep the default's slope): the default sounds as before, the range reaches much further both ways (bot = 0,
 * top = 1: that side as it was) */
static __attribute__((noinline)) float kw2(float x, float d, float bot, float top)
{
    float u = x - d;
    if (u > 0.0f)
        return d + u * (1.0f + ((top - d) / (1.0f - d) - 1.0f) / (1.0f - d) * u);
    if (u < 0.0f && d > 0.0f)
        return d + u * (1.0f - ((d - bot) / d - 1.0f) / d * u);
    return x;
}

static piano_slot_t *slot_of(const pn_t *v)
{
    if (!v->live || v->slot >= grv_pn_n || grv_pn_slot[v->slot].gen != v->gen)
        return 0;
    return &grv_pn_slot[v->slot];
}

uint32_t piano_voice_modes(const void *vv)
{
    const pn_t *v = (const pn_t *)vv;
    return slot_of(v) ? v->nm : 0u;
}

/* a slot for a new note: a free one; else one no voice has rendered for a while (its voice was ended by the pool:
 * nobody tells the engine), the stalest; else the oldest note's */
static __attribute__((noinline)) uint32_t slot_pick(void)
{
    uint32_t i, stale = PN_MAX_SLOTS, old = 0;
    for (i = 0; i < grv_pn_n; i++) {
        const piano_slot_t *S = &grv_pn_slot[i];
        if (!S->stamp)
            return i;
        if (grv_pn_clock - S->stamp > 64u
            && (stale == PN_MAX_SLOTS || grv_pn_clock - S->stamp > grv_pn_clock - grv_pn_slot[stale].stamp))
            stale = i;
        if (grv_pn_gen - S->gen > grv_pn_gen - grv_pn_slot[old].gen)
            old = i;
    }
    return stale < PN_MAX_SLOTS ? stale : old;
}

/* the strike's maths out of line: a note-on is no hot path, and fastmath's are inline (a copy a call otherwise). Since
 * 0.4.3 each a jump to the shared copy (voice/gmath.c), which is the same code to the byte (fm_exp2f, fm_sqrtf,
 * fm_rsqrtf (5e-6: 0.01 cents), fm_sinf). Kept as the file's own functions, said pure (const): the compiler knew the
 * old ones touched no memory, and with a call it cannot see into, the note-on's code came out scheduled anew */
#define PN_MATH static __attribute__((noinline, const))
PN_MATH float pn_exp2(float x) { return gm_exp2f(x); }
PN_MATH float pn_sqrt(float x) { return gm_sqrtf(x); }
PN_MATH float pn_rsqrt(float x) { return gm_rsqrtf(x); }
PN_MATH float pn_sin(float x) { return gm_sinf(x); }

/* a value of the instrument's tables at a key: 2^(the line through the octave's two anchors) */
static float pn_table(const float *t, float key)
{
    float u = fm_clampf((key - 21.0f) * (1.0f / 12.0f), 0.0f, 7.25f);
    uint32_t i = u < 6.0f ? (uint32_t)u : 6u;
    return pn_exp2(t[i] + (t[i + 1u] - t[i]) * (u - (float)i));
}

float piano_inharm(float note) { return pn_table(PN_LB, note); }
float piano_t60(float note) { return pn_table(PN_LT, note); }

uint32_t piano_partials(float note, uint32_t *twins)
{
    uint32_t np = note < 35.5f ? 10u : note < 59.5f ? 8u : note < 83.5f ? 6u : 4u;
    if (twins)
        *twins = note < 35.5f ? 0u : note < 59.5f ? 2u : note < 83.5f ? 3u : 2u;
    return np;
}

/* cos and sin of a small angle (|a| < 0.7: 3e-8) */
GRV_INLINE void pn_small(float a, float *c, float *s)
{
    float a2 = a * a;
    *s = a * (1.0f - a2 * (1.0f / 6.0f - a2 * (1.0f / 120.0f - a2 * (1.0f / 5040.0f))));
    *c = 1.0f - a2 * (0.5f - a2 * (1.0f / 24.0f - a2 * (1.0f / 720.0f - a2 * (1.0f / 40320.0f))));
}

/* e^-x for a small x (under 0.1: 1e-8): five terms */
static __attribute__((noinline)) float pn_decay(float x)
{
    return 1.0f - x * (1.0f - x * (0.5f - x * (1.0f / 6.0f - x * (1.0f / 24.0f - x * (1.0f / 120.0f)))));
}

/* the per-sample radius of a ring of t60 seconds: e^(-6.908 / (t60 sr)), the exponent under 0.07 (t60 over 9 ms at
 * the lowest rate) */
#define PN_LN1000 6.9077553f
static float pn_radius(float t60, float sr) { return pn_decay(PN_LN1000 / (t60 * sr)); }

/* the unit rotation of every source at f0 (hc, hs: PN_SRCS of each; 0, 0: over the top of the voice's rate, or
 * none in this register), and the partials' angles (hw: PN_NP, radians a sample; 0: over the top) */
static void pn_angles(const pn_t *v, float f0, float dt, float *hc, float *hs, float *hw)
{
    uint32_t np = piano_partials(v->key, 0);
    float w1 = FM_TWO_PI * f0 * dt, c1 = pn_sin(w1 + 0.5f * FM_PI), s1 = pn_sin(w1);
    float nr = 1.5f - 0.5f * (c1 * c1 + s1 * s1);
    float kc = 1.0f, ks = 0.0f, i1b = 1.0f / (1.0f + v->B);
    uint32_t j, k = 0;
    c1 *= nr;
    s1 *= nr;
    for (j = 0; j < PN_SRCS; j++)
        hc[j] = hs[j] = 0.0f;
    for (j = 0; j < np; j++) {
        float fk = (float)PN_K[j + v->j0], st, w, c, s, dc, ds;
        hw[j] = 0.0f;
        while (k < PN_K[j + v->j0]) {  /* e^(j k w1): the first one's next power */
            float t = kc * c1 - ks * s1;
            ks = ks * c1 + kc * s1;
            kc = t;
            k++;
        }
        st = (1.0f + v->B * fk * fk) * i1b;              /* (1 for the first partial: it stays on the note) */
        st *= pn_rsqrt(st);
        w = fk * w1 * st;
        if (w > PN_TOP * FM_TWO_PI)
            continue;
        hw[j] = w;
        pn_small(fk * w1 * (st - 1.0f), &dc, &ds);       /* the stiffness's share of the angle */
        c = kc * dc - ks * ds;
        s = ks * dc + kc * ds;
        nr = 1.5f - 0.5f * (c * c + s * s);              /* (unit length: the ring's time is the radius alone) */
        hc[j] = c * nr;
        hs[j] = s * nr;
        if (j < 3u) {                 /* its twin: the second string, a few cents off (apart, the more the higher) */
            float e = w * v->dcent * 5.7762e-4f * (j == 1u ? -1.3f : j == 2u ? 1.6f : 1.0f);
            pn_small(e, &dc, &ds);
            c = hc[j] * dc - hs[j] * ds;
            s = hs[j] * dc + hc[j] * ds;
            nr = 1.5f - 0.5f * (c * c + s * s);
            hc[PN_TWIN + j] = c * nr;
            hs[PN_TWIN + j] = s * nr;
        }
    }
    for (j = 0; j < 2u; j++) {
        float c, s;
        pn_small(FM_TWO_PI * PN_TH_HZ[j] * dt, &c, &s);
        nr = 1.5f - 0.5f * (c * c + s * s);
        hc[PN_THUMP + j] = c * nr;
        hs[PN_THUMP + j] = s * nr;
    }
}

/* the key: note + OCT octaves folded into A0 .. C8 */
static float pn_key(const engine_note_t *n)
{
    float p = (float)n->note + 12.0f * ipar(n, PNO_OCT);
    while (p > 108.0f)
        p -= 12.0f;
    while (p < 21.0f)
        p += 12.0f;
    return p;
}

/* the first partial: the key, its own offset, the track's tuning on top (engine.h) */
static float pn_hz(const pn_t *v, const engine_note_t *n)
{
    return 440.0f * pn_exp2((v->key + n->pitch - 69.0f) * (1.0f / 12.0f) + v->cents * (1.0f / 1200.0f));
}

/* the mechanism's noise: a burst of t60 seconds at level lv through a low-pass at hz (under 1.5 kHz; r2: 1 / Q) */
static __attribute__((noinline)) void pn_burst(pn_t *v, float lv, float t60, float hz, float r2)
{
    /* white noise under a low-pass: its power goes with the corner's share of the band, so the level is kept by
     * the root of the rate's (the full rate's as 1) */
    static const float RATE[ENGINE_RATES] = {1.0f, 0.70711f, 0.5f};
    uint32_t sh = v->rsh < ENGINE_RATES ? v->rsh : 0u;
    float a = FM_PI * hz * ENGINE_DT[sh], a2 = a * a;
    if (lv <= 0.0f)
        return;
    v->ne = 1.0f;
    v->nke = pn_radius(t60, ENGINE_SR[sh]);
    v->g = a * (1.0f + a2 * (1.0f / 3.0f + a2 * (2.0f / 15.0f + a2 * (17.0f / 315.0f))));   /* tan (a < 0.43) */
    v->r2 = r2;
    v->a1 = 1.0f / (1.0f + v->g * (v->g + r2));
    v->ng = lv * RATE[sh];
}

static void pn_on(void *vv, const engine_note_t *n)
{
    pn_t *v = (pn_t *)vv;
    piano_slot_t *S = slot_of(v);
    float hc[PN_SRCS], hs[PN_SRCS], hw[PN_NP], amp[PN_NP], vel, vt, felt, tilt, lfc, ifc, t1, age, ham, tw, top, iw;
    float sum = 0.0f, sq = 0.0f, big = 0.0f, lvl, soft, tv, k1, nz, sx;
    uint32_t np, ntw, j, h, nm = 0;
    v->live = 0;
    v->nm = 0;
    if (!grv_pn_n)
        return;
    v->slot = (uint8_t)(S ? v->slot : slot_pick());
    S = &grv_pn_slot[v->slot];
    if (++grv_pn_gen == 0)
        grv_pn_gen = 1;
    v->gen = S->gen = grv_pn_gen;
    if (++grv_pn_clock == 0)
        grv_pn_clock = 1;
    S->stamp = grv_pn_clock;
    v->live = 1;
    v->gate = 1;
    v->rsh = (uint8_t)n->rsh;
    v->key = pn_key(n);
    v->j0 = v->key < 28.5f ? 1u : 0u;
    /* AGE (0.2.23: on past its old top to a honky-tonk upright: the twins to 0 dB and 40 cents apart, the keys to
     * +-10 cents off) */
    age = kw2(ipar(n, PNO_AGE), 0.25f, 0.0f, 1.6f);
    h = (uint32_t)v->key * 2654435761u;   /* the key's own offset: the same key always off the same way */
    v->cents = age * 6.0f * ((float)(h >> 16 & 0xFFFFu) * (1.0f / 32768.0f) - 1.0f);
    v->dcent = 0.2f * pn_exp2(5.907f * fm_minf(age, 1.3f));    /* 0.2 .. 41 cents */
    v->B = pn_table(PN_LB, v->key);
    v->f0 = pn_hz(v, n);
    v->relt = params_phys(&PIANO_DAMP_OLD, PIANO_DAMP_OLD.def) * engine_rel_q(n, ENG_PIANO);   /* (the note-off's) */
    v->ped = ipar(n, PNO_PEDAL);
    vel = fm_clampf((float)n->vel * (1.0f / 127.0f), 0.0f, 1.0f);
    vt = 1.0f - ipar(n, PNO_VEL) * (1.0f - vel) + (n->accent ? 0.15f : 0.0f);
    felt = ipar(n, PNO_FELT);
    /* the hammer's corner: at C5 1.06 kHz bare .. 350 Hz under the felt (a firm strike); with the key 0.38
     * octaves an octave below C5 and 0.18 above (the top's hammers are hard, but not that much lighter); up to 1.5
     * octaves with the strike: the uprights measured (docs/DESIGN.md) */
    lfc = 10.0499f - 1.6f * felt + (v->key < 72.0f ? 0.38f / 12.0f : 0.18f / 12.0f) * (v->key - 72.0f)
          + 1.5f * (vt - 0.8f);
    ifc = pn_exp2(-lfc) / (FM_TWO_PI * n->dt);    /* (1 / corner, in radians a sample) */
    tilt = 1.9932f * (kw2(ipar(n, PNO_TONE), 0.5f, -0.4f, 1.4f) - 0.5f);   /* -11 .. +11 dB an octave (0.2.23) */
    /* DECAY: x0.16 .. x6.3 every ring (0.2.23; x0.4 .. x2.5 before, the middle as it was) */
    t1 = pn_table(PN_LT, v->key) * 0.4f * pn_exp2(2.6439f * kw2(ipar(n, PNO_DECAY), 0.5f, -0.5f, 1.5f))
         * (1.0f - 0.4f * felt);
    np = piano_partials(v->key, &ntw);
    pn_angles(v, v->f0, n->dt, hc, hs, hw);
    top = PN_TOP * FM_TWO_PI;
    iw = 1.0f / (0.0907f * FM_TWO_PI);
    k1 = PN_BODY_HZ * FM_TWO_PI * n->dt;
    /* STRIKE: the hammer's place as a share of the string, an eighth at the default (PN_STRIKE, to the bit), x1/4 at
     * 0 (near the end: every partial, bright), x4 at 100 % (the middle: the even ones gone) */
    sx = ipar(n, PNO_STRIKE);
    sx = sx == 0.5f ? 0.0f : 0.125f * pn_exp2(4.0f * (sx - 0.5f));
    for (j = 0; j < np; j++) {        /* each partial's level in the strike */
        uint32_t k = PN_K[j + v->j0];
        float w = hw[j], r = w * ifc, r3 = r * r * r, a;
        amp[j] = 0.0f;
        if (w <= 0.0f)
            continue;
        a = (sx > 0.0f ? pn_sin(FM_PI * (float)k * sx) / (float)k : PN_STRIKE[k]) * pn_rsqrt(1.0f + r3 * r3)
            * (w * w / (w * w + k1 * k1));
        if (tilt != 0.0f)             /* (TONE in the middle: no tilt, nothing to work out) */
            a *= pn_exp2(tilt * PN_LOG2K[k]);
        a *= fm_clampf((top - w) * iw, 0.0f, 1.0f);   /* (near the top: faded out) */
        amp[j] = a;
        big = fm_maxf(big, fm_fabsf(a));
    }
    /* the twins: -24 dB under their string on a young instrument, -6 dB on an old one */
    tw = pn_exp2((-24.0f + 18.0f * fm_minf(age, 1.333f)) * 0.166096f);
    for (j = 0; j < np; j++) {
        float a = fm_fabsf(amp[j]) < 0.002f * big ? 0.0f : amp[j];   /* (55 dB under the strongest: not a mode) */
        amp[j] = a;
        a = fm_fabsf(a) * (j < ntw ? 1.0f + tw : 1.0f);
        sum += a;
        sq += a * a;
    }
    if (sum <= 0.0f) {                /* (nothing under the top: no note) */
        v->live = 0;
        S->stamp = 0;
        return;
    }
    /* HAMMER: the case's knock (a harder strike: more) and the felt's noise on the strings */
    ham = ipar(n, PNO_HAMMER);
    ham *= pn_sqrt(ham);
    tv = 0.2f + 0.8f * vel;
    nz = 0.4f * ham * tv;
    /* the level: the same at every velocity (the chain's); the strings' ceiling, and room for the mix-ins (the
     * noise at four times its deviation, 0.14 of its gain) */
    lvl = fm_minf(PN_RMS * pn_rsqrt(sq) * (n->accent ? 1.1f : 1.0f),
                  fm_minf(PN_PEAK, PN_FULL - (PN_TH_LV[0] + PN_TH_LV[1]) * ham * tv - 0.56f * nz) / sum);
    t1 = PN_LN1000 / (fm_maxf(t1, 0.04f) * n->sr);   /* (the first partial's exponent a sample) */
    for (j = 0; j < np; j++) {
        float x = t1 * (1.0f + 0.12f * (float)(PN_K[j + v->j0] - 1u)), r;   /* an upper partial dies sooner */
        if (amp[j] == 0.0f)
            continue;
        r = pn_decay(x);
        S->m[nm].c = lvl * amp[j];
        S->m[nm].s = 0.0f;
        S->m[nm].kr = r * hc[j];
        S->m[nm].ki = r * hs[j];
        v->src[nm++] = (uint8_t)j;
        if (j < ntw && hw[j] * 1.004f < top) {
            r = pn_decay(x * (1.0f / 3.0f));          /* (three times the ring) */
            S->m[nm].c = lvl * amp[j] * tw;
            S->m[nm].s = 0.0f;
            S->m[nm].kr = r * hc[PN_TWIN + j];
            S->m[nm].ki = r * hs[PN_TWIN + j];
            v->src[nm++] = (uint8_t)(PN_TWIN + j);
        }
    }
    for (j = 0; j < 2u && ham > 0.0f && nm < PN_NM; j++) {
        float r = pn_decay(PN_TH_X[j] * n->dt);
        S->m[nm].c = PN_TH_LV[j] * ham * tv;
        S->m[nm].s = 0.0f;
        S->m[nm].kr = r * hc[PN_THUMP + j];
        S->m[nm].ki = r * hs[PN_THUMP + j];
        v->src[nm++] = (uint8_t)(PN_THUMP + j);
    }
    v->nm = (uint8_t)nm;
    v->rng = 0x9E3779B9u ^ (v->gen * 2654435761u);
    v->ne = v->z1 = v->z2 = 0.0f;
    pn_burst(v, nz, 0.025f, 1400.0f, 1.4f);
    /* the onset: 10 .. 90 % in about 2 ms (bare, hard) .. 10 ms (the felt, soft) */
    soft = fm_clampf(felt + 0.6f * (0.8f - vt), 0.0f, 1.0f);
    v->ka = 1.0f - pn_decay(1.0f / ((1.0f + 3.5f * soft) * 0.001f * n->sr));
    v->at = 0.0f;
}

static void pn_off(void *vv)
{
    pn_t *v = (pn_t *)vv;
    piano_slot_t *S = slot_of(v);
    uint32_t sh = v->rsh < ENGINE_RATES ? v->rsh : 0u, i;
    float sr = ENGINE_SR[sh], rel;
    if (!S || !v->gate)
        return;
    v->gate = 0;
    /* PEDAL: the damper falling on the strings and the key coming back, a soft low thud */
    pn_burst(v, 1.2f * v->ped * pn_sqrt(v->ped), 0.09f, 420.0f, 0.9f);
    if (v->key > 91.5f)               /* above G6 the instrument has no dampers: the strings ring on */
        return;
    /* the damper: RELEASE in the middle, up to 2.7 x in the bass (longer, heavier strings); an upper partial goes
     * sooner (1 / sqrt of its number); never slower than it was dying already; the case's knock is not the
     * strings' */
    rel = v->relt * 0.001f * (1.0f + 1.7f * fm_clampf((60.0f - v->key) * (1.0f / 39.0f), 0.0f, 1.0f));
    for (i = 0; i < v->nm; i++) {
        piano_mode_t *m = &S->m[i];
        uint32_t s = v->src[i], j = s >= PN_TWIN ? s - PN_TWIN : s;
        float r, rr;
        if (s >= PN_THUMP)
            continue;
        r = pn_sqrt(m->kr * m->kr + m->ki * m->ki);
        rr = pn_radius(fm_maxf(rel * pn_rsqrt((float)PN_K[j + v->j0]), 0.01f), sr);
        if (rr < r && r > 0.0f) {
            m->kr *= rr / r;
            m->ki *= rr / r;
        }
    }
}

void piano_control(void *vv, const engine_note_t *n)
{
    pn_t *v = (pn_t *)vv;
    piano_slot_t *S = slot_of(v);
    float f0, hc[PN_SRCS], hs[PN_SRCS], hw[PN_NP];
    uint32_t i;
    if (!S)
        return;
    /* (the damper's time is the note-on's, engine.h engine_rel_q; its noise is PEDAL's as the key goes up) */
    v->ped = fpar(n, PNO_PEDAL);
    f0 = pn_hz(v, n);
    if (!v->nm || fm_fabsf(f0 - v->f0) <= 1e-4f * v->f0)
        return;
    /* the track's tuning moved: every string mode turns at the new pitch, its ring and its phase kept (the case's
     * knock stays where it is); one pushed over the top is gone (the render drops it) */
    v->f0 = f0;
    pn_angles(v, f0, n->dt, hc, hs, hw);
    for (i = 0; i < v->nm; i++) {
        piano_mode_t *m = &S->m[i];
        uint32_t s = v->src[i];
        float r;
        if (s >= PN_THUMP)
            continue;
        if (hc[s] == 0.0f && hs[s] == 0.0f) {
            m->c = m->s = m->kr = m->ki = 0.0f;
            continue;
        }
        r = pn_sqrt(m->kr * m->kr + m->ki * m->ki);
        m->kr = r * hc[s];
        m->ki = r * hs[s];
    }
}

/* a pass: NM modes turned n times, their sum added into q (the block's scratch while the onset runs, the output
 * itself after) */
#define PN_PASS(NAME, NM)                                                                                          \
    static void NAME(piano_mode_t *m, float *q, uint32_t n)                                                        \
    {                                                                                                              \
        float pc[NM], ps[NM], pr[NM], pq[NM];                                                                      \
        uint32_t i, k;                                                                                             \
        for (k = 0; k < (NM); k++)                                                                                 \
            pc[k] = m[k].c, ps[k] = m[k].s, pr[k] = m[k].kr, pq[k] = m[k].ki;                                     \
        for (i = 0; i < n; i++) {                                                                                  \
            float a = q[i];                                                                                        \
            for (k = 0; k < (NM); k++) {                                                                           \
                float u = pr[k] * pc[k] - pq[k] * ps[k];                                                           \
                ps[k] = pq[k] * pc[k] + pr[k] * ps[k];                                                             \
                pc[k] = u;                                                                                         \
                a += ps[k];                                                                                        \
            }                                                                                                      \
            q[i] = a;                                                                                              \
        }                                                                                                          \
        for (k = 0; k < (NM); k++)                                                                                 \
            m[k].c = pc[k], m[k].s = ps[k];                                                                        \
    }
PN_PASS(pn_pass1, 1u)
PN_PASS(pn_pass2, 2u)

/* every live mode into q: passes of two, then the odd one (direct calls: tools/target_budget.sh follows calls) */
static __attribute__((noinline)) void pn_modes(piano_mode_t *m, uint32_t nm, float *q, uint32_t n)
{
    uint32_t k;
    for (k = 0; k + 2u <= nm; k += 2u)
        pn_pass2(&m[k], q, n);
    if (k < nm)
        pn_pass1(&m[k], q, n);
}

/* the mechanism's burst: noise, its envelope, the low-pass (a trapezoidal state-variable one) */
static __attribute__((noinline)) void pn_noise(pn_t *v, float *out, uint32_t n)
{
    float e = v->ne, ke = v->nke, z1 = v->z1, z2 = v->z2, g = v->g, r2 = v->r2, a1 = v->a1, ng = v->ng;
    uint32_t rng = v->rng, i;
    for (i = 0; i < n; i++) {
        float x, hp, v1, bp, v2, lp;
        rng = rng * 1664525u + 1013904223u;
        x = e * ((float)(rng >> 8) * (2.0f / 16777216.0f) - 1.0f);
        hp = (x - (r2 + g) * z1 - z2) * a1;
        v1 = g * hp;
        bp = v1 + z1;
        z1 = bp + v1;
        v2 = g * bp;
        lp = v2 + z2;
        z2 = lp + v2;
        out[i] += ng * lp;
        e *= ke;
    }
    if (e < 1e-4f)                    /* (80 dB down: over, the filter emptied) */
        e = z1 = z2 = 0.0f;
    v->ne = e;
    v->z1 = z1;
    v->z2 = z2;
    v->rng = rng;
}

static int pn_render(void *vv, float *out, uint32_t n)
{
    pn_t *v = (pn_t *)vv;
    piano_slot_t *S = slot_of(v);
    uint32_t k;
    if (!S) {
        v->live = 0;
        return 0;
    }
    if (!n)
        return 1;
    if (n > GROOVE_CTL)               /* (the pool renders a control tick at a time: engine.h) */
        n = GROOVE_CTL;
    if (++grv_pn_clock == 0)
        grv_pn_clock = 1;
    S->stamp = grv_pn_clock;
    if (v->nm && v->at < 0.9999f) {   /* the onset: the modes into a scratch, their sum under the ramp */
        float q[GROOVE_CTL], at = v->at, ka = v->ka;
        uint32_t i;
        for (i = 0; i < n; i++)
            q[i] = 0.0f;
        pn_modes(S->m, v->nm, q, n);
        for (i = 0; i < n; i++) {
            out[i] += at * q[i];
            at += ka * (1.0f - at);
        }
        v->at = at;
    } else {
        v->at = 1.0f;
        pn_modes(S->m, v->nm, out, n);
    }
    if (v->ne > 0.0f)
        pn_noise(v, out, n);
    for (k = 0; k < v->nm;) {         /* a mode under -100 dB is gone: the last live one takes its place */
        piano_mode_t *m = &S->m[k];
        if (m->c * m->c + m->s * m->s < 1e-10f) {
            v->nm--;
            m->c = S->m[v->nm].c;
            m->s = S->m[v->nm].s;
            m->kr = S->m[v->nm].kr;
            m->ki = S->m[v->nm].ki;
            v->src[k] = v->src[v->nm];
            continue;
        }
        k++;
    }
    if (!v->nm && v->ne <= 0.0f) {    /* silent: the slot is free again */
        S->stamp = 0;
        v->live = 0;
        return 0;
    }
    return 1;
}

float piano_ring(const int16_t *p)
{
    float dk = params_phys(&PIANO_PARAMS[PNO_DECAY], params_clamp(&PIANO_PARAMS[PNO_DECAY], p[PID_ENGINE + PNO_DECAY]));
    float felt = params_phys(&PIANO_PARAMS[PNO_FELT], params_clamp(&PIANO_PARAMS[PNO_FELT], p[PID_ENGINE + PNO_FELT]));
    return pn_table(PN_LT, 60.0f) * 0.4f * pn_exp2(2.6439f * kw2(dk, 0.5f, -0.5f, 1.5f)) * (1.0f - 0.4f * felt)
           * 1000.0f;                 /* (pn_on's first partial, at C4) */
}

const engine_ops_t PIANO_OPS = {"PIANO", pn_on, pn_off, pn_render};
