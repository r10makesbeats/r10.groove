#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The screen's golden images (tools/test.sh): each PNG in tests/golden/ against the host scenario's shot of the same
# name (build/tests/host/ui_pages/), with a tolerance: a pixel differs when a channel is off by more than 24, and a
# shot fails when more than 0.3 % of its pixels differ (the CPU readout and a live dot may move a little).
#   tools/golden.py               compare
#   tools/golden.py --bless       copy the current shots in as the goldens (after looking at them)
import os, sys
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
GOLD = os.path.join(ROOT, "tests", "golden")
SHOTS = os.path.join(ROOT, "build", "tests", "host", "ui_pages")
TOL, SHARE = 24, 0.003


def main():
    if "--bless" in sys.argv:
        os.makedirs(GOLD, exist_ok=True)
        for f in sorted(os.listdir(SHOTS)):
            if f.endswith(".png"):
                Image.open(os.path.join(SHOTS, f)).convert("RGB").save(os.path.join(GOLD, f), optimize=True)
        print("golden: blessed", len([f for f in os.listdir(GOLD) if f.endswith(".png")]), "shots")
        return 0
    fail = 0
    for f in sorted(os.listdir(GOLD)):
        if not f.endswith(".png"):
            continue
        shot = os.path.join(SHOTS, f)
        if not os.path.exists(shot):
            print("  FAIL golden", f, "(no shot)")
            fail = 1
            continue
        a = Image.open(os.path.join(GOLD, f)).convert("RGB")
        b = Image.open(shot).convert("RGB")
        if a.size != b.size:
            print("  FAIL golden", f, "(size)")
            fail = 1
            continue
        pa, pb = a.load(), b.load()
        w, h = a.size
        n = sum(1 for y in range(h) for x in range(w)
                if max(abs(pa[x, y][0] - pb[x, y][0]), abs(pa[x, y][1] - pb[x, y][1]),
                       abs(pa[x, y][2] - pb[x, y][2])) > TOL)
        if n > SHARE * w * h:
            print("  FAIL golden %s (%d pixels differ)" % (f, n))
            fail = 1
    print("  %s   golden" % ("FAIL" if fail else "ok"))
    return fail


sys.exit(main())
