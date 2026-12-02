#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# r10.groove's telemetry (docs/REMOTE.md § Telemetry) from a connected FM-1 (0.1.4 or later): on for SECONDS (30),
# a line a second: measured CPU per core, the estimate, the governor's correction, cores, xruns, sheds, and per
# track the voices, the engine and the peak (dB); --prof (0.2.6 or later): the render's stage profile in place of the
# tracks (per stage, per mille of a block, the average and the worst block, each core; xruns per window; 0.2.7 or
# later: each track's voice time and voices too). Read-only:
# it asks for telemetry and turns it off at the end.
# Needs mido and python-rtmidi (PY=/path/to/python with them; default ~/fm1-venv/bin/python when it exists, else
# python3).
#   tools/device_telemetry.sh [SECONDS] [--port NAME] [--hz N] [--prof]
set -u
cd "$(dirname "$0")/.."
if [ -z "${PY:-}" ]; then
    PY=python3
    [ -x "$HOME/fm1-venv/bin/python" ] && PY="$HOME/fm1-venv/bin/python"
fi
exec "$PY" tools/device_remote.py telemetry "$@"
