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
    /* tracks 9-12 (2026-12-01): ORGAN MALLETS TEXTURE, MIDI on channel 12; the mix's headroom */
    CHECK(p->trk[8].engine == ENG_ORGAN && p->trk[9].engine == ENG_MALLETS && p->trk[10].engine == ENG_TEXTURE);
    CHECK(p->trk[11].engine == ENG_MIDI && p->trk[11].route == ROUTE_MIDI && p->trk[11].chan == 11u);
    CHECK(p->trk[9].p[PID_VOL] == 62 && p->live[11].gate == LIVE_GATE_DEFAULT && !p->trk[11].kit22);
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
    /* SIZE 22: both slots, sounds 12-22 the other slot's (section B); no second KIT meanwhile */
    CHECK(project_set_kit_size(p, 0, 22) == -1);       /* (slot 1 is track 6's) */
    CHECK(project_set_engine(p, 5, ENG_VA) == 0 && project_set_kit_size(p, 0, 22) == 0 && project_valid(p));
    CHECK(project_lanes(p, 0) == 22u && project_kit_used(p) == 3u && project_set_engine(p, 5, ENG_KIT) == -1);
    CHECK(project_track_lane(p, 0, 11) == GROOVE_TRACKS + 11u && project_track_lane(p, 0, 21) == GROOVE_TRACKS + 21u);
    CHECK(project_lane_track(p, GROOVE_TRACKS + 19) == 0u && project_lane_sound(p, GROOVE_TRACKS + 19) == 19u);
    project_set_base(p, 0, 19, KP_LEVEL, 77);          /* sound 20: kit slot 2's ninth */
    CHECK(p->ks[1][8].p[KP_LEVEL - PID_DRUM] == 77 && project_base(p, 0, 19, KP_LEVEL) == 77);
    CHECK(project_lane_base(p, 0, GROOVE_TRACKS + 19, KP_LEVEL) == 77);
    p->trk[3].kit = 1, p->trk[3].engine = ENG_KIT;     /* a KIT on the 22's second slot: not a valid project */
    CHECK(!project_valid(p));
    p->trk[3].kit = KIT_NONE, p->trk[3].engine = ENG_VA;
    CHECK(project_set_kit_size(p, 0, 11) == 0 && project_lanes(p, 0) == 11u && project_kit_used(p) == 1u);
    /* a 22 kit on slot 2 (slot 1 freed): its section B is slot 1's, the lanes wrap round */
    CHECK(project_set_engine(p, 0, ENG_VA) == 0 && project_set_engine(p, 5, ENG_KIT) == 0 && p->trk[5].kit == 0u);
    CHECK(project_set_engine(p, 6, ENG_KIT) == 0 && p->trk[6].kit == 1u && project_set_engine(p, 5, ENG_VA) == 0);
    CHECK(project_set_kit_size(p, 6, 22) == 0 && project_track_lane(p, 6, 0) == GROOVE_TRACKS + 11u);
    CHECK(project_track_lane(p, 6, 11) == GROOVE_TRACKS && project_lane_sound(p, GROOVE_TRACKS + 2) == 13u);
    CHECK(project_lane_track(p, GROOVE_TRACKS) == 6u && project_valid(p));
    project_defaults(p);
    fx_reset();
    /* pattern names: A1 .. D16 */
    {
        char t[4];
        project_pattern_name(0, t);
        CHECK(t[0] == 'A' && t[1] == '1' && !t[2]);
        project_pattern_name(63, t);
        CHECK(t[0] == 'D' && t[1] == '1' && t[2] == '6' && !t[3]);
        project_pattern_name(16, t);
        CHECK(t[0] == 'B' && t[1] == '1' && !t[2]);
    }

    /* in-key */
    CHECK(scale_snap(SCALE_OFF, 0, 61) == 61);
    CHECK(scale_snap(SCALE_MAJOR, 0, 61) == 60);       /* C# between C and D: down */
    CHECK(scale_snap(SCALE_MAJOR, 2, 61) == 61);       /* D major has C# */
    CHECK(scale_snap(SCALE_MINPENTA, 9, 62) == 62 && scale_snap(SCALE_MINPENTA, 9, 61) == 60);
    CHECK(scale_move(SCALE_MAJOR, 0, 60, 2) == 64 && scale_move(SCALE_MAJOR, 0, 60, -1) == 59);
    CHECK(scale_move(SCALE_OFF, 0, 60, 2) == 62 && scale_move(SCALE_MAJOR, 0, 127, 5) == 127);

    /* the bank: entries move as one grows or shrinks; no room = no change. A new project's patterns are 0 bytes
     * (empty: pattern_unpack's), the starter's pattern 1 its packed bytes */
    CHECK(project_bank_used(p) == p->bank_len[0] && p->bank_len[1] == 0u && p->bank_len[GROOVE_PATTERNS - 1u] == 0u);
    for (i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)i;
    b = project_bank_get(p, 5, &len);
    CHECK(len == 0u && b);
    CHECK(project_bank_put(p, 3, data, 300) == 0);
    b = project_bank_get(p, 3, &len);
    CHECK(len == 300u && b[299] == (uint8_t)299);
    CHECK(project_bank_put(p, 4, data, PATTERN_PACK_EMPTY) == 0);
    pattern_pack_empty(data);
    CHECK(project_bank_put(p, 63, data, PATTERN_PACK_EMPTY) == 0);   /* (the last of the 64) */
    b = project_bank_get(p, 63, &len);
    CHECK(len == PATTERN_PACK_EMPTY && b[0] == 'G' && b[1] == 'P');
    CHECK(project_bank_put(p, 3, data, 10) == 0);
    b = project_bank_get(p, 63, &len);
    CHECK(len == PATTERN_PACK_EMPTY && b[0] == 'G');
    CHECK(project_bank_put(p, 3, data, GROOVE_BANK_BYTES) == -1);
    CHECK(p->bank_len[3] == 10u);
}
