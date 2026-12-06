/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The pattern packer of PATTERN_VERSION 7 as firmware 0.3.2 to 0.3.5 had it (seq/pattern.c at 0.3.5, the version
 * byte written as 7, nothing else changed): the tests' source of version 6 and 7 bytes (a 7 without a RESET is a 6
 * but for its version byte), which this version's reader must still unpack to the same pattern, and the size this
 * version's pack must never pass (fixture.h fx_pattern_v7). Never bring it up to date: it is here to stay as it
 * was. */
#include "fixture.h"
#include "seq/pattern.h"

/* (0.4.2: a step's notes became 6, GROOVE_CHORD. This version knows 4: its counts are spelled PV_CHORD here, the one
 * change since it was frozen; a row of the pattern's notes keeps the pattern's own width) */
#define PV_CHORD 4u

#define PV6_HDR 4u
#define PH_TRK 0x01u
#define PH_MEL 0x02u
#define PH_LONG 0x04u
#define PH_KIT0 0x08u
#define PH_LOCK 0x20u
#define PH_SFX 0x40u
#define PH_RST 0x80u
#define PS_VEL 0x04u
#define PS_LEN 0x08u
#define PS_MORE 0x10u
#define PS_DENSE 0x20u
#define PS_NOTES_SH 6u
#define PM_MICRO 0x01u
#define PM_PROB 0x02u
#define PM_COND 0x04u
#define PM_RAMP 0x08u
#define PM_ARP 0x10u
#define PS_MAX (8u + PV_CHORD)
enum { PN_DEF, PN_LIST, PN_SAME, PN_RAW };
enum { PL_STEP, PL_NEXT, PL_FAR, PL_LANE };
#define PL_PID 0x04u
#define PL_WIDE 0x08u

static void v7_put16(uint8_t *o, uint32_t v) { o[0] = (uint8_t)v, o[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *o, uint32_t v) { v7_put16(o, v), v7_put16(o + 2, v >> 16); }
/* 32 steps of a lane that differ from the defaults (SF_LOCKS aside: the locks set it), a bit each; nt their notes
 * (NULL: a kit lane). Every field OR-ed into one test and the bits kept in a register: this scan of the whole
 * pattern is most of a pack's time */
static uint32_t used32(const step_t *st, const uint8_t (*nt)[GROOVE_CHORD])
{
    uint32_t s, x, w = 0;
    for (s = 0; s < 32u; s++, st++) {
        x = ((uint32_t)st->flags & ~SF_LOCKS) | ((uint32_t)st->vel ^ STEP_VEL_DEFAULT)
          | ((uint32_t)st->len ^ STEP_LEN_DEFAULT) | (uint8_t)st->micro | ((uint32_t)st->prob ^ 100u) | st->cond
          | (uint8_t)st->ramp | st->arp;
        if (nt)
            x |= ((uint32_t)nt[s][0] ^ 60u) | ((uint32_t)nt[s][1] ^ GROOVE_NOTE_NONE)
               | ((uint32_t)nt[s][2] ^ GROOVE_NOTE_NONE) | ((uint32_t)nt[s][3] ^ GROOVE_NOTE_NONE);
        w |= ((x | (0u - x)) >> 31) << s;   /* (no branch: 1 when x is not 0) */
    }
    return w;
}

/* a melodic step's notes' code (PN_*) and *k the bytes they take; prev the notes of the lane's step before (NULL:
 * its first) */
static uint32_t notes_code(const uint8_t *nt, const uint8_t *prev, uint32_t *k)
{
    /* by the bytes that are NONE (a bit each) when no other byte is over 127: the notes before the first NONE and
     * only NONEs after them are a list (16: the 4 bytes as they are) */
    static const uint8_t LIST[16] = {4, 16, 16, 16, 16, 16, 16, 16, 3, 16, 16, 16, 2, 16, 1, 16};
    uint32_t w = (uint32_t)nt[0] | (uint32_t)nt[1] << 8 | (uint32_t)nt[2] << 16 | (uint32_t)nt[3] << 24, hi, nn, c;
    *k = 0;
    if (w == (60u | 0xFFFFFF00u))
        return PN_DEF;
    if (prev && w == ((uint32_t)prev[0] | (uint32_t)prev[1] << 8 | (uint32_t)prev[2] << 16 | (uint32_t)prev[3] << 24))
        return PN_SAME;
    hi = w & 0x80808080u;
    nn = (nt[0] == GROOVE_NOTE_NONE) | (nt[1] == GROOVE_NOTE_NONE) << 1 | (nt[2] == GROOVE_NOTE_NONE) << 2
       | (nt[3] == GROOVE_NOTE_NONE) << 3;
    c = (hi >> 7 & 1u) | (hi >> 14 & 2u) | (hi >> 21 & 4u) | (hi >> 28 & 8u);
    c = c == nn ? LIST[nn] : 16u;
    *k = c > 4u ? PV_CHORD : c;
    return c > 4u ? PN_RAW : PN_LIST;
}

/* a step's bytes (b: PS_MAX), nt its notes (NULL: a kit lane's step), prev the lane's step before's (NULL: none) */
static uint32_t step_enc(const step_t *s, const uint8_t *nt, const uint8_t *prev, uint8_t *b)
{
    uint32_t f = s->flags & ~SF_LOCKS & 0xFFu, n = 1, i, k, nc;
    uint32_t ps = !f ? 0u : f == SF_TRIG ? 1u : f == (SF_TRIG | SF_ACCENT) ? 2u : 3u;
    if (ps == 3u)
        b[n++] = (uint8_t)f;
    if (s->vel != STEP_VEL_DEFAULT)
        ps |= PS_VEL, b[n++] = s->vel;
    if (s->len != STEP_LEN_DEFAULT)
        ps |= PS_LEN, b[n++] = s->len;
    if (s->micro || s->prob != 100u || s->cond || s->ramp || s->arp) {
        uint32_t at = n++, m = 0;
        ps |= PS_MORE;
        if (s->micro)
            m |= PM_MICRO, b[n++] = (uint8_t)s->micro;
        if (s->prob != 100u)
            m |= PM_PROB, b[n++] = s->prob;
        if (s->cond)
            m |= PM_COND, b[n++] = s->cond;
        if (s->ramp)
            m |= PM_RAMP, b[n++] = (uint8_t)s->ramp;
        if (s->arp)
            m |= PM_ARP, b[n++] = s->arp;
        b[at] = (uint8_t)m;
    }
    if (n > 8u) {                     /* (more than 7 bytes of fields: every field in 7, as their ranges allow) */
        uint32_t a = (s->vel & 127u) | ((s->len - 1u) & 127u) << 7 | ((uint32_t)(s->micro + 12) & 31u) << 14
                   | (s->prob & 127u) << 19 | (uint32_t)(s->cond & 63u) << 26;
        uint32_t c = (uint32_t)(uint8_t)(s->ramp + 100) | (uint32_t)s->arp << 8 | ((f & 3u) | (f >> 3) << 2) << 16;
        ps = PS_DENSE;
        put32(b + 1, a);
        b[5] = (uint8_t)c, b[6] = (uint8_t)(c >> 8), b[7] = (uint8_t)(c >> 16);
        n = 8u;
    }
    if (nt) {
        nc = notes_code(nt, prev, &k);
        ps |= nc << PS_NOTES_SH;
        for (i = 0; i < k; i++)
            b[n++] = nt[i];
        if (nc == PN_LIST)
            b[n - 1u] |= 0x80u;
    }
    b[0] = (uint8_t)ps;
    return n;
}

/* step_enc's byte count alone (pattern_packed_size: the same answer, fewer branches) */
static uint32_t step_size(const step_t *s, const uint8_t *nt, const uint8_t *prev)
{
    uint32_t f = s->flags & ~SF_LOCKS & 0xFFu, n, k;
    n = 1u + (f != 0u && f != SF_TRIG && f != (SF_TRIG | SF_ACCENT)) + (s->vel != STEP_VEL_DEFAULT)
      + (s->len != STEP_LEN_DEFAULT);
    k = (s->micro != 0) + (s->prob != 100u) + (s->cond != 0u) + (s->ramp != 0) + (s->arp != 0u);
    n += k ? k + 1u : 0u;
    n = n > 8u ? 8u : n;
    if (nt) {
        notes_code(nt, prev, &k);
        n += k;
    }
    return n;
}
/* the locks' compact bytes from pos (out NULL: only counted); the end, -1 past max */
static int locks_put(const pattern_t *p, uint8_t *out, uint32_t pos, uint32_t max)
{
    uint32_t i, plane = 0xFFu, pstep = 0, ppid = 0, pfirst = 0;
    for (i = 0; i < p->nlock; i++) {
        uint32_t e = p->lock[i], lane = LOCK_LANE(e), step = LOCK_STEP(e), pid = LOCK_PID(e), t, n = 1, k;
        int32_t v = lock_value(e);
        uint8_t b[5];
        if (lane == plane && step == pstep) {
            if (pid > ppid && pid - ppid <= 15u)
                t = PL_STEP | (pid - ppid) << 4;
            else
                t = PL_STEP | PL_PID, b[n++] = (uint8_t)pid;
        } else {
            if (lane != plane)
                t = PL_LANE | (lane & 15u) << 4, b[n++] = (uint8_t)(lane >> 4 | step << 2);
            else if (step - pstep <= 16u)
                t = PL_NEXT | (step - pstep - 1u) << 4;
            else
                t = PL_FAR, b[n++] = (uint8_t)step;
            if (pid != pfirst)
                t |= PL_PID, b[n++] = (uint8_t)pid;
            pfirst = pid;
        }
        if (v >= -128 && v <= 127) {
            b[n++] = (uint8_t)v;
        } else {
            t |= PL_WIDE;
            b[n++] = (uint8_t)v, b[n++] = (uint8_t)((uint32_t)v >> 8);
        }
        b[0] = (uint8_t)t;
        if (out) {
            if (pos + n > max)
                return -1;
            for (k = 0; k < n; k++)
                out[pos + k] = b[k];
        }
        pos += n;
        plane = lane, pstep = step, ppid = pid;
    }
    return (int)pos;
}

/* the pattern's version 7 bytes (out NULL: only counted, max ignored); -1 over max */
static int pack7(const pattern_t *p, uint8_t *out, uint32_t max)
{
    uint32_t um[GROOVE_LANES][2], nb[GROOVE_LANES], kit[GROOVE_KIT_SLOTS], h = 0, mel = 0, lng = 0, tm = 0, nsfx = 0;
    uint32_t rm = 0;
    uint32_t l, s, t, k, pos, raw = 0, n;
    uint8_t b[PS_MAX];
    const uint8_t *prev;
    int lk = 0;
    for (l = 0; l < GROOVE_LANES; l++) {   /* the steps used, and each lane's map bytes to its last */
        const step_t *st = pattern_step_c(p, l, 0);
        const uint8_t(*nt)[GROOVE_CHORD] = l < GROOVE_TRACKS ? (const uint8_t(*)[GROOVE_CHORD])p->note[l] : 0;
        um[l][0] = used32(st, nt);
        um[l][1] = used32(st + 32, nt ? nt + 32 : 0);
        for (k = 8; k > 0u && !(um[l][(k - 1u) >> 2] >> ((k - 1u) & 3u) * 8u & 255u); k--)
            ;
        nb[l] = k;
    }
    for (t = 0; t < GROOVE_TRACKS; t++) {
        if (p->trk[t].len != 16u || p->trk[t].swing)
            tm |= 1u << t;
        if (p->trk[t].reset)
            rm |= 1u << t;
        if (!nb[t])
            continue;
        mel |= 1u << t;
        k = (p->trk[t].len + 7u) / 8u;
        if (nb[t] > k)
            lng |= 1u << t, k = 8u;
        nb[t] = k;
    }
    for (t = 0; t < GROOVE_KIT_SLOTS; t++) {   /* a slot's lanes share one map size */
        uint32_t mx = 0, m = 0;
        for (k = 0; k < GROOVE_KIT_SOUNDS; k++) {
            l = GROOVE_TRACKS + t * GROOVE_KIT_SOUNDS + k;
            if (nb[l])
                m |= 1u << k, mx = nb[l] > mx ? nb[l] : mx;
        }
        for (k = 0; k < GROOVE_KIT_SOUNDS; k++)
            nb[GROOVE_TRACKS + t * GROOVE_KIT_SOUNDS + k] = mx;
        kit[t] = m ? m | (mx - 1u) << 11 : 0u;
        h |= m ? PH_KIT0 << t : 0u;
    }
    for (s = 0; s < GROOVE_MAX_STEPS; s++)
        nsfx += p->sfx[s].id != 0u;
    if (p->nlock) {
        lk = locks_put(p, 0, 0, 0);
        raw = (uint32_t)lk > 4u * p->nlock;
        h |= PH_LOCK;
    }
    h |= (tm ? PH_TRK : 0u) | (rm ? PH_RST : 0u) | (mel ? PH_MEL : 0u) | (lng ? PH_LONG : 0u) | (nsfx ? PH_SFX : 0u);
#define PUT(v)                                                                                                         \
    do {                                                                                                               \
        if (out) {                                                                                                     \
            if (pos >= max)                                                                                            \
                return -1;                                                                                             \
            out[pos] = (uint8_t)(v);                                                                                   \
        }                                                                                                              \
        pos++;                                                                                                         \
    } while (0)
    pos = 0;
    PUT('G');
    PUT('P');
    PUT(7u);
    PUT(h);
    if (tm) {
        PUT(tm);
        PUT(tm >> 8);
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (tm >> t & 1u) {
                PUT((p->trk[t].len & 127u) | (p->trk[t].swing ? 0x80u : 0u));
                if (p->trk[t].swing)
                    PUT(p->trk[t].swing);
            }
    }
    if (rm) {
        PUT(rm);
        PUT(rm >> 8);
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (rm >> t & 1u)
                PUT(p->trk[t].reset);
    }
    if (mel) {
        PUT(mel);
        PUT(mel >> 8);
    }
    if (lng) {
        PUT(lng);
        PUT(lng >> 8);
    }
    for (t = 0; t < GROOVE_KIT_SLOTS; t++)
        if (kit[t]) {
            PUT(kit[t]);
            PUT(kit[t] >> 8);
        }
    if (p->nlock) {
        PUT(p->nlock);
        PUT((p->nlock >> 8) | raw << 7);
    }
    if (nsfx)
        PUT(nsfx);
    for (l = 0; l < GROOVE_LANES; l++) {
        const step_t *st = pattern_step_c(p, l, 0);
        const uint8_t(*nt)[GROOVE_CHORD] = l < GROOVE_TRACKS ? (const uint8_t(*)[GROOVE_CHORD])p->note[l] : 0;
        if (!(um[l][0] | um[l][1]))
            continue;
        for (k = 0; k < nb[l]; k++)
            PUT(um[l][k >> 2] >> (k & 3u) * 8u);
        for (s = 0, prev = 0; s < nb[l] * 8u; s++) {
            if (!(um[l][s >> 5] >> (s & 31u) & 1u))
                continue;
            if (!out) {
                pos += step_size(st + s, nt ? nt[s] : 0, prev);
            } else {
                if (pos + PS_MAX <= max) {   /* (room for the most a step takes: straight in) */
                    pos += step_enc(st + s, nt ? nt[s] : 0, prev, out + pos);
                } else {
                    n = step_enc(st + s, nt ? nt[s] : 0, prev, b);
                    if (pos + n > max)
                        return -1;
                    for (k = 0; k < n; k++)
                        out[pos + k] = b[k];
                    pos += n;
                }
            }
            prev = nt ? nt[s] : 0;
        }
    }
    if (raw) {
        for (k = 0; k < p->nlock; k++) {
            uint32_t e = p->lock[k];
            PUT(e);
            PUT(e >> 8);
            PUT(e >> 16);
            PUT(e >> 24);
        }
    } else if (p->nlock) {
        lk = out ? locks_put(p, out, pos, max) : (int)pos + lk;   /* (counted above) */
        if (lk < 0)
            return -1;
        pos = (uint32_t)lk;
    }
    for (s = 0; s < GROOVE_MAX_STEPS; s++)
        if (p->sfx[s].id) {
            PUT(s);
            PUT(p->sfx[s].id);
            PUT(p->sfx[s].len);
            for (k = 0; k < 4u; k++)
                PUT(p->sfx[s].v[k]);
        }
#undef PUT
    return (int)pos;
}

uint32_t fx_pattern_v7(const pattern_t *p, uint8_t *out, uint32_t max)
{
    int n = pack7(p, out, max);
    return n > 0 ? (uint32_t)n : 0u;
}
