/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Sound and kit presets (docs/DESIGN.md § Storage).
 *
 * A sound preset is a track's engine and its ids 0..63 (the engine's own, FILTER, FILTER ENV, AMP ENV, LFO 1-3):
 * the sound, not the mix (VOL PAN SENDS) or the inserts (the FX slots stay the track's). A kit preset is all 11
 * kit sounds (ids 112..127 each: the model, its 8 parameters, LEVEL PAN SENDS). Names are 8 characters.
 *
 * Each engine browses its factory presets (const tables, store/factory.c) then its user bank: one bank per engine
 * (the KIT's holds kits), PRESET_USER sounds or KIT_USER kits, saved whole into its slot of the preset store
 * (store/flash_map.h, preset_bank_of). A user bank read from the flash is checked (preset_bank_valid) and every value applied is
 * clamped to its parameter's range, so a bad bank can't put a voice out of range. Pure: no platform calls. */
#pragma once
#include <stdint.h>
#include "../seq/project.h"

#define PRESET_NAME 8u
#define PRESET_PIDS 64u               /* ids 0..63 */
#define PRESET_USER 24u               /* user sound presets per engine */
#define KIT_USER 10u                  /* user kits */
#define PRESET_FACTORY 8u             /* factory sounds per engine */
#define KIT_FACTORY 8u               /* (4 CLASSIC, then one per newer family and a mixed one, 2026-11-29) */
#define PBANK_MAGIC 0x4B4E4250u       /* "PBNK" */
#define PBANK_VERSION 1u
/* every engine id but MIDI has presets and a user bank (ENG_KIT's are kits): engines 0..6 in banks 0..6, 8..15 in
 * 7..14 (store/flash_map.h FMAP_PRE_SLOTS; slice 3's four engines get theirs by appending their ids) */
#define PRESET_BANKS 15u

typedef struct {
    char name[PRESET_NAME];           /* upper case, unused bytes 0; name[0] == 0: an empty slot */
    uint8_t engine, rsv[3];
    int16_t p[PRESET_PIDS];
} snd_preset_t;

typedef struct {
    char name[PRESET_NAME];
    int16_t p[GROOVE_KIT_SOUNDS][PID_KIT_N];   /* ids 112..127 of each sound */
} kit_preset_t;

typedef struct {
    uint32_t magic;
    uint16_t version, size;           /* PBANK_VERSION, sizeof (preset_bank_t) */
    uint8_t engine, rsv[3];
    union {
        snd_preset_t snd[PRESET_USER];
        kit_preset_t kit[KIT_USER];
    } u;
} preset_bank_t;

/* factory content (store/factory.c): sparse values over the registered defaults. id1 is the parameter id + 1 (0 ends
 * the list) */
typedef struct { uint8_t id1; int16_t v; } preset_pv_t;
#define PRESET_PV 18u
typedef struct {
    const char *name;
    uint8_t engine;
    preset_pv_t pv[PRESET_PV];
} factory_sound_t;
typedef struct {
    uint8_t model;
    preset_pv_t pv[8];                /* ids 112..127 (DRUM, KIT) */
} factory_drum_t;
typedef struct {
    const char *name;
    factory_drum_t s[GROOVE_KIT_SOUNDS];
} factory_kit_t;
extern const factory_sound_t FACTORY_SOUNDS[];
extern const uint32_t FACTORY_SOUNDS_N;
extern const factory_kit_t FACTORY_KITS[KIT_FACTORY];

int preset_bank_of(uint32_t engine);  /* the engine's slot in the preset store, -1: none (MIDI, an unknown id) */
void preset_bank_init(preset_bank_t *b, uint32_t engine);
int preset_bank_valid(const preset_bank_t *b, uint32_t engine);   /* (b may be 0: not valid) */
uint32_t preset_user_slots(uint32_t engine);                      /* PRESET_USER, KIT_USER for the KIT, 0 MIDI */
const char *preset_user_name(const preset_bank_t *b, uint32_t engine, uint32_t slot);   /* 0: empty */

/* the browse list of an engine: its factory presets, then the user bank's filled slots (user may be 0) */
uint32_t preset_count(uint32_t engine, const preset_bank_t *user);
uint32_t preset_factory_count(uint32_t engine);
uint32_t preset_index_of_user(uint32_t engine, const preset_bank_t *user, uint32_t slot);   /* its browse index */
int preset_get_sound(uint32_t engine, const preset_bank_t *user, uint32_t idx, snd_preset_t *out);   /* 0 ok */
int preset_get_kit(const preset_bank_t *user, uint32_t idx, kit_preset_t *out);

/* into the project (the caller holds the render off: core_lock) */
int preset_apply_sound(project_t *p, uint32_t track, const snd_preset_t *s);   /* -1: another engine's */
void preset_apply_kit(project_t *p, uint32_t slot, const kit_preset_t *k);
/* from the project, with a name (copied up to 8 characters, upper case) */
void preset_capture_sound(const project_t *p, uint32_t track, const char *name, snd_preset_t *out);
void preset_capture_kit(const project_t *p, uint32_t slot, const char *name, kit_preset_t *out);
/* the factory ones as presets */
void preset_factory_sound(const factory_sound_t *f, snd_preset_t *out);
void preset_factory_kit(const factory_kit_t *f, kit_preset_t *out);
