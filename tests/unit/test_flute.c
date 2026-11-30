/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The FLUTE engine: every knob at both ends, low and high notes, soft and hard, random mixes at every rate stay
 * finite, under full scale and end after note-off; every model in tune over its range, overblown too (at the
 * octave); the models told apart by their harmonics and their air; OVERBL moves the tone to the octave register;
 * BREATH raises the air between the harmonics; CHIFF the attack's noise; a LEGATO slur moves the pitch with no new
 * attack; every knob changes the sound. */
#include "eng_probe.h"
#include "engines/flute.h"
#include "engines/osc.h"

void test_flute(void);

static void t_tune(void)
{
    static const uint8_t LO[FL_MODELS] = {60, 55, 57, 72, 74}, HI[FL_MODELS] = {93, 86, 88, 96, 98};
    uint32_t m, o, note;
    double worst = 0.0;
    ectx_t c;
    for (m = 0; m < FL_MODELS; m++)
        for (o = 0; o < 2u; o++)
            for (note = LO[m]; note <= HI[m]; note += 5u) {
                double f0 = ehz(note) * (o ? 2.0 : 1.0), f, ct;
                edefaults(&c, FLUTE_PARAMS, FL_NPARAMS);
                c.p[FL_MODEL] = (int32_t)m;
                c.p[FL_VIB] = 0;
                c.p[FL_OVER] = o ? 100 : 0;
                erun(ENG_FLUTE, &c, (uint8_t)note, 100, 100000u, 22058u, 0);
                f = efreq(8820u, 4410u, f0, GROOVE_SR);
                ct = 1200.0 * log2(f / f0);
                if (fabs(ct) >= 3.0)
                    printf("  flute: %s note %u%s: %.2f cents\n", FLUTE_PARAMS[FL_MODEL].labels[m], note,
                           o ? " overblown" : "", ct);
                CHECK(fabs(ct) < 3.0);
                worst = fabs(ct) > worst ? fabs(ct) : worst;
            }
    printf("  flute: every model in tune over its range, overblown at the octave: worst %.2f cents\n", worst);
}

/* harmonic k over the fundamental (dB) of a held A4 (or overblown: the octave's) and the air between harmonics */
static double hdb(uint32_t model, uint32_t k, int32_t over, int32_t breath, double *air)
{
    ectx_t c;
    double f0 = ehz(69), a1;
    edefaults(&c, FLUTE_PARAMS, FL_NPARAMS);
    c.p[FL_MODEL] = (int32_t)model;
    c.p[FL_VIB] = 0;
    c.p[FL_OVER] = over;
    c.p[FL_BREATH] = breath;
    erun(ENG_FLUTE, &c, 69, 100, 100000u, 22058u, 0);
    a1 = emag(8820u, 4410u, f0, GROOVE_SR);
    if (air)   /* between harmonics 2 and 3 (where the jet's noise has no tone over it) */
        *air = edb(emag(8820u, 4410u, 2.5 * f0, GROOVE_SR) + emag(8820u, 4410u, 1.5 * f0, GROOVE_SR)) - edb(a1);
    return edb(emag(8820u, 4410u, f0 * k, GROOVE_SR)) - edb(a1);
}

static void t_models(void)
{
    double h2[FL_MODELS], h3[FL_MODELS], h4[FL_MODELS], air[FL_MODELS];
    uint32_t m, j;
    for (m = 0; m < FL_MODELS; m++) {
        h2[m] = hdb(m, 2, 0, 60, &air[m]);
        h3[m] = hdb(m, 3, 0, 60, 0);
        h4[m] = hdb(m, 4, 0, 60, 0);
        printf("  flute: %-7s h2 %.1f h3 %.1f h4 %.1f dB, air %.1f dB\n", FLUTE_PARAMS[FL_MODEL].labels[m], h2[m],
               h3[m], h4[m], air[m]);
    }
    for (m = 0; m < FL_MODELS; m++)
        for (j = m + 1u; j < FL_MODELS; j++)
            CHECK(fabs(h2[m] - h2[j]) > 1.5 || fabs(h3[m] - h3[j]) > 1.5 || fabs(air[m] - air[j]) > 3.0);
    CHECK(h3[FL_PAN] > h2[FL_PAN]);  /* the closed pipe: odd over even */
    CHECK(h2[FL_WHISTLE] > h2[FL_FLUTE] && h2[FL_FLUTE] > h2[FL_ALTO]);
    CHECK(air[FL_PAN] > air[FL_RECORDER] + 3.0);
}

static void t_controls(void)
{
    double a0, a1, o0, o1, ch0, ch1;
    ectx_t c;
    estat_t s;
    /* OVERBL: the fundamental falls under the octave */
    o0 = hdb(FL_FLUTE, 2, 0, 30, 0);
    o1 = hdb(FL_FLUTE, 2, 100, 30, 0);
    printf("  flute: h2 over h1 at OVERBL 0 %.1f dB, 100 %.1f dB\n", o0, o1);
    CHECK(o0 < -3.0 && o1 > 15.0);
    /* BREATH: the air between the harmonics */
    hdb(FL_FLUTE, 2, 0, 0, &a0);
    hdb(FL_FLUTE, 2, 0, 100, &a1);
    printf("  flute: air at BREATH 0 %.1f dB, 100 %.1f dB\n", a0, a1);
    CHECK(a1 > a0 + 10.0);
    /* CHIFF: the attack's noise (the first 25 ms above 3 kHz, a high-passed view: the energy at a few bins) */
    {
        uint32_t k;
        for (k = 0; k < 2u; k++) {
            double e = 0.0, f;
            edefaults(&c, FLUTE_PARAMS, FL_NPARAMS);
            c.p[FL_CHIFF] = k ? 100 : 0;
            c.p[FL_BREATH] = 0;
            erun(ENG_FLUTE, &c, 69, 127, 100000u, 4410u, 0);
            for (f = 3100.0; f < 8000.0; f += 497.0)
                e += emag(0, 1102u, f, GROOVE_SR);
            if (k)
                ch1 = edb(e);
            else
                ch0 = edb(e);
        }
        printf("  flute: the attack's noise above 3 kHz: CHIFF 0 %.1f dB, 100 %.1f dB\n", ch0, ch1);
        CHECK(ch1 > ch0 + 10.0);
    }
    /* a held note sustains, the release ends it within its short breath */
    edefaults(&c, FLUTE_PARAMS, FL_NPARAMS);
    s = erun(ENG_FLUTE, &c, 72, 100, 44118u, 4u * 44118u, 0);
    CHECK(s.ended && s.frames < 44118u + 22058u && s.e_on > 1e-3);
}

/* LEGATO: the second note slurs on the same voice: at the new pitch after SLUR, no dip and no new chiff */
static void t_legato(void)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0;
    ectx_t c;
    estat_t s = {0.0f, 0.0, 0.0, 0, 0, 0};
    engine_note_t n;
    double fa, fb, ea, eb, emin = 1e9;
    uint32_t i;
    edefaults(&c, FLUTE_PARAMS, FL_NPARAMS);
    c.p[FL_VIB] = 0;
    c.p[FL_BREATH] = 0;
    n = enote(&c, 69, 100, 0);
    FLUTE_OPS.note_on(st, &n);
    estep(ENG_FLUTE, st, &n, &f, 22016u, &s, 1u << 30);
    n.note = 74;
    n.legato = ENGINE_LEGATO_SLIDE;
    FLUTE_OPS.note_on(st, &n);
    estep(ENG_FLUTE, st, &n, &f, 22016u, &s, 1u << 30);
    fa = efreq(13230u, 4410u, ehz(69), GROOVE_SR);
    fb = efreq(35280u, 4410u, ehz(74), GROOVE_SR);
    ea = ems(17640u, 4410u);
    for (i = 22016u; i + 441u < 30000u; i += 441u)
        emin = fmin(emin, ems(i, 441u));
    eb = ems(37000u, 4410u);
    printf("  flute: slur A4 -> D5: %.2f / %.2f cents, the level's dip %.1f dB\n", 1200.0 * log2(fa / ehz(69)),
           1200.0 * log2(fb / ehz(74)), 10.0 * log10(emin / ea));
    CHECK(fabs(1200.0 * log2(fa / ehz(69))) < 3.0 && fabs(1200.0 * log2(fb / ehz(74))) < 3.0);
    CHECK(10.0 * log10(emin / ea) > -4.0 && fabs(10.0 * log10(eb / ea)) < 3.0);
    CHECK(!s.bad);
}

static void fix(ectx_t *c, uint32_t k)
{
    if (k == FL_VIB || k == FL_VRATE)   /* (the vibrato heard inside the 0.35 s note: no onset delay) */
        c->p[FL_VDELAY] = 0;
}

void test_flute(void)
{
    osc_init();
    eextremes("flute", ENG_FLUTE, FLUTE_PARAMS, FL_NPARAMS, 1, 0);
    t_tune();
    t_models();
    t_controls();
    t_legato();
    eaudible("flute", ENG_FLUTE, FLUTE_PARAMS, FL_NPARAMS, 72, (1u << FL_MODE) | (1u << FL_SLUR), fix);
}
