#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The export end to end on the host (no FM-1): the host simulator's DUMP of its starter project (tests/host/backup.txt,
# a raw SysEx log) -> tools/export_project.sh --syx -> build/export_test/ (the .r10g, the stems, master.wav,
# premaster.wav, pattern.mid, README.txt), checked by check_export.py (lengths, levels, the stems' sums, a stem's send,
# the kit's split, the MIDI read back, the loop-length rule); then RESTORE of that backup into the host simulator,
# cut off once (the slot stays empty across a reboot) and whole (the slot loads it). Needs python3 with numpy.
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
# the restore, through the host simulator: frames made by export_project.py's own code
"$PY" tests/export/check_export.py --restore-script "$OUT/current.r10g" "$OUT/restore.txt" || fail=1
mkdir -p "$OUT/restore"
if app/build/host/r10.groove_host "$OUT/restore.txt" "$OUT/restore" > "$OUT/restore.log" 2>&1; then
    echo "  ok   export restore (cut off: the old copy; whole: loads)"
else
    echo "  FAIL export restore (see $OUT/restore.log)"; grep FAIL "$OUT/restore.log" | sed 's/^/       /'; fail=1
fi
exit $fail
