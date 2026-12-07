/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The CPU bench (tools/bench.sh; docs/DESIGN.md § Voices): fm1-base cannot time device code on the host, so it
 * calibrates. Felucca measured its ANALOG engine on the FM-1 at 17 % of one core for 8 voices (2.125 % a voice);
 * this times ANALOG here (bench_fe.c) and our voices the same way, and reports each as "% of one device core a
 * voice" = its host time / ANALOG's host time x 2.125 %. An estimate: see the notes it prints. Host only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "groove.h"
#include "core/core.h"
#include "voice/chain.h"
#include "engines/va.h"
#include "engines/fm2.h"
#include "engines/bass.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "engines/choir.h"
#include "engines/piano.h"
#include "engines/horn.h"
#include "engines/keys.h"
#include "engines/sub.h"
#include "engines/organ.h"
#include "engines/mallets.h"
#include "engines/ensemble.h"
#include "engines/flute.h"
#include "engines/wavetable.h"
#include "engines/texture.h"
#include "engines/kit.h"

void fe_bench(uint32_t blocks);

static project_t prj;
static pattern_t pats[2];
static core_t core;
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u], clip_buf[GROOVE_UNDO_BYTES / 4u];
static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u];
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u];   /* the STRINGS slots */
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u];
static uint32_t choir_mem[GROOVE_CHOIR_SLOTS * CHOIR_SLOT_BYTES / 4u];
static uint32_t piano_mem[GROOVE_PIANO_SLOTS * PIANO_SLOT_BYTES / 4u];
static uint32_t fx_mem[MIX_MEM_BYTES / 4u];
static mix_bufs_t fx_bufs;

#define BLOCKS 3000u
#define ANALOG_DEVICE_PCT (17.0 / 8.0)

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* BENCH_HASH=1 (the CPU pass's null test): every run once, and what it rendered printed as a hash in place of
 * timing it, so two builds' outputs compare bit for bit (the timings it prints then mean nothing) */
static int hash_mode;
/* BENCH_ONLY=voices,kit,pin,ins,rate,mix: only those sections (default all) */
static const char *only;
static int part(const char *name)
{
    const char *o = only;
    size_t k = strlen(name);
    if (!o)
        return 1;
    while (*o) {
        if (!strncmp(o, name, k) && (o[k] == ',' || o[k] == 0))
            return 1;
        while (*o && *o != ',')
            o++;
        if (*o == ',')
            o++;
    }
    return 0;
}
static uint32_t hacc, hidx;
static void hmix(const float *x, uint32_t n)
{
    uint32_t i, u;
    for (i = 0; i < n; i++) {
        memcpy(&u, &x[i], 4);
        hacc = (hacc ^ u) * 16777619u;
    }
}
static void hdone(const char *what)
{
    if (hash_mode)
        printf("hash %4u %-5s %08x\n", (unsigned)hidx++, what, (unsigned)hacc);
    hacc = 2166136261u;
}

static double best(void (*fn)(void))
{
    double b = 1e9;
    int i;
    if (hash_mode) {
        fn();
        return 1.0;
    }
    for (i = 0; i < 7; i++) {
        double t0 = now(), t;
        fn();
        t = now() - t0;
        b = t < b ? t : b;
    }
    return b;
}

static void run_fe(void) { fe_bench(BLOCKS); }

/* a scenario: a fresh machine, setup() sets parameters and holds notes, then BLOCKS blocks render */
static void (*setup)(void);
static void (*again)(void);           /* every 32 blocks (186 ms): new hits for the one-shots */
static double vsum;                   /* voices sounding, summed over the blocks */
static double esum;                   /* the core's own estimate (mix.total_pm), summed over the blocks */
static double e2sum[2];               /* .. each core's share of it (two cores) */
static double esmax[2];               /* .. its worst block */
static uint32_t lofi_rate, lofi_grit; /* the project's lo-fi rate for every track (docs/DESIGN.md § Lo-fi rate) */
/* two cores (docs/DESIGN.md § Render): the job runs here at once, timed; the first core's time is the rest */
static int two;
static double job_t;
/* the first core's clock (core_render's hk.ticks, for its balance): real time less the job's, which ran inline
 * here; a wait then lasts what the job took past the first core's share, as on the device */
static double v_off, v_run, d_job;
static double vnow(void) { return now() - v_off; }
static uint32_t vticks(void) { return (uint32_t)(int64_t)(vnow() * 24e6); }
static int on2(void) { return two; }
static int run2(void (*fn)(uint32_t), uint32_t arg)
{
    double t0 = now();
    v_run = vnow();
    fn(arg);
    d_job = now() - t0;
    job_t += d_job;
    v_off += d_job;
    return 1;
}
static int wait2(void)
{
    double d1 = vnow() - v_run;
    if (d_job > d1)
        v_off -= d_job - d1;          /* waiting for the job */
    return 0;
}
static void run_core(void)
{
    uint32_t b, i;
    vsum = esum = 0.0;
    core_register_params();
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    choir_attach(choir_mem, sizeof choir_mem);
    piano_attach(piano_mem, sizeof piano_mem);
    project_defaults(&prj);
    core_init(&core, &prj, &pats[0], &pats[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, 0);
    core_attach(&core, fx_mem, sizeof fx_mem, &fx_bufs);
    core.hk.cpu2_on = on2;
    core.hk.cpu2_run = run2;
    core.hk.cpu2_wait = wait2;
    core.hk.ticks = vticks;
    prj.lofi.rate = (uint8_t)lofi_rate;
    prj.lofi.grit = (uint8_t)lofi_grit;
    if (setup)
        setup();
    core_render(&core, L, R, GROOVE_BLOCK);
    job_t = 0.0;
    e2sum[0] = e2sum[1] = esmax[0] = esmax[1] = 0.0;
    for (b = 0; b < BLOCKS; b++) {
        if (again && b % 32u == 31u)
            again();
        core_render(&core, L, R, GROOVE_BLOCK);
        hmix(L, GROOVE_BLOCK), hmix(R, GROOVE_BLOCK);
        vsum += (double)vpool_voices(&core.vp);
        esum += (double)core.mix.total_pm;
        for (i = 0; i < 2u; i++) {
            e2sum[i] += (double)core.mix.core_pm[i];
            if ((double)core.mix.core_pm[i] > esmax[i])
                esmax[i] = (double)core.mix.core_pm[i];
        }
    }
    hdone("core");
}

static uint32_t voices;
static void hold(uint32_t t, uint32_t n)
{
    uint32_t i, cap = VPOOL_CAP[prj.trk[t].engine];
    for (i = 0; i < n; i++)
        seq_live(&core.seq, t, t, 48u + 5u * i, 100);
    voices = n < cap ? n : cap;
}
static void set(uint32_t t, uint32_t pid, int32_t v) { project_set_base(&prj, t, 0, pid, v); }

static void s_none(void) { voices = 0; }
static void s_va(void) { hold(3, 6); }
static void s_va_filter(void)
{
    set(3, PID_FILTER + CH_CUTOFF, 80);
    set(3, PID_FILTER + CH_RESO, 50);
    set(3, PID_FILTER + CH_ENVAMT, 40);
    set(3, PID_LFO1 + CH_DEPTH, 20);
    hold(3, 6);
}
static void s_va_worst(void)
{
    set(3, PID_ENGINE + VA_WAVE1, VA_PULSE);
    set(3, PID_ENGINE + VA_WAVE2, VA_SAW);
    set(3, PID_ENGINE + VA_SHAPE, 20);
    set(3, PID_ENGINE + VA_SYNC, 1);
    set(3, PID_ENGINE + VA_SEMI2, 7);
    set(3, PID_ENGINE + VA_SUB, 60);
    set(3, PID_ENGINE + VA_NOISE, 30);
    s_va_filter();
}
static void s_fm(void) { hold(4, 6); }
static void s_fm_filter(void)
{
    set(4, PID_FILTER + CH_CUTOFF, 80);
    set(4, PID_FILTER + CH_RESO, 50);
    set(4, PID_FILTER + CH_ENVAMT, 40);
    set(4, PID_LFO1 + CH_DEPTH, 20);
    hold(4, 6);
}
static void s_fm_worst(void)
{
    set(4, PID_ENGINE + FM2_FEEDBK, 60);
    set(4, PID_ENGINE + FM2_MWAVE, FM2_HALF);
    set(4, PID_FILTER + CH_CUTOFF, 80);
    set(4, PID_FILTER + CH_RESO, 50);
    set(4, PID_LFO1 + CH_DEPTH, 20);
    hold(4, 6);
}

/* the kit: 8 sounds hit together every 186 ms (kick, snare, clap, hats, toms), at their defaults */
static void kit_hits(void)
{
    uint32_t s0 = project_lane0(&prj, 0), k;
    for (k = 0; k < 8u; k++) {        /* the last hit's note-off first, as the sequencer sends it (released: a full
                                       * pool steals those first, not the held chords) */
        seq_live(&core.seq, 0, s0 + k, k, 0);
        seq_live(&core.seq, 0, s0 + k, k, 100);
    }
}
static void s_kit(void) { kit_hits(); }
static void s_kit_filter(void)
{
    set(0, PID_FILTER + CH_CUTOFF, 90);
    set(0, PID_FILTER + CH_RESO, 30);
    kit_hits();
}
/* the bass: notes re-plucked every 186 ms, up to its cap at once */
static uint32_t bnote;
static void bass_hits(void)
{
    seq_live(&core.seq, 1, 1, 28u + (bnote++ % 12u), 110);
}
static void s_bass(void) { bass_hits(); }
static void s_bass_filter(void)
{
    set(1, PID_FILTER + CH_CUTOFF, 80);
    set(1, PID_FILTER + CH_ENVAMT, 40);
    bass_hits();
}
/* KEYS, STRINGS, BRASS: chords held (keys re-struck every 186 ms: a struck note decays) */
static void s_keys(void) { hold(2, 4); }
/* the track's tuning under an LFO (2026-11-30: LFO 1 on PITCH, a vibrato): every control tick re-runs the engine's
 * hook (a retune of its rotations or its period) */
static void vib(uint32_t t)
{
    set(t, PID_LFO1 + CH_DEST, PID_PITCH);
    set(t, PID_LFO1 + CH_RATE, 87);
    set(t, PID_LFO1 + CH_DEPTH, 1);
}
static void s_keys_vib(void)
{
    vib(2);
    hold(2, 4);
}
static void s_bass_vib(void)
{
    vib(1);
    bass_hits();
}
static void a_keys(void)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        seq_live(&core.seq, 2, 2, 48u + 5u * i, 0);
    hold(2, 4);
}
static void s_keys_reed(void)
{
    set(2, PID_ENGINE + KEYS_MODEL, KEYS_REED);
    hold(2, 4);
}
static void s_keys_toy(void)
{
    set(2, PID_ENGINE + KEYS_MODEL, KEYS_TOY);
    hold(2, 4);
}
static void s_keys_clav(void)
{
    set(2, PID_ENGINE + KEYS_MODEL, KEYS_CLAV);
    hold(2, 4);
}
static void s_bowed(void)
{
    set(5, PID_ENGINE + STR_MODE, STR_BOWED);
    hold(5, VPOOL_CAP[ENG_STRINGS]);
}
static void s_plucked(void)
{
    set(5, PID_ENGINE + STR_MODE, STR_PLUCKED);
    hold(5, VPOOL_CAP[ENG_STRINGS]);
}
static void a_plucked(void)
{
    uint32_t i;
    for (i = 0; i < VPOOL_CAP[ENG_STRINGS]; i++)
        seq_live(&core.seq, 5, 5, 48u + 5u * i, 0);
    hold(5, VPOOL_CAP[ENG_STRINGS]);
}
static void s_brass(void) { hold(6, 4); }
static void a_kit(void) { kit_hits(); }

/* one drum model alone: 4 sounds of it hit together every 186 ms, at its defaults (the per-model table: the
 * calibration's placeholders for models the device bench has not timed yet, tools/calibrate.py) */
static uint32_t kit_model;
static void km_hits(void)
{
    uint32_t s0 = project_lane0(&prj, 0), k;
    for (k = 0; k < 4u; k++) {
        seq_live(&core.seq, 0, s0 + k, k, 0);
        seq_live(&core.seq, 0, s0 + k, k, 100);
    }
}
/* the engine alone: 4 voices of kit_model, struck every 32 blocks, rendered as the pool does (64 frames a call) */
#define KE_BLOCKS 2048u
static int32_t ke_get(const void *c, uint32_t id)
{
    (void)c;
    return id == KP_MODEL ? (int32_t)kit_model : pid_drum_k(id) >= 0 && (uint32_t)pid_drum_k(id) < kit_params(kit_model)
                                                     ? KIT_TABLES[kit_model][pid_drum_k(id)].def : 0;
}
static float ke_sink;
static void run_kit_engine(void)
{
    static uint32_t st[4][ENGINE_VOICE_BYTES / 4u];
    static float x[GROOVE_CTL];
    engine_note_t n;
    uint32_t b, v, c, i;
    n.note = 0, n.vel = 100, n.accent = 0, n.kit = 1, n.lane = 0, n.legato = 0, n.rsv[0] = n.rsv[1] = 0;
    n.get = ke_get, n.ctx = 0, n.getf = 0;
    n.pitch = n.rel = 0.0f;
    engine_note_rate(&n, 0);
    for (b = 0; b < KE_BLOCKS; b++) {
        if (!(b & 31u))
            for (v = 0; v < 4u; v++)
                KIT_OPS.note_on(st[v], &n);
        for (v = 0; v < 4u; v++)
            for (c = 0; c < GROOVE_BLOCK / GROOVE_CTL; c++) {
                for (i = 0; i < GROOVE_CTL; i++)
                    x[i] = 0.0f;
                KIT_OPS.render(st[v], x, GROOVE_CTL);
                hmix(x, GROOVE_CTL);
                ke_sink += x[7];
            }
    }
    hdone("kit");
}
static void s_kit_model(void)
{
    uint32_t k;
    for (k = 0; k < 4u; k++)
        project_reset_sound(&prj, 0, k, kit_model);
    km_hits();
}
static void a_bass(void) { bass_hits(); }
static void a_busy(void)
{
    kit_hits();
    bass_hits();
}

/* the busy pattern (docs/DESIGN.md § Voices): the kit's 8 sounds hitting, the bass, and the VA and FM2 at their
 * caps (chords), the filter, its envelope and an LFO on every melodic track; worst: the synths' dearest settings */
static void busy_notes(void)
{
    uint32_t i;
    seq_init(&core.seq, &prj, &pats[0], &pats[1]);   /* (the scenario's own holds out: these replace them) */
    kit_hits();
    bass_hits();
    for (i = 0; i < 4u; i++)          /* (4-note chords, the scenario as it always was: the caps are 6 since 0.4.2) */
        seq_live(&core.seq, 3, 3, 50u + 4u * i, 100);
    for (i = 0; i < 4u; i++)
        seq_live(&core.seq, 4, 4, 52u + 3u * i, 100);
}
static void s_busy(void)
{
    s_bass_filter();
    s_va_filter();
    s_fm_filter();
    busy_notes();
}
static void s_starter(void)            /* the first boot: kit, bass, the keys' chords */
{
    seq_init(&core.seq, &prj, &pats[0], &pats[1]);
    kit_hits();
    bass_hits();
    hold(2, 4);
}
/* the starter with a typical FX setup: 3 inserts (COMP on the kit, SAT on the bass, CHORUS on the keys), both sends
 * from the keys (and the bass to the reverb), the master's chain at its defaults (always on) */
static void s_starter_fx(void)
{
    project_set_insert(&prj, 0, 0, FX_COMP);
    project_set_insert(&prj, 1, 0, FX_SAT);
    project_set_insert(&prj, 2, 0, FX_CHORUS);
    set(2, PID_SEND_A, 30);
    set(2, PID_SEND_B, 40);
    set(1, PID_SEND_B, 15);
    s_starter();
}
static void a_starter(void)
{
    a_busy();
    a_keys();
}
/* every track playing (docs/DESIGN.md § CPU budget, slice 7): the busy pattern plus KEYS chords, the STRINGS pad,
 * BRASS stabs (3-note chords: the pool's 24 voices about full), the typical FX: COMP on the kit, SAT on the bass, CHORUS on the
 * keys, DJ FILTER on the strings, TAPE on the lead, both sends from four tracks, the master's chain */
static void all_notes(void)          /* 3-note chords (2 on the brass): with the kit and bass, the 24 voices */
{
    uint32_t i;
    seq_init(&core.seq, &prj, &pats[0], &pats[1]);
    kit_hits();
    bass_hits();
    for (i = 0; i < 3u; i++) {
        seq_live(&core.seq, 2, 2, 48u + 5u * i, 100);
        seq_live(&core.seq, 3, 3, 50u + 4u * i, 100);
        seq_live(&core.seq, 4, 4, 52u + 3u * i, 100);
        seq_live(&core.seq, 5, 5, 41u + 7u * i, 90);
    }
    for (i = 0; i < 2u; i++)
        seq_live(&core.seq, 6, 6, 60u + 4u * i, 100);
}
static void s_all(void)
{
    project_set_insert(&prj, 0, 0, FX_COMP);
    project_set_insert(&prj, 1, 0, FX_SAT);
    project_set_insert(&prj, 2, 0, FX_CHORUS);
    project_set_insert(&prj, 3, 0, FX_TAPE);
    project_set_insert(&prj, 5, 0, FX_DJFILTER);
    set(2, PID_SEND_A, 30);
    set(2, PID_SEND_B, 40);
    set(3, PID_SEND_A, 40);
    set(4, PID_SEND_B, 30);
    set(5, PID_SEND_B, 50);
    s_bass_filter();
    s_va_filter();
    s_fm_filter();
    all_notes();
}
static void a_all(void)               /* the kit and bass hit again, the keys struck again (3) */
{
    uint32_t i;
    a_busy();
    for (i = 0; i < 3u; i++)
        seq_live(&core.seq, 2, 2, 48u + 5u * i, 0);
    for (i = 0; i < 3u; i++)
        seq_live(&core.seq, 2, 2, 48u + 5u * i, 100);
}
static void s_all_worst(void)
{
    s_kit_filter();
    s_va_worst();
    s_fm_worst();
    s_all();
}
static void s_busy_worst(void)
{
    s_kit_filter();
    s_bass_filter();
    s_va_worst();
    s_fm_worst();
    busy_notes();
}

/* the slice-2 engines on track 4: SUB (one voice held; the worst re-struck in RETRIG), ORGAN chords (the default
 * registration, every drawbar out with percussion, leakage, click and the scanner), MALLETS (4 struck every 186 ms
 * per model), ENSEMBLE (a held 4-note chord, its ensemble on) */
static void eng3(uint32_t e) { core_set_engine(&core, 3, e); }
static void a_t3(void)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        seq_live(&core.seq, 3, 3, 48u + 5u * i, 0);
    hold(3, 4);
}
static void s_sub(void)
{
    eng3(ENG_SUB);
    seq_live(&core.seq, 3, 3, 36, 100);
}
static void a_sub(void)
{
    seq_live(&core.seq, 3, 3, 36u + (bnote % 7u), 0);
    seq_live(&core.seq, 3, 3, 36u + (++bnote % 7u), 110);
}
static void s_sub_worst(void)
{
    eng3(ENG_SUB);
    set(3, PID_ENGINE + SUB_MODE, SUB_RETRIG);
    set(3, PID_ENGINE + SUB_WAVE, 100);
    set(3, PID_ENGINE + SUB_HARM, 60);
    set(3, PID_ENGINE + SUB_DRIVE, 60);
    set(3, PID_ENGINE + SUB_CLICK, 100);
    set(3, PID_ENGINE + SUB_GLIDE, 40);
    seq_live(&core.seq, 3, 3, 36, 100);
}
static void s_organ(void)
{
    eng3(ENG_ORGAN);
    hold(3, 4);
}
static void s_organ_full(void)
{
    uint32_t i;
    eng3(ENG_ORGAN);
    for (i = 0; i < ORGAN_DRAWBARS; i++)
        set(3, PID_ENGINE + ORGAN_DB16 + i, 8);
    set(3, PID_ENGINE + ORGAN_LEAK, 100);
    set(3, PID_ENGINE + ORGAN_PERC, ORGAN_PERC_3RD);
    set(3, PID_ENGINE + ORGAN_CLICK, 100);
    set(3, PID_ENGINE + ORGAN_VIB, ORGAN_VIB_C3);
    hold(3, 8);
}
static uint32_t mal_model;
static void s_mallets(void)
{
    eng3(ENG_MALLETS);
    set(3, PID_ENGINE + MAL_MODEL, (int32_t)mal_model);
    set(3, PID_ENGINE + MAL_TREM, 40);
    hold(3, 4);
}
static void s_marimba(void) { mal_model = MAL_MARIMBA, s_mallets(); }
static void s_vibes(void) { mal_model = MAL_VIBES, s_mallets(); }
static void s_vibes_vib(void)
{
    vib(3);
    mal_model = MAL_VIBES, s_mallets();
}
static void s_kalimba(void) { mal_model = MAL_KALIMBA, s_mallets(); }
static void s_pan(void) { mal_model = MAL_STEELPAN, s_mallets(); }
static void s_glock(void) { mal_model = MAL_GLOCK, s_mallets(); }
static void s_xylo(void) { mal_model = MAL_XYLO, s_mallets(); }
static void s_ensemble(void)
{
    eng3(ENG_ENSEMBLE);
    set(3, PID_ENGINE + ENS_DEPTH, 100);
    hold(3, 4);
}

/* the slice-3 engines on track 4: FLUTE (POLY, 4 held, vibrato on), CHOIR (4 held: one singer, a section of four),
 * WAVETABLE (4 held: the default; the dearest: three in unison, MIRROR, the sub), TEXTURE (one bed held, each at
 * DENSITY 100) */
static void s_flute(void)
{
    eng3(ENG_FLUTE);
    set(3, PID_ENGINE + FL_MODE, FL_POLY);
    set(3, PID_ENGINE + FL_VIB, 60);
    set(3, PID_ENGINE + FL_VDELAY, 0);
    hold(3, 4);
}
static void s_choir1(void)
{
    eng3(ENG_CHOIR);
    set(3, PID_ENGINE + CHR_SIZE, 1);
    hold(3, 4);
}
static void s_choir4(void)
{
    eng3(ENG_CHOIR);
    set(3, PID_ENGINE + CHR_SIZE, 4);
    hold(3, 4);
}
static void s_wt(void)
{
    eng3(ENG_WAVETABLE);
    set(3, PID_ENGINE + WT_POS, 50);
    hold(3, 4);
}
static void s_wt_uni3(void)
{
    eng3(ENG_WAVETABLE);
    set(3, PID_ENGINE + WT_POS, 50);
    set(3, PID_ENGINE + WT_UNISON, 3);
    hold(3, 4);
}
static void s_wt_mirror(void)
{
    eng3(ENG_WAVETABLE);
    set(3, PID_ENGINE + WT_POS, 50);
    set(3, PID_ENGINE + WT_WMODE, WT_MIRROR);
    set(3, PID_ENGINE + WT_WARP, 60);
    hold(3, 4);
}
static void s_wt_worst(void)
{
    eng3(ENG_WAVETABLE);
    set(3, PID_ENGINE + WT_UNISON, 3);
    set(3, PID_ENGINE + WT_WMODE, WT_MIRROR);
    set(3, PID_ENGINE + WT_WARP, 60);
    set(3, PID_ENGINE + WT_SUB, 50);
    hold(3, 4);
}
/* PIANO: four struck every 186 ms (C3 F3 A#3 D#4: twelve modes a voice there, the most); bare hammers and every
 * mix-in up: the brightest strike (no partial under the threshold) */
static void s_piano(void)
{
    eng3(ENG_PIANO);
    hold(3, 4);
}
static void s_piano_bare(void)
{
    eng3(ENG_PIANO);
    set(3, PID_ENGINE + PNO_FELT, 0);
    set(3, PID_ENGINE + PNO_HAMMER, 100);
    set(3, PID_ENGINE + PNO_PEDAL, 100);
    set(3, PID_ENGINE + PNO_AGE, 100);
    hold(3, 4);
}
/* HORN (0.4.0): four held, three reeds each (the default) */
static void s_horn(void)
{
    eng3(ENG_HORN);
    hold(3, 4);
}
static uint32_t tx_model;
static void s_texture(void)
{
    eng3(ENG_TEXTURE);
    set(3, PID_ENGINE + TX_MODEL, (int32_t)tx_model);
    set(3, PID_ENGINE + TX_DENSITY, 100);
    hold(3, 1);
}
static void s_vinyl(void) { tx_model = TX_VINYL, s_texture(); }
static void s_tape(void) { tx_model = TX_TAPE, s_texture(); }
static void s_rain(void) { tx_model = TX_RAIN, s_texture(); }
static void s_room(void) { tx_model = TX_ROOM, s_texture(); }
static void s_radio(void) { tx_model = TX_RADIO, s_texture(); }
static void s_fire(void) { tx_model = TX_FIRE, s_texture(); }

/* the post hooks alone (a track's, a block): ORGAN's scanner at C3, ENSEMBLE's ensemble at full depth */
static int16_t post_p[16];
static float post_get(const void *ctx, uint32_t pid) { (void)ctx; return (float)post_p[pid & 15u]; }
static uint32_t post_mem[ENGINE_POST_BYTES / 4u];
static const engine_post_t *post_hook;
static void run_post(void)
{
    static float x[GROOVE_BLOCK], y[GROOVE_BLOCK];
    uint32_t b, i, r = 1u;
    post_hook->reset(post_mem);
    for (b = 0; b < BLOCKS; b++) {
        for (i = 0; i < GROOVE_BLOCK; i++) {
            r = r * 1664525u + 1013904223u;
            x[i] = (float)(int32_t)r * (0.3f / 2147483648.0f);
        }
        post_hook->run(post_mem, x, y, GROOVE_BLOCK, post_get, 0);
        hmix(y, GROOVE_BLOCK);
    }
    hdone("post");
}
static double post_pct(uint32_t engine, const param_def_t *tab, uint32_t n, uint32_t pid, int32_t v, double fe)
{
    uint32_t i;
    for (i = 0; i < 16u; i++)
        post_p[i] = (int16_t)(i < n ? tab[i].def : 0);
    post_p[pid] = (int16_t)v;
    post_hook = engine_post(engine);
    return best(run_post) / BLOCKS / fe * ANALOG_DEVICE_PCT;
}

/* a punch-in alone on noise, a block's time (its defaults, or every value at its top) */
static fxp_t pin_b;
static uint8_t pin_cap[FXP_MEM_BYTES];
static uint32_t pin_id, pin_max;
static void run_pin(void)
{
    uint8_t v[FXP_NPAR];
    uint32_t b, i, s = 1u;
    fxp_init(&pin_b, pin_cap, sizeof pin_cap);
    fxp_defaults(pin_id, v);
    for (i = 0; pin_max && i < FXP_NPAR; i++)
        v[i] = (uint8_t)(FXP_PARAMS[pin_id][i].max - FXP_PARAMS[pin_id][i].min);
    pin_b.arm = 1u;
    for (b = 0; b < BLOCKS; b++) {
        if (b == 16u)
            fxp_engage(&pin_b, pin_id, v);
        for (i = 0; i < GROOVE_BLOCK; i++) {
            s = s * 1664525u + 1013904223u;
            L[i] = (float)(int32_t)s * (0.3f / 2147483648.0f);
            R[i] = -L[i];
        }
        fxp_process(&pin_b, L, R, GROOVE_BLOCK, 5500.0f);
        hmix(L, GROOVE_BLOCK), hmix(R, GROOVE_BLOCK);
    }
    hdone("pin");
}

/* an insert slot alone (fx/fx_insert.c) on noise, mono or stereo, at its defaults or the six new types' dearest
 * settings (as core/bench.c INS_MAX): tools/calibrate.py's HOST_FXI placeholders until a device bench */
static fxi_t ins_b;
static int16_t ins_mem[FXI_MEM_BYTES / 2u];
static uint32_t ins_type, ins_max, ins_st;
static const int16_t INS_DEAR[6][5][2] = {
    {{PH_STAGES, PH_12}, {PH_FDBK, 100}, {PH_STEREO, 100}, {PH_RATE, 100}, {-1, 0}},
    {{GT_MODE, GT_PAN}, {GT_RATE, GT_RATES - 1}, {GT_SWING, 75}, {GT_SHAPE, 100}, {-1, 0}},
    {{FZ_MODE, FZ_FOLD}, {FZ_DRIVE, 100}, {FZ_GATE, 60}, {FZ_TONE, 80}, {FZ_MIX, 70}},
    {{VS_DRIVE, 100}, {VS_NOISE, 100}, {VS_MIX, 70}, {-1, 0}, {-1, 0}},
    {{TR_SUSTAIN, 100}, {TR_CLIP, 100}, {TR_MIX, 70}, {-1, 0}, {-1, 0}},
    {{RM_SHAPE, RM_TRI}, {RM_SWEEP, 100}, {RM_KEY, 2}, {RM_MIX, 70}, {-1, 0}}};
static void run_ins(void)
{
    uint32_t b, i, s = 1u;
    fxi_init(&ins_b, ins_mem, FXI_MEM_BYTES);
    fxi_type(&ins_b, ins_type);
    if (ins_type == FX_EQ3)
        fxi_set(&ins_b, EQ_LOW, 6);
    if (ins_type == FX_DJFILTER)
        fxi_set(&ins_b, DJ_FILTER, -50);
    if (ins_max && ins_type >= FX_PHASER)
        for (i = 0; i < 5u && INS_DEAR[ins_type - FX_PHASER][i][0] >= 0; i++)
            fxi_set(&ins_b, (uint32_t)INS_DEAR[ins_type - FX_PHASER][i][0], (float)INS_DEAR[ins_type - FX_PHASER][i][1]);
    for (b = 0; b < BLOCKS; b++) {
        for (i = 0; i < GROOVE_BLOCK; i++) {
            s = s * 1664525u + 1013904223u;
            L[i] = (float)(int32_t)s * (0.3f / 2147483648.0f);
            R[i] = -L[i];
        }
        fxi_clock(&ins_b, (float)b * (float)GROOVE_BLOCK / 5500.0f, 5500.0f, 16u, 1u, 50u, 0);
        if (ins_type != FX_NONE) {
            if (ins_st)
                fxi_process(&ins_b, L, R, GROOVE_BLOCK);
            else
                fxi_process_mono(&ins_b, L, GROOVE_BLOCK);
        }
        hmix(L, GROOVE_BLOCK), hmix(R, GROOVE_BLOCK);
    }
    hdone("ins");
}

int main(void)
{
    static const struct { const char *name; void (*fn)(void), (*again)(void); } S[] = {
        {"KIT, 8 sounds (open filter)", s_kit, a_kit},
        {"KIT + filter", s_kit_filter, a_kit},
        {"BASS (open filter)", s_bass, a_bass},
        {"BASS + filter, env", s_bass_filter, a_bass},
        {"BASS + LFO on PITCH", s_bass_vib, a_bass},
        {"VA default (saw x2, open filter)", s_va, 0},
        {"VA + filter, env, LFO", s_va_filter, 0},
        {"VA worst (pulse+sync+sub+noise, filter)", s_va_worst, 0},
        {"FM2 default (open filter)", s_fm, 0},
        {"FM2 + filter, env, LFO", s_fm_filter, 0},
        {"FM2 worst (feedback, half-sine, filter)", s_fm_worst, 0},
        {"KEYS (tine), 4 struck every 186 ms", s_keys, a_keys},
        {"KEYS (reed), 4 struck every 186 ms", s_keys_reed, a_keys},
        {"KEYS (toy), 4 struck every 186 ms", s_keys_toy, a_keys},
        {"KEYS (clav), 4 struck every 186 ms", s_keys_clav, a_keys},
        {"KEYS (tine) + LFO on PITCH, 4 struck", s_keys_vib, a_keys},
        {"STRINGS bowed, held", s_bowed, 0},
        {"STRINGS plucked, re-plucked every 186 ms", s_plucked, a_plucked},
        {"BRASS (trumpet), held", s_brass, 0},
        {"SUB, one held", s_sub, 0},
        {"SUB worst (RETRIG every 186 ms, all on)", s_sub_worst, a_sub},
        {"ORGAN default, 4 held", s_organ, 0},
        {"ORGAN full (all bars, perc, leak, C3), 8", s_organ_full, 0},
        {"MALLETS marimba, 4 struck every 186 ms", s_marimba, a_t3},
        {"MALLETS vibes, 4 struck every 186 ms", s_vibes, a_t3},
        {"MALLETS vibes + LFO on PITCH, 4 struck", s_vibes_vib, a_t3},
        {"MALLETS kalimba, 4 struck every 186 ms", s_kalimba, a_t3},
        {"MALLETS steel pan, 4 struck every 186 ms", s_pan, a_t3},
        {"MALLETS glock, 4 struck every 186 ms", s_glock, a_t3},
        {"MALLETS xylo, 4 struck every 186 ms", s_xylo, a_t3},
        {"ENSEMBLE, 4 held (+ its post / 4)", s_ensemble, 0},
        {"FLUTE POLY, 4 held (vibrato)", s_flute, 0},
        {"PIANO, 4 struck every 186 ms", s_piano, a_t3},
        {"PIANO bare (FELT 0, mix-ins up), 4 struck", s_piano_bare, a_t3},
        {"PIANO, 4 held", s_piano, 0},
        {"HORN three reeds, 4 held", s_horn, 0},
        {"CHOIR one singer, 4 held", s_choir1, 0},
        {"CHOIR four singers, 4 held", s_choir4, 0},
        {"WAVETABLE default, 4 held", s_wt, 0},
        {"WAVETABLE unison 3, 4 held", s_wt_uni3, 0},
        {"WAVETABLE MIRROR 60, 4 held", s_wt_mirror, 0},
        {"WAVETABLE worst (unison 3, MIRROR, sub), 4", s_wt_worst, 0},
        {"TEXTURE vinyl (DENSITY 100)", s_vinyl, 0},
        {"TEXTURE tape", s_tape, 0},
        {"TEXTURE rain (DENSITY 100)", s_rain, 0},
        {"TEXTURE room", s_room, 0},
        {"TEXTURE radio (DENSITY 100)", s_radio, 0},
        {"TEXTURE fire (DENSITY 100)", s_fire, 0},
    };
    double fe, base;
    unsigned i;
    hash_mode = getenv("BENCH_HASH") != 0;
    only = getenv("BENCH_ONLY");
    hacc = 2166136261u;
    fe = best(run_fe) / (8.0 * BLOCKS);
    setup = s_none;
    again = 0;
    base = best(run_core) / BLOCKS;
    printf("host: ANALOG %.0f ns a voice-block; the empty machine (seq + pool tick) %.0f ns a block\n", fe * 1e9,
           base * 1e9);
    printf("device estimate = host time / ANALOG's x %.3f %% (Felucca: ANALOG 8 voices = 17 %% of a core)\n",
           ANALOG_DEVICE_PCT);
    printf("  %-44s %10s %12s\n", "voice", "host ns", "% of core");
    printf("  %-44s %10.0f %11.2f%%\n", "empty machine, a block (not a voice)", base * 1e9,
           base / fe * ANALOG_DEVICE_PCT);
    for (i = 0; part("voices") && i < sizeof S / sizeof S[0]; i++) {
        double t, v;
        double avg;
        setup = S[i].fn;
        again = S[i].again;
        t = best(run_core) / BLOCKS;
        avg = vsum / BLOCKS;          /* the voices sounding on average (one-shots end, then come again) */
        v = (t - base) / (avg > 0.1 ? avg : 1.0);
        printf("  %-44s %10.0f %11.2f%%  (%.1f voices)\n", S[i].name, v * 1e9, v / fe * ANALOG_DEVICE_PCT, avg);
    }
    if (part("kit")) {   /* every drum model: its engine alone (4 voices struck every 186 ms, render only, timed as ANALOG is), and with
         * the chain's share a voice (the CLASSIC models' pool figure less their engine's, the median: what the
         * governor's KIT table counts). tools/calibrate.py HOST_KIT holds the second column of the newer families
         * as its placeholders (x 2.5) until the device bench times them */
        double eng[DRUM_COUNT], full[DRUM_COUNT], chain[DRUM_CLASSIC_N], ch;
        uint32_t a, b2, nc = 0;
        for (kit_model = 0; kit_model < DRUM_COUNT; kit_model++) {
            double t, avg;
            eng[kit_model] = best(run_kit_engine) / (4.0 * KE_BLOCKS) / fe * ANALOG_DEVICE_PCT;
            setup = s_kit_model;
            again = km_hits;
            t = best(run_core) / BLOCKS;
            avg = vsum / BLOCKS;
            full[kit_model] = (t - base) / (avg > 0.1 ? avg : 1.0) / fe * ANALOG_DEVICE_PCT;
            if (kit_model < DRUM_CLASSIC_N && !DRUM_CHOKE[kit_model] && avg > 3.5)   /* (4 sounding: no choke) */
                chain[nc++] = full[kit_model] - eng[kit_model];
        }
        for (a = 1; a < nc; a++)          /* (sort for the median) */
            for (b2 = a; b2 > 0 && chain[b2 - 1] > chain[b2]; b2--) {
                double x = chain[b2];
                chain[b2] = chain[b2 - 1];
                chain[b2 - 1] = x;
            }
        ch = nc ? chain[nc / 2] : 0.0;
        printf("KIT per model: %% of a core a voice, the engine alone / with the chain (%.2f %%, the median)\n", ch);
        for (kit_model = 0; kit_model < DRUM_COUNT; kit_model++)
            printf("  kit %2u %-7s %5.2f / %5.2f %%   (pool, 4 struck: %5.2f)\n", (unsigned)kit_model,
                   DRUM_NAMES[kit_model], eng[kit_model], eng[kit_model] + ch, full[kit_model]);
    }
    if (part("pin")) {   /* the punch-ins (fx/fx_punch.c), one sounding: tools/calibrate.py's placeholders until a device bench */
        static const char *const PN[FXP_COUNT] = FXP_NAMES;
        printf("punch-ins: %% of a core while one sounds (defaults / every value at its top), host\n");
        for (pin_id = 0; pin_id < FXP_COUNT; pin_id++) {
            double d, x;
            pin_max = 0;
            d = best(run_pin) / BLOCKS / fe * ANALOG_DEVICE_PCT;
            pin_max = 1;
            x = best(run_pin) / BLOCKS / fe * ANALOG_DEVICE_PCT;
            printf("  pin %2u %-7s %5.2f / %5.2f %%\n", (unsigned)pin_id, PN[pin_id], d, x);
        }
    }
    if (part("ins")) {   /* the inserts, one slot alone: defaults (typ) and the new types' dearest (max), mono / stereo */
        static const char *const IN[FX_INSERT_COUNT] = FX_INSERT_NAMES;
        double z;
        ins_type = FX_NONE;
        ins_st = 1;
        z = best(run_ins) / BLOCKS;   /* (the noise alone) */
        printf("inserts: %% of a core a slot (defaults mono / stereo, dearest mono / stereo), host\n");
        for (ins_type = 1; ins_type < FX_INSERT_COUNT; ins_type++) {
            double v[4];
            uint32_t q;
            for (q = 0; q < 4u; q++) {
                ins_max = q >> 1;
                ins_st = q & 1u;
                v[q] = (best(run_ins) / BLOCKS - z) / fe * ANALOG_DEVICE_PCT;
            }
            printf("  ins %2u %-10s %5.2f / %5.2f   %5.2f / %5.2f %%\n", (unsigned)ins_type, IN[ins_type], v[0], v[1],
                   v[2], v[3]);
        }
        ins_max = ins_st = 0;
    }
    if (part("rate")) {   /* the lo-fi rate: each voice at 22 and 11 kHz (CLEAN; GRIT on the VA), its cost against the full rate's */
        static const struct { const char *name; void (*fn)(void), (*again)(void); } R[] = {
            {"KIT, 8 sounds", s_kit, a_kit},
            {"BASS", s_bass, a_bass},
            {"VA + filter, env, LFO", s_va_filter, 0},
            {"FM2 default", s_fm, 0},
            {"KEYS (tine)", s_keys, a_keys},
            {"KEYS (clav)", s_keys_clav, a_keys},
            {"STRINGS bowed", s_bowed, 0},
            {"STRINGS plucked", s_plucked, a_plucked},
            {"BRASS (trumpet)", s_brass, 0},
            {"SUB worst", s_sub_worst, a_sub},
            {"ORGAN full", s_organ_full, 0},
            {"MALLETS vibes", s_vibes, a_t3},
            {"ENSEMBLE (+ its post / 4: full rate)", s_ensemble, 0},
            {"FLUTE POLY", s_flute, 0},
            {"CHOIR four singers", s_choir4, 0},
            {"WAVETABLE worst", s_wt_worst, 0},
            {"TEXTURE rain", s_rain, 0},
            {"PIANO", s_piano, a_t3},
            {"HORN", s_horn, 0},
        };
        double sum[3] = {0.0, 0.0, 0.0};
        printf("the post hooks, a track (engines/engine.h engine_post_t): ORGAN scanner C3 %.2f %%, ENSEMBLE depth 100 "
               "%.2f %%\n", post_pct(ENG_ORGAN, ORGAN_PARAMS, ORGAN_NPARAMS, ORGAN_VIB, ORGAN_VIB_C3, fe),
               post_pct(ENG_ENSEMBLE, ENSEMBLE_PARAMS, ENS_NPARAMS, ENS_DEPTH, 100, fe));
        printf("the lo-fi rate: %% of a core a voice at 44 / 22 / 11 kHz CLEAN (the factors against 44)\n");
        for (i = 0; i < sizeof R / sizeof R[0]; i++) {
            double v[3];
            uint32_t r;
            for (r = 0; r < 3u; r++) {
                double t, avg;
                lofi_rate = r;
                setup = R[i].fn;
                again = R[i].again;
                t = best(run_core) / BLOCKS;
                avg = vsum / BLOCKS;
                v[r] = (t - base) / (avg > 0.1 ? avg : 1.0) / fe * ANALOG_DEVICE_PCT;
            }
            lofi_rate = 0;
            printf("  %-44s %5.2f / %5.2f / %5.2f %%   x%.2f / x%.2f\n", R[i].name, v[0], v[1], v[2], v[1] / v[0],
                   v[2] / v[0]);
            sum[0] += v[0], sum[1] += v[1], sum[2] += v[2];
        }
        printf("  %-44s x%.2f / x%.2f (summed)\n", "all of them", sum[1] / sum[0], sum[2] / sum[0]);
        {   /* GRIT: no interpolator */
            double v[3];
            uint32_t r;
            for (r = 0; r < 3u; r++) {
                lofi_rate = r;
                lofi_grit = r != 0u;
                setup = s_va_filter;
                again = 0;
                v[r] = (best(run_core) / BLOCKS - base) / 4.0 / fe * ANALOG_DEVICE_PCT;
            }
            lofi_rate = lofi_grit = 0;
            printf("  %-44s %5.2f / %5.2f / %5.2f %%   x%.2f / x%.2f\n", "VA + filter, env, LFO, GRIT", v[0], v[1], v[2],
                   v[1] / v[0], v[2] / v[0]);
        }
    }
    if (part("mix")) {
        static const struct { const char *name; void (*fn)(void), (*again)(void); } B[] = {
            {"the starter (kit, bass, keys chords), a block", s_starter, a_starter},
            {"the starter + FX (3 inserts, 2 sends, master)", s_starter_fx, a_starter},
            {"busy pattern, a block", s_busy, a_busy},
            {"busy pattern, worst settings, a block", s_busy_worst, a_busy},
            {"all 8 tracks + typical FX, a block", s_all, a_all},
            {"all 8 tracks + FX, worst settings, a block", s_all_worst, a_all},
        };
        for (i = 0; i < sizeof B / sizeof B[0]; i++) {
            double t;
            setup = B[i].fn;
            again = B[i].again;
            t = best(run_core) / BLOCKS;
            printf("  %-44s %10.0f %11.2f%%  (%.1f voices; the meter's estimate %.1f %%)\n", B[i].name, t * 1e9,
                   t / fe * ANALOG_DEVICE_PCT, vsum / BLOCKS, esum / BLOCKS / 10.0);
        }
        /* two cores: the same scenarios split; each core's share (the job's time; the first core's: the rest) */
        printf("two cores (the split, docs/DESIGN.md § Render): %% of each device core, first / second\n");
        two = 1;
        for (i = 0; i < sizeof B / sizeof B[0]; i++) {
            double t, b = 1e9, j = 0.0;
            int k;
            setup = B[i].fn;
            again = B[i].again;
            for (k = 0; k < (hash_mode ? 1 : 7); k++) {   /* the best of 7, as best() */
                double t0 = now();
                run_core();
                t = now() - t0;
                if (t < b) {
                    b = t;
                    j = job_t;
                }
            }
            t = b / BLOCKS;
            j /= BLOCKS;
            printf("  %-44s %6.1f%% / %5.1f%%  (estimate %.1f / %.1f %%, worst block %.1f / %.1f %%)\n", B[i].name,
                   (t - j) / fe * ANALOG_DEVICE_PCT, j / fe * ANALOG_DEVICE_PCT, e2sum[0] / BLOCKS / 10.0,
                   e2sum[1] / BLOCKS / 10.0, esmax[0] / 10.0, esmax[1] / 10.0);
        }
        two = 0;
    }
    printf("notes: ANALOG is fixed point and ours float; the device's single-precision FPU may cost our voices more\n"
           "than the host ratio says. Felucca's 17 %% includes its voice, mod and FX overhead (so ANALOG alone is\n"
           "cheaper than 2.1 %%, and these numbers lean high). Measure on the device in slice 7.\n");
    return 0;
}
