/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "jstore.h"

/* the head: magic, slot (16), 0 (16), seq, len, data CRC, 8 bytes 0, head CRC (over the 28 bytes before it) */
enum { H_MAGIC = 0, H_SLOT = 4, H_SEQ = 8, H_LEN = 12, H_DCRC = 16, H_HCRC = 28 };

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

void jstore_init(jstore_t *s, const jflash_t *fl, uint32_t magic, uint32_t base, uint32_t region, uint32_t room,
                 uint32_t nreg, uint32_t nslot)
{
    uint32_t r;
    s->fl = fl;
    s->magic = magic;
    s->base = base;
    s->region = region;
    s->room = room + JSTORE_HEAD > region ? region - JSTORE_HEAD : room;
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

/* a region's head and data as they stand: 1 valid (slot, seq, len out) */
static int reg_valid(const jstore_t *s, uint32_t r, uint32_t *slot, uint32_t *seq, uint32_t *len)
{
    const uint8_t *h = s->fl->read(reg_off(s, r));
    uint32_t n;
    if (!h || rd32(h + H_MAGIC) != s->magic || jstore_crc32(0, h, H_HCRC) != rd32(h + H_HCRC))
        return 0;
    n = rd32(h + H_LEN);
    if ((rd32(h + H_SLOT) & 0xFFFFu) >= s->nslot || n > s->room
        || jstore_crc32(0, h + JSTORE_HEAD, n) != rd32(h + H_DCRC))
        return 0;
    *slot = rd32(h + H_SLOT) & 0xFFFFu;
    *seq = rd32(h + H_SEQ);
    *len = n;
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
    uint32_t r = 0, k, off, nsec;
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
    nsec = (JSTORE_HEAD + len + 0xFFFu) / 0x1000u;
    s->slot[r] = JSTORE_NONE;         /* whatever it held is going */
    for (k = 0; k < nsec; k++)        /* the head's sector first: a cut from here on leaves no head */
        if (!sector_erased(s, off + k * 0x1000u) && s->fl->erase(off + k * 0x1000u))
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
    if (!tx->on || n > tx->len - tx->got)
        return -1;
    if (n && s->fl->write(reg_off(s, tx->reg) + JSTORE_HEAD + tx->got, src, n)) {
        tx->on = 0;
        return -2;
    }
    tx->got += n;
    return 0;
}

const uint8_t *jstore_tx_data(const jstore_t *s, const jstore_tx_t *tx)
{
    const uint8_t *h = tx->on ? s->fl->read(reg_off(s, tx->reg)) : 0;
    return h ? h + JSTORE_HEAD : 0;
}

int jstore_commit(jstore_t *s, jstore_tx_t *tx, uint32_t crc)
{
    uint8_t h[JSTORE_HEAD];
    const uint8_t *back;
    uint32_t off, i, r = tx->reg;
    if (!tx->on || tx->got != tx->len)
        return -1;
    tx->on = 0;
    off = reg_off(s, r);
    back = s->fl->read(off + JSTORE_HEAD);
    if (!back || jstore_crc32(0, back, tx->len) != crc)
        return -1;
    for (i = 0; i < JSTORE_HEAD; i++)
        h[i] = 0;
    wr32(h + H_MAGIC, s->magic);
    wr32(h + H_SLOT, tx->slot);
    wr32(h + H_SEQ, s->top + 1u);
    wr32(h + H_LEN, tx->len);
    wr32(h + H_DCRC, crc);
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
