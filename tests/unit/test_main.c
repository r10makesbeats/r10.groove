/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include <string.h>
#include "t.h"

int t_fail, t_checks;

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*fn)(void); } SUITES[] = {
        {"transport", test_transport}, {"settings", test_settings}, {"theme", test_theme}, {"params", test_params},
        {"pattern", test_pattern}, {"pack", test_pack}, {"project", test_project}, {"seq", test_seq}, {"core", test_core}, {"nav", test_nav},
        /* kit after suites that render kit hits (core, voice): kit_seed_reset keeps it independent of the order */
        {"voice", test_voice}, {"kit", test_kit}, {"kit analog", test_kit_analog}, {"kit fm", test_kit_fm},
        {"kit modal", test_kit_modal}, {"kit fx", test_kit_fx}, {"kit circuit", test_kit_circuit}, {"bass", test_bass},
        {"keys", test_keys}, {"strings", test_strings}, {"brass", test_brass},
        {"sub", test_sub}, {"organ", test_organ}, {"mallets", test_mallets}, {"ensemble", test_ensemble},
        {"flute", test_flute}, {"choir", test_choir}, {"texture", test_texture}, {"piano", test_piano}, {"horn", test_horn}, {"acid", test_acid},
        {"store", test_store},
        {"store_presets", test_store_presets}, {"fx", test_fx}, {"mix", test_mix}, {"cpu2", test_cpu2}, {"rate", test_rate}, {"amprel", test_amprel}, {"relmig", test_relmig}, {"wtmig", test_wtmig}, {"pitch", test_pitch},
        {"mutes", test_mutes}, {"live", test_live}, {"remote", test_remote}, {"bench", test_bench}, {"valve", test_valve}, {"midihold", test_midihold}, {"tracks12", test_tracks12}, {"chain", test_chain}, {"bankfull", test_bankfull}, {"speed", test_speed},
        {"loadtests", test_loadtests}, {"notelock", test_notelock}, {"batt", test_batt}, {"sset", test_sset}, {"udefs", test_udefs}, {"edit", test_edit}, {"gen", test_gen}, {"seq053", test_seq053}, {"follow", test_follow}};
    unsigned i;
    for (i = 0; i < sizeof SUITES / sizeof SUITES[0]; i++) {
        int before = t_fail, k, run = argc < 2;
        for (k = 1; k < argc; k++)    /* (names given: only those suites) */
            run |= !strcmp(argv[k], SUITES[i].name);
        if (!run)
            continue;
        SUITES[i].fn();
        printf("  %s %s\n", t_fail == before ? "ok  " : "FAIL", SUITES[i].name);
    }
    printf("unit: %d checks, %d failed\n", t_checks, t_fail);
    return t_fail ? 1 : 0;
}
