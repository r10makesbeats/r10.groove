#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
# The screen's golden images (tools/test.sh): each PNG in tests/golden/ against the host scenario's shot of the same
# name (build/tests/host/ui_pages/), with a tolerance: a pixel differs when a channel is off by more than 24, and a
# shot fails when more than 0.3 % of its pixels differ (the CPU readout and a live dot may move a little).
#   tools/golden.py               compare
#   tools/golden.py --bless       copy the current shots in as the goldens (after looking at them)
# and the ui_motion scenario's shot pairs (pairs() below): a partial push against a whole redraw, exact.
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
    return fail | pairs()


# The screen's partial pushes (0.2.16: the playhead's block, a meter's rows, a live dot, a key, a wipe's strips) must
# add up to the picture a whole redraw gives: tests/host/ui_motion.txt shoots NAME.png, asks for a redraw of
# everything ("redraw") and shoots NAME_full.png at the same instant; the two must be the same, pixel for pixel.
def pairs():
    d = os.path.join(ROOT, "build", "tests", "host", "ui_motion")
    fail = n = 0
    for f in sorted(os.listdir(d)) if os.path.isdir(d) else []:
        if not f.endswith("_full.png"):
            continue
        part = os.path.join(d, f[:-9] + ".png")
        if not os.path.exists(part):
            print("  FAIL partial pushes", f, "(no shot before it)")
            fail = 1
            continue
        a = Image.open(part).convert("RGB")
        b = Image.open(os.path.join(d, f)).convert("RGB")
        n += 1
        if a.size != b.size or a.tobytes() != b.tobytes():
            pa, pb = a.load(), b.load()
            bad = [(x, y) for y in range(a.size[1]) for x in range(a.size[0]) if pa[x, y] != pb[x, y]]
            print("  FAIL partial pushes %s: %d pixels differ, x %d..%d y %d..%d" % (
                f[:-9], len(bad), min(p[0] for p in bad), max(p[0] for p in bad), min(p[1] for p in bad),
                max(p[1] for p in bad)))
            fail = 1
    print("  %s   partial pushes (%d pairs)" % ("FAIL" if fail or not n else "ok", n))
    return 1 if fail or not n else 0


sys.exit(main())
