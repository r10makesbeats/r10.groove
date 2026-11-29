/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The control map (docs/DESIGN.md § Controls) as a state machine kept apart from the hardware, so the unit tests
 * drive it like hands on the panel: nav_buttons (what is held), nav_key (a key down / up with its velocity),
 * nav_turn (encoder detents), and read back what the LEDs and the screen should show (nav_leds, nav_cells, the
 * fields below). It edits the model through core.h only; the app turns its wants (save, a message) into platform
 * calls. Uses plat.h for the panel's enums (B_*, EN_*, the key layout) only: no platform calls.
 *
 * The map, in short:
 *   white keys   steps 1-16 of the page (SEQ lit: step entry), else notes (melodic) or the kit's sounds 1-11 (KIT)
 *   black keys   KIT: pick the sound (play mode: and play it); melodic play mode: notes
 *   OCT- / OCT+  step entry: the page (1-16 .. 49-64, within the track's length); play mode: the octave
 *   ALGORITHM    track      PRESETS  pattern (playing: queued)      SELECT  the page's bank of 4 values
 *   K1-K4        the 4 values shown; hold steps + turn = p-lock them; hold SAVE + turn = clear that lock
 *   SEL ENV LFO FX GLO EDIT ARP   the pages (again: the next bank)
 *   HOME held    white 1-8 mute, 9-16 solo tracks 1-8; black 1 TAP, 2 COPY (a held step, else the page),
 *                3 COPY PATTERN, 4 PASTE, 5 UNDO, 6 DOUBLE, 7 CLEAR TRACK, 8 FILL; K1 BPM K2 SWING K3 PATTERN K4 LEN
 *   PLAY REC SEQ SAVE (a tap: save, stopped only) */
#pragma once
#include <stdint.h>
#include "../core/core.h"

enum { PAGE_SOUND, PAGE_ENV, PAGE_LFO, PAGE_FX, PAGE_GLO, PAGE_EDIT, PAGE_ARP, PAGE_COUNT };
enum { NV_NONE, NV_PARAM, NV_STEP, NV_TRACK, NV_GLOBAL, NV_HOME };
enum { SV_VEL, SV_LEN, SV_MICRO, SV_PROB, SV_COND, SV_RATCH, SV_RAMP, SV_ACCENT, SV_NOTE1, SV_NOTE2, SV_NOTE3,
       SV_NOTE4, SV_ARP, SV_RATE };
enum { TV_LEN, TV_SWING, TV_ENGINE, TV_ROUTE, TV_CHAN };
enum { GV_BPM, GV_SWING, GV_SCALE, GV_ROOT, GV_CLOCK, GV_CLKOUT, GV_QUANT };
enum { HV_BPM, HV_SWING, HV_PATTERN, HV_LEN };
enum { HK_TAP, HK_COPY, HK_COPY_PAT, HK_PASTE, HK_UNDO, HK_DOUBLE, HK_CLEAR, HK_FILL };   /* HOME's black keys */

typedef struct { uint8_t kind, id; } nav_slot_t;
typedef struct {
    char label[8], value[8];
    uint8_t used;                     /* a value is there */
    uint8_t locked;                   /* it shows a held step's lock */
} nav_cell_t;
typedef struct { uint32_t btn, keys, dim_btn, dim_keys; } nav_leds_t;

typedef struct {
    core_t *c;
    uint8_t page, bank[PAGE_COUNT];
    uint8_t track, sound[GROOVE_TRACKS];
    uint8_t steppage, stepmode, rec;
    int8_t oct;
    uint8_t sel_step;                 /* the step the EDIT / ARP pages show without one held */
    uint16_t held;                    /* the page's steps held (bit per white key) */
    uint8_t held_used, save_used, undo_armed, want_save;
    uint32_t btn, keys;
    uint32_t tap[4];
    uint8_t ntap;
    uint8_t key_vel[27], key_note[27], key_sound[27], key_track[27], key_rec[27], key_lane[27];
    uint32_t key_on[27];              /* the seq's frame count at the press (a recorded note's length) */
    char msg[2][16];
    uint8_t msg_new;
} nav_t;

void nav_init(nav_t *n, core_t *c);
void nav_buttons(nav_t *n, uint32_t held);
void nav_key(nav_t *n, uint32_t key, int down, uint32_t vel, uint32_t ms);
void nav_turn(nav_t *n, uint32_t enc, int32_t det);
void nav_frame(nav_t *n);             /* every frame: a queued pattern's takeover, MIDI notes in to record */

void nav_leds(const nav_t *n, nav_leds_t *o);
void nav_cells(const nav_t *n, nav_cell_t out[4]);
nav_slot_t nav_slot(const nav_t *n, uint32_t k);
const char *nav_page_name(const nav_t *n);
uint32_t nav_banks(const nav_t *n);
uint32_t nav_lane(const nav_t *n);    /* the lane on the keys: the track's, or its selected sound's */
int nav_home(const nav_t *n);         /* HOME is held */
