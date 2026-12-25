#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# Run after ./build.sh --host. Uses Emscripten and Node 24+. No USB or network.
set -euo pipefail
cd "$(dirname "$0")/../.."
node web/site/tests/releases.test.mjs
node tests/web/defaults/test_defaults.mjs
node tests/web/test_remote_pad.mjs
node tests/web/test_frames.mjs
tests/web/editor/test_editor.sh
tests/web/projects/test_wasm_render.sh build/edit_test/{EMBER,NIGHTBUS,RIPPLE}.r10g
# Version ordering, compatibility metadata and bench-build exclusion. No fixture is ever uploaded.
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
mkdir "$scratch/packages"
for v in 1.0.0-dev 1.0.0-dev-live 1.0.0-dev-lab 1.0.0 1.0.0-rc10 1.0.0-rc2 0.5.9 0.5.11; do
    printf 'fixture %s\n' "$v" > "$scratch/packages/r10.groove-$v.fwsc"
done
tools/make_pages.sh "$scratch/site" --fwsc-dir "$scratch/packages" --no-wasm
node web/site/tests/releases.test.mjs "$scratch/site/firmware/releases.json"
# The reader fetches the exact URL in HELLO, including on a clean checkout with no app/build.
python3 fm1-base/tools/gen_words.py app/words.tsv "$scratch/reference" "$scratch/ann_words.h"
for dict in "$scratch/reference/"*.json; do
    cmp "$dict" "$scratch/site/words/${dict##*/}"
done
cmp LICENSE "$scratch/site/LICENSE.txt"
cmp NOTICE "$scratch/site/NOTICE.txt"
python3 - "$scratch/site/firmware" <<'PY'
import json, sys
from pathlib import Path
credits = json.loads(Path("firmware.json").read_text())["credits"]
for model in ("9W9", "6W6", "8W8"):
    assert f"{model} by A Thousand Details - https://github.com/athousanddetails/schwung-{model}" in credits
p = Path(sys.argv[1])
releases = json.loads((p / 'releases.json').read_text())
assert [r['version'] for r in releases] == ['1.0.0', '1.0.0-rc10', '1.0.0-rc2', '0.5.11', '0.5.9']
assert [r['prerelease'] for r in releases[:3]] == [False, True, True]
assert all(r['project'] == 25 for r in releases[:3])
assert not list(p.glob('*-dev*.fwsc'))
PY
