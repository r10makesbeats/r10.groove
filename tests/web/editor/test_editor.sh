#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The editor's end-to-end test (tests/web/editor/test_editor.mjs): builds the editor's WebAssembly (tools/build_wasm.sh
# --edit) into build/edit_test, then drives the site's session against a stand-in FM-1 made of the same module, and
# the editor's UI core (web/site/editor/core.js: tests/web/editor/test_ui.mjs) against it.
# Needs emcc (emsdk 6.0.10: see tools/build_wasm.sh) and node.
set -eu
cd "$(dirname "$0")/../../.."
tools/build_wasm.sh --edit build/edit_test >/dev/null
NODE_NO_WARNINGS=1 node tests/web/editor/test_editor.mjs build/edit_test
NODE_NO_WARNINGS=1 node tests/web/editor/test_ui.mjs build/edit_test
NODE_NO_WARNINGS=1 node tests/web/editor/test_examples.mjs
