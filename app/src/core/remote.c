/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "remote.h"
#include "fastmath.h"

int rg_parse(const uint8_t *p, uint32_t n, uint32_t *arg)
{
    uint32_t i;
    if (n < 4u || p[0] != RG_ID0 || p[1] != RG_ID1 || p[2] != RG_ID2)
        return -1;
    for (i = 3; i < n; i++)
        if (p[i] & 0x80u)
            return -1;
    if (arg)
        *arg = n > 4u ? p[4] : 0u;
    return (int)p[3];
}

uint32_t rg_bench_only(const uint8_t *p, uint32_t n)
{
    uint32_t i, m = 0;
    for (i = 0; i < 3u && 5u + i < n; i++)
        m |= (uint32_t)(p[5u + i] & 0x7Fu) << (7u * i);
    return m;
}

uint32_t rg_bench_pattern(const uint8_t *p, uint32_t n) { return n > 8u && p[8] <= 64u ? p[8] : 0u; }

void rg_lease(rg_lease_t *l, uint32_t hz, uint32_t now, uint32_t session)
{
    if (hz > RG_HZ_MAX)
        hz = RG_HZ_MAX;
    if (hz && l->hz != hz)
        l->next = now;                /* (a new rate: the first frame at once) */
    l->hz = hz;
    l->until = now + RG_LEASE_MS;
    l->session = session;
}

int rg_due(rg_lease_t *l, uint32_t now, uint32_t session)
{
    uint32_t per;
    if (!l->hz)
        return 0;
    if (session != l->session || (int32_t)(now - l->until) >= 0) {
        l->hz = 0;                    /* the computer went, or stopped asking */
        return 0;
    }
    if ((int32_t)(now - l->next) < 0)
        return 0;
    per = 1000u / l->hz;
    l->next += per;
    if ((int32_t)(now - l->next) >= 0)
        l->next = now + per;          /* (behind by a whole period: no burst to catch up) */
    return 1;
}

uint32_t rg_u7(uint32_t v) { return v > 127u ? 127u : v; }

uint32_t rg_db(float peak)
{
    float db;
    if (!(peak > 5.0e-7f))            /* (under -126 dB, or not a number) */
        return 127u;
    db = -6.0205999f * fm_log2f(peak);
    return db <= 0.0f ? 0u : db >= 126.0f ? 126u : (uint32_t)(db + 0.5f);
}

static uint32_t head(uint8_t *o, uint32_t cmd)
{
    o[0] = 0xF0u, o[1] = RG_ID0, o[2] = RG_ID1, o[3] = RG_ID2, o[4] = (uint8_t)cmd;
    return 5u;
}

static void u14(uint8_t *o, uint32_t v)
{
    v = v > 16383u ? 16383u : v;
    o[0] = (uint8_t)(v & 127u);
    o[1] = (uint8_t)(v >> 7);
}

static uint32_t ratio100(float r)
{
    return r > 0.0f && r < 163.0f ? (uint32_t)(r * 100.0f + 0.5f) : 0u;
}

uint32_t rg_tel_frame(uint8_t out[RG_TEL_FRAME], const rg_tel_t *t)
{
    uint8_t *b = out + head(out, RG_TELEMETRY);
    uint32_t i;
    b[0] = RG_TEL_VERSION;
    b[1] = (uint8_t)rg_u7(t->cpu[0]);
    b[2] = (uint8_t)rg_u7(t->cpu[1]);
    b[3] = (uint8_t)rg_u7(t->est[0]);
    b[4] = (uint8_t)rg_u7(t->est[1]);
    u14(b + 5, t->xruns);
    b[7] = (uint8_t)rg_u7(t->cores);
    for (i = 0; i < RG_TEL_TRACKS; i++) {
        b[8 + i] = (uint8_t)rg_u7(t->voices[i]);
        b[8 + RG_TEL_TRACKS + i] = (uint8_t)rg_u7(t->engine[i]);
        b[8 + 2u * RG_TEL_TRACKS + i] = (uint8_t)rg_db(t->peak[i]);
    }
    b += 8u + 3u * RG_TEL_TRACKS;     /* (version 1's byte 32 on: the same, 12 later) */
    b[0] = (uint8_t)rg_db(t->out);
    b[1] = (uint8_t)rg_db(t->send[0]);
    b[2] = (uint8_t)rg_db(t->send[1]);
    u14(b + 3, t->sheds);
    u14(b + 5, ratio100(t->ratio[0]));
    u14(b + 7, ratio100(t->ratio[1]));
    b[9] = (uint8_t)(t->flags & 127u);
    b[10] = (uint8_t)(t->bench_total ? t->bench_done * 100u / t->bench_total : 127u);
    b += 11;                          /* version 3: the stage profile */
    b[0] = (uint8_t)(t->pwin & 127u);
    u14(b + 1, t->pblocks);
    u14(b + 3, t->pxruns);
    b[5] = (uint8_t)RG_TEL_STAGES;
    for (i = 0; i < RG_TEL_STAGES; i++) {
        u14(b + 6u + 4u * i, t->pavg[i]);
        u14(b + 8u + 4u * i, t->pmax[i]);
    }
    b += 6u + 4u * RG_TEL_STAGES;     /* version 4: each track's voices */
    b[0] = (uint8_t)RG_TEL_TRACKS;
    for (i = 0; i < RG_TEL_TRACKS; i++) {
        u14(b + 1u + 7u * i, t->tavg[i]);
        u14(b + 3u + 7u * i, t->tmax[i]);
        u14(b + 5u + 7u * i, t->tv10[i]);
        b[7u + 7u * i] = (uint8_t)rg_u7(t->tvmax[i]);
    }
    b += 1u + 7u * RG_TEL_TRACKS;     /* version 5: the editor's block */
    for (i = 0; i < RG_TEL_ED_BYTES; i++)
        b[i] = (uint8_t)(t->ed[i] & 127u);
    b[RG_TEL_ED_BYTES] = 0xF7u;
    return RG_TEL_FRAME;
}

uint32_t rg_text_frame(uint8_t out[RG_FRAME_MAX], const char *text)
{
    uint32_t k = head(out, RG_TEXT), i;
    for (i = 0; text[i] && i < RG_TEXT_MAX; i++)
        out[k++] = (uint8_t)(text[i] & 127);
    out[k++] = 0xF7u;
    return k;
}

uint32_t rg_end_frame(uint8_t out[8], uint32_t lines)
{
    uint32_t k = head(out, RG_END);
    out[k++] = (uint8_t)(lines & 127u);
    out[k++] = 0xF7u;
    return k;
}

void rg_cat(char *t, uint32_t *k, uint32_t max, const char *s)
{
    uint32_t i = *k;
    while (*s && i + 1u < max)
        t[i++] = *s++;
    t[i] = 0;
    *k = i;
}

void rg_cat_int(char *t, uint32_t *k, uint32_t max, int32_t v)
{
    char d[12];
    uint32_t n = 0, u = v < 0 ? (uint32_t)(-(v + 1)) + 1u : (uint32_t)v;
    char s[14];
    uint32_t j = 0;
    do {
        d[n++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u);
    if (v < 0)
        s[j++] = '-';
    while (n)
        s[j++] = d[--n];
    s[j] = 0;
    rg_cat(t, k, max, s);
}

void rg_cat_dec1(char *t, uint32_t *k, uint32_t max, float v)
{
    int32_t x;
    uint32_t a;
    if (!(v == v))
        v = 0.0f;
    v = v > 1.0e8f ? 1.0e8f : v < -1.0e8f ? -1.0e8f : v;
    x = (int32_t)(v * 10.0f + (v < 0.0f ? -0.5f : 0.5f));
    a = x < 0 ? (uint32_t)-x : (uint32_t)x;
    if (x < 0)
        rg_cat(t, k, max, "-");
    rg_cat_int(t, k, max, (int32_t)(a / 10u));
    rg_cat(t, k, max, ".");
    rg_cat_int(t, k, max, (int32_t)(a % 10u));
}
