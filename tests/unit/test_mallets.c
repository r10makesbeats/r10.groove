/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The MALLETS engine: every model sounds at its defaults; every knob at both ends, low and high notes, soft and
 * hard, lowered rates and random mixes stay finite, denormal-free, under full scale and end after note-off; every
 * model is in tune (A3..A5, 5 cents); the models are told apart by their measured mode ratios and decays; HARDNESS
 * brings up the upper modes; POSITION moves the balance; RESONATOR carries the fundamental; DAMP mutes; TREM
 * modulates at its rate; velocity moves the timbre, not the level; every knob changes the sound. */
#include <math.h>
#include "voice/chain.h"
#include "t.h"

#pragma GCC diagnostic ignored "-Wdouble-promotion"   /* (host-only double maths: the measurements) */
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#include "engines/mallets.h"
#include "groove.h"
#include "fastmath.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void test_mallets(void);

typedef struct { int32_t p[128]; } mctx_t;
static int32_t mget(const void *c, uint32_t id) { return ((const mctx_t *)c)->p[id & 127u]; }

static void mdefaults(mctx_t *c, uint32_t model)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    for (i = 0; i < MAL_NPARAMS; i++)
        c->p[PID_ENGINE + i] = MALLETS_PARAMS[i].def;
    c->p[MAL_MODEL] = (int32_t)model;
}

#define MCAP 132353u                  /* three seconds captured */
static float grv_tm_cap[MCAP];

typedef struct {
    float peak;
    double e_off;                     /* energy from 100 ms after note-off */
    uint32_t frames;
    int bad, ended;
} mstat_t;

/* play a note at rsh (the pool zeroes a voice before note_on), the control hook once a tick, release at hold
 * (frames at the voice's rate), run until it ends (or max); the first MCAP frames kept */
static mstat_t mrun(const mctx_t *c, uint8_t note, uint8_t vel, uint32_t hold, uint32_t max, uint32_t rsh)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0, i, k = ENGINE_CTL(rsh), off = (uint32_t)(0.1f * ENGINE_SR[rsh]);
    float b[GROOVE_CTL];
    engine_note_t n;
    mstat_t s = {0.0f, 0.0, 0, 0, 0};
    n.note = note, n.vel = vel, n.accent = 0, n.kit = 0, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = mget, n.getf = 0, n.ctx = c;
    engine_note_rate(&n, rsh);
    n.pitch = 0.0f;
    n.rel = c->p[PID_AENV + CH_REL] ? params_phys(&CH_AENV[CH_REL], c->p[PID_AENV + CH_REL]) : 0.0f;   /* (a test's REL: raw, 0 none) */
    MALLETS_OPS.note_on(st, &n);
    while (f < max) {
        int alive;
        if (f >= hold && f < hold + k)
            MALLETS_OPS.note_off(st);
        mallets_control(st, &n);
        for (i = 0; i < k; i++)
            b[i] = 0.0f;
        alive = MALLETS_OPS.render(st, b, k);
        for (i = 0; i < k; i++) {
            float x = b[i], a = fabsf(x);
            if (x != x || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            if (f + i < MCAP)
                grv_tm_cap[f + i] = x;
            s.peak = a > s.peak ? a : s.peak;
            if (f + i >= hold + off)
                s.e_off += (double)x * x;
        }
        f += k;
        if (!alive) {
            s.ended = 1;
            break;
        }
    }
    for (i = f; i < MCAP; i++)
        grv_tm_cap[i] = 0.0f;
    s.frames = f;
    return s;
}

/* the complex amplitude of f Hz in the capture over [a, a + w) with a Hann window, its phase referred to frame 0 */
static void dft(uint32_t a, uint32_t w, double f, double *re, double *im)
{
    double sr = 0.0, si = 0.0, sw = 0.0, om = 2.0 * M_PI * f / (double)GROOVE_SR;
    uint32_t i;
    for (i = 0; i < w; i++) {
        double h = 0.5 - 0.5 * cos(2.0 * M_PI * (i + 0.5) / w), x = grv_tm_cap[a + i] * h;
        sr += x * cos(om * (a + i));
        si -= x * sin(om * (a + i));
        sw += h;
    }
    *re = 2.0 * sr / sw;
    *im = 2.0 * si / sw;
}

static double mag(uint32_t a, uint32_t w, double f)
{
    double re, im;
    dft(a, w, f, &re, &im);
    return sqrt(re * re + im * im);
}

/* the frequency near f: the phase advance between two adjacent windows of w frames from a (+-sr / 2w Hz) */
static double freq_near(uint32_t a, uint32_t w, double f)
{
    double r1, i1, r2, i2, d;
    dft(a, w, f, &r1, &i1);
    dft(a + w, w, f, &r2, &i2);
    d = atan2(i2, r2) - atan2(i1, r1);
    while (d > M_PI)
        d -= 2.0 * M_PI;
    while (d < -M_PI)
        d += 2.0 * M_PI;
    return f + d * (double)GROOVE_SR / (2.0 * M_PI * w);
}

static double hz_of(uint32_t note) { return 440.0 * pow(2.0, ((double)note - 69.0) / 12.0); }
static double db(double x) { return 20.0 * log10(x + 1e-30); }

/* each model's three bar modes against the note played (the bells, 0.2.18: CHIMES has no mode at the note itself:
 * its strike note is the ear's, an octave under its first; BELL's first is its prime), then its resonator's mode
 * and its fifth phasor's when that is a partial (0: the mallet's click) */
static const double MRATIO[MAL_MODELS][5] = {{1.0, 3.93, 9.2, 1.0, 0.0},      {1.0, 4.0, 10.0, 1.0, 0.0},
                                             {1.0, 5.93, 16.4, 1.0, 0.0},     {1.0, 2.003, 2.996, 1.0042, 0.0},
                                             {1.0, 2.76, 5.40, 1.0, 0.0},     {1.0, 3.0, 6.0, 1.0, 0.0},
                                             {2.0, 2.988, 4.173, 1.210, 5.556}, {1.0, 1.2, 2.0, 0.5, 1.5}};

static void t_defaults(void)
{
    uint32_t m;
    mctx_t c;
    for (m = 0; m < MAL_MODELS; m++) {
        mstat_t s;
        mdefaults(&c, m);
        s = mrun(&c, 60, 100, 22058u, 20u * 44118u, 0);
        CHECK(!s.bad && s.ended && s.peak > 0.05f && s.peak < 0.9f);
    }
}

/* every knob at both ends; low and high notes, soft and hard; and random mixes at every rate */
static void t_extremes(void)
{
    static const uint8_t NOTES[3] = {28, 64, 100}, VELS[2] = {1, 127};
    uint32_t m, k, e, ni, vi, bad = 0, worst = 0;
    uint32_t rng = 12345u;
    float pk = 0.0f;
    mctx_t c;
    for (m = 0; m < MAL_MODELS; m++)
        for (k = 1; k < MAL_NPARAMS; k++)
            for (e = 0; e < 2u; e++)
                for (ni = 0; ni < 3u; ni++)
                    for (vi = 0; vi < 2u; vi++) {
                        mstat_t s;
                        mdefaults(&c, m);
                        c.p[k] = e ? MALLETS_PARAMS[k].max : MALLETS_PARAMS[k].min;
                        s = mrun(&c, NOTES[ni], VELS[vi], 13235u, 60u * 44118u, 0);
                        bad += s.bad || !s.ended || s.peak >= 0.85f || (s.peak <= 1e-4f && ni < 3u);
                        pk = s.peak > pk ? s.peak : pk;
                        worst = s.frames > worst ? s.frames : worst;
                    }
    CHECK(bad == 0u);
    for (k = 0; k < 300u; k++) {      /* random mixes, every rate, accents too */
        mstat_t s;
        uint32_t i, rsh = k % 3u;
        mdefaults(&c, 0);
        for (i = 0; i < MAL_NPARAMS; i++) {
            rng = rng * 1664525u + 1013904223u;
            c.p[i] = MALLETS_PARAMS[i].min + (int32_t)((rng >> 8) % (uint32_t)(MALLETS_PARAMS[i].max - MALLETS_PARAMS[i].min + 1));
        }
        rng = rng * 1664525u + 1013904223u;
        s = mrun(&c, (uint8_t)(21u + (rng >> 9) % 88u), (uint8_t)(1u + (rng >> 20) % 127u), 8000u >> rsh,
                 (60u * 44118u) >> rsh, rsh);
        bad += s.bad || !s.ended || s.peak >= 0.85f;
        pk = s.peak > pk ? s.peak : pk;
    }
    CHECK(bad == 0u);
    printf("  mallets: every knob's ends and 300 random mixes: loudest %.3f, longest %.1f s\n", pk,
           worst / 44117.6);
}

/* in tune: a soft mallet, a held note, the fundamental by the phase advance */
static void t_tune(void)
{
    uint32_t m, i, note;
    double worst = 0.0;
    mctx_t c;
    for (m = 0; m < MAL_MODELS; m++)
        for (i = 0; i < 3u; i++) {
            double f, ct;
            note = 57u + 12u * i;
            mdefaults(&c, m);
            c.p[MAL_HARD] = 0;
            c.p[MAL_DECAY] = 100;
            c.p[MAL_RESON] = 0;        /* (the pan's shell beats against the fundamental) */
            mrun(&c, (uint8_t)note, 100, 100000u, MCAP, 0);
            f = freq_near(4410u, 2205u, hz_of(note) * MRATIO[m][0]) / MRATIO[m][0];   /* (by its first mode: a
                                                                                        * chime's is the octave) */
            ct = 1200.0 * log2(f / hz_of(note));
            CHECK(fabs(ct) < 5.0);
            worst = fabs(ct) > worst ? fabs(ct) : worst;
        }
    printf("  mallets: every model in tune A3..A5: worst %.2f cents\n", worst);
    /* the bells at every rate (0.2.18): each partial that fits under the voice's top (0.43 of its rate) where its
     * ratio of the strike note says, inside 5 cents, at 44, 22 and 11 kHz (the capture is at the voice's rate: a
     * frequency reads 2^rsh times higher against the full rate's clock) */
    worst = 0.0;
    for (m = MAL_CHIMES; m < MAL_MODELS; m++)
        for (i = 0; i < 3u; i++) {
            uint32_t rsh, k;
            note = 57u + 12u * i;
            for (rsh = 0; rsh < ENGINE_RATES; rsh++) {
                double up = (double)(1u << rsh), fs = hz_of(note);
                mdefaults(&c, m);
                c.p[MAL_HARD] = 70;
                c.p[MAL_DECAY] = 100;
                mrun(&c, (uint8_t)note, 110, 100000u >> rsh, MCAP >> rsh, rsh);
                for (k = 0; k < 5u; k++) {
                    double fe = fs * MRATIO[m][k], f, ct;
                    if (fe > 0.40 * (double)ENGINE_SR[rsh])
                        continue;     /* (over the top: dropped, as every model's modes are) */
                    f = freq_near(2205u >> rsh, 8820u >> rsh, fe * up) / up;
                    ct = 1200.0 * log2(f / fe);
                    CHECK(fabs(ct) < 5.0);
                    worst = fabs(ct) > worst ? fabs(ct) : worst;
                }
            }
        }
    printf("  mallets: the bells' partials in tune A3..A5 at 44 / 22 / 11 kHz: worst %.2f cents\n", worst);
}

/* the mode ratios (a hard mallet at A3, the first 10 ms windows) and the decays: each model its own */
static void t_models(void)
{
    double r2[MAL_MODELS], t60[MAL_MODELS], rr[MAL_MODELS][3];
    uint32_t m, k, j;
    mctx_t c;
    for (m = 0; m < MAL_MODELS; m++) {
        double f0 = hz_of(57), a1, a2;
        mdefaults(&c, m);
        c.p[MAL_HARD] = 100;
        c.p[MAL_POS] = 50;
        c.p[MAL_RESON] = 0;
        mrun(&c, 57, 127, 100000u, MCAP, 0);
        for (k = 0; k < 3u; k++) {
            /* (a bell's prime and tierce are 44 Hz apart at A3: a longer window to tell them apart) */
            double fe = f0 * MRATIO[m][k], f = freq_near(441u, m >= MAL_CHIMES ? 8820u : 441u, fe), r = f / f0;
            CHECK(fabs(r / MRATIO[m][k] - 1.0) < 0.01);
            rr[m][k] = r;
            if (k == 1u)
                r2[m] = r;
        }
        /* the first mode's decay: its level at 0.1 s and 0.5 s */
        a1 = mag(4411u, 2205u, f0 * MRATIO[m][0]);
        a2 = mag(22058u, 2205u, f0 * MRATIO[m][0]);
        t60[m] = 0.4 * 60.0 / (db(a1) - db(a2) + 1e-9);
        printf("  mallets: %-8s mode 2 at x%.3f, mode 3 at x%.3f, fundamental T60 %.2f s (A3)\n",
               MALLETS_PARAMS[MAL_MODEL].labels[m], r2[m], freq_near(441u, 441u, f0 * MRATIO[m][2]) / f0, t60[m]);
    }
    for (m = 0; m < MAL_MODELS; m++)  /* every model's spectrum its own: against every other, a mode 1.5 % apart */
        for (j = m + 1u; j < MAL_MODELS; j++) {
            double far = 0.0;
            for (k = 0; k < 3u; k++)
                far = fabs(rr[m][k] / rr[j][k] - 1.0) > far ? fabs(rr[m][k] / rr[j][k] - 1.0) : far;
            CHECK(far > 0.015);
            if (m < MAL_CHIMES && j < MAL_CHIMES)
                CHECK(fabs(r2[m] / r2[j] - 1.0) > 0.015);   /* (the six bars: their second modes all apart, as ever) */
        }
    /* the bells (0.2.18): the partials that make each one are all there at the defaults (the resonator's: a tube's
     * mode 3 under the note, a bell's hum an octave under; the fifth phasor's: mode 7, the quint), each well above
     * the floor between partials; the lowest rings longest (a bell's hum against its nominal a second in), and a
     * chime rings on long after a marimba has stopped */
    for (m = MAL_CHIMES; m < MAL_MODELS; m++) {
        double f0 = hz_of(57), floor_;
        mdefaults(&c, m);
        mrun(&c, 57, 110, 100000u, MCAP, 0);
        floor_ = mag(2205u, 8820u, f0 * (m == MAL_CHIMES ? 1.6 : 0.75));
        for (k = 0; k < 5u; k++)
            CHECK(mag(2205u, 8820u, f0 * MRATIO[m][k]) > 8.0 * floor_);
        CHECK(db(mag(44118u, 8820u, f0 * MRATIO[m][3])) - db(mag(2205u, 8820u, f0 * MRATIO[m][3]))
              > db(mag(44118u, 8820u, f0 * MRATIO[m][2])) - db(mag(2205u, 8820u, f0 * MRATIO[m][2])) + 3.0);
    }
    CHECK(t60[MAL_CHIMES] > 3.0 * t60[MAL_MARIMBA] && t60[MAL_BELL] > 2.0 * t60[MAL_MARIMBA]);
    CHECK(t60[MAL_VIBES] > 2.0 * t60[MAL_MARIMBA] && t60[MAL_GLOCK] > 2.0 * t60[MAL_MARIMBA]);
    CHECK(t60[MAL_XYLO] < t60[MAL_MARIMBA] && t60[MAL_KALIMBA] > t60[MAL_XYLO]);
}

/* the second mode over the first (dB) in the first 25 ms of A3 */
static double balance(uint32_t model, uint32_t id, int32_t v, uint8_t vel)
{
    mctx_t c;
    double f0 = hz_of(57);
    mdefaults(&c, model);
    c.p[MAL_RESON] = 0;
    c.p[id] = v;
    mrun(&c, 57, vel, 100000u, MCAP, 0);
    /* (a bell: its third mode against its first: the tierce sits too near the prime for the mallet to part them,
     * and a chime has no mode at the note) */
    return db(mag(0, 1102u, f0 * MRATIO[model][model >= MAL_CHIMES ? 2 : 1])) - db(mag(0, 1102u, f0 * MRATIO[model][0]));
}

static void t_controls(void)
{
    double h0 = balance(MAL_MARIMBA, MAL_HARD, 0, 100), h1 = balance(MAL_MARIMBA, MAL_HARD, 100, 100);
    double p0 = balance(MAL_VIBES, MAL_POS, 0, 100), p1 = balance(MAL_VIBES, MAL_POS, 100, 100);
    double v0 = balance(MAL_XYLO, MAL_VEL, 100, 30), v1 = balance(MAL_XYLO, MAL_VEL, 100, 127);
    double r0, r1, d0, d1, a0, a1;
    mctx_t c;
    mstat_t s;
    printf("  mallets: mode 2 over the fundamental: HARD 0 %.1f / 100 %.1f dB; POS 0 %.1f / 100 %.1f dB; vel 30 %.1f"
           " / 127 %.1f dB\n", h0, h1, p0, p1, v0, v1);
    CHECK(h1 > h0 + 12.0);
    CHECK(p1 > p0 + 4.0);
    CHECK(v1 > v0 + 4.0);
    /* velocity: timbre, not level (the fundamental within 1.5 dB) */
    mdefaults(&c, MAL_XYLO);
    mrun(&c, 57, 30, 100000u, MCAP, 0);
    a0 = mag(2205u, 2205u, hz_of(57));
    mrun(&c, 57, 127, 100000u, MCAP, 0);
    a1 = mag(2205u, 2205u, hz_of(57));
    CHECK(fabs(db(a1) - db(a0)) < 1.5);
    /* RESONATOR: the fundamental carried on (its level at 1.0 s) */
    mdefaults(&c, MAL_MARIMBA);
    c.p[MAL_RESON] = 0;
    mrun(&c, 57, 100, 200000u, MCAP, 0);
    r0 = mag(44118u, 4410u, hz_of(57));
    c.p[MAL_RESON] = 100;
    mrun(&c, 57, 100, 200000u, MCAP, 0);
    r1 = mag(44118u, 4410u, hz_of(57));
    printf("  mallets: marimba fundamental at 1 s: RESON 0 %.1f dB, 100 %.1f dB\n", db(r0), db(r1));
    CHECK(db(r1) > db(r0) + 6.0);
    /* the damper (0.5.0: the amp REL's): the release's energy */
    mdefaults(&c, MAL_VIBES);
    c.p[PID_AENV + CH_REL] = 1;
    s = mrun(&c, 60, 100, 8820u, MCAP, 0);
    d0 = s.e_off;
    c.p[PID_AENV + CH_REL] = 127;
    s = mrun(&c, 60, 100, 8820u, MCAP, 0);
    d1 = s.e_off;
    CHECK(d1 > 100.0 * d0);
    /* TREM: the vibes' envelope moves at T RATE (the 5 ms RMS envelope's component there, over a nearby one) */
    {
        static double env[600];
        double rate, re = 0.0, im = 0.0, re2 = 0.0, im2 = 0.0, mn = 1e9, mx = 0.0;
        uint32_t i, j, ne = 0;
        mdefaults(&c, MAL_VIBES);
        c.p[MAL_TREM] = 80;
        c.p[MAL_DECAY] = 100;
        c.p[MAL_RESON] = 100;
        rate = params_phys(&MALLETS_PARAMS[MAL_TRATE], MALLETS_PARAMS[MAL_TRATE].def);
        mrun(&c, 60, 100, 200000u, MCAP, 0);
        for (i = 4410u; i + 220u < MCAP && ne < 600u; i += 220u) {
            double e = 0.0;
            for (j = 0; j < 220u; j++)
                e += (double)grv_tm_cap[i + j] * grv_tm_cap[i + j];
            env[ne++] = log(sqrt(e / 220.0) + 1e-12);
        }
        for (i = 0; i < ne; i++) {
            double t = i * 220.0 / GROOVE_SR, x = env[i] - (env[0] + (env[ne - 1u] - env[0]) * i / (ne - 1u));
            re += x * cos(2.0 * M_PI * rate * t), im += x * sin(2.0 * M_PI * rate * t);
            re2 += x * cos(2.0 * M_PI * rate * 1.7 * t), im2 += x * sin(2.0 * M_PI * rate * 1.7 * t);
            mn = x < mn ? x : mn;
            mx = x > mx ? x : mx;
        }
        printf("  mallets: vibes TREM 80 %% at %.1f Hz: the envelope's swing %.1f dB, at the rate %.1f x a nearby one\n",
               rate, 8.686 * (mx - mn), sqrt((re * re + im * im) / (re2 * re2 + im2 * im2 + 1e-30)));
        CHECK(re * re + im * im > 25.0 * (re2 * re2 + im2 * im2));
        CHECK(8.686 * (mx - mn) > 6.0);
    }
}

/* every knob changes the sound (a 0.5 s capture, released at 0.3 s): its two ends against the defaults */
#define MCMP 22058u
static float grv_tm_a[MCMP];

static double mdiff(void)
{
    double d = 0.0, e = 1e-20;
    uint32_t i;
    for (i = 0; i < MCMP; i++) {
        double x = grv_tm_a[i] - grv_tm_cap[i];
        d += x * x;
        e += (double)grv_tm_a[i] * grv_tm_a[i] + (double)grv_tm_cap[i] * grv_tm_cap[i];
    }
    return d / e;
}

static void t_audible(void)
{
    uint32_t k, i, m, vel;
    mctx_t c;
    for (m = 0; m < MAL_MODELS; m++)
        for (k = 1; k < MAL_NPARAMS; k++) {
            double lo, hi;
            mdefaults(&c, m);
            c.p[PID_AENV + CH_REL] = 23;   /* (a damper the 0.3 s release shows: 41 ms, as DAMP 40 was) */
            if (k == MAL_TRATE)
                c.p[MAL_TREM] = 70;
            vel = k == MAL_VEL ? 30u : 70u;   /* (VEL is how a soft hit differs) */
            mrun(&c, 60, (uint8_t)vel, 13235u, MCMP, 0);
            for (i = 0; i < MCMP; i++)
                grv_tm_a[i] = grv_tm_cap[i];
            c.p[k] = MALLETS_PARAMS[k].min;
            mrun(&c, 60, (uint8_t)vel, 13235u, MCMP, 0);
            lo = mdiff();
            c.p[k] = MALLETS_PARAMS[k].max;
            mrun(&c, 60, (uint8_t)vel, 13235u, MCMP, 0);
            hi = mdiff();
            if (k == MAL_VEL) {        /* (the timbre, not the level: the second mode's share, 3 dB and more) */
                double d = balance(m, MAL_VEL, 100, 30) - balance(m, MAL_VEL, 0, 30);
                lo = hi = fabs(d) > 3.0 ? 1.0 : 0.0;
            }
            if (!(lo > 1e-3 || hi > 1e-3))
                printf("  mallets: %s %s inaudible (%.2g / %.2g)\n", MALLETS_PARAMS[MAL_MODEL].labels[m],
                       MALLETS_PARAMS[k].name, lo, hi);
            CHECK(lo > 1e-3 || hi > 1e-3);
        }
    /* the control hook: TREM moved under a held note ramps (no step bigger than the signal's own) */
    {
        uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f;
        float b[GROOVE_CTL], last = 0.0f, jump = 0.0f, own = 0.0f;
        engine_note_t n;
        mdefaults(&c, MAL_VIBES);
        n.note = 60, n.vel = 100, n.accent = 0, n.kit = 0, n.lane = 0, n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
        n.get = mget, n.getf = 0, n.ctx = &c;
        engine_note_rate(&n, 0);
        n.pitch = 0.0f;
        n.rel = 0.0f;
        MALLETS_OPS.note_on(st, &n);
        for (f = 0; f < 200u; f++) {
            if (f == 100u)
                c.p[MAL_TREM] = 100;
            mallets_control(st, &n);
            for (i = 0; i < GROOVE_CTL; i++)
                b[i] = 0.0f;
            MALLETS_OPS.render(st, b, GROOVE_CTL);
            for (i = 0; i < GROOVE_CTL; i++) {
                float d = fabsf(b[i] - last);
                if (f >= 99u && f <= 101u)
                    jump = d > jump ? d : jump;
                else if (f > 50u)
                    own = d > own ? d : own;
                last = b[i];
            }
        }
        CHECK(jump < 1.5f * own);
    }
}

static void t_live_spread(void)
{
    uint32_t rate;
    for (rate = 0; rate < ENGINE_RATES; rate++) {
        uint32_t a[ENGINE_VOICE_BYTES / 4u] = {0}, b[ENGINE_VOICE_BYTES / 4u], i;
        float x[GROOVE_CTL] = {0}, y[GROOVE_CTL] = {0}, d = 0;
        engine_note_t n = {0};
        mctx_t c;
        mdefaults(&c, MAL_VIBES);
        n.note = 48, n.vel = 110, n.get = mget, n.ctx = &c;
        engine_note_rate(&n, rate);
        MALLETS_OPS.note_on(a, &n);
        MALLETS_OPS.render(a, x, GROOVE_CTL);
        for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
            b[i] = a[i];
        for (i = 0; i < GROOVE_CTL; i++)
            x[i] = 0;
        mallets_control(a, &n);
        c.p[PID_ENGINE + MAL_SPREAD] = 15;
        mallets_control(b, &n);
        MALLETS_OPS.render(a, x, GROOVE_CTL);
        MALLETS_OPS.render(b, y, GROOVE_CTL);
        for (i = 0; i < GROOVE_CTL; i++)
            d += fabsf(x[i] - y[i]);
        CHECK(d > 0.01f);
    }
}

void test_mallets(void)
{
    t_live_spread();
    t_defaults();
    t_extremes();
    t_tune();
    t_models();
    t_controls();
    t_audible();
}
