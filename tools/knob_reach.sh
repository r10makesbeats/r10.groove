#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The knob-reach meter (tools/knob_reach.c): how much each engine and drum-model knob changes the sound, weakest
# first, as a TSV. Host only. Builds into its own output dir (two builders can run it at once), then runs.
#   tools/knob_reach.sh [--out DIR] [--engine A,B] [--model A,B] [--set ID=VAL] [--note N] [--wav NAME PARAM]
#   (default DIR build/knob_reach; the options are the tool's: see the header of tools/knob_reach.c)
set -eu
cd "$(dirname "$0")/.."
OUT=build/knob_reach
prev=
for a in "$@"; do
    [ "$prev" = "--out" ] && OUT=$a
    prev=$a
done
mkdir -p "$OUT"
BIN="$OUT/knob_reach"
srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' | sort)
# rebuild when any source is newer than the binary
if [ ! -x "$BIN" ] || [ -n "$(find app/src tools/knob_reach.c -newer "$BIN" -name '*.[ch]' | head -1)" ]; then
    CC="${CC:-cc}"
    # shellcheck disable=SC2086
    $CC -std=c99 -O2 -ffp-contract=off -Iapp/src -Ifm1-base/include -o "$BIN" tools/knob_reach.c $srcs -lm
fi
# the tool gets --out too (the default when the caller gave none)
case " $* " in
*" --out "*) exec "$BIN" "$@" ;;
*) exec "$BIN" --out "$OUT" "$@" ;;
esac
