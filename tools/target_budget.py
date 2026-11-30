#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""A device cost estimate from the target's own code (tools/target_budget.sh; docs/DESIGN.md § CPU budget).

The host bench (tools/bench.sh) times our C on an out-of-order desktop core; this reads what the FM-1's compiler
made of it (app/build/r10.groove.dis, from ./build.sh) and counts the instructions in each hot function's loops:
every address range a backward branch closes is a loop (ranges that only overlap are one loop entered twice);
an instruction inside d loops weighs NEST ** (d - 1) (an inner loop runs several times a pass of the outer one), a
hardware divide 1 + DIV_W, and a call in a loop the callee's own instructions and loops. The method is Felucca's
(tests/target_budget.py, a static count that changes only when the code does); this file is our own, and turns
the count into cycles: a loop at depth 1 is taken as the per-frame loop (256 passes a block), and the cycles an
instruction costs come from ANALOG (Felucca-Engines, MIT), compiled here by the same compiler with the same flags
and measured by Felucca on the FM-1 at 17 % of one 360 MHz core for 8 voices (173 cycles a frame a voice).

An upper bound in two ways (it leans high, like the bench): every instruction of a loop counts on each pass (an
if / else costs both arms), and Felucca's 17 % holds its voice, modulation and FX overhead. It says nothing of the
caches: both cores fetch through one instruction cache from the flash.

  tools/target_budget.py DIS [ANALOG_DIS]      (ANALOG_DIS: the calibration's listing; else the constant below)"""
import re
import sys

NEST = 4
DIV_W = 8
MAXD = 4
FRAMES = 256                     # a block
CORE_CYCLES = 360e6 * FRAMES / 44117.647   # one core's cycles in a block (5.80 ms at 360 MHz)
ANALOG_CYC_FRAME = 0.17 / 8 * CORE_CYCLES / FRAMES   # Felucca's measure: a voice's cycles a frame
ANALOG_COST = 602                # analog_render_x's count (JieLi clang 4.0.1, -O2, 2026-11-29) when no listing is given

LABEL = re.compile(r"^([A-Za-z_][A-Za-z_0-9.]*):$")
INSN = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s*(.*)$")
BRANCH = re.compile(r"goto -?\d+ <[^>]*: ([0-9a-f]+) >")
CALL = re.compile(r"^call -?\d+ <([A-Za-z_][A-Za-z_0-9.]*)(?:\+0x[0-9A-Fa-f]+)? : ([0-9a-f]+) >")
DIV = re.compile(r"= r\d+ / r\d+")

# what we report: (group, label, functions whose costs add up, outer loop levels that are not the frames', callees
# counted). The chain's and the mix's outer loop is over the voices / tracks (one's share: / NEST), and their calls
# are the engines (through a pointer: not followed) and the FX (reported apart)
REPORT = [
    ("chain", "voice chain (filter, amp, pan), a voice", ["vpool_render_grp"], 1, 0),
    ("chain", "voice chain's RAM loops (filter, gains, the lo-fi interpolator), a voice", ["svf_run", "add_stereo",
                                                                                          "up_add"], 0, 1),
    ("chain", "voice control tick (envelopes, targets), a voice", ["control"], 0, 0),
    ("engine", "KIT CLASSIC (its six loops summed), a voice", ["kit_render_classic"], 0, 1),
    ("engine", "KIT ANALOG (its eight loops summed), a voice", ["kan_run"], 0, 1),
    ("engine", "KIT FM DRUM (its four loops summed), a voice", ["kfm_run"], 0, 1),
    ("engine", "KIT MODAL (its three loops summed), a voice", ["kmd_run"], 0, 1),
    ("engine", "BASS, a voice", ["bass_render"], 0, 1),
    ("engine", "VA, a voice", ["va_render"], 0, 1),
    ("engine", "FM2, a voice", ["fm2_render"], 0, 1),
    ("engine", "STRINGS, a voice", ["str_render"], 0, 1),
    ("engine", "BRASS, a voice", ["br_render"], 0, 1),
    ("engine", "KEYS, a voice", ["keys_render"], 0, 1),
    ("engine", "SUB, a voice", ["sub_render"], 0, 1),
    ("engine", "ORGAN, a voice", ["organ_render"], 0, 1),
    ("engine", "MALLETS, a voice", ["mallets_render"], 0, 1),
    ("engine", "ENSEMBLE, a voice", ["ensemble_render"], 0, 1),
    ("engine", "FLUTE, a voice", ["fl_render"], 0, 1),
    ("engine", "CHOIR, a voice (four singers)", ["cr_render"], 0, 1),
    ("engine", "WAVETABLE, a voice (every warp's loop summed, one oscillator)", ["wt_render"], 0, 1),
    ("engine", "TEXTURE, a voice", ["tx_render"], 0, 1),
    ("fx", "engine post hooks, a track (ORGAN scanner + ENSEMBLE summed)", ["organ_post_run", "ens_post_run"], 0, 1),
    ("fx", "insert, stereo (every type's loops summed: the bound of all)", ["fxi_process"], 0, 1),
    ("fx", "insert, mono (every type's loops summed)", ["fxi_process_mono"], 0, 1),
    ("fx", "EQ3 kernel + COMP kernel (stereo)", ["fxk_eq_run", "fxk_comp_run"], 0, 1),
    ("fx", "DELAY bus", ["fxd_process"], 0, 1),
    ("fx", "REVERB bus", ["fxr_process"], 0, 1),
    ("fx", "master's LIMITER and its rest check (RAM; EQ and COMP: the kernels' row)", ["limiter", "fxm_silent"],
     0, 1),
    ("fx", "punch-ins (every one's loops summed)", ["fxp_process"], 0, 1),
    ("mix", "the mix's faders, sends, meters, a track (the FX apart)", ["mix_end"], 1, 0),
    ("mix", "the mix's RAM loops (fader, sends, a return, a meter), a track", ["fader_ram", "sends_ram", "sum2_ram",
                                                                                "peak1_ram"], 0, 1),
]


def functions(path):
    out, cur = {}, None
    with open(path, errors="replace") as f:
        for line in f:
            m = LABEL.match(line.strip())
            if m:
                if not m.group(1).startswith("."):
                    cur = out.setdefault(m.group(1), [])
                continue
            m = INSN.match(line)
            if m and cur is not None and not m.group(3).strip().startswith("<"):
                cur.append((int(m.group(1), 16), m.group(3).strip()))
    return out


def loops(insns):
    lo = insns[0][0]
    heads = {}
    for a, t in insns:
        m = BRANCH.search(t)
        if m:
            h = int(m.group(1), 16)
            if lo <= h < a:
                heads[h] = max(heads.get(h, a), a)
    out = []
    for h, e in sorted(heads.items()):
        i = 0
        while i < len(out):
            h0, e0 = out[i]
            if h0 < h <= e0 < e or h < h0 <= e < e0:
                del out[i]
                h, e = min(h, h0), max(e, e0)
                i = 0
            else:
                i += 1
        out.append((h, e))
    return out


def cost(fns, name, depth=0, seen=(), calls=1):
    """(weighted loop instructions, instructions) of a function; calls in a loop add the callee's"""
    insns = fns.get(name)
    if not insns:
        return 0, 0
    sp = loops(insns)
    w = 0
    for a, t in insns:
        d = min(sum(1 for h, e in sp if h <= a <= e), MAXD)
        if not d:
            continue
        k = NEST ** (d - 1)
        w += k * (1 + (DIV_W if DIV.search(t) else 0))
        m = CALL.match(t)
        if calls and m and depth < 2 and m.group(1) not in seen and m.group(1) != name:
            cw, cn = cost(fns, m.group(1), depth + 1, seen + (name,))
            w += k * (cn + cw)        # the callee's straight-line path once, its loops each pass
    return w, len(insns)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    fns = functions(argv[1])
    acost = ANALOG_COST
    if len(argv) > 2:
        acost = cost(functions(argv[2]), "analog_render_x")[0]
    if not acost:
        print("target: no calibration (give ANALOG's listing: tools/target_budget.sh does)")
        return 1
    cpi = ANALOG_CYC_FRAME / acost
    print(f"calibration: ANALOG's loop count {acost} = {ANALOG_CYC_FRAME:.0f} cycles a frame on the FM-1 "
          f"(Felucca: 8 voices 17 % of a core): {cpi:.3f} cycles a counted instruction")
    print(f"{'what':66s} {'count':>7s} {'cycles/block':>13s} {'% core':>7s}")
    got = {}
    for grp, label, names, outer, calls in REPORT:
        missing = [n for n in names if n not in fns]
        c = sum(cost(fns, n, calls=calls)[0] for n in names) // NEST ** outer
        got[label] = c
        cyc = c * cpi * FRAMES
        note = f"  (not found: {', '.join(missing)}: inlined or renamed)" if missing else ""
        print(f"{grp + ': ' + label:66s} {c:7d} {cyc:13.0f} {100 * cyc / CORE_CYCLES:6.1f}%{note}")
    print("a voice = its engine + the chain. Every pass of a loop counts all of its instructions (both arms of an\n"
          "if): a bound, sensitive to the code's shape (a switch over models sums them). For regressions, not totals:\n"
          "the host bench (tools/bench.sh) stays the load estimate")
    return budget(got)


def budget(got):
    """tests/target_budget.txt: each count at most +10 % over its line (BUDGET_UPDATE=1 writes them)"""
    import os
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tests", "target_budget.txt")
    if os.environ.get("BUDGET_UPDATE"):
        with open(path, "w") as f:
            f.write("# r10.groove's target cost budget (tools/target_budget.sh): each hot function's weighted loop count\n"
                    "# in app/build/r10.groove.dis; a build whose count grows over +10 % fails. BUDGET_UPDATE=1 rewrites.\n")
            for k, v in got.items():
                f.write(f"{v}\t{k}\n")
        print(f"budget: {path} written")
        return 0
    try:
        lines = [l.rstrip("\n").split("\t", 1) for l in open(path) if l.strip() and not l.startswith("#")]
    except OSError:
        print("budget: none yet (BUDGET_UPDATE=1 writes tests/target_budget.txt)")
        return 0
    fail = 0
    for v, k in lines:
        if k in got and got[k] > int(v) * 1.10:
            print(f"budget: OVER {k}: {got[k]} > {v} + 10 %")
            fail = 1
    print("budget: " + ("FAILED" if fail else f"ok ({len(lines)} lines within +10 %)"))
    return fail


if __name__ == "__main__":
    sys.exit(main(sys.argv))
