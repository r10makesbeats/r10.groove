#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# What the flash pass does to the sound, heard on the computer (docs/DESIGN.md § RAM and flash). The host build does
# not run fm1.toml's ir_pass, so this builds the export's renderer a second time the way the device's code is built:
# every module of app/src to unoptimised IR, tools/size_pass.py over each with the device build's own plan (the same
# functions built for size, the same maths calls moved to the shared copies: SIZE_PASS_PLAN), then the code from that.
# Both renderers then render the load-test projects, and every file they write is compared byte for byte.
#   tools/check_size_pass_host.sh [PROJECT.r10g ...]
# Matching renders are removed after each comparison. KEEP_RENDERS=1 keeps them for listening. Failures stay
# in build/size_pass_host/pair-N/ (N in input order) until the next run.
# Needs: clang (the IR), a device build in app/build (./build.sh: its build/size_pass.cache.json is the plan) and the
# host build (./build.sh --host: the plain renderer). The projects: the ones given, else the eight of
# ~/Music/r10.groove exports/load-tests, else made here (tools/make_loadtests.sh). Output: build/size_pass_host/
# What it proves: with the pass's changes the firmware's modules compute the same samples and the same MIDI on this
# computer, for these projects. What it does not: the device's compiler and FPU (a different back end; the claim there
# is that the pass only changes where the same C functions' code sits, under -ffp-contract=off), or speed.
set -eu
cd "$(dirname "$0")/.."
PLAN=app/build/size_pass.cache.json
OUT=build/size_pass_host
CLANG="${CLANG:-clang}"
command -v "$CLANG" > /dev/null || { echo "check_size_pass_host: no clang (it makes the IR)"; exit 1; }
[ -f "$PLAN" ] || { echo "check_size_pass_host: no $PLAN: run ./build.sh first"; exit 1; }
[ -x app/build/host/r10.groove_render ] || ./build.sh --host > /dev/null
rm -rf "$OUT"
mkdir -p "$OUT/build/o2"
FLAGS="-std=c99 -O2 -ffp-contract=off -Wall -Wextra -Iapp/src -Ifm1-base/include"
objs=""
for f in $(find app/src -name '*.c' ! -path 'app/src/ui/*' | sort); do
    unit=${f#app/}
    name=$(echo "${unit%.c}" | tr / _)
    $CLANG $FLAGS -Xclang -disable-llvm-optzns -S -emit-llvm "$f" -o "$OUT/build/o2/$name.ll"
    SIZE_PASS_PLAN="$PLAN" python3 tools/size_pass.py "$OUT/build/o2/$name.ll" "$OUT/build/o2/$name.pass.ll" "$unit"
    $CLANG -O2 -ffp-contract=off -Wno-override-module -c "$OUT/build/o2/$name.pass.ll" -o "$OUT/build/o2/$name.o"
    objs="$objs $OUT/build/o2/$name.o"
done
$CLANG $FLAGS -o "$OUT/r10.groove_render_pass" tools/render.c $objs -lm
# the same calls moved as in the device build, unit by unit? (the host's IR is the same C: a difference means the
# comparison below is of something else)
python3 - "$OUT/build/size_pass.json" app/build/size_pass.json <<'PY'
import json, sys
h, d = (json.load(open(p))["units"] for p in sys.argv[1:3])
bad = [u for u in h if h[u]["failed"]]
diff = [f"{u}: host {h[u]['moved']}, device {d[u]['moved']}" for u in sorted(h)
        if u in d and h[u]["moved"] != d[u]["moved"]]
tot = sum(r["moved"] for r in h.values()), sum(r["marked"] for r in h.values())
print(f"  the renderer through the pass: {len(h)} units, {tot[0]} maths calls moved, {tot[1]} functions built for size")
if bad or diff or len(h) != len(d) - 1:
    print("  FAIL not the device build's changes: " + "; ".join(bad + diff or ["another set of units"]))
    sys.exit(1)
print(f"  ok   the same {tot[0]} calls moved as in the device build, unit by unit")
PY
if [ $# -gt 0 ]; then
    set -- "$@"
elif ls "$HOME/Music/r10.groove exports/load-tests/"*.r10g > /dev/null 2>&1; then
    set -- "$HOME/Music/r10.groove exports/load-tests/"*.r10g
else
    tools/make_loadtests.sh "$OUT/loadtests" > /dev/null
    set -- "$OUT/loadtests/"*.r10g
fi
fail=0
i=0
for p in "$@"; do
    # Use only the input number for scratch paths. Two projects can have the same name.
    i=$((i + 1))
    pair="$OUT/pair-$i"
    mkdir "$pair"
    n=${p##*/}
    n=${n%.r10g}
    app/build/host/r10.groove_render "$p" "$pair/a" --source "$n" > /dev/null
    "$OUT/r10.groove_render_pass" "$p" "$pair/b" --source "$n" > /dev/null
    files=$(find "$pair/a" -type f | wc -l | tr -d ' ')
    if diff -rq "$pair/a" "$pair/b" > "$pair/render.diff" 2>&1; then
        echo "  ok   $n: $files files, the same bytes (pair-$i)"
        if [ "${KEEP_RENDERS:-0}" != 1 ]; then
            rm -rf "$pair"
        fi
    else
        echo "  FAIL $n: $(wc -l < "$pair/render.diff" | tr -d ' ') of $files files differ ($pair/render.diff)"; fail=1
    fi
done
[ $fail = 0 ] && echo "check_size_pass_host: ok" || echo "check_size_pass_host: FAILED"
exit $fail
