/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The WAVETABLE engine: the tables are well formed (each level's guard sample, in range, no level above the table's
 * top used); every knob at both ends, low and high notes, random mixes at every rate stay finite and under full
 * scale; the mip level holds every harmonic under the rate's Nyquist; CLEAN aliasing stays low for bright tables at
 * high notes (every warp too), at 44 and 22 kHz; POS morphs the timbre (BASIC: a sine at 0, a saw's second harmonic
 * at 67); UNISON thickens; every knob changes the sound. */
#include "eng_probe.h"
#include "engines/wavetable.h"
#include "engines/osc.h"

void test_wavetable(void);

static void t_tables(void)
{
    uint32_t t, l, f, bad = 0;
    for (t = 0; t < WT_TABLES; t++)
        for (l = WT_TOP[t]; l < WT_LEVELS; l++) {
            uint32_t L = 4u * (WT_HMAX >> l);
            for (f = 0; f < WT_FRAMES; f++) {
                const int16_t *a = WT_DATA + WT_OFF[t][l] + f * (L + WT_GUARD) + 1u;
                bad += a[L] != a[0] || a[L + 1u] != a[1] || a[-1] != a[L - 1u];
            }
            if (l > WT_TOP[t])
                bad += WT_OFF[t][l] <= WT_OFF[t][l - 1u];
        }
    CHECK(bad == 0u);
    CHECK(wavetable_level(300.0f / 44100.0f, 1.0f) == 0u && wavetable_level(600.0f / 44100.0f, 1.0f) == 1u);
    CHECK(wavetable_level(300.0f / 44100.0f, 2.0f) == 1u && wavetable_level(0.45f, 1.0f) == WT_LEVELS - 1u);
    for (l = 1; l < 200u; l++) {   /* the level's top harmonic always under 0.48 of the rate */
        float inc = (float)l * 0.0022f;
        uint32_t lv = wavetable_level(inc, 1.0f);
        CHECK((float)(WT_HMAX >> lv) * inc <= 0.48f || lv == WT_LEVELS - 1u);
    }
}

/* the inharmonic share of a held note's power (dB), from 0.1 s */
static double alias_db(const ectx_t *c, uint8_t note, uint32_t rsh)
{
    double sr = ENGINE_SR[rsh];
    uint32_t a = (uint32_t)(0.1 * sr);
    erun(ENG_WAVETABLE, c, note, 100, 200000u, a + EFFT + 64u, rsh);
    return einharm_db(a, ehz(note), sr);
}

static void t_alias(void)
{
    /* the plain tables: under -40 dB at C5 and C6 at 44 kHz, -35 at C7 (C4 .. C6 at 22: the same harmonics). The
     * warps are phase maps (a bend's corner, a mirror's turn, a sync's window): their own spectra fall slower, so
     * the level they read is a step or two further down and their bound is -25 dB, to C6 at 44 kHz */
    static const uint8_t NOTES[3] = {72, 84, 96};
    static const struct { int32_t table, pos, mode, warp; const char *name; } V[] = {
        {0, 67, WT_BEND, 0, "BASIC saw"}, {0, 100, WT_BEND, 0, "BASIC square"}, {1, 100, WT_BEND, 0, "PWM narrow"},
        {9, 100, WT_BEND, 0, "SYNC x5"}, {7, 100, WT_BEND, 0, "DIGI 2 bit"}, {0, 67, WT_BEND, 100, "saw BEND"},
        {0, 67, WT_SYNC, 100, "saw SYNC"}, {0, 67, WT_MIRROR, 100, "saw MIRROR"},
    };
    uint32_t i, k, r;
    double worst[2] = {-200.0, -200.0};
    ectx_t c;
    for (i = 0; i < sizeof V / sizeof V[0]; i++)
        for (r = 0; r < 2u; r++)
            for (k = 0; k < 3u; k++) {
                double d, lim = V[i].warp ? -25.0 : k == 2u ? -35.0 : -40.0;
                if (V[i].warp && (r || k == 2u))
                    continue;
                edefaults(&c, WAVETABLE_PARAMS, WT_NPARAMS);
                c.p[WT_TABLE] = V[i].table;
                c.p[WT_POS] = V[i].pos;
                c.p[WT_WMODE] = V[i].mode;
                c.p[WT_WARP] = V[i].warp;
                d = alias_db(&c, (uint8_t)(NOTES[k] - 12u * r), r);
                if (d > lim)
                    printf("  wavetable: %s note %u at %s kHz: aliasing %.1f dB\n", V[i].name, NOTES[k] - 12u * r,
                           r ? "22" : "44", d);
                CHECK(d < lim);
                worst[V[i].warp != 0] = d > worst[V[i].warp != 0] ? d : worst[V[i].warp != 0];
            }
    printf("  wavetable: CLEAN aliasing, bright tables C5..C7 (44 kHz) / C4..C6 (22 kHz): worst %.1f dB; the warps to"
           " C6: %.1f dB\n", worst[0], worst[1]);
}

static void t_controls(void)
{
    ectx_t c;
    double s2, w2, u[2];
    uint32_t k, i;
    double f0 = ehz(57);
    edefaults(&c, WAVETABLE_PARAMS, WT_NPARAMS);
    c.p[WT_POS] = 0;
    erun(ENG_WAVETABLE, &c, 57, 100, 100000u, 22058u, 0);
    s2 = edb(emag(8820u, 4410u, 2.0 * f0, GROOVE_SR)) - edb(emag(8820u, 4410u, f0, GROOVE_SR));
    c.p[WT_POS] = 67;
    erun(ENG_WAVETABLE, &c, 57, 100, 100000u, 22058u, 0);
    w2 = edb(emag(8820u, 4410u, 2.0 * f0, GROOVE_SR)) - edb(emag(8820u, 4410u, f0, GROOVE_SR));
    printf("  wavetable: BASIC h2 over h1: POS 0 %.1f dB, POS 67 %.1f dB (a saw's: -6.0)\n", s2, w2);
    CHECK(s2 < -50.0 && fabs(w2 + 6.02) < 1.5);
    for (k = 0; k < 2u; k++) {     /* UNISON: the 20 ms envelope's swing (the detuned beating) */
        double mn = 1e9, mx = 0.0;
        edefaults(&c, WAVETABLE_PARAMS, WT_NPARAMS);
        c.p[WT_POS] = 67;
        c.p[WT_UNISON] = k ? 3 : 1;
        c.p[WT_DETUNE] = 100;
        erun(ENG_WAVETABLE, &c, 57, 100, 200000u, 66176u, 0);
        for (i = 8820u; i + 882u < 66176u; i += 882u) {
            double e = ems(i, 882u);
            mn = fmin(mn, e);
            mx = fmax(mx, e);
        }
        u[k] = 10.0 * log10(mx / mn);
    }
    printf("  wavetable: the level's swing, UNISON 1 %.1f dB, 3 %.1f dB\n", u[0], u[1]);
    CHECK(u[1] > u[0] + 2.0);
}

static void fix(ectx_t *c, uint32_t k)
{
    c->p[WT_POS] = 30;
    if (k == WT_WMODE)
        c->p[WT_WARP] = 60;
    if (k == WT_DETUNE)
        c->p[WT_UNISON] = 3;
}

void test_wavetable(void)
{
    osc_init();
    t_tables();
    eextremes("wavetable", ENG_WAVETABLE, WAVETABLE_PARAMS, WT_NPARAMS, 0, 0);
    t_alias();
    t_controls();
    eaudible("wavetable", ENG_WAVETABLE, WAVETABLE_PARAMS, WT_NPARAMS, 57, 0, fix);
}
