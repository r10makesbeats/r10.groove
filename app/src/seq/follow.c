/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats
 * fol_root is Skiff's (illuminus5/skiff, firmware/src/follow.c, GPL-3.0-only), the rest after its fol_note: NOTICE */
#include "follow.h"
#include "live.h"

uint32_t fol_root(uint32_t pc, uint32_t lo)
{
    uint32_t i, best = lo % 12u, top = 0;
    for (i = 0; i < 12u; i++) {
        uint32_t r = (lo + i) % 12u, m, s;
        if (!((pc >> r) & 1u))
            continue;
        m = (pc >> r | pc << (12u - r)) & 0xFFFu;      /* the chord from r: bit i, i semitones above it */
        s = ((m >> 7) & 1u) * 4u + (((m >> 3) | (m >> 4)) & 1u) * 2u + ((m >> 6) & 1u);
        if (s > top) {
            top = s;
            best = r;
        }
    }
    return best;
}

void fol_of_notes(const uint8_t *notes, uint32_t n, fol_chord_t *out)
{
    uint32_t i, lo = 127, pc = 0;
    for (i = 0; i < n; i++) {
        pc |= 1u << (notes[i] % 12u);
        lo = notes[i] < lo ? notes[i] : lo;
    }
    out->pc = (uint16_t)pc;
    out->root = (uint8_t)(pc ? fol_root(pc, lo) : 0u);
    out->rsv = 0;
}

int32_t fol_shift(uint32_t from, uint32_t to)
{
    int32_t d = (int32_t)((to % 12u + 12u - from % 12u) % 12u);
    return d > 6 ? d - 12 : d;
}

uint32_t fol_fit(uint32_t note, uint32_t pc)
{
    uint32_t i;
    int32_t x = (int32_t)note;
    if (!(pc & 0xFFFu))
        return note;
    for (i = 0; i <= 6u; i++) {       /* the nearest of its notes; a tie: the lower */
        int32_t lo = x - (int32_t)i, hi = x + (int32_t)i;
        if ((pc >> ((note + 120u - i) % 12u)) & 1u)
            return (uint32_t)(lo < 0 ? hi : lo);
        if ((pc >> ((note + i) % 12u)) & 1u)
            return (uint32_t)(hi > 127 ? lo : hi);
    }
    return note;
}

uint32_t fol_apply(uint8_t *notes, uint32_t n, uint32_t ref, const fol_chord_t *L, uint32_t fit)
{
    int32_t d = fol_shift(ref, L->root);
    uint32_t i, k, m = 0;
    for (i = 0; i < n; i++) {
        int32_t x = (int32_t)notes[i] + d;
        while (x < 0)                 /* (out of MIDI's range: by octaves, as a chord folds) */
            x += 12;
        while (x > 127)
            x -= 12;
        if (fit == FIT_TONES)
            x = (int32_t)fol_fit((uint32_t)x, L->pc);
        for (k = 0; k < m && notes[k] != (uint8_t)x; k++)
            ;
        if (k == m)
            notes[m++] = (uint8_t)x;
    }
    return m;
}

/* the chord of step st's notes on lane (none: 0) */
static int step_chord(const pattern_t *p, uint32_t lane, uint32_t st, fol_chord_t *out)
{
    const uint8_t *nt = p->note[lane][st];
    uint8_t v[GROOVE_CHORD];
    uint32_t k, n = 0;
    if (!(p->mel[lane][st].flags & SF_TRIG))
        return 0;
    for (k = 0; k < GROOVE_CHORD; k++)
        if (nt[k] <= 127u)
            v[n++] = nt[k];
    if (!n)
        return 0;
    fol_of_notes(v, n, out);
    return 1;
}

int fol_ref(const pattern_t *p, uint32_t lane, uint32_t len, uint32_t *root)
{
    uint32_t s;
    fol_chord_t c;
    len = len && len <= GROOVE_MAX_STEPS ? len : 16u;
    for (s = 0; s < len; s++)
        if (step_chord(p, lane, s, &c)) {
            *root = c.root;
            return 1;
        }
    return 0;
}

int fol_last(const pattern_t *p, uint32_t lane, uint32_t len, fol_chord_t *out)
{
    uint32_t s;
    len = len && len <= GROOVE_MAX_STEPS ? len : 16u;
    for (s = len; s > 0; s--)
        if (step_chord(p, lane, s - 1u, out))
            return 1;
    return 0;
}

int fol_cond(const project_t *prj, const pattern_t *p, uint32_t ps, fol_chord_t *out)
{
    int32_t i = cnd_at(&p->cnd, ps);
    if (i < 0)
        return 0;
    out->root = (uint8_t)cnd_root(&p->cnd, (uint32_t)i);
    out->pc = (uint16_t)live_chord_pcs(prj, out->root, cnd_type(&p->cnd, (uint32_t)i));
    out->rsv = 0;
    return 1;
}

int32_t fol_leader(const project_t *prj, uint32_t t)
{
    int32_t f = prj->trk[t].p[PID_FOLLOW] - 1;
    if (f < 0 || f >= (int32_t)GROOVE_TRACKS || f == (int32_t)t || project_is_kit(prj, t)
        || project_is_kit(prj, (uint32_t)f))
        return -1;
    return f;
}

int fol_order(const project_t *prj, uint8_t ord[GROOVE_TRACKS], uint16_t *cyc)
{
    uint8_t dep[GROOVE_TRACKS];
    uint32_t t, k, d, any = 0, c = 0, max = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        any |= prj->trk[t].p[PID_FOLLOW] != 0;
    if (!any)
        return 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {   /* a track's hops to one that follows no track (a loop: never) */
        int32_t x = (int32_t)t;
        for (d = 0; d <= GROOVE_TRACKS && (x = fol_leader(prj, (uint32_t)x)) >= 0; d++)
            ;
        if (d > GROOVE_TRACKS)
            c |= 1u << t, d = 0;
        dep[t] = (uint8_t)d;
        max = d > max ? d : max;
    }
    for (d = 0, k = 0; d <= max; d++)
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (dep[t] == d)
                ord[k++] = (uint8_t)t;
    *cyc = (uint16_t)c;
    return 1;
}
