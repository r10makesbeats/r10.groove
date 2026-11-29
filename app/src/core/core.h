/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The groovebox core: the project, the two unpacked pattern slots, the sequencer and the voices, with the render's
 * dispatch (events to engines or MIDI out) and the main loop's model operations (pattern pick and queue, commit,
 * undo, copy / paste, double, record). Pure C: the platform comes in through hooks (core_hooks_t) the app sets, so
 * the whole machine runs in the unit tests.
 *
 * Memory: the app owns the big buffers (in the pool on the device) and hands them in: the project (with its bank),
 * two pattern_t slots, and two GROOVE_UNDO_BYTES buffers (undo, the clipboard). docs/DESIGN.md § RAM and flash.
 *
 * Threads: core_render and core_midi_in run in the render; everything else is the main loop's. The main loop's
 * multi-field edits of the playing pattern run inside the lock hook (the render held off for a few microseconds). */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "../seq/seq.h"
#include "../engines/engine.h"

#define CORE_VOICES 6u                /* per track (slice 3: the shared pool) */
#define CORE_NONE 0xFFu

typedef struct {
    uint32_t (*lock)(void);           /* hold the render off (plat_lock); NULL in the tests */
    void (*unlock)(uint32_t f);
    void (*midi)(uint32_t pkt);       /* a USB-MIDI packet out to USB and BLE (render or main loop) */
} core_hooks_t;

typedef struct {
    uint8_t on, track, lane, note;
    uint8_t gate, rsv[3];
    uint32_t age;
    float gl, gr;
    uint32_t st[ENGINE_VOICE_BYTES / 4u];
} core_voice_t;

typedef struct {
    const struct core *c;
    uint8_t track, lane;
} core_pctx_t;

enum { CLIP_NONE, CLIP_STEP, CLIP_PAGE, CLIP_PATTERN };

typedef struct core {
    project_t *prj;
    pattern_t *slot[2];
    uint8_t *undo, *clip;             /* GROOVE_UNDO_BYTES each (word aligned) */
    core_hooks_t hk;
    seq_t seq;
    seq_ev_t ev[SEQ_QUEUE];
    core_voice_t v[GROOVE_TRACKS][CORE_VOICES];
    float tmp[GROOVE_BLOCK];
    uint32_t vage;
    /* main loop */
    uint8_t pat_cur, pat_queued;      /* the pattern playing, the one queued (CORE_NONE) */
    uint8_t clip_kind, clip_track;
    uint16_t undo_len, clip_len;
    uint8_t rec_lane, rec_step;       /* live record: the last step written, and when */
    uint32_t rec_gstep;
    /* the render's view of the main loop's choices */
    volatile uint8_t sel_track;       /* MIDI in plays it */
    volatile uint8_t sel_sound;
    /* MIDI notes in, for the main loop to record (render writes rin, main reads) */
    volatile uint32_t rin[16];
    volatile uint8_t rin_w;
    uint8_t rin_r;
    /* counters (tests, the screen) */
    volatile uint32_t int_notes, midi_notes, midi_ccs;
} core_t;

void core_register_params(void);      /* the registry from scratch: the engines', the mixer's, the kit's */
void core_init(core_t *c, project_t *prj, pattern_t *a, pattern_t *b, uint8_t *undo, uint8_t *clip,
               const core_hooks_t *hk);
void core_demo(core_t *c);            /* a starter beat in pattern 1 (a fresh project) */

/* render */
void core_render(core_t *c, float *l, float *r, uint32_t n);
void core_midi_in(core_t *c, uint32_t pkt);

/* main loop */
pattern_t *core_pat(core_t *c);       /* the pattern being played and edited */
void core_poll(core_t *c);            /* every frame: a queued pattern that took over gets the old one committed */
int core_pick_pattern(core_t *c, uint32_t idx);   /* 0 now, 1 queued, -1 refused (no room) */
int core_commit(core_t *c);           /* the playing pattern into the bank: 0, -1 no room */
void core_play(core_t *c);            /* toggle */
void core_set_bpm(core_t *c, int32_t bpm);
void core_toggle_mute(core_t *c, uint32_t track);
void core_toggle_solo(core_t *c, uint32_t track);
uint32_t core_lane(const core_t *c, uint32_t track, uint32_t sound);
void core_live(core_t *c, uint32_t track, uint32_t sound, uint32_t note, uint32_t vel);   /* vel 0: off */
int core_set_engine(core_t *c, uint32_t track, uint32_t engine);   /* -1: no kit slot left */

/* edits of the playing pattern */
void core_undo_mark(core_t *c);       /* before an edit: what UNDO goes back to */
int core_undo(core_t *c);             /* 0 done, -1 nothing to undo */
void core_step_toggle(core_t *c, uint32_t track, uint32_t lane, uint32_t step, uint32_t vel);
int core_lock_set(core_t *c, uint32_t lane, uint32_t step, uint32_t pid, int32_t v);
uint32_t core_lock_clear(core_t *c, uint32_t lane, int step, uint32_t pid);   /* step -1: the whole lane */
void core_copy_step(core_t *c, uint32_t lane, uint32_t step);
void core_copy_page(core_t *c, uint32_t track, uint32_t page);
int core_copy_pattern(core_t *c);
int core_paste(core_t *c, uint32_t track, uint32_t lane, uint32_t step, uint32_t page);   /* -1 nothing / no fit */
void core_double(core_t *c);
void core_clear_track(core_t *c, uint32_t track);
void core_set_len(core_t *c, uint32_t track, uint32_t len);
/* live record: a note at the playing position of the track (quantised, or with micro-timing) -> its step */
int core_record(core_t *c, uint32_t track, uint32_t sound, uint32_t note, uint32_t vel);
void core_record_len(core_t *c, uint32_t lane, uint32_t step, uint32_t frames);   /* the note's length, held */
int core_rec_step(const core_t *c, uint32_t track);   /* the step a lock goes on while recording (nearest) */
int core_take_midi_note(core_t *c, uint32_t *note, uint32_t *vel);   /* a MIDI note in, for recording */
