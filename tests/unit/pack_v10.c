/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The pattern packer of PATTERN_VERSION 10 as firmware 0.3.9 to 0.3.13 had it (seq/pattern.c at 0.3.13, the version
 * byte written as 10, nothing else changed): the tests' source of version 10 bytes (a PROJECT_VERSION 17 bank's),
 * which every later reader must still unpack to the same pattern (fixture.h fx_pattern_v10). Never bring it up to
 * date: it is here to stay as it was. */
#include "fixture.h"
#include "seq/pattern.h"

/* (0.4.2: a step's notes became 6, GROOVE_CHORD. This version knows 4: its counts are spelled PV_CHORD here, the one
 * change since it was frozen; a row of the pattern's notes keeps the pattern's own width) */
#define PV_CHORD 4u

#pragma GCC diagnostic ignored "-Wunused-function"   /* (the reader's helpers that sit among the packer's) */

/* Version 10 (docs/DESIGN.md § Storage, The pattern pack): only what differs from an empty pattern, each part as small
 * as its common case allows. 'G' 'P' 10, then H (the parts present: PH_*), then, each only when its bit is set:
 *   PH_TRK   u16 `tm`: bits 0..11 the tracks listed below; (8) bits 12..15 what the pattern's steps and tracks are
 *            packed against (PT_*), a byte each in this order: PT_BASE the length of every track not listed (else
 *            16), PT_BVEL the velocity of a step with no velocity byte (else 100), PT_BLEN the length of a melodic
 *            step with no length byte (else 6; a kit step's stays 6), PT_COMMON the fields every step that is
 *            written out carries (PM_* bits). Then a byte each listed track: len, | 0x80 when its swing byte
 *            follows. A zero `tm` (9): the time part first (XT_*, below), refused by 8 and older
 *   PH_RST   u16: the tracks whose RESET is on (7; version 6 is 7 without this part: every RESET OFF); a byte each,
 *            1..64
 *   PH_MEL   u16: the melodic lanes with steps; PH_LONG u16: those of them whose step map is 8 bytes (a step at or past
 *            the track's length holds something), the others' ceil(len / 8)
 *   PH_KIT0, PH_KIT1  u16 a kit slot: its lanes with steps (bits 0..10), their maps' bytes - 1 (bits 11..13: the
 *            highest step used; the pattern does not know which track plays the slot)
 *   PH_LOCK  u16: the locks (bits 0..8), raw (bit 15: 4 bytes each, version 5's, when that is smaller)
 *   PH_SFX   u8: the step-FX entries
 * then each lane in order: its step map (little-endian bits), then each step in it: a presence byte (PS_*) and the
 * fields it names; then the locks (PL_*: a tag, then what it does not imply); then the step-FX entries (7 bytes each:
 * step, id, len, 4 values). An empty pattern: 4 bytes.
 * Versions 6 and 7 are this one without PT_* and without a step's back-reference (PS_REF), read by the same code.
 * Never bigger than version 7's bytes (so never than 5's): the packer uses each of 8's parts only when the pattern's
 * bytes get fewer (pack8), so a bank always shrinks or stays when its patterns are repacked (project_bank_repack) */
#define PV6_HDR 4u
#define PH_TRK 0x01u
#define PH_MEL 0x02u
#define PH_LONG 0x04u
#define PH_KIT0 0x08u                 /* (PH_KIT0 << slot) */
#define PH_LOCK 0x20u
#define PH_SFX 0x40u
#define PH_RST 0x80u                  /* (7) */
#define PH_ALL6 0x7Fu
#define PH_ALL 0xFFu
#define PT_TRACKS 0x0FFFu             /* the track word: the tracks listed */
#define PT_COMMON 0x1000u             /* (8) */
#define PT_BLEN 0x2000u               /* (8) */
#define PT_BVEL 0x4000u               /* (8) */
#define PT_BASE 0x8000u               /* (8) */
/* (9) the time part, behind a zero track word: a byte of what follows (XT_*), then XT_SIG a byte (BEATS - 1 in
 * bits 0..3, the UNIT's id in bits 4..5), XT_SPD u16 the tracks with a SPEED (bits 0..11) and a byte each (SPD_*,
 * 1..6), XT_TRK the track word and its bytes as above. Written only for a pattern with a speed or a signature
 * that is not 4/4: every other pattern's bytes are version 8's.
 * (10) XT_MUT, after the speeds and before the track word: the pattern's own mutes, u16: bits 0..11 the tracks
 * muted, MUT_KIT0 << slot "that kit slot's word follows" (never 0, the top two bits refused), then each of those
 * words (bits 0..10 the sounds muted, never 0). Written only for a pattern with a mute: every other pattern's bytes
 * are version 9's */
#define XT_TRK 0x01u
#define XT_SIG 0x02u
#define XT_SPD 0x04u
#define XT_MUT 0x08u                  /* (10) */
#define XT_ALL9 0x07u
#define XT_ALL 0x0Fu
#define MUT_KIT0 0x1000u              /* (MUT_KIT0 << slot) */
typedef char grv_pat_mut[GROOVE_TRACKS <= 12u && GROOVE_KIT_SLOTS == 2u && GROOVE_KIT_SOUNDS > 8u && GROOVE_KIT_SOUNDS <= 16u ? 1 : -1];
/* a step's presence byte: the flags (bits 0-1: 0 none, 1 TRIG, 2 TRIG + ACCENT, 3 their byte follows), PS_VEL,
 * PS_LEN (their byte follows: not the base velocity, not the base length), PS_MORE (a byte of PM_* follows, then
 * those fields: the ones the common mask does not already put on every step, whose bytes come before it), PS_DENSE
 * (bits 0..4 zero: 7 bytes hold every field, whatever the pattern's bases), bits 6-7 a melodic step's notes (PN_*).
 * (8) PS_DENSE with bits 0..4 = k, 1..31 (PS_REF): no fields follow, the step has those of the lane's k-th step
 * before it in the pack (a bar played again, a pattern DOUBLE made), and its notes' "same" means that step's.
 * SF_LOCKS is never stored: the locks set it */
#define PS_FLAGS 0x03u
#define PS_VEL 0x04u
#define PS_LEN 0x08u
#define PS_MORE 0x10u
#define PS_DENSE 0x20u
#define PS_REF 0x1Fu
#define PS_NOTES_SH 6u
#define PM_MICRO 0x01u
#define PM_PROB 0x02u
#define PM_COND 0x04u
#define PM_RAMP 0x08u
#define PM_ARP 0x10u
#define PM_ALL 0x1Fu
#define PS_MAX (8u + PV_CHORD)    /* a step's most bytes: the dense form and 4 notes (version 5's 12) */
/* the notes: the default (60 alone, none after it), a list (the first 1..4 notes, none after them; bit 7 on the
 * last byte), the same 4 as the lane's step before it in the pack (a held chord, a repeated bass note; after a
 * back-reference: as the step it names), the 4 bytes as they are */
enum { PN_DEF, PN_LIST, PN_SAME, PN_RAW };
/* a lock's tag: bits 0-1 where it is (PL_STEP the step before's lane and step, bits 4..7 its id's rise over the lock
 * before; PL_NEXT the same lane, bits 4..7 the step's rise - 1; PL_FAR the same lane, a step byte follows; PL_LANE a
 * new lane, its bits 0..3 in bits 4..7, then a byte of its bits 4-5 | step << 2), PL_PID its id's byte follows (else
 * on a new step: the first id of the step before, the usual run of one knob over a lane), PL_WIDE its value's 2
 * bytes follow (else 1, signed) */
#define PL_WHERE 0x03u
enum { PL_STEP, PL_NEXT, PL_FAR, PL_LANE };
#define PL_PID 0x04u
#define PL_WIDE 0x08u
typedef char grv_pat_v6[GROOVE_TRACKS <= 12u && GROOVE_KIT_SLOTS == 2u && GROOVE_KIT_SOUNDS <= 11u
                        && GROOVE_MAX_STEPS == 64u && GROOVE_LOCKS < 512u && GROOVE_LANES <= 64u
                        && COND_COUNT <= 64u && STEP_LEN_MAX <= 128u && PATTERN_PACK_EMPTY == PV6_HDR ? 1 : -1];

/* what a pattern's steps are packed against (8): the velocity of a step with no velocity byte, the length of a
 * melodic step with no length byte, the fields every written step carries (PM_*) and how many they are. PACK7:
 * version 7's (100, 6, none), which a pattern keeps unless others make it smaller */
typedef struct { uint8_t bv, bl, c, n; } popt_t;
static const popt_t PACK7 = {STEP_VEL_DEFAULT, STEP_LEN_DEFAULT, 0, 0};
static const uint8_t POP5[32] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4,
                                 1, 2, 2, 3, 2, 3, 3, 4, 2, 3, 3, 4, 3, 4, 4, 5};   /* (the bits set in a PM_* mask) */

/* Versions 2 to 5: 'G' 'P' version 0, size (u16), nlock (u16), nsfx (u16), each track's len and swing (2 bytes, 12
 * tracks), the lane mask (two u32: lanes 0..31, 32..33); then per lane in the mask: 8 bytes of step mask, then each
 * step in it (8 bytes, + 4 notes on a melodic lane); then the locks, 4 bytes each (little-endian); then the step-FX
 * entries, 7 bytes each (step, id, len, 4 values; version 2: 5, step, id, len and two depths, which fxp_from_v2 turns
 * into this version's values; version 3: 7, the values of the old sweeps, HALF TIME, VOWEL and DOUBLE TIME, which
 * fxp_from_v3 turns into this version's). Versions 2 to 4 (8 tracks): a 44-byte header (8 x ptrack_t's 4 bytes, one
 * u32 lane mask of 30 lanes), the kit lanes at 8.., the lock's lane 5 bits and value 14 */
#define HDR 42u
#define HDR4 44u
#define TRACKS4 8u
#define LANES4 (TRACKS4 + GROOVE_KIT_SLOTS * GROOVE_KIT_SOUNDS)
#define SFX_BYTES 7u
#define SFX_BYTES_V2 5u
#define SFX_IDS FXP_COUNT             /* the ids a lane may hold (version 2: page 1's 16) */
typedef char grv_pat_hdr[HDR == 10u + 2u * GROOVE_TRACKS + 8u ? 1 : -1];

static void put16(uint8_t *o, uint32_t v) { o[0] = (uint8_t)v, o[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *o, uint32_t v) { put16(o, v), put16(o + 2, v >> 16); }
static uint32_t get16(const uint8_t *i) { return (uint32_t)i[0] | (uint32_t)i[1] << 8; }
static uint32_t get32(const uint8_t *i) { return get16(i) | get16(i + 2) << 16; }

static int notes_are_default(const uint8_t *n)
{
    return n[0] == 60u && n[1] == GROOVE_NOTE_NONE && n[2] == GROOVE_NOTE_NONE && n[3] == GROOVE_NOTE_NONE;
}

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

/* a melodic step's 4 notes as one word (what two steps' notes are compared by) */
#define NOTES_DEF (60u | 0xFFFFFF00u)
static uint32_t notes_word(const uint8_t *nt)
{
    return (uint32_t)nt[0] | (uint32_t)nt[1] << 8 | (uint32_t)nt[2] << 16 | (uint32_t)nt[3] << 24;
}

/* a melodic step's notes written out: their code (PN_DEF, PN_LIST or PN_RAW) and *k the bytes they take; the same
 * as the step the pack compares them with: PN_SAME, no bytes (the caller's: it has both words) */
static uint32_t notes_code(const uint8_t *nt, uint32_t *k)
{
    /* by the bytes that are NONE (a bit each) when no other byte is over 127: the notes before the first NONE and
     * only NONEs after them are a list (16: the 4 bytes as they are) */
    static const uint8_t LIST[16] = {4, 16, 16, 16, 16, 16, 16, 16, 3, 16, 16, 16, 2, 16, 1, 16};
    uint32_t w = notes_word(nt), hi, nn, c;
    *k = 0;
    if (w == NOTES_DEF)
        return PN_DEF;
    hi = w & 0x80808080u;
    nn = (nt[0] == GROOVE_NOTE_NONE) | (nt[1] == GROOVE_NOTE_NONE) << 1 | (nt[2] == GROOVE_NOTE_NONE) << 2
       | (nt[3] == GROOVE_NOTE_NONE) << 3;
    c = (hi >> 7 & 1u) | (hi >> 14 & 2u) | (hi >> 21 & 4u) | (hi >> 28 & 8u);
    c = c == nn ? LIST[nn] : 16u;
    *k = c > 4u ? PV_CHORD : c;
    return c > 4u ? PN_RAW : PN_LIST;
}

/* the fields of a step that are not their defaults, as PM_* */
static uint32_t more_of(const step_t *s)
{
    return (uint32_t)(s->micro != 0) | (uint32_t)(s->prob != 100u) << 1 | (uint32_t)(s->cond != 0u) << 2
         | (uint32_t)(s->ramp != 0) << 3 | (uint32_t)(s->arp != 0u) << 4;
}

/* a step's two halves as words, SF_LOCKS aside (the search for a back-reference compares them) */
static uint32_t step_lo(const step_t *s)
{
    return ((uint32_t)s->flags & ~SF_LOCKS & 0xFFu) | (uint32_t)s->vel << 8 | (uint32_t)s->len << 16
         | (uint32_t)(uint8_t)s->micro << 24;
}
static uint32_t step_hi(const step_t *s)
{
    return (uint32_t)s->prob | (uint32_t)s->cond << 8 | (uint32_t)(uint8_t)s->ramp << 16 | (uint32_t)s->arp << 24;
}

/* the bytes a step's presence byte and fields take against o (bl: the length it has with no length byte); its
 * notes are the caller's. fields_enc's count alone (the same answer, fewer branches) */
static uint32_t fields_size(const step_t *s, const popt_t *o, uint32_t bl)
{
    uint32_t f = s->flags & ~SF_LOCKS & 0xFFu, m = more_of(s) & ~(uint32_t)o->c, n;
    n = 1u + (f != 0u && f != SF_TRIG && f != (SF_TRIG | SF_ACCENT)) + (s->vel != o->bv) + (s->len != bl) + o->n
      + (m ? 1u + POP5[m] : 0u);
    return n > 8u ? 8u : n;
}

/* .. and those bytes (b: PS_MAX; b[0]'s notes bits left 0 for the caller) */
static uint32_t fields_enc(const step_t *s, const popt_t *o, uint32_t bl, uint8_t *b)
{
    uint32_t f = s->flags & ~SF_LOCKS & 0xFFu, n = 1, i, m = more_of(s) & ~(uint32_t)o->c, c = o->c;
    uint32_t ps = !f ? 0u : f == SF_TRIG ? 1u : f == (SF_TRIG | SF_ACCENT) ? 2u : 3u;
    uint8_t v[5];
    v[0] = (uint8_t)s->micro, v[1] = s->prob, v[2] = s->cond, v[3] = (uint8_t)s->ramp, v[4] = s->arp;
    if (ps == 3u)
        b[n++] = (uint8_t)f;
    if (s->vel != o->bv)
        ps |= PS_VEL, b[n++] = s->vel;
    if (s->len != bl)
        ps |= PS_LEN, b[n++] = s->len;
    for (i = 0; c >> i; i++)          /* (the fields every step carries) */
        if (c >> i & 1u)
            b[n++] = v[i];
    if (m) {
        ps |= PS_MORE;
        b[n++] = (uint8_t)m;
        for (i = 0; m >> i; i++)
            if (m >> i & 1u)
                b[n++] = v[i];
    }
    if (n > 8u) {                     /* (more than 7 bytes of fields: every field in 7, as their ranges allow) */
        uint32_t a = (s->vel & 127u) | ((s->len - 1u) & 127u) << 7 | ((uint32_t)(s->micro + 12) & 31u) << 14
                   | (s->prob & 127u) << 19 | (uint32_t)(s->cond & 63u) << 26;
        uint32_t d = (uint32_t)(uint8_t)(s->ramp + 100) | (uint32_t)s->arp << 8 | ((f & 3u) | (f >> 3) << 2) << 16;
        ps = PS_DENSE;
        put32(b + 1, a);
        b[5] = (uint8_t)d, b[6] = (uint8_t)(d >> 8), b[7] = (uint8_t)(d >> 16);
        n = 8u;
    }
    b[0] = (uint8_t)ps;
    return n;
}

/* the counts the packer picks version 8's bases from: over the steps a back-reference does not make one byte
 * anyway, how many have each velocity (by vel & 127), each length (melodic steps, by (len - 1) & 127) and each set of
 * fields off their defaults (PM_*). A velocity's or a length's count stops at 255 (320 B of stack, not 576). A
 * base is picked only when its count is over the default's, and a count that stopped is never over another: the
 * choice is never the worse for it, at most not made (over 255 such steps at the default and at another value) */
typedef struct {
    uint8_t hv[128], hl[128];
    uint16_t hm[32];
} pstat_t;

/* a lane's steps (st its 64, nt their notes or NULL: a kit lane; um the steps stored, of its first nsteps) packed
 * against o at out + pos (max: the bytes out has), or only counted (out NULL); ct: the counts added to (NULL: not
 * wanted). The end, -1 past max.
 * Each step is written out (its fields against o, then its notes, "same" being the step before's), or, when that
 * takes fewer bytes, as a back-reference: one byte naming the nearest of the lane's 31 steps before it that has
 * its very fields, then its notes ("same" being that step's) */
static int lane_put(const step_t *st, const uint8_t (*nt)[GROOVE_CHORD], const uint32_t *um, uint32_t nsteps,
                    const popt_t *o, uint8_t *out, uint32_t pos, uint32_t max, pstat_t *ct)
{
    uint8_t rec[PS_REF + 1u], b[PS_MAX];   /* (the last 32 steps stored: a ring) */
    uint32_t nrec = 0, s, bl = nt ? o->bl : STEP_LEN_DEFAULT;
    for (s = 0; s < nsteps; s++) {
        const step_t *x = st + s;
        uint32_t w = NOTES_DEF, k0 = 0, c0 = PN_DEF, nc, nk, lit, rb = 0xFFu, bk = 0, bc = PN_DEF, k, n = 1u, i;
        if (!(um[s >> 5] >> (s & 31u) & 1u))
            continue;
        if (nt) {
            w = notes_word(nt[s]);
            c0 = notes_code(nt[s], &k0);
        }
        nc = c0, nk = k0;
        if (c0 != PN_DEF && nrec && w == notes_word(nt[rec[(nrec - 1u) & PS_REF]]))
            nc = PN_SAME, nk = 0;
        lit = fields_size(x, o, bl) + nk;
        if (lit > 1u || ct) {         /* (one byte written out: nothing is smaller) */
            uint32_t lo = step_lo(x), hi = step_hi(x);
            for (k = 1; k <= PS_REF && k <= nrec; k++) {
                uint32_t j = rec[(nrec - k) & PS_REF];
                if (step_lo(st + j) != lo || step_hi(st + j) != hi)
                    continue;
                n = c0 == PN_DEF || w == notes_word(nt[j]) ? 1u : 1u + k0;
                if (n < rb)
                    rb = n, bk = k, bc = c0 == PN_DEF ? (uint32_t)PN_DEF : n == 1u ? (uint32_t)PN_SAME : c0;
                if (n == 1u)
                    break;
            }
        }
        if (ct && rb > 1u + nk) {     /* (no base changes what a back-reference at the notes' own bytes costs) */
            uint8_t *hv = &ct->hv[x->vel & 127u], *hl = &ct->hl[(x->len - 1u) & 127u];
            *hv = (uint8_t)(*hv + (*hv != 255u));
            if (nt)
                *hl = (uint8_t)(*hl + (*hl != 255u));
            ct->hm[more_of(x)]++;
        }
        if (rb < lit) {
            nc = bc, nk = rb - 1u, lit = rb;
            b[0] = (uint8_t)(PS_DENSE | bk);
            n = 1u;
        } else if (out) {
            n = fields_enc(x, o, bl, b);
        }
        if (out) {
            if (pos + lit > max)
                return -1;
            b[0] |= (uint8_t)(nc << PS_NOTES_SH);
            for (i = 0; i < nk; i++)
                b[n + i] = nt[s][i];
            if (nc == PN_LIST)
                b[n + nk - 1u] |= 0x80u;
            for (i = 0; i < lit; i++)
                out[pos + i] = b[i];
        }
        pos += lit;
        rec[nrec++ & PS_REF] = (uint8_t)s;
    }
    return (int)pos;
}

/* the fields m names (PM_*) from in, in their order, into a step; the bytes read */
static uint32_t more_get(step_t *s, uint32_t m, const uint8_t *in)
{
    uint32_t n = 0;
    if (m & PM_MICRO)
        s->micro = (int8_t)in[n++];
    if (m & PM_PROB)
        s->prob = in[n++];
    if (m & PM_COND)
        s->cond = in[n++];
    if (m & PM_RAMP)
        s->ramp = (int8_t)in[n++];
    if (m & PM_ARP)
        s->arp = in[n++];
    return n;
}

/* a step's notes from in + n (avail bytes in all) by their code nc; nt NULL: a kit lane's step (no notes: a code
 * is refused), prev the notes "same" means (NULL: none). Where they end, 0 refused */
static uint32_t notes_dec(uint8_t *nt, const uint8_t *prev, uint32_t nc, const uint8_t *in, uint32_t n,
                          uint32_t avail)
{
    uint32_t k;
    if (!nt)
        return nc ? 0u : n;
    if (nc == PN_DEF) {               /* (a back-reference's step may be one that had notes) */
        nt[0] = 60u, nt[1] = nt[2] = nt[3] = GROOVE_NOTE_NONE;
        return n;
    }
    if (nc == PN_SAME) {
        if (!prev || notes_are_default(prev))
            return 0;
        for (k = 0; k < PV_CHORD; k++)
            nt[k] = prev[k];
        return n;
    }
    for (k = 0; k < PV_CHORD; k++)
        nt[k] = GROOVE_NOTE_NONE;
    if (nc == PN_LIST) {
        for (k = 0;; k++) {
            if (k == PV_CHORD || n >= avail)
                return 0;
            nt[k] = in[n] & 127u;
            if (in[n++] & 0x80u)
                break;
        }
    } else {
        if (n + PV_CHORD > avail)
            return 0;
        for (k = 0; k < PV_CHORD; k++, n++) {
            if (in[n] > 127u && in[n] != GROOVE_NOTE_NONE)
                return 0;
            nt[k] = in[n];
        }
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

/* what a pattern holds, found once a pack (scan): the steps each lane stores and its map's bytes, the header's words */
typedef struct {
    uint32_t um[GROOVE_LANES][2];
    uint8_t nb[GROOVE_LANES];
    uint16_t kit[GROOVE_KIT_SLOTS], tm, rm, mel, lng;
    uint8_t h, nsfx, raw, base;       /* base: the length of the tracks tm does not list, when not 16 (0: 16) */
    uint16_t sm;                      /* (9) the tracks with a SPEED */
    uint8_t x, sig;                   /* (9) the time part's XT_SIG | XT_SPD | (10) XT_MUT (0: none), the
                                       * signature's byte */
    uint16_t mw;                      /* (10) the mutes' word: the tracks muted, MUT_KIT0 << slot */
    int lk;                           /* the locks' compact bytes */
} pscan_t;

static void scan(const pattern_t *p, pscan_t *c)
{
    uint32_t l, s, t, k, h = 0, mel = 0, lng = 0, tm = 0, rm = 0, nsfx = 0, base = 16u, most = 0, far = 0, ns = 0, n;
    for (l = 0; l < GROOVE_LANES; l++) {   /* the steps used, and each lane's map bytes to its last */
        const step_t *st = pattern_step_c(p, l, 0);
        const uint8_t(*nt)[GROOVE_CHORD] = l < GROOVE_TRACKS ? (const uint8_t(*)[GROOVE_CHORD])p->note[l] : 0;
        c->um[l][0] = used32(st, nt);
        c->um[l][1] = used32(st + 32, nt ? nt + 32 : 0);
        for (k = 8; k > 0u && !(c->um[l][(k - 1u) >> 2] >> ((k - 1u) & 3u) * 8u & 255u); k--)
            ;
        c->nb[l] = (uint8_t)k;
    }
    /* (8) the tracks' commonest length as the one a track has unless listed, when its byte costs less than the
     * bytes of the tracks that are not 16 long but that long (a pattern DOUBLE made 32 long: every track's) */
    for (t = 0; t < GROOVE_TRACKS; t++) {   /* (a track with a swing is listed either way: not counted) */
        if (p->trk[t].swing)
            continue;
        for (k = 0, n = 0; k < GROOVE_TRACKS; k++)
            n += !p->trk[k].swing && p->trk[k].len == p->trk[t].len;
        if (n > most)
            most = n, base = p->trk[t].len;
        far += p->trk[t].len != 16u;
        ns++;
    }
    if (far <= 1u + ns - most)
        base = 16u;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        if (p->trk[t].len != base || p->trk[t].swing)
            tm |= 1u << t;
        if (p->trk[t].reset)
            rm |= 1u << t;
        if (!c->nb[t])
            continue;
        mel |= 1u << t;
        k = (p->trk[t].len + 7u) / 8u;
        if (c->nb[t] > k)
            lng |= 1u << t, k = 8u;
        c->nb[t] = (uint8_t)k;
    }
    if (base != 16u)
        tm |= PT_BASE;
    for (t = 0; t < GROOVE_KIT_SLOTS; t++) {   /* a slot's lanes share one map size */
        uint32_t mx = 0, m = 0;
        for (k = 0; k < GROOVE_KIT_SOUNDS; k++) {
            l = GROOVE_TRACKS + t * GROOVE_KIT_SOUNDS + k;
            if (c->nb[l])
                m |= 1u << k, mx = c->nb[l] > mx ? c->nb[l] : mx;
        }
        for (k = 0; k < GROOVE_KIT_SOUNDS; k++)
            c->nb[GROOVE_TRACKS + t * GROOVE_KIT_SOUNDS + k] = (uint8_t)mx;
        c->kit[t] = (uint16_t)(m ? m | (mx - 1u) << 11 : 0u);
        h |= m ? PH_KIT0 << t : 0u;
    }
    for (s = 0; s < GROOVE_MAX_STEPS; s++)
        nsfx += p->sfx[s].id != 0u;
    c->lk = 0, c->raw = 0;
    if (p->nlock) {
        c->lk = locks_put(p, 0, 0, 0);
        c->raw = (uint8_t)((uint32_t)c->lk > 4u * p->nlock);
        h |= PH_LOCK;
    }
    h |= (rm ? PH_RST : 0u) | (mel ? PH_MEL : 0u) | (lng ? PH_LONG : 0u) | (nsfx ? PH_SFX : 0u);
    c->h = (uint8_t)h, c->tm = (uint16_t)tm, c->rm = (uint16_t)rm, c->mel = (uint16_t)mel, c->lng = (uint16_t)lng;
    c->nsfx = (uint8_t)nsfx, c->base = (uint8_t)(base != 16u ? base : 0u);
    for (t = 0, k = 0; t < GROOVE_TRACKS; t++)
        if (p->trk[t].speed && p->trk[t].speed < SPD_COUNT)
            k |= 1u << t;
    c->sm = (uint16_t)k;
    c->sig = (uint8_t)((pattern_beats(p) - 1u) | (p->unit < SIG_UNITS ? p->unit : 0u) << 4);
    c->x = (uint8_t)((k ? XT_SPD : 0u) | (pattern_sig_plain(p) ? 0u : XT_SIG));
    k = p->mute & ((1u << GROOVE_TRACKS) - 1u);
    for (t = 0; t < GROOVE_KIT_SLOTS; t++)
        if (p->kmute[t] & ((1u << GROOVE_KIT_SOUNDS) - 1u))
            k |= MUT_KIT0 << t;
    c->mw = (uint16_t)k;
    if (k)
        c->x |= XT_MUT;
}

/* the pattern's bytes against o (out NULL: only counted, max ignored; ct: the lanes' counts gathered, lane_put);
 * -1 over max */
static int put_all(const pattern_t *p, const pscan_t *c, const popt_t *o, uint8_t *out, uint32_t max, pstat_t *ct)
{
    uint32_t l, s, t, k, pos = 0;
    uint32_t tm = c->tm | (o->bv != STEP_VEL_DEFAULT ? PT_BVEL : 0u) | (o->bl != STEP_LEN_DEFAULT ? PT_BLEN : 0u)
                | (o->c ? PT_COMMON : 0u);
    int r;
#define PUT(v)                                                                                                         \
    do {                                                                                                               \
        if (out) {                                                                                                     \
            if (pos >= max)                                                                                            \
                return -1;                                                                                             \
            out[pos] = (uint8_t)(v);                                                                                   \
        }                                                                                                              \
        pos++;                                                                                                         \
    } while (0)
    PUT('G');
    PUT('P');
    PUT(10u);
    PUT(c->h | (tm || c->x ? PH_TRK : 0u));
    if (c->x) {                       /* (9) the time part, behind a zero track word */
        PUT(0);
        PUT(0);
        PUT(c->x | (tm ? XT_TRK : 0u));
        if (c->x & XT_SIG)
            PUT(c->sig);
        if (c->x & XT_SPD) {
            PUT(c->sm);
            PUT(c->sm >> 8);
            for (t = 0; t < GROOVE_TRACKS; t++)
                if (c->sm >> t & 1u)
                    PUT(p->trk[t].speed);
        }
        if (c->x & XT_MUT) {          /* (10) the mutes: the word, then each kit slot's it names */
            PUT(c->mw);
            PUT(c->mw >> 8);
            for (t = 0; t < GROOVE_KIT_SLOTS; t++)
                if (c->mw & MUT_KIT0 << t) {
                    PUT(p->kmute[t]);
                    PUT((p->kmute[t] >> 8) & ((1u << (GROOVE_KIT_SOUNDS - 8u)) - 1u));
                }
        }
    }
    if (tm) {
        PUT(tm);
        PUT(tm >> 8);
        if (tm & PT_BASE)
            PUT(c->base);
        if (tm & PT_BVEL)
            PUT(o->bv);
        if (tm & PT_BLEN)
            PUT(o->bl);
        if (tm & PT_COMMON)
            PUT(o->c);
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (tm >> t & 1u) {
                PUT((p->trk[t].len & 127u) | (p->trk[t].swing ? 0x80u : 0u));
                if (p->trk[t].swing)
                    PUT(p->trk[t].swing);
            }
    }
    if (c->rm) {
        PUT(c->rm);
        PUT(c->rm >> 8);
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (c->rm >> t & 1u)
                PUT(p->trk[t].reset);
    }
    if (c->mel) {
        PUT(c->mel);
        PUT(c->mel >> 8);
    }
    if (c->lng) {
        PUT(c->lng);
        PUT(c->lng >> 8);
    }
    for (t = 0; t < GROOVE_KIT_SLOTS; t++)
        if (c->kit[t]) {
            PUT(c->kit[t]);
            PUT(c->kit[t] >> 8);
        }
    if (p->nlock) {
        PUT(p->nlock);
        PUT((p->nlock >> 8) | (uint32_t)c->raw << 7);
    }
    if (c->nsfx)
        PUT(c->nsfx);
    for (l = 0; l < GROOVE_LANES; l++) {
        if (!(c->um[l][0] | c->um[l][1]))
            continue;
        for (k = 0; k < c->nb[l]; k++)
            PUT(c->um[l][k >> 2] >> (k & 3u) * 8u);
        r = lane_put(pattern_step_c(p, l, 0), l < GROOVE_TRACKS ? (const uint8_t(*)[GROOVE_CHORD])p->note[l] : 0,
                     c->um[l], c->nb[l] * 8u, o, out, pos, max, ct);
        if (r < 0)
            return -1;
        pos = (uint32_t)r;
    }
    if (c->raw) {
        for (k = 0; k < p->nlock; k++) {
            uint32_t e = p->lock[k];
            PUT(e);
            PUT(e >> 8);
            PUT(e >> 16);
            PUT(e >> 24);
        }
    } else if (p->nlock) {
        r = out ? locks_put(p, out, pos, max) : (int)pos + c->lk;   /* (counted by the scan) */
        if (r < 0)
            return -1;
        pos = (uint32_t)r;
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

/* version 8's bases from the counts (ct), each when the counts say it saves more than its own byte: the commonest
 * velocity, the commonest melodic length, and the set of fields that costs the fewest bytes when every step carries
 * them (a step's others keep PS_MORE and its mask byte). word: the track word is there anyway (else its 2 bytes
 * must be saved too). The counts leave out what they cannot see (the dense form's cap, a back-reference a base makes
 * the dearer choice): pack8 keeps the bases only when the bytes written with them are fewer */
static void opt_choose(const pstat_t *ct, int word, popt_t *o)
{
    uint32_t i, m, c, bv = STEP_VEL_DEFAULT, bl = STEP_LEN_DEFAULT - 1u, vary = 0, all = 0, plain = 0, cost, bc = 0;
    uint32_t gain = 0, best;
    for (i = 0; i < 128u; i++) {
        if (ct->hv[i] > ct->hv[bv])
            bv = i;
        if (ct->hl[i] > ct->hl[bl])
            bl = i;
    }
    for (m = 0; m < 32u; m++) {
        all += ct->hm[m];
        plain += ct->hm[m] * (m ? 1u + POP5[m] : 0u);
        vary |= ct->hm[m] ? m : 0u;
    }
    best = plain;
    for (c = vary; c; c = (c - 1u) & vary) {   /* (every set of the fields any step has) */
        cost = all * POP5[c] + 1u;
        for (m = 1; m < 32u; m++)
            if (ct->hm[m] && (m & ~c))
                cost += ct->hm[m] * (1u + POP5[m & ~c]);
        if (cost < best)
            best = cost, bc = c;
    }
    *o = PACK7;
    if (ct->hv[bv] > ct->hv[STEP_VEL_DEFAULT] + 1u)
        o->bv = (uint8_t)bv, gain += (uint32_t)ct->hv[bv] - ct->hv[STEP_VEL_DEFAULT] - 1u;
    if (ct->hl[bl] > ct->hl[STEP_LEN_DEFAULT - 1u] + 1u)
        o->bl = (uint8_t)(bl + 1u), gain += (uint32_t)ct->hl[bl] - ct->hl[STEP_LEN_DEFAULT - 1u] - 1u;
    if (bc)
        o->c = (uint8_t)bc, o->n = POP5[bc], gain += plain - best;
    if (!word && gain <= 2u)
        *o = PACK7;
}

static int opt_plain(const popt_t *o) { return o->bv == STEP_VEL_DEFAULT && o->bl == STEP_LEN_DEFAULT && !o->c; }

/* The pattern's version 8 bytes (out NULL: only counted, max ignored); -1 over max.
 * First as version 7 would have them but for the back-references and the tracks' base length, each of which is taken
 * only where it is smaller: counted (n7), the lanes' counts gathered on the way. Then, when the counts name bases
 * (opt_choose), with those: kept only when that is fewer bytes than n7. So the size is never over version 7's, and
 * pattern_packed_size and pattern_pack agree: both end on the smaller of the two */
static int pack8(const pattern_t *p, uint8_t *out, uint32_t max)
{
    pscan_t c;
    pstat_t ct;
    popt_t o;
    uint32_t i;
    int n7, n;
    for (i = 0; i < 128u; i++)
        ct.hv[i] = ct.hl[i] = 0;
    for (i = 0; i < 32u; i++)
        ct.hm[i] = 0;
    scan(p, &c);
    n7 = put_all(p, &c, &PACK7, 0, 0, &ct);
    opt_choose(&ct, c.tm != 0u, &o);
    if (!opt_plain(&o)) {
        n = put_all(p, &c, &o, out, max, 0);
        if (n >= 0 && n < n7)
            return n;
    }
    return out ? put_all(p, &c, &PACK7, out, max, 0) : n7;
}

uint32_t fx_pattern_v10(const pattern_t *p, uint8_t *out, uint32_t max)
{
    int n = out ? pack8(p, out, max) : -1;
    return n > 0 ? (uint32_t)n : 0u;
}
