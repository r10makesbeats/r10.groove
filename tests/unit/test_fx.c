/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The FX (app/src/fx): every insert type at every parameter's ends and in random mixes stays finite, denormal-free
 * and bounded, and goes quiet after its input; the delay lands on its division at a known tempo and its feedback
 * never runs away; the compressor takes the expected gain off a steady tone; the limiter never passes its ceiling;
 * the EQ and the DJ filter move the right way; CRUSH reduces the bit depth; every punch-in FX engages and releases
 * without a click; a slot's type change does not click. The six of 2026-11-30 (PHASER GATE FUZZ SAMPLER TRANSIENT
 * RING): every value audible, no click switching them in or jumping a value, FUZZ's aliasing bounded, GATE on the
 * grid, PHASER's notches, TRANSIENT's dB on a drum, SAMPLER's band-limit, their cost meter. Register it in t.h and
 * test_main.c: test_fx. */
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
    /* VINYL and TAPE make their own noise (crackle, hiss, rumble): quiet means under -4 dBFS peak for them; the
     * SAMPLER's converter floor under -34 dBFS (NOISE at its top) */
    if (s.bad || s.peak > bound ||
        tail > ((type == FX_VINYL || type == FX_TAPE) ? 0.6f : type == FX_SAMPLER ? 0.02f : 1e-4f)) {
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
    static const uint8_t T[] = {FX_SAT, FX_CLIP, FX_COMP, FX_EQ3, FX_DJFILTER, FX_CRUSH, FX_DUCK,
                                FX_PHASER, FX_GATE, FX_FUZZ, FX_TRANSIENT, FX_RING, FX_CODEC};
    static fxi_t a, b;
    uint32_t k, i, blk, j;
    float worst = 0.0f, m[N];
    for (k = 0; k < sizeof T / sizeof T[0]; k++) {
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
    fxi_type(&a, FX_CLIP);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 1) == fx_cost_est2(FX_CLIP, 1));
    fxi_set(&a, CLIP_CEIL, -24);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) > fx_cost_est(FX_CLIP) && fxi_cost_pm(&a, 1) > fx_cost_est2(FX_CLIP, 1));
    fxi_type(&a, FX_SAT);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) == fx_cost_est(FX_SAT));
    fxi_set(&a, SAT_DRIVE, 45);
    fxi_process_mono(&a, m, N);
    {
        uint32_t moderate = fxi_cost_pm(&a, 0);
        fxi_set(&a, SAT_DRIVE, 100);
        fxi_process_mono(&a, m, N);
        CHECK(moderate > fx_cost_est(FX_SAT) && moderate < fxi_cost_pm(&a, 0));
    }
    CHECK(fxi_cost_pm(&a, 0) > fx_cost_est(FX_SAT) && fxi_cost_pm(&a, 1) > fx_cost_est2(FX_SAT, 1));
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
        fxd_process(&grv_td, grv_tl, grv_tr, N, sp, 0);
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
    {   /* TIME's 1 BAR is the playing pattern's bar (0.3.8, fxd_bar): 16 steps in 4/4 and with no bar given, 12 in
         * 3/4, 14 in 7/8; a note value (1/4) stays 4 steps. A step of 1500 frames (441 BPM): a bar fits the line */
        float st = 1500.0f, t44 = fxd_time(&grv_td, st);
        CHECK(fm_fabsf(t44 - 16.0f * st) < 1.0f);
        fxd_bar(&grv_td, 16);
        CHECK(fxd_time(&grv_td, st) == t44);
        fxd_bar(&grv_td, 12);
        CHECK(fm_fabsf(fxd_time(&grv_td, st) - 12.0f * st) < 1.0f);
        fxd_bar(&grv_td, 14);
        CHECK(fm_fabsf(fxd_time(&grv_td, st) - 14.0f * st) < 1.0f);
        fxd_set(&grv_td, DLY_TIME, DLY_1_4);
        CHECK(fm_fabsf(fxd_time(&grv_td, st) - 4.0f * st) < 1.0f);
        fxd_bar(&grv_td, 16);
        fxd_set(&grv_td, DLY_TIME, DLY_1_1);
    }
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
            fxd_process(&grv_td, grv_tl, grv_tr, N, sp, 0);
            tacc(&s, grv_tl, grv_tr, N);
        }
        for (b = 0; b < SECS(30.0f) / N; b++) {
            for (i = 0; i < N; i++)
                grv_tl[i] = grv_tr[i] = 0.0f;
            fxd_process(&grv_td, grv_tl, grv_tr, N, sp, 0);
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

/* the lag the mix hands the send FX (0.2.12: a bus's block reaches them a block late; fx.h): taken back out. The
 * same input through each FX with no lag and with a block's: the DELAY's lagged output is the other's a block on, to
 * the bit, every mode, wobble and feedback on (so in the mix, where it runs a block late, the echoes are where they
 * were); the REVERB's is the other's 255 frames on with its 10 ms of pre-delay (85 of its samples shorter), and the
 * same with none to shorten */
#define LAGB 150u
static float grv_lag[2][LAGB * 256u];
static void lag_in(uint32_t b)        /* a burst of noise a third of a second, then silence */
{
    uint32_t i;
    for (i = 0; i < N; i++)
        grv_tl[i] = grv_tr[i] = b % 60u < 3u ? 0.25f * tnoise() : 0.0f;
}
static void t_send_lag(void)
{
    float sp = 44117.647f * 60.0f / 120.0f / 4.0f, d, pk;
    uint32_t mode, run, b, i, pre;
    for (mode = 0; mode < 3u; mode++) {
        for (run = 0; run < 2u; run++) {
            fxd_init(&grv_td, grv_tdly, FXD_MEM_BYTES);
            fxd_set(&grv_td, DLY_TIME, DLY_1_8);
            fxd_set(&grv_td, DLY_FDBK, 60);
            fxd_set(&grv_td, DLY_MOD, 40);
            fxd_set(&grv_td, DLY_MODE, (float)mode);
            grv_trng = 12345u;
            for (b = 0; b < LAGB; b++) {
                lag_in(b);
                fxd_process(&grv_td, grv_tl, grv_tr, N, sp, run ? N : 0u);
                for (i = 0; i < N; i++)
                    grv_lag[run][b * N + i] = grv_tl[i] + 0.5f * grv_tr[i];
            }
        }
        for (i = 0, d = pk = 0.0f; i + N < LAGB * N; i++) {
            d = fm_maxf(d, fm_fabsf(grv_lag[1][i] - grv_lag[0][i + N]));
            pk = fm_maxf(pk, fm_fabsf(grv_lag[1][i]));
        }
        CHECK(pk > 0.05f && d == 0.0f);
        if (d != 0.0f)
            printf("     delay mode %u: the lagged output off by %.2e (peak %.2f)\n", (unsigned)mode, (double)d, (double)pk);
    }
    /* a time too short to take a block out of: the tap as near as it can be (3 half-rate samples), finite */
    fxd_init(&grv_td, grv_tdly, FXD_MEM_BYTES);
    fxd_set(&grv_td, DLY_TIME, DLY_FREE);
    fxd_set(&grv_td, DLY_MS, 0);
    for (b = 0, pk = 0.0f; b < 20u; b++) {
        lag_in(b);
        fxd_process(&grv_td, grv_tl, grv_tr, N, sp, N);
        for (i = 0; i < N; i++)
            pk = fm_maxf(pk, fm_fabsf(grv_tl[i]));
    }
    CHECK(pk > 0.01f && pk < 2.0f);
    for (pre = 0; pre < 2u; pre++) {
        uint32_t back = pre ? 255u : 0u;
        float e = 0.0f, x = 0.0f;
        for (run = 0; run < 2u; run++) {
            fxr_init(&grv_tr_, grv_trev, FXR_MEM_BYTES);
            fxr_set(&grv_tr_, REV_PRE, pre ? 10.0f : 0.0f);
            grv_trng = 777u;
            for (b = 0; b < LAGB; b++) {
                lag_in(b);
                fxr_process(&grv_tr_, grv_tl, grv_tr, N, run ? N : 0u);
                for (i = 0; i < N; i++)
                    grv_lag[run][b * N + i] = grv_tl[i] + 0.5f * grv_tr[i];
            }
        }
        for (i = 0, d = 0.0f; i + back < LAGB * N; i++) {
            float q = grv_lag[1][i] - grv_lag[0][i + back];
            d = fm_maxf(d, fm_fabsf(q));
            x += q * q;
            e += grv_lag[1][i] * grv_lag[1][i];
        }
        printf("  fx: the REVERB a block lagged, PRE %s: against the unlagged %u frames on, off by %.1e (%.1f dB under "
               "it)\n", pre ? "10 ms" : "0", (unsigned)back, (double)d, (double)(10.0f * fm_log2f(x / e + 1e-30f) * 0.30103f));
        CHECK(e > 1.0f && (pre ? x < 0.0001f * e : d == 0.0f));   /* (PRE 10 ms: the lines' wobble steps 5 samples off) */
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
            fxr_process(&grv_tr_, grv_tl, grv_tr, N, 0);
            tacc(&s, grv_tl, grv_tr, N);
        }
        for (b = 0; b < SECS(40.0f) / N; b++) {   /* 12 s RT60: 40 s gets well under -100 dB */
            for (i = 0; i < N; i++)
                grv_tl[i] = grv_tr[i] = 0.0f;
            fxr_process(&grv_tr_, grv_tl, grv_tr, N, 0);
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
    for (id = 0; id < FXP_COUNT; id++)   /* fxp_t.v keeps a value in a byte (0.3.3): every range must be inside one */
        for (k = 0; k < FXP_NPAR; k++) {
            /* (int32_t locals: a def's range is a byte since 0.3.4, so the type holds this by itself today, and gcc
             * refuses the always-false compare on the field, cast or not; the check stays for the day it widens) */
            int32_t lo = FXP_PARAMS[id][k].min, hi = FXP_PARAMS[id][k].max;
            if (lo < -128 || hi > 127) {
                printf("     punch %u value %u: range %d..%d is outside a byte\n", (unsigned)id, (unsigned)k,
                       (int)lo, (int)hi);
                ok = 0;
            }
        }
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
    /* HALF TIME and DOUBLE TIME on the grid: engaged one step past a beat line (fxp_clock), they pass the dry until
     * the next line (3 steps), then play; stopped (no grid) HALF TIME plays at once. LP FILTER glides from open:
     * its first 16 frames pass a 2 kHz tone almost whole, 60 ms on it is far down (CUTOFF at its default) */
    {
        uint32_t id2, j, wait = 3u * 5500u, diff_early, diff_late;
        for (j = 0; j < 3u; j++) {
            id2 = j == 1u ? FXP_DOUBLE : FXP_HALFTIME;
            fxp_reset(&grv_tp);
            fxp_defaults(id2, v);
            fxp_clock(&grv_tp, j == 2u ? -1.0f : 5.0f);
            fxp_engage(&grv_tp, id2, v);
            diff_early = diff_late = 0u;
            for (b = 0; b < (wait + 5u * 5500u) / N; b++) {
                float dl[N];
                tsig(grv_tl, grv_tr, N, 0.5f);
                for (i = 0; i < N; i++)
                    dl[i] = grv_tl[i];
                fxp_process(&grv_tp, grv_tl, grv_tr, N, 5500.0f);
                for (i = 0; i < N; i++) {
                    uint32_t t = b * N + i;
                    int d = fm_fabsf(grv_tl[i] - dl[i]) > 1e-3f;
                    if (t > 600u && t + 64u < wait)
                        diff_early += (uint32_t)d;
                    else if (t > wait + (id2 == FXP_DOUBLE ? 2u * 5500u : 0u) + 600u)
                        diff_late += (uint32_t)d;
                }
            }
            CHECK(j == 2u ? diff_early > 1000u : diff_early == 0u);
            CHECK(diff_late > 1000u);
        }
        {
            float ph2 = 0.0f, e0 = 0.0f, e1 = 0.0f;
            fxp_reset(&grv_tp);
            fxp_defaults(FXP_SWEEPLP, v);
            v[3] = 100u;
            fxp_engage(&grv_tp, FXP_SWEEPLP, v);
            for (b = 0; b < 40u; b++) {
                for (i = 0; i < N; i++) {
                    grv_tl[i] = grv_tr[i] = 0.5f * fm_sin_turns(ph2);
                    ph2 += 2000.0f / GROOVE_SR;
                    if (ph2 >= 1.0f)
                        ph2 -= 1.0f;
                }
                fxp_process(&grv_tp, grv_tl, grv_tr, N, 5500.0f);
                for (i = 0; i < N; i++) {
                    if (b == 1u)
                        e0 = fm_maxf(e0, fm_fabsf(grv_tl[i]));
                    if (b >= 30u)
                        e1 = fm_maxf(e1, fm_fabsf(grv_tl[i]));
                }
            }
            CHECK(e0 > 0.3f && e1 < 0.1f);
        }
    }
}

/* ---- a punch-in never makes the signal louder (0.3.8; docs/DESIGN.md § Punch-in and step FX) ------------------- */
/* The material: a busy drum and bass bar at 90 BPM, hot (peaks over full scale: 1.2), a little different left and
 * right (kick with a pitch drop, snare, hats on the 8ths and softer between, a bass line with two harmonics); and
 * a steady 220 Hz tone at 0.7 with a third harmonic. */
#define GQ_N 105728u                   /* 2.4 s: 413 blocks */
#define GQ_ENG 20735u                  /* 0.47 s, the engage: between two hits, the kick's tail still ringing */
#define GQ_REL 82500u                  /* 1.87 s */
static float gq_dl[GQ_N], gq_dr[GQ_N], gq_ol[GQ_N], gq_or[GQ_N];
static void gq_drums(void)
{
    static const uint8_t KICK[16] = {100, 0, 0, 0, 0, 0, 90, 0, 100, 0, 60, 0, 0, 0, 0, 40};
    static const uint8_t SNR[16] = {0, 0, 0, 0, 100, 0, 0, 30, 0, 0, 0, 0, 100, 0, 0, 0};
    static const uint8_t HAT[16] = {70, 30, 90, 30, 70, 40, 90, 30, 70, 30, 90, 50, 70, 30, 90, 60};
    static const float BASS[4] = {55.0f, 55.0f, 65.41f, 49.0f};
    float sp = GROOVE_SR * 60.0f / 90.0f / 4.0f, pk = 0.0f, hn = 0.0f;
    uint32_t i;
    grv_trng = 777u;
    for (i = 0; i < GQ_N; i++) {
        float ts = (float)i / sp, u, t, x = 0.0f, hl, n = tnoise(), b, f;
        uint32_t st = (uint32_t)ts % 16u;
        u = ts - (float)(uint32_t)ts;
        t = u * sp / GROOVE_SR;                        /* seconds into the step */
        if (KICK[st])
            x += 0.011f * (float)KICK[st] * fm_expf(-t / 0.16f)
                 * fm_sin_turns(45.0f * t + 110.0f * 0.03f * (1.0f - fm_expf(-t / 0.03f)));
        if (SNR[st])
            x += 0.01f * (float)SNR[st] * (0.45f * n * fm_expf(-t / 0.05f)
                                          + 0.3f * fm_sin_turns(190.0f * t) * fm_expf(-t / 0.07f));
        hl = 0.004f * (float)HAT[st] * (n - hn) * fm_expf(-t / 0.018f);   /* (noise less the last: high-passed) */
        hn = n;
        f = BASS[((uint32_t)ts / 4u) % 4u];
        t = (float)i / GROOVE_SR;
        b = 0.42f * (fm_sin_turns(f * t - fm_floorf(f * t)) + 0.3f * fm_sin_turns(2.0f * f * t - fm_floorf(2.0f * f * t))
                     + 0.15f * fm_sin_turns(3.0f * f * t - fm_floorf(3.0f * f * t)));
        gq_dl[i] = x + b + (st & 2u ? 0.7f : 0.3f) * hl;
        gq_dr[i] = x + b + (st & 2u ? 0.3f : 0.7f) * hl;
        pk = fm_maxf(pk, fm_maxf(fm_fabsf(gq_dl[i]), fm_fabsf(gq_dr[i])));
    }
    for (i = 0; i < GQ_N; i++)        /* hot: its peak at 1.2 */
        gq_dl[i] *= 1.2f / pk, gq_dr[i] *= 1.2f / pk;
}
static void gq_tone(void)
{
    uint32_t i;
    for (i = 0; i < GQ_N; i++) {
        float t = (float)i * (220.0f / GROOVE_SR), t3 = 3.0f * t;
        gq_dl[i] = gq_dr[i] = 0.7f * fm_sin_turns(t - fm_floorf(t)) + 0.1f * fm_sin_turns(t3 - fm_floorf(t3));
    }
}

/* one punch-in over the material (engaged at GQ_ENG, let go at GQ_REL, the layer open: SCRATCH and BACKSPIN have
 * their pre-roll), the output kept */
static void gq_run(uint32_t id, const uint8_t *v)
{
    float sp = GROOVE_SR * 60.0f / 90.0f / 4.0f;
    uint32_t t, i;
    fxp_reset(&grv_tp);
    grv_tp.arm = 1u;
    for (t = 0; t + N <= GQ_N; t += N) {
        if (t <= GQ_ENG && GQ_ENG < t + N)
            fxp_engage(&grv_tp, id, v);
        if (t <= GQ_REL && GQ_REL < t + N)
            fxp_release(&grv_tp, id);
        for (i = 0; i < N; i++)
            gq_ol[t + i] = gq_dl[t + i], gq_or[t + i] = gq_dr[t + i];
        fxp_clock(&grv_tp, (float)t / sp);
        fxp_process(&grv_tp, gq_ol + t, gq_or + t, N, sp);
        {
            fxp_send_t so;
            fxp_sends(&grv_tp, N, sp, &so);
        }
    }
    grv_tp.arm = 0u;
}

/* The check, with the guard's own measures taken apart from it (docs/DESIGN.md § Punch-in and step FX): the peak
 * of every 16 frames, the mean square through a 5 ms one-pole (the short one) and through a 1 s one from the
 * engage's block on (the average). The output's against the dry's reference: the dry's highest peak and short mean
 * square over the last 70 ms (the two 35 ms windows at their longest), and its average now; for a punch-in that
 * plays old sound in place of the dry (GQ_HOLD) the highest since the engage (SCRATCH, BACKSPIN: and over the
 * pre-roll's 0.75 s before it) and no average except STUTTER (500 ms) and FREEZE (highest since engage). The worst
 * excess of each, dB (negative: under) */
#define GQ_B(x) (1u << (x))
#define GQ_HOLD (GQ_B(FXP_STUTTER) | GQ_B(FXP_TAPESTOP) | GQ_B(FXP_BRAKE) | GQ_B(FXP_FREEZE) | GQ_B(FXP_REVERSE)      \
                 | GQ_B(FXP_HALFTIME) | GQ_B(FXP_ROLL) | GQ_B(FXP_SCRATCH) | GQ_B(FXP_BACKSPIN) | GQ_B(FXP_SPINUP)   \
                 | GQ_B(FXP_GRAIN) | GQ_B(FXP_DOUBLE))
#define GQ_C 16u
#define GQ_NC (GQ_N / GQ_C)
#define GQ_REACH 193u                  /* 70 ms of 16-frame chunks */
typedef struct { float pk, ms, av, lvl; } gq_t;
static float gq_db(float a, float b) { return 20.0f * log10f((a + 1e-12f) / (b + 1e-12f)); }
static void gq_check(uint32_t id, gq_t *o)
{
    static float dpk[GQ_NC], dms[GQ_NC];
    int hold = (GQ_HOLD >> id & 1u) != 0u, hist = id == FXP_SCRATCH || id == FXP_BACKSPIN;
    float kms = 1.0f - expf(-1.0f / (0.005f * GROOVE_SR)), kav = 1.0f - expf(-1.0f / (1.0f * GROOVE_SR));
    float md = 0.0f, mo = 0.0f, ad = 0.0f, ao = 0.0f, amax = 0.0f, eo = 0.0f, ed = 0.0f;
    uint32_t c, i, k, e0 = GQ_ENG / 256u * 256u / GQ_C, since = hist ? (e0 > 2068u ? e0 - 2068u : 0u) : e0;
    if (id == FXP_STUTTER)
        kav = 1.0f - expf(-1.0f / (0.5f * GROOVE_SR));
    o->pk = o->ms = o->av = -200.0f;
    for (c = 0; c < GQ_NC; c++) {
        float p = 0.0f, q = 0.0f, rp = 0.0f, rm = 0.0f, d;
        uint32_t k0 = hold ? since : c > GQ_REACH ? c - GQ_REACH : 0u;
        for (i = c * GQ_C; i < (c + 1u) * GQ_C; i++) {
            float el = 0.5f * (gq_dl[i] * gq_dl[i] + gq_dr[i] * gq_dr[i]);
            float eq = 0.5f * (gq_ol[i] * gq_ol[i] + gq_or[i] * gq_or[i]);
            p = fm_maxf(p, fm_maxf(fm_fabsf(gq_dl[i]), fm_fabsf(gq_dr[i])));
            q = fm_maxf(q, fm_maxf(fm_fabsf(gq_ol[i]), fm_fabsf(gq_or[i])));
            md += kms * (el - md);
            mo += kms * (eq - mo);
            if (c >= e0) {
                ad += kav * (el - ad);
                ao += kav * (eq - ao);
            }
            if (i >= GQ_ENG + SECS(0.05f) && i < GQ_REL)
                eo += eq, ed += el;
        }
        dpk[c] = p, dms[c] = md;
        if (c < e0)
            continue;
        for (k = k0; k <= c; k++)
            rp = fm_maxf(rp, dpk[k]), rm = fm_maxf(rm, dms[k]);
        amax = fm_maxf(amax, ad);
        d = gq_db(q, rp);
        o->pk = fm_maxf(o->pk, d);
        d = 0.5f * gq_db(mo, rm);
        o->ms = fm_maxf(o->ms, d);
        if (!hold || id == FXP_FREEZE || id == FXP_STUTTER) {
            d = 0.5f * gq_db(ao, id == FXP_FREEZE ? amax : ad);
            if (c > e0 + 300u)        /* (0.1 s in: an average of less says little) */
                o->av = fm_maxf(o->av, d);
        }
    }
    o->lvl = 0.5f * gq_db(eo, ed);    /* the output's level against the dry's while it is held (the fade apart) */
}

/* What is asserted, and why these tolerances:
 *   peak: no 16 frames of the output over the reference, to 0.01 dB (a chunk's gain is never over its goal, and a
 *     call's first chunk is held frame by frame: exact but for the floats);
 *   short mean square: 0.5 dB (the guard's one-pole takes a chunk's mean, this one each frame: a ripple inside a
 *     chunk, a slowed tone's above all, reads up to 0.3 dB apart; measured worst 0.31);
 *   average, and the level over the whole hold: 0.5 dB (the gain follows the two averages as they stood before it
 *     was applied and comes back up over 150 ms: measured worst 0.24 on JET's feedback at its top).
 * At the defaults and with every value at either end (all 16 corners: the loudest end of each knob is among them),
 * on both materials. GQ_FLOOR: the level at the defaults on the drum mix (dB against the dry, measured, 0.5 dB of
 * margin), the least each may sit at: -200 for the ones meant to cut (no floor: GATE CHOP, SIDECHAIN PUMP, the
 * KILLs, TAPE STOP, VINYL BRAKE, BACKSPIN, SPIN-UP) and the send ones (the target's dry is the output). The rest
 * are what a filter, a band or a layer under the dry's peak leaves: the best that is true, not -1 dB everywhere */
static const float GQ_FLOOR[FXP_COUNT] = {
    -2.7f, -200.0f, -1.6f, -19.9f, -0.8f, -200.0f, -200.0f, -2.9f, -0.6f, -1.0f, -14.4f, -200.0f, -2.4f, -0.8f, -1.5f,
    -2.7f, -3.4f, -200.0f, -200.0f, -200.0f, -200.0f, -200.0f, -2.2f, -200.0f, -200.0f, -200.0f, -4.5f, -15.2f, -5.1f,
    -2.3f, -2.1f, -0.9f};
static void t_punch_guard(void)
{
    static const char *const PN[FXP_COUNT] = FXP_NAMES;
    uint32_t id, c, k, mat, i, bad_n = 0;
    uint8_t v[FXP_NPAR];
    gq_t q;
    fxp_init(&grv_tp, grv_tcap, FXP_MEM_BYTES);
    for (mat = 0; mat < 2u; mat++) {
        if (mat)
            gq_tone();
        else
            gq_drums();
        for (id = 0; id < FXP_COUNT; id++) {
            int avg = !(GQ_HOLD >> id & 1u) || id == FXP_FREEZE || id == FXP_STUTTER;
            for (c = 0; c < 17u; c++) {   /* the defaults, then the 16 corners */
                fxp_defaults(id, v);
                for (k = 0; c && k < FXP_NPAR; k++)
                    v[k] = (c - 1u) >> k & 1u ? (uint8_t)(FXP_PARAMS[id][k].max - FXP_PARAMS[id][k].min) : 0u;
                gq_run(id, v);
                gq_check(id, &q);
                if (q.pk > 0.01f || q.ms > 0.5f || (avg && (q.av > 0.5f || q.lvl > 0.5f))
                    || (!c && !mat && q.lvl < GQ_FLOOR[id])) {
                    printf("     guard %s %s (%s %x): level %+.2f dB (floor %.1f), over the dry: peak %+.2f, short "
                           "%+.2f, average %+.2f dB\n", mat ? "tone" : "drums", PN[id], c ? "corner" : "defaults",
                           (unsigned)(c ? c - 1u : 0u), (double)q.lvl, (double)GQ_FLOOR[id], (double)q.pk,
                           (double)q.ms, (double)q.av);
                    bad_n++;
                }
                if (!c)               /* (the report's table: tools/test.sh's log) */
                    printf("  guard: %s %-6s at its defaults %+6.2f dB of the dry\n", mat ? "tone " : "drums", PN[id],
                           (double)q.lvl);
            }
        }
    }
    CHECK(bad_n == 0u);
    /* The empty slot (LP / HP FILTER's third value, LOFI RADIO's second: DRIVE until 0.3.8): a value an older
     * project or a recorded step-FX entry holds there plays as the slot's 0, to the bit; fxp_set leaves it at 0 */
    {
        static float keep[GQ_N];
        static const uint8_t ID[3] = {FXP_SWEEPLP, FXP_SWEEPHP, FXP_RADIO}, SLOT[3] = {2, 2, 1};
        gq_drums();
        for (k = 0; k < 3u; k++) {
            uint32_t diff = 0;
            CHECK(!fxp_has(ID[k], SLOT[k]) && fxp_has(ID[k], 0) && fxp_has(ID[k], 3) && FXP_NP[ID[k]] == 4u);
            fxp_defaults(ID[k], v);
            CHECK(v[SLOT[k]] == 0u);
            gq_run(ID[k], v);
            for (i = 0; i < GQ_N; i++)
                keep[i] = gq_ol[i];
            v[SLOT[k]] = 100u;        /* (LOFI RADIO's old default was 40, a filter's top 100) */
            gq_run(ID[k], v);
            for (i = 0; i < GQ_N; i++)
                diff += keep[i] != gq_ol[i];
            CHECK(diff == 0u && grv_tp.v[ID[k]][SLOT[k]] == 0);
            fxp_set(&grv_tp, ID[k], SLOT[k], 77.0f);
            CHECK(grv_tp.v[ID[k]][SLOT[k]] == 0);
        }
        CHECK(fxp_has(FXP_KILLLO, 2) && !fxp_has(FXP_KILLLO, 3) && !fxp_has(FXP_COUNT, 0));
        for (id = 0; id < FXP_COUNT; id++)   /* no punch-in has a DRIVE, GAIN or boost knob */
            for (k = 0; k < FXP_NPAR; k++) {
                const char *nm = FXP_PARAMS[id][k].name;
                CHECK(!(nm[0] == 'D' && nm[1] == 'R' && nm[2] == 'I') && !(nm[0] == 'G' && nm[1] == 'A' && nm[2] == 'I')
                      && !(nm[0] == 'B' && nm[1] == 'O' && nm[2] == 'O'));
            }
    }
    /* The gain is continuous: let go with the guard hard at work (OCTAVE UP, JET, ECHO FREEZE, OCTAVE DOWN with
     * every value at its top, on the tone: 3 to 6 dB to hold down), the punch-in is out after its 8 ms fade and
     * what is left is the dry times the guard's gain on its way back: never over 1, never moving faster than the
     * fades (1 / 353 a frame, half as much again allowed), and the dry itself to the bit by the end;
     * fxp_sounding holds until then. The engage and the release themselves: t_punch's jumps, with these values */
    {
        static const uint8_t ID[4] = {FXP_OCTUP, FXP_JET, FXP_FREEZE, FXP_OCTDOWN};
        float fade = 1.0f / (0.008f * GROOVE_SR);
        gq_tone();
        for (k = 0; k < 4u; k++) {
            float gl = -1.0f, worst = 0.0f, top = 0.0f, low = 1.0f;
            uint32_t same = 0, il = 0;
            for (i = 0; i < FXP_NPAR; i++)
                v[i] = (uint8_t)(FXP_PARAMS[ID[k]][i].max - FXP_PARAMS[ID[k]][i].min);
            gq_run(ID[k], v);
            for (i = GQ_REL / 256u * 256u + 353u + 32u; i < GQ_N; i++) {
                float g;
                if (fm_fabsf(gq_dl[i]) < 0.2f)
                    continue;
                g = gq_ol[i] / gq_dl[i];
                if (gl >= 0.0f)       /* (frames where the tone is under 0.2 are skipped: by the frames between) */
                    worst = fm_maxf(worst, fm_fabsf(g - gl) / (float)(i - il));
                gl = g, il = i;
                top = fm_maxf(top, g);
                low = fm_minf(low, g);
            }
            for (i = GQ_N - 4096u; i < GQ_N; i++)
                same += gq_ol[i] == gq_dl[i] && gq_or[i] == gq_dr[i];
            CHECK(top <= 1.0001f && low < 0.9f && same == 4096u && !fxp_sounding(&grv_tp));
            CHECK(worst <= 1.5f * fade);
        }
    }
}

/* SAT's aliasing (2026-11-29: the curve anti-aliased, its DC taken off without steps): a bin-exact sine through it,
 * the energy off its harmonics (folded-back partials, the old DC blocker's 1.38 kHz staircase) against the whole.
 * The harmonics are orthogonal over the window, so the projection is exact. dB */
#define TA_N 8192u
#define TA_W 22050u                   /* 0.5 s first: the DC blocker settles */
#define TA_BLK 256u                   /* fed in whole blocks: the buffer is a whole number of them (the tail past
                                       * the window is run, never read) */
static float grv_ta[(TA_W + TA_N + TA_BLK - 1u) / TA_BLK * TA_BLK];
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
    for (i = 0; i < sizeof grv_ta / sizeof grv_ta[0]; i++)
        grv_ta[i] = 0.8f * fm_sin_turns((float)((i * k) % TA_N) / (float)TA_N);
    for (i = 0; i < sizeof grv_ta / sizeof grv_ta[0]; i += TA_BLK)
        fxi_process_mono(&grv_ti, grv_ta + i, TA_BLK);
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


/* ---- PHASER GATE FUZZ SAMPLER TRANSIENT RING CODEC ------------------------------------------------------------- */
static const uint8_t NEW_T[] = {FX_PHASER, FX_GATE, FX_FUZZ, FX_SAMPLER, FX_TRANSIENT, FX_RING, FX_CODEC};
#define NEW_COUNT (sizeof NEW_T / sizeof NEW_T[0])

/* run a type with its defaults and value j at v over the test signal (a fresh state, the same input each time):
 * the output into out (n frames, both sides interleaved) */
#define NV_BLK 48u
static float grv_nv[2][NV_BLK * N * 2u];
static void nv_run(uint32_t type, int32_t j, float v, float *out, float amp)
{
    uint32_t b, i;
    fxi_init(&grv_ti, grv_tmem[0], FXI_MEM_BYTES);
    fxi_type(&grv_ti, type);
    if (j >= 0)
        fxi_set(&grv_ti, (uint32_t)j, v);
    grv_tph = 0;
    grv_trng = 777u;
    for (b = 0; b < NV_BLK; b++) {
        tsig(grv_tl, grv_tr, N, amp);
        fxi_process(&grv_ti, grv_tl, grv_tr, N);
        for (i = 0; i < N; i++) {
            out[2u * (b * N + i)] = grv_tl[i];
            out[2u * (b * N + i) + 1u] = grv_tr[i];
        }
    }
}

/* every value is audible: at its minimum and at its maximum (the others at their defaults) the outputs
 * differ by more than -50 dB of the signal (SAMPLER's BITS 8 against 16 on a 0.6 signal: -45) */
static void t_new_audible(void)
{
    uint32_t k, j, i, quiet = 0;
    for (k = 0; k < NEW_COUNT; k++) {
        const param_def_t *d = FXI_PARAMS[NEW_T[k]];
        for (j = 0; j + 1u < FXI_COUNT[NEW_T[k]]; j++) {
            double e = 0.0, s = 0.0;
            nv_run(NEW_T[k], (int32_t)j, (float)d[1u + j].min, grv_nv[0], 0.6f);
            nv_run(NEW_T[k], (int32_t)j, (float)d[1u + j].max, grv_nv[1], 0.6f);
            for (i = 0; i < NV_BLK * N * 2u; i++) {
                double dd = (double)(grv_nv[0][i] - grv_nv[1][i]);
                e += dd * dd;
                s += (double)(grv_nv[0][i] * grv_nv[0][i]) + (double)(grv_nv[1][i] * grv_nv[1][i]);
            }
            if (!(e > 1e-5 * s)) {
                printf("     %s %s: min / max differ by %.1f dB\n", FXI_PARAMS[NEW_T[k]][0].labels[NEW_T[k]],
                       d[1u + j].name, 10.0 * log10(e / (s + 1e-30) + 1e-30));
                quiet++;
            }
        }
    }
    CHECK(quiet == 0u);
}

/* the largest step between two output samples over a run on a low tone (80 Hz, 0.3): with values moved (a jump
 * at block 20, back at 30), or at fixed ones */
static float nv_steps(uint32_t type, int32_t j, float a, float b, int move)
{
    uint32_t blk, i;
    float last = 0.0f, worst = 0.0f, ph = 0.0f;
    fxi_init(&grv_ti, grv_tmem[0], FXI_MEM_BYTES);
    fxi_type(&grv_ti, type);
    if (j >= 0)
        fxi_set(&grv_ti, (uint32_t)j, a);
    for (blk = 0; blk < 40u; blk++) {
        if (j >= 0 && move && blk == 20u)
            fxi_set(&grv_ti, (uint32_t)j, b);
        if (j >= 0 && move && blk == 30u)
            fxi_set(&grv_ti, (uint32_t)j, a);
        for (i = 0; i < N; i++) {
            grv_tl[i] = grv_tr[i] = 0.3f * fm_sin_turns(ph);
            ph += 80.0f / GROOVE_SR;
            ph -= ph >= 1.0f ? 1.0f : 0.0f;
        }
        fxi_process(&grv_ti, grv_tl, grv_tr, N);
        for (i = 0; i < N; i++) {
            if (blk > 4u)
                worst = fm_maxf(worst, fm_fabsf(grv_tl[i] - last));
            last = grv_tl[i];
        }
    }
    return worst;
}

/* switch in and out without a click (NONE -> type -> NONE on a low tone), and a value's jump end to end
 * adds no step beyond what its two settings make themselves (choices left out: they switch) */
static void t_new_clicks(void)
{
    uint32_t k, j, b, i, bad = 0;
    for (k = 0; k < NEW_COUNT; k++) {
        float last = 0.0f, worst = 0.0f, ph = 0.0f;
        const param_def_t *d = FXI_PARAMS[NEW_T[k]];
        fxi_init(&grv_ti, grv_tmem[0], FXI_MEM_BYTES);
        for (b = 0; b < 40u; b++) {
            if (b == 10u)
                fxi_type(&grv_ti, NEW_T[k]);
            if (b == 30u)
                fxi_type(&grv_ti, FX_NONE);
            for (i = 0; i < N; i++) {
                grv_tl[i] = grv_tr[i] = 0.3f * fm_sin_turns(ph);
                ph += 80.0f / GROOVE_SR;
                ph -= ph >= 1.0f ? 1.0f : 0.0f;
            }
            fxi_process(&grv_ti, grv_tl, grv_tr, N);
            for (i = 0; i < N; i++) {
                if (b > 2u && (b == 10u || b == 30u))
                    worst = fm_maxf(worst, fm_fabsf(grv_tl[i] - last));
                last = grv_tl[i];
            }
        }
        if (worst > 0.05f) {
            printf("     %s: type switch step %.4f\n", d[0].labels[NEW_T[k]], (double)worst);
            bad++;
        }
        for (j = 0; j + 1u < FXI_COUNT[NEW_T[k]]; j++) {
            const param_def_t *p = &d[1u + j];
            float lo = (float)p->min, hi = (float)p->max, own, mv;
            if (p->fmt == PF_ENUM)
                continue;
            if (p->fmt == PF_RATE)    /* (its free half: a division to Hz is a choice) */
                lo = 0.0f;
            own = fm_maxf(nv_steps(NEW_T[k], (int32_t)j, lo, hi, 0), nv_steps(NEW_T[k], (int32_t)j, hi, lo, 0));
            mv = nv_steps(NEW_T[k], (int32_t)j, lo, hi, 1);
            if (mv > 1.25f * own + 0.02f) {
                printf("     %s %s: a jump steps %.4f (its ends %.4f)\n", d[0].labels[NEW_T[k]], p->name, (double)mv,
                       (double)own);
                bad++;
            }
        }
    }
    CHECK(bad == 0u);
}

/* FUZZ's aliasing: a bin-exact sine (0.8) at the top drive in each mode, the energy off its harmonics (dB) */
static double fz_offharm(uint32_t mode, int32_t drive, int32_t shape, uint32_t k)
{
    uint32_t i, h;
    double tot = 0.0, harm = 0.0, mean = 0.0;
    fxi_init(&grv_ti, grv_tmem[0], FXI_MEM_BYTES);
    fxi_type(&grv_ti, FX_FUZZ);
    fxi_set(&grv_ti, FZ_MODE, (float)mode);
    fxi_set(&grv_ti, FZ_DRIVE, (float)drive);
    fxi_set(&grv_ti, FZ_SHAPE, (float)shape);
    fxi_set(&grv_ti, FZ_TONE, 0.0f);
    for (i = 0; i < sizeof grv_ta / sizeof grv_ta[0]; i++)
        grv_ta[i] = 0.8f * fm_sin_turns((float)((i * k) % TA_N) / (float)TA_N);
    for (i = 0; i < sizeof grv_ta / sizeof grv_ta[0]; i += TA_BLK)
        fxi_process_mono(&grv_ti, grv_ta + i, TA_BLK);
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

static void t_fuzz_alias(void)
{
    double b[3], h[3], m[3];
    uint32_t md;
    for (md = 0; md < 3u; md++) {
        b[md] = fz_offharm(md, 100, md == FZ_RECT ? 100 : 0, 20u);     /* 108 Hz: a bass */
        m[md] = fz_offharm(md, 60, md == FZ_RECT ? 100 : 0, 233u);     /* 1,255 Hz at 60 % */
        h[md] = fz_offharm(md, 100, md == FZ_RECT ? 100 : 0, 233u);    /* 1,255 Hz at the top: a kick's click */
    }
    printf("     FUZZ off-harmonic energy (108 Hz top / 1,255 Hz 60 %% / top): FUZZ %.1f / %.1f / %.1f, RECTFY %.1f / "
           "%.1f / %.1f, FOLD %.1f / %.1f / %.1f dB\n", b[0], m[0], h[0], b[1], m[1], h[1], b[2], m[2], h[2]);
    /* (2026-11-30, first-order antiderivative anti-aliasing, no oversampling: bass -40.4 / -39.6 / -56.6, 1,255 Hz at
     * 60 % -29.1 / -27.4 / -34.9, at the top -26.9 / -23.8 / -27.9) */
    CHECK(b[0] < -38.0 && b[1] < -37.0 && b[2] < -50.0);
    CHECK(m[0] < -26.0 && m[1] < -25.0 && m[2] < -32.0);
    CHECK(h[0] < -24.0 && h[1] < -21.0 && h[2] < -25.0);
}

/* GATE on the grid: a 4THS pattern at 1/16 (1000 1000 ..) over a steady input, the clock given (5,000 frames a 16th,
 * from 2.5 16ths in: mid-step), playing: on in each beat's first 16th, off in the three after, at the song's place
 * (not the run's start); stopped, it runs on at the tempo in the same phase */
static void t_gate_grid(void)
{
    static float g[96u * N];
    uint32_t b, i, on_bad = 0, off_bad = 0, s;
    float sp = 5000.0f, pos = 2.5f;
    fxi_init(&grv_ti, grv_tmem[0], FXI_MEM_BYTES);
    fxi_type(&grv_ti, FX_GATE);
    fxi_set(&grv_ti, GT_PATTERN, 3.0f);   /* 4THS */
    fxi_set(&grv_ti, GT_SHAPE, 0.0f);
    fxi_set(&grv_ti, GT_SMOOTH, 0.0f);
    for (b = 0; b < 96u; b++) {
        for (i = 0; i < N; i++)
            grv_tl[i] = grv_tr[i] = 0.5f;
        fxi_clock(&grv_ti, pos, sp, 16u, b < 60u, 50u, 0);
        fxi_process(&grv_ti, grv_tl, grv_tr, N);
        for (i = 0; i < N; i++)
            g[b * N + i] = grv_tl[i] * 2.0f;
        pos += (float)N / sp;
    }
    for (s = 4u; s < 96u * N / 5000u; s++) {   /* each 16th's middle: frame (s - 2.5) x 5,000 + 2,500 */
        int32_t f = (int32_t)(((float)s - 2.5f) * sp + 2500.0f);
        float v;
        if (f < 600 || f >= (int32_t)(96u * N))
            continue;
        v = g[f];
        if (s % 4u == 0u && v < 0.95f)
            on_bad++;
        if (s % 4u != 0u && v > 0.05f)
            off_bad++;
    }
    CHECK(on_bad == 0u && off_bad == 0u);
    if (on_bad || off_bad)
        printf("     gate grid: %u on steps low, %u off steps high\n", (unsigned)on_bad, (unsigned)off_bad);
}

/* PHASER: its sweep held (DEPTH 0, FDBK 0, MIX 50), the impulse response's spectrum has stages / 2 notches */
static void t_phaser_notches(void)
{
    static float ir[8192];
    static const uint32_t NS[4] = {4u, 6u, 8u, 12u};
    uint32_t st, i, b, k;
    for (st = 0; st < 4u; st++) {
        double mag[480];
        uint32_t notches = 0;
        fxi_init(&grv_ti, grv_tmem[0], FXI_MEM_BYTES);
        fxi_type(&grv_ti, FX_PHASER);
        fxi_set(&grv_ti, PH_DEPTH, 0.0f);
        fxi_set(&grv_ti, PH_FDBK, 0.0f);
        fxi_set(&grv_ti, PH_MIX, 50.0f);
        fxi_set(&grv_ti, PH_STAGES, (float)st);
        for (b = 0; b < 8u; b++) {    /* (the slot's start settles) */
            for (i = 0; i < N; i++)
                grv_tl[i] = grv_tr[i] = 0.0f;
            fxi_process(&grv_ti, grv_tl, grv_tr, N);
        }
        for (i = 0; i < 8192u; i++)
            ir[i] = i == 0u ? 1.0f : 0.0f;
        for (i = 0; i < 8192u; i += N)
            fxi_process_mono(&grv_ti, ir + i, N);
        for (k = 0; k < 480u; k++) {  /* 25 Hz .. 20 kHz, log-spaced */
            double f = 25.0 * pow(800.0, (double)k / 479.0), c = 0.0, sn = 0.0;
            for (i = 0; i < 8192u; i++) {
                double w = 6.283185307179586 * f * (double)i / 44117.647;
                c += (double)ir[i] * cos(w);
                sn += (double)ir[i] * sin(w);
            }
            mag[k] = 10.0 * log10(c * c + sn * sn + 1e-30);
        }
        for (k = 1; k + 1u < 480u; k++)
            if (mag[k] < mag[k - 1u] && mag[k] <= mag[k + 1u] && mag[k] < -15.0)
                notches++;
        CHECK(notches == NS[st] / 2u);
        if (notches != NS[st] / 2u)
            printf("     phaser %u stages: %u notches\n", (unsigned)NS[st], (unsigned)notches);
    }
}

/* TRANSIENT on a drum (a noise and 60 Hz hit, 25 ms decay, every 0.25 s): ATTACK +100 raises the first 2 ms's peak,
 * -100 lowers it, both by over 8 dB; the tail (60 .. 120 ms) moves under 1.5 dB; SUSTAIN +100 raises the tail */
static void tr_drum(float *x, uint32_t n, uint32_t *t0)
{
    uint32_t i;
    for (i = 0; i < n; i++, (*t0)++) {
        uint32_t p = *t0 % 11029u;
        float e = fm_expf(-(float)p / (0.025f * GROOVE_SR));
        x[i] = 0.5f * e * (0.6f * tnoise() + fm_sin_turns((float)p * 60.0f / GROOVE_SR));
    }
}
static void tr_levels(int32_t att, int32_t sus, float *head, float *tail)
{
    static float x[44032], y[44032];
    uint32_t i, t0 = 0;
    float h = 0.0f, hh = 0.0f, tl = 0.0f, tt = 0.0f;
    grv_trng = 99u;
    tr_drum(x, 44032u, &t0);
    for (i = 0; i < 44032u; i++)
        y[i] = x[i];
    fxi_init(&grv_ti, grv_tmem[0], FXI_MEM_BYTES);
    fxi_type(&grv_ti, FX_TRANSIENT);
    fxi_set(&grv_ti, TR_ATTACK, (float)att);
    fxi_set(&grv_ti, TR_SUSTAIN, (float)sus);
    for (i = 0; i < 44032u; i += N)
        fxi_process_mono(&grv_ti, y + i, N);
    for (i = 11029u; i < 44032u; i++) {   /* (from the second hit on) */
        uint32_t p = i % 11029u;
        if (p < 88u)
            h = fm_maxf(h, fm_fabsf(y[i])), hh = fm_maxf(hh, fm_fabsf(x[i]));
        else if (p > 2647u && p < 5294u)
            tl = fm_maxf(tl, fm_fabsf(y[i])), tt = fm_maxf(tt, fm_fabsf(x[i]));
    }
    *head = 20.0f * fm_log2f(h / hh) * 0.30103f;
    *tail = 20.0f * fm_log2f(tl / tt) * 0.30103f;
}
static void t_transient(void)
{
    float hu, tu, hd, td, hs, ts;
    tr_levels(100, 0, &hu, &tu);
    tr_levels(-100, 0, &hd, &td);
    tr_levels(0, 100, &hs, &ts);
    printf("     TRANSIENT on a drum: ATTACK +100 head %+.1f tail %+.1f dB, -100 head %+.1f tail %+.1f, SUSTAIN +100 tail "
           "%+.1f\n", (double)hu, (double)tu, (double)hd, (double)td, (double)ts);
    CHECK(hu > 8.0f && hd < -8.0f && fm_fabsf(tu) < 1.5f && fm_fabsf(td) < 1.5f && ts > 5.0f);
}

/* SAMPLER's band-limit: at 8 kHz a 2 kHz tone passes and a 6 kHz one (its image included) is down over 15 dB; at
 * 26 kHz 6 kHz passes and 13 kHz is down; SPEED +12 there (13 kHz) takes 8 kHz down */
static float vs_gain(uint32_t rate, int32_t speed, float hz)
{
    float v[VS_N];
    v[VS_BITS] = 16, v[VS_RATE] = (float)rate, v[VS_SPEED] = (float)speed, v[VS_DRIVE] = 0, v[VS_NOISE] = 0;
    v[VS_MIX] = 100;
    return tgain(FX_SAMPLER, v, VS_N, hz, 0.3f);
}
static void t_sampler_band(void)
{
    float a = vs_gain(6, 0, 2000.0f), b = vs_gain(6, 0, 6000.0f), c = vs_gain(2, 0, 6000.0f);
    float d = vs_gain(2, 0, 13000.0f), e = vs_gain(2, 12, 8000.0f);
    printf("     SAMPLER: 8K 2 kHz %+.1f 6 kHz %+.1f, 26K 6 kHz %+.1f 13 kHz %+.1f, 26K +12 st 8 kHz %+.1f dB\n",
           (double)a, (double)b, (double)c, (double)d, (double)e);
    CHECK(a > -3.0f && b < -15.0f && c > -3.0f && d < -12.0f && e < -12.0f);
}

/* CODEC spends less on the highs as AMOUNT rises. A held tone moves without gaps, even at full AMOUNT. */
static void t_codec(void)
{
    static float x[N * NV_BLK], y[N * NV_BLK];
    float v[CX_N] = {100, 0, 100}, low, high, mid, light;
    uint32_t i, j, b, k, gaps = 0;
    fxi_t a;
    fxi_init(&grv_ti, 0, 0);
    low = tgain(FX_CODEC, v, CX_N, 70.0f, 0.25f);
    high = tgain(FX_CODEC, v, CX_N, 12000.0f, 0.25f);
    v[CX_AMOUNT] = 60;
    mid = tgain(FX_CODEC, v, CX_N, 12000.0f, 0.25f);
    v[CX_AMOUNT] = 30;
    light = tgain(FX_CODEC, v, CX_N, 12000.0f, 0.25f);
    CHECK(fm_fabsf(low) < 0.5f && light < -0.5f && mid < light - 3.0f && high < mid - 3.0f && high < -9.0f);
    fxi_init(&a, 0, 0);
    fxi_type(&a, FX_CODEC);
    CHECK(a.p[CX_AMOUNT] == 60 && a.p[CX_GLITCH] == 0 && a.p[CX_MIX] == 100 && !fxi_widens(&a));
    for (k = 0; k < 2u; k++) {
        float lo = 1.0f, hi = 0.0f, grain = 0.0f;
        fxi_set(&a, CX_AMOUNT, k ? 100 : 60);
        fxi_reset(&a);
        for (b = 0; b < NV_BLK; b++) {
            for (i = 0; i < N; i++)
                grv_tl[i] = 0.5f * fm_sin_turns((float)(i & 7u) * 0.125f);
            fxi_process_mono(&a, grv_tl, N);
            for (i = 0; i < N; i++)
                x[b * N + i] = grv_tl[i];
            if (b < 6u)
                continue;
            /* An eight-sample sine obeys y[i] + y[i-2] = sqrt(2) y[i-1]. The residue here catches
             * the grain, which a slowly changing EQ alone can't produce. */
            for (i = 2u; i < N; i++)
                grain += fm_fabsf(grv_tl[i] + grv_tl[i - 2u] - 1.41421356f * grv_tl[i - 1u]);
            for (i = 0; i < N; i += 32u) {
                float peak = 0.0f;
                for (j = 0; j < 32u; j++)
                    peak = fm_maxf(peak, fm_fabsf(grv_tl[i + j]));
                lo = fm_minf(lo, peak), hi = fm_maxf(hi, peak);
            }
        }
        grain /= (float)((N - 2u) * (NV_BLK - 6u));
        if (!k) {
            /* 0.5.11 at 60%, frame 202 of each of the first 16 packets. Pins the original band
             * decisions, not just the long-term gain of this tone. */
            static const float ref[] = {0.20470327f, 0.36227620f, 0.50000006f, 0.36227620f,
                                        0.15409508f, 0.36227620f, 0.20470318f, 0.15409508f,
                                        0.29181892f, 0.29181892f, 0.06697935f, 0.06697935f,
                                        0.36227620f, 0.15409508f, 0.36227620f, 0.27516046f};
            for (i = 0; i < sizeof ref / sizeof ref[0]; i++)
                CHECK(fm_fabsf(x[384u * i + 202u] - ref[i]) < 1e-5f);
            CHECK(grain < 0.0005f && hi > lo * 6.0f);
        } else {
            /* At full AMOUNT the surviving bands still break through, with more contrast and grain. */
            CHECK(grain > 0.003f && grain < 0.01f && hi > lo * 10.0f && hi > 0.4f);
        }
        CHECK(hi <= 0.6f && lo > 0.03f);
        /* Same movement and grain with whole-take stereo processing as with mono blocks. */
        fxi_reset(&a);
        for (i = 0; i < N * NV_BLK; i++)
            grv_nv[0][i] = y[i] = 0.5f * fm_sin_turns((float)(i & 7u) * 0.125f);
        fxi_process(&a, y, grv_nv[0], N * NV_BLK);
        for (i = 0; i < N * NV_BLK; i++)
            CHECK(x[i] == y[i] && y[i] == grv_nv[0][i]);
    }
    /* Ghost hits keep at least the 450 Hz low band's attack even if every upper band drops.
     * A surviving transient gets at most the two upper bands' 20% lift. */
    for (k = 60u; k <= 100u; k++) {
        fxi_set(&a, CX_AMOUNT, (float)k);
        fxi_reset(&a);
        for (b = 0; b < NV_BLK; b++) {
            float hit = b & 1u ? 0.025f : 0.5f;
            for (i = 0; i < N; i++)
                grv_tl[i] = i == 0u ? hit : 0.0f;
            fxi_process_mono(&a, grv_tl, N);
            CHECK(grv_tl[0] >= hit * 0.061f && grv_tl[0] <= hit * 1.2f);
        }
    }
    CHECK(fxi_cost_pm(&a, 0) > 0u && fxi_cost_pm(&a, 1) >= fxi_cost_pm(&a, 0));

    /* GLITCH alone: linked dropouts. Reset and change the buffer sizes, including a split inside an edge. */
    fxi_set(&a, CX_AMOUNT, 0);
    fxi_set(&a, CX_GLITCH, 100);
    fxi_reset(&a);
    for (i = 0; i < N * NV_BLK; i++)
        x[i] = 0.5f, y[i] = -0.25f;
    fxi_process(&a, x, y, N * NV_BLK);
    fxi_reset(&a);
    for (i = 0; i < N * NV_BLK;) {
        uint32_t n = 1u + i % 193u;
        if (n > N * NV_BLK - i)
            n = N * NV_BLK - i;
        for (j = 0; j < n; j++)
            grv_tl[j] = 0.5f, grv_tr[j] = -0.25f;
        fxi_process(&a, grv_tl, grv_tr, n);
        for (j = 0; j < n; j++, i++) {
            CHECK(x[i] == grv_tl[j] && y[i] == grv_tr[j] && y[i] == -0.5f * x[i]);
            gaps += x[i] == 0.0f;
        }
    }
    CHECK(gaps > N && gaps < N * NV_BLK / 2u);
    /* With input still sounding, settle to dry and free at either neutral setting. */
    for (b = 0; b < 2u; b++) {
        fxi_set(&a, CX_AMOUNT, 100);
        fxi_set(&a, CX_MIX, 100);
        fxi_process(&a, x, y, N);
        fxi_set(&a, CX_MIX, b ? 100 : 0);
        fxi_set(&a, CX_AMOUNT, b ? 0 : 100);
        fxi_set(&a, CX_GLITCH, b ? 0 : 100);
        for (i = 0; i < N; i++)
            grv_tl[i] = 0.125f, grv_tr[i] = -0.25f;
        fxi_process(&a, grv_tl, grv_tr, N);
        CHECK(fxi_cost_pm(&a, 1) == 0u);
        for (i = N / 2u; i < N; i++)
            CHECK(grv_tl[i] == 0.125f && grv_tr[i] == -0.25f);
        fxi_set(&a, CX_MIX, 100);
        fxi_set(&a, CX_AMOUNT, 100);
        for (i = 0; i < N; i++)
            grv_tl[i] = grv_tr[i] = 0.0f;
        fxi_process(&a, grv_tl, grv_tr, N);
        for (i = 0; i < N; i++)
            CHECK(grv_tl[i] == 0.0f && grv_tr[i] == 0.0f);
    }
    printf("     CODEC: 70 Hz %+.1f dB, 12 kHz at 30/60/100 %+.1f/%+.1f/%+.1f dB, GLITCH %u silent frames\n",
           (double)low, (double)light, (double)mid, (double)high, (unsigned)gaps);
}

/* cost meter: 0 at the neutral settings, more on the stereo path; PHASER STEREO and GATE PAN widen */
static void t_new_cost(void)
{
    static fxi_t a;
    float m[N];
    uint32_t i;
    for (i = 0; i < N; i++)
        m[i] = 0.1f;
    fxi_init(&a, grv_tmem[0], FXI_MEM_BYTES);
    fxi_type(&a, FX_PHASER);
    CHECK(!fxi_widens(&a));
    fxi_set(&a, PH_STEREO, 50);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_widens(&a));
    fxi_set(&a, PH_MIX, 0);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) == 0u);
    fxi_type(&a, FX_GATE);
    CHECK(!fxi_widens(&a));
    fxi_set(&a, GT_MODE, GT_PAN);
    fxi_process(&a, m, m, N);
    CHECK(fxi_widens(&a));
    fxi_type(&a, FX_GATE);
    fxi_set(&a, GT_DEPTH, 0);
    for (i = 0; i < 40u; i++)
        fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) == 0u);
    fxi_type(&a, FX_FUZZ);
    fxi_set(&a, FZ_MIX, 0);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) == 0u);
    fxi_type(&a, FX_SAMPLER);
    fxi_set(&a, VS_MIX, 0);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) == 0u);
    fxi_type(&a, FX_TRANSIENT);
    fxi_set(&a, TR_ATTACK, 0);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) == 0u);
    fxi_type(&a, FX_RING);
    fxi_set(&a, RM_MIX, 0);
    fxi_process_mono(&a, m, N);
    CHECK(fxi_cost_pm(&a, 0) == 0u);
    for (i = 0; i < NEW_COUNT; i++)
        CHECK(fx_cost_est(NEW_T[i]) > 0u);
}


/* idle (fx.h FXI_IDLE_FRAMES, 2026-12-01): every type sleeps once its input went silent and its own output decayed,
 * with nothing cut (until then it runs bit for bit as a slot that never sleeps; while it sleeps, that one stays under
 * -90 dBFS: the tails rang out), costs nothing asleep, and wakes on the next note in that call: the deterministic
 * types' first block matches the never-slept slot's within a hair; the others' (an LFO's phase, a noise's draws stood
 * still while asleep) steps no more than it does. TAPE's HISS, VINYL's noises and SAMPLER's NOISE fade out first */
static fxi_t grv_ia, grv_ib;
static float grv_bl[N], grv_br[N];
static void idle_tone(uint32_t i0)    /* 110 Hz from phase 0 at i0 = 0, into both pairs */
{
    uint32_t i;
    for (i = 0; i < N; i++) {
        float v = 0.5f * fm_sin_turns((float)((i0 + i) % 401u) * (1.0f / 401.0f));
        grv_tl[i] = grv_tr[i] = grv_bl[i] = grv_br[i] = v;
    }
}
static void idle_zero(void)
{
    uint32_t i;
    for (i = 0; i < N; i++)
        grv_tl[i] = grv_tr[i] = grv_bl[i] = grv_br[i] = 0.0f;
}
static float idle_step(const float *x)   /* the largest step between frames, from 0 before the block */
{
    float w = fm_fabsf(x[0]);
    uint32_t i;
    for (i = 1; i < N; i++)
        w = fm_maxf(w, fm_fabsf(x[i] - x[i - 1u]));
    return w;
}
static void idle_run(fxi_t *f, float *l, float *r, uint32_t hit)
{
    if (hit)
        fxi_duck_hit(f, 0u);
    fxi_process(f, l, r, N);
}

static void t_idle(void)
{
    uint32_t type, b, i, fails = 0, slept_at, noise;
    for (type = 1; type < FX_INSERT_COUNT; type++) {
        int exact = type == FX_SAT || type == FX_CLIP || type == FX_COMP || type == FX_EQ3 || type == FX_DJFILTER
                    || type == FX_DUCK || type == FX_FUZZ || type == FX_TRANSIENT;
        float diff = 0.0f, tail = 0.0f, sa, sb;
        int same = 1;
        fxi_init(&grv_ia, grv_tmem[0], FXI_MEM_BYTES);
        fxi_init(&grv_ib, grv_tmem[1], FXI_MEM_BYTES);
        fxi_type(&grv_ia, type);
        fxi_type(&grv_ib, type);
        if (type == FX_CHORUS)        /* (a long feedback tail) */
            fxi_set(&grv_ia, CHO_FDBK, 100.0f), fxi_set(&grv_ib, CHO_FDBK, 100.0f);
        if (type == FX_COMP)          /* (deep gain reduction to recover from) */
            fxi_set(&grv_ia, COMP_THRESH, -40.0f), fxi_set(&grv_ib, COMP_THRESH, -40.0f);
        slept_at = 0;
        noise = 0;
        /* 0.5 s of tone (DUCK keyed every 32 blocks), 5 s of silence */
        for (b = 0; b < 86u + 861u; b++) {
            uint32_t hit = b < 86u && (b & 31u) == 0u;
            if (b < 86u)
                idle_tone(b * N);
            else
                idle_zero();
            grv_ib.quiet = 0;         /* (B never sleeps) */
            idle_run(&grv_ia, grv_tl, grv_tr, hit);
            idle_run(&grv_ib, grv_bl, grv_br, hit);
            if (!slept_at) {
                for (i = 0; i < N; i++)
                    same &= grv_tl[i] == grv_bl[i] && grv_tr[i] == grv_br[i];
                if (b >= 86u && fm_maxf(fm_fabsf(grv_bl[0]), fm_fabsf(grv_bl[N / 2u])) > FXI_SILENT)
                    noise = b;        /* (the last block B still sounded in) */
                if (fxi_asleep(&grv_ia))
                    slept_at = b;
            } else {
                for (i = 0; i < N; i++)
                    tail = fm_maxf(tail, fm_maxf(fm_fabsf(grv_bl[i]), fm_fabsf(grv_br[i])));
                if (grv_tl[0] != 0.0f || grv_ia.ran || fxi_cost_pm(&grv_ia, 1) != 0u)
                    same = 0;
            }
        }
        /* the note again: A wakes in this call */
        idle_tone(0);
        grv_ib.quiet = 0;
        idle_run(&grv_ia, grv_tl, grv_tr, 0);
        idle_run(&grv_ib, grv_bl, grv_br, 0);
        for (i = 0; i < N; i++)
            diff = fm_maxf(diff, fm_maxf(fm_fabsf(grv_tl[i] - grv_bl[i]), fm_fabsf(grv_tr[i] - grv_br[i])));
        sa = fm_maxf(idle_step(grv_tl), idle_step(grv_tr));
        sb = fm_maxf(idle_step(grv_bl), idle_step(grv_br));
        printf("     idle: %-9s asleep %4.2f s into the silence (sounding to %4.2f s), the tail under it %.1e, "
               "the wake's first block off by %.1e (step %.3f / %.3f)\n", FXI_PARAMS[type][0].labels[type],
               (double)((float)((slept_at ? slept_at : 947u) - 86u) * N / GROOVE_SR),
               (double)((float)(noise > 86u ? noise - 86u : 0u) * N / GROOVE_SR), (double)tail, (double)diff,
               (double)sa, (double)sb);
        if (!slept_at || !same || tail >= FXI_SILENT || fxi_asleep(&grv_ia) || !grv_ia.ran
            || (exact ? diff > 1e-4f : sa > 1.5f * sb + 0.01f))
            fails++;
        /* (the noise floors fade out by 1.5 s: asleep by about 1.75 s; the rest 0.25 s after their tail went under
         * -90 dBFS, or once a COMP's reduction or a TRANSIENT's followers settled: within 3 s) */
        if (slept_at > 86u + (type == FX_TAPE || type == FX_VINYL || type == FX_SAMPLER ? 320u : 517u))
            fails++;
        if (type != FX_TAPE && type != FX_VINYL && type != FX_SAMPLER && type != FX_COMP && type != FX_TRANSIENT
            && slept_at > 86u + 86u)  /* (0.5 s: the -90 dB line and the 0.25 s wait) */
            fails++;
    }
    CHECK(fails == 0u);
    /* a fresh slot (a load, a reset, a new type) starts asleep: silence costs nothing from the first block */
    for (type = 1; type < FX_INSERT_COUNT; type++) {
        fxi_init(&grv_ia, grv_tmem[0], FXI_MEM_BYTES);
        fxi_type(&grv_ia, type);
        idle_zero();
        idle_run(&grv_ia, grv_tl, grv_tr, 0);
        CHECK(fxi_asleep(&grv_ia) && !grv_ia.ran && fxi_cost_pm(&grv_ia, 1) == 0u && grv_tl[0] == 0.0f);
    }
    /* a DUCK asleep wakes for its key before the input: a hit on silence, then the tone ducked as never-slept */
    fxi_init(&grv_ia, grv_tmem[0], FXI_MEM_BYTES);
    fxi_init(&grv_ib, grv_tmem[1], FXI_MEM_BYTES);
    fxi_type(&grv_ia, FX_DUCK);
    fxi_type(&grv_ib, FX_DUCK);
    for (b = 0; b < 200u; b++) {
        idle_zero();
        grv_ib.quiet = 0;
        idle_run(&grv_ia, grv_tl, grv_tr, b == 199u);
        idle_run(&grv_ib, grv_bl, grv_br, b == 199u);
        if (b == 198u)
            CHECK(fxi_asleep(&grv_ia));
    }
    CHECK(!fxi_asleep(&grv_ia));
    for (b = 0; b < 4u; b++) {
        float d = 0.0f, pk = 0.0f;
        idle_tone(b * N);
        idle_run(&grv_ia, grv_tl, grv_tr, 0);
        idle_run(&grv_ib, grv_bl, grv_br, 0);
        for (i = 0; i < N; i++)
            d = fm_maxf(d, fm_fabsf(grv_tl[i] - grv_bl[i])), pk = fm_maxf(pk, fm_fabsf(grv_bl[i]));
        CHECK(d < 1e-6f && pk < 0.45f);   /* (ducked) */
    }
}

void test_fx(void)
{
    t_idle();
    t_inserts();
    t_mono();
    t_eq_dj_comp_crush();
    t_type_switch();
    t_sat_alias();
    t_new_audible();
    t_new_clicks();
    t_fuzz_alias();
    t_gate_grid();
    t_phaser_notches();
    t_transient();
    t_sampler_band();
    t_codec();
    t_new_cost();
    t_delay();
    t_send_lag();
    t_reverb();
    t_master();
    t_punch();
    t_punch_guard();
}
