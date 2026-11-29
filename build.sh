#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# r10.groove's build: fm1-base's tools/build.py on app/, with the pixel font set (Terminus) the CANDY-32 look needs.
#   ./build.sh                 the firmware: app/build/r10.groove.fwsc (JieLi toolchain, in Docker on macOS)
#   ./build.sh --host          the host simulator: app/build/host/r10.groove_host
#   ./build.sh --web           the browser emulator: app/build/emu/
#   ./build.sh --release X.Y   a release package
set -eu
cd "$(dirname "$0")"
export X0X_FONTSET=terminus      # fm1-base tools/gen_font.py: Terminus bitmaps, not the antialiased Barlow set
# fm1-base's pinned Python (.venv from its uv.lock) when it has been made, else python3 (needs Pillow)
PY=python3
[ -x fm1-base/.venv/bin/python ] && PY=fm1-base/.venv/bin/python
exec "$PY" fm1-base/tools/build.py app "$@"
