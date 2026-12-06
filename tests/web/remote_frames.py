#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""The bytes fm1-base's tools/fm1_remote.py sends for each command line given (one argument a line, its words
fm1_remote's commands), as JSON: {line: [[F0 .. F7], ...]}. No MIDI port and no wait: its FM1 class runs with a stand-in
output and its sleeps and answer reads skipped. tests/web/test_frames.mjs compares web/site/remote/frames.js with this.
fm1-base is only read."""
import contextlib
import json
import os
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "fm1-base", "tools"))
import fm1_remote  # noqa: E402


class Msg:
    def __init__(self, kind, data):
        self.data = list(data)


class Mido:
    Message = Msg


class Out:
    def __init__(self):
        self.sent = []

    def send(self, m):
        self.sent.append([0xF0, *m.data, 0xF7])


class Inp:
    def iter_pending(self):
        return iter(())


def run(line):
    fm = fm1_remote.FM1.__new__(fm1_remote.FM1)       # (no port: __init__ would look for one)
    fm.mido, fm.out, fm.inp, fm.name = Mido(), Out(), Inp(), "test"
    fm.btn = fm.keys = 0
    fm.listening, fm.elf = False, None
    fm.frames = lambda head, secs, until=None: []
    with contextlib.redirect_stdout(sys.stderr):   # (its own prints: no answers here)
        fm.run(line.split())
    return fm.out.sent


time.sleep = lambda s: None
print(json.dumps({line: run(line) for line in sys.argv[1:]}))
