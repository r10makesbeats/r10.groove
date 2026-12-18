/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include <stddef.h>
#include "projfile.h"
#include "jstore.h"
#include "flash_map.h"
#include "../fx/fx.h"

/* A field added to project_t, track_t or ksound_t without a version bump fails here: bump PROJECT_VERSION and
 * PROJECT_BYTES (seq/project.h) and the offsets pinned in tests/unit/test_store.c */
typedef char grv_prj_bump_version[sizeof(project_t) == PROJECT_BYTES ? 1 : -1];
/* the save writes the struct up to the bank's used bytes: the bank must stay last */
typedef char grv_prj_bank_last[offsetof(project_t, bank) + GROOVE_BANK_BYTES == sizeof(project_t) ? 1 : -1];
/* the biggest project fits a slot's region, its two extents (store/flash_map.h), with 512 B to grow; every project
 * of version 13 or older fits the first, where it was saved, and a version 13's bytes are a shorter bank's */
typedef char grv_prj_fits[sizeof(project_t) + 512u <= FMAP_PRJ_ROOM ? 1 : -1];
typedef char grv_prj_v13_fits[PROJFILE_V13_BYTES + JSTORE_HEAD <= FMAP_PRJ_REGION ? 1 : -1];
typedef char grv_prj_v13[PROJFILE_V13_BYTES == sizeof(project_t) - PROJECT_NAME - GROOVE_BANK_BYTES + PROJFILE_V13_BANK
                         && sizeof(project_t) <= 0xFFFFu ? 1 : -1];   /* (project_t.size is 16 bits) */

#define V9_TRACKS 8u
#define V9_PATTERNS 16u
typedef char grv_prj_v9[sizeof(project_v9_t) == 27492u ? 1 : -1];   /* (version 9's PROJECT_BYTES) */
/* every field of this version sits at or past its version 9 place: upgrade_v9 moves them in place, the last first */
typedef char grv_prj_v9_up[offsetof(project_t, bank) >= offsetof(project_v9_t, bank)
                           && offsetof(project_t, seed) >= offsetof(project_v9_t, seed)
                           && offsetof(project_t, mute) >= offsetof(project_v9_t, mute) ? 1 : -1];

/* the fields after fx sit together just before bank_len, in the order they came: version 7 (and 6) lacks the
 * punch-ins' values, version 5 project_live_t too, version 4 project_perf_t too, version 3 project_lofi_t too, version
 * 2 project_rec_t too. An older blob is version 9's bytes up to the first field it lacks (its _AT), the rest that many
 * bytes (its _GAP) earlier */
#define V9_OFF(f) ((uint32_t)offsetof(project_v9_t, f))
#define V7_AT V9_OFF(pin)
#define V5_AT V9_OFF(live)
#define V4_AT V9_OFF(perf)
#define V3_AT V9_OFF(lofi)
#define V2_AT V9_OFF(rec)
#define V_GAP(at) (V9_OFF(bank_len) - (at))
typedef char grv_prj_v7_gap[offsetof(project_v9_t, bank_len) - offsetof(project_v9_t, pin)
                                    == PRJ_PINS * PRJ_PIN_VALS ? 1 : -1];
typedef char grv_prj_v5_gap[offsetof(project_v9_t, pin) - offsetof(project_v9_t, live)
                                    == sizeof(project_live_t) * V9_TRACKS ? 1 : -1];
typedef char grv_prj_v4_gap[offsetof(project_v9_t, live) - offsetof(project_v9_t, perf) == sizeof(project_perf_t) ? 1 : -1];
typedef char grv_prj_v3_gap[offsetof(project_v9_t, perf) - offsetof(project_v9_t, lofi) == sizeof(project_lofi_t) ? 1 : -1];
typedef char grv_prj_v2_gap[offsetof(project_v9_t, lofi) - offsetof(project_v9_t, rec) == sizeof(project_rec_t) ? 1 : -1];

uint32_t projfile_len(const project_t *p) { return PROJFILE_HEAD_BYTES + project_bank_used(p); }

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

/* where an older version's blob first lacks a field (version 9's layout: 9 and 8 none, at bank_len); 0 another
 * version (this one's is read as it is) */
static uint32_t at_of(uint32_t v)
{
    return v == 9u || v == 8u ? V9_OFF(bank_len) : v == 7u || v == 6u ? V7_AT : v == 5u ? V5_AT : v == 4u ? V4_AT
           : v == 3u ? V3_AT : v == 2u ? V2_AT : 0u;
}

/* version 10 is this one without the chain, which sits between bank_len and the bank: its head is this one's up to
 * the chain, its bank that many bytes lower */
#define V10_GAP ((uint32_t)sizeof(project_chain_t))
typedef char grv_prj_v10[offsetof(project_t, chain) + sizeof(project_chain_t) == offsetof(project_t, name) ? 1 : -1];

/* Layout 0 is current. Every older layout also lacks the name. Layout 1 is version 9 or older
 * (*gap bytes short of version 9), 2 is version 10 (*gap is the absent chain), 3 is versions 11 to 13
 * with the short bank, 4 is versions 14 to 24. Return -2 for another version or size. */
static int layout_of(const uint8_t *b, uint32_t *gap)
{
    uint32_t v = rd16(b + offsetof(project_t, version)), sz = rd16(b + offsetof(project_t, size)), at;
    *gap = 0;
    if (v >= 14u && v < PROJECT_VERSION)
        return sz == sizeof(project_t) - PROJECT_NAME ? 4 : -2;
    if (v == PROJECT_VERSION)
        return sz == (uint32_t)sizeof(project_t) ? 0 : -2;
    if (v == 13u || v == 12u || v == 11u)   /* (this layout with the old bank; 11, 12: SCOPE spare, their bank's
                                             * older patterns: project_bank_repack) */
        return sz == PROJFILE_V13_BYTES ? 3 : -2;
    if (v == 10u) {
        *gap = V10_GAP;
        return sz == PROJFILE_V13_BYTES - V10_GAP ? 2 : -2;
    }
    at = at_of(v);
    if (!at || sz != ((sizeof(project_v9_t) - V_GAP(at)) & 0xFFFFu))
        return -2;
    *gap = V_GAP(at);
    return 1;
}

int projfile_check(const uint8_t *b, uint32_t len)
{
    uint32_t i, used = 0, head, gap, np, most;
    const uint8_t *bl;
    int old;
    if (!b || len < 8u || (b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24) != PROJECT_MAGIC)
        return -1;
    old = layout_of(b, &gap);
    if (old < 0)
        return -2;
    head = old == 1 ? V9_OFF(bank) - gap : PROJFILE_HEAD_BYTES - (old ? PROJECT_NAME : 0u) - gap;
    most = old == 1 ? (uint32_t)sizeof(project_v9_t) : old == 4 ? PROJFILE_MAX - PROJECT_NAME
                                 : old ? PROJFILE_V13_BYTES : PROJFILE_MAX;
    if (len < head || len > most - gap)
        return -1;
    bl = b + (old == 1 ? V9_OFF(bank_len) - gap : (uint32_t)offsetof(project_t, bank_len));
    np = old == 1 ? V9_PATTERNS : GROOVE_PATTERNS;
    for (i = 0; i < np; i++)
        used += rd16(bl + 2u * i);
    return len == head + used ? 0 : -1;   /* (so the bank's bytes are within that version's bank) */
}

/* the bytes [from, from + n) moved to [to, to + n), to >= from (in place: from the end) */
static void move_up(uint8_t *d, uint32_t to, uint32_t from, uint32_t n)
{
    uint32_t i;
    if (to != from)
        for (i = n; i-- > 0;)
            d[to + i] = d[from + i];
}

#define V10_OFF(f) ((uint32_t)offsetof(project_t, f))
#define V9_MOVE(d, f, n) move_up((d), V10_OFF(f), V9_OFF(f), (n))

/* a version 9 image (or an older one already in version 9's layout) into this version's, in place: every field moved
 * up to its place, the last first; then what version 9 did not have: tracks 9-12 (ORGAN MALLETS TEXTURE MIDI, no
 * steps: project_new_tracks), patterns 17-64 (empty: 0 bytes), the mutes 16 bits wide, every KIT SIZE 11, DUCK's
 * SOURCE past the 8 tracks moved up to the kit sounds' new numbers. The patterns stay in the bank as they were
 * (PATTERN_VERSION 4: pattern_unpack moves their lanes, and a commit packs them anew) */
static void upgrade_v9(project_t *p)
{
    uint8_t *d = (uint8_t *)p;
    uint8_t mute = d[V9_OFF(mute)], solo = d[V9_OFF(solo)], bend = d[V9_OFF(bend)];
    uint32_t t, k;
    V9_MOVE(d, bank_len, 2u * V9_PATTERNS);
    V9_MOVE(d, pin, PRJ_PINS * PRJ_PIN_VALS);
    V9_MOVE(d, live, (uint32_t)sizeof(project_live_t) * V9_TRACKS);
    V9_MOVE(d, perf, (uint32_t)sizeof(project_perf_t));
    V9_MOVE(d, lofi, (uint32_t)sizeof(project_lofi_t));
    V9_MOVE(d, rec, (uint32_t)sizeof(project_rec_t));
    V9_MOVE(d, fx, (uint32_t)sizeof(project_fx_t));
    V9_MOVE(d, ks, (uint32_t)sizeof p->ks);
    V9_MOVE(d, trk, (uint32_t)sizeof(track_t) * V9_TRACKS);
    V9_MOVE(d, seed, 4u);
    p->bend = bend;
    p->mute = mute;
    p->solo = solo;
    p->scope = p->mutes = 0;
    for (k = V9_PATTERNS; k < GROOVE_PATTERNS; k++)
        p->bank_len[k] = 0;
    for (t = 0; t < V9_TRACKS; t++) {
        track_t *x = &p->trk[t];
        x->kit22 = 0;
        x->swtype = x->lock = 0;
        for (k = 0; k < 2u; k++) {    /* DUCK SOURCE: a kit sound's number past the 4 new tracks */
            int16_t *v = &x->p[k ? PID_INS2 : PID_INS1];
            if (v[0] == FX_DUCK && v[1 + DUCK_SOURCE] >= DUCK_SRC_KIT_V9)
                v[1 + DUCK_SOURCE] = (int16_t)(v[1 + DUCK_SOURCE] + (DUCK_SRC_KIT - DUCK_SRC_KIT_V9));
        }
    }
    for (k = 0; k < 2u; k++)
        if (p->fx.mins[k][0] == FX_DUCK && p->fx.mins[k][1 + DUCK_SOURCE] >= DUCK_SRC_KIT_V9)
            p->fx.mins[k][1 + DUCK_SOURCE] = (int16_t)(p->fx.mins[k][1 + DUCK_SOURCE] + (DUCK_SRC_KIT - DUCK_SRC_KIT_V9));
    project_new_tracks(p, V9_TRACKS);
    for (k = 0; k < V10_GAP; k++)     /* (version 11's chain, where the bank's first bytes were: empty and off) */
        d[V10_OFF(chain) + k] = 0;
}

static int read_project(project_t *p, const uint8_t *b, uint32_t len, int header_only, projfile_info_t *info)
{
    uint8_t *d = (uint8_t *)p;
    uint32_t i, gap, at, ver;
    int r = projfile_check(b, len), old;
    if (r)
        return r;
    ver = rd16(b + offsetof(project_t, version));
    old = layout_of(b, &gap);
    /* Copy the bank before expanding the header. In a two-extent load b can be d,
     * so the last byte must move first. The validation pass never touches bank bytes. */
    {
        uint32_t head = old == 1 ? V9_OFF(bank) - gap : PROJFILE_HEAD_BYTES - (old ? PROJECT_NAME : 0u) - gap;
        uint32_t used = len - head;
        if (!header_only) {
            for (i = used; i-- > 0;)
                p->bank[i] = b[head + i];
            for (i = used; i < GROOVE_BANK_BYTES; i++)
                p->bank[i] = 0;
        }
        at = old == 1 ? V9_OFF(bank_len) - gap : head;
        for (i = 0; i < at; i++)
            d[i] = b[i];
        for (i = head; i-- > at;)
            d[i + gap] = b[i];
        for (i = 0; i < gap; i++)
            d[at + i] = 0;
        if (old)
            for (i = 0; i < PROJECT_NAME; i++)
                p->name[i] = 0;
        if (old == 2)
            gap = 0;
    }
    old = old == 1;
    if (old)
        upgrade_v9(p);                /* (this version's layout from here on: the defaults below by field) */
    if (at == V2_AT) {                /* a version 2 project: the grid it had (1: to the step, 0: OFF) at 100 % */
        uint8_t q = p->quant ? QG_16 : QG_OFF;
        project_rec_defaults(p);
        p->quant = q;
    }
    if (old && at <= V3_AT) {         /* version 2 or 3: the lo-fi globals at 44 kHz, CLEAN (project_lofi_t's 0s);
                                       * every track's RATE and GRIT were spare ids (0: GLOBAL) */
        p->lofi.rate = LR_44;
        p->lofi.grit = LG_CLEAN;
    }
    if (old && at <= V4_AT)           /* version 2 to 4: no kit sound muted, MUTE TIMING NOW, KEY VEL ON at 127 */
        project_perf_defaults(p);
    if (old && at <= V5_AT)           /* version 2 to 5: every track's CHORD OFF and ARP OFF */
        project_live_defaults(p);
    if (gap)                          /* version 2 to 7: every punch-in's values at their defaults */
        project_pin_defaults(p);
    if (ver == 8u)                    /* version 8: the punch-ins whose knobs changed at their defaults (its
                                       * patterns' step-FX entries migrate as they unpack); KEYS was spare: PIANO */
        for (i = 0; i < FXP_COUNT; i++)
            if (FXP_V4_IDS >> i & 1u)
                fxp_defaults(i, p->pin[i]);
    if (ver < 13u)                    /* version 2 to 12: SCOPE TRACK (its byte was spare) */
        p->scope = 0;
    if (ver < 17u)                    /* version 2 to 16: MUTES PROJECT (its byte was spare) */
        p->mutes = MM_PROJECT;
    if (ver < 7u)                     /* version 2 to 6: BEND RANGE 2 (its byte was spare: 0); every track's PITCH
                                       * and FINE were spare ids (0: in tune) */
        p->bend = PROJECT_BEND_DEFAULT;
    if (ver < 18u)                    /* version 2 to 17: the FX family's sounds at the reworked models' defaults
                                       * (never released; every other sound's words are what they were: parameter
                                       * 9's byte and 10-12's words held 0) */
        project_fx_sounds_old(p);
    p->chain.mig = 0;                 /* (a file's byte is never a note: only what the version says) */
    if (ver < 20u)                    /* version 2 to 19: the struck and plucked engines' own releases, carried to
                                       * the amp REL by core_reload once the bank's sounds are read (core.c
                                       * old_migrate) */
        p->chain.mig = PRJ_MIG_REL;
    if (ver < 21u)                    /* version 2 to 20: a track may be on the retired engine 14 (WAVETABLE): to VA
                                       * by core_reload, with every pattern's locks (core.c old_migrate) */
        p->chain.mig |= PRJ_MIG_RETIRED;
    if (ver < 22u) {                  /* version 2 to 21: no SWING TYPE (STRAIGHT, GLB) and no LOCK (OFF, no seed):
                                       * the bytes were spare, every one 0 (here for a file that says otherwise) */
        p->lofi.swtype = SWT_STRAIGHT;
        for (i = 0; i < GROOVE_TRACKS; i++) {
            p->trk[i].swtype = p->trk[i].lock = 0;
            project_set_lock_seed(p, i, 0);
        }
    }
    if (ver < 23u)                    /* version 2 to 22: no FOLLOW (OFF, FIT ROOT): ids 102 and 103 were spare, 0
                                       * (here for a file that says otherwise) */
        for (i = 0; i < GROOVE_TRACKS; i++)
            p->trk[i].p[PID_FOLLOW] = p->trk[i].p[PID_FIT] = 0;
    if (ver != PROJECT_VERSION) {
        p->version = PROJECT_VERSION;
        p->size = (uint16_t)(sizeof *p & 0xFFFFu);
    }
    if (!project_valid(p))
        return -3;
    if (info) {
        uint32_t i;
        info->count = 0;
        for (i = 0; i < GROOVE_PATTERNS; i++)
            info->count += p->bank_len[i] != 0;
        info->bpm = p->bpm;
        info->pat = p->pattern;
        info->free = (uint16_t)(GROOVE_BANK_BYTES - project_bank_used(p));
        for (i = 0; i < PROJECT_NAME; i++)
            info->name[i] = p->name[i];
        info->name[i] = 0;
    }
    if (!header_only)
        project_clamp(p);
    return 0;
}

int projfile_read(project_t *p, const uint8_t *b, uint32_t len)
{
    return read_project(p, b, len, 0, 0);
}

int projfile_validate(const uint8_t *b, uint32_t len, projfile_info_t *info)
{
    /* As with the two sound-set heads, aligned storage for just the fields used. */
    static uint32_t head[(PROJFILE_HEAD_BYTES + 3u) / 4u];
    project_t *p = (project_t *)(void *)head;
    return read_project(p, b, len, 1, info);
}
