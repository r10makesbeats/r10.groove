/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The amp envelope is the chain's on every engine, its release too (0.2.18, engines/engine.h ENGINE_REL_MS): an
 * engine with a breath or a bow of its own (BRASS, FLUTE, CHOIR, bowed STRINGS) used to let go at its own fixed
 * speed, silent ~0.1 s after the note-off however long the amp REL was. Now, on every sustaining engine:
 *   REL long (1.9 s): half a second after the note-off the level has fallen as far as SUB's has (a sine with no
 *   release of its own: the chain's envelope alone), give or take 5 dB up and 8 down: two detuned oscillators or
 *   a section of players beat against each other, and the tone darkens as a player lets go;
 *   REL short (10 ms): the sound is gone, and its voice with it, well within 0.3 s.
 * The struck and plucked engines (BASS, KEYS, MALLETS, PIANO, plucked STRINGS; 0.5.0: engine.h engine_rel_q) have
 * no release of their own either: the damper follows REL (its T60 a share of REL each engine has: PIANO's 0.29 the
 * least), so REL long lets the note ring on (REL 4 s: half a second after the note-off at least 12 dB over the same
 * note with REL at 230 ms, and still sounding), and REL short ends it. */
#include <math.h>
#include "t.h"
#include "fixture.h"
#include "voice/chain.h"
#include "engines/strings.h"

#define TRK 3u
static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];

static float rms_db(uint32_t frames)  /* the output's level over the frames, dB */
{
    float acc = 0.0f;
    uint32_t n = 0, i;
    while (frames) {
        uint32_t k = frames < GROOVE_BLOCK ? frames : GROOVE_BLOCK;
        core_render(&F_core, L, R, k);
        for (i = 0; i < k; i++)
            acc += L[i] * L[i] + R[i] * R[i];
        n += k;
        frames -= k;
    }
    return 10.0f * log10f(acc / (float)(n ? n : 1u) + 1e-20f);
}

static uint32_t ms(uint32_t m) { return (uint32_t)((float)m * 0.001f * GROOVE_SR); }

/* the engine on the track with REL at raw rel: a note held 1.5 s, let go; the level's fall (dB) from its last
 * 500 ms held to the 300 ms around `at` ms after the note-off; *voices: the voices left then */
static float fall(uint32_t engine, int32_t mode, int32_t rel, uint32_t at, uint32_t *voices)
{
    float held, after;
    fx_reset();
    F_core.mix.no_master = 1;
    core_set_engine(&F_core, TRK, engine);
    if (mode >= 0)
        project_set_base(&F_prj, TRK, 0, PID_ENGINE, mode);
    project_set_base(&F_prj, TRK, 0, PID_AENV + CH_REL, rel);
    core_live(&F_core, TRK, 0, 60, 100);
    rms_db(ms(1000));                 /* (a slow onset is up, a section's players are all in) */
    held = rms_db(ms(500));           /* (long windows: a section of three beats against itself) */
    core_live(&F_core, TRK, 0, 60, 0);
    rms_db(ms(at - 150u));
    after = rms_db(ms(300));
    *voices = vpool_voices(&F_core.vp);
    return after - held;
}

void test_amprel(void)
{
    static const struct { uint8_t eng; int8_t mode; uint8_t sustains; const char *name; } E[] = {
        {ENG_VA, -1, 1, "VA"},           {ENG_FM2, -1, 1, "FM2"},          {ENG_STRINGS, STR_BOWED, 1, "STRINGS bowed"},
        {ENG_BRASS, -1, 1, "BRASS"},     {ENG_SUB, -1, 1, "SUB"},          {ENG_ORGAN, -1, 1, "ORGAN"},
        {ENG_ENSEMBLE, -1, 1, "ENSEMBLE"}, {ENG_FLUTE, -1, 1, "FLUTE"},    {ENG_CHOIR, -1, 1, "CHOIR"},
        {ENG_WAVETABLE, -1, 1, "WAVETABLE"}, {ENG_BASS, -1, 0, "BASS"},    {ENG_KEYS, -1, 0, "KEYS"},
        {ENG_MALLETS, -1, 0, "MALLETS"}, {ENG_STRINGS, STR_NYLON, 0, "STRINGS plucked"},
        {ENG_PIANO, -1, 0, "PIANO"},     {ENG_HORN, -1, 1, "HORN"}};
    uint32_t i, v;
    float ref = fall(ENG_SUB, -1, 97, 500, &v);   /* (raw 97: 1.9 s) the chain's own fall at 0.5 s: SUB is a sine
                                                    * with no release of its own, and no filter to darken it */
    CHECK(ref < -1.0f && ref > -30.0f && v > 0u);
    for (i = 0; i < sizeof E / sizeof E[0]; i++) {
        float d;
        if (E[i].sustains) {
            d = fall(E[i].eng, E[i].mode, 97, 500, &v);
            if (d > ref + 5.0f || d < ref - 8.0f || !v)
                printf("  %s: REL 1.9 s: %.1f dB at 0.5 s (the chain's: %.1f), %u voices\n", E[i].name, (double)d, (double)ref, v);
            CHECK(d <= ref + 5.0f && d >= ref - 8.0f && v > 0u);
        } else {
            uint32_t v2;
            float mid = fall(E[i].eng, E[i].mode, 70, 500, &v2);   /* (raw 70: 230 ms) */
            d = fall(E[i].eng, E[i].mode, 110, 500, &v);   /* (raw 110: 4 s) */
            printf("  %s: at 0.5 s after the key, REL 230 ms %.1f dB, 4 s %.1f dB\n", E[i].name, (double)mid, (double)d);
            CHECK(d > mid + 12.0f && v > 0u);
        }
        d = fall(E[i].eng, E[i].mode, 30, 300, &v);   /* (raw 30: 10 ms) */
        if (d > -60.0f || v)
            printf("  %s: REL 10 ms: %.1f dB at 0.3 s, %u voices\n", E[i].name, (double)d, v);
        CHECK(d < -60.0f && v == 0u);
    }
}
