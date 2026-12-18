# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""A silent, late or wrong reply must never confirm a write."""
import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
import export_project as ep

DATA = ep.PROJECT_MAGIC + bytes(696)


class Link(ep.FM1):
    def __init__(self):
        self.sent = []
        self.replies = ["restore: ready 700", "restore: got 448", "restore: got 700", "restore: done slot 2"]
        self.copy = DATA

    def stopped(self):
        return True

    def send(self, frame):
        self.sent.append(frame[4])

    def answer(self, *_):
        return self.replies.pop(0)

    def dump(self, slot, tries):
        assert slot == 1 and tries == 1
        return self.copy


class TestRestore(unittest.TestCase):
    def test_verified(self):
        self.assertIn("verified", Link().restore(DATA, 1))

    def test_abort(self):
        for i in range(3):
            dev = Link()
            dev.replies[i] = "restore: got 17"
            with self.assertRaisesRegex(SystemExit, "before commit"):
                dev.restore(DATA, 1)
            self.assertEqual(dev.sent[-1], ep.ABORT)

    def test_unverified(self):
        for ack, copy in [(None, DATA), ("restore: done slot 1", DATA), ("restore: done slot 2", b"other")]:
            dev = Link()
            dev.replies[-1] = ack
            dev.copy = copy
            with self.assertRaisesRegex(SystemExit, "unverified.*slot 2"):
                dev.restore(DATA, 1)
            self.assertEqual(dev.sent[-1], ep.FIN)

    def test_slot(self):
        dump = ep.Dump(1)
        dump.feed([ep.DUMP, ep.HEAD, 0, *ep.u35(len(DATA)), *ep.u35(ep.crc32(DATA))])
        self.assertIn("source", dump.error)


if __name__ == "__main__":
    unittest.main()
