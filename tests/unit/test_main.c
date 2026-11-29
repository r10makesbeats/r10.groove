/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "t.h"

int t_fail, t_checks;

int main(void)
{
    static const struct { const char *name; void (*fn)(void); } SUITES[] = {
        {"transport", test_transport}, {"settings", test_settings}, {"theme", test_theme}, {"params", test_params},
        /* kit and bass before anything renders a kit: the kit's noise seed runs on across hits */
        {"kit", test_kit}, {"bass", test_bass},
        {"pattern", test_pattern}, {"project", test_project}, {"seq", test_seq}, {"core", test_core}, {"nav", test_nav},
        {"voice", test_voice}};
    unsigned i;
    for (i = 0; i < sizeof SUITES / sizeof SUITES[0]; i++) {
        int before = t_fail;
        SUITES[i].fn();
        printf("  %s %s\n", t_fail == before ? "ok  " : "FAIL", SUITES[i].name);
    }
    printf("unit: %d checks, %d failed\n", t_checks, t_fail);
    return t_fail ? 1 : 0;
}
