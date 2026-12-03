/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "live.h"

/* the SHAPES, semitones over the key (-1: none). MIN9 leaves out the 5th (a step holds 4 notes) */
static const int8_t SHAPE[CHD_COUNT - CHD_MAJ][4] = {
    {0, 4, 7, -1}, {0, 3, 7, -1}, {0, 4, 7, 11}, {0, 3, 7, 10}, {0, 4, 7, 10},   /* MAJ MIN MAJ7 MIN7 DOM7 */
    {0, 3, 10, 14}, {0, 2, 7, -1}, {0, 5, 7, -1}, {0, 7, 12, -1}, {0, 12, -1, -1}};   /* MIN9 SUS2 SUS4 POWER OCT */
/* IN KEY: scale degrees over the key, stacked thirds of the scale (the 9th without its 5th) */
static const int8_t DEGREE[3][4] = {{0, 2, 4, -1}, {0, 2, 4, 6}, {0, 2, 6, 8}};
/* IN KEY with no scale (chromatic): the major family on every key (TRIAD a major triad, 7TH a major 7th, 9TH a
 * major 9th without its 5th) */
static const int8_t CHROMA[3][4] = {{0, 4, 7, -1}, {0, 4, 7, 11}, {0, 4, 11, 14}};

static void sort_notes(int32_t *n, uint32_t c)
{
    uint32_t i, k;
    for (i = 1; i < c; i++)
        for (k = i; k > 0 && n[k - 1u] > n[k]; k--) {
            int32_t x = n[k];
            n[k] = n[k - 1u];
            n[k - 1u] = x;
        }
}

/* the scale the IN KEY chords stack in: a pentatonic or the blues stack in their seven-note parent (the minor or
 * the major scale), so every key still makes a triad */
static uint32_t chord_scale(uint32_t scale)
{
    switch (scale) {
    case SCALE_MINPENTA:
    case SCALE_BLUES:
        return SCALE_MINOR;
    case SCALE_MAJPENTA:
        return SCALE_MAJOR;
    default:
        return scale < SCALE_COUNT ? scale : SCALE_OFF;
    }
}

uint32_t live_chord(const project_t *p, uint32_t track, int32_t root, uint8_t out[LIVE_CHORD_MAX])
{
    const project_live_t *l = &p->live[GROOVE_TRK(track)];
    int32_t n[LIVE_CHORD_MAX], inv;
    uint32_t c = 0, i, k;
    root = root < 0 ? 0 : root > 127 ? 127 : root;
    if (l->chord == CHD_OFF || l->chord >= CHD_COUNT || project_is_kit(p, track)) {
        out[0] = (uint8_t)root;
        return 1;
    }
    if (l->chord >= CHD_MAJ) {
        for (i = 0; i < 4u; i++)
            if (SHAPE[l->chord - CHD_MAJ][i] >= 0)
                n[c++] = root + SHAPE[l->chord - CHD_MAJ][i];
    } else {
        uint32_t sc = chord_scale(p->scale), d = l->chord - CHD_TRIAD;
        for (i = 0; i < 4u; i++) {
            if (sc == SCALE_OFF) {
                if (CHROMA[d][i] >= 0)
                    n[c++] = root + CHROMA[d][i];
            } else if (DEGREE[d][i] >= 0) {
                n[c++] = i ? scale_move(sc, p->root, root, DEGREE[d][i]) : root;
            }
        }
    }
    sort_notes(n, c);
    /* INVERT: + the lowest note up an octave per step, - the highest down */
    for (inv = l->invert; inv > 0; inv--) {
        n[0] += 12;
        sort_notes(n, c);
    }
    for (inv = l->invert; inv < 0; inv++) {
        n[c - 1u] -= 12;
        sort_notes(n, c);
    }
    if (l->voicing == CV_SPREAD) {    /* open: the 2nd and 4th from the bottom up an octave */
        for (i = 1; i < c; i += 2u)
            n[i] += 12;
    } else if (l->voicing == CV_DROP && c >= 2u) {   /* drop-2: the second from the top down an octave */
        n[c - 2u] -= 12;
    }
    for (i = 0; i < c; i++) {         /* into MIDI's range by octaves */
        while (n[i] < 0)
            n[i] += 12;
        while (n[i] > 127)
            n[i] -= 12;
    }
    sort_notes(n, c);
    for (i = 0, k = 0; i < c; i++)    /* no repeats (an inverted OCT or POWER folds onto itself) */
        if (!k || n[i] != (int32_t)out[k - 1u])
            out[k++] = (uint8_t)n[i];
    return k;
}

float live_rate_steps(uint32_t rate)
{
    static const float STEPS[AR_COUNT] = {4.0f, 2.0f, 4.0f / 3.0f, 1.0f, 2.0f / 3.0f, 0.5f};
    return STEPS[rate < AR_COUNT ? rate : AR_16];
}

uint32_t live_rate_step_arp(uint32_t rate)
{
    return rate == AR_32 ? 1u : rate == AR_16T ? ARP_RATE_X1_5 : 0xFFu;   /* x2, x1.5 */
}

uint32_t live_rate_step_arp_at(uint32_t rate, uint32_t ticks)
{
    static const uint8_t NT[AR_COUNT] = {96, 48, 32, 24, 16, 12};   /* an arp note in ticks of 1/24 16th */
    uint32_t nt = NT[rate < AR_COUNT ? rate : AR_16], x;
    if (ticks * 2u == nt * 3u)
        return ARP_RATE_X1_5;
    if (ticks <= nt || ticks % nt)
        return 0xFFu;
    x = ticks / nt;                   /* notes a step: 2 3 4 6 8 are a step arp's rates 1..5 */
    return x == 2u ? 1u : x == 3u ? 2u : x == 4u ? 3u : x == 6u ? 4u : x == 8u ? 5u : 0xFFu;
}

uint32_t live_arp_pick(uint32_t *rng, uint32_t mode, uint32_t i, uint32_t n)
{
    uint32_t per;
    if (!n)
        return 0;
    switch (mode) {
    case ARP_DOWN:
        return n - 1u - i % n;
    case ARP_UPDOWN:
        if (n < 2u)
            return 0;
        per = 2u * n - 2u;
        i %= per;
        return i < n ? i : per - i;
    case ARP_RANDOM: {                /* xorshift32 */
        uint32_t x = *rng ? *rng : 1u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        *rng = x;
        return x % n;
    }
    default:                          /* UP (sorted) and ORDER (as played) */
        return i % n;
    }
}

uint32_t live_arp_cycle(uint32_t mode, uint32_t n)
{
    return mode == ARP_UPDOWN && n >= 2u ? 2u * n - 2u : n ? n : 1u;
}

float live_floor(float x)
{
    float t = (float)(int32_t)x;
    return t > x ? t - 1.0f : t;
}

float live_swing(float pos, uint32_t sw)
{
    float d = (float)((int32_t)sw - 50) * (1.0f / 50.0f), k = 2.0f * live_floor(pos * 0.5f), r = pos - k;
    return r <= 1.0f ? k + r * (1.0f + d) : k + 1.0f + d + (r - 1.0f) * (1.0f - d);
}

int32_t live_scale_key(const project_t *p, uint32_t w, int32_t oct)
{
    uint32_t sc = p->scale == SCALE_OFF || p->scale >= SCALE_COUNT ? SCALE_MAJOR : p->scale, root = p->root % 12u;
    int32_t n = scale_move(sc, root, 48 + (int32_t)root + 12 * oct, (int32_t)w);
    return n < 0 ? 0 : n > 127 ? 127 : n;
}
