/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "project.h"
#include "../engines/engine.h"

const char *const SCALE_NAMES[SCALE_COUNT] = {"OFF", "MAJOR", "MINOR", "DORIAN", "PHRYG", "MIXO", "HMINOR",
                                              "MPENTA", "PENTA", "BLUES"};
const char *const ROOT_NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const uint16_t SCALE_MASK[SCALE_COUNT] = {
    0xFFF,                                                     /* chromatic */
    1 << 0 | 1 << 2 | 1 << 4 | 1 << 5 | 1 << 7 | 1 << 9 | 1 << 11, /* major */
    1 << 0 | 1 << 2 | 1 << 3 | 1 << 5 | 1 << 7 | 1 << 8 | 1 << 10, /* natural minor */
    1 << 0 | 1 << 2 | 1 << 3 | 1 << 5 | 1 << 7 | 1 << 9 | 1 << 10, /* dorian */
    1 << 0 | 1 << 1 | 1 << 3 | 1 << 5 | 1 << 7 | 1 << 8 | 1 << 10, /* phrygian */
    1 << 0 | 1 << 2 | 1 << 4 | 1 << 5 | 1 << 7 | 1 << 9 | 1 << 10, /* mixolydian */
    1 << 0 | 1 << 2 | 1 << 3 | 1 << 5 | 1 << 7 | 1 << 8 | 1 << 11, /* harmonic minor */
    1 << 0 | 1 << 3 | 1 << 5 | 1 << 7 | 1 << 10,                   /* minor pentatonic */
    1 << 0 | 1 << 2 | 1 << 4 | 1 << 7 | 1 << 9,                    /* major pentatonic */
    1 << 0 | 1 << 3 | 1 << 5 | 1 << 6 | 1 << 7 | 1 << 10,          /* blues */
};

static int in_scale(uint32_t scale, uint32_t root, int32_t note)
{
    return (SCALE_MASK[scale] >> (uint32_t)((note - (int32_t)root % 12 + 120) % 12)) & 1u;
}

int32_t scale_snap(uint32_t scale, uint32_t root, int32_t note)
{
    int32_t d;
    if (scale == SCALE_OFF || scale >= SCALE_COUNT)
        return note;
    for (d = 0; d < 12; d++) {        /* ties go down: a key between two scale notes plays the lower */
        if (note - d >= 0 && in_scale(scale, root, note - d))
            return note - d;
        if (note + d <= 127 && in_scale(scale, root, note + d))
            return note + d;
    }
    return note;
}

int32_t scale_move(uint32_t scale, uint32_t root, int32_t note, int32_t steps)
{
    if (scale == SCALE_OFF || scale >= SCALE_COUNT)
        note += steps;
    else {
        note = scale_snap(scale, root, note);
        while (steps > 0 && note < 127) {
            note++;
            if (in_scale(scale, root, note))
                steps--;
        }
        while (steps < 0 && note > 0) {
            note--;
            if (in_scale(scale, root, note))
                steps++;
        }
    }
    return note < 0 ? 0 : note > 127 ? 127 : note;
}

param_sel_t project_sel(const project_t *p, uint32_t track, uint32_t sound)
{
    param_sel_t s;
    const track_t *t = &p->trk[track & 7u];
    s.engine = t->engine;
    s.drum = 0;
    if (t->kit < GROOVE_KIT_SLOTS && sound < GROOVE_KIT_SOUNDS)
        s.drum = (uint8_t)p->ks[t->kit][sound].p[KP_MODEL - PID_DRUM];
    s.ins[0] = (uint8_t)t->p[PID_INS1];
    s.ins[1] = (uint8_t)t->p[PID_INS2];
    return s;
}

int32_t project_base(const project_t *p, uint32_t track, uint32_t sound, uint32_t pid)
{
    const track_t *t = &p->trk[track & 7u];
    if (pid < PID_TRACK_COUNT)
        return t->p[pid];
    if (pid < PID_COUNT && t->kit < GROOVE_KIT_SLOTS && sound < GROOVE_KIT_SOUNDS)
        return p->ks[t->kit][sound].p[pid - PID_DRUM];
    return 0;
}

void project_set_base(project_t *p, uint32_t track, uint32_t sound, uint32_t pid, int32_t v)
{
    track_t *t = &p->trk[track & 7u];
    if (pid < PID_TRACK_COUNT)
        t->p[pid] = (int16_t)v;
    else if (pid < PID_COUNT && t->kit < GROOVE_KIT_SLOTS && sound < GROOVE_KIT_SOUNDS)
        p->ks[t->kit][sound].p[pid - PID_DRUM] = (int16_t)v;
}

int project_is_kit(const project_t *p, uint32_t track) { return p->trk[track & 7u].kit < GROOVE_KIT_SLOTS; }

uint32_t project_lane0(const project_t *p, uint32_t track)
{
    const track_t *t = &p->trk[track & 7u];
    return t->kit < GROOVE_KIT_SLOTS ? GROOVE_TRACKS + t->kit * GROOVE_KIT_SOUNDS : track;
}

uint32_t project_lanes(const project_t *p, uint32_t track) { return project_is_kit(p, track) ? GROOVE_KIT_SOUNDS : 1u; }

uint32_t project_lane_track(const project_t *p, uint32_t lane)
{
    uint32_t t, slot;
    if (lane < GROOVE_TRACKS)
        return project_is_kit(p, lane) ? GROOVE_TRACKS : lane;
    slot = (lane - GROOVE_TRACKS) / GROOVE_KIT_SOUNDS;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (p->trk[t].kit == slot)
            return t;
    return GROOVE_TRACKS;
}

/* every id of a group from its registered defaults (0 where nothing is registered) */
static void reset_range(project_t *p, uint32_t track, uint32_t sound, uint32_t first, uint32_t n)
{
    param_sel_t sel = project_sel(p, track, sound);
    uint32_t id;
    for (id = first; id < first + n; id++) {
        const param_def_t *d = params_def(&sel, id);
        project_set_base(p, track, sound, id, d ? d->def : 0);
    }
}

void project_reset_engine(project_t *p, uint32_t track) { reset_range(p, track, 0, PID_ENGINE, 16); }

void project_reset_sound(project_t *p, uint32_t slot, uint32_t sound, uint32_t model)
{
    param_sel_t sel = {0, 0, {0, 0}};
    uint32_t id;
    if (slot >= GROOVE_KIT_SLOTS || sound >= GROOVE_KIT_SOUNDS)
        return;
    sel.drum = (uint8_t)(model < DRUM_COUNT ? model : 0u);
    for (id = PID_DRUM; id < PID_COUNT; id++) {
        const param_def_t *d = params_def(&sel, id);
        p->ks[slot][sound].p[id - PID_DRUM] = (int16_t)(d ? d->def : 0);
    }
    p->ks[slot][sound].p[KP_MODEL - PID_DRUM] = (int16_t)sel.drum;
}

int project_set_engine(project_t *p, uint32_t track, uint32_t engine)
{
    track_t *t = &p->trk[track & 7u];
    uint32_t slot, u, used = 0;
    if (engine >= ENG_COUNT)
        return -1;
    if (engine == ENG_KIT && t->kit >= GROOVE_KIT_SLOTS) {
        for (u = 0; u < GROOVE_TRACKS; u++)
            if (p->trk[u].kit < GROOVE_KIT_SLOTS)
                used |= 1u << p->trk[u].kit;
        for (slot = 0; slot < GROOVE_KIT_SLOTS && (used >> slot & 1u); slot++)
            ;
        if (slot >= GROOVE_KIT_SLOTS)
            return -1;
        t->kit = (uint8_t)slot;
    } else if (engine != ENG_KIT) {
        t->kit = KIT_NONE;
    }
    t->engine = (uint8_t)engine;
    if (engine == ENG_MIDI)
        t->route = ROUTE_MIDI;
    project_reset_engine(p, track);
    return 0;
}

void project_defaults(project_t *p)
{
    static const uint8_t ENG[GROOVE_TRACKS] = {ENG_KIT, ENG_BASS, ENG_KEYS, ENG_VA, ENG_FM2, ENG_STRINGS, ENG_BRASS,
                                               ENG_MIDI};
    static const uint8_t NOTE[GROOVE_TRACKS] = {36, 36, 60, 60, 60, 60, 60, 60};
    uint8_t empty[PATTERN_PACK_EMPTY];
    uint32_t i, t, s;
    pattern_pack_empty(empty);
    uint8_t *b = (uint8_t *)p;
    for (i = 0; i < (uint32_t)sizeof *p; i++)
        b[i] = 0;
    p->magic = PROJECT_MAGIC;
    p->version = PROJECT_VERSION;
    p->size = (uint16_t)(sizeof *p & 0xFFFFu);
    p->bpm = GROOVE_BPM_DEFAULT;
    p->swing = 50;
    p->scale = SCALE_OFF;
    p->clock = CLOCK_INT;
    p->clock_out = 1;
    p->quant = 1;
    p->seed = 0x2F6B1D35u;
    for (t = 0; t < GROOVE_TRACKS; t++)   /* no kit slot taken before any engine is set */
        p->trk[t].kit = KIT_NONE;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        track_t *k = &p->trk[t];
        k->route = ROUTE_INT;
        k->chan = (uint8_t)t;
        k->note = NOTE[t];
        reset_range(p, t, 0, PID_FILTER, PID_TRACK_COUNT - PID_FILTER);
        project_set_engine(p, t, ENG[t]);
    }
    for (s = 0; s < GROOVE_KIT_SLOTS; s++)
        for (i = 0; i < GROOVE_KIT_SOUNDS; i++)
            project_reset_sound(p, s, i, KIT_DEFAULT_MODELS[i]);
    /* every bank entry: an empty pattern */
    for (i = 0; i < GROOVE_PATTERNS; i++)
        project_bank_put(p, i, empty, sizeof empty);
}

int project_valid(const project_t *p)
{
    uint32_t t, used = 0;
    if (p->magic != PROJECT_MAGIC || p->version != PROJECT_VERSION || p->bpm < GROOVE_BPM_MIN
        || p->bpm > GROOVE_BPM_MAX || p->swing < 50u || p->swing > 75u || p->scale >= SCALE_COUNT || p->root > 11u
        || p->clock > CLOCK_EXT || p->pattern >= GROOVE_PATTERNS || project_bank_used(p) > GROOVE_BANK_BYTES)
        return 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        const track_t *k = &p->trk[t];
        if (k->engine >= ENG_COUNT || k->route >= ROUTE_COUNT || k->chan > 15u || k->note > 127u)
            return 0;
        if ((k->engine == ENG_KIT) != (k->kit < GROOVE_KIT_SLOTS))
            return 0;
        if (k->kit < GROOVE_KIT_SLOTS) {
            if (used >> k->kit & 1u)
                return 0;
            used |= 1u << k->kit;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------- bank --- */
static uint32_t bank_off(const project_t *p, uint32_t idx)
{
    uint32_t i, o = 0;
    for (i = 0; i < idx && i < GROOVE_PATTERNS; i++)
        o += p->bank_len[i];
    return o;
}

uint32_t project_bank_used(const project_t *p) { return bank_off(p, GROOVE_PATTERNS); }

const uint8_t *project_bank_get(const project_t *p, uint32_t idx, uint32_t *len)
{
    if (idx >= GROOVE_PATTERNS) {
        *len = 0;
        return 0;
    }
    *len = p->bank_len[idx];
    return p->bank + bank_off(p, idx);
}

int project_bank_resize(project_t *p, uint32_t idx, uint32_t len, uint8_t **at)
{
    uint32_t used = project_bank_used(p), off, old, tail, i;
    if (idx >= GROOVE_PATTERNS)
        return -1;
    off = bank_off(p, idx);
    old = p->bank_len[idx];
    if (used - old + len > GROOVE_BANK_BYTES)
        return -1;
    tail = used - off - old;          /* the entries after this one move by len - old */
    if (len > old)
        for (i = tail; i-- > 0;)
            p->bank[off + len + i] = p->bank[off + old + i];
    else if (len < old)
        for (i = 0; i < tail; i++)
            p->bank[off + len + i] = p->bank[off + old + i];
    p->bank_len[idx] = (uint16_t)len;
    *at = p->bank + off;
    return 0;
}

int project_bank_put(project_t *p, uint32_t idx, const uint8_t *data, uint32_t len)
{
    uint8_t *at;
    uint32_t i;
    if (project_bank_resize(p, idx, len, &at))
        return -1;
    for (i = 0; i < len; i++)
        at[i] = data[i];
    return 0;
}

void project_clamp(project_t *p)
{
    uint32_t t, s, id;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        param_sel_t sel = project_sel(p, t, 0);
        for (id = 0; id < PID_TRACK_COUNT; id++) {
            const param_def_t *d = params_def(&sel, id);
            p->trk[t].p[id] = (int16_t)(d ? params_clamp(d, p->trk[t].p[id]) : 0);
        }
    }
    for (s = 0; s < GROOVE_KIT_SLOTS; s++)
        for (t = 0; t < GROOVE_KIT_SOUNDS; t++) {
            ksound_t *k = &p->ks[s][t];
            param_sel_t sel = {0, 0, {0, 0}};
            int32_t m = k->p[KP_MODEL - PID_DRUM];
            sel.drum = (uint8_t)(m >= 0 && m < DRUM_COUNT ? m : 0);
            k->p[KP_MODEL - PID_DRUM] = sel.drum;
            for (id = PID_DRUM; id < PID_COUNT; id++) {
                const param_def_t *d = params_def(&sel, id);
                if (id != KP_MODEL)
                    k->p[id - PID_DRUM] = (int16_t)(d ? params_clamp(d, k->p[id - PID_DRUM]) : 0);
            }
        }
}
