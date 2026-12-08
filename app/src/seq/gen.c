/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include <stddef.h>
#include "gen.h"
#include "params.h"
#include "project.h"

const uint8_t GEN_EVERY_N[GEN_EVERY_PLACES] = {2, 3, 4, 6, 8, 16};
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
             ty = K[GK_TYPE];
    int32_t low;
    len = len < 1u ? 1u : len > GROOVE_MAX_STEPS ? GROOVE_MAX_STEPS : len;
    hits = K[GK_HITS] < len ? K[GK_HITS] : len;
    every = GEN_EVERY_N[K[GK_EVERY]]; /* (the places as nav keeps them: 0 .. GEN_EVERY_PLACES - 1) */
    acc = K[GK_ACCENT] ? K[GK_ACCENT] + 1u : 0u;
    rot = len - K[GK_EROT + 2u * ty] % len;   /* (the type's ROTATE: step s plays what s - rot would; RANDOM reads
                                               * no place) */
    if (op >= GK_COUNT || (op == GK_ROLL && !mel))
        return 0;                     /* (a KIT's sounds have no notes) */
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
    if (op == GK_ROLL) {             /* each trig a note of the scale, base .. RANGE octaves up, by its roll (SCALE
                                       * OFF: the major scale, as KEYS SCALE) */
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
    }
    for (s = 0; s < len; s++) {
        uint32_t i = (s + rot) % len, on;
        step_t *st = &o->st.s[s];
        uint8_t *n = o->nt.n[s];
        if (op == GK_ACCENT) {        /* every Nth note from the lane's first (a chord is one), the others none */
            if (st->flags & SF_TRIG)
                st->flags = (uint8_t)(acc && n1++ % acc == 0u ? st->flags | SF_ACCENT : st->flags & ~SF_ACCENT);
            continue;
        }
        if (op == GK_ROLL) {         /* a chord keeps its shape: its lowest note goes there; a NOTE lock follows */
            int32_t to, li, v;
            if (!(st->flags & SF_TRIG))
                continue;
            to = scale_move(sc, g->root, (int32_t)b, (int32_t)(gen_hash((uint32_t)K[GK_ROLL] << 8 | op, s) % deg));
            low = pattern_low_note(p, lane, s);
            for (k = 0; k < GROOVE_CHORD; k++)
                if (n[k] <= 127u) {
                    v = n[k] + to - low;
                    n[k] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
                }
            if (low < 0)
                n[0] = (uint8_t)to;
            li = pattern_lock_find(p, lane, s, PID_NOTE);
            if (li >= 0)              /* (one word: no lock needed) */
                p->lock[li] = LOCK_MAKE(lane, s, PID_NOTE, to);
            continue;
        }
        /* TYPE's fill. EUCLID: the running sum, hits spread evenly, the first on step 1; EVERY: a trig every N;
         * RANDOM: a step is a trig when its roll is under DENSITY, so more % only adds steps. INVERT: flipped; MUTATE:
         * one flipped.
         * Off keeps the step's data and locks (a tapped-off step's way), on gives them back; a melodic step never
         * used gets the track's note, as a tap does (core_step_toggle). A move: as it is */
        on = op != GK_TYPE     ? ((st->flags & SF_TRIG) != 0u) ^ (op == GK_INVERT || s == r)
             : ty == GT_EUCLID ? i * hits % len < hits
             : ty == GT_EVERY  ? i % every == 0u
                               : gen_hash((uint32_t)K[GK_SEED] << 8 | GK_DENSITY, s) % 100u < K[GK_DENSITY];
        if (on && !(st->flags & SF_TRIG) && mel && n[0] == 60u && n[1] == GROOVE_NOTE_NONE)
            n[0] = g->note;
        st->flags = (uint8_t)(on ? st->flags | SF_TRIG : st->flags & ~SF_TRIG);
    }
    return 1;
}

void gen_put(pattern_t *p, uint32_t lane, const gen_lane_t *o)
{
    *(gen_steps_t *)(void *)pattern_step(p, lane, 0) = o->st;   /* (a lane's 64 steps lie together, its notes too) */
    if (lane < GROOVE_TRACKS)
        *(gen_notes_t *)(void *)p->note[lane] = o->nt;
    pattern_lock_move(p, lane, o->map);   /* (the locks with their steps; SF_LOCKS as they land) */
}
