/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "pattern.h"
#include "params.h"
#include "../fx/fx.h"

uint32_t cond_ab(uint32_t a, uint32_t b)
{
    uint32_t base = COND_AB, k;
    if (b < 2u || b > COND_AB_MAX || a < 1u || a > b)
        return COND_NONE;
    for (k = 2; k < b; k++)
        base += k;
    return base + a - 1u;
}

int cond_ab_parts(uint32_t cond, uint32_t *a, uint32_t *b)
{
    uint32_t k, base = COND_AB;
    if (cond < COND_AB || cond >= COND_COUNT)
        return 0;
    for (k = 2; k <= COND_AB_MAX; k++) {
        if (cond < base + k) {
            *a = cond - base + 1u;
            *b = k;
            return 1;
        }
        base += k;
    }
    return 0;
}

void cond_text(uint32_t cond, char *o)
{
    static const char *const NAMED[COND_AB] = {"--", "FILL", "!FILL", "1ST", "!1ST", "PRE", "!PRE"};
    uint32_t a, b, i;
    if (cond < COND_AB) {
        for (i = 0; NAMED[cond][i]; i++)
            o[i] = NAMED[cond][i];
        o[i] = 0;
    } else if (cond_ab_parts(cond, &a, &b)) {
        o[0] = (char)('0' + a), o[1] = ':', o[2] = (char)('0' + b), o[3] = 0;
    } else {
        o[0] = '?', o[1] = 0;
    }
}

float arp_rate_iv(uint32_t r)
{
    static const float IV[ARP_RATES] = {1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f, 2.0f / 3.0f};
    return IV[r < ARP_RATES ? r : 0u];
}

void step_default(step_t *s)
{
    s->flags = 0;
    s->vel = STEP_VEL_DEFAULT;
    s->len = STEP_LEN_DEFAULT;
    s->micro = 0;
    s->prob = 100;
    s->cond = COND_NONE;
    s->ramp = 0;
    s->arp = 0;
}

static int step_is_default(const step_t *s)
{
    return !s->flags && s->vel == STEP_VEL_DEFAULT && s->len == STEP_LEN_DEFAULT && !s->micro && s->prob == 100u
        && !s->cond && !s->ramp && !s->arp;
}

static void notes_default(uint8_t *n)
{
    n[0] = 60;
    n[1] = n[2] = n[3] = GROOVE_NOTE_NONE;
}

void pattern_clear(pattern_t *p)
{
    uint32_t l, s;
    p->version = PATTERN_VERSION;
    p->nlock = 0;
    for (l = 0; l < GROOVE_TRACKS; l++) {
        p->trk[l].len = 16;
        p->trk[l].swing = 0;
        p->trk[l].rsv[0] = p->trk[l].rsv[1] = 0;
    }
    for (l = 0; l < GROOVE_LANES; l++)
        for (s = 0; s < GROOVE_MAX_STEPS; s++) {
            step_default(pattern_step(p, l, s));
            if (l < GROOVE_TRACKS)
                notes_default(p->note[l][s]);
        }
    for (s = 0; s < GROOVE_LOCKS; s++)
        p->lock[s] = 0;
    pattern_sfx_clear(p);
}

void pattern_sfx_clear(pattern_t *p)
{
    uint32_t s;
    for (s = 0; s < GROOVE_MAX_STEPS; s++)
        p->sfx[s].id = p->sfx[s].len = p->sfx[s].v[0] = p->sfx[s].v[1] = p->sfx[s].v[2] = p->sfx[s].v[3] = 0;
}

uint32_t pattern_sfx_count(const pattern_t *p)
{
    uint32_t s, n = 0;
    for (s = 0; s < GROOVE_MAX_STEPS; s++)
        n += p->sfx[s].id != 0u;
    return n;
}

step_t *pattern_step(pattern_t *p, uint32_t lane, uint32_t step)
{
    step &= GROOVE_MAX_STEPS - 1u;
    if (lane < GROOVE_TRACKS)
        return &p->mel[lane][step];
    lane -= GROOVE_TRACKS;
    if (lane >= GROOVE_KIT_SLOTS * GROOVE_KIT_SOUNDS)
        lane = 0;
    return &p->kit[lane / GROOVE_KIT_SOUNDS][lane % GROOVE_KIT_SOUNDS][step];
}

const step_t *pattern_step_c(const pattern_t *p, uint32_t lane, uint32_t step)
{
    return pattern_step((pattern_t *)p, lane, step);
}

int32_t pattern_low_note(const pattern_t *p, uint32_t lane, uint32_t step)
{
    int32_t low = -1;
    uint32_t k;
    if (lane >= GROOVE_TRACKS || step >= GROOVE_MAX_STEPS || !(p->mel[lane][step].flags & SF_TRIG))
        return -1;
    for (k = 0; k < GROOVE_CHORD; k++)
        if (p->note[lane][step][k] <= 127u && (low < 0 || p->note[lane][step][k] < low))
            low = p->note[lane][step][k];
    return low;
}

void notes_move(uint8_t *notes, uint32_t n, int32_t low)
{
    int32_t was = 128, d, v;
    uint32_t k;
    for (k = 0; k < n; k++)
        was = notes[k] < was ? notes[k] : was;
    if (!n || was > 127)
        return;
    d = low - was;
    for (k = 0; k < n; k++) {
        v = (int32_t)notes[k] + d;
        notes[k] = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
    }
}

uint8_t *pattern_notes(pattern_t *p, uint32_t lane, uint32_t step)
{
    return lane < GROOVE_TRACKS ? p->note[lane][step & (GROOVE_MAX_STEPS - 1u)] : 0;
}

uint32_t pattern_master_len(const pattern_t *p)
{
    uint32_t t, m = 1;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (p->trk[t].len > m)
            m = p->trk[t].len;
    return m;
}

/* ------------------------------------------------------------------ locks --- */
static uint32_t key_of(uint32_t lane, uint32_t step, uint32_t pid) { return LOCK_KEY(LOCK_MAKE(lane, step, pid, 0)); }

/* the first entry whose key is >= key */
static uint32_t lower_bound(const pattern_t *p, uint32_t key)
{
    uint32_t lo = 0, hi = p->nlock;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2u;
        if (LOCK_KEY(p->lock[mid]) < key)
            lo = mid + 1u;
        else
            hi = mid;
    }
    return lo;
}

uint32_t pattern_lock_first(const pattern_t *p, uint32_t lane, uint32_t step) { return lower_bound(p, key_of(lane, step, 0)); }

int pattern_lock_find(const pattern_t *p, uint32_t lane, uint32_t step, uint32_t pid)
{
    uint32_t k = key_of(lane, step, pid), i = lower_bound(p, k);
    return i < p->nlock && LOCK_KEY(p->lock[i]) == k ? (int)i : -1;
}

static void flag_locks(pattern_t *p, uint32_t lane, uint32_t step)
{
    step_t *s = pattern_step(p, lane, step);
    uint32_t i = pattern_lock_first(p, lane, step);
    int any = i < p->nlock && LOCK_LANE(p->lock[i]) == lane && LOCK_STEP(p->lock[i]) == step;
    s->flags = (uint8_t)(any ? s->flags | SF_LOCKS : s->flags & ~SF_LOCKS);
}

int pattern_lock_set(pattern_t *p, uint32_t lane, uint32_t step, uint32_t pid, int32_t v)
{
    uint32_t k, i, j;
    if (lane >= GROOVE_LANES || step >= GROOVE_MAX_STEPS || pid > 127u)
        return -1;
    v = v < PARAM_VMIN ? PARAM_VMIN : v > PARAM_VMAX ? PARAM_VMAX : v;
    k = key_of(lane, step, pid);
    i = lower_bound(p, k);
    if (i < p->nlock && LOCK_KEY(p->lock[i]) == k) {
        p->lock[i] = LOCK_MAKE(lane, step, pid, v);
    } else {
        if (p->nlock >= GROOVE_LOCKS)
            return -1;
        for (j = p->nlock; j > i; j--)
            p->lock[j] = p->lock[j - 1u];
        p->lock[i] = LOCK_MAKE(lane, step, pid, v);
        p->nlock++;
    }
    flag_locks(p, lane, step);
    return 0;
}

static void remove_at(pattern_t *p, uint32_t i)
{
    for (; i + 1u < p->nlock; i++)
        p->lock[i] = p->lock[i + 1u];
    p->nlock--;
    p->lock[p->nlock] = 0;
}

int pattern_lock_clear(pattern_t *p, uint32_t lane, uint32_t step, uint32_t pid)
{
    int i = pattern_lock_find(p, lane, step, pid);
    if (i < 0)
        return 0;
    remove_at(p, (uint32_t)i);
    flag_locks(p, lane, step);
    return 1;
}

uint32_t pattern_lock_clear_range(pattern_t *p, uint32_t lane, uint32_t step0, uint32_t nsteps, int pid)
{
    uint32_t i = 0, n = 0, s;
    while (i < p->nlock) {
        uint32_t e = p->lock[i];
        if (LOCK_LANE(e) == lane && LOCK_STEP(e) >= step0 && LOCK_STEP(e) < step0 + nsteps
            && (pid < 0 || LOCK_PID(e) == (uint32_t)pid)) {
            remove_at(p, i);
            n++;
        } else {
            i++;
        }
    }
    for (s = step0; s < step0 + nsteps && s < GROOVE_MAX_STEPS; s++)
        flag_locks(p, lane, s);
    return n;
}

uint32_t pattern_lock_map(pattern_t *p, uint32_t lane, int32_t (*fn)(void *ctx, uint32_t pid, int32_t *v), void *ctx)
{
    uint32_t i, j, n = 0, w = 0;
    /* in place: a new id or value (or 0xFFFFFFFF: dropped), then one insertion sort (only a step's own entries can
     * have moved past each other), then the dropped and the doubled out (a step keeps the first of two) */
    for (i = 0; i < p->nlock; i++) {
        uint32_t e = p->lock[i], pid = LOCK_PID(e);
        int32_t v = lock_value(e), to;
        if (LOCK_LANE(e) != lane)
            continue;
        to = fn(ctx, pid, &v);
        if (to == (int32_t)pid && v == lock_value(e))
            continue;
        n++;
        v = v < PARAM_VMIN ? PARAM_VMIN : v > PARAM_VMAX ? PARAM_VMAX : v;
        p->lock[i] = to < 0 || to > 127 ? 0xFFFFFFFFu : LOCK_MAKE(lane, LOCK_STEP(e), (uint32_t)to, v);
    }
    if (!n)
        return 0;
    for (i = 1; i < p->nlock; i++) {  /* (a dropped entry sorts last: lane 63 is no lane) */
        uint32_t e = p->lock[i];
        for (j = i; j > 0 && LOCK_KEY(p->lock[j - 1u]) > LOCK_KEY(e); j--)
            p->lock[j] = p->lock[j - 1u];
        p->lock[j] = e;
    }
    for (i = 0; i < p->nlock; i++) {
        uint32_t e = p->lock[i];
        if (e == 0xFFFFFFFFu || (w && LOCK_KEY(p->lock[w - 1u]) == LOCK_KEY(e)))
            continue;
        p->lock[w++] = e;
    }
    for (i = w; i < p->nlock; i++)
        p->lock[i] = 0;
    p->nlock = (uint16_t)w;
    for (i = 0; i < GROOVE_MAX_STEPS; i++)
        flag_locks(p, lane, i);
    return n;
}

uint32_t pattern_lock_count(const pattern_t *p, uint32_t lane, int step)
{
    uint32_t i, n = 0;
    for (i = 0; i < p->nlock; i++)
        if (LOCK_LANE(p->lock[i]) == lane && (step < 0 || LOCK_STEP(p->lock[i]) == (uint32_t)step))
            n++;
    return n;
}

/* ------------------------------------------------------------------ edits --- */
void pattern_clear_lane(pattern_t *p, uint32_t lane)
{
    uint32_t s;
    pattern_lock_clear_range(p, lane, 0, GROOVE_MAX_STEPS, -1);
    for (s = 0; s < GROOVE_MAX_STEPS; s++) {
        step_default(pattern_step(p, lane, s));
        if (lane < GROOVE_TRACKS)
            notes_default(p->note[lane][s]);
    }
}

void pattern_copy_steps(const pattern_t *p, pclip_t *c, uint32_t lane0, uint32_t nlanes, uint32_t step0,
                        uint32_t nsteps)
{
    uint32_t l, s, i, k;
    nlanes = nlanes > GROOVE_KIT_SOUNDS ? GROOVE_KIT_SOUNDS : nlanes;
    nsteps = nsteps > GROOVE_PAGE_STEPS ? GROOVE_PAGE_STEPS : nsteps;
    c->nlanes = (uint8_t)nlanes;
    c->nsteps = (uint8_t)nsteps;
    c->has_notes = lane0 < GROOVE_TRACKS;
    c->nlock = 0;
    for (l = 0; l < nlanes; l++)
        for (s = 0; s < nsteps; s++)
            c->st[l][s] = *pattern_step_c(p, lane0 + l, step0 + s);
    if (c->has_notes)
        for (s = 0; s < nsteps; s++)
            for (k = 0; k < GROOVE_CHORD; k++)
                c->note[s][k] = p->note[lane0][(step0 + s) & 63u][k];
    for (i = 0; i < p->nlock && c->nlock < CLIP_LOCKS; i++) {
        uint32_t e = p->lock[i], la = LOCK_LANE(e), st = LOCK_STEP(e);
        if (la >= lane0 && la < lane0 + nlanes && st >= step0 && st < step0 + nsteps)
            c->lock[c->nlock++] = LOCK_MAKE(la - lane0, st - step0, LOCK_PID(e), lock_value(e));
    }
}

uint32_t pattern_paste_steps(pattern_t *p, const pclip_t *c, uint32_t lane0, uint32_t step0)
{
    uint32_t l, s, k, i, dropped = 0;
    for (l = 0; l < c->nlanes && lane0 + l < GROOVE_LANES; l++)
        for (s = 0; s < c->nsteps && step0 + s < GROOVE_MAX_STEPS; s++) {
            step_t *d = pattern_step(p, lane0 + l, step0 + s);
            *d = c->st[l][s];
            d->flags = (uint8_t)(d->flags & ~SF_LOCKS);
        }
    for (l = 0; l < c->nlanes && lane0 + l < GROOVE_LANES; l++)
        pattern_lock_clear_range(p, lane0 + l, step0, c->nsteps, -1);
    if (c->has_notes && lane0 < GROOVE_TRACKS)
        for (s = 0; s < c->nsteps && step0 + s < GROOVE_MAX_STEPS; s++)
            for (k = 0; k < GROOVE_CHORD; k++)
                p->note[lane0][step0 + s][k] = c->note[s][k];
    for (i = 0; i < c->nlock; i++) {
        uint32_t e = c->lock[i], la = lane0 + LOCK_LANE(e), st = step0 + LOCK_STEP(e);
        if (la >= GROOVE_LANES || st >= GROOVE_MAX_STEPS || pattern_lock_set(p, la, st, LOCK_PID(e), lock_value(e)))
            dropped++;
    }
    return dropped;
}

int pattern_double_track(pattern_t *p, uint32_t track, const uint8_t *lanes, uint32_t nlanes)
{
    uint32_t len = p->trk[track].len, l, s, k, i, j;
    if (len > GROOVE_MAX_STEPS / 2u)
        return 0;
    for (j = 0; j < nlanes; j++) {
        l = lanes[j];
        pattern_lock_clear_range(p, l, len, len, -1);
        for (s = 0; s < len; s++) {
            step_t *d = pattern_step(p, l, s + len);
            *d = *pattern_step(p, l, s);
            d->flags = (uint8_t)(d->flags & ~SF_LOCKS);
            if (l < GROOVE_TRACKS)
                for (k = 0; k < GROOVE_CHORD; k++)
                    p->note[l][s + len][k] = p->note[l][s][k];
        }
        /* the locks of steps 0..len-1 again, len later: each insert lands after i (a later step), and the copies
         * (steps >= len) are passed over, so walking the growing pool visits every original once */
        for (i = 0; i < p->nlock; i++) {
            uint32_t e = p->lock[i];
            if (LOCK_LANE(e) == l && LOCK_STEP(e) < len)
                pattern_lock_set(p, l, LOCK_STEP(e) + len, LOCK_PID(e), lock_value(e));
        }
    }
    p->trk[track].len = (uint8_t)(len * 2u);
    return 1;
}

/* ---------------------------------------------------------------- packing --- */
/* --------------------------------------------------------------- quantise --- */
static int32_t floor_div(int32_t a, int32_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

int32_t quant_tick(int32_t tick, uint32_t len, uint32_t grid, uint32_t strength)
{
    int32_t g = (int32_t)grid * QUANT_TICKS, end = (int32_t)(len ? len : 16u) * QUANT_TICKS, at, d;
    if (!g)
        return tick;
    at = floor_div(tick + g / 2 - 1, g) * g;      /* the nearest grid point, a tie to the earlier one */
    if (end - tick < (tick > at ? tick - at : at - tick))
        at = end;                                 /* nearer the loop's end: the next step 0 */
    d = (at - tick) * (int32_t)(strength > 100u ? 100u : strength);
    return tick + (d >= 0 ? d + 50 : d - 50) / 100;
}

uint32_t quant_split(int32_t tick, uint32_t len, int32_t *micro)
{
    int32_t step = floor_div(tick, QUANT_TICKS), m = tick - step * QUANT_TICKS, l = (int32_t)(len ? len : 16u);
    if (m > STEP_MICRO_MAX) {                     /* past half way: the next step, early */
        step++;
        m -= QUANT_TICKS;
    }
    *micro = m;
    step %= l;
    return (uint32_t)(step < 0 ? step + l : step);
}

uint32_t pattern_quantize(pattern_t *p, uint32_t lane, uint32_t len, const uint8_t *sel, uint32_t grid,
                          uint32_t strength)
{
    step_t src[GROOVE_MAX_STEPS];
    uint8_t nt[GROOVE_MAX_STEPS][GROOVE_CHORD], dst[GROOVE_MAX_STEPS], from[GROOVE_MAX_STEPS], moving[GROOVE_MAX_STEPS];
    int8_t mic[GROOVE_MAX_STEPS], map[GROOVE_MAX_STEPS];   /* map: where each step's locks go (-1: dropped) */
    uint32_t s, i, k, moved = 0;
    uint8_t *n;
    if (lane >= GROOVE_LANES || !grid)
        return 0;
    len = len < 1u ? 1u : len > GROOVE_MAX_STEPS ? GROOVE_MAX_STEPS : len;
    for (s = 0; s < GROOVE_MAX_STEPS; s++) {
        map[s] = (int8_t)s;
        from[s] = moving[s] = 0;
    }
    for (s = 0; s < len; s++) {       /* where each trig goes; the movers' steps emptied */
        step_t *st = pattern_step(p, lane, s);
        int32_t m;
        if (!(st->flags & SF_TRIG) || (sel && !sel[s]))
            continue;
        dst[s] = (uint8_t)quant_split(quant_tick((int32_t)s * QUANT_TICKS + st->micro, len, grid, strength), len, &m);
        mic[s] = (int8_t)m;
        if (dst[s] == s && m == st->micro)
            continue;                 /* already there */
        moving[s] = 1;
        src[s] = *st;
        n = pattern_notes(p, lane, s);
        for (k = 0; k < GROOVE_CHORD; k++)
            nt[s][k] = n ? n[k] : 0;
        step_default(st);
        if (n)
            notes_default(n);
    }
    for (s = 0; s < len; s++) {       /* each into place: on a trig the louder one stays */
        uint32_t d;
        step_t *st;
        if (!moving[s])
            continue;
        d = dst[s];
        st = pattern_step(p, lane, d);
        if (st->flags & SF_TRIG) {
            if (src[s].vel <= st->vel) {
                map[s] = -1;          /* it lost: gone, with its locks */
                continue;
            }
            if (from[d])
                map[from[d] - 1u] = -1;   /* an earlier mover lost its place */
            else
                map[d] = -1;          /* the trig that stood there */
        } else if (!from[d] && !moving[d]) {
            map[d] = -1;              /* (locks left on an empty step: the note brings its own) */
        }
        *st = src[s];
        st->micro = mic[s];
        n = pattern_notes(p, lane, d);
        if (n)
            for (k = 0; k < GROOVE_CHORD; k++)
                n[k] = nt[s][k];
        from[d] = (uint8_t)(s + 1u);
        map[s] = (int8_t)d;
        moved++;
    }
    /* the locks follow their steps: rewritten or dropped, then the pool sorted again (insertion: it is short) */
    for (i = 0, k = 0; i < p->nlock; i++) {
        uint32_t e = p->lock[i];
        if (LOCK_LANE(e) == lane) {
            int32_t m = map[LOCK_STEP(e)];
            if (m < 0)
                continue;
            e = LOCK_MAKE(lane, (uint32_t)m, LOCK_PID(e), lock_value(e));
        }
        p->lock[k++] = e;
    }
    for (i = k; i < p->nlock; i++)
        p->lock[i] = 0;
    p->nlock = (uint16_t)k;
    for (i = 1; i < k; i++) {
        uint32_t e = p->lock[i], j = i;
        for (; j > 0 && LOCK_KEY(p->lock[j - 1u]) > LOCK_KEY(e); j--)
            p->lock[j] = p->lock[j - 1u];
        p->lock[j] = e;
    }
    for (s = 0; s < len; s++)
        flag_locks(p, lane, s);
    return moved;
}

/* header: 'G' 'P' version 0, size (u16), nlock (u16), nsfx (u16), each track's len and swing (2 bytes, 12 tracks), the
 * lane mask (two u32: lanes 0..31, 32..33); then per lane in the mask: 8 bytes of step mask, then each step in it (8
 * bytes, + 4 notes on a melodic lane); then the locks, 4 bytes each (little-endian); then the step-FX entries, 7 bytes
 * each (step, id, len, 4 values; version 2: 5, step, id, len and two depths, which fxp_from_v2 turns into this
 * version's values; version 3: 7, the values of the old sweeps, HALF TIME, VOWEL and DOUBLE TIME, which fxp_from_v3
 * turns into this version's). Versions 2 to 4 (8 tracks): a 44-byte header (8 x ptrack_t's 4 bytes, one u32 lane
 * mask of 30 lanes), the kit lanes at 8.., the lock's lane 5 bits and value 14 */
#define HDR 42u
#define HDR4 44u
#define TRACKS4 8u
#define LANES4 (TRACKS4 + GROOVE_KIT_SLOTS * GROOVE_KIT_SOUNDS)
#define SFX_BYTES 7u
#define SFX_BYTES_V2 5u
#define SFX_IDS FXP_COUNT             /* the ids a lane may hold (version 2: page 1's 16) */
typedef char grv_pat_hdr[HDR == 10u + 2u * GROOVE_TRACKS + 8u && PATTERN_PACK_EMPTY == HDR && GROOVE_LANES <= 64u ? 1
                                                                                                             : -1];

static void put16(uint8_t *o, uint32_t v) { o[0] = (uint8_t)v, o[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *o, uint32_t v) { put16(o, v), put16(o + 2, v >> 16); }
static uint32_t get16(const uint8_t *i) { return (uint32_t)i[0] | (uint32_t)i[1] << 8; }
static uint32_t get32(const uint8_t *i) { return get16(i) | get16(i + 2) << 16; }

static int notes_are_default(const uint8_t *n)
{
    return n[0] == 60u && n[1] == GROOVE_NOTE_NONE && n[2] == GROOVE_NOTE_NONE && n[3] == GROOVE_NOTE_NONE;
}

static int lane_step_used(const pattern_t *p, uint32_t l, uint32_t s)
{
    return !step_is_default(pattern_step_c(p, l, s)) || (l < GROOVE_TRACKS && !notes_are_default(p->note[l][s]));
}

int pattern_packed_size(const pattern_t *p)
{
    uint32_t n = HDR + 4u * p->nlock + SFX_BYTES * pattern_sfx_count(p), l, s, any;
    for (l = 0; l < GROOVE_LANES; l++) {
        for (s = 0, any = 0; s < GROOVE_MAX_STEPS; s++)
            if (lane_step_used(p, l, s)) {
                n += l < GROOVE_TRACKS ? 12u : 8u;
                any = 1;
            }
        n += any ? 8u : 0u;
    }
    return (int)n;
}

int pattern_pack(const pattern_t *p, uint8_t *out, uint32_t max)
{
    uint32_t pos = HDR, l, s, k, lanes[2] = {0, 0}, i;
    if (max < HDR)
        return -1;
    out[0] = 'G', out[1] = 'P', out[2] = (uint8_t)PATTERN_VERSION, out[3] = 0;
    put16(out + 6, p->nlock);
    put16(out + 8, pattern_sfx_count(p));
    for (l = 0; l < GROOVE_TRACKS; l++) {
        out[10 + 2 * l] = p->trk[l].len;
        out[11 + 2 * l] = p->trk[l].swing;
    }
    for (l = 0; l < GROOVE_LANES; l++) {
        uint8_t mask[8] = {0};
        uint32_t any = 0;
        for (s = 0; s < GROOVE_MAX_STEPS; s++)
            if (lane_step_used(p, l, s)) {
                mask[s >> 3] = (uint8_t)(mask[s >> 3] | 1u << (s & 7u));
                any = 1;
            }
        if (!any)
            continue;
        lanes[l >> 5] |= 1u << (l & 31u);
        if (pos + 8u > max)
            return -1;
        for (k = 0; k < 8u; k++)
            out[pos++] = mask[k];
        for (s = 0; s < GROOVE_MAX_STEPS; s++) {
            const step_t *st;
            if (!(mask[s >> 3] >> (s & 7u) & 1u))
                continue;
            if (pos + (l < GROOVE_TRACKS ? 12u : 8u) > max)
                return -1;
            st = pattern_step_c(p, l, s);
            out[pos++] = st->flags, out[pos++] = st->vel, out[pos++] = st->len, out[pos++] = (uint8_t)st->micro;
            out[pos++] = st->prob, out[pos++] = st->cond, out[pos++] = (uint8_t)st->ramp, out[pos++] = st->arp;
            if (l < GROOVE_TRACKS)
                for (k = 0; k < GROOVE_CHORD; k++)
                    out[pos++] = p->note[l][s][k];
        }
    }
    put32(out + HDR - 8u, lanes[0]);
    put32(out + HDR - 4u, lanes[1]);
    if (pos + 4u * p->nlock > max)
        return -1;
    for (i = 0; i < p->nlock; i++, pos += 4u)
        put32(out + pos, p->lock[i]);
    if (pos + SFX_BYTES * pattern_sfx_count(p) > max)
        return -1;
    for (s = 0; s < GROOVE_MAX_STEPS; s++)
        if (p->sfx[s].id) {
            out[pos++] = (uint8_t)s, out[pos++] = p->sfx[s].id, out[pos++] = p->sfx[s].len;
            for (k = 0; k < 4u; k++)
                out[pos++] = p->sfx[s].v[k];
        }
    put16(out + 4, pos);
    return (int)pos;
}

uint32_t pattern_pack_empty(uint8_t *out)
{
    uint32_t i;
    for (i = 0; i < HDR; i++)
        out[i] = 0;
    out[0] = 'G', out[1] = 'P', out[2] = (uint8_t)PATTERN_VERSION;
    put16(out + 4, HDR);
    for (i = 0; i < GROOVE_TRACKS; i++)
        out[10 + 2 * i] = 16;
    return HDR;
}

/* a version 2 to 4 lock entry (lane 5 bits, step 6, id 7, value 14) as this version's: its lane moved like the lanes */
static uint32_t lock_from_v4(uint32_t e)
{
    uint32_t lane = e >> 27, v = (uint32_t)((int32_t)(e << 18) >> 18);
    int32_t x = (int32_t)v;
    x = x < PARAM_VMIN ? PARAM_VMIN : x > PARAM_VMAX ? PARAM_VMAX : x;
    return LOCK_MAKE(lane < TRACKS4 ? lane : lane + GROOVE_TRACKS - TRACKS4, e >> 21 & 63u, e >> 14 & 127u, x);
}

int pattern_unpack(pattern_t *p, const uint8_t *in, uint32_t len)
{
    uint32_t pos, l, s, k, lanes[2], nlock, nsfx, i, prev = 0, ver, eb, old, ntrk, hdr;
    pattern_clear(p);
    if (!len)
        return 0;                     /* (a bank entry never written: an empty pattern) */
    if (len < HDR || in[0] != 'G' || in[1] != 'P' || in[2] < 2u || in[2] > PATTERN_VERSION || get16(in + 4) != len)
        return -1;
    ver = in[2];
    old = ver < 5u;                   /* (8 tracks: the header, the lanes and the locks as they were) */
    hdr = old ? HDR4 : HDR;
    ntrk = old ? TRACKS4 : GROOVE_TRACKS;
    if (len < hdr)
        return -1;
    eb = ver == 2u ? SFX_BYTES_V2 : SFX_BYTES;
    nlock = get16(in + 6);
    nsfx = get16(in + 8);
    if (old) {                        /* (lanes 8..29 then: the kit slots' 22 move up to 12..33) */
        uint32_t m = get32(in + 40), kit = m >> TRACKS4;
        if (m >> LANES4)
            goto bad;
        m &= (1u << TRACKS4) - 1u;
        lanes[0] = m | kit << GROOVE_TRACKS;
        lanes[1] = kit >> (32u - GROOVE_TRACKS);
    } else {
        lanes[0] = get32(in + HDR - 8u);
        lanes[1] = get32(in + HDR - 4u);
        if (lanes[1] >> (GROOVE_LANES - 32u))
            goto bad;
    }
    if (nlock > GROOVE_LOCKS)
        goto bad;
    pos = hdr;
    for (l = 0; l < ntrk; l++) {
        uint32_t ln = old ? in[10 + 4 * l] : in[10 + 2 * l], sw = old ? in[11 + 4 * l] : in[11 + 2 * l];
        if (ln < 1u || ln > GROOVE_MAX_STEPS || (sw && (sw < 50u || sw > 75u)))
            goto bad;
        p->trk[l].len = (uint8_t)ln;
        p->trk[l].swing = (uint8_t)sw;
    }
    for (l = 0; l < GROOVE_LANES; l++) {
        const uint8_t *mask;
        if (!(lanes[l >> 5] >> (l & 31u) & 1u))
            continue;
        if (pos + 8u > len)
            goto bad;
        mask = in + pos;
        pos += 8u;
        for (s = 0; s < GROOVE_MAX_STEPS; s++) {
            step_t *st;
            if (!(mask[s >> 3] >> (s & 7u) & 1u))
                continue;
            if (pos + (l < GROOVE_TRACKS ? 12u : 8u) > len)
                goto bad;
            st = pattern_step(p, l, s);
            st->flags = in[pos], st->vel = in[pos + 1], st->len = in[pos + 2], st->micro = (int8_t)in[pos + 3];
            st->prob = in[pos + 4], st->cond = in[pos + 5], st->ramp = (int8_t)in[pos + 6], st->arp = in[pos + 7];
            pos += 8u;
            if (st->vel < 1u || st->vel > 127u || st->len < 1u || st->len > STEP_LEN_MAX || st->micro < -STEP_MICRO_MAX
                || st->micro > STEP_MICRO_MAX || st->prob > 100u || st->cond >= COND_COUNT || st->ramp < -100
                || st->ramp > 100 || ARP_MODE(st->arp) >= ARP_MODES || ARP_RATE(st->arp) >= ARP_RATES)
                goto bad;
            st->flags = (uint8_t)(st->flags & ~SF_LOCKS);
            if (l < GROOVE_TRACKS)
                for (k = 0; k < GROOVE_CHORD; k++, pos++) {
                    if (in[pos] > 127u && in[pos] != GROOVE_NOTE_NONE)
                        goto bad;
                    p->note[l][s][k] = in[pos];
                }
        }
    }
    if (nsfx > GROOVE_MAX_STEPS || pos + 4u * nlock + eb * nsfx != len)
        goto bad;
    for (i = 0; i < nlock; i++, pos += 4u) {
        uint32_t e = get32(in + pos);
        if (old) {                    /* (the order holds: the lanes move up together) */
            if (e >> 27 >= LANES4)
                goto bad;
            e = lock_from_v4(e);
        }
        if (LOCK_LANE(e) >= GROOVE_LANES || (i && LOCK_KEY(e) <= prev))
            goto bad;
        prev = LOCK_KEY(e);
        p->lock[i] = e;
    }
    for (i = 0; i < nsfx; i++, pos += eb) {
        sfx_t *e;
        if (in[pos] >= GROOVE_MAX_STEPS || !in[pos + 1] || in[pos + 1] > (ver == 2u ? 16u : SFX_IDS) || !in[pos + 2]
            || p->sfx[in[pos]].id)
            goto bad;
        e = &p->sfx[in[pos]];
        e->len = in[pos + 2];
        if (ver == 2u) {              /* (two depths then: the same sound in this version's values) */
            fxp_from_v2(in[pos + 1] - 1u, in[pos + 3], in[pos + 4], e->v);
        } else {
            for (k = 0; k < 4u; k++)
                e->v[k] = in[pos + 3 + k];
            if (ver == 3u)            /* (the knobs that changed at version 4: this version's values) */
                fxp_from_v3(in[pos + 1] - 1u, e->v);
            for (k = 0; k < 4u; k++) {
                const param_def_t *d = &FXP_PARAMS[in[pos + 1] - 1u][k];
                if ((int32_t)e->v[k] > d->max - d->min)
                    e->v[k] = (uint8_t)(d->def - d->min);
            }
        }
        e->id = in[pos + 1];
    }
    p->nlock = (uint16_t)nlock;
    for (i = 0; i < nlock; i++)
        pattern_step(p, LOCK_LANE(p->lock[i]), LOCK_STEP(p->lock[i]))->flags |= SF_LOCKS;
    return 0;
bad:
    pattern_clear(p);
    return -1;
}
