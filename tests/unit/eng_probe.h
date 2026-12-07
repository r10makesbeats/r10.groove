/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* A probe the slice-3 engines' tests share (test_flute.c, test_choir.c, test_wavetable.c, test_texture.c): a note
 * played through an engine's ops and control hook alone (as the pool calls them: the hook once a tick), the output
 * captured, and the measurements (a Hann-windowed DFT at a frequency, the frequency near one by the phase advance,
 * the knob-moved difference). Host only, double maths. Each test file includes it once (static: its own copy). */
#pragma once
#include <math.h>
#include "voice/chain.h"
#include "t.h"

#pragma GCC diagnostic ignored "-Wdouble-promotion"
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#pragma GCC diagnostic ignored "-Wunused-function"   /* (each test uses what it needs) */
#include "engines/engine.h"
#include "seq/params.h"
#include "groove.h"
#include "fastmath.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct { int32_t p[128]; } ectx_t;
static int32_t eget(const void *c, uint32_t id) { return ((const ectx_t *)c)->p[id & 127u]; }

static void edefaults(ectx_t *c, const param_def_t *tab, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    for (i = 0; i < n; i++)
        c->p[PID_ENGINE + i] = tab[i].def;
}

#define ECAP 132353u                  /* three seconds at 44.1 kHz */
static float e_cap[ECAP];

typedef struct {
    float peak;
    double e_on, e_off;               /* mean square while held (from 0.1 s), from 0.2 s after the note-off */
    uint32_t frames;
    int bad, ended;
} estat_t;

static engine_note_t enote(const ectx_t *c, uint8_t note, uint8_t vel, uint32_t rsh)
{
    engine_note_t n;
    n.note = note, n.vel = vel, n.accent = 0, n.kit = 0, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = eget, n.getf = 0, n.ctx = c;
    engine_note_rate(&n, rsh);
    n.pitch = 0.0f;
    n.rel = c->p[PID_AENV + CH_REL] ? params_phys(&CH_AENV[CH_REL], c->p[PID_AENV + CH_REL]) : 0.0f;   /* (a test's REL: raw, 0 none) */
    return n;
}

/* render the voice st (already started) for frames [f, f + len) into the capture, control hook each tick */
static int estep(uint32_t eng, uint32_t *st, const engine_note_t *n, uint32_t *f, uint32_t len, estat_t *s,
                 uint32_t hold)
{
    const engine_ops_t *ops = engine_ops(eng);
    engine_control_fn ctl = engine_control(eng);
    uint32_t k = ENGINE_CTL(n->rsh), i, end = *f + len, off = (uint32_t)(0.2f * n->sr), on = (uint32_t)(0.1f * n->sr);
    float b[GROOVE_CTL];
    int alive = 1;
    while (*f < end) {
        if (ctl)
            ctl(st, n);
        for (i = 0; i < k; i++)
            b[i] = 0.0f;
        alive = ops->render(st, b, k);
        for (i = 0; i < k; i++) {
            float x = b[i], a = fabsf(x);
            uint32_t at = *f + i;
            if (x != x || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s->bad = 1;
            if (at < ECAP)
                e_cap[at] = x;
            s->peak = a > s->peak ? a : s->peak;
            if (at >= hold + off)
                s->e_off += (double)x * x;
            else if (at >= on && at < hold)
                s->e_on += (double)x * x;
        }
        *f += k;
        if (!alive) {
            s->ended = 1;
            break;
        }
    }
    return alive;
}

/* a note at rsh held for hold frames, then released, run until it ends or max frames (the voice zeroed first) */
static estat_t erun(uint32_t eng, const ectx_t *c, uint8_t note, uint8_t vel, uint32_t hold, uint32_t max,
                    uint32_t rsh)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0, i, on, k = ENGINE_CTL(rsh);
    engine_note_t n = enote(c, note, vel, rsh);
    estat_t s = {0.0f, 0.0, 0.0, 0, 0, 0};
    const engine_ops_t *ops = engine_ops(eng);
    ops->note_on(st, &n);
    hold = hold / k * k;
    if (estep(eng, st, &n, &f, hold < max ? hold : max, &s, hold) && f < max) {
        ops->note_off(st);
        estep(eng, st, &n, &f, max - f, &s, hold);
    }
    for (i = f; i < ECAP; i++)
        e_cap[i] = 0.0f;
    on = (uint32_t)(0.1f * n.sr);
    s.e_on /= hold > on ? (double)(hold - on) : 1.0;
    s.frames = f;
    return s;
}

/* the complex amplitude of f Hz over [a, a + w) with a Hann window (the capture at sr), phase referred to frame 0 */
static void edft(uint32_t a, uint32_t w, double f, double sr, double *re, double *im)
{
    double r = 0.0, q = 0.0, sw = 0.0, om = 2.0 * M_PI * f / sr;
    uint32_t i;
    for (i = 0; i < w; i++) {
        double h = 0.5 - 0.5 * cos(2.0 * M_PI * (i + 0.5) / w), x = e_cap[a + i] * h;
        r += x * cos(om * (a + i));
        q -= x * sin(om * (a + i));
        sw += h;
    }
    *re = 2.0 * r / sw;
    *im = 2.0 * q / sw;
}

static double emag(uint32_t a, uint32_t w, double f, double sr)
{
    double re, im;
    edft(a, w, f, sr, &re, &im);
    return sqrt(re * re + im * im);
}

static double efreq(uint32_t a, uint32_t w, double f, double sr)
{
    double r1, i1, r2, i2, d;
    edft(a, w, f, sr, &r1, &i1);
    edft(a + w, w, f, sr, &r2, &i2);
    d = atan2(i2, r2) - atan2(i1, r1);
    while (d > M_PI)
        d -= 2.0 * M_PI;
    while (d < -M_PI)
        d += 2.0 * M_PI;
    return f + d * sr / (2.0 * M_PI * w);
}

static double ehz(double note) { return 440.0 * pow(2.0, (note - 69.0) / 12.0); }
static double edb(double x) { return 20.0 * log10(x + 1e-30); }

static double ems(uint32_t a, uint32_t w)
{
    double e = 0.0;
    uint32_t i;
    for (i = a; i < a + w; i++)
        e += (double)e_cap[i] * e_cap[i];
    return e / (double)w;
}

/* every knob's two ends against the defaults (a 0.5 s capture, released at 0.35 s): the change's energy over the
 * signals'. skip: a knob not to probe (-1 none); fix(c, k): sets the context a knob needs to be heard */
#define EDIFF 22058u
static float e_ref[EDIFF];

static double ediff(void)
{
    double d = 0.0, e = 1e-20;
    uint32_t i;
    for (i = 0; i < EDIFF; i++) {
        double x = e_ref[i] - e_cap[i];
        d += x * x;
        e += (double)e_ref[i] * e_ref[i] + (double)e_cap[i] * e_cap[i];
    }
    return d / e;
}

static void eaudible(const char *name, uint32_t eng, const param_def_t *tab, uint32_t np, uint8_t note,
                     uint32_t skipmask, void (*fix)(ectx_t *, uint32_t))
{
    uint32_t k, i;
    ectx_t c;
    for (k = 0; k < np; k++) {
        double lo, hi;
        if (skipmask >> k & 1u)
            continue;
        edefaults(&c, tab, np);
        if (fix)
            fix(&c, k);
        erun(eng, &c, note, 90, 15441u, EDIFF, 0);
        for (i = 0; i < EDIFF; i++)
            e_ref[i] = e_cap[i];
        c.p[PID_ENGINE + k] = tab[k].min;
        erun(eng, &c, note, 90, 15441u, EDIFF, 0);
        lo = ediff();
        c.p[PID_ENGINE + k] = tab[k].max;
        erun(eng, &c, note, 90, 15441u, EDIFF, 0);
        hi = ediff();
        if (!(lo > 1e-3 || hi > 1e-3))
            printf("  %s: %s inaudible (%.2g / %.2g)\n", name, tab[k].name, lo, hi);
        CHECK(lo > 1e-3 || hi > 1e-3);
    }
}

/* every knob at both ends (others at their defaults), low and high notes, soft and hard, then random mixes at every
 * rate: finite, denormal-free, under 0.95, audible (but a quietmask knob at its minimum), and (ends: 1) ended
 * within max after the note-off */
static void eextremes(const char *name, uint32_t eng, const param_def_t *tab, uint32_t np, int ends,
                      uint32_t quietmask)
{
    static const uint8_t NOTES[3] = {36, 64, 96}, VELS[2] = {1, 127};
    uint32_t k, e, ni, vi, bad = 0, rng = 777u;
    float pk = 0.0f;
    ectx_t c;
    for (k = 0; k < np; k++)
        for (e = 0; e < 2u; e++)
            for (ni = 0; ni < 3u; ni++)
                for (vi = 0; vi < 2u; vi++) {
                    estat_t s;
                    edefaults(&c, tab, np);
                    c.p[PID_ENGINE + k] = e ? tab[k].max : tab[k].min;
                    s = erun(eng, &c, NOTES[ni], VELS[vi], 13235u, ends ? 4u * 44118u : 26470u, 0);
                    if (s.bad || (ends && !s.ended) || s.peak >= 0.95f
                        || (s.peak <= 1e-3f && !(e == 0u && (quietmask >> k & 1u)))) {
                        bad++;
                        printf("  %s: %s=%d note %u vel %u: peak %.3f bad %d ended %d\n", name, tab[k].name,
                               e ? tab[k].max : tab[k].min, NOTES[ni], VELS[vi], s.peak, s.bad, s.ended);
                    }
                    pk = s.peak > pk ? s.peak : pk;
                }
    CHECK(bad == 0u);
    for (k = 0; k < 200u; k++) {
        estat_t s;
        uint32_t i, rsh = k % 3u;
        for (i = 0; i < np; i++) {
            rng = rng * 1664525u + 1013904223u;
            c.p[PID_ENGINE + i] = tab[i].min + (int32_t)((rng >> 8) % (uint32_t)(tab[i].max - tab[i].min + 1));
        }
        rng = rng * 1664525u + 1013904223u;
        s = erun(eng, &c, (uint8_t)(24u + (rng >> 9) % 84u), (uint8_t)(1u + (rng >> 20) % 127u), 8000u >> rsh,
                 (ends ? 4u * 44118u : 26470u) >> rsh, rsh);
        if (s.bad || (ends && !s.ended) || s.peak >= 0.95f) {
            bad++;
            printf("  %s: random mix %u: peak %.3f bad %d ended %d\n", name, k, s.peak, s.bad, s.ended);
        }
        pk = s.peak > pk ? s.peak : pk;
    }
    CHECK(bad == 0u);
    printf("  %s: every knob's ends and 200 random mixes: loudest %.3f\n", name, pk);
}

/* the share of the capture's power over [a, a + 8192) at sr that is not within 6 bins of a harmonic of f0 or DC
 * (dB): a Blackman-Harris window (sidelobes under -92 dB) and a radix-2 FFT */
#define EFFT 8192u
static double einharm_db(uint32_t a, double f0, double sr)
{
    static double re[EFFT], im[EFFT];
    double tot = 0.0, out = 0.0, bin = sr / EFFT;
    uint32_t i, j, k, len;
    for (i = 0; i < EFFT; i++) {
        double t = 2.0 * M_PI * i / (EFFT - 1u);
        re[i] = e_cap[a + i] * (0.35875 - 0.48829 * cos(t) + 0.14128 * cos(2.0 * t) - 0.01168 * cos(3.0 * t));
        im[i] = 0.0;
    }
    for (i = 1, j = 0; i < EFFT; i++) {   /* bit reversal */
        uint32_t b = EFFT >> 1;
        for (; j & b; b >>= 1)
            j ^= b;
        j |= b;
        if (i < j) {
            double t = re[i];
            re[i] = re[j], re[j] = t;
        }
    }
    for (len = 2; len <= EFFT; len <<= 1) {
        double ang = -2.0 * M_PI / len;
        for (i = 0; i < EFFT; i += len)
            for (k = 0; k < len / 2u; k++) {
                double wr = cos(ang * k), wi = sin(ang * k);
                double xr = re[i + k + len / 2u] * wr - im[i + k + len / 2u] * wi;
                double xi = re[i + k + len / 2u] * wi + im[i + k + len / 2u] * wr;
                re[i + k + len / 2u] = re[i + k] - xr, im[i + k + len / 2u] = im[i + k] - xi;
                re[i + k] += xr, im[i + k] += xi;
            }
    }
    for (k = 0; k <= EFFT / 2u; k++) {
        double p = re[k] * re[k] + im[k] * im[k], f = k * bin, m = floor(f / f0 + 0.5);
        tot += p;
        if (fabs(f - m * f0) > 6.0 * bin && f > 6.0 * bin)
            out += p;
    }
    return 10.0 * log10(fmax(out, 1e-30) / (tot + 1e-30));
}
