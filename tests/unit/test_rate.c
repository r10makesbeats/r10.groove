/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The lo-fi rate (docs/DESIGN.md § Lo-fi rate): every engine in tune at 44, 22 and 11 kHz (a held note's pitch, by
 * autocorrelation), the chain's envelope times the same at every rate, CLEAN's images far under GRIT's, the CPU
 * estimate counting a lowered voice at its rate, and a lowered kit (panned, with sends) running clean. */
#include <math.h>
#include "t.h"

#pragma GCC diagnostic ignored "-Wdouble-promotion"   /* (host-only double maths: the measurements) */
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#include "fixture.h"
#include "voice/chain.h"
#include "voice/cost_tables.h"
#include "engines/va.h"
#include "engines/fm2.h"
#include "engines/bass.h"
#include "engines/keys.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "engines/kit.h"
#include "engines/sub.h"
#include "engines/organ.h"
#include "engines/mallets.h"
#include "engines/ensemble.h"
#include "engines/flute.h"
#include "engines/choir.h"
#include "engines/piano.h"
#include "engines/horn.h"
#include "engines/acid.h"
#include "engines/texture.h"

typedef struct { int16_t p[PID_COUNT]; } rctx_t;
static int32_t rget(const void *c, uint32_t pid) { return ((const rctx_t *)c)->p[pid & 127u]; }

static void rdefaults(rctx_t *c, const param_def_t *tab, uint32_t n, uint32_t base)
{
    uint32_t i;
    for (i = 0; i < PID_COUNT; i++)
        c->p[i] = 0;
    for (i = 0; i < n; i++)
        c->p[base + i] = tab[i].def;
}

#define RCAP 24000u                   /* 0.54 s at 44.1 kHz */
static float grv_rc[RCAP];

/* the note at rsh into grv_rc (the control hook each tick, as the pool calls it); the track's tuning (engine_note_t
 * .pitch) p0 at the note-on, p1 from 0.1 s on (the hook takes it under the held note); frames rendered */
static uint32_t rrender_p(uint32_t eng, const rctx_t *c, uint32_t note, uint32_t rsh, uint32_t kit, float p0, float p1)
{
    uint32_t st[ENGINE_VOICE_BYTES / 4u] = {0}, f, i, k = ENGINE_CTL(rsh), total = (RCAP >> rsh) / k * k;
    const engine_ops_t *ops = engine_ops(eng);
    engine_control_fn ctl = engine_control(eng);
    engine_note_t n;
    n.note = (uint8_t)note, n.vel = 100, n.accent = 0, n.kit = (uint8_t)kit, n.lane = 0;
    n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = rget, n.getf = 0, n.ctx = c;
    engine_note_rate(&n, rsh);
    n.pitch = p0;
    n.rel = 0.0f;
    ops->note_on(st, &n);
    for (f = 0; f < total; f += k) {
        if (f >= (uint32_t)(0.1f * n.sr))
            n.pitch = p1;
        if (ctl)
            ctl(st, &n);
        for (i = 0; i < k; i++)
            grv_rc[f + i] = 0.0f;
        ops->render(st, grv_rc + f, k);
    }
    return total;
}

static uint32_t rrender(uint32_t eng, const rctx_t *c, uint32_t note, uint32_t rsh, uint32_t kit)
{
    return rrender_p(eng, c, note, rsh, kit, 0.0f, 0.0f);
}

/* the period (frames, fractional) nearest p0 by normalised autocorrelation over [at, at + w), lags 0.85..1.15 p0 */
static double period(uint32_t at, uint32_t w, double p0)
{
    int32_t lo = (int32_t)(p0 * 0.85), hi = (int32_t)(p0 * 1.15) + 1, L, best = lo;
    double r[512], rb = -2.0;
    for (L = lo; L <= hi && L - lo < 512; L++) {
        double s = 0.0, e0 = 1e-30, e1 = 1e-30;
        uint32_t i;
        for (i = at; i < at + w; i++) {
            s += (double)grv_rc[i] * grv_rc[i + (uint32_t)L];
            e0 += (double)grv_rc[i] * grv_rc[i];
            e1 += (double)grv_rc[i + (uint32_t)L] * grv_rc[i + (uint32_t)L];
        }
        r[L - lo] = s / sqrt(e0 * e1);
        if (r[L - lo] > rb) {
            rb = r[L - lo];
            best = L;
        }
    }
    if (best > lo && best < hi) {     /* the peak between the lags (a parabola) */
        double a = r[best - 1 - lo], b = r[best - lo], c = r[best + 1 - lo], d = a - 2.0 * b + c;
        return (double)best + (d < 0.0 ? 0.5 * (a - c) / d : 0.0);
    }
    return (double)best;
}

static double cents_of(double hz, double ref) { return 1200.0 * log2(hz / ref); }

/* a held note's pitch at rsh, in Hz (measured from 0.35 s, 0.1 s of it); tuned p0 at the note-on, p1 from 0.1 s */
static double pitch_at_p(uint32_t eng, const rctx_t *c, uint32_t note, uint32_t rsh, double f0, uint32_t kit, float p0,
                         float p1)
{
    double sr = (double)ENGINE_SR[rsh];
    uint32_t n = rrender_p(eng, c, note, rsh, kit, p0, p1), at = (uint32_t)(0.35 * sr), w = (uint32_t)(0.10 * sr);
    double p = period(at, w, sr / f0);
    CHECK(at + w + (uint32_t)(sr / f0 * 1.2) < n);
    return sr / p;
}

static double pitch_at(uint32_t eng, const rctx_t *c, uint32_t note, uint32_t rsh, double f0, uint32_t kit)
{
    return pitch_at_p(eng, c, note, rsh, f0, kit, 0.0f, 0.0f);
}

static void test_tune(void)
{
    static const struct { uint32_t eng; const param_def_t *tab; uint32_t n, note; int32_t set[4][2]; double tol;
                          const char *name; } E[] = {
        {ENG_VA, VA_PARAMS, VA_NPARAMS, 57, {{VA_MIX, 0}, {VA_WAVE1, VA_SAW}, {-1, 0}, {-1, 0}}, 3.0, "VA saw"},
        {ENG_VA, VA_PARAMS, VA_NPARAMS, 57, {{VA_MIX, 0}, {VA_WAVE1, VA_PULSE}, {VA_SUB, 50}, {-1, 0}}, 3.0,
         "VA pulse + sub"},
        {ENG_FM2, FM2_PARAMS, FM2_NPARAMS, 57, {{-1, 0}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0, "FM2"},
        {ENG_BASS, BASS_PARAMS, BASS_NPARAMS, 45, {{-1, 0}, {-1, 0}, {-1, 0}, {-1, 0}}, 5.0, "BASS"},
        {ENG_KEYS, KEYS_PARAMS, KEYS_NPARAMS, 57, {{KEYS_MODEL, KEYS_TINE}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0, "KEYS tine"},
        {ENG_KEYS, KEYS_PARAMS, KEYS_NPARAMS, 57, {{KEYS_MODEL, KEYS_REED}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0, "KEYS reed"},
        {ENG_KEYS, KEYS_PARAMS, KEYS_NPARAMS, 57, {{KEYS_MODEL, KEYS_CLAV}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0, "KEYS clav"},
        {ENG_KEYS, KEYS_PARAMS, KEYS_NPARAMS, 69, {{KEYS_MODEL, KEYS_TOY}, {-1, 0}, {-1, 0}, {-1, 0}}, 6.0, "KEYS toy"},
        {ENG_STRINGS, STRINGS_PARAMS, STR_NPARAMS, 57, {{STR_MODE, STR_BOWED}, {STR_VIB, 0}, {STR_ENSEM, 0}, {-1, 0}},
         3.0, "STRINGS bowed"},
        {ENG_STRINGS, STRINGS_PARAMS, STR_NPARAMS, 57,
         {{STR_MODE, STR_PLUCKED}, {STR_VIB, 0}, {STR_ENSEM, 0}, {-1, 0}}, 5.0, "STRINGS plucked"},
        /* (0.2.15: the plucked instruments, the same string at the voice's rate) */
        {ENG_STRINGS, STRINGS_PARAMS, STR_NPARAMS, 57,
         {{STR_MODE, STR_NYLON}, {STR_VIB, 0}, {STR_ENSEM, 0}, {-1, 0}}, 5.0, "STRINGS nylon"},
        {ENG_STRINGS, STRINGS_PARAMS, STR_NPARAMS, 57,
         {{STR_MODE, STR_STEEL}, {STR_VIB, 0}, {STR_ENSEM, 0}, {-1, 0}}, 5.0, "STRINGS steel"},
        {ENG_STRINGS, STRINGS_PARAMS, STR_NPARAMS, 57,
         {{STR_MODE, STR_ELEC}, {STR_VIB, 0}, {STR_ENSEM, 0}, {-1, 0}}, 5.0, "STRINGS electric"},
        {ENG_STRINGS, STRINGS_PARAMS, STR_NPARAMS, 57,
         {{STR_MODE, STR_HARP}, {STR_VIB, 0}, {STR_ENSEM, 0}, {-1, 0}}, 5.0, "STRINGS harp"},
        {ENG_STRINGS, STRINGS_PARAMS, STR_NPARAMS, 57,
         {{STR_MODE, STR_KOTO}, {STR_VIB, 0}, {STR_ENSEM, 0}, {-1, 0}}, 5.0, "STRINGS koto"},
        {ENG_BRASS, BRASS_PARAMS, BR_NPARAMS, 57, {{BR_VIB, 0}, {BR_ENSEM, 0}, {-1, 0}, {-1, 0}}, 3.0, "BRASS"},
        {ENG_SUB, SUB_PARAMS, SUB_NPARAMS, 45, {{SUB_CLICK, 0}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0, "SUB"},
        {ENG_SUB, SUB_PARAMS, SUB_NPARAMS, 45, {{SUB_WAVE, 100}, {SUB_HARM, 60}, {SUB_CLICK, 0}, {-1, 0}}, 3.0,
         "SUB square"},
        {ENG_ORGAN, ORGAN_PARAMS, ORGAN_NPARAMS, 57,
         {{ORGAN_DB16, 0}, {ORGAN_DB513, 0}, {ORGAN_LEAK, 0}, {ORGAN_CLICK, 0}}, 3.0, "ORGAN 8'"},
        {ENG_MALLETS, MALLETS_PARAMS, MAL_NPARAMS, 57, {{MAL_MODEL, MAL_MARIMBA}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0,
         "MALLETS marimba"},
        {ENG_MALLETS, MALLETS_PARAMS, MAL_NPARAMS, 57, {{MAL_MODEL, MAL_VIBES}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0,
         "MALLETS vibes"},
        {ENG_MALLETS, MALLETS_PARAMS, MAL_NPARAMS, 57, {{MAL_MODEL, MAL_KALIMBA}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0,
         "MALLETS kalimba"},
        {ENG_MALLETS, MALLETS_PARAMS, MAL_NPARAMS, 57, {{MAL_MODEL, MAL_STEELPAN}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0,
         "MALLETS pan"},
        {ENG_MALLETS, MALLETS_PARAMS, MAL_NPARAMS, 57, {{MAL_MODEL, MAL_GLOCK}, {MAL_HARD, 0}, {-1, 0}, {-1, 0}}, 3.0,
         "MALLETS glock"},
        {ENG_MALLETS, MALLETS_PARAMS, MAL_NPARAMS, 57, {{MAL_MODEL, MAL_XYLO}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0,
         "MALLETS xylo"},
        {ENG_ENSEMBLE, ENSEMBLE_PARAMS, ENS_NPARAMS, 57, {{-1, 0}, {-1, 0}, {-1, 0}, {-1, 0}}, 3.0, "ENSEMBLE"},
        {ENG_FLUTE, FLUTE_PARAMS, FL_NPARAMS, 69, {{FL_VIB, 0}, {FL_BREATH, 0}, {-1, 0}, {-1, 0}}, 3.0, "FLUTE"},
        {ENG_FLUTE, FLUTE_PARAMS, FL_NPARAMS, 69, {{FL_VIB, 0}, {FL_MODEL, FL_PAN}, {FL_BREATH, 0}, {-1, 0}}, 3.0,
         "FLUTE pan"},
        {ENG_CHOIR, CHOIR_PARAMS, CHOIR_NPARAMS, 57, {{CHR_VIB, 0}, {CHR_SPREAD, 0}, {CHR_BREATH, 0}, {-1, 0}}, 3.0,
         "CHOIR"},
        {ENG_PIANO, PIANO_PARAMS, PIANO_NPARAMS, 57, {{PNO_AGE, 0}, {PNO_HAMMER, 0}, {-1, 0}, {-1, 0}}, 3.0, "PIANO"},
        {ENG_PIANO, PIANO_PARAMS, PIANO_NPARAMS, 57, {{PNO_AGE, 0}, {PNO_FELT, 0}, {-1, 0}, {-1, 0}}, 3.0,
         "PIANO bare"},
        {ENG_HORN, HORN_PARAMS, HORN_NPARAMS, 57, {{HORN_VOICES, 1}, {HORN_BLOOM, 0}, {-1, 0}, {-1, 0}}, 3.0, "HORN"},
        {ENG_ACID, ACID_PARAMS, ACID_NPARAMS, 57, {{ACID_RES, 0}, {ACID_CUTOFF, 127}, {ACID_ENVMOD, 0}, {-1, 0}}, 3.0,
         "ACID"},
    };
    uint32_t i, r, k;
    rctx_t c;
    fx_reset();                       /* (the slot engines' memory attached, the sine table filled) */
    for (i = 0; i < sizeof E / sizeof E[0]; i++) {
        double f0 = 440.0 * pow(2.0, ((double)E[i].note - 69.0) / 12.0), worst = 0.0;
        rdefaults(&c, E[i].tab, E[i].n, PID_ENGINE);
        for (k = 0; k < 4u; k++)
            if (E[i].set[k][0] >= 0)
                c.p[PID_ENGINE + (uint32_t)E[i].set[k][0]] = (int16_t)E[i].set[k][1];
        for (r = 0; r < ENGINE_RATES; r++) {
            double ct = cents_of(pitch_at(E[i].eng, &c, E[i].note, r, f0, 0), f0);
            CHECK(fabs(ct) < E[i].tol);
            worst = fabs(ct) > worst ? fabs(ct) : worst;
        }
        printf("  rate: %-16s in tune at 44 / 22 / 11 kHz: worst %.2f cents\n", E[i].name, worst);
        {   /* the track's tuning (engine_note_t.pitch: PITCH +7, FINE +37 = 7.37 semitones; then -5.5): at the
             * note-on, and moved under the held note (the control hook), at every rate */
            double wt = 0.0, ft = f0 * pow(2.0, 7.37 / 12.0), fd = f0 * pow(2.0, -5.5 / 12.0);
            for (r = 0; r < ENGINE_RATES; r++) {
                double a = cents_of(pitch_at_p(E[i].eng, &c, E[i].note, r, ft, 0, 7.37f, 7.37f), ft);
                double b = cents_of(pitch_at_p(E[i].eng, &c, E[i].note, r, fd, 0, 0.0f, -5.5f), fd);
                CHECK(fabs(a) < E[i].tol + 1.0 && fabs(b) < E[i].tol + 1.0);
                if (fabs(a) >= E[i].tol + 1.0 || fabs(b) >= E[i].tol + 1.0)
                    printf("  pitch: %s rate %u: %+.2f / %+.2f cents\n", E[i].name, r, a, b);
                wt = fabs(a) > wt ? fabs(a) : wt;
                wt = fabs(b) > wt ? fabs(b) : wt;
            }
            printf("  pitch: %-16s +7.37 at the note-on, -5.5 under it, 44 / 22 / 11 kHz: worst %.2f cents\n",
                   E[i].name, wt);
        }
    }
    {   /* TEXTURE (no pitch): the bed's level and colour the same at every rate (its rms within 1.5 dB; the hiss's
         * corner sits under the lowest rate's Nyquist) */
        double rms[ENGINE_RATES];
        rdefaults(&c, TEXTURE_PARAMS, TX_NPARAMS, PID_ENGINE);
        c.p[PID_ENGINE + TX_MODEL] = TX_ROOM;
        c.p[PID_ENGINE + TX_MOTION] = 0;
        for (r = 0; r < ENGINE_RATES; r++) {
            uint32_t n = rrender(ENG_TEXTURE, &c, 60, r, 0), j;
            double e = 0.0;
            for (j = n / 4u; j < n; j++)
                e += (double)grv_rc[j] * grv_rc[j];
            rms[r] = sqrt(e / (n - n / 4u));
        }
        printf("  rate: TEXTURE room rms %.4f / %.4f / %.4f at 44 / 22 / 11 kHz\n", rms[0], rms[1], rms[2]);
        CHECK(fabs(20.0 * log10(rms[1] / rms[0])) < 1.5 && fabs(20.0 * log10(rms[2] / rms[0])) < 1.5);
        {   /* its colour follows the track's tuning as a note would: an octave up, under the held note, brighter
             * (more zero crossings), an octave down darker */
            uint32_t zc[3], q, j, nn = 0;
            static const float P[3] = {0.0f, 12.0f, -12.0f};
            for (q = 0; q < 3u; q++) {
                nn = rrender_p(ENG_TEXTURE, &c, 60, 0, 0, 0.0f, P[q]);
                for (zc[q] = 0, j = nn / 2u; j + 1u < nn; j++)
                    zc[q] += (grv_rc[j] < 0.0f) != (grv_rc[j + 1u] < 0.0f);
            }
            printf("  pitch: TEXTURE room zero crossings %u at 0, %u at +12, %u at -12\n", zc[0], zc[1], zc[2]);
            CHECK(zc[1] > zc[0] * 11u / 10u && zc[2] * 11u / 10u < zc[0]);
        }
    }
    {   /* KIT: a low tom's mode (after its pitch drop) the same at every rate */
        double f[ENGINE_RATES], ft = (double)params_phys(&KIT_TABLES[DRUM_LTOM][0], KIT_TABLES[DRUM_LTOM][0].def);
        rdefaults(&c, KIT_TABLES[DRUM_LTOM], KIT_PARAMS, PID_DRUM);
        c.p[KP_MODEL & 127u] = DRUM_LTOM;
        c.p[PID_DRUM + 1] = 127;      /* the longest DECAY: a held mode to measure */
        c.p[PID_DRUM + 7] = 0;        /* no VARY: every hit the same */
        for (r = 0; r < ENGINE_RATES; r++)
            f[r] = pitch_at(ENG_KIT, &c, 0, r, ft, 1);
        CHECK(fabs(cents_of(f[1], f[0])) < 1.0 && fabs(cents_of(f[2], f[0])) < 1.0);
        CHECK(fabs(cents_of(f[0], ft)) < 20.0);
        printf("  rate: KIT low tom %.1f Hz: 22 kHz %+.2f, 11 kHz %+.2f cents\n", f[0], cents_of(f[1], f[0]),
               cents_of(f[2], f[0]));
        {   /* the track's tuning on the sound's own (at the hit): +5.25 and -7 semitones, at every rate */
            double w = 0.0;
            for (r = 0; r < ENGINE_RATES; r++) {
                double up = f[r] * pow(2.0, 5.25 / 12.0), dn = f[r] * pow(2.0, -7.0 / 12.0);
                double a = cents_of(pitch_at_p(ENG_KIT, &c, 0, r, up, 1, 5.25f, 5.25f), up);
                double b = cents_of(pitch_at_p(ENG_KIT, &c, 0, r, dn, 1, -7.0f, -7.0f), dn);
                CHECK(fabs(a) < 10.0 && fabs(b) < 10.0);   /* (the drop under the mode: a few cents) */
                w = fabs(a) > w ? fabs(a) : w;
                w = fabs(b) > w ? fabs(b) : w;
            }
            printf("  pitch: KIT low tom +5.25 / -7 at 44 / 22 / 11 kHz: worst %.2f cents\n", w);
        }
    }
    {   /* the newer families (tests/unit/test_kit_families.c holds their levels and lengths at each rate): a tonal
         * model each, its sweep and its strike off, the longest DECAY: in tune at 44 / 22 / 11 kHz */
        static const struct { uint32_t m; int32_t set[3][2]; const char *name; } K[] = {
            {DRUM_THUD, {{2, 0}, {4, 0}, {5, 0}}, "ANALOG THUD"},     /* RAMP, DAMP, CLICK */
            {DRUM_BEND, {{2, 0}, {4, 0}, {6, 0}}, "FM DRUM BEND"},    /* PITCH, FM, CLICK */
            {DRUM_SKIN, {{2, 0}, {5, 0}, {6, 0}}, "MODAL SKIN"},      /* TENS, STRIKE, MODE2 */
            {DRUM_LASER, {{2, 0}, {5, 0}, {7, 0}}, "FX LASER"},       /* DIVE, TONE (a sine), TICK */
            {DRUM_PUCK, {{2, 0}, {5, 0}, {7, 0}}, "CIRCUIT PUCK"},    /* PITCH, CLICK, DRIVE */
            {DRUM_SWOOP, {{2, 0}, {4, 0}, {5, 0}}, "CIRCUIT SWOOP"},  /* PITCH, STICK, RING */
        };
        uint32_t k, j;
        for (k = 0; k < sizeof K / sizeof K[0]; k++) {
            double f[ENGINE_RATES], ft = (double)params_phys(&KIT_TABLES[K[k].m][0], KIT_TABLES[K[k].m][0].def);
            rdefaults(&c, KIT_TABLES[K[k].m], KIT_PARAMS, PID_DRUM);
            c.p[KP_MODEL & 127u] = (int32_t)K[k].m;
            c.p[PID_DRUM + 1] = 127;
            for (j = 0; j < 3u; j++)
                c.p[PID_DRUM + (uint32_t)K[k].set[j][0]] = K[k].set[j][1];
            for (r = 0; r < ENGINE_RATES; r++)
                f[r] = pitch_at(ENG_KIT, &c, 0, r, ft, 1);
            CHECK(fabs(cents_of(f[1], f[0])) < 1.0 && fabs(cents_of(f[2], f[0])) < 1.0);
            CHECK(fabs(cents_of(f[0], ft)) < 20.0);
            printf("  rate: KIT %-12s %.1f Hz: 22 kHz %+.2f, 11 kHz %+.2f cents\n", K[k].name, f[0],
                   cents_of(f[1], f[0]), cents_of(f[2], f[0]));
        }
    }
}

/* ------------------------------------------------------------ the machine --- */
#define MCAP 16384u
static float grv_mt[MCAP];            /* a track's buffer (its voices, before the inserts), block by block */

static void mset(uint32_t t, uint32_t pid, int32_t v) { project_set_base(&F_prj, t, 0, pid, v); }

/* run blocks, keeping track t's buffer from frame `from` on */
static void mrun(uint32_t t, uint32_t blocks, uint32_t *pos)
{
    static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
    uint32_t b, i;
    for (b = 0; b < blocks; b++) {
        core_render(&F_core, L, R, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK && *pos < MCAP; i++)
            grv_mt[(*pos)++] = F_core.mix.buf->trk[t][i];
    }
}

/* a VA voice on track 4 at a RATE / GRIT: ATK about 30 ms, full sustain, REL about 100 ms, held 200 ms */
static void env_times(int32_t rate, double *t_att, double *t_rel)
{
    uint32_t pos = 0, i, on = 0;
    float pk = 0.0f;
    fx_reset();
    mset(3, PID_ENGINE + VA_MIX, 0);
    mset(3, PID_ENGINE + VA_WAVE1, VA_SINE);
    mset(3, PID_AENV + CH_ATK, 52);
    mset(3, PID_AENV + CH_REL, 59);
    mset(3, PID_RATE, rate);
    seq_live(&F_core.seq, 3, 3, 69, 127);
    mrun(3, 35, &pos);                /* 203 ms */
    seq_live(&F_core.seq, 3, 3, 69, 0);
    mrun(3, 40, &pos);
    for (i = 0; i < pos; i++)
        pk = fabsf(grv_mt[i]) > pk ? fabsf(grv_mt[i]) : pk;
    *t_att = *t_rel = 0.0;
    for (i = 0; i + 64u < pos; i += 16u) {   /* each 64-frame window's peak: the envelope */
        float w = 0.0f;
        uint32_t j;
        for (j = 0; j < 64u; j++)
            w = fabsf(grv_mt[i + j]) > w ? fabsf(grv_mt[i + j]) : w;
        if (!on && w >= 0.9f * pk) {
            *t_att = (double)i / (double)GROOVE_SR;
            on = 1;
        }
        if (i > 35u * GROOVE_BLOCK && *t_rel == 0.0 && w < 0.1f * pk)
            *t_rel = (double)i / (double)GROOVE_SR - 35.0 * GROOVE_BLOCK / (double)GROOVE_SR;
    }
}

static void test_env(void)
{
    double a[3], r[3];
    uint32_t k;
    for (k = 0; k < 3u; k++)
        env_times((int32_t)(TRATE_44 + k), &a[k], &r[k]);
    printf("  rate: AMP ENV attack to 90 %% %.1f / %.1f / %.1f ms, release to 10 %% %.1f / %.1f / %.1f ms\n",
           a[0] * 1e3, a[1] * 1e3, a[2] * 1e3, r[0] * 1e3, r[1] * 1e3, r[2] * 1e3);
    CHECK(a[0] > 0.015 && r[0] > 0.05);
    for (k = 1; k < 3u; k++) {        /* within a window step and the interpolator's delay (0.6 ms) */
        CHECK(fabs(a[k] - a[0]) < 0.0015);
        CHECK(fabs(r[k] - r[0]) < 0.0015);
    }
}

/* the level (dB) of frequency hz in grv_mt[at .. at + n) (Goertzel, a Hann window) */
static double level_db(uint32_t at, uint32_t n, double hz)
{
    double w = 2.0 * 3.14159265358979 * hz / (double)GROOVE_SR, c = 2.0 * cos(w), s1 = 0.0, s2 = 0.0, p;
    uint32_t i;
    for (i = 0; i < n; i++) {
        double h = 0.5 - 0.5 * cos(2.0 * 3.14159265358979 * (double)i / (double)n);
        double s = (double)grv_mt[at + i] * h + c * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    p = s1 * s1 + s2 * s2 - c * s1 * s2;
    return 10.0 * log10(p + 1e-30);
}

/* a VA sine at note at RATE rate, GRIT grit: the image's level under the tone (dB) at 22.05 / 11.03 kHz minus it */
static double image_db(uint32_t note, int32_t rate, int32_t grit)
{
    uint32_t pos = 0;
    double f = 440.0 * pow(2.0, ((double)note - 69.0) / 12.0), fl = (double)GROOVE_SR / (rate == TRATE_22 ? 2.0 : 4.0);
    fx_reset();
    mset(3, PID_ENGINE + VA_MIX, 0);
    mset(3, PID_ENGINE + VA_WAVE1, VA_SINE);
    mset(3, PID_RATE, rate);
    mset(3, PID_GRIT, grit);
    seq_live(&F_core.seq, 3, 3, note, 127);
    mrun(3, 60, &pos);
    return level_db(4096, 8192, fl - f) - level_db(4096, 8192, f);
}

static void test_images(void)
{
    double c22 = image_db(95, TRATE_22, TGRIT_CLEAN), g22 = image_db(95, TRATE_22, TGRIT_GRIT);
    double c11 = image_db(83, TRATE_11, TGRIT_CLEAN), g11 = image_db(83, TRATE_11, TGRIT_GRIT);
    printf("  rate: the first image under the tone: 22 kHz CLEAN %.1f dB, GRIT %.1f dB; 11 kHz CLEAN %.1f, GRIT %.1f\n",
           c22, g22, c11, g11);
    CHECK(c22 < -40.0 && c11 < -40.0);    /* the halfbands: far down */
    CHECK(g22 > -30.0 && g11 > -30.0);    /* sample repeat: the images are the point */
    CHECK(c22 < g22 - 20.0 && c11 < g11 - 20.0);
}

/* the CPU estimate: a lowered voice at its rate's share */
static void test_cost(void)
{
    uint32_t pm[3], k, i, t0 = 0, va;
    for (k = 0; k < 3u; k++) {
        static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
        fx_reset();
        mset(2, PID_RATE, (int32_t)(TRATE_44 + k));
        if (!k)
            t0 = vpool_voice_pm(&F_core.seq, 2, 2, ENG_KEYS);   /* (the tine's: voice/cost_tables.h) */
        CHECK(t0 > 0u && vpool_voice_pm(&F_core.seq, 2, 2, ENG_KEYS) == (k ? (t0 * VPOOL_RATE_PCT[ENG_KEYS][k] + 50u) / 100u : t0));
        for (i = 0; i < 4u; i++)
            seq_live(&F_core.seq, 2, 2, 48u + 5u * i, 100);
        core_render(&F_core, L, R, GROOVE_BLOCK);
        core_render(&F_core, L, R, GROOVE_BLOCK);
        pm[k] = vpool_cpu_pm(&F_core.vp);
    }
    printf("  rate: 4 KEYS voices estimated at %u / %u / %u per mille\n", pm[0], pm[1], pm[2]);
    CHECK(pm[0] == 4u * t0 && pm[1] == 4u * ((t0 * VPOOL_RATE_PCT[ENG_KEYS][1] + 50u) / 100u) + VPOOL_SET_PM[1]);
    CHECK(pm[1] < pm[0] && pm[2] < pm[1]);
    /* the project's RATE reaches a track at GLOBAL; it is a ceiling (0.2.4, r10): a track at 44K plays at the
     * project's 11K, one at 11K stays 11K under a 44K project, 22K under a 22K one */
    fx_reset();
    va = vpool_voice_pm(&F_core.seq, 3, 3, ENG_VA);
    F_prj.lofi.rate = LR_11;
    CHECK(vpool_voice_pm(&F_core.seq, 3, 3, ENG_VA) < va / 2u && vpool_rate(&F_core.seq, 3, 3, 0) == 2u);
    mset(3, PID_RATE, TRATE_44);
    CHECK(vpool_rate(&F_core.seq, 3, 3, 0) == 2u && vpool_voice_pm(&F_core.seq, 3, 3, ENG_VA) < va / 2u);
    F_prj.lofi.rate = LR_44;
    CHECK(vpool_rate(&F_core.seq, 3, 3, 0) == 0u && vpool_voice_pm(&F_core.seq, 3, 3, ENG_VA) == va);
    mset(3, PID_RATE, TRATE_22);
    CHECK(vpool_rate(&F_core.seq, 3, 3, 0) == 1u);
    F_prj.lofi.rate = LR_22;
    CHECK(vpool_rate(&F_core.seq, 3, 3, 0) == 1u);
    mset(3, PID_RATE, TRATE_11);
    CHECK(vpool_rate(&F_core.seq, 3, 3, 0) == 2u);
    mset(3, PID_RATE, TRATE_GLOBAL);
    CHECK(vpool_rate(&F_core.seq, 3, 3, 0) == 1u);
}

/* Model selection, admission and the triggered voice must agree at each rate, including choked hats. */
static void test_kit_cost(void)
{
    static const uint8_t full[DRUM_COUNT] = CT_KIT_PM;
    static const uint8_t low[ENGINE_RATES - 1][DRUM_COUNT] = CT_KIT_LOW_PM;
    uint32_t sh, model, i;
    for (sh = 0; sh < ENGINE_RATES; sh++)
        for (model = 0; model < DRUM_COUNT; model++) {
            uint32_t lane, expected = sh ? low[sh - 1u][model] : full[model];
            fx_reset();
            project_reset_sound(&F_prj, 0, 0, model);
            F_prj.lofi.rate = (uint8_t)sh;
            lane = project_lane0(&F_prj, 0);
            CHECK(expected && vpool_voice_pm(&F_core.seq, 0, lane, ENG_KIT) == expected);
            CHECK(vpool_note_pm(&F_core.vp, 0, lane, ENG_KIT) == expected);
            vpool_note_on(&F_core.vp, 0, lane, 0, 110, 0);
            for (i = 0; i < GROOVE_VOICES && !F_core.vp.v[i].on; i++)
                ;
            CHECK(i < GROOVE_VOICES && F_core.vp.v[i].model == model && F_core.vp.v[i].cpm == expected);
        }
}

/* a kit at 22 kHz CLEAN with a panned sound and sends, then GRIT, then back: finite, stereo, and silent at the end */
static void test_kit_lowered(void)
{
    static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
    uint32_t b, k, i, bad = 0;
    float pk = 0.0f, tail = 0.0f, side = 0.0f;
    fx_reset();
    project_set_base(&F_prj, 0, 3, KP_PAN, 40);
    project_set_base(&F_prj, 0, 3, KP_SEND_A, 60);
    project_set_base(&F_prj, 0, 1, KP_SEND_B, 80);
    for (k = 0; k < 3u; k++) {
        mset(0, PID_RATE, k == 2u ? TRATE_11 : TRATE_22);
        mset(0, PID_GRIT, k == 1u ? TGRIT_GRIT : TGRIT_CLEAN);
        for (b = 0; b < 60u; b++) {
            uint32_t l0 = project_lane0(&F_prj, 0);
            if (b % 15u == 0u)
                for (i = 0; i < 5u; i++) {
                    seq_live(&F_core.seq, 0, l0 + i, i, 0);
                    seq_live(&F_core.seq, 0, l0 + i, i, 110);
                }
            core_render(&F_core, L, R, GROOVE_BLOCK);
            for (i = 0; i < GROOVE_BLOCK; i++) {
                bad |= L[i] != L[i] || R[i] != R[i];
                pk = fabsf(L[i]) > pk ? fabsf(L[i]) : pk;
                side = fabsf(L[i] - R[i]) > side ? fabsf(L[i] - R[i]) : side;
            }
        }
    }
    for (b = 0; b < 800u; b++)        /* 4.6 s: the hits and the sends' tails end */
        core_render(&F_core, L, R, GROOVE_BLOCK);
    for (i = 0; i < GROOVE_BLOCK; i++)
        tail = fabsf(F_core.mix.buf->trk[0][i]) > tail ? fabsf(F_core.mix.buf->trk[0][i]) : tail;
    CHECK(!bad && pk > 0.05f && pk <= 1.0f && side > 0.01f);
    CHECK(tail == 0.0f || !(F_core.mix.bus.used & 1u));
    for (k = 0; k < ENGINE_RATES - 1u; k++)
        CHECK(F_core.vp.set[0][k].live == 0u);
}

/* the widened knobs' ends (0.2.23) with the track's tuning at its ends (PITCH +-24, FINE: +-25 semitones; an LFO on
 * PITCH sweeps within that), every engine knob and every drum knob at its min and its max, a low and a high note,
 * at 44 / 22 / 11 kHz: finite, no denormal, no blow-up (a drum stays under full scale) */
static uint32_t wide_bad(uint32_t total, float cap)
{
    uint32_t i, bad = 0;
    for (i = 0; i < total; i++) {
        float a = fabsf(grv_rc[i]);
        bad |= grv_rc[i] != grv_rc[i] || a >= cap || (a > 0.0f && a < 1.17549435e-38f);
    }
    return bad;
}

static void test_wide_edges(void)
{
    static const float P[2][2] = {{25.0f, 25.0f}, {-25.0f, 25.0f}};   /* at the note-on, then under the held note */
    static const uint8_t NOTE[2] = {120, 24};
    uint32_t e, i, k, r, j, fails = 0, runs = 0;
    rctx_t c;
    fx_reset();
    for (e = 0; e < ENG_COUNT; e++) {
        param_sel_t sel = {(uint8_t)e, 0, {0, 0}};
        if (e == ENG_KIT || e == ENG_MIDI)
            continue;
        for (i = 0; i < 16u; i++) {
            const param_def_t *d = params_def(&sel, PID_ENGINE + i);
            if (!d)
                continue;
            for (k = 0; k < 2u; k++)
                for (r = 0; r < ENGINE_RATES; r++)
                    for (j = 0; j < 2u; j++) {
                        uint32_t q, tot;
                        for (q = 0; q < PID_COUNT; q++)
                            c.p[q] = 0;
                        for (q = 0; q < 16u; q++) {
                            const param_def_t *dq = params_def(&sel, PID_ENGINE + q);
                            c.p[PID_ENGINE + q] = dq ? (int16_t)dq->def : 0;
                        }
                        c.p[PID_ENGINE + i] = (int16_t)(k ? d->max : d->min);
                        tot = rrender_p(e, &c, NOTE[j], r, 0, P[j][0], P[j][1]);
                        runs++;
                        if (wide_bad(tot, 16.0f)) {
                            fails++;
                            printf("  rate: wide %s %s=%d at %u, note %u: bad or blown up\n", engine_ops(e)->name,
                                   d->name, (int)c.p[PID_ENGINE + i], (unsigned)r, (unsigned)NOTE[j]);
                        }
                    }
        }
    }
    for (e = 0; e < DRUM_COUNT; e++)  /* (TUNE at its default, its top, its bottom: under each other knob's ends) */
        for (i = 0; i < KIT_PARAMS * 3u; i++)
            for (k = 0; k < 2u; k++)
                for (r = 0; r < ENGINE_RATES; r++) {
                    uint32_t tot;
                    rdefaults(&c, KIT_TABLES[e], KIT_PARAMS, PID_DRUM);
                    c.p[KP_MODEL & 127u] = (int16_t)e;
                    if (i >= KIT_PARAMS)
                        c.p[PID_DRUM] = (int16_t)(i >= 2u * KIT_PARAMS ? KIT_TABLES[e][0].min : KIT_TABLES[e][0].max);
                    c.p[PID_DRUM + i % KIT_PARAMS] = (int16_t)(k ? KIT_TABLES[e][i % KIT_PARAMS].max
                                                                 : KIT_TABLES[e][i % KIT_PARAMS].min);
                    tot = rrender_p(ENG_KIT, &c, 60, r, 1, 25.0f, 25.0f);
                    runs++;
                    if (wide_bad(tot, 1.0f)) {
                        fails++;
                        printf("  rate: wide KIT %s TUNE=%d %s=%d at %u: bad or over full scale\n", DRUM_NAMES[e],
                               (int)c.p[PID_DRUM], KIT_TABLES[e][i % KIT_PARAMS].name,
                               (int)c.p[PID_DRUM + i % KIT_PARAMS], (unsigned)r);
                    }
                }
    printf("  rate: wide ends at PITCH +-25: %u renders, %u bad\n", (unsigned)runs, (unsigned)fails);
    CHECK(fails == 0);
}

/* Charge the voice that actually started, including a live lock and the
 * fractional LFO offset on it. A faster request must never escape the ceiling. */
static void test_admission_rate(void)
{
    uint32_t global, rate, mode, i;
    for (global = 0; global < ENGINE_RATES; global++)
        for (rate = 0; rate < TRATE_N; rate++)
            for (mode = 0; mode < 3; mode++) {
                vpool_t *p = &F_core.vp;
                uint32_t sh = rate ? rate - TRATE_44 : global, pm, found = 0;
                fx_reset();
                F_prj.lofi.rate = (uint8_t)global;
                mset(3, PID_RATE, (int32_t)(mode ? TRATE_GLOBAL : rate));
                if (mode) {
                    F_core.seq.nact[3] = 1;
                    F_core.seq.act[3][0] = (uint16_t)(PID_RATE << 9 | rate);
                }
                if (mode == 2) {
                    float l[1], r[1];
                    mset(3, PID_LFO1 + CH_DEST, PID_RATE);
                    mset(3, PID_LFO1 + CH_SHAPE, LFO_SQUARE);
                    mset(3, PID_LFO1 + CH_DEPTH, rate == TRATE_11 ? -63 : 100);
                    core_render(&F_core, l, r, 1);   /* one real LFO tick before the note */
                    CHECK(p->mod[3][0].on);
                    sh = rate == TRATE_11 ? LR_44 : LR_11;
                }
                pm = vpool_note_pm(p, 3, 3, ENG_VA);
                vpool_note_on(p, 3, 3, 60, 100, 0);
                for (i = 0; i < GROOVE_VOICES; i++)
                    if (p->v[i].on) {
                        CHECK(p->v[i].rsh == (sh > global ? sh : global));
                        CHECK(p->v[i].cpm == pm);
                        found++;
                    }
                CHECK(found == 1);
            }
}

void test_rate(void)
{
    test_admission_rate();
    test_wide_edges();
    test_tune();
    test_env();
    test_images();
    test_cost();
    test_kit_cost();
    test_kit_lowered();
}
