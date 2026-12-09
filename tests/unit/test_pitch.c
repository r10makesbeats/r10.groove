/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The track's tuning and the LFO destinations (docs/DESIGN.md § Parameters, § Per-track voice chain, § Tracks): PITCH
 * and FINE through the pool (a held note's measured pitch), an LFO on PITCH making a vibrato on KEYS (the bug: an
 * LFO left on a drum's PITCH id by an engine change moved nothing), the DEST list each engine offers, an engine or
 * insert change remapping DESTs and locks by name (in the bank's patterns too), and a MIDI track's transposition and
 * pitch bend. tests/unit/test_rate.c holds every engine's own response to the tuning at 44 / 22 / 11 kHz. */
#include <math.h>
#include <string.h>
#include "t.h"

#pragma GCC diagnostic ignored "-Wdouble-promotion"   /* (host-only double maths: the measurements) */
#pragma GCC diagnostic ignored "-Wfloat-conversion"
#include "fixture.h"
#include "voice/chain.h"
#include "engines/bass.h"
#include "engines/keys.h"
#include "engines/kit.h"
#include "engines/va.h"
#include "engines/mallets.h"
#include "engines/strings.h"
#include "plat.h"

#define PCAP 48000u
static float grv_pb[PCAP];

static void pset(uint32_t t, uint32_t pid, int32_t v) { project_set_base(&F_prj, t, 0, pid, v); }

/* track t's buffer (its voices) for blocks, from *pos on */
static void prun(uint32_t t, uint32_t blocks, uint32_t *pos)
{
    static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
    uint32_t b, i;
    for (b = 0; b < blocks; b++) {
        core_render(&F_core, L, R, GROOVE_BLOCK);
        for (i = 0; i < GROOVE_BLOCK && *pos < PCAP; i++)
            grv_pb[(*pos)++] = F_core.mix.buf->trk[t][i];
    }
}

/* the period (frames) nearest p0 over [at, at + w) by normalised autocorrelation, lags 0.9..1.1 p0, interpolated */
static double pperiod(uint32_t at, uint32_t w, double p0)
{
    int32_t lo = (int32_t)(p0 * 0.9), hi = (int32_t)(p0 * 1.1) + 1, L, best = lo;
    double r[256], rb = -2.0;
    for (L = lo; L <= hi && L - lo < 256; L++) {
        double s = 0.0, e0 = 1e-30, e1 = 1e-30;
        uint32_t i;
        for (i = at; i < at + w; i++) {
            s += (double)grv_pb[i] * grv_pb[i + (uint32_t)L];
            e0 += (double)grv_pb[i] * grv_pb[i];
            e1 += (double)grv_pb[i + (uint32_t)L] * grv_pb[i + (uint32_t)L];
        }
        r[L - lo] = s / sqrt(e0 * e1);
        if (r[L - lo] > rb)
            rb = r[L - lo], best = L;
    }
    if (best > lo && best < hi) {
        double a = r[best - 1 - lo], b = r[best - lo], c = r[best + 1 - lo], d = a - 2.0 * b + c;
        return (double)best + (d < 0.0 ? 0.5 * (a - c) / d : 0.0);
    }
    return (double)best;
}

static double semis(double hz, double ref) { return 12.0 * log2(hz / ref); }

/* a held note on track t (lane t), its pitch's lowest and highest over 10 ms windows from 0.1 s to the end, in
 * semitones from f0 */
static void held_swing(uint32_t t, uint32_t note, double f0, double *lo, double *hi, double *mean)
{
    uint32_t pos = 0, at, n = 0;
    double p0 = (double)GROOVE_SR / f0, s = 0.0;
    seq_live(&F_core.seq, t, t, note, 110);
    prun(t, 140, &pos);               /* 0.81 s */
    *lo = 1e9, *hi = -1e9;
    for (at = 4410u; at + 441u + (uint32_t)(p0 * 1.2) < pos; at += 441u) {
        double x = semis((double)GROOVE_SR / pperiod(at, 441u + (uint32_t)p0, p0), f0);
        *lo = x < *lo ? x : *lo;
        *hi = x > *hi ? x : *hi;
        s += x, n++;
    }
    *mean = n ? s / n : 0.0;
    seq_live(&F_core.seq, t, t, note, 0);
}

static int has(const uint8_t *ids, uint32_t n, uint32_t id)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (ids[i] == id)
            return 1;
    return 0;
}

static int32_t lock_at(const pattern_t *p, uint32_t lane, uint32_t step, uint32_t pid)
{
    int i = pattern_lock_find(p, lane, step, pid);
    return i < 0 ? -9999 : lock_value(p->lock[i]);
}

static void tuning(void)
{
    double lo, hi, mean, f0 = 440.0 * pow(2.0, (57.0 - 69.0) / 12.0);
    /* PITCH +3, FINE -50 on the KEYS track (track 3): a held A3 sounds 2.5 semitones up */
    fx_reset();
    pset(2, PID_ENGINE + KEYS_TREM, 0);
    pset(2, PID_PITCH, 3);
    pset(2, PID_FINE, -50);
    held_swing(2, 57, f0 * pow(2.0, 2.5 / 12.0), &lo, &hi, &mean);   /* (measured from the expected pitch) */
    printf("  pitch: KEYS PITCH +3 FINE -50: %+.3f semitones (%.3f .. %.3f)\n", 2.5 + mean, 2.5 + lo, 2.5 + hi);
    CHECK(fabs(mean) < 0.02 && hi - lo < 0.02);
    /* the original bug: an LFO on PITCH on KEYS is a vibrato. DEPTH 1 (of PITCH's 48 semitones: +-0.48), 5 Hz */
    fx_reset();
    pset(2, PID_ENGINE + KEYS_TREM, 0);
    pset(2, PID_LFO1 + CH_DEST, PID_PITCH);
    pset(2, PID_LFO1 + CH_RATE, 87);
    pset(2, PID_LFO1 + CH_DEPTH, 1);
    held_swing(2, 57, f0, &lo, &hi, &mean);
    printf("  pitch: KEYS LFO 1 on PITCH, DEPTH 1: vibrato %+.3f .. %+.3f semitones\n", lo, hi);
    CHECK(hi > 0.40 && hi < 0.52 && lo < -0.40 && lo > -0.52 && fabs(mean) < 0.12);
    /* .. and on FINE, DEPTH 10: +-20 cents */
    pset(2, PID_LFO1 + CH_DEST, PID_FINE);
    pset(2, PID_LFO1 + CH_DEPTH, 10);
    held_swing(2, 57, f0, &lo, &hi, &mean);
    printf("  pitch: KEYS LFO 1 on FINE, DEPTH 10: vibrato %+.3f .. %+.3f semitones\n", lo, hi);
    CHECK(hi > 0.16 && hi < 0.23 && lo < -0.16 && lo > -0.23);
    /* the hook's skip (voice/pool.c eng_gen) runs again when PITCH moves (a knob turn under a held note) */
    fx_reset();
    pset(2, PID_ENGINE + KEYS_TREM, 0);
    {
        uint32_t pos = 0;
        double p0 = (double)GROOVE_SR / f0, a, b;
        seq_live(&F_core.seq, 2, 2, 57, 110);
        prun(2, 40, &pos);
        pset(2, PID_PITCH, 2);
        prun(2, 40, &pos);
        a = semis((double)GROOVE_SR / pperiod(6000u, 2000u, p0), f0);
        b = semis((double)GROOVE_SR / pperiod(pos - 3000u, 2000u, p0 / 1.12), f0);
        printf("  pitch: KEYS PITCH 0 -> +2 under a held note: %+.3f then %+.3f\n", a, b);
        CHECK(fabs(a) < 0.02 && fabs(b - 2.0) < 0.02);
    }
}

/* r10's case: a KIT track with an LFO on a drum's PITCH, switched to KEYS: the LFO moves to the track's PITCH (by
 * name) and the held note has its vibrato */
static void kit_to_keys(void)
{
    double lo, hi, mean, f0 = 440.0 * pow(2.0, (57.0 - 69.0) / 12.0);
    const param_def_t *d;
    param_sel_t sel;
    fx_reset();
    sel = project_sel(&F_prj, 0, 0);
    d = params_def(&sel, PID_DRUM + 2);
    CHECK(d && !strcmp(d->name, "PITCH"));   /* (sound 1, the kick: its sweep's PITCH) */
    pset(0, PID_LFO1 + CH_DEST, PID_DRUM + 2);
    pset(0, PID_LFO1 + CH_RATE, 87);
    pset(0, PID_LFO1 + CH_DEPTH, 1);
    pset(0, PID_LFO2 + CH_DEST, PID_DRUM + 6);   /* the kick's HOLD: KEYS has none: OFF */
    CHECK(core_set_engine(&F_core, 0, ENG_KEYS) == 0);
    CHECK(F_prj.trk[0].p[PID_LFO1 + CH_DEST] == PID_PITCH && F_prj.trk[0].p[PID_LFO2 + CH_DEST] == -1);
    CHECK(F_prj.trk[0].p[PID_LFO3 + CH_DEST] == PID_PAN);   /* (the mixer's: kept) */
    pset(0, PID_ENGINE + KEYS_TREM, 0);
    held_swing(0, 57, f0, &lo, &hi, &mean);
    printf("  pitch: KIT -> KEYS, the drum PITCH LFO now on PITCH: vibrato %+.3f .. %+.3f semitones\n", lo, hi);
    CHECK(hi > 0.40 && lo < -0.40);
    /* and the pool never applies a DRUM id on a track that is no KIT (a stale one moves nothing, as before) */
    pset(0, PID_LFO1 + CH_DEST, PID_DRUM + 2);
    held_swing(0, 57, f0, &lo, &hi, &mean);
    CHECK(hi - lo < 0.02 && !F_core.vp.mod[0][0].on);
}

/* PITCH ENV (0.3.13, chain.h CH_PE_*; pool.c penv_*): AMOUNT 0 is off to the bit whatever the other three say; +12
 * with no ATTACK starts the note an octave up and lands on its pitch after DECAY; an ATTACK rises to AMOUNT first; a
 * kit voice has none; a lock is the note's; a remap never lands an engine's DECAY on it; old projects' zeros stay */
static void penv_take(uint32_t t, uint32_t note, uint32_t blocks, float *out)
{
    uint32_t pos = 0;
    seq_live(&F_core.seq, t, t, note, 110);
    prun(t, blocks, &pos);
    seq_live(&F_core.seq, t, t, note, 0);
    memcpy(out, grv_pb, pos * sizeof (float));
}

static double penv_semis(uint32_t at, uint32_t w, double f0, double guess)
{
    double p0 = (double)GROOVE_SR / (f0 * pow(2.0, guess / 12.0));
    return semis((double)GROOVE_SR / pperiod(at, w + (uint32_t)p0, p0), f0);
}

static void pitch_env(void)
{
    static float ref[PCAP], got[PCAP];
    static const uint8_t ENGS[5] = {ENG_KEYS, ENG_VA, ENG_BASS, ENG_FM2, ENG_STRINGS};
    double f0 = 440.0 * pow(2.0, (57.0 - 69.0) / 12.0), a, b, c;
    uint32_t e, i, pos, same;
    /* AMOUNT 0: the same samples as with every PITCH ENV value 0 (what a project from before 0.3.13 holds), on
     * five engines, the other three knobs anywhere */
    for (e = 0; e < 5u; e++) {
        fx_reset();
        CHECK(core_set_engine(&F_core, 2, ENGS[e]) == 0);
        for (i = 0; i < 4u; i++)
            pset(2, PID_PENV + i, 0);
        penv_take(2, 57, 60, ref);
        fx_reset();
        CHECK(core_set_engine(&F_core, 2, ENGS[e]) == 0);
        CHECK(F_prj.trk[2].p[PID_PENV] == 0 && F_prj.trk[2].p[PID_PENV + 1] == 0
              && F_prj.trk[2].p[PID_PENV + 2] == 0 && F_prj.trk[2].p[PID_PENV + 3] == 50);   /* (a new track's) */
        pset(2, PID_PENV + 1, 90), pset(2, PID_PENV + 2, 40), pset(2, PID_PENV + 3, -77);
        penv_take(2, 57, 60, got);
        for (same = 1, i = 0; i < 60u * GROOVE_BLOCK; i++)
            same &= memcmp(&ref[i], &got[i], sizeof (float)) == 0;
        CHECK(same);
        for (i = 0; i < GROOVE_VOICES; i++)
            CHECK(F_core.vp.v[i].pe_amt == 0.0f);
    }
    /* +12, no ATTACK, DECAY 700 ms straight (CURVE 0) on KEYS: an octave up at the start, half way down half way
     * through, on the note after it */
    fx_reset();
    pset(2, PID_ENGINE + KEYS_TREM, 0);
    pset(2, PID_PENV, 12), pset(2, PID_PENV + 1, 0), pset(2, PID_PENV + 2, 20), pset(2, PID_PENV + 3, 0);
    CHECK(params_phys(&CH_TRACK[CH_PE_DEC], 20) > 690.0f && params_phys(&CH_TRACK[CH_PE_DEC], 20) < 720.0f);
    pos = 0;
    seq_live(&F_core.seq, 2, 2, 57, 110);
    prun(2, 180, &pos);               /* 1.04 s */
    seq_live(&F_core.seq, 2, 2, 57, 0);
    a = penv_semis(441u, 441u, f0, 11.7);              /* 10..20 ms: 12 x (1 - 15 / 703) = 11.74 */
    b = penv_semis(15000u, 882u, f0, 6.0);             /* 340..360 ms: 12 x (1 - 350 / 703) = 6.03 */
    c = penv_semis(36000u, 4000u, f0, 0.0);            /* past its end */
    printf("  pitch: PITCH ENV +12, DECAY 703 ms straight on KEYS: %+.2f at 15 ms, %+.2f at 350 ms, %+.3f after\n", a, b, c);
    CHECK(a > 11.3 && a < 12.01 && b > 5.6 && b < 6.5 && fabs(c) < 0.02);
    for (i = 0; i < GROOVE_VOICES; i++)
        CHECK(F_core.vp.v[i].pe_amt == 0.0f);          /* (over: off again, the hook's skip back) */
    /* the default DECAY (147 ms) and CURVE (+50: fast, then slow): most of the way down in a third of the time */
    fx_reset();
    pset(2, PID_ENGINE + KEYS_TREM, 0);
    pset(2, PID_PENV, 12);
    pos = 0;
    seq_live(&F_core.seq, 2, 2, 57, 110);
    prun(2, 100, &pos);
    seq_live(&F_core.seq, 2, 2, 57, 0);
    b = penv_semis(1764u, 882u, f0, 1.2);              /* 40..60 ms */
    c = penv_semis(13230u, 4000u, f0, 0.0);            /* from 300 ms */
    printf("  pitch: PITCH ENV +12 at its defaults: %+.2f at 50 ms, %+.3f after 300 ms\n", b, c);
    CHECK(b > 0.3 && b < 3.0 && fabs(c) < 0.02);
    /* -12 with an ATTACK (raw 76: 186 ms) and a straight curve on VA: on the note at first, an octave down at the
     * attack's end, back after the decay */
    fx_reset();
    pset(3, PID_PENV, -12), pset(3, PID_PENV + 1, 76), pset(3, PID_PENV + 2, 0), pset(3, PID_PENV + 3, 0);
    pos = 0;
    seq_live(&F_core.seq, 3, 3, 57, 110);
    prun(3, 140, &pos);
    seq_live(&F_core.seq, 3, 3, 57, 0);
    a = penv_semis(220u, 441u, f0, -0.5);              /* 5..15 ms of 186: -0.65 */
    b = penv_semis((uint32_t)(0.186f * GROOVE_SR) - 220u, 441u, f0, -12.0);
    c = penv_semis(22000u, 4000u, f0, 0.0);
    printf("  pitch: PITCH ENV -12, ATTACK %.0f ms on VA: %+.2f at 10 ms, %+.2f at its end, %+.3f after\n",
           params_phys(&CH_TRACK[CH_PE_ATK], 76), a, b, c);
    CHECK(a < -0.2 && a > -1.3 && b < -11.0 && b > -12.01 && fabs(c) < 0.02);
    /* a KIT's voices have none: the same hit with AMOUNT left at 24 on the track (an engine change leaves it) */
    fx_reset();
    kit_seed_reset();
    pos = 0;
    seq_live(&F_core.seq, 0, GROOVE_TRACKS, 0, 110);
    prun(0, 30, &pos);
    memcpy(ref, grv_pb, sizeof ref);
    fx_reset();
    kit_seed_reset();
    pset(0, PID_PENV, 24);
    pos = 0;
    seq_live(&F_core.seq, 0, GROOVE_TRACKS, 0, 110);
    prun(0, 30, &pos);
    for (same = 1, a = 0.0, i = 0; i < 30u * GROOVE_BLOCK; i++) {
        same &= memcmp(&ref[i], &grv_pb[i], sizeof (float)) == 0;
        a += fabs(ref[i]);
    }
    CHECK(same && a > 1.0);
    /* a lock is the note's: step 1 of the KEYS track with AMOUNT locked to +12 keeps its fall past the step */
    fx_reset();
    pset(2, PID_ENGINE + KEYS_TREM, 0);
    pset(2, PID_PENV + 2, 20), pset(2, PID_PENV + 3, 0);
    fx_trig(2, 0, 110);
    fx_pat()->note[2][0][0] = 57;
    pattern_step(fx_pat(), 2, 0)->len = 60;
    CHECK(core_lock_set(&F_core, 2, 0, PID_PENV, 12) == 0);
    fx_play();
    pos = 0;
    prun(2, 110, &pos);
    b = penv_semis(15000u, 882u, f0, 6.0);             /* 345 ms in, the pattern on its third step */
    printf("  pitch: PITCH ENV AMOUNT locked +12 on step 1: %+.2f at 350 ms (step 3 playing)\n", b);
    CHECK(b > 5.5 && b < 6.6 && F_prj.trk[2].p[PID_PENV] == 0);
    fx_play();
    /* an engine change never lands a namesake's lock on PITCH ENV: BASS's DECAY, locked, goes with the engine to
     * FM2 (no DECAY) */
    fx_reset();
    {
        param_sel_t sel = project_sel(&F_prj, 1, 0);
        uint32_t id;
        for (id = PID_ENGINE; id < PID_ENGINE + 16u; id++)
            if (params_def(&sel, id) && !strcmp(params_def(&sel, id)->name, "DECAY"))
                break;
        CHECK(id < PID_ENGINE + 16u);
        fx_trig(1, 2, 100);
        CHECK(core_lock_set(&F_core, 1, 2, id, 50) == 0);
        CHECK(core_set_engine(&F_core, 1, ENG_FM2) == 0);
        CHECK(lock_at(fx_pat(), 1, 2, PID_PENV + 2) == -9999 && pattern_lock_count(fx_pat(), 1, -1) == 0u);
    }
    /* a project from before: its four zeros stay zeros through the load's clamp (nothing rewritten), and RESET ALL's
     * values are the defaults */
    fx_reset();
    for (i = 0; i < 4u; i++)
        F_prj.trk[3].p[PID_PENV + i] = 0;
    project_clamp(&F_prj);
    CHECK(!F_prj.trk[3].p[PID_PENV] && !F_prj.trk[3].p[PID_PENV + 1] && !F_prj.trk[3].p[PID_PENV + 2]
          && !F_prj.trk[3].p[PID_PENV + 3]);
    F_prj.trk[3].p[PID_PENV] = 99, F_prj.trk[3].p[PID_PENV + 2] = -100;
    project_clamp(&F_prj);
    CHECK(F_prj.trk[3].p[PID_PENV] == 48 && F_prj.trk[3].p[PID_PENV + 2] == -64);
    project_reset_sounds(&F_prj);
    CHECK(F_prj.trk[3].p[PID_PENV] == 0 && F_prj.trk[3].p[PID_PENV + 2] == 0 && F_prj.trk[3].p[PID_PENV + 3] == 50);
}

static void dest_lists(void)
{
    uint8_t ids[PID_COUNT];
    uint32_t e, n, i, id;
    fx_reset();
    for (e = 1; e < ENG_COUNT; e++) {
        param_sel_t sel;
        if (!ENG_TAKES(e))
            continue;                 /* (14: retired) */
        CHECK(core_set_engine(&F_core, 3, e) == 0);
        n = core_dests(&F_prj, 3, 0, ids);
        sel = project_sel(&F_prj, 3, 0);
        CHECK(n > 4u && ids[0] == PID_PITCH && ids[1] == PID_FINE && ids[2] == PID_RATE && ids[3] == PID_GRIT);
        for (i = 0; i < n; i++) {
            const param_def_t *d = params_def(&sel, ids[i]);
            CHECK(d && !(d->flags & PF_NOLOCK) && ids[i] < PID_DRUM);
            CHECK(core_dest_ok(&F_prj, 3, 0, ids[i]));
            CHECK(i < 4u || core_dest_group(ids[i]) >= core_dest_group(ids[i - 1u]));   /* grouped, in order */
        }
        for (id = 0; id < 16u; id++) {   /* every lockable engine parameter, and only the engine's own */
            const param_def_t *d = params_def(&sel, id);
            CHECK(has(ids, n, id) == (e != ENG_MIDI && d && !(d->flags & PF_NOLOCK)));
        }
        CHECK(has(ids, n, PID_FILTER + CH_CUTOFF) && has(ids, n, PID_VOL) && has(ids, n, PID_LFO2 + CH_RATE));
        CHECK(!has(ids, n, PID_LFO1 + CH_DEST) && !has(ids, n, PID_INS1 + 1));   /* (no insert: none of its ids) */
    }
    core_set_insert(&F_core, 3, 0, FX_SAT);
    n = core_dests(&F_prj, 3, 0, ids);
    CHECK(has(ids, n, PID_INS1 + 1) && !has(ids, n, PID_INS1) && !has(ids, n, PID_INS2 + 1));
    /* a KIT track: the selected sound's DRUM and KIT ids too (MODEL is no lock: not there) */
    n = core_dests(&F_prj, 0, 0, ids);
    CHECK(has(ids, n, PID_DRUM) && has(ids, n, PID_DRUM + 7) && has(ids, n, KP_LEVEL) && !has(ids, n, KP_MODEL));
    CHECK(!has(ids, n, PID_ENGINE) && ids[0] == PID_PITCH);
    CHECK(core_dest_group(PID_PITCH) == CD_TRACK && core_dest_group(PID_DRUM) == CD_DRUM && !strcmp(CORE_DEST_GROUPS[CD_MIX], "MIXER"));
}

static void remaps(void)
{
    pattern_t *p;
    const pattern_t *q;
    uint32_t len;
    int32_t tone, vtone;
    fx_reset();
    /* the BASS track (track 2): DESTs on DECAY, OCT, STYLE, CUTOFF; locks on TONE, STYLE, OCT, CUTOFF */
    pset(1, PID_LFO1 + CH_DEST, PID_ENGINE + BASS_DECAY);
    pset(1, PID_LFO2 + CH_DEST, PID_ENGINE + BASS_STYLE);
    pset(1, PID_LFO3 + CH_DEST, PID_FILTER + CH_CUTOFF);
    p = fx_pat();
    fx_trig(1, 0, 100);
    CHECK(core_lock_set(&F_core, 1, 0, PID_ENGINE + BASS_TONE, 127) == 0);
    CHECK(core_lock_set(&F_core, 1, 0, PID_ENGINE + BASS_STYLE, 2) == 0);
    CHECK(core_lock_set(&F_core, 1, 4, PID_ENGINE + BASS_OCT, -1) == 0);
    CHECK(core_lock_set(&F_core, 1, 4, PID_FILTER + CH_CUTOFF, 40) == 0);
    /* the same in pattern 3 (in the bank): pattern 1 committed, 3 picked, locked, 1 picked back */
    CHECK(core_pick_pattern(&F_core, 2) == 0);
    CHECK(core_lock_set(&F_core, 1, 7, PID_ENGINE + BASS_TONE, 0) == 0);
    CHECK(core_lock_set(&F_core, 1, 8, PID_ENGINE + BASS_GLIDE, 50) == 0);
    CHECK(core_pick_pattern(&F_core, 0) == 0);
    p = fx_pat();
    core_undo_mark(&F_core);
    CHECK(F_core.undo_len > 0u);
    CHECK(core_set_engine(&F_core, 1, ENG_KEYS) == 0);
    /* DECAY -> KEYS DECAY, STYLE -> OFF, CUTOFF kept */
    CHECK(F_prj.trk[1].p[PID_LFO1 + CH_DEST] == PID_ENGINE + KEYS_DECAY);
    CHECK(F_prj.trk[1].p[PID_LFO2 + CH_DEST] == -1 && F_prj.trk[1].p[PID_LFO3 + CH_DEST] == PID_FILTER + CH_CUTOFF);
    /* TONE (0..127) -> KEYS TONE (0..100) by its place; STYLE dropped; OCT -> OCT (the same range); CUTOFF kept */
    tone = lock_at(p, 1, 0, PID_ENGINE + KEYS_TONE);
    CHECK(tone == 100 && lock_at(p, 1, 0, PID_ENGINE + BASS_STYLE) == -9999 && pattern_lock_count(p, 1, 0) == 1u);
    CHECK(lock_at(p, 1, 4, PID_ENGINE + KEYS_OCT) == -1 && lock_at(p, 1, 4, PID_FILTER + CH_CUTOFF) == 40);
    CHECK(pattern_lock_count(p, 1, 4) == 2u && (pattern_step(p, 1, 0)->flags & SF_LOCKS));
    CHECK(F_core.undo_len == 0u);     /* (UNDO would bring the BASS ids back) */
    /* the bank's pattern 3 (0.4.0): it has its own sounds, the BASS still, and its locks where they were (until
     * 0.4.0 the engine was the project's and its locks moved to KEYS' ids too) */
    {
        static pattern_t tmp;
        const uint8_t *b = sset_bank_pattern(&F_prj, 2, &len);
        CHECK(pattern_unpack(&tmp, b, len) == 0);
        q = &tmp;
        vtone = lock_at(q, 1, 7, PID_ENGINE + BASS_TONE);
        CHECK(vtone == 0 && lock_at(q, 1, 8, PID_ENGINE + BASS_GLIDE) == 50 && pattern_lock_count(q, 1, -1) == 2u);
        CHECK((pattern_step_c(q, 1, 8)->flags & SF_LOCKS) && (pattern_step_c(q, 1, 7)->flags & SF_LOCKS));
        CHECK(core_pick_pattern(&F_core, 2) == 0 && F_prj.trk[1].engine == ENG_BASS);
        CHECK(core_pick_pattern(&F_core, 0) == 0 && F_prj.trk[1].engine == ENG_KEYS);
    }
    /* KEYS -> VA: TONE has no namesake (dropped), OCT -> OCT, DECAY's DEST -> OFF; VA -> FM2: FINE -> FINE */
    pset(1, PID_LFO2 + CH_DEST, PID_ENGINE + KEYS_OCT);
    CHECK(core_set_engine(&F_core, 1, ENG_VA) == 0);
    CHECK(F_prj.trk[1].p[PID_LFO1 + CH_DEST] == -1 && F_prj.trk[1].p[PID_LFO2 + CH_DEST] == PID_ENGINE + VA_OCT);
    CHECK(lock_at(p, 1, 0, PID_ENGINE + KEYS_TONE) == -9999 || (int)KEYS_TONE == (int)VA_OCT);
    CHECK(lock_at(p, 1, 4, PID_ENGINE + VA_OCT) == -1);
    /* an engine's own FINE with no namesake: the track's FINE; a PITCH / TUNE: the track's PITCH */
    pset(1, PID_LFO1 + CH_DEST, PID_ENGINE + VA_FINE);
    CHECK(core_lock_set(&F_core, 1, 9, PID_ENGINE + VA_FINE, 50) == 0);
    CHECK(core_set_engine(&F_core, 1, ENG_SUB) == 0);
    CHECK(F_prj.trk[1].p[PID_LFO1 + CH_DEST] == PID_FINE && lock_at(p, 1, 9, PID_FINE) == 50);
    /* an insert's new type: by name in its own slot (SAT MIX -> TAPE MIX; SAT DRIVE: TAPE has none, OFF) */
    core_set_insert(&F_core, 1, 0, FX_SAT);
    pset(1, PID_LFO1 + CH_DEST, PID_INS1 + 5);   /* SAT MIX */
    pset(1, PID_LFO2 + CH_DEST, PID_INS1 + 1);   /* SAT DRIVE */
    CHECK(core_lock_set(&F_core, 1, 3, PID_INS1 + 5, 40) == 0);
    core_set_insert(&F_core, 1, 0, FX_TAPE);
    CHECK(F_prj.trk[1].p[PID_LFO1 + CH_DEST] == PID_INS1 + 6 && F_prj.trk[1].p[PID_LFO2 + CH_DEST] == -1);
    CHECK(lock_at(p, 1, 3, PID_INS1 + 6) == 40 && lock_at(p, 1, 3, PID_INS1 + 5) == -9999);
    /* a melodic track to a KIT: a VA TUNE-less DEST on OCT has no namesake in the kick: OFF; PITCH stays */
    CHECK(core_set_engine(&F_core, 1, ENG_VA) == 0);
    pset(1, PID_LFO1 + CH_DEST, PID_PITCH);
    pset(1, PID_LFO2 + CH_DEST, PID_ENGINE + VA_OCT);
    CHECK(core_set_engine(&F_core, 1, ENG_KIT) == 0);
    CHECK(F_prj.trk[1].p[PID_LFO1 + CH_DEST] == PID_PITCH && F_prj.trk[1].p[PID_LFO2 + CH_DEST] == -1);
}

/* a MIDI track: PITCH's whole semitones transpose, FINE and the LFO's moves go out as pitch bend over BEND RANGE */
static uint32_t nth_midi(uint32_t status, uint32_t k, uint32_t *d1, uint32_t *d2)
{
    uint32_t i, c = 0;
    for (i = 0; i < F_nmidi; i++)
        if ((F_midi[i] >> 8 & 0xFFu) == status && c++ == k) {
            *d1 = F_midi[i] >> 16 & 127u, *d2 = F_midi[i] >> 24 & 127u;
            return i + 1u;
        }
    return 0;
}

static void midi_out(void)
{
    static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
    uint32_t d1, d2, a, b, i, k, lo = 16383, hi = 0;
    fx_reset();
    CHECK(F_prj.bend == PROJECT_BEND_DEFAULT);
    pset(7, PID_PITCH, 2);
    pset(7, PID_FINE, 50);            /* +0.5 of BEND RANGE 2: a quarter of the bend up, 8192 + 2048 */
    seq_live(&F_core.seq, 7, 7, 60, 100);
    core_render(&F_core, L, R, GROOVE_BLOCK);
    a = nth_midi(0xE7u, 0, &d1, &d2);
    CHECK(a && (d1 | d2 << 7) == 10240u);
    b = nth_midi(0x97u, 0, &d1, &d2);
    CHECK(b > a && d1 == 62u);        /* the bend before the note it bends */
    pset(7, PID_PITCH, 5);            /* moved while held: the note-off still goes to the note sent */
    seq_live(&F_core.seq, 7, 7, 60, 0);
    core_render(&F_core, L, R, GROOVE_BLOCK);
    CHECK(nth_midi(0x87u, 0, &d1, &d2) && d1 == 62u);
    /* BEND RANGE 12 and an LFO on PITCH: the bend follows it (DEPTH 2: +-0.96 semitones of 12) */
    F_prj.bend = 12u;
    pset(7, PID_PITCH, 0);
    pset(7, PID_FINE, 0);
    pset(7, PID_LFO1 + CH_DEST, PID_PITCH);
    pset(7, PID_LFO1 + CH_RATE, 87);
    pset(7, PID_LFO1 + CH_DEPTH, 2);
    F_nmidi = 0;
    for (i = 0; i < 80u; i++)
        core_render(&F_core, L, R, GROOVE_BLOCK);
    for (k = 0; nth_midi(0xE7u, k, &d1, &d2); k++) {
        uint32_t v = d1 | d2 << 7;
        lo = v < lo ? v : lo;
        hi = v > hi ? v : hi;
    }
    printf("  pitch: MIDI LFO on PITCH: %u bends in 80 blocks, %u .. %u\n", k, lo, hi);
    CHECK(k > 20u && k <= 40u && hi > 8192u + 550u && hi < 8192u + 700u && lo < 8192u - 550u && lo > 8192u - 700u);
    /* a KIT on MIDI: its drums' General MIDI notes are not moved, no bend for them */
    fx_reset();
    F_prj.trk[0].route = ROUTE_MIDI;
    pset(0, PID_PITCH, 7);
    seq_live(&F_core.seq, 0, project_lane0(&F_prj, 0), 0, 100);
    core_render(&F_core, L, R, GROOVE_BLOCK);
    CHECK(nth_midi(0x90u, 0, &d1, &d2) && d1 == DRUM_GM_NOTE[KIT_DEFAULT_MODELS[0]] && !nth_midi(0xE0u, 0, &d1, &d2));
}

/* the knobs: SEL's TUNE bank (every engine's, a KIT's too; NOTE but on a KIT: test_notelock.c), an LFO's DEST as a grouped picklist (OFF, TRACK first),
 * GLO MIDI's BEND RANGE */
static void knobs(void)
{
    static nav_t N;
    nav_pick_t pk;
    nav_cell_t cells[4];
    uint32_t t;
    fx_reset();
    nav_init(&N, &F_core);
    for (t = 0; t < 2u; t++) {        /* the KIT (track 1) and the BASS (track 2) */
        uint32_t k0 = t ? 0u : 1u;    /* (0.3.11: a KIT's PITCH and FINE are K2 and K3 of its KIT bank, after MODEL;
                                       * the others' TUNE bank is PITCH FINE and two blank places: NOTE is EDIT's) */
        N.track = (uint8_t)t;
        N.page = PAGE_SOUND;
        N.bank[PAGE_SOUND] = (uint8_t)(t ? NAV_SND_TUNE : NAV_KIT_BANKS - 1u);
        CHECK(nav_banks(&N) == (t ? NAV_SND_TUNE + 1u : NAV_KIT_BANKS));
        CHECK(nav_slot(&N, k0).id == PID_PITCH && nav_slot(&N, k0 + 1u).id == PID_FINE);
        CHECK(t ? nav_slot(&N, 2).kind == NV_NONE && nav_slot(&N, 3).kind == NV_NONE
                : nav_slot(&N, 0).id == KP_MODEL && nav_slot(&N, 3).kind == NV_TRACK);
        nav_turn(&N, EN_K1 + k0, 3);
        nav_turn(&N, EN_K2 + k0, -20);
        CHECK(F_prj.trk[t].p[PID_PITCH] == 3 && F_prj.trk[t].p[PID_FINE] == -20);
        nav_cells(&N, cells);
        CHECK(!strcmp(cells[k0].label, "PITCH") && !strcmp(cells[k0].value, "+3") && !strcmp(cells[k0 + 1u].value, "-20"));
        CHECK(t ? !cells[2].value[0] && !cells[3].value[0] && !cells[2].used : !strcmp(cells[3].label, "SIZE"));
    }
    /* LFO 1's DEST on the KEYS track: down to OFF, then up the list: PITCH, FINE (TRACK) .. */
    N.track = 2;
    N.page = PAGE_LFO;
    N.bank[PAGE_LFO] = 0;
    CHECK(nav_slot(&N, 3).id == PID_LFO1 + CH_DEST);
    nav_turn(&N, EN_K4, -200);
    CHECK(F_prj.trk[2].p[PID_LFO1 + CH_DEST] == -1);
    nav_turn(&N, EN_K4, 2);
    CHECK(F_prj.trk[2].p[PID_LFO1 + CH_DEST] == PID_FINE);
    nav_pick(&N, &pk);
    CHECK(pk.n == NAV_PICK_ROWS && !strcmp(pk.title, "DEST") && pk.sel == 2u && !strcmp(pk.item[0], "OFF"));
    CHECK(!strcmp(pk.item[1], "PITCH") && !strcmp(pk.group[1], "TRACK") && !strcmp(pk.item[2], "FINE"));
    CHECK(!pk.group[2][0] && !strcmp(pk.item[5], "MODEL") && !strcmp(pk.group[5], "ENGINE"));
    nav_turn(&N, EN_K4, 200);         /* the end of the list: the mixer's last */
    CHECK(F_prj.trk[2].p[PID_LFO1 + CH_DEST] == PID_SEND_B);
    nav_pick(&N, &pk);
    CHECK(pk.sel == NAV_PICK_ROWS - 1u && !strcmp(pk.item[pk.sel], "REV SEND"));
    /* BEND RANGE: GLO's ENGINE bank, K4, beside the track's OUT and CHAN (0.3.11); lit on a track out over MIDI,
     * dimmed on one that plays inside (the range is the MIDI tracks') */
    N.page = PAGE_GLO;
    N.bank[PAGE_GLO] = NAV_GLO_ENGINE;
    nav_turn(&N, EN_K4, 10);
    nav_cells(&N, cells);
    CHECK(F_prj.bend == 12u && !strcmp(cells[3].label, "BEND RNG") && !strcmp(cells[3].value, "12 ST"));
    CHECK(cells[3].used == (uint8_t)nav_track_midi(&N, N.track) && cells[2].used == cells[3].used
          && !strcmp(cells[2].label, "CHAN"));
    {
        uint8_t was = N.track;
        N.track = 7;                  /* (track 8: MIDI) */
        nav_cells(&N, cells);
        CHECK(cells[3].used && cells[2].used && !cells[1].used && !strcmp(cells[1].value, "MIDI"));
        N.track = 1;
        nav_cells(&N, cells);
        CHECK(!cells[3].used && !cells[2].used && cells[1].used && !strcmp(cells[1].value, "INT"));
        N.track = was;
    }
    nav_turn(&N, EN_K4, 99);
    CHECK(F_prj.bend == PROJECT_BEND_MAX);
    {   /* CLK OFS: the MIDI bank's K3, the device's (the core's field, not the project: SAVE does not light), ms,
         * -50 .. +50 */
        N.bank[PAGE_GLO] = NAV_GLO_MIDI;
        N.dirty = 0;
        F_core.clk_ofs = 0;
        nav_cells(&N, cells);
        CHECK(!strcmp(cells[0].label, "CLOCK") && !strcmp(cells[1].label, "CLK OUT") && !strcmp(cells[3].label, "PRG CHG"));
        CHECK(!strcmp(cells[2].label, "CLK OFS") && !strcmp(cells[2].value, "0ms"));
        nav_turn(&N, EN_K3, 12);
        nav_cells(&N, cells);
        CHECK(F_core.clk_ofs == 12 && !strcmp(cells[2].value, "+12ms") && !N.dirty);
        nav_turn(&N, EN_K3, -17);
        nav_cells(&N, cells);
        CHECK(F_core.clk_ofs == -5 && !strcmp(cells[2].value, "-5ms"));
        nav_turn(&N, EN_K3, -99);
        CHECK(F_core.clk_ofs == -CORE_CLK_OFS_MAX);
        nav_turn(&N, EN_K3, 200);
        nav_cells(&N, cells);
        CHECK(F_core.clk_ofs == CORE_CLK_OFS_MAX && !strcmp(cells[2].value, "+50ms") && !N.dirty);
        F_core.clk_ofs = 0;
    }
}

/* the decays that once were the note-on's only (an LFO or a knob under a held note did nothing): a held note's level
 * 0.6 s on, DECAY left alone and DECAY turned to its shortest 0.1 s in */
static double held_tail(uint32_t t, uint32_t eng, const int32_t *set, uint32_t pid, int32_t after)
{
    uint32_t pos = 0, i;
    double e = 0.0;
    fx_reset();
    CHECK(core_set_engine(&F_core, t, eng) == 0);
    for (i = 0; set[i] >= 0; i += 2u)
        pset(t, (uint32_t)set[i], set[i + 1u]);
    pset(t, PID_AENV + CH_REL, 127);
    seq_live(&F_core.seq, t, t, 45, 110);
    prun(t, 18, &pos);
    if (after >= 0)
        pset(t, pid, after);
    prun(t, 100, &pos);
    for (i = pos - 8820u; i < pos; i++)
        e += (double)grv_pb[i] * grv_pb[i];
    return sqrt(e / 8820.0);
}

static void live_decays(void)
{
    static const struct { uint32_t eng, pid; int32_t set[6]; const char *name; } D[] = {
        {ENG_BASS, PID_ENGINE + BASS_DECAY, {PID_ENGINE + BASS_DECAY, 127, -1}, "BASS DECAY"},
        {ENG_BASS, PID_ENGINE + BASS_BRIGHT, {PID_ENGINE + BASS_BRIGHT, 100, -1}, "BASS BRIGHT"},
        {ENG_KEYS, PID_ENGINE + KEYS_DECAY, {PID_ENGINE + KEYS_DECAY, 100, PID_ENGINE + KEYS_TREM, 0, -1}, "KEYS DECAY"},
        {ENG_STRINGS, PID_ENGINE + STR_DECAY, {PID_ENGINE + STR_MODE, STR_PLUCKED, PID_ENGINE + STR_DECAY, 127, -1},
         "STRINGS pluck DECAY"},
        {ENG_MALLETS, PID_ENGINE + MAL_DECAY, {PID_ENGINE + MAL_MODEL, MAL_VIBES, PID_ENGINE + MAL_DECAY, 100,
                                               PID_ENGINE + MAL_TREM, 0}, "MALLETS DECAY"},
    };
    uint32_t i;
    for (i = 0; i < sizeof D / sizeof D[0]; i++) {
        int32_t set[8];
        uint32_t k;
        double a, b;
        for (k = 0; k < 6u && D[i].set[k] >= 0; k++)
            set[k] = D[i].set[k];
        set[k] = -1;
        a = held_tail(1, D[i].eng, set, D[i].pid, -1);
        b = held_tail(1, D[i].eng, set, D[i].pid, 0);
        printf("  pitch: %-20s under a held note: rms 0.6 s on %.5f, turned down at 0.1 s %.5f\n", D[i].name, a, b);
        CHECK(a > 1e-3 && b < a * (D[i].pid == PID_ENGINE + BASS_BRIGHT ? 0.85 : 0.5));   /* (BRIGHT: darker, a dB or two) */
    }
}

void test_pitch(void)
{
    live_decays();
    knobs();
    tuning();
    pitch_env();
    kit_to_keys();
    dest_lists();
    remaps();
    midi_out();
}
