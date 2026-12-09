/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The unit tests' tiny runner: CHECK records a failure and goes on; main() (test_main.c) runs every suite and exits
 * non-zero when anything failed. Host clang, the same -ffp-contract=off as the device build. */
#pragma once
#include <stdio.h>

extern int t_fail, t_checks;
#define CHECK(c)                                                                                       \
    do {                                                                                               \
        t_checks++;                                                                                    \
        if (!(c)) {                                                                                    \
            t_fail++;                                                                                  \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                        \
        }                                                                                              \
    } while (0)
#define CHECK_NEAR(a, b, tol) CHECK(((a) - (b)) <= (tol) && ((b) - (a)) <= (tol))

/* the suites (one per module) */
void test_transport(void);
void test_settings(void);
void test_theme(void);
void test_params(void);
void test_pattern(void);
void test_pack(void);
void test_bankfull(void);
void test_project(void);
void test_seq(void);
void test_speed(void);
void test_core(void);
void test_nav(void);
void test_voice(void);
void test_kit(void);
void test_kit_analog(void);
void test_kit_fm(void);
void test_kit_modal(void);
void test_kit_fx(void);
void test_kit_circuit(void);
void test_bass(void);
void test_keys(void);
void test_strings(void);
void test_brass(void);
void test_sub(void);
void test_organ(void);
void test_mallets(void);
void test_ensemble(void);
void test_flute(void);
void test_choir(void);
void test_wtmig(void);
void test_texture(void);
void test_piano(void);
void test_horn(void);
void test_acid(void);
void test_chain(void);
void test_store(void);
void test_store_presets(void);
void test_fx(void);
void test_mix(void);
void test_cpu2(void);
void test_rate(void);
void test_amprel(void);
void test_relmig(void);
void test_pitch(void);
void test_mutes(void);
void test_live(void);
void test_remote(void);
void test_bench(void);
void test_valve(void);
void test_midihold(void);
void test_tracks12(void);
void test_loadtests(void);
void test_notelock(void);
void test_batt(void);
void test_sset(void);
void test_udefs(void);
void test_edit(void);
void test_gen(void);
void test_seq053(void);
void test_follow(void);
