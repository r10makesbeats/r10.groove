#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# Listening material for 0.5.6's ACID engine and a step's ACCENT / SLIDE (tools/listen_acid.c): WAVs, the projects
# (.r10g) and LISTEN.html in OUTDIR, each clip's peak on the console. Host only.
#   tools/listen_acid.sh OUTDIR
# Optional GROOVE_RATE=44, 22 or 11 sets the project RATE ceiling.
set -eu
cd "$(dirname "$0")/.."
out="${1:?usage: tools/listen_acid.sh OUTDIR}"
mkdir -p "$out" build/tests
srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' | sort)
# shellcheck disable=SC2086
${CC:-cc} -std=c99 -O2 -ffp-contract=off -Iapp/src -Ifm1-base/include -Itools -Itests/unit -o build/tests/listen_acid \
    $srcs tools/loadtests.c tests/unit/fixture.c tests/unit/pack_v7.c tests/unit/pack_v8.c tests/unit/pack_v9.c \
    tests/unit/pack_v10.c tests/unit/pack_v11.c tools/listen_acid.c -lm
build/tests/listen_acid "$out"
