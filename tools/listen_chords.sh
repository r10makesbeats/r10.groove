#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Listening material for 0.4.2's six-note chords, NOTES and STRUM (tools/listen_chords.c): WAVs and LISTEN.html in
# OUTDIR, each clip's peak and the frames its first chord's notes started at on the console. Host only.
#   tools/listen_chords.sh OUTDIR
# Optional GROOVE_RATE=44, 22 or 11 sets the project RATE ceiling.
set -eu
cd "$(dirname "$0")/.."
out="${1:?usage: tools/listen_chords.sh OUTDIR}"
mkdir -p "$out" build/tests
srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' | sort)
${CC:-cc} -std=c99 -O2 -ffp-contract=off -Iapp/src -Ifm1-base/include -Itools -Itests/unit -o build/tests/listen_chords \
    $srcs tools/loadtests.c tests/unit/fixture.c tests/unit/pack_v7.c tests/unit/pack_v8.c tests/unit/pack_v9.c \
    tests/unit/pack_v10.c tests/unit/pack_v11.c tools/listen_chords.c -lm
build/tests/listen_chords "$out"
