/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The transport: tempo, play / stop, and the 16th-note step clock counted in samples inside the render.
 * Owned by the render: the main loop only posts requests (transport_req_*) and reads the published fields.
 * Sample-accurate: transport_advance reports each step boundary as a frame offset inside the block, so later
 * slices can place triggers, swing and micro-timing (1/24 step) at exact frames. */
#pragma once
#include <stdint.h>

typedef struct {
    /* render-owned state */
    float bpm;                       /* the tempo in use */
    float samples_per_step;          /* one 16th at bpm */
    float to_next;                   /* frames until the next step boundary (fractional) */
    uint32_t step;                   /* the step that is sounding (0-based, counts up while playing) */
    uint32_t steps_fired;            /* boundaries crossed since boot (tests) */
    uint8_t playing;
    /* requests from the main loop (single writer each; the render consumes them at the block start) */
    volatile int32_t req_bpm;        /* > 0: a new tempo */
    volatile uint8_t req_play;       /* 1 start, 2 stop, 0 none */
    volatile uint8_t req_pre;        /* with a start: steps of count-in before step 0 (the seq's; 0 none) */
} transport_t;

void transport_init(transport_t *t, int32_t bpm);
int32_t transport_clamp_bpm(int32_t bpm);
float transport_samples_per_step(float bpm);
/* main loop */
void transport_req_bpm(transport_t *t, int32_t bpm);
/* the render's (or with it held off): the tempo now, the step in progress stretched or shrunk as a request's is; a
 * request still waiting is dropped (0.4.0: a pattern took over with its own tempo) */
void transport_set_bpm(transport_t *t, int32_t bpm);
void transport_req_toggle(transport_t *t);
/* render: apply the requests (tempo, play / stop): TRANSPORT_STARTED / _STOPPED when the state changed, else 0 */
#define TRANSPORT_STARTED 1u
#define TRANSPORT_STOPPED 2u
uint32_t transport_apply(transport_t *t);
/* render: apply the requests, then advance n frames. Writes the frame offset of every step that starts inside the
 * block to offs (at most max) and the step index to steps; returns how many started (all counted, even past max) */
uint32_t transport_advance(transport_t *t, uint32_t n, uint32_t *offs, uint32_t *steps, uint32_t max);
