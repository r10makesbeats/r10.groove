#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The on-device bench (docs/REMOTE.md § The bench, docs/DESIGN.md § CPU budget) on a connected FM-1 running r10.groove
# 0.1.4 or later: asks one telemetry frame first and refuses unless the FM-1 says it is stopped (it stops nothing
# itself: ask the person at the FM-1 to stop it), then runs the bench (about 7 minutes with the 53 drum models, the
# FM-1 silent and its panel ignored meanwhile), saves the rows to build/device_bench.txt and prints them beside the
# governor's figures (voice/pool.c, the FX cost tables) with the ratio. Sends only r10.groove's own frames (and the HELLO that finds the port).
# Needs mido and python-rtmidi (PY=/path/to/python with them; default ~/fm1-venv/bin/python when it exists, else
# python3).
# --core2 also times the engines on the second core (opt-in: the job runs on its 2,816 B stack).
# --only KINDS runs a comma list of rows in the installed build. Use --dev-live for live,livex,song,
# --dev-lab for micro,cache,cont and --dev for calibration including noteon and span.
# --load N first loads saved slot N (1..4) into the stopped FM-1 (the project in RAM is replaced).
# --pattern P (0.2.10) first picks pattern P (1..64, or its name A1..D16) for the song and live rows; the kind noteon
# (0.2.10) times a note-on for 17 engines (cold, warm, a chord, each part) and a block cut into spans.
# 0.4.3: the bench is in dev builds only (./build.sh --dev --release X.Y.Z, flashed first; docs/REMOTE.md § The bench):
# on a release this says so and sends nothing; --old for firmware 0.4.2 or older (the bench in every build, no DEV flag).
#   tools/device_bench.sh [--port NAME] [--out FILE] [--core2] [--only KINDS] [--load N] [--pattern P] [--old]
set -u
cd "$(dirname "$0")/.."
if [ -z "${PY:-}" ]; then
    PY=python3
    [ -x "$HOME/fm1-venv/bin/python" ] && PY="$HOME/fm1-venv/bin/python"
fi
exec "$PY" tools/device_remote.py bench "$@"
