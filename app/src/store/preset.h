/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Kit presets (docs/DESIGN.md § Storage). Sound presets (factory and user, per engine) were dropped on 2026-12-01
 * (r10's call: a new track or engine starts from its registered defaults); the kits stay as they were.
 *
 * A kit preset is all 11 kit sounds (a ksound_t's 16 words each: the model, its parameters, LEVEL PAN SENDS; 0.4.0:
 * up to 12 parameters in the same words, seq/project.h ks_get, so a kit saved by any older firmware loads as it is). Names are 8
 * characters. A KIT track browses the factory kits (const tables, store/factory.c) then its user bank: KIT_USER kits,
 * saved whole into the kit store (store/flash_map.h FMAP_KIT_*; 0.2.2 and before kept it as bank 0 of the preset
 * store, which preset_migrate moves once). A user bank read from the flash is checked (preset_bank_valid) and every
 * value applied is clamped to its parameter's range, so a bad bank can't put a voice out of range. Pure: no platform
 * calls (the flash through store/jstore.h). */
#pragma once
#include <stdint.h>
#include "../seq/project.h"
#include "jstore.h"

#define PRESET_NAME 8u
#define KIT_USER 10u                  /* user kits */
#define KIT_FACTORY 9u               /* (4 CLASSIC, then one per newer family and a mixed one, 2026-11-29; SFX, 0.3.12) */
#define PBANK_MAGIC 0x4B4E4250u       /* "PBNK" */
#define PBANK_VERSION 1u
#define PBANK_BYTES 3612u             /* the bank's size since slice 6A (the same bytes as 0.2.2's: its kits still load) */

typedef struct {
    char name[PRESET_NAME];           /* upper case, unused bytes 0; name[0] == 0: an empty slot */
    int16_t p[GROOVE_KIT_SOUNDS][PID_KIT_N];   /* each sound's words (ksound_t.p: ks_model, ks_get) */
} kit_preset_t;

typedef struct {
    uint32_t magic;
    uint16_t version, size;           /* PBANK_VERSION, sizeof (preset_bank_t) */
    uint8_t engine, rsv[3];           /* ENG_KIT (0.2.2's sound banks held their engine here) */
    union {
        kit_preset_t kit[KIT_USER];
    } u;
} preset_bank_t;

/* factory content (store/factory.c): sparse values over the registered defaults. id1 is the parameter id + 1 (0 ends
 * the list) */
typedef struct { uint8_t id1; int16_t v; } preset_pv_t;
typedef struct {
    uint8_t model;
    preset_pv_t pv[8];                /* ids 112..127 (DRUM, KIT) */
} factory_drum_t;
typedef struct {
    const char *name;
    factory_drum_t s[GROOVE_KIT_SOUNDS];
} factory_kit_t;
extern const factory_kit_t FACTORY_KITS[KIT_FACTORY];

int preset_bank_of(uint32_t engine);  /* the engine's slot in the kit store: 0 the KIT, -1 every other engine */
void preset_bank_init(preset_bank_t *b, uint32_t engine);
int preset_bank_valid(const preset_bank_t *b, uint32_t engine);   /* (b may be 0: not valid) */
uint32_t preset_user_slots(uint32_t engine);                      /* KIT_USER for the KIT, else 0 */
const char *preset_user_name(const preset_bank_t *b, uint32_t engine, uint32_t slot);   /* 0: empty */

/* the browse list of an engine (the KIT's: the factory kits, then the user bank's filled slots; user may be 0;
 * every other engine's: none) */
uint32_t preset_count(uint32_t engine, const preset_bank_t *user);
uint32_t preset_factory_count(uint32_t engine);
uint32_t preset_index_of_user(uint32_t engine, const preset_bank_t *user, uint32_t slot);   /* its browse index */
int preset_get_kit(const preset_bank_t *user, uint32_t idx, kit_preset_t *out);

/* into the project (the caller holds the render off: core_lock) */
void preset_apply_kit(project_t *p, uint32_t slot, const kit_preset_t *k);
/* from the project, with a name (copied up to 8 characters, upper case) */
void preset_capture_kit(const project_t *p, uint32_t slot, const char *name, kit_preset_t *out);
/* the factory ones as presets */
void preset_factory_kit(const factory_kit_t *f, kit_preset_t *out);

/* the kit bank of 0.2.2 and before (the preset store old, its slot 0: store/flash_map.h FMAP_PRE_*) into the kit
 * store, once, at a start (stopped): 1 moved, 0 nothing to move (the kit store has its own copy, or old none that
 * checks), -2 the flash failed (old stays: the next start tries again). tmp: a bank's room (the copy saved) */
int preset_migrate(jstore_t *kit, const jstore_t *old, preset_bank_t *tmp);
