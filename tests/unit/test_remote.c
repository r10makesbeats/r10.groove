/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* r10.groove's own SysEx (core/remote.h): the frames' bytes, the telemetry lease, the text formatter; and the
 * governor's correction (core/govern.h, core_govern): its bounds and smoothing with injected measurements (the host
 * has no real timing). */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "core/remote.h"
#include "core/govern.h"

static void frames(void)
{
    static const uint8_t ON[] = {0x7D, 0x52, 0x47, 0x01, 0x0A}, OFF[] = {0x7D, 0x52, 0x47, 0x01, 0x00};
    static const uint8_t BENCH[] = {0x7D, 0x52, 0x47, 0x03}, OTHER[] = {0x7D, 0x4C, 0x47}, BAD[] = {0x7D, 0x52, 0x47, 0x81};
    uint32_t arg = 99, n, i;
    uint8_t f[RG_FRAME_MAX], tf[RG_TEL_FRAME];
    rg_tel_t t;
    CHECK(rg_parse(ON, sizeof ON, &arg) == RG_TELEMETRY && arg == 10u);
    CHECK(rg_parse(OFF, sizeof OFF, &arg) == RG_TELEMETRY && arg == 0u);
    CHECK(rg_parse(BENCH, sizeof BENCH, &arg) == RG_BENCH && arg == 0u);
    {   /* 0.2.9: the bench's kinds (a mask after the flags, 7 bits a byte, lowest first), a slot's load */
        static const uint8_t ONLY[] = {0x7D, 0x52, 0x47, 0x03, 0x01, 0x00, 0x40, 0x30};   /* song, live, livex */
        static const uint8_t SHORT[] = {0x7D, 0x52, 0x47, 0x03, 0x00, 0x02}, LOADF[] = {0x7D, 0x52, 0x47, 0x06, 0x02};
        CHECK(rg_parse(ONLY, sizeof ONLY, &arg) == RG_BENCH && arg == 1u);
        CHECK(rg_bench_only(ONLY, sizeof ONLY) == (1u << 13 | 1u << 18 | 1u << 19));
        CHECK(rg_bench_only(SHORT, sizeof SHORT) == 2u && rg_bench_only(BENCH, sizeof BENCH) == 0u);
        CHECK(rg_parse(LOADF, sizeof LOADF, &arg) == RG_LOAD && arg == 2u);
        {   /* 0.2.10: the pattern to pick first, after the mask (1..64; none, or out of range: 0) */
            static const uint8_t PAT[] = {0x7D, 0x52, 0x47, 0x03, 0x00, 0x00, 0x00, 0x50, 0x02};
            static const uint8_t BADP[] = {0x7D, 0x52, 0x47, 0x03, 0x00, 0x00, 0x00, 0x00, 0x41};
            CHECK(rg_bench_pattern(PAT, sizeof PAT) == 2u && rg_bench_only(PAT, sizeof PAT) == (1u << 18 | 1u << 20));
            CHECK(rg_bench_pattern(ONLY, sizeof ONLY) == 0u && rg_bench_pattern(BADP, sizeof BADP) == 0u);
        }
    }
    CHECK(rg_parse(OTHER, sizeof OTHER, &arg) == -1);     /* fm1-base's log: not ours */
    CHECK(rg_parse(BAD, sizeof BAD, &arg) == -1);         /* not 7-bit */
    n = rg_text_frame(f, "bench: stop first");
    CHECK(n == 5u + 17u + 1u && f[0] == 0xF0 && f[1] == 0x7D && f[2] == 0x52 && f[3] == 0x47 && f[4] == 0x10);
    CHECK(f[5] == 'b' && f[n - 1u] == 0xF7);
    n = rg_end_frame(f, 130);
    CHECK(n == 7u && f[4] == 0x11 && f[5] == 2u && f[6] == 0xF7);   /* (7 bits of the count) */
    memset(&t, 0, sizeof t);
    t.cpu[0] = 57, t.cpu[1] = 200, t.est[0] = 28, t.est[1] = 9, t.xruns = 300, t.cores = 2, t.sheds = 36;
    for (i = 0; i < RG_TEL_TRACKS; i++) {
        t.voices[i] = (uint8_t)i;
        t.engine[i] = (uint8_t)(i + 1u);
        t.peak[i] = 0.0f;
    }
    t.peak[0] = 1.0f, t.peak[1] = 0.5f, t.peak[2] = 2.0f;
    t.out = 0.1f, t.send[0] = 1e-9f, t.ratio[0] = 2.07f, t.ratio[1] = 0.7f, t.flags = RG_F_PLAYING;
    t.pwin = 130, t.pblocks = 43, t.pxruns = 20000;
    for (i = 0; i < RG_TEL_STAGES; i++)
        t.pavg[i] = (uint16_t)(10u * i), t.pmax[i] = (uint16_t)(1000u + i);
    for (i = 0; i < RG_TEL_TRACKS; i++)
        t.tavg[i] = (uint16_t)(5u * i), t.tmax[i] = (uint16_t)(300u + i), t.tv10[i] = (uint16_t)(15u + i),
        t.tvmax[i] = (uint8_t)(i + 1u);
    for (i = 0; i < RG_TEL_ED_BYTES; i++)
        t.ed[i] = (uint8_t)(i | 0x80u);   /* (the editor's block: 7 bits a byte as it goes) */
    n = rg_tel_frame(tf, &t);
    /* version 5: version 2's 55 bytes (12 tracks; version 1: 8, 43), the profile (6 + 4 a stage: version 3), the
     * tracks' voices (1 + 7 a track: version 4), then the editor's block (core/edit.h ed_tel) */
    CHECK(n == RG_TEL_FRAME && n == 61u + 6u + 4u * RG_TEL_STAGES + 1u + 7u * RG_TEL_TRACKS + RG_TEL_ED_BYTES
          && tf[4] == RG_TELEMETRY && tf[n - 1u] == 0xF7);
    CHECK(tf[5 + RG_TEL_V4_BYTES] == 0u && tf[5 + RG_TEL_V4_BYTES + 49u] == 49u);
    {
        const uint8_t *q = tf + 5 + RG_TEL_V3_BYTES;   /* (the tracks' part) */
        CHECK(q[0] == RG_TEL_TRACKS && (q[1] | q[2] << 7) == 0 && (q[3] | q[4] << 7) == 300 && q[5] == 15u
              && q[7] == 1u);
        CHECK((q[1 + 7 * 11] | q[2 + 7 * 11] << 7) == 55 && (q[3 + 7 * 11] | q[4 + 7 * 11] << 7) == 311
              && q[7 + 7 * 11] == 12u);
    }
    for (i = 1; i + 1u < n; i++)
        CHECK(tf[i] < 0x80u);
    CHECK(tf[60] == 2u && tf[61] == 43u && (tf[63] | tf[64] << 7) == 16383 && tf[65] == RG_TEL_STAGES);
    CHECK((tf[66] | tf[67] << 7) == 0 && (tf[68] | tf[69] << 7) == 1000);
    CHECK((tf[66 + 4 * 18] | tf[67 + 4 * 18] << 7) == 180 && (tf[68 + 4 * 18] | tf[69 + 4 * 18] << 7) == 1018);
    CHECK(tf[5] == 5u && tf[6] == 57u && tf[7] == 127u && tf[8] == 28u && tf[9] == 9u);
    CHECK((tf[10] | tf[11] << 7) == 300 && tf[12] == 2u);
    CHECK(tf[13] == 0u && tf[24] == 11u && tf[25] == 1u && tf[36] == 12u);   /* voices, engines: 12 each */
    CHECK(tf[37] == 0u && tf[38] == 6u && tf[39] == 0u && tf[40] == 127u);   /* 0 dB, -6 dB, clipped, silent */
    CHECK(tf[49] == 20u && tf[50] == 127u && tf[51] == 127u);
    CHECK((tf[52] | tf[53] << 7) == 36);
    CHECK((tf[54] | tf[55] << 7) == 207 && (tf[56] | tf[57] << 7) == 70);
    CHECK(tf[58] == RG_F_PLAYING && tf[59] == 127u);    /* no bench: 127 */
    CHECK(rg_db(0.001f) == 60u && rg_db(0.0f) == 127u);
}

static void lease(void)
{
    rg_lease_t l;
    uint32_t ms, sent = 0;
    memset(&l, 0, sizeof l);
    CHECK(!rg_due(&l, 0, 1));
    rg_lease(&l, 10, 1000, 1);
    for (ms = 1000; ms < 2000u; ms++)
        sent += (uint32_t)rg_due(&l, ms, 1);
    CHECK(sent == 10u);                                   /* 10 a second */
    for (ms = 2000; ms < 7000u; ms++)
        sent += (uint32_t)rg_due(&l, ms, 1);
    CHECK(sent == 50u && l.hz == 0u);                     /* off 5 s after the request: 4 s more */
    rg_lease(&l, 50, 8000, 1);
    CHECK(l.hz == RG_HZ_MAX);
    CHECK(rg_due(&l, 8000, 1));
    CHECK(!rg_due(&l, 8100, 2) && l.hz == 0u);            /* a new connection drops it */
    rg_lease(&l, 0, 9000, 2);
    CHECK(!rg_due(&l, 9000, 2));
}

static void text(void)
{
    char t[16];
    uint32_t k = 0;
    rg_cat_dec1(t, &k, sizeof t, 33.14f);
    CHECK(!strcmp(t, "33.1"));
    k = 0;
    rg_cat_dec1(t, &k, sizeof t, -0.36f);
    CHECK(!strcmp(t, "-0.4"));
    k = 0;
    rg_cat_dec1(t, &k, sizeof t, 0.0f);
    rg_cat(t, &k, sizeof t, " ");
    rg_cat_int(t, &k, sizeof t, -2147483647 - 1);
    CHECK(!strcmp(t, "0.0 -2147483648"));
    k = 0;
    rg_cat(t, &k, 6, "overflowing");
    CHECK(!strcmp(t, "overf") && k == 5u);
}

static void govern(void)
{
    gov_t g;
    uint32_t i;
    gov_init(&g);
    CHECK(g.ratio[0] == 1.0f && g.ratio[1] == 1.0f);
    for (i = 0; i < 20u; i++)                             /* 5 s of a reading at twice the estimate */
        gov_feed(&g, 0, 560.0f, 280.0f, 0.25f);
    CHECK(g.ratio[0] > 1.65f && g.ratio[0] < 1.8f);       /* (1 - e^-1.25 of the way: smoothed over seconds) */
    for (i = 0; i < 120u; i++)
        gov_feed(&g, 0, 560.0f, 280.0f, 0.25f);
    CHECK_NEAR(g.ratio[0], 2.0f, 0.01f);
    CHECK(gov_scale(&g, 0, 280) >= 558u && gov_scale(&g, 0, 280) <= 562u);
    for (i = 0; i < 400u; i++)                            /* a wild reading: held at the bound */
        gov_feed(&g, 0, 9000.0f, 100.0f, 0.25f);
    CHECK(g.ratio[0] > GOV_HI - 0.001f && g.ratio[0] <= GOV_HI);
    for (i = 0; i < 400u; i++)
        gov_feed(&g, 1, 10.0f, 300.0f, 0.25f);
    CHECK(g.ratio[1] < GOV_LO + 0.001f && g.ratio[1] >= GOV_LO);
    {
        float was = g.ratio[1];
        volatile float z = 0.0f;
        gov_feed(&g, 1, 900.0f, 30.0f, 0.25f);            /* under GOV_MIN_PM of estimate: not fed */
        gov_feed(&g, 1, z / z, 300.0f, 0.25f);            /* not a number: not fed */
        CHECK(g.ratio[1] == was && g.fed[1] == 400u);
    }
    CHECK(gov_scale(&g, 1, 1000) >= 700u && gov_scale(&g, 1, 1000) <= 701u);
}

/* core_govern: the render's sums against the platform's reading, with the second core's wait taken off the first */
static void core_corr(void)
{
    uint32_t i;
    fx_reset();
    for (i = 0; i < 400u; i++) {                          /* 100 s of quarter seconds, 43 blocks each */
        F_core.acc.n += 43u;
        F_core.acc.est[0] += 43u * 280u;                  /* the estimate: 28 % on core 1 */
        F_core.acc.est[1] += 43u * 100u;
        F_core.acc.wait += 43u * 139u * 20u;              /* core 1 waited 2 % of each block for core 2 */
        F_core.acc.jobn += 43u;
        F_core.acc.job += 43u * 139u * 250u;              /* the job: 25 % of a block, est 10 % */
        F_core.acc.jest += 43u * 100u;
        core_govern(&F_core, 58, 0.25f, 1);               /* the platform: 58 % (the wait in it) */
    }
    CHECK_NEAR(F_core.gov.ratio[0], 2.0f, 0.03f);         /* (580 - 20) / 280 */
    CHECK_NEAR(F_core.gov.ratio[1], 2.5f, 0.03f);
    CHECK(F_core.gov.ratio[GOV_SER] == F_core.gov.ratio[GOV_C1]);   /* (no clock: the serial part as the rest) */
    F_core.acc.n += 43u;
    F_core.acc.est[0] += 43u * 280u;
    core_govern(&F_core, 10, 0.25f, 0);                   /* stopped: held */
    CHECK_NEAR(F_core.gov.ratio[0], 2.0f, 0.03f);
    core_reload(&F_core);                                 /* a load keeps the chip's correction */
    CHECK_NEAR(F_core.gov.ratio[1], 2.5f, 0.03f);
    /* 0.2.9: every block split and on the render's clock: the first core's parallel part (the block's start to its
     * wait: 30 % against 20 % estimated) and its serial part (the rest of its 58 % less the 2 % wait: 26 % against
     * the 8 % left of its 28 % estimate) each get their own ratio */
    gov_init(&F_core.gov);
    for (i = 0; i < 400u; i++) {
        F_core.acc.n += 43u;
        F_core.acc.est[0] += 43u * 280u;
        F_core.acc.wait += 43u * 139u * 20u;
        F_core.acc.pren += 43u;
        F_core.acc.pre += 43u * 139u * 300u;
        F_core.acc.pest += 43u * 200u;
        core_govern(&F_core, 58, 0.25f, 1);
    }
    CHECK_NEAR(F_core.gov.ratio[GOV_C1], 1.5f, 0.03f);
    CHECK_NEAR(F_core.gov.ratio[GOV_SER], 3.0f, 0.03f);   /* (260 / 80 = 3.25: held to GOV_HI) */
    CHECK(F_core.gov.ratio[GOV_C2] == 1.0f);
    F_core.acc.n += 43u;                                  /* a window of both kinds of block: no reading */
    F_core.acc.est[0] += 43u * 280u;
    F_core.acc.pren += 20u;
    F_core.acc.pre += 20u * 139u * 900u;
    F_core.acc.pest += 20u * 200u;
    core_govern(&F_core, 90, 0.25f, 1);
    CHECK_NEAR(F_core.gov.ratio[GOV_C1], 1.5f, 0.03f);
    gov_init(&F_core.gov);
}

/* the corrected estimate sheds where the raw one would not: chords on three tracks of one core, under 850 raw */
static void sheds(void)
{
    static float l[GROOVE_BLOCK], r[GROOVE_BLOCK];
    uint32_t b, raw, i, t;
    fx_reset();
    for (t = 3; t < 6u; t++)                              /* VA, FM2, STRINGS: 3 notes each */
        for (i = 0; i < 3u; i++)
            vpool_note_on(&F_core.vp, t, t, 48u + 5u * i, 100, 0);
    for (b = 0; b < 8u; b++)
        core_render(&F_core, l, r, GROOVE_BLOCK);
    raw = F_core.vp.sheds;
    CHECK(raw == 0u && F_core.mix.total_pm < MIX_CORE_PM && F_core.mix.total_pm > 300u);
    for (i = 0; i < 3u; i++)
        vpool_note_off(&F_core.vp, 3, 3, 48u + 5u * i);   /* released: the governor's to shed */
    F_core.gov.ratio[0] = GOV_HI;
    for (b = 0; b < 4u; b++)
        core_render(&F_core, l, r, GROOVE_BLOCK);
    CHECK(F_core.vp.sheds > raw);
}

void test_remote(void)
{
    frames();
    lease();
    text();
    govern();
    core_corr();
    sheds();
}
