/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"
#include "fixture.h"
#include "engines/kit.h"
#include "engines/keys.h"

void test_project(void)
{
    project_t *p = &F_prj;
    uint32_t len, i;
    uint8_t data[300];
    const uint8_t *b;

    fx_reset();
    CHECK(project_valid(p));
    CHECK(p->trk[0].engine == ENG_KIT && p->trk[0].kit == 0u && project_is_kit(p, 0) && !project_is_kit(p, 1));
    CHECK(p->trk[7].engine == ENG_MIDI && p->trk[7].route == ROUTE_MIDI && p->trk[7].chan == 7u);
    CHECK(project_lane0(p, 0) == GROOVE_TRACKS && project_lanes(p, 0) == 11u && project_lane0(p, 3) == 3u);
    CHECK(project_lane_track(p, GROOVE_TRACKS + 4) == 0u && project_lane_track(p, 2) == 2u);
    CHECK(project_lane_track(p, 0) == GROOVE_TRACKS);   /* a kit track's melodic lane plays nothing */
    CHECK(project_lane_track(p, GROOVE_TRACKS + 11) == GROOVE_TRACKS);   /* kit slot 1: no track yet */
    /* the base values from the registry */
    CHECK(project_base(p, 2, 0, PID_VOL) == 100 && project_base(p, 2, 0, PID_ENGINE + 1) == KEYS_PARAMS[1].def);
    CHECK(project_base(p, 0, 3, KP_MODEL) == DRUM_CHAT && project_base(p, 0, 3, KP_LEVEL) == 100);
    CHECK(project_base(p, 0, 3, PID_DRUM + 1) == KIT_TABLES[DRUM_CHAT][1].def);
    project_set_base(p, 0, 3, KP_PAN, -20);
    CHECK(p->ks[0][3].p[KP_PAN - PID_DRUM] == -20);

    /* kit slots: two KIT tracks at most */
    CHECK(project_set_engine(p, 4, ENG_KIT) == 0 && p->trk[4].kit == 1u);
    CHECK(project_set_engine(p, 5, ENG_KIT) == -1 && p->trk[5].engine == ENG_STRINGS);
    CHECK(project_set_engine(p, 4, ENG_VA) == 0 && p->trk[4].kit == KIT_NONE);
    CHECK(project_set_engine(p, 5, ENG_KIT) == 0 && p->trk[5].kit == 1u);
    CHECK(project_valid(p));
    p->trk[5].kit = 0;                                 /* two tracks on one slot: not a valid project */
    CHECK(!project_valid(p));
    p->trk[5].kit = 1;

    /* in-key */
    CHECK(scale_snap(SCALE_OFF, 0, 61) == 61);
    CHECK(scale_snap(SCALE_MAJOR, 0, 61) == 60);       /* C# between C and D: down */
    CHECK(scale_snap(SCALE_MAJOR, 2, 61) == 61);       /* D major has C# */
    CHECK(scale_snap(SCALE_MINPENTA, 9, 62) == 62 && scale_snap(SCALE_MINPENTA, 9, 61) == 60);
    CHECK(scale_move(SCALE_MAJOR, 0, 60, 2) == 64 && scale_move(SCALE_MAJOR, 0, 60, -1) == 59);
    CHECK(scale_move(SCALE_OFF, 0, 60, 2) == 62 && scale_move(SCALE_MAJOR, 0, 127, 5) == 127);

    /* the bank: entries move as one grows or shrinks; no room = no change */
    CHECK(project_bank_used(p) == GROOVE_PATTERNS * PATTERN_PACK_EMPTY);
    for (i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)i;
    b = project_bank_get(p, 5, &len);
    CHECK(len == PATTERN_PACK_EMPTY && b[0] == 'G');
    CHECK(project_bank_put(p, 3, data, 300) == 0);
    b = project_bank_get(p, 3, &len);
    CHECK(len == 300u && b[299] == (uint8_t)299);
    b = project_bank_get(p, 4, &len);
    CHECK(len == PATTERN_PACK_EMPTY && b[0] == 'G' && b[1] == 'P');
    CHECK(project_bank_put(p, 3, data, 10) == 0);
    b = project_bank_get(p, 15, &len);
    CHECK(len == PATTERN_PACK_EMPTY && b[0] == 'G');
    CHECK(project_bank_put(p, 3, data, GROOVE_BANK_BYTES) == -1);
    CHECK(p->bank_len[3] == 10u);
}
