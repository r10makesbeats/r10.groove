#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# r10.groove's build: fm1-base's tools/build.py on app/, with the pixel font set (Terminus) the CANDY-32 look needs.
#   ./build.sh                 the firmware: app/build/r10.groove.fwsc (JieLi toolchain, in Docker on macOS)
#   ./build.sh --host          the host simulator: app/build/host/r10.groove_host, and the export's renderer
#                              app/build/host/r10.groove_render (tools/render.c: the firmware's modules on the computer)
#                              and the load-test projects' app/build/host/r10.groove_mkload (tools/mkload.c)
#   ./build.sh --web           the browser emulator: app/build/emu/
#   ./build.sh --release X.Y   a release package
set -eu
cd "$(dirname "$0")"
export X0X_FONTSET=terminus      # fm1-base tools/gen_font.py: Terminus bitmaps, not the antialiased Barlow set
# fm1-base's pinned Python (.venv from its uv.lock) when it has been made, else python3 (needs Pillow)
PY=python3
[ -x fm1-base/.venv/bin/python ] && PY=fm1-base/.venv/bin/python
if [ "${1:-}" = "--host" ]; then
    "$PY" fm1-base/tools/build.py app "$@"
    # the renderer (tools/export_project.sh): app/src's pure-C modules (the UI aside) with tools/render.c, host only
    srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' | sort)
    ${CC:-cc} -std=c99 -O2 -ffp-contract=off -Wall -Wextra -Iapp/src -Ifm1-base/include \
        -o app/build/host/r10.groove_render tools/render.c $srcs -lm
    # the load-test projects' generator and checker (tools/make_loadtests.sh, docs/FIRST-PLAY.md § Export and backup)
    ${CC:-cc} -std=c99 -O2 -ffp-contract=off -Wall -Wextra -Iapp/src -Ifm1-base/include -Itools \
        -o app/build/host/r10.groove_mkload tools/mkload.c tools/loadtests.c $srcs -lm
    exit
fi
exec "$PY" fm1-base/tools/build.py app "$@"
