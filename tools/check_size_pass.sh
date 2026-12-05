#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The flash pass's check (tools/check_size_pass.py; docs/DESIGN.md § RAM and flash): builds the firmware twice from
# this tree, once with the pass off (SIZE_PASS=off: the same image as a build without ir_pass) and once as it
# ships, and compares the two builds' code function by function: RAM code the same, every function with a sample
# loop and all it calls the same, the budget's hot functions the same, no constant-only call of the shared maths.
#   tools/check_size_pass.sh [./build.sh's arguments, e.g. --release X.Y.Z]
# Needs what ./build.sh needs (Docker on macOS). app/build/ ends up holding the build as it ships (the second one;
# FM1B_OPT_IR=1 only adds each unit's optimised IR beside its code). The first build's outputs: build/size_pass_check/
set -eu
cd "$(dirname "$0")/.."
REF=build/size_pass_check
rm -rf "$REF"
mkdir -p "$REF/off/o2"
if ! SIZE_PASS=off ./build.sh "$@" > "$REF/off.log" 2>&1; then
    # 0.3.12: without the pass the image no longer fits the app slot. That build never ships: it is only the code
    # this check compares with, and it is whole (linked, disassembled) before the slot is checked. So a build whose
    # one failure is the slot's is taken; any other failure stops here as before
    if [ "$(grep -c '^  FAIL' "$REF/off.log")" = 1 ] && grep -q '^  FAIL  image .* exceeds the app slot' "$REF/off.log" \
            && [ -f app/build/sizes.json ]; then
        echo "  (the build with the pass off is over the app slot: $(grep -o 'image [0-9]* B exceeds the app slot ([0-9]* B)' "$REF/off.log"); used as the reference only)"
    else
        tail -20 "$REF/off.log"; echo "check_size_pass: the build with the pass off failed"; exit 1
    fi
fi
cp app/build/o2/*.o "$REF/off/o2/"
cp app/build/unity.o app/build/ramtext.bin app/build/size_pass.json app/build/sizes.json app/build/*.elf \
    app/build/*.dis "$REF/off/"
if ! FM1B_OPT_IR=1 ./build.sh "$@" > "$REF/on.log" 2>&1; then
    tail -20 "$REF/on.log"; echo "check_size_pass: the build failed"; exit 1
fi
grep -h '^size_pass:\|^WARNING: size_pass' "$REF/on.log" || true
python3 - "$REF/off/sizes.json" app/build/sizes.json <<'PY'
import json, sys
a, b = (json.load(open(p)) for p in sys.argv[1:3])
print(f"  image {a['flash']} B without the pass, {b['flash']} B with it ({b['flash'] - a['flash']:+d}); RAM code "
      f"{a['ramtext']} -> {b['ramtext']} B; .data+.bss {a['ram']} -> {b['ram']} B")
PY
exec python3 tools/check_size_pass.py "$REF/off" app/build
