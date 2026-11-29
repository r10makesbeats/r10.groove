/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "groove.h"
#include "seq/transport.h"

void test_transport(void)
{
    transport_t t;
    uint32_t offs[64], steps[64], got, total = 0, blocks, i;
    float spp;

    transport_init(&t, 120);
    CHECK(t.bpm == 120.0f && !t.playing);
    CHECK(transport_clamp_bpm(10) == GROOVE_BPM_MIN && transport_clamp_bpm(999) == GROOVE_BPM_MAX);
    spp = transport_samples_per_step(120.0f);
    CHECK_NEAR(spp, GROOVE_SR / 8.0f, 0.01f);          /* 120 BPM: 8 sixteenths a second */

    /* stopped: nothing fires */
    CHECK(transport_advance(&t, GROOVE_BLOCK, offs, steps, 64) == 0);

    /* start: step 0 lands on the first frame of the next block */
    transport_req_toggle(&t);
    CHECK(t.req_play == 1);
    got = transport_advance(&t, GROOVE_BLOCK, offs, steps, 64);
    CHECK(t.playing == 1);
    CHECK(got == 1 && offs[0] == 0 && steps[0] == 0);

    /* one second of blocks: 8 steps (+ the first), each at its exact frame */
    total = got;
    blocks = (uint32_t)(GROOVE_SR / (float)GROOVE_BLOCK);
    for (i = 1; i < blocks; i++) {
        uint32_t k;
        got = transport_advance(&t, GROOVE_BLOCK, offs, steps, 64);
        for (k = 0; k < got; k++) {
            float expect = (float)steps[k] * spp - (float)(i * GROOVE_BLOCK);
            CHECK(offs[k] < GROOVE_BLOCK);
            CHECK_NEAR((float)offs[k], expect, 1.01f);   /* within a frame of the ideal grid */
        }
        total += got;
    }
    CHECK(total == 8 || total == 9);
    CHECK(t.steps_fired == total);

    /* toggling twice before the render sees it: no change */
    transport_req_toggle(&t);
    transport_req_toggle(&t);
    transport_advance(&t, GROOVE_BLOCK, offs, steps, 64);
    CHECK(t.playing == 1);

    /* stop */
    transport_req_toggle(&t);
    CHECK(transport_advance(&t, GROOVE_BLOCK, offs, steps, 64) == 0);
    CHECK(t.playing == 0);

    /* a tempo change keeps the phase: half way through a step at 120, half way through at 60 */
    transport_init(&t, 120);
    transport_req_toggle(&t);
    transport_advance(&t, 1, offs, steps, 64);          /* step 0 fires at frame 0 */
    CHECK_NEAR(t.to_next, spp - 1.0f, 0.01f);
    transport_req_bpm(&t, 60);
    transport_advance(&t, 0, offs, steps, 64);
    CHECK_NEAR(t.to_next, (spp - 1.0f) * 2.0f, 0.05f);

    /* the max bound: more boundaries than slots are counted, not written past */
    transport_init(&t, 300);
    transport_req_toggle(&t);
    got = transport_advance(&t, 44118, offs, steps, 4);
    CHECK(got == 21);                                  /* 300 BPM: 20 steps a second, + the first */
}
