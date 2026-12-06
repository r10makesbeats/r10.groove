/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The HORN engine (0.4.0): every knob at both ends, low and high notes, random mixes at every rate stay finite and
 * under full scale; it plays the note it is given across the keyboard; VOICES and SPREAD add the reeds a fifth over
 * and a fourth under; BLOOM starts the pitch under the note and DROOP lets it fall after the note-off; BRIGHT and
 * BODY move under a held note without a step; on a track the chain's envelope ends the voice; every knob changes
 * the sound. */
#include "eng_probe.h"
#include "fixture.h"
#include "engines/horn.h"
#include "engines/osc.h"
#include "voice/chain.h"

void test_horn(void);

static void t_pitch(void)
{
    static const uint8_t NOTES[7] = {24, 36, 48, 60, 72, 84, 96};
    ectx_t c;
    uint32_t i;
    double worst = 0.0, e1, e3;
    edefaults(&c, HORN_PARAMS, HORN_NPARAMS);
    c.p[PID_ENGINE + HORN_VOICES] = 1, c.p[PID_ENGINE + HORN_BLOOM] = 0;
    for (i = 0; i < 7u; i++) {        /* C1 .. C7: the reed's fundamental on the note */
        double f = ehz(NOTES[i]), got, ct;
        erun(ENG_HORN, &c, NOTES[i], 100, 100000u, 40000u, 0);
        got = efreq(8192u, 8192u, f, 44117.647);
        ct = 1200.0 * log2(got / f);
        CHECK(fabs(ct) < 3.0 && emag(8192u, 8192u, f, 44117.647) > 0.01);
        worst = fabs(ct) > worst ? fabs(ct) : worst;
    }
    printf("  horn: C1 .. C7 in tune: worst %.2f cents\n", worst);
    /* VOICES 3 at SPREAD's top: a reed a fifth over the note and one a fourth under it join the first */
    c.p[PID_ENGINE + HORN_SPREAD] = 100, c.p[PID_ENGINE + HORN_DETUNE] = 0, c.p[PID_ENGINE + HORN_REED] = 0;
    erun(ENG_HORN, &c, 60, 100, 100000u, 40000u, 0);
    e1 = emag(8192u, 16384u, ehz(67.0) * pow(2.0, 0.002), 44117.647);
    c.p[PID_ENGINE + HORN_VOICES] = 3;
    erun(ENG_HORN, &c, 60, 100, 100000u, 40000u, 0);
    e3 = emag(8192u, 16384u, ehz(67.0) * pow(2.0, 0.002), 44117.647);
    CHECK(e3 > 4.0 * e1 && e3 > 0.01 && emag(8192u, 16384u, ehz(55.0) * pow(2.0, -0.002), 44117.647) > 0.01);
    /* BLOOM: the note starts under its pitch and comes up to it; DROOP: it falls once the key is up */
    edefaults(&c, HORN_PARAMS, HORN_NPARAMS);
    c.p[PID_ENGINE + HORN_VOICES] = 1, c.p[PID_ENGINE + HORN_BLOOM] = 100, c.p[PID_ENGINE + HORN_DROOP] = 100;
    erun(ENG_HORN, &c, 69, 100, 30016u, 44000u, 0);
    {
        double a = efreq(256u, 1024u, 425.0, 44117.647), b = efreq(20000u, 4096u, 440.0, 44117.647);
        double d = efreq(34000u, 1024u, 425.0, 44117.647);
        printf("  horn: BLOOM starts at %.1f Hz, settles at %.1f Hz; DROOP 90 ms after the key's up: %.1f Hz\n", a, b, d);
        CHECK(a < 432.0 && fabs(b - 440.0) < 1.0 && d < 430.0);
    }
}

/* BRIGHT moved under a held note: the tone opens across the tick, no step in the output (no frame-to-frame move
 * bigger than the open tone's own edges make) */
static void t_ramp(void)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f = 0, i;
    ectx_t c;
    engine_note_t n;
    estat_t s = {0.0f, 0.0, 0.0, 0, 0, 0};
    double jump = 0.0, edge = 0.0, hi0 = 0.0, hi1 = 0.0;
    edefaults(&c, HORN_PARAMS, HORN_NPARAMS);
    c.p[PID_ENGINE + HORN_BRIGHT] = 10, c.p[PID_ENGINE + HORN_REED] = 0;
    n = enote(&c, 48, 100, 0);
    engine_ops(ENG_HORN)->note_on(st, &n);
    estep(ENG_HORN, st, &n, &f, 20032u, &s, 200000u);
    c.p[PID_ENGINE + HORN_BRIGHT] = 100;
    estep(ENG_HORN, st, &n, &f, 20032u, &s, 200000u);
    for (i = 19000u; i < 20032u; i++)
        hi0 += ((double)e_cap[i] - e_cap[i - 1u]) * ((double)e_cap[i] - e_cap[i - 1u]);
    for (i = 39000u; i < 40032u; i++) {
        hi1 += ((double)e_cap[i] - e_cap[i - 1u]) * ((double)e_cap[i] - e_cap[i - 1u]);
        edge = fmax(edge, fabs((double)e_cap[i] - e_cap[i - 1u]));
    }
    for (i = 20000u; i < 20200u; i++)
        jump = fmax(jump, fabs((double)e_cap[i] - e_cap[i - 1u]));
    printf("  horn: BRIGHT 10 -> 100 under a note: brightness x%.1f, largest move in the tick %.3f (the open tone's %.3f)\n",
           hi1 / hi0, jump, edge);
    CHECK(hi1 > 3.0 * hi0 && jump < 1.2 * edge && !s.bad);
}

/* on a track: held it sounds, steady; the chain's release ends the voice; four notes at once */
static void t_track(void)
{
    static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
    double q[2] = {0.0, 0.0}, after = 0.0;
    uint32_t b, i;
    fx_reset();
    CHECK(core_set_engine(&F_core, 3, ENG_HORN) == 0 && F_prj.trk[3].engine == ENG_HORN);
    CHECK(project_base(&F_prj, 3, 0, PID_ENGINE + HORN_VOICES) == 3);
    core_live(&F_core, 3, 0, 60, 100);
    for (b = 0; b < 2u * 86u; b++) {
        core_render(&F_core, L, R, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK; i++)
            q[b / 86u] += (double)L[i] * L[i];
    }
    CHECK(vpool_voices(&F_core.vp) == 1u && q[1] > 1.0 && q[1] > 0.5 * q[0] && q[1] < 2.0 * q[0]);
    core_live(&F_core, 3, 0, 60, 0);
    for (b = 0; b < 3u * 172u; b++) {
        core_render(&F_core, L, R, GROOVE_BLOCK);
        if (b >= 2u * 172u)
            for (i = 0; i < GROOVE_BLOCK; i++)
                after += (double)L[i] * L[i];
    }
    CHECK(vpool_voices(&F_core.vp) == 0u && after < 1e-6 * q[1]);
    for (i = 0; i < 6u; i++)
        core_live(&F_core, 3, 0, 48u + 4u * i, 100);
    for (b = 0; b < 8u; b++)
        core_render(&F_core, L, R, GROOVE_BLOCK);
    CHECK(vpool_voices(&F_core.vp) == VPOOL_CAP[ENG_HORN] && VPOOL_CAP[ENG_HORN] == 4u);
    CHECK(ENG_HORN == 17 && ENG_COUNT == 18);         /* (stored ids: appended) */
}

void test_horn(void)
{
    osc_init();
    eextremes("horn", ENG_HORN, HORN_PARAMS, HORN_NPARAMS, 0, 0u);
    t_pitch();
    t_ramp();
    t_track();
    eaudible("horn", ENG_HORN, HORN_PARAMS, HORN_NPARAMS, 60, 0u, 0);
}
