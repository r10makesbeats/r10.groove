/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The CHOIR engine: silent without its slots; every knob at both ends, low and high notes, soft and hard, random
 * mixes at every rate stay finite, under full scale and end after note-off; in tune; each vowel's first two formant
 * peaks sit where the vowel puts them (the loudest harmonic near F1 and F2, a low male section and a high female
 * one); GENDER moves the formants up; MM keeps the highs down; SIZE thickens (the beating of a section); SOFT slows
 * the onset; every knob changes the sound. */
#include "eng_probe.h"
#include "engines/choir.h"
#include "engines/osc.h"

void test_choir(void);

static choir_slot_t grv_tc_slots[4];

/* the loudest harmonic of f0 within [lo, hi] Hz (its frequency), from a held note's 0.3 .. 0.4 s */
static double peak_harm(double f0, double lo, double hi)
{
    double best = 0.0, bf = 0.0, f;
    for (f = f0 * ceil(lo / f0); f <= hi; f += f0) {
        double a = emag(13235u, 4410u, f, GROOVE_SR);
        if (a > best) {
            best = a;
            bf = f;
        }
    }
    return bf;
}

static void plain(ectx_t *c, int32_t vowel, int32_t gender)
{
    edefaults(c, CHOIR_PARAMS, CHOIR_NPARAMS);
    c->p[CHR_SIZE] = 1;
    c->p[CHR_SPREAD] = 0;
    c->p[CHR_VIB] = 0;
    c->p[CHR_BREATH] = 0;
    c->p[CHR_SOFT] = 0;
    c->p[CHR_VOWEL] = vowel;
    c->p[CHR_GENDER] = gender;
}

static void t_formants(void)
{
    static const char *const VN[5] = {"OO", "OH", "AH", "EH", "EE"};
    uint32_t v, g, bad = 0;
    ectx_t c;
    for (g = 0; g < 2u; g++)
        for (v = 0; v < 5u; v++) {
            double f0 = ehz(g ? 57 : 45), fc[CHOIR_FORMANTS], bw[CHOIR_FORMANTS], lv[CHOIR_FORMANTS], p1, p2;
            plain(&c, (int32_t)(v * 20u), g ? 100 : 0);
            {
                float a[4], b[4], l[4];
                uint32_t k;
                choir_formants((float)v * 0.2f, g ? 1.0f : 0.0f, (float)f0, a, b, l);
                for (k = 0; k < 4u; k++)
                    fc[k] = a[k], bw[k] = b[k], lv[k] = l[k];
            }
            erun(ENG_CHOIR, &c, g ? 57 : 45, 100, 100000u, 22058u, 0);
            p1 = peak_harm(f0, 0.6 * fc[0], 0.5 * (fc[0] + fc[1]));
            p2 = peak_harm(f0, 0.5 * (fc[0] + fc[1]), 0.5 * (fc[1] + fc[2]));
            printf("  choir: %s %-2s F1 %4.0f Hz (loudest harmonic %4.0f), F2 %4.0f (%4.0f)\n", g ? "female" : "male  ",
                   VN[v], fc[0], p1, fc[1], p2);
            if (fabs(p1 - fc[0]) > 1.01 * f0 || fabs(p2 - fc[1]) > 1.01 * f0 + 0.08 * fc[1])
                bad++;
            (void)bw, (void)lv;
        }
    CHECK(bad == 0u);
    {   /* GENDER: the same vowel's formants higher; MM: little above 1 kHz against AH */
        float a[4], b[4], l[4], m[4];
        double e_ah = 0.0, e_mm = 0.0, f;
        choir_formants(0.8f, 0.0f, 110.0f, a, b, l);
        choir_formants(0.8f, 1.0f, 110.0f, m, b, l);
        CHECK(m[1] > a[1] * 1.1f && m[2] > a[2]);
        for (f = 0; f < 2.0; f += 1.0) {   /* the harmonics above 1.1 kHz over those under 500 Hz */
            double hi = 0.0, lo = 0.0, h;
            plain(&c, f > 0.5 ? 100 : 40, 30);
            erun(ENG_CHOIR, &c, 45, 100, 100000u, 22058u, 0);
            for (h = ehz(45); h < 4000.0; h += ehz(45)) {
                double m = emag(13235u, 4410u, h, GROOVE_SR);
                if (h > 1100.0)
                    hi += m * m;
                else if (h < 500.0)
                    lo += m * m;
            }
            if (f > 0.5)
                e_mm = 10.0 * log10(hi / lo);
            else
                e_ah = 10.0 * log10(hi / lo);
        }
        printf("  choir: above 1.1 kHz over under 500 Hz: AH %.1f dB, MM %.1f dB\n", e_ah, e_mm);
        CHECK(e_ah - e_mm > 12.0);
    }
}

static void t_section(void)
{
    ectx_t c;
    double sw[2], t[2];
    uint32_t k, i;
    for (k = 0; k < 2u; k++) {     /* SIZE 1 vs 4: the 20 ms envelope's swing over 0.4 .. 1.4 s (the beating) */
        double mn = 1e9, mx = 0.0;
        plain(&c, 40, 40);
        c.p[CHR_SIZE] = k ? 4 : 1;
        c.p[CHR_SPREAD] = 100;
        erun(ENG_CHOIR, &c, 57, 100, 100000u, 66176u, 0);
        for (i = 17647u; i + 882u < 61764u; i += 882u) {
            double e = ems(i, 882u);
            mn = fmin(mn, e);
            mx = fmax(mx, e);
        }
        sw[k] = 10.0 * log10(mx / mn);
    }
    printf("  choir: the level's swing, one singer %.1f dB, four %.1f dB\n", sw[0], sw[1]);
    CHECK(sw[1] > sw[0] + 1.0);
    for (k = 0; k < 2u; k++) {     /* SOFT: the time to reach half the held level */
        double ref;
        plain(&c, 40, 40);
        c.p[CHR_SOFT] = k ? 100 : 0;
        erun(ENG_CHOIR, &c, 57, 100, 100000u, 44118u, 0);
        ref = ems(30000u, 4410u);
        for (i = 0; i + 441u < 30000u && ems(i, 441u) < 0.25 * ref; i += 441u)
            ;
        t[k] = i / GROOVE_SR * 1000.0;
    }
    printf("  choir: the onset to half level, SOFT 0 %.0f ms, 100 %.0f ms\n", t[0], t[1]);
    CHECK(t[1] > 2.0 * t[0] + 40.0);
}

static void t_tune(void)
{
    uint32_t note;
    double worst = 0.0;
    ectx_t c;
    for (note = 40; note <= 84; note += 4u) {
        double f, ct;
        plain(&c, 40, note > 60 ? 80 : 20);
        erun(ENG_CHOIR, &c, (uint8_t)note, 100, 100000u, 22058u, 0);
        f = efreq(8820u, 4410u, ehz(note), GROOVE_SR);
        ct = 1200.0 * log2(f / ehz(note));
        CHECK(fabs(ct) < 3.0);
        worst = fabs(ct) > worst ? fabs(ct) : worst;
    }
    printf("  choir: in tune E2..C6: worst %.2f cents\n", worst);
}

void test_choir(void)
{
    ectx_t c;
    osc_init();
    choir_attach(0, 0);
    edefaults(&c, CHOIR_PARAMS, CHOIR_NPARAMS);
    {
        estat_t s = erun(ENG_CHOIR, &c, 60, 100, 1000u, 2000u, 0);
        CHECK(s.ended && s.peak == 0.0f);
    }
    choir_attach(grv_tc_slots, sizeof grv_tc_slots);
    CHECK(choir_slots() == 4u);
    eextremes("choir", ENG_CHOIR, CHOIR_PARAMS, CHOIR_NPARAMS, 1, 0);
    t_tune();
    t_formants();
    t_section();
    eaudible("choir", ENG_CHOIR, CHOIR_PARAMS, CHOIR_NPARAMS, 57, 0, 0);
}
