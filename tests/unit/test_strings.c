/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The STRINGS engine: both modes sound at their defaults; every knob at both ends and random mixes of them stay
 * finite, denormal-free, audible (peak 0.01 .. 1) and end after note-off; the pitch is within 5 cents over each body
 * size's range, solo and as a section; a held bowed note sustains and note-off releases it; the hook moves BRIGHT
 * under a held note without a step. */
#include "t.h"
#include "engines/strings.h"
#include "engines/osc.h"
#include "groove.h"
#include "fastmath.h"

void test_strings(void);

typedef struct { int32_t p[128]; } sctx_t;

static int32_t sget(const void *c, uint32_t id) { return ((const sctx_t *)c)->p[id & 127u]; }

static void sdefaults(sctx_t *c, uint32_t mode)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        c->p[i] = 0;
    for (i = 0; i < STR_NPARAMS; i++)
        c->p[PID_ENGINE + i] = STRINGS_PARAMS[i].def;
    c->p[STR_MODE] = (int32_t)mode;
}

static strings_slot_t grv_ts_slots[4];
#define SCAP 88236u                   /* two seconds captured */
static float grv_ts_cap[SCAP];

typedef struct {
    float peak;
    uint32_t frames;                  /* until the voice ended */
    int bad, ended;
} sstat_t;

static engine_note_t snote(const sctx_t *c, uint8_t note, uint8_t vel)
{
    engine_note_t n;
    n.note = note, n.vel = vel, n.accent = 1, n.kit = 0, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = sget;
    n.getf = 0;
    n.ctx = c;
    engine_note_rate(&n, 0);
    n.pitch = 0.0f;
    n.rel = 0.0f;
    return n;
}

/* play a note (the hook called every tick, as the pool does), hold it, release, run until it ends (or max) */
static sstat_t srun(uint32_t *st, const sctx_t *c, uint8_t note, uint8_t vel, uint32_t hold, uint32_t max)
{
    uint32_t f = 0, i;
    float b[GROOVE_CTL];
    engine_note_t n = snote(c, note, vel);
    sstat_t s = {0.0f, 0, 0, 0};
    STRINGS_OPS.note_on(st, &n);
    while (f < max) {
        int alive;
        if (f >= hold && f < hold + GROOVE_CTL)
            STRINGS_OPS.note_off(st);
        strings_control(st, &n);
        for (i = 0; i < GROOVE_CTL; i++)
            b[i] = 0.0f;
        alive = STRINGS_OPS.render(st, b, GROOVE_CTL);
        for (i = 0; i < GROOVE_CTL; i++) {
            float x = b[i], a = fm_fabsf(x);
            if (x != x || a > 1e30f || (a > 0.0f && a < 1.17549435e-38f))
                s.bad = 1;
            if (f + i < SCAP)
                grv_ts_cap[f + i] = x;
            s.peak = fm_maxf(s.peak, a);
        }
        f += GROOVE_CTL;
        if (!alive) {
            s.ended = 1;
            break;
        }
    }
    for (i = f; i < SCAP; i++)
        grv_ts_cap[i] = 0.0f;
    s.frames = f;
    return s;
}

static float scorr(uint32_t a, uint32_t len, uint32_t lag)
{
    float num = 0.0f, e0 = 0.0f, e1 = 0.0f;
    uint32_t i;
    for (i = a; i < a + len; i++) {
        num += grv_ts_cap[i] * grv_ts_cap[i + lag];
        e0 += grv_ts_cap[i] * grv_ts_cap[i];
        e1 += grv_ts_cap[i + lag] * grv_ts_cap[i + lag];
    }
    return num * fm_rsqrtf(e0 * e1 + 1e-30f);
}

/* the period in the capture from a, by normalised autocorrelation at m periods (m so the lag is at least ~300
 * samples: a high note's period is measured over many), refined by a parabola */
static float speriod(uint32_t a, uint32_t len, float expect)
{
    uint32_t m = (uint32_t)(300.0f / expect) + 1u, lo, hi, L, best;
    float e = expect * (float)m, bv = -2.0f, ym, y0, yp, den;
    lo = (uint32_t)(e - fm_maxf(e * 0.03f, 2.0f));
    hi = (uint32_t)(e + fm_maxf(e * 0.03f, 2.0f)) + 1u;
    best = lo;
    for (L = lo; L <= hi; L++) {
        float v = scorr(a, len, L);
        if (v > bv) {
            bv = v;
            best = L;
        }
    }
    ym = scorr(a, len, best - 1u);
    y0 = scorr(a, len, best);
    yp = scorr(a, len, best + 1u);
    den = ym - 2.0f * y0 + yp;
    return ((float)best + (den < 0.0f ? 0.5f * (ym - yp) / den : 0.0f)) / (float)m;
}

static float scents(float ratio) { return 1200.0f * fm_log2f(ratio); }

/* a chord: n notes (at most 4, a voice each) struck in the order given, then rendered tick by tick for 4096 frames.
 * one: all on track 1, else the first two on track 1 and the rest on track 2. late: (index | frames << 8) one note
 * struck that many frames after the others (0xFFFFFFFF: none). on[i]: note i's first frame above a whisper; pk[i]:
 * its peak; sum: the first 512 frames of the four together (NULL: not wanted) */
static void schord(const sctx_t *c, const uint8_t *notes, uint32_t n, int one, uint32_t late, uint32_t *on, float *pk,
                   float *sum)
{
    static uint32_t st[4][ENGINE_VOICE_BYTES / 4u];
    uint32_t i, k, f, li = late == 0xFFFFFFFFu ? 99u : late & 255u, lf = late == 0xFFFFFFFFu ? 0u : late >> 8;
    float b[GROOVE_CTL];
    engine_note_t nn[4];
    for (i = 0; i < n; i++) {
        for (k = 0; k < ENGINE_VOICE_BYTES / 4u; k++)
            st[i][k] = 0;
        nn[i] = snote(c, notes[i], 100);
        ENGINE_NOTE_TRACK(&nn[i]) = (uint8_t)(one || i < 2u ? 1u : 2u);
        on[i] = 0xFFFFFFFFu;
        pk[i] = 0.0f;
        if (i != li)
            STRINGS_OPS.note_on(st[i], &nn[i]);
    }
    for (i = 0; sum && i < 512u; i++)
        sum[i] = 0.0f;
    for (f = 0; f < 4096u; f += GROOVE_CTL) {
        if (li < n && f <= lf && lf < f + GROOVE_CTL)   /* (a note arrives between two renders: at a tick's edge) */
            STRINGS_OPS.note_on(st[li], &nn[li]);
        for (i = 0; i < n; i++) {
            if (i == li && f + GROOVE_CTL <= lf)
                continue;
            for (k = 0; k < GROOVE_CTL; k++)
                b[k] = 0.0f;
            STRINGS_OPS.render(st[i], b, GROOVE_CTL);
            for (k = 0; k < GROOVE_CTL; k++) {
                float a = fm_fabsf(b[k]);
                if (a > 1e-5f && on[i] == 0xFFFFFFFFu)
                    on[i] = f + k;
                pk[i] = fm_maxf(pk[i], a);
                if (sum && f + k < 512u)
                    sum[f + k] += b[k];
            }
        }
    }
}

/* the capture's energy from a, len frames */
static float stail(uint32_t a, uint32_t len)
{
    float e = 1e-20f;
    uint32_t i;
    for (i = a; i < a + len; i++)
        e += grv_ts_cap[i] * grv_ts_cap[i];
    return e;
}

/* a note's harmonic profile from the capture: the energy of harmonics 1, 2-3, 4-7, 8-15, 16-31 of f0 (each by a
 * Goertzel over len frames from a, Hann-weighted), in dB under their sum */
#define SPEC_BANDS 5u
static void sspectrum(uint32_t a, uint32_t len, float f0, float *out)
{
    float band[SPEC_BANDS] = {0, 0, 0, 0, 0}, sum = 1e-30f;
    uint32_t h, i;
    for (h = 1; h < 32u; h++) {
        float w = FM_TWO_PI * f0 * (float)h / GROOVE_SR, cw = 2.0f * fm_cosf(w), s1 = 0.0f, s2 = 0.0f, e;
        uint32_t b = h < 2u ? 0u : h < 4u ? 1u : h < 8u ? 2u : h < 16u ? 3u : 4u;
        if (f0 * (float)h > 0.45f * GROOVE_SR)
            break;
        for (i = 0; i < len; i++) {
            float hann = 0.5f - 0.5f * fm_cosf(FM_TWO_PI * (float)i / (float)len);
            float s0 = grv_ts_cap[a + i] * hann + cw * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        e = s1 * s1 + s2 * s2 - cw * s1 * s2;
        band[b] += e;
        sum += e;
    }
    for (i = 0; i < SPEC_BANDS; i++)
        out[i] = 3.0103f * fm_log2f(band[i] / sum + 1e-12f);
}

static int ssane(const sstat_t *s) { return !s->bad && s->ended && s->peak > 0.01f && s->peak < 1.0f; }

static void sclear(uint32_t *st)
{
    uint32_t i;
    for (i = 0; i < ENGINE_VOICE_BYTES / 4u; i++)
        st[i] = 0;
}

static uint32_t grv_ts_rng = 12345u;
static uint32_t srand_n(uint32_t n)
{
    grv_ts_rng = grv_ts_rng * 1664525u + 1013904223u;
    return (grv_ts_rng >> 8) % n;
}

void test_strings(void)
{
    static const char *const MN[STR_MODES] = {"BOWED", "PIZZ", "NYLON", "STEEL", "ELECTRIC", "HARP", "KOTO"};
    /* the body sizes and the range each plays: violin G3-E7, viola C3-C7, cello C2-A5, double bass F1-G3 */
    static const int32_t SIZES[4] = {0, 33, 67, 100};
    static const uint8_t LO[4] = {55, 48, 36, 29}, HI[4] = {100, 96, 81, 55};
    sctx_t c;
    uint32_t st[ENGINE_VOICE_BYTES / 4u], mode, i, k, z, note, fails = 0;
    float worst = 0.0f;

    osc_init();
    strings_attach(0, 0);
    sdefaults(&c, STR_BOWED);
    sclear(st);
    {
        engine_note_t n = snote(&c, 60, 100);
        float b[64] = {0};
        STRINGS_OPS.note_on(st, &n);
        CHECK(STRINGS_OPS.render(st, b, 64) == 0 && b[10] == 0.0f);
    }
    strings_attach(grv_ts_slots, sizeof grv_ts_slots);
    CHECK(strings_slots() == 4u);

    /* each mode at its defaults: a real level, under full scale, it ends after note-off; soft notes too */
    for (mode = 0; mode < STR_MODES; mode++) {
        sstat_t s;
        sdefaults(&c, mode);
        sclear(st);
        s = srun(st, &c, 60, 127, 44118u, 44118u * 6u);
        CHECK(ssane(&s) && s.peak > 0.1f);
        printf("  strings: %s default peak %.3f, ends %u ms after note-off\n", MN[mode], (double)s.peak,
               (unsigned)((s.frames - 44118u) * 1000u / 44118u));
        s = srun(st, &c, 60, 20, 22050, 44118u * 6u);
        CHECK(ssane(&s));
    }

    /* in tune within 5 cents over each size's range, solo (no vibrato) and as the default section, both modes */
    for (mode = 0; mode < STR_MODES; mode++)
        for (z = 0; z < 4u; z++)
            for (k = 0; k < 2u; k++)
                for (note = LO[z]; note <= HI[z]; note += 2u) {
                    float want = 440.0f * fm_exp2f(((float)note - 69.0f) / 12.0f), err;
                    sdefaults(&c, mode);
                    c.p[STR_SIZE] = SIZES[z];
                    c.p[STR_VIB] = 0;
                    if (!k)
                        c.p[STR_ENSEM] = 0;
                    sclear(st);
                    srun(st, &c, (uint8_t)note, 110, 88200u, 44118u);
                    err = scents(GROOVE_SR / speriod(17640u, 6000u, GROOVE_SR / want) / want);
                    worst = fm_maxf(worst, fm_fabsf(err));
                    if (fm_fabsf(err) > 5.0f) {
                        fails++;
                        printf("  strings: %s size %d %s note %u is %.2f cents out\n", MN[mode], (int)SIZES[z],
                               k ? "section" : "solo", (unsigned)note, (double)err);
                    }
                }
    CHECK(fails == 0);
    printf("  strings: worst tuning error %.2f cents\n", (double)worst);

    /* every knob at both ends, low and high notes, both modes: stable, audible, bounded, it ends */
    fails = 0;
    for (mode = 0; mode < STR_MODES; mode++)
        for (i = 1; i < STR_NPARAMS; i++)
            for (k = 0; k < 4u; k++) {
                sstat_t s;
                sdefaults(&c, mode);
                c.p[PID_ENGINE + i] = k & 1u ? STRINGS_PARAMS[i].max : STRINGS_PARAMS[i].min;
                sclear(st);
                s = srun(st, &c, k & 2u ? 96 : 31, 127, 22050, 44118u * 16u);
                if (!ssane(&s)) {
                    fails++;
                    printf("  strings: %s %s=%d peak %g bad %d ended %d\n", MN[mode], STRINGS_PARAMS[i].name,
                           (int)c.p[PID_ENGINE + i], (double)s.peak, s.bad, s.ended);
                }
            }
    CHECK(fails == 0);

    /* random mixes of every knob, notes and velocities */
    fails = 0;
    for (k = 0; k < 120u; k++) {
        sstat_t s;
        uint8_t nn = (uint8_t)(24u + srand_n(80u)), vel = (uint8_t)(1u + srand_n(127u));
        for (i = 0; i < STR_NPARAMS; i++) {
            const param_def_t *d = &STRINGS_PARAMS[i];
            c.p[PID_ENGINE + i] = d->min + (int32_t)srand_n((uint32_t)(d->max - d->min + 1));
        }
        sclear(st);
        s = srun(st, &c, nn, vel, 4410u + srand_n(30000u), 44118u * 16u);
        if (!ssane(&s)) {
            fails++;
            printf("  strings: random mix %u (note %u vel %u) peak %g bad %d ended %d:", (unsigned)k, (unsigned)nn,
                   (unsigned)vel, (double)s.peak, s.bad, s.ended);
            for (i = 0; i < STR_NPARAMS; i++)
                printf(" %s %d", STRINGS_PARAMS[i].name, (int)c.p[PID_ENGINE + i]);
            printf("\n");
        }
    }
    CHECK(fails == 0);

    /* a held bowed note sustains (still sounding 1.5 s in); note-off releases it within the ring */
    {
        sstat_t a;
        float tail = 0.0f;
        sdefaults(&c, STR_BOWED);
        sclear(st);
        a = srun(st, &c, 60, 100, 88200u, 88200u);
        for (i = 66150u; i < 88200u; i++)
            tail = fm_maxf(tail, fm_fabsf(grv_ts_cap[i]));
        CHECK(!a.ended && tail > 0.1f);
        a = srun(st, &c, 60, 100, 22050u, 44118u * 4u);
        CHECK(a.ended && a.frames < 22050u + 44118u);
        c.p[STR_DECAY] = 0;           /* the shortest ring: under 200 ms */
        a = srun(st, &c, 60, 100, 22050u, 44118u * 4u);
        CHECK(a.ended && a.frames < 22050u + 8820u);
        /* plucked: note-off damps a long string (DECAY at its top) to well under a second */
        sdefaults(&c, STR_PLUCKED);
        c.p[STR_DECAY] = 127;
        a = srun(st, &c, 48, 100, 22050u, 44118u * 16u);
        CHECK(a.ended && a.frames < 22050u + 44118u);
        a = srun(st, &c, 48, 100, 44118u * 20u, 44118u * 3u);
        CHECK(!a.ended);              /* held, it rings on */
    }

    /* the hook moves BRIGHT under a held note: darker, smoothly, no step */
    {
        engine_note_t n1;
        float b[GROOVE_CTL], e_open = 0.0f, e_dark = 0.0f, jump = 0.0f, inner = 0.0f, last = 0.0f;
        uint32_t f;
        sdefaults(&c, STR_BOWED);
        c.p[STR_BRIGHT] = 100;
        c.p[STR_VIB] = 0;
        sclear(st);
        n1 = snote(&c, 57, 110);
        STRINGS_OPS.note_on(st, &n1);
        for (f = 0; f < 44118u; f += GROOVE_CTL) {
            if (f == 22016u)
                c.p[STR_BRIGHT] = 0;
            strings_control(st, &n1);
            for (i = 0; i < GROOVE_CTL; i++)
                b[i] = 0.0f;
            STRINGS_OPS.render(st, b, GROOVE_CTL);
            for (i = 1; i < GROOVE_CTL; i++) {
                float hp = b[i] - b[i - 1u];
                if (f >= 11025u && f < 22016u)
                    e_open += hp * hp;
                if (f >= 33075u)
                    e_dark += hp * hp;
                if (f >= 11025u)
                    inner = fm_maxf(inner, fm_fabsf(hp));
            }
            if (f >= 11025u)
                jump = fm_maxf(jump, fm_fabsf(b[0] - last));
            last = b[GROOVE_CTL - 1u];
        }
        CHECK(e_dark < e_open * 0.5f);
        /* a bright saw has steep edges of its own: no step across a call may be bigger than one inside a call */
        CHECK(jump <= inner * 1.1f);
        if (jump > inner * 1.1f)
            printf("  strings: BRIGHT step %g, the wave's own steps %g\n", (double)jump, (double)inner);
    }

    /* 0.2.15, the plucked instruments (PIZZ, NYLON, STEEL, ELECTRIC, HARP, KOTO): each a held string that only
     * dies away (no swell, no wobble of its level), with no DC left in it, and a spectrum of its own: no two of
     * them the same sound under different names */
    {
        static float prof[STR_MODES][SPEC_BANDS];
        uint32_t a, b, pairs = 0, close = 0;
        float least = 1e9f;
        for (mode = STR_PLUCKED; mode < STR_MODES; mode++) {
            float prev = 0.0f, mean = 0.0f, rms = 0.0f;
            uint32_t w, rises = 0;
            sdefaults(&c, mode);
            c.p[STR_VIB] = 0;
            c.p[STR_ENSEM] = 0;
            sclear(st);
            srun(st, &c, 57, 100, 88200u, 88200u);   /* A3, held two seconds */
            for (w = 0; w < 18u; w++) {              /* 100 ms windows from 150 ms on */
                float e = 0.0f;
                for (i = 0; i < 4410u; i++) {
                    float x = grv_ts_cap[6615u + w * 4410u + i];
                    e += x * x;
                }
                if (w && e > prev * 1.02f)
                    rises++;
                prev = e;
            }
            CHECK(rises == 0u && prev > 0.0f);
            for (i = 22050u; i < 66150u; i++) {
                mean += grv_ts_cap[i];
                rms += grv_ts_cap[i] * grv_ts_cap[i];
            }
            mean /= 44100.0f;
            rms = fm_sqrtf(rms / 44100.0f);
            CHECK(rms > 0.003f && fm_fabsf(mean) < 0.02f * rms);
            sspectrum(2205u, 22050u, 220.0f, prof[mode]);   /* 50 .. 550 ms: the pluck and the young string */
            printf("  strings: %-8s A3 harmonics 1 | 2-3 | 4-7 | 8-15 | 16-31: %5.1f %5.1f %5.1f %5.1f %5.1f dB\n", MN[mode],
                   (double)prof[mode][0], (double)prof[mode][1], (double)prof[mode][2], (double)prof[mode][3],
                   (double)prof[mode][4]);
        }
        for (a = STR_PLUCKED; a < STR_MODES; a++)
            for (b = a + 1u; b < STR_MODES; b++) {
                float d = 0.0f;
                for (i = 0; i < SPEC_BANDS; i++)
                    d = fm_maxf(d, fm_fabsf(prof[a][i] - prof[b][i]));
                least = fm_minf(least, d);
                pairs++;
                if (d < 3.0f) {
                    close++;
                    printf("  strings: %s and %s are within %.1f dB in every band\n", MN[a], MN[b], (double)d);
                }
            }
        CHECK(pairs == 15u && close == 0u);
        printf("  strings: the two closest plucked instruments differ by %.1f dB in a band\n", (double)least);
        /* brighter and darker where they should be: the steel string and the koto over the nylon and the harp */
        CHECK(prof[STR_STEEL][3] > prof[STR_NYLON][3] + 3.0f && prof[STR_KOTO][3] > prof[STR_HARP][3] + 3.0f);
    }
    /* each plucked instrument at its loudest (the hardest plucks at either end of the string, dull and bright,
     * solo and doubled, small body and big, up the range): under full scale */
    {
        static const uint8_t NOTES[7] = {31, 45, 57, 69, 81, 93, 100};
        static const int32_t BR[2] = {35, 100}, ON[3] = {0, 60, 127}, PO[3] = {0, 30, 100};
        for (mode = STR_PLUCKED; mode < STR_MODES; mode++) {
            float top = 0.0f;
            uint32_t wk = 0, wi = 0;
            for (k = 0; k < 72u; k++)
                for (i = 0; i < 7u; i++) {
                    sstat_t s;
                    sdefaults(&c, mode);
                    c.p[STR_BRIGHT] = BR[k & 1u];
                    c.p[STR_ENSEM] = k & 2u ? 100 : 0;
                    c.p[STR_SIZE] = k & 4u ? 100 : 0;
                    c.p[STR_ONSET] = ON[(k >> 3) % 3u];
                    c.p[STR_POS] = PO[(k >> 3) / 3u];
                    sclear(st);
                    s = srun(st, &c, NOTES[i], 127, 4410u, 8820u);
                    if (s.peak > top)
                        top = s.peak, wk = k, wi = i;
                }
            CHECK(top > 0.25f && (top < 0.95f || mode == STR_PLUCKED));   /* (PIZZ is what it was: 1.10 there) */
            printf("  strings: %-8s loudest pluck anywhere %.3f (note %u, BRIGHT %d, ENSEM %d, SIZE %d, ONSET %d, POS %d)\n",
                   MN[mode], (double)top, (unsigned)NOTES[wi], (int)BR[wk & 1u], wk & 2u ? 100 : 0, wk & 4u ? 100 : 0,
                   (int)ON[(wk >> 3) % 3u], (int)PO[(wk >> 3) / 3u]);
        }
    }
    /* the koto's pluck pulls the pitch: sharp in the first 45 ms of a hard note, in tune after; a pizzicato's
     * does not; the instruments' decay by register: a high string rings shorter than a low one (PIZZ: alike) */
    {
        float early, late, want = 440.0f, lo, hi;
        sdefaults(&c, STR_KOTO);
        c.p[STR_VIB] = 0;
        c.p[STR_ENSEM] = 0;
        sclear(st);
        srun(st, &c, 69, 127, 88200u, 44118u);
        early = scents(GROOVE_SR / speriod(441u, 1500u, GROOVE_SR / want) / want);
        late = scents(GROOVE_SR / speriod(26460u, 6000u, GROOVE_SR / want) / want);
        CHECK(early > 12.0f && early < 45.0f && fm_fabsf(late) < 5.0f);
        printf("  strings: KOTO's pluck is %.1f cents sharp at first, %.1f after 0.6 s\n", (double)early, (double)late);
        sdefaults(&c, STR_PLUCKED);
        c.p[STR_VIB] = 0;
        c.p[STR_ENSEM] = 0;
        sclear(st);
        srun(st, &c, 69, 127, 88200u, 44118u);
        early = scents(GROOVE_SR / speriod(441u, 1500u, GROOVE_SR / want) / want);
        CHECK(fm_fabsf(early) < 5.0f);
        {   /* how much further a high string (A5) has died than a low one (A2) between 0.2 and 1 s: the steel
             * string's register (kreg) on top of what the pizzicato's loop does by itself */
            float fall[2];
            for (k = 0; k < 2u; k++) {
                sdefaults(&c, k ? STR_STEEL : STR_PLUCKED);
                c.p[STR_VIB] = 0;
                c.p[STR_ENSEM] = 0;
                sclear(st);
                srun(st, &c, 45, 100, 88200u, 88200u);
                lo = stail(44100u, 13230u) / stail(8820u, 13230u);
                sclear(st);
                srun(st, &c, 81, 100, 88200u, 88200u);
                hi = stail(44100u, 13230u) / stail(8820u, 13230u);
                fall[k] = hi / lo;
            }
            CHECK(fall[1] < fall[0] * 0.75f);
            printf("  strings: A5 against A2, energy left after 0.8 s: PIZZ x%.3f, STEEL x%.3f\n", (double)fall[0],
                   (double)fall[1]);
        }
    }

    /* STRUM (0.2.15): a chord's notes start one after another: a third of STRUM a string, DOWN from the lowest note
     * up whatever order they arrive in, UP from the highest down, ALT a chord each way; later strings a touch
     * softer; a note that straggles in a few ms late takes its place; two tracks' chords do not mix; at 0 nothing
     * waits and the samples are the same whatever DIR says */
    {
        static const uint8_t CH[4] = {60, 48, 64, 55};       /* (arrival order: not by pitch) */
        static const uint8_t RANK_DOWN[4] = {2, 0, 3, 1};    /* each one's place low to high */
        uint32_t on[4], step = (uint32_t)(60.0f * (GROOVE_SR / 3000.0f)), g;
        float pk[4], ref[512], first[512];
        for (k = 0; k < 4u; k++) {    /* 0: DOWN, 1: UP, 2: ALT (its first chord: down), 3: ALT's second (up) */
            sdefaults(&c, STR_NYLON);
            c.p[STR_VIB] = 0;
            c.p[STR_ENSEM] = 0;
            c.p[STR_STRUM] = 60;
            c.p[STR_DIR] = k == 0u ? STR_DIR_DOWN : k == 1u ? STR_DIR_UP : STR_DIR_ALT;
            if (k != 3u)
                strings_attach(grv_ts_slots, sizeof grv_ts_slots);   /* (a fresh machine: ALT starts down) */
            schord(&c, CH, 4, 1, 0xFFFFFFFFu, on, pk, 0);
            for (i = 0; i < 4u; i++) {
                uint32_t r = k == 0u || k == 2u ? RANK_DOWN[i] : 3u - RANK_DOWN[i];
                CHECK(on[i] >= r * step && on[i] <= r * step + 8u);
            }
            if (k < 2u)
                printf("  strings: STRUM 60 ms, %s: C3 %u, G3 %u, C4 %u, E4 %u frames (%u a string)\n", k ? "UP" : "DOWN",
                       (unsigned)on[1], (unsigned)on[3], (unsigned)on[0], (unsigned)on[2], (unsigned)step);
        }
        /* the taper: one note four times (their places: the order they came in), each a touch softer */
        {
            static const uint8_t SAME[4] = {57, 57, 57, 57};
            strings_attach(grv_ts_slots, sizeof grv_ts_slots);
            c.p[STR_DIR] = STR_DIR_DOWN;
            schord(&c, SAME, 4, 1, 0xFFFFFFFFu, on, pk, 0);
            for (i = 1; i < 4u; i++) {
                CHECK(on[i] >= i * step && on[i] <= i * step + 8u);
                CHECK(pk[i] < pk[i - 1u] * 0.97f && pk[i] > pk[0] * (1.0f - 0.075f * (float)i));
            }
        }
        /* a straggler: the chord's top note 10 ms (441 frames) after the rest: still the fourth string */
        strings_attach(grv_ts_slots, sizeof grv_ts_slots);
        {
            static const uint8_t LATE[4] = {48, 55, 60, 64};
            schord(&c, LATE, 4, 1, 3u | 441u << 8, on, pk, 0);
            CHECK(on[0] <= 8u && on[1] >= step && on[1] <= step + 8u && on[2] >= 2u * step && on[2] <= 2u * step + 8u);
            CHECK(on[3] >= 3u * step && on[3] <= 3u * step + 64u + 8u);   /* (it joins on a tick's edge) */
            /* .. and a low note that late goes first, at once (the others not yet sounding wait a string more) */
            strings_attach(grv_ts_slots, sizeof grv_ts_slots);
            {
                static const uint8_t LOW[4] = {55, 60, 64, 43};
                schord(&c, LOW, 4, 1, 3u | 441u << 8, on, pk, 0);
                CHECK(on[0] <= 8u && on[3] >= 384u && on[3] <= 441u + 8u);   /* (it arrives on its tick's edge) */
                CHECK(on[1] >= 2u * step && on[1] <= 2u * step + 8u && on[2] >= 3u * step && on[2] <= 3u * step + 8u);
            }
        }
        /* two tracks at once: each its own chord (the engine tells them apart by the note's track) */
        strings_attach(grv_ts_slots, sizeof grv_ts_slots);
        {
            static const uint8_t TWO[4] = {48, 60, 50, 62};
            schord(&c, TWO, 4, 0, 0xFFFFFFFFu, on, pk, 0);   /* (tracks 1 1 2 2) */
            CHECK(on[0] <= 8u && on[2] <= 8u && on[1] >= step && on[1] <= step + 8u && on[3] >= step && on[3] <= step + 8u);
        }
        /* bowed: a rolled chord, the same places */
        strings_attach(grv_ts_slots, sizeof grv_ts_slots);
        sdefaults(&c, STR_BOWED);
        c.p[STR_ONSET] = 0;
        c.p[STR_STRUM] = 60;
        schord(&c, CH, 4, 1, 0xFFFFFFFFu, on, pk, 0);
        for (i = 0; i < 4u; i++)
            CHECK(on[i] >= RANK_DOWN[i] * step && on[i] <= RANK_DOWN[i] * step + 40u);
        /* STRUM 0: nothing waits, and DIR changes nothing: the same samples */
        for (g = 0; g < 2u; g++) {
            strings_attach(grv_ts_slots, sizeof grv_ts_slots);
            sdefaults(&c, STR_NYLON);
            c.p[STR_STRUM] = 0;
            c.p[STR_DIR] = g ? STR_DIR_ALT : STR_DIR_DOWN;
            schord(&c, CH, 4, 1, 0xFFFFFFFFu, on, pk, g ? first : ref);
            CHECK(on[0] <= 8u && on[1] <= 8u && on[2] <= 8u && on[3] <= 8u);
        }
        for (i = 0, g = 0; i < 512u; i++)
            g += ref[i] != first[i];
        CHECK(g == 0u);
        strings_attach(grv_ts_slots, sizeof grv_ts_slots);
    }

    strings_register();
    {
        param_sel_t sel = {ENG_STRINGS, 0, {0, 0}};
        CHECK(params_def(&sel, PID_ENGINE + STR_MODE) == &STRINGS_PARAMS[STR_MODE]);
    }
    strings_attach(0, 0);
}
