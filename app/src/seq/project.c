/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "project.h"
#include "../engines/engine.h"
#include "../engines/va.h"
#include "../fx/fx.h"
#include "../voice/chain.h"

typedef char grv_prj_fx_counts[PRJ_DLY_N == DLY_N && PRJ_REV_N == REV_N && PRJ_MST_N == MST_N
                               && PRJ_MINS_N == 1u + FXI_NPARAMS ? 1 : -1];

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

/* track t's kit sound s (0..21 on a SIZE 22 kit), NULL: none */
static ksound_t *ks_of(const project_t *p, uint32_t t, uint32_t sound)
{
    const track_t *k = &p->trk[GROOVE_TRK(t)];
    if (k->kit >= GROOVE_KIT_SLOTS || sound >= (k->kit22 ? GROOVE_KIT_MAX : GROOVE_KIT_SOUNDS))
        return 0;
    return (ksound_t *)&p->ks[0][0] + (k->kit * GROOVE_KIT_SOUNDS + sound) % GROOVE_KIT_MAX;
}

param_sel_t project_sel(const project_t *p, uint32_t track, uint32_t sound)
{
    param_sel_t s;
    const track_t *t = &p->trk[GROOVE_TRK(track)];
    const ksound_t *k = ks_of(p, track, sound);
    s.engine = t->engine;
    s.drum = k ? (uint8_t)ks_model(k->p) : 0u;
    s.ins[0] = (uint8_t)t->p[PID_INS1];
    s.ins[1] = (uint8_t)t->p[PID_INS2];
    return s;
}

int32_t project_base(const project_t *p, uint32_t track, uint32_t sound, uint32_t pid)
{
    const ksound_t *k;
    if (pid == PID_NOTE)              /* (NOTE's base is the track's note: one copy of it) */
        return p->trk[GROOVE_TRK(track)].note;
    if (pid < PID_TRACK_COUNT)
        return p->trk[GROOVE_TRK(track)].p[pid];
    k = pid <= KP_MODEL ? ks_of(p, track, sound) : 0;
    return !k ? 0 : pid == KP_MODEL ? (int32_t)ks_model(k->p) : ks_get(k->p, pid);
}

int32_t project_lane_base(const project_t *p, uint32_t track, uint32_t lane, uint32_t pid)
{
    const ksound_t *k;
    if (pid == PID_NOTE)
        return p->trk[GROOVE_TRK(track)].note;
    if (pid < PID_TRACK_COUNT)
        return p->trk[GROOVE_TRK(track)].p[pid];
    k = pid <= KP_MODEL ? project_lane_ks(p, lane) : 0;
    return !k ? 0 : pid == KP_MODEL ? (int32_t)ks_model(k->p) : ks_get(k->p, pid);
}

void project_set_base(project_t *p, uint32_t track, uint32_t sound, uint32_t pid, int32_t v)
{
    ksound_t *k;
    if (pid == PID_NOTE)
        p->trk[GROOVE_TRK(track)].note = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
    else if (pid < PID_TRACK_COUNT)
        p->trk[GROOVE_TRK(track)].p[pid] = (int16_t)v;
    else if (pid == KP_MODEL && (k = ks_of(p, track, sound)) != 0)
        ks_set_model(k->p, (uint32_t)v);
    else if (pid < PID_COUNT && (k = ks_of(p, track, sound)) != 0)
        ks_set(k->p, pid, v);
}

int project_is_kit(const project_t *p, uint32_t track) { return p->trk[GROOVE_TRK(track)].kit < GROOVE_KIT_SLOTS; }

uint32_t project_lane0(const project_t *p, uint32_t track)
{
    const track_t *t = &p->trk[GROOVE_TRK(track)];
    return t->kit < GROOVE_KIT_SLOTS ? GROOVE_TRACKS + t->kit * GROOVE_KIT_SOUNDS : track;
}

uint32_t project_lanes(const project_t *p, uint32_t track)
{
    const track_t *t = &p->trk[GROOVE_TRK(track)];
    return t->kit >= GROOVE_KIT_SLOTS ? 1u : t->kit22 ? GROOVE_KIT_MAX : GROOVE_KIT_SOUNDS;
}

uint32_t project_track_lane(const project_t *p, uint32_t track, uint32_t sound)
{
    const track_t *t = &p->trk[GROOVE_TRK(track)];
    if (t->kit >= GROOVE_KIT_SLOTS)
        return GROOVE_TRK(track);
    sound %= t->kit22 ? GROOVE_KIT_MAX : GROOVE_KIT_SOUNDS;
    return GROOVE_TRACKS + (t->kit * GROOVE_KIT_SOUNDS + sound) % GROOVE_KIT_MAX;
}

uint32_t project_lane_track(const project_t *p, uint32_t lane)
{
    uint32_t t, slot;
    if (lane < GROOVE_TRACKS)
        return project_is_kit(p, lane) ? GROOVE_TRACKS : lane;
    slot = (lane - GROOVE_TRACKS) / GROOVE_KIT_SOUNDS;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (p->trk[t].kit == slot || (p->trk[t].kit < GROOVE_KIT_SLOTS && p->trk[t].kit22))
            return t;
    return GROOVE_TRACKS;
}

uint32_t project_lane_sound(const project_t *p, uint32_t lane)
{
    uint32_t t = lane >= GROOVE_TRACKS && lane < GROOVE_LANES ? project_lane_track(p, lane) : GROOVE_TRACKS;
    if (t >= GROOVE_TRACKS)
        return lane >= GROOVE_TRACKS && lane < GROOVE_LANES ? (lane - GROOVE_TRACKS) % GROOVE_KIT_SOUNDS : 0u;
    return (lane - GROOVE_TRACKS + GROOVE_KIT_MAX - p->trk[t].kit * GROOVE_KIT_SOUNDS) % GROOVE_KIT_MAX;
}

uint32_t project_kit_used(const project_t *p)
{
    uint32_t t, used = 0;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (p->trk[t].kit < GROOVE_KIT_SLOTS)
            used |= p->trk[t].kit22 ? (1u << GROOVE_KIT_SLOTS) - 1u : 1u << p->trk[t].kit;
    return used;
}

int project_set_kit_size(project_t *p, uint32_t track, uint32_t sounds)
{
    track_t *t = &p->trk[GROOVE_TRK(track)];
    if (t->kit >= GROOVE_KIT_SLOTS)
        return -1;
    if (sounds <= GROOVE_KIT_SOUNDS) {
        t->kit22 = 0;
        return 0;
    }
    if (!t->kit22) {
        if (project_kit_used(p) != 1u << t->kit)
            return -1;                /* (the other slot is another KIT's) */
        t->kit22 = 1;
    }
    return 0;
}

/* every id of a group from its registered defaults (0 where nothing is registered) */
static void reset_range(project_t *p, uint32_t track, uint32_t sound, uint32_t first, uint32_t n)
{
    param_sel_t sel = project_sel(p, track, sound);
    uint32_t id;
    for (id = first; id < first + n; id++) {
        const param_def_t *d = params_def(&sel, id);
        if (id == PID_NOTE)
            continue;                 /* (the track's note is no default: a new track's is DEF_NOTE's) */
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
        ks_set(p->ks[slot][sound].p, id, d ? d->def : 0);
    }
    ks_set_model(p->ks[slot][sound].p, sel.drum);
}

void project_set_insert(project_t *p, uint32_t track, uint32_t slot, uint32_t type)
{
    uint32_t i;
    int16_t *v;
    if (type >= FX_INSERT_COUNT)
        type = FX_NONE;
    v = track >= GROOVE_TRACKS ? p->fx.mins[slot & 1u] : &p->trk[track].p[slot ? PID_INS2 : PID_INS1];
    v[0] = (int16_t)type;
    for (i = 1; i < PRJ_MINS_N; i++)  /* the values the type does not have rest at 0 */
        v[i] = (int16_t)(i < FXI_COUNT[type] ? FXI_PARAMS[type][i].def : 0);
}

void project_fx_defaults(project_t *p)
{
    uint32_t i;
    for (i = 0; i < DLY_N; i++)
        p->fx.dly[i] = FXD_PARAMS[i].def;
    for (i = 0; i < REV_N; i++)
        p->fx.rev[i] = FXR_PARAMS[i].def;
    for (i = 0; i < MST_N; i++)
        p->fx.mst[i] = FXM_PARAMS[i].def;
    project_set_insert(p, GROOVE_TRACKS, 0, FX_NONE);
    project_set_insert(p, GROOVE_TRACKS, 1, FX_NONE);
    p->fx.pin_target = PRJ_PIN_MASTER;
    p->fx.rsv = 0;
}

static int16_t clamp_def(const param_def_t *d, int32_t v) { return (int16_t)params_clamp(d, v); }

static void clamp_fx(project_t *p)
{
    uint32_t i, s;
    for (i = 0; i < DLY_N; i++)
        p->fx.dly[i] = clamp_def(&FXD_PARAMS[i], p->fx.dly[i]);
    for (i = 0; i < REV_N; i++)
        p->fx.rev[i] = clamp_def(&FXR_PARAMS[i], p->fx.rev[i]);
    for (i = 0; i < MST_N; i++)
        p->fx.mst[i] = clamp_def(&FXM_PARAMS[i], p->fx.mst[i]);
    for (s = 0; s < 2u; s++) {
        int16_t *v = p->fx.mins[s];
        uint32_t t = v[0] >= 0 && v[0] < FX_INSERT_COUNT ? (uint32_t)v[0] : FX_NONE;
        v[0] = (int16_t)t;
        for (i = 1; i < PRJ_MINS_N; i++)
            v[i] = (int16_t)(i < FXI_COUNT[t] ? clamp_def(&FXI_PARAMS[t][i], v[i]) : 0);
    }
    if (p->fx.pin_target > GROOVE_TRACKS)
        p->fx.pin_target = PRJ_PIN_MASTER;
}

/* the chain's start for an engine at an id: the engine's own (engines/engine.h engine_start), else the registry's */
static int32_t chain_start(const project_t *p, uint32_t track, uint32_t engine, uint32_t pid)
{
    param_sel_t sel = project_sel(p, track, 0);
    const param_def_t *d = params_def(&sel, pid);
    uint32_t i, n;
    const engine_start_t *s = engine_start(engine, &n);
    for (i = 0; i < n; i++)
        if (s[i].pid == pid)
            return s[i].raw;
    return d ? d->def : 0;
}

/* the track went from engine was to engine: every chain id either of them names moves from the old one's start
 * to the new one's, unless the user has moved it (it is not at the old start: kept) */
static void chain_starts(project_t *p, uint32_t track, uint32_t was, uint32_t engine)
{
    uint32_t e, i, n;
    for (e = 0; e < 2u; e++) {
        const engine_start_t *s = engine_start(e ? engine : was, &n);
        for (i = 0; i < n; i++)
            if (project_base(p, track, 0, s[i].pid) == chain_start(p, track, was, s[i].pid))
                project_set_base(p, track, 0, s[i].pid, chain_start(p, track, engine, s[i].pid));
    }
}

/* the kit slot a track plays as a KIT: its own, else the first free one (GROOVE_KIT_SLOTS: none left) */
static uint32_t kit_slot_for(const project_t *p, const track_t *t)
{
    uint32_t slot = t->kit, used;
    if (slot < GROOVE_KIT_SLOTS)
        return slot;
    used = project_kit_used(p);
    for (slot = 0; slot < GROOVE_KIT_SLOTS && (used >> slot & 1u); slot++)
        ;
    return slot;
}

param_sel_t project_sel_engine(const project_t *p, uint32_t track, uint32_t engine)
{
    param_sel_t s = project_sel(p, track, 0);
    uint32_t slot = engine == ENG_KIT ? kit_slot_for(p, &p->trk[GROOVE_TRK(track)]) : GROOVE_KIT_SLOTS;
    s.engine = (uint8_t)engine;
    s.drum = slot < GROOVE_KIT_SLOTS ? (uint8_t)ks_model(p->ks[slot][0].p) : 0u;
    return s;
}

int project_set_engine(project_t *p, uint32_t track, uint32_t engine)
{
    track_t *t = &p->trk[GROOVE_TRK(track)];
    uint32_t slot, was = t->engine;
    if (!ENG_TAKES(engine))
        return -1;
    if (engine == ENG_KIT && t->kit >= GROOVE_KIT_SLOTS) {
        slot = kit_slot_for(p, t);
        if (slot >= GROOVE_KIT_SLOTS)
            return -1;
        t->kit = (uint8_t)slot;
        t->kit22 = 0;
    } else if (engine != ENG_KIT) {
        t->kit = KIT_NONE;
        t->kit22 = 0;
    }
    t->engine = (uint8_t)engine;
    if (engine == ENG_MIDI)
        t->route = ROUTE_MIDI;
    else if (was == ENG_MIDI)         /* from MIDI to a sound: it plays it (0.2.4: OUT stayed MIDI, the track silent);
                                       * an internal engine's OUT MIDI stays as set, a load changes nothing */
        t->route = ROUTE_INT;
    project_reset_engine(p, track);
    chain_starts(p, track, was, engine);
    return 0;
}

/* a new project's tracks (docs/DESIGN.md § Tracks): engines, the note a new step gets, the mix's levels (headroom
 * for all of them at once; the starter's sends are core_demo's) */
static const uint8_t DEF_ENG[GROOVE_TRACKS] = {ENG_KIT, ENG_BASS, ENG_KEYS, ENG_VA, ENG_FM2, ENG_STRINGS, ENG_BRASS,
                                               ENG_MIDI, ENG_ORGAN, ENG_MALLETS, ENG_TEXTURE, ENG_MIDI};
static const uint8_t DEF_NOTE[GROOVE_TRACKS] = {36, 36, 60, 60, 60, 60, 60, 60, 60, 60, 60, 60};
#define NEW_TRACK_VOL 62              /* tracks 9-12's VOL: the starter's quieter tracks' level */

static void track_new(project_t *p, uint32_t t)
{
    track_t *k = &p->trk[t];
    uint32_t i;
    k->engine = ENG_VA;               /* (not a KIT yet: project_set_engine takes a slot for one) */
    k->kit = KIT_NONE;
    k->kit22 = 0;
    k->swtype = k->lock = 0;          /* (GLB, LOCK OFF) */
    k->route = ROUTE_INT;
    k->chan = (uint8_t)t;
    k->note = DEF_NOTE[t];
    for (i = 0; i < PID_TRACK_COUNT; i++)
        k->p[i] = 0;
    reset_range(p, t, 0, PID_FILTER, PID_TRACK_COUNT - PID_FILTER);
    project_set_engine(p, t, DEF_ENG[t]);
}

void project_new_tracks(project_t *p, uint32_t from)
{
    uint32_t t;
    for (t = from; t < GROOVE_TRACKS; t++) {
        project_live_t *l = &p->live[t];
        track_new(p, t);
        if (t >= 8u && !project_is_kit(p, t))
            p->trk[t].p[PID_VOL] = NEW_TRACK_VOL;
        l->chord = CHD_OFF, l->voicing = CV_CLOSE, l->invert = 0, l->arp = LA_OFF;
        l->mode = ARP_UP, l->rate = AR_16, l->oct = 1, l->gate = LIVE_GATE_DEFAULT;
    }
}

uint32_t project_default_engine(uint32_t track) { return DEF_ENG[GROOVE_TRK(track)]; }

void project_reset_sounds(project_t *p)
{
    uint32_t t, s, i, n;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        track_t *k = &p->trk[t];
        const engine_start_t *st = engine_start(k->engine, &n);
        k->route = (uint8_t)(k->engine == ENG_MIDI ? ROUTE_MIDI : ROUTE_INT);
        k->chan = (uint8_t)t;
        k->note = DEF_NOTE[t];
        reset_range(p, t, 0, PID_ENGINE, PID_TRACK_COUNT);
        k->lock = 0;                  /* (0.5.3: LOCK off with its seed gone; SWING TYPE stays, as the swings do) */
        for (i = 0; i < n; i++)       /* (the engine's own chain starts, as project_set_engine gives a new track) */
            project_set_base(p, t, 0, st[i].pid, st[i].raw);
        if (t >= 8u && !project_is_kit(p, t))
            k->p[PID_VOL] = NEW_TRACK_VOL;
    }
    project_live_defaults(p);
    for (s = 0; s < GROOVE_KIT_SLOTS; s++)
        for (i = 0; i < GROOVE_KIT_SOUNDS; i++)
            project_reset_sound(p, s, i, KIT_DEFAULT_MODELS[i]);
    project_fx_defaults(p);
    project_pin_defaults(p);
    p->lofi.rate = LR_44;
    p->lofi.grit = LG_CLEAN;
}

void project_fx_sounds_old(project_t *p)
{
    uint32_t i, k;
    for (i = 0; i < GROOVE_KIT_MAX; i++) {
        int16_t *v = (&p->ks[0][0])[i].p;
        param_sel_t sel = {0, 0, {0, 0}};
        sel.drum = (uint8_t)ks_model(v);
        if (sel.drum < DRUM_FX0 || sel.drum >= DRUM_FX_END)
            continue;
        for (k = 0; k < PID_DRUM_N; k++) {
            const param_def_t *d = params_def(&sel, pid_drum(k));
            ks_set(v, pid_drum(k), d ? d->def : 0);
        }
    }
}

void project_set_defaults(project_t *p)
{
    uint32_t i, t, s;
    p->bpm = GROOVE_BPM_DEFAULT;
    p->swing = 50;
    p->scale = SCALE_OFF;
    p->root = 0;
    project_live_defaults(p);
    project_pin_defaults(p);
    for (t = 0; t < GROOVE_TRACKS; t++)   /* no kit slot taken before any engine is set */
        p->trk[t].kit = KIT_NONE;
    project_new_tracks(p, 0);
    for (s = 0; s < GROOVE_KIT_SLOTS; s++)
        for (i = 0; i < GROOVE_KIT_SOUNDS; i++)
            project_reset_sound(p, s, i, KIT_DEFAULT_MODELS[i]);
    project_fx_defaults(p);
    p->lofi.rate = LR_44;
    p->lofi.grit = LG_CLEAN;
    p->lofi.swtype = SWT_STRAIGHT;
    p->lofi.rsv = 0;
}

void project_defaults(project_t *p)
{
    uint32_t i;
    uint8_t *b = (uint8_t *)p;
    for (i = 0; i < (uint32_t)sizeof *p; i++)
        b[i] = 0;
    p->magic = PROJECT_MAGIC;
    p->version = PROJECT_VERSION;
    p->size = (uint16_t)(sizeof *p & 0xFFFFu);
    p->clock = CLOCK_INT;
    p->clock_out = 1;
    p->bend = PROJECT_BEND_DEFAULT;
    project_rec_defaults(p);
    project_perf_defaults(p);
    p->seed = 0x2F6B1D35u;
    project_set_defaults(p);
    /* every bank entry: an empty pattern (0 bytes: pattern_unpack's empty one, the default sounds) */
}

void project_rec_defaults(project_t *p)
{
    p->quant = QG_16;
    p->rec.qstr = 100;
    p->rec.count_in = CI_1BAR;
    p->rec.click = CK_REC;
    p->rec.click_lvl = 60;
}

void project_perf_defaults(project_t *p)
{
    uint32_t k;
    for (k = 0; k < GROOVE_KIT_SLOTS; k++)
        p->perf.kmute[k] = p->perf.ksolo[k] = 0;
    p->perf.mute_tm = MT_NOW;
    p->perf.key_vel = KV_ON;
    p->perf.key_lvl = KEY_LVL_DEFAULT;
    p->perf.keys = KK_PIANO;
}

typedef char grv_prj_pins[PRJ_PINS == FXP_COUNT && PRJ_PIN_VALS == FXP_NPAR ? 1 : -1];

void project_pin_defaults(project_t *p)
{
    uint32_t i;
    for (i = 0; i < PRJ_PINS; i++)
        fxp_defaults(i, p->pin[i]);
}

void project_live_defaults(project_t *p)
{
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        project_live_t *l = &p->live[t];
        l->chord = CHD_OFF;
        l->voicing = CV_CLOSE;
        l->invert = 0;
        l->arp = LA_OFF;
        l->mode = ARP_UP;
        l->rate = AR_16;
        l->oct = 1;
        l->gate = LIVE_GATE_DEFAULT;
    }
}

int project_set_valid(const project_t *p)
{
    uint32_t t, used = 0;
    if (p->bpm < GROOVE_BPM_MIN || p->bpm > GROOVE_BPM_MAX || p->swing < 50u || p->swing > 75u
        || p->scale >= SCALE_COUNT || p->root > 11u || p->lofi.rate >= LR_COUNT || p->lofi.grit >= LG_COUNT)
        return 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        const project_live_t *l = &p->live[t];
        const track_t *k = &p->trk[t];
        if (l->chord >= CHD_COUNT || live_voicing(l) >= CV_COUNT || (l->voicing >> 4) >= LIVE_NOTES_MAX
            || l->invert < -LIVE_INV_MAX || l->invert > LIVE_INV_MAX
            || l->arp >= LA_COUNT || l->mode < ARP_UP || l->mode >= ARP_MODES || l->rate >= AR_COUNT || l->oct < 1u
            || l->oct > LIVE_OCT_MAX || l->gate < LIVE_GATE_MIN || l->gate > 100u)
            return 0;
        if (k->engine >= ENG_COUNT || (k->engine == ENG_KIT) != (k->kit < GROOVE_KIT_SLOTS) || k->kit22 > 1u
            || (k->kit22 && k->kit >= GROOVE_KIT_SLOTS))
            return 0;
        if (k->kit < GROOVE_KIT_SLOTS) {
            uint32_t m = k->kit22 ? (1u << GROOVE_KIT_SLOTS) - 1u : 1u << k->kit;
            if (used & m)
                return 0;
            used |= m;
        }
    }
    return 1;
}

int project_valid(const project_t *p)
{
    uint32_t t;
    if (p->magic != PROJECT_MAGIC || p->version != PROJECT_VERSION || !project_set_valid(p)
        || p->clock > CLOCK_EXT || p->pattern >= GROOVE_PATTERNS || project_bank_used(p) > GROOVE_BANK_BYTES
        || p->quant >= QG_COUNT || p->rec.qstr > 100u || p->rec.count_in >= CI_COUNT || p->rec.click >= CK_COUNT
        || p->rec.click_lvl > 100u
        || p->perf.mute_tm >= MT_COUNT || p->perf.key_vel >= KV_COUNT || p->perf.key_lvl < 1u
        || p->perf.key_lvl > 127u || p->perf.keys >= KK_COUNT || p->bend < PROJECT_BEND_MIN || p->bend > PROJECT_BEND_MAX
        || (p->mute | p->solo) >> GROOVE_TRACKS || p->chain.n > PRJ_CHAIN || p->chain.on > 1u
        || p->scope >= SCOPE_COUNT || p->mutes >= MM_COUNT)
        return 0;
    for (t = 0; t < PROJECT_NAME; t++) {
        char c = p->name[t];
        if (c && c != ' ' && c != '-' && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9'))
            return 0;
    }
    for (t = 0; t < p->chain.n; t++)
        if (p->chain.pat[t] >= GROOVE_PATTERNS)
            return 0;
    for (t = 0; t < GROOVE_KIT_SLOTS; t++)
        if ((p->perf.kmute[t] | p->perf.ksolo[t]) >> GROOVE_KIT_SOUNDS)
            return 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        const track_t *k = &p->trk[t];
        if (k->route >= ROUTE_COUNT || k->chan > 15u || k->note > 127u)
            return 0;
    }
    return 1;
}

void project_pattern_name(uint32_t idx, char *o)
{
    uint32_t b = idx / GROOVE_PAT_BANK % 26u, k = idx % GROOVE_PAT_BANK + 1u, i = 0;
    o[i++] = (char)('A' + b);
    if (k >= 10u)
        o[i++] = (char)('0' + k / 10u);
    o[i++] = (char)('0' + k % 10u);
    o[i] = 0;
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

/* What the repack writes (0.4.0): the pattern's bytes under the last version that had no sounds behind them (10: an
 * 11's bytes but for the number), since an older project's patterns have none of their own yet. An entry of that
 * version or of this one stays as it is */
#define BANK_OLD 10u
#define BANK_STALE(b, len) ((len) >= 3u && (b)[0] == 'G' && (b)[1] == 'P' && (b)[2] < BANK_OLD)

/* an older entry's pattern (in scratch) as this version's bytes at `at`, sz of them (bank_size's): 0 done. An empty
 * pattern is no bytes and nothing to write (the packer is not asked for 0 bytes: it writes a header or refuses) */
static int bank_write(const pattern_t *scratch, uint8_t *at, int sz)
{
    if (!sz)
        return 0;
    if (pattern_pack(scratch, at, (uint32_t)sz) != sz)
        return -1;
    at[2] = BANK_OLD;                 /* (no sounds behind it: the core gives it the project's, core.c sets_migrate) */
    return 0;
}

/* the bytes a pattern takes in the bank: its packed size, none when it is empty */
static int bank_size(const pattern_t *scratch)
{
    int sz = pattern_packed_size(scratch);
    return sz == (int)PATTERN_PACK_EMPTY ? 0 : sz;
}

/* in order, each entry written at or below where it was (it never grows), so nothing unread is overwritten; then
 * the rare entry that would have grown where it lay (a version 2 pattern of step-FX entries: 5 bytes each then),
 * packed again with the entries after it moved, when the bank has the room. After it every entry is this
 * version's or no bytes, but one that does not unpack (kept: it reads as an empty pattern, as before) or that
 * grows in a bank with no room for it (kept: it still reads) */
uint32_t project_bank_repack(project_t *p, pattern_t *scratch)
{
    uint32_t i, k, from = 0, to = 0, n = 0, any = 0, grow = 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        if (from + p->bank_len[i] > GROOVE_BANK_BYTES)
            return 0;                 /* (not a valid bank: project_valid refuses it) */
        any |= BANK_STALE(p->bank + from, p->bank_len[i]);
        from += p->bank_len[i];
    }
    /* (0.4.2) an entry of a version that has its sounds behind it and is not this one (11): this one's bytes but
     * for the number (seq/pattern.h) */
    for (i = 0, to = 0; i < GROOVE_PATTERNS; to += p->bank_len[i++]) {
        uint8_t *b = p->bank + to;
        if (p->bank_len[i] >= 3u && b[0] == 'G' && b[1] == 'P' && b[2] > BANK_OLD && b[2] < PATTERN_VERSION) {
            b[2] = (uint8_t)PATTERN_VERSION;
            n++;
        }
    }
    to = 0;
    if (!any)
        return n;
    for (i = 0, from = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t len = p->bank_len[i];
        const uint8_t *src = p->bank + from;
        int sz = -1;
        if (BANK_STALE(src, len) && !pattern_unpack(scratch, src, len))
            sz = bank_size(scratch);
        if (sz >= 0 && (uint32_t)sz <= len && !bank_write(scratch, p->bank + to, sz)) {
            p->bank_len[i] = (uint16_t)sz;
            n++;
        } else {
            for (k = 0; k < len; k++)  /* (to <= from: a forward copy) */
                p->bank[to + k] = src[k];
            grow |= sz > (int)len;
        }
        from += len;
        to += p->bank_len[i];
    }
    for (k = to; k < from; k++)
        p->bank[k] = 0;
    for (i = 0; grow && i < GROOVE_PATTERNS; i++) {
        uint32_t len;
        const uint8_t *src = project_bank_get(p, i, &len);
        uint8_t *at;
        int sz;
        if (!BANK_STALE(src, len) || pattern_unpack(scratch, src, len))
            continue;
        sz = bank_size(scratch);
        if (sz >= 0 && !project_bank_resize(p, i, (uint32_t)sz, &at) && !bank_write(scratch, at, sz))
            n++;                      /* (the write cannot fail: the size is exact) */
    }
    pattern_clear(scratch);
    return n;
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

#define STR_OLD_STRUM (PID_ENGINE + 12u)   /* STRINGS' STRUM (0..80 ms) and DIR (0 low first, 1 high first, 2 ALT) */
#define STR_OLD_DIR (PID_ENGINE + 13u)
#define STR_OLD_TAPER (-35)           /* 7 % a string softer over four: TAPER's 21 % at the chord's last note */
void project_strum_old(project_t *p)
{
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        int16_t *v = p->trk[t].p;
        if (p->trk[t].engine != ENG_STRINGS || v[STR_OLD_STRUM] <= 0)
            continue;
        v[PID_STRUM + ST_TIME] = (int16_t)(((v[STR_OLD_STRUM] > 80 ? 80 : v[STR_OLD_STRUM]) + 1) / ST_TIME_MS);
        v[PID_STRUM + ST_MODE] = (int16_t)(v[STR_OLD_DIR] == 1 ? STM_DOWN : v[STR_OLD_DIR] == 2 ? STM_ALT : STM_UP);
        v[PID_STRUM + ST_TAPER] = STR_OLD_TAPER;
        v[STR_OLD_STRUM] = v[STR_OLD_DIR] = 0;
    }
}

int project_rel_track(project_t *p, uint32_t t)
{
    int16_t *v = p->trk[t].p;
    engine_damp_t d;
    int32_t r, x;
    uint32_t i, ch = 0;
    if (p->trk[t].engine == ENG_KIT || !engine_damp(p->trk[t].engine, v, &d))
        return 0;
    r = engine_rel_match(&d, params_phys(&CH_AENV[CH_REL], params_clamp(&CH_AENV[CH_REL], v[PID_AENV + CH_REL])),
                         d.old ? params_phys(d.old, params_clamp(d.old, v[PID_ENGINE + d.slot])) : d.t_def,
                         (float)params_clamp(&CH_AENV[CH_DCRV], v[PID_AENV + CH_DCRV]));
    ch |= (uint32_t)(v[PID_AENV + CH_REL] != r);
    v[PID_AENV + CH_REL] = (int16_t)r;
    if (d.old) {                      /* the freed place: the new knob at its default (the sound it always had) */
        param_sel_t sel = project_sel(p, t, 0);
        const param_def_t *nd = params_def(&sel, PID_ENGINE + d.slot);
        x = nd ? nd->def : 0;
        ch |= (uint32_t)(v[PID_ENGINE + d.slot] != x);
        v[PID_ENGINE + d.slot] = (int16_t)x;
        for (i = 0; i < 3u; i++) {    /* an LFO on the old knob: on the release it became */
            int16_t *dst = &v[PID_LFO1 + i * (PID_LFO2 - PID_LFO1) + CH_DEST];
            if (*dst == (int16_t)(PID_ENGINE + d.slot)) {
                *dst = (int16_t)(PID_AENV + CH_REL);
                ch = 1;
            }
        }
    }
    return (int)ch;
}

/* the retired engine's OCT (WAVETABLE's id 1, -2..+2) is VA's OCT; its other ids name nothing on VA */
#define RT_OCT 1u

int32_t project_retired_id(uint32_t id, int32_t *v)
{
    if (id >= 16u)
        return (int32_t)id;
    if (id != RT_OCT)
        return -1;
    *v = *v < -2 ? -2 : *v > 2 ? 2 : *v;
    return PID_ENGINE + VA_OCT;
}

uint32_t project_retired(project_t *p)
{
    uint32_t t, i, m = 0;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        track_t *k = &p->trk[t];
        int32_t oct = k->p[PID_ENGINE + RT_OCT];
        if (k->engine != ENG_RETIRED14)
            continue;
        k->engine = ENG_VA;           /* (its kit fields are a melodic track's already: project_set_valid) */
        project_reset_engine(p, t);   /* VA's defaults: two saws */
        project_retired_id(RT_OCT, &oct);
        k->p[PID_ENGINE + VA_OCT] = (int16_t)oct;
        for (i = 0; i < 3u; i++) {    /* an LFO on its OCT goes to VA's, on another of its knobs OFF */
            int16_t *dst = &k->p[PID_LFO1 + i * (PID_LFO2 - PID_LFO1) + CH_DEST];
            int32_t x = 0;
            if (*dst >= 0 && *dst < 16)
                *dst = (int16_t)project_retired_id((uint32_t)*dst, &x);
        }
        m |= 1u << t;
    }
    return m;
}

void project_clamp(project_t *p)
{
    uint32_t t, s, id;
    project_strum_old(p);
    if (p->lofi.swtype >= SWT_COUNT)
        p->lofi.swtype = SWT_STRAIGHT;
    clamp_fx(p);
    for (t = 0; t < PRJ_PINS; t++)    /* a punch-in value past its range: its default (an empty slot's, a DRIVE
                                       * before 0.3.8, stays as stored: nothing reads it) */
        for (s = 0; s < PRJ_PIN_VALS; s++)
            if (FXP_PARAMS[t][s].name[0]
                && (int32_t)p->pin[t][s] > FXP_PARAMS[t][s].max - FXP_PARAMS[t][s].min)
                p->pin[t][s] = (uint8_t)(FXP_PARAMS[t][s].def - FXP_PARAMS[t][s].min);
    for (t = 0; t < GROOVE_TRACKS; t++) {
        param_sel_t sel = project_sel(p, t, 0);
        for (id = p->trk[t].engine == ENG_RETIRED14 ? 16u : 0u; id < PID_TRACK_COUNT; id++) {   /* (a retired
                                       * engine's ids are kept for project_retired: its OCT moves to VA's) */
            const param_def_t *d = params_def(&sel, id);
            if (id == PID_LSEED || id == PID_LSEED + 1u)   /* (LOCK's seed: words, no parameter) */
                continue;
            p->trk[t].p[id] = (int16_t)(d ? params_clamp(d, p->trk[t].p[id]) : 0);
        }
        if (p->trk[t].swtype > SWT_COUNT)   /* (0.5.3: SWING TYPE 0 GLB .. SWT_COUNT; LOCK OFF / ON) */
            p->trk[t].swtype = 0;
        if (p->trk[t].lock > 1u)
            p->trk[t].lock = 0;
    }
    for (s = 0; s < GROOVE_KIT_SLOTS; s++)
        for (t = 0; t < GROOVE_KIT_SOUNDS; t++) {
            ksound_t *k = &p->ks[s][t];
            param_sel_t sel = {0, 0, {0, 0}};
            uint32_t m = ks_model(k->p);
            sel.drum = (uint8_t)(m < DRUM_COUNT ? m : 0u);
            ks_set_model(k->p, sel.drum);
            for (id = PID_DRUM; id < PID_COUNT; id++) {
                const param_def_t *d = params_def(&sel, id);
                ks_set(k->p, id, d ? params_clamp(d, ks_get(k->p, id)) : 0);
            }
        }
}
