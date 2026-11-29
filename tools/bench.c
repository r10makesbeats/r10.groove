/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The CPU bench (tools/bench.sh; docs/DESIGN.md § Voices): fm1-base cannot time device code on the host, so it
 * calibrates. Felucca measured its ANALOG engine on the FM-1 at 17 % of one core for 8 voices (2.125 % a voice);
 * this times ANALOG here (bench_fe.c) and our voices the same way, and reports each as "% of one device core a
 * voice" = its host time / ANALOG's host time x 2.125 %. An estimate: see the notes it prints. Host only. */
#include <stdio.h>
#include <time.h>
#include "groove.h"
#include "core/core.h"
#include "voice/chain.h"
#include "engines/va.h"
#include "engines/fm2.h"
#include "engines/bass.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "engines/keys.h"

void fe_bench(uint32_t blocks);

static project_t prj;
static pattern_t pats[2];
static core_t core;
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u], clip_buf[GROOVE_UNDO_BYTES / 4u];
static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u];
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u];   /* the STRINGS slots */
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u];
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

static double best(void (*fn)(void))
{
    double b = 1e9;
    int i;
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
static void run_core(void)
{
    uint32_t b;
    vsum = esum = 0.0;
    core_register_params();
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    project_defaults(&prj);
    core_init(&core, &prj, &pats[0], &pats[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, 0);
    core_attach(&core, fx_mem, sizeof fx_mem, &fx_bufs);
    if (setup)
        setup();
    core_render(&core, L, R, GROOVE_BLOCK);
    for (b = 0; b < BLOCKS; b++) {
        if (again && b % 32u == 31u)
            again();
        core_render(&core, L, R, GROOVE_BLOCK);
        vsum += (double)vpool_voices(&core.vp);
        esum += (double)core.mix.total_pm;
    }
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
    for (k = 0; k < 8u; k++)
        seq_live(&core.seq, 0, s0 + k, k, 100);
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
static void a_keys(void)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        seq_live(&core.seq, 2, 2, 48u + 5u * i, 0);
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
    for (i = 0; i < VPOOL_CAP[ENG_VA]; i++)
        seq_live(&core.seq, 3, 3, 50u + 4u * i, 100);
    for (i = 0; i < VPOOL_CAP[ENG_FM2]; i++)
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
static void s_busy_worst(void)
{
    s_kit_filter();
    s_bass_filter();
    s_va_worst();
    s_fm_worst();
    busy_notes();
}

int main(void)
{
    static const struct { const char *name; void (*fn)(void), (*again)(void); } S[] = {
        {"KIT, 8 sounds (open filter)", s_kit, a_kit},
        {"KIT + filter", s_kit_filter, a_kit},
        {"BASS (open filter)", s_bass, a_bass},
        {"BASS + filter, env", s_bass_filter, a_bass},
        {"VA default (saw x2, open filter)", s_va, 0},
        {"VA + filter, env, LFO", s_va_filter, 0},
        {"VA worst (pulse+sync+sub+noise, filter)", s_va_worst, 0},
        {"FM2 default (open filter)", s_fm, 0},
        {"FM2 + filter, env, LFO", s_fm_filter, 0},
        {"FM2 worst (feedback, half-sine, filter)", s_fm_worst, 0},
        {"KEYS (tine), 4 struck every 186 ms", s_keys, a_keys},
        {"STRINGS bowed, held", s_bowed, 0},
        {"STRINGS plucked, re-plucked every 186 ms", s_plucked, a_plucked},
        {"BRASS (trumpet), held", s_brass, 0},
    };
    double fe = best(run_fe) / (8.0 * BLOCKS), base;
    unsigned i;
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
    for (i = 0; i < sizeof S / sizeof S[0]; i++) {
        double t, v;
        double avg;
        setup = S[i].fn;
        again = S[i].again;
        t = best(run_core) / BLOCKS;
        avg = vsum / BLOCKS;          /* the voices sounding on average (one-shots end, then come again) */
        v = (t - base) / (avg > 0.1 ? avg : 1.0);
        printf("  %-44s %10.0f %11.2f%%  (%.1f voices)\n", S[i].name, v * 1e9, v / fe * ANALOG_DEVICE_PCT, avg);
    }
    {
        static const struct { const char *name; void (*fn)(void), (*again)(void); } B[] = {
            {"the starter (kit, bass, keys chords), a block", s_starter, a_starter},
            {"the starter + FX (3 inserts, 2 sends, master)", s_starter_fx, a_starter},
            {"busy pattern, a block", s_busy, a_busy},
            {"busy pattern, worst settings, a block", s_busy_worst, a_busy},
        };
        for (i = 0; i < sizeof B / sizeof B[0]; i++) {
            double t;
            setup = B[i].fn;
            again = B[i].again;
            t = best(run_core) / BLOCKS;
            printf("  %-44s %10.0f %11.2f%%  (%.1f voices; the meter's estimate %.1f %%)\n", B[i].name, t * 1e9,
                   t / fe * ANALOG_DEVICE_PCT, vsum / BLOCKS, esum / BLOCKS / 10.0);
        }
    }
    printf("notes: ANALOG is fixed point and ours float; the device's single-precision FPU may cost our voices more\n"
           "than the host ratio says. Felucca's 17 %% includes its voice, mod and FX overhead (so ANALOG alone is\n"
           "cheaper than 2.1 %%, and these numbers lean high). Measure on the device in slice 7.\n");
    return 0;
}
