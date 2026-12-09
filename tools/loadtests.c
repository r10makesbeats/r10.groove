/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The eight load-test projects (tools/loadtests.h). Every edit goes through the calls the FM-1's own controls make,
 * so a project here is one a person could have built on the device and saved:
 *   CPU MAX      all 12 tracks on internal engines, 4-note chords held over each other, two inserts a track, both
 *                sends up, the master's slots and chain busy, 44 kHz everywhere: where the governor sheds
 *   DENSE BEAT   a busy boom-bap / trap hybrid in C minor (a listening test too): 22-sound kit, hat ratchets,
 *                ghost notes, conditions, a sub-bass line, min9 keys with arp steps, a pad, a filtered lead, bells,
 *                about 300 locks in A1, step-FX punch-ins, 4 patterns of 32 / 64 steps
 *   64 PATTERNS  every pattern filled (lengths, densities and locks varied), the bank packed to its last lock
 *   SEQ TORTURE  polymeter (5 .. 64), ratchets of 8 with ramps, x8 step arps, micro-timing at both ends, every
 *                condition, 4-note chords, live arps set, a 1/32 kit, 170 BPM, MIDI notes on channel 12
 * and three everyday songs (does normal use run clean?), all 12 tracks internal, parts coming and going, 4-6 inserts:
 *   LOFI         D minor, 86 BPM, swing 60: dusty keys (22 kHz GRIT), strings, vibes, vinyl and rain, 2 x 32 steps
 *   TRAP         F harmonic minor, 140 BPM half time: a sliding 808, hat rolls, bells, a ducked choir, flute, 2 x 32
 *   SOUL         Eb major, 92 BPM: verse / hook / break (64, 64, 32): upright, keys, organ, strings, brass, choir
 * and one for the CPU's measure that is still a song (0.4.4):
 *   STRESS 12    F minor, 88 BPM: all 12 tracks busy, three patterns whose own sounds switch engines (every engine
 *                family: PIANO, HORN, ENSEMBLE, CHOIR, STRINGS bowed and plucked, a VA lead at its dearest, two kits,
 *                one of 22 sounds with the FX family and the modal SHELL / EDGE), six-note chords strummed, PITCH
 *                ENV, inserts on every track, both sends, a SAMPLER on the master, step FX from both pages, stacked,
 *                on the master and on a track, 22 and 11 kHz tracks */
#include "loadtests.h"
#include <stdio.h>
#include <string.h>
#include "fx/fx.h"
#include "voice/chain.h"
#include "engines/texture.h"
#include "engines/strings.h"
#include "engines/va.h"
#include "engines/brass.h"
#include "engines/mallets.h"

const char *const LT_NAMES[LT_COUNT] = {"CPU MAX", "DENSE BEAT", "64 PATTERNS", "SEQ TORTURE", "LOFI", "TRAP", "SOUL",
                                        "STRESS 12"};
const char *const LT_FILES[LT_COUNT] = {"cpu-max", "dense-beat", "64-patterns", "seq-torture", "lofi", "trap", "soul",
                                        "stress-12"};

static core_t *C;
static int E;                         /* model calls refused */

static uint32_t rng_s;
static uint32_t rnd(uint32_t n)       /* xorshift: 0..n-1, the same run every time */
{
    rng_s ^= rng_s << 13;
    rng_s ^= rng_s >> 17;
    rng_s ^= rng_s << 5;
    return n ? rng_s % n : 0u;
}

/* ------------------------------------------------------------------------------ parameters by name --- */
static int pid_of(uint32_t t, uint32_t sound, uint32_t group, const char *name)
{
    param_sel_t sel = project_sel(C->prj, t, sound);
    uint32_t id, f = params_first(group), n = params_size(group);
    for (id = f; id < f + n; id++) {
        const param_def_t *d = params_def(&sel, id);
        if (d && d->name && !strcmp(d->name, name))
            return (int)id;
    }
    fprintf(stderr, "loadtests: track %u has no %s (group %u)\n", t + 1u, name, group);
    E++;
    return -1;
}

static int32_t clampv(uint32_t t, uint32_t sound, uint32_t id, int32_t v)
{
    param_sel_t sel = project_sel(C->prj, t, sound);
    const param_def_t *d = params_def(&sel, id);
    return d ? params_clamp(d, v) : v;
}

/* a base value: group's parameter `name` on track t (a kit sound's for PG_DRUM / PG_KIT) */
static void set(uint32_t t, uint32_t group, const char *name, int32_t v)
{
    int id = pid_of(t, 0, group, name);
    if (id >= 0)
        project_set_base(C->prj, t, 0, (uint32_t)id, clampv(t, 0, (uint32_t)id, v));
}

static void kset(uint32_t t, uint32_t sound, uint32_t group, const char *name, int32_t v)
{
    int id = pid_of(t, sound, group, name);
    if (id >= 0)
        project_set_base(C->prj, t, sound, (uint32_t)id, clampv(t, sound, (uint32_t)id, v));
}

static uint32_t lane_of(uint32_t t, uint32_t sound) { return project_track_lane(C->prj, t, sound); }

/* a p-lock on step of track t's sound (0 on a melodic track) */
static void lock(uint32_t t, uint32_t sound, uint32_t step, uint32_t group, const char *name, int32_t v)
{
    int id = pid_of(t, sound, group, name);
    if (id < 0)
        return;
    if (core_lock_set(C, lane_of(t, sound), step, (uint32_t)id, clampv(t, sound, (uint32_t)id, v))) {
        fprintf(stderr, "loadtests: the lock pool is full (track %u step %u)\n", t + 1u, step + 1u);
        E++;
    }
}

/* a track's engine; an internal one also turns ROUTE to INT, as a person must on tracks 8 and 12 (a new project's
 * MIDI tracks: project_set_engine leaves their ROUTE at MIDI, and an engine routed to MIDI plays nothing) */
static void engine(uint32_t t, uint32_t eng)
{
    if (core_set_engine(C, t, eng)) {
        fprintf(stderr, "loadtests: track %u refused engine %u\n", t + 1u, eng);
        E++;
    }
    if (eng != ENG_MIDI)
        C->prj->trk[t].route = ROUTE_INT;
}

static void insert(uint32_t t, uint32_t slot, uint32_t type) { core_set_insert(C, t, slot, type); }

/* a master insert slot's value by name (project_fx_t.mins: TYPE, then the type's own) */
static void mset(uint32_t slot, const char *name, int32_t v)
{
    uint32_t type = (uint32_t)C->prj->fx.mins[slot][0], i;
    for (i = 1; i < FXI_COUNT[type] && i < PRJ_MINS_N; i++)
        if (!strcmp(FXI_PARAMS[type][i].name, name)) {
            C->prj->fx.mins[slot][i] = (int16_t)params_clamp(&FXI_PARAMS[type][i], v);
            return;
        }
    fprintf(stderr, "loadtests: the master's slot %u has no %s\n", slot + 1u, name);
    E++;
}

/* a kit sound's model (a fresh sound of it: project_reset_sound, as the MODEL picklist leaves it) */
static void kmodel(uint32_t t, uint32_t sound, uint32_t model)
{
    uint32_t flat = lane_of(t, sound) - GROOVE_TRACKS;
    project_reset_sound(C->prj, flat / GROOVE_KIT_SOUNDS, flat % GROOVE_KIT_SOUNDS, model);
}

/* ---------------------------------------------------------------------------------------- steps --- */
static step_t *ktrig(uint32_t t, uint32_t sound, uint32_t step, uint32_t vel)
{
    uint32_t lane = lane_of(t, sound);
    step_t *s = pattern_step(core_pat(C), lane, step);
    if (!(s->flags & SF_TRIG))
        core_step_toggle(C, t, lane, step, vel);
    s->vel = (uint8_t)(vel < 1u ? 1u : vel > 127u ? 127u : vel);
    return s;
}

/* a melodic trig: up to 4 notes (0 ends the list), its length in steps x 8 (1/8 steps) */
static step_t *mtrig(uint32_t t, uint32_t step, uint32_t vel, uint32_t len8, const uint8_t *notes)
{
    step_t *s = ktrig(t, 0, step, vel);
    uint8_t *n = pattern_notes(core_pat(C), t, step);
    uint32_t k;
    for (k = 0; k < GROOVE_CHORD; k++)
        n[k] = GROOVE_NOTE_NONE;
    for (k = 0; k < 4u && notes[k]; k++)   /* (the songs' chords: four notes at most, 0 ends a shorter one) */
        n[k] = notes[k];
    s->len = (uint8_t)(len8 < 1u ? 1u : len8 > STEP_LEN_MAX ? STEP_LEN_MAX : len8);
    return s;
}

static step_t *note1(uint32_t t, uint32_t step, uint32_t vel, uint32_t len8, uint32_t note)
{
    uint8_t n[2];
    n[0] = (uint8_t)note, n[1] = 0;
    return mtrig(t, step, vel, len8, n);
}

/* a melodic trig of up to six notes (GROOVE_CHORD; 0 ends a shorter list): the STRESS song's chords */
static step_t *mtrig6(uint32_t t, uint32_t step, uint32_t vel, uint32_t len8, const uint8_t *notes)
{
    step_t *s = ktrig(t, 0, step, vel);
    uint8_t *n = pattern_notes(core_pat(C), t, step);
    uint32_t k;
    for (k = 0; k < GROOVE_CHORD; k++)
        n[k] = GROOVE_NOTE_NONE;
    for (k = 0; k < GROOVE_CHORD && notes[k]; k++)
        n[k] = notes[k];
    s->len = (uint8_t)(len8 < 1u ? 1u : len8 > STEP_LEN_MAX ? STEP_LEN_MAX : len8);
    return s;
}

/* A song here is one set of sounds played by every pattern. Since 0.4.0 each pattern has its own sounds and one
 * never used starts from the defaults, so a pattern picked for the first time takes the sounds of the one left, as
 * DUPLICATE gives a player (its steps are written by the builder) */
static void pick(uint32_t idx)
{
    static uint32_t head[(SSET_HEAD + 3u) / 4u];
    uint8_t out[GROOVE_TRACKS];
    uint32_t t;
    int fresh = idx != C->pat_cur && core_pattern_empty(C, idx);
    sset_copy((project_t *)(void *)head, C->prj);
    for (t = 0; t < GROOVE_TRACKS; t++)
        out[t] = C->prj->trk[t].route;
    if (core_pick_pattern(C, idx)) {
        fprintf(stderr, "loadtests: pattern %u refused (MEMORY FULL)\n", idx + 1u);
        E++;
    } else if (fresh) {
        sset_copy(C->prj, (const project_t *)(const void *)head);
        for (t = 0; t < GROOVE_TRACKS; t++)   /* (OUT followed the empty pattern's MIDI tracks: back) */
            C->prj->trk[t].route = out[t];
    }
}

static void sfx(uint32_t step, uint32_t id, uint32_t quarters)
{
    core_sfx_put(C, step, id, quarters, 0);   /* (the project's values: the punch-in's knobs) */
}

/* a step-FX entry with its own values (raw, each clamped into its knob's range; a knob the punch-in lacks keeps the
 * project's byte) and where the playing pattern's punch-ins go: PRJ_PIN_MASTER or a track + 1 (the target is the
 * pattern's sounds', so it holds for every entry of the pattern) */
static void sfxv(uint32_t step, uint32_t id, uint32_t quarters, const int16_t *vals, uint32_t target)
{
    uint8_t v[FXP_NPAR];
    uint32_t k;
    for (k = 0; k < FXP_NPAR; k++)
        v[k] = fxp_has(id, k) ? (uint8_t)(params_clamp(&FXP_PARAMS[id][k], vals[k]) - FXP_PARAMS[id][k].min)
                              : C->prj->pin[id][k];
    core_sfx_put(C, step, id, quarters, v);
    C->prj->fx.pin_target = (uint8_t)target;
}

/* two punch-ins stacked: a at step for qa quarter steps, b engaged `after` steps later inside a's span for qb */
static void sfx2(uint32_t step, uint32_t a, uint32_t qa, uint32_t b, uint32_t after, uint32_t qb)
{
    sfx(step, a, qa);
    sfx(step + after, b, qb);
}

static void all_lens(uint32_t len)
{
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++)
        core_set_len(C, t, len);
}

static void mix(uint32_t t, int32_t vol, int32_t pan, int32_t sa, int32_t sb)
{
    project_set_base(C->prj, t, 0, PID_VOL, vol);
    project_set_base(C->prj, t, 0, PID_PAN, pan);
    project_set_base(C->prj, t, 0, PID_SEND_A, sa);
    project_set_base(C->prj, t, 0, PID_SEND_B, sb);
}

/* =========================================================================================== CPU MAX === */
static void build_cpu_max(void)
{
    static const uint8_t ENG[GROOVE_TRACKS] = {ENG_KIT, ENG_BASS, ENG_SUB, ENG_KEYS, ENG_ORGAN, ENG_MALLETS, ENG_VA,
                                               ENG_FM2, ENG_VA, ENG_STRINGS, ENG_CHOIR, ENG_BRASS};   /* (track 9 was
                                                                      * WAVETABLE until 0.5.2: a second VA) */
    /* 22 sounds from all four families, the dear ones (modal, FM) all in */
    static const uint8_t KIT[GROOVE_KIT_MAX] = {DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_CHAT, DRUM_OHAT, DRUM_SHAKER,
                                                DRUM_CONGA, DRUM_TAMB, DRUM_GUIRO, DRUM_CABASA, DRUM_COWBELL,
                                                DRUM_BOOM, DRUM_SMACK, DRUM_WASH, DRUM_ZAP, DRUM_SPARK, DRUM_GLASS,
                                                DRUM_SHEEN, DRUM_SKIN, DRUM_TAUT, DRUM_SEEDS, DRUM_BRONZE};
    /* two inserts a track: the dearest types, each type at least once */
    static const uint8_t INS[GROOVE_TRACKS][2] = {
        {FX_COMP, FX_SAT},     {FX_FUZZ, FX_COMP},      {FX_SAT, FX_TRANSIENT}, {FX_PHASER, FX_TAPE},
        {FX_CHORUS, FX_PHASER}, {FX_SAMPLER, FX_CHORUS}, {FX_PHASER, FX_FUZZ},   {FX_RING, FX_TAPE},
        {FX_CHORUS, FX_COMP},  {FX_PHASER, FX_TAPE},    {FX_CHORUS, FX_SAMPLER}, {FX_TAPE, FX_PHASER}};
    /* the poly tracks' chords (C minor): two a bar, each held 12 steps, so they overlap the next */
    static const uint8_t CH[4][4] = {{48, 55, 58, 63}, {44, 51, 55, 60}, {46, 53, 58, 62}, {43, 50, 55, 58}};
    uint32_t t, s, k;
    project_t *P = C->prj;
    P->bpm = 95;
    P->scale = SCALE_MINOR, P->root = 0;
    P->lofi.rate = LR_44;
    pick(0);
    for (t = 0; t < GROOVE_TRACKS; t++)
        engine(t, ENG[t]);
    if (core_set_kit_size(C, 0, GROOVE_KIT_MAX)) {
        fprintf(stderr, "loadtests: SIZE 22 refused\n");
        E++;
    }
    for (s = 0; s < GROOVE_KIT_MAX; s++)
        kmodel(0, s, KIT[s]);
    for (t = 0; t < GROOVE_TRACKS; t++) {
        project_set_base(P, t, 0, PID_RATE, TRATE_44);
        insert(t, 0, INS[t][0]);
        insert(t, 1, INS[t][1]);
        mix(t, t ? 58 : 80, (int32_t)(t % 3u) * 20 - 20, 60, 60);
        for (k = 0; k < 2u; k++) {    /* every insert well in (a dry mix would let some types sleep) */
            uint32_t g = k ? PG_INS2 : PG_INS1;
            switch (INS[t][k]) {
            case FX_PHASER:
                set(t, g, "STAGES", PH_12), set(t, g, "MIX", 70), set(t, g, "FDBK", 60);
                break;
            case FX_CHORUS:
                set(t, g, "MIX", 60), set(t, g, "FDBK", 40);
                break;
            case FX_FUZZ:
                set(t, g, "MODE", FZ_FOLD), set(t, g, "DRIVE", 60), set(t, g, "MIX", 50), set(t, g, "LEVEL", -9);
                break;
            case FX_COMP:
                set(t, g, "THRESH", -24), set(t, g, "RATIO", 6);
                break;
            default:
                break;
            }
        }
        if (t) {                      /* every LFO running on the filter and the pan */
            set(t, PG_FILTER, "CUTOFF", 90);
            set(t, PG_LFO1, "DEPTH", 40);
            set(t, PG_LFO2, "DEPTH", 30);
            set(t, PG_LFO3, "DEPTH", 20);
            set(t, PG_LFO3, "DEST", PID_SEND_A);
        }
    }
    set(8, PG_ENGINE, "SYNC", 1);     /* the second VA at its dearest: sync, the sub, noise */
    set(8, PG_ENGINE, "SUB", 40);
    set(8, PG_ENGINE, "NOISE", 10);
    set(9, PG_ENGINE, "MODE", 0);     /* STRINGS bowed: the pad */
    set(10, PG_ENGINE, "SIZE", 4);    /* CHOIR: the biggest section */
    set(2, PG_ENGINE, "MODE", 2);     /* SUB POLY: chords too */
    /* the master: both slots, EQ, glue COMP and LIMITER all working */
    project_set_insert(P, GROOVE_TRACKS, 0, FX_TAPE);
    project_set_insert(P, GROOVE_TRACKS, 1, FX_CHORUS);
    mset(1, "MIX", 30);
    P->fx.mst[MST_LOW] = 2, P->fx.mst[MST_MID] = -2, P->fx.mst[MST_HIGH] = 2;
    P->fx.mst[MST_THRESH] = -18, P->fx.mst[MST_RATIO] = 4;
    P->fx.rev[REV_TYPE] = REV_HALL, P->fx.rev[REV_DECAY] = 80;
    P->fx.dly[DLY_TIME] = DLY_1_8D, P->fx.dly[DLY_FDBK] = 60;
    /* the kit: every sound busy, the hats in ratchets */
    for (s = 0; s < GROOVE_KIT_MAX; s++) {
        kset(0, s, PG_KIT, "DLY SEND", 40);
        kset(0, s, PG_KIT, "REV SEND", 50);
        for (k = 0; k < 16u; k++)
            if ((k + s) % (s < 6u ? 2u : 3u) == 0u) {
                step_t *st = ktrig(0, s, k, 70u + (k * 7u + s * 3u) % 50u);
                if (s == 3u || s == 5u || s == 9u)
                    step_set_ratchet(st, 2u + k % 3u);
            }
    }
    /* the bass lines: a note every 8th */
    for (k = 0; k < 16u; k += 2u) {
        note1(1, k, 100, 12, 36u + (k % 8u ? 7u : 0u));
    }
    /* the poly tracks (2-11): 4-note chords held 12 steps, every 4 steps (three at once a track) */
    for (t = 2; t < GROOVE_TRACKS; t++)
        for (k = 0; k < 16u; k += 4u) {
            uint8_t n[5];
            uint32_t j;
            for (j = 0; j < 4u; j++)
                n[j] = (uint8_t)(CH[k / 4u][j] + (t == 2u ? 0u : t == 5u || t == 7u ? 24u : 12u));
            n[4] = 0;
            mtrig(t, k, 90, 12u * STEP_LEN_UNIT, n);
        }
}

/* ======================================================================================== DENSE BEAT === */
enum { DK_KICK, DK_SNARE, DK_CLAP, DK_CHAT, DK_OHAT, DK_SHAKER, DK_RIM, DK_LTOM, DK_CONGA, DK_TAMB, DK_SNAP,
       DK_BOOM, DK_SMACK, DK_HANDS, DK_TIGHT, DK_LOOSE, DK_TOCK, DK_THUD, DK_WASH, DK_CHIP, DK_SEEDS, DK_BONGO };
#define T_KIT 0u
#define T_SUB 1u
#define T_KEYS 2u
#define T_LEAD 3u
#define T_BELL 4u
#define T_PAD 5u
#define T_BRASS 6u
#define T_VIBES 9u
#define T_VINYL 10u

/* the progression a bar (C minor): Cm9 | Abmaj7 | Fm9 | Gm7, rootless voicings and the sub bass's roots */
static const uint8_t DB_CHORD[4][4] = {{51, 55, 58, 62}, {51, 55, 56, 60}, {53, 56, 63, 67}, {50, 53, 55, 58}};
static const uint8_t DB_ROOT[4] = {36, 44, 41, 43};
static const uint8_t DB_PAD[4][3] = {{60, 63, 67}, {60, 63, 68}, {60, 65, 68}, {62, 65, 67}};

/* variant: 0 the main groove, 1 the long one (fills on its last bar), 2 the breakdown, 3 the full trap bars */
static void dense_pattern(uint32_t len, uint32_t v)
{
    uint32_t bars = len / 16u, b, k;
    for (b = 0; b < bars; b++) {
        uint32_t o = b * 16u, c = (bars == 2u ? b * 2u : b) % 4u, last = b + 1u == bars;
        /* ---- the kit */
        if (v != 2u) {
            static const uint8_t KA[] = {0, 7, 10}, KB[] = {0, 3, 10, 14};
            const uint8_t *kk = b & 1u ? KB : KA;
            uint32_t nk = b & 1u ? sizeof KB : sizeof KA;
            for (k = 0; k < nk; k++) {
                ktrig(T_KIT, DK_KICK, o + kk[k], k ? 96u : 118u);
                lock(T_KIT, DK_KICK, o + kk[k], PG_DRUM, "DECAY", k ? 50 : 80);
            }
            ktrig(T_KIT, DK_BOOM, o, 100);   /* the boom kick under the downbeat */
            lock(T_KIT, DK_BOOM, o, PG_KIT, "LEVEL", 70 + (int32_t)c * 6);
        } else if (b == 0u) {
            ktrig(T_KIT, DK_BOOM, o, 90);
        }
        /* backbeat: snare on 2 and 4, clap layered on 4, a second snare and clap every other loop */
        if (v != 2u || b + 1u == bars) {
            ktrig(T_KIT, DK_SNARE, o + 4u, 110);
            ktrig(T_KIT, DK_SNARE, o + 12u, 114);
            lock(T_KIT, DK_SNARE, o + 4u, PG_DRUM, "TUNE", 60);
            lock(T_KIT, DK_SNARE, o + 12u, PG_DRUM, "TUNE", 66);
            ktrig(T_KIT, DK_CLAP, o + 12u, 100);
            ktrig(T_KIT, DK_SMACK, o + 12u, 90)->cond = (uint8_t)cond_ab(1, 2);
            ktrig(T_KIT, DK_HANDS, o + 4u, 85)->cond = (uint8_t)cond_ab(2, 2);
            /* ghost snares: quiet hits, their LEVEL locked down and tuned up */
            static const uint8_t GH[] = {7, 9, 15};
            for (k = 0; k < sizeof GH; k++) {
                step_t *st = ktrig(T_KIT, DK_SNARE, o + GH[k], 26u + k * 8u);
                if (k == 1u)
                    st->prob = 70;
                lock(T_KIT, DK_SNARE, o + GH[k], PG_KIT, "LEVEL", 48 + (int32_t)k * 6);
                lock(T_KIT, DK_SNARE, o + GH[k], PG_DRUM, "TUNE", 76);
            }
        } else {
            ktrig(T_KIT, DK_SNAP, o + 4u, 90);
            ktrig(T_KIT, DK_SNAP, o + 12u, 95);
            lock(T_KIT, DK_SNAP, o + 12u, PG_KIT, "REV SEND", 70);
        }
        /* hats: 16ths, accents on the 8ths, ratchet rolls (2-4) with ramps, DECAY and PAN locked every step */
        for (k = 0; k < 16u; k++) {
            uint32_t s = v == 3u && (k & 1u) ? DK_TIGHT : DK_CHAT;
            uint32_t vel = k % 4u == 0u ? 96u : k % 2u == 0u ? 72u : 44u + (k * 5u) % 12u;
            step_t *st;
            if (v == 2u && (k & 1u))
                continue;
            if (k == 14u && v != 3u) {   /* the open hat (the next closed one chokes it) */
                ktrig(T_KIT, DK_OHAT, o + k, 82);
                lock(T_KIT, DK_OHAT, o + k, PG_DRUM, "DECAY", 60 + (int32_t)c * 10);
                continue;
            }
            st = ktrig(T_KIT, s, o + k, vel);
            if ((k == 7u || k == 15u) && v != 2u) {
                step_set_ratchet(st, k == 15u ? 4u : 2u);
                st->ramp = k == 15u ? 60 : -30;
            }
            if (v == 3u && (k == 10u || k == 11u)) {
                step_set_ratchet(st, 3u);
                st->ramp = 40;
            }
            lock(T_KIT, s, o + k, PG_DRUM, "DECAY", 30 + (int32_t)((k * 13u + b * 7u) % 50u));
            lock(T_KIT, s, o + k, PG_KIT, "PAN", (int32_t)(k % 4u) * 8 - 12);
        }
        /* shaker on the off 8ths, the seeds instead on a FILL */
        for (k = 2; k < 16u; k += 4u) {
            step_t *st = ktrig(T_KIT, DK_SHAKER, o + k, 52);
            st->prob = 80;
            st->cond = COND_NFILL;
            ktrig(T_KIT, DK_SEEDS, o + k, 64)->cond = COND_FILL;
        }
        /* rims and percussion */
        ktrig(T_KIT, DK_RIM, o + 11u, 64)->cond = (uint8_t)cond_ab(1, 2);
        ktrig(T_KIT, DK_TOCK, o + 3u, 70)->prob = 75;
        if (v == 1u || v == 3u) {
            ktrig(T_KIT, DK_TAMB, o + 12u, 56);
            ktrig(T_KIT, DK_LOOSE, o + 6u, 70)->cond = (uint8_t)cond_ab(1, 2);
        }
        if (b == 0u)
            ktrig(T_KIT, DK_WASH, o, 90)->cond = COND_FIRST;   /* the crash on the first pass only */
        if (last) {                   /* the fill: toms and congas on FILL, a chip-hat roll */
            ktrig(T_KIT, DK_LTOM, o + 12u, 92)->cond = COND_FILL;
            ktrig(T_KIT, DK_CONGA, o + 13u, 84)->cond = COND_FILL;
            ktrig(T_KIT, DK_BONGO, o + 14u, 88)->cond = COND_FILL;
            ktrig(T_KIT, DK_THUD, o + 15u, 96)->cond = COND_FILL;
            for (k = 8; k < 12u; k++) {
                step_t *st = ktrig(T_KIT, DK_CHIP, o + k, 60u + (k - 8u) * 12u);
                step_set_ratchet(st, 2u + (k & 1u) * 2u);
                st->ramp = 50;
                st->cond = COND_FILL;
            }
        }
        /* ---- the sub bass (SUB): root, an octave pop, the fifth, an approach; LEN per note, PITCH locks */
        if (v != 2u || b + 1u == bars) {
            uint32_t r = DB_ROOT[c], nx = DB_ROOT[(c + 1u) % 4u];
            note1(T_SUB, o, 112, 5u * STEP_LEN_UNIT, r);
            lock(T_SUB, 0, o, PG_ENGINE, "DRIVE", 20 + (int32_t)c * 5);
            note1(T_SUB, o + 7u, 96, 1u * STEP_LEN_UNIT, r);
            lock(T_SUB, 0, o + 7u, PG_TRACK, "PITCH", 12);
            note1(T_SUB, o + 10u, 104, 3u * STEP_LEN_UNIT, r + 7u);
            lock(T_SUB, 0, o + 10u, PG_TRACK, "PITCH", -12);
            note1(T_SUB, o + 14u, 100, 2u * STEP_LEN_UNIT + 4u, nx);
            lock(T_SUB, 0, o + 14u, PG_TRACK, "PITCH", nx > r ? -1 : 1);
            if (v == 3u) {            /* trap: a slide down an octave */
                note1(T_SUB, o + 13u, 90, 4u, r);
                lock(T_SUB, 0, o + 13u, PG_TRACK, "PITCH", 12);
            }
        }
        /* ---- keys: the min9 voicings, an anticipation as an arp, an UPDOWN arp turn */
        {
            const uint8_t *ch = DB_CHORD[c];
            step_t *st = mtrig(T_KEYS, o, 84, 3u * STEP_LEN_UNIT, ch);
            lock(T_KEYS, 0, o, PG_FILTER, "CUTOFF", 96 + (int32_t)c * 6);
            st = mtrig(T_KEYS, o + 3u, 70, 6u, ch);
            st->arp = ARP_MAKE(ARP_UP, 2u);
            lock(T_KEYS, 0, o + 3u, PG_FILTER, "CUTOFF", 80);
            st = mtrig(T_KEYS, o + 8u, 78, 2u * STEP_LEN_UNIT, ch);
            lock(T_KEYS, 0, o + 8u, PG_FILTER, "CUTOFF", 104);
            st = mtrig(T_KEYS, o + 11u, 72, 4u * STEP_LEN_UNIT, ch);
            st->arp = ARP_MAKE(b & 1u ? ARP_UPDOWN : ARP_DOWN, 1u);
            lock(T_KEYS, 0, o + 11u, PG_FILTER, "CUTOFF", 88);
            lock(T_KEYS, 0, o + 11u, PG_MIX, "REV SEND", 50);
        }
        /* ---- the pad (STRINGS): a bar-long chord; louder in the breakdown */
        if (v >= 2u || b % 2u == 1u) {
            uint8_t n[4];
            n[0] = DB_PAD[c][0], n[1] = DB_PAD[c][1], n[2] = DB_PAD[c][2], n[3] = 0;
            mtrig(T_PAD, o, v == 2u ? 80u : 62u, 16u * STEP_LEN_UNIT, n);
            lock(T_PAD, 0, o, PG_FILTER, "CUTOFF", 70 + (int32_t)c * 8);
        }
        /* ---- the lead (VA): the answer on odd bars, CUTOFF and RESO locked every note */
        if (b & 1u) {
            static const uint8_t LS[] = {2, 3, 4, 7, 8, 12, 14}, LN[] = {67, 70, 72, 70, 67, 65, 63};
            static const uint8_t LL[] = {1, 1, 2, 1, 3, 2, 2};
            for (k = 0; k < sizeof LS; k++) {
                uint32_t n = LN[k] + (c == 3u && k == 2u ? 2u : 0u);
                note1(T_LEAD, o + LS[k], 80u + (k * 9u) % 30u, LL[k] * STEP_LEN_UNIT, n);
                lock(T_LEAD, 0, o + LS[k], PG_FILTER, "CUTOFF", 40 + (int32_t)((k * 17u + b * 5u) % 70u));
                lock(T_LEAD, 0, o + LS[k], PG_FILTER, "RESO", 10 + (int32_t)((k * 11u) % 50u));
                if (k == 4u)
                    lock(T_LEAD, 0, o + LS[k], PG_MIX, "DLY SEND", 80);   /* a delay throw */
            }
        }
        /* ---- bells (FM2): sparse, high, into the delay */
        {
            static const uint8_t BS[] = {2, 9, 14}, BN[] = {79, 82, 84};
            for (k = 0; k < sizeof BS; k++) {
                step_t *st = note1(T_BELL, o + BS[k], 64u + k * 8u, 2u * STEP_LEN_UNIT, BN[(k + c) % 3u]);
                if (k == 2u)
                    st->cond = (uint8_t)cond_ab(2, 4);
                lock(T_BELL, 0, o + BS[k], PG_ENGINE, "INDEX", 20 + (int32_t)k * 15);
                lock(T_BELL, 0, o + BS[k], PG_MIX, "DLY SEND", 30 + (int32_t)k * 20);
            }
        }
        /* ---- brass stabs and the vibes' counter line */
        if (v == 3u) {
            uint8_t n[4];
            n[0] = DB_PAD[c][0], n[1] = DB_PAD[c][1], n[2] = DB_PAD[c][2], n[3] = 0;
            mtrig(T_BRASS, o + 12u, 100, 4, n)->flags |= SF_ACCENT;
            lock(T_BRASS, 0, o + 12u, PG_ENGINE, "BRIGHT", 50);
        }
        if (v == 2u || v == 1u) {
            static const uint8_t VS[] = {0, 3, 6, 10}, VN[] = {72, 75, 79, 77};
            for (k = 0; k < sizeof VS; k++) {
                note1(T_VIBES, o + VS[k], 70, 2u * STEP_LEN_UNIT, VN[k] - (c == 1u ? 2u : 0u));
                lock(T_VIBES, 0, o + VS[k], PG_MIX, "PAN", k & 1u ? 25 : -25);
            }
        }
        /* ---- the vinyl bed: a bar-long note */
        note1(T_VINYL, o, 80, 16u * STEP_LEN_UNIT, 60);
    }
}

/* a played feel on top, up to `want` locks: each trig's LEVEL (a kit sound) or VOL (a track) a touch under its base,
 * where nothing locks it yet */
static void dense_humanize(uint32_t want)
{
    pattern_t *p = core_pat(C);
    uint32_t t, s, k, n = project_lanes(C->prj, T_KIT);
    for (k = 0; k < GROOVE_MAX_STEPS; k++)
        for (t = 0; t < GROOVE_TRACKS; t++)
            for (s = 0; s < (project_is_kit(C->prj, t) ? n : 1u); s++) {
                uint32_t lane = lane_of(t, s), pid = project_is_kit(C->prj, t) ? KP_LEVEL : PID_VOL;
                int32_t b = project_base(C->prj, t, s, pid);
                if (p->nlock >= want)
                    return;
                if (!(pattern_step_c(p, lane, k)->flags & SF_TRIG) || pattern_lock_find(p, lane, k, pid) >= 0)
                    continue;
                if (core_lock_set(C, lane, k, pid, b - 3 - (int32_t)rnd(10)))
                    E++;
            }
}

static void build_dense_beat(void)
{
    static const uint8_t KIT[GROOVE_KIT_MAX] = {DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_CHAT, DRUM_OHAT, DRUM_SHAKER,
                                                DRUM_RIM, DRUM_LTOM, DRUM_CONGA, DRUM_TAMB, DRUM_SNAP, DRUM_BOOM,
                                                DRUM_SMACK, DRUM_HANDS, DRUM_TIGHT, DRUM_LOOSE, DRUM_TOCK, DRUM_THUD,
                                                DRUM_WASH, DRUM_CHIP, DRUM_SEEDS, DRUM_BONGO};
    static const uint8_t LEN[4] = {32, 64, 32, 64};
    project_t *P = C->prj;
    uint32_t s, i;
    P->bpm = 90;
    P->swing = 58;
    P->scale = SCALE_MINOR, P->root = 0;
    engine(T_SUB, ENG_SUB);
    engine(8, ENG_ORGAN);
    if (core_set_kit_size(C, T_KIT, GROOVE_KIT_MAX)) {
        fprintf(stderr, "loadtests: SIZE 22 refused\n");
        E++;
    }
    for (s = 0; s < GROOVE_KIT_MAX; s++)
        kmodel(T_KIT, s, KIT[s]);
    kset(T_KIT, DK_BOOM, PG_DRUM, "DECAY", 110);
    kset(T_KIT, DK_SNARE, PG_KIT, "REV SEND", 22);
    kset(T_KIT, DK_CLAP, PG_KIT, "REV SEND", 30);
    kset(T_KIT, DK_SNAP, PG_KIT, "REV SEND", 40);
    kset(T_KIT, DK_OHAT, PG_KIT, "LEVEL", 80);
    kset(T_KIT, DK_SHAKER, PG_KIT, "PAN", 20);
    kset(T_KIT, DK_SEEDS, PG_KIT, "PAN", -20);
    kset(T_KIT, DK_WASH, PG_KIT, "LEVEL", 70);
    set(T_SUB, PG_ENGINE, "MODE", 0);   /* LEGATO with a little GLIDE: the overlapping notes slide */
    set(T_SUB, PG_ENGINE, "GLIDE", 30);
    set(T_SUB, PG_ENGINE, "HARM", 35);
    set(T_KEYS, PG_ENGINE, "MODEL", 0);
    set(T_KEYS, PG_ENGINE, "TREM", 35);
    set(T_LEAD, PG_ENGINE, "WAVE 1", 1);
    set(T_LEAD, PG_ENGINE, "DETUNE", 12);
    set(T_LEAD, PG_FILTER, "ENV", 30);
    set(T_LEAD, PG_AENV, "REL", 40);
    set(T_BELL, PG_ENGINE, "C RAT", 1);
    set(T_BELL, PG_ENGINE, "M RAT", 5);
    set(T_PAD, PG_AENV, "ATK", 60);
    set(T_PAD, PG_AENV, "REL", 90);
    set(T_VIBES, PG_ENGINE, "MODEL", 1);
    set(T_VINYL, PG_ENGINE, "MODEL", 0);
    /* the mix */
    mix(T_KIT, 100, 0, 0, 0);
    mix(T_SUB, 92, 0, 0, 0);
    mix(T_KEYS, 66, -10, 10, 28);
    mix(T_LEAD, 58, 10, 36, 20);
    mix(T_BELL, 50, 20, 44, 30);
    mix(T_PAD, 48, 0, 0, 44);
    mix(T_BRASS, 54, -15, 0, 30);
    mix(T_VIBES, 52, 15, 20, 30);
    mix(T_VINYL, 34, 0, 0, 0);
    insert(T_KIT, 0, FX_COMP);
    set(T_KIT, PG_INS1, "MODE", COMP_PUNCH);
    insert(T_KIT, 1, FX_SAT);
    set(T_KIT, PG_INS2, "MIX", 40);
    insert(T_SUB, 0, FX_SAT);
    set(T_SUB, PG_INS1, "DRIVE", 45);
    insert(T_SUB, 1, FX_DUCK);        /* the sub ducks under the kit's kick */
    set(T_SUB, PG_INS2, "DEPTH", 30);
    insert(T_KEYS, 0, FX_TAPE);
    insert(T_KEYS, 1, FX_SAMPLER);
    insert(T_LEAD, 0, FX_CHORUS);
    insert(T_PAD, 0, FX_PHASER);
    set(T_PAD, PG_INS1, "MIX", 30);
    insert(T_PAD, 1, FX_TAPE);
    project_set_insert(P, GROOVE_TRACKS, 0, FX_TAPE);
    mset(0, "MIX", 35);
    P->fx.dly[DLY_TIME] = DLY_1_8D, P->fx.dly[DLY_FDBK] = 42;
    P->fx.rev[REV_TYPE] = REV_PLATE, P->fx.rev[REV_DECAY] = 48;
    for (i = 0; i < 4u; i++) {
        pick(i);
        all_lens(LEN[i]);
        dense_pattern(LEN[i], i);
        dense_humanize(i == 2u ? 200u : 300u);
    }
    /* the step-FX lane: eight punch-ins at the phrases' ends */
    pick(0);
    sfx(15, FXP_STUTTER, 4);
    sfx(30, FXP_TAPESTOP, 8);
    pick(1);
    sfx(28, FXP_SWEEPLP, 16);
    sfx(47, FXP_ROLL, 4);
    sfx(60, FXP_PITCHDROP, 16);
    pick(3);
    sfx(31, FXP_HALFTIME, 4);
    sfx(56, FXP_STUTTER, 8);
    sfx(62, FXP_BACKSPIN, 8);
    pick(0);
}

/* ======================================================================================= 64 PATTERNS === */
static const uint8_t AMIN[7] = {57, 59, 60, 62, 64, 65, 67};   /* A minor from A3 */

static void lock_any(uint32_t t, uint32_t sound, uint32_t step)
{
    static const char *const MEL[] = {"CUTOFF", "RESO", "LEVEL", "PAN", "DLY SEND", "REV SEND"};
    uint32_t w = rnd(6);
    if (project_is_kit(C->prj, t)) {
        if (w < 2u)
            lock(t, sound, step, PG_DRUM, w ? "DECAY" : "TUNE", (int32_t)rnd(128));
        else
            lock(t, sound, step, PG_KIT, w == 2u ? "LEVEL" : w == 3u ? "PAN" : w == 4u ? "DLY SEND" : "REV SEND",
                 w == 3u ? (int32_t)rnd(101) - 50 : (int32_t)rnd(128));
        return;
    }
    lock(t, 0, step, w < 2u ? PG_FILTER : PG_MIX, MEL[w],
         w == 3u ? (int32_t)rnd(101) - 50 : w == 1u ? (int32_t)rnd(101) : 20 + (int32_t)rnd(108));
}

static uint32_t p64_cap;              /* the packed bytes a pattern's own content may take: 39 .. 91 % of its share
                                       * of the bank (150 .. 349 B of the 384 a pattern had up to 0.3.4, as many
                                       * more with the 40,000-byte bank); p64_grow's locks fill the rest */
static int p64_fits(uint32_t more) { return (uint32_t)pattern_packed_size(core_pat(C)) + more <= p64_cap; }

static void p64_pattern(uint32_t idx)
{
    static const uint8_t LENS[] = {8, 12, 16, 16, 16, 24, 32, 32, 48, 64};
    static const uint8_t MEL[] = {1, 2, 3, 4, 8, 9, 5};
    uint32_t len, dens, t, s, k, i, nmel, kitcap;
    rng_s = 0x9E3779B9u ^ (idx * 2654435761u);
    len = LENS[rnd(sizeof LENS)];
    dens = 15u + rnd(80);             /* sparse .. busy */
    p64_cap = (150u + rnd(200)) * GROOVE_BANK_BYTES / 24576u;
    all_lens(len);
    if (idx % 8u == 7u)               /* every 8th pattern a polymeter one */
        for (t = 0; t < GROOVE_TRACKS; t++)
            core_set_len(C, t, len - rnd(len / 2u));
    core_pat(C)->trk[0].swing = (uint8_t)(idx % 5u == 0u ? 50u + rnd(20) : 0u);
    /* the kit (about half the room): kick, snare, hats by density, the rest sparse */
    kitcap = p64_cap;
    p64_cap = p64_cap * (40u + rnd(30)) / 100u;
    for (k = 0; k < core_pat(C)->trk[0].len; k++)
        for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
            uint32_t d = s < 4u ? dens : dens / 6u;
            step_t *st;
            if (!p64_fits(16))
                break;
            if ((s == 0u && k % 4u == 0u) || (s == 1u && k % 8u == 4u) || rnd(100) < d / (s == 3u ? 1u : 3u)) {
                st = ktrig(0, s, k, 40u + rnd(88));
                if (s == 3u && rnd(6) == 0u)
                    step_set_ratchet(st, 2u + rnd(3));
                if (rnd(5) == 0u)
                    st->prob = (uint8_t)(50u + rnd(50));
                if (rnd(9) == 0u)
                    st->micro = (int8_t)((int32_t)rnd(13) - 6);
            }
        }
    p64_cap = kitcap;
    /* 2 .. 5 melodic tracks: a bass line, chords, lines in A minor */
    nmel = 2u + rnd(4);
    for (i = 0; i < nmel; i++) {
        uint32_t tr = MEL[(idx + i * 3u) % sizeof MEL], every = tr == 2u || tr == 5u ? 8u : 2u + rnd(3);
        for (k = rnd(2); k < core_pat(C)->trk[tr].len && p64_fits(20); k += every) {
            uint8_t n[5];
            uint32_t deg = rnd(7), oct = tr == 1u ? 0u : tr == 2u || tr == 5u ? 12u : 24u;
            n[0] = (uint8_t)(AMIN[deg] + oct - (tr == 1u ? 24u : 12u));
            n[1] = tr == 2u || tr == 5u ? (uint8_t)(AMIN[(deg + 2u) % 7u] + oct - 12u) : 0;
            n[2] = n[1] ? (uint8_t)(AMIN[(deg + 4u) % 7u] + oct - 12u) : 0;
            n[3] = n[1] && rnd(2) ? (uint8_t)(AMIN[(deg + 6u) % 7u] + oct - 12u) : 0;
            n[4] = 0;
            mtrig(tr, k, 60u + rnd(60), (1u + rnd(every)) * STEP_LEN_UNIT, n);
            if (n[1] && rnd(4) == 0u)
                pattern_step(core_pat(C), tr, k)->arp = ARP_MAKE(1u + rnd(5), rnd(7));
        }
    }
    if (idx % 6u == 5u) {             /* a punch-in now and then */
        sfx(len - 4u, rnd(FXP_PAGE), 8);
        if (len >= 32u)
            sfx(len / 2u - 2u, rnd(FXP_PAGE), 4);
    }
}

/* locks onto pattern idx's trigs until it is `want` bytes packed (or its pool is full) */
static void p64_grow(uint32_t idx, uint32_t want)
{
    pattern_t *p = core_pat(C);
    uint32_t tries = 0;
    rng_s = 0x51ED27u + idx * 977u;
    while ((uint32_t)pattern_packed_size(p) + 4u <= want && p->nlock < GROOVE_LOCKS && tries++ < 20000u) {
        uint32_t lane = rnd(GROOVE_TRACKS + GROOVE_KIT_SOUNDS), st = rnd(pattern_master_len(p));
        if (pattern_step_c(p, lane, st)->flags & SF_TRIG)
            lock_any(lane < GROOVE_TRACKS ? lane : 0u, lane < GROOVE_TRACKS ? 0u : lane - GROOVE_TRACKS, st);
    }
}

static void build_64_patterns(void)
{
    project_t *P = C->prj;
    uint32_t i, room;
    P->bpm = 96;
    P->swing = 55;
    P->scale = SCALE_MINOR, P->root = 9;
    mix(5, 48, 0, 0, 40);             /* the pads quieter, a little room on the keys and leads */
    mix(2, 64, -10, 0, 25);
    mix(3, 60, 10, 30, 15);
    mix(4, 56, 15, 30, 20);
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        pick(i);
        p64_pattern(i);
    }
    pick(0);
    /* the bank to its end: each pattern grows by its share of what is left, the last one to the last lock */
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t used, mine;
        pick(i);
        core_commit(C);
        used = project_bank_used(P);
        mine = P->bank_len[i];
        room = GROOVE_BANK_BYTES - used;
        p64_grow(i, mine + room / (GROOVE_PATTERNS - i));
        if (core_commit(C)) {
            fprintf(stderr, "loadtests: pattern %u over the bank\n", i + 1u);
            E++;
        }
    }
    pick(0);
}

/* ======================================================================================= SEQ TORTURE === */
static void build_seq_torture(void)
{
    static const uint8_t LEN[GROOVE_TRACKS] = {5, 7, 9, 11, 13, 15, 16, 17, 23, 31, 48, 64};
    static const uint8_t ENG[GROOVE_TRACKS] = {ENG_KIT, ENG_BASS, ENG_KEYS, ENG_VA, ENG_FM2, ENG_MALLETS, ENG_SUB,
                                               ENG_VA, ENG_ORGAN, ENG_FM2, ENG_VA, ENG_MIDI};   /* (track 11:
                                                                      * WAVETABLE until 0.5.2) */
    static const uint8_t CHORD[4][4] = {{45, 52, 55, 60}, {48, 55, 59, 64}, {43, 50, 57, 59}, {41, 48, 52, 57}};
    project_t *P = C->prj;
    uint32_t t, k, s, cond = 1;
    P->bpm = 170;
    P->swing = 62;
    P->scale = SCALE_DORIAN, P->root = 9;
    pick(0);
    for (t = 1; t < GROOVE_TRACKS; t++)
        engine(t, ENG[t]);
    P->trk[11].route = ROUTE_MIDI;
    P->trk[11].chan = 11;             /* channel 12 */
    for (t = 0; t < GROOVE_TRACKS; t++) {
        core_set_len(C, t, LEN[t]);
        if (t % 3u == 1u)
            core_pat(C)->trk[t].swing = (uint8_t)(50u + t * 2u);
        mix(t, t ? 54 : 84, (int32_t)(t % 5u) * 20 - 40, t % 2u ? 20 : 0, 15);
    }
    /* live chords and arps set on every melodic track (they run when keys are held) */
    for (t = 1; t < GROOVE_TRACKS; t++) {
        project_live_t *l = &P->live[t];
        l->chord = (uint8_t)(CHD_TRIAD + t % 13u);   /* (the thirteen chords up to 0.4.1: the load as it was) */
        l->voicing = (uint8_t)(t % CV_COUNT);
        l->invert = (int8_t)((int32_t)(t % 7u) - 3);
        l->arp = t % 3u == 0u ? LA_LATCH : LA_ON;
        l->mode = (uint8_t)(ARP_UP + t % 5u);
        l->rate = (uint8_t)(t & 1u ? AR_32 : AR_16T);
        l->oct = (uint8_t)(1u + t % LIVE_OCT_MAX);
        l->gate = (uint8_t)(LIVE_GATE_MIN + (t * 13u) % 95u);
    }
    /* the kit (5 steps): every sound on every step, 1/32 by ratchets of 2, the hats in 8s with ramps */
    for (s = 0; s < GROOVE_KIT_SOUNDS; s++)
        for (k = 0; k < LEN[0]; k++) {
            step_t *st;
            if ((s + k) % 2u && s > 3u)
                continue;
            st = ktrig(0, s, k, 50u + (s * 11u + k * 17u) % 70u);
            step_set_ratchet(st, s == 3u || s == 5u ? 8u : 2u);
            st->ramp = (int8_t)(s == 3u ? (k & 1u ? 100 : -100) : (int32_t)(k * 40u) - 80);
            st->micro = (int8_t)(k % 3u == 0u ? -STEP_MICRO_MAX : k % 3u == 1u ? STEP_MICRO_MAX : 0);
        }
    /* the melodic tracks: 4-note chords on every other step, x8 and x1.5 arps, ratchets of 8, micro at both ends,
     * and every condition in turn */
    for (t = 1; t < GROOVE_TRACKS; t++)
        for (k = 0; k < LEN[t]; k += t == 1u || t == 6u ? 1u : 2u) {
            uint8_t n[5];
            uint32_t j, ci = (k / 2u + t) % 4u;
            step_t *st;
            for (j = 0; j < 4u; j++)
                n[j] = (uint8_t)(CHORD[ci][j] + (t == 1u || t == 6u ? 0u : 12u));
            n[4] = 0;
            if (t == 1u || t == 6u)   /* the bass lines: single notes */
                n[1] = 0;
            st = mtrig(t, k, 60u + (k * 7u) % 60u, (1u + k % 3u) * STEP_LEN_UNIT, n);
            st->micro = (int8_t)(k % 4u == 1u ? -STEP_MICRO_MAX : k % 4u == 3u ? STEP_MICRO_MAX : 0);
            switch ((k / 2u + t) % 4u) {
            case 0:
                if (n[1])
                    st->arp = ARP_MAKE(ARP_UP + (k + t) % 5u, 5u);   /* x8 */
                break;
            case 1:
                step_set_ratchet(st, 8);
                st->ramp = (int8_t)(k & 2u ? 100 : -100);
                break;
            case 2:
                if (n[1])
                    st->arp = ARP_MAKE(ARP_RANDOM, ARP_RATE_X1_5);
                st->prob = (uint8_t)(30u + (k * 13u) % 70u);
                break;
            default:
                step_set_ratchet(st, 3u + k % 6u);
                st->ramp = (int8_t)((int32_t)(k * 23u % 200u) - 100);
                break;
            }
            if (t >= 3u && cond < COND_COUNT)   /* every condition: FILL .. NOT PRE, then each A:B */
                st->cond = (uint8_t)cond++;
            if (k % 4u == 0u)
                lock(t, 0, k, t == 11u ? PG_MIX : PG_FILTER, t == 11u ? "PAN" : "CUTOFF",
                     t == 11u ? (int32_t)(k % 9u) * 10 - 40 : 30 + (int32_t)((k * 9u) % 90u));
        }
    if (cond < COND_COUNT) {
        fprintf(stderr, "loadtests: only %u conditions placed\n", cond);
        E++;
    }
    /* the step-FX lane on the 64-step master length */
    sfx(14, FXP_ROLL, 8);
    sfx(31, FXP_STUTTER, 4);
    sfx(46, FXP_CHOP, 12);
    sfx(60, FXP_REVERSE, 8);
}

/* ================================================================================== the three songs === */
/* LOFI, TRAP and SOUL: what a producer makes on the box day to day, all 12 tracks on internal engines, parts that
 * come and go, chords of 3-4 notes, 4-6 inserts, 44 kHz (the LOFI keys at 22 kHz GRIT). Each one is a listening test
 * too: in the project's key, a mix with headroom. */

/* the song's fader: VOL scaled by the song's trim (%), so the whole mix sits under the master's limiter */
#define LOFI_TRIM 66u
#define TRAP_TRIM 66u
#define SOUL_TRIM 62u
#define STRESS_TRIM 60u
static uint32_t song_trim = 100;
static void smix(uint32_t t, int32_t vol, int32_t pan, int32_t sa, int32_t sb)
{
    mix(t, vol * (int32_t)song_trim / 100, pan, sa, sb);
}

/* a melodic part: (step, note, length in steps) triples, 0-length ends */
typedef struct { uint8_t step, note, len; } nt_t;

static void line(uint32_t t, const nt_t *n, uint32_t vel, uint32_t off)
{
    uint32_t k;
    for (k = 0; n[k].len; k++)
        note1(t, off + n[k].step, vel + (k * 7u) % 14u, n[k].len * STEP_LEN_UNIT, n[k].note);
}

static step_t *chord(uint32_t t, uint32_t step, uint32_t vel, uint32_t steps, const uint8_t *notes4)
{
    return mtrig(t, step, vel, steps * STEP_LEN_UNIT, notes4);
}

static void kit_size_11(uint32_t t, const uint8_t *models)
{
    uint32_t s;
    for (s = 0; s < GROOVE_KIT_SOUNDS; s++)
        kmodel(t, s, models[s]);
}

/* ============================================================================================= LOFI === */
/* D minor, 86 BPM, swing 60: Dm9 | Gm9 | Bbmaj7 | Am7, two chords a bar over 32 steps. A the groove, B the variation
 * (the flute's counter line, choir oohs, the sub under the bass, bells, a busier kit) */
enum { LK_KICK, LK_SNARE, LK_CHAT, LK_OHAT, LK_RIM, LK_SHAKER, LK_SNAP, LK_TAMB, LK_THUMP, LK_CLAP, LK_WOOD };
enum { LP_CONGA, LP_BONGO, LP_CABASA, LP_TRI };
#define LF_KIT 0u
#define LF_BASS 1u
#define LF_KEYS 2u
#define LF_SUB 3u
#define LF_BELL 4u
#define LF_PAD 5u
#define LF_FLUTE 6u
#define LF_PERC 7u
#define LF_CHOIR 8u
#define LF_VIBES 9u
#define LF_VINYL 10u
#define LF_RAIN 11u

static const uint8_t LF_CH[4][4] = {{53, 57, 60, 64}, {53, 57, 58, 62}, {50, 53, 57, 58}, {55, 57, 60, 64}};
static const uint8_t LF_PADS[4][4] = {{62, 65, 69, 0}, {62, 67, 70, 0}, {62, 65, 70, 0}, {60, 64, 69, 0}};
static const uint8_t LF_OOH[4][4] = {{57, 62, 65, 0}, {58, 62, 67, 0}, {58, 62, 65, 0}, {57, 60, 64, 0}};
static const uint8_t LF_ROOT[4] = {38, 43, 46, 45};
static const uint8_t LF_PICK[4] = {41, 45, 43, 40};   /* a step into the next chord's root, in key */

static void lofi_pattern(uint32_t v)
{
    static const nt_t VIBES_A[] = {{2, 69, 2},  {4, 72, 2},  {6, 74, 4},  {12, 72, 2}, {14, 69, 4},
                                   {20, 67, 2}, {22, 65, 2}, {24, 64, 4}, {28, 67, 2}, {30, 62, 2}, {0, 0, 0}};
    static const nt_t VIBES_B[] = {{2, 69, 2}, {6, 74, 6}, {14, 72, 2}, {22, 70, 2}, {24, 69, 6}, {0, 0, 0}};
    static const nt_t FLUTE_B[] = {{0, 74, 7}, {8, 77, 6}, {16, 74, 7}, {24, 76, 8}, {0, 0, 0}};
    uint32_t b, k, c;
    for (b = 0; b < 2u; b++) {
        uint32_t o = b * 16u;
        /* the kit: a boom-bap two bars, ghost snares quiet by VEL and LEVEL */
        static const uint8_t K1[] = {0, 10}, K2[] = {0, 3, 10};
        const uint8_t *kk = b ? K2 : K1;
        uint32_t nk = b ? sizeof K2 : sizeof K1;
        for (k = 0; k < nk; k++) {
            ktrig(LF_KIT, LK_KICK, o + kk[k], k ? 92u : 112u);
            if (k)
                lock(LF_KIT, LK_KICK, o + kk[k], PG_DRUM, "DECAY", 58);
        }
        ktrig(LF_KIT, LK_THUMP, o, 90);   /* a soft low layer under the downbeat */
        ktrig(LF_KIT, LK_SNARE, o + 4u, 108);
        ktrig(LF_KIT, LK_SNARE, o + 12u, 112);
        {
            static const uint8_t GH[2][2] = {{7, 15}, {9, 14}};
            for (k = 0; k < 2u; k++) {
                ktrig(LF_KIT, LK_SNARE, o + GH[b][k], 30u + k * 6u);
                lock(LF_KIT, LK_SNARE, o + GH[b][k], PG_KIT, "LEVEL", 46 + (int32_t)k * 6);
            }
        }
        for (k = 0; k < 16u; k += 2u) {   /* 8th hats, a lazy open one at the end of bar 2 */
            if (b && k == 14u && v) {
                ktrig(LF_KIT, LK_OHAT, o + k, 76);
                continue;
            }
            ktrig(LF_KIT, LK_CHAT, o + k, k % 4u ? 58u : 84u);
            if (k % 4u)
                lock(LF_KIT, LK_CHAT, o + k, PG_DRUM, "DECAY", 40 + (int32_t)(k * 3u));
        }
        if (v) {
            ktrig(LF_KIT, LK_RIM, o + 6u, 64);
            for (k = 1; k < 16u; k += 2u)   /* the shaker on the off 16ths */
                ktrig(LF_KIT, LK_SHAKER, o + k, 34u + (k % 4u == 3u ? 12u : 0u));
            if (b) {
                ktrig(LF_KIT, LK_TAMB, o + 12u, 52);
                ktrig(LF_KIT, LK_SNAP, o + 12u, 70);
                ktrig(LF_KIT, LK_WOOD, o + 11u, 48);
            }
        } else if (b) {
            ktrig(LF_KIT, LK_RIM, o + 14u, 56);
        }
        /* the perc kit: congas and a cabasa, sparse (more in B) */
        ktrig(LF_PERC, LP_CABASA, o + 8u, 56);
        if (v) {
            ktrig(LF_PERC, LP_CONGA, o + 3u, 58);
            ktrig(LF_PERC, LP_BONGO, o + 7u, 50);
            lock(LF_PERC, LP_BONGO, o + 7u, PG_KIT, "PAN", 25);
            if (b)
                ktrig(LF_PERC, LP_TRI, o + 15u, 44);
        }
        /* the vinyl bed and the rain, a bar each */
        note1(LF_VINYL, o, 80, 16u * STEP_LEN_UNIT, 60);
        note1(LF_RAIN, o, 70, 16u * STEP_LEN_UNIT, 60);
    }
    for (c = 0; c < 4u; c++) {
        uint32_t o = c * 8u;
        /* bass: the root, then a step into the next chord */
        note1(LF_BASS, o, 104, 6u * STEP_LEN_UNIT, LF_ROOT[c]);
        note1(LF_BASS, o + 7u, 84, 1u * STEP_LEN_UNIT + 4u, LF_PICK[c]);
        /* keys: the chord, then a softer re-strike on the swung "and" */
        chord(LF_KEYS, o, 80u + (c & 1u) * 6u, 5, LF_CH[c]);
        lock(LF_KEYS, 0, o, PG_FILTER, "CUTOFF", 92 + (int32_t)c * 4);
        chord(LF_KEYS, o + 6u, 58, 2, LF_CH[c]);
        lock(LF_KEYS, 0, o + 6u, PG_FILTER, "CUTOFF", 78);
        /* the strings pad, held through */
        chord(LF_PAD, o, v ? 62u : 54u, 8, LF_PADS[c]);
        if (v) {
            chord(LF_CHOIR, o, 52, 8, LF_OOH[c]);
            note1(LF_SUB, o, 100, 6u * STEP_LEN_UNIT, LF_ROOT[c]);
        }
    }
    line(LF_VIBES, v ? VIBES_B : VIBES_A, 72, 0);
    for (k = 0; VIBES_A[k].len; k++)
        if (!v)
            lock(LF_VIBES, 0, VIBES_A[k].step, PG_MIX, "PAN", k & 1u ? 18 : -18);
    if (v) {
        line(LF_FLUTE, FLUTE_B, 70, 0);
        note1(LF_BELL, 14, 60, 2u * STEP_LEN_UNIT, 81);
        note1(LF_BELL, 30, 66, 2u * STEP_LEN_UNIT, 86);
        lock(LF_BELL, 0, 30, PG_MIX, "DLY SEND", 70);
    } else {
        note1(LF_BELL, 30, 60, 2u * STEP_LEN_UNIT, 81);
    }
}

static void build_lofi(void)
{
    static const uint8_t KIT[GROOVE_KIT_SOUNDS] = {DRUM_KICK, DRUM_SNARE, DRUM_CHAT, DRUM_OHAT, DRUM_RIM, DRUM_SHAKER,
                                                    DRUM_SNAP, DRUM_TAMB, DRUM_THUMP, DRUM_CLAP, DRUM_WOODBLOCK};
    static const uint8_t PERC[GROOVE_KIT_SOUNDS] = {DRUM_CONGA, DRUM_BONGO, DRUM_CABASA, DRUM_TRIANGLE, DRUM_CLAVE,
                                                     DRUM_GUIRO, DRUM_COWBELL, DRUM_TIMBALE, DRUM_LTOM, DRUM_MTOM,
                                                     DRUM_HTOM};
    project_t *P = C->prj;
    uint32_t i;
    P->bpm = 86;
    song_trim = LOFI_TRIM;
    P->swing = 60;
    P->scale = SCALE_MINOR, P->root = 2;
    P->lofi.rate = LR_44;
    engine(LF_SUB, ENG_SUB);
    engine(LF_FLUTE, ENG_FLUTE);
    engine(LF_PERC, ENG_KIT);
    engine(LF_CHOIR, ENG_CHOIR);
    engine(LF_RAIN, ENG_TEXTURE);
    kit_size_11(LF_KIT, KIT);
    kit_size_11(LF_PERC, PERC);
    kset(LF_KIT, LK_KICK, PG_DRUM, "DECAY", 76);
    kset(LF_KIT, LK_SNARE, PG_DRUM, "TUNE", 56);   /* a lower, fatter snare */
    kset(LF_KIT, LK_SNARE, PG_KIT, "REV SEND", 26);
    kset(LF_KIT, LK_CHAT, PG_KIT, "LEVEL", 74);
    kset(LF_KIT, LK_CHAT, PG_KIT, "PAN", 12);
    kset(LF_KIT, LK_OHAT, PG_KIT, "LEVEL", 66);
    kset(LF_KIT, LK_SHAKER, PG_KIT, "LEVEL", 60);
    kset(LF_KIT, LK_SHAKER, PG_KIT, "PAN", -18);
    kset(LF_KIT, LK_RIM, PG_KIT, "DLY SEND", 40);
    kset(LF_KIT, LK_THUMP, PG_KIT, "LEVEL", 70);
    kset(LF_KIT, LK_TAMB, PG_KIT, "LEVEL", 62);
    kset(LF_KIT, LK_SNAP, PG_KIT, "LEVEL", 64);
    kset(LF_PERC, LP_CONGA, PG_KIT, "PAN", -22);
    kset(LF_PERC, LP_CABASA, PG_KIT, "PAN", 20);
    kset(LF_PERC, LP_TRI, PG_KIT, "REV SEND", 50);
    set(LF_BASS, PG_ENGINE, "BRIGHT", 30);   /* a round finger bass */
    set(LF_BASS, PG_ENGINE, "MUTE", 30);
    set(LF_SUB, PG_ENGINE, "MODE", 0);
    set(LF_SUB, PG_ENGINE, "CLICK", 0);
    set(LF_KEYS, PG_ENGINE, "MODEL", 0);     /* tine keys, slow tremolo */
    set(LF_KEYS, PG_ENGINE, "TREM", 30);
    set(LF_KEYS, PG_ENGINE, "T RATE", 70);
    set(LF_KEYS, PG_TRACK, "RATE", TRATE_22);   /* the dust: 22 kHz with GRIT */
    set(LF_KEYS, PG_TRACK, "GRIT", TGRIT_GRIT);
    set(LF_PAD, PG_AENV, "ATK", 70);
    set(LF_PAD, PG_AENV, "REL", 80);
    set(LF_PAD, PG_FILTER, "CUTOFF", 84);
    set(LF_CHOIR, PG_ENGINE, "VOWEL", 90);   /* "oo" */
    set(LF_CHOIR, PG_ENGINE, "SIZE", 2);
    set(LF_CHOIR, PG_AENV, "ATK", 60);
    set(LF_CHOIR, PG_AENV, "REL", 70);
    set(LF_FLUTE, PG_ENGINE, "BREATH", 40);
    set(LF_VIBES, PG_ENGINE, "MODEL", 1);    /* VIBES */
    set(LF_VIBES, PG_ENGINE, "TREM", 35);
    set(LF_BELL, PG_ENGINE, "C RAT", 1);
    set(LF_BELL, PG_ENGINE, "M RAT", 5);
    set(LF_VINYL, PG_ENGINE, "MODEL", TX_VINYL);
    set(LF_RAIN, PG_ENGINE, "MODEL", TX_RAIN);
    set(LF_RAIN, PG_ENGINE, "DENSTY", 30);
    /* the mix: the kit and the bass up front, the pads and beds well under */
    smix(LF_KIT, 104, 0, 0, 0);
    smix(LF_BASS, 84, 0, 0, 0);
    smix(LF_KEYS, 70, -12, 0, 30);
    smix(LF_SUB, 34, 0, 0, 0);
    smix(LF_BELL, 42, 22, 50, 40);
    smix(LF_PAD, 44, 8, 0, 40);
    smix(LF_FLUTE, 42, 18, 34, 44);
    smix(LF_PERC, 66, 0, 0, 20);
    smix(LF_CHOIR, 30, -10, 0, 50);
    smix(LF_VIBES, 58, 10, 30, 34);
    smix(LF_VINYL, 36, 0, 0, 0);
    smix(LF_RAIN, 26, 0, 0, 0);
    /* inserts: COMP on the kit, TAPE on the keys, a light SAT on the bass, the SAMPLER on the master */
    insert(LF_KIT, 0, FX_COMP);
    set(LF_KIT, PG_INS1, "THRESH", -20);
    set(LF_KIT, PG_INS1, "RATIO", 3);
    insert(LF_KEYS, 0, FX_TAPE);
    set(LF_KEYS, PG_INS1, "WOW", 40);
    insert(LF_BASS, 0, FX_SAT);
    set(LF_BASS, PG_INS1, "MIX", 35);
    project_set_insert(P, GROOVE_TRACKS, 0, FX_SAMPLER);
    mset(0, "MIX", 55);
    P->fx.rev[REV_TYPE] = REV_ROOM, P->fx.rev[REV_DECAY] = 50;
    P->fx.dly[DLY_TIME] = DLY_1_4D, P->fx.dly[DLY_FDBK] = 35;
    for (i = 0; i < 2u; i++) {
        pick(i);
        all_lens(32);
        lofi_pattern(i);
        dense_humanize(i ? 72u : 56u);
    }
    pick(0);
}

/* ============================================================================================= TRAP === */
/* F harmonic minor, 140 BPM, half time (the clap on 3): A Fm | Db, B Bbm | C. The 808 slides (LEGATO, GLIDE, PITCH
 * locks), hats with rolls, bells over a ducked choir pad; B brings the flute, brass stabs and a second pad */
enum { TK_KICK, TK_CLAP, TK_SNARE, TK_CHAT, TK_OHAT, TK_RIM, TK_SNAP, TK_SHAKER, TK_WASH, TK_COWBELL, TK_TOM };
enum { TP_WOOD, TP_SHAKER, TP_CONGA, TP_CLAVE };
#define TR_KIT 0u
#define TR_808 1u
#define TR_KEYS 2u
#define TR_LEAD 3u
#define TR_BELL 4u
#define TR_PAD 5u
#define TR_BRASS 6u
#define TR_PERC 7u
#define TR_PAD2 8u
#define TR_GLOCK 9u
#define TR_TAPE 10u
#define TR_FLUTE 11u

static void trap_pattern(uint32_t v)
{
    static const uint8_t PAD[2][2][4] = {{{60, 65, 68, 0}, {61, 65, 68, 0}}, {{61, 65, 70, 0}, {60, 64, 67, 0}}};
    static const uint8_t KEYS[2][2][4] = {{{53, 56, 60, 0}, {53, 56, 61, 0}}, {{53, 58, 61, 0}, {52, 55, 60, 0}}};
    static const nt_t BELL_A[] = {{0, 84, 2},  {3, 80, 2},  {6, 77, 2},  {8, 79, 2}, {10, 80, 4}, {16, 85, 2},
                                  {19, 84, 2}, {22, 80, 2}, {24, 77, 6}, {0, 0, 0}};
    static const nt_t BELL_B[] = {{0, 82, 3}, {16, 84, 3}, {24, 79, 6}, {0, 0, 0}};
    static const nt_t FLUTE_B[] = {{0, 77, 3},  {4, 80, 3},  {8, 82, 4},  {12, 80, 2},
                                   {14, 77, 2}, {16, 76, 4}, {20, 79, 4}, {24, 84, 6}, {0, 0, 0}};
    static const nt_t GLOCK_B[] = {{6, 89, 2}, {22, 88, 2}, {30, 91, 2}, {0, 0, 0}};
    static const nt_t LEAD_A[] = {{26, 72, 2}, {28, 73, 2}, {30, 72, 2}, {0, 0, 0}};
    uint32_t b, k;
    for (b = 0; b < 2u; b++) {
        uint32_t o = b * 16u;
        /* kicks (the 808 follows them), the clap and a snare layer on 3 */
        static const uint8_t KA[2][4] = {{0, 11, 14, 0xFF}, {0, 6, 11, 0xFF}};
        for (k = 0; KA[b][k] != 0xFF; k++)
            ktrig(TR_KIT, TK_KICK, o + KA[b][k], k ? 100u : 118u);
        ktrig(TR_KIT, TK_CLAP, o + 8u, 112);
        ktrig(TR_KIT, TK_SNARE, o + 8u, 96);
        lock(TR_KIT, TK_SNARE, o + 8u, PG_KIT, "LEVEL", 70);
        if (v && b)                   /* a snare pickup into the next loop */
            for (k = 13; k < 16u; k++) {
                step_t *st = ktrig(TR_KIT, TK_SNARE, o + k, 50u + (k - 13u) * 16u);
                lock(TR_KIT, TK_SNARE, o + k, PG_KIT, "LEVEL", 56 + (int32_t)(k - 13u) * 10);
                if (k == 15u)
                    step_set_ratchet(st, 2);
            }
        /* hats on the 8ths, rolls of 2, 3 and 4 with ramps, 16ths in B's second bar */
        for (k = 0; k < 16u; k++) {
            step_t *st;
            if ((k & 1u) && !(v && b))
                continue;
            if (k == 10u && b) {      /* the open hat (the next closed one chokes it) */
                ktrig(TR_KIT, TK_OHAT, o + k, 80);
                continue;
            }
            st = ktrig(TR_KIT, TK_CHAT, o + k, k % 4u == 0u ? 92u : k & 1u ? 56u : 72u);
            if (k == 6u) {
                step_set_ratchet(st, 2);
            } else if (k == 14u) {
                step_set_ratchet(st, b ? 4u : 3u);
                st->ramp = 50;
            } else if (k == 3u && v) {
                step_set_ratchet(st, 3);
                st->ramp = -40;
            }
            if (k % 4u == 2u)
                lock(TR_KIT, TK_CHAT, o + k, PG_KIT, "PAN", b ? 15 : -15);
        }
        if (v) {
            ktrig(TR_KIT, TK_RIM, o + 5u, 70);
            ktrig(TR_KIT, TK_SNAP, o + 12u, 66);
        }
        if (b == 0u)
            ktrig(TR_KIT, TK_WASH, o, 80)->cond = COND_FIRST;   /* the crash on the first pass */
        /* the perc kit: a woodblock and a shaker layer, a conga answer in B */
        ktrig(TR_PERC, TP_WOOD, o + 7u, 54);
        if (v) {
            for (k = 2; k < 16u; k += 4u)
                ktrig(TR_PERC, TP_SHAKER, o + k, 46);
            ktrig(TR_PERC, TP_CONGA, o + 13u, 60);
        }
        /* the tape-hiss bed */
        note1(TR_TAPE, o, 70, 16u * STEP_LEN_UNIT, 60);
        /* the pad: a bar a chord, ducked by the kick; the keys arp it softly in A, the brass stabs it in B */
        chord(TR_PAD, o, 64, 16, PAD[v][b]);
        if (!v) {
            step_t *st;
            chord(TR_KEYS, o, 58, 4, KEYS[v][b]);
            st = pattern_step(core_pat(C), TR_KEYS, o);
            st->arp = ARP_MAKE(ARP_UP, 1u);
            lock(TR_KEYS, 0, o, PG_FILTER, "CUTOFF", 70 + (int32_t)b * 10);
        } else {
            chord(TR_PAD2, o, 60, 16, KEYS[v][b]);
            chord(TR_BRASS, o + 8u, 100, 1, PAD[v][b])->flags |= SF_ACCENT;
            lock(TR_BRASS, 0, o + 8u, PG_ENGINE, "BRIGHT", 55);
        }
    }
    /* the 808: F1 .. Db2 (A), Bb1 .. C2 rising to E2 (B); overlapping notes slide, PITCH locks jump an octave */
    if (!v) {
        note1(TR_808, 0, 118, 10u * STEP_LEN_UNIT, 29);
        note1(TR_808, 11, 104, 3u * STEP_LEN_UNIT + 2u, 29);
        note1(TR_808, 14, 100, 2u * STEP_LEN_UNIT + 2u, 29);
        lock(TR_808, 0, 14, PG_TRACK, "PITCH", 12);
        note1(TR_808, 16, 116, 6u * STEP_LEN_UNIT + 2u, 37);
        note1(TR_808, 22, 100, 5u * STEP_LEN_UNIT, 37);
        lock(TR_808, 0, 22, PG_TRACK, "PITCH", -12);
        note1(TR_808, 27, 104, 5u * STEP_LEN_UNIT, 36);
    } else {
        note1(TR_808, 0, 118, 10u * STEP_LEN_UNIT, 34);
        note1(TR_808, 11, 104, 5u * STEP_LEN_UNIT + 2u, 34);
        lock(TR_808, 0, 11, PG_TRACK, "PITCH", 12);
        note1(TR_808, 16, 116, 6u * STEP_LEN_UNIT, 36);
        note1(TR_808, 22, 100, 5u * STEP_LEN_UNIT + 2u, 36);
        note1(TR_808, 27, 104, 5u * STEP_LEN_UNIT, 40);
        lock(TR_808, 0, 27, PG_ENGINE, "DRIVE", 45);
    }
    if (!v) {
        line(TR_BELL, BELL_A, 76, 0);
        line(TR_LEAD, LEAD_A, 80, 0);
        for (k = 0; BELL_A[k].len; k++)
            lock(TR_BELL, 0, BELL_A[k].step, PG_ENGINE, "INDEX", 20 + (int32_t)(k % 3u) * 12);
    } else {
        line(TR_BELL, BELL_B, 72, 0);
        line(TR_FLUTE, FLUTE_B, 84, 0);
        line(TR_GLOCK, GLOCK_B, 60, 0);
        for (k = 0; FLUTE_B[k].len; k++)
            if (k % 3u == 2u)
                lock(TR_FLUTE, 0, FLUTE_B[k].step, PG_MIX, "DLY SEND", 60);
    }
}

static void build_trap(void)
{
    static const uint8_t KIT[GROOVE_KIT_SOUNDS] = {DRUM_KICK, DRUM_CLAP, DRUM_SNARE, DRUM_CHAT, DRUM_OHAT, DRUM_RIM,
                                                    DRUM_SNAP, DRUM_SHAKER, DRUM_WASH, DRUM_COWBELL, DRUM_LTOM};
    static const uint8_t PERC[GROOVE_KIT_SOUNDS] = {DRUM_WOODBLOCK, DRUM_SHAKER, DRUM_CONGA, DRUM_CLAVE, DRUM_BONGO,
                                                     DRUM_TAMB, DRUM_GUIRO, DRUM_CABASA, DRUM_TRIANGLE, DRUM_TIMBALE,
                                                     DRUM_MTOM};
    project_t *P = C->prj;
    uint32_t i;
    P->bpm = 140;
    song_trim = TRAP_TRIM;
    P->swing = 50;
    P->scale = SCALE_HARMMINOR, P->root = 5;
    P->lofi.rate = LR_44;
    engine(TR_808, ENG_SUB);
    engine(TR_PAD, ENG_CHOIR);
    engine(TR_PERC, ENG_KIT);
    engine(TR_PAD2, ENG_VA);          /* (WAVETABLE until 0.5.2) */
    engine(TR_GLOCK, ENG_MALLETS);
    engine(TR_FLUTE, ENG_FLUTE);
    kit_size_11(TR_KIT, KIT);
    kit_size_11(TR_PERC, PERC);
    kset(TR_KIT, TK_KICK, PG_DRUM, "DECAY", 60);   /* a short punchy kick: the 808 is the tail */
    kset(TR_KIT, TK_KICK, PG_DRUM, "PUNCH", 30);
    kset(TR_KIT, TK_CLAP, PG_KIT, "REV SEND", 30);
    kset(TR_KIT, TK_CHAT, PG_KIT, "LEVEL", 70);
    kset(TR_KIT, TK_CHAT, PG_DRUM, "DECAY", 50);
    kset(TR_KIT, TK_OHAT, PG_KIT, "LEVEL", 64);
    kset(TR_KIT, TK_RIM, PG_KIT, "PAN", -20);
    kset(TR_KIT, TK_SNAP, PG_KIT, "PAN", 20);
    kset(TR_KIT, TK_WASH, PG_KIT, "LEVEL", 60);
    kset(TR_PERC, TP_WOOD, PG_KIT, "DLY SEND", 40);
    kset(TR_PERC, TP_WOOD, PG_KIT, "PAN", 25);
    kset(TR_PERC, TP_SHAKER, PG_KIT, "LEVEL", 56);
    kset(TR_PERC, TP_SHAKER, PG_KIT, "PAN", -25);
    set(TR_808, PG_ENGINE, "MODE", 0);         /* LEGATO: overlapping notes glide */
    set(TR_808, PG_ENGINE, "GLIDE", 40);
    set(TR_808, PG_ENGINE, "HARM", 30);
    set(TR_808, PG_ENGINE, "DRIVE", 20);
    set(TR_808, PG_ENGINE, "CLICK", 15);
    set(TR_808, PG_AENV, "REL", 50);
    set(TR_KEYS, PG_ENGINE, "MODEL", 0);
    set(TR_LEAD, PG_ENGINE, "WAVE 1", 0);
    set(TR_LEAD, PG_ENGINE, "DETUNE", 14);
    set(TR_LEAD, PG_FILTER, "CUTOFF", 80);
    set(TR_LEAD, PG_FILTER, "ENV", 25);
    set(TR_LEAD, PG_AENV, "REL", 50);
    set(TR_BELL, PG_ENGINE, "C RAT", 1);
    set(TR_BELL, PG_ENGINE, "M RAT", 5);
    set(TR_BELL, PG_ENGINE, "E DEC", 80);
    set(TR_PAD, PG_ENGINE, "VOWEL", 10);       /* "ah" */
    set(TR_PAD, PG_ENGINE, "SIZE", 2);
    set(TR_PAD, PG_AENV, "ATK", 50);
    set(TR_PAD, PG_AENV, "REL", 70);
    set(TR_PAD2, PG_ENGINE, "WAVE 2", VA_PULSE);   /* a soft saw and pulse pad */
    set(TR_PAD2, PG_ENGINE, "SHAPE", 40);
    set(TR_PAD2, PG_FILTER, "CUTOFF", 70);
    set(TR_PAD2, PG_AENV, "ATK", 70);
    set(TR_PAD2, PG_AENV, "REL", 70);
    set(TR_BRASS, PG_ENGINE, "INSTR", 2);      /* trombones */
    set(TR_GLOCK, PG_ENGINE, "MODEL", 4);      /* GLOCK */
    set(TR_TAPE, PG_ENGINE, "MODEL", TX_TAPE);
    set(TR_FLUTE, PG_ENGINE, "VIB", 30);
    smix(TR_KIT, 96, 0, 0, 0);
    smix(TR_808, 82, 0, 0, 0);
    smix(TR_KEYS, 72, -14, 20, 30);
    smix(TR_LEAD, 60, 12, 50, 30);
    smix(TR_BELL, 58, 10, 34, 34);
    smix(TR_PAD, 46, 0, 0, 40);
    smix(TR_BRASS, 54, -10, 0, 30);
    smix(TR_PERC, 64, 0, 0, 10);
    smix(TR_PAD2, 34, 0, 0, 30);
    smix(TR_GLOCK, 40, 20, 50, 40);
    smix(TR_TAPE, 28, 0, 0, 0);
    smix(TR_FLUTE, 60, -8, 30, 36);
    /* inserts: SAT on the 808, CLIP on the kit, DUCK on the pad (keyed by the kick), CHORUS on the lead; the
     * master's own COMP squeezes a little harder */
    insert(TR_808, 0, FX_SAT);
    set(TR_808, PG_INS1, "DRIVE", 40);
    set(TR_808, PG_INS1, "MIX", 60);
    insert(TR_KIT, 0, FX_CLIP);
    set(TR_KIT, PG_INS1, "MIX", 60);
    insert(TR_PAD, 0, FX_DUCK);
    set(TR_PAD, PG_INS1, "DEPTH", 50);
    insert(TR_LEAD, 0, FX_CHORUS);
    P->fx.mst[MST_THRESH] = -14, P->fx.mst[MST_RATIO] = 3;
    P->fx.rev[REV_TYPE] = REV_HALL, P->fx.rev[REV_DECAY] = 55;
    P->fx.dly[DLY_TIME] = DLY_1_8D, P->fx.dly[DLY_FDBK] = 40;
    for (i = 0; i < 2u; i++) {
        pick(i);
        all_lens(32);
        trap_pattern(i);
        dense_humanize(i ? 80u : 64u);
    }
    /* the step-FX lane: a ROLL into A's turnaround, a TAPE STOP at B's end */
    pick(0);
    sfx(28, FXP_ROLL, 16);
    pick(1);
    sfx(28, FXP_TAPESTOP, 16);
    pick(0);
}

/* ============================================================================================= SOUL === */
/* Eb major, 92 BPM, swing 56, sample-style: verse Ebmaj9 | Cm9 | Fm7 | Bb9 (64 steps), hook Abmaj7 | Bb7 | Gm7 |
 * Cm7 (64, strings, choir, brass stabs, the sub under the bass), break Fm7 | Bb7 (32: organ, vibes, hand drums) */
enum { SK_KICK, SK_SNARE, SK_CHAT, SK_OHAT, SK_RIM, SK_SHAKER, SK_TAMB, SK_CLAP, SK_SNAP, SK_LTOM, SK_HTOM };
enum { SP_CONGA, SP_BONGO, SP_COWBELL, SP_CABASA };
#define SO_KIT 0u
#define SO_BASS 1u
#define SO_KEYS 2u
#define SO_FLUTE 3u
#define SO_CHOIR 4u
#define SO_STR 5u
#define SO_BRASS 6u
#define SO_PERC 7u
#define SO_ORGAN 8u
#define SO_VIBES 9u
#define SO_VINYL 10u
#define SO_SUB 11u

/* per section, per bar: the keys' 4-note voicing, the bass's notes (root, the fifth or octave, root, a step into
 * the next bar), the 3-note pads (choir; strings an octave up; brass) */
static const uint8_t SO_V[3][4][4] = {
    {{55, 58, 62, 65}, {51, 55, 58, 62}, {53, 56, 60, 63}, {50, 53, 56, 60}},
    {{51, 55, 56, 60}, {50, 53, 56, 60}, {53, 55, 58, 62}, {51, 55, 58, 62}},
    {{53, 56, 60, 63}, {50, 53, 56, 60}, {0, 0, 0, 0}, {0, 0, 0, 0}}};
static const uint8_t SO_B[3][4][4] = {
    {{39, 46, 39, 38}, {36, 43, 36, 39}, {41, 48, 41, 36}, {34, 41, 34, 38}},
    {{44, 51, 44, 48}, {46, 41, 46, 44}, {43, 50, 43, 38}, {36, 43, 36, 43}},
    {{41, 48, 41, 36}, {34, 41, 34, 39}, {0, 0, 0, 0}, {0, 0, 0, 0}}};
static const uint8_t SO_OOH[4][4] = {{60, 63, 67, 0}, {62, 65, 68, 0}, {62, 65, 70, 0}, {63, 67, 70, 0}};

static void soul_pattern(uint32_t v, uint32_t len)
{
    static const nt_t FLUTE_V[] = {{2, 79, 2},  {4, 82, 4},  {10, 79, 2}, {12, 77, 2}, {14, 75, 2}, {16, 74, 4},
                                   {20, 75, 4}, {26, 79, 6}, {34, 80, 2}, {36, 77, 4}, {42, 75, 2}, {44, 72, 4},
                                   {48, 74, 6}, {56, 77, 2}, {58, 80, 2}, {60, 79, 4}, {0, 0, 0}};
    static const nt_t VIBES_BR[] = {{0, 72, 2},  {2, 75, 2},  {4, 80, 4},  {10, 79, 2}, {12, 77, 4},
                                    {16, 74, 2}, {18, 77, 2}, {20, 80, 4}, {26, 82, 2}, {28, 79, 4}, {0, 0, 0}};
    static const nt_t VIBES_H[] = {{12, 84, 2}, {28, 82, 2}, {44, 79, 2}, {60, 79, 3}, {0, 0, 0}};
    uint32_t bars = len / 16u, b, k;
    for (b = 0; b < bars; b++) {
        uint32_t o = b * 16u, last = b + 1u == bars;
        const uint8_t *bs = SO_B[v][b];
        /* the kit: a laid-back boom-bap, the hook fuller, the break just kick, rim and hand drums */
        ktrig(SO_KIT, SK_KICK, o, 112);
        ktrig(SO_KIT, SK_KICK, o + (b & 1u ? 7u : 10u), 94);
        if (v != 2u) {
            ktrig(SO_KIT, SK_SNARE, o + 4u, 106);
            ktrig(SO_KIT, SK_SNARE, o + 12u, 110);
            ktrig(SO_KIT, SK_SNARE, o + 15u, 30);   /* a ghost into the next bar */
            lock(SO_KIT, SK_SNARE, o + 15u, PG_KIT, "LEVEL", 50);
            if (v == 1u)
                ktrig(SO_KIT, SK_CLAP, o + 12u, 80);
            for (k = 0; k < 16u; k += 2u) {
                if (k == 14u && last) {
                    ktrig(SO_KIT, SK_OHAT, o + k, 74);
                    continue;
                }
                ktrig(SO_KIT, SK_CHAT, o + k, k % 4u ? 56u : 80u);
            }
            if (v == 1u) {
                ktrig(SO_KIT, SK_TAMB, o + 4u, 56);
                ktrig(SO_KIT, SK_TAMB, o + 12u, 60);
            } else {
                for (k = 2; k < 16u; k += 4u)
                    ktrig(SO_KIT, SK_SHAKER, o + k, 44);
            }
            if (last && v == 0u) {    /* the verse's fill: toms */
                ktrig(SO_KIT, SK_HTOM, o + 13u, 80);
                ktrig(SO_KIT, SK_LTOM, o + 14u, 86);
            }
        } else {
            ktrig(SO_KIT, SK_RIM, o + 4u, 76);
            ktrig(SO_KIT, SK_RIM, o + 12u, 80);
            ktrig(SO_KIT, SK_SNAP, o + 12u, 60);
            for (k = 0; k < 16u; k += 4u)
                ktrig(SO_KIT, SK_CHAT, o + k + 2u, 60);
            /* the hand drums carry the break */
            static const uint8_t CG[] = {0, 3, 6, 8, 11, 14};
            for (k = 0; k < sizeof CG; k++) {
                ktrig(SO_PERC, k & 1u ? SP_BONGO : SP_CONGA, o + CG[k], 60u + (k % 3u) * 12u);
                lock(SO_PERC, k & 1u ? SP_BONGO : SP_CONGA, o + CG[k], PG_KIT, "PAN", k & 1u ? 22 : -22);
            }
            ktrig(SO_PERC, SP_COWBELL, o + 10u, 48);
        }
        if (v == 1u) {                /* the hook: a cabasa layer */
            for (k = 1; k < 16u; k += 4u)
                ktrig(SO_PERC, SP_CABASA, o + k + 2u, 40);
        }
        /* the vinyl bed */
        note1(SO_VINYL, o, 80, 16u * STEP_LEN_UNIT, 60);
        /* the upright: root, fifth or octave, root, a step into the next bar */
        note1(SO_BASS, o, 104, 6u * STEP_LEN_UNIT, bs[0]);
        note1(SO_BASS, o + 7u, 86, 2u * STEP_LEN_UNIT, bs[1]);
        note1(SO_BASS, o + 10u, 96, 3u * STEP_LEN_UNIT, bs[2]);
        note1(SO_BASS, o + 14u, 84, 2u * STEP_LEN_UNIT, bs[3]);
        /* the chords: keys in the verse and the hook, the organ under the verse and alone in the break */
        if (v != 2u) {
            chord(SO_KEYS, o, 82, 6, SO_V[v][b]);
            lock(SO_KEYS, 0, o, PG_FILTER, "CUTOFF", 96 + (int32_t)b * 4);
            chord(SO_KEYS, o + 10u, 64, 4, SO_V[v][b]);
            lock(SO_KEYS, 0, o + 10u, PG_FILTER, "CUTOFF", 84);
        }
        if (v == 0u) {
            chord(SO_ORGAN, o, 56, 16, SO_V[v][b]);
        } else if (v == 2u) {
            static const uint8_t OS[] = {2, 6, 10};
            for (k = 0; k < sizeof OS; k++)
                chord(SO_ORGAN, o + OS[k], 74, 2, SO_V[v][b]);
        }
        if (v == 1u) {                /* the hook's choir, strings an octave up, brass stabs, the sub */
            uint8_t up[4];
            for (k = 0; k < 3u; k++)
                up[k] = (uint8_t)(SO_OOH[b][k] + 12u);
            up[3] = 0;
            chord(SO_CHOIR, o, 58, 16, SO_OOH[b]);
            chord(SO_STR, o, 60, 16, up);
            lock(SO_STR, 0, o, PG_FILTER, "CUTOFF", 80 + (int32_t)b * 8);
            chord(SO_BRASS, o + 6u, 96, 1, SO_OOH[b])->flags |= SF_ACCENT;
            chord(SO_BRASS, o + 14u, 90, 2, SO_OOH[(b + 1u) % 4u]);
            lock(SO_BRASS, 0, o + 14u, PG_ENGINE, "BRIGHT", 45);
            note1(SO_SUB, o, 100, 8u * STEP_LEN_UNIT, bs[0]);
        } else if (v == 0u && last) { /* the verse's last bar: a string swell into the hook */
            static const uint8_t SW[4] = {74, 77, 80, 0};
            chord(SO_STR, o, 64, 16, SW);
        }
    }
    if (v == 0u) {
        line(SO_FLUTE, FLUTE_V, 74, 0);
        for (k = 0; FLUTE_V[k].len; k++)
            if (k % 4u == 1u)
                lock(SO_FLUTE, 0, FLUTE_V[k].step, PG_MIX, "DLY SEND", 55);
    } else if (v == 1u) {
        line(SO_VIBES, VIBES_H, 64, 0);
    } else {
        line(SO_VIBES, VIBES_BR, 76, 0);
        for (k = 0; VIBES_BR[k].len; k++)
            lock(SO_VIBES, 0, VIBES_BR[k].step, PG_MIX, "PAN", k & 1u ? 20 : -20);
    }
}

static void build_soul(void)
{
    static const uint8_t KIT[GROOVE_KIT_SOUNDS] = {DRUM_KICK, DRUM_SNARE, DRUM_CHAT, DRUM_OHAT, DRUM_RIM, DRUM_SHAKER,
                                                    DRUM_TAMB, DRUM_CLAP, DRUM_SNAP, DRUM_LTOM, DRUM_HTOM};
    static const uint8_t PERC[GROOVE_KIT_SOUNDS] = {DRUM_CONGA, DRUM_BONGO, DRUM_COWBELL, DRUM_CABASA, DRUM_CLAVE,
                                                     DRUM_GUIRO, DRUM_WOODBLOCK, DRUM_TIMBALE, DRUM_TRIANGLE,
                                                     DRUM_MTOM, DRUM_TAMB};
    static const uint8_t LEN[3] = {64, 64, 32};
    project_t *P = C->prj;
    uint32_t i;
    P->bpm = 92;
    song_trim = SOUL_TRIM;
    P->swing = 56;
    P->scale = SCALE_MAJOR, P->root = 3;
    P->lofi.rate = LR_44;
    engine(SO_FLUTE, ENG_FLUTE);
    engine(SO_CHOIR, ENG_CHOIR);
    engine(SO_PERC, ENG_KIT);
    engine(SO_SUB, ENG_SUB);
    kit_size_11(SO_KIT, KIT);
    kit_size_11(SO_PERC, PERC);
    kset(SO_KIT, SK_KICK, PG_DRUM, "DECAY", 70);
    kset(SO_KIT, SK_SNARE, PG_KIT, "REV SEND", 30);
    kset(SO_KIT, SK_CHAT, PG_KIT, "LEVEL", 70);
    kset(SO_KIT, SK_CHAT, PG_KIT, "PAN", 14);
    kset(SO_KIT, SK_OHAT, PG_KIT, "LEVEL", 64);
    kset(SO_KIT, SK_SHAKER, PG_KIT, "LEVEL", 56);
    kset(SO_KIT, SK_SHAKER, PG_KIT, "PAN", -16);
    kset(SO_KIT, SK_TAMB, PG_KIT, "LEVEL", 58);
    kset(SO_KIT, SK_TAMB, PG_KIT, "PAN", 18);
    kset(SO_KIT, SK_RIM, PG_KIT, "DLY SEND", 30);
    kset(SO_PERC, SP_COWBELL, PG_KIT, "LEVEL", 54);
    kset(SO_PERC, SP_CABASA, PG_KIT, "PAN", 24);
    set(SO_BASS, PG_ENGINE, "STYLE", 0);      /* the upright-ish finger bass: dark, a long pluck */
    set(SO_BASS, PG_ENGINE, "BRIGHT", 25);
    set(SO_BASS, PG_ENGINE, "PLUCK", 50);
    set(SO_BASS, PG_ENGINE, "PICKUP", 15);
    set(SO_SUB, PG_ENGINE, "MODE", 0);
    set(SO_SUB, PG_ENGINE, "CLICK", 0);
    set(SO_KEYS, PG_ENGINE, "MODEL", 0);
    set(SO_KEYS, PG_ENGINE, "TREM", 20);
    set(SO_FLUTE, PG_ENGINE, "VIB", 35);
    set(SO_FLUTE, PG_ENGINE, "BREATH", 35);
    set(SO_CHOIR, PG_ENGINE, "VOWEL", 85);    /* "oo" */
    set(SO_CHOIR, PG_AENV, "ATK", 60);
    set(SO_CHOIR, PG_AENV, "REL", 70);
    set(SO_STR, PG_ENGINE, "MODE", 0);        /* bowed */
    set(SO_STR, PG_AENV, "ATK", 80);          /* swells */
    set(SO_STR, PG_AENV, "REL", 80);
    set(SO_BRASS, PG_ENGINE, "INSTR", 0);     /* trumpets */
    set(SO_BRASS, PG_ENGINE, "ENSEM", 70);
    set(SO_ORGAN, PG_ENGINE, "VIB", 4);       /* C1 */
    set(SO_VIBES, PG_ENGINE, "MODEL", 1);
    set(SO_VIBES, PG_ENGINE, "TREM", 40);
    set(SO_VINYL, PG_ENGINE, "MODEL", TX_VINYL);
    smix(SO_KIT, 104, 0, 0, 6);
    smix(SO_BASS, 88, 0, 0, 0);
    smix(SO_KEYS, 68, -14, 0, 28);
    smix(SO_FLUTE, 58, 16, 28, 40);
    smix(SO_CHOIR, 36, -8, 0, 50);
    smix(SO_STR, 44, 12, 0, 44);
    smix(SO_BRASS, 48, -18, 0, 30);
    smix(SO_PERC, 64, 0, 0, 16);
    smix(SO_ORGAN, 42, 6, 0, 24);
    smix(SO_VIBES, 56, 14, 26, 34);
    smix(SO_VINYL, 34, 0, 0, 0);
    smix(SO_SUB, 34, 0, 0, 0);
    /* inserts: CHORUS on the keys, TAPE on the strings, EQ3 on the brass, COMP on the kit, a light TAPE on the
     * master; the master's own COMP as the glue */
    insert(SO_KEYS, 0, FX_CHORUS);
    set(SO_KEYS, PG_INS1, "MIX", 40);
    insert(SO_STR, 0, FX_TAPE);
    insert(SO_BRASS, 0, FX_EQ3);
    set(SO_BRASS, PG_INS1, "LOW", -6);
    set(SO_BRASS, PG_INS1, "MID", 3);
    set(SO_BRASS, PG_INS1, "HIGH", -3);
    insert(SO_KIT, 0, FX_COMP);
    set(SO_KIT, PG_INS1, "THRESH", -20);
    set(SO_KIT, PG_INS1, "RATIO", 3);
    project_set_insert(P, GROOVE_TRACKS, 0, FX_TAPE);
    mset(0, "MIX", 30);
    P->fx.mst[MST_THRESH] = -12, P->fx.mst[MST_RATIO] = 2;
    P->fx.rev[REV_TYPE] = REV_PLATE, P->fx.rev[REV_DECAY] = 50;
    P->fx.dly[DLY_TIME] = DLY_1_4D, P->fx.dly[DLY_FDBK] = 30;
    for (i = 0; i < 3u; i++) {
        pick(i);
        all_lens(LEN[i]);
        soul_pattern(i, LEN[i]);
        dense_humanize(i == 2u ? 70u : 110u);
    }
    pick(0);
}

/* ======================================================================================== STRESS 12 === */
/* F minor, 88 BPM, swing 54: Fm9 | Dbmaj9 | Bbm9 | C7b9, a chord each 8 steps over 32. Three patterns, each with its
 * own sounds: A (keys, piano, bowed strings, choir, horn, the VA lead, the ensemble, vinyl), B (organ,
 * chimes, a harp, muted brass, an FM lead, a VA pad, a flute, and two kits of 11), C (A's sounds again, the
 * punch-ins on the keys' track). Every track sounds in every pattern. A and C's kit of 22 (both kit slots: the FM-1
 * has two) carries the FX family's models and the modal SHELL and EDGE; in B it keeps its first 11 and track 11 is
 * the second kit, the perc */
#define SX_KIT 0u
#define SX_BASS 1u
#define SX_SUB 2u
#define SX_KEYS 3u
#define SX_PIANO 4u
#define SX_STR 5u
#define SX_CHOIR 6u
#define SX_HORN 7u
#define SX_LEAD 8u
#define SX_ENS 9u
#define SX_PERC 10u                   /* (A, C: marimba; B: the perc kit) */
#define SX_BED 11u
enum { XK_KICK, XK_SNARE, XK_CLAP, XK_CHAT, XK_OHAT, XK_SHAKER, XK_RIM, XK_SHELL, XK_EDGE, XK_SKIN, XK_BOOM,
       XK_TAUT, XK_LASER, XK_SIREN, XK_AIRHORN, XK_RISER, XK_ARCADE, XK_ALARM, XK_IMPACT, XK_ZAP, XK_BRONZE,
       XK_CONGA };                    /* (the first 11: B's kit) */
enum { XP_CONGA, XP_BONGO, XP_CABASA, XP_TRI, XP_CLAVE, XP_GUIRO, XP_COWBELL, XP_TIMBALE, XP_WOOD, XP_TAMB, XP_SNAP };
static const uint8_t SX_CH6[4][6] = {{53, 56, 60, 63, 67, 72},   /* Fm9 */
                                     {49, 53, 56, 60, 63, 68},   /* Dbmaj9 */
                                     {46, 53, 56, 61, 65, 72},   /* Bbm9 */
                                     {48, 52, 55, 58, 61, 64}};  /* C7b9 */
static const uint8_t SX_PAD4[4][4] = {{60, 63, 67, 72}, {60, 63, 65, 68}, {61, 65, 68, 72}, {58, 61, 64, 67}};
static const uint8_t SX_ROOT[4] = {41, 37, 34, 36};

static void stress_kit(uint32_t v)
{
    static const nt_t MAR[] = {{2, 77, 1}, {3, 80, 1}, {10, 72, 2}, {18, 77, 1}, {19, 80, 1}, {26, 75, 2}, {0, 0, 0}};
    uint32_t b, k;
    for (b = 0; b < 2u; b++) {
        uint32_t o = b * 16u;
        ktrig(SX_KIT, XK_KICK, o, 116);
        ktrig(SX_KIT, XK_KICK, o + 10u, 100);
        if (b)
            ktrig(SX_KIT, XK_KICK, o + 7u, 72);
        ktrig(SX_KIT, XK_BOOM, o, 84);
        ktrig(SX_KIT, XK_SNARE, o + 4u, 108);
        ktrig(SX_KIT, XK_SNARE, o + 12u, 112);
        ktrig(SX_KIT, XK_CLAP, o + 12u, 90);
        ktrig(SX_KIT, XK_SNARE, o + 15u, 34);
        lock(SX_KIT, XK_SNARE, o + 15u, PG_KIT, "LEVEL", 50);
        for (k = 0; k < 16u; k += 2u) {
            step_t *st;
            if (k == 14u && b) {
                ktrig(SX_KIT, XK_OHAT, o + k, 78);
                continue;
            }
            st = ktrig(SX_KIT, XK_CHAT, o + k, k % 4u ? 60u : 86u);
            if (k == 6u || (k == 14u && v))
                step_set_ratchet(st, 3u);
        }
        for (k = 1; k < 16u; k += 4u)
            ktrig(SX_KIT, XK_SHAKER, o + k, 40);
        ktrig(SX_KIT, XK_RIM, o + 6u, 60);
        ktrig(SX_KIT, XK_SHELL, o + 3u, 64);   /* the modal pair: a wooden shell and a struck edge */
        ktrig(SX_KIT, XK_EDGE, o + 11u, 58);
        ktrig(SX_KIT, XK_SKIN, o + 9u, 52);
        if (v == 1u)
            continue;
        ktrig(SX_KIT, XK_TAUT, o + 13u, 50);
        ktrig(SX_KIT, XK_BRONZE, o + 14u, 44);
        ktrig(SX_KIT, XK_CONGA, o + 7u, 50);
    }
    if (v == 1u) {                    /* B: the perc kit (11 kHz): congas, bongos, cabasa, a cowbell answer */
        for (b = 0; b < 2u; b++) {
            uint32_t o = b * 16u;
            ktrig(SX_PERC, XP_CONGA, o + 3u, 62);
            ktrig(SX_PERC, XP_BONGO, o + 7u, 54);
            ktrig(SX_PERC, XP_CONGA, o + 10u, 58);
            ktrig(SX_PERC, XP_CABASA, o + 8u, 50);
            ktrig(SX_PERC, XP_TRI, o + 15u, 40);
            ktrig(SX_PERC, XP_CLAVE, o + 12u, 46);
            ktrig(SX_PERC, XP_GUIRO, o + 5u, 44);
            ktrig(SX_PERC, XP_TIMBALE, o + 14u, 56);
            ktrig(SX_PERC, XP_WOOD, o + 2u, 42);
            ktrig(SX_PERC, XP_COWBELL, o + 11u, 48);
            ktrig(SX_PERC, XP_TAMB, o + 4u, 46);
            ktrig(SX_PERC, XP_SNAP, o + 12u, 52);
        }
        return;
    }
    /* A, C: the FX family: a sweep into each bar, a hit on the downbeat, a coin, a held siren (A) or air horn (C);
     * the marimba (11 kHz) answers the keys */
    ktrig(SX_KIT, XK_RISER, 24, 70);
    ktrig(SX_KIT, XK_IMPACT, 16, 88);
    ktrig(SX_KIT, XK_LASER, 15, 66);
    ktrig(SX_KIT, XK_ZAP, 22, 62);
    ktrig(SX_KIT, XK_ARCADE, 31, 58);
    ktrig(SX_KIT, XK_ALARM, 7, 52);
    if (v)
        ktrig(SX_KIT, XK_AIRHORN, 30, 70)->len = (uint8_t)(2u * STEP_LEN_UNIT);
    else
        ktrig(SX_KIT, XK_SIREN, 24, 54)->len = (uint8_t)(6u * STEP_LEN_UNIT);
    line(SX_PERC, MAR, 66, 0);
}

static void stress_pattern(uint32_t v)
{
    static const nt_t LEAD[] = {{0, 72, 3},  {4, 75, 2},  {6, 77, 2},  {8, 80, 4},  {14, 79, 2}, {16, 77, 3},
                                {20, 73, 2}, {22, 72, 2}, {24, 70, 4}, {28, 71, 2}, {30, 72, 2}, {0, 0, 0}};
    static const nt_t FLUTE[] = {{2, 84, 4}, {8, 80, 6}, {18, 77, 4}, {24, 76, 6}, {0, 0, 0}};
    static const nt_t VINYL[] = {{0, 60, 16}, {16, 60, 16}, {0, 0, 0}};
    uint32_t c, k;
    stress_kit(v);
    for (c = 0; c < 4u; c++) {
        uint32_t o = c * 8u;
        uint8_t n3[4];
        /* the bass: the root, an octave jump, a step into the next chord */
        note1(SX_BASS, o, 104, 3u * STEP_LEN_UNIT, SX_ROOT[c]);
        note1(SX_BASS, o + 3u, 80, 1u * STEP_LEN_UNIT, SX_ROOT[c] + 12u);
        note1(SX_BASS, o + 6u, 88, 2u * STEP_LEN_UNIT, SX_ROOT[(c + 1u) & 3u] + (c == 1u ? 0u : 12u));
        note1(SX_SUB, o, 96, 7u * STEP_LEN_UNIT, SX_ROOT[c] - 12u);
        /* the keys: six notes strummed, a softer re-strike on the "and" (B: the organ's held chord) */
        if (v == 1u) {
            mtrig6(SX_KEYS, o, 82, 8u * STEP_LEN_UNIT, SX_CH6[c]);
        } else {
            mtrig6(SX_KEYS, o, 84, 5u * STEP_LEN_UNIT, SX_CH6[c]);
            lock(SX_KEYS, 0, o, PG_FILTER, "CUTOFF", 96 + (int32_t)c * 3);
            mtrig6(SX_KEYS, o + 6u, 60, 2u * STEP_LEN_UNIT, SX_CH6[c]);
        }
        /* the piano comps the off-beat down-strummed (B: chimes on two notes) */
        if (v == 1u) {
            note1(SX_PIANO, o + 4u, 70, 3u * STEP_LEN_UNIT, SX_CH6[c][5] + 12u);
            if (c & 1u)
                note1(SX_PIANO, o + 7u, 60, 2u * STEP_LEN_UNIT, SX_CH6[c][4] + 12u);
        } else {
            mtrig6(SX_PIANO, o + 4u, 76, 3u * STEP_LEN_UNIT, SX_CH6[c]);
        }
        /* strings: the bowed pad held (B: the harp's arpeggio, strummed) */
        if (v == 1u) {
            for (k = 0; k < 4u; k++)
                note1(SX_STR, o + k * 2u, 72u - k * 4u, 2u * STEP_LEN_UNIT, SX_PAD4[c][k]);
        } else {
            mtrig(SX_STR, o, 64, 8u * STEP_LEN_UNIT, SX_PAD4[c]);
        }
        /* the choir's oohs, the ensemble's pad (B: the VA pad) */
        n3[0] = SX_PAD4[c][0], n3[1] = SX_PAD4[c][1], n3[2] = SX_PAD4[c][2], n3[3] = 0;
        mtrig(SX_CHOIR, o, 54, 8u * STEP_LEN_UNIT, n3);
        n3[0] = (uint8_t)(SX_PAD4[c][1] - 12u), n3[1] = (uint8_t)(SX_PAD4[c][2] - 12u), n3[2] = SX_PAD4[c][3];
        mtrig(SX_ENS, o, 60, 8u * STEP_LEN_UNIT, n3);
        /* the horn section's stabs, the pitch envelope's scoop on each (B: muted brass) */
        n3[0] = SX_PAD4[c][0], n3[1] = SX_PAD4[c][2], n3[2] = 0;
        mtrig(SX_HORN, o + 6u, 86, 1u * STEP_LEN_UNIT + 4u, n3);
        if (c == 3u)
            mtrig(SX_HORN, o + 7u, 92, 1u * STEP_LEN_UNIT, n3);
    }
    line(SX_LEAD, LEAD, 84, 0);
    lock(SX_LEAD, 0, 8, PG_FILTER, "CUTOFF", 110);
    line(SX_BED, v == 1u ? FLUTE : VINYL, v == 1u ? 70u : 80u, 0);
}

/* the step FX: page 1 in A, page 2 in B, both and on the keys' track in C; each with a stack */
static void stress_sfx(uint32_t v)
{
    static const int16_t SWEEP[4] = {40, 30, 0, 100}, CRUSH[4] = {6, 40, 20, 80}, VOWEL[4] = {50, 60, 0, 100};
    static const int16_t JET[4] = {2, 60, 40, 70};
    if (v == 0u) {
        sfx(14, FXP_STUTTER, 8);
        sfx2(24, FXP_SWEEPLP, 28, FXP_CRUSH, 2, 12);   /* a filter sweep with the crusher on top */
        sfxv(30, FXP_CHOP, 8, CRUSH, PRJ_PIN_MASTER);
        sfx(31, FXP_PUMP, 4);
    } else if (v == 1u) {
        sfx(6, FXP_KILLMID, 8);
        sfxv(12, FXP_VOWEL, 12, VOWEL, PRJ_PIN_MASTER);
        sfx2(20, FXP_RING, 16, FXP_KILLHI, 2, 8);
        sfx(28, FXP_GRAIN, 12);
        sfx(31, FXP_SCRATCH, 4);
    } else {
        sfxv(4, FXP_SWEEPHP, 12, SWEEP, SX_KEYS + 1u);   /* the punch-ins on the keys' track */
        sfx2(12, FXP_JET, 16, FXP_RADIO, 1, 8);
        sfxv(22, FXP_JET, 8, JET, SX_KEYS + 1u);
        sfx2(26, FXP_HALFTIME, 16, FXP_KILLLO, 2, 8);
        sfx(31, FXP_THROW, 4);
    }
}

/* each pattern's sounds: A's built on the first, B and C taken from it (pick) and changed */
static void stress_sounds_a(void)
{
    static const uint8_t KIT[GROOVE_KIT_MAX] = {DRUM_KICK,  DRUM_SNARE, DRUM_CLAP,   DRUM_CHAT,  DRUM_OHAT,
                                                DRUM_SHAKER, DRUM_RIM,  DRUM_SHELL,  DRUM_EDGE,  DRUM_SKIN,
                                                DRUM_BOOM,  DRUM_TAUT,  DRUM_LASER,  DRUM_SIREN, DRUM_HORN,
                                                DRUM_RISER, DRUM_ARCADE, DRUM_ALARM, DRUM_IMPACT, DRUM_ZAP,
                                                DRUM_BRONZE, DRUM_CONGA};
    static const uint8_t ENG[GROOVE_TRACKS] = {ENG_KIT,   ENG_BASS,      ENG_SUB,      ENG_KEYS,
                                               ENG_PIANO, ENG_STRINGS,   ENG_CHOIR,    ENG_HORN,
                                               ENG_VA,    ENG_ENSEMBLE,  ENG_MALLETS,  ENG_TEXTURE};   /* (the lead
                                                                      * was WAVETABLE until 0.5.2) */
    static const uint8_t INS[GROOVE_TRACKS][2] = {
        {FX_COMP, FX_SAMPLER}, {FX_DJFILTER, FX_SAT}, {FX_CRUSH, FX_NONE},   {FX_CHORUS, FX_TAPE},
        {FX_PHASER, FX_NONE},  {FX_TAPE, FX_NONE},    {FX_VINYL, FX_NONE},   {FX_GATE, FX_EQ3},
        {FX_DJFILTER, FX_TRANSIENT}, {FX_PHASER, FX_NONE}, {FX_CRUSH, FX_GATE}, {FX_VINYL, FX_NONE}};
    static const uint8_t RATE[GROOVE_TRACKS] = {TRATE_44, TRATE_44, TRATE_22, TRATE_22, TRATE_44, TRATE_44,
                                                TRATE_22, TRATE_44, TRATE_44, TRATE_44, TRATE_11, TRATE_11};
    project_t *P = C->prj;
    uint32_t t, s;
    for (t = 0; t < GROOVE_TRACKS; t++)
        engine(t, ENG[t]);
    if (core_set_kit_size(C, SX_KIT, GROOVE_KIT_MAX)) {
        fprintf(stderr, "loadtests: SIZE 22 refused\n");
        E++;
    }
    for (s = 0; s < GROOVE_KIT_MAX; s++)
        kmodel(SX_KIT, s, KIT[s]);
    for (t = 0; t < GROOVE_TRACKS; t++) {
        project_set_base(P, t, 0, PID_RATE, RATE[t]);
        insert(t, 0, INS[t][0]);
        if (INS[t][1] != FX_NONE)
            insert(t, 1, INS[t][1]);
    }
    project_set_base(P, SX_KEYS, 0, PID_GRIT, TGRIT_GRIT);   /* the dusty keys */
    /* the kit's sends and levels; the FX family under the beat */
    for (s = 0; s < GROOVE_KIT_MAX; s++) {
        kset(SX_KIT, s, PG_KIT, "REV SEND", s >= XK_LASER ? 40 : 12);
        kset(SX_KIT, s, PG_KIT, "DLY SEND", s >= XK_LASER && s <= XK_ZAP ? 30 : 0);
        if (s >= XK_LASER && s <= XK_ZAP)
            kset(SX_KIT, s, PG_KIT, "LEVEL", 56);
    }
    kset(SX_KIT, XK_CHAT, PG_KIT, "LEVEL", 66);
    kset(SX_KIT, XK_SHAKER, PG_KIT, "PAN", -18);
    kset(SX_KIT, XK_SHELL, PG_KIT, "PAN", 16);
    kset(SX_KIT, XK_EDGE, PG_KIT, "PAN", -12);
    set(SX_KIT, PG_INS1, "THRESH", -18);
    set(SX_KIT, PG_INS1, "RATIO", 3);
    set(SX_KIT, PG_INS2, "MIX", 35);          /* a little old-sampler grit on the drums */
    set(SX_KIT, PG_INS2, "DRIVE", 30);
    set(SX_BASS, PG_ENGINE, "STYLE", 1);
    set(SX_BASS, PG_INS1, "FILTER", -20);
    set(SX_BASS, PG_INS2, "DRIVE", 30);
    set(SX_SUB, PG_INS1, "BITS", 10);
    set(SX_SUB, PG_INS1, "MIX", 30);
    set(SX_KEYS, PG_ENGINE, "MODEL", 0);
    set(SX_KEYS, PG_INS1, "MIX", 40);
    project_set_base(P, SX_KEYS, 0, PID_STRUM + ST_TIME, 18);   /* 36 ms up */
    project_set_base(P, SX_KEYS, 0, PID_STRUM + ST_MODE, STM_UP);
    set(SX_PIANO, PG_INS1, "MIX", 30);
    project_set_base(P, SX_PIANO, 0, PID_STRUM + ST_TIME, 30);  /* 60 ms down, closing up */
    project_set_base(P, SX_PIANO, 0, PID_STRUM + ST_MODE, STM_DOWN);
    project_set_base(P, SX_PIANO, 0, PID_STRUM + ST_SHAPE, 40);
    set(SX_STR, PG_ENGINE, "MODE", STR_BOWED);
    set(SX_STR, PG_AENV, "ATK", 70);
    set(SX_STR, PG_AENV, "REL", 70);
    set(SX_STR, PG_INS1, "MIX", 50);
    set(SX_CHOIR, PG_ENGINE, "VOWEL", 80);
    set(SX_CHOIR, PG_ENGINE, "SIZE", 4);
    set(SX_CHOIR, PG_AENV, "ATK", 55);
    set(SX_CHOIR, PG_AENV, "REL", 70);
    set(SX_HORN, PG_ENGINE, "VOICES", 3);
    set(SX_HORN, PG_INS1, "DEPTH", 50);
    set(SX_HORN, PG_INS2, "HIGH", 3);
    project_set_base(P, SX_HORN, 0, PID_PENV, -3);   /* PITCH ENV: a scoop up into each stab */
    project_set_base(P, SX_HORN, 0, PID_PENV + 2, 40);
    set(SX_LEAD, PG_ENGINE, "SYNC", 1);       /* the VA lead at its dearest: sync, the sub, a little noise */
    set(SX_LEAD, PG_ENGINE, "OCT 2", 1);
    set(SX_LEAD, PG_ENGINE, "SUB", 30);
    set(SX_LEAD, PG_ENGINE, "NOISE", 8);
    set(SX_LEAD, PG_INS1, "FILTER", 25);
    set(SX_LEAD, PG_INS2, "MIX", 50);
    project_set_base(P, SX_LEAD, 0, PID_PENV, 12);   /* a pitch drop into each note */
    project_set_base(P, SX_LEAD, 0, PID_PENV + 2, 20);
    set(SX_ENS, PG_ENGINE, "DEPTH", 70);
    set(SX_ENS, PG_INS1, "MIX", 40);
    set(SX_PERC, PG_ENGINE, "MODEL", MAL_MARIMBA);
    set(SX_PERC, PG_INS1, "BITS", 8);
    set(SX_PERC, PG_INS1, "MIX", 40);
    set(SX_PERC, PG_INS2, "DEPTH", 40);
    set(SX_BED, PG_ENGINE, "MODEL", TX_VINYL);
    smix(SX_KIT, 100, 0, 8, 10);
    smix(SX_BASS, 84, 0, 0, 0);
    smix(SX_SUB, 40, 0, 0, 0);
    smix(SX_KEYS, 60, -16, 12, 30);
    smix(SX_PIANO, 52, 18, 20, 36);
    smix(SX_STR, 40, 10, 0, 44);
    smix(SX_CHOIR, 34, -8, 0, 54);
    smix(SX_HORN, 50, -20, 30, 30);
    smix(SX_LEAD, 46, 14, 40, 30);
    smix(SX_ENS, 34, -10, 0, 40);
    smix(SX_PERC, 56, 22, 10, 20);
    smix(SX_BED, 34, 0, 0, 0);
    /* the master: a SAMPLER slot, a TAPE, the EQ and the glue COMP; both sends well up */
    project_set_insert(P, GROOVE_TRACKS, 0, FX_SAMPLER);
    mset(0, "MIX", 25);
    project_set_insert(P, GROOVE_TRACKS, 1, FX_TAPE);
    mset(1, "MIX", 30);
    P->fx.mst[MST_LOW] = 1, P->fx.mst[MST_HIGH] = 1;
    P->fx.mst[MST_THRESH] = -14, P->fx.mst[MST_RATIO] = 3;
    P->fx.rev[REV_TYPE] = REV_HALL, P->fx.rev[REV_DECAY] = 60;
    P->fx.dly[DLY_TIME] = DLY_1_8D, P->fx.dly[DLY_FDBK] = 45;
}

static void stress_sounds_b(void)
{
    static const uint8_t PERC[GROOVE_KIT_SOUNDS] = {DRUM_CONGA, DRUM_BONGO, DRUM_CABASA, DRUM_TRIANGLE, DRUM_CLAVE,
                                                     DRUM_GUIRO, DRUM_COWBELL, DRUM_TIMBALE, DRUM_WOODBLOCK,
                                                     DRUM_TAMB, DRUM_SNAP};
    if (core_set_kit_size(C, SX_KIT, GROOVE_KIT_SOUNDS)) {   /* (a kit slot back for the perc) */
        fprintf(stderr, "loadtests: SIZE 11 refused\n");
        E++;
    }
    engine(SX_PERC, ENG_KIT);
    kit_size_11(SX_PERC, PERC);
    set(SX_PERC, PG_INS1, "BITS", 8);
    set(SX_PERC, PG_INS1, "MIX", 40);
    set(SX_PERC, PG_INS2, "DEPTH", 40);
    engine(SX_KEYS, ENG_ORGAN);
    engine(SX_PIANO, ENG_MALLETS);
    engine(SX_HORN, ENG_BRASS);
    engine(SX_LEAD, ENG_FM2);
    engine(SX_ENS, ENG_VA);
    engine(SX_BED, ENG_FLUTE);
    set(SX_PIANO, PG_ENGINE, "MODEL", MAL_CHIMES);
    set(SX_STR, PG_ENGINE, "MODE", STR_HARP);
    project_set_base(C->prj, SX_STR, 0, PID_STRUM + ST_TIME, 50);
    project_set_base(C->prj, SX_STR, 0, PID_STRUM + ST_MODE, STM_ALT);
    set(SX_HORN, PG_ENGINE, "INSTR", BR_TRUMPET);
    set(SX_HORN, PG_ENGINE, "MUTE", BR_HARMON);
    set(SX_HORN, PG_ENGINE, "ENSEM", 60);
    set(SX_LEAD, PG_ENGINE, "FEEDBK", 30);
    set(SX_ENS, PG_FILTER, "CUTOFF", 70);
    set(SX_ENS, PG_LFO1, "DEPTH", 30);
    set(SX_BED, PG_ENGINE, "VIB", 30);
    smix(SX_BED, 50, 12, 30, 40);
    smix(SX_PIANO, 46, 18, 30, 40);
}

static void build_stress(void)
{
    project_t *P = C->prj;
    uint32_t i;
    P->bpm = 88;
    song_trim = STRESS_TRIM;
    P->swing = 54;
    P->scale = SCALE_MINOR, P->root = 5;
    P->lofi.rate = LR_44;
    pick(0);
    stress_sounds_a();
    for (i = 0; i < 3u; i++) {
        if (i == 2u)                  /* C: A's sounds again (a fresh pattern takes the sounds of the one left) */
            pick(0);
        pick(i);
        if (i == 1u)
            stress_sounds_b();
        all_lens(32);
        stress_pattern(i);
        stress_sfx(i);
        dense_humanize(i == 1u ? 80u : 120u);
    }
    pick(0);
}

/* ========================================================================================== the API === */
int lt_build(core_t *c, uint32_t which)
{
    C = c;
    E = 0;
    rng_s = 0x2545F491u;
    if (which >= LT_COUNT)
        return -1;
    project_defaults(c->prj);
    core_reload(c);
    switch (which) {
    case LT_CPU_MAX:
        build_cpu_max();
        break;
    case LT_DENSE_BEAT:
        build_dense_beat();
        break;
    case LT_64_PATTERNS:
        build_64_patterns();
        break;
    case LT_SEQ_TORTURE:
        build_seq_torture();
        break;
    case LT_LOFI:
        build_lofi();
        break;
    case LT_TRAP:
        build_trap();
        break;
    case LT_SOUL:
        build_soul();
        break;
    default:
        build_stress();
        break;
    }
    pick(0);
    if (core_commit(c)) {
        fprintf(stderr, "loadtests: MEMORY FULL at the last commit\n");
        E++;
    }
    core_store_mutes(c);
    return E ? -1 : 0;
}
