/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "preset.h"
#include "../engines/engine.h"

/* a bank fits its sector (store/flash_map.h: 0xF00 bytes less the slot store's 32-byte head) */
typedef char grv_bank_fits[sizeof(preset_bank_t) <= 0xF00u - 32u ? 1 : -1];
typedef char grv_bank_kept[sizeof(preset_bank_t) == PBANK_BYTES ? 1 : -1];   /* (0.2.2's kit banks load as they are) */

static void name_copy(char *d, const char *s)
{
    uint32_t i;
    for (i = 0; i < PRESET_NAME && s && s[i]; i++)
        d[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    for (; i < PRESET_NAME; i++)
        d[i] = 0;
}

int preset_bank_of(uint32_t engine) { return engine == ENG_KIT ? 0 : -1; }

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

uint32_t preset_user_slots(uint32_t engine) { return engine == ENG_KIT ? KIT_USER : 0u; }

const char *preset_user_name(const preset_bank_t *b, uint32_t engine, uint32_t slot)
{
    const char *n;
    if (!preset_bank_valid(b, engine) || slot >= preset_user_slots(engine))
        return 0;
    n = b->u.kit[slot].name;
    return n[0] ? n : 0;
}

uint32_t preset_factory_count(uint32_t engine) { return engine == ENG_KIT ? KIT_FACTORY : 0u; }

static uint32_t user_used(uint32_t engine, const preset_bank_t *u, uint32_t below)
{
    uint32_t i, n = 0;
    for (i = 0; i < below && i < preset_user_slots(engine); i++)
        n += preset_user_name(u, engine, i) != 0;
    return n;
}

uint32_t preset_count(uint32_t engine, const preset_bank_t *u)
{
    return preset_bank_of(engine) >= 0 ? preset_factory_count(engine) + user_used(engine, u, KIT_USER) : 0u;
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

void preset_capture_kit(const project_t *p, uint32_t slot, const char *name, kit_preset_t *out)
{
    uint32_t s, i;
    name_copy(out->name, name);
    for (s = 0; s < GROOVE_KIT_SOUNDS; s++)
        for (i = 0; i < PID_KIT_N; i++)
            out->p[s][i] = slot < GROOVE_KIT_SLOTS ? p->ks[slot][s].p[i] : 0;
}

int preset_migrate(jstore_t *kit, const jstore_t *old, preset_bank_t *tmp)
{
    const preset_bank_t *b = (const preset_bank_t *)(const void *)jstore_data(old, 0u);   /* (ENG_KIT's bank: 0) */
    if (jstore_size(kit, 0u) >= 0)
        return 0;                     /* (moved before, or a kit saved since) */
    if (!b || jstore_size(old, 0u) != (int)sizeof *b || !jstore_check(old, 0u) || !preset_bank_valid(b, ENG_KIT))
        return 0;
    *tmp = *b;
    return jstore_save(kit, 0u, tmp, sizeof *tmp) ? -2 : 1;
}
