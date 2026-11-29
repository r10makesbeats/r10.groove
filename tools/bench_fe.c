/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* tools/bench.sh's reference: Felucca-Engines' ANALOG (MIT, hugelton/Felucca-Engines) rendered on a minimal host as
 * Felucca runs it (blocks of CTL frames, a ramped amp), its SAW LEAD preset: the engine measured on the device
 * (8 voices = 17 % of one core, Felucca firmware/src/eng_adpcm.c). Its own translation unit: Felucca-Engines' names
 * (track_t, voice_t, clamp, ...) would collide with ours. Host only, never in the firmware. */
#include <stdint.h>
#include <string.h>
#define NVOICE 8
#define NPART 1
#include "fe_tables.h"
#include "felucca_engine.h"
enum { P_ATK, P_REL, P_FTYPE, P_E0, P_E1, P_E2, P_E3, P_E4, P_E5, P_E6, P_E7, P_COUNT };
typedef struct track {
    int16_t p[P_COUNT];
    voice_t v[NVOICE];
} track_t;
static track_t trk[NPART];
#include "dsp.c"
#include "eng_analog.c"

static volatile int32_t sink;

/* render blocks x 256 frames of 8 held ANALOG SAW LEAD voices */
void fe_bench(uint32_t blocks)
{
    track_t *t = &trk[0];
    const preset_t *pr = &ENG_ANALOG.presets[0];
    int32_t out[CTL];
    uint32_t b, k, j, i;
    memset(t, 0, sizeof *t);
    for (k = 0; k < 8u; k++)
        t->p[P_E0 + k] = pr->e[k];
    for (k = 0; k < NVOICE; k++) {
        voice_t *v = &t->v[k];
        v->note = (uint8_t)(48 + 3 * k);
        v->vel = 100;
        v->gate = v->active = 1;
        v->stage = 2;
        v->age = k + 1u;
        v->pitch16 = v->pitch_cur = v->note * 16;
        ENG_ANALOG.note_on(t, v);
    }
    for (b = 0; b < blocks; b++)
        for (j = 0; j < 256u / CTL; j++) {
            memset(out, 0, sizeof out);
            for (k = 0; k < NVOICE; k++) {
                voice_t *v = &t->v[k];
                vmod_t m;
                uint32_t base = pitch_inc((uint32_t)clamp(v->pitch16, 0, 2047));
                memset(&m, 0, sizeof m);
                m.pitch16 = v->pitch16;
                m.inc = base;
                m.amp0 = 24000;
                m.amp1 = 24576;
                m.envq15 = 24576;
                m.cutoff = (int32_t)((b + j) % 96u) * 64;
                m.shape = 64 << 8;
                ENG_ANALOG.render(t, v, out, CTL, &m);
            }
            for (i = 0; i < CTL; i++)
                sink += out[i];
        }
}
