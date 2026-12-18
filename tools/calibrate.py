#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""The governor's cost tables from an on-device bench (docs/DESIGN.md § CPU budget, docs/REMOTE.md § The bench).

    tools/calibrate.py build/device_bench.txt [--noteon build/device_bench_notes.txt]
                       [--out app/src/voice/cost_tables.h] [--margin 10]

Reads the bench's rows (tools/device_bench.sh saves them; the table it prints under them is ignored) and writes the
generated header every estimate reads: the voices' (voice/pool.c: VPOOL_COST_PM, the per-model tables, the filter,
the lo-fi rate's factors and its interpolators' per-track cost), the inserts' and punch-ins' (fx/fx_insert.c,
fx/fx_punch.c), the sends', the master's, the post hooks' and the empty machine's (core/mix.h MIX_BASE_PM). Each
figure is the bench's (per mille of one core a 5.8 ms block) times 1 + margin %, rounded up. Then prints what the
new tables say beside every row, and the whole-mix check (mix 8va). The measured / estimated correction
(core/govern.c) stays the backstop for the units' spread and for what the bench does not cover.

Which rows: a voice is its engine's v4 row (4 voices held, a block's time over the 4: its per-voice share of the
track's fixed cost in it), or the engine's largest count where its cap is lower; an engine's dearest model is its
VPOOL_COST_PM; VA, FM2, KEYS, STRINGS, KIT, MALLETS, ORGAN and CHOIR have their own tables or terms (pool.c
full_pm). A lowered rate's factor is its v4 row over the 44 kHz one; what one voice at that rate costs above that
(the interpolators: a track's, not a voice's) is VPOOL_SET_PM.

A note-on's own cost (0.2.13: the split and the governor's admission count it, core/core.c): the "noteon ENGINE pm
COLD warm WARM" rows (0.2.10 or later; --noteon FILE when they are in another bench's file than the rest), cold (the
first note of its engine in a block: its code out of the cache) and warm (the next ones) by engine, NOTEON_COLD_PM
and NOTEON_WARM_PM. An engine with no row (the bench strikes the loaded project's engines only) takes the dearest
measured one's, or the nearest engine's where NOTEON_NEAR names one (0.4.4). Host only, numpy-free.

0.4.4: the punch-ins' rows from 0.3.8 on time the guard with them (it runs while one sounds): CT_FXP_GUARD_PM is 0
then (a stack of them counts it once a punch-in: on the safe side). A lowered set's cost (VPOOL_SET_PM) is what a
lone voice at that rate costs over the tables' voice (the v1 rows: the engines' median), not v1 - v4's difference
against 44 kHz, which read 16 against the 16-24 the 22 kHz tracks cost on the 0.4.3 bench. MALLETS by model
(CT_MALLETS_PM: CHIMES and BELL drive a fifth phasor)."""
import argparse
import math
import os
import re
import statistics
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINES = ["KIT", "BASS", "VA", "FM2", "STRINGS", "BRASS", "KEYS", "MIDI", "SUB", "ORGAN", "MALLETS", "ENSEMBLE",
           "FLUTE", "CHOIR", "-", "TEXTURE", "PIANO", "HORN", "ACID"]   # ("-": id 14, WAVETABLE until 0.5.2, retired: no
                                                                          # voice)
# PLACEHOLDERS: an engine no device bench has timed yet (PIANO, 0.2.20) costs an estimate (% of a core a voice, then
# its 22 and 11 kHz cost as % of that) x HOST_ENG_X, until a device bench holds its rows ("eng PIANO m0 r44 v1 / v4",
# and r22, r11); measured rows always win. PIANO's is not the host bench's figure (tools/bench.sh "PIANO, 4 struck":
# 6.15 %): its modes turn in passes of two because the device has 16 registers for everything (a pass of four spills:
# 57 instructions a frame against 2 x 17), which a desktop core runs slower than wider passes (4.63 % with passes of
# four). So it is read off the target's listing against the two engines of the same phasor form the device has
# timed: MALLETS (a 64-instruction frame, 22.5 per mille a voice with the chain) and KEYS reed (130, 41.8): a
# twelve-mode PIANO frame is 102 instructions, 34 per mille on that line. Its lowered rates: those two engines'
# factors. x 1.5 keeps the governor on the safe side until the bench says. Its note-on has no row either: the
# dearest measured one's, as for every engine without
# HORN (0.4.0): the host bench's own figures (tools/bench.sh "HORN three reeds, 4 held": 6.63 % a voice, x0.69 and
# x0.48 at 22 and 11 kHz): three polyBLEP reeds, a biquad and a one-pole, plain loops the host and the device run alike
# a note-on's row missing (the bench did not strike it): the nearest timed engine's, by what its note-on does (BRASS
# sets up a slot as STRINGS does; ORGAN's drawbars as KEYS' partials; ENSEMBLE's oscillators as VA's)
# ACID (0.5.6): not the host bench's 13.0 % a voice (tools/bench.sh "ACID POLY, 4 held (RES 90, DRIVE 60)"): its ladder
# is one long chain of dependent operations a frame, which a desktop core runs at its latency (25 ns a frame against
# HORN's 10.6) while the device runs it an instruction after another. Read off the target's listing against HORN, the
# same form (16-frame passes, flash code) that the device has timed at 70 per mille: ACID's loops count 334 against
# HORN's 209 (tools/target_budget.sh), its engine part about 1.6 x HORN's, so about 100 per mille with the chain; 8.0 %
# x 1.5 = 120 keeps the governor on the safe side until a device bench says. Its lowered rates: the host bench's
# factors (x0.56 / x0.32). Its note-on: SUB's (a few exponentials, no tables)
NOTEON_NEAR = {"BRASS": "STRINGS", "ORGAN": "KEYS", "ENSEMBLE": "VA", "ACID": "SUB"}
HOST_ENG_X = 1.5
HOST_ENG = {"PIANO": (3.4, 66, 44), "HORN": (6.63, 69, 48), "ACID": (8.0, 56, 32)}
FX = ["NONE", "SAT", "CLIP", "COMP", "CHORUS", "EQ3", "DJFILT", "CRUSH", "TAPE", "VINYL", "DUCK", "PHASER", "GATE",
      "FUZZ", "SAMPLER", "TRANSIENT", "RING", "CODEC"]
# PLACEHOLDERS: the insert types no device bench has timed yet cost their host bench
# figure (tools/bench.sh "inserts", the dearer of the defaults and every value at its dearest, % of a core; mono,
# stereo) x HOST_FXI_X, until a device bench holds their rows ("fx NAME typ|max mono|st"); measured rows always win.
# PHASER and SAMPLER are chains of recursive filters (each stage waits on the last), which the host runs dear: the
# device ran EQ3's and DJ FILTER's at 0.4-0.55 x their host figure (0.1.8), so theirs take x HOST_FXI_CHAIN_X (still
# about 2 x what that ratio says). PHASER's row is its 12 stages: fx_insert.c scales it by (stages + 6) / 18
FXI_DRIVE = ("SAT", "CLIP")       # separate high-drive costs, in CT_FXI_DRIVE_PM
HOST_FXI_X = 2.5
HOST_FXI_CHAIN_X = 1.0
HOST_FXI = {"PHASER": (18.82, 21.54), "GATE": (1.57, 2.07), "FUZZ": (3.62, 7.25), "SAMPLER": (3.07, 4.98),
            "TRANSIENT": (2.77, 3.68), "RING": (1.44, 1.44), "CODEC": (3.69, 5.43)}
PIN = ["STUTTER", "TAPESTOP", "SWEEPLP", "SWEEPHP", "CRUSH", "BRAKE", "CHOP", "PITCHDROP", "FREEZE", "REVERSE", "RADIO",
       "PUMP", "OCTDOWN", "WOBBLE", "HALFTIME", "ROLL", "SCRATCH", "BACKSPIN", "SPINUP", "THROW", "WASH", "ECHOOUT",
       "RISER", "KILLLO", "KILLMID", "KILLHI", "JET", "VOWEL", "RING", "GRAIN", "OCTUP", "DOUBLE"]
# PLACEHOLDERS: the punch-ins no device bench has timed yet (page 2, 2026-11-30: ids 16-31) cost their host bench
# figure (tools/bench.sh "punch-ins", the dearer of the defaults and every value at its top, % of a core) x
# HOST_PIN_X, until a device bench holds their rows ("pin NAME", "pin NAME max"); measured rows always win (the
# dearer of the two). The send punch-ins (THROW WASH ECHOOUT) wake the DELAY / REVERB: their device rows time that.
HOST_PIN_X = 2.5
HOST_PIN = {16: 5.07, 17: 5.37, 18: 7.37, 19: 0.84, 20: 0.84, 21: 0.84, 22: 8.64, 23: 6.07, 24: 7.50, 25: 5.50,
            26: 4.61, 27: 5.91, 28: 4.99, 29: 7.72, 30: 7.34, 31: 6.37}
# PLACEHOLDER: the punch-ins' guard (0.3.8, fx_punch.c: a punch-in never makes the signal louder; it runs while any
# of them sounds) has no device row yet ("pin GUARD"): its host figure x HOST_PIN_X. Measured as tools/bench.c's
# run_pin times a punch-in (a block of noise, the best of seven runs), with the guard less 0.3.7's code: 427 ns a
# block, the median over the 26 punch-ins whose own code did not change (267 .. 644), where page 2's rows above are
# 523 ns for each % of a device core: 0.82 %
HOST_PIN_GUARD = 0.82
DRUMS = 71                            # (engines/engine.h DRUM_COUNT)
# DRUM_CHOKE in engines/engine.c. Repeated hits on four lanes of the same hat leave one voice.
CHOKED = (3, 4, 31, 32, 37, 38, 67, 68, 69, 70)
# PLACEHOLDERS: the drum models no device bench has timed yet (the ANALOG, FM DRUM and MODAL families, 2026-11-29:
# models 21-45; the FX family, 0.3.12: 46-52; the CIRCUIT family, 0.5.7: 53-66, its hats 0.5.9: 67-70) cost their host bench figure (tools/bench.sh "KIT per model", the engine with the chain's share, % of
# a core) x HOST_KIT_X, until a device bench holds their rows ("eng KIT mN ..."); a model's measured rows always win.
# The device read 1.0-1.3 x the host bench on the CLASSIC models (0.1.7): x 2.5 keeps the governor on the safe side.
HOST_KIT_X = 2.5
HOST_KIT = {21: 4.05, 22: 3.38, 23: 3.43, 24: 3.71, 25: 3.64, 26: 2.52, 27: 3.45, 28: 3.41, 29: 2.87, 30: 3.66,
            31: 3.70, 32: 3.71, 33: 3.72, 34: 3.49, 35: 4.20, 36: 3.68, 37: 2.47, 38: 4.26, 39: 4.80, 40: 3.19,
            41: 4.22, 42: 3.83, 43: 3.63, 44: 3.50, 45: 3.00,
            46: 4.94, 47: 5.02, 48: 6.98, 49: 4.90, 50: 4.67, 51: 4.24, 52: 5.11,   # (46-52: 0.4.0's rework)
            53: 3.08, 54: 4.65, 55: 4.22, 56: 4.16, 57: 4.20, 58: 4.85, 59: 4.42,   # (53-66: CIRCUIT, 0.5.7)
            60: 5.65, 61: 5.28, 62: 4.43, 63: 4.21, 64: 4.27, 65: 4.64, 66: 4.66,
            67: 2.82, 68: 2.81, 69: 3.78, 70: 7.00}   # (67-70: CIRCUIT's hats, 0.5.9; CHICK and SWISH timed 2 at a time)
OLD_MIX = False                       # (main: the bench's firmware ran the master in "mix empty")


def parse(path):
    """{row words before 'pm': pm}, and the head's firmware version"""
    rows, fw = {}, None
    with open(path, encoding="utf-8") as f:
        for ln in f:
            w = ln.split()
            if not w:
                continue
            if w[0] == "bench" and "fw" in w:
                fw = w[w.index("fw") + 1]
                continue
            if w[0] == "row":                  # (the printed table below the rows: done)
                break
            if "pm" in w and w.index("pm") + 1 < len(w):
                try:
                    rows[" ".join(w[:w.index("pm")])] = float(w[w.index("pm") + 1])
                except ValueError:
                    pass
    if not rows:
        sys.exit(f"calibrate: no bench rows in {path}")
    return rows, fw


def parse_noteon(path):
    """{engine: (cold, warm)} from the "noteon ENGINE pm C warm W" rows, per mille of a block a note-on"""
    out = {}
    with open(path, encoding="utf-8") as f:
        for ln in f:
            w = ln.split()
            if len(w) >= 6 and w[0] == "noteon" and w[1] in ENGINES and w[2] == "pm" and w[4] == "warm":
                try:
                    out[w[1]] = (float(w[3]), float(w[5]))
                except ValueError:
                    pass
            if w and w[0] == "row":
                break
    return out


def version(v):
    try:
        return tuple(int(x) for x in v.split("."))
    except (AttributeError, ValueError):
        return (0, 0, 0)


class Cal:
    def __init__(self, rows, margin):
        self.rows, self.k = rows, 1.0 + margin / 100.0
        self.missing = []
        self.placeholders = []
        self.pin_placeholders = []
        self.guard_placeholder = False
        self.fxi_placeholders = []
        self.eng_placeholders = []
        self.pins_guarded = False

    def get(self, name, default=0.0):
        if name in self.rows:
            return self.rows[name]
        self.missing.append(name)
        return default

    def up(self, x):
        return max(0, int(math.ceil(x * self.k - 1e-9)))

    def marginal(self, eng, m, rate):
        """one more voice's cost: (4 v4 - v1) / 3 (the track's fixed part out), else its row"""
        k1, k4 = f"eng {eng} m{m} r{rate} v1", f"eng {eng} m{m} r{rate} v4"
        if k1 in self.rows and k4 in self.rows:
            return max(0.0, (4.0 * self.rows[k4] - self.rows[k1]) / 3.0)
        return self.voice(eng, m, rate)

    def has(self, eng, m, rate=44):
        """the bench timed this variant"""
        return any(f"eng {eng} m{m} r{rate} v{v}" in self.rows for v in (4, 2, 1))

    def voice(self, eng, m, rate=44):
        """an engine variant's per-voice row: v4, else the largest count it has"""
        for v in (4, 2, 1):
            key = f"eng {eng} m{m} r{rate} v{v}"
            if key in self.rows:
                return self.rows[key]
        self.missing.append(f"eng {eng} m{m} r{rate}")
        return 0.0


def tables(c):
    """the generated values: {name: int or list}"""
    t = {}
    filt = max(0.0, c.voice("VA", 2) - c.voice("VA", 0))   # the filter (and its envelope, an LFO) on a VA voice
    t["VPOOL_FILTER_PM"] = c.up(filt)
    va_worst = c.voice("VA", 1) - filt
    fm_worst = c.voice("FM2", 1) - filt
    keys = [c.voice("KEYS", m) for m in range(4)]
    strs = [c.voice("STRINGS", m) for m in range(2)]
    timed = [m for m in range(DRUMS) if c.has("KIT", m)]
    kit = [c.voice("KIT", m) if m in timed else HOST_KIT[m] * 10.0 * HOST_KIT_X for m in range(DRUMS)]
    c.placeholders = [m for m in range(DRUMS) if m not in timed]
    full = {
        # KIT: (an out-of-range model) the dearest the device has timed
        "KIT": max(kit[m] for m in timed), "BASS": max(c.voice("BASS", m) for m in range(3)), "VA": va_worst, "FM2": fm_worst,
        "STRINGS": max(strs), "BRASS": max(c.voice("BRASS", m) for m in range(5)), "KEYS": max(keys), "MIDI": 0.0, "-": 0.0,
        "SUB": max(c.voice("SUB", 0), c.voice("SUB", 1)), "ORGAN": c.voice("ORGAN", 1),
        "MALLETS": max(c.voice("MALLETS", m) for m in range(8)), "ENSEMBLE": c.voice("ENSEMBLE", 0),
        "FLUTE": c.voice("FLUTE", 0), "CHOIR": c.voice("CHOIR", 1),
        "TEXTURE": max(c.voice("TEXTURE", m) for m in range(6)),
    }
    for e, h in HOST_ENG.items():
        if c.has(e, 0):
            full[e] = c.voice(e, 0)
        else:
            full[e] = h[0] * 10.0 * HOST_ENG_X
            c.eng_placeholders.append(e)
    t["VPOOL_COST_PM"] = [c.up(full[e]) for e in ENGINES]
    t["KIT_PM"] = [c.up(x) for x in kit]
    t["KEYS_PM"] = [c.up(x) for x in keys]
    t["STR_PM"] = [c.up(x) for x in strs]
    mal = [c.voice("MALLETS", m) if c.has("MALLETS", m) else None for m in range(8)]   # (an old bench: no CHIMES / BELL)
    t["MALLETS_PM"] = [c.up(x if x is not None else max(y for y in mal if y is not None)) for x in mal]
    # A single saw pair on each of eight tracks pays more lane overhead than a chord on one track.
    t["VA_LEAN_PM"] = c.up(max(c.voice("VA", 0), c.rows.get("mixcp 8va voices", 0.0) / 8.0))
    t["FM2_LEAN_PM"] = c.up(c.voice("FM2", 0))
    t["SUB_POLY_PM"] = c.up(c.voice("SUB", 0))
    t["ORGAN_LOW_PM"] = c.up(c.voice("ORGAN", 0))
    one, four = c.voice("CHOIR", 0), c.voice("CHOIR", 1)
    singer = max(0.0, (four - one) / 3.0)
    t["CHOIR_PM_BASE"], t["CHOIR_PM_SINGER"] = c.up(one - singer), c.up(singer)
    # the lo-fi rate: each engine's factor (its dearest variant's v4 at 22 / 11 over 44), and a track's set cost
    pct, extra = [], {22: [], 11: []}
    dear = {"KIT": None, "VA": 1, "FM2": 1, "STRINGS": 1, "CHOIR": 1, "ORGAN": 1, "SUB": 1,
            "KEYS": 1}
    for e in ENGINES:
        if e in ("MIDI", "-"):
            pct.append([100, 100, 100])
            continue
        if e in c.eng_placeholders:
            pct.append([100, HOST_ENG[e][1], HOST_ENG[e][2]])
            continue
        if e == "KIT":
            # Rate fallback for older benches and the filter. A choked hat has no four-voice slope.
            m = max((i for i in timed if i not in CHOKED), key=lambda i: kit[i])
        else:
            m = dear.get(e, 0) or 0
        r44 = c.marginal(e, m, 44)
        row = [100]
        for r in (22, 11):
            row.append(min(100, int(round(100.0 * c.marginal(e, m, r) / r44))) if r44 > 0 else 100)
            k1v, k4v = f"eng {e} m{m} r{r} v1", f"eng {e} m{m} r{r} v4"
            b1, b4 = f"eng {e} m{m} r44 v1", f"eng {e} m{m} r44 v4"
            if all(k in c.rows for k in (k1v, k4v, b1, b4)):
                extra[r].append((c.rows[k1v] - c.rows[k4v]) - (c.rows[b1] - c.rows[b4]))
        pct.append(row)
    t["VPOOL_RATE_PCT"] = pct
    # a lowered set's own cost (its interpolators, the halfband, the set's scans), a track a block: what a lone voice
    # costs at that rate over what the tables say for the voice alone (0.4.4: the v1 rows against the tables with no
    # set cost, the engines' median; TEXTURE's one bed and BASS's two lines are their own kinds and left out). An old
    # bench with no v1 rows: v1 - v4 against 44 kHz, x 4 / 3 (the v4 row holds a quarter of it)
    t["VPOOL_SET_PM"] = [0, 0, 0]
    need = {22: [], 11: []}
    for k, v in c.rows.items():
        w = k.split()
        if w[0] == "eng" and len(w) == 5 and w[4] == "v1" and w[3] in ("r22", "r11") and w[1] not in ("KIT", "TEXTURE", "BASS"):
            p = predict(t, w)
            if p is not None:
                need[int(w[3][1:])].append(v - p)
    t["VPOOL_SET_PM"] = [0] + [c.up(max(0.0, statistics.median(need[r]))) if need[r] else
                               c.up(max(0.0, statistics.median(extra[r]) * 4.0 / 3.0) if extra[r] else 0.0)
                               for r in (22, 11)]
    # Per-model reduced costs. Remove the interpolator once from each measured group. The four-hit
    # rows are per active voice, including hats where three strikes have already been choked.
    t["KIT_LOW_PM"] = []
    for j, rate in enumerate((22, 11), 1):
        fixed = t["VPOOL_SET_PM"][j]
        low = []
        for m, full_pm in enumerate(t["KIT_PM"]):
            measured = []
            for n in (1, 4):
                key = f"eng KIT m{m} r{rate} v{n}"
                if key in c.rows:
                    voices = 1 if m in CHOKED else n
                    measured.append(c.up(c.rows[key] - fixed / (voices * c.k)))
            fallback = (full_pm * pct[ENGINES.index("KIT")][j] + 50) // 100
            low.append(max(1, max(measured, default=fallback)))
        t["KIT_LOW_PM"].append(low)
    # the inserts: each type's dearer of its typical and dearest rows; EQ3 by its bands on (the three-band row / 3).
    # SAT and CLIP keep the typical price at default settings. Their driven paths have separate rows.
    ins = [[0] * len(FX), [0] * len(FX)]
    for i, f in enumerate(FX[1:], 1):
        if f in HOST_FXI and not any(f"fx {f} {k} {p}" in c.rows for k in ("typ", "max") for p in ("mono", "st")):
            for s in range(2):
                x = HOST_FXI_CHAIN_X if f in ("PHASER", "SAMPLER") else HOST_FXI_X
                ins[s][i] = min(255, int(round(HOST_FXI[f][s] * 10.0 * x)))
            c.fxi_placeholders.append(f)
            continue
        for s, path in enumerate(("mono", "st")):
            typ = c.get(f"fx {f} typ {path}")
            ins[s][i] = c.up(typ if f in FXI_DRIVE else max(typ, c.get(f"fx {f} max {path}")))
    t["FXI_COST_PM"] = ins
    t["FXI_DRIVE_PM"] = [[max(ins[s][FX.index(f)], c.up(c.get(f"fx {f} max {path}"))) for f in FXI_DRIVE]
                         for s, path in enumerate(("mono", "st"))]
    t["FXI_EQ_BAND_PM"] = [c.up(c.get("fx EQ3 max mono") / 3.0), c.up(c.get("fx EQ3 max st") / 3.0)]
    pin = []
    for i, p in enumerate(PIN):
        if f"pin {p}" in c.rows or f"pin {p} max" in c.rows:
            pin.append(c.up(max(c.rows.get(f"pin {p}", 0.0), c.rows.get(f"pin {p} max", 0.0))))
        else:
            pin.append(min(255, int(round(HOST_PIN.get(i, 10.0) * 10.0 * HOST_PIN_X))))
            c.pin_placeholders.append(i)
    t["FXP_COST_PM"] = pin
    if "pin GUARD" in c.rows:
        t["FXP_GUARD_PM"] = c.up(c.rows["pin GUARD"])
    elif c.pins_guarded:              # (0.3.8 on: each pin row ran the guard with its punch-in)
        t["FXP_GUARD_PM"] = 0
    else:
        t["FXP_GUARD_PM"] = max(1, int(round(HOST_PIN_GUARD * 10.0 * HOST_PIN_X)))
        c.guard_placeholder = True
    t["FXD_COST_PM"] = c.up(c.get("send DELAY typ"))
    t["FXD_LOFI_PM"] = c.up(max(c.get("send DELAY typ"), c.get("send DELAY max")))
    t["FXR_COST_PM"] = c.up(max(c.get("send REVERB typ"), c.get("send REVERB max")))
    mt, mm = c.get("master typ"), c.get("master max")
    t["FXM_BASE_PM"] = c.up(mt)
    t["FXM_BAND_PM"] = c.up(max(0.0, mm - mt) / 3.0)
    t["ORGAN_POST_PM"] = c.up(max(c.get("post ORGAN typ"), c.get("post ORGAN max")))
    t["ENSEMBLE_POST_PM"] = c.up(max(c.get("post ENSEMBLE typ"), c.get("post ENSEMBLE max")))
    return t


def c_list(v):
    if isinstance(v, list) and v and isinstance(v[0], list):
        return "{" + ", ".join(c_list(x) for x in v) + "}"
    if isinstance(v, list):
        return "{" + ", ".join(str(x) for x in v) + "}"
    return f"{v}u"


def header(t, src, fw, margin, stamp, placeholders=(), pins=(), fxis=(), noteon=None, engs=(), guard=False,
           guarded=False):
    lines = ["/* SPDX-License-Identifier: GPL-3.0-only",
             " * Copyright (C) 2026 r10makesbeats */",
             f"/* generated by tools/calibrate.py from {src} (firmware {fw}, {stamp}, margin {margin:g} %): do not",
             " * edit; run it again on a new bench (docs/DESIGN.md § CPU budget). Per mille of one device core a 5.8 ms",
             " * block: a voice's (its engine and the chain, the filter apart), an FX's while it runs, the machine's. */",
             "#pragma once", ""]
    if placeholders:
        ms = list(placeholders)
        lines[-2:-2] = [f"/* PLACEHOLDERS in CT_KIT_PM: drum models {ms[0]}-{ms[-1]} have no device row: host bench x "
                        f"{HOST_KIT_X:g} (calibrate.py HOST_KIT) */"] if ms == list(range(ms[0], ms[-1] + 1)) else \
                       [f"/* PLACEHOLDERS in CT_KIT_PM (host bench x {HOST_KIT_X:g}): drum models {ms} */"]
    if pins:
        ps = list(pins)
        lines[-2:-2] = [f"/* PLACEHOLDERS in CT_FXP_COST_PM: punch-ins {ps[0]}-{ps[-1]} have no device row: host bench x "
                        f"{HOST_PIN_X:g} (calibrate.py HOST_PIN) */"] if ps == list(range(ps[0], ps[-1] + 1)) else \
                       [f"/* PLACEHOLDERS in CT_FXP_COST_PM (host bench x {HOST_PIN_X:g}): punch-ins {ps} */"]
    if guard:
        lines[-2:-2] = [f"/* PLACEHOLDER: CT_FXP_GUARD_PM (the punch-ins' guard) has no device row: host bench x "
                        f"{HOST_PIN_X:g} (calibrate.py HOST_PIN_GUARD) */"]
    if fxis:
        costs = ", ".join(f"{f} x {HOST_FXI_CHAIN_X if f in ('PHASER', 'SAMPLER') else HOST_FXI_X:g}" for f in fxis)
        lines[-2:-2] = [f"/* PLACEHOLDERS in CT_FXI_COST_PM: no device rows, host bench {costs} (calibrate.py HOST_FXI) */"]
    if engs:
        lines[-2:-2] = [f"/* PLACEHOLDERS in CT_VPOOL_COST_PM and CT_VPOOL_RATE_PCT: {', '.join(engs)} has no device row: an "
                        f"estimate x {HOST_ENG_X:g} (calibrate.py HOST_ENG) */"]
    if guarded:
        lines[-2:-2] = ["/* CT_FXP_GUARD_PM 0: the punch-ins' rows time the guard with each (calibrate.py) */"]
    if noteon:
        miss = [f"{e} as {noteon[2][e]}" if e in noteon[2] else e for e in noteon[1]]
        lines[-2:-2] = [f"/* CT_NOTEON_*: a note-on's own cost by engine, cold (its engine's first in a block) and warm, from",
                        f" * {noteon[0]}'s noteon rows" + (f"; no row (the nearest engine's, else the dearest): {', '.join(miss)}"
                                                            if noteon[1] else "") + " */"]
    for k, v in t.items():
        lines.append(f"#define CT_{k} {c_list(v)}")
    return "\n".join(lines) + "\n"


def predict(t, w):
    """what the new tables give for a bench row (its words), per mille; None where they say nothing"""
    try:
        if w[0] == "eng":
            e, m, r = w[1], int(w[2][1:]), {"r44": 0, "r22": 1, "r11": 2}[w[3]]
            i = ENGINES.index(e)
            full = t["VPOOL_COST_PM"][i]
            if e == "KIT":
                full = t["KIT_PM"][m]
            elif e == "KEYS":
                full = t["KEYS_PM"][m]
            elif e == "STRINGS":
                full = t["STR_PM"][m]
            elif e == "MALLETS" and "MALLETS_PM" in t:
                full = t["MALLETS_PM"][m]
            elif e == "ORGAN" and not m:
                full = t["ORGAN_LOW_PM"]
            elif e == "CHOIR":
                full = t["CHOIR_PM_BASE"] + t["CHOIR_PM_SINGER"] * (4 if m else 1)
            elif e == "VA" and m != 1:
                full = t["VA_LEAN_PM"]
            elif e == "FM2" and not m:
                full = t["FM2_LEAN_PM"]
            elif e == "SUB" and not m:
                full = t["SUB_POLY_PM"]
            filt = t["VPOOL_FILTER_PM"] if (e == "VA" and m) or (e == "FM2" and m) else 0
            pm = (full + filt) * t["VPOOL_RATE_PCT"][i][r] / 100.0
            v = int(w[4][1:])
            if e == "KIT" and r and "KIT_LOW_PM" in t:
                pm = t["KIT_LOW_PM"][r - 1][m]
                if m in CHOKED:
                    v = 1
            return pm + (t["VPOOL_SET_PM"][r] / v if r else 0.0)
        if w[0] == "fx":
            s = 1 if w[3] == "st" else 0
            if w[1] in FXI_DRIVE and w[2] == "max" and "FXI_DRIVE_PM" in t:
                return t["FXI_DRIVE_PM"][s][FXI_DRIVE.index(w[1])]
            if w[1] == "EQ3":
                return (3 if w[2] == "max" else 1) * t["FXI_EQ_BAND_PM"][s]
            return t["FXI_COST_PM"][s][FX.index(w[1])]
        if w[0] == "send":
            if w[1] == "DELAY":
                return t["FXD_LOFI_PM"] if w[2] == "max" else t["FXD_COST_PM"]
            return t["FXR_COST_PM"]
        if w[0] == "master":
            return t["FXM_BASE_PM"] + (3 * t["FXM_BAND_PM"] if w[1] == "max" else 0)
        if w[0] == "pin":
            return t["FXP_COST_PM"][PIN.index(w[1])] if w[1] in PIN else None
        if w[0] == "post":
            return t[w[1] + "_POST_PM"]
        if w[0] == "mix":             # (a bench before 0.1.8 ran the master in "mix empty": OLD_MIX)
            return t["MIX_BASE_PM"] + ((t["FXM_BASE_PM"] + 8 * (t["VA_LEAN_PM"] + t["VPOOL_SET_PM"][0]
                                                                + t.get("MIX_FADER_PM", 0)))
                                       if w[1] == "8va" else (t["FXM_BASE_PM"] if OLD_MIX else 0))
        if w[0] == "pool":
            return None
    except (ValueError, KeyError, IndexError):
        return None
    return None


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("bench", help="the bench's rows (tools/device_bench.sh: build/device_bench.txt)")
    ap.add_argument("--out", default=os.path.join(ROOT, "app/src/voice/cost_tables.h"))
    ap.add_argument("--margin", type=float, default=10.0, help="%% over each measured figure (default 10)")
    ap.add_argument("--noteon", help="the bench file with the noteon rows (default: the bench's own)")
    a = ap.parse_args(argv)
    if not math.isfinite(a.margin) or a.margin < 0:
        ap.error("margin must be finite and nonnegative")
    rows, fw = parse(a.bench)
    c = Cal(rows, a.margin)
    c.pins_guarded = version(fw) >= (0, 3, 8)
    t = tables(c)
    # the empty machine: core_render with nothing sounding (its seq, pool and mix), less the master when it ran
    # there (before 0.1.7 the master ran every block; 0.1.7's bench reached "mix empty" with the master still
    # releasing the items before it, so it ran there too; from 0.1.8 the bench resets it and a silent block at rest
    # skips it)
    global OLD_MIX
    empty = c.get("mix empty")
    OLD_MIX = version(fw) < (0, 1, 8)
    if OLD_MIX:
        empty -= c.get("master typ")
    t["MIX_BASE_PM"] = c.up(max(empty, c.get("pool r44")))
    # a sounding track's fader (0.2.9, core/mix.h MIX_FADER_PM: the first core's serial part): "mix 8va"'s faders
    # stage (the render's own clock: the mixcp rows, 0.2.7 or later) over its 8 tracks; an older bench: 0
    t["MIX_FADER_PM"] = c.up(rows.get(f"mixcp 8va faders", 0.0) / 8.0)
    # a note-on's own cost (the module's note): cold and warm by engine; MIDI strikes no voice
    nsrc = a.noteon or a.bench
    non = parse_noteon(nsrc)
    nmiss = [e for e in ENGINES if e not in non and e not in ("MIDI", "-")] if non else []
    top = (max(v[0] for v in non.values()), max(v[1] for v in non.values())) if non else (0.0, 0.0)
    near = {e: non[NOTEON_NEAR[e]] for e in nmiss if NOTEON_NEAR.get(e) in non}
    for i, name in enumerate(("NOTEON_COLD_PM", "NOTEON_WARM_PM")):
        t[name] = [0 if e in ("MIDI", "-") else c.up(non.get(e, near.get(e, top))[i]) for e in ENGINES]
    if not non:
        print(f"calibrate: no noteon rows in {nsrc}: CT_NOTEON_* are 0 (a note-on's own cost is not counted)")
    if c.missing:
        print(f"calibrate: {len(c.missing)} rows missing (0 used): {', '.join(sorted(set(c.missing))[:8])}")
    stamp = ""
    with open(a.bench, encoding="utf-8") as f:
        head = f.readline().strip()
        m = re.search(r"(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)", head)
        stamp = m.group(1) if m else "undated"
    rel = os.path.relpath(os.path.abspath(a.bench), ROOT)
    with open(a.out, "w", encoding="utf-8") as f:
        f.write(header(t, rel, fw or "?", a.margin, stamp, c.placeholders, c.pin_placeholders, c.fxi_placeholders,
                       (os.path.relpath(os.path.abspath(nsrc), ROOT), nmiss, NOTEON_NEAR) if non else None,
                       c.eng_placeholders, c.guard_placeholder, c.pins_guarded and "pin GUARD" not in rows))
    if c.eng_placeholders:
        print(f"calibrate: {', '.join(c.eng_placeholders)} untimed: an estimate x {HOST_ENG_X:g} (HOST_ENG)")
    if c.placeholders:
        print(f"calibrate: drum models {c.placeholders[0]}..{c.placeholders[-1]} untimed: host bench x {HOST_KIT_X:g} "
              f"placeholders ({len(c.placeholders)})")
    if c.pin_placeholders:
        print(f"calibrate: punch-ins {c.pin_placeholders} untimed: host bench x {HOST_PIN_X:g} placeholders")
    if c.fxi_placeholders:
        print(f"calibrate: inserts {c.fxi_placeholders} untimed: host bench x {HOST_FXI_X:g} placeholders")
    print(f"wrote {os.path.relpath(a.out, ROOT)} from {rel} (firmware {fw}, margin {a.margin:g} %)")
    print(f"{'row':34} {'device':>8} {'tables':>8} {'ratio':>6}")
    for k, v in rows.items():
        p = predict(t, k.split())
        if p is None:
            continue
        print(f"{k:34} {v:8.1f} {p:8.1f} {v / p if p else 0:6.2f}")
    # the code cache (the cache rows, 0.2.7 or later): what a block of several engines costs over the sum of its
    # single-engine rows. Not in the tables: it depends on how many engines' code share the cache at once (one engine
    # reads under 1), and the governor's measured ratios (core/govern.h: one for each leg since 0.2.9) carry it
    with open(a.bench, encoding="utf-8") as f:
        for ln in f:
            w = ln.split()
            if len(w) > 4 and w[0] == "cache" and "sum" in w and w[-1].startswith("x"):
                print(f"{' '.join(w[:w.index('pm')]):34} {w[w.index('pm') + 1]:>8} sum {w[w.index('sum') + 1]:>7} "
                      f"{w[-1]} (the mixed-engine factor: left to the measured ratios)")
            if w and w[0] == "row":
                break
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
