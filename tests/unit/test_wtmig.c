/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* A project from before 0.5.2 with WAVETABLE tracks (engine id 14, retired: docs/DESIGN.md § Engines, § Projects)
 * loads on VA (core.c old_migrate, seq/project.h project_retired). v20_project.h was written by 0.5.1's own code:
 * each such track is VA at VA's defaults (two saws) but OCT, which carries; its level, pan, sends, envelope, filter,
 * insert and steps stay; its locks on the old engine's knobs go (OCT's to VA's OCT); an LFO on one of them turns OFF
 * (on OCT: VA's OCT); a lock on a track that was never on it stays, though its id is one the old engine used. Saved
 * again it is this version's and loads as it is; it plays. */
#include <math.h>
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "voice/chain.h"
#include "engines/va.h"
#include "fx/fx.h"
#include "seq/udefs.h"
#include "store/projfile.h"
#include "v20_project.h"

static int32_t lockv(const pattern_t *p, uint32_t lane, uint32_t step, uint32_t id)
{
    int i = pattern_lock_find(p, lane, step, id);
    return i < 0 ? -999 : lock_value(p->lock[i]);
}

/* track t at VA's defaults but OCT (oct) */
static int va_fresh(const project_t *p, uint32_t t, int32_t oct)
{
    uint32_t k;
    if (p->trk[t].engine != ENG_VA || p->trk[t].kit != KIT_NONE)
        return 0;
    for (k = 0; k < VA_NPARAMS; k++)
        if (p->trk[t].p[PID_ENGINE + k] != (k == VA_OCT ? oct : VA_PARAMS[k].def))
            return 0;
    for (k = VA_NPARAMS; k < 16u; k++)
        if (p->trk[t].p[PID_ENGINE + k])
            return 0;
    return 1;
}

void test_wtmig(void)
{
    const pattern_t *p;
    const int16_t *v;
    uint32_t i;
    float peak = 0.0f;
    static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
    CHECK(ENG_RETIRED14 == 14 && ENG_COUNT == 18 && ENG_LISTED == 17u && !ENG_TAKES(14) && ENG_TAKES(ENG_HORN));
    fx_reset();
    CHECK(V20_PROJECT[4] == 20u && projfile_read(&F_prj, V20_PROJECT, V20_PROJECT_BYTES) == 0);
    CHECK(F_prj.version == PROJECT_VERSION && F_prj.chain.mig == PRJ_MIG_RETIRED);
    CHECK(F_prj.trk[3].engine == ENG_RETIRED14 && F_prj.trk[3].p[PID_ENGINE + 1] == -1);   /* (kept for the move) */
    core_reload(&F_core);
    CHECK(!F_prj.chain.mig && F_prj.pattern == 0u);
    /* A1: both tracks on VA; track 4's own values kept, its OCT carried, its LFOs */
    v = F_prj.trk[3].p;
    CHECK(va_fresh(&F_prj, 3, -1) && va_fresh(&F_prj, 8, 0));
    CHECK(v[PID_VOL] == 90 && v[PID_PAN] == -20 && v[PID_SEND_B] == 40 && v[PID_AENV + CH_ATK] == 60
          && v[PID_AENV + CH_REL] == 85 && v[PID_FILTER] == 70 && v[PID_INS1] == FX_CHORUS);
    CHECK(v[PID_LFO1 + CH_DEST] == -1 && v[PID_LFO1 + CH_DEPTH] == 40 && v[PID_LFO2 + CH_DEST] == PID_ENGINE + VA_OCT
          && v[PID_LFO3 + CH_DEST] == PID_PAN);
    p = core_pat(&F_core);
    CHECK((pattern_step_c(p, 3, 0)->flags & SF_TRIG) && (pattern_step_c(p, 3, 8)->flags & SF_TRIG)
          && (pattern_step_c(p, 8, 4)->flags & SF_TRIG));
    CHECK(pattern_notes((pattern_t *)p, 3, 8)[0] == 67u);
    CHECK(lockv(p, 3, 0, PID_ENGINE + 2) == -999 && lockv(p, 3, 0, PID_ENGINE + VA_OCT) == 1
          && lockv(p, 3, 8, PID_FILTER) == 40 && lockv(p, 8, 4, PID_ENGINE + 7) == -999);
    /* A2: track 4 was VA there: its MIX lock stays; track 9 moved, its LEVEL lock stays */
    CHECK(core_pick_pattern(&F_core, 1) == 0);
    p = core_pat(&F_core);
    CHECK(F_prj.trk[3].engine == ENG_VA && va_fresh(&F_prj, 8, 1));
    CHECK(lockv(p, 3, 0, PID_ENGINE + VA_MIX) == 90 && lockv(p, 8, 0, PID_ENGINE + 2) == -999
          && lockv(p, 8, 0, PID_VOL) == 70 && (pattern_step_c(p, 8, 0)->flags & SF_TRIG));
    /* saved again: this version's, nothing to move */
    CHECK(core_pick_pattern(&F_core, 0) == 0 && core_commit(&F_core) == 0);
    {
        static project_t Q;
        uint32_t l = projfile_len(&F_prj);
        CHECK(projfile_read(&Q, (const uint8_t *)&F_prj, l) == 0 && !Q.chain.mig && !memcmp(&Q, &F_prj, l));
    }
    /* it plays: A1's first note on track 4 */
    fx_play();
    for (i = 0; i < 40u; i++) {
        uint32_t k;
        core_render(&F_core, L, R, GROOVE_BLOCK);
        for (k = 0; k < GROOVE_BLOCK; k++)
            peak = fmaxf(peak, fmaxf(fabsf(L[k]), fabsf(R[k])));
    }
    CHECK(peak > 0.01f && peak < 2.0f);
    /* the safety nets: the retired id is refused as an engine, read as VA from a set, and a player's defaults
     * record that names it means VA */
    CHECK(project_set_engine(&F_prj, 4, ENG_RETIRED14) == -1 && F_prj.trk[4].engine != ENG_RETIRED14);
    {
        static project_t W;
        W = F_prj;
        W.trk[6].engine = ENG_RETIRED14;
        W.trk[6].kit = KIT_NONE, W.trk[6].kit22 = 0;
        CHECK(project_retired(&W) == 1u << 6 && W.trk[6].engine == ENG_VA && !project_retired(&W));
    }
    {
        uint8_t r[UDEFS_BYTES];
        udefs_stock(r);
        r[UD_ENG + 4] = ENG_RETIRED14;
        CHECK(udefs_fix(r) == 1 && r[UD_ENG + 4] == ENG_VA);
    }
    printf("  wtmig: two WAVETABLE tracks to VA; A1's peak %.2f\n", (double)peak);
    fx_reset();
}
