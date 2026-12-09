/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "live.h"

/* A chord's notes from the root up, at most six (-1: none): root, 3rd, 5th, 7th, 9th, then the 11th or the 13th.
 * NOTES keeps the first of them. SHAPES: semitones over the key. IN KEY: degrees of the scale over the key, stacked
 * thirds. The big chords are the playable voicings, not the whole stack: an 11th on a major third leaves the third
 * out (the two rub a minor ninth apart), a 13th leaves the 11th out (docs/DESIGN.md § Live chords and arp) */
static const int8_t SHAPE[CHD_COUNT][LIVE_CHORD_MAX] = {
    {0, -1, -1, -1, -1, -1},                                     /* OFF */
    {0, 2, 4, -1, -1, -1}, {0, 2, 4, 6, -1, -1}, {0, 2, 4, 6, 8, -1},   /* IN KEY: TRIAD 7TH 9TH */
    {0, 4, 7, -1, -1, -1}, {0, 3, 7, -1, -1, -1},                /* MAJ MIN */
    {0, 4, 7, 11, -1, -1}, {0, 3, 7, 10, -1, -1}, {0, 4, 7, 10, -1, -1},   /* MAJ7 MIN7 DOM7 */
    {0, 3, 7, 10, 14, -1},                                       /* MIN9 (0.4.2: its 5th back) */
    {0, 2, 7, -1, -1, -1}, {0, 5, 7, -1, -1, -1}, {0, 7, 12, -1, -1, -1}, {0, 12, -1, -1, -1, -1},   /* SUS2 SUS4 POWER OCT */
    {0, 2, 4, 6, 8, 10}, {0, 2, 4, 6, 8, 12},                    /* IN KEY: 11TH, 13TH (no 11th) */
    {0, 4, 7, 14, -1, -1}, {0, 3, 7, 14, -1, -1},                /* ADD9, MIN ADD9 */
    {0, 4, 7, 9, -1, -1}, {0, 3, 7, 9, -1, -1},                  /* 6, MIN6 */
    {0, 4, 7, 11, 14, -1}, {0, 4, 7, 10, 14, -1},                /* MAJ9, DOM9 */
    {0, 7, 10, 14, 17, -1}, {0, 3, 7, 10, 14, 17},               /* DOM11 (no 3rd), MIN11 */
    {0, 4, 7, 11, 14, 21}, {0, 4, 7, 10, 14, 21}, {0, 3, 7, 10, 14, 21}};   /* MAJ13, DOM13, MIN13 (no 11th) */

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
 * the major scale), so every key still makes a triad; no scale (chromatic): the major scale on the key itself (a
 * major triad, a major 7th, 9th, 11th, 13th on every key) */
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
    uint32_t c = 0, i, k, keep = live_notes(l), voi = live_voicing(l);
    root = root < 0 ? 0 : root > 127 ? 127 : root;
    if (l->chord == CHD_OFF || l->chord >= CHD_COUNT || project_is_kit(p, track)) {
        out[0] = (uint8_t)root;
        return 1;
    }
    if (!CHD_IN_KEY(l->chord)) {
        for (i = 0; i < LIVE_CHORD_MAX; i++)
            if (SHAPE[l->chord][i] >= 0)
                n[c++] = root + SHAPE[l->chord][i];
    } else {
        uint32_t sc = chord_scale(p->scale), sr = p->root;
        if (sc == SCALE_OFF)
            sc = SCALE_MAJOR, sr = (uint32_t)root % 12u;
        for (i = 0; i < LIVE_CHORD_MAX; i++)
            if (SHAPE[l->chord][i] >= 0)
                n[c++] = i ? scale_move(sc, sr, root, SHAPE[l->chord][i]) : root;
        if (l->chord == CHD_11TH && n[1] - n[0] == 4 && n[5] - n[0] == 17) {   /* a major third under a perfect 11th */
            for (i = 1; i + 1u < c; i++)
                n[i] = n[i + 1u];
            c--;
        }
    }
    if (c > keep)                     /* NOTES: the first of them, from the root up, before they are turned */
        c = keep;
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
    if (voi == CV_SPREAD) {           /* open: the 2nd, 4th and 6th from the bottom up an octave */
        for (i = 1; i < c; i += 2u)
            n[i] += 12;
    } else if (voi == CV_DROP && c >= 2u) {   /* drop-2: the second from the top down an octave */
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

/* (0.5.5) the pitch classes of chord type `chord` on root (0..11): a bit each, as live_chord stacks it (NOTES,
 * INVERT and VOICING aside: they move notes by octaves or leave some out, the conductor's chord is the whole type) */
uint32_t live_chord_pcs(const project_t *p, uint32_t root, uint32_t chord)
{
    uint32_t i, m = 1u << (root % 12u);
    int32_t r = 60 + (int32_t)(root % 12u);
    if (chord == CHD_OFF || chord >= CHD_COUNT)
        return m;
    for (i = 1; i < LIVE_CHORD_MAX; i++) {
        int32_t x;
        if (SHAPE[chord][i] < 0)
            continue;
        if (!CHD_IN_KEY(chord)) {
            x = r + SHAPE[chord][i];
        } else {
            uint32_t sc = chord_scale(p->scale), sr = p->root;
            if (sc == SCALE_OFF)
                sc = SCALE_MAJOR, sr = root % 12u;
            x = scale_move(sc, sr, r, SHAPE[chord][i]);
        }
        m |= 1u << ((uint32_t)x % 12u);
    }
    return m;
}

/* ------------------------------------------------------------------ strum --- */
static uint32_t xs32(uint32_t x)
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

void live_strum(const live_strum_t *p, uint32_t rank, uint32_t n, int down, uint32_t seed, float *off, float *lvl)
{
    uint32_t pos = rank, x = seed | 1u, i;
    float u, f, a, o, g;
    n = n > LIVE_CHORD_MAX ? LIVE_CHORD_MAX : n;
    rank = rank < n ? rank : 0u;
    if (p->mode == STM_RANDOM && n > 1u) {   /* the chord's order from its seed: every note asks with the same one */
        uint8_t ord[LIVE_CHORD_MAX];
        for (i = 0; i < n; i++)
            ord[i] = (uint8_t)i;
        for (i = n - 1u; i > 0; i--) {
            uint32_t j;
            uint8_t t;
            x = xs32(x);
            j = (x >> 8) % (i + 1u);
            t = ord[i], ord[i] = ord[j], ord[j] = t;
        }
        pos = ord[rank];
    } else if (down) {
        pos = n - 1u - rank;
    }
    u = n > 1u ? (float)pos / (float)(n - 1u) : 0.0f;
    a = p->shape < 0.0f ? -p->shape : p->shape;
    f = p->shape > 0.0f ? 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u) : u * u * u;
    o = p->time * (u + a * (f - u));
    g = p->taper < 0.0f ? 1.0f + p->taper * LIVE_TAPER * u : 1.0f - p->taper * LIVE_TAPER * (1.0f - u);
    if (p->human > 0.0f) {            /* the note's own two throws: a little late or early, a little softer */
        x = xs32(xs32((seed ^ (rank + 1u) * 0x9E3779B9u) | 1u));
        o += p->human * LIVE_HUMAN_FRAMES * ((float)(x & 0xFFFFu) * (2.0f / 65535.0f) - 1.0f);
        g *= 1.0f - p->human * LIVE_HUMAN_LVL * (float)(x >> 16) * (1.0f / 65535.0f);
    }
    *off = o > 0.0f ? o : 0.0f;
    *lvl = g;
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

int live_arp_draws(uint32_t mode, uint32_t n, uint32_t prev)
{
    if (!n)
        return 0;
    if (mode == ARP_RANDOM)           /* (every note, a one-note list too: as it always drew) */
        return 1;
    return mode == ARP_WALK && prev > 0u && prev + 1u < n;   /* (a walk's first note and its ends: no choice) */
}

uint32_t live_arp_place(uint32_t mode, uint32_t i, uint32_t n, uint32_t prev, uint32_t x)
{
    uint32_t per, k;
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
    case ARP_RANDOM:
        return x % n;
    case ARP_CONVERGE:                /* the outside notes inward: low, high, the second, the second from the top .. */
    case ARP_DIVERGE:                 /* .. backwards: the middle outward */
        k = mode == ARP_CONVERGE ? i % n : n - 1u - i % n;
        return k & 1u ? n - 1u - k / 2u : k / 2u;
    case ARP_PINKY:                   /* the top note between every other: 1 T 2 T 3 T .. */
        if (n < 2u)
            return 0;
        k = i % (2u * n - 2u);
        return k & 1u ? n - 1u : k / 2u;
    case ARP_THUMB:                   /* the bottom note between every other: B 2 B 3 B 4 .. */
        if (n < 2u)
            return 0;
        k = i % (2u * n - 2u);
        return k & 1u ? k / 2u + 1u : 0u;
    case ARP_WALK:                    /* one place up or down: from the bottom; an end turns back */
        if (prev >= n || n < 2u)
            return 0;
        if (!prev)
            return 1;
        if (prev + 1u >= n)
            return n - 2u;
        return x >> 16 & 1u ? prev + 1u : prev - 1u;
    default:                          /* UP (sorted) and ORDER (as played) */
        return i % n;
    }
}

uint32_t live_arp_pick(uint32_t *rng, uint32_t mode, uint32_t i, uint32_t n, uint32_t prev)
{
    uint32_t x = 0;
    if (live_arp_draws(mode, n, prev)) {   /* xorshift32 */
        x = *rng ? *rng : 1u;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        *rng = x;
    }
    return live_arp_place(mode, i, n, prev, x);
}

uint32_t live_arp_cycle(uint32_t mode, uint32_t n)
{
    return (mode == ARP_UPDOWN || mode == ARP_PINKY || mode == ARP_THUMB) && n >= 2u ? 2u * n - 2u : n ? n : 1u;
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
