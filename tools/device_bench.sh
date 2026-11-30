#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The on-device bench (docs/REMOTE.md § The bench, docs/DESIGN.md § CPU budget) on a connected FM-1 running r10.groove
# 0.1.4 or later: asks one telemetry frame first and refuses unless the FM-1 says it is stopped (it stops nothing
# itself: ask the person at the FM-1 to stop it), then runs the bench (about 6 minutes with the 46 drum models, the
# FM-1 silent and its panel ignored meanwhile), saves the rows to build/device_bench.txt and prints them beside the
# governor's figures (voice/pool.c, the FX cost tables) with the ratio. Sends only r10.groove's own frames (and the HELLO that finds the port).
# Needs mido and python-rtmidi (PY=/path/to/python with them; default python3).
# --core2 also times the engines on the second core (opt-in: the job runs on its 2,816 B stack).
#   tools/device_bench.sh [--port NAME] [--out FILE] [--core2]
set -u
cd "$(dirname "$0")/.."
PY="${PY:-python3}"
exec "$PY" tools/device_remote.py bench "$@"
