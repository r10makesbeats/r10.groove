/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The FX (app/src/fx): every insert type at every parameter's ends and in random mixes stays finite, denormal-free
 * and bounded, and goes quiet after its input; the delay lands on its division at a known tempo and its feedback
 * never runs away; the compressor takes the expected gain off a steady tone; the limiter never passes its ceiling;
 * the EQ and the DJ filter move the right way; CRUSH reduces the bit depth; every punch-in FX engages and releases
 * without a click; a slot's type change does not click. Register it in t.h and test_main.c: test_fx. */
#include <math.h>
#include "t.h"
#include "fx/fx.h"
#include "groove.h"
#include "fastmath.h"

void test_fx(void);

#define N 256u
#define SECS(s) ((uint32_t)((s) * GROOVE_SR))
static float grv_tl[N], grv_tr[N];
static int16_t grv_tmem[2][FXI_MEM_BYTES / 2u];
static uint8_t grv_tdly[FXD_MEM_BYTES];
static int16_t grv_trev[FXR_MEM_BYTES / 2u];
static uint8_t grv_tcap[FXP_MEM_BYTES];
static fxi_t grv_ti;
static fxd_t grv_td;
static fxr_t grv_tr_;
static fxm_t grv_tm;
static fxp_t grv_tp;
static uint32_t grv_trng = 12345u;

static float tnoise(void)
{
    grv_trng = grv_trng * 1664525u + 1013904223u;
    return (float)(int32_t)grv_trng * (1.0f / 2147483648.0f);
}
static int bad(float x) { return !(x == x) || x > 1e30f || x < -1e30f || (x != 0.0f && fm_fabsf(x) < 1.1754944e-38f); }

typedef struct { float peak; int bad; } tstat_t;
static void tacc(tstat_t *s, const float *l, const float *r, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        if (bad(l[i]) || bad(r[i]))
            s->bad = 1;
        s->peak = fm_maxf(s->peak, fm_maxf(fm_fabsf(l[i]), fm_fabsf(r[i])));
    }
}

/* a test signal: a 55 Hz bass tone, a decaying noise hit every 1/8 at 120 BPM, louder than full scale at times */
static uint32_t grv_tph;
static void tsig(float *l, float *r, uint32_t n, float amp)
{
    uint32_t i;
    for (i = 0; i < n; i++, grv_tph++) {
        float ph = (float)(grv_tph % 11029u) / 11029.0f, e = fm_expf(-ph * 30.0f), b;
        b = 0.5f * fm_sin_turns((float)(grv_tph % 802u) / 802.0f);
        l[i] = amp * (b + e * tnoise());
        r[i] = amp * (b + e * tnoise());
    }
}

/* run an insert over loud input then a long silence: finite, bounded, quiet at the end */
static int grv_tmono;                 /* run_insert on the mono path */
static void run_insert(uint32_t type, const float *vals, float bound, int *ok)
{
    tstat_t s = {0.0f, 0};
    uint32_t b, i;
    float tail = 0.0f;
    fxi_type(&grv_ti, type);
    for (i = 0; i + 1u < FXI_COUNT[type]; i++)
        fxi_set(&grv_ti, i, vals[i]);
    for (b = 0; b < 80u; b++) {
        tsig(grv_tl, grv_tr, N, 1.5f);
        if (type == FX_DUCK && b % 8u == 0u)
            fxi_duck_hit(&grv_ti, 17u);
        if (type == FX_DUCK)
            fxi_duck_key(&grv_ti, grv_tl);
        if (grv_tmono) {
            fxi_process_mono(&grv_ti, grv_tl, N);
            for (i = 0; i < N; i++)
                grv_tr[i] = 0.0f;
        } else {
            fxi_process(&grv_ti, grv_tl, grv_tr, N);
        }
        tacc(&s, grv_tl, grv_tr, N);
    }
    for (b = 0; b < 600u; b++) {      /* 3.5 s of silence */
        for (i = 0; i < N; i++)
            grv_tl[i] = grv_tr[i] = 0.0f;
        if (grv_tmono)
            fxi_process_mono(&grv_ti, grv_tl, N);
        else
            fxi_process(&grv_ti, grv_tl, grv_tr, N);
        tacc(&s, grv_tl, grv_tr, N);
        if (b >= 590u)
            for (i = 0; i < N; i++)
                tail = fm_maxf(tail, fm_maxf(fm_fabsf(grv_tl[i]), fm_fabsf(grv_tr[i])));
    }
    /* VINYL and TAPE make their own noise (crackle, hiss, rumble): quiet means under -4 dBFS peak for them */
    if (s.bad || s.peak > bound || tail > ((type == FX_VINYL || type == FX_TAPE) ? 0.6f : 1e-4f)) {
        if (*ok)
            printf("     insert %u: bad %d peak %.2f tail %.6f\n", (unsigned)type, s.bad, (double)s.peak,
                   (double)tail);
        *ok = 0;
    }
}

static void t_inserts(void)
{
    uint32_t t, i, j, k, mono;
    int ok = 1;
    fxi_init(&grv_ti, grv_tmem[0], FXI_MEM_BYTES);
    for (mono = 0; mono < 2u; mono++)
    for (t = 1; t < FX_INSERT_COUNT; t++) {
        const param_def_t *d = FXI_PARAMS[t];
        uint32_t np = FXI_COUNT[t] - 1u;
        float v[FXI_NPARAMS];
        grv_tmono = (int)mono;
        for (k = 0; k < 2u; k++) {    /* all at min, all at max */
            for (i = 0; i < np; i++)
                v[i] = (float)(k ? d[1 + i].max : d[1 + i].min);
            run_insert(t, v, 48.0f, &ok);
        }
        for (j = 0; j < np; j++)      /* each one at its ends, the others at their defaults */
            for (k = 0; k < 2u; k++) {
                for (i = 0; i < np; i++)
                    v[i] = (float)d[1 + i].def;
                v[j] = (float)(k ? d[1 + j].max : d[1 + j].min);
                run_insert(t, v, 48.0f, &ok);
            }
        for (k = 0; k < 12u; k++) {   /* random mixes */
            for (i = 0; i < np; i++) {
                float u = 0.5f + 0.5f * tnoise();
                v[i] = (float)d[1 + i].min + u * (float)(d[1 + i].max - d[1 + i].min);
            }
            run_insert(t, v, 48.0f, &ok);
        }
    }
    grv_tmono = 0;
    CHECK(ok);
}

/* the mono path is the stereo path's left side for a mono input (the deterministic types), and the cost meter
 * reads 0 at the neutral settings */
static void t_mono(void)
{
    static const uint8_t T[7] = {FX_SAT, FX_CLIP, FX_COMP, FX_EQ3, FX_DJFILTER, FX_CRUSH, FX_DUCK};
    static fxi_t a, b;
    uint32_t k, i, blk, j;
    float worst = 0.0f, m[N];
    for (k = 0; k < 7u; k++) {
        fxi_init(&a, grv_tmem[0], FXI_MEM_BYTES);
        fxi_init(&b, grv_tmem[1], FXI_MEM_BYTES);
        fxi_type(&a, T[k]);
        fxi_type(&b, T[k]);
        for (i = 0; i + 1u < FXI_COUNT[T[k]]; i++) {   /* away from the defaults, both alike */
            const param_def_t *d = &FXI_PARAMS[T[k]][1u + i];
            float v = (float)d->min + 0.7f * (float)(d->max - d->min);
            if (!(d->flags & PF_NOLOCK)) {
                fxi_set(&a, i, v);
                fxi_set(&b, i, v);
            }
        }
        for (blk = 0; blk < 40u; blk++) {
            tsig(grv_tl, grv_tr, N, 0.8f);
            for (i = 0; i < N; i++)
                grv_tr[i] = grv_tl[i], m[i] = grv_tl[i];
            if (blk % 9u == 0u) {
                fxi_duck_hit(&a, 5);
                fxi_duck_hit(&b, 5);
            }
            fxi_process(&a, grv_tl, grv_tr, N);
            fxi_process_mono(&b, m, N);
            for (j = 0; j < N; j++)
                worst = fm_maxf(worst, fm_fabsf(m[j] - grv_tl[j]));
        }
    }
    CHECK(worst < 1e-5f);
    if (worst >= 1e-5f)
        printf("     mono vs stereo: %.7f\n", (double)worst);
    CHECK(fx_cost_est(FX_NONE) == 0u && fx_cost_est(FX_TAPE) > 0u);
    fxi_type(&a, FX_DJFILTER);
    CHECK(fxi_cost_pm(&a, 0) == 0u);
    fxi_set(&a, DJ_FILTER, -40);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) > 0u && fxi_cost_pm(&a, 1) > fxi_cost_pm(&a, 0));
    fxi_type(&a, FX_EQ3);
    CHECK(fxi_cost_pm(&a, 0) == 0u);
    fxi_set(&a, EQ_LOW, 6);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) > 0u);
    fxi_type(&a, FX_SAT);
    fxi_set(&a, SAT_MIX, 0);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) == 0u);
    fxi_type(&a, FX_CHORUS);
    CHECK(fxi_widens(&a) && fxi_cost_pm(&a, 1) > fxi_cost_pm(&a, 0));
}

/* a sine's steady gain through an insert (dB), after 0.3 s */
static float tgain(uint32_t type, const float *vals, uint32_t nv, float hz, float amp)
{
    uint32_t b, i;
    double si = 0.0, so = 0.0;
    float ph = 0.0f;
    fxi_type(&grv_ti, type);
    for (i = 0; i < nv; i++)
        fxi_set(&grv_ti, i, vals[i]);
    for (b = 0; b < 120u; b++) {
        float in[N];
        for (i = 0; i < N; i++) {
            in[i] = grv_tl[i] = grv_tr[i] = amp * fm_sin_turns(ph);
            ph += hz / GROOVE_SR;
            if (ph >= 1.0f)
                ph -= 1.0f;
        }
        fxi_process(&grv_ti, grv_tl, grv_tr, N);
        if (b >= 50u)
            for (i = 0; i < N; i++) {
                si += (double)(in[i] * in[i]);
                so += (double)(grv_tl[i] * grv_tl[i]);
            }
    }
    return 3.0103f * fm_log2f((float)(so / (si + 1e-30))) * 1.0f;   /* 10 log10 = 3.0103 log2 */
}

static void t_eq_dj_comp_crush(void)
{
    float v[FXI_NPARAMS];
    float g;
    uint32_t i, b;
    /* EQ3: LOW +12 lifts 50 Hz, leaves 5 kHz; HIGH -12 cuts 12 kHz; MID +12 at 1 kHz is +12 there */
    v[EQ_LOW] = 12, v[EQ_LFREQ] = 40, v[EQ_MID] = 0, v[EQ_MFREQ] = 50, v[EQ_MQ] = 40, v[EQ_HIGH] = 0, v[EQ_HFREQ] = 50;
    CHECK(tgain(FX_EQ3, v, EQ_N, 50.0f, 0.2f) > 9.0f);
    CHECK(fm_fabsf(tgain(FX_EQ3, v, EQ_N, 5000.0f, 0.2f)) < 1.0f);
    v[EQ_LOW] = 0, v[EQ_HIGH] = -12;
    CHECK(tgain(FX_EQ3, v, EQ_N, 12000.0f, 0.2f) < -9.0f);
    CHECK(fm_fabsf(tgain(FX_EQ3, v, EQ_N, 200.0f, 0.2f)) < 1.0f);
    v[EQ_HIGH] = 0, v[EQ_MID] = 12;
    g = tgain(FX_EQ3, v, EQ_N, 1000.0f, 0.2f);   /* MFREQ 50 of 100..8000 exp: 894 Hz */
    CHECK(g > 10.5f && g < 12.5f);
    /* DJ FILTER: left low-passes, right high-passes */
    v[DJ_FILTER] = -70, v[DJ_RESO] = 0;
    CHECK(tgain(FX_DJFILTER, v, DJ_N, 6000.0f, 0.2f) < -20.0f);
    CHECK(fm_fabsf(tgain(FX_DJFILTER, v, DJ_N, 60.0f, 0.2f)) < 1.5f);
    v[DJ_FILTER] = 70;
    CHECK(tgain(FX_DJFILTER, v, DJ_N, 60.0f, 0.2f) < -20.0f);
    CHECK(fm_fabsf(tgain(FX_DJFILTER, v, DJ_N, 12000.0f, 0.2f)) < 1.5f);
    v[DJ_RESO] = 100;                 /* full resonance: the input drops ~5 dB so the peak stays bounded */
    g = tgain(FX_DJFILTER, v, DJ_N, 12000.0f, 0.2f);
    CHECK(g > -6.0f && g < -3.0f);
    v[DJ_FILTER] = 0;
    CHECK(fm_fabsf(tgain(FX_DJFILTER, v, DJ_N, 1000.0f, 0.2f)) < 0.01f);   /* the middle is dry */
    /* COMP: -8 dB peaks over a -20 dB threshold at 4:1 come out 9 dB down (peak and RMS detection) */
    for (i = 0; i < 2u; i++) {
        v[COMP_THRESH] = -20, v[COMP_RATIO] = 4, v[COMP_ATTACK] = 0, v[COMP_RELEASE] = 50, v[COMP_MAKEUP] = 0;
        v[COMP_MIX] = 100, v[COMP_MODE] = i ? COMP_RMS : COMP_PEAK;
        g = tgain(FX_COMP, v, COMP_N, 1000.0f, 0.398f);
        CHECK(g < -8.0f && g > -10.0f);
        if (!(g < -8.0f && g > -10.0f))
            printf("     comp mode %u: %.2f dB\n", (unsigned)i, (double)g);
        g = tgain(FX_COMP, v, COMP_N, 1000.0f, 0.05f);   /* under the threshold: untouched */
        CHECK(fm_fabsf(g) < 0.3f);
    }
    /* CRUSH: 4 bits leave at most 2 x 8 + 1 levels, each a multiple of 1/8 */
    {
        float lv[64];
        uint32_t nl = 0, j, okq = 1;
        v[CR_BITS] = 4, v[CR_RATE] = 0, v[CR_MIX] = 100;
        fxi_type(&grv_ti, FX_CRUSH);
        for (i = 0; i < CR_N; i++)
            fxi_set(&grv_ti, i, v[i]);
        for (b = 0; b < 20u; b++) {
            tsig(grv_tl, grv_tr, N, 0.9f);
            fxi_process(&grv_ti, grv_tl, grv_tr, N);
            if (b < 8u)               /* (the type change's declick fades out first) */
                continue;
            for (i = 0; i < N; i++) {
                float x = grv_tl[i] * 8.0f;
                if (fm_fabsf(x - fm_floorf(x + 0.5f)) > 1e-5f) {
                    if (okq)
                        printf("     crush: %.6f (block %u)\n", (double)grv_tl[i], (unsigned)b);
                    okq = 0;
                }
                for (j = 0; j < nl && lv[j] != grv_tl[i]; j++)
                    ;
                if (j == nl && nl < 64u)
                    lv[nl++] = grv_tl[i];
            }
        }
        CHECK(okq);
        CHECK(nl <= 17u && nl >= 5u);
    }
}

/* a slot's type change does not click: SAT at full drive to NONE, and back, on a low tone */
static void t_type_switch(void)
{
    uint32_t b, i;
    float last = 0.0f, worst = 0.0f, ph = 0.0f;
    fxi_type(&grv_ti, FX_SAT);
    fxi_set(&grv_ti, SAT_DRIVE, 100);
    for (b = 0; b < 40u; b++) {
        if (b == 20u)
            fxi_type(&grv_ti, FX_NONE);
        if (b == 30u) {
            fxi_type(&grv_ti, FX_SAT);
            fxi_set(&grv_ti, SAT_DRIVE, 100);
        }
        for (i = 0; i < N; i++) {
            grv_tl[i] = grv_tr[i] = 0.3f * fm_sin_turns(ph);
            ph += 80.0f / GROOVE_SR;
        }
        fxi_process(&grv_ti, grv_tl, grv_tr, N);
        for (i = 0; i < N; i++) {
            if (b > 2u)
                worst = fm_maxf(worst, fm_fabsf(grv_tl[i] - last));
            last = grv_tl[i];
        }
    }
    CHECK(worst < 0.05f);
}

/* the delay: an impulse comes back at the division (1/8 at 120 BPM: 11,029.4 frames), PING's right side at 2T */
static void t_delay(void)
{
    float sp = 44117.647f * 60.0f / 120.0f / 4.0f;
    uint32_t b, i, at = 0, atr = 0, t = 0, mode;
    float pk = 0.0f, pkr = 0.0f;
    fxd_init(&grv_td, grv_tdly, FXD_MEM_BYTES);
    fxd_set(&grv_td, DLY_TIME, DLY_1_8);
    fxd_set(&grv_td, DLY_FDBK, 0);
    fxd_set(&grv_td, DLY_MOD, 0);
    fxd_set(&grv_td, DLY_HP, 0);
    fxd_set(&grv_td, DLY_LP, 100);
    fxd_set(&grv_td, DLY_MODE, DLY_PING);
    for (b = 0; b < 120u; b++) {
        for (i = 0; i < N; i++)
            grv_tl[i] = grv_tr[i] = (b == 2u && i == 10u) ? 1.0f : 0.0f;
        fxd_process(&grv_td, grv_tl, grv_tr, N, sp);
        for (i = 0; i < N; i++, t++) {
            if (fm_fabsf(grv_tl[i]) > pk)
                pk = fm_fabsf(grv_tl[i]), at = t;
            if (fm_fabsf(grv_tr[i]) > pkr)
                pkr = fm_fabsf(grv_tr[i]), atr = t;
        }
    }
    CHECK(fm_fabsf((float)at - (float)(2u * N + 10u) - 2.0f * sp) <= 2.0f);
    CHECK(fm_fabsf((float)atr - (float)(2u * N + 10u) - 4.0f * sp) <= 2.0f);
    if (fm_fabsf((float)at - (float)(2u * N + 10u) - 2.0f * sp) > 2.0f)
        printf("     delay: echo at %u, want %.1f\n", (unsigned)at, (double)(2.0f * sp + 522.0f));
    CHECK(pk > 0.2f);
    /* a division longer than the line halves: 1 BAR at 40 BPM is 6 s, it plays a power-of-two fraction of it */
    fxd_set(&grv_td, DLY_TIME, DLY_1_1);
    CHECK(fxd_time(&grv_td, 44117.647f * 60.0f / 40.0f / 4.0f) <= 2.0f * (float)FXD_SAMPLES / 2.0f + 1.0f);
    /* feedback at its top with every mode and LOFI: loud input never runs away, and it dies out after */
    for (mode = 0; mode < 3u; mode++) {
        tstat_t s = {0.0f, 0};
        float tail = 0.0f;
        fxd_reset(&grv_td);
        fxd_set(&grv_td, DLY_TIME, DLY_FREE);
        fxd_set(&grv_td, DLY_MS, 20);
        fxd_set(&grv_td, DLY_FDBK, 100);
        fxd_set(&grv_td, DLY_HP, 0);
        fxd_set(&grv_td, DLY_LP, 100);
        fxd_set(&grv_td, DLY_MODE, (float)mode);
        fxd_set(&grv_td, DLY_MOD, mode == 2u ? 100.0f : 0.0f);
        fxd_set(&grv_td, DLY_LOFI, mode == 1u ? 100.0f : 0.0f);
        for (b = 0; b < SECS(3.0f) / N; b++) {
            tsig(grv_tl, grv_tr, N, 1.0f);
            fxd_process(&grv_td, grv_tl, grv_tr, N, sp);
            tacc(&s, grv_tl, grv_tr, N);
        }
        for (b = 0; b < SECS(30.0f) / N; b++) {
            for (i = 0; i < N; i++)
                grv_tl[i] = grv_tr[i] = 0.0f;
            fxd_process(&grv_td, grv_tl, grv_tr, N, sp);
            tacc(&s, grv_tl, grv_tr, N);
            if (b > SECS(29.0f) / N)
                for (i = 0; i < N; i++)
                    tail = fm_maxf(tail, fm_fabsf(grv_tl[i]));
        }
        CHECK(!s.bad);
        CHECK(s.peak < 2.5f);
        CHECK(tail < 2e-3f);
        if (s.peak >= 2.5f || tail >= 2e-3f)
            printf("     delay mode %u: peak %.2f tail %.5f\n", (unsigned)mode, (double)s.peak, (double)tail);
    }
}

static void t_reverb(void)
{
    uint32_t k, b, i, p;
    int ok = 1;
    fxr_init(&grv_tr_, grv_trev, FXR_MEM_BYTES);
    for (k = 0; k < 14u; k++) {
        tstat_t s = {0.0f, 0};
        float tail = 0.0f;
        fxr_reset(&grv_tr_);
        for (p = 0; p < REV_N; p++) {
            float u = k < 2u ? (float)k : 0.5f + 0.5f * tnoise();
            fxr_set(&grv_tr_, p, (float)FXR_PARAMS[p].min + u * (float)(FXR_PARAMS[p].max - FXR_PARAMS[p].min));
        }
        for (b = 0; b < 200u; b++) {
            tsig(grv_tl, grv_tr, N, 1.5f);
            fxr_process(&grv_tr_, grv_tl, grv_tr, N);
            tacc(&s, grv_tl, grv_tr, N);
        }
        for (b = 0; b < SECS(40.0f) / N; b++) {   /* 12 s RT60: 40 s gets well under -100 dB */
            for (i = 0; i < N; i++)
                grv_tl[i] = grv_tr[i] = 0.0f;
            fxr_process(&grv_tr_, grv_tl, grv_tr, N);
            tacc(&s, grv_tl, grv_tr, N);
            if (b > SECS(39.0f) / N)
                for (i = 0; i < N; i++)
                    tail = fm_maxf(tail, fm_fabsf(grv_tl[i]));
        }
        if (s.bad || s.peak > 6.0f || tail > 1e-3f) {
            printf("     reverb %u: bad %d peak %.2f tail %.6f\n", (unsigned)k, s.bad, (double)s.peak, (double)tail);
            ok = 0;
        }
    }
    CHECK(ok);
}

static void t_master(void)
{
    uint32_t b, k;
    float ceil;
    int ok = 1;
    fxm_init(&grv_tm, grv_tmem[0], grv_tmem[1], FXI_MEM_BYTES);
    for (k = 0; k < 3u; k++) {        /* the default ceiling (-1 dB), -6 dB, and the hottest EQ / makeup */
        tstat_t s = {0.0f, 0};
        fxm_reset(&grv_tm);
        if (k == 1u)
            fxm_set(&grv_tm, MST_CEIL, -6);
        if (k == 2u) {
            fxm_set(&grv_tm, MST_CEIL, 0);
            fxm_set(&grv_tm, MST_LOW, 12);
            fxm_set(&grv_tm, MST_HIGH, 12);
            fxm_set(&grv_tm, MST_MAKEUP, 12);
            fxm_set(&grv_tm, MST_LREL, 0);
            fxi_type(&grv_tm.ins[0], FX_SAT);
        }
        ceil = fm_db2lin(k == 1u ? -6.0f : k == 2u ? 0.0f : -1.0f);
        for (b = 0; b < 400u; b++) {
            tsig(grv_tl, grv_tr, N, b & 16u ? 4.0f : 0.5f);
            fxm_process(&grv_tm, grv_tl, grv_tr, N);
            tacc(&s, grv_tl, grv_tr, N);
        }
        if (s.bad || s.peak > ceil + 1e-6f)
            ok = 0;
    }
    CHECK(ok);
    /* the glue COMP reduces a loud steady tone and reports it */
    fxm_reset(&grv_tm);
    for (b = 0; b < 100u; b++) {
        uint32_t i;
        for (i = 0; i < N; i++)
            grv_tl[i] = grv_tr[i] = 0.7f * fm_sin_turns((float)(b * N + i) * (200.0f / GROOVE_SR));
        fxm_process(&grv_tm, grv_tl, grv_tr, N);
    }
    CHECK(fxm_gr_db(&grv_tm) > 2.0f);
}

/* punch-in: each FX (all 32) on a 110 Hz tone, engaged mid-block and released 1.2 s later, at its defaults, every
 * value at its bottom and every value at its top: the transitions jump no more than the dry tone or the FX's own
 * steady sound does, nothing is NaN, the output stays bounded (|y| < 4: 12 dB over the dry's peak), and all of
 * them are silent again after */
static float grv_ppk;
static uint32_t grv_pjt;
static int punch_one(uint32_t id, const uint8_t *v, float sp, float *jt_o, float *js_o, float *jd_o)
{
    float ph = 0.0f, last = 0.0f, jt = 0.0f, js = 0.0f, jd = 0.0f, lastd = 0.0f;
    int nan = 0;
    uint32_t eng = SECS(0.3f), rel = SECS(1.5f), b, i, t;
    fxp_reset(&grv_tp);
    grv_tp.arm = 1u;                  /* (the layer open: SCRATCH and BACKSPIN have a pre-roll) */
    grv_ppk = 0.0f;
    for (b = 0, t = 0; b < SECS(id == FXP_SPINUP ? 5.0f : 3.0f) / N; b++) {   /* (SPIN-UP RELEASE: a bar on) */
        float dl[N];
        if (t <= eng && eng < t + N)
            fxp_engage(&grv_tp, id, v);
        if (t <= rel && rel < t + N)
            fxp_release(&grv_tp, id);
        for (i = 0; i < N; i++) {
            dl[i] = grv_tl[i] = grv_tr[i] = 0.5f * fm_sin_turns(ph);
            ph += 110.0f / GROOVE_SR;
            if (ph >= 1.0f)
                ph -= 1.0f;
        }
        fxp_process(&grv_tp, grv_tl, grv_tr, N, sp);
        {
            fxp_send_t so;            /* (the send punch-ins fade here: the mix's block start) */
            fxp_sends(&grv_tp, N, sp, &so);
        }
        for (i = 0; i < N; i++, t++) {
            float j = fm_fabsf(grv_tl[i] - last), d = fm_fabsf(dl[i] - lastd);
            uint32_t te = t - (t < eng ? t : eng), tr_ = t - (t < rel ? t : rel);
            if (bad(grv_tl[i]) || bad(grv_tr[i]))
                nan = 1;
            grv_ppk = fm_maxf(grv_ppk, fm_maxf(fm_fabsf(grv_tl[i]), fm_fabsf(grv_tr[i])));
            if (t > 2u) {
                jd = fm_maxf(jd, d);
                if ((t >= eng && te < SECS(0.05f)) || (t >= rel && tr_ < SECS(0.05f))) {
                    if (j > jt)
                        grv_pjt = t;
                    jt = fm_maxf(jt, j);
                } else if (t > eng + SECS(0.05f) && t < rel)
                    js = fm_maxf(js, j);
            }
            last = grv_tl[i];
            lastd = dl[i];
        }
    }
    grv_tp.arm = 0u;
    *jt_o = jt, *js_o = js, *jd_o = jd;
    return !nan && grv_ppk < 4.0f && jt <= 1.5f * fm_maxf(js, jd) + 0.01f;
}

static void t_punch(void)
{
    float sp = 44117.647f * 60.0f / 90.0f / 4.0f;
    uint32_t id, b, e, k, i;
    int ok = 1, quiet = 1;
    uint8_t v[FXP_NPAR];
    fxp_init(&grv_tp, grv_tcap, FXP_MEM_BYTES);
    for (id = 0; id < FXP_COUNT; id++)
        for (e = 0; e < 3u; e++) {    /* the defaults, every value at its bottom, at its top */
            float jt, js, jd;
            fxp_defaults(id, v);
            for (k = 0; e && k < FXP_NPAR; k++)
                v[k] = e == 1u ? 0u : (uint8_t)(FXP_PARAMS[id][k].max - FXP_PARAMS[id][k].min);
            if (!punch_one(id, v, sp, &jt, &js, &jd)) {
                printf("     punch %u (%s): transition %.4f (at %.3f s) steady %.4f dry %.4f peak %.3f\n",
                       (unsigned)id, e == 0u ? "defaults" : e == 1u ? "bottom" : "top", (double)jt,
                       (double)grv_pjt / (double)GROOVE_SR, (double)js, (double)jd, (double)grv_ppk);
                ok = 0;
            }
            if (fxp_sounding(&grv_tp)) {
                printf("     punch %u (%u): still sounding 1.5 s after its release\n", (unsigned)id, (unsigned)e);
                quiet = 0;
            }
        }
    CHECK(ok);
    CHECK(quiet);
    /* a value turned while it plays ramps: RADIO's MIX from 100 to 0 in one go moves the output no faster than the
     * fade (8 ms for the whole swing) */
    {
        float lastv = 0.0f, worst = 0.0f;
        fxp_reset(&grv_tp);
        fxp_defaults(FXP_RADIO, v);
        fxp_engage(&grv_tp, FXP_RADIO, v);
        for (b = 0; b < 40u; b++) {
            if (b == 20u)
                fxp_set(&grv_tp, FXP_RADIO, 3, 0.0f);
            tsig(grv_tl, grv_tr, N, 0.5f);
            fxp_process(&grv_tp, grv_tl, grv_tr, N, sp);
            for (i = 0; i < N; i++) {
                if (b >= 19u && b <= 22u)
                    worst = fm_maxf(worst, fm_fabsf(grv_tl[i] - lastv));
                lastv = grv_tl[i];
            }
        }
        CHECK(worst < 0.5f);
        CHECK(fxp_sounding(&grv_tp) >> FXP_RADIO & 1u);
    }
    /* a capture FX engaged over another: the first fades, then the second plays */
    fxp_reset(&grv_tp);
    fxp_defaults(FXP_STUTTER, v);
    fxp_engage(&grv_tp, FXP_STUTTER, v);
    for (b = 0; b < 20u; b++) {
        tsig(grv_tl, grv_tr, N, 0.5f);
        fxp_process(&grv_tp, grv_tl, grv_tr, N, sp);
    }
    fxp_defaults(FXP_REVERSE, v);
    fxp_engage(&grv_tp, FXP_REVERSE, v);
    for (b = 0; b < 20u; b++) {
        tsig(grv_tl, grv_tr, N, 0.5f);
        fxp_process(&grv_tp, grv_tl, grv_tr, N, sp);
    }
    CHECK(fxp_sounding(&grv_tp) == 1u << FXP_REVERSE);
    /* STUTTER 1/16 (a 16th of 5,500 frames: a whole number, so a repeat lines up with the one before) repeats its
     * first 16th: each later one matches the one before (12-bit capture) */
    {
        static float out[44032];
        uint32_t L = 5500u, tot = 44032u, j;   /* one second, 172 blocks */
        double e = 0.0, en = 0.0;
        fxp_reset(&grv_tp);
        fxp_defaults(FXP_STUTTER, v);
        v[0] = 4u;                    /* 1/16 */
        fxp_engage(&grv_tp, FXP_STUTTER, v);
        for (b = 0; b < tot / N; b++) {
            tsig(grv_tl, grv_tr, N, 0.5f);
            fxp_process(&grv_tp, grv_tl, grv_tr, N, 5500.0f);
            for (i = 0; i < N; i++)
                out[b * N + i] = grv_tl[i];
        }
        for (j = 3u * L; j < tot; j++)
            if ((j % L) > 200u && (j % L) + 200u < L) {   /* away from the loop's crossfade */
                float dd = out[j] - out[j - L];
                e += (double)(dd * dd);
                en += (double)(out[j] * out[j]);
            }
        CHECK(en > 1.0 && e < 0.01 * en);
    }
}

/* SAT's aliasing (2026-11-29: the curve anti-aliased, its DC taken off without steps): a bin-exact sine through it,
 * the energy off its harmonics (folded-back partials, the old DC blocker's 1.38 kHz staircase) against the whole.
 * The harmonics are orthogonal over the window, so the projection is exact. dB */
#define TA_N 8192u
#define TA_W 22050u                   /* 0.5 s first: the DC blocker settles */
static float grv_ta[TA_W + TA_N];
static double ta_offharm(uint32_t type, int32_t drive, int32_t mode, int32_t bias, uint32_t k)
{
    uint32_t i, h;
    double tot = 0.0, harm = 0.0, mean = 0.0;
    fxi_init(&grv_ti, grv_tmem[0], FXI_MEM_BYTES);
    fxi_type(&grv_ti, type);
    if (type == FX_SAT) {
        fxi_set(&grv_ti, SAT_DRIVE, (float)drive);
        fxi_set(&grv_ti, SAT_MODE, (float)mode);
        fxi_set(&grv_ti, SAT_BIAS, (float)bias);
    } else {
        fxi_set(&grv_ti, TAPE_SAT, (float)drive);
        fxi_set(&grv_ti, TAPE_WOW, 0.0f);
        fxi_set(&grv_ti, TAPE_FLUTTER, 0.0f);
        fxi_set(&grv_ti, TAPE_HISS, 0.0f);
        fxi_set(&grv_ti, TAPE_AGE, 0.0f);
    }
    for (i = 0; i < TA_W + TA_N; i++)
        grv_ta[i] = 0.8f * fm_sin_turns((float)((i * k) % TA_N) / (float)TA_N);
    for (i = 0; i < TA_W + TA_N; i += 256u)
        fxi_process_mono(&grv_ti, grv_ta + i, 256u);
    for (i = 0; i < TA_N; i++)
        mean += (double)grv_ta[TA_W + i];
    mean /= (double)TA_N;
    for (i = 0; i < TA_N; i++) {
        double y = (double)grv_ta[TA_W + i] - mean;
        tot += y * y;
    }
    for (h = k; h < TA_N / 2u; h += k) {
        double c = 0.0, sn = 0.0;
        for (i = 0; i < TA_N; i++) {
            double y = (double)grv_ta[TA_W + i], w = 6.283185307179586 * (double)((h * i) % TA_N) / (double)TA_N;
            c += y * cos(w);
            sn += y * sin(w);
        }
        harm += 2.0 * (c * c + sn * sn) / (double)TA_N;
    }
    return 10.0 * log10(fmax(tot - harm, 1e-30) / tot);
}

static void t_sat_alias(void)
{
    double a30 = ta_offharm(FX_SAT, 100, SAT_TAPE, 0, 575u);    /* 3,097 Hz at 30 dB: was -15 dB */
    double a18 = ta_offharm(FX_SAT, 60, SAT_TUBE, 100, 575u);   /* TUBE, 18 dB, BIAS 100: was -20 */
    double a6 = ta_offharm(FX_SAT, 20, SAT_TAPE, 20, 233u);     /* 1,255 Hz at 6 dB: was -44 */
    double dc = ta_offharm(FX_SAT, 60, SAT_TUBE, 100, 9u);      /* 48.5 Hz: the DC blocker's steps, was -40 */
    double tp = ta_offharm(FX_TAPE, 100, 0, 0, 575u);           /* TAPE's SAT at the top: was -21 */
    CHECK(a30 < -23.0 && a18 < -25.0 && a6 < -60.0 && dc < -75.0 && tp < -27.0);
    printf("     SAT off-harmonic energy: 30 dB %.1f, TUBE 18 dB %.1f, 6 dB %.1f, DC steps %.1f, TAPE %.1f dB\n", a30, a18,
           a6, dc, tp);
}

void test_fx(void)
{
    t_inserts();
    t_mono();
    t_eq_dj_comp_crush();
    t_type_switch();
    t_sat_alias();
    t_delay();
    t_reverb();
    t_master();
    t_punch();
}
