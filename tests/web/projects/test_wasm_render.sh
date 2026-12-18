#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The PROJECTS panel's renderer (tools/build_wasm.sh, run in Node by render_node.mjs) against the desktop one
# (app/build/host/r10.groove_render, ./build.sh --host): every WAV, pattern.mid and README.txt must be the same bytes.
# The starter beat always, plus any backups given; then the DUMP reading's tests (test_dump.mjs). Needs emcc + node.
#   tests/web/projects/test_wasm_render.sh [BACKUP.r10g ...]      -> build/wasm_test/
set -eu
cd "$(dirname "$0")/../../.."
OUT=build/wasm_test
rm -rf "$OUT"
mkdir -p "$OUT"
[ -x app/build/host/r10.groove_render ] || ./build.sh --host >/dev/null
tools/build_wasm.sh "$OUT/wasm"
R=app/build/host/r10.groove_render
"$R" --starter "$OUT/starter.r10g"
fail=0
k=0
check() {    # FILE ARGS...: render both ways, compare
    f=$1; shift
    k=$((k + 1))
    "$R" "$f" "$OUT/host$k" --source X "$@" >/dev/null
    NODE_NO_WARNINGS=1 node tests/web/projects/render_node.mjs "$OUT/wasm" "$f" "$OUT/wasm$k" --source X "$@" | tail -1
    if diff -r "$OUT/host$k" "$OUT/wasm$k" >/dev/null; then
        echo "  same bytes: $(basename "$f") $* ($(find "$OUT/host$k" -type f | wc -l | tr -d ' ') files)"
    else
        echo "FAIL: $(basename "$f") $*: the browser's render differs"; diff -rq "$OUT/host$k" "$OUT/wasm$k" | head; fail=1
    fi
}
check "$OUT/starter.r10g"
check "$OUT/starter.r10g" --master on --rate 48000 --loops 1
"$R" --starter-time "$OUT/time.r10g"      # (0.3.8: the starter in 7/8, its bass at 2x)
check "$OUT/time.r10g" --loops 2
"$R" --starter-punch "$OUT/punch.r10g"    # (0.3.8: two punch-ins on its step-FX lane: the guard's maths)
check "$OUT/punch.r10g" --loops 1
"$R" --starter-mutes "$OUT/mutes.r10g"    # (0.3.9: MUTES PATTERN, two patterns with mutes of their own)
check "$OUT/mutes.r10g" --loops 1
"$R" --starter-kits "$OUT/kits.r10g"      # (0.5.8: the stems' names: two FX sounds in a kit, track 11 a KIT in A2 only)
check "$OUT/kits.r10g" --loops 1
k1="$OUT/host$k"
for want in "P01/T1 KIT/laser.wav" "P01/T1 KIT/siren.wav" "P02/T11 KIT.wav" "P02/T11 KIT/kick.wav"; do
    [ -f "$k1/$want" ] || { echo "FAIL: kits.r10g: no $want"; fail=1; }
done
if find "$k1" | grep -q '(null)\|T11 TEXTURE'; then
    echo "FAIL: kits.r10g: a stem without its name, or named for another pattern's engine"; fail=1
fi
for f in "$@"; do check "$f"; done
NODE_NO_WARNINGS=1 node tests/web/projects/test_dump.mjs || fail=1
NODE_NO_WARNINGS=1 node tests/web/projects/test_restore.mjs || fail=1
python3 tests/web/projects/test_cli_restore.py || fail=1
exit $fail
