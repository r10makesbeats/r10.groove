/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include <stddef.h>
#include "gen.h"
#include "params.h"
#include "project.h"

const uint8_t GEN_EVERY_N[GEN_EVERY_PLACES] = {2, 3, 4, 6, 8, 16};
/* BREAK's styles: each part's 16 steps from beat 1, a weight a step: 9 always (the style's core), 1-8 a candidate,
 * heard at BUSY (kick, hats) or GHOST (the snare's ghost row) x weight / 8, 0 never. Rows: KICK, SNARE, GHOST, HATS.
 * The kick never lands on the snare's core (the backbeat's own space) */
static const char BRK[GS_COUNT][4][17] = {
    {"9020000604940430", "0000900000009000", "0003002003030042", "9393939393939395"},    /* BOOM */
    {"9000000400900020", "0000900000009000", "0000002000020003", "9030903090309030"},    /* LAZY: late */
    {"9000040000300404", "0000000090000000", "0000300000030030", "9090909090909090"},    /* HALF: the snare on 3 */
    {"9090000000960000", "0000900000009000", "0000000606000004", "9393939393939393"},    /* BREAK */
    {"9000003000900040", "0000900000009000", "0003000300030303", "9696969696969696"}};   /* SHUFFLE */
/* .. each part's micro (1/24 step) on the even and the odd 16ths: LAZY's snare and hats behind the beat, SHUFFLE's
 * odd 16ths pushed toward the triplet */
static const int8_t BRK_MICRO[GS_COUNT][GP_COUNT][2] = {
    {{0, 0}, {0, 0}, {0, 2}}, {{0, 0}, {3, 3}, {2, 3}}, {{0, 0}, {0, 0}, {0, 0}}, {{0, 0}, {0, 0}, {0, 0}},
    {{0, 0}, {0, 6}, {0, 6}}};

uint32_t gen_part(uint32_t gm)
{
    /* by rank: kicks, snares (a clap, a rim after), hats (closed, pedal, open), shakers, a tambourine, a cabasa, a ride */
    static const uint8_t GM[13] = {36, 35, 38, 40, 39, 37, 42, 44, 46, 70, 54, 69, 51};
    uint32_t i;
    for (i = 0; i < sizeof GM; i++)
        if (GM[i] == gm)
            return i << 2 | (i < 2u ? GP_KICK : i < 6u ? GP_SNARE : GP_HATS);
    return GEN_NONE;
}

/* MAP: a part's weight at a 32nd (0..31) of the map at X Y (0..256: the nodes 64 apart), bilinear between the four
 * nodes around */
static uint32_t map_at(uint32_t x, uint32_t y, uint32_t part, uint32_t t)
{
    uint32_t i = x >> 6 < 3u ? x >> 6 : 3u, j = y >> 6 < 3u ? y >> 6 : 3u, fx = x - i * 64u, fy = y - j * 64u,
             o = part * 32u + t;
    const uint8_t *a = GEN_MAP[i * 5u + j];
    uint32_t top = (a[o] * (64u - fx) + a[o + 480u] * fx) >> 6, bot = (a[o + 96u] * (64u - fx) + a[o + 576u] * fx) >> 6;
    return (top * (64u - fy) + bot * fy) >> 6;
}

/* MAP's and BREAK's step s on g->part: a hit (1) with its accent, micro (and BREAK's velocity) written into st */
static uint32_t drums(const gen_t *g, uint32_t s, step_t *st)
{
    const uint8_t *K = g->k;
    uint32_t k = s & 15u, pt = g->part, e, o, w, d;
    if (K[GK_TYPE] == GT_MAP) {       /* a hit over 255 - DENSITY; a 32nd's (the odd ones) half a step late; over 192 an
                                       * accent */
        uint32_t x = K[GK_X] * 256u / 100u, y = K[GK_Y] * 256u / 100u, th = 255u - K[GK_MDENS + pt] * 255u / 100u;
        e = map_at(x, y, pt, 2u * k);
        o = map_at(x, y, pt, 2u * k + 1u);
        w = e > th ? e : o > th ? o : 0u;
        if (!w)
            return 0;
        st->micro = (int8_t)(e > th ? 0 : 12);
        st->flags = (uint8_t)(w > 192u ? st->flags | SF_ACCENT : st->flags & ~SF_ACCENT);
        return 1;
    }
    {                                 /* BREAK: the core, then the candidates at BUSY (GHOST) x weight / 8 */
        const char(*B)[17] = BRK[K[GK_STYLE] % GS_COUNT];
        uint32_t core = B[1][k] == '9', vel;
        d = gen_hash((uint32_t)K[GK_STYLE] << 4 | pt, s) % 100u;   /* (the same roll each time: no SEED) */
        w = (uint32_t)(B[pt == GP_HATS ? 3u : pt][k] - '0');
        if (pt == GP_SNARE && !core) {   /* (the ghost row) */
            w = (uint32_t)(B[2][k] - '0');
            if (d * 8u >= w * K[GK_GHOST])
                return 0;
            vel = 24u + 4u * w;
        } else {
            if (!w || (pt == GP_KICK && core) || (w < 9u && d * 8u >= w * K[GK_BUSY]))
                return 0;
            vel = pt == GP_KICK ? (w == 9u ? 120u : 64u + 6u * w)
                  : pt == GP_SNARE ? 118u
                  : (k & 3u ? k & 1u ? 52u + 2u * w : 80u : 96u) + (d & 7u) - 3u;
        }
        st->vel = (uint8_t)vel;
        st->micro = BRK_MICRO[K[GK_STYLE] % GS_COUNT][pt][k & 1u];
        st->flags &= (uint8_t)~SF_ACCENT;
        return 1;
    }
}

/* a trig's note to `to`: a chord keeps its shape (its lowest note goes there), a NOTE lock follows */
static void note_to(pattern_t *p, uint32_t lane, uint32_t s, uint8_t *n, int32_t to)
{
    int32_t low = -1, li, v;
    uint32_t k;
    for (k = 0; k < GROOVE_CHORD; k++)
        if (n[k] <= 127u && (low < 0 || n[k] < low))
            low = n[k];
    for (k = 0; k < GROOVE_CHORD; k++)
        if (n[k] <= 127u) {
            v = n[k] + to - low;
            n[k] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
        }
    if (low < 0)
        n[0] = (uint8_t)to;
    li = pattern_lock_find(p, lane, s, PID_NOTE);
    if (li >= 0)                      /* (one word: no lock needed) */
        p->lock[li] = LOCK_MAKE(lane, s, PID_NOTE, to);
}

/* LEARN: the next note after cur in the learnt line (cur < 0: any), one of its followers by the roll r */
static int32_t learn_next(const uint8_t *src, uint32_t len, int32_t cur, uint32_t r)
{
    uint32_t i, m = 0, j;
    for (i = 0; i < len; i++)
        m += src[i] <= 127u && (cur < 0 || src[i] == (uint32_t)cur);
    if (!m)                           /* (never: LEARN wants 3 notes) */
        return cur < 0 ? 60 : learn_next(src, len, -1, r);
    for (j = r % m, i = 0;; i++)
        if (src[i] <= 127u && (cur < 0 || src[i] == (uint32_t)cur) && !j--)
            break;
    for (j = cur < 0 ? i : (i + 1u) % len; src[j] > 127u; j = (j + 1u) % len)
        ;
    return src[j];
}
/* (gen_step4_t, gen_chord_t: a pattern's steps on 4 bytes, its chords on 2; pattern_t is word aligned: its locks) */
typedef char gen_aligned_[offsetof(pattern_t, mel) % 4u == 0u && offsetof(pattern_t, kit) % 4u == 0u
                          && offsetof(pattern_t, note) % 2u == 0u ? 1 : -1];

/* a few multiply-xorshift rounds: no table, the same on every build */
uint32_t gen_hash(uint32_t seed, uint32_t i)
{
    uint32_t x = seed * 0x9E3779B1u ^ (i + 1u) * 0x85EBCA77u;
    x ^= x >> 15;
    x *= 0x2C1B3C6Du;
    x ^= x >> 12;
    x *= 0x297A2D39u;
    return x ^ x >> 15;
}

uint32_t gen_run(pattern_t *p, uint32_t lane, uint32_t len, gen_t *g, gen_lane_t *o)
{
    const uint8_t *K = g->k;
    const gen_step4_t *L = pattern_step_c(p, lane, 0);   /* (a lane's 64 steps lie together, its notes too) */
    const gen_chord_t *N = (const gen_chord_t *)(const void *)p->note[lane < GROOVE_TRACKS ? lane : 0];
    gen_chord_t *ON = (gen_chord_t *)(void *)o->nt.n;
    uint32_t s, k, n1 = 0, op = g->op, r = 64u, mel = lane < GROOVE_TRACKS, sc = 0, deg = 1, b = 0, hits, every, acc, rot,
             ty = K[GK_TYPE], nt = K[GK_NTYPE], ret = 1, reg = 0, cnt[2][2] = {{0, 0}, {0, 0}}, was = 0;
    int32_t low, cur = -1;
    len = len < 1u ? 1u : len > GROOVE_MAX_STEPS ? GROOVE_MAX_STEPS : len;
    if (!g->src_ok && mel) {          /* (LEARN's line: the lane as the preview found it) */
        for (s = 0; s < GROOVE_MAX_STEPS; s++)
            g->src[s] = (uint8_t)pattern_low_note(p, lane, s);
        g->src_ok = 1;
    }
    hits = K[GK_HITS] < len ? K[GK_HITS] : len;
    every = GEN_EVERY_N[K[GK_EVERY]]; /* (the places as nav keeps them: 0 .. GEN_EVERY_PLACES - 1) */
    acc = K[GK_ACCENT] ? K[GK_ACCENT] + 1u : 0u;
    rot = ty < GT_MAP ? len - K[GK_EROT + 2u * ty] % len : 0u;   /* (the type's ROTATE: step s plays what s - rot would) */
    if (op >= GK_COUNT || (op == GK_ROLL && !mel) || (op == GK_STRONG && mel))
        return 0;                     /* (NOTES is melodic, HATS a KIT sound) */
    for (s = 0; s < GROOVE_MAX_STEPS; s++)
        o->map[s] = (int8_t)s;
    if (op == GK_MUTATE) {            /* two random steps: a trig and a rest change places (the trig moves with its
                                       * data), else the first flips */
        r = gen_hash((uint32_t)K[GK_SEED] << 8 | op, K[GK_MUTATE]);
        s = r % len;
        k = (r >> 16) % len;
        r = (L[s].flags ^ L[k].flags) & SF_TRIG;
        o->map[s] = (int8_t)(r ? k : s);
        o->map[k] = (int8_t)(r ? s : k);
        r = r ? 64u : s;              /* (the step to flip; 64: none) */
    }
    if (op == GK_SHIFT || op == GK_REVERSE)   /* a step later (or earlier), wrapping; the mirror */
        for (s = 0; s < len; s++)
            o->map[s] = (int8_t)(op == GK_REVERSE ? len - 1u - s : (s + len + (uint32_t)(int32_t)g->dir) % len);
    for (s = 0; s < GROOVE_MAX_STEPS; s++) {   /* the lane, each step where the map puts it */
        *(gen_step4_t *)&o->st.s[o->map[s]] = L[s];
        ON[o->map[s]] = N[s];         /* (a KIT's: lane 0's notes, never put back) */
    }
    if (op == GK_ROLL) {             /* GEN 3's notes from the scale, base .. RANGE octaves up (SCALE OFF: the major
                                       * scale, as KEYS SCALE) */
        sc = g->scale && g->scale < SCALE_COUNT ? g->scale : SCALE_MAJOR;
        if (g->base > 127u) {         /* (once a visit: the rolls do not climb on their own lowest notes) */
            for (low = 128, s = 0; s < len; s++) {
                int32_t l = pattern_low_note(p, lane, s);
                low = (uint32_t)l < (uint32_t)low ? l : low;
            }
            g->base = (uint8_t)(low < 128 ? low : g->note);
        }
        b = (uint32_t)scale_snap(sc, g->root, g->base);
        for (; deg < 12u && scale_move(sc, g->root, (int32_t)b, (int32_t)deg) < (int32_t)b + 12; deg++)
            ;                         /* (the scale's degrees an octave) */
        deg *= K[GK_RANGE] ? K[GK_RANGE] : 1u;
        if (nt == GN_LEARN) {         /* the learnt line's hit / rest chain (round the lane); under 3 notes: LOOP */
            for (s = 0; s < len; s++)
                cnt[g->src[s] <= 127u][g->src[(s + 1u) % len] <= 127u]++;
            if (cnt[1][0] + cnt[1][1] < 3u)
                nt = GN_LOOP, ret = 2;
        }
        was = g->src[len - 1u] <= 127u;   /* (LEARN: the chain from the lane's last step) */
        if (nt == GN_LOOP)            /* a 16-bit register from SEED, round LENGTH 16 times unchanged (its history the
                                       * loop's own) */
            for (reg = gen_hash((uint32_t)K[GK_NSEED] << 8 | GN_LOOP, 0) & 0xFFFFu, s = 0; s < 16u; s++)
                reg = (reg << 1 | (reg >> ((K[GK_LENGTH] - 1u) & 15u) & 1u)) & 0xFFFFu;
    }
    for (s = 0; s < len; s++) {
        uint32_t i = (s + rot) % len, on;
        step_t *st = &o->st.s[s];
        uint8_t *n = o->nt.n[s];
        if (op == GK_STRONG) {        /* HATS: change only the trig and its velocity, even on an odd LEN */
            uint8_t vel = K[s & 1u ? GK_HGHOST : s & 2u ? GK_SOFT : GK_STRONG];
            if (vel) {
                st->vel = vel;
                st->flags |= SF_TRIG;
            } else
                st->flags &= (uint8_t)~SF_TRIG;
            continue;
        }
        if (op == GK_ACCENT) {        /* every Nth note from the lane's first (a chord is one), the others none */
            if (st->flags & SF_TRIG)
                st->flags = (uint8_t)(acc && n1++ % acc == 0u ? st->flags | SF_ACCENT : st->flags & ~SF_ACCENT);
            continue;
        }
        if (op == GK_ROLL) {         /* RANDOM: each trig a degree by its roll. LOOP: the register's low byte over the
                                       * degrees, then a step along: its LENGTH-th bit comes round, flipped at CHANGE %.
                                       * LEARN: hit or rest by the line's chain, a note one of the last note's followers */
            int32_t to;
            r = gen_hash((uint32_t)K[nt == GN_RANDOM ? GK_ROLL : GK_NSEED] << 8 | (12u + nt), s);   /* (12: 0.5.1's) */
            if (nt == GN_LOOP) {
                to = scale_move(sc, g->root, (int32_t)b, (int32_t)((reg & 0xFFu) * deg >> 8));
                reg = (reg << 1 | ((reg >> ((K[GK_LENGTH] - 1u) & 15u) & 1u) ^ (r % 100u < K[GK_CHANGE]))) & 0xFFFFu;
            } else if (nt == GN_LEARN) {
                k = cnt[was][0] + cnt[was][1];
                was = k && r % k < cnt[was][1];
                st->flags = (uint8_t)(was ? st->flags | SF_TRIG : st->flags & ~SF_TRIG);
                if (!was)
                    continue;
                to = cur = learn_next(g->src, len, cur, r >> 8);
            } else
                to = scale_move(sc, g->root, (int32_t)b, (int32_t)(r % deg));
            if (st->flags & SF_TRIG)
                note_to(p, lane, s, n, to);
            continue;
        }
        /* TYPE's fill. EUCLID: the running sum, hits spread evenly, the first on step 1; EVERY: a trig every N;
         * RANDOM: a step is a trig when its roll (turned by ROTATE too) is under DENSITY, so more % only adds steps;
         * MAP and BREAK: drums(). INVERT: flipped; MUTATE: one flipped. Off keeps the step's data and locks (a
         * tapped-off step's way), on gives them back; a melodic step never used gets the track's note, as a tap does
         * (core_step_toggle). A move: as it is */
        on = op != GK_TYPE     ? ((st->flags & SF_TRIG) != 0u) ^ (op == GK_INVERT || s == r)
             : ty == GT_EUCLID ? i * hits % len < hits
             : ty == GT_EVERY  ? i % every == 0u
             : ty == GT_RANDOM ? gen_hash((uint32_t)K[GK_SEED] << 8 | GK_DENSITY, i) % 100u < K[GK_DENSITY]
                               : drums(g, s, st);
        if (on && !(st->flags & SF_TRIG) && mel && n[0] == 60u && n[1] == GROOVE_NOTE_NONE)
            n[0] = g->note;
        st->flags = (uint8_t)(on ? st->flags | SF_TRIG : st->flags & ~SF_TRIG);
    }
    return ret;
}

void gen_put(pattern_t *p, uint32_t lane, const gen_lane_t *o)
{
    *(gen_steps_t *)(void *)pattern_step(p, lane, 0) = o->st;   /* (a lane's 64 steps lie together, its notes too) */
    if (lane < GROOVE_TRACKS)
        *(gen_notes_t *)(void *)p->note[lane] = o->nt;
    pattern_lock_move(p, lane, o->map);   /* (the locks with their steps; SF_LOCKS as they land) */
}
