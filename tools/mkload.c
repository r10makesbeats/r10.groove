/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* r10.groove_mkload: the load-test projects (tools/loadtests.h; docs/FIRST-PLAY.md § Export and backup) as .r10g
 * backups, built by the firmware's own model calls on the computer, and a check of any .r10g as the FM-1 would play
 * it. Host only: built by ./build.sh --host into app/build/host/r10.groove_mkload; tools/make_loadtests.sh drives it.
 *
 *   r10.groove_mkload OUTDIR                   cpu-max.r10g, dense-beat.r10g, 64-patterns.r10g, seq-torture.r10g,
 *                                              lofi.r10g, trap.r10g, soul.r10g
 *   r10.groove_mkload --check FILE [--loops N] load it (projfile_read + core_reload, as a LOAD does), check the round
 *                                              trip (the bytes a save would write again, each pattern unpacked and
 *                                              packed back the same; an older firmware's patterns repacked as a LOAD
 *                                              does, each the same pattern: the bank's bytes before and after), then
 *                                              play each pattern with a trig N loops (2)
 *                                              and print its peak (dBFS) and the governor's CPU estimate: each core's
 *                                              share as the FM-1 splits it (per mille of a core, average and worst
 *                                              block), the voices it shed and the blocks it found over a core, and
 *                                              the most voices sounding at once (of GROOVE_VOICES). CPU MODE LOW LAT
 *                                              (the FM-1's default since 0.2.6) unless --power; --ratio R1,R2[,R3]
 *                                              sets the governor's corrections (1,1,1: each core's parallel leg,
 *                                              then the first core's serial part; the device's telemetry and its
 *                                              bench's live rows show its own), which the split balances by. The
 *                                              second line a pattern: the block's path (0.2.9: the longer of the
 *                                              two legs, then the serial part), which the governor holds to 85 %.
 * The estimate is the voice / FX cost tables' (voice/cost_tables.h, calibrated on the device's bench) at the
 * governor's ratio 1 (the device corrects it by what it measures: docs/DESIGN.md § CPU budget). */
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "groove.h"
#include "core/core.h"
#include "engines/bass.h"
#include "engines/strings.h"
#include "engines/brass.h"
#include "engines/choir.h"
#include "engines/piano.h"
#include "store/projfile.h"
#include "loadtests.h"

static project_t prj;
static pattern_t pats[2], scratch;
static uint32_t undo_buf[GROOVE_UNDO_BYTES / 4u], clip_buf[GROOVE_UNDO_BYTES / 4u];
static core_t core;
static float bass_mem[GROOVE_BASS_LINES * BASS_LINE_BYTES / 4u];
static uint32_t strings_mem[GROOVE_STRINGS_SLOTS * STRINGS_SLOT_BYTES / 4u];
static uint32_t brass_mem[GROOVE_BRASS_SLOTS * BRASS_SLOT_BYTES / 4u];
static uint32_t choir_mem[GROOVE_CHOIR_SLOTS * CHOIR_SLOT_BYTES / 4u];
static uint32_t piano_mem[GROOVE_PIANO_SLOTS * PIANO_SLOT_BYTES / 4u];
static uint32_t fx_mem[MIX_MEM_BYTES / 4u];
static mix_bufs_t mixbuf;
static float g_ratio[GOV_N] = {1.0f, 1.0f, 1.0f};   /* --ratio: the governor's corrections (core/govern.h) */

/* the second core as the FM-1 has it: on, every job run at the wait, after the first core's share (a computer has
 * the time), so the split and each core's estimate are the device's */
static void (*job_fn)(uint32_t);
static uint32_t job_arg;
static int cpu2_on(void) { return 1; }
static int cpu2_run(void (*fn)(uint32_t), uint32_t arg)
{
    job_fn = fn;
    job_arg = arg;
    return 1;
}
static int cpu2_wait(void)
{
    if (job_fn) {
        void (*fn)(uint32_t) = job_fn;
        job_fn = 0;
        fn(job_arg);
    }
    return 0;
}

static void die(const char *a, const char *b)
{
    fprintf(stderr, "r10.groove_mkload: %s%s\n", a, b ? b : "");
    exit(2);
}

static void machine_init(void)
{
    static const core_hooks_t HK = {0, 0, 0, cpu2_on, cpu2_run, cpu2_wait, 0};
    core_register_params();
    bass_attach(bass_mem, sizeof bass_mem);
    strings_attach(strings_mem, sizeof strings_mem);
    brass_attach(brass_mem, sizeof brass_mem);
    choir_attach(choir_mem, sizeof choir_mem);
    piano_attach(piano_mem, sizeof piano_mem);
    project_defaults(&prj);
    core_init(&core, &prj, &pats[0], &pats[1], (uint8_t *)undo_buf, (uint8_t *)clip_buf, &HK);
    core_attach(&core, fx_mem, sizeof fx_mem, &mixbuf);
}

static uint32_t locks_total(const project_t *p, uint32_t *npat)
{
    uint32_t i, n = 0;
    *npat = 0;
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t len;
        const uint8_t *b = sset_bank_pattern(p, i, &len);
        if (len && !pattern_unpack(&scratch, b, len)) {
            n += scratch.nlock;
            (*npat)++;
        }
    }
    return n;
}

static int write_all(const char *dir)
{
    uint32_t w;
    char path[4096];
    mkdir(dir, 0755);
    for (w = 0; w < LT_COUNT; w++) {
        FILE *f;
        uint32_t n, np, nl;
        if (lt_build(&core, w))
            die("a project did not build: ", LT_NAMES[w]);
        n = projfile_len(&prj);
        if (projfile_check((const uint8_t *)&prj, n))
            die("a project does not check: ", LT_NAMES[w]);
        snprintf(path, sizeof path, "%s/%s.r10g", dir, LT_FILES[w]);
        f = fopen(path, "wb");
        if (!f || fwrite(&prj, 1, n, f) != n)
            die("cannot write ", path);
        fclose(f);
        nl = locks_total(&prj, &np);
        printf("%-12s %s  %u B, %u pattern%s, bank %u / %u B (%.1f %%), %u locks, %u BPM\n", LT_NAMES[w], path, n, np,
               np == 1 ? "" : "s", project_bank_used(&prj), GROOVE_BANK_BYTES,
               100.0 * project_bank_used(&prj) / GROOVE_BANK_BYTES, nl, prj.bpm);
    }
    return 0;
}

static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    uint8_t *b;
    long len;
    if (!f)
        die("cannot read ", path);
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc((size_t)len + 1u);
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len)
        die("cannot read ", path);
    fclose(f);
    *n = (size_t)len;
    return b;
}

static double db(double v) { return v > 0.0 ? 20.0 * log10(v) : -200.0; }

static int check(const char *file, uint32_t loops)
{
    static uint8_t pk[GROOVE_UNDO_BYTES];
    size_t blen;
    uint8_t *blob = read_file(file, &blen);
    uint32_t i, np = 0, bad = 0, all;
    double worst_peak = 0.0, worst_avg[2] = {0, 0};
    uint32_t worst_max[2] = {0, 0}, sheds = 0, cuts = 0, over = 0, worst_pat = 0, worst_v = 0;
    static project_t orig;
    uint32_t ver = blen >= 8u ? (uint32_t)blob[4] | (uint32_t)blob[5] << 8 : 0u, used0, conv;
    int r = projfile_read(&prj, blob, (uint32_t)blen);
    if (r)
        die(r == -3 ? "out of range (the FM-1 would load the factory project): " : "not this build's project: ", file);
    /* the round trip: a save right after the load writes the same bytes (this version's own projects) */
    if (ver == PROJECT_VERSION && (projfile_len(&prj) != blen || memcmp(&prj, blob, blen))) {
        printf("FAIL %s: a save after the load would write other bytes (clamped values?)\n", file);
        bad++;
    }
    /* an older firmware's patterns: repacked as a LOAD does (core_reload), each the same pattern as before */
    orig = prj;
    used0 = project_bank_used(&prj);
    conv = project_bank_repack(&prj, &scratch);
    for (i = 0; conv && i < GROOVE_PATTERNS; i++) {
        static pattern_t was;
        uint32_t l0, l1;
        const uint8_t *b0 = sset_bank_pattern(&orig, i, &l0), *b1 = sset_bank_pattern(&prj, i, &l1);
        if (pattern_unpack(&was, b0, l0) || pattern_unpack(&scratch, b1, l1) || memcmp(&was, &scratch, sizeof was)) {
            printf("FAIL pattern %u is not the same after the repack\n", i + 1u);
            bad++;
        }
    }
    if (conv)
        printf("%s: project version %u, %u pattern%s of an older format repacked: bank %u -> %u B\n", file, ver, conv,
               conv == 1u ? "" : "s", used0, project_bank_used(&prj));
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t len;
        const uint8_t *b = sset_bank_pattern(&prj, i, &len);   /* (0.4.0: the pattern's bytes; its sounds follow) */
        int n;
        if (!len)
            continue;
        if (pattern_unpack(&scratch, b, len)) {
            printf("FAIL pattern %u does not unpack\n", i + 1u);
            bad++;
            continue;
        }
        if (b[2] != PATTERN_VERSION && b[2] != PATTERN_LEGACY) {   /* (the load's repack leaves none older; 10: one
                                       * the bank had no room to give sounds: seq/sset.h) */
            printf("FAIL pattern %u is still in pattern version %u after the load (%u B)\n", i + 1u, b[2], len);
            bad++;
            continue;
        }
        n = pattern_pack(&scratch, pk, sizeof pk);
        if (n != (int)len || memcmp(pk, b, 2) || memcmp(pk + 3, b + 3, len - 3u)) {
            printf("FAIL pattern %u packs back to other bytes\n", i + 1u);
            bad++;
        }
    }
    printf("%s: %zu B, bank %u / %u B (%.1f %%) used (%u B as saved), %u BPM, round trip %s\n", file, blen,
           project_bank_used(&prj), GROOVE_BANK_BYTES, 100.0 * project_bank_used(&prj) / GROOVE_BANK_BYTES, used0,
           prj.bpm, bad ? "FAILED" : "ok");
    /* each pattern's bytes in the bank, and how many of it the bank holds (an older format's: as saved -> now) */
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t l0, l1;
        char nm[4];
        project_bank_get(&orig, i, &l0);
        project_bank_get(&prj, i, &l1);
        if (!l1)
            continue;
        project_pattern_name(i, nm);
        if (conv)
            printf("  %-3s %4u -> %4u B in the bank (%u -> %u of it fit)\n", nm, l0, l1, GROOVE_BANK_BYTES / l0,
                   GROOVE_BANK_BYTES / l1);
        else
            printf("  %-3s %4u B in the bank (%u of it fit)\n", nm, l1, GROOVE_BANK_BYTES / l1);
        {   /* (0.4.0) of those, its sounds: written out, or the pattern that holds the same set */
            static const char *const K[5] = {"none of its own (a pattern from before 0.4.0)", "the default set",
                                             "the same as", "written out", "unreadable"};
            uint32_t sb, ref, kd = core_set_kind(&core, i, &sb, &ref);
            char rn[4];
            project_pattern_name(ref, rn);
            printf("      sounds: %s%s%s, %u B\n", K[kd < 5u ? kd : 4u], kd == SSK_REF ? " " : "", kd == SSK_REF ? rn : "",
                   sb);
        }
    }
    locks_total(&prj, &all);
    /* play each pattern from a fresh machine (a LOAD with it playing) */
    for (i = 0; i < GROOVE_PATTERNS; i++) {
        uint32_t len, blocks, k, shed0, nover = 0, mx[2] = {0, 0}, ml, mv = 0, pmx = 0;
        const uint8_t *b = sset_bank_pattern(&prj, i, &len);
        double sum[2] = {0, 0}, peak = 0.0, spp, tail = 0.0, psum = 0.0, leg[3] = {0, 0, 0}, stepmax = 0.0, pl = 0.0, pr = 0.0;
        uint32_t chmax = 0;
        float l[GROOVE_BLOCK], rr[GROOVE_BLOCK];
        char nm[4];
        if (!len || pattern_unpack(&scratch, b, len))
            continue;
        ml = pattern_master_len(&scratch);
        prj.chain.on = 0;             /* (each pattern on its own: with CHAIN on PLAY would go to its first entry) */
        core_reload(&core);
        if (core_pick_pattern(&core, i)) {   /* (0.4.0: picked, so that it plays with its own sounds and tempo) */
            printf("FAIL pattern %u cannot be picked (MEMORY FULL)\n", i + 1u);
            bad++;
            continue;
        }
        gov_init(&core.gov);
        core.gov.ratio[GOV_C1] = g_ratio[0];   /* (--ratio: the device's measured correction, which the split weighs
                                                 * by) */
        core.gov.ratio[GOV_C2] = g_ratio[1];
        core.gov.ratio[GOV_SER] = g_ratio[2];
        core_play(&core);
        spp = (double)GROOVE_SR * 15.0 / prj.bpm;
        blocks = (uint32_t)((double)ml * loops * spp / GROOVE_BLOCK) + 1u;
        shed0 = core.vp.sheds;
        for (k = 0; k < blocks; k++) {
            uint32_t j, c;
            core_render(&core, l, rr, GROOVE_BLOCK);
            core_poll(&core);
            for (j = 0; j < GROOVE_BLOCK; j++) {
                double a = fabs((double)l[j]), bb = fabs((double)rr[j]);
                peak = a > peak ? a : peak;
                peak = bb > peak ? bb : peak;
                /* (the largest step between two samples: a steal that clicked would show here) */
                stepmax = fabs((double)l[j] - pl) > stepmax ? fabs((double)l[j] - pl) : stepmax;
                stepmax = fabs((double)rr[j] - pr) > stepmax ? fabs((double)rr[j] - pr) : stepmax;
                pl = (double)l[j], pr = (double)rr[j];
            }
            if (core.adm_ch > chmax)  /* (the dearest block as the admission saw it: its note-ons' own cost in) */
                chmax = core.adm_ch;
            for (c = 0; c < 2u; c++) {
                sum[c] += core.mix.core_pm[c];
                if (core.mix.core_pm[c] > mx[c])
                    mx[c] = core.mix.core_pm[c];
            }
            nover += core.mix.over;
            tail += core.mix.tail_pm;
            psum += core.mix.path_pm; /* (the block's path: the longer leg, then the first core's serial part) */
            if (core.mix.path_pm > pmx)
                pmx = core.mix.path_pm;
            leg[0] += core.mix.pre_pm;
            leg[1] += core.mix.core_pm[1];
            leg[2] += core.mix.ser_pm;
            if (vpool_voices(&core.vp) > mv)
                mv = vpool_voices(&core.vp);
        }
        np++;
        project_pattern_name(i, nm);
        if (all <= 4u)
            printf("  %-3s %2u steps, %3u locks: peak %6.1f dBFS, core 1 %5.1f %% avg %5.1f %% max, core 2 %5.1f %% avg %5.1f %% "
                   "max (tail %4.1f %%: %s), %u shed, %u blocks over, %u voices at most\n"
                   "      path %5.1f %% avg %5.1f %% max: legs %4.1f | %4.1f %%, then serial %4.1f %%\n"
                   "      governor: %u stolen at admission, the dearest block with its note-ons %5.1f %%, largest "
                   "sample step %.3f\n",
                   nm, ml, scratch.nlock, db(peak), sum[0] / blocks / 10.0, mx[0] / 10.0, sum[1] / blocks / 10.0, mx[1] / 10.0,
                   tail / blocks / 10.0, core.cpu_mode == CORE_CPU_POWER ? "on core 2" : "sends on core 2, master on 1",
                   core.vp.sheds - shed0, nover, mv,
                   psum / blocks / 10.0, pmx / 10.0, leg[0] / blocks / 10.0, leg[1] / blocks / 10.0,
                   leg[2] / blocks / 10.0, (unsigned)core.admits, chmax / 10.0, stepmax);
        sheds += core.vp.sheds - shed0;
        cuts += core.admits;
        over += nover;
        if (peak > worst_peak)
            worst_peak = peak;
        if (mv > worst_v)
            worst_v = mv;
        for (k = 0; k < 2u; k++) {
            if (sum[k] / blocks > worst_avg[k]) {
                worst_avg[k] = sum[k] / blocks;
                if (!k)
                    worst_pat = i;
            }
            if (mx[k] > worst_max[k])
                worst_max[k] = mx[k];
        }
    }
    {
        char nm[4];
        project_pattern_name(worst_pat, nm);
        printf("  all %u pattern%s: peak %.1f dBFS%s, worst avg core 1 %.1f %% (%s) core 2 %.1f %%, worst block "
               "%.1f / %.1f %%, %u voices shed, %u stolen at admission, %u blocks over, %u / %u voices at most\n",
               np, np == 1 ? "" : "s", db(worst_peak), worst_peak > 1.0 ? " (CLIPS)" : "", worst_avg[0] / 10.0, nm,
               worst_avg[1] / 10.0, worst_max[0] / 10.0, worst_max[1] / 10.0, sheds, cuts, over, worst_v, GROOVE_VOICES);
    }
    free(blob);
    return bad ? 1 : 0;
}

int main(int argc, char **argv)
{
    machine_init();
    if (argc >= 3 && !strcmp(argv[1], "--check")) {
        uint32_t loops = 2;
        int i;
        core.cpu_mode = CORE_CPU_LOWLAT;  /* (the FM-1's default since 0.2.6) */
        for (i = 3; i < argc; i++) {
            if (!strcmp(argv[i], "--loops") && i + 1 < argc)
                loops = (uint32_t)atoi(argv[++i]);
            else if (!strcmp(argv[i], "--lowlat"))
                core.cpu_mode = CORE_CPU_LOWLAT;
            else if (!strcmp(argv[i], "--power"))
                core.cpu_mode = CORE_CPU_POWER;
            else if (!strcmp(argv[i], "--ratio") && i + 1 < argc
                     && sscanf(argv[++i], "%f,%f,%f", &g_ratio[0], &g_ratio[1], &g_ratio[2]) >= 2)
                ;
            else
                die("unknown option ", argv[i]);
        }
        printf("CPU MODE %s, governor x%.2f / x%.2f, serial x%.2f\n", core.cpu_mode == CORE_CPU_LOWLAT ? "LOW LAT" : "POWER",
               (double)g_ratio[0], (double)g_ratio[1], (double)g_ratio[2]);
        return check(argv[2], loops ? loops : 1u);
    }
    if (argc != 2 || argv[1][0] == '-') {
        fputs("usage: r10.groove_mkload OUTDIR\n       r10.groove_mkload --check FILE.r10g [--loops N] [--power] "
              "[--ratio R1,R2[,R3]]\n", stderr);
        return 2;
    }
    return write_all(argv[1]);
}
