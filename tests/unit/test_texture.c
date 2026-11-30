/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The TEXTURE engine: every knob at both ends, low and high notes, random mixes at every rate stay finite and under
 * full scale; the beds told apart by numbers (their brightness, their crest, their hum); DENSITY brings more events;
 * TONE brightens; LEVEL scales; on a track a held note keeps the bed running and the release stops it (the voice
 * ends with the chain's envelope); every knob changes the sound. */
#include "eng_probe.h"
#include "fixture.h"
#include "engines/texture.h"
#include "engines/osc.h"
#include "voice/chain.h"

void test_texture(void);

/* a bed's numbers over 0.25 .. 1.25 s: rms, crest (peak over rms), the brightness (the rms of the first difference
 * over the rms), the hum (60 Hz over the rms) */
typedef struct { double rms, crest, bright, hum; } tx_num_t;

static tx_num_t numbers(const ectx_t *c)
{
    tx_num_t r;
    double e = 0.0, d = 0.0, pk = 0.0;
    uint32_t i, a = 11029u, w = 44118u;
    erun(ENG_TEXTURE, c, 60, 100, 200000u, 66176u, 0);
    for (i = a; i < a + w; i++) {
        double x = e_cap[i], y = x - e_cap[i - 1u];
        e += x * x;
        d += y * y;
        pk = fmax(pk, fabs(x));
    }
    r.rms = sqrt(e / w);
    r.crest = pk / (r.rms + 1e-12);
    r.bright = sqrt(d / w) / (r.rms + 1e-12);
    r.hum = emag(a, 22058u, 60.0, GROOVE_SR) / (r.rms + 1e-12);
    return r;
}

static void t_models(void)
{
    tx_num_t n[TX_MODELS];
    uint32_t m, j;
    ectx_t c;
    for (m = 0; m < TX_MODELS; m++) {
        edefaults(&c, TEXTURE_PARAMS, TX_NPARAMS);
        c.p[TX_MODEL] = (int32_t)m;
        c.p[TX_MOTION] = 0;
        n[m] = numbers(&c);
        printf("  texture: %-5s rms %.3f crest %.1f bright %.2f hum %.2f\n", TEXTURE_PARAMS[TX_MODEL].labels[m],
               n[m].rms, n[m].crest, n[m].bright, n[m].hum);
        CHECK(n[m].rms > 0.005 && n[m].rms < 0.3);
    }
    for (m = 0; m < TX_MODELS; m++)
        for (j = m + 1u; j < TX_MODELS; j++)
            CHECK(fabs(log(n[m].crest / n[j].crest)) > 0.15 || fabs(log(n[m].bright / n[j].bright)) > 0.15
                  || fabs(log((n[m].hum + 0.01) / (n[j].hum + 0.01))) > 0.4);
    CHECK(n[TX_VINYL].crest > n[TX_ROOM].crest * 1.5);   /* clicks over air */
    CHECK(n[TX_ROOM].bright < n[TX_VINYL].bright);
    CHECK(n[TX_TAPE].hum > n[TX_RAIN].hum * 3.0);
}

static void t_controls(void)
{
    ectx_t c;
    tx_num_t a, b;
    edefaults(&c, TEXTURE_PARAMS, TX_NPARAMS);   /* DENSITY: vinyl's clicks (the crest falls as they crowd in, the
                                                  * level rises) */
    c.p[TX_MOTION] = 0;
    c.p[TX_MIX] = 100;
    c.p[TX_DENSITY] = 10;
    a = numbers(&c);
    c.p[TX_DENSITY] = 100;
    b = numbers(&c);
    printf("  texture: vinyl clicks only, DENSITY 10 rms %.4f, 100 rms %.4f\n", a.rms, b.rms);
    CHECK(b.rms > 3.0 * a.rms);
    edefaults(&c, TEXTURE_PARAMS, TX_NPARAMS);
    c.p[TX_MODEL] = TX_ROOM;
    c.p[TX_MOTION] = 0;
    c.p[TX_TONE] = 0;
    a = numbers(&c);
    c.p[TX_TONE] = 100;
    b = numbers(&c);
    printf("  texture: room brightness, TONE 0 %.3f, 100 %.3f\n", a.bright, b.bright);
    CHECK(b.bright > 2.0 * a.bright);
    c.p[TX_LEVEL] = 20;
    a = numbers(&c);
    c.p[TX_LEVEL] = 80;
    b = numbers(&c);
    CHECK(fabs(b.rms / a.rms - 4.0) < 0.4);
}

/* on a track: a held note is a running bed, the release ends it */
static void t_track(void)
{
    static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
    double q[4] = {0.0, 0.0, 0.0, 0.0}, after = 0.0;
    uint32_t b, i;
    fx_reset();
    CHECK(core_set_engine(&F_core, 3, ENG_TEXTURE) == 0);
    project_set_base(&F_prj, 3, 0, PID_ENGINE + TX_MODEL, TX_TAPE);
    project_set_base(&F_prj, 3, 0, PID_AENV + CH_REL, 70);
    core_live(&F_core, 3, 0, 60, 100);
    for (b = 0; b < 4u * 86u; b++) {   /* 2 s held: four half-seconds */
        core_render(&F_core, L, R, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK; i++)
            q[b / 86u] += (double)L[i] * L[i];
    }
    CHECK(vpool_voices(&F_core.vp) == 1u);
    core_live(&F_core, 3, 0, 60, 0);
    for (b = 0; b < 3u * 172u; b++) {
        core_render(&F_core, L, R, GROOVE_BLOCK);
        if (b >= 2u * 172u)
            for (i = 0; i < GROOVE_BLOCK; i++)
                after += (double)L[i] * L[i];
    }
    printf("  texture: on a track, held 0.5 s quarters %.2g %.2g %.2g %.2g; 2 s after release %.2g\n", q[0], q[1],
           q[2], q[3], after);
    CHECK(q[1] > 0.0 && q[3] > 0.25 * q[1] && q[3] < 4.0 * q[1]);   /* running, steady */
    CHECK(vpool_voices(&F_core.vp) == 0u && after < 1e-6 * q[3]);
    /* one voice a track: a second note takes the first's place */
    core_live(&F_core, 3, 0, 60, 100);
    core_live(&F_core, 3, 0, 67, 100);
    for (b = 0; b < 8u; b++)
        core_render(&F_core, L, R, GROOVE_BLOCK);
    CHECK(vpool_voices(&F_core.vp) == 1u);
}

static void fix(ectx_t *c, uint32_t k)
{
    if (k == TX_MOTION)
        c->p[TX_MODEL] = TX_TAPE;
}

void test_texture(void)
{
    osc_init();
    eextremes("texture", ENG_TEXTURE, TEXTURE_PARAMS, TX_NPARAMS, 0, 1u << TX_LEVEL);
    t_models();
    t_controls();
    t_track();
    eaudible("texture", ENG_TEXTURE, TEXTURE_PARAMS, TX_NPARAMS, 60, 0, fix);
}
