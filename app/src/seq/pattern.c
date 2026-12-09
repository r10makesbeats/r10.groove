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
    if (cond < COND_AB || cond >= COND_LAST)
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
    } else if (cond == COND_LAST || cond == COND_NLAST) {   /* (0.5.3) */
        const char *t = cond == COND_LAST ? "LAST" : "!LAST";
        for (i = 0; t[i]; i++)
            o[i] = t[i];
        o[i] = 0;
    } else {
        o[0] = '?', o[1] = 0;
    }
}

/* SWING TYPE's templates (docs/DESIGN.md § Sequencer): ticks of 1/24 16th at full amount, a period each. STRAIGHT's
 * row is what seq.c's own expression plays (0, then half a step at 75 %) */
const char *const SWT_NAMES[SWT_COUNT] = {"STRAIGHT", "16 SHUF", "8 SHUF", "TRIPLET", "LAZY", "DRUNK"};
static const int8_t SWT_16T[4] = {0, 10, 2, 14};           /* rolling: both off 16ths late, the beat's last the most */
static const int8_t SWT_8T[4] = {0, 12, 24, 12};           /* the 8ths swing, the 16ths between follow */
static const int8_t SWT_3T[4] = {0, 8, 16, 8};             /* at full: the beat's 0, 1/3, 2/3 (the last on 5/6) */
static const int8_t SWT_LAZYT[8] = {0, -2, -4, -2, 8, -2, -4, -2};   /* late snare on 2 and 4, early hats */
static const int8_t SWT_DRUNKT[32] = {0, -1, -2, 1, 6, -4, -5, -3, -2, 4, 5, 2, 5, -3, 5, -3,   /* (a fixed seeded */
                                      6, -2, -1, -5, -4, -4, -5, 6, -3, 5, 5, -3, -2, 5, 3, -2};  /* table: 2 bars) */

int32_t swt_ticks(uint32_t type, uint32_t k)
{
    switch (type) {
    case SWT_16: return SWT_16T[k & 3u];
    case SWT_8: return SWT_8T[k & 3u];
    case SWT_TRIPLET: return SWT_3T[k & 3u];
    case SWT_LAZY: return SWT_LAZYT[k & 7u];
    case SWT_DRUNK: return SWT_DRUNKT[k & 31u];
    default: return k & 1u ? 12 : 0;
    }
}

float swt_steps(uint32_t type, uint32_t k, uint32_t sw)
{
    int32_t a = (int32_t)(sw < 50u ? 50u : sw > 75u ? 75u : sw) - 50;
    return (float)(swt_ticks(type, k) * a) * (1.0f / (25.0f * (float)PTICKS));
}

float arp_rate_iv(uint32_t r)
{
    static const float IV[ARP_RATES] = {1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f, 2.0f / 3.0f};
    return IV[r < ARP_RATES ? r : 0u];
}

/* SPEED (pattern.h): by stored id */
const uint8_t SPD_TICKS[SPD_COUNT] = {24, 192, 96, 48, 32, 16, 12};
const float SPD_MULT[SPD_COUNT] = {1.0f, 8.0f, 4.0f, 2.0f, 4.0f / 3.0f, 2.0f / 3.0f, 0.5f};
const uint8_t SPD_ORDER[SPD_COUNT] = {SPD_1_8, SPD_1_4, SPD_1_2, SPD_3_4, SPD_1, SPD_3_2, SPD_2};
const char *const SPD_NAMES[SPD_COUNT] = {"1/8x", "1/4x", "1/2x", "3/4x", "1x", "3/2x", "2x"};

uint32_t spd_place(uint32_t speed)
{
    uint32_t i;
    for (i = 0; i < SPD_COUNT; i++)
        if (SPD_ORDER[i] == speed)
            return i;
    return 4u;                        /* (1x) */
}

uint32_t sig_convert_max(uint32_t len, uint32_t was, uint32_t bar, uint32_t max)
{
    uint32_t n;
    if (!len || !was || !bar || len % was)
        return len;
    n = len / was;
    if (n * bar > max)
        n = max / bar;
    return n ? n * bar : len;
}
uint32_t sig_convert(uint32_t len, uint32_t was, uint32_t bar) { return sig_convert_max(len, was, bar, GROOVE_MAX_STEPS); }

void pattern_set_sig(pattern_t *p, uint32_t beats, uint32_t unit)
{
    uint32_t was = pattern_bar(p), bar, t;
    p->beats = (uint8_t)(beats < 1u ? 1u : beats > SIG_BEATS_MAX ? SIG_BEATS_MAX : beats);
    p->unit = (uint8_t)(unit < SIG_UNITS ? unit : SIG_4);
    bar = pattern_bar(p);
    if (bar == was)
        return;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        p->trk[t].len = (uint8_t)sig_convert(p->trk[t].len, was, bar);
        p->trk[t].reset = (uint8_t)sig_convert_max(p->trk[t].reset, was, bar, PTRACK_RESET_MAX);
    }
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

static void notes_default(uint8_t *n)
{
    uint32_t k;
    n[0] = 60;
    for (k = 1; k < GROOVE_CHORD; k++)
        n[k] = GROOVE_NOTE_NONE;
}

void pattern_clear(pattern_t *p)
{
    uint32_t l, s;
    p->version = PATTERN_VERSION;
    p->nlock = 0;
    p->beats = 4;
    p->unit = SIG_4;
    p->mute = p->kmute[0] = p->kmute[1] = 0;
    for (l = 0; l < GROOVE_TRACKS; l++) {
        p->trk[l].len = 16;
        p->trk[l].swing = 0;
        p->trk[l].reset = p->trk[l].speed = 0;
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
    p->cnd.n = p->cnd.rsv = p->cnd.rsv2[0] = p->cnd.rsv2[1] = 0;
    for (s = 0; s < CND_MAX; s++)
        p->cnd.c[s][0] = p->cnd.c[s][1] = 0;
}

uint32_t cnd_total(const pcond_t *c)
{
    uint32_t i, n = c->n < CND_MAX ? c->n : CND_MAX, t = 0;
    for (i = 0; i < n; i++)
        t += cnd_len(c, i);
    return t;
}

int32_t cnd_at(const pcond_t *c, uint32_t ps)
{
    uint32_t i, n = c->n < CND_MAX ? c->n : CND_MAX, t = cnd_total(c), at;
    if (!t)
        return -1;
    at = ps % t;
    for (i = 0; i < n; i++) {
        uint32_t l = cnd_len(c, i);
        if (at < l)
            return (int32_t)i;
        at -= l;
    }
    return -1;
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
    uint32_t t, m = 1, n;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        n = p->trk[t].len;
        if (p->trk[t].speed)          /* (its time, in ticks, up to a whole 16th) */
            n = (n * ptrack_ticks(&p->trk[t]) + PTICKS - 1u) / PTICKS;
        if (n > m)
            m = n;
    }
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
    uint32_t s, k, moved = 0;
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
    pattern_lock_move(p, lane, map); /* the locks follow their steps */
    return moved;
}

void pattern_lock_move(pattern_t *p, uint32_t lane, const int8_t *map)
{
    uint32_t i, k;
    /* rewritten or dropped, then the pool sorted again (insertion: it is short) */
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
    for (i = 0; i < GROOVE_MAX_STEPS; i++)
        flag_locks(p, lane, i);
}


/* ---------------------------------------------------------------- packing --- */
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
#define XT_CND 0x10u                  /* (13) the conductor: a byte of chords (1..CND_MAX), two bytes each (pcond_t's) */
#define XT_ALL9 0x07u
#define XT_ALL10 0x0Fu
#define XT_ALL 0x1Fu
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
#define PS_MAX (8u + GROOVE_CHORD)    /* a step's most bytes: the dense form and 6 notes (a list of 6, or the mask
                                       * and 5) */
/* the notes: the default (60 alone, none after it), a list (the first 1..6 notes, none after them; bit 7 on the
 * last byte; 1..4 until version 12), the same as the lane's step before it in the pack (a held chord, a repeated
 * bass note; after a back-reference: as the step it names), raw: the first 4 bytes as they are, none after them
 * (version 11's and older's only form), or (12) a byte of 0x80 | a bit per place that holds a note (never a raw
 * note's byte: those are 0..127 or 0xFF), then those notes in order. So every version 6 to 11 pack reads as a 12
 * with the same meaning, and a pattern with no fifth or sixth note packs to version 11's very bytes */
enum { PN_DEF, PN_LIST, PN_SAME, PN_RAW };
#define PN_MASK 0x80u
#define PN_RAW4 4u                    /* the raw form's bytes: places 0..3 */
typedef char grv_pat_notes[GROOVE_CHORD == 6u ? 1 : -1];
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
    return n[0] == 60u && n[1] == GROOVE_NOTE_NONE && n[2] == GROOVE_NOTE_NONE && n[3] == GROOVE_NOTE_NONE
           && n[4] == GROOVE_NOTE_NONE && n[5] == GROOVE_NOTE_NONE;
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
               | ((uint32_t)nt[s][2] ^ GROOVE_NOTE_NONE) | ((uint32_t)nt[s][3] ^ GROOVE_NOTE_NONE)
               | ((uint32_t)nt[s][4] ^ GROOVE_NOTE_NONE) | ((uint32_t)nt[s][5] ^ GROOVE_NOTE_NONE);
        w |= ((x | (0u - x)) >> 31) << s;   /* (no branch: 1 when x is not 0) */
    }
    return w;
}

/* a melodic step's first 4 notes as one word, and its last 2 as another (what two steps' notes are compared by) */
#define NOTES_DEF (60u | 0xFFFFFF00u)
#define NOTES_DEF2 0xFFFFu
static uint32_t notes_word(const uint8_t *nt)
{
    return (uint32_t)nt[0] | (uint32_t)nt[1] << 8 | (uint32_t)nt[2] << 16 | (uint32_t)nt[3] << 24;
}
static uint32_t notes_word2(const uint8_t *nt) { return (uint32_t)nt[4] | (uint32_t)nt[5] << 8; }

/* a melodic step's notes written out: their code (PN_DEF, PN_LIST or PN_RAW) and *k the bytes they take; the same
 * as the step the pack compares them with: PN_SAME, no bytes (the caller's: it has both words) */
static uint32_t notes_code(const uint8_t *nt, uint32_t *k)
{
    /* by the places that are NONE (a bit each) when no other byte is over 127: the notes before the first NONE and
     * only NONEs after them are a list. Else raw: 4 bytes while places 4 and 5 are NONE, the mask and its notes
     * when one of them holds a note */
    uint32_t i, nn = 0, hi = 0, c;
    *k = 0;
    if (notes_word(nt) == NOTES_DEF && notes_word2(nt) == NOTES_DEF2)
        return PN_DEF;
    for (i = 0; i < GROOVE_CHORD; i++) {
        nn |= (uint32_t)(nt[i] == GROOVE_NOTE_NONE) << i;
        hi |= (uint32_t)(nt[i] >> 7) << i;
    }
    for (c = 0; c < GROOVE_CHORD && !(nn >> c & 1u); c++)
        ;
    if (c && hi == nn && nn == (0x3Fu >> c << c)) {
        *k = c;
        return PN_LIST;
    }
    if ((nn & 0x30u) == 0x30u) {
        *k = PN_RAW4;
        return PN_RAW;
    }
    for (i = 0, c = 1u; i < GROOVE_CHORD; i++)
        c += !(nn >> i & 1u);
    *k = c;                           /* (a place free: 6 at most) */
    return PN_RAW;
}

/* a step's notes' bytes (k of them, by their code) into b */
static void notes_enc(const uint8_t *nt, uint32_t nc, uint32_t k, uint8_t *b)
{
    uint32_t i, n = 1;
    if (nc == PN_RAW && (nt[4] != GROOVE_NOTE_NONE || nt[5] != GROOVE_NOTE_NONE)) {
        b[0] = PN_MASK;
        for (i = 0; i < GROOVE_CHORD; i++)
            if (nt[i] != GROOVE_NOTE_NONE) {
                b[0] |= (uint8_t)(1u << i);
                b[n++] = nt[i];
            }
        return;
    }
    for (i = 0; i < k; i++)
        b[i] = nt[i];
    if (nc == PN_LIST)
        b[k - 1u] |= 0x80u;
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
    uint8_t rec[PS_REF + 1u], b[PS_MAX + 1u];   /* (the last 32 steps stored: a ring) */
    uint32_t nrec = 0, s, bl = nt ? o->bl : STEP_LEN_DEFAULT;
    for (s = 0; s < nsteps; s++) {
        const step_t *x = st + s;
        uint32_t w = NOTES_DEF, w2 = NOTES_DEF2, k0 = 0, c0 = PN_DEF, nc, nk, lit, rb = 0xFFu, bk = 0, bc = PN_DEF, k;
        uint32_t n = 1u, i;
        if (!(um[s >> 5] >> (s & 31u) & 1u))
            continue;
        if (nt) {
            w = notes_word(nt[s]);
            w2 = notes_word2(nt[s]);
            c0 = notes_code(nt[s], &k0);
        }
        nc = c0, nk = k0;
        if (c0 != PN_DEF && nrec && w == notes_word(nt[rec[(nrec - 1u) & PS_REF]])
            && w2 == notes_word2(nt[rec[(nrec - 1u) & PS_REF]]))
            nc = PN_SAME, nk = 0;
        lit = fields_size(x, o, bl) + nk;
        if (lit > 1u || ct) {         /* (one byte written out: nothing is smaller) */
            uint32_t lo = step_lo(x), hi = step_hi(x);
            for (k = 1; k <= PS_REF && k <= nrec; k++) {
                uint32_t j = rec[(nrec - k) & PS_REF];
                if (step_lo(st + j) != lo || step_hi(st + j) != hi)
                    continue;
                n = c0 == PN_DEF || (w == notes_word(nt[j]) && w2 == notes_word2(nt[j])) ? 1u : 1u + k0;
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
            if (nk)
                notes_enc(nt[s], nc, nk, b + n);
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
        notes_default(nt);
        return n;
    }
    if (nc == PN_SAME) {
        if (!prev || notes_are_default(prev))
            return 0;
        for (k = 0; k < GROOVE_CHORD; k++)
            nt[k] = prev[k];
        return n;
    }
    for (k = 0; k < GROOVE_CHORD; k++)
        nt[k] = GROOVE_NOTE_NONE;
    if (nc == PN_LIST) {
        for (k = 0;; k++) {
            if (k == GROOVE_CHORD || n >= avail)
                return 0;
            nt[k] = in[n] & 127u;
            if (in[n++] & 0x80u)
                break;
        }
    } else if (n < avail && in[n] >= PN_MASK && in[n] < (PN_MASK | 1u << GROOVE_CHORD)) {
        uint32_t m = in[n++];         /* (12) a bit per place that holds a note, then those notes */
        if (!(m & 0x30u))
            return 0;                 /* (places 0..3 only: the 4 bytes say that) */
        for (k = 0; k < GROOVE_CHORD; k++)
            if (m >> k & 1u) {
                if (n >= avail || in[n] > 127u)
                    return 0;
                nt[k] = in[n++];
            }
    } else {
        if (n + PN_RAW4 > avail)
            return 0;
        for (k = 0; k < PN_RAW4; k++, n++) {
            if (in[n] > 127u && in[n] != GROOVE_NOTE_NONE)
                return 0;
            nt[k] = in[n];
        }
    }
    return n;
}

/* a step written out, from in (avail bytes), on a cleared step, against o (version 6 and 7: PACK7); nt NULL: a kit
 * lane's, prev the notes of the lane's step before (NULL: its first). The bytes it took, 0 refused */
static uint32_t step_dec(step_t *s, uint8_t *nt, const uint8_t *prev, const uint8_t *in, uint32_t avail,
                         const popt_t *o)
{
    uint32_t ps, n = 1, f, m, k;
    if (!avail)
        return 0;
    ps = in[0];
    if (ps & PS_DENSE) {
        uint32_t a, c;
        if ((ps & 0x1Fu) || avail < 8u)
            return 0;
        a = get32(in + 1);
        c = (uint32_t)in[5] | (uint32_t)in[6] << 8 | (uint32_t)in[7] << 16;
        if (c >> 23)
            return 0;
        f = c >> 16 & 127u;
        s->flags = (uint8_t)((f & 3u) | (f >> 2) << 3);
        s->vel = (uint8_t)(a & 127u);
        s->len = (uint8_t)((a >> 7 & 127u) + 1u);
        s->micro = (int8_t)((int32_t)(a >> 14 & 31u) - 12);
        s->prob = (uint8_t)(a >> 19 & 127u);
        s->cond = (uint8_t)(a >> 26);
        s->ramp = (int8_t)((int32_t)(c & 255u) - 100);
        s->arp = (uint8_t)(c >> 8);
        n = 8u;
    } else {
        f = ps & PS_FLAGS;
        m = 0;
        k = (f == 3u) + !!(ps & PS_VEL) + !!(ps & PS_LEN) + o->n + !!(ps & PS_MORE);
        if (n + k > avail)
            return 0;
        if (ps & PS_MORE) {           /* (its byte is the last of these: the count of what follows it; a field the
                                       * common mask already carries is not named twice) */
            m = in[n + k - 1u];
            if (m & ~PM_ALL || m & o->c || n + k + POP5[m] > avail)
                return 0;
        }
        s->flags = (uint8_t)(f == 3u ? in[n++] & ~SF_LOCKS : f == 2u ? SF_TRIG | SF_ACCENT : f);
        s->vel = ps & PS_VEL ? in[n++] : o->bv;
        s->len = ps & PS_LEN ? in[n++] : nt ? o->bl : (uint8_t)STEP_LEN_DEFAULT;
        n += more_get(s, o->c, in + n);
        if (ps & PS_MORE)
            n += 1u + more_get(s, m, in + n + 1u);
    }
    if (s->vel < 1u || s->vel > 127u || s->len < 1u || s->len > STEP_LEN_MAX || s->micro < -STEP_MICRO_MAX
        || s->micro > STEP_MICRO_MAX || s->prob > 100u || s->cond >= COND_COUNT || s->ramp < -100 || s->ramp > 100
        || ARP_MODE(s->arp) >= ARP_MODES || ARP_RATE(s->arp) >= ARP_RATES)
        return 0;
    return notes_dec(nt, prev, ps >> PS_NOTES_SH, in, n, avail);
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
    if (p->cnd.n)
        c->x |= XT_CND;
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
    PUT(PATTERN_VERSION);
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
        if (c->x & XT_CND) {          /* (13) the conductor: its count, then two bytes a chord */
            uint32_t n = p->cnd.n < CND_MAX ? p->cnd.n : CND_MAX;
            PUT(n);
            for (t = 0; t < n; t++) {
                PUT((p->cnd.c[t][0] & 15u) > 11u ? p->cnd.c[t][0] & 0xF0u : p->cnd.c[t][0]);   /* (a bad root, type:
                                       * C, TRIAD; never a byte the reader refuses) */
                PUT(p->cnd.c[t][1] && p->cnd.c[t][1] < CND_TYPES ? p->cnd.c[t][1] : 1u);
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

int pattern_packed_size(const pattern_t *p) { return pack8(p, 0, 0); }

int pattern_blank(const pattern_t *p)
{
    pscan_t c;
    scan(p, &c);
    return !c.h && !c.tm && !(c.x & (XT_SPD | XT_CND));   /* (a signature, mutes: not content; a conductor is) */
}

int pattern_blank_len(const pattern_t *p, uint32_t len)
{
    pscan_t c;
    scan(p, &c);
    return !c.h && c.tm == PT_BASE && c.base == len && !(c.x & (XT_SPD | XT_CND));
}

int pattern_pack(const pattern_t *p, uint8_t *out, uint32_t max) { return out ? pack8(p, out, max) : -1; }

uint32_t pattern_pack_empty(uint8_t *out)
{
    out[0] = 'G', out[1] = 'P', out[2] = (uint8_t)PATTERN_VERSION, out[3] = 0;
    return PV6_HDR;
}

/* a step-FX entry (eb bytes: step, id, len, values) of a pattern of version ver; 0 ok */
static int sfx_get(pattern_t *p, const uint8_t *in, uint32_t ver)
{
    sfx_t *e;
    uint32_t k;
    if (in[0] >= GROOVE_MAX_STEPS || !in[1] || in[1] > (ver == 2u ? 16u : SFX_IDS) || !in[2] || p->sfx[in[0]].id)
        return -1;
    e = &p->sfx[in[0]];
    e->len = in[2];
    if (ver == 2u) {                  /* (two depths then: the same sound in this version's values) */
        fxp_from_v2(in[1] - 1u, in[3], in[4], e->v);
    } else {
        for (k = 0; k < 4u; k++)
            e->v[k] = in[3 + k];
        if (ver == 3u)                /* (the knobs that changed at version 4: this version's values) */
            fxp_from_v3(in[1] - 1u, e->v);
        for (k = 0; k < 4u; k++) {
            const param_def_t *d = &FXP_PARAMS[in[1] - 1u][k];
            /* (an empty slot's byte, a DRIVE before 0.3.8, stays as recorded: fxp_values plays it as the slot's 0) */
            if (d->name[0] && (int32_t)e->v[k] > d->max - d->min)
                e->v[k] = (uint8_t)(d->def - d->min);
        }
    }
    e->id = in[1];
    return 0;
}

/* versions 6 to 10 (9: 10 without the mutes; 8: 9 without the time part; 7: 8 without PT_* and PS_REF; 6: 7 without PH_RST, every RESET OFF). Anything a version does not
 * have is refused, and the pattern with it: a flag, a bit of a word past what it holds, a byte out of its range */
static int unpack6(pattern_t *p, const uint8_t *in, uint32_t len)
{
    uint32_t h = in[3], pos = PV6_HDR, mel = 0, lng = 0, kit[GROOVE_KIT_SLOTS] = {0, 0}, nlock = 0, raw = 0, nsfx = 0;
    uint32_t l, t, s, k, nb, end, i, prev = 0, ver = in[2];
    const uint8_t *pnt;
    popt_t o = PACK7;
    if (h & ~(ver == 6u ? PH_ALL6 : PH_ALL) || ((h & PH_LONG) && !(h & PH_MEL)))
        return -1;
    if (h & PH_TRK) {
        uint32_t tm;
        if (pos + 2u > len)
            return -1;
        tm = get16(in + pos);
        pos += 2u;
        if (!tm) {                    /* (9) the time part; a track word after it only when XT_TRK says so */
            uint32_t x, b;
            if (ver < 9u || pos >= len)
                return -1;
            x = in[pos++];
            if (!x || x & ~(ver >= 13u ? XT_ALL : ver >= 10u ? XT_ALL10 : XT_ALL9))
                return -1;
            if (x & XT_SIG) {
                if (pos >= len)
                    return -1;
                b = in[pos++];
                if ((b >> 6) || (b >> 4) >= SIG_UNITS)
                    return -1;
                p->beats = (uint8_t)((b & 15u) + 1u);
                p->unit = (uint8_t)(b >> 4);
            }
            if (x & XT_SPD) {
                uint32_t sm;
                if (pos + 2u > len)
                    return -1;
                sm = get16(in + pos);
                pos += 2u;
                if (!sm || sm >> GROOVE_TRACKS)
                    return -1;
                for (t = 0; t < GROOVE_TRACKS; t++)
                    if (sm >> t & 1u) {
                        if (pos >= len || in[pos] < 1u || in[pos] >= SPD_COUNT)
                            return -1;
                        p->trk[t].speed = in[pos++];
                    }
            }
            if (x & XT_MUT) {         /* (10) the pattern's own mutes */
                uint32_t mw;
                if (pos + 2u > len)
                    return -1;
                mw = get16(in + pos);
                pos += 2u;
                if (!mw || mw >> (GROOVE_TRACKS + GROOVE_KIT_SLOTS))
                    return -1;
                p->mute = (uint16_t)(mw & ((1u << GROOVE_TRACKS) - 1u));
                for (t = 0; t < GROOVE_KIT_SLOTS; t++)
                    if (mw & MUT_KIT0 << t) {
                        uint32_t km;
                        if (pos + 2u > len)
                            return -1;
                        km = get16(in + pos);
                        pos += 2u;
                        if (!km || km >> GROOVE_KIT_SOUNDS)
                            return -1;
                        p->kmute[t] = (uint16_t)km;
                    }
            }
            if (x & XT_CND) {         /* (13) the conductor: a root over 11, the type OFF or past the list refused */
                uint32_t n;
                if (pos >= len || (n = in[pos++]) < 1u || n > CND_MAX || pos + 2u * n > len)
                    return -1;
                for (t = 0; t < n; t++, pos += 2u) {
                    if ((in[pos] & 15u) > 11u || !in[pos + 1u] || in[pos + 1u] >= CND_TYPES)
                        return -1;
                    p->cnd.c[t][0] = in[pos], p->cnd.c[t][1] = in[pos + 1u];
                }
                p->cnd.n = (uint8_t)n;
            }
            if (x & XT_TRK) {
                if (pos + 2u > len)
                    return -1;
                tm = get16(in + pos);
                pos += 2u;
                if (!tm)
                    return -1;
            }
        }
        if (ver < 8u && tm & ~PT_TRACKS)
            return -1;
        if (tm & PT_BASE) {           /* (8) the tracks not listed: this long */
            if (pos >= len || in[pos] < 1u || in[pos] > GROOVE_MAX_STEPS)
                return -1;
            for (t = 0; t < GROOVE_TRACKS; t++)
                p->trk[t].len = in[pos];
            pos++;
        }
        if (tm & PT_BVEL) {
            if (pos >= len || in[pos] < 1u || in[pos] > 127u)
                return -1;
            o.bv = in[pos++];
        }
        if (tm & PT_BLEN) {
            if (pos >= len || in[pos] < 1u || in[pos] > STEP_LEN_MAX)
                return -1;
            o.bl = in[pos++];
        }
        if (tm & PT_COMMON) {
            if (pos >= len || !in[pos] || in[pos] > PM_ALL)
                return -1;
            o.c = in[pos++];
            o.n = POP5[o.c];
        }
        for (t = 0; t < GROOVE_TRACKS; t++) {
            uint32_t x, ln;
            if (!(tm >> t & 1u))
                continue;
            if (pos >= len)
                return -1;
            x = in[pos++];
            ln = x & 127u;
            if (ln < 1u || ln > GROOVE_MAX_STEPS)
                return -1;
            p->trk[t].len = (uint8_t)ln;
            if (x & 0x80u) {
                if (pos >= len || in[pos] < 50u || in[pos] > 75u)
                    return -1;
                p->trk[t].swing = in[pos++];
            }
        }
    }
    if (h & PH_RST) {
        uint32_t rm;
        if (pos + 2u > len)
            return -1;
        rm = get16(in + pos);
        pos += 2u;
        if (!rm || rm >> GROOVE_TRACKS)
            return -1;
        for (t = 0; t < GROOVE_TRACKS; t++)
            if (rm >> t & 1u) {
                if (pos >= len || in[pos] < 1u || in[pos] > PTRACK_RESET_MAX)   /* (64 until 0.3.13) */
                    return -1;
                p->trk[t].reset = in[pos++];
            }
    }
    if (h & PH_MEL) {
        if (pos + 2u > len)
            return -1;
        mel = get16(in + pos);
        pos += 2u;
        if (!mel || mel >> GROOVE_TRACKS)
            return -1;
    }
    if (h & PH_LONG) {
        if (pos + 2u > len)
            return -1;
        lng = get16(in + pos);
        pos += 2u;
        if (!lng || lng & ~mel)
            return -1;
    }
    for (t = 0; t < GROOVE_KIT_SLOTS; t++)
        if (h & PH_KIT0 << t) {
            if (pos + 2u > len)
                return -1;
            kit[t] = get16(in + pos);
            pos += 2u;
            if (!(kit[t] & ((1u << GROOVE_KIT_SOUNDS) - 1u)) || kit[t] >> 14 || (kit[t] & 0x7FFu) >> GROOVE_KIT_SOUNDS)
                return -1;
        }
    if (h & PH_LOCK) {
        if (pos + 2u > len)
            return -1;
        nlock = get16(in + pos);
        pos += 2u;
        raw = nlock >> 15;
        nlock &= 0x7FFFu;
        if (!nlock || nlock > GROOVE_LOCKS)
            return -1;
    }
    if (h & PH_SFX) {
        if (pos >= len)
            return -1;
        nsfx = in[pos++];
        if (!nsfx || nsfx > GROOVE_MAX_STEPS)
            return -1;
    }
    if (pos + SFX_BYTES * nsfx > len)
        return -1;
    end = len - SFX_BYTES * nsfx;     /* (the lanes and the locks end here) */
    for (l = 0; l < GROOVE_LANES; l++) {
        const uint8_t *map;
        uint8_t rec[32];
        uint32_t any = 0;
        if (l < GROOVE_TRACKS) {
            if (!(mel >> l & 1u))
                continue;
            nb = lng >> l & 1u ? 8u : (p->trk[l].len + 7u) / 8u;
        } else {
            uint32_t sl = (l - GROOVE_TRACKS) / GROOVE_KIT_SOUNDS, so = (l - GROOVE_TRACKS) % GROOVE_KIT_SOUNDS;
            if (!(kit[sl] >> so & 1u))
                continue;
            nb = (kit[sl] >> 11 & 7u) + 1u;
        }
        if (pos + nb > end)
            return -1;
        map = in + pos;
        pos += nb;
        for (s = 0, pnt = 0; s < nb * 8u; s++) {
            step_t *st;
            uint8_t *nt;
            if (!(map[s >> 3] >> (s & 7u) & 1u))
                continue;
            if (pos >= end)
                return -1;
            st = pattern_step(p, l, s);
            nt = pattern_notes(p, l, s);
            k = in[pos];
            if ((k & PS_DENSE) && (k & PS_REF)) {   /* (8) the fields of the lane's step this many before it */
                uint32_t j = k & PS_REF;
                if (ver < 8u || j > any)
                    return -1;
                j = rec[(any - j) & 31u];
                *st = *pattern_step(p, l, j);
                k = notes_dec(nt, pattern_notes(p, l, j), k >> PS_NOTES_SH, in + pos, 1u, end - pos);
            } else {
                k = step_dec(st, nt, pnt, in + pos, end - pos, &o);
            }
            if (!k)
                return -1;
            pos += k;
            pnt = nt;
            rec[any++ & 31u] = (uint8_t)s;   /* (any: the lane's steps so far; rec: the last 32 of them) */
        }
        if (!any)
            return -1;
    }
    if (raw) {
        if (pos + 4u * nlock > end)
            return -1;
        for (i = 0; i < nlock; i++, pos += 4u) {
            uint32_t e = get32(in + pos);
            if (LOCK_LANE(e) >= GROOVE_LANES || (i && LOCK_KEY(e) <= prev))
                return -1;
            prev = LOCK_KEY(e);
            p->lock[i] = e;
        }
    } else {
        uint32_t plane = 0, pstep = 0, ppid = 0, pfirst = 0;
        for (i = 0; i < nlock; i++) {
            uint32_t t8, w, lane, step, pid, e;
            int32_t v;
            if (pos >= end)
                return -1;
            t8 = in[pos++];
            w = t8 & PL_WHERE;
            if (t8 >> 4 && w == PL_FAR)
                return -1;
            if (w == PL_LANE) {
                if (pos >= end)
                    return -1;
                lane = (t8 >> 4) | (in[pos] & 3u) << 4;
                step = in[pos++] >> 2;
            } else {
                if (!i)
                    return -1;
                lane = plane;
                step = w == PL_STEP ? pstep : w == PL_NEXT ? pstep + 1u + (t8 >> 4) : (pos < end ? in[pos++] : 64u);
            }
            if (t8 & PL_PID) {
                if (pos >= end || (w == PL_STEP && t8 >> 4) || in[pos] > 127u)
                    return -1;
                pid = in[pos++];
            } else if (w == PL_STEP) {
                if (!(t8 >> 4))
                    return -1;
                pid = ppid + (t8 >> 4);
            } else {
                pid = pfirst;
            }
            if (w != PL_STEP)
                pfirst = pid;
            if (t8 & PL_WIDE) {
                if (pos + 2u > end)
                    return -1;
                v = (int16_t)get16(in + pos);
                pos += 2u;
            } else {
                if (pos >= end)
                    return -1;
                v = (int8_t)in[pos++];
            }
            if (lane >= GROOVE_LANES || step >= GROOVE_MAX_STEPS || pid > 127u || v < PARAM_VMIN || v > PARAM_VMAX)
                return -1;
            e = LOCK_MAKE(lane, step, pid, v);
            if (i && LOCK_KEY(e) <= prev)
                return -1;
            prev = LOCK_KEY(e);
            p->lock[i] = e;
            plane = lane, pstep = step, ppid = pid;
        }
    }
    if (pos != end)
        return -1;
    for (i = 0; i < nsfx; i++, pos += SFX_BYTES)
        if (sfx_get(p, in + pos, PATTERN_VERSION))
            return -1;
    p->nlock = (uint16_t)nlock;
    for (i = 0; i < nlock; i++)
        pattern_step(p, LOCK_LANE(p->lock[i]), LOCK_STEP(p->lock[i]))->flags |= SF_LOCKS;
    return 0;
}

/* a version 2 to 4 lock entry (lane 5 bits, step 6, id 7, value 14) as this version's: its lane moved like the lanes */
static uint32_t lock_from_v4(uint32_t e)
{
    uint32_t lane = e >> 27, v = (uint32_t)((int32_t)(e << 18) >> 18);
    int32_t x = (int32_t)v;
    x = x < PARAM_VMIN ? PARAM_VMIN : x > PARAM_VMAX ? PARAM_VMAX : x;
    return LOCK_MAKE(lane < TRACKS4 ? lane : lane + GROOVE_TRACKS - TRACKS4, e >> 21 & 63u, e >> 14 & 127u, x);
}

/* versions 2 to 5 (pattern_unpack: the magic checked, p cleared) */
static int unpack_old(pattern_t *p, const uint8_t *in, uint32_t len)
{
    uint32_t pos, l, s, k, lanes[2], nlock, nsfx, i, prev = 0, ver, eb, old, ntrk, hdr;
    if (len < HDR || get16(in + 4) != len)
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
            if (pos + (l < GROOVE_TRACKS ? 8u + PN_RAW4 : 8u) > len)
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
                for (k = 0; k < PN_RAW4; k++, pos++) {   /* (4 notes a step then; places 4 and 5 stay NONE) */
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
    for (i = 0; i < nsfx; i++, pos += eb)
        if (sfx_get(p, in + pos, ver))
            goto bad;
    p->nlock = (uint16_t)nlock;
    for (i = 0; i < nlock; i++)
        pattern_step(p, LOCK_LANE(p->lock[i]), LOCK_STEP(p->lock[i]))->flags |= SF_LOCKS;
    return 0;
bad:
    return -1;
}

int pattern_unpack(pattern_t *p, const uint8_t *in, uint32_t len)
{
    int r;
    pattern_clear(p);
    if (!len)
        return 0;                     /* (a bank entry never written: an empty pattern) */
    if (len < PV6_HDR || in[0] != 'G' || in[1] != 'P' || in[2] < 2u || in[2] > PATTERN_VERSION)
        return -1;
    r = in[2] >= 6u ? unpack6(p, in, len) : unpack_old(p, in, len);
    if (r)
        pattern_clear(p);
    return r;
}
