/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "sset.h"

#define O(f) ((uint32_t)offsetof(project_t, f))
#define TRK_KEEP1 ((uint32_t)offsetof(track_t, route))   /* a track's bytes that stay the project's: OUT, the MIDI */
#define TRK_KEEP2 ((uint32_t)offsetof(track_t, chan))    /* channel, and the note a new step gets (it follows the */
#define TRK_KEEP3 ((uint32_t)offsetof(track_t, note))    /* last key played: no sound, and it would part two sets) */
#define TRK_REST ((uint32_t)offsetof(track_t, kit22))

/* the layout the offsets below stand on (PROJECT_VERSION 18's: tests/unit/test_store.c pins the fields) */
typedef char grv_sset_layout[O(swing) == O(bpm) + 2u && O(root) == O(bpm) + 4u && O(ks) == O(trk) + GROOVE_TRACKS * sizeof (track_t)
                             && O(fx) + sizeof (project_fx_t) == O(rec) && O(lofi) + sizeof (project_lofi_t) == O(perf)
                             && O(pin) + PRJ_PINS * PRJ_PIN_VALS == O(bank_len) && TRK_KEEP1 == 1u && TRK_KEEP2 == 2u
                             && TRK_KEEP3 == 4u && TRK_REST == 5u && O(bank_len) < 32768u ? 1 : -1];

/* the set's bytes as ranges of project_t, in order: range i's offset, its length (0: past the last) */
#define RNG_N (1u + 3u * GROOVE_TRACKS + 3u)
/* (out of line: the render's sset_swap and the main loop's code share it: tools/check_size_pass.sh) */
__attribute__((noinline)) static uint32_t rng(uint32_t i, uint32_t *off)
{
    if (!i) {                         /* the tempo, the swing, the scale and its root */
        *off = O(bpm);
        return 5u;
    }
    i--;
    if (i < 3u * GROOVE_TRACKS) {     /* a track: its engine; its kit slot; its SIZE, spare bytes and values */
        uint32_t base = O(trk) + i / 3u * (uint32_t)sizeof (track_t), k = i % 3u;
        *off = base + (k == 0u ? 0u : k == 1u ? 3u : TRK_REST);
        return k == 2u ? (uint32_t)sizeof (track_t) - TRK_REST : 1u;
    }
    i -= 3u * GROOVE_TRACKS;
    if (i == 0u) {                    /* the kit sounds, the sends, the master, the punch-in target */
        *off = O(ks);
        return O(rec) - O(ks);
    }
    if (i == 1u) {
        *off = O(lofi);
        return (uint32_t)sizeof (project_lofi_t);
    }
    if (i == 2u) {                    /* the live chords and arps, the punch-ins' values */
        *off = O(live);
        return O(bank_len) - O(live);
    }
    return 0;
}

int sset_is(uint32_t off)
{
    if (off < O(trk))
        return off >= O(bpm) && off <= O(root);
    if (off < O(ks)) {
        uint32_t k = (off - O(trk)) % (uint32_t)sizeof (track_t);
        return k != TRK_KEEP1 && k != TRK_KEEP2 && k != TRK_KEEP3;
    }
    if (off < O(rec))
        return 1;
    if (off < O(lofi))
        return 0;
    if (off < O(perf))
        return 1;
    return off >= O(live) && off < O(bank_len);
}

void sset_copy(project_t *dst, const project_t *src)
{
    uint8_t *a = (uint8_t *)dst;
    const uint8_t *b = (const uint8_t *)src;
    uint32_t r, off, n, i;
    for (r = 0; (n = rng(r, &off)) != 0u; r++)
        for (i = 0; i < n; i++)
            a[off + i] = b[off + i];
}

typedef uint32_t __attribute__((may_alias)) u32a;

void sset_swap(project_t *pa, project_t *pb)
{
    uint8_t *a = (uint8_t *)pa, *b = (uint8_t *)pb;
    uint32_t r, off, n;
    for (r = 0; (n = rng(r, &off)) != 0u; r++) {
        uint8_t *x = a + off, *y = b + off, t;
        /* (both heads are word aligned: a range's bytes up to a word's edge, its words, the rest) */
        for (; n && ((uintptr_t)x & 3u); n--, x++, y++)
            t = *x, *x = *y, *y = t;
        if (!((uintptr_t)y & 3u))
            for (; n >= 4u; n -= 4u, x += 4, y += 4) {
                uint32_t w = *(u32a *)(void *)x;
                *(u32a *)(void *)x = *(u32a *)(void *)y;
                *(u32a *)(void *)y = w;
            }
        for (; n; n--, x++, y++)
            t = *x, *x = *y, *y = t;
    }
}

int sset_equal(const project_t *pa, const project_t *pb)
{
    const uint8_t *a = (const uint8_t *)pa, *b = (const uint8_t *)pb;
    uint32_t r, off, n, i;
    for (r = 0; (n = rng(r, &off)) != 0u; r++)
        for (i = 0; i < n; i++)
            if (a[off + i] != b[off + i])
                return 0;
    return 1;
}

/* the packer's three uses: count (out and cmp NULL), write, compare */
typedef struct {
    uint8_t *out;
    const uint8_t *cmp;
    uint32_t n, max;
    int bad;
} emit_t;

static void put(emit_t *e, uint32_t b)
{
    if (e->n >= e->max)
        e->bad = 1;
    else if (e->cmp)
        e->bad |= e->cmp[e->n] != (uint8_t)b;
    else if (e->out)
        e->out[e->n] = (uint8_t)b;
    e->n++;
}

/* a run begins at a byte that differs and goes on over up to two bytes that do not (a run's two header bytes cost
 * as much: a value's high byte between two changed low bytes), inside one range, 255 bytes at most */
static void pack(const project_t *w, const project_t *d, emit_t *e)
{
    const uint8_t *a = (const uint8_t *)w, *b = (const uint8_t *)d;
    uint32_t r, off, len, pos = 0, any = 0;
    for (r = 0; (len = rng(r, &off)) != 0u; r++) {
        uint32_t i = 0;
        while (i < len) {
            uint32_t last, n, k, skip;
            if (a[off + i] == b[off + i]) {
                i++;
                continue;
            }
            for (last = i, n = i + 1u; n < len && n - i < 255u && n - last <= 3u; n++)
                if (a[off + n] != b[off + n])
                    last = n;
            n = last - i + 1u;
            if (!any)
                put(e, SSET_BASE);
            any = 1;
            skip = off + i - pos;
            if (skip >= 128u)
                put(e, 0x80u | skip >> 8);
            put(e, skip & (skip >= 128u ? 0xFFu : 0x7Fu));
            put(e, n);
            for (k = 0; k < n; k++)
                put(e, a[off + i + k]);
            i += n;
            pos = off + i;
        }
    }
}

int sset_size(const project_t *w, const project_t *d)
{
    emit_t e = {0, 0, 0, 0xFFFFFFFFu, 0};
    pack(w, d, &e);
    return (int)e.n;
}

int sset_pack(const project_t *w, const project_t *d, uint8_t *out, uint32_t max)
{
    emit_t e = {0, 0, 0, 0, 0};
    e.out = out;
    e.max = out ? max : 0u;
    pack(w, d, &e);
    return e.bad || !out ? (e.n ? -1 : 0) : (int)e.n;
}

int sset_same(const project_t *w, const project_t *d, const uint8_t *in, uint32_t len)
{
    emit_t e = {0, 0, 0, 0, 0};
    e.cmp = in;
    e.max = len;
    pack(w, d, &e);
    return !e.bad && e.n == len;
}

int sset_unpack(project_t *w, const project_t *d, const uint8_t *in, uint32_t len, int fix)
{
    uint8_t *a = (uint8_t *)w;
    uint32_t i = 1, pos = 0, k;
    sset_copy(w, d);
    if (!len)
        return 0;
    if (in[0] != SSET_BASE)
        return -1;
    while (i < len) {
        uint32_t skip = in[i++], n;
        if (skip & 0x80u) {
            if (i >= len)
                goto bad;
            skip = (skip & 0x7Fu) << 8 | in[i++];
        }
        if (i >= len)
            goto bad;
        n = in[i++];
        pos += skip;
        if (!n || n > len - i || pos > SSET_HEAD || n > SSET_HEAD - pos)
            goto bad;
        for (k = 0; k < n; k++)
            if (!sset_is(pos + k))
                goto bad;
        for (k = 0; k < n; k++)
            a[pos + k] = in[i + k];
        pos += n;
        i += n;
    }
    if (fix) {
        if (!project_set_valid(w))
            goto bad;
        project_clamp(w);
        project_retired(w);           /* (0.5.2: a set the load's migration could not rewrite still plays) */
    }
    return 0;
bad:
    sset_copy(w, d);
    return -1;
}

void sentry_parse(const uint8_t *b, uint32_t len, sentry_t *e)
{
    uint32_t tag;
    e->plen = len;
    e->slen = 0;
    e->ref = 0;
    e->kind = SSK_DEFAULT;
    if (!len)
        return;
    if (len >= 3u && b[0] == 'G' && b[1] == 'P' && b[2] <= PATTERN_LEGACY) {
        e->kind = SSK_NONE;
        return;
    }
    tag = b[len - 1u];
    e->plen = len - 1u;
    if (tag <= SSET_REF_MAX) {
        e->kind = SSK_REF;
        e->ref = (uint8_t)tag;
    } else if (tag == SSET_T_LIT && len >= 4u) {
        e->slen = (uint32_t)b[len - 3u] | (uint32_t)b[len - 2u] << 8;
        if (e->slen && e->slen <= len - 3u) {
            e->kind = SSK_LIT;
            e->plen = len - 3u - e->slen;
        } else {
            e->kind = SSK_BAD;
        }
    } else if (tag != SSET_T_DEFAULT) {
        e->kind = SSK_BAD;
    }
    if (e->kind == SSK_BAD) {
        e->plen = 0;
        e->slen = 0;
    }
}

const uint8_t *sset_bank_entry(const project_t *p, uint32_t idx, uint32_t *len, sentry_t *e)
{
    const uint8_t *b = project_bank_get(p, idx, len);
    if (!b || (uint32_t)(b - p->bank) + *len > GROOVE_BANK_BYTES)   /* (lengths no bank has: project_valid refuses
                                                                     * the project; nothing is read past the bank) */
        *len = 0;
    sentry_parse(b, *len, e);
    return b;
}

const uint8_t *sset_bank_pattern(const project_t *p, uint32_t idx, uint32_t *plen)
{
    sentry_t e;
    uint32_t len;
    const uint8_t *b = sset_bank_entry(p, idx, &len, &e);
    *plen = e.plen;
    return b;
}
