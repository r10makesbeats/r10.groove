/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The punch-in / step FX (docs/DESIGN.md § Punch-in and step FX): 32 momentary FX for the performance layer, two
 * pages of 16 on the white keys, up to 4 values each (FXP_PARAMS: raw values, set live: fxp_set). Each fades in
 * over 8 ms when engaged and out over 8 ms when released (a crossfade with the dry: no click), and stops costing
 * anything once faded out. The fade gain's goal while held is the FX's MIX (or DEPTH): a turned MIX slews at the
 * fade's pace. Tempo-aware ones take the 16th's length (spstep) at engage.
 *
 * Eighteen of them play from one shared capture buffer (8,192 frames of 12-bit stereo): STUTTER, TAPE STOP, BRAKE,
 * PITCH DROP, ECHO FREEZE, REVERSE, OCTAVE DOWN, WOBBLE, HALF TIME, ROLL, SCRATCH, BACKSPIN, SPIN-UP, RISER, JET,
 * GRAIN, OCTAVE UP, DOUBLE TIME. One of these runs at a time: engaging another fades the running one out first,
 * then starts the new one. The capture starts at the engage and records at the full rate when what the FX needs
 * fits (186 ms), else at 1/2, 1/3 .. 1/16 of it (the buffer's averaged frames), as a sampler holds a long sample at
 * a lower rate: long repeats and slow stops are darker (a low-pass follows the rate). A loop's or a chunk's ends
 * are crossfaded over 3 ms against what was recorded past them. SCRATCH and BACKSPIN work on what played before
 * the engage: while the punch-in layer is open (or the step-FX lane has one coming) and no capture FX runs, the
 * buffer keeps a pre-roll of the target at half rate (372 ms). A loop's choice (a RATE, a SIZE) turned while it
 * plays starts it over (a fade out, a new capture: the first repeat is the live sound again).
 *
 * Eleven stack on top (in this order): LP FILTER, HP FILTER, KILL LOW, KILL MID, KILL HIGH, VOWEL, LOFI
 * RADIO, RING, BITCRUSH, GATE CHOP, SIDECHAIN PUMP. Chop and pump count from their engage (the layer above can
 * engage on a step).
 *
 * Three play through the send buses (DUB THROW, WASH, ECHO OUT): fxp_sends gives the mix what the target adds into
 * each bus, what its dry keeps and the DELAY's / REVERB's values while they sound (their tails let go over 1.5 s).
 *
 * Never louder than the dry (0.3.8, the owner's rule; § Punch-in and step FX): fxp_process measures the target
 * before the punch-ins and after them and holds the output's peak and short-term mean square under the dry's with
 * one gain of at most 1 for both sides (the guard, below). No punch-in has a DRIVE, GAIN or boost knob.
 *
 * Cost style (the device's in-order core): per-sample work is adds, multiplies and table reads; anything with an
 * exp, pow, tan or sine runs every 16 frames (or once a block, or once a repeat) and is stepped straight between. */
#include "fx.h"
#include "../voice/cost_tables.h"
#include "fx_dsp.h"
#include "../voice/svf.h"

#define SR GROOVE_SR
#define FADE (1.0f / (0.008f * GROOVE_SR))
#define SLEW (1.0f / (0.005f * GROOVE_SR))   /* the capture FX's own levels (DRY, LEVEL): a 5 ms one-pole */
#define XF 132.0f                     /* 3 ms: loop and chunk crossfades */
#define B(x) (1u << (x))
#define BUFFER_FX (B(FXP_STUTTER) | B(FXP_TAPESTOP) | B(FXP_BRAKE) | B(FXP_PITCHDROP) | B(FXP_FREEZE) |           \
                   B(FXP_REVERSE) | B(FXP_OCTDOWN) | B(FXP_WOBBLE) | B(FXP_HALFTIME) | B(FXP_ROLL) |              \
                   B(FXP_SCRATCH) | B(FXP_BACKSPIN) | B(FXP_SPINUP) | B(FXP_RISER) | B(FXP_JET) | B(FXP_GRAIN) | \
                   B(FXP_OCTUP) | B(FXP_DOUBLE))
#define SEND_FX (B(FXP_THROW) | B(FXP_WASH) | B(FXP_ECHOOUT))
#define HIST_FX (B(FXP_SCRATCH) | B(FXP_BACKSPIN))   /* they read the pre-roll (what played before the engage) */
/* loops whose choices (RATE, SIZE, PATTRN, START, SPEED) start them over when turned while they play */
#define RESTART_FX (B(FXP_STUTTER) | B(FXP_FREEZE) | B(FXP_REVERSE) | B(FXP_HALFTIME) | B(FXP_ROLL) |              \
                    B(FXP_DOUBLE))
/* LP / HP FILTER: CUTOFF's ranges (every place audible on a full mix), the glide from open at the engage and after a
 * turn (a one-pole on the octave, every 16 frames: 95 % in about 30 ms) */
#define LP_LO 80.0f
#define LP_HI 14000.0f
#define HP_LO 40.0f
#define HP_HI 8000.0f
#define LP_OPEN 14.13f                /* log2 18 kHz */
#define HP_OPEN 4.32f                 /* log2 20 Hz */
#define GLIDE16 0.036f
#define RADIO_DRIVE 0.40f             /* LOFI RADIO's drive: its old knob's default (0.3.8: no DRIVE knob) */
/* HALF TIME's and DOUBLE TIME's chunk, steps: an 8th, from a beat line. A whole beat records too dark at 90 BPM (a
 * quarter rate for HALF TIME, a sixth for DOUBLE TIME: docs/DESIGN.md § Punch-in and step FX); an 8th keeps the
 * old default's rate (half; DOUBLE TIME a third) */
#define CHUNK_STEPS 2.0f
#define HIST_D 2u                     /* the pre-roll's rate: GROOVE_SR / 2 (372 ms in the buffer) */
#define TAIL_K (1.0f / (0.5f * GROOVE_SR))   /* the send punch-ins' values let go (95 % in 1.5 s) */
typedef char grv_fxp_ids[FXP_COUNT <= 32u ? 1 : -1];   /* (a bit each in the masks) */

/* ---- the values ------------------------------------------------------------------------------------------------- */
static const char *const L_STUT[7] = {"1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const float S_STUT[7] = {4.0f, 2.6666667f, 2.0f, 1.3333333f, 1.0f, 0.6666667f, 0.5f};
static const char *const L_BAR4[4] = {"1/8", "1/4", "1/2", "1 BAR"};
static const float S_BAR4[4] = {2.0f, 4.0f, 8.0f, 16.0f};
static const char *const L_SWP[5] = {"1/16", "1/8", "1/4", "1/2", "1 BAR"};
static const float S_SWP[5] = {1.0f, 2.0f, 4.0f, 8.0f, 16.0f};
static const char *const L_SIZE4[4] = {"1/16", "1/8", "1/4", "1/2"};
static const float S_SIZE4[4] = {1.0f, 2.0f, 4.0f, 8.0f};
static const char *const L_CHOP[5] = {"1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const float S_CHOP[5] = {2.0f, 1.3333333f, 1.0f, 0.6666667f, 0.5f};
static const char *const L_FRZ[6] = {"1/16", "1/8", "3/16", "1/4", "3/8", "1/2"};
static const float S_FRZ[6] = {1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f};
static const char *const L_PUMP[4] = {"1/2", "1/4", "1/8", "1/16"};
static const float S_PUMP[4] = {8.0f, 4.0f, 2.0f, 1.0f};
static const char *const L_ODN[2] = {"-1 OCT", "-2 OCT"};
static const char *const L_OUP[2] = {"+1 OCT", "+2 OCT"};
static const char *const L_WOB[5] = {"1/2", "1/4", "1/8", "1/16", "1/32"};
static const float S_WOB[5] = {8.0f, 4.0f, 2.0f, 1.0f, 0.5f};
static const char *const L_WSH[3] = {"SINE", "TRI", "RANDOM"};
static const char *const L_HSPD[3] = {"1/2", "1/3", "1/4"};
static const char *const L_RPAT[5] = {"BUILD", "STEADY", "TRIPLT", "SWING", "RANDOM"};
static const char *const L_RST[3] = {"1/4", "1/8", "1/16"};
static const float S_RST[3] = {4.0f, 2.0f, 1.0f};
static const char *const L_SCR[4] = {"1/4", "1/8", "1/8T", "1/16"};
static const float S_SCR[4] = {4.0f, 2.0f, 1.3333333f, 1.0f};
static const char *const L_SCST[3] = {"BABY", "CHIRP", "TRANS"};
static const char *const L_SPMODE[2] = {"ENGAGE", "RELEASE"};
static const char *const L_THT[7] = {"SAME", "1/16", "1/8", "1/8D", "1/4", "1/4D", "1/2"};
static const int8_t D_THT[7] = {-1, DLY_1_16, DLY_1_8, DLY_1_8D, DLY_1_4, DLY_1_4D, DLY_1_2};
static const char *const L_ETHR[3] = {"1/16", "1/8", "1/4"};
static const float S_ETHR[3] = {1.0f, 2.0f, 4.0f};
static const char *const L_RISE[4] = {"1/2", "1 BAR", "2 BAR", "4 BAR"};
static const float S_RISE[4] = {8.0f, 16.0f, 32.0f, 64.0f};
static const char *const L_JET[5] = {"2 BAR", "1 BAR", "1/2", "1/4", "1/8"};
static const float S_JET[5] = {32.0f, 16.0f, 8.0f, 4.0f, 2.0f};
static const char *const L_RSH[2] = {"SINE", "SQUARE"};

#define PCT(n, d) {n, 0, 100, d, PF_PCT, PC_LIN, 0, PF_NOLOCK, 0, 0.0f, 1.0f}
#define BIP(n, d) {n, -100, 100, d, PF_BIP, PC_LIN, 0, PF_NOLOCK, 0, -1.0f, 1.0f}
#define CH(n, L, d) {n, 0, (int16_t)(sizeof L / sizeof L[0]) - 1, d, PF_ENUM, PC_LIN, 0, PF_NOLOCK, L, 0.0f, 0.0f}
#define SEMI(n, lo, hi, d) {n, lo, hi, d, PF_ST, PC_LIN, 0, PF_NOLOCK, 0, (float)(lo), (float)(hi)}
#define INT(n, lo, hi, d) {n, lo, hi, d, PF_INT, PC_LIN, 0, PF_NOLOCK, 0, (float)(lo), (float)(hi)}
#define HZ(n, d, lo, hi) {n, 0, 100, d, PF_HZ, PC_EXP, 0, PF_NOLOCK, 0, lo, hi}
#define MS(n, d, lo, hi) {n, 0, 100, d, PF_MS, PC_EXP, 0, PF_NOLOCK, 0, lo, hi}
#define NOP {"", 0, 0, 0, PF_INT, PC_LIN, 0, PF_NOLOCK, 0, 0.0f, 0.0f}
#define VOW(n, d) {n, 0, 100, d, PF_VOWEL, PC_LIN, 0, PF_NOLOCK, 0, 0.0f, 4.0f}

const param_def_t FXP_PARAMS[FXP_COUNT][FXP_NPAR] = {
    {CH("RATE", L_STUT, 2), PCT("DECAY", 0), SEMI("PITCH", -12, 12, 0), PCT("MIX", 100)},
    {CH("TIME", L_BAR4, 1), PCT("CURVE", 0), PCT("DARK", 25), PCT("MIX", 100)},
    /* (0.3.8: LP / HP FILTER's third and LOFI RADIO's second were DRIVE: the slot stays, empty, so the others keep
     * their places and a stored value there is ignored: it clamps to the empty slot's 0) */
    {HZ("CUTOFF", 45, LP_LO, LP_HI), PCT("RESO", 20), NOP, PCT("MIX", 100)},   /* (817 Hz) */
    {HZ("CUTOFF", 51, HP_LO, HP_HI), PCT("RESO", 20), NOP, PCT("MIX", 100)},   /* (597 Hz) */
    {INT("BITS", 1, 16, 10), HZ("RATE", 60, 44100.0f, 1378.0f), PCT("JITTER", 0), PCT("MIX", 100)},
    {CH("TIME", L_SIZE4, 1), PCT("DARK", 50), PCT("WOW", 0), PCT("MIX", 100)},
    {CH("RATE", L_CHOP, 2), PCT("DUTY", 50), PCT("EDGE", 70), PCT("DEPTH", 100)},
    {CH("TIME", L_SWP, 2), SEMI("DROP", 1, 24, 12), PCT("CURVE", 0), PCT("MIX", 100)},
    {CH("SIZE", L_FRZ, 2), PCT("LEVEL", 70), PCT("DARKEN", 26), PCT("DRY", 100)},
    {CH("SIZE", L_SIZE4, 1), PCT("SWELL", 0), PCT("TONE", 100), PCT("MIX", 100)},
    {PCT("BAND", 50), NOP, PCT("NOISE", 20), PCT("MIX", 100)},
    {CH("RATE", L_PUMP, 1), PCT("SHAPE", 43), PCT("OFFSET", 0), PCT("DEPTH", 70)},
    {PCT("LEVEL", 70), PCT("TONE", 50), CH("OCT", L_ODN, 0), PCT("DRY", 100)},
    {CH("RATE", L_WOB, 1), PCT("DEPTH", 50), CH("SHAPE", L_WSH, 0), PCT("MIX", 100)},
    {CH("SPEED", L_HSPD, 0), PCT("TONE", 100), PCT("MIX", 100), NOP},
    {CH("PATTRN", L_RPAT, 0), CH("START", L_RST, 1), SEMI("RISE", 0, 12, 0), BIP("FADE", 0)},
    {CH("RATE", L_SCR, 1), PCT("DEPTH", 60), CH("STYLE", L_SCST, 0), PCT("MIX", 100)},
    {CH("TIME", L_BAR4, 1), PCT("SPEED", 60), PCT("CURVE", 50), PCT("MIX", 100)},
    {CH("TIME", L_BAR4, 1), CH("MODE", L_SPMODE, 0), PCT("DARK", 40), PCT("MIX", 100)},
    {PCT("SEND", 80), PCT("FDBK", 80), PCT("TONE", 40), CH("TIME", L_THT, 0)},
    {PCT("SEND", 80), PCT("DECAY", 85), PCT("DAMP", 30), PCT("DRY", 100)},
    {PCT("TAIL", 75), CH("THROW", L_ETHR, 1), PCT("SPACE", 30), PCT("CUT", 100)},
    {CH("TIME", L_RISE, 1), PCT("NOISE", 50), SEMI("PITCH", 0, 24, 12), PCT("FILTER", 60)},
    {HZ("FREQ", 40, 40.0f, 800.0f), PCT("DEPTH", 100), PCT("RESO", 0), NOP},
    {HZ("LOW", 40, 100.0f, 2000.0f), HZ("HIGH", 50, 800.0f, 12000.0f), PCT("DEPTH", 100), NOP},
    {HZ("FREQ", 30, 1000.0f, 12000.0f), PCT("DEPTH", 100), PCT("RESO", 0), NOP},
    {CH("RATE", L_JET, 1), PCT("DEPTH", 80), BIP("FDBK", 60), PCT("MIX", 50)},
    {VOW("VOWEL", 0), PCT("RESO", 60), BIP("SHIFT", 0), PCT("MIX", 100)},
    {HZ("FREQ", 50, 30.0f, 3000.0f), BIP("SWEEP", 0), CH("SHAPE", L_RSH, 0), PCT("MIX", 60)},
    {MS("SIZE", 50, 10.0f, 200.0f), PCT("SPREAD", 50), SEMI("PITCH", 0, 12, 0), PCT("MIX", 100)},
    {PCT("LEVEL", 70), PCT("TONE", 60), CH("OCT", L_OUP, 0), PCT("DRY", 100)},
    {PCT("TONE", 100), PCT("MIX", 100), NOP, NOP},
};
const uint8_t FXP_NP[FXP_COUNT] = {4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 3, 4,
                                   4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 4, 4, 4, 4, 4, 2};
/* the value that is the fade gain's goal while held (a MIX or DEPTH, 0..100), 0xFF: none (1) */
static const uint8_t WET[FXP_COUNT] = {3, 3, 3, 3, 3, 3, 3, 3, 0xFF, 3, 3, 3, 0xFF, 3, 2, 0xFF,
                                       3, 3, 3, 0xFF, 0xFF, 0xFF, 0xFF, 1, 2, 1, 3, 3, 3, 3, 0xFF, 1};

void fxp_defaults(uint32_t id, uint8_t *v)
{
    uint32_t k;
    for (k = 0; k < FXP_NPAR; k++)
        v[k] = id < FXP_COUNT ? (uint8_t)(FXP_PARAMS[id][k].def - FXP_PARAMS[id][k].min) : 0u;
}

/* an old entry's depths (0..1 each, PATTERN_VERSION 2's meaning) as this version's values: the same sound where
 * the knob kept its meaning, the nearest choice where a choice grew, the new values at their defaults */
static uint8_t pct(float u) { return (uint8_t)(int32_t)(fm_clampf(u, 0.0f, 1.0f) * 100.0f + 0.5f); }
static uint8_t nearest(const float *steps, uint32_t n, float want)
{
    uint32_t i, best = 0;
    for (i = 1; i < n; i++)
        if (fm_fabsf(fm_log2f(steps[i] / want)) < fm_fabsf(fm_log2f(steps[best] / want)))
            best = i;
    return (uint8_t)best;
}
/* the old sweeps' DEPTH (0..1: how low, how high it went) as the filters' CUTOFF (raw 0..100) */
static uint8_t cut_of(uint32_t id, float depth)
{
    float hz = id == FXP_SWEEPLP ? 2000.0f * fm_exp2f(-4.32f * depth) : 300.0f * fm_exp2f(3.7f * depth);
    float lo = id == FXP_SWEEPLP ? LP_LO : HP_LO, hi = id == FXP_SWEEPLP ? LP_HI : HP_HI;
    return pct(fm_log2f(hz / lo) / fm_log2f(hi / lo));
}
void fxp_from_v3(uint32_t id, uint8_t *v)
{
    uint8_t o[FXP_NPAR];
    uint32_t k;
    for (k = 0; k < FXP_NPAR; k++)
        o[k] = v[k];
    switch (id) {
    case FXP_SWEEPLP:                 /* TIME DEPTH RESO MODE -> CUTOFF (from DEPTH) RESO, the empty slot, MIX 100 */
    case FXP_SWEEPHP:
        fxp_defaults(id, v);
        v[0] = cut_of(id, (float)(o[1] > 100u ? 100u : o[1]) * 0.01f);
        v[1] = o[2] > 100u ? v[1] : o[2];
        break;
    case FXP_HALFTIME:                /* SIZE SPEED TONE MIX -> SPEED TONE MIX */
        v[0] = o[1], v[1] = o[2], v[2] = o[3], v[3] = 0u;
        break;
    case FXP_DOUBLE:                  /* SIZE TONE MIX -> TONE MIX */
        v[0] = o[1], v[1] = o[2], v[2] = v[3] = 0u;
        break;
    case FXP_VOWEL:                   /* RATE RANGE RESO MIX: a sweep then, a hand on the vowel now */
        fxp_defaults(id, v);
        break;
    default:
        break;
    }
}

void fxp_from_v2(uint32_t id, uint32_t a8, uint32_t b8, uint8_t *v)
{
    static const uint8_t PICK4[4] = {0, 2, 4, 6};   /* STUTTER 1/4 1/8 1/16 1/32 */
    float a = (float)a8 * (1.0f / 255.0f), b = (float)b8 * (1.0f / 255.0f);
    uint32_t i4 = a >= 1.0f ? 3u : (uint32_t)(int32_t)(a * 4.0f), i3 = a >= 1.0f ? 2u : (uint32_t)(int32_t)(a * 3.0f);
    fxp_defaults(id, v);
    switch (id) {
    case FXP_STUTTER: v[0] = PICK4[i4]; v[1] = pct(b); break;
    case FXP_TAPESTOP: v[0] = nearest(S_BAR4, 4u, 2.0f * fm_exp2f(3.0f * a)); v[1] = pct(b); break;
    case FXP_SWEEPLP:
    case FXP_SWEEPHP: v[0] = cut_of(id, b); break;
    case FXP_CRUSH: v[0] = (uint8_t)(int32_t)(16.0f - 13.0f * a + 0.5f) - 1u; v[1] = pct(b); break;
    case FXP_BRAKE: v[0] = nearest(S_SIZE4, 4u, fm_exp2f(3.0f * a)); v[1] = pct(b); break;
    case FXP_CHOP: v[0] = (uint8_t)(2u * i3); v[1] = pct((0.15f + 0.5f * b) * 1.25f); break;
    case FXP_PITCHDROP: v[0] = nearest(S_SWP, 5u, 1.0f + 15.0f * a); v[1] = (uint8_t)(int32_t)(23.0f * b + 0.5f); break;
    case FXP_FREEZE: v[0] = a < 0.34f ? 1u : a < 0.67f ? 2u : 3u; v[1] = pct(b); break;
    case FXP_REVERSE: v[0] = (uint8_t)(2u - i3); v[3] = pct(b); break;
    case FXP_HALFTIME: v[2] = pct(b); break;   /* (its SIZE is gone: an 8th) */
    case FXP_RADIO: v[0] = pct(a); break;   /* (b was its DRIVE: fixed since 0.3.8) */
    case FXP_PUMP: v[0] = a < 0.5f ? 1u : 2u; v[3] = pct(b); break;
    case FXP_OCTDOWN: v[0] = pct(a); v[1] = pct(b); break;
    case FXP_WOBBLE: v[0] = (uint8_t)i4; v[1] = pct(b); break;
    case FXP_ROLL: v[1] = a < 0.5f ? 0u : 1u; break;
    default: break;
    }
}

/* ---- the state -------------------------------------------------------------------------------------------------- */
typedef struct {
    float g[FXP_COUNT];               /* fade gains (to the MIX while held, to 0 let go) */
    uint32_t held, snd, tail;         /* held; still sounding (fade-outs included); SPIN-UP's release tail */
    int32_t bfx, bpend;               /* the capture's FX now (-1 none), one waiting for it */
    uint32_t t, D, dc, cw;            /* frames since its engage; decimation, its count, the capture frames */
    float acl, acr;                   /* the decimation's sums */
    float L, F, rp, sh, gs, gk, lpc, fz;   /* loop / chunk length; xfade; read position; shifter phase; repeat
                                       * gain, its factor a frame; the rate's low-pass; ROLL / STUTTER's last length */
    float rl, lstart, lcur, rr, rq;   /* ROLL: repeats left, the repeat's start and length; its speed, the last one's */
    float ph, iL, cap;                /* the place in a loop or chunk; 1 / L; frames the loop's capture holds */
    float lp[2], lp2[2];              /* the capture FX's low-passes */
    float iD, kc, kv, kv2, wd, wdd;   /* 1 / D; a coefficient, a speed and its step (updated every 16 frames);
                                       * a delay (WOBBLE, JET) and its step */
    float sa, sb;                     /* the capture FX's two own levels (DRY, LEVEL), slewed */
    float fbl, fbr;                   /* JET: what feeds back into the capture */
    float ga[3], gb[3];               /* GRAIN's two heads: start, offset back, speed */
    float rw0, rw1;                   /* WOBBLE RANDOM's last and next goals */
    uint32_t kk, wlim, hon, hn, norec, rng, rst, trel;   /* repeat or chunk count; frames to record (0: as long as it
                                       * plays); the pre-roll writes, its frames held; not recording; the noise; a
                                       * restart waiting (a choice turned); SPIN-UP's release frame */
    float base;                       /* SCRATCH / BACKSPIN: the pre-roll's end at the engage */
    uint8_t sv[FXP_NPAR];             /* the loop's choices at its start */
    uint32_t tt[FXP_COUNT];           /* frames since each one's engage */
    svf_coef_t sq[2];                 /* the sweeps' coefficients (every 16 frames) */
    svf_t sw[2][2];                   /* the sweeps' filters */
    svf_coef_t kq[8];                 /* the kills (LOW: 0 1, MID: 2-5, HIGH: 6 7), a block */
    svf_t kf[8][2];                   /* .. their filters, a channel each */
    svf_coef_t vq[2];                 /* VOWEL's two formants (every 16 frames) */
    svf_t vf[2][2];
    svf_coef_t nq;                    /* RISER's noise band; its high-pass on the sum */
    svf_t nf, hf[2];
    svf_coef_t hq;
    float chph, cr[2], rad[4], pump;  /* crush's phase; held samples; radio's filters; pump's gain */
    float gate, rc, rs, rkc, rks;     /* chop's gate; RING's carrier (a rotating phasor) and its step */
    float tw[3], thr0[2], dry0, bus0;   /* the send punch-ins: their values' weights, last block's gains */
    float fc[2], vpos;                /* LP / HP FILTER's cutoffs now (octaves: log2 Hz); VOWEL's place now (0..4) */
    float gpos;                       /* the grid's place at the next process call's start, steps (< 0: no grid) */
    float w0;                         /* HALF TIME, DOUBLE TIME: frames from the engage to their first beat line */
    float bar;                        /* the playing pattern's bar in 16ths (fxp_bar; 16: 4/4) */
    /* the guard (0.3.8, below): its gain now and the goal it follows; the dry's short mean square and the
     * output's (as it leaves); the reference's two windows (the dry's peak and short mean square: this window's, the one
     * before's), the frames into this one; it runs; the punch-ins fxp_sounding keeps on while the gain comes back
     * to 1 */
    float gg, gt, gmd, gmw, gpc, gpp, gmc, gmp;
    float gad, gaw, gac;              /* .. the dry's and the output's averages (1 s), the average's reference */
    uint32_t gn, gon, gkeep;
} pin_t;
typedef char grv_pin_fits[sizeof(pin_t) <= FXP_STATE_WORDS * 4u ? 1 : -1];
#define PS(p) ((pin_t *)(void *)(p)->st)

void fxp_reset(fxp_t *p)
{
    pin_t *s = PS(p);
    uint32_t i;
    for (i = 0; i < FXP_STATE_WORDS; i++)
        p->st[i] = 0u;
    s->bfx = s->bpend = -1;
    s->D = 1u;
    s->rng = 0x9E3779B9u;
    s->rc = 1.0f;
    s->thr0[0] = s->thr0[1] = 0.0f;
    s->dry0 = s->bus0 = 1.0f;
    s->gpos = -1.0f;
    s->bar = 16.0f;
    p->req_on = p->req_off = 0u;
    p->arm_lane = 0u;
}

void fxp_init(fxp_t *p, void *mem, uint32_t bytes)
{
    uint32_t i;
    uint8_t v[FXP_NPAR];
    p->cap = (uint8_t *)mem;
    p->capn = FXP_CAP_FRAMES;         /* a power of two (the ring's index is masked) */
    while (p->capn > 64u && (!mem || p->capn * 3u > bytes))
        p->capn >>= 1;
    if (!mem)
        p->capn = 0u;
    for (i = 0; i < FXP_COUNT; i++) {
        fxp_defaults(i, v);
        fxp_values(p, i, v);
    }
    p->arm = 0u;
    fxp_reset(p);
}

void fxp_set(fxp_t *p, uint32_t id, uint32_t k, float raw)
{
    const param_def_t *d;
    if (id >= FXP_COUNT || k >= FXP_NPAR)
        return;
    d = &FXP_PARAMS[id][k];
    raw = fm_clampf(raw, (float)d->min, (float)d->max);
    p->v[id][k] = (int8_t)(raw < 0.0f ? raw - 0.5f : raw + 0.5f);
}
void fxp_values(fxp_t *p, uint32_t id, const uint8_t *v)
{
    uint32_t k;
    if (id >= FXP_COUNT || !v)
        return;
    for (k = 0; k < FXP_NPAR; k++)
        fxp_set(p, id, k, (float)(FXP_PARAMS[id][k].min + (int32_t)v[k]));
}
void fxp_engage(fxp_t *p, uint32_t id, const uint8_t *v)
{
    if (id >= FXP_COUNT)
        return;
    fxp_values(p, id, v);
    p->req_off &= ~(1u << id);
    p->req_on |= 1u << id;
}
void fxp_release(fxp_t *p, uint32_t id)
{
    if (id >= FXP_COUNT)
        return;
    p->req_on &= ~(1u << id);
    p->req_off |= 1u << id;
}
uint32_t fxp_sounding(const fxp_t *p) { return PS(p)->snd | PS(p)->held | PS(p)->gkeep; }
void fxp_clock(fxp_t *p, float pos) { PS(p)->gpos = pos; }
void fxp_bar(fxp_t *p, uint32_t bar) { PS(p)->bar = (float)(bar >= 1u && bar <= 64u ? bar : 16u); }
/* a time of the tables in 16ths as it runs: the ones named in bars (16 and up: 1 BAR, 2 BAR, 4 BAR) by the playing
 * pattern's bar (at 4/4 a factor of exactly 1), the note values as they are */
static inline float bar_steps(const pin_t *s, float steps)
{
    return steps >= 16.0f ? steps * (s->bar * (1.0f / 16.0f)) : steps;
}

/* a value as a choice index (its table's), a 0..1 amount (a PCT), or raw */
static uint32_t ci(const fxp_t *p, uint32_t id, uint32_t k)
{
    int32_t i = p->v[id][k], hi = FXP_PARAMS[id][k].max;
    return i < 0 ? 0u : i > hi ? (uint32_t)hi : (uint32_t)i;
}
#define U(id, k) ((float)p->v[id][k] * 0.01f)
#define RAW(id, k) ((float)p->v[id][k])

/* ---- the capture ------------------------------------------------------------------------------------------------ */
GRV_INLINE void cap_put(fxp_t *p, float l, float r)
{
    pin_t *s = PS(p);
    if (s->D == 1u) {
        fxu_put12x2(p->cap, s->cw & (p->capn - 1u), l, r);
        s->cw++;
        return;
    }
    s->acl += l;
    s->acr += r;
    if (++s->dc >= s->D) {
        float k = s->iD;
        fxu_put12x2(p->cap, s->cw & (p->capn - 1u), s->acl * k, s->acr * k);
        s->cw++;
        s->dc = 0u;
        s->acl = s->acr = 0.0f;
    }
}

/* the capture at time tau (frames since the engage, fractional); 0 if it is not captured yet (then the caller
 * plays the live input, which is what it would hold) */
GRV_INLINE int cap_get(const fxp_t *p, float tau, float *l, float *r)
{
    const pin_t *s = PS(p);
    float q = s->D == 1u ? tau : (tau - 0.5f * (float)(s->D - 1u)) * s->iD, fr, la, ra, lb, rb;
    uint32_t i0, i1, msk = p->capn - 1u;
    if (q < 0.0f)
        q = 0.0f;
    if (s->cw == 0u || q > (float)(s->cw - 1u))
        return 0;
    i0 = (uint32_t)(int32_t)q;
    fr = q - (float)i0;
    i1 = i0 + 1u < s->cw ? i0 + 1u : i0;
    fxu_get12x2(p->cap, i0 & msk, &la, &ra);
    fxu_get12x2(p->cap, i1 & msk, &lb, &rb);
    *l = la + fr * (lb - la);
    *r = ra + fr * (rb - ra);
    return 1;
}
GRV_INLINE void cap_or(const fxp_t *p, float tau, float xl, float xr, float *l, float *r)
{
    if (!cap_get(p, tau, l, r))
        *l = xl, *r = xr;
}

/* the pre-roll x frames (output rate) back from its end at the engage; silence past what it holds */
GRV_INLINE void hist_get(const fxp_t *p, float x, float *l, float *r)
{
    const pin_t *s = PS(p);
    float q = s->base - 1.0f - x * s->iD, fr, la, ra, lb, rb;
    int32_t i0;
    uint32_t msk = p->capn - 1u;
    if (x < 0.0f)
        q = s->base - 1.0f;
    if (q < s->base - (float)s->hn) {
        *l = *r = 0.0f;
        return;
    }
    i0 = (int32_t)fm_floorf(q);
    fr = q - (float)i0;
    fxu_get12x2(p->cap, (uint32_t)i0 & msk, &la, &ra);
    fxu_get12x2(p->cap, (uint32_t)(i0 + 1) & msk, &lb, &rb);
    if ((float)(i0 + 1) > s->base - 1.0f)
        lb = la, rb = ra;
    *l = la + fr * (lb - la);
    *r = ra + fr * (rb - ra);
}

/* the decimation for a span of frames (and the span, shortened by halving when even 1/16 cannot hold it) */
static uint32_t rate_for(const fxp_t *p, float *span, float *len)
{
    float room = (float)(p->capn - 8u);
    uint32_t D = (uint32_t)(int32_t)(*span / room) + 1u;
    while (D > 16u && len) {
        *len *= 0.5f;
        *span *= 0.5f;
        D = (uint32_t)(int32_t)(*span / room) + 1u;
    }
    return D > 16u ? 16u : D;
}

static float tri(float x)             /* a triangle 0..1..0 over a cycle of x */
{
    x -= fm_floorf(x);
    return x < 0.5f ? 2.0f * x : 2.0f - 2.0f * x;
}

/* the pre-roll: from scratch, at HIST_D */
static void hist_start(fxp_t *p)
{
    pin_t *s = PS(p);
    s->hon = 1u;
    s->hn = 0u;
    s->cw = 0u;
    s->dc = 0u;
    s->D = HIST_D;
    s->iD = 1.0f / (float)HIST_D;
    s->acl = s->acr = 0.0f;
}

/* frames from `at` frames into this process call to the next beat line (4 steps; 0 on one, or with no grid: stopped).
 * A press up to a 64th past the line counts as on it */
static float beat_wait(const pin_t *s, float at, float sp)
{
    float b, f;
    if (s->gpos < 0.0f)
        return 0.0f;
    b = (s->gpos + at / sp) * 0.25f;
    f = b - fm_floorf(b);
    return f < 0.0625f ? 0.0f : (1.0f - f) * 4.0f * sp;
}

static void start_buffer(fxp_t *p, uint32_t id, float sp, float at)
{
    pin_t *s = PS(p);
    float span = 0.0f, len = 0.0f, two = 1.0f;
    uint32_t k;
    s->bfx = (int32_t)id;
    s->t = 0u;
    s->rp = 0.0f;
    s->sh = 0.0f;
    s->gs = 1.0f;
    s->gk = 1.0f;
    s->fz = 0.0f;
    s->ph = 0.0f;
    s->w0 = 0.0f;
    s->kk = 0u;
    s->rr = s->rq = 1.0f;
    s->rst = 0u;
    s->norec = 0u;
    s->fbl = s->fbr = 0.0f;
    s->lp[0] = s->lp[1] = s->lp2[0] = s->lp2[1] = 0.0f;
    for (k = 0; k < FXP_NPAR; k++)
        s->sv[k] = (uint8_t)ci(p, id, k);
    s->sa = id == FXP_FREEZE ? U(id, 3) : id == FXP_OCTDOWN || id == FXP_OCTUP ? U(id, 0) : 1.0f;
    s->sb = id == FXP_FREEZE ? U(id, 1) : id == FXP_OCTDOWN || id == FXP_OCTUP ? U(id, 3) : 1.0f;
    if (HIST_FX & (1u << id)) {       /* the pre-roll stops where it is: these read it back */
        s->base = (float)s->cw;
        s->hn = s->hon ? (s->hn < p->capn - 4u ? s->hn : p->capn - 4u) : 0u;
        s->hon = 0u;
        s->norec = 1u;
        s->D = HIST_D;
        s->iD = 1.0f / (float)HIST_D;
        s->L = (id == FXP_SCRATCH ? S_SCR[ci(p, id, 0)] : bar_steps(s, S_BAR4[ci(p, id, 0)])) * sp;
        s->F = XF;
        s->wlim = 0u;
        s->lpc = fxu_lpc(0.4f * SR / (float)HIST_D, SR);
        s->kc = 1.0f;
        s->kv = s->kv2 = 0.0f;
        s->wd = s->wdd = 0.0f;
        return;
    }
    s->hon = 0u;
    s->cw = 0u;
    s->dc = 0u;
    s->acl = s->acr = 0.0f;
    switch (id) {
    case FXP_STUTTER:
        len = S_STUT[ci(p, id, 0)] * sp;
        two = RAW(id, 2) > 0.0f ? 2.0f : 1.0f;   /* (pitched up: a repeat reads up to twice its length) */
        span = two * len + XF + 4.0f;
        break;
    case FXP_ROLL:
        len = S_RST[ci(p, id, 1)] * sp;
        two = RAW(id, 2) > 0.0f ? 2.0f : 1.0f;
        span = two * len + XF + 4.0f;
        s->rl = 2.0f;
        break;
    case FXP_FREEZE:
        len = S_FRZ[ci(p, id, 0)] * sp;
        span = len + XF + 4.0f;
        break;
    case FXP_REVERSE:
        len = S_SIZE4[ci(p, id, 0)] * sp;
        span = 2.0f * len + 2.0f * XF + 4.0f;
        break;
    case FXP_HALFTIME:
        len = CHUNK_STEPS * sp;
        span = (float)(1u + ci(p, id, 0)) * len + 2.0f * XF + 4.0f;   /* (the read lags up to (m - 1) chunks) */
        s->w0 = beat_wait(s, at, sp);
        break;
    case FXP_DOUBLE:
        len = CHUNK_STEPS * sp;
        span = 1.5f * len + 2.0f * XF + 4.0f;   /* (the second pass's start reads its chunk 1.5 chunks back) */
        s->w0 = beat_wait(s, at, sp);
        break;
    case FXP_TAPESTOP:
        len = bar_steps(s, S_BAR4[ci(p, id, 0)]) * sp;
        span = len * (1.0f - 1.0f / (2.0f + 2.0f * U(id, 1))) + 8.0f;
        break;
    case FXP_BRAKE:
        len = S_SIZE4[ci(p, id, 0)] * sp;
        span = len * (2.0f / 3.0f) + 8.0f;
        break;
    case FXP_SPINUP:
        len = bar_steps(s, S_BAR4[ci(p, id, 0)]) * sp;
        span = 0.5f * len + XF + 64.0f;   /* (up to speed it plays half the spin late: in time) */
        break;
    case FXP_PITCHDROP:
    case FXP_OCTDOWN:
        len = bar_steps(s, S_SWP[ci(p, FXP_PITCHDROP, 0)]) * sp;   /* PITCH DROP's glide */
        span = 1100.0f;
        break;
    case FXP_GRAIN:
        span = 12000.0f;              /* (the heads reach back up to ~300 ms: half rate) */
        break;
    case FXP_RISER:
        len = bar_steps(s, S_RISE[ci(p, id, 0)]) * sp;
        span = 1200.0f;
        break;
    default:                          /* WOBBLE, JET, OCT UP: a short line */
        span = 1200.0f;
        break;
    }
    if (len < 16.0f && (BUFFER_FX & ~(B(FXP_PITCHDROP) | B(FXP_OCTDOWN) | B(FXP_WOBBLE) | B(FXP_JET) | B(FXP_OCTUP)
                                      | B(FXP_GRAIN) | B(FXP_RISER))) >> id & 1u)
        len = 16.0f;
    s->D = rate_for(p, &span, id == FXP_TAPESTOP || id == FXP_BRAKE || id == FXP_SPINUP ? 0 : &len);
    if (id == FXP_TAPESTOP || id == FXP_BRAKE) {   /* a stop that cannot be held: shorter */
        float most = (float)(p->capn - 8u) * 16.0f;
        if (span > most)
            len *= most / span;
    }
    s->L = len;
    s->iL = 1.0f / fm_maxf(len, 1.0f);
    s->F = fm_minf(XF, 0.25f * len);
    s->cap = two * len + s->F;
    s->lcur = id != FXP_ROLL ? len : s->sv[0] == 2u ? len * (2.0f / 3.0f) : s->sv[0] == 3u ? len * (4.0f / 3.0f) : len;
    s->lstart = len;
    if (id == FXP_STUTTER)
        s->gk = 1.0f - U(id, 1) * 0.6f * s->iL;
    s->wlim = id == FXP_STUTTER || id == FXP_FREEZE || id == FXP_ROLL
                  ? (uint32_t)(int32_t)(two * len + s->F) + 2u * s->D + 2u : 0u;   /* the loop and its tail */
    s->lpc = s->D > 1u ? fxu_lpc(0.4f * SR / (float)s->D, SR) : 1.0f;
    s->iD = 1.0f / (float)s->D;
    s->kc = 1.0f;
    s->kv = id == FXP_SPINUP ? (ci(p, id, 1) ? 1.0f : 0.0f) : 1.0f;
    s->kv2 = 0.0f;
    s->wd = 2.0f;
    s->wdd = 0.0f;
    s->ga[0] = s->gb[0] = 0.0f;
    s->ga[1] = s->gb[1] = 64.0f;
    s->ga[2] = s->gb[2] = 1.0f;
    s->rw0 = s->rw1 = 0.5f;
}

/* the granular shifter: two heads 1024 frames apart in delay, sin^2 windows; r the speed (0.5: an octave down) */
#define SHW 1024.0f
GRV_INLINE void shifter(fxp_t *p, float r, float xl, float xr, float *ol, float *orr)
{
    pin_t *s = PS(p);
    float ph = s->sh, ph2 = ph + 0.5f, c, w1, w2, al, ar, bl, br;
    if (ph2 >= 1.0f)
        ph2 -= 1.0f;
    c = fm_sin_turns(ph + 0.25f);    /* cos 2 pi ph */
    w1 = 0.5f - 0.5f * c;
    w2 = 0.5f + 0.5f * c;
    cap_or(p, (float)s->t - ph * SHW, xl, xr, &al, &ar);
    cap_or(p, (float)s->t - ph2 * SHW, xl, xr, &bl, &br);
    *ol = w1 * al + w2 * bl;
    *orr = w1 * ar + w2 * br;
    s->sh += (1.0f - r) * (1.0f / SHW);
    if (s->sh >= 1.0f)
        s->sh -= 1.0f;
}

/* the same with triangle windows (they sum to 1 as well: no sine a frame), either way of speed (r > 1: up) */
#define SHW2 1536.0f
GRV_INLINE void shifter_tri(fxp_t *p, float r, float xl, float xr, float *ol, float *orr)
{
    pin_t *s = PS(p);
    float ph = s->sh, ph2 = ph + 0.5f, w1, al, ar, bl, br;
    if (ph2 >= 1.0f)
        ph2 -= 1.0f;
    w1 = ph < 0.5f ? 2.0f * ph : 2.0f - 2.0f * ph;   /* 0 where its head jumps */
    cap_or(p, (float)s->t - 2.0f - ph * SHW2, xl, xr, &al, &ar);
    cap_or(p, (float)s->t - 2.0f - ph2 * SHW2, xl, xr, &bl, &br);
    *ol = bl + w1 * (al - bl);
    *orr = br + w1 * (ar - br);
    s->sh += (1.0f - r) * (1.0f / SHW2);
    if (s->sh >= 1.0f)
        s->sh -= 1.0f;
    else if (s->sh < 0.0f)
        s->sh += 1.0f;
}

GRV_INLINE void lp1(float *z, float c, float x) { *z += c * (x - *z) + FXU_DN; }

/* a new GRAIN grain at frame t: how fast (PITCH jitter), how far back (SPREAD, and never past the live sound) */
static void grain_new(fxp_t *p, float *gh, float t, float G)
{
    pin_t *s = PS(p);
    float r = fm_exp2f(RAW(FXP_GRAIN, 2) * (2.0f * fxu_uni(&s->rng) - 1.0f) * (1.0f / 12.0f));
    gh[0] = t;
    gh[2] = r;
    gh[1] = 8.0f + G * fm_maxf(0.0f, r - 1.0f) + U(FXP_GRAIN, 1) * 1.5f * G * fxu_uni(&s->rng);
}

/* one frame of the capture FX: x in, the wet out. id: s->bfx (a constant in the one-FX loops: its switch folds) */
GRV_INLINE void buffer_fx_id(fxp_t *p, uint32_t id, float sp, float xl, float xr, float *yl, float *yr)
{
    pin_t *s = PS(p);
    float t = (float)s->t, L = s->L, F = s->F, ml, mr, ol, orr, w;
    *yl = xl, *yr = xr;
    switch (id) {
    case FXP_STUTTER:
    case FXP_FREEZE: {
        float pos;
        if (t < L)
            break;
        pos = s->ph;                  /* (the place in the repeat: counted, no divide a frame) */
        if (pos >= L) {               /* the next repeat */
            pos -= L;
            s->kk++;
            if (id == FXP_STUTTER) {  /* its pitch: PITCH a repeat (+12 / -24 st at most), inside the capture */
                float st = fm_clampf((float)s->kk * RAW(id, 2), -24.0f, 12.0f);
                s->rq = s->rr;
                s->rr = fm_minf(fm_exp2f(st * (1.0f / 12.0f)), (s->cap - F) * s->iL);
                s->gk = 1.0f - U(id, 1) * 0.6f * s->iL;   /* DECAY: the repeats fade (to ~55 % a repeat at the top) */
            }
        }
        s->ph = pos + 1.0f;
        cap_or(p, pos * s->rr, xl, xr, &ml, &mr);
        if (pos < F) {
            if (s->kk == 0u)
                ol = xl, orr = xr;
            else
                cap_or(p, (L + pos) * s->rq, xl, xr, &ol, &orr);
            w = pos / F;
            ml = ol + w * (ml - ol);
            mr = orr + w * (mr - orr);
        }
        if (id == FXP_STUTTER) {
            s->gs *= s->gk;
            *yl = ml * s->gs;
            *yr = mr * s->gs;
        } else {                      /* ECHO FREEZE: the loop under the live sound, darker each time round */
            float c;
            if ((s->t & 15u) == 0u)
                s->kc = fxu_lpc(9000.0f * fm_exp2f(-(0.1f + 1.9f * U(id, 2)) * (t - L) * s->iL), SR);
            c = s->kc;
            s->sa += SLEW * (U(id, 3) - s->sa);
            s->sb += SLEW * (U(id, 1) - s->sb);
            lp1(&s->lp[0], c, ml);
            lp1(&s->lp[1], c, mr);
            *yl = s->sa * xl + s->sb * s->lp[0];
            *yr = s->sa * xr + s->sb * s->lp[1];
        }
        break;
    }
    case FXP_ROLL: {
        float pos;
        uint32_t pat = s->sv[0];
        if (t < s->lstart)
            break;
        pos = t - s->lstart;
        if (pos >= s->lcur) {         /* the next repeat: its length by the PATTRN */
            float prev = s->lcur, S = L, tb = t * (1.0f / s->bar) / sp, st, f = U(id, 3), gt;
            s->lstart += prev;
            pos -= prev;
            s->rl -= 1.0f;
            s->kk++;
            if (pat == 0u) {          /* BUILD: 1/8 -> 1/16 -> 1/32 from the start's length */
                if (s->rl <= 0.0f && s->lcur > S * 0.126f) {
                    s->lcur *= 0.5f;
                    s->rl = 2.0f;
                }
            } else if (pat == 1u) {
                s->lcur = S;
            } else if (pat == 2u) {
                s->lcur = S * (2.0f / 3.0f);
            } else if (pat == 3u) {   /* SWING: long, short (2:1), the pair a start's two lengths */
                s->lcur = (s->kk & 1u) ? S * (2.0f / 3.0f) : S * (4.0f / 3.0f);
            } else if (s->rl <= 0.0f) {   /* RANDOM: each start's length split in 1, 2 or 4 (in time) */
                uint32_t dv = 1u << (fxu_rng(&s->rng) >> 30 & 3u) % 3u;
                s->lcur = S / (float)dv;
                s->rl = (float)dv;
            }
            st = fm_minf(1.0f, tb) * RAW(id, 2);   /* RISE: up to RISE st over a bar, a repeat at a time */
            s->rq = s->rr;
            s->rr = fm_minf(fm_exp2f(st * (1.0f / 12.0f)), (s->cap - F) / fm_maxf(s->lcur, 1.0f));
            gt = f >= 0.0f ? 1.0f - f * fm_minf(1.0f, tb) : 1.0f + f * (1.0f - fm_minf(1.0f, tb));
            s->gk = fm_maxf(gt, 0.0f);   /* FADE: out over a bar (+), in from quieter (-) */
            s->fz = prev;             /* (the repeat before's length: its continuation fades out) */
        }
        s->gs += 0.002f * (s->gk - s->gs);
        cap_or(p, pos * s->rr, xl, xr, &ml, &mr);
        if (pos < F) {
            if (s->fz == 0.0f)
                ol = xl, orr = xr;
            else
                cap_or(p, (s->fz + pos) * s->rq, xl, xr, &ol, &orr);
            w = pos / F;
            ml = ol + w * (ml - ol);
            mr = orr + w * (mr - orr);
        }
        *yl = ml * s->gs, *yr = mr * s->gs;
        break;
    }
    case FXP_REVERSE: {
        uint32_t k;
        float u, rl, rr, sw;
        if (t < L)
            break;
        k = (uint32_t)(int32_t)(t * s->iL);
        u = t - (float)k * L;
        cap_or(p, (float)k * L - u - 1.0f, xl, xr, &rl, &rr);
        sw = 1.0f - U(id, 1) * (1.0f - u * s->iL);   /* SWELL: each reversed chunk rises from quieter */
        rl *= sw, rr *= sw;
        if (u < F) {
            if (k == 1u)
                ol = xl, orr = xr;
            else
                cap_or(p, (float)(k - 2u) * L - u - 1.0f, xl, xr, &ol, &orr);
            w = u / F;
            rl = ol + w * (rl - ol);
            rr = orr + w * (rr - orr);
        }
        if ((s->t & 255u) == 0u)
            s->kc = fxu_lpc(400.0f * fm_exp2f(5.5f * U(id, 2)), SR);
        lp1(&s->lp2[0], s->kc, rl);
        lp1(&s->lp2[1], s->kc, rr);
        *yl = s->lp2[0], *yr = s->lp2[1];
        break;
    }
    case FXP_HALFTIME: {
        float m = (float)(2u + s->sv[0]), M = m * L, im = 1.0f / m, u, hl, hr, w0 = s->w0, tb = t - w0;
        uint32_t k;
        if (tb < 0.0f) {              /* dry up to the beat line (the low-passes held on it: no step after) */
            s->lp2[0] = s->lp[0] = xl, s->lp2[1] = s->lp[1] = xr;
            break;
        }
        k = (uint32_t)(int32_t)(tb * s->iL * im);
        u = tb - M * (float)k;
        cap_or(p, w0 + M * (float)k + im * u, xl, xr, &hl, &hr);
        if (k > 0u && u < F) {
            cap_or(p, w0 + M * (float)(k - 1u) + im * (M + u), xl, xr, &ol, &orr);
            w = u / F;
            hl = ol + w * (hl - ol);
            hr = orr + w * (hr - orr);
        }
        if ((s->t & 255u) == 0u)
            s->kc = fxu_lpc(400.0f * fm_exp2f(5.5f * U(id, 1)), SR);
        lp1(&s->lp2[0], s->kc, hl);
        lp1(&s->lp2[1], s->kc, hr);
        *yl = s->lp2[0], *yr = s->lp2[1];
        break;
    }
    case FXP_DOUBLE: {               /* the chunk before, at twice the speed, twice: in time, an octave up */
        float u = s->ph, q, base;
        if (t < s->w0) {              /* dry up to the beat line (the low-passes held on it: no step after) */
            s->lp2[0] = s->lp[0] = xl, s->lp2[1] = s->lp[1] = xr;
            break;
        }
        if (u >= L) {
            u -= L;
            s->kk++;
        }
        s->ph = u + 1.0f;
        if (s->kk == 0u) {            /* (the first chunk: dry, while it is recorded) */
            s->lp2[0] = s->lp[0] = xl, s->lp2[1] = s->lp[1] = xr;
            break;
        }
        base = s->w0 + L * (float)(s->kk - 1u);
        q = 2.0f * u;
        cap_or(p, base + (q < L ? q : q - L), xl, xr, &ml, &mr);
        if (q >= L && q < L + 2.0f * F) {   /* the wrap half way: from the chunk's end on */
            cap_or(p, base + q, xl, xr, &ol, &orr);
            w = (q - L) / (2.0f * F);
            ml = ol + w * (ml - ol);
            mr = orr + w * (mr - orr);
        } else if (s->kk == 1u && q < 2.0f * F) {   /* the first chunk's start: from the live sound */
            w = q / (2.0f * F);
            ml = xl + w * (ml - xl);
            mr = xr + w * (mr - xr);
        }
        if ((s->t & 255u) == 0u)
            s->kc = fxu_lpc(400.0f * fm_exp2f(5.5f * U(id, 0)), SR);
        lp1(&s->lp2[0], s->kc, ml);
        lp1(&s->lp2[1], s->kc, mr);
        *yl = s->lp2[0], *yr = s->lp2[1];
        break;
    }
    case FXP_TAPESTOP:
    case FXP_BRAKE:
    case FXP_SPINUP: {
        float x = t * s->iL, v, lv;
        if (id != FXP_SPINUP && x >= 1.0f) {
            *yl = *yr = 0.0f;
            break;
        }
        if ((s->t & 15u) == 0u) {     /* the speed 16 frames on, and the step to it (straight between) */
            float x2 = fm_minf(1.0f, (t + 16.0f) * s->iL), vn, dark;
            if (id == FXP_BRAKE) {
                vn = (1.0f - x2) * (1.0f - x2);
                if (RAW(id, 2) > 0.0f)   /* WOW: the platter wobbles as it slows */
                    vn *= 1.0f + 0.3f * U(id, 2) * (tri((t + 16.0f) / sp) - 0.5f) * (1.0f - x2);
                dark = U(id, 1);
                s->kc = fxu_lpc(200.0f + 16000.0f * fm_powf(s->kv + 1e-9f, 0.5f + 1.5f * dark), SR);
            } else if (id == FXP_TAPESTOP) {
                vn = fm_powf(1.0f - x2 + 1e-9f, 1.0f + 2.0f * U(id, 1));
                dark = U(id, 2);
                s->kc = fxu_lpc(150.0f + 18000.0f * fm_powf(s->kv + 1e-9f, 2.0f * dark), SR);
            } else {                  /* SPIN-UP: from a stop up to speed over TIME (half of it late: in time) */
                float tr = (s->tail & B(FXP_SPINUP)) ? (float)s->trel : -1.0f;
                if (s->sv[1] && tr < 0.0f)   /* RELEASE: held, it stops in 1/32 and stays stopped */
                    vn = fm_maxf(0.0f, 1.0f - (t + 16.0f) / fm_maxf(0.5f * sp, 64.0f));
                else
                    vn = fm_minf(1.0f, (t + 16.0f - fm_maxf(tr, 0.0f)) * s->iL);
                dark = U(id, 2);
                s->kc = fxu_lpc(150.0f + 18000.0f * fm_powf(s->kv + 1e-9f, 2.0f * dark), SR);
            }
            s->kv2 = (vn - s->kv) * (1.0f / 16.0f);
        }
        v = s->kv;
        s->kv = fm_maxf(0.0f, s->kv + s->kv2);
        cap_or(p, s->rp - 2.0f * (float)s->D, xl, xr, &ml, &mr);   /* (two of its frames late: never at its head,
                                                          * where a read would flip between it and the live sound) */
        s->rp += v;
        lv = fm_minf(1.0f, v * 6.0f);  /* the slowest of it fades to silence */
        lp1(&s->lp2[0], s->kc, ml);
        lp1(&s->lp2[1], s->kc, mr);
        *yl = s->lp2[0] * lv;
        *yr = s->lp2[1] * lv;
        break;
    }
    case FXP_SCRATCH:
    case FXP_BACKSPIN: {             /* back over the pre-roll: x frames before the engage's moment */
        if ((s->t & 15u) == 0u) {
            float room = fm_maxf(0.0f, (float)s->hn * (float)HIST_D - 32.0f), xn;
            if (id == FXP_SCRATCH) {  /* the hand: back and forth over E frames each RATE, in time */
                float P = S_SCR[ci(p, id, 0)] * sp, ph = (t + 16.0f) / P, E = fm_minf(U(id, 1) * 0.6f * P, room), gt;
                uint32_t sty = ci(p, id, 2);
                ph -= fm_floorf(ph);
                xn = E * (0.5f - 0.5f * fm_sin_turns(ph + 0.25f));
                gt = sty == 1u ? (ph < 0.5f ? 0.0f : 1.0f)              /* CHIRP: only the forward stroke */
                     : sty == 2u ? (ph * 8.0f - fm_floorf(ph * 8.0f) < 0.5f ? 1.0f : 0.0f)   /* TRANS: 8 cuts */
                                 : 1.0f;
                s->kc = gt;
            } else {                  /* BACKSPIN: from SPEED x back, slowing to a stop over TIME */
                float T = L, c = U(id, 2), x2 = fm_minf(1.0f, (t + 16.0f) / T), v0 = 1.0f + 7.0f * U(id, 1), vn;
                v0 = fm_minf(v0, room * (2.0f + 2.0f * c) / fm_maxf(T, 1.0f));   /* (it stays inside the pre-roll) */
                vn = v0 * fm_powf(1.0f - x2 + 1e-9f, 1.0f + 2.0f * c);
                xn = s->wd + 8.0f * (vn + s->kv);   /* (the place 16 frames on, by the mean speed) */
                s->kv = vn;
                s->kc = fm_minf(1.0f, vn * 3.0f);   /* the slowest of it fades to silence */
            }
            s->wdd = (xn - s->wd) * (1.0f / 16.0f);
        }
        hist_get(p, s->wd, &ml, &mr);
        s->wd += s->wdd;
        s->sa += 0.02f * (s->kc - s->sa);   /* (the cuts' edges, about 1 ms) */
        *yl = ml * s->sa, *yr = mr * s->sa;
        break;
    }
    case FXP_PITCHDROP: {
        if ((s->t & 15u) == 0u) {
            float x = fm_minf(1.0f, (t + 16.0f) / fm_maxf(L, 1.0f));
            x = fm_powf(x, 1.0f + 3.0f * U(id, 2));   /* CURVE: a slow start, then the dive */
            s->kv2 = (fm_exp2f(-RAW(id, 1) * x * (1.0f / 12.0f)) - s->kv) * (1.0f / 16.0f);
        }
        shifter(p, s->kv, xl, xr, yl, yr);
        s->kv += s->kv2;
        break;
    }
    case FXP_OCTDOWN:
    case FXP_OCTUP: {
        if ((s->t & 255u) == 0u)
            s->kc = fxu_lpc(300.0f * fm_exp2f(5.8f * U(id, 1)), SR);
        if (id == FXP_OCTDOWN)
            shifter(p, ci(p, id, 2) ? 0.25f : 0.5f, xl, xr, &ml, &mr);
        else
            shifter_tri(p, ci(p, id, 2) ? 4.0f : 2.0f, xl, xr, &ml, &mr);
        s->sa += SLEW * (U(id, 0) - s->sa);
        s->sb += SLEW * (U(id, 3) - s->sb);
        lp1(&s->lp2[0], s->kc, ml);
        lp1(&s->lp2[1], s->kc, mr);
        *yl = s->sb * xl + s->sa * s->lp2[0];
        *yr = s->sb * xr + s->sa * s->lp2[1];
        break;
    }
    case FXP_RISER: {                /* the target pitched up and high-passed, a noise band rising over it */
        float n, bn;
        if ((s->t & 15u) == 0u) {
            float x = fm_minf(1.0f, (t + 16.0f) * s->iL), x2 = x * x;
            s->kv2 = (fm_exp2f(RAW(id, 2) * x2 * (1.0f / 12.0f)) - s->kv) * (1.0f / 16.0f);
            svf_coef(&s->nq, 300.0f * fm_exp2f(5.0f * x), 0.5f);
            svf_coef(&s->hq, 20.0f * fm_exp2f(6.6f * U(id, 3) * x), 1.0f);
            s->kc = U(id, 1) * 0.35f * x2;
        }
        shifter_tri(p, s->kv, xl, xr, &ml, &mr);
        s->kv += s->kv2;
        n = fxu_noise(&s->rng);
        bn = s->kc * svf_tick(&s->nf, &s->nq, n + FXU_DN, SVF_BP);
        *yl = svf_tick(&s->hf[0], &s->hq, ml + bn + FXU_DN, SVF_HP);
        *yr = svf_tick(&s->hf[1], &s->hq, mr - bn + FXU_DN, SVF_HP);
        break;
    }
    case FXP_WOBBLE:
    case FXP_JET: {
        if ((s->t & 15u) == 0u) {
            float per, u, dn;
            if (id == FXP_WOBBLE) {
                uint32_t sh = ci(p, id, 2), hk;
                per = fm_maxf(S_WOB[ci(p, id, 0)] * sp, 64.0f);
                u = (t + 16.0f) / per;
                if (sh == 0u) {
                    u = 0.5f - 0.5f * fm_sin_turns(u + 0.25f);
                } else if (sh == 1u) {
                    u = tri(u);
                } else {              /* RANDOM: a new goal each half cycle, glided to */
                    hk = (uint32_t)(int32_t)(2.0f * u);
                    if (hk != s->kk) {
                        s->kk = hk;
                        s->rw0 = s->rw1;
                        s->rw1 = fxu_uni(&s->rng);
                    }
                    u = 2.0f * u - fm_floorf(2.0f * u);
                    u = s->rw0 + u * (s->rw1 - s->rw0);
                }
                dn = 2.0f + 1100.0f * U(id, 1) * u;
            } else {                  /* JET: a triangle sweep of a short delay, 0.05 .. 7 ms */
                per = bar_steps(s, S_JET[ci(p, id, 0)]) * sp;
                dn = 2.0f + 300.0f * U(id, 1) * tri((t + 16.0f) / per);
            }
            s->wdd = (dn - s->wd) * (1.0f / 16.0f);
        }
        cap_or(p, t - s->wd, xl, xr, yl, yr);
        s->wd += s->wdd;
        if (id == FXP_JET) {          /* the flange's feedback into the capture: bounded (|soft| <= 1, 85 %) */
            float fb = 0.0085f * RAW(id, 2);
            s->fbl = fb * fxu_soft(*yl);
            s->fbr = fb * fxu_soft(*yr);
        }
        break;
    }
    case FXP_GRAIN: {                /* two heads, triangle windows half a grain apart, each from a new place */
        float ph, al, ar, bl, br, wa;
        if ((s->t & 15u) == 0u) {     /* the grain's length (SIZE, live), and 1 / it */
            s->kc = fm_maxf(params_physf(&FXP_PARAMS[id][0], RAW(id, 0)) * 0.001f * SR, 64.0f);
            s->kv = 1.0f / s->kc;
        }
        ph = s->ph + s->kv;
        if (s->t == 0u) {
            grain_new(p, s->ga, t, s->kc);
            grain_new(p, s->gb, t, s->kc);
        }
        if (ph >= 1.0f) {
            ph -= 1.0f;
            grain_new(p, s->ga, t, s->kc);
        } else if (ph >= 0.5f && s->ph < 0.5f) {
            grain_new(p, s->gb, t, s->kc);
        }
        s->ph = ph;
        cap_or(p, s->ga[0] - s->ga[1] + (t - s->ga[0]) * s->ga[2], xl, xr, &al, &ar);
        cap_or(p, s->gb[0] - s->gb[1] + (t - s->gb[0]) * s->gb[2], xl, xr, &bl, &br);
        wa = ph < 0.5f ? 2.0f * ph : 2.0f - 2.0f * ph;   /* head A's window (0 at its start); B's the rest */
        *yl = bl + wa * (al - bl);
        *yr = br + wa * (ar - br);
        break;
    }
    default:
        break;
    }
    if (s->D > 1u) {                  /* the capture's lower rate: its images out */
        lp1(&s->lp[0], s->lpc, *yl);
        lp1(&s->lp[1], s->lpc, *yr);
        if (id != FXP_FREEZE && id != FXP_OCTDOWN && id != FXP_OCTUP)
            *yl = s->lp[0], *yr = s->lp[1];
    }
}

static __attribute__((noinline)) void buffer_fx(fxp_t *p, float sp, float xl, float xr, float *yl, float *yr)
{
    buffer_fx_id(p, (uint32_t)PS(p)->bfx, sp, xl, xr, yl, yr);
}

GRV_INLINE void mixin(float *l, float *r, float g, float wl, float wr)
{
    *l += g * (wl - *l);
    *r += g * (wr - *r);
}

/* the fade gain's goal while held */
static float wet_of(const fxp_t *p, uint32_t id) { return WET[id] == 0xFFu ? 1.0f : U(id, WET[id]); }

/* the frames of one held capture FX (fxp_process's loop with only its parts: its fade, the capture, the FX) */
GRV_INLINE void one_fx(fxp_t *p, const uint32_t id, float *l, float *r, uint32_t n, float sp)
{
    pin_t *s = PS(p);
    float wt = wet_of(p, id), g = s->g[id];
    uint32_t i;
    for (i = 0; i < n; i++) {
        float xl = l[i], xr = r[i], yl, yr;
        g += fm_clampf(wt - g, -FADE, FADE);
        if (!s->norec && (!s->wlim || s->t < s->wlim))
            cap_put(p, xl + s->fbl, xr + s->fbr);
        buffer_fx_id(p, id, sp, xl, xr, &yl, &yr);
        mixin(&xl, &xr, g, yl, yr);
        s->t++;
        l[i] = xl;
        r[i] = xr;
    }
    s->g[id] = g;
}

/* one_fx for any capture FX, its switch not folded (out of line: one copy of the FX code, not one each) */
static __attribute__((noinline)) void one_fx_any(fxp_t *p, float *l, float *r, uint32_t n, float sp)
{
    pin_t *s = PS(p);
    uint32_t id = (uint32_t)s->bfx, i;
    float wt = wet_of(p, id), g = s->g[id];
    for (i = 0; i < n; i++) {
        float xl = l[i], xr = r[i], yl, yr;
        g += fm_clampf(wt - g, -FADE, FADE);
        if (!s->norec && (!s->wlim || s->t < s->wlim))
            cap_put(p, xl + s->fbl, xr + s->fbr);
        buffer_fx(p, sp, xl, xr, &yl, &yr);
        mixin(&xl, &xr, g, yl, yr);
        s->t++;
        l[i] = xl;
        r[i] = xr;
    }
    s->g[id] = g;
}

/* the pre-roll's frames (no FX running on the capture); their peak and their squares' sum for the guard's
 * reference (0.3.8: SCRATCH and BACKSPIN play these frames back, and are held to their level) */
static void hist_put(fxp_t *p, const float *l, const float *r, uint32_t n, float *pk_o, float *sq_o)
{
    pin_t *s = PS(p);
    uint32_t i, msk = p->capn - 1u;
    float pk = 0.0f, sq = 0.0f;
    if (!s->hon)
        hist_start(p);
    for (i = 0; i < n; i++) {
        float a = fm_fabsf(l[i]), b = fm_fabsf(r[i]);
        pk = fm_maxf(pk, fm_maxf(a, b));
        sq += a * a + b * b;
        s->acl += l[i];
        s->acr += r[i];
        if (++s->dc >= HIST_D) {
            fxu_put12x2(p->cap, s->cw & msk, s->acl * (1.0f / HIST_D), s->acr * (1.0f / HIST_D));
            s->cw++;
            s->dc = 0u;
            s->acl = s->acr = 0.0f;
        }
    }
    s->hn = s->cw < p->capn ? s->cw : p->capn;
    *pk_o = pk, *sq_o = sq;
}

/* the 4th-order kills' coefficients: two stages, Butterworth's dampings (the second's lowered by RESO) */
static void kill_coef(svf_coef_t *q, float hz, float reso)
{
    svf_coef(&q[0], hz, 1.848f);
    svf_coef(&q[1], hz, 0.765f - 0.65f * reso);
}
GRV_INLINE float kill4(svf_t *f0, svf_t *f1, const svf_coef_t *q, float x, uint32_t type)
{
    return svf_tick(f1, &q[1], svf_tick(f0, &q[0], x + FXU_DN, type), type);
}

/* the vowels' two formants (Hz): A E I O U */
static const float VF1[5] = {730.0f, 530.0f, 290.0f, 570.0f, 320.0f};
static const float VF2[5] = {1090.0f, 1840.0f, 2290.0f, 840.0f, 870.0f};

/* ---- the guard: a punch-in never makes the signal louder (0.3.8) ------------------------------------------------ */
/* docs/DESIGN.md § Punch-in and step FX. fxp_process measures its input (the dry) before the punch-ins and its
 * output after them, GD_CHUNK frames at a time: each side's peak, its mean square through a 5 ms one-pole (the short
 * one) and through a 1 s one (the average). One gain for both sides, 1 at most, holds the output under the dry on
 * all three:
 *   the peak and the short mean square: under the dry's highest of each over two windows of 35 ms (this one and
 *     the one before: 35 to 70 ms back, flat between a bass note's crests, and as far as OCTAVE UP's heads read);
 *   the average: under the dry's own.
 * A punch-in that plays sound older than that in place of the dry (GD_HOLD: a stutter's repeat falls where the dry
 * is between hits) is held to the dry's highest peak and short mean square since its engage: the windows stop
 * turning while it sounds. Two also check the average. STUTTER follows the dry over 500 ms to catch the buildup
 * of repeated hits in the gaps. ECHO FREEZE layers the loop on top and uses the highest average since engage.
 * The gain goes down at once (a chunk's gain is never over its own goal: the whole call's goals are known before
 * any is applied, so no lookahead and no latency; a call's first chunk ramps down from the last call's gain and
 * holds each frame to the peak reference meanwhile), back up over about 150 ms, straight between the chunks' ends.
 * With every punch-in out it returns to 1 at the fades' pace on the dry itself (guard_tail), and fxp_sounding holds
 * until it is there: no step.
 * Cost: three short loops a call (abs, max, squares; the same on the output; a multiply), a divide and two square
 * roots a chunk at most. Nothing runs, and nothing is touched, while no punch-in sounds */
#define GD_CHUNK 16u
#define GD_SPAN 256u                  /* the frames a call guards (a block): fxp_process splits a longer one */
#define GD_WIN 1544u                  /* the reference's window: 35 ms */
#define GD_WIN_ARM 16384u             /* .. while only the pre-roll runs: its 372 ms (SCRATCH, BACKSPIN play it) */
#define GD_KMS 0.07f                  /* the short mean squares' one-pole a chunk: 5 ms */
#define GD_KAV 0.00036f               /* the averages': 1 s */
#define GD_REL 0.0024f                /* the gain's way back up a chunk: about 150 ms */
#define GD_HOLD (B(FXP_STUTTER) | B(FXP_TAPESTOP) | B(FXP_BRAKE) | B(FXP_FREEZE) | B(FXP_REVERSE) |                \
                 B(FXP_HALFTIME) | B(FXP_ROLL) | B(FXP_SCRATCH) | B(FXP_BACKSPIN) | B(FXP_SPINUP) | B(FXP_GRAIN) |  \
                 B(FXP_DOUBLE))       /* (the other six read 35 ms back at most: held like the stacking ones) */
#define GD_AVG (B(FXP_FREEZE) | B(FXP_STUTTER))   /* exceptions within GD_HOLD */

GRV_INLINE float gd_average_k(const pin_t *s)
{
    return s->bfx == FXP_STUTTER ? GD_KAV * 2.0f : GD_KAV;
}

typedef struct { float pk[GD_SPAN / GD_CHUNK], ms[GD_SPAN / GD_CHUNK], av[GD_SPAN / GD_CHUNK]; } gd_ref_t;

/* m frames of the dry (their peak, their squares' sum over both sides) into the reference; hold: its windows stay */
static void gd_note(pin_t *s, float pk, float sq, uint32_t m, int hold, uint32_t win)
{
    float k = GD_KMS * (1.0f / (float)GD_CHUNK) * (float)m, e = sq * (0.5f / (float)m);
    s->gmd += fm_minf(1.0f, k) * (e - s->gmd);
    s->gad += gd_average_k(s) * (1.0f / (float)GD_CHUNK) * (float)m * (e - s->gad);
    s->gn += m;
    if (!hold && s->gn >= win) {      /* the next window: the one before goes */
        s->gpp = s->gpc, s->gmp = s->gmc;
        s->gpc = s->gmc = 0.0f;
        s->gn = 0u;
    }
    if (pk > s->gpc)
        s->gpc = pk;
    if (s->gmd > s->gmc)
        s->gmc = s->gmd;
    if (!hold || s->gad > s->gac)     /* (the average: the dry's own, or its highest since the engage) */
        s->gac = s->gad;
}

GRV_INLINE void gd_stats(const float *l, const float *r, uint32_t m, float *pk_o, float *sq_o)
{
    float pk = 0.0f, sq = 0.0f;
    uint32_t i;
    for (i = 0; i < m; i++) {
        float a = fm_fabsf(l[i]), b = fm_fabsf(r[i]);
        pk = fm_maxf(pk, fm_maxf(a, b));
        sq += a * a + b * b;
    }
    *pk_o = pk, *sq_o = sq;
}

/* before the punch-ins: the dry's n frames (GD_SPAN at most) into the reference, a chunk at a time, for guard_wet */
static __attribute__((noinline)) void guard_dry(pin_t *s, const float *l, const float *r, uint32_t n, gd_ref_t *g)
{
    int hold = s->bfx >= 0 && (GD_HOLD >> (uint32_t)s->bfx & 1u);
    /* Leave 0.8 dB at full MIX once the repeats begin. The first pass plays live. */
    float room = s->bfx == FXP_STUTTER && (float)s->t >= s->L ? 1.0f - 0.17f * s->g[FXP_STUTTER] : 1.0f;
    uint32_t c, m;
    if (!s->gon) {                    /* it starts: from 1, the mean squares from rest; the reference from here on,
                                       * but for SCRATCH and BACKSPIN (what they play came before: the pre-roll's
                                       * windows, kept while the layer was open) */
        s->gon = 1u;
        s->gg = s->gt = 1.0f;
        s->gmw = s->gaw = s->gad = s->gac = 0.0f;
        if (!(hold && (HIST_FX >> (uint32_t)s->bfx & 1u))) {
            s->gmd = s->gpc = s->gpp = s->gmc = s->gmp = 0.0f;
            s->gn = 0u;
        }
    }
    for (c = 0; n; n -= m, l += m, r += m, c++) {
        float pk, sq;
        m = n < GD_CHUNK ? n : GD_CHUNK;
        gd_stats(l, r, m, &pk, &sq);
        gd_note(s, pk, sq, m, hold, GD_WIN);
        g->pk[c] = fm_maxf(s->gpc, s->gpp);
        g->ms[c] = fm_maxf(s->gmc, s->gmp);
        g->av[c] = s->bfx == FXP_STUTTER ? s->gad * room : s->gac;
    }
}

/* after them: the output's n frames against the reference, and the gain applied. act: the punch-ins that sounded */
static __attribute__((noinline)) void guard_wet(pin_t *s, float *l, float *r, uint32_t n, const gd_ref_t *g,
                                                uint32_t act)
{
    float tg[GD_SPAN / GD_CHUNK + 1u], gt = s->gt, g0 = s->gg, g1, dg;
    const float *pl = l, *pr = r;
    uint32_t c, nc, i, m, left;
    int avg = s->bfx < 0 || !((GD_HOLD & ~GD_AVG) >> (uint32_t)s->bfx & 1u);
    for (nc = 0, left = n; left; left -= m, pl += m, pr += m, nc++) {
        float pk, sq, t = 1.0f, k, e;
        m = left < GD_CHUNK ? left : GD_CHUNK;
        gd_stats(pl, pr, m, &pk, &sq);
        k = (1.0f / (float)GD_CHUNK) * (float)m;
        e = sq * (0.5f / (float)m);
        s->gaw += gd_average_k(s) * k * (e - s->gaw);
        if (pk > g->pk[nc])           /* (pk > 0 here) */
            t = g->pk[nc] / pk;
        /* the short mean square is the output's own, as it leaves (gmw: with the gain on it): the most this chunk
         * may add to it; with no room left (the reference fell under it), what brings the chunk itself there */
        if (e > 1e-18f && (1.0f - GD_KMS * k) * s->gmw + GD_KMS * k * e * t * t > g->ms[nc]) {   /* (e 0: nothing
                                       * of this chunk to hold) */
            float room = g->ms[nc] - (1.0f - GD_KMS * k) * s->gmw;
            t = fm_minf(t, fm_sqrtf((room > 0.0f ? room / (GD_KMS * k) : g->ms[nc]) / e));
        }
        if (!avg)
            s->gaw = s->gad;          /* (not asked: it starts level with the dry's when it is) */
        else if (s->gaw > g->av[nc])
            t = fm_minf(t, fm_sqrtf(g->av[nc] / s->gaw));
        gt = t < gt ? t : gt + GD_REL * k * (t - gt);
        s->gmw += GD_KMS * k * (e * gt * gt - s->gmw);
        tg[nc] = gt;
    }
    tg[nc] = gt;
    for (c = 0; c < nc; c++, l += m, r += m, g0 = g1) {
        m = c + 1u < nc || !(n % GD_CHUNK) ? GD_CHUNK : n % GD_CHUNK;
        g1 = fm_minf(tg[c], tg[c + 1u]);   /* (a chunk's gain: never over its own goal) */
        if (g0 >= 1.0f && g1 >= 1.0f)
            continue;                 /* (nothing to hold down: the frames as they are) */
        dg = (g1 - g0) / (float)m;
        if (c == 0u && g0 > tg[0]) {  /* the call's first chunk, on its way down from the last call's gain: no
                                       * frame of it over the peak reference meanwhile (16 frames at most, and only
                                       * when what the punch-in adds jumps on a call's first frames) */
            float ref = g->pk[0];
            for (i = 0; i < m; i++) {
                float a = fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])), gi;
                g0 += dg;
                gi = a * g0 > ref ? ref / a : g0;
                l[i] *= gi;
                r[i] *= gi;
            }
            continue;
        }
        for (i = 0; i < m; i++) {
            g0 += dg;
            l[i] *= g0;
            r[i] *= g0;
        }
    }
    s->gt = fm_flush(gt);
    s->gg = g0;
    s->gmd = fm_flush(s->gmd);
    s->gmw = fm_flush(s->gmw);
    s->gad = fm_flush(s->gad);
    s->gaw = fm_flush(s->gaw);
    /* the gain is not back at 1: the punch-ins that sounded stay "sounding" (the mix keeps calling) until it is */
    s->gkeep = g0 < 1.0f ? act : 0u;
}

/* no punch-in sounds: the gain back to 1 on the dry (8 ms from 0, the fades' pace); there, the guard rests */
static void guard_tail(pin_t *s, float *l, float *r, uint32_t n)
{
    float g = s->gg;
    uint32_t i;
    if (!s->gon)
        return;
    for (i = 0; i < n && g < 1.0f; i++) {
        g = fm_minf(1.0f, g + FADE);
        l[i] *= g;
        r[i] *= g;
    }
    s->gg = s->gt = g;
    if (g >= 1.0f)
        s->gon = s->gkeep = 0u;
}

/* the stacking punch-ins' per-block values (fxp_run) */
typedef struct {
    float rch, rcl, rdr, rmk, rnz, cbits, cicb, crat, cjit, cper, cduty, cedge, pper, poff, vmk;
    uint32_t pexp;
} st_val_t;

/* a frame of the stacking punch-ins that sound (sm, act) on xl / xr; fold: one of them alone, sm and act constant
 * (fxp_run's own loop for it: CHOP's and PUMP's gains are set once, before) */
GRV_INLINE void st_frame(fxp_t *p, pin_t *s, const uint32_t sm, const uint32_t act, const st_val_t *v, float sp,
                         float *pxl, float *pxr, const int fold)
{
    float xl = *pxl, xr = *pxr, yl, yr;
    if (sm & (3u << FXP_SWEEPLP)) {
        uint32_t j;
        for (j = 0; j < 2u; j++) {
            uint32_t id = j ? FXP_SWEEPHP : FXP_SWEEPLP;
            float mk;
            if (!(act & (1u << id)))
                continue;
            if ((s->tt[id] & 15u) == 0u) {   /* the cutoff every 16 frames: a glide to CUTOFF (a DJ's
                                              * filter: from open at the engage, smooth when turned) */
                float goal = fm_log2f(params_physf(&FXP_PARAMS[id][0], RAW(id, 0)));
                if (s->tt[id] == 0u)
                    s->fc[j] = j ? HP_OPEN : LP_OPEN;
                s->fc[j] += GLIDE16 * (goal - s->fc[j]);
                svf_coef(&s->sq[j], fm_exp2f(s->fc[j]), 1.41f - 1.25f * U(id, 1));
            }
            mk = 1.0f - 0.55f * U(id, 1);   /* (the resonance's peak, made up) */
            /* (clean since 0.3.8: DRIVE, a soft clip mixed in before the filter, is gone) */
            yl = mk * svf_tick(&s->sw[j][0], &s->sq[j], xl + FXU_DN, j ? SVF_HP : SVF_LP);
            yr = mk * svf_tick(&s->sw[j][1], &s->sq[j], xr + FXU_DN, j ? SVF_HP : SVF_LP);
            mixin(&xl, &xr, s->g[id], yl, yr);
            s->tt[id]++;
        }
    }
    if (sm & B(FXP_KILLLO)) {
        yl = kill4(&s->kf[0][0], &s->kf[1][0], &s->kq[0], xl, SVF_HP);
        yr = kill4(&s->kf[0][1], &s->kf[1][1], &s->kq[0], xr, SVF_HP);
        mixin(&xl, &xr, s->g[FXP_KILLLO], yl, yr);
    }
    if (sm & B(FXP_KILLMID)) {   /* the lows under LOW and the highs over HIGH: the middle out */
        yl = kill4(&s->kf[2][0], &s->kf[3][0], &s->kq[2], xl, SVF_LP)
             + kill4(&s->kf[4][0], &s->kf[5][0], &s->kq[4], xl, SVF_HP);
        yr = kill4(&s->kf[2][1], &s->kf[3][1], &s->kq[2], xr, SVF_LP)
             + kill4(&s->kf[4][1], &s->kf[5][1], &s->kq[4], xr, SVF_HP);
        mixin(&xl, &xr, s->g[FXP_KILLMID], yl, yr);
    }
    if (sm & B(FXP_KILLHI)) {
        yl = kill4(&s->kf[6][0], &s->kf[7][0], &s->kq[6], xl, SVF_LP);
        yr = kill4(&s->kf[6][1], &s->kf[7][1], &s->kq[6], xr, SVF_LP);
        mixin(&xl, &xr, s->g[FXP_KILLHI], yl, yr);
    }
    if (sm & B(FXP_VOWEL)) {
        float kk;
        if ((s->tt[FXP_VOWEL] & 15u) == 0u) {   /* the place along A E I O U (VOWEL, glided like the
                                                 * filters' cutoff), the throat's size (SHIFT +-0.6 oct) */
            float goal = U(FXP_VOWEL, 0) * 4.0f, u, f1, f2, q, sh;
            uint32_t vi;
            if (s->tt[FXP_VOWEL] == 0u)
                s->vpos = goal;
            s->vpos += GLIDE16 * (goal - s->vpos);
            u = fm_clampf(s->vpos, 0.0f, 4.0f);
            vi = (uint32_t)(int32_t)u;
            vi = vi > 3u ? 3u : vi;
            u -= (float)vi;
            sh = fm_exp2f(0.006f * RAW(FXP_VOWEL, 2));
            f1 = sh * (VF1[vi] + u * (VF1[vi + 1u] - VF1[vi]));
            f2 = sh * (VF2[vi] + u * (VF2[vi + 1u] - VF2[vi]));
            q = 1.0f / (2.0f + 10.0f * U(FXP_VOWEL, 1));
            svf_coef(&s->vq[0], f1, q);
            svf_coef(&s->vq[1], f2, q);
        }
        kk = v->vmk * s->vq[0].k;
        yl = kk * (svf_tick(&s->vf[0][0], &s->vq[0], xl + FXU_DN, SVF_BP)
                   + 0.7f * svf_tick(&s->vf[1][0], &s->vq[1], xl + FXU_DN, SVF_BP));
        yr = kk * (svf_tick(&s->vf[0][1], &s->vq[0], xr + FXU_DN, SVF_BP)
                   + 0.7f * svf_tick(&s->vf[1][1], &s->vq[1], xr + FXU_DN, SVF_BP));
        mixin(&xl, &xr, s->g[FXP_VOWEL], yl, yr);
        s->tt[FXP_VOWEL]++;
    }
    if (sm & B(FXP_RADIO)) {
        float mm = 0.5f * (xl + xr) + v->rnz * fxu_noise(&s->rng), *f = s->rad;
        f[0] += v->rch * (mm - f[0]) + FXU_DN;
        mm -= f[0];
        f[1] += v->rch * (mm - f[1]) + FXU_DN;
        mm -= f[1];
        f[2] += v->rcl * (mm - f[2]) + FXU_DN;
        f[3] += v->rcl * (f[2] - f[3]) + FXU_DN;
        mm = fxu_soft(f[3] * v->rdr) * v->rmk;
        mixin(&xl, &xr, s->g[FXP_RADIO], mm, mm);
    }
    if (sm & B(FXP_RING)) {
        float car, c2;
        if ((s->tt[FXP_RING] & 15u) == 0u) {   /* the carrier's step: FREQ, SWEEP over a bar (+-3 oct) */
            float x = fm_minf(1.0f, (float)s->tt[FXP_RING] / (s->bar * sp)), hz, nrm;
            hz = params_physf(&FXP_PARAMS[FXP_RING][0], RAW(FXP_RING, 0))
                 * fm_exp2f(3.0f * U(FXP_RING, 1) * x);
            hz = fm_clampf(hz, 5.0f, 8000.0f) * (1.0f / SR);
            s->rks = fm_sin_turns(hz);
            s->rkc = fm_sin_turns(hz + 0.25f);
            nrm = 1.5f - 0.5f * (s->rc * s->rc + s->rs * s->rs);   /* (keeps the phasor on the circle) */
            s->rc *= nrm;
            s->rs *= nrm;
        }
        c2 = s->rc * s->rkc - s->rs * s->rks;
        s->rs = s->rs * s->rkc + s->rc * s->rks;
        s->rc = c2;
        car = ci(p, FXP_RING, 2) ? fm_clampf(5.0f * s->rs, -1.0f, 1.0f) : s->rs;
        mixin(&xl, &xr, s->g[FXP_RING], xl * car, xr * car);
        s->tt[FXP_RING]++;
    }
    if (sm & B(FXP_CRUSH)) {
        s->chph += v->crat + v->cjit * fxu_noise(&s->rng);
        if (s->chph >= 1.0f) {
            s->chph -= 1.0f;
            s->cr[0] = fm_floorf(fm_clampf(xl, -2.0f, 2.0f) * v->cbits + 0.5f) * v->cicb;
            s->cr[1] = fm_floorf(fm_clampf(xr, -2.0f, 2.0f) * v->cbits + 0.5f) * v->cicb;
        }
        mixin(&xl, &xr, s->g[FXP_CRUSH], s->cr[0], s->cr[1]);
    }
    if (sm & B(FXP_CHOP)) {
        float ph = (float)s->tt[FXP_CHOP] / v->cper;
        ph -= fm_floorf(ph);
        s->gate += v->cedge * ((ph < v->cduty ? 1.0f : 0.0f) - s->gate);   /* EDGE: 10 .. 0.5 ms */
        mixin(&xl, &xr, s->g[FXP_CHOP], xl * s->gate, xr * s->gate);
        s->tt[FXP_CHOP]++;
    } else if (!fold) {
        s->gate = 1.0f;
    }
    if (sm & B(FXP_PUMP)) {
        float ph = (float)s->tt[FXP_PUMP] / v->pper + v->poff, e, e1;
        uint32_t j;
        ph -= fm_floorf(ph);
        e1 = 1.0f - ph;
        for (e = e1, j = 1; j < v->pexp; j++)   /* SHAPE: (1 - ph)^1 .. ^8 */
            e *= e1;
        s->pump += 0.0157f * (1.0f - e - s->pump);   /* the dip's 1.5 ms attack: no click */
        mixin(&xl, &xr, s->g[FXP_PUMP], xl * s->pump, xr * s->pump);
        s->tt[FXP_PUMP]++;
    } else if (!fold) {
        s->pump = 1.0f;
    }
    *pxl = xl;
    *pxr = xr;
}

/* the ones fxp_run folds (one_st) */
#define ONE_ST_FX (B(FXP_SWEEPLP) | B(FXP_SWEEPHP) | B(FXP_KILLMID) | B(FXP_KILLHI) | B(FXP_RADIO) | B(FXP_RING) |     \
                   B(FXP_CRUSH) | B(FXP_CHOP) | B(FXP_PUMP))

/* one stacking punch-in held alone, nothing else sounding: fxp_run's loop with only its parts (its fade, its frame) */
GRV_INLINE void one_st(fxp_t *p, const uint32_t id, const st_val_t *v, float *l, float *r, uint32_t n, float sp,
                       float wt)
{
    pin_t *s = PS(p);
    uint32_t i;
    if (id != FXP_CHOP)
        s->gate = 1.0f;
    if (id != FXP_PUMP)
        s->pump = 1.0f;
    for (i = 0; i < n; i++) {
        float xl = l[i], xr = r[i];
        s->g[id] += fm_clampf(wt - s->g[id], -FADE, FADE);
        st_frame(p, s, 1u << id, 1u << id, v, sp, &xl, &xr, 1);
        l[i] = xl;
        r[i] = xr;
    }
}

/* the punch-ins that sound (act) over n frames, in place: fxp_span's work between the guard's two passes (its own
 * function: the loops here keep the shape they always had, whatever is called around them) */
static __attribute__((noinline)) void fxp_run(fxp_t *p, float *l, float *r, uint32_t n, float sp, uint32_t act)
{
    pin_t *s = PS(p);
    uint32_t i, k;
    if (s->bfx >= 0 && p->cap && act == 1u << (uint32_t)s->bfx && (s->held & act) && s->bpend < 0 && !s->rst) {
        /* one capture FX held, nothing else sounding (a punch-in's usual block): its own loop, its switch folded
         * (one_fx); the same frames as the loop below (which holds CHOP's and PUMP's gains at 1 while they rest) */
        s->gate = 1.0f;
        s->pump = 1.0f;
        switch ((uint32_t)s->bfx) {
        case FXP_STUTTER: one_fx(p, FXP_STUTTER, l, r, n, sp); break;
        case FXP_TAPESTOP: one_fx(p, FXP_TAPESTOP, l, r, n, sp); break;
        case FXP_BRAKE: one_fx(p, FXP_BRAKE, l, r, n, sp); break;
        case FXP_PITCHDROP: one_fx(p, FXP_PITCHDROP, l, r, n, sp); break;
        case FXP_FREEZE: one_fx(p, FXP_FREEZE, l, r, n, sp); break;
        case FXP_REVERSE: one_fx(p, FXP_REVERSE, l, r, n, sp); break;
        case FXP_OCTDOWN: one_fx(p, FXP_OCTDOWN, l, r, n, sp); break;
        case FXP_WOBBLE: one_fx(p, FXP_WOBBLE, l, r, n, sp); break;
        case FXP_HALFTIME: one_fx(p, FXP_HALFTIME, l, r, n, sp); break;
        case FXP_ROLL: one_fx(p, FXP_ROLL, l, r, n, sp); break;
        default: one_fx_any(p, l, r, n, sp); break;   /* (page 2's: the switch a frame, the flash kept) */
        }
    } else {
        /* the stacking FX's per-block values */
        float wt[FXP_COUNT];
        float rc = 600.0f * fm_exp2f(2.0f * U(FXP_RADIO, 0));
        st_val_t v;
        uint32_t sm;
        v.rdr = 1.0f + 8.0f * RADIO_DRIVE;
        v.rch = fxu_lpc(0.5f * rc, SR), v.rcl = fxu_lpc(2.5f * rc, SR);
        v.rmk = 3.0f * fm_powf(v.rdr, -0.35f), v.rnz = 0.12f * U(FXP_RADIO, 2);   /* (a band out of a bass-heavy
                                                                                  * mix: made up) */
        v.cbits = fm_exp2f(RAW(FXP_CRUSH, 0) - 1.0f), v.cicb = 1.0f / v.cbits;
        v.crat = params_physf(&FXP_PARAMS[FXP_CRUSH][1], RAW(FXP_CRUSH, 1)) * (1.0f / SR);
        v.cjit = 0.9f * U(FXP_CRUSH, 2) * v.crat;
        v.cper = S_CHOP[ci(p, FXP_CHOP, 0)] * sp, v.cduty = 0.1f + 0.8f * U(FXP_CHOP, 1);
        v.cedge = fm_minf(1.0f, 1.0f / (0.010f * SR * fm_exp2f(-4.3f * U(FXP_CHOP, 2))));
        v.pper = S_PUMP[ci(p, FXP_PUMP, 0)] * sp, v.poff = U(FXP_PUMP, 2);
        v.pexp = 1u + (uint32_t)(int32_t)(7.0f * U(FXP_PUMP, 1));
        v.vmk = 0.0f;
        for (k = 0; k < FXP_COUNT; k++)
            wt[k] = (act >> k & 1u) ? wet_of(p, k) : 0.0f;
        if (act & B(FXP_KILLLO))
            kill_coef(&s->kq[0], params_physf(&FXP_PARAMS[FXP_KILLLO][0], RAW(FXP_KILLLO, 0)), U(FXP_KILLLO, 2));
        if (act & B(FXP_KILLMID)) {
            kill_coef(&s->kq[2], params_physf(&FXP_PARAMS[FXP_KILLMID][0], RAW(FXP_KILLMID, 0)), 0.0f);
            kill_coef(&s->kq[4], params_physf(&FXP_PARAMS[FXP_KILLMID][1], RAW(FXP_KILLMID, 1)), 0.0f);
        }
        if (act & B(FXP_KILLHI))
            kill_coef(&s->kq[6], params_physf(&FXP_PARAMS[FXP_KILLHI][0], RAW(FXP_KILLHI, 0)), U(FXP_KILLHI, 2));
        if (act & B(FXP_VOWEL))
            v.vmk = 8.0f;         /* (two narrow formants out of a full mix: made up, about +18 dB) */
        if (s->bfx < 0 && (act & s->held) == act && !(act & (act - 1u)) && (act & ONE_ST_FX)) {
            /* one of them held alone (a punch-in's usual block): its own loop, the fades' scan and the other FX's
             * tests folded away (0.4.4: those it pays for on the host, about 0.7 KB of flash each; KILL LO and VOWEL
             * gained nothing there); the same frames as the loop below */
            switch ((uint32_t)__builtin_ctz(act)) {
            case FXP_SWEEPLP: one_st(p, FXP_SWEEPLP, &v, l, r, n, sp, wt[FXP_SWEEPLP]); break;
            case FXP_SWEEPHP: one_st(p, FXP_SWEEPHP, &v, l, r, n, sp, wt[FXP_SWEEPHP]); break;
            case FXP_KILLMID: one_st(p, FXP_KILLMID, &v, l, r, n, sp, wt[FXP_KILLMID]); break;
            case FXP_KILLHI: one_st(p, FXP_KILLHI, &v, l, r, n, sp, wt[FXP_KILLHI]); break;
            case FXP_RADIO: one_st(p, FXP_RADIO, &v, l, r, n, sp, wt[FXP_RADIO]); break;
            case FXP_RING: one_st(p, FXP_RING, &v, l, r, n, sp, wt[FXP_RING]); break;
            case FXP_CRUSH: one_st(p, FXP_CRUSH, &v, l, r, n, sp, wt[FXP_CRUSH]); break;
            case FXP_CHOP: one_st(p, FXP_CHOP, &v, l, r, n, sp, wt[FXP_CHOP]); break;
            default: one_st(p, FXP_PUMP, &v, l, r, n, sp, wt[FXP_PUMP]); break;
            }
            n = 0;                    /* (done: the loop below runs no frame) */
        }
        for (i = 0; i < n; i++) {
            float xl = l[i], xr = r[i], yl, yr;
            uint32_t m = act & ~(s->bpend >= 0 ? 1u << (uint32_t)s->bpend : 0u);
            while (m) {               /* the fades of what sounds */
                uint32_t b = m & (0u - m);
                k = (uint32_t)__builtin_ctz(m);
                m &= ~b;
                if ((s->held & b) && !((int32_t)k == s->bfx && s->rst)) {
                    s->g[k] += fm_clampf(wt[k] - s->g[k], -FADE, FADE);
                    continue;
                }
                s->g[k] -= FADE;
                if (s->g[k] > 0.0f)
                    continue;
                s->g[k] = 0.0f;
                if ((int32_t)k == s->bfx && s->rst && (s->held & b)) {   /* a restart: faded out, it starts over */
                    start_buffer(p, k, sp, (float)i);
                    continue;
                }
                s->snd &= ~b;
                act &= ~b;
                if ((int32_t)k == s->bfx) {
                    s->bfx = -1;
                    s->D = 1u;
                    if (s->bpend >= 0) {
                        uint32_t nk = (uint32_t)s->bpend;
                        s->bpend = -1;
                        if (s->held & (1u << nk))
                            start_buffer(p, nk, sp, (float)i);
                        else
                            s->snd &= ~(1u << nk), act &= ~(1u << nk);
                    }
                }
            }
            if (s->bfx >= 0 && p->cap) {
                uint32_t id = (uint32_t)s->bfx;
                if (!s->norec && (!s->wlim || s->t < s->wlim))
                    cap_put(p, xl + s->fbl, xr + s->fbr);
                buffer_fx(p, sp, xl, xr, &yl, &yr);
                mixin(&xl, &xr, s->g[id], yl, yr);
                s->t++;
            }
            sm = act & (B(FXP_SWEEPLP) | B(FXP_SWEEPHP) | B(FXP_KILLLO) | B(FXP_KILLMID) | B(FXP_KILLHI)
                        | B(FXP_VOWEL) | B(FXP_RADIO) | B(FXP_RING) | B(FXP_CRUSH) | B(FXP_CHOP) | B(FXP_PUMP));
            if (!sm) {
                l[i] = xl;
                r[i] = xr;
                continue;
            }
            st_frame(p, s, sm, act, &v, sp, &xl, &xr, 0);
            l[i] = xl;
            r[i] = xr;
        }
    }
    for (k = 0; k < 2u; k++) {
        s->lp[k] = fm_flush(s->lp[k]);
        s->lp2[k] = fm_flush(s->lp2[k]);
        s->sw[0][k].ic1 = fm_flush(s->sw[0][k].ic1);
        s->sw[0][k].ic2 = fm_flush(s->sw[0][k].ic2);
        s->sw[1][k].ic1 = fm_flush(s->sw[1][k].ic1);
        s->sw[1][k].ic2 = fm_flush(s->sw[1][k].ic2);
        s->hf[k].ic1 = fm_flush(s->hf[k].ic1);
        s->hf[k].ic2 = fm_flush(s->hf[k].ic2);
    }
    for (k = 0; k < 8u; k++) {
        s->kf[k][0].ic1 = fm_flush(s->kf[k][0].ic1);
        s->kf[k][0].ic2 = fm_flush(s->kf[k][0].ic2);
        s->kf[k][1].ic1 = fm_flush(s->kf[k][1].ic1);
        s->kf[k][1].ic2 = fm_flush(s->kf[k][1].ic2);
    }
    for (k = 0; k < 4u; k++)
        s->rad[k] = fm_flush(s->rad[k]);
}

/* n frames, GD_SPAN at most (fxp_process: a block is one call of this): the requests, the pre-roll, then the
 * punch-ins between the guard's two passes */
static __attribute__((noinline)) void fxp_span(fxp_t *p, float *l, float *r, uint32_t n, float sp)
{
    pin_t *s = PS(p);
    uint32_t on = p->req_on, off = p->req_off, k, act;
    gd_ref_t gd;
    float hpk = 0.0f, hsq = 0.0f;
    int tracked = 0;
    sp = fm_maxf(sp, 64.0f);
    p->req_on = 0u;                   /* (the main loop sets bits; a set between the read and here waits a block) */
    p->req_off = 0u;
    for (k = 0; k < FXP_COUNT; k++) {
        uint32_t b = 1u << k;
        if (on & b) {
            s->held |= b;
            s->tail &= ~b;
            if (!(s->snd & b) || ((BUFFER_FX | SEND_FX) & b))
                s->tt[k] = 0u;
            s->snd |= b;
            if (BUFFER_FX & b) {
                if (s->bfx < 0)
                    start_buffer(p, k, sp, 0.0f);
                else if (s->bfx != (int32_t)k) {
                    s->held &= ~(1u << (uint32_t)s->bfx);   /* the running one fades out first */
                    s->tail &= ~(1u << (uint32_t)s->bfx);
                    s->bpend = (int32_t)k;
                } else {
                    start_buffer(p, k, sp, 0.0f);
                }
            }
        }
        if (off & b) {
            if (k == FXP_SPINUP && s->bfx == FXP_SPINUP && (s->held & b) && s->sv[1] && !(s->tail & b)) {
                s->tail |= b;         /* SPIN-UP RELEASE: it spins up now, from where the capture is */
                s->trel = s->t;
                s->rp = (float)s->t;
                s->kv = s->kv2 = 0.0f;
                continue;
            }
            s->held &= ~b;
            s->tail &= ~b;
            if (s->bpend == (int32_t)k)
                s->bpend = -1, s->snd &= ~b;
        }
    }
    if (s->bfx >= 0 && (RESTART_FX >> (uint32_t)s->bfx & 1u) && !s->rst) {   /* a loop's choice turned: start over */
        uint32_t id = (uint32_t)s->bfx;
        for (k = 0; k < FXP_NPAR; k++)
            if (FXP_PARAMS[id][k].fmt == PF_ENUM && ci(p, id, k) != s->sv[k])
                s->rst = 1u;
    }
    if ((s->tail & B(FXP_SPINUP)) && s->t - s->trel >= (uint32_t)(int32_t)s->L)
        s->held &= ~B(FXP_SPINUP), s->tail &= ~B(FXP_SPINUP);   /* up to speed: back to the live sound */
    if (s->bfx < 0 && p->cap && (p->arm || p->arm_lane)) {
        hist_put(p, l, r, n, &hpk, &hsq);   /* (before the stacking FX: the pre-roll holds the target as it plays) */
        tracked = n > 0u;
    } else if (s->bfx < 0) {
        s->hon = 0u;
    }
    act = s->snd & ~SEND_FX;
    if (!p->cap)
        act &= ~BUFFER_FX;
    if (!act) {
        if (tracked)                  /* (the guard's reference follows the pre-roll: two windows of its length) */
            gd_note(s, hpk, hsq, n, 0, GD_WIN_ARM);
        guard_tail(s, l, r, n);
        return;
    }
    guard_dry(s, l, r, n, &gd);
    fxp_run(p, l, r, n, sp, act);
    guard_wet(s, l, r, n, &gd, act);
    if (!s->gkeep && !(s->snd & ~SEND_FX & (p->cap ? ~0u : ~BUFFER_FX)))
        s->gon = 0u;                  /* (the last one ended inside this call, the gain at 1: the guard rests) */
}

void fxp_process(fxp_t *p, float *l, float *r, uint32_t n, float sp)
{
    pin_t *s = PS(p);
    while (n > GD_SPAN) {             /* (the guard's goals are a block's: a longer call, the tests', a block at a
                                       * time, the grid's place moved on with it) */
        fxp_span(p, l, r, GD_SPAN, sp);
        if (s->gpos >= 0.0f)
            s->gpos += (float)GD_SPAN / fm_maxf(sp, 64.0f);
        l += GD_SPAN, r += GD_SPAN, n -= GD_SPAN;
    }
    fxp_span(p, l, r, n, sp);
}

/* the send punch-ins, a block: their fades (8 ms in and out), their values' weights (let go over 1.5 s), what the
 * mix does with the target (DUB THROW, WASH: into a bus; ECHO OUT: a throw of THROW long, the dry and the buses'
 * other input cut, the tails held long) */
void fxp_sends(fxp_t *p, uint32_t n, float sp, fxp_send_t *o)
{
    pin_t *s = PS(p);
    float step = FADE * (float)n, rel = 1.0f - TAIL_K * (float)n, gt, ge, gw, env, dub, wash;
    uint32_t j;
    sp = fm_maxf(sp, 64.0f);
    o->thr0[0] = s->thr0[0], o->thr0[1] = s->thr0[1];
    o->dry0 = s->dry0, o->bus0 = s->bus0;
    for (j = 0; j < 3u; j++) {
        uint32_t id = FXP_THROW + j, b = 1u << id;
        if (!(s->snd & b)) {
            s->g[id] = 0.0f;
            s->tw[j] = 0.0f;
            continue;
        }
        if (s->held & b)
            s->g[id] = fm_minf(1.0f, s->g[id] + step);
        else
            s->g[id] = fm_maxf(0.0f, s->g[id] - step);
        s->tw[j] = (s->held & b) ? fm_maxf(s->tw[j], s->g[id]) : s->tw[j] * (rel > 0.0f ? rel : 0.0f);
        s->tt[id] += n;
        if (!(s->held & b) && s->g[id] <= 0.0f && s->tw[j] < 0.06f)
            s->snd &= ~b, s->tw[j] = 0.0f;
    }
    gt = s->g[FXP_THROW], gw = s->g[FXP_WASH], ge = s->g[FXP_ECHOOUT];
    env = (float)s->tt[FXP_ECHOOUT] < S_ETHR[ci(p, FXP_ECHOOUT, 1)] * sp ? 1.0f : 0.0f;   /* ECHO OUT's throw */
    /* (into a bus at unity at most, two of them together too: 0.3.8, never louder than what is thrown in) */
    dub = gt * U(FXP_THROW, 0) * U(FXP_THROW, 0);
    wash = gw * U(FXP_WASH, 0) * U(FXP_WASH, 0);
    o->thr[0] = fm_minf(1.0f, dub + ge * env * (1.0f - U(FXP_ECHOOUT, 2)));
    o->thr[1] = fm_minf(1.0f, wash + ge * env * U(FXP_ECHOOUT, 2));
    o->dry = (1.0f - gw * (1.0f - U(FXP_WASH, 3))) * (1.0f - ge * U(FXP_ECHOOUT, 3));
    /* Make room for the returns while throwing. The mix ramps dry0 to dry
     * with the sends. A zero SEND leaves the dry level exactly alone. */
    o->dry *= (1.0f - 0.20f * dub) * (1.0f - 0.35f * wash);
    o->bus = 1.0f - ge * U(FXP_ECHOOUT, 3);
    o->wd = fm_maxf(s->tw[0], s->tw[2]);
    o->fdbk = s->tw[0] >= s->tw[2] ? RAW(FXP_THROW, 1) : RAW(FXP_ECHOOUT, 0);
    o->lp = s->tw[0] > 0.0f ? RAW(FXP_THROW, 2) : -1.0f;
    o->dtime = gt > 0.5f ? D_THT[ci(p, FXP_THROW, 3)] : -1;
    o->wr = fm_maxf(s->tw[1], s->tw[2]);
    o->decay = s->tw[1] >= s->tw[2] ? RAW(FXP_WASH, 1) : RAW(FXP_ECHOOUT, 0);
    o->damp = s->tw[1] > 0.0f ? RAW(FXP_WASH, 2) : -1.0f;
    s->thr0[0] = o->thr[0], s->thr0[1] = o->thr[1];
    s->dry0 = o->dry, s->bus0 = o->bus;
}

/* the CPU meter: each one's while it sounds (per mille of a core a block, the bench: fx.h); the pre-roll a little */
static const uint8_t COST_PM[FXP_COUNT] = CT_FXP_COST_PM;   /* (voice/cost_tables.h: the on-device bench) */
uint32_t fxp_cost_pm(const fxp_t *p)
{
    uint32_t m = fxp_sounding(p), c = 0, k;
    for (k = 0; k < FXP_COUNT; k++)
        if (m & 1u << k)
            c += COST_PM[k];
    if (m & ~SEND_FX)                 /* the guard runs with them (cost_tables.h: a placeholder, calibrate.py) */
        c += CT_FXP_GUARD_PM;
    if (!m && (p->arm || p->arm_lane))
        c += 2u;
    return c;
}
