#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Listening material for the KIT's FX family and the HORN engine (tools/listen_fx.c): WAVs and LISTEN.html in OUTDIR,
# each clip's peak, loudest 100 ms and DC on the console. Host only.
#   tools/listen_fx.sh OUTDIR
set -eu
cd "$(dirname "$0")/.."
out="${1:?usage: tools/listen_fx.sh OUTDIR}"
mkdir -p "$out" build/tests
srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' | sort)
${CC:-cc} -std=c99 -O2 -ffp-contract=off -Iapp/src -Ifm1-base/include -Itools -Itests/unit -o build/tests/listen_fx \
    $srcs tools/loadtests.c tests/unit/fixture.c tests/unit/pack_v7.c tests/unit/pack_v8.c tests/unit/pack_v9.c \
    tests/unit/pack_v10.c tools/listen_fx.c -lm
build/tests/listen_fx "$out"
