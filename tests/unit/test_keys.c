/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KEYS engine: every model sounds at its defaults; every knob at both ends, low and high notes, soft and hard,
 * and random mixes, stay finite, denormal-free, audible and under full scale, and end after note-off; the pitch is
 * within 5 cents from A0 to C7 in every model; note-off damps; every knob changes the sound; velocity moves the
 * timbre, not the level; the control hook moves TONE under a held note without a step; the models are different
 * instruments by the numbers (odd / even harmonics, inharmonicity, sustain, the first decay, the growl). */
#include "t.h"
#include "voice/chain.h"
#include "engines/keys.h"
#include "groove.h"
#include "fastmath.h"

void test_keys(void);

typedef struct { int32_t p[128]; } kctx_t;

static int32_t kget(const void *c, uint32_t id) { return ((const kctx_t *)c)->p[id & 127u]; }

static void kdefaults(kctx_t *c, uint32_t model)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    for (i = 0; i < KEYS_NPARAMS; i++)
        c->p[PID_ENGINE + i] = KEYS_PARAMS[i].def;
    c->p[KEYS_MODEL] = (int32_t)model;
}

#define KCAP 132353u                  /* three seconds captured */
static float grv_tk_cap[KCAP];

typedef struct {
    float peak, e_on, e_off;          /* peak; energy in the 100 ms before note-off and from 100 ms after it */
    uint32_t frames;                  /* until the voice ended */
    int bad, ended;
} kstat_t;

static engine_note_t knote(const kctx_t *c, uint8_t note, uint8_t vel)
{
    engine_note_t n;
    n.note = note, n.vel = vel, n.accent = 0, n.kit = 0, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = kget;
    n.getf = 0;
    n.ctx = c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f;
    n.rel = c->p[PID_AENV + CH_REL] ? params_phys(&CH_AENV[CH_REL], c->p[PID_AENV + CH_REL]) : 0.0f;   /* (a test's REL: raw, 0 none) */
    return n;
}

static void kclear(uint32_t *st)
{
    uint32_t i;
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        st[i] = 0;
}

/* play a note (the pool zeroes a voice before note_on), the control hook once a tick, hold, release, run until the
 * voice ends (or max frames) */
static kstat_t krun(const kctx_t *c, uint8_t note, uint8_t vel, uint32_t hold, uint32_t max)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u], f = 0, i;
    float b[GROOVE_CTL];
    engine_note_t n = knote(c, note, vel);
    kstat_t s = {0.0f, 0.0f, 0.0f, 0, 0, 0};
    kclear(st);
    KEYS_OPS.note_on(st, &n);
    while (f < max) {
        int alive;
        if (f >= hold && f < hold + GROOVE_CTL)
            KEYS_OPS.note_off(st);
        keys_control(st, &n);
        for (i = 0; i < GROOVE_CTL; i++)
            b[i] = 0.0f;
        alive = KEYS_OPS.render(st, b, GROOVE_CTL);
        for (i = 0; i < GROOVE_CTL; i++) {
            float x = b[i], a = fm_fabsf(x);
            uint32_t t = f + i;
            if (x != x || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            if (t < KCAP)
                grv_tk_cap[t] = x;
            s.peak = fm_maxf(s.peak, a);
            if (t + 4411u >= hold && t < hold)
                s.e_on += x * x;
            if (t >= hold + 4411u)
                s.e_off += x * x;
        }
        f += GROOVE_CTL;
        if (!alive) {
            s.ended = 1;
            break;
        }
    }
    for (i = f; i < KCAP; i++)
        grv_tk_cap[i] = 0.0f;
    s.frames = f;
    return s;
}

static int ksane(const kstat_t *s) { return !s->bad && s->ended && s->peak > 0.01f && s->peak < 1.0f; }

/* the period by normalised autocorrelation near the expected lag, refined by a parabola (as test_bass.c) */
static float kperiod(uint32_t a, uint32_t len, float expect)
{
    uint32_t lo = (uint32_t)(expect * 0.94f), hi = (uint32_t)(expect * 1.06f) + 1u, L, best = lo, i;
    float r[3], bv = -2.0f, den;
    if (lo < 2u)
        lo = 2u;
    for (L = lo; L <= hi; L++) {
        float num = 0.0f, e0 = 0.0f, e1 = 0.0f, v;
        for (i = a; i < a + len; i++) {
            num += grv_tk_cap[i] * grv_tk_cap[i + L];
            e0 += grv_tk_cap[i] * grv_tk_cap[i];
            e1 += grv_tk_cap[i + L] * grv_tk_cap[i + L];
        }
        v = num * fm_rsqrtf(e0 * e1 + 1e-30f);
        if (v > bv) {
            bv = v;
            best = L;
        }
    }
    for (L = 0; L < 3u; L++) {
        float num = 0.0f, e0 = 0.0f, e1 = 0.0f;
        uint32_t lag = best - 1u + L;
        for (i = a; i < a + len; i++) {
            num += grv_tk_cap[i] * grv_tk_cap[i + lag];
            e0 += grv_tk_cap[i] * grv_tk_cap[i];
            e1 += grv_tk_cap[i + lag] * grv_tk_cap[i + lag];
        }
        r[L] = num * fm_rsqrtf(e0 * e1 + 1e-30f);
    }
    den = r[0] - 2.0f * r[1] + r[2];
    return (float)best + (den < 0.0f ? 0.5f * (r[0] - r[2]) / den : 0.0f);
}

/* a 0.5 s capture of a note held throughout, kept for comparing two settings */
#define KCMP 22058u
static float grv_tk_a[KCMP];

static void kcapture(const kctx_t *c, uint8_t note, uint8_t vel, uint32_t hold, float *to)
{
    uint32_t i;
    krun(c, note, vel, hold, KCMP);
    for (i = 0; i < KCMP; i++)
        to[i] = grv_tk_cap[i];
}

/* how different the capture is from a: energy of the difference over the energy of both */
static float kdiff(const float *a)
{
    float d = 0.0f, e = 1e-20f;
    uint32_t i;
    for (i = 0; i < KCMP; i++) {
        float x = a[i] - grv_tk_cap[i];
        d += x * x;
        e += a[i] * a[i] + grv_tk_cap[i] * grv_tk_cap[i];
    }
    return d / e;
}

/* brightness: the second difference's energy over the signal's (the overtones weigh in), over the first 200 ms */
static float kbright(void)
{
    float d = 0.0f, e = 1e-20f;
    uint32_t i;
    for (i = 2; i < 8823u; i++) {
        float x = grv_tk_cap[i] - 2.0f * grv_tk_cap[i - 1u] + grv_tk_cap[i - 2u];
        d += x * x;
        e += grv_tk_cap[i] * grv_tk_cap[i];
    }
    return d / e;
}

/* a Hann window and the amplitude (squared) of a sine at f Hz in the capture from frame a (Goertzel: one
 * frequency, simple float maths) */
#define KWIN 4096u
static float grv_tk_win[KWIN];

static void kwin_init(uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        grv_tk_win[i] = 0.5f - 0.5f * fm_cosf(FM_TWO_PI * (float)i / (float)n);
}

static float kamp2(uint32_t a, uint32_t n, float f)
{
    float cw = 2.0f * fm_cosf(FM_TWO_PI * f / GROOVE_SR), s1 = 0.0f, s2 = 0.0f, sw = 0.0f, x2;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float s0 = grv_tk_win[i] * grv_tk_cap[a + i] + cw * s1 - s2;
        s2 = s1;
        s1 = s0;
        sw += grv_tk_win[i];
    }
    x2 = s1 * s1 + s2 * s2 - cw * s1 * s2;
    return 4.0f * x2 / (sw * sw);
}

/* odd harmonics 3..11 over even 2..12 (energy), from frame a */
static float koddeven(uint32_t a, float f0)
{
    float o = 0.0f, e = 1e-30f;
    uint32_t k;
    kwin_init(KWIN);
    for (k = 2; k <= 12u; k++) {
        float x = kamp2(a, KWIN, f0 * (float)k);
        if (k & 1u)
            o += x;
        else
            e += x;
    }
    return o / e;
}

/* the share of a 2048-frame window's energy (from frame a) that is not at a harmonic of f0 */
static float kinharm(uint32_t a, float f0)
{
    float h = 0.0f, t = 1e-30f, ww = 1e-30f;
    uint32_t k, i;
    kwin_init(2048u);
    for (k = 1; k <= 40u && f0 * (float)k < 20000.0f; k++)
        h += 0.5f * kamp2(a, 2048u, f0 * (float)k);
    for (i = 0; i < 2048u; i++) {
        float x = grv_tk_win[i] * grv_tk_cap[a + i];
        t += x * x;
        ww += grv_tk_win[i] * grv_tk_win[i];
    }
    return fm_maxf(0.0f, 1.0f - h / (t / ww));
}

/* the capture's energy from frame a, n frames */
static float kenergy(uint32_t a, uint32_t n)
{
    float e = 1e-30f;
    uint32_t i;
    for (i = a; i < a + n; i++)
        e += grv_tk_cap[i] * grv_tk_cap[i];
    return e;
}

static const char *const grv_tk_mname[KEYS_MODELS] = {"TINE", "REED", "CLAV", "TOY"};

void test_keys(void)
{
    kctx_t c;
    uint32_t model, i, k, note, fails = 0, rng = 12345u;
    float worst = 0.0f, maxpeak = 0.0f;

    /* each model at its defaults: a real level, under full scale, it ends after note-off */
    for (model = 0; model < KEYS_MODELS; model++) {
        kstat_t s;
        kdefaults(&c, model);
        s = krun(&c, 60, 100, 44118u, 44118u * 30u);
        CHECK(ksane(&s));
        CHECK(s.peak > 0.1f);
        if (!ksane(&s) || s.peak <= 0.1f)
            printf("  keys: %s peak %g bad %d ended %d\n", grv_tk_mname[model], (double)s.peak, s.bad, s.ended);
    }

    /* in tune: A0 (21) .. C7 (96), every model, within 5 cents (0.5 s in: past the strike's inharmonic partials,
     * which would pull an autocorrelation off the fundamental) */
    for (model = 0; model < KEYS_MODELS; model++)
        for (note = 21; note <= 96; note++) {
            float want = 440.0f * fm_exp2f(((float)note - 69.0f) / 12.0f), per, err, exp_l = GROOVE_SR / want;
            kdefaults(&c, model);
            krun(&c, (uint8_t)note, 110, KCAP, KCAP);
            per = kperiod(model == KEYS_CLAV ? 2205u : 22059u, 6000u, exp_l);   /* the clav dies sooner */
            err = 1200.0f * fm_log2f(GROOVE_SR / per / want);
            worst = fm_maxf(worst, fm_fabsf(err));
            if (fm_fabsf(err) > 5.0f) {
                fails++;
                printf("  keys: %s note %u is %.2f cents out\n", grv_tk_mname[model], (unsigned)note, (double)err);
            }
        }
    CHECK(fails == 0);
    printf("  keys: worst tuning error %.2f cents (A0..C7)\n", (double)worst);

    /* every knob at both ends, low and high notes, soft and hard: stable, audible, bounded, it ends */
    fails = 0;
    for (model = 0; model < KEYS_MODELS; model++)
        for (i = 1; i < KEYS_NPARAMS; i++)
            for (k = 0; k < 8u; k++) {
                kstat_t s;
                uint8_t nt = k & 2u ? 96 : 21, vel = k & 4u ? 127 : 1;
                kdefaults(&c, model);
                c.p[PID_ENGINE + i] = k & 1u ? KEYS_PARAMS[i].max : KEYS_PARAMS[i].min;
                s = krun(&c, nt, vel, 22050u, 44118u * 60u);
                maxpeak = fm_maxf(maxpeak, s.peak);
                if (!ksane(&s)) {
                    fails++;
                    printf("  keys: %s %s=%d note %u vel %u peak %g bad %d ended %d\n", grv_tk_mname[model],
                           KEYS_PARAMS[i].name, (int)c.p[PID_ENGINE + i], (unsigned)nt, (unsigned)vel,
                           (double)s.peak, s.bad, s.ended);
                }
            }
    CHECK(fails == 0);

    /* random mixes of every knob (and accents) */
    fails = 0;
    for (k = 0; k < 300u; k++) {
        kstat_t s;
        kdefaults(&c, 0);
        for (i = 0; i < KEYS_NPARAMS; i++) {
            int32_t span = KEYS_PARAMS[i].max - KEYS_PARAMS[i].min + 1;
            rng = rng * 1664525u + 1013904223u;
            c.p[PID_ENGINE + i] = KEYS_PARAMS[i].min + (int32_t)((rng >> 8) % (uint32_t)span);
        }
        rng = rng * 1664525u + 1013904223u;
        s = krun(&c, (uint8_t)(21u + (rng >> 8) % 88u), (uint8_t)(1u + (rng >> 20) % 127u), 11025u, 44118u * 60u);
        maxpeak = fm_maxf(maxpeak, s.peak);
        if (!ksane(&s)) {
            fails++;
            printf("  keys: random mix %u (model %d) peak %g bad %d ended %d\n", (unsigned)k, (int)c.p[0],
                   (double)s.peak, s.bad, s.ended);
        }
    }
    CHECK(fails == 0);
    printf("  keys: loudest voice anywhere %.3f\n", (double)maxpeak);

    /* note-off damps: 100 ms after the key comes up the note is 20 dB down (per sample energy), and it ends
     * within a second; held, the same note rings on */
    for (model = 0; model < KEYS_MODELS; model++) {
        kstat_t s, h;
        kdefaults(&c, model);
        s = krun(&c, 57, 100, 13230u, 44118u * 30u);
        h = krun(&c, 57, 100, 44118u * 30u, 13230u + 4411u + 4410u);
        CHECK(s.ended && s.frames < 13230u + 44118u);
        CHECK(s.e_off / (float)(s.frames > 17641u ? s.frames - 17641u : 1u) < 0.01f * s.e_on / 4411.0f);
        CHECK(h.peak > 0.05f && !h.ended);
        if (!(s.ended && s.frames < 13230u + 44118u))
            printf("  keys: %s ends %u frames after note-off\n", grv_tk_mname[model], (unsigned)(s.frames - 13230u));
    }

    /* every knob changes the sound (KEYTRK away from C4) */
    fails = 0;
    for (model = 0; model < KEYS_MODELS; model++)
        for (i = 0; i < KEYS_NPARAMS; i++) {
            uint8_t nt = i == KEYS_KEYTRK ? 84 : 60;
            uint32_t hold = KCMP;
            uint8_t vel = i == KEYS_VEL ? 40 : 100;   /* VEL: how far a soft hit is from a hard one */
            float d;
            kdefaults(&c, model);
            if (i == KEYS_TRATE)
                c.p[KEYS_TREM] = 60;  /* the rate is heard through the depth */
            if (i == KEYS_MODEL)
                c.p[KEYS_MODEL] = (int32_t)((model + 1u) % KEYS_MODELS);
            else
                c.p[PID_ENGINE + i] = KEYS_PARAMS[i].min;
            kcapture(&c, nt, vel, hold, grv_tk_a);
            c.p[PID_ENGINE + i] = i == KEYS_MODEL ? (int32_t)model : KEYS_PARAMS[i].max;
            krun(&c, nt, vel, hold, KCMP);
            d = kdiff(grv_tk_a);
            if (d < 0.01f) {
                fails++;
                printf("  keys: %s %s barely changes the sound (%g)\n", grv_tk_mname[model], KEYS_PARAMS[i].name,
                       (double)d);
            }
        }
    CHECK(fails == 0);

    /* velocity drives the timbre, not the level (the chain's): a hard hit is brighter, the peak about the same */
    for (model = 0; model < KEYS_MODELS; model++) {
        kstat_t a, b;
        float ba, bb;
        kdefaults(&c, model);
        a = krun(&c, 60, 20, KCAP, KCAP);
        ba = kbright();
        b = krun(&c, 60, 127, KCAP, KCAP);
        bb = kbright();
        CHECK(bb > ba * 1.3f);
        CHECK(b.peak < a.peak * 2.5f && b.peak > a.peak * 0.6f);
        if (!(bb > ba * 1.3f) || !(b.peak < a.peak * 2.5f && b.peak > a.peak * 0.6f))
            printf("  keys: %s vel 20 -> 127: brightness %g -> %g, peak %g -> %g\n", grv_tk_mname[model],
                   (double)ba, (double)bb, (double)a.peak, (double)b.peak);
    }

    /* the control hook moves TONE (and BARK) under a held note, smoothly: no step; brighter after the move than the
     * same note left alone (a struck note darkens as it rings: compared with itself, not with before the move) */
    for (model = 0; model < KEYS_MODELS; model++) {
        float e1[2], jump = 0.0f;
        uint32_t moved;
        for (moved = 0; moved < 2u; moved++) {
            uint32_t st[ENGINE_VOICE_BYTES / 4u], f;
            float b[GROOVE_CTL], last = 0.0f, d1 = 0.0f, s1 = 1e-20f;
            engine_note_t n;
            kdefaults(&c, model);
            c.p[KEYS_TONE] = 0;
            c.p[KEYS_BARK] = 0;
            c.p[KEYS_TREM] = 0;
            kclear(st);
            n = knote(&c, 48, 127);
            KEYS_OPS.note_on(st, &n);
            for (f = 0; f < 22016u; f += GROOVE_CTL) {
                if (f == 8704u && moved)
                    c.p[KEYS_TONE] = 100, c.p[KEYS_BARK] = 100;
                keys_control(st, &n);
                for (i = 0; i < GROOVE_CTL; i++)
                    b[i] = 0.0f;
                KEYS_OPS.render(st, b, GROOVE_CTL);
                for (i = 0; i < GROOVE_CTL; i++) {
                    float d = (i ? b[i] - b[i - 1u] : b[0] - last);
                    if (f >= 9216u && f < 16232u)
                        d1 += d * d, s1 += b[i] * b[i];
                }
                if (f > 6700u && moved)
                    jump = fm_maxf(jump, fm_fabsf(b[0] - last));
                last = b[GROOVE_CTL - 1u];
            }
            e1[moved] = d1 / s1;
        }
        CHECK(e1[1] > e1[0] * 1.1f);  /* brighter */
        CHECK(jump < 0.05f);          /* and no step */
        if (!(e1[1] > e1[0] * 1.1f) || !(jump < 0.05f))
            printf("  keys: %s TONE+BARK live: %g -> %g, jump %g\n", grv_tk_mname[model], (double)e1[0],
                   (double)e1[1], (double)jump);
    }

    /* the models are different instruments (C4, a firm hit, the defaults): REED odd-rich, TINE even-rich (the
     * pickup's 2nd harmonic); TOY's partials not harmonics; TINE sustains, TOY barely; REED's first decay quicker
     * than TINE's; REED growls (its upper odd harmonics come up with velocity) */
    {
        float f0 = 440.0f * fm_exp2f(-9.0f / 12.0f), oe[KEYS_MODELS], ih[KEYS_MODELS], sus[KEYS_MODELS];
        float early[KEYS_MODELS], soft, hard;
        for (model = 0; model < KEYS_MODELS; model++) {
            kdefaults(&c, model);
            krun(&c, 60, 100, KCAP, KCAP);
            oe[model] = koddeven(4410u, f0);              /* 100 ms in */
            ih[model] = kinharm(441u, f0);                /* 10 ms in: the strike */
            sus[model] = kenergy(44118u, 4411u) / kenergy(0, 4411u);       /* 1 s in, over the first 100 ms */
            early[model] = kenergy(13235u, 4411u) / kenergy(0, 4411u);     /* 300 ms in */
            printf("  keys: %s odd/even %.1f dB, inharmonic %.1f %%, at 300 ms %.1f dB, at 1 s %.1f dB\n",
                   grv_tk_mname[model], (double)(10.0f * fm_log2f(oe[model]) * 0.30103f), (double)(100.0f * ih[model]),
                   (double)(10.0f * fm_log2f(early[model]) * 0.30103f),
                   (double)(10.0f * fm_log2f(sus[model]) * 0.30103f));
        }
        CHECK(oe[KEYS_REED] > 20.0f * oe[KEYS_TINE]);    /* 13 dB apart */
        CHECK(oe[KEYS_TINE] < 1.0f && oe[KEYS_REED] > 3.0f);
        CHECK(ih[KEYS_TOY] > 0.1f);
        CHECK(ih[KEYS_TOY] > 4.0f * ih[KEYS_TINE] && ih[KEYS_TOY] > 4.0f * ih[KEYS_REED]
              && ih[KEYS_TOY] > 4.0f * ih[KEYS_CLAV]);
        CHECK(sus[KEYS_TINE] > 10.0f * sus[KEYS_TOY] && sus[KEYS_TINE] > 2.0f * sus[KEYS_REED]);
        CHECK(early[KEYS_REED] < 0.7f * early[KEYS_TINE]);
        /* the growl: harmonics 7 and 9 over the fundamental, a hard hit against a soft one */
        kdefaults(&c, KEYS_REED);
        krun(&c, 60, 40, KCAP, KCAP);
        kwin_init(KWIN);
        soft = (kamp2(4410u, KWIN, 7.0f * f0) + kamp2(4410u, KWIN, 9.0f * f0)) / kamp2(4410u, KWIN, f0);
        krun(&c, 60, 127, KCAP, KCAP);
        hard = (kamp2(4410u, KWIN, 7.0f * f0) + kamp2(4410u, KWIN, 9.0f * f0)) / kamp2(4410u, KWIN, f0);
        CHECK(hard > 4.0f * soft);
        printf("  keys: REED growl: harmonics 7 + 9 %.1f dB soft, %.1f dB hard\n",
               (double)(10.0f * fm_log2f(soft) * 0.30103f), (double)(10.0f * fm_log2f(hard) * 0.30103f));
    }

    /* the registry */
    keys_register();
    {
        param_sel_t sel = {ENG_KEYS, 0, {0, 0}};
        CHECK(params_def(&sel, PID_ENGINE + KEYS_MODEL) == &KEYS_PARAMS[KEYS_MODEL]);
    }
}
