/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The four load-test projects (tools/loadtests.h). Every edit goes through the calls the FM-1's own controls make,
 * so a project here is one a person could have built on the device and saved:
 *   CPU MAX      all 12 tracks on internal engines, 4-note chords held over each other, two inserts a track, both
 *                sends up, the master's slots and chain busy, 44 kHz everywhere: where the governor sheds
 *   DENSE BEAT   a busy boom-bap / trap hybrid in C minor (a listening test too): 22-sound kit, hat ratchets,
 *                ghost notes, conditions, a sub-bass line, min9 keys with arp steps, a pad, a filtered lead, bells,
 *                about 300 locks in A1, step-FX punch-ins, 4 patterns of 32 / 64 steps
 *   64 PATTERNS  every pattern filled (lengths, densities and locks varied), the bank packed to its last lock
 *   SEQ TORTURE  polymeter (5 .. 64), ratchets of 8 with ramps, x8 step arps, micro-timing at both ends, every
 *                condition, 4-note chords, live arps set, a 1/32 kit, 170 BPM, MIDI notes on channel 12 */
#include "loadtests.h"
#include <stdio.h>
#include <string.h>
#include "fx/fx.h"
#include "voice/chain.h"

const char *const LT_NAMES[LT_COUNT] = {"CPU MAX", "DENSE BEAT", "64 PATTERNS", "SEQ TORTURE"};
const char *const LT_FILES[LT_COUNT] = {"cpu-max", "dense-beat", "64-patterns", "seq-torture"};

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

static void engine(uint32_t t, uint32_t eng)
{
    if (core_set_engine(C, t, eng)) {
        fprintf(stderr, "loadtests: track %u refused engine %u\n", t + 1u, eng);
        E++;
    }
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
    for (k = 0; k < GROOVE_CHORD && notes[k]; k++)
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

static void pick(uint32_t idx)
{
    if (core_pick_pattern(C, idx)) {
        fprintf(stderr, "loadtests: pattern %u refused (MEMORY FULL)\n", idx + 1u);
        E++;
    }
}

static void sfx(uint32_t step, uint32_t id, uint32_t quarters)
{
    core_sfx_put(C, step, id, quarters, 0);   /* (the project's values: the punch-in's knobs) */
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
                                               ENG_FM2, ENG_WAVETABLE, ENG_STRINGS, ENG_CHOIR, ENG_BRASS};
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
    set(8, PG_ENGINE, "UNISON", 3);   /* WAVETABLE at its widest */
    set(8, PG_ENGINE, "DETUNE", 40);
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
        kset(0, s, PG_KIT, "SEND A", 40);
        kset(0, s, PG_KIT, "SEND B", 50);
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
            lock(T_KIT, DK_SNAP, o + 12u, PG_KIT, "SEND B", 70);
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
            lock(T_KEYS, 0, o + 11u, PG_MIX, "SEND B", 50);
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
                    lock(T_LEAD, 0, o + LS[k], PG_MIX, "SEND A", 80);   /* a delay throw */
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
                lock(T_BELL, 0, o + BS[k], PG_MIX, "SEND A", 30 + (int32_t)k * 20);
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
    kset(T_KIT, DK_SNARE, PG_KIT, "SEND B", 22);
    kset(T_KIT, DK_CLAP, PG_KIT, "SEND B", 30);
    kset(T_KIT, DK_SNAP, PG_KIT, "SEND B", 40);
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
    static const char *const MEL[] = {"CUTOFF", "RESO", "VOL", "PAN", "SEND A", "SEND B"};
    uint32_t w = rnd(6);
    if (project_is_kit(C->prj, t)) {
        if (w < 2u)
            lock(t, sound, step, PG_DRUM, w ? "DECAY" : "TUNE", (int32_t)rnd(128));
        else
            lock(t, sound, step, PG_KIT, w == 2u ? "LEVEL" : w == 3u ? "PAN" : w == 4u ? "SEND A" : "SEND B",
                 w == 3u ? (int32_t)rnd(101) - 50 : (int32_t)rnd(128));
        return;
    }
    lock(t, 0, step, w < 2u ? PG_FILTER : PG_MIX, MEL[w],
         w == 3u ? (int32_t)rnd(101) - 50 : w == 1u ? (int32_t)rnd(101) : 20 + (int32_t)rnd(108));
}

static uint32_t p64_cap;              /* the packed bytes a pattern's own content may take (the bank's 24 KB / 64) */
static int p64_fits(uint32_t more) { return (uint32_t)pattern_packed_size(core_pat(C)) + more <= p64_cap; }

static void p64_pattern(uint32_t idx)
{
    static const uint8_t LENS[] = {8, 12, 16, 16, 16, 24, 32, 32, 48, 64};
    static const uint8_t MEL[] = {1, 2, 3, 4, 8, 9, 5};
    uint32_t len, dens, t, s, k, i, nmel, kitcap;
    rng_s = 0x9E3779B9u ^ (idx * 2654435761u);
    len = LENS[rnd(sizeof LENS)];
    dens = 15u + rnd(80);             /* sparse .. busy */
    p64_cap = 150u + rnd(200);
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
                                               ENG_VA, ENG_ORGAN, ENG_FM2, ENG_WAVETABLE, ENG_MIDI};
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
        l->chord = (uint8_t)(CHD_TRIAD + t % (CHD_COUNT - 1u));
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
    default:
        build_seq_torture();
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
