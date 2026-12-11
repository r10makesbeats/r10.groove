#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# r10.groove's tests, host only (no toolchain, no Docker): the pure-C unit tests of app/src's modules, then the host
# simulator built from the app and every scenario in tests/host/ run on it. Exits non-zero on any failure.
#   tools/test.sh               everything
#   tools/test.sh unit          the unit tests only
#   tools/test.sh host [NAME]   the scenarios only (NAME: one of tests/host/NAME.txt)
#   tools/test.sh export        the export end to end only (tests/export/test_export.sh)
# Output: build/tests/ (logs, the unit binary, each scenario's WAVs and PNG shots in build/tests/host/NAME/); then
# the screen's golden images (tools/golden.py: tests/golden/ against the ui_pages shots, with a tolerance)
set -u
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
OUT=build/tests
FAIL=0
mkdir -p "$OUT"
what="${1:-all}"

if [ "$what" = all ] || [ "$what" = unit ]; then
    # the engines' rate contract (engines/engine.h): an engine's per-sample constants come from the note's sr / dt,
    # never GROOVE_SR (the voice may be lowered: docs/DESIGN.md § Lo-fi rate). engine.c's rate table is the one use
    if grep -n 'GROOVE_SR' app/src/engines/*.c | grep -v '^app/src/engines/engine.c:'; then
        echo "  FAIL GROOVE_SR in an engine (above): use engine_note_t.sr / dt"; FAIL=1
    fi
    # the governor's lines follow fm1-base's render-ahead (groove.h GROOVE_AHEAD): the device's build is told by
    # fm1-base; the host's tools and these tests take 1, which must be what app/fm1.toml builds the device with
    if ! grep -q '^audio_ahead = true' app/fm1.toml; then
        echo "  FAIL app/fm1.toml has no audio_ahead = true: groove.h's host default (GROOVE_AHEAD 1) is not the device's"; FAIL=1
    fi
    # (0.5.9) the CIRCUIT hats' recording as tools/gen_hat_sample.py writes it from assets/hat/hh.wav (checked in)
    if ! python3 tools/gen_hat_sample.py --check; then
        echo "  FAIL app/src/engines/kit_hat_smp.c / .h: run tools/gen_hat_sample.py"; FAIL=1
    fi
    # the modules the unit tests cover: every pure-C file in app/src but the UI (which needs the platform's gfx).
    # -Wdouble-promotion -Wfloat-conversion: the device has no double FPU (and links no soft-double), so the modules
    # stay float-only (test_theme.c alone turns them off for its own host-only double maths). GROOVE_DEV=1: the dev
    # units (app/src/dev/: the on-device bench) built in, as a dev build has them
    # (and tools/loadtests.c, the load-test projects' builder: host only, but held to the same flags)
    srcs=$(find app/src -name '*.c' ! -path 'app/src/ui/*' | sort)
    if $CC -std=c99 -O2 -ffp-contract=off -Wall -Wextra -Werror -Wdouble-promotion -Wfloat-conversion -DGROOVE_DEV=1 \
            -Iapp/src -Ifm1-base/include -Itools -o "$OUT/unit" $srcs tools/loadtests.c tests/unit/*.c -lm \
            > "$OUT/unit_build.log" 2>&1; then
        "$OUT/unit" || FAIL=1
    else
        echo "  FAIL the unit tests did not build:"; sed 's/^/       /' "$OUT/unit_build.log"; FAIL=1
    fi
fi

if [ "$what" = all ] || [ "$what" = host ]; then
    if ./build.sh --host > "$OUT/host_build.log" 2>&1; then
        exe=app/build/host/r10.groove_host
        for s in tests/host/*.txt; do
            name=$(basename "$s" .txt)
            [ -n "${2:-}" ] && [ "$2" != "$name" ] && continue
            mkdir -p "$OUT/host/$name"
            if "$exe" "$s" "$OUT/host/$name" > "$OUT/host/$name.log" 2>&1; then
                echo "  ok   host $name"
            else
                echo "  FAIL host $name (see $OUT/host/$name.log)"
                grep FAIL "$OUT/host/$name.log" | sed 's/^/       /'
                FAIL=1
            fi
        done
    else
        echo "  FAIL the host simulator did not build:"; tail -20 "$OUT/host_build.log" | sed 's/^/       /'; FAIL=1
    fi
fi

# the export end to end (tests/export/: the host's dump, the renderer, the stems and the MIDI checked, a restore)
if [ "$what" = all ] || [ "$what" = export ]; then
    [ -x app/build/host/r10.groove_render ] || ./build.sh --host > "$OUT/host_build.log" 2>&1
    tests/export/test_export.sh || FAIL=1
fi

# the screen's golden images: the ui_pages shots against tests/golden/ (tools/golden.py --bless after a look)
if { [ "$what" = all ] || { [ "$what" = host ] && { [ -z "${2:-}" ] || [ "$2" = ui_pages ]; }; }; } \
        && [ -d build/tests/host/ui_pages ]; then
    PY=python3
    [ -x fm1-base/.venv/bin/python ] && PY=fm1-base/.venv/bin/python
    "$PY" tools/golden.py || FAIL=1
fi

[ $FAIL = 0 ] && echo "tests: all passed" || echo "tests: FAILED"
exit $FAIL
