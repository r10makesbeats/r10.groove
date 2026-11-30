/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "preset.h"
#include "../engines/engine.h"

/* a bank fits its sector (store/flash_map.h: 0xF00 bytes less the slot store's 32-byte head) */
typedef char grv_bank_fits[sizeof(preset_bank_t) <= 0xF00u - 32u ? 1 : -1];

static void name_copy(char *d, const char *s)
{
    uint32_t i;
    for (i = 0; i < PRESET_NAME && s && s[i]; i++)
        d[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    for (; i < PRESET_NAME; i++)
        d[i] = 0;
}

int preset_bank_of(uint32_t engine)
{
    if (engine >= ENG_COUNT || engine == ENG_MIDI)
        return -1;
    return (int)(engine < ENG_MIDI ? engine : engine - 1u);   /* (the banks were laid out before MIDI's id) */
}

typedef char grv_banks_fit[ENGINE_IDS - 1u == PRESET_BANKS ? 1 : -1];

void preset_bank_init(preset_bank_t *b, uint32_t engine)
{
    uint8_t *p = (uint8_t *)b;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof *b; i++)
        p[i] = 0;
    b->magic = PBANK_MAGIC;
    b->version = PBANK_VERSION;
    b->size = (uint16_t)sizeof *b;
    b->engine = (uint8_t)engine;
}

int preset_bank_valid(const preset_bank_t *b, uint32_t engine)
{
    return b && b->magic == PBANK_MAGIC && b->version == PBANK_VERSION && b->size == sizeof *b
        && b->engine == engine && preset_bank_of(engine) >= 0;
}

uint32_t preset_user_slots(uint32_t engine)
{
    return engine == ENG_KIT ? KIT_USER : preset_bank_of(engine) >= 0 ? PRESET_USER : 0u;
}

const char *preset_user_name(const preset_bank_t *b, uint32_t engine, uint32_t slot)
{
    const char *n;
    if (!preset_bank_valid(b, engine) || slot >= preset_user_slots(engine))
        return 0;
    n = engine == ENG_KIT ? b->u.kit[slot].name : b->u.snd[slot].name;
    return n[0] ? n : 0;
}

uint32_t preset_factory_count(uint32_t engine)
{
    uint32_t i, n = 0;
    if (engine == ENG_KIT)
        return KIT_FACTORY;
    for (i = 0; i < FACTORY_SOUNDS_N; i++)
        n += FACTORY_SOUNDS[i].engine == engine;
    return n;
}

static uint32_t user_used(uint32_t engine, const preset_bank_t *u, uint32_t below)
{
    uint32_t i, n = 0;
    for (i = 0; i < below && i < preset_user_slots(engine); i++)
        n += preset_user_name(u, engine, i) != 0;
    return n;
}

uint32_t preset_count(uint32_t engine, const preset_bank_t *u)
{
    return preset_bank_of(engine) >= 0 ? preset_factory_count(engine) + user_used(engine, u, PRESET_USER) : 0u;
}

uint32_t preset_index_of_user(uint32_t engine, const preset_bank_t *u, uint32_t slot)
{
    return preset_factory_count(engine) + user_used(engine, u, slot);
}

/* the user slot of a browse index past the factory ones, -1 none */
static int user_slot(uint32_t engine, const preset_bank_t *u, uint32_t k)
{
    uint32_t i;
    for (i = 0; i < preset_user_slots(engine); i++)
        if (preset_user_name(u, engine, i) && k-- == 0u)
            return (int)i;
    return -1;
}

static const param_def_t *def_of(uint32_t engine, uint32_t id)
{
    param_sel_t sel = {0, 0, {0, 0}};
    sel.engine = (uint8_t)engine;
    return params_def(&sel, id);
}

void preset_factory_sound(const factory_sound_t *f, snd_preset_t *out)
{
    uint32_t id, i;
    name_copy(out->name, f->name);
    out->engine = f->engine;
    out->rsv[0] = out->rsv[1] = out->rsv[2] = 0;
    for (id = 0; id < PRESET_PIDS; id++) {
        const param_def_t *d = def_of(f->engine, id);
        out->p[id] = (int16_t)(d ? d->def : 0);
    }
    for (i = 0; i < PRESET_PV && f->pv[i].id1; i++)
        if (f->pv[i].id1 <= PRESET_PIDS)
            out->p[f->pv[i].id1 - 1u] = f->pv[i].v;
}

static void drum_defaults(int16_t *p, uint32_t model)
{
    param_sel_t sel = {0, 0, {0, 0}};
    uint32_t id;
    sel.drum = (uint8_t)(model < DRUM_COUNT ? model : 0u);
    for (id = PID_DRUM; id < PID_COUNT; id++) {
        const param_def_t *d = params_def(&sel, id);
        p[id - PID_DRUM] = (int16_t)(d ? d->def : 0);
    }
    p[KP_MODEL - PID_DRUM] = sel.drum;
}

void preset_factory_kit(const factory_kit_t *f, kit_preset_t *out)
{
    uint32_t s, i;
    name_copy(out->name, f->name);
    for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
        const factory_drum_t *d = &f->s[s];
        drum_defaults(out->p[s], d->model);
        for (i = 0; i < 8u && d->pv[i].id1; i++)
            if (d->pv[i].id1 > PID_DRUM && d->pv[i].id1 <= PID_COUNT && d->pv[i].id1 != KP_MODEL + 1u)
                out->p[s][d->pv[i].id1 - 1u - PID_DRUM] = d->pv[i].v;
    }
}

int preset_get_sound(uint32_t engine, const preset_bank_t *u, uint32_t idx, snd_preset_t *out)
{
    uint32_t i, k = 0;
    int us;
    if (engine == ENG_KIT || preset_bank_of(engine) < 0)
        return -1;
    for (i = 0; i < FACTORY_SOUNDS_N; i++)
        if (FACTORY_SOUNDS[i].engine == engine && k++ == idx) {
            preset_factory_sound(&FACTORY_SOUNDS[i], out);
            return 0;
        }
    us = user_slot(engine, u, idx - k);
    if (idx < k || us < 0)
        return -1;
    *out = u->u.snd[us];
    out->engine = (uint8_t)engine;
    return 0;
}

int preset_get_kit(const preset_bank_t *u, uint32_t idx, kit_preset_t *out)
{
    int us;
    if (idx < KIT_FACTORY) {
        preset_factory_kit(&FACTORY_KITS[idx], out);
        return 0;
    }
    us = user_slot(ENG_KIT, u, idx - KIT_FACTORY);
    if (us < 0)
        return -1;
    *out = u->u.kit[us];
    return 0;
}

int preset_apply_sound(project_t *p, uint32_t track, const snd_preset_t *s)
{
    track_t *t = &p->trk[track & 7u];
    uint32_t id;
    if (t->engine != s->engine || t->engine == ENG_KIT)
        return -1;
    for (id = 0; id < PRESET_PIDS; id++) {
        const param_def_t *d = def_of(t->engine, id);
        t->p[id] = (int16_t)(d ? params_clamp(d, s->p[id]) : 0);
    }
    return 0;
}

void preset_apply_kit(project_t *p, uint32_t slot, const kit_preset_t *k)
{
    uint32_t s, id;
    if (slot >= GROOVE_KIT_SLOTS)
        return;
    for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
        int16_t *d = p->ks[slot][s].p;
        int32_t m = k->p[s][KP_MODEL - PID_DRUM];
        param_sel_t sel = {0, 0, {0, 0}};
        sel.drum = (uint8_t)(m >= 0 && m < DRUM_COUNT ? m : 0);
        for (id = PID_DRUM; id < PID_COUNT; id++) {
            const param_def_t *pd = params_def(&sel, id);
            d[id - PID_DRUM] = (int16_t)(pd ? params_clamp(pd, k->p[s][id - PID_DRUM]) : 0);
        }
        d[KP_MODEL - PID_DRUM] = sel.drum;
    }
}

void preset_capture_sound(const project_t *p, uint32_t track, const char *name, snd_preset_t *out)
{
    const track_t *t = &p->trk[track & 7u];
    uint32_t id;
    name_copy(out->name, name);
    out->engine = t->engine;
    out->rsv[0] = out->rsv[1] = out->rsv[2] = 0;
    for (id = 0; id < PRESET_PIDS; id++)
        out->p[id] = t->p[id];
}

void preset_capture_kit(const project_t *p, uint32_t slot, const char *name, kit_preset_t *out)
{
    uint32_t s, i;
    name_copy(out->name, name);
    for (s = 0; s < GROOVE_KIT_SOUNDS; s++)
        for (i = 0; i < PID_KIT_N; i++)
            out->p[s][i] = slot < GROOVE_KIT_SLOTS ? p->ks[slot][s].p[i] : 0;
}
