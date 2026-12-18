#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Host-only smoke test of the three device bench builds, each with its own
# generated header. Does not touch the device or the firmware build directory.
set -eu
cd "$(dirname "$0")/.."
out=build/bench_groups
mkdir -p "$out"
cc="${CC:-cc}"
flags="-std=c99 -O2 -ffp-contract=off -Wall -Wextra -Werror -Iapp/src -Ifm1-base/include -Itools -Itests/unit"
srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' ! -path 'app/src/dev/*' | sort)
for group in cal live lab; do
    GROOVE_DEV=1 GROOVE_BENCH=$group python3 tools/gen_dev.py "$out/grv_dev.h"
    "$cc" $flags -I"$out" $srcs app/src/dev/bench.c tools/loadtests.c tests/unit/fixture.c tests/unit/pack_v*.c \
        tests/bench/groups.c -o "$out/$group" -lm
    "$out/$group"
done
