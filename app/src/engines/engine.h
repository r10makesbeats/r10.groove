/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The engine catalogue (docs/DESIGN.md § Engines). Slice 1 fixes the ids and names only; the engines arrive in later
 * slices, each behind the same voice contract (voice/). Ids are stored in projects: append only, never renumber. */
#pragma once

typedef enum {
    ENG_KIT,                         /* 11 drum sounds, one per black key, each with its own sub-sequence */
    ENG_BASS,                        /* modelled string bass: finger / pick / slap */
    ENG_VA,                          /* two-oscillator virtual analog */
    ENG_FM2,                         /* two-operator FM */
    ENG_STRINGS,                     /* modelled bowed and plucked strings */
    ENG_BRASS,                       /* modelled trumpet / horn / trombone */
    ENG_KEYS,                        /* tine and reed electric pianos, clav-like keys */
    ENG_MIDI,                        /* no sound: the track's notes go out over USB and BLE MIDI */
    ENG_COUNT
} engine_id_t;

#define ENGINE_NAMES {"KIT", "BASS", "VA", "FM2", "STRINGS", "BRASS", "KEYS", "MIDI"}
