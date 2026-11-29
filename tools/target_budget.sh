#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The device cost estimate from the target's code (tools/target_budget.py; docs/DESIGN.md § CPU budget): each hot
# engine, chain and FX function's loop count in app/build/r10.groove.dis (run ./build.sh first), as cycles a block
# by ANALOG's calibration, checked against tests/target_budget.txt (+10 %; BUDGET_UPDATE=1 rewrites it).
# ANALOG (Felucca-Engines, cloned by tools/bench.sh) is compiled by the same JieLi clang in fm1-base's build container
# when one is running (./build.sh leaves it up); else the count recorded in target_budget.py is used.
set -eu
cd "$(dirname "$0")/.."
DIS=app/build/r10.groove.dis
[ -f "$DIS" ] || { echo "target_budget: $DIS missing: run ./build.sh"; exit 1; }
OUT=build/tb
mkdir -p "$OUT/inc"
FE_DIR="${FE_DIR:-build/Felucca-Engines}"
CAL=""
C=$(docker ps --format '{{.Names}}' 2>/dev/null | grep '^jieli-' | head -1 || true)
if [ -n "$C" ] && [ -f "$FE_DIR/src/eng_analog.c" ] && [ -f build/bench/fe_tables.h ]; then
    printf '#pragma once\n#include <stddef.h>\nvoid *memset(void *, int, size_t);\nvoid *memcpy(void *, const void *, size_t);\n' \
        > "$OUT/inc/string.h"
    if docker exec -w /work "$C" /opt/jieli/pi32v2/bin/clang -target pi32v2 -mcpu=r3 -mfprev1 -ffp-contract=off -O2 \
            -std=c99 -w -I"$OUT/inc" -Ibuild/bench -I"$FE_DIR/src" -c tools/bench_fe.c -o "$OUT/fe.o" &&
        docker exec -w /work "$C" /opt/jieli/common/bin/objdump -d -mcpu=r3 "$OUT/fe.o" > "$OUT/fe.dis"; then
        CAL="$OUT/fe.dis"
    fi
fi
[ -n "$CAL" ] || echo "target_budget: no build container or no ANALOG (tools/bench.sh clones it): the recorded calibration"
exec python3 tools/target_budget.py "$DIS" $CAL
