#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The load-test projects (docs/FIRST-PLAY.md § Export and backup, "Load-test projects"): CPU MAX, DENSE BEAT,
# 64 PATTERNS, SEQ TORTURE and the everyday songs LOFI, TRAP, SOUL as .r10g backups, built on this computer by the
# firmware's own model calls (tools/loadtests.c through app/build/host/r10.groove_mkload), each checked as the FM-1
# would load and play it (round trip, peak, the governor's CPU estimate per core, the most voices at once). Put one on
# the FM-1 with
# tools/export_project.sh --restore FILE --slot N (stopped). No FM-1 is needed or touched here.
#   tools/make_loadtests.sh [OUTDIR] [--render]
# OUTDIR: default ~/Music/r10.groove exports/load-tests. --render: also each pattern's master.wav (2 loops, no
# stems) into OUTDIR/renders/<name>/ with the export's renderer, and the loudest sample of each project.
set -eu
cd "$(dirname "$0")/.."
out="$HOME/Music/r10.groove exports/load-tests"
render=0
for a in "$@"; do
    case "$a" in
        --render) render=1 ;;
        -*) echo "usage: tools/make_loadtests.sh [OUTDIR] [--render]" >&2; exit 2 ;;
        *) out="$a" ;;
    esac
done
if [ ! -x app/build/host/r10.groove_mkload ] || [ ! -x app/build/host/r10.groove_render ]; then
    ./build.sh --host > /dev/null
fi
mkdir -p "$out"
all="cpu-max dense-beat 64-patterns seq-torture lofi trap soul stress-12"
app/build/host/r10.groove_mkload "$out"
for f in $all; do
    app/build/host/r10.groove_mkload --check "$out/$f.r10g"
done
[ $render = 1 ] || exit 0
for f in $all; do
    rm -rf "$out/renders/$f"
    app/build/host/r10.groove_render "$out/$f.r10g" "$out/renders/$f" --loops 2 --no-stems --source "$f" > /dev/null
    # the loudest sample of any pattern's master.wav (24-bit PCM), in dBFS
    python3 - "$out/renders/$f" <<'EOF'
import glob, math, os, sys, wave
peak, n = 0, 0
for p in sorted(glob.glob(os.path.join(sys.argv[1], "P*", "master.wav"))):
    with wave.open(p) as w:
        b = w.readframes(w.getnframes())
    for i in range(0, len(b), 3):
        v = int.from_bytes(b[i:i + 3], "little", signed=True)
        peak = max(peak, abs(v))
    n += 1
db = 20 * math.log10(peak / 8388607) if peak else -200
print(f"render {os.path.basename(sys.argv[1])}: {n} master.wav, peak {db:.1f} dBFS")
EOF
done
