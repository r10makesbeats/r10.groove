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
#include "../ram_math.h"   /* (after every header: this unit has RAM code) */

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

static const char *const DIRS[] = {"DOWN", "UP", "ALT"};
static const char *const MODES[STR_MODES] = {"BOWED", "PIZZ", "NYLON", "STEEL", "ELECTRIC", "HARP", "KOTO"};

const param_def_t STRINGS_PARAMS[STR_NPARAMS] = {
    {"MODE", 0, STR_MODES - 1, 0, PF_ENUM, PC_LIN, 0, 0, MODES, 0.0f, 1.0f},
    {"OCT", -2, 2, 0, PF_BIP, PC_LIN, 0, 0, 0, -2.0f, 2.0f},
    {"SIZE", 0, 100, 40, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},         /* body: violin, viola, cello, bass */
    {"ONSET", 0, 127, 60, PF_MS, PC_EXP, 73, 0, 0, 8.0f, 900.0f},      /* bow: bite .. swell; pluck: nail .. finger */
    {"BRIGHT", 0, 100, 35, PF_PCT, PC_LIN, 74, 0, 0, 0.0f, 1.0f},      /* bow pressure; the loop's brightness */
    {"POS", 0, 100, 30, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},          /* near the bridge .. toward the board */
    {"VIB", 0, 100, 35, PF_PCT, PC_LIN, 1, 0, 0, 0.0f, 1.0f},          /* vibrato depth: 0..+-100 cents */
    {"V RATE", 0, 100, 45, PF_HZ, PC_LIN, 0, 0, 0, 0.85f, 10.85f},    /* (5.35 Hz at the default, to the bit) */
    {"V DLY", 0, 127, 64, PF_MS, PC_SQR, 0, 0, 0, 0.0f, 1500.0f},      /* straight tone first, then the vibrato */
    {"ENSEM", 0, 100, 65, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* solo .. a section of three, +-27 cents */
    {"NOISE", 0, 100, 25, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},        /* bow hair; the finger on the string */
    {"DECAY", 0, 127, 80, PF_MS, PC_EXP, 0, 0, 0, 150.0f, 12000.0f},   /* plucked T60; bowed: the ring after the lift */
    /* a chord's notes one after another, as a hand crosses the strings: the time from the first string to the
     * fourth (0: together); bowed: a rolled chord */
    {"STRUM", 0, 80, 0, PF_MS, PC_LIN, 0, 0, 0, 0.0f, 80.0f},
    {"DIR", 0, 2, 0, PF_ENUM, PC_LIN, 0, 0, DIRS, 0.0f, 2.0f},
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
 * bridge hill. The hill moves less than the air: it is the bridge's own, and a bigger bridge is not much bigger.
 * 0.2.15: a body an instrument (str_body_t), the bowed and the pizzicato strings sharing the first */
typedef struct {
    float hz[3][4], q[3], g[3], dry;
} str_body_t;
enum { SB_VIOLS, SB_NYLON, SB_STEEL, SB_ELEC, SB_HARP, SB_KOTO, SB_N };
static const str_body_t BODY[SB_N] = {
    {{{275.0f, 220.0f, 105.0f, 62.0f}, {470.0f, 380.0f, 200.0f, 120.0f}, {2600.0f, 2200.0f, 1400.0f, 900.0f}},
     {7.0f, 4.0f, 1.3f}, {0.45f, 0.6f, 0.55f}, 0.6f},
    /* a nylon-string guitar: the air (the sound hole's) near 100 Hz, the top's first mode an octave up, a soft hill;
     * SIZE: a small-bodied one to a big one */
    {{{150.0f, 120.0f, 100.0f, 85.0f}, {290.0f, 235.0f, 200.0f, 170.0f}, {3000.0f, 2700.0f, 2400.0f, 2000.0f}},
     {5.0f, 3.5f, 1.2f}, {0.5f, 0.6f, 0.45f}, 0.55f},
    /* a steel-string acoustic: the same box, stiffer and brighter: less wood, more hill */
    {{{135.0f, 115.0f, 98.0f, 85.0f}, {250.0f, 215.0f, 185.0f, 160.0f}, {4200.0f, 3700.0f, 3200.0f, 2800.0f}},
     {6.0f, 3.0f, 1.1f}, {0.4f, 0.45f, 0.7f}, 0.6f},
    /* a clean electric: no box. A little warmth, a little mid, and the pickup's own resonance; SIZE moves the
     * pickup from the bridge to the neck (its comb is in the pluck: str_on), the resonance down with it */
    {{{180.0f, 180.0f, 180.0f, 180.0f}, {800.0f, 760.0f, 720.0f, 680.0f}, {4500.0f, 3800.0f, 3200.0f, 2600.0f}},
     {0.8f, 0.7f, 2.2f}, {0.25f, 0.3f, 0.8f}, 0.5f},
    /* a harp: a long soundboard, broad low resonances; SIZE: a lever harp to a concert one */
    {{{180.0f, 140.0f, 110.0f, 90.0f}, {420.0f, 330.0f, 260.0f, 210.0f}, {2400.0f, 2000.0f, 1700.0f, 1400.0f}},
     {3.0f, 2.5f, 1.0f}, {0.4f, 0.55f, 0.45f}, 0.65f},
    /* a koto: a long hollow board, a nasal mid and a strong hill */
    {{{240.0f, 200.0f, 170.0f, 140.0f}, {620.0f, 520.0f, 440.0f, 370.0f}, {3600.0f, 3200.0f, 2800.0f, 2400.0f}},
     {4.0f, 3.0f, 1.5f}, {0.35f, 0.5f, 0.75f}, 0.55f}};
#define BODY_DRY 0.6f                 /* (the viols': the bowed passes') */

/* The plucked instruments (0.2.15): one string model (the loop, the triangle pluck, the body), and what differs
 * between them, an instrument a row. PIZZ's row is the constants the pizzicato always had: its sound is to the bit
 * what it was (every factor new here is 1 or 0 for it).
 *   ec_hz, ec_span  the pluck's rounding: its corner at ONSET's hard end, and how far ONSET's soft end takes it
 *                   down (a nail or a pick .. the finger's pad)
 *   b0, b1          where POS plucks: b0 + b1 x POS of the string from the bridge
 *   h0, hx          the harmonics the loop keeps at BRIGHT 0, and BRIGHT's reach (x hx at its top)
 *   dscale, kreg    DECAY's T60 x dscale at 220 Hz, x (220 / f)^kreg: high strings ring shorter
 *   rel, relmax     note-off: the string rings on for rel of its T60, relmax ms at most (a hand on a guitar's
 *                   string; a harp's and a koto's ring on)
 *   cdamp           .. and the loop's low-pass then (a damping hand dulls it)
 *   bend, bend_ms   the pluck's pull on the pitch: cents sharp at full velocity, falling back over bend_ms (a hard
 *                   pluck stretches the string; a koto's is its voice)
 *   vib             the vibrato's share of VIB's +-30 cents
 *   shelf           the bridge's slope term's share (an electric's pickup hears less of it)
 *   nzl, nz_hz, nz_k   the finger or pick noise: its level, band and decay a 44 kHz frame
 *   pick            the pickup's comb in the pluck (an electric: SIZE's place along the string), its depth
 *   level, btrim, htrim   the output level, and how far BRIGHT's top and ONSET's hard end are taken back
 *                   (/ (1 + btrim x BRIGHT^2 + htrim x hardness^2): an open loop and a hard pluck peak far
 *                   higher than they sound louder); rtrim: and the notes from 250 Hz up, whose first harmonics
 *                   sit on the body's hill (/ (1 + rtrim x (f - 250) / 750), to 1.5)
 *   body            its body (BODY) */
typedef struct {
    float ec_hz, ec_span, b0, b1, h0, hx, dscale, kreg, rel, relmax, cdamp, bend, bend_ms, vib, shelf, nzl, nz_hz,
        nz_k, pick, level, btrim, htrim, rtrim;
    uint8_t body;
} pl_model_t;
static const pl_model_t PL[STR_MODES - 1u] = {
    /* PIZZ */ {8000.0f, 0.08f, 0.06f, 0.40f, 3.0f, 20.0f, 1.0f, 0.0f, 1.0f, 320.0f, 0.6f, 0.0f, 0.0f, 0.33f, 1.0f,
                1.0f, 3200.0f, 0.9975f, 0.0f, STR_PLUCK_LEVEL, 0.0f, 0.0f, 0.0f, SB_VIOLS},
    /* (the instruments keep far more of the string than a pizzicato does: their loop's low-pass sits at dozens of
     * harmonics, where it takes a little off the top each period, as a real string's losses do) */
    /* NYLON */ {7000.0f, 0.15f, 0.10f, 0.30f, 14.0f, 16.0f, 2.2f, 0.35f, 1.0f, 160.0f, 0.5f, 5.0f, 40.0f, 0.45f,
                 0.9f, 0.8f, 2400.0f, 0.9965f, 0.0f, 0.80f, 0.27f, 0.45f, 0.0f, SB_NYLON},
    /* STEEL */ {11000.0f, 0.20f, 0.07f, 0.28f, 30.0f, 12.0f, 3.0f, 0.45f, 1.0f, 180.0f, 0.5f, 8.0f, 40.0f, 0.45f,
                 1.1f, 1.2f, 5000.0f, 0.9950f, 0.0f, 0.87f, 0.9f, 1.8f, 0.8f, SB_STEEL},
    /* ELECTRIC */ {9000.0f, 0.20f, 0.07f, 0.25f, 22.0f, 10.0f, 5.0f, 0.30f, 1.0f, 200.0f, 0.5f, 6.0f, 40.0f, 0.5f,
                    0.45f, 0.5f, 4000.0f, 0.9940f, 0.8f, 0.51f, 0.1f, 0.25f, 0.1f, SB_ELEC},
    /* HARP (plucked toward the middle with the finger's pad: hollow and round, and it rings) */
    {3600.0f, 0.20f, 0.30f, 0.20f, 22.0f, 12.0f, 3.5f, 0.40f, 0.6f, 5000.0f, 1.0f, 4.0f, 50.0f, 0.25f, 0.9f, 0.5f,
     2000.0f, 0.9970f, 0.0f, 0.60f, 0.0f, 0.1f, 0.0f, SB_HARP},
    /* KOTO */ {13000.0f, 0.25f, 0.035f, 0.16f, 34.0f, 10.0f, 2.4f, 0.45f, 0.4f, 2500.0f, 0.8f, 40.0f, 70.0f, 1.0f,
                1.2f, 1.4f, 6000.0f, 0.9940f, 0.0f, 0.51f, 0.34f, 0.6f, 0.35f, SB_KOTO}};
/* a plucked slot's model, and its fields a bowed slot does not use, lent to the pluck: the decay's factor for the
 * note's register and instrument, the pitch's pull now (cents), the pickup's place (a fraction of the period) */
#define PLM(S) (&PL[(S)->mode >= 1u && (S)->mode < STR_MODES ? (S)->mode - 1u : 0u])
#define PL_REG(S) ((S)->kon)
#define PL_BEND(S) ((S)->koff)
#define PL_PICK(S) ((S)->pg)
#define str_body(S) (&BODY[(S)->mode == STR_BOWED ? SB_VIOLS : PLM(S)->body])

/* STRUM's chords (below: strum_join) */
#define STRUM_NOTES 4u
#define STRUM_GROUPS 2u
typedef struct {
    uint32_t now, last;               /* frames since its first note (44 kHz), and when the last one joined */
    uint32_t gen[STRUM_NOTES];        /* the members' slots' tickets */
    uint8_t slot[STRUM_NOTES], note[STRUM_NOTES], rank[STRUM_NOTES];
    uint8_t n, track, up;             /* members; its track + 1; this chord's way (1: high string first) */
    uint8_t fresh;                    /* a bit a member: joined since the chord's clock last moved (not rendered yet) */
} strum_t;
static strum_t grv_strum[STRUM_GROUPS];
static uint16_t grv_strum_alt;        /* ALT: a bit a track, the next chord's way */
#define STRUM_TAPER 0.07f

void strings_attach(void *mem, uint32_t bytes)
{
    uint32_t i;
    grv_str_slot = (strings_slot_t *)mem;
    grv_str_n = mem ? bytes / STRINGS_SLOT_BYTES : 0u;
    if (grv_str_n > STR_MAX_SLOTS)
        grv_str_n = STR_MAX_SLOTS;
    grv_str_clock = grv_str_gen = 0;        /* a fresh machine: the same notes sound the same */
    grv_strum_alt = 0;
    for (i = 0; i < STRUM_GROUPS; i++)
        grv_strum[i].n = 0;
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
    const str_body_t *B = str_body(S);
    for (i = 0; i < 3u; i++)
    {
        dsp_bp_set(&S->body[i], B->hz[i][j] * fm_powf(B->hz[i][j + 1u] / B->hz[i][j], f), B->q[i], S->sr);
        S->body[i].b0 *= B->g[i];     /* each resonance's gain folded into its filter (its states scale with it) */
    }
    S->bsize = S->size;
}

/* a widened knob (0.2.23): x as it always was at its default d, then on to bot at x = 0 and top at x = 1 (quadratics
 * that keep the default's slope): the default sounds as before, the range reaches much further (bot 0: that side as
 * it was) */
static float kw2(float x, float d, float bot, float top)
{
    float u = x - d;
    if (u > 0.0f)
        return d + u * (1.0f + ((top - d) / (1.0f - d) - 1.0f) / (1.0f - d) * u);
    if (u < 0.0f && bot != 0.0f)
        return d + u * (1.0f - ((d - bot) / d - 1.0f) / d * u);
    return x;
}

/* the live values the hook (and the note-on) reads: targets the render eases to. Widened (0.2.23): BRIGHT down to a
 * feather-light, almost flautando bow and up to a heavy one; VIB to +-100 cents; ENSEM to +-27 cents; NOISE to an
 * airy bow */
static void targets(strings_slot_t *S, const engine_note_t *n)
{
    S->tbr = kw2(spf(n, STR_BRIGHT), 0.35f, -0.45f, 1.3f);
    S->tpos = spf(n, STR_POS);
    S->tvib = kw2(spf(n, STR_VIB), 0.35f, 0.0f, 3.33f);
    S->tvr = spf(n, STR_VRATE);
    S->tens = kw2(spf(n, STR_ENSEM), 0.65f, 0.0f, 3.0f);
    S->tnz = kw2(spf(n, STR_NOISE), 0.25f, 0.0f, 8.0f);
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
    const pl_model_t *M = PLM(S);
    /* (a widened BRIGHT reaches a duller pluck; its top stays where it was: an open loop only peaks higher) */
    float h = M->h0 * fm_powf(M->hx, fm_minf(S->br, 1.0f)) * (0.7f + 0.6f * S->vel), fc = S->f0 * fm_maxf(h, 2.5f), c;
    /* past 0.3 SR the one-pole runs out of top: open it on toward no filter at all, so a high string (whose loop
     * the filter would otherwise empty in a few hundred periods) still rings */
    c = dsp_lp1(fm_minf(fc, 0.3f * S->sr), S->sr);
    if (fc > 0.3f * S->sr)
        c += (1.0f - c) * fm_minf((fc - 0.3f * S->sr) * (1.0f / (0.7f * S->sr)), 1.0f);
    return c * (S->gate ? 1.0f : M->cdamp);
}

/* the plucked string's decay: DECAY's T60 at the note's register and the instrument's scale (PL_REG), held and
 * after note-off */
static void pluck_decay(strings_slot_t *S, float f0, float decay)
{
    const pl_model_t *M = PLM(S);
    float t60 = decay * PL_REG(S);
    S->decay = decay;
    S->gper = per_period(f0, t60);
    S->rel = fm_minf(t60 * M->rel, M->relmax);
}

/* ---- STRUM (0.2.15) ----
 * A chord's notes start one after another, a hand crossing the strings: DOWN from the lowest note up, UP from the
 * highest down, ALT a chord each way in turn; STRUM is the time from the first string to the fourth (a third of it
 * a string), later strings a touch softer (7 % a string). It lives here, in the engine, as a wait before a note
 * starts: the pool gives the voice at the note-on as it always did, so note-offs, steals, the governor's admission
 * and the two cores' split see the same notes at the same frames as without it, and so does every pass of the
 * export; a waiting voice renders silence. (In the sequencer it would reach step chords only; delaying note-ons in
 * the pool would mean note-offs that overtake their notes and an admission that counts notes it cannot see yet.)
 * The notes of one chord are the ones that arrive on one track (ENGINE_NOTE_TRACK) while the chord's first note
 * still waits or within 30 ms of the last one to join (a step's chord and a live chord come in one frame; a chord
 * over MIDI in may straggle over a block or two): each newcomer is ranked by pitch among them and every note still
 * waiting takes its new place. Time is counted by the chord's first note as it renders (grv_strum.now, 44 kHz
 * frames). STRUM 0: none of this runs. The state is the engine's (two chords at once: STRINGS has four voices):
 * its tracks render on one core (voice/pool.c ENG_CLASS, as its slots already need) */

static int strum_alive(const strum_t *g)   /* its first note still holds its slot */
{
    return g->n && g->slot[0] < grv_str_n && grv_str_slot[g->slot[0]].busy && grv_str_slot[g->slot[0]].gen == g->gen[0];
}

/* a note joins its track's chord (or starts one): its place by pitch, the waits of all that still wait. step: the
 * frames (44 kHz) a string */
static void strum_join(strings_slot_t *S, uint32_t slot, const engine_note_t *n, uint32_t step, uint32_t dir)
{
    uint32_t tr = ENGINE_NOTE_TRACK(n), i, k, me;
    strum_t *g = 0;
    for (i = 0; i < STRUM_GROUPS; i++)
        if (grv_strum[i].track == tr && strum_alive(&grv_strum[i]) && grv_strum[i].n < STRUM_NOTES
            && (grv_strum[i].now - grv_strum[i].last <= 1323u || grv_str_slot[grv_strum[i].slot[0]].wait))
            g = &grv_strum[i];
    if (!g) {                         /* a new chord: the group whose chord is over, else the older one */
        g = &grv_strum[0];
        for (i = 0; i < STRUM_GROUPS; i++)
            if (!strum_alive(&grv_strum[i])) {
                g = &grv_strum[i];
                break;
            } else if (grv_strum[i].now > g->now) {
                g = &grv_strum[i];
            }
        g->n = 0;
        g->fresh = 0;
        g->now = g->last = 0;
        g->track = (uint8_t)tr;
        g->up = (uint8_t)(dir == STR_DIR_UP || (dir == STR_DIR_ALT && (grv_strum_alt >> (tr & 15u) & 1u)));
        if (dir == STR_DIR_ALT)
            grv_strum_alt ^= (uint16_t)(1u << (tr & 15u));
    }
    me = g->n++;
    g->slot[me] = (uint8_t)slot;
    g->gen[me] = S->gen;
    g->note[me] = n->note;
    g->rank[me] = 0xFF;               /* (no place yet: no taper on it) */
    g->fresh |= (uint8_t)(1u << me);
    g->last = g->now;
    for (i = 0; i < g->n; i++) {      /* each member's place: the notes before it on the hand's way */
        strings_slot_t *M = &grv_str_slot[g->slot[i]];
        uint32_t r = 0, at;
        float was, is;
        for (k = 0; k < g->n; k++)
            if (k != i && (g->note[k] != g->note[i] ? (g->note[k] < g->note[i]) != (g->up != 0) : k < i))
                r++;
        if (M->gen != g->gen[i] || (!M->wait && !(g->fresh >> i & 1u))) {   /* gone, or already sounding: as it is */
            g->rank[i] = g->rank[i] == 0xFF ? (uint8_t)r : g->rank[i];
            continue;
        }
        at = r * step;                /* its start, from the chord's first note */
        M->wait = (uint16_t)((at > g->now ? at - g->now : 0u) >> M->rsh);
        was = g->rank[i] == 0xFF ? 1.0f : 1.0f - STRUM_TAPER * (float)g->rank[i];
        is = 1.0f - STRUM_TAPER * (float)r;
        if (M->mode == STR_BOWED)     /* a touch softer along the strum (its level: the pluck's, the bow's) */
            M->og *= is / was;
        else
            M->amp *= is / was;
        g->rank[i] = (uint8_t)r;
    }
}

static void str_start(void *vv, const engine_note_t *n)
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
    S->wait = 0;
    S->quiet = 0;
    S->rng = 0x9E3779B9u ^ (grv_str_gen * 2654435761u);
    for (k = 0; k < 2u; k++)
        for (i = 0; i < STR_LINE_FRAMES; i++)
            S->buf.q[k][i] = 0;
    for (k = 0; k < 3u; k++) {
        S->ph[k] = k ? dsp_rand01(&S->rng) : 0.0f;    /* the players do not start in phase */
        S->vph[k] = dsp_rand01(&S->rng);
        S->inc[k] = hz * n->dt;
        S->body[k].s1 = S->body[k].s2 = 0.0f;
    }
    body_tune(S);
    dsp_bp_set(&S->nbp, mode == STR_BOWED ? 3200.0f : PLM(S)->nz_hz, 0.7f, S->sr);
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
        S->koff = 1.0f - dsp_tau(ENGINE_REL_MS(n, 60.0f + 0.08f * decay) * (1.0f / 6.0f), S->sr);   /* (and never
                                                                               * ahead of the amp REL: engine.h) */
        svf_coef(bow_cutoff(S), S->sr, &S->a1, &S->a2, &S->a3);
        S->og = STR_BOW_LEVEL * g;
        return;
    }
    /* plucked: the loop at this pitch; the second string (ENSEM) a few cents up, plucked a moment later */
    {
        const pl_model_t *M = PLM(S);
        /* the decay's factor: the instrument's scale and the note's register (PIZZ: 1: DECAY as it always was) */
        PL_REG(S) = M->kreg != 0.0f ? M->dscale * fm_clampf(fm_powf(220.0f / hz, M->kreg), 0.3f, 2.5f) : M->dscale;
        PL_BEND(S) = M->bend * vel * vel;
        PL_PICK(S) = 0.07f + 0.19f * fm_clampf(S->size, 0.0f, 1.0f);
        S->c = pluck_c(S);
        for (k = 0; k < 2u; k++) {
            S->rd[k] = 0.0f;
            S->s[k] = 0.0f;
        }
        pluck_decay(S, hz, decay);
        S->gcur = fm_minf(S->gper / lp_gain(S->c, FM_TWO_PI * hz / S->sr), 0.99995f);
        S->beta = M->b0 + M->b1 * S->pos;
        S->n0 = S->sr / hz;
        /* the rounding of the pluck: a soft finger (slow ONSET) .. a nail; a harder pluck is sharper */
        onset = params_unit(&STRINGS_PARAMS[STR_ONSET], n->get(n->ctx, PID_ENGINE + STR_ONSET));
        S->ec = dsp_lp1(M->ec_hz * fm_powf(M->ec_span, onset) * (0.6f + 0.8f * vel), S->sr);
        S->es = S->es2 = S->dc = S->op = 0.0f;
        S->amp = g * S->beta / (S->beta + 0.1f) * 1.53f;   /* a pluck near the bridge is steep: even it out */
        S->nlev = fm_minf(S->nz, 1.5f) * 0.08f * g * M->nzl;   /* (a widened NOISE: a firmer finger, never a scrape) */
        /* the bridge's slope shelf lifts a high note's fundamental too (|1 + j f0 / 1 kHz|): take it back */
        S->og = M->level * (S->ens > 0.01f ? 1.0f / (1.0f + 0.7f * fm_minf(S->ens, 1.0f)) : 1.0f)
                * fm_rsqrtf(1.0f + hz * hz * (M->shelf * M->shelf) * (1.0f / (1000.0f * 1000.0f)))
                * (1.0f / (1.0f + M->btrim * S->br * S->br + M->htrim * (1.0f - onset) * (1.0f - onset)
                           + M->rtrim * fm_clampf((hz - 250.0f) * (1.0f / 750.0f), 0.0f, 1.5f)));
        S->ens = S->ens > 0.01f ? S->ens : 0.0f;   /* the second string is decided at the pluck */
    }
}

static void str_on(void *vv, const engine_note_t *n)
{
    strings_voice_t *v = (strings_voice_t *)vv;
    strings_slot_t *S;
    uint32_t strum;
    str_start(vv, n);
    S = slot_of(v);
    strum = (uint32_t)params_clamp(&STRINGS_PARAMS[STR_STRUM], n->get(n->ctx, PID_ENGINE + STR_STRUM));
    if (S && strum)                   /* (STRUM 0: the note as it always started) */
        /* (a string's time in full-rate frames: the chord's clock counts those whatever each voice's rate) */
        strum_join(S, v->slot, n, (uint32_t)((float)strum * n->sr * (float)(1u << n->rsh) * (1.0f / 3000.0f)),
                   (uint32_t)params_clamp(&STRINGS_PARAMS[STR_DIR], n->get(n->ctx, PID_ENGINE + STR_DIR)));
}

void strings_control(void *vv, const engine_note_t *n)
{
    strings_slot_t *S = slot_of((const strings_voice_t *)vv);
    if (S) {
        float f0 = note_hz(n), d;
        targets(S, n);
        if (S->mode != STR_BOWED && S->gate && ((d = spf(n, STR_DECAY)) != S->decay || f0 != S->f0))
            pluck_decay(S, f0, d);    /* DECAY follows a held string (the render eases the loop gain: ~10 ms) */
        S->f0 = f0;                   /* (the track's tuning: each call's pitches and the loop's delay ease there) */
    }
}

static void str_off(void *vv)
{
    strings_slot_t *S = slot_of((const strings_voice_t *)vv);
    if (!S || !S->gate)
        return;
    S->gate = 0;
    if (S->mode != STR_BOWED)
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

/* the body on a local copy of its filters (locals: the compiler keeps them in registers, out cannot alias them);
 * dry: the instrument's dry share */
static inline float body(dsp_bp_t *bd, float x, float dry)
{
    return dry * x + dsp_bp(&bd[0], x) + dsp_bp(&bd[1], x) + dsp_bp(&bd[2], x);   /* (the gains: in b0) */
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

/* ---- bowed: the frames, in passes (0.2.15) ----
 * Until 0.2.14 one loop did a frame's whole chain: three saws, the comb, the bow's low-pass and envelope, the hair
 * noise and the body's three resonances, some fifty values live at once on a chip with sixteen registers: the
 * target's loop was 487 instructions a frame, 108 of them loads and stores of values spilled to the stack, and it
 * ran from the flash (72 per mille a voice on the device, 590 cycles a frame; a VA voice of two saws takes 143).
 * Now each part is its own short loop over the call's frames (at most a control tick), a handful of values each,
 * handing the next its result through scratch in the slot (the 4 KB the plucked lines use: the comb's line takes
 * 2 KB of it as floats, the scratch the rest), and the loops run from RAM (groove.h GRV_RAM), out of the flash
 * cache's way. The same operations in the same order on every sample: the same output to the bit, but for the
 * comb's line, which held 16-bit floats (12 bits of mantissa) and now holds floats: its taps differ by their
 * rounding, 72 dB under the comb's own signal. The hair-noise pass is skipped when NOISE is at nothing. */
#define BOW_MASK (STR_BOW_LINE - 1u)
#define BOW_CHUNK 64u                 /* frames a pass (the scratch holds five such runs behind the line) */
typedef char grv_bow_scratch_fits[STR_BOW_LINE + 5u * BOW_CHUNK <= STR_LINE_FRAMES ? 1 : -1];

/* a player's band-limited saw over n frames: st its phase and increment (ramping by dinc) */
GRV_RAM static void bow_saw(float *x, uint32_t n, float *st, float dinc, float inv)
{
    float ph = st[0], inc = st[1];
    uint32_t i;
    for (i = 0; i < n; i++) {
        x[i] = 2.0f * ph - 1.0f - osc_blep(ph, inc, inv);
        ph = osc_wrap(ph + inc);
        inc += dinc;
    }
    st[0] = ph, st[1] = inc;
}

/* the third player's saw, with the second's (t) into the first's at the section's level: x += b2 * (t + saw) */
GRV_RAM static void bow_saw_mix(float *x, const float *t, uint32_t n, float *st, float dinc, float inv, float b2)
{
    float ph = st[0], inc = st[1];
    uint32_t i;
    for (i = 0; i < n; i++) {
        float s = t[i] + (2.0f * ph - 1.0f - osc_blep(ph, inc, inv));
        ph = osc_wrap(ph + inc);
        inc += dinc;
        x[i] += b2 * s;
    }
    st[0] = ph, st[1] = inc;
}

/* the bow-position comb, in place: the sum less STR_COMB of itself di + df frames back, the fundamental's loss
 * given back (m) */
GRV_RAM static void bow_comb(float *x, float *line, uint32_t n, uint32_t w, uint32_t di, float df, float m)
{
    float om = 1.0f - df;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float v = x[i];
        line[w & BOW_MASK] = v;
        x[i] = (v - STR_COMB * (line[(w - di) & BOW_MASK] * om + line[(w - di - 1u) & BOW_MASK] * df)) * m;
        w++;
    }
}

/* the bow: two cascaded one-poles toward tgt (st: e1, e2); e: the bow's grip a frame (e2), g: the hair noise's
 * level a frame (a hiss while it moves, more while it bites: e1 ahead of e2) */
GRV_RAM static void bow_env(float *e, float *g, uint32_t n, float *st, float k, float tgt, float nA, float nB)
{
    float e1 = st[0], e2 = st[1];
    uint32_t i;
    for (i = 0; i < n; i++) {
        e1 += k * (tgt - e1);
        e2 += k * (e1 - e2);
        e[i] = e2;
        g[i] = nA * e2 + nB * fm_maxf(e1 - e2, 0.0f);
    }
    st[0] = e1, st[1] = e2;
}

/* the bow's low-pass (the trapezoidal SVF, its coefficients co ramping by dco; ic its two states), in place, then
 * the bow's grip */
GRV_RAM static void bow_lp(float *x, const float *e, uint32_t n, float *co, const float *dco, float *ic)
{
    float a1 = co[0], a2 = co[1], a3 = co[2], da1 = dco[0], da2 = dco[1], da3 = dco[2], ic1 = ic[0], ic2 = ic[1];
    uint32_t i;
    for (i = 0; i < n; i++) {
        float v1, v2, v3;
        a1 += da1;
        a2 += da2;
        a3 += da3;
        v3 = x[i] - ic2;
        v1 = a1 * ic1 + a2 * v3;
        v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        x[i] = v2 * e[i];
    }
    co[0] = a1, co[1] = a2, co[2] = a3;
    ic[0] = ic1, ic[1] = ic2;
}

/* the bow hair: band-passed noise at the frame's level, added */
GRV_RAM static void bow_noise(float *x, const float *g, uint32_t n, dsp_bp_t *f, uint32_t *rng)
{
    dsp_bp_t nb;
    uint32_t i, r = *rng;
    nb.b0 = f->b0, nb.a1 = f->a1, nb.a2 = f->a2, nb.s1 = f->s1, nb.s2 = f->s2;
    for (i = 0; i < n; i++) {
        float z = dsp_bp(&nb, dsp_noise(&r)) * g[i];
        x[i] = x[i] + z;
    }
    f->s1 = nb.s1, f->s2 = nb.s2;
    *rng = r;
}

/* the body: acc = the dry share + the air resonance; then the wood's; then the bridge hill's, the level, into out
 * (returns the peak so far) */
GRV_RAM static void bow_body_a(float *acc, const float *x, uint32_t n, dsp_bp_t *f, float dry)
{
    dsp_bp_t b;
    uint32_t i;
    b.b0 = f->b0, b.a1 = f->a1, b.a2 = f->a2, b.s1 = f->s1, b.s2 = f->s2;
    for (i = 0; i < n; i++)
        acc[i] = dry * x[i] + dsp_bp(&b, x[i]);
    f->s1 = b.s1, f->s2 = b.s2;
}

GRV_RAM static void bow_body_b(float *acc, const float *x, uint32_t n, dsp_bp_t *f)
{
    dsp_bp_t b;
    uint32_t i;
    b.b0 = f->b0, b.a1 = f->a1, b.a2 = f->a2, b.s1 = f->s1, b.s2 = f->s2;
    for (i = 0; i < n; i++)
        acc[i] = acc[i] + dsp_bp(&b, x[i]);
    f->s1 = b.s1, f->s2 = b.s2;
}

GRV_RAM static float bow_body_c(float *out, const float *acc, const float *x, uint32_t n, dsp_bp_t *f, float og,
                                float peak)
{
    dsp_bp_t b;
    uint32_t i;
    b.b0 = f->b0, b.a1 = f->a1, b.a2 = f->a2, b.s1 = f->s1, b.s2 = f->s2;
    for (i = 0; i < n; i++) {
        float y = (acc[i] + dsp_bp(&b, x[i])) * og;
        out[i] += y;
        peak = fm_maxf(peak, fm_fabsf(y));
    }
    f->s1 = b.s1, f->s2 = b.s2;
    return peak;
}

/* (out of line: its chunk loop and the plucked string's loops stay apart in the target's listing: tools/target_budget) */
static __attribute__((noinline)) int bowed_render(strings_slot_t *S, float *out, uint32_t n)
{
    float fn = 1.0f / (float)n, fade, dinc[3], inv[3], b1, co[3], dco[3], D, Df, m, re, im;
    float env[2], k = S->gate ? S->kon : S->koff, tgt = S->gate ? 1.0f : 0.0f;
    float ic[2], og = S->og, nA, nB, peak = 0.0f, st[3][2];
    float *line = S->buf.f, *X = line + STR_BOW_LINE, *T = X + BOW_CHUNK, *E = T + BOW_CHUNK, *G = E + BOW_CHUNK;
    float *A = G + BOW_CHUNK;
    uint32_t p, np, w = S->w, Di, off, i;
    int hiss;
    ease(S);
    for (p = 0; p < 3u; p++) {
        st[p][0] = S->ph[p];
        st[p][1] = S->inc[p];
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
        dinc[p] = (t - st[p][1]) * fn;
        inv[p] = 1.0f / (st[p][1] + 0.5f * (t - st[p][1]));
    }
    /* the bow's low-pass, ramped across the call to where the bow will be */
    svf_coef(bow_cutoff(S), S->sr, &co[0], &co[1], &co[2]);
    dco[0] = (co[0] - S->a1) * fn;
    dco[1] = (co[1] - S->a2) * fn;
    dco[2] = (co[2] - S->a3) * fn;
    co[0] = S->a1;
    co[1] = S->a2;
    co[2] = S->a3;
    /* the bow-position comb a fraction beta of the period back; the fundamental's loss given back */
    {
        float beta = 0.07f + 0.18f * S->pos;
        D = beta * S->sr / S->f0;
        re = 1.0f - STR_COMB * fm_cosf(FM_TWO_PI * beta);
        im = STR_COMB * fm_sinf(FM_TWO_PI * beta);
        m = fm_powf(re * re + im * im, -0.35f);
    }
    D = fm_clampf(D, 1.0f, (float)(STR_BOW_LINE - 4u));   /* (a quarter period: 368 frames at the lowest note) */
    Di = (uint32_t)D;
    Df = D - (float)Di;
    /* bow hair: a hiss while the bow moves, more while it bites (e1 ahead of e2) */
    nA = S->nz * 0.012f;
    nB = fm_minf(S->nz, 1.5f) * 0.25f;   /* (a widened NOISE: more air on the bow, never a bigger scrape) */
    hiss = S->nz > 1e-4f || S->nbp.s1 != 0.0f || S->nbp.s2 != 0.0f;   /* (NOISE at nothing and its band rung out:
                                                                        * the pass adds nothing) */
    env[0] = S->e1, env[1] = S->e2;
    ic[0] = S->ic1, ic[1] = S->ic2;
    for (off = 0; off < n; off += i) {
        i = n - off < BOW_CHUNK ? n - off : BOW_CHUNK;
        GRV_FAR(bow_saw)(X, i, st[0], dinc[0], inv[0]);
        if (np > 1u) {
            GRV_FAR(bow_saw)(T, i, st[1], dinc[1], inv[1]);
            GRV_FAR(bow_saw_mix)(X, T, i, st[2], dinc[2], inv[2], b1);
        }
        GRV_FAR(bow_comb)(X, line, i, w, Di, Df, m);
        GRV_FAR(bow_env)(E, G, i, env, k, tgt, nA, nB);
        GRV_FAR(bow_lp)(X, E, i, co, dco, ic);
        if (hiss)
            GRV_FAR(bow_noise)(X, G, i, &S->nbp, &S->rng);
        GRV_FAR(bow_body_a)(A, X, i, &S->body[0], BODY_DRY);
        GRV_FAR(bow_body_b)(A, X, i, &S->body[1]);
        peak = GRV_FAR(bow_body_c)(out + off, A, X, i, &S->body[2], og, peak);
        w += i;
    }
    S->a1 = co[0];
    S->a2 = co[1];
    S->a3 = co[2];
    S->e1 = fm_flush(env[0]);
    S->e2 = fm_flush(env[1]);
    S->ic1 = fm_flush(ic[0]);
    S->ic2 = fm_flush(ic[1]);
    for (p = 0; p < 3u; p++) {
        S->ph[p] = st[p][0];
        S->inc[p] = st[p][1];
    }
    for (p = 0; p < 3u; p++)
        dsp_bp_flush(&S->body[p]);
    dsp_bp_flush(&S->nbp);
    S->w = w & BOW_MASK;
    S->quiet = !S->gate && env[1] < 1e-4f && peak < STR_SILENT ? S->quiet + n : 0u;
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

static __attribute__((noinline)) int plucked_render(strings_slot_t *S, float *out, uint32_t n)
{
    float fn = 1.0f / (float)n, fade, d0[2], dd[2], gl, c, g2 = fm_minf(S->ens, 1.0f), og = S->og, peak = 0.0f;
    float s0 = S->s[0], s1 = S->s[1], es = S->es, es2 = S->es2, ec = S->ec, nl = S->nlev, beta = S->beta;
    float dc = S->dc, op = S->op, amp = S->amp, n0 = S->n0;
    uint32_t i, k, nl2 = S->ens > 0.0f ? 2u : 1u, w = S->w, t = S->t, rng = S->rng;
    const pl_model_t *M = PLM(S);
    /* (an electric's pickup comb: the pluck's shape again, a part of the period later, taken off: its window is
     * that much longer) */
    const float pick = M->pick, pp = PL_PICK(S), dry = str_body(S)->dry;
    uint32_t wlen = (pick > 0.0f ? (uint32_t)(S->n0 * (1.0f + pp)) : (uint32_t)S->n0) + 64u;
    uint32_t toff = (uint32_t)(0.010f * S->sr * S->ens);
    const uint32_t sh = S->rsh < ENGINE_RATES ? S->rsh : 0u;
    const float kdc = dsp_c1(0.003f, sh), knl = dsp_kpow(M->nz_k, sh), shelf = STR_SHELF[sh] * M->shelf;
    int16_t *b0 = S->buf.q[0], *b1 = S->buf.q[1];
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
    /* the loop's read delay: the period (with the vibrato, a third as deep for a pizzicato: a plucked note is
     * barely bent; and the pluck's own pull on the pitch, falling back) minus the loop filter's phase delay, ramped
     * across the call */
    for (k = 0; k < nl2; k++) {
        float cents = vibrato(S, k, n, fade) * M->vib + PL_DET[k] * 7.0f * S->ens + PL_BEND(S);
        float f = S->f0 * fm_exp2f(cents * (1.0f / 1200.0f)), w0 = FM_TWO_PI * f / S->sr;
        float tgt = fm_clampf(S->sr / f - lp_delay(c, w0), 3.5f, (float)(STR_LINE_FRAMES - 8u));
        d0[k] = S->rd[k] > 0.0f ? S->rd[k] : tgt;
        dd[k] = (tgt - d0[k]) * fn;
    }
    if (PL_BEND(S) != 0.0f) {         /* the pull falls back over the instrument's time */
        PL_BEND(S) *= fm_exp2f(-(float)n * 1442.7f / (M->bend_ms * S->sr));
        if (PL_BEND(S) < 0.02f)
            PL_BEND(S) = 0.0f;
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
        o = body(bd, z, dry) * og;                                                                                 \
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
            if (pick > 0.0f && u >= pp && u - pp < 1.0f) {   /* the pickup hears the string pp of it along */
                float u2 = u - pp, xx = u2 < 0.5f ? 2.0f * u2 : 2.0f - 2.0f * u2, s2;
                float bb = k ? fm_minf(beta * 1.3f, 0.5f) : beta;
                s2 = xx < bb ? xx / bb : (1.0f - xx) / (1.0f - bb);
                sh -= pick * (u2 < 0.5f ? s2 : -s2);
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
    S->t = (uint16_t)t;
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
    {   /* STRUM: a chord's clock runs on its first note's frames; a note waits its place out in silence */
        uint32_t g;
        for (g = 0; g < STRUM_GROUPS; g++)
            if (grv_strum[g].n && grv_strum[g].slot[0] == v->slot && grv_strum[g].gen[0] == S->gen) {
                grv_strum[g].now += n << S->rsh;
                grv_strum[g].fresh = 0;
            }
        if (S->wait) {
            uint32_t k = S->wait < n ? S->wait : n;
            S->wait = (uint16_t)(S->wait - k);
            out += k;
            n -= k;
            if (!n)
                return 1;
        }
    }
    alive = S->mode == STR_BOWED ? bowed_render(S, out, n) : plucked_render(S, out, n);
    if (!alive) {
        S->busy = 0;
        v->live = 0;
    }
    return alive;
}

const engine_ops_t STRINGS_OPS = {"STRINGS", str_on, str_off, str_render};
