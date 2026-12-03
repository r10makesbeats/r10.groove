#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The PROJECTS panel with a fake FM-1 in a browser: builds the wasm renderer and lays out OUT_DIR/projects (the panel)
# and OUT_DIR/harness (harness.html, fake_device.js, the backups it answers with), then serves it (Ctrl-C stops).
#   tests/web/projects/harness.sh OUT_DIR CURRENT.r10g [SLOT2.r10g]     -> http://127.0.0.1:8771/harness/harness.html
set -eu
[ $# -ge 2 ] || { echo "usage: harness.sh OUT_DIR CURRENT.r10g [SLOT2.r10g]" >&2; exit 2; }
OUT=$1
cd "$(dirname "$0")/../../.."
mkdir -p "$OUT/projects" "$OUT/harness"
tools/build_wasm.sh "$OUT/projects"
cp web/site/projects/*.js web/site/projects/*.css "$OUT/projects/"
cp tests/web/projects/harness.html tests/web/projects/fake_device.js "$OUT/harness/"
cp "$2" "$OUT/harness/current.r10g"
[ $# -ge 3 ] && cp "$3" "$OUT/harness/slot2.r10g"
[ "${NO_SERVE:-}" ] && exit 0
cd "$OUT" && exec python3 -m http.server "${PORT:-8771}" --bind 127.0.0.1
