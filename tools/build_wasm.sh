#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The export's renderer in WebAssembly for the site's PROJECTS panel (web/site/projects/): tools/render.c, the same
# file and the same app/src modules ./build.sh --host compiles into app/build/host/r10.groove_render, through
# tools/render_wasm.c (no fork: the worker drives it a pass at a time). Single-threaded on purpose: GitHub Pages
# sends no COOP / COEP headers, so no SharedArrayBuffer; the page runs several workers instead.
#   tools/build_wasm.sh OUT_DIR        -> OUT_DIR/render.js (an ES module: createRenderer) + OUT_DIR/render.wasm
#   tools/build_wasm.sh --edit OUT_DIR -> OUT_DIR/edit.js (createEditor) + OUT_DIR/edit.wasm: the editor's copy of the
#                                         machine (0.5.0, tools/edit_wasm.c; web/site/editor/): the same sources less
#                                         the render's reach, no file system
# Needs emcc on PATH: emsdk 6.0.10 (the commit fm1-base/template/.github/workflows/release.yml pins), e.g.
#   git clone https://github.com/emscripten-core/emsdk ~/emsdk && cd ~/emsdk
#   git checkout a2b92777574c2feda07994cd4f1079a3dfc151f8 && ./emsdk install 6.0.10 && ./emsdk activate 6.0.10
#   . ~/emsdk/emsdk_env.sh            (EMSDK_PYTHON=/path/to/python3.10+ when the system's python3 is older)
set -eu
EDIT=0
if [ "${1:-}" = --edit ]; then EDIT=1; shift; fi
if [ $# -ne 1 ]; then
    echo "usage: tools/build_wasm.sh [--edit] OUT_DIR" >&2
    exit 2
fi
mkdir -p "$1"
OUT=$(cd "$1" && pwd)
cd "$(dirname "$0")/.."
if ! command -v emcc >/dev/null 2>&1; then
    echo "build_wasm: emcc not found: install emsdk 6.0.10 and source emsdk_env.sh (see the top of this script)" >&2
    exit 1
fi
srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' | LC_ALL=C sort)
if [ $EDIT = 1 ]; then
    # (the model's calls and the control map; the linker keeps what the exports reach. GRV_EDIT_VIEW: nav.c's lists
    # for the picklists, never in the firmware)
    fns=$(grep -o 'EW_KEEP [^(]*(' tools/edit_wasm.c | sed 's/.* \**\([a-z_0-9]*\)($/_\1/' | paste -sd, -)
    # shellcheck disable=SC2086
    emcc -std=c99 -Os -ffp-contract=off -Wall -Wextra -Iapp/src -Ifm1-base/include -DGRV_EDIT_VIEW \
        -o "$OUT/edit.js" tools/edit_wasm.c $srcs \
        -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createEditor -sENVIRONMENT=web,worker,node \
        -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=256KB -sEXIT_RUNTIME=0 -sFILESYSTEM=0 \
        -sEXPORTED_FUNCTIONS="$fns,_malloc,_free" -sEXPORTED_RUNTIME_METHODS=UTF8ToString,HEAPU8
    echo "wasm     $OUT/edit.js $OUT/edit.wasm ($(wc -c < "$OUT/edit.wasm" | tr -d ' ') bytes)"
    exit 0
fi
# (the host renderer's flags: C99, -O2, no fused multiply-adds, the same include paths and no defines)
# shellcheck disable=SC2086
emcc -std=c99 -O2 -ffp-contract=off -Wall -Wextra -Iapp/src -Ifm1-base/include \
    -o "$OUT/render.js" tools/render_wasm.c $srcs \
    -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createRenderer -sENVIRONMENT=web,worker,node \
    -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=4GB -sSTACK_SIZE=1MB \
    -sFORCE_FILESYSTEM=1 -sEXIT_RUNTIME=0 \
    -sEXPORTED_FUNCTIONS=_rw_setup,_rw_pat,_rw_bpm,_rw_run,_rw_plan,_rw_plan_pass,_rw_plan_path,_rw_brk \
    -sEXPORTED_RUNTIME_METHODS=FS,ccall,UTF8ToString,HEAPU8,wasmMemory
echo "wasm     $OUT/render.js $OUT/render.wasm ($(wc -c < "$OUT/render.wasm" | tr -d ' ') bytes)"
