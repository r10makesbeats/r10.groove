/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "jstore.h"

/* the head: magic, slot (16), 0 (16), seq, len, data CRC, tail len, tail CRC, head CRC (over the 28 bytes before it).
 * len and the data CRC are the first extent's; the tail's two are 0 in a copy without one, and in every head from
 * before 0.3.5 (they were 8 spare bytes, written 0) */
enum { H_MAGIC = 0, H_SLOT = 4, H_SEQ = 8, H_LEN = 12, H_DCRC = 16, H_TLEN = 20, H_TCRC = 24, H_HCRC = 28 };

uint32_t jstore_crc32(uint32_t crc, const uint8_t *p, uint32_t n)
{
    static const uint32_t T[16] = {0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
                                   0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
                                   0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
    uint32_t i;
    crc = ~crc;
    for (i = 0; i < n; i++) {         /* a nibble at a time: a 64-byte table, about 4x the bitwise speed */
        crc ^= p[i];
        crc = (crc >> 4) ^ T[crc & 15u];
        crc = (crc >> 4) ^ T[crc & 15u];
    }
    return ~crc;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

static uint32_t reg_off(const jstore_t *s, uint32_t r) { return s->base + r * s->region; }
static uint32_t tail_off(const jstore_t *s, uint32_t r) { return s->tbase + r * s->tregion; }

/* where byte o of region r's data lies in the flash, and (*n) how many bytes run on from there in one piece: the
 * first extent after its head, then the tail's sectors around each one's hole (o below the room: the callers') */
static uint32_t run_at(const jstore_t *s, uint32_t r, uint32_t o, uint32_t *n)
{
    uint32_t t, u, sec;
    if (o < s->first) {
        *n = s->first - o;
        return reg_off(s, r) + JSTORE_HEAD + o;
    }
    t = o - s->first;
    u = t % JSTORE_TAIL_SEC;
    sec = tail_off(s, r) + t / JSTORE_TAIL_SEC * 0x1000u;
    if (u < JSTORE_HOLE_AT) {
        *n = JSTORE_HOLE_AT - u;
        return sec + u;
    }
    *n = JSTORE_TAIL_SEC - u;
    return sec + u + JSTORE_HOLE;
}

/* the CRC-32 of region r's data bytes [o, o + n) as the flash has them, carried on from crc (*ok cleared when the
 * flash does not read there) */
static uint32_t reg_crc(const jstore_t *s, uint32_t r, uint32_t o, uint32_t n, uint32_t crc, int *ok)
{
    while (n) {
        uint32_t m, at = run_at(s, r, o, &m);
        const uint8_t *p = s->fl->read(at);
        if (!p) {
            *ok = 0;
            return crc;
        }
        if (m > n)
            m = n;
        crc = jstore_crc32(crc, p, m);
        o += m;
        n -= m;
    }
    return crc;
}

void jstore_init(jstore_t *s, const jflash_t *fl, uint32_t magic, uint32_t base, uint32_t region, uint32_t room,
                 uint32_t nreg, uint32_t nslot)
{
    uint32_t r;
    s->fl = fl;
    s->magic = magic;
    s->base = base;
    s->region = region;
    s->room = s->first = room + JSTORE_HEAD > region ? region - JSTORE_HEAD : room;
    s->tbase = s->tregion = 0;
    s->nreg = (uint8_t)(nreg > JSTORE_MAXREG ? JSTORE_MAXREG : nreg);
    s->nslot = (uint8_t)(nslot < s->nreg ? nslot : s->nreg - 1u);   /* one region always stays free */
    s->next = 0;
    s->top = 0;
    s->saves = 0;
    for (r = 0; r < JSTORE_MAXREG; r++) {
        s->slot[r] = JSTORE_NONE;
        s->seq[r] = s->len[r] = 0;
    }
}

void jstore_tail(jstore_t *s, uint32_t tbase, uint32_t tregion)
{
    s->tbase = tbase;
    s->tregion = tregion;
    s->room = s->first + tregion / 0x1000u * JSTORE_TAIL_SEC;
}

/* a region's head and data as they stand: 1 valid (slot, seq, len out: both extents' bytes). A tail only after a
 * full first extent */
static int reg_valid(const jstore_t *s, uint32_t r, uint32_t *slot, uint32_t *seq, uint32_t *len)
{
    const uint8_t *h = s->fl->read(reg_off(s, r));
    uint32_t n, t;
    int ok = 1;
    if (!h || rd32(h + H_MAGIC) != s->magic || jstore_crc32(0, h, H_HCRC) != rd32(h + H_HCRC))
        return 0;
    n = rd32(h + H_LEN);
    t = rd32(h + H_TLEN);
    if ((rd32(h + H_SLOT) & 0xFFFFu) >= s->nslot || n > s->first || t > s->room - s->first || (t && n != s->first)
        || reg_crc(s, r, 0, n, 0, &ok) != rd32(h + H_DCRC) || (t && reg_crc(s, r, n, t, 0, &ok) != rd32(h + H_TCRC))
        || !ok)
        return 0;
    *slot = rd32(h + H_SLOT) & 0xFFFFu;
    *seq = rd32(h + H_SEQ);
    *len = n + t;
    return 1;
}

void jstore_scan(jstore_t *s)
{
    uint32_t r, slot, seq, len, newest = s->nreg - 1u;   /* (an empty store starts at region 0) */
    s->top = 0;
    for (r = 0; r < s->nreg; r++) {
        s->slot[r] = JSTORE_NONE;
        if (!reg_valid(s, r, &slot, &seq, &len))
            continue;
        s->slot[r] = (uint8_t)slot;
        s->seq[r] = seq;
        s->len[r] = len;
        if (seq >= s->top) {
            s->top = seq;
            newest = r;
        }
    }
    s->next = (uint8_t)((newest + 1u) % s->nreg);
}

/* the region of a slot's current copy, -1 none */
static int cur_of(const jstore_t *s, uint32_t slot)
{
    uint32_t r;
    int best = -1;
    for (r = 0; r < s->nreg; r++)
        if (s->slot[r] == slot && (best < 0 || s->seq[r] > s->seq[best]))
            best = (int)r;
    return best;
}

static int reg_free(const jstore_t *s, uint32_t r) { return s->slot[r] == JSTORE_NONE || cur_of(s, s->slot[r]) != (int)r; }

int jstore_size(const jstore_t *s, uint32_t slot)
{
    int r = slot < s->nslot ? cur_of(s, slot) : -1;
    return r < 0 ? -1 : (int)s->len[r];
}

const uint8_t *jstore_data(const jstore_t *s, uint32_t slot)
{
    int r = slot < s->nslot ? cur_of(s, slot) : -1;
    const uint8_t *h = r < 0 ? 0 : s->fl->read(reg_off(s, (uint32_t)r));
    return h ? h + JSTORE_HEAD : 0;
}

int jstore_copy(const jstore_t *s, uint32_t slot, uint32_t off, void *dst, uint32_t n)
{
    int r = slot < s->nslot ? cur_of(s, slot) : -1;
    uint8_t *d = (uint8_t *)dst;
    if (r < 0 || off > s->len[r] || n > s->len[r] - off)
        return -1;
    while (n) {
        uint32_t i, m, at = run_at(s, (uint32_t)r, off, &m);
        const uint8_t *p = s->fl->read(at);
        if (!p)
            return -1;
        if (m > n)
            m = n;
        for (i = 0; i < m; i++)
            *d++ = p[i];
        off += m;
        n -= m;
    }
    return 0;
}

int jstore_check(const jstore_t *s, uint32_t slot)
{
    int r = slot < s->nslot ? cur_of(s, slot) : -1;
    uint32_t a, b, c;
    return r >= 0 && reg_valid(s, (uint32_t)r, &a, &b, &c) && a == slot;
}

uint32_t jstore_used(const jstore_t *s)
{
    uint32_t r, m = 0;
    for (r = 0; r < s->nreg; r++)
        if (s->slot[r] != JSTORE_NONE)
            m |= 1u << s->slot[r];
    return m;
}

static int sector_erased(const jstore_t *s, uint32_t off)
{
    const uint8_t *p = s->fl->read(off);
    uint32_t i;
    if (!p)
        return 0;
    for (i = 0; i < 0x1000u; i += 4u)
        if (rd32(p + i) != 0xFFFFFFFFu)
            return 0;
    return 1;
}

int jstore_begin(jstore_t *s, jstore_tx_t *tx, uint32_t slot, uint32_t len)
{
    uint32_t r = 0, k, off, nsec, tsec;
    int found = 0;
    tx->on = 0;
    tx->got = tx->len = 0;
    if (slot >= s->nslot || len > s->room)
        return -1;
    for (k = 0; k < s->nreg && !found; k++) {
        r = (s->next + k) % s->nreg;
        found = reg_free(s, r);
    }
    if (!found)
        return -1;
    off = reg_off(s, r);
    nsec = (JSTORE_HEAD + (len < s->first ? len : s->first) + 0xFFFu) / 0x1000u;
    tsec = len > s->first ? (len - s->first + JSTORE_TAIL_SEC - 1u) / JSTORE_TAIL_SEC : 0u;
    s->slot[r] = JSTORE_NONE;         /* whatever it held is going */
    for (k = 0; k < nsec; k++)        /* the head's sector first: a cut from here on leaves no head */
        if (!sector_erased(s, off + k * 0x1000u) && s->fl->erase(off + k * 0x1000u))
            return -2;
    for (k = 0; k < tsec; k++)        /* then the region's own tail, as far as the data reaches (no head there now) */
        if (!sector_erased(s, tail_off(s, r) + k * 0x1000u) && s->fl->erase(tail_off(s, r) + k * 0x1000u))
            return -2;
    tx->slot = slot;
    tx->len = len;
    tx->got = 0;
    tx->reg = r;
    tx->on = 1;
    return 0;
}

int jstore_put(jstore_t *s, jstore_tx_t *tx, const void *src, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)src;
    if (!tx->on || n > tx->len - tx->got)
        return -1;
    while (n) {                       /* a piece at a time: up to the first extent's end, a tail sector's hole */
        uint32_t m, at = run_at(s, tx->reg, tx->got, &m);
        if (m > n)
            m = n;
        if (s->fl->write(at, p, m)) {
            tx->on = 0;
            return -2;
        }
        tx->got += m;
        p += m;
        n -= m;
    }
    return 0;
}

const uint8_t *jstore_tx_data(const jstore_t *s, const jstore_tx_t *tx)
{
    const uint8_t *h = tx->on ? s->fl->read(reg_off(s, tx->reg)) : 0;
    return h ? h + JSTORE_HEAD : 0;
}

int jstore_tx_check(const jstore_t *s, const jstore_tx_t *tx, uint32_t crc)
{
    int ok = 1;
    return tx->on && reg_crc(s, tx->reg, 0, tx->got, 0, &ok) == crc && ok;
}

int jstore_commit(jstore_t *s, jstore_tx_t *tx, uint32_t crc)
{
    uint8_t h[JSTORE_HEAD];
    const uint8_t *back;
    uint32_t off, i, r = tx->reg, n1, n2, c1, c2;
    int ok = 1;
    if (!tx->on || tx->got != tx->len)
        return -1;
    tx->on = 0;
    off = reg_off(s, r);
    n1 = tx->len < s->first ? tx->len : s->first;
    n2 = tx->len - n1;
    c1 = reg_crc(s, r, 0, n1, 0, &ok);                /* both extents read back: the whole against crc .. */
    if (reg_crc(s, r, n1, n2, c1, &ok) != crc || !ok)
        return -1;
    c2 = n2 ? reg_crc(s, r, n1, n2, 0, &ok) : 0u;     /* .. and the tail's own, for the head */
    for (i = 0; i < JSTORE_HEAD; i++)
        h[i] = 0;
    wr32(h + H_MAGIC, s->magic);
    wr32(h + H_SLOT, tx->slot);
    wr32(h + H_SEQ, s->top + 1u);
    wr32(h + H_LEN, n1);
    wr32(h + H_DCRC, c1);
    wr32(h + H_TLEN, n2);
    wr32(h + H_TCRC, c2);
    wr32(h + H_HCRC, jstore_crc32(0, h, H_HCRC));
    if (s->fl->write(off, h, JSTORE_HEAD))
        return -2;
    back = s->fl->read(off);
    for (i = 0; back && i < JSTORE_HEAD; i++)
        if (back[i] != h[i])
            return -2;
    s->top++;
    s->slot[r] = (uint8_t)tx->slot;
    s->seq[r] = s->top;
    s->len[r] = tx->len;
    s->next = (uint8_t)((r + 1u) % s->nreg);
    s->saves++;
    return 0;
}

int jstore_save(jstore_t *s, uint32_t slot, const void *src, uint32_t len)
{
    jstore_tx_t tx;
    int r = jstore_begin(s, &tx, slot, len);
    if (!r)
        r = jstore_put(s, &tx, src, len);
    if (!r)
        r = jstore_commit(s, &tx, jstore_crc32(0, (const uint8_t *)src, len));
    return r == -1 && tx.got == len ? -2 : r;   /* (written whole but not read back right: the flash) */
}

int jstore_wipe(jstore_t *s)
{
    uint32_t off, end = reg_off(s, s->nreg);
    int n = 0;
    for (off = s->base; off < end; off += 0x1000u) {
        if (sector_erased(s, off))
            continue;
        if (s->fl->erase(off))
            return -1;
        n++;
    }
    for (off = 0; off < JSTORE_MAXREG; off++)
        s->slot[off] = JSTORE_NONE;
    return n;
}

int jstore_clear(jstore_t *s, uint32_t slot)
{
    int rc = 0;
    if (slot >= s->nslot)
        return -1;
    for (;;) {                        /* the oldest copy first: a cut leaves at worst the newest, never an older one */
        uint32_t r, oldest = JSTORE_MAXREG;
        for (r = 0; r < s->nreg; r++)
            if (s->slot[r] == slot && (oldest == JSTORE_MAXREG || s->seq[r] < s->seq[oldest]))
                oldest = r;
        if (oldest == JSTORE_MAXREG)
            return rc;
        if (s->fl->erase(reg_off(s, oldest)))
            rc = -2;
        s->slot[oldest] = JSTORE_NONE;
    }
}
