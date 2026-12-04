#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The export end to end on the host (no FM-1): the host simulator's DUMP of its starter project (tests/host/backup.txt,
# a raw SysEx log) -> tools/export_project.sh --syx -> build/export_test/ (the .r10g, the stems, master.wav,
# premaster.wav, pattern.mid, README.txt), checked by check_export.py (lengths, levels, the stems' sums, a stem's send,
# the kit's split, the MIDI read back, the loop-length rule); then RESTORE of that backup into the host simulator,
# cut off once (the slot stays empty across a reboot) and whole (the slot loads it); then a project past a slot
# region's first extent (0.3.5) restored, loaded, saved and dumped. Needs python3 with numpy.
# Run by tools/test.sh (all); alone: tests/export/test_export.sh (after ./build.sh --host).
set -u
cd "$(dirname "$0")/../.."
PY="${PY3:-python3}"
OUT=build/export_test
if ! "$PY" -c "import numpy" 2>/dev/null; then
    echo "  skip export (python3 without numpy)"; exit 0
fi
rm -rf "$OUT" && mkdir -p "$OUT" build/tests/host/backup
fail=0
app/build/host/r10.groove_host tests/host/backup.txt build/tests/host/backup > "$OUT/backup.log" 2>&1 || {
    echo "  FAIL export: the host's dump (see $OUT/backup.log)"; exit 1; }
PY=python3 tools/export_project.sh --syx build/tests/host/backup/dump.syx --out "$OUT" --premaster --jobs 8 \
    > "$OUT/export.log" 2>&1 || { echo "  FAIL export: export_project.sh (see $OUT/export.log)"; exit 1; }
"$PY" tests/export/check_export.py "$OUT" || fail=1
# 0.3.8: the starter in 7/8 with its bass at 2x: the loop rule's bars, the MIDI file's time signature and the notes'
# times with the speed applied
mkdir -p "$OUT/time"
if app/build/host/r10.groove_render --starter-time "$OUT/time/time.r10g" > "$OUT/time/render.log" 2>&1 \
        && app/build/host/r10.groove_render "$OUT/time/time.r10g" "$OUT/time/out" --jobs 8 >> "$OUT/time/render.log" 2>&1; then
    "$PY" tests/export/check_export.py --time-check "$OUT/time/out" "$OUT" || fail=1
else
    echo "  FAIL export 7/8 (see $OUT/time/render.log)"; fail=1
fi
# 0.3.9: MUTES PATTERN: each pattern's export plays its own mutes. P01 is the starter with its tracks 4-7 muted (no
# lead stem); P02 the same beat with the lead playing and the bass and the kit's snare muted (no stem for those)
mkdir -p "$OUT/mutes"
if app/build/host/r10.groove_render --starter-mutes "$OUT/mutes/mutes.r10g" > "$OUT/mutes/render.log" 2>&1 \
        && app/build/host/r10.groove_render "$OUT/mutes/mutes.r10g" "$OUT/mutes/out" --loops 1 --jobs 8 >> "$OUT/mutes/render.log" 2>&1; then
    m="$OUT/mutes/out"
    if [ -f "$m/P01/T2 BASS.wav" ] && [ ! -f "$m/P01/T4 VA.wav" ] && [ -f "$m/P01/T1 KIT/snare.wav" ] \
            && [ ! -f "$m/P02/T2 BASS.wav" ] && [ -f "$m/P02/T4 VA.wav" ] && [ ! -f "$m/P02/T1 KIT/snare.wav" ] \
            && [ -f "$m/P02/T1 KIT/kick.wav" ] && [ -f "$m/P02/T3 KEYS.wav" ] \
            && grep -q "P01 (A1) .* muted: T4 T5 T6 T7$" "$m/README.txt" \
            && grep -q "P02 (A2) .* muted: T2 T5 T6 T7$" "$m/README.txt" && ! grep -q "(muted)" "$m/README.txt"; then
        echo "  ok   export mutes per pattern (each pattern's stems by its own mutes)"
    else
        echo "  FAIL export mutes per pattern (see $m)"; fail=1
    fi
else
    echo "  FAIL export mutes per pattern (see $OUT/mutes/render.log)"; fail=1
fi
# the restore, through the host simulator: frames made by export_project.py's own code
"$PY" tests/export/check_export.py --restore-script "$OUT/current.r10g" "$OUT/restore.txt" || fail=1
mkdir -p "$OUT/restore"
if app/build/host/r10.groove_host "$OUT/restore.txt" "$OUT/restore" > "$OUT/restore.log" 2>&1; then
    echo "  ok   export restore (cut off: the old copy; whole: loads)"
else
    echo "  FAIL export restore (see $OUT/restore.log)"; grep FAIL "$OUT/restore.log" | sed 's/^/       /'; fail=1
fi
# 0.3.5: a project in a slot region's two extents (the 64 PATTERNS load test: the 40,000-byte bank full), through
# the app: restored, loaded, saved seven times round the five regions, dumped from the slot
mkdir -p "$OUT/big"
[ -x app/build/host/r10.groove_mkload ] || ./build.sh --host > /dev/null 2>&1
if app/build/host/r10.groove_mkload "$OUT/big" > "$OUT/big/mkload.log" 2>&1 \
        && "$PY" tests/export/check_export.py --big-script "$OUT/big/64-patterns.r10g" "$OUT/big.txt" "$OUT/big" \
        && app/build/host/r10.groove_host "$OUT/big.txt" "$OUT/big" > "$OUT/big.log" 2>&1; then
    "$PY" tests/export/check_export.py --big-check "$OUT/big/64-patterns.r10g" "$OUT/big" || fail=1
else
    echo "  FAIL export big project (see $OUT/big.log)"; grep FAIL "$OUT/big.log" | sed 's/^/       /'; fail=1
fi
exit $fail
