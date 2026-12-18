/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "fixture.h"
#include "engines/bass.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "engines/choir.h"
#include "engines/piano.h"
#include "store/projfile.h"
#include <stddef.h>
#include <string.h>

project_t F_prj;
pattern_t F_pat[2];
core_t F_core;
uint32_t F_midi[1024], F_nmidi;
fx_ev_t F_ev[FX_EVS];
uint32_t F_nev;
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u], clip_buf[GROOVE_UNDO_BYTES / 4u];
static uint32_t now;
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u];
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u];   /* the STRINGS slots */
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u];
static uint32_t choir_mem[GROOVE_CHOIR_SLOTS * CHOIR_SLOT_BYTES / 4u];
static uint32_t piano_mem[GROOVE_PIANO_SLOTS * PIANO_SLOT_BYTES / 4u];
static seq_ev_t blk_ev[SEQ_QUEUE];
static uint32_t fx_mem[MIX_MEM_BYTES / 4u];   /* the FX lines (the pool on the device) */
static mix_bufs_t fx_bufs;

static void midi(uint32_t pkt)
{
    if (F_nmidi < 1024u)
        F_midi[F_nmidi++] = pkt;
}

void fx_reset(void)
{
    static const core_hooks_t HK = {0, 0, midi, 0, 0, 0, 0};
    core_register_params();
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    choir_attach(choir_mem, sizeof choir_mem);
    piano_attach(piano_mem, sizeof piano_mem);
    project_defaults(&F_prj);
    core_init(&F_core, &F_prj, &F_pat[0], &F_pat[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, &HK);
    core_attach(&F_core, fx_mem, sizeof fx_mem, &fx_bufs);
    core_udefs_put(&F_core, 0);       /* (no player's defaults: a suite that sets them is not the next one's) */
    F_nmidi = F_nev = now = 0;
}

pattern_t *fx_pat(void) { return core_pat(&F_core); }
void fx_play(void) { transport_req_toggle(&F_core.seq.tp); }
uint32_t fx_now(void) { return now; }
float fx_spp(void) { return seq_spp(&F_core.seq); }

void fx_run(uint32_t frames, uint32_t blk)
{
    while (frames) {
        uint32_t n = frames < blk ? frames : blk, got, i;
        got = seq_block(&F_core.seq, n, blk_ev, SEQ_QUEUE);
        core_sets_take(&F_core);      /* (core_render's: a pattern's sounds on its first step) */
        for (i = 0; i < got && F_nev < FX_EVS; i++) {
            F_ev[F_nev].t = now + (uint32_t)blk_ev[i].at;
            F_ev[F_nev++].e = blk_ev[i];
        }
        now += n;
        frames -= n;
    }
}

uint32_t fx_count(uint32_t type, int lane)
{
    uint32_t i, c = 0;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == type && (lane < 0 || F_ev[i].e.lane == (uint32_t)lane))
            c++;
    return c;
}

const fx_ev_t *fx_nth(uint32_t type, int lane, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < F_nev; i++)
        if (F_ev[i].e.type == type && (lane < 0 || F_ev[i].e.lane == (uint32_t)lane) && !n--)
            return &F_ev[i];
    return 0;
}

void fx_trig(uint32_t lane, uint32_t step, uint32_t vel)
{
    step_t *s = pattern_step(fx_pat(), lane, step);
    s->flags |= SF_TRIG;
    s->vel = (uint8_t)vel;
}

/* ---- older formats, made from this version's (the migrations' tests) ---- */
static uint32_t g16(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8; }
static uint32_t g32(const uint8_t *b) { return g16(b) | g16(b + 2) << 16; }
static void p16(uint8_t *b, uint32_t v) { b[0] = (uint8_t)v, b[1] = (uint8_t)(v >> 8); }
static void p32(uint8_t *b, uint32_t v) { p16(b, v), p16(b + 2, v >> 16); }

/* version 5's step test: anything but the defaults, SF_LOCKS included (that version stored it) */
static int v5_used(const pattern_t *p, uint32_t l, uint32_t s)
{
    const step_t *st = pattern_step_c(p, l, s);
    const uint8_t *n = l < GROOVE_TRACKS ? p->note[l][s] : 0;
    return st->flags || st->vel != STEP_VEL_DEFAULT || st->len != STEP_LEN_DEFAULT || st->micro || st->prob != 100u
        || st->cond || st->ramp || st->arp
        || (n && (n[0] != 60u || n[1] != GROOVE_NOTE_NONE || n[2] != GROOVE_NOTE_NONE || n[3] != GROOVE_NOTE_NONE));
}

/* the version 5 packer as it was (0.2.x / 0.3.0): the older patterns the migrations read */
uint32_t fx_pattern_v5(const pattern_t *p, uint8_t *out, uint32_t max)
{
    uint32_t pos = 42u, l, s, k, lanes[2] = {0, 0}, i;
    if (max < 42u)
        return 0;
    out[0] = 'G', out[1] = 'P', out[2] = 5u, out[3] = 0;
    p16(out + 6, p->nlock);
    p16(out + 8, pattern_sfx_count(p));
    for (l = 0; l < GROOVE_TRACKS; l++) {
        out[10 + 2 * l] = p->trk[l].len;
        out[11 + 2 * l] = p->trk[l].swing;
    }
    for (l = 0; l < GROOVE_LANES; l++) {
        uint8_t mask[8] = {0};
        uint32_t any = 0;
        for (s = 0; s < GROOVE_MAX_STEPS; s++)
            if (v5_used(p, l, s)) {
                mask[s >> 3] = (uint8_t)(mask[s >> 3] | 1u << (s & 7u));
                any = 1;
            }
        if (!any)
            continue;
        lanes[l >> 5] |= 1u << (l & 31u);
        if (pos + 8u > max)
            return 0;
        for (k = 0; k < 8u; k++)
            out[pos++] = mask[k];
        for (s = 0; s < GROOVE_MAX_STEPS; s++) {
            const step_t *st;
            if (!(mask[s >> 3] >> (s & 7u) & 1u))
                continue;
            if (pos + (l < GROOVE_TRACKS ? 12u : 8u) > max)
                return 0;
            st = pattern_step_c(p, l, s);
            out[pos++] = st->flags, out[pos++] = st->vel, out[pos++] = st->len, out[pos++] = (uint8_t)st->micro;
            out[pos++] = st->prob, out[pos++] = st->cond, out[pos++] = (uint8_t)st->ramp, out[pos++] = st->arp;
            if (l < GROOVE_TRACKS)
                for (k = 0; k < 4u; k++)   /* (version 5's 4 notes a step) */
                    out[pos++] = p->note[l][s][k];
        }
    }
    p32(out + 42u - 8u, lanes[0]);
    p32(out + 42u - 4u, lanes[1]);
    if (pos + 4u * p->nlock > max)
        return 0;
    for (i = 0; i < p->nlock; i++, pos += 4u)
        p32(out + pos, p->lock[i]);
    if (pos + 7u * pattern_sfx_count(p) > max)
        return 0;
    for (s = 0; s < GROOVE_MAX_STEPS; s++)
        if (p->sfx[s].id) {
            out[pos++] = (uint8_t)s, out[pos++] = p->sfx[s].id, out[pos++] = p->sfx[s].len;
            for (k = 0; k < 4u; k++)
                out[pos++] = p->sfx[s].v[k];
        }
    p16(out + 4, pos);
    return pos;
}

uint32_t fx_bank_old(const project_t *p)
{
    uint32_t i, len, n = 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        const uint8_t *b = project_bank_get(p, i, &len);
        /* (0.4.0: older than the last version with no sounds behind the pattern: what a load's repack takes; an
         * entry may be only its pattern's sounds) */
        n += len >= 3u && b[0] == 'G' && b[1] == 'P' && b[2] < PATTERN_LEGACY;
    }
    return n;
}

uint32_t fx_pattern_v4(const uint8_t *in, uint32_t n, uint8_t *out)
{
    static pattern_t q;
    static uint8_t v5[GROOVE_BANK_BYTES];
    uint32_t l, k, pos = 42u, o = 44u, nlock, nsfx, kit, m, i;
    uint64_t lanes;
    if (n >= 3u && in[2] == PATTERN_VERSION) {   /* (this version's bytes: version 5's first) */
        if (pattern_unpack(&q, in, n) || !(n = fx_pattern_v5(&q, v5, sizeof v5)))
            return 0;
        in = v5;
    }
    if (n < 42u || in[2] != 5u)
        return 0;
    nlock = g16(in + 6), nsfx = g16(in + 8);
    lanes = (uint64_t)g32(in + 34) | (uint64_t)g32(in + 38) << 32;
    if (lanes >> 8 & 15u)
        return 0;                     /* (tracks 9-12 had no lanes then) */
    kit = (uint32_t)(lanes >> GROOVE_TRACKS);
    m = (uint32_t)(lanes & 0xFFu) | kit << 8;
    for (k = 0; k < 10u; k++)
        out[k] = in[k];
    out[2] = 4u;
    for (l = 0; l < 8u; l++) {
        out[10 + 4 * l] = in[10 + 2 * l], out[11 + 4 * l] = in[11 + 2 * l];
        out[12 + 4 * l] = out[13 + 4 * l] = 0;
    }
    p32(out + 40, m);
    for (l = 0; l < GROOVE_LANES; l++) {   /* the lanes' bytes as they are (only their numbers moved) */
        uint32_t cnt = 0, s;
        if (!(lanes >> l & 1u))
            continue;
        for (s = 0; s < 64u; s++)
            cnt += in[pos + s / 8u] >> (s & 7u) & 1u;
        k = 8u + cnt * (l < GROOVE_TRACKS ? 12u : 8u);
        for (i = 0; i < k; i++)
            out[o + i] = in[pos + i];
        pos += k, o += k;
    }
    for (i = 0; i < nlock; i++, pos += 4u, o += 4u) {
        uint32_t e = g32(in + pos), la = LOCK_LANE(e);
        la = la < GROOVE_TRACKS ? la : la - (GROOVE_TRACKS - 8u);
        p32(out + o, la << 27 | LOCK_STEP(e) << 21 | LOCK_PID(e) << 14 | ((uint32_t)lock_value(e) & 0x3FFFu));
    }
    for (i = 0; i < nsfx * 7u; i++)
        out[o++] = in[pos++];
    p16(out + 4, o);
    return o;
}

uint32_t fx_project_v9(const project_t *p, uint8_t *out)
{
    project_v9_t *q = (project_v9_t *)(void *)out;
    uint32_t i, t, k, used = 0;
    memset(out, 0, sizeof *q);
    q->magic = p->magic, q->version = 9u, q->size = (uint16_t)sizeof *q, q->bpm = p->bpm;
    q->swing = p->swing, q->scale = p->scale, q->root = p->root, q->clock = p->clock, q->clock_out = p->clock_out;
    q->quant = p->quant, q->pattern = p->pattern < 16u ? p->pattern : 0u, q->mute = (uint8_t)p->mute;
    q->solo = (uint8_t)p->solo, q->bend = p->bend, q->seed = p->seed;
    memcpy(q->trk, p->trk, sizeof q->trk);
    for (t = 0; t < 8u; t++)
        for (k = 0; k < 2u; k++) {    /* DUCK SOURCE: the kit sounds' old numbers */
            int16_t *v = &q->trk[t].p[k ? PID_INS2 : PID_INS1];
            if (v[0] == FX_DUCK && v[1 + DUCK_SOURCE] >= DUCK_SRC_KIT)
                v[1 + DUCK_SOURCE] = (int16_t)(v[1 + DUCK_SOURCE] - (DUCK_SRC_KIT - DUCK_SRC_KIT_V9));
        }
    memcpy(q->ks, p->ks, sizeof q->ks);
    q->fx = p->fx, q->rec = p->rec, q->lofi = p->lofi, q->perf = p->perf;
    memcpy(q->live, p->live, sizeof q->live);
    memcpy(q->pin, p->pin, sizeof q->pin);
    for (i = 0; i < 16u; i++) {       /* the patterns in their version 4 bytes */
        uint32_t len;
        const uint8_t *b = sset_bank_pattern(p, i, &len);   /* (the pattern alone: that version had no sounds behind it) */
        uint32_t n = len ? fx_pattern_v4(b, len, q->bank + used) : 0u;
        q->bank_len[i] = (uint16_t)n;
        used += n;
    }
    return (uint32_t)offsetof(project_v9_t, bank) + used;
}

uint32_t fx_unnamed(uint8_t *bytes, const project_t *p, uint8_t version)
{
    uint32_t head = offsetof(project_t, name), len = project_bank_used(p);
    uint32_t size = version < 14u ? PROJFILE_V13_BYTES : PROJECT_BYTES - PROJECT_NAME;
    memcpy(bytes, p, head);
    memcpy(bytes + head, p->bank, len);
    bytes[4] = version;
    bytes[5] = 0;
    bytes[6] = (uint8_t)size;
    bytes[7] = (uint8_t)(size >> 8);
    return head + len;
}
