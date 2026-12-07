#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The CPU bench (docs/DESIGN.md § Voices): times each engine's voice on the host against Felucca-Engines' ANALOG
# (measured on the FM-1) and prints the estimated % of one device core a voice. Host only.
#   FE_DIR=/path/to/Felucca-Engines tools/bench.sh     (default: build/Felucca-Engines, cloned once)
#   BENCH_ONLY=voices,kit,pin,ins,rate,mix (0.4.4): those sections only. BENCH_HASH=1 (0.4.4): each render once, its
#   output printed as a hash ("hash N kind XXXXXXXX") in place of a time: two trees' lines compare bit for bit
set -eu
cd "$(dirname "$0")/.."
OUT=build/bench
mkdir -p "$OUT"
FE_DIR="${FE_DIR:-build/Felucca-Engines}"
if [ ! -f "$FE_DIR/src/eng_analog.c" ]; then
    git clone -q https://github.com/hugelton/Felucca-Engines.git "$FE_DIR"
fi
python3 "$FE_DIR/tools/gen_engine_tables.py" "$OUT/fe_tables.h"
CC="${CC:-cc}"
FLAGS="-std=c99 -O2 -ffp-contract=off"
$CC $FLAGS -w -I"$OUT" -I"$FE_DIR/src" -c tools/bench_fe.c -o "$OUT/bench_fe.o"
srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' | sort)
$CC $FLAGS -Iapp/src -Ifm1-base/include -o "$OUT/bench" tools/bench.c $srcs "$OUT/bench_fe.o"
"$OUT/bench"
