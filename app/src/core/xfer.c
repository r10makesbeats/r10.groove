/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "xfer.h"
#include "remote.h"
#include "../store/projfile.h"

uint32_t xf_packed_len(uint32_t n) { return n + (n + 6u) / 7u; }

uint32_t xf_pack7(const uint8_t *in, uint32_t n, uint8_t *out)
{
    uint32_t i, k = 0;
    for (i = 0; i < n; i += 7u) {
        uint32_t j, m = n - i < 7u ? n - i : 7u, top = 0;
        for (j = 0; j < m; j++)
            top |= (uint32_t)(in[i + j] >> 7) << j;
        out[k++] = (uint8_t)top;
        for (j = 0; j < m; j++)
            out[k++] = (uint8_t)(in[i + j] & 0x7Fu);
    }
    return k;
}

int xf_unpack7(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t max)
{
    uint32_t i = 0, k = 0;
    while (i < n) {
        uint32_t j, top = in[i++], m = n - i < 7u ? n - i : 7u;
        if (!m || k + m > max)
            return -1;
        for (j = 0; j < m; j++)
            out[k++] = (uint8_t)((in[i + j] & 0x7Fu) | ((top >> j & 1u) << 7));
        i += m;
    }
    return (int)k;
}

void xf_put35(uint8_t *o, uint32_t v)
{
    uint32_t i;
    for (i = 0; i < 5u; i++, v >>= 7)
        o[i] = (uint8_t)(v & 0x7Fu);
}

uint32_t xf_get35(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 7 | (uint32_t)p[2] << 14 | (uint32_t)p[3] << 21 | (uint32_t)p[4] << 28;
}

/* -------------------------------------------------------------- defaults --- */
uint32_t xf_defs_frame(uint8_t *out, int on, const uint8_t *rec, uint32_t n)
{
    uint8_t b[XD_REC_MAX + 4u];
    uint32_t i, k = 0, crc;
    if (n > XD_REC_MAX)
        n = XD_REC_MAX;
    for (i = 0; i < n; i++)
        b[i] = rec[i];
    crc = jstore_crc32(0, b, n);
    for (i = 0; i < 4u; i++)
        b[n + i] = (uint8_t)(crc >> 8u * i);
    out[k++] = 0xF0, out[k++] = RG_ID0, out[k++] = RG_ID1, out[k++] = RG_ID2;
    out[k++] = RG_DEFAULTS, out[k++] = XD_READ, out[k++] = (uint8_t)(on != 0);
    k += xf_pack7(b, n + 4u, out + k);
    out[k++] = 0xF7;
    return k;
}

int xf_defs_take(const uint8_t *p, uint32_t n, uint8_t *rec, uint32_t n_rec)
{
    uint8_t b[XD_REC_MAX + 4u];
    uint32_t i, crc;
    if (n_rec > XD_REC_MAX || n < 5u || n - 5u != xf_packed_len(n_rec + 4u)
        || xf_unpack7(p + 5, n - 5u, b, n_rec + 4u) != (int)(n_rec + 4u))
        return -1;
    crc = (uint32_t)b[n_rec] | (uint32_t)b[n_rec + 1u] << 8 | (uint32_t)b[n_rec + 2u] << 16
          | (uint32_t)b[n_rec + 3u] << 24;
    if (jstore_crc32(0, b, n_rec) != crc)
        return -2;
    for (i = 0; i < n_rec; i++)
        rec[i] = b[i];
    return 0;
}

/* ------------------------------------------------------------------ dump --- */
void xf_dump_start(xf_dump_t *d, const uint8_t *src, uint32_t len, uint32_t from)
{
    d->src = src;
    d->js = 0;
    d->len = len;
    d->off = 0;
    d->crc = jstore_crc32(0, src, len);
    d->from = (uint8_t)(from & 0x7Fu);
    d->stage = 0;
}

int xf_dump_slot(xf_dump_t *d, const jstore_t *js, uint32_t slot)
{
    uint8_t b[XF_CHUNK];
    const uint8_t *p = jstore_data(js, slot);
    int len = jstore_size(js, slot);
    uint32_t o, crc = 0;
    d->src = 0;
    if (!p || len < 0)
        return -1;
    for (o = 0; o < (uint32_t)len; o += XF_CHUNK) {   /* the CRC of the bytes as the pieces will read them */
        uint32_t m = (uint32_t)len - o < XF_CHUNK ? (uint32_t)len - o : XF_CHUNK;
        if (jstore_copy(js, slot, o, b, m))
            return -1;
        crc = jstore_crc32(crc, b, m);
    }
    d->src = p;
    d->js = js;
    d->len = (uint32_t)len;
    d->off = 0;
    d->crc = crc;
    d->from = (uint8_t)(slot & 0x7Fu);
    d->stage = 0;
    return 0;
}

int xf_dump_busy(const xf_dump_t *d) { return d->src && d->stage < 3u; }

static uint32_t head(uint8_t *o, uint32_t sub)
{
    o[0] = 0xF0u, o[1] = RG_ID0, o[2] = RG_ID1, o[3] = RG_ID2, o[4] = RG_DUMP, o[5] = (uint8_t)sub;
    return 6u;
}

uint32_t xf_dump_next(xf_dump_t *d, uint8_t out[XF_FRAME_MAX])
{
    uint32_t k;
    if (!xf_dump_busy(d))
        return 0;
    if (d->stage == 0u) {
        k = head(out, XF_HEAD);
        out[k++] = d->from;
        xf_put35(out + k, d->len);
        xf_put35(out + k + 5u, d->crc);
        k += 10u;
        d->stage = d->len ? 1u : 2u;
    } else if (d->stage == 1u) {
        uint32_t m = d->len - d->off < XF_CHUNK ? d->len - d->off : XF_CHUNK;
        uint8_t b[XF_CHUNK];
        if (d->js && jstore_copy(d->js, d->from, d->off, b, m)) {
            d->stage = 3u;            /* (the slot's copy went: no end frame, the computer sees a dump cut off) */
            return 0;
        }
        k = head(out, XF_DATA);
        xf_put35(out + k, d->off);
        k += 5u;
        k += xf_pack7(d->js ? b : d->src + d->off, m, out + k);
        d->off += m;
        if (d->off >= d->len)
            d->stage = 2u;
    } else {
        k = head(out, XF_END);
        xf_put35(out + k, d->crc);
        k += 5u;
        d->stage = 3u;
    }
    out[k++] = 0xF7u;
    return k;
}

/* --------------------------------------------------------------- restore --- */
static void say(char *ans, const char *a, int32_t v, int with)
{
    uint32_t k = 0;
    ans[0] = 0;
    rg_cat(ans, &k, RG_TEXT_MAX + 1u, "restore: ");
    rg_cat(ans, &k, RG_TEXT_MAX + 1u, a);
    if (with)
        rg_cat_int(ans, &k, RG_TEXT_MAX + 1u, v);
}

void xf_restore_cancel(xf_rx_t *r) { r->on = 0, r->tx.on = 0; }

int xf_restore(xf_rx_t *r, jstore_t *js, const uint8_t *p, uint32_t n, int playing, char *ans)
{
    uint32_t op = n > 4u ? p[4] : 0xFFu;
    int rc;
    if (op == XF_ABORT) {
        xf_restore_cancel(r);
        say(ans, "abandoned", 0, 0);
        return 0;
    }
    if (playing) {                    /* a flash write never runs under the audio */
        xf_restore_cancel(r);
        say(ans, "stop first", 0, 0);
        return 0;
    }
    if (op == XF_HEAD) {
        uint32_t slot, len;
        xf_restore_cancel(r);
        if (n != 16u) {
            say(ans, "bad frame", 0, 0);
            return 0;
        }
        slot = p[5];
        len = xf_get35(p + 6);
        r->crc = xf_get35(p + 11);
        if (slot >= js->nslot) {
            say(ans, "no slot ", (int32_t)slot + 1, 1);
            return 0;
        }
        if (len < 8u || len > PROJFILE_MAX) {
            say(ans, "not a project", 0, 0);
            return 0;
        }
        rc = jstore_begin(js, &r->tx, slot, len);
        if (rc) {
            say(ans, rc == -1 ? "no room" : "flash failed", 0, 0);
            return 0;
        }
        r->on = 1;
        say(ans, "ready ", (int32_t)len, 1);
        return 0;
    }
    if (!r->on || !r->tx.on) {
        say(ans, "not begun", 0, 0);
        return 0;
    }
    if (op == XF_DATA) {
        uint8_t buf[XF_RX_MAX];       /* the piece unpacked: scratch for this call only (jstore_put writes it out
                                       * before it returns), so the main loop's stack, not 448 B of .bss */
        int m = n > 10u ? xf_unpack7(p + 10, n - 10u, buf, XF_RX_MAX) : -1;
        if (m <= 0 || xf_get35(p + 5) != r->tx.got) {
            xf_restore_cancel(r);
            say(ans, m <= 0 ? "bad frame" : "out of order", 0, 0);
            return 0;
        }
        rc = jstore_put(js, &r->tx, buf, (uint32_t)m);
        if (rc) {
            xf_restore_cancel(r);
            say(ans, rc == -1 ? "too long" : "flash failed", 0, 0);
            return 0;
        }
        say(ans, "got ", (int32_t)r->tx.got, 1);
        return 0;
    }
    if (op == XF_END) {
        const uint8_t *d = jstore_tx_data(js, &r->tx);
        uint32_t slot = r->tx.slot;
        int chk;
        r->on = 0;
        if (r->tx.got != r->tx.len || !d || !jstore_tx_check(js, &r->tx, r->crc)) {
            r->tx.on = 0;
            say(ans, r->tx.got != r->tx.len ? "short" : "bad crc", 0, 0);
            return 0;
        }
        chk = projfile_validate(d, r->tx.len, 0);   /* (it reads the bytes before the bank: the first extent's) */
        if (chk) {                    /* (whole and intact, but not a project this firmware loads) */
            r->tx.on = 0;
            say(ans, chk == -2 ? "other version" : "not a project", 0, 0);
            return 0;
        }
        rc = jstore_commit(js, &r->tx, r->crc);
        if (rc) {
            say(ans, rc == -1 ? "bad crc" : "flash failed", 0, 0);
            return 0;
        }
        say(ans, "done slot ", (int32_t)slot + 1, 1);
        return 1;
    }
    say(ans, "bad frame", 0, 0);
    return 0;
}
