#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# After flashing (docs/FLASHING.md): drive the connected FM-1 as a player would, over USB-MIDI, with fm1-base's
# tools/fm1_remote.py, and read it back: the screen in words, the app's log lines (cores, load, underruns, the
# second core's jobs and sheds), the crash history. The project in the machine (0.2.14: projects start empty, so load
# or make one worth playing first), then with the mutes of tracks 4-7 flipped, then stopped and the mutes back.
# Needs mido and python-rtmidi (PY=/path/to/python with them; default python3). The output also goes to
# build/device_smoke.txt. Nothing is written to the FM-1's flash (no SAVE pressed).
#   tools/device_smoke.sh [--port NAME]
set -u
cd "$(dirname "$0")/.."
PY="${PY:-python3}"
R="$PY fm1-base/tools/fm1_remote.py $* --elf app/build/r10.groove.elf"
OUT=build/device_smoke.txt
mkdir -p build
run() { echo "> fm1_remote $*"; $R "$@" 2>&1; }
{
    echo "== r10.groove device smoke, $(date)"
    run listen wait 1500 screen log crashes
    echo "== the project in the machine playing (6 s)"
    run tap PLAY wait 6000 screen log
    echo "== the mutes of tracks 4-7 flipped (HOME + white 4..7), 10 s"
    run press HOME tapkey 6 tapkey 7 tapkey 9 tapkey 11 release HOME wait 10000 screen log
    echo "== punch-in STUTTER for 2 s (FX + white 1)"
    run press FX key 0 down wait 2000 key 0 up release FX wait 2000 log
    echo "== stopped, mutes back"
    run tap PLAY press HOME tapkey 6 tapkey 7 tapkey 9 tapkey 11 release HOME wait 800 screen log crashes
} | tee "$OUT"
echo
echo "Look for, in $OUT:"
echo "  'groove cores 2' (1: the second core is off or was given up: 'gave_up' says why, docs/FLASHING.md)"
echo "  'xruns 0' and 'redo 0' while playing; 'groove cpu' and 'c2' under about 75 each with tracks 4-7 on"
echo "  'crashes: none saved' (or no new crash); the screen line saying PLAYING, then STOPPED"
grep -n "groove \|crashes:\|screen:" "$OUT" | tail -24
