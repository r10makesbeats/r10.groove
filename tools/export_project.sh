#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# Export, back up and restore an r10.groove project (docs/FIRST-PLAY.md § Export and backup): pulls the project from a
# connected FM-1 (0.1.6 or later), writes <name>.r10g, then renders WAV stems, master.wav and pattern.mid per pattern on
# this computer with the firmware's own code (app/build/host/r10.groove_render: ./build.sh --host, built if missing).
# Sends only r10.groove's own frames (and the HELLO that finds the port). Needs mido + python-rtmidi to reach the FM-1
# (PY=/path/to/python with them; default ~/fm1-venv/bin/python when it exists, else python3); --file needs neither.
#   tools/export_project.sh [--port NAME] [--slot N | --current | --file BACKUP] [--loops N] [--master on|off]
#                           [--rate 44100|48000] [--out DIR] [--seed N] [--backup-only]
#   tools/export_project.sh --restore FILE --slot N          (refused unless the FM-1 is stopped)
set -u
cd "$(dirname "$0")/.."
if [ -z "${PY:-}" ]; then
    PY=python3
    [ -x "$HOME/fm1-venv/bin/python" ] && PY="$HOME/fm1-venv/bin/python"
fi
exec "$PY" tools/export_project.py "$@"
