/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "edit.h"
#include "remote.h"
#include "xfer.h"
#include "../store/projfile.h"
#include "../seq/sset.h"
#include "../fx/fx.h"
#include "../engines/engine.h"

typedef char ed_head_bytes[PROJFILE_HEAD_BYTES == ED_HEAD_BYTES ? 1 : -1];
typedef char ed_pat_bytes[sizeof(pattern_t) == ED_PAT_BYTES ? 1 : -1];
typedef char ed_aligned[!(ED_HEAD_BYTES & 3u) && !(ED_PAT_BYTES & 3u) && !(ED_CHUNK & 3u) ? 1 : -1];

#define OFF(t, f) ((uint32_t)offsetof(t, f))
#define U7(v) ((uint8_t)((uint32_t)(v) & 0x7Fu))

/* ------------------------------------------------------------------ hashes --- */
uint32_t ed_hash(const uint8_t *p, uint32_t n)
{
    const uint32_t *w = (const uint32_t *)(const void *)p;
    uint32_t h = 2166136261u, i;
    for (i = 0; i < n / 4u; i++)
        h = (h ^ w[i]) * 16777619u;
    for (i = n & ~3u; i < n; i++)
        h = (h ^ p[i]) * 16777619u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    return h ^ (h >> 12);
}

static uint16_t fold(uint32_t h) { return (uint16_t)(h ^ (h >> 16)); }
static uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
static uint32_t mix_s(uint32_t h, const char *s)
{
    while (s && *s)
        h = mix(h, (uint8_t)*s++);
    return mix(h, 0x100u);
}

static uint32_t mix_def(uint32_t h, const param_def_t *d)
{
    union { float f; uint32_t u; } lo, hi;
    int32_t k, nl;
    if (!d)
        return mix(h, 0x1FFu);
    h = mix_s(h, d->name);
    h = mix(h, (uint32_t)(uint8_t)d->min | (uint32_t)(uint8_t)d->max << 8 | (uint32_t)(uint8_t)d->def << 16
                   | (uint32_t)d->fmt << 24);
    lo.f = d->lo, hi.f = d->hi;
    h = mix(mix(mix(h, (uint32_t)d->curve | (uint32_t)d->cc << 8 | (uint32_t)d->flags << 16), lo.u), hi.u);
    /* the names a def shows (params_format): a list's, a rate's divisions, a number's first */
    nl = !d->labels ? 0 : d->fmt == PF_ENUM ? d->max - d->min + 1 : d->fmt == PF_RATE ? (d->min < 0 ? -d->min : 0) : 1;
    for (k = 0; k < nl; k++)
        h = mix_s(h, d->labels[k]);
    return h;
}

/* the parameter registry and the FX tables as this firmware has them: a browser's copy built from other sources
 * would show and clamp other values */
static uint32_t params_hash(void)
{
    uint32_t h = 2166136261u, key, id, k;
    for (key = 0; key < PARAM_KEYS; key++) {
        param_sel_t sel;
        sel.engine = sel.drum = sel.ins[0] = sel.ins[1] = (uint8_t)key;
        for (id = 0; id < PID_COUNT; id++)
            if (!key || params_group(id) == PG_ENGINE || params_group(id) == PG_INS1 || params_group(id) == PG_INS2
                || params_group(id) == PG_DRUM)
                h = mix_def(h, params_def(&sel, id));
        h = mix_def(h, params_def(&sel, KP_MODEL));
    }
    for (k = 0; k < DLY_N; k++)
        h = mix_def(h, &FXD_PARAMS[k]);
    for (k = 0; k < REV_N; k++)
        h = mix_def(h, &FXR_PARAMS[k]);
    for (k = 0; k < MST_N; k++)
        h = mix_def(h, &FXM_PARAMS[k]);
    for (k = 0; k < FXP_COUNT * FXP_NPAR; k++)
        h = mix_def(h, &FXP_PARAMS[k / FXP_NPAR][k % FXP_NPAR]);
    for (k = 0; k < FX_INSERT_COUNT; k++)
        h = mix(h, FXI_COUNT[k]);
    for (k = 0; k < FXP_COUNT; k++)
        h = mix(h, FXP_NP[k]);
    return mix(mix(mix(h, ENG_COUNT), DRUM_COUNT), CHD_COUNT | (uint32_t)SPD_COUNT << 8 | (uint32_t)COND_COUNT << 16);
}

static uint32_t layout_hash(void)
{
    static const uint16_t L[] = {
        OFF(project_t, bpm), OFF(project_t, swing), OFF(project_t, mute), OFF(project_t, seed), OFF(project_t, trk),
        OFF(project_t, ks), OFF(project_t, fx), OFF(project_t, rec), OFF(project_t, lofi), OFF(project_t, perf),
        OFF(project_t, live), OFF(project_t, pin), OFF(project_t, bank_len), OFF(project_t, chain),
        sizeof(track_t), OFF(track_t, p), sizeof(ksound_t), sizeof(project_fx_t), OFF(project_fx_t, mins),
        sizeof(project_live_t), sizeof(project_perf_t), sizeof(project_chain_t),
        OFF(pattern_t, nlock), OFF(pattern_t, beats), OFF(pattern_t, mute), OFF(pattern_t, trk), OFF(pattern_t, mel),
        OFF(pattern_t, note), OFF(pattern_t, kit), OFF(pattern_t, sfx), OFF(pattern_t, lock), sizeof(step_t),
        sizeof(sfx_t), sizeof(ptrack_t), GROOVE_TRACKS, GROOVE_PATTERNS, GROOVE_LANES, GROOVE_LOCKS, GROOVE_CHORD,
        GROOVE_KIT_SLOTS, GROOVE_KIT_SOUNDS, GROOVE_MAX_STEPS, PRJ_PINS, SM_N};
    uint32_t h = 2166136261u, i;
    for (i = 0; i < sizeof L / sizeof L[0]; i++)
        h = mix(h, L[i]);
    return h;
}

uint32_t ed_fingerprint(uint8_t out[ED_FP_BYTES], const char *fw, int dev)
{
    uint32_t v[7], i, k = 3;
    v[0] = sizeof(project_t), v[1] = sizeof(pattern_t), v[2] = ED_HEAD_BYTES, v[3] = SSET_HEAD;
    v[4] = SSET_DEFAULT_CHECK, v[5] = params_hash(), v[6] = layout_hash();
    out[0] = ED_PROTO, out[1] = U7(PROJECT_VERSION), out[2] = U7(PATTERN_VERSION);
    for (i = 0; i < 7u; i++, k += 5u)
        xf_put35(out + k, v[i]);
    out[k++] = (uint8_t)(dev != 0);
    for (i = 0; fw && fw[i] && i < ED_FP_TEXT; i++)
        out[k++] = U7(fw[i]);
    return k;
}

/* ----------------------------------------------------------------- regions --- */
uint8_t *ed_region(core_t *c, uint32_t r, uint32_t *len)
{
    if (r == ED_R_HEAD) {
        *len = ED_HEAD_BYTES;
        return (uint8_t *)c->prj;
    }
    if (r == ED_R_PAT) {
        *len = ED_PAT_BYTES;
        return (uint8_t *)core_pat(c);
    }
    *len = r == ED_R_BANK ? project_bank_used(c->prj) : 0u;
    return c->prj->bank;
}

/* a span of equal fields: [at, at + n * size) */
static int in(uint32_t off, uint32_t at, uint32_t n, uint32_t size) { return off >= at && off < at + n * size; }

uint32_t ed_unit(uint32_t r, uint32_t off, uint32_t *start)
{
    uint32_t size = 1, base;
    if (r == ED_R_HEAD) {             /* (every 2- and 4-byte field lies on an offset of its size: project_t's
                                       * alignment) */
        uint32_t t0 = OFF(project_t, trk);
        if (off >= ED_HEAD_BYTES)
            return 0;
        if (off < 4u || in(off, OFF(project_t, seed), 1, 4))
            size = 4;
        else if (off < 10u || in(off, OFF(project_t, mute), 2, 2) || in(off, OFF(project_t, ks), 1, sizeof(ksound_t) * GROOVE_KIT_MAX)
                 || in(off, OFF(project_t, fx), 1, OFF(project_fx_t, pin_target))
                 || in(off, OFF(project_t, perf), 2 * GROOVE_KIT_SLOTS, 2) || in(off, OFF(project_t, bank_len), GROOVE_PATTERNS, 2)
                 || (in(off, t0, GROOVE_TRACKS, sizeof(track_t)) && (off - t0) % sizeof(track_t) >= OFF(track_t, p)))
            size = 2;
        *start = off & ~(size - 1u);
        return size;
    }
    if (r != ED_R_PAT || off >= ED_PAT_BYTES)
        return 0;
    if (off < OFF(pattern_t, beats) || in(off, OFF(pattern_t, mute), 1 + GROOVE_KIT_SLOTS, 2))
        size = 2, base = off < 4u ? 0u : OFF(pattern_t, mute);
    else if (in(off, OFF(pattern_t, trk), GROOVE_TRACKS, sizeof(ptrack_t)))
        size = sizeof(ptrack_t), base = OFF(pattern_t, trk);
    else if (in(off, OFF(pattern_t, mel), GROOVE_TRACKS * GROOVE_MAX_STEPS, sizeof(step_t)))
        size = sizeof(step_t), base = OFF(pattern_t, mel);
    else if (in(off, OFF(pattern_t, kit), GROOVE_KIT_MAX * GROOVE_MAX_STEPS, sizeof(step_t)))
        size = sizeof(step_t), base = OFF(pattern_t, kit);
    else if (in(off, OFF(pattern_t, sfx), GROOVE_MAX_STEPS, sizeof(sfx_t)))
        size = sizeof(sfx_t), base = OFF(pattern_t, sfx);
    else if (in(off, OFF(pattern_t, cnd) + OFF(pcond_t, c), CND_MAX, 2))   /* (0.5.5) a conductor's chord */
        size = 2, base = OFF(pattern_t, cnd) + OFF(pcond_t, c);
    else if (off >= OFF(pattern_t, cnd))   /* (its count, the spare bytes: one each) */
        base = off;
    else if (off >= OFF(pattern_t, lock))
        size = 4, base = OFF(pattern_t, lock);
    else
        base = off;
    *start = base + (off - base) / size * size;
    return size;
}

/* ------------------------------------------------------------- the checks --- */
static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static int byte_in(uint8_t *b, int32_t lo, int32_t hi, int sign)
{
    int32_t v = sign ? (int8_t)b[0] : b[0], w = clampi(v, lo, hi);
    b[0] = (uint8_t)w;
    return w != v;
}

/* the head's bytes an edit may not change: the file's own, what plays and is saved beside the sounds (the pattern,
 * the mutes and solos, the dice), what a verb changes with the machine (a track's engine, OUT, kit slot and SIZE, an
 * insert's or the master slot's TYPE, a kit sound's MODEL, the kit sounds' mutes), the bank's lengths and the chain */
static int head_locked(uint32_t off)
{
    uint32_t t0 = OFF(project_t, trk), r, f0 = OFF(project_t, fx) + OFF(project_fx_t, mins);
    if (off < OFF(project_t, swing) || off == OFF(project_t, pattern) || in(off, OFF(project_t, mute), 1, 4)
        || in(off, OFF(project_t, mutes), 1, 5) || in(off, OFF(project_t, perf), 1, 4u * GROOVE_KIT_SLOTS)
        || off >= OFF(project_t, bank_len) || in(off, f0, 1, 2) || in(off, f0 + 2u * PRJ_MINS_N, 1, 2))
        return 1;
    if (in(off, OFF(project_t, ks), GROOVE_KIT_MAX, sizeof(ksound_t)))
        return (off - OFF(project_t, ks)) % sizeof(ksound_t) == 2u * KS_MODEL_AT;
    if (!in(off, t0, GROOVE_TRACKS, sizeof(track_t)))
        return 0;
    r = (off - t0) % sizeof(track_t);
    return r < OFF(track_t, p) ? r != OFF(track_t, chan) && r != OFF(track_t, note) && r != OFF(track_t, swtype)
                                     && r != OFF(track_t, lock)
                               : (r - OFF(track_t, p)) / 2u == PID_INS1 || (r - OFF(track_t, p)) / 2u == PID_INS2;
}

/* one field of the playing pattern (a track's LEN SWING RESET SPEED, a step, a note, a step-FX entry; its header and
 * the lock pool are LOCKS's and the verbs'), held into its range: 0, 1 held, -1 not a field an edit writes */
static const int16_t STEP_LO[7] = {1, 1, -STEP_MICRO_MAX, 0, 0, -100, 0}, STEP_HI[7] = {127, STEP_LEN_MAX, STEP_MICRO_MAX, 100, COND_COUNT - 1, 100, 127};
static int pat_fix(const uint8_t *now, uint32_t off, uint32_t len, uint8_t *b)
{
    uint32_t k, id = b[0];
    int c = 0;
    if (in(off, OFF(pattern_t, trk), GROOVE_TRACKS, sizeof(ptrack_t))) {   /* (SWING: 0 the project's, else 50..75) */
        c = byte_in(b, 1, GROOVE_MAX_STEPS, 0) | byte_in(b + 2, 0, PTRACK_RESET_MAX, 0) | byte_in(b + 3, 0, SPD_COUNT - 1, 0);
        return c | (b[1] ? byte_in(b + 1, 50, 75, 0) : 0);
    }
    if (len == sizeof(step_t)) {      /* (SF_LOCKS stays the pool's: pattern_lock_set keeps it) */
        uint32_t fl = (b[0] & (SF_TRIG | SF_ACCENT | SF_RAT | SF_SLIDE)) | (now[off] & SF_LOCKS);
        c = fl != b[0];
        b[0] = (uint8_t)fl;
        for (k = 0; k < 7u; k++)
            c |= byte_in(b + 1 + k, STEP_LO[k], STEP_HI[k], k == 2u || k == 5u);
        if (ARP_MODE(b[7]) >= ARP_MODES || ARP_RATE(b[7]) >= ARP_RATES)
            b[7] = 0, c = 1;
        return c;
    }
    if (in(off, OFF(pattern_t, cnd), 1, sizeof(pcond_t))) {   /* (0.5.5) the conductor: its count 0..16, each
                                       * chord a root 0..11 and a type of the list (never OFF), the spare bytes 0 */
        uint32_t r = off - OFF(pattern_t, cnd);
        if (len == 2u) {
            c = (b[0] & 15u) > 11u || !b[1] || b[1] >= CND_TYPES;
            b[0] = (uint8_t)((b[0] & 15u) > 11u ? (b[0] & 0xF0u) | 11u : b[0]);
            b[1] = (uint8_t)(!b[1] ? 1u : b[1] >= CND_TYPES ? CND_TYPES - 1u : b[1]);
            return c;
        }
        if (r == OFF(pcond_t, n))
            return byte_in(b, 0, CND_MAX, 0);
        return b[0] ? (b[0] = 0, 1) : 0;
    }
    if (len == 1u && in(off, OFF(pattern_t, note), GROOVE_TRACKS * GROOVE_MAX_STEPS * GROOVE_CHORD, 1)) {
        if (b[0] > 127u && b[0] != GROOVE_NOTE_NONE)
            return b[0] = GROOVE_NOTE_NONE, 1;
        return 0;
    }
    if (!in(off, OFF(pattern_t, sfx), GROOVE_MAX_STEPS, sizeof(sfx_t)) || id > FXP_COUNT)   /* (a step-FX entry: id 0
                                                                                            * none, else the punch-in + 1) */
        return -1;
    if (id && !b[1])
        b[1] = SFX_LEN_UNIT, c = 1;
    for (k = 0; id && k < FXP_NPAR; k++)
        if (fxp_has(id - 1u, k))
            c |= byte_in(b + 2 + k, 0, FXP_PARAMS[id - 1u][k].max - FXP_PARAMS[id - 1u][k].min, 0);
    return c;
}

/* a punch-in's values written into the head (the editor's K1-K4): live too, as the panel's knob (core_pin_value: a
 * punch-in sounding follows, it ramps) */
static void pin_live(core_t *c, uint32_t off, uint32_t n)
{
    uint32_t p0 = OFF(project_t, pin), o, end = off + n;
    for (o = off > p0 ? off : p0; o < end && o < p0 + PRJ_PINS * PRJ_PIN_VALS; o++) {
        uint32_t id = (o - p0) / PRJ_PIN_VALS, k = (o - p0) % PRJ_PIN_VALS;
        if (fxp_has(id, k))
            core_pin_value(c, id, k, FXP_PARAMS[id][k].min + (int32_t)c->prj->pin[id][k]);
    }
}

uint32_t ed_poke(core_t *c, uint32_t r, uint32_t off, uint8_t *b, uint32_t n)
{
    uint32_t len, o, s, u, i, clamped = 0, f, lk0 = 0, t;
    uint8_t *dst = ed_region(c, r, &len);
    if (r > ED_R_PAT || !n || off + n > len)
        return ED_A_BAD;
    if (r == ED_R_HEAD) {
        /* the head: what a load accepts (project_valid) and holds into range (project_clamp: every base value, the
         * FX, the punch-ins), on the bytes as they would be; the render held off meanwhile, the sounds' hand-over too */
        for (i = 0; i < n; i++)
            if (b[i] != dst[off + i] && head_locked(off + i))
                return ED_A_DENIED;
        for (t = 0; t < GROOVE_TRACKS; t++)
            lk0 |= (uint32_t)(c->prj->trk[t].lock != 0u) << t;
        c->set_hold = 1;
        f = core_lock(c);
        for (i = 0; i < n; i++) {     /* (b keeps the bytes as they were) */
            uint8_t x = dst[off + i];
            dst[off + i] = b[i], b[i] = x;
        }
        if (!project_valid(c->prj)) {
            for (i = 0; i < n; i++)
                dst[off + i] = b[i];
            clamped = ED_A_DENIED;
        } else {
            for (i = 0; i < n; i++)   /* (b: what was asked for) */
                b[i] = dst[off + i];
            project_clamp(c->prj);
            project_retired(c->prj);  /* (the retired engine id 14 is VA's place) */
            for (t = 0; t < GROOVE_TRACKS; t++)   /* LOCK turned on or off: the seed is this FM-1's (the loop it
                                                   * plays), never the copy's (core_set_lock) */
                if ((c->prj->trk[t].lock != 0u) != (lk0 >> t & 1u))
                    project_set_lock_seed(c->prj, t, c->prj->trk[t].lock ? core_lock_seed(c, t) : 0u);
            for (i = 0; i < n; i++)
                clamped |= b[i] != dst[off + i];
        }
        core_unlock(c, f);
        c->set_hold = 0;
        if (clamped != ED_A_DENIED)
            pin_live(c, off, n);
        return clamped == ED_A_DENIED ? ED_A_DENIED : clamped ? ED_A_CLAMPED : ED_A_OK;
    }
    for (o = off; o < off + n; o += u) {   /* every field whole, checked before anything is written */
        int k;
        u = ed_unit(r, o, &s);
        if (!u || s != o || o + u > off + n)
            return ED_A_BAD;
        for (i = 0; i < u && b[o - off + i] == dst[o + i]; i++)
            ;
        if (i == u)
            continue;                 /* (unchanged: any field may come along) */
        if ((k = pat_fix(dst, o, u, b + (o - off))) < 0)
            return ED_A_DENIED;
        clamped |= (uint32_t)k;
    }
    f = core_lock(c);
    for (i = 0; i < n; i++)
        dst[off + i] = b[i];
    core_unlock(c, f);
    return clamped ? ED_A_CLAMPED : ED_A_OK;
}

/* ------------------------------------------------------------------ locks --- */
static int32_t v14(const uint8_t *b) { return (int32_t)((uint32_t)(b[0] | b[1] << 7) << 18) >> 18; }

uint32_t ed_locks(core_t *c, const uint8_t *b, uint32_t n)
{
    pattern_t *p = core_pat(c);
    uint32_t i, j, adds = 0, gone = 0, clamped = 0, f;
    if (n > ED_LOCKS_MAX)
        return ED_A_BAD;
    for (i = 0; i < n; i++) {         /* each checked; the pool's room counted (a key twice in a frame: once) */
        const uint8_t *e = b + 5u * i;
        uint32_t lane = e[0] & 63u, step = e[1], pid = e[2], t = project_lane_track(c->prj, lane), dup = 0;
        param_sel_t sel;
        const param_def_t *d;
        if (lane >= GROOVE_LANES || step >= GROOVE_MAX_STEPS || pid >= PID_COUNT || t >= GROOVE_TRACKS)
            return ED_A_DENIED;
        for (j = 0; j < i; j++)
            dup |= (b[5u * j] & 63u) == lane && b[5u * j + 1u] == step && b[5u * j + 2u] == pid;
        if (e[0] & 64u) {
            gone += !dup && pattern_lock_find(p, lane, step, pid) >= 0;
            continue;
        }
        sel = project_sel(c->prj, t, project_lane_sound(c->prj, lane));
        d = params_def(&sel, pid);
        if (!d || (d->flags & PF_NOLOCK))
            return ED_A_DENIED;
        clamped |= params_clamp(d, v14(e + 3)) != v14(e + 3);
        adds += !dup && pattern_lock_find(p, lane, step, pid) < 0;
    }
    if (p->nlock + adds > GROOVE_LOCKS + gone)
        return ED_A_LOCKS_FULL;
    f = core_lock(c);
    for (i = 0; i < n; i++) {         /* the clears first, then the sets (their room counted above) */
        const uint8_t *e = b + 5u * i;
        if (e[0] & 64u)
            (void)pattern_lock_clear(p, e[0] & 63u, e[1], e[2]);
    }
    for (i = 0; i < n; i++) {
        const uint8_t *e = b + 5u * i;
        uint32_t lane = e[0] & 63u, t = project_lane_track(c->prj, lane);
        param_sel_t sel = project_sel(c->prj, t, project_lane_sound(c->prj, lane));
        if (!(e[0] & 64u))
            (void)pattern_lock_set(p, lane, e[1], e[2], params_clamp(params_def(&sel, e[2]), v14(e + 3)));
    }
    core_unlock(c, f);
    return clamped ? ED_A_CLAMPED : ED_A_OK;
}

/* ------------------------------------------------------------------ verbs --- */
int ed_verb_any_gen(uint32_t verb)
{
    return verb == ED_V_BPM || verb == ED_V_MUTE || verb == ED_V_MUTES || verb == ED_V_PICK || verb == ED_V_CHAIN
           || verb == ED_V_PLAY || verb == ED_V_SELECT || verb == ED_V_PUNCH;
}

static const uint8_t VERB_ARGS[ED_V_COUNT] = {0, 2, 3, 2, 3, 2, 2, 2, 2, 1, 1, 2, 0, 1, 2, 2};

uint32_t ed_verb(core_t *c, nav_t *nv, const uint8_t *b, uint32_t n)
{
    uint32_t v = n ? b[0] : 0u, a = n > 1u ? b[1] : 0u, x = n > 2u ? b[2] : 0u, y = n > 3u ? b[3] : 0u, i;
    project_t *P = c->prj;
    int r;
    if (!v || v >= ED_V_COUNT)
        return ED_A_UNKNOWN;
    if (n < 1u + VERB_ARGS[v] || (v == ED_V_CHAIN && (n < 3u || n != 3u + x)) || v == ED_V_PUNCH)
        return ED_A_BAD;              /* (PUNCH: the link's, ed_punch: it keeps what it holds) */
    if (v != ED_V_SIG && v != ED_V_BPM && v != ED_V_MUTE && v != ED_V_MUTES && v != ED_V_PICK && v != ED_V_CHAIN
        && v != ED_V_UNDO && v != ED_V_PLAY && a >= GROOVE_TRACKS + (v == ED_V_INSERT))
        return ED_A_BAD;              /* (a track 0..11; an insert's 12: the master's) */
    switch (v) {
    case ED_V_ENGINE:
        r = ENG_TAKES(x) ? nav_set_engine(nv, a, x) : -3;
        return !r ? ED_A_OK : r == -1 ? ED_A_KIT_FULL : r == -2 ? ED_A_MEMORY_FULL : ED_A_BAD;
    case ED_V_INSERT:
        if (x > 1u || y >= FX_INSERT_COUNT)
            return ED_A_BAD;
        return core_set_insert(c, a, x, y) ? ED_A_MEMORY_FULL : ED_A_OK;
    case ED_V_KITSIZE:
        if (!project_is_kit(P, a) || (x != GROOVE_KIT_SOUNDS && x != GROOVE_KIT_MAX))
            return ED_A_BAD;
        r = core_set_kit_size(c, a, x);
        nav_fit(nv);
        return r ? ED_A_KIT_FULL : ED_A_OK;
    case ED_V_MODEL:
        if (!project_is_kit(P, a) || x >= project_lanes(P, a) || y >= DRUM_COUNT)
            return ED_A_BAD;
        nav_set_model(nv, a, x, y);
        return ED_A_OK;
    case ED_V_ROUTE:
        if (P->trk[a].engine == ENG_MIDI || x >= ROUTE_COUNT)
            return ED_A_DENIED;
        core_set_route(c, a, x);
        nav_fit(nv);
        return ED_A_OK;
    case ED_V_SIG:
        if (a < 1u || a > SIG_BEATS_MAX || x >= SIG_UNITS)
            return ED_A_BAD;
        core_undo_mark(c);            /* (as GLO's BEATS / UNIT: the lengths come back with UNDO) */
        core_set_sig(c, a, x);
        nav_fit(nv);
        return ED_A_OK;
    case ED_V_BPM:
        core_set_bpm(c, (int32_t)(a | x << 7));
        return ED_A_OK;
    case ED_V_MUTE:
        if (a >= SM_N || x >= 16u)
            return ED_A_BAD;
        (void)core_mute_tap(c, a, x, 0);
        return ED_A_OK;
    case ED_V_MUTES:
        core_set_mutes(c, a ? MM_PATTERN : MM_PROJECT);
        return ED_A_OK;
    case ED_V_PICK:
        if (a >= GROOVE_PATTERNS)
            return ED_A_BAD;
        if (a == core_picked(c))
            return ED_A_OK;
        if (core_pick_pattern(c, a) < 0)
            return ED_A_MEMORY_FULL;
        nv->held = 0;
        nav_fit(nv);
        return ED_A_OK;
    case ED_V_CHAIN:
        if (x > PRJ_CHAIN)
            return ED_A_BAD;
        for (i = 0; i < x; i++)
            if (b[3u + i] >= GROOVE_PATTERNS)
                return ED_A_BAD;
        P->chain.on = (uint8_t)(a != 0);
        P->chain.n = (uint8_t)x;
        for (i = 0; i < x; i++)
            P->chain.pat[i] = b[3u + i];
        core_chain_changed(c);
        return ED_A_OK;
    case ED_V_UNDO:
        r = core_undo(c);
        nav_fit(nv);
        return r ? ED_A_NOTHING : ED_A_OK;
    case ED_V_PLAY:
        if (P->clock == CLOCK_EXT)
            return ED_A_DENIED;
        if ((uint32_t)(c->seq.tp.req_play ? c->seq.tp.req_play == 1u : c->seq.tp.playing) != (a != 0))
            core_play(c);
        return ED_A_OK;
    default:                          /* ED_V_SELECT */
        nav_select(nv, a, x);
        return ED_A_OK;
    }
}

/* ED_V_PUNCH: a punch-in engaged or let go as a key of the punch-in layer is (core_punch: the project's values; REC on
 * and playing writes it into the step-FX lane, one UNDO a take as the panel's), or the pads on show (the pre-roll:
 * SCRATCH and BACKSPIN play what came before the press). What the editor holds is let go with the lease */
uint32_t ed_punch(ed_t *e, uint32_t id, uint32_t on)
{
    core_t *c = e->c;
    nav_t *nv = e->n;
    uint32_t bit = 1u << (id & 31u);
    if (id == ED_PUNCH_ARM) {
        e->arm = (uint8_t)(on != 0);
        c->mix.pin.arm = on ? c->mix.pin.arm | 2u : c->mix.pin.arm & ~2u;   /* (bit 0: the panel's layer, nav_frame) */
        return ED_A_OK;
    }
    if (id >= FXP_COUNT || on > 1u)
        return ED_A_BAD;
    if (on == !!(e->punch & bit))
        return ED_A_OK;               /* (held already, or not held here: a release the panel's key owns is left) */
    if (on && nv->rec && c->seq.tp.playing) {   /* a take: one snapshot before its first press (nav.c mark) */
        if (!nv->take)
            core_undo_mark(c);
        nv->take = 1;
        nv->dirty = 1;
    }
    e->punch = on ? e->punch | bit : e->punch & ~bit;
    core_punch(c, id, (int)on, nv->rec);
    return ED_A_OK;
}

static void punch_off(ed_t *e)        /* the lease over: nothing the editor held keeps sounding */
{
    uint32_t id;
    for (id = 0; id < FXP_COUNT; id++)
        if (e->punch >> id & 1u)
            (void)ed_punch(e, id, 0);
    if (e->arm)
        (void)ed_punch(e, ED_PUNCH_ARM, 0);
}

/* ----------------------------------------------------------------- frames --- */
static uint32_t head(uint8_t *o, uint32_t sub)
{
    o[0] = 0xF0u, o[1] = RG_ID0, o[2] = RG_ID1, o[3] = RG_ID2, o[4] = RG_EDIT, o[5] = (uint8_t)sub;
    return 6u;
}

uint32_t ed_frame(uint8_t *out, uint32_t sub, const uint8_t *body, uint32_t n)
{
    uint32_t k = head(out, sub), i;
    for (i = 0; i < n; i++)
        out[k++] = U7(body[i]);
    out[k++] = 0xF7u;
    return k;
}

static void put21(uint8_t *o, uint32_t v) { o[0] = U7(v), o[1] = U7(v >> 7), o[2] = U7(v >> 14); }
static uint32_t get21(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 7 | (uint32_t)p[2] << 14; }

/* ---------------------------------------------------------------- the link --- */
void ed_init(ed_t *e, core_t *c, nav_t *n, const ed_io_t *io, const char *fw)
{
    uint8_t *p = (uint8_t *)e;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof *e; i++)
        p[i] = 0;
    e->c = c, e->n = n, e->io = *io, e->fw = fw;
    e->ack_seq = 0x80u;
    (void)ed_epoch(e);
}

void ed_loaded(ed_t *e) { e->loads++; }

int ed_on(const ed_t *e)
{
    return e->until && (int32_t)(e->until - e->io.ms()) > 0 && e->session == e->io.session();
}

uint32_t ed_epoch(ed_t *e)
{
    const core_t *c = e->c;
    uint8_t cur = (uint8_t)(c->seq.cur & 1u);
    if (cur != e->seen_cur || c->pat_cur != e->seen_pat || c->set_gen != e->seen_set || e->loads != e->seen_loads) {
        e->seen_cur = cur, e->seen_pat = c->pat_cur, e->seen_set = c->set_gen, e->seen_loads = e->loads;
        e->gen = (uint8_t)((e->gen + 1u) & 0x7Fu);
        e->sync_due = 1;
    }
    return e->gen;
}

static void u14(uint8_t *o, uint32_t v) { v = v > 16383u ? 16383u : v; o[0] = U7(v), o[1] = U7(v >> 7); }

void ed_tel(ed_t *e, uint8_t *o)
{
    const core_t *c = e->c;
    const nav_t *n = e->n;
    uint32_t i, play = c->seq.tp.playing;
    typedef char fits[RG_TEL_ED_BYTES == 26u + 4u * SM_N ? 1 : -1];
    o[0] = RG_TEL_ED_BYTES - 1u;
    o[1] = n->track, o[2] = U7(n->sound[n->track]), o[3] = n->page, o[4] = U7(nav_bank(n));
    o[5] = U7(c->pat_cur), o[6] = c->pat_queued < GROOVE_PATTERNS ? c->pat_queued : 127u, o[7] = U7(core_picked(c));
    o[8] = (uint8_t)ed_epoch(e);
    o[9] = (uint8_t)(ed_on(e) | (n->dirty || n->mode) << 1 | n->rec << 2 | n->stepmode << 3
                     | (core_count_beat(c) != 0u) << 4 | nav_home(n) << 5);
    o[10] = n->steppage;
    o[11] = c->chain_pos == CORE_CHAIN_PAUSED ? 126u : c->chain_pos < PRJ_CHAIN ? c->chain_pos : 127u;
    u14(o + 12, play ? c->seq.now_pstep : 16383u);
    for (i = 0; i < GROOVE_TRACKS; i++)
        o[14 + i] = (uint8_t)(play ? U7(seq_track_step(&c->seq, i)) : 127u);
    for (i = 0; i < SM_N; i++) {
        u14(o + 26 + 2 * i, core_mute_view(c, i));
        u14(o + 26 + 2 * SM_N + 2 * i, core_mute_waiting(c, i));
    }
    (void)sizeof(fits);
}

static void force(ed_t *e, uint32_t r, uint32_t off, uint32_t len)
{
    uint32_t a = r == ED_R_HEAD ? 0u : ED_HEAD_CHUNKS, max = r == ED_R_HEAD ? ED_HEAD_BYTES : ED_PAT_BYTES, i;
    if (off >= max)
        return;
    len = !len || off + len > max ? max - off : len;
    for (i = off / ED_CHUNK; i <= (off + len - 1u) / ED_CHUNK; i++)
        e->force[(a + i) >> 5] |= 1u << ((a + i) & 31u);
    e->sync_due = 1;
}

/* Sound-library POKE: fl bits 1..6 give the expected engine plus one.
 * A panel engine or OUT change need not change the pattern generation. */
static int sound_target(const project_t *prj, const uint8_t *p, uint32_t n)
{
    uint32_t off, t, engine = (p[6] >> 1) - 1u;
    if (n <= 13u || p[9] != ED_R_HEAD || !ENG_TAKES(engine) || engine == ENG_KIT || engine == ENG_MIDI)
        return 0;
    off = get21(p + 10);
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (off == OFF(project_t, trk) + t * sizeof(track_t) + OFF(track_t, p))
            return prj->trk[t].engine == engine && prj->trk[t].route == ROUTE_INT;
    return 0;
}

void ed_sysex(ed_t *e, const uint8_t *p, uint32_t n)
{
    core_t *c = e->c;
    uint32_t sub = n > 4u ? p[4] : 0xFFu, code;
    if (n < 5u || p[3] != RG_EDIT)
        return;
    core_poll(c);                     /* (a hand-over that happened is taken in: pat_cur is the one in the slot) */
    (void)ed_epoch(e);
    if (!ed_on(e)) {                  /* a new lease: no frame of it answered, and nothing goes out until the computer
                                       * pulls (a page that only reads the fingerprint gets nothing more) */
        punch_off(e);                 /* (a page that came back before the old lease was seen out) */
        e->session = e->io.session();
        e->cur = 0;
        e->ack_seq = 0x80u;
        e->bk_on = e->sync_due = e->sent_any = e->pulled = 0;
    }
    e->until = e->io.ms() + ED_LEASE_MS;
    if (!e->until)
        e->until = 1;
    if (sub == ED_HELLO) {            /* (a page that starts over counts its frames from the start again) */
        e->hello_due = 1;
        e->ack_seq = 0x80u;
        return;
    }
    if (sub == ED_CHECK) {
        e->check_due = 1;
        return;
    }
    if (sub == ED_PULL) {
        uint32_t r = n > 5u ? p[5] : 0xFFu, off = n >= 12u ? get21(p + 6) : 0u, len = n >= 12u ? get21(p + 9) : 0u;
        if (r < ED_R_BANK) {
            force(e, r, off, len);
            e->pulled = 1;
        } else if (r == ED_R_BANK) {
            uint32_t used = project_bank_used(c->prj);
            e->bk_off = (uint16_t)(off < used ? off : used);
            e->bk_end = (uint16_t)(!len || off + len > used ? used : off + len);
            e->bk_on = 1;
        }
        return;
    }
    if (sub != ED_POKE && sub != ED_LOCKS && sub != ED_VERB)
        return;                       /* (KEEP, and what this firmware does not know: the lease only) */
    if (n < 10u)
        return;
    if (p[5] == e->ack_seq) {         /* (the same frame again: its ACK lost; nothing done twice) */
        e->ack_due = 1;
        return;
    }
    e->ack_seq = p[5];
    if (e->io.busy && e->io.busy())
        code = ED_A_BUSY;
    else if ((p[7] != e->gen || p[8] != c->pat_cur) && !(sub == ED_VERB && n > 9u && ed_verb_any_gen(p[9])))
        code = ED_A_STALE;
    else if (sub == ED_POKE && (p[6] >> 1) && !sound_target(c->prj, p, n))
        code = ED_A_STALE;
    else {
        nav_cancel_audition(e->n);
        if (p[6] & 1u)                /* the first frame of a gesture: what UNDO goes back to */
            core_undo_mark(c);
        c->gen_pend = 0;              /* (a GEN preview on the panel: an edit from here keeps it, committed) */
        if (sub == ED_POKE) {
            uint8_t b[ED_POKE_MAX];   /* (the bytes unpacked, then held into range: this call's stack only) */
            uint32_t r = n > 9u ? p[9] : 0xFFu, off = n >= 13u ? get21(p + 10) : 0u, len = 0, h, i;
            int m = n > 13u ? xf_unpack7(p + 13, n - 13u, b, sizeof b) : -1;
            uint8_t *base = ed_region(c, r, &len);
            /* a chunk the computer had as it was (its hash as sent) is the computer's again after this, unless a
             * value was held into range: no echo of an edit back to the one who made it */
            uint32_t a = r == ED_R_HEAD ? 0u : ED_HEAD_CHUNKS, c0 = off / ED_CHUNK, c1 = m > 0 ? (off + (uint32_t)m - 1u) / ED_CHUNK : 0u;
            uint32_t sync = 0;
            if (m > 0 && r <= ED_R_PAT && off + (uint32_t)m <= len)
                for (i = c0; i <= c1 && i < 32u + c0; i++) {
                    uint32_t o = i * ED_CHUNK, l = len - o < ED_CHUNK ? len - o : ED_CHUNK;
                    h = fold(ed_hash(base + o, l));
                    sync |= (uint32_t)(h == e->hash[a + i] && !(e->force[(a + i) >> 5] >> ((a + i) & 31u) & 1u)) << (i - c0);
                }
            code = m > 0 ? ed_poke(c, r, off, b, (uint32_t)m) : ED_A_BAD;
            if (code == ED_A_OK)
                for (i = c0; i <= c1 && i < 32u + c0; i++)
                    if (sync >> (i - c0) & 1u) {
                        uint32_t o = i * ED_CHUNK, l = len - o < ED_CHUNK ? len - o : ED_CHUNK;
                        e->hash[a + i] = fold(ed_hash(base + o, l));
                    }
        } else if (sub == ED_LOCKS) {
            code = n == 10u + 5u * (uint32_t)p[9] ? ed_locks(c, p + 10, p[9]) : ED_A_BAD;
        } else if (p[9] == ED_V_PUNCH) {
            code = n >= 12u ? ed_punch(e, p[10], p[11]) : ED_A_BAD;
        } else {
            code = ed_verb(c, e->n, p + 9, n - 9u);
            (void)ed_epoch(e);        /* (a pick, a load of sounds: the generation moves now, the ACK carries it) */
        }
        if (code == ED_A_OK || code == ED_A_CLAMPED) {
            if (!(sub == ED_VERB && (p[9] == ED_V_SELECT || p[9] == ED_V_PLAY || p[9] == ED_V_PICK || p[9] == ED_V_MUTE
                                     || p[9] == ED_V_PUNCH)))
                e->n->dirty = 1;      /* (SAVE lit, as a knob's turn) */
            nav_fit(e->n);
        }
    }
    e->ack_code = (uint8_t)code;
    e->ack_due = 1;
}

/* a DATA frame of region r's bytes [off, off + len) */
static uint32_t data_frame(ed_t *e, uint8_t *f, uint32_t r, uint32_t off, const uint8_t *b, uint32_t len)
{
    uint32_t k = head(f, ED_DATA);
    f[k++] = e->gen, f[k++] = U7(e->c->pat_cur), f[k++] = (uint8_t)r;
    put21(f + k, off);
    k += 3u;
    k += xf_pack7(b, len, f + k);
    f[k++] = 0xF7u;
    return k;
}

static int send(ed_t *e, const uint8_t *f, uint32_t n)
{
    if (!e->io.room(n))
        return 0;
    e->io.send(f, n);
    return 1;
}

void ed_loop(ed_t *e)
{
    core_t *c = e->c;
    uint8_t f[ED_OUT_MAX];
    uint32_t k, now;
    if (!e->until)
        return;
    if (!ed_on(e)) {                  /* (the lease ran out, or another connection: nothing more until the next) */
        e->until = 0;
        e->bk_on = 0;
        punch_off(e);
        return;
    }
    if (e->arm)                       /* (a punch-in reset in between cleared the wish: kept while the pads show) */
        c->mix.pin.arm |= 2u;
    (void)ed_epoch(e);
    if (e->hello_due) {
        uint8_t fp[ED_FP_BYTES];
        uint32_t n = ed_fingerprint(fp, e->fw, 0);
        k = ed_frame(f, ED_HELLO, fp, n);
        if (!send(e, f, k))
            return;
        e->hello_due = 0;
    }
    if (e->ack_due) {
        uint8_t b[4];
        b[0] = e->ack_seq, b[1] = e->ack_code, b[2] = e->gen, b[3] = U7(c->pat_cur);
        k = ed_frame(f, ED_ACK, b, 4);
        if (!send(e, f, k))
            return;
        e->ack_due = 0;
    }
    if (e->check_due) {
        uint8_t b[20];
        uint32_t r, len;
        b[0] = e->gen, b[1] = U7(c->pat_cur);
        for (r = 0; r < ED_R_N; r++) {
            const uint8_t *p = ed_region(c, r, &len);
            xf_put35(b + 2 + 5u * r, ed_hash(p, len));
        }
        put21(b + 17, project_bank_used(c->prj));
        k = ed_frame(f, ED_CHECK, b, 20);
        if (!send(e, f, k))
            return;
        e->check_due = 0;
    }
    while (e->bk_on) {                /* a bank stream: a piece at a time, as the ring has room */
        uint32_t used = project_bank_used(c->prj), m = e->bk_end - e->bk_off;
        if (e->bk_off >= e->bk_end || e->bk_off >= used) {
            uint8_t b[10];
            b[0] = e->gen, b[1] = U7(c->pat_cur);
            put21(b + 2, used);
            xf_put35(b + 5, ed_hash(c->prj->bank, used));
            k = ed_frame(f, ED_BANKEND, b, 10);
            if (!send(e, f, k))
                return;
            e->bk_on = 0;
            break;
        }
        m = m > ED_PIECE ? ED_PIECE : m;
        m = e->bk_off + m > used ? used - e->bk_off : m;
        k = data_frame(e, f, ED_R_BANK, e->bk_off, c->prj->bank + e->bk_off, m);
        if (!send(e, f, k))
            return;
        e->bk_off = (uint16_t)(e->bk_off + m);
    }
    now = e->io.ms();
    if (!e->pulled || (!e->cur && now - e->sweep_at < ED_SWEEP_MS))
        return;                       /* (the next sweep: at most every ED_SWEEP_MS) */
    for (k = 0; k < ED_SCAN_CHUNKS; k++) {
        uint32_t i = e->cur, r, o, len, l, h;
        const uint8_t *base;
        if (i >= ED_NCHUNK) {         /* a sweep done: SYNC once one sends nothing after a change */
            if (e->sync_due && !e->sent_any) {
                uint8_t b[2];
                uint32_t n;
                b[0] = e->gen, b[1] = U7(c->pat_cur);
                n = ed_frame(f, ED_SYNC, b, 2);
                if (!send(e, f, n))
                    return;
                e->sync_due = 0;
            }
            e->cur = 0;
            e->sent_any = 0;
            e->sweep_at = now;
            return;
        }
        if (!i)
            e->sweep_at = now;
        r = i < ED_HEAD_CHUNKS ? ED_R_HEAD : ED_R_PAT;
        o = (i - (r == ED_R_HEAD ? 0u : ED_HEAD_CHUNKS)) * ED_CHUNK;
        base = ed_region(c, r, &len);
        l = len - o < ED_CHUNK ? len - o : ED_CHUNK;
        h = fold(ed_hash(base + o, l));
        if (h != e->hash[i] || (e->force[i >> 5] >> (i & 31u) & 1u)) {
            uint32_t n = data_frame(e, f, r, o, base + o, l);
            if (!send(e, f, n))
                return;               /* (no room: this chunk again next pass) */
            e->hash[i] = (uint16_t)h;
            e->force[i >> 5] &= ~(1u << (i & 31u));
            e->sent_any = 1;
            e->sync_due = 1;
        }
        e->cur = (uint16_t)(i + 1u);
    }
}
