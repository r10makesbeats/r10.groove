/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "transport.h"
#include "../groove.h"

int32_t transport_clamp_bpm(int32_t bpm)
{
    return bpm < GROOVE_BPM_MIN ? GROOVE_BPM_MIN : bpm > GROOVE_BPM_MAX ? GROOVE_BPM_MAX : bpm;
}

float transport_samples_per_step(float bpm)
{
    return GROOVE_SR * 15.0f / bpm;  /* 60 s / bpm / 4 sixteenths */
}

void transport_init(transport_t *t, int32_t bpm)
{
    t->bpm = (float)transport_clamp_bpm(bpm);
    t->samples_per_step = transport_samples_per_step(t->bpm);
    t->to_next = 0.0f;
    t->step = 0;
    t->steps_fired = 0;
    t->playing = 0;
    t->req_bpm = 0;
    t->req_play = 0;
    t->req_pre = 0;
}

void transport_req_bpm(transport_t *t, int32_t bpm) { t->req_bpm = transport_clamp_bpm(bpm); }

void transport_set_bpm(transport_t *t, int32_t bpm)
{
    float spp;
    bpm = transport_clamp_bpm(bpm);
    spp = transport_samples_per_step((float)bpm);
    t->to_next *= spp / t->samples_per_step;
    t->bpm = (float)bpm;
    t->samples_per_step = spp;
    t->req_bpm = 0;
}

void transport_req_toggle(transport_t *t)
{
    uint8_t pending = t->req_play;
    int on_after = pending ? pending == 1u : t->playing;   /* the state once a pending request is applied */
    t->req_play = on_after ? 2u : 1u;
}

uint32_t transport_apply(transport_t *t)
{
    int32_t b = t->req_bpm;
    uint8_t p = t->req_play;
    uint32_t r = 0;
    if (b > 0) {                     /* a tempo change keeps the phase: the step in progress stretches or shrinks */
        float spp = transport_samples_per_step((float)b);
        t->to_next *= spp / t->samples_per_step;
        t->bpm = (float)b;
        t->samples_per_step = spp;
        t->req_bpm = 0;
    }
    if (p) {
        t->req_play = 0;
        if (p == 1u && !t->playing) {    /* start: step 0 lands on the block's first frame */
            t->playing = 1;
            t->to_next = 0.0f;
            t->step = 0xFFFFFFFFu;       /* the first boundary makes it 0 */
            r = TRANSPORT_STARTED;
        } else if (p == 2u && t->playing) {
            t->playing = 0;
            r = TRANSPORT_STOPPED;
        }
    }
    return r;
}

uint32_t transport_advance(transport_t *t, uint32_t n, uint32_t *offs, uint32_t *steps, uint32_t max)
{
    uint32_t got = 0;
    float pos = 0.0f;
    transport_apply(t);
    if (!t->playing)
        return 0;
    while (pos + t->to_next < (float)n) {
        pos += t->to_next;
        t->step++;
        t->steps_fired++;
        if (got < max) {
            offs[got] = (uint32_t)pos;
            steps[got] = t->step;
        }
        got++;
        t->to_next = t->samples_per_step;
    }
    t->to_next -= (float)n - pos;
    return got;
}
