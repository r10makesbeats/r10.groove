/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* An old project keeps its releases (0.5.0, core.c rel_migrate; docs/DESIGN.md § Per-track voice chain). The
 * struck and plucked engines' own release knobs went and the amp REL is their release; a project from before
 * (v19_project.h, written by 19519a3's own code) loads with each track's REL set to the one that plays the release
 * it had, the freed knob at the new one's default, its locks on the old knob moved to REL, an LFO on it sent to REL.
 *
 * Measured as it plays (relmig_play.h, the same code that made the file's levels in the old tree): each pattern,
 * each of the five tracks alone, its level in 23 ms windows. While the notes are held nothing changed: the same to
 * 0.05 dB. After each note-off (to the next note or the bar's end) the release's energy within 0.5 dB of the old
 * one's: a release is heard as its length and its weight, and 0.5 dB of energy is about 12 % of an exponential
 * tail's length (at 6 dB a doubling), under what a listener tells apart between two plays of a damped note; not the
 * same samples (the damper and the chain's envelope share the release in other proportions now: a residual
 * against the old samples would measure that, not the release). The first 100 ms after the key (the stop itself)
 * within 1.5 dB, the length to 40 dB under the note-off's window within two windows (46 ms). */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "voice/chain.h"
#include "engines/bass.h"
#include "engines/keys.h"
#include "engines/piano.h"
#include "engines/mallets.h"
#include "engines/strings.h"
#include "relmig_play.h"
#include "v19_project.h"

static double pw(float db) { return pow(10.0, (double)db / 10.0); }

/* the windows [a, b): their energy, dB */
static double sum_db(const float *v, uint32_t a, uint32_t b)
{
    double e = 0.0;
    uint32_t w;
    for (w = a; w < b; w++)
        e += pw(v[w]);
    return 10.0 * log10(e + 1e-20);
}

/* the windows from a until the level is 40 dB under window a's (b: none) */
static uint32_t len40(const float *v, uint32_t a, uint32_t b)
{
    uint32_t w;
    for (w = a; w < b; w++)
        if (v[w] < v[a] - 40.0f)
            return w - a;
    return b - a;
}

void test_relmig(void)
{
    static float now[RM_NWIN];
    static const char *const NAME[RM_TRACKS] = {"BASS", "KEYS", "PIANO", "STRINGS", "MALLETS"};
    /* each note's held windows and its release: the note-off falls in window 21 (step 5, 0.5 s) and 53 (A2's
     * second note, 1.25 s); A2's second note starts in window 43 (1.0 s) */
    static const uint8_t SEG[3][2][3] = {{{0, 21, 88}, {0, 0, 0}}, {{0, 21, 43}, {43, 53, 88}}, {{0, 21, 88}, {0, 0, 0}}};
    const int16_t *v;
    uint32_t i, k, s, w, worst_i = 0, worst_k = 0;
    double worst = 0.0;
    /* the load: the note to carry the releases, then each track's values carried */
    fx_reset();
    CHECK(V19_PROJECT[4] == 19u && projfile_read(&F_prj, V19_PROJECT, V19_PROJECT_BYTES) == 0);
    CHECK(F_prj.version == PROJECT_VERSION && F_prj.chain.mig == (PRJ_MIG_REL | PRJ_MIG_RETIRED));
    core_reload(&F_core);
    CHECK(!F_prj.chain.mig && F_core.rel_moved >= 6u && !F_core.rel_dropped);
    v = F_prj.trk[1].p;               /* A1's sounds: BASS's RELEASE 298 ms under REL 517 ms */
    CHECK(F_prj.pattern == 0u && v[PID_ENGINE + BASS_BODY] == BASS_PARAMS[BASS_BODY].def);
    CHECK(v[PID_AENV + CH_REL] > 80 && v[PID_LFO2 + CH_DEST] == PID_AENV + CH_REL);   /* (a longer REL: the mute is 0.47 x it) */
    CHECK(F_prj.trk[2].p[PID_ENGINE + KEYS_RING] == KEYS_PARAMS[KEYS_RING].def && F_prj.trk[2].p[PID_AENV + CH_REL] < 64);
    CHECK(F_prj.trk[3].p[PID_ENGINE + PNO_STRIKE] == PIANO_PARAMS[PNO_STRIKE].def);
    CHECK(F_prj.trk[9].p[PID_ENGINE + MAL_SPREAD] == MALLETS_PARAMS[MAL_SPREAD].def);
    printf("  relmig: A1's RELs now: BASS %d, KEYS %d, PIANO %d, STRINGS %d, MALLETS %d (were 80, 100, 64, 100, 90); "
           "%u locks moved\n", F_prj.trk[1].p[PID_AENV + CH_REL], F_prj.trk[2].p[PID_AENV + CH_REL],
           F_prj.trk[3].p[PID_AENV + CH_REL], F_prj.trk[5].p[PID_AENV + CH_REL], F_prj.trk[9].p[PID_AENV + CH_REL],
           (unsigned)F_core.rel_moved);
    /* A2's locks: none on the old knobs; REL where a release was locked */
    CHECK(core_pick_pattern(&F_core, 1) == 0);
    {
        const pattern_t *p = core_pat(&F_core);
        CHECK(pattern_lock_find(p, 1, 8, PID_ENGINE + BASS_BODY) < 0 && pattern_lock_find(p, 1, 8, PID_AENV + CH_REL) >= 0);
        CHECK(pattern_lock_find(p, 3, 8, PID_ENGINE + PNO_STRIKE) < 0 && pattern_lock_find(p, 3, 8, PID_AENV + CH_REL) >= 0);
        CHECK(pattern_lock_find(p, 9, 8, PID_ENGINE + MAL_SPREAD) < 0 && pattern_lock_find(p, 9, 8, PID_AENV + CH_REL) >= 0);
    }
    /* saved again, it is this version's and loads as it is (nothing to carry) */
    CHECK(core_pick_pattern(&F_core, 0) == 0 && core_commit(&F_core) == 0);
    {
        static project_t Q;
        uint32_t l = projfile_len(&F_prj);
        CHECK(projfile_read(&Q, (const uint8_t *)&F_prj, l) == 0 && !Q.chain.mig && !memcmp(&Q, &F_prj, l));
    }
    /* as it plays */
    for (i = 0; i < 3u; i++)
        for (k = 0; k < RM_TRACKS; k++) {
            const float *old = V19_LEVELS[i][k];
            rm_play(V19_PROJECT, V19_PROJECT_BYTES, i, k, now);
            for (s = 0; s < 2u && SEG[i][s][2]; s++) {
                uint32_t a = SEG[i][s][0], off = SEG[i][s][1], b = SEG[i][s][2];
                double held = 0.0, tail = sum_db(now, off, b) - sum_db(old, off, b);
                double stop = sum_db(now, off, off + 5u) - sum_db(old, off, off + 5u);
                int32_t dl = (int32_t)len40(now, off, b) - (int32_t)len40(old, off, b);
                for (w = a; w < off; w++)
                    held = fmax(held, fabs((double)now[w] - (double)old[w]));
                printf("  relmig: A%u %-7s note %u: held %.3f dB, release energy %+.2f dB, its first 100 ms %+.2f dB, "
                       "-40 dB %+d windows\n", (unsigned)i + 1u, NAME[k], (unsigned)s + 1u, held, tail, stop, (int)dl);
                CHECK(held < 0.05);
                CHECK(fabs(tail) < 0.5 && fabs(stop) < 1.5 && dl >= -2 && dl <= 2);
                if (fabs(tail) > worst)
                    worst = fabs(tail), worst_i = i, worst_k = k;
            }
        }
    printf("  relmig: the largest release energy difference %.2f dB (A%u %s)\n", worst, (unsigned)worst_i + 1u,
           NAME[worst_k]);
    fx_reset();
}
