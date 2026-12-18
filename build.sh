#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# r10.groove's build: fm1-base's tools/build.py on app/, with the pixel font set (Terminus) the CANDY-32 look needs.
#   ./build.sh                 the firmware: app/build/r10.groove.fwsc (JieLi toolchain, in Docker on macOS)
#   ./build.sh --host          the host simulator: app/build/host/r10.groove_host, and the export's renderer
#                              app/build/host/r10.groove_render (tools/render.c: the firmware's modules on the computer)
#                              and the load-test projects' app/build/host/r10.groove_mkload (tools/mkload.c)
#   ./build.sh --web           the browser emulator: app/build/emu/
#   ./build.sh --release X.Y   a release package
#   ./build.sh --dev [--release X.Y.Z]   calibration including noteon/span (docs/REMOTE.md § The bench)
#   ./build.sh --dev-live      song, live and livex
#   ./build.sh --dev-lab       micro, cache with prerequisites, and contention
#                              (GROOVE_DEV=1, tools/gen_dev.py; a build without --dev leaves it out, as releases do).
#                              With --release, the release's version and identity, the package renamed
#                              NAME-X.Y.Z-dev.fwsc: everything but app/src/dev/ (code and constants) sits where the
#                              release build puts it, the version string included (the telemetry's DEV flag tells them
#                              apart, docs/REMOTE.md § Telemetry)
set -eu
cd "$(dirname "$0")"
GROOVE_DEV=0
GROOVE_BENCH=cal
REL=
n=$#
prev=
while [ "$n" -gt 0 ]; do              # (the arguments rotated once: --dev taken out, the release's version noted)
    a=$1
    shift
    n=$((n - 1))
    if [ "$a" = --dev ] || [ "$a" = --dev-live ] || [ "$a" = --dev-lab ]; then
        [ "$GROOVE_DEV" = 0 ] || { echo "choose one bench build" >&2; exit 2; }
        GROOVE_DEV=1
        [ "$a" = --dev ] || GROOVE_BENCH=${a#--dev-}
    else
        [ "$prev" = --release ] && REL=$a
        set -- "$@" "$a"
    fi
    prev=$a
done
export GROOVE_DEV GROOVE_BENCH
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
if [ "$GROOVE_DEV" = 1 ] && [ -n "$REL" ]; then
    "$PY" fm1-base/tools/build.py app "$@"
    suffix=dev
    [ "$GROOVE_BENCH" = cal ] || suffix=dev-$GROOVE_BENCH
    for f in app/build/*-"$REL".fwsc; do         # (the release's file name is the release build's own)
        mv "$f" "${f%.fwsc}-$suffix.fwsc"
        echo "dev      $f -> ${f%.fwsc}-$suffix.fwsc"
    done
    exit
fi
exec "$PY" fm1-base/tools/build.py app "$@"
