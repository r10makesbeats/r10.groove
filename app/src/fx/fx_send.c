/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The send FX (docs/DESIGN.md § FX): DELAY and REVERB, one each, 100 % wet on their buses, both at a reduced rate
 * (more time in the same memory, less work; their tails stop where a delay's and a room's repeats darken anyway).
 * DELAY at half the rate (22 kHz: the bus in through a 1-2-1 low-pass every other frame, back up by a straight line
 * between samples), REVERB at a third (14.7 kHz: the mean of three frames in, a straight line out).
 *
 * DELAY: one 12-bit line (two samples in three bytes: 1.24 s in 40 KB; truncated toward zero, so a dying loop ends
 * in silence), stereo taps: MONO (both sides at T), PING (left at T, right at 2T, the loop from 2T: the repeats
 * alternate sides; T at most half the line), WIDE (right at 3/4 T). TIME: a division of the tempo (one too long for
 * the line halves until it fits) or FREE ms; a change of time glides (a tape-like pitch bend, no click). What goes
 * into the line (the send plus the feedback) passes a high-pass and a low-pass, so every repeat, the first too, is
 * one pass more filtered; the feedback goes through a soft limiter (never above +-1) and is at most 95 %: it
 * cannot run away. MOD wobbles the read (a slow sine plus drift); LOFI crushes the loop (bits, sample
 * hold, a darker top), so each repeat is grittier than the last.
 *
 * The lag (0.2.12, docs/DESIGN.md § FX "The sends run a block behind"): in LOW LAT the mix hands each bus's block to
 * the send FX one block late (they run beside the next block's voices on the second core), so both are told the lag
 * and take it back out. DELAY: the taps that are heard read lag frames less far back than the tap the loop feeds
 * back from, so an echo and every repeat sound when they did (the loop's own length is the delay's time, untouched;
 * the wobble the heard taps follow is the loop's lag frames on, kept ahead by a ring of its steps). A time under
 * the lag plus 3 half-rate samples cannot be taken back whole: that tap sounds as soon as it can. REVERB: its
 * pre-delay is shortened by the lag's whole reverb samples (85 of the 85.3: a frame late), as far as it has any;
 * with PRE under 5.8 ms the reverb starts that much later.
 *
 * REVERB: an 8-line feedback delay network at a third of the rate (14.7 kHz: the three frames' mean in, a
 * straight line back out; its tail stops near 7 kHz, which DAMP darkens further anyway). The approach follows
 * Felucca's HALL (firmware/src/fx.c, GPL-3.0, by Leo Kuroshita / Hugelton Instruments: a reduced rate, mutually
 * prime lines that all feed each other, slow drifting taps, two diffusers, damping in half the lines); the code
 * here is new. The send -> LOCUT -> pre-delay -> 2 allpass diffusers (a hit smeared into a burst)
 * -> 8 lines (34 .. 62 ms at full SIZE), four of them through a one-pole low-pass (DAMP: the mixing takes every
 * echo through them, as in Felucca's HALL), each through its gain for DECAY (every line loses 60 dB in DECAY
 * seconds), mixed by an 8 x 8 Hadamard matrix (every line feeds every line). Lines 1 and 5 are
 * read through slow sines (resonances drift instead of ringing); the other six read whole samples (cheaper). Left:
 * lines 0 2 4 6, right 1 3 5 7, with alternating signs; WIDTH scales the difference. TYPE: ROOM (short lines, light
 * diffusion), PLATE (dense, bright, a little movement), HALL (long lines, more movement). SIZE glides the lengths.
 * Lines are 16-bit (+-4 full scale, truncated toward zero: a tail ends in silence). */
#include "fx.h"
#include "../voice/cost_tables.h"
#include "fx_dsp.h"

#define SR GROOVE_SR
#define SRH (0.5f * GROOVE_SR)
#define SRT (GROOVE_SR / 3.0f)          /* the reverb's rate */

/* ---- DELAY ----------------------------------------------------------------------------------------------------- */
static const char *const DTIMES[DLY_TIMES] = {"FREE", "1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D",
                                              "1/4T", "1/4",  "1/4D",  "1/2",  "1/2D",  "1 BAR"};
static const float DSTEPS[DLY_TIMES] = {0.0f, 0.5f, 0.6666667f, 1.0f, 1.5f, 1.3333333f, 2.0f, 3.0f, 2.6666667f, 4.0f,
                                        6.0f, 8.0f, 12.0f, 16.0f};   /* in 16ths */
static const char *const DMODES[3] = {"MONO", "PING", "WIDE"};

const param_def_t FXD_PARAMS[DLY_N] = {
    {"TIME", 0, DLY_TIMES - 1, DLY_1_8D, PF_ENUM, PC_LIN, 0, PF_NOLOCK, DTIMES, 0.0f, 0.0f},
    {"MS", 0, 100, 60, PF_MS, PC_EXP, 0, 0, 0, 5.0f, 1200.0f},          /* TIME FREE */
    {"FDBK", 0, 100, 45, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 0.95f},         /* capped: never runs away */
    {"HP", 0, 100, 30, PF_HZ, PC_EXP, 0, 0, 0, 20.0f, 2000.0f},
    {"LP", 0, 100, 60, PF_HZ, PC_EXP, 0, 0, 0, 500.0f, 10000.0f},
    {"MODE", 0, 2, DLY_PING, PF_ENUM, PC_LIN, 0, PF_NOLOCK, DMODES, 0.0f, 0.0f},
    {"MOD", 0, 100, 10, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"LOFI", 0, 100, 0, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
};

#define DLY_AHEAD 128u                /* half-rate ticks in a block: how far ahead the heard taps' wobble runs */
typedef struct {
    float dcur, dtgt, fb, hpc, lpc, mod, lofi;
    float x1, x2;                     /* the last two bus frames (the 1-2-1 decimator) */
    float hp[2], lp[2], lp2[2];       /* the two taps' filters */
    float pl, pr, cl, cr;             /* half-rate outputs: the one before, the newest */
    float lph, drift, dgt, hold;      /* the wobble's phase and drift; LOFI's held sample */
    float mcur, mstep, pend;          /* the wobble now, its step; the even sample waiting for its pair */
    uint32_t mode, hcnt, rng, first, hcnt2;
    /* the lag (above): the wobble DLY_AHEAD ticks on (what the heard taps follow) and its step, its last 8 steps
     * (the loop's wobble takes them 8 segments later), the lag taken out now (half-rate samples, gliding) */
    float ma, mastep, ms[DLY_AHEAD / 16u], lcur;
    uint32_t mi;
    float bar16;                      /* the bar over 16 steps (fxd_bar; 0: none set, 4/4): TIME's 1 BAR */
} dly_t;
typedef char grv_dly_fits[sizeof(dly_t) <= FXD_STATE_WORDS * 4u ? 1 : -1];
typedef char grv_dly_lag[DLY_AHEAD == GROOVE_BLOCK / 2u && DLY_AHEAD % 16u == 0u ? 1 : -1];
#define DS(d) ((dly_t *)(void *)(d)->st)
#define DLY_LAT 1.5f                  /* frames the decimator and the interpolation add: taken off the time */

static float dpar(const fxd_t *d, uint32_t i) { return params_physf(&FXD_PARAMS[i], d->p[i]); }
static uint32_t dint(const fxd_t *d, uint32_t i)
{
    int32_t v = (int32_t)(d->p[i] + 0.5f);
    return v < FXD_PARAMS[i].min ? (uint32_t)FXD_PARAMS[i].min : v > FXD_PARAMS[i].max ? (uint32_t)FXD_PARAMS[i].max
                                                                                         : (uint32_t)v;
}

void fxd_bar(fxd_t *d, uint32_t bar) { DS(d)->bar16 = (float)(bar >= 1u && bar <= 64u ? bar : 16u) * (1.0f / 16.0f); }

float fxd_time(const fxd_t *d, float spstep)
{
    uint32_t t = dint(d, DLY_TIME), mode = dint(d, DLY_MODE);
    float lim = 2.0f * (float)(d->len > 8u ? d->len - 8u : 0u) / (mode == DLY_PING ? 2.0f : 1.0f), f;
    if (t == DLY_FREE)
        return fm_clampf(dpar(d, DLY_MS) * 0.001f * SR, 8.0f, lim);
    f = DSTEPS[t];
    if (f >= 16.0f && DS(d)->bar16 > 0.0f)   /* (1 BAR: the playing pattern's; at 4/4 a factor of exactly 1) */
        f *= DS(d)->bar16;
    f *= fm_maxf(spstep, 1.0f);
    while (f > lim && f > 8.0f)
        f *= 0.5f;                    /* a division the line cannot hold: the next one down, still in time */
    return fm_maxf(f, 8.0f);
}

void fxd_reset(fxd_t *d)
{
    uint32_t i;
    for (i = 0; i < FXD_STATE_WORDS; i++)
        d->st[i] = 0u;
    if (d->buf)
        for (i = 0; i < d->len / 2u * 3u; i++)
            d->buf[i] = 0;
    d->w = 0;
    d->ph = 0;
    DS(d)->rng = 0x1234567u;
    DS(d)->first = 1u;
    d->dirty = 1;
}

void fxd_init(fxd_t *d, void *mem, uint32_t bytes)
{
    uint32_t i;
    d->buf = (uint8_t *)mem;
    d->len = mem ? bytes / 3u * 2u : 0u;
    if (d->len > FXD_SAMPLES)
        d->len = FXD_SAMPLES;
    for (i = 0; i < DLY_N; i++)
        d->p[i] = (float)FXD_PARAMS[i].def;
    for (i = 0; i < FXD_STATE_WORDS; i++)
        d->st[i] = 0u;
    fxd_reset(d);
}

void fxd_set(fxd_t *d, uint32_t i, float v)
{
    if (i < DLY_N && d->p[i] != v) {
        d->p[i] = v;
        d->dirty = 1;
    }
}

static inline float dread(const uint8_t *buf, uint32_t len, uint32_t w, float back)
{
    float pos = (float)(w + len) - back, fr, a, b;
    uint32_t ip = (uint32_t)(int32_t)pos, i0;
    fr = pos - (float)ip;
    i0 = ip >= len ? ip - len : ip;  /* (pos < 2 len: no division) */
    if (!(i0 & 1u)) {                 /* an even sample and the next: one 3-byte group (len is even) */
        fxu_get12x2(buf, i0 >> 1, &a, &b);
    } else {
        a = fxu_get12(buf, i0);
        b = fxu_get12(buf, i0 + 1u == len ? 0u : i0 + 1u);
    }
    return a + fr * (b - a);
}

/* the wobble's next 16-tick segment: its phase and drift on, the step that takes cur to the new target */
static float dly_wobble(dly_t *s, float lrate, float lamp, float cur)
{
    float mt;
    s->lph += 16.0f * lrate;
    if (s->lph >= 1.0f) {
        s->lph -= 1.0f;
        s->dgt = fxu_noise(&s->rng);
    }
    s->drift += 0.008f * (s->dgt - s->drift);
    mt = lamp * (0.75f * fm_sin_turns(s->lph) + 0.25f * s->drift);
    return (mt - cur) * (1.0f / 16.0f);
}

void fxd_process(fxd_t *d, float *l, float *r, uint32_t n, float spstep, uint32_t lag)
{
    dly_t *s = DS(d);
    uint32_t i;
    float ksm = fxu_tc(60.0f, SRH), lrate, lamp, bits = 0.0f, ql = 0.0f, hsteps, ltgt = 0.5f * (float)lag;
    if (!d->buf || d->len < 64u) {
        for (i = 0; i < n; i++)
            l[i] = r[i] = 0.0f;
        return;
    }
    if (d->dirty) {
        s->fb = dpar(d, DLY_FDBK);
        s->hpc = fxu_lpc(dpar(d, DLY_HP), SRH);
        s->mod = dpar(d, DLY_MOD);
        s->lofi = dpar(d, DLY_LOFI);
        s->lpc = fxu_lpc(dpar(d, DLY_LP) * (1.0f - 0.6f * s->lofi), SRH);
        s->mode = dint(d, DLY_MODE);
        d->dirty = 0;
    }
    s->dtgt = 0.5f * (fxd_time(d, spstep) - DLY_LAT);   /* in half-rate samples */
    lrate = (0.3f + 2.7f * s->mod) / SRH;
    lamp = s->mod * s->mod * 0.002f * SRH;              /* up to +-2 ms */
    if (s->first) {
        uint32_t k, j;
        s->dcur = s->dtgt;
        s->lcur = ltgt;
        for (k = 0; k < DLY_AHEAD / 16u; k++) {   /* the wobble's first segments, DLY_AHEAD ticks' worth: the loop's
                                                 * takes them from here on as it always ran them */
            s->ms[k] = dly_wobble(s, lrate, lamp, s->ma);
            for (j = 0; j < 16u; j++)
                s->ma += s->ms[k];
        }
        s->mi = 0u;
        s->first = 0u;
    }
    if (s->lofi > 0.0f) {
        bits = 12.0f - 8.0f * s->lofi;
        ql = fm_exp2f(bits - 2.0f);
    }
    hsteps = 1.0f + fm_floorf(3.0f * s->lofi);
    {
        /* the hot state in locals (the output stores could alias it) */
        float dcur = s->dcur, dtgt = s->dtgt, mcur = s->mcur, mstep = s->mstep, hp = s->hp[0], lp = s->lp[0];
        float ma = s->ma, mastep = s->mastep, lcur = s->lcur;
        float lp2 = s->lp2[0], pl = s->pl, pr = s->pr, cl = s->cl, cr = s->cr, x1 = s->x1, x2 = s->x2;
        float fb = s->fb, hpc = s->hpc, lpc = s->lpc, lofi = s->lofi;
        float maxd = (float)(s->mode == DLY_PING ? d->len / 2u : d->len) - 4.0f, hold = s->hold, pend = s->pend;
        uint32_t mode = s->mode, ph = d->ph, len = d->len, w = d->w, hc2 = s->hcnt2, hcnt = s->hcnt;
        uint8_t *buf = d->buf;        /* (locals: the line's byte stores could alias any field) */
        for (i = 0; i < n; i++) {
            float x = 0.5f * (l[i] + r[i]);
            if (ph) {                 /* a half-rate tick */
                float in = 0.25f * (x2 + x) + 0.5f * x1, dl, t0, t1, wv, fbk;
                dcur += ksm * (dtgt - dcur);
                if ((hc2++ & 15u) == 0u) {   /* the wobble every 16 ticks, stepped between: the next segment made
                                              * for DLY_AHEAD ticks on, the loop's the one made that long ago */
                    mstep = s->ms[s->mi & (DLY_AHEAD / 16u - 1u)];
                    mastep = dly_wobble(s, lrate, lamp, ma);
                    s->ms[s->mi & (DLY_AHEAD / 16u - 1u)] = mastep;
                    s->mi++;
                }
                mcur += mstep;
                ma += mastep;
                dl = fm_clampf(dcur + mcur, 3.0f, maxd);
                if (lcur > 0.0f || ltgt > 0.0f) {   /* a lag to take out (above): the heard taps that much nearer,
                                                     * on the wobble as it will be then; the loop's tap where it was */
                    float dh = fm_clampf(dcur + ma, 3.0f, maxd), d2, lf;
                    uint32_t li, l0, l1;
                    lcur += ksm * (ltgt - lcur);
                    li = (uint32_t)(int32_t)lcur;   /* (whole samples, and what a glide leaves between) */
                    lf = lcur - (float)li;
                    d2 = mode == DLY_PING ? 2.0f * dh : 0.75f * dh;
                    /* (a tap nearer than the lag and 3 samples: as near as it can be) */
                    l0 = dh - lf - (float)li >= 3.0f ? li : dh - lf > 3.0f ? (uint32_t)(int32_t)(dh - lf - 3.0f) : 0u;
                    l1 = d2 - lf - (float)li >= 3.0f ? li : d2 - lf > 3.0f ? (uint32_t)(int32_t)(d2 - lf - 3.0f) : 0u;
                    /* (read as from the write place that many samples on: the very arithmetic of the tap an
                     * unlagged line reads then, so the two agree to the bit) */
                    t0 = dread(buf, len, w + l0 >= len ? w + l0 - len : w + l0, dh - lf);
                    t1 = mode == DLY_MONO ? t0 : dread(buf, len, w + l1 >= len ? w + l1 - len : w + l1, d2 - lf);
                    fbk = dread(buf, len, w, mode == DLY_PING ? 2.0f * dl : dl);
                } else {
                    t0 = dread(buf, len, w, dl);
                    t1 = mode == DLY_MONO ? t0 : dread(buf, len, w, mode == DLY_PING ? 2.0f * dl : 0.75f * dl);
                    fbk = mode == DLY_PING ? t1 : t0;
                }
                /* into the line: the send plus the feedback, through the filters once a pass (so every repeat,
                 * the first one too, is filtered once more than the one before: one chain, not one a tap) */
                wv = in + fb * fxu_soft(fbk);   /* |soft| <= 1: the loop stays under 0.95 */
                hp += hpc * (wv - hp) + FXU_DN;
                wv -= hp;
                lp += lpc * (wv - lp) + FXU_DN;
                wv = lp;
                if (lofi > 0.0f) {
                    float k = 1.0f + 1.5f * lofi;   /* drive, then back: small-signal gain 1, loud repeats squashed */
                    lp2 += lpc * (wv - lp2) + FXU_DN;
                    wv = fxu_soft(lp2 * k) / k;
                    wv = (float)(int32_t)(wv * ql) / ql;   /* toward zero: no limit cycle, a dying loop ends */
                    if (++hcnt >= (uint32_t)hsteps) {
                        hcnt = 0u;
                        hold = wv;
                    }
                    wv = hold;
                }
                if (w & 1u)           /* the pair (even, odd) written whole: no read-modify-write */
                    fxu_put12x2(buf, w >> 1, pend, wv);
                else
                    pend = wv;        /* (the even one waits a tick: the reads stay 3 samples back) */
                w = w + 1u == len ? 0u : w + 1u;
                pl = cl, pr = cr;
                cl = t0, cr = t1;
                l[i] = 0.5f * (pl + cl);
                r[i] = 0.5f * (pr + cr);
            } else {
                l[i] = cl;
                r[i] = cr;
            }
            x2 = x1;
            x1 = x;
            ph ^= 1u;
        }
        s->dcur = dcur, s->mcur = mcur, s->mstep = mstep, s->hp[0] = fm_flush(hp), s->lp[0] = fm_flush(lp);
        s->ma = ma, s->mastep = mastep, s->lcur = lcur;
        s->lp2[0] = fm_flush(lp2), s->pl = pl, s->pr = pr, s->cl = cl, s->cr = cr, s->x1 = x1, s->x2 = x2;
        d->ph = ph;
        d->w = w;
        s->hcnt2 = hc2, s->hcnt = hcnt, s->hold = hold, s->pend = pend;
    }
}

/* ---- REVERB ---------------------------------------------------------------------------------------------------- */
static const char *const RTYPES[3] = {"ROOM", "PLATE", "HALL"};
const param_def_t FXR_PARAMS[REV_N] = {
    {"SIZE", 0, 100, 60, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"DECAY", 0, 100, 45, PF_MS, PC_EXP, 0, 0, 0, 200.0f, 12000.0f},    /* RT60 */
    {"PRE", 0, 100, 10, PF_MS, PC_LIN, 0, 0, 0, 0.0f, 100.0f},
    {"DAMP", 0, 100, 40, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"WIDTH", 0, 100, 80, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f},
    {"TYPE", 0, 2, REV_PLATE, PF_ENUM, PC_LIN, 0, PF_NOLOCK, RTYPES, 0.0f, 0.0f},
    {"LOCUT", 0, 100, 30, PF_HZ, PC_EXP, 0, 0, 0, 20.0f, 600.0f},
};

#define RV_PRE 1472u                  /* 100 ms at a third of the rate */
#define RV_MARGIN 16u                 /* each line's room for its modulation */
static const uint16_t RV_LEN[FXR_LINES] = {499, 541, 587, 641, 691, 751, 823, 911};   /* 34 .. 62 ms */
#define RV_NAP 2u                     /* the diffusers */
static const uint16_t RV_AP[RV_NAP] = {163, 227};
#define RV_TOTAL (RV_PRE + 163u + 227u + 499u + 541u + 587u + 641u + 691u + 751u + 823u + 911u + \
                  FXR_LINES * RV_MARGIN)
typedef char grv_rv_mem[RV_TOTAL * 2u == FXR_MEM_BYTES ? 1 : -1];

typedef struct {
    float d[FXR_LINES], dt[FXR_LINES], g[FXR_LINES], lp[FXR_LINES];
    float lpc, apg, mamp, width, hpc, hp, pre, mph;
    float x1, x2, pl, pr, cl, cr, tl, tr, mz[2];   /* the output now, its steps a frame, the sample it goes to */
    uint16_t w[FXR_LINES], aw[RV_NAP], off[FXR_LINES], aoff[RV_NAP], pw, first;
    uint32_t type;
} rev_t;
typedef char grv_rev_fits[sizeof(rev_t) <= FXR_STATE_WORDS * 4u ? 1 : -1];
#define RS(v) ((rev_t *)(void *)(v)->st)

static float rpar(const fxr_t *v, uint32_t i) { return params_physf(&FXR_PARAMS[i], v->p[i]); }

void fxr_reset(fxr_t *v)
{
    uint32_t i;
    for (i = 0; i < FXR_STATE_WORDS; i++)
        v->st[i] = 0u;
    if (v->buf)
        for (i = 0; i < RV_TOTAL; i++)
            v->buf[i] = 0;
    {
        uint32_t off = RV_PRE;
        for (i = 0; i < RV_NAP; i++) {
            RS(v)->aoff[i] = (uint16_t)off;
            off += RV_AP[i];
        }
        for (i = 0; i < FXR_LINES; i++) {
            RS(v)->off[i] = (uint16_t)off;
            off += RV_LEN[i] + RV_MARGIN;
        }
    }
    RS(v)->first = 1u;
    v->dirty = 1;
    v->ph = 0;
}

void fxr_init(fxr_t *v, void *mem, uint32_t bytes)
{
    uint32_t i;
    v->buf = (int16_t *)mem;
    v->ok = mem && bytes >= FXR_MEM_BYTES;
    for (i = 0; i < REV_N; i++)
        v->p[i] = (float)FXR_PARAMS[i].def;
    fxr_reset(v);
}

void fxr_set(fxr_t *v, uint32_t i, float val)
{
    if (i < REV_N && v->p[i] != val) {
        v->p[i] = val;
        v->dirty = 1;
    }
}

static void rv_targets(fxr_t *v)
{
    rev_t *s = RS(v);
    uint32_t k;
    int32_t t = (int32_t)(v->p[REV_TYPE] + 0.5f);
    float size = rpar(v, REV_SIZE), sc;
    s->type = t < 0 ? 0u : t > 2 ? 2u : (uint32_t)t;
    sc = (s->type == REV_ROOM ? 0.5f : s->type == REV_PLATE ? 0.8f : 1.0f) * (0.35f + 0.65f * size);
    for (k = 0; k < FXR_LINES; k++)
        s->dt[k] = (float)RV_LEN[k] * sc;
    s->apg = s->type == REV_ROOM ? 0.5f : s->type == REV_PLATE ? 0.72f : 0.62f;
    s->mamp = s->type == REV_ROOM ? 0.7f : s->type == REV_PLATE ? 2.0f : 4.0f;
    s->lpc = fxu_lpc(6000.0f * fm_exp2f(-3.3f * rpar(v, REV_DAMP)) * (s->type == REV_PLATE ? 1.0f : 0.85f), SRT);
    s->width = rpar(v, REV_WIDTH);
    s->hpc = fxu_lpc(rpar(v, REV_LOCUT), SRT);
    s->pre = fm_clampf(rpar(v, REV_PRE) * 0.001f * SRT, 0.0f, (float)(RV_PRE - 2u));
    if (s->first) {
        for (k = 0; k < FXR_LINES; k++)
            s->d[k] = s->dt[k];
        s->first = 0u;
    }
}

static inline float rv_read(const int16_t *b, uint32_t len, uint32_t w, float back)
{
    float pos = (float)(w + len) - back, fr, a;
    uint32_t ip = (uint32_t)(int32_t)pos, i0, i1;
    fr = pos - (float)ip;
    i0 = ip >= len ? ip - len : ip;  /* (pos < 2 len: no division) */
    i1 = i0 + 1u == len ? 0u : i0 + 1u;
    a = fxu_from16(b[i0]);
    return a + fr * (fxu_from16(b[i1]) - a);
}
static inline float rv_readi(const int16_t *b, uint32_t len, uint32_t w, uint32_t back)
{
    uint32_t i = w + len - back;
    return fxu_from16(b[i >= len ? i - len : i]);
}

void fxr_process(fxr_t *v, float *l, float *r, uint32_t n, uint32_t lag)
{
    rev_t *s = RS(v);
    uint32_t i, k, pback;
    float mo;
    float rt, *mz = s->mz, lpc, apg, mamp;
    if (!v->ok) {
        for (i = 0; i < n; i++)
            l[i] = r[i] = 0.0f;
        return;
    }
    if (v->dirty) {
        rv_targets(v);
        v->dirty = 0;
    }
    lpc = s->lpc, apg = s->apg, mamp = s->mamp;   /* (after the targets: until 0.2.11 a changed value's call still ran
                                                   * on the old ones, the first call after a reset on none: unheard
                                                   * behind 10 ms of pre-delay, not behind the 4 the lag leaves) */
    rt = rpar(v, REV_DECAY) * 0.001f * SRT;
    /* the pre-delay's read, in reverb samples: PRE, less the lag's whole samples as far as it goes (above) */
    pback = (uint32_t)(int32_t)s->pre + 1u;
    mo = (float)pback;
    pback = pback > lag / 3u + 1u ? pback - lag / 3u : 1u;
    mo = (mo - (float)pback) * (0.6f / SRT);   /* (the lines' slow wobble that many samples on too: where the sound
                                                 * that now comes sooner would have met it) */
    uint32_t W[FXR_LINES], AW[RV_NAP], DI[FXR_LINES], PW = s->pw;   /* (locals: the 16-bit lines' stores would
                                                                  * alias them) */
    float LP[FXR_LINES], G[FXR_LINES];
    int16_t *LB[FXR_LINES], *AB[RV_NAP];
    for (k = 0; k < FXR_LINES; k++) {   /* each line's gain for its length now: -60 dB in DECAY */
        s->g[k] = fm_exp2f(-9.9658f * s->d[k] / rt);
        W[k] = s->w[k];
        LP[k] = s->lp[k];
        G[k] = s->g[k] * 0.35355339f;  /* (the matrix's 1 / sqrt 8 folded in) */
        LB[k] = v->buf + s->off[k];
        DI[k] = (uint32_t)(int32_t)s->d[k] + 1u;
    }
    for (k = 0; k < RV_NAP; k++) {
        AW[k] = s->aw[k];
        AB[k] = v->buf + s->aoff[k];
    }
    {
    /* the per-frame state in locals (the output's stores could alias it) */
    float X1 = s->x1, X2 = s->x2, CL = s->cl, CR = s->cr, PL = s->pl, PR = s->pr, TL = s->tl, TR = s->tr, HPS = s->hp;
    uint32_t PH = v->ph;
    for (i = 0; i < n; i++) {
        float x = 0.5f * (l[i] + r[i]);
        if (PH == 2u) {            /* every third frame: the three frames' mean in, one reverb sample */
            float in = (X2 + X1 + x) * (1.0f / 3.0f), u, y[FXR_LINES], h[FXR_LINES], ol, orr, mid, side;
            int16_t *pre = v->buf;
            uint32_t a;
            if (PW % 16u == 0u) {     /* the modulation every 16 half-rate samples */
                s->mph += 16.0f * 0.6f / SRT;
                if (s->mph >= 1.0f)
                    s->mph -= 1.0f;
                mz[0] = mamp * fm_sin_turns(s->mph + mo) + mamp + 1.0f;
                mz[1] = mamp * fm_sin_turns(s->mph + mo + 0.37f) + mamp + 1.0f;
                for (k = 0; k < FXR_LINES; k++) {   /* SIZE glides: at most 1/32 sample a sample */
                    s->d[k] += fm_clampf(s->dt[k] - s->d[k], -0.5f, 0.5f);
                    DI[k] = (uint32_t)(int32_t)s->d[k] + 1u;
                }
            }
            HPS += s->hpc * (in - HPS) + FXU_DN;
            u = in - HPS;
            pre[PW] = fxu_to16(u);
            u = rv_readi(pre, RV_PRE, PW, pback);
            PW = PW + 1u == RV_PRE ? 0u : PW + 1u;
            for (a = 0; a < RV_NAP; a++) {   /* the diffusers */
                float dl = fxu_from16(AB[a][AW[a]]), wv = u + apg * dl;
                u = dl - apg * wv;
                AB[a][AW[a]] = fxu_to16(wv);
                AW[a] = AW[a] + 1u == RV_AP[a] ? 0u : AW[a] + 1u;
            }
            /* lines 1 and 5 move (read between samples), the rest don't; unrolled (no branch a line) */
#define RV_LINE(k, rd)                                                                                             \
    y[k] = rd;                                                                                                     \
    h[k] = G[k] * y[k];
#define RV_DLINE(k, rd)               /* (a damped line: the mix takes every echo through these four) */           \
    y[k] = rd;                                                                                                     \
    LP[k] += lpc * (y[k] - LP[k]) + FXU_DN;                                                                        \
    h[k] = G[k] * LP[k];
#define RV_I(k) rv_readi(LB[k], RV_LEN[k] + RV_MARGIN, W[k], DI[k])
            RV_DLINE(0, RV_I(0))
            RV_LINE(1, rv_read(LB[1], RV_LEN[1] + RV_MARGIN, W[1], s->d[1] + mz[0]))
            RV_LINE(2, RV_I(2))
            RV_DLINE(3, RV_I(3))
            RV_LINE(4, RV_I(4))
            RV_DLINE(5, rv_read(LB[5], RV_LEN[5] + RV_MARGIN, W[5], s->d[5] + mz[1]))
            RV_DLINE(6, RV_I(6))
            RV_LINE(7, RV_I(7))
#undef RV_LINE
#undef RV_DLINE
#undef RV_I
            {                         /* the 8 x 8 Hadamard mix, unrolled */
                float a0 = h[0] + h[1], a1 = h[0] - h[1], a2 = h[2] + h[3], a3 = h[2] - h[3];
                float a4 = h[4] + h[5], a5 = h[4] - h[5], a6 = h[6] + h[7], a7 = h[6] - h[7];
                float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
                float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;
                h[0] = b0 + b4, h[1] = b1 + b5, h[2] = b2 + b6, h[3] = b3 + b7;
                h[4] = b0 - b4, h[5] = b1 - b5, h[6] = b2 - b6, h[7] = b3 - b7;
            }
            {                         /* back into the lines, with the send (signs alternating in pairs) */
                float up = 0.5f * u;
#define RV_W(k, sg)                                                                                                \
    LB[k][W[k]] = fxu_to16(h[k] sg up);                                                                            \
    W[k] = W[k] + 1u == RV_LEN[k] + RV_MARGIN ? 0u : W[k] + 1u;
                RV_W(0, +) RV_W(1, +) RV_W(2, -) RV_W(3, -) RV_W(4, +) RV_W(5, +) RV_W(6, -) RV_W(7, -)
#undef RV_W
            }
            ol = 0.4f * (y[0] - y[2] + y[4] - y[6]);
            orr = 0.4f * (y[1] - y[3] + y[5] - y[7]);
            mid = 0.5f * (ol + orr);
            side = 0.5f * (ol - orr) * s->width;
            /* back to the full rate: a straight line to the new sample over the next three frames */
            CL = TL, CR = TR;   /* (from the last sample exactly: no drift, a tail ends at 0) */
            TL = mid + side, TR = mid - side;
            PL = (TL - CL) * (1.0f / 3.0f);
            PR = (TR - CR) * (1.0f / 3.0f);
        }
        CL += PL;
        CR += PR;
        l[i] = CL;
        r[i] = CR;
        X2 = X1;
        X1 = x;
        PH = PH == 2u ? 0u : PH + 1u;
    }
    s->x1 = X1, s->x2 = X2, s->cl = CL, s->cr = CR, s->pl = PL, s->pr = PR, s->tl = TL, s->tr = TR, s->hp = HPS;
    v->ph = PH;
    }
    s->hp = fm_flush(s->hp);
    s->pw = (uint16_t)PW;
    for (k = 0; k < FXR_LINES; k++) {
        s->lp[k] = fm_flush(LP[k]);
        s->w[k] = (uint16_t)W[k];
    }
    for (k = 0; k < RV_NAP; k++)
        s->aw[k] = (uint16_t)AW[k];
}

/* the CPU meter (per mille of a core a block, the bench: fx.h) */
/* (voice/cost_tables.h: the on-device bench, tools/calibrate.py) */
uint32_t fxd_cost_pm(const fxd_t *d) { return d->p[DLY_LOFI] > 0.5f ? CT_FXD_LOFI_PM : CT_FXD_COST_PM; }
uint32_t fxr_cost_pm(const fxr_t *v)
{
    (void)v;
    return CT_FXR_COST_PM;
}
