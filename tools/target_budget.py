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
    ("chain", "voice chain (filter, amp, pan), a voice", ["render_run"], 1, 0),   # (0.2.8: a run of voices)
    ("chain", "voice chain's RAM loops (filter, gains, the lo-fi interpolator), a voice", ["svf_run", "add_stereo",
                                                                                          "up_add"], 0, 1),
    ("chain", "voice control tick (envelopes, targets), a voice", ["control", "lane_values"], 0, 0),   # (0.2.10: the
    # lane's values out of line, a note-on's profile calls them too)
    ("engine", "KIT CLASSIC (its six loops summed), a voice", ["kit_render_classic"], 0, 1),
    ("engine", "KIT ANALOG (its eight loops summed), a voice", ["kan_run"], 0, 1),
    ("engine", "KIT FM DRUM (its four loops summed), a voice", ["kfm_run"], 0, 1),
    ("engine", "KIT MODAL (its three loops summed), a voice", ["kmd_run"], 0, 1),
    ("engine", "KIT FX (its three loops' passes summed; the outer loop is the 16-frame segments'), a voice", ["kfx_run"], 1, 1),
    # (0.5.7: the CIRCUIT family, one loop a model, each its own row)
    ("engine", "KIT CIRCUIT PUNCH, a voice", ["kc_bd_run"], 0, 1),
    ("engine", "KIT CIRCUIT BITE, a voice", ["kc_sd_run"], 0, 1),
    ("engine", "KIT CIRCUIT SLAP, a voice", ["kc_cp_run"], 0, 1),
    ("engine", "KIT CIRCUIT SWOOP, a voice", ["kc_tom_run"], 0, 1),
    ("engine", "KIT CIRCUIT STICK, a voice", ["kc_rim_run"], 0, 1),
    ("engine", "KIT CIRCUIT PUCK, a voice", ["kc_pk_run"], 0, 1),
    ("engine", "KIT CIRCUIT SNIP, a voice", ["kc_sn_run"], 0, 1),
    ("engine", "KIT CIRCUIT BONK, a voice", ["kc_bk_run"], 0, 1),
    ("engine", "KIT CIRCUIT BLOOM, a voice", ["kc_b8_run"], 0, 1),
    ("engine", "KIT CIRCUIT SHOT, a voice", ["kc_s8_run"], 0, 1),
    ("engine", "KIT CIRCUIT CROWD, a voice", ["kc_c8_run"], 0, 1),
    ("engine", "KIT CIRCUIT DONK, a voice", ["kc_k8_run"], 0, 1),
    ("engine", "KIT CIRCUIT PLUNK and PALM, a voice", ["kc_t8_run"], 0, 1),
    # (0.5.9: the four hats: the recording's loop; the circuit's span and its bank, whose squares' loop holds the frames'
    # (6 passes counted as NEST: a bound a little under, the hat's own loop as it is))
    ("engine", "KIT CIRCUIT SNICK and FIZZ, a voice", ["kc_h9_run"], 0, 1),
    ("engine", "KIT CIRCUIT CHICK and SWISH (the span and the bank), a voice", ["kc_h8_span"], 0, 1),
    ("engine", "BASS, a voice", ["bass_render"], 0, 1),
    ("engine", "VA, a voice", ["va_render"], 0, 1),
    ("engine", "FM2, a voice", ["fm2_render"], 0, 1),
    ("engine", "STRINGS plucked (the pluck's loop and the ringing loops summed), a voice", ["plucked_render"], 0, 1),
    # (0.2.15: the bowed frames are RAM passes called through GRV_FAR, not followed from bowed_render: their loops)
    ("engine", "STRINGS bowed's RAM passes, a voice of a section (its three saws as two loops)",
     ["bow_saw", "bow_saw_mix", "bow_comb", "bow_env", "bow_lp", "bow_noise", "bow_body_a", "bow_body_b",
      "bow_body_c"], 0, 1),
    ("engine", "BRASS, a voice", ["br_render"], 0, 1),
    ("engine", "KEYS, a voice", ["keys_render"], 0, 1),
    ("engine", "SUB, a voice", ["sub_render"], 0, 1),
    ("engine", "ORGAN, a voice", ["organ_render"], 0, 1),
    ("engine", "MALLETS, a voice", ["mallets_render"], 0, 1),
    ("engine", "ENSEMBLE, a voice", ["ensemble_render"], 0, 1),
    ("engine", "FLUTE, a voice", ["fl_render"], 0, 1),
    ("engine", "CHOIR, a voice (four singers)", ["cr_render"], 0, 1),
    ("engine", "TEXTURE, a voice", ["tx_render"], 0, 1),
    # (0.2.20: the modes turn in passes of two, a loop over the frames inside one over the pairs: the count takes the
    # pairs' loop for the frames' and the pass for NEST of it, so it reads 4 pairs = 8 modes a frame (a twelve-mode
    # voice's passes are 6 x 17 = 102 instructions a frame), the odd mode's pass and the noise burst's loop, which
    # only a strike's first 25 ms and a note-off's 90 run. pn_render itself is not followed: its calls are in no loop
    ("engine", "PIANO, a voice (eight modes in passes of two, the odd one, the noise burst)",
     ["pn_modes", "pn_noise"], 0, 0),
    # (0.4.0: three reeds' passes and the band's; the outer loop is the 16-frame segments', as KIT FX's)
    ("engine", "HORN, a voice (its reeds' pass and the band's; the outer loop is the 16-frame segments')",
     ["horn_render"], 1, 1),
    # (0.5.6: its pass, inside the render's loop over the 16-frame segments, as HORN's)
    ("engine", "ACID, a voice (its pass; the outer loop is the 16-frame segments')", ["acid_render"], 1, 1),
    ("fx", "engine post hooks, a track (ORGAN scanner + ENSEMBLE summed)", ["organ_post_run", "ens_post_run"], 0, 1),
    # Each insert has a separate loop budget. Dispatch only selects a type, its
    # branch layout must not multiply the costs of mutually exclusive kernels.
    ("fx", "insert dispatch stereo", ["fxi_process"], 0, 0),
    ("fx", "insert dispatch mono", ["fxi_process_mono"], 0, 0),
    *(("fx", "insert " + label, kernels, 0, 1) for label, kernels in (
        ("SAT stereo", ["p_sat"]), ("SAT mono", ["p_sat1"]), ("CLIP", ["clip_core"]),
        ("CHORUS", ["cho_core"]), ("DJFILT", ["dj_core"]), ("CRUSH", ["crush_core"]),
        ("TAPE", ["tape_core"]), ("VINYL", ["vinyl_core"]), ("DUCK", ["duck_core"]),
        ("PHASER", ["ph_core"]), ("GATE", ["gt_core"]), ("FUZZ", ["fz_fuzz", "fz_fold", "fz_any"]),
        ("SAMPLER", ["vs_core"]), ("TRANSIENT", ["tr_core"]), ("RING", ["rm_core"]),
        ("CODEC", ["codec_core"]), ("EQ3 stereo", ["fxk_eq_run"]), ("EQ3 mono", ["fxk_eq_run1"]),
        ("COMP stereo", ["fxk_comp_run"]), ("COMP mono", ["fxk_comp_run1"]))),
    ("fx", "EQ3 kernel + COMP kernel (stereo)", ["fxk_eq_run", "fxk_comp_run"], 0, 1),
    ("fx", "send punch-ins, stereo peak guard", ["throw_guard"], 0, 1),
    ("fx", "DELAY bus", ["fxd_process"], 0, 1),
    ("fx", "REVERB bus", ["fxr_process"], 0, 1),
    ("fx", "master's LIMITER and its rest check (RAM; EQ and COMP: the kernels' row)", ["limiter", "fxm_silent"],
     0, 1),
    # (0.3.8: fxp_span is fxp_process's block (the requests, the pre-roll), fxp_run the punch-ins' loops inside it;
    # fxp_process itself only splits a call longer than a block. The row read 63,778 at 0.3.7 and 94,258 now, by
    # the code's shape alone: with LP / HP FILTER's DRIVE gone the compiler lays the stacking loop out so that the
    # one call of buffer_fx a frame sits inside a second backward branch (5,200 instructions counted x 4, not x 1:
    # + 20,800) and 437 more of the loop's own count x 16. A frame runs fewer instructions than it did)
    ("fx", "punch-ins (every one's loops summed)", ["fxp_span", "fxp_run"], 0, 1),
    # (0.3.8: the guard, which fxp_span calls once a block outside its loops. Its passes go a chunk of 16 frames
    # at a time: the outer loop is the chunks', not the frames' (a chunk's own work, a divide and two square roots
    # at most, is counted at a quarter here and is a sixteenth: a bound))
    ("fx", "punch-ins' guard (the dry's pass, the output's and the gain: a chunk of 16 frames at a time)",
     ["guard_dry", "guard_wet"], 1, 0),
    ("mix", "the mix's faders, sends, meters, a track (the FX apart)", ["mix_end", "mix_tracks"], 1, 0),
    ("mix", "the mix's RAM loops (fader, sends, a return, a meter), a track", ["fader_ram", "sends_ram", "sum2_ram",
                                                                                "peak1_ram"], 0, 1),
    # (0.2.12: LOW LAT's faders in the legs and the send FX's runner: their own code, the RAM loops and the FX apart)
    ("mix", "the legs' faders and the sends' runner (mix_fade, fade_track, mix_sends_job; the loops apart)",
     ["mix_fade", "fade_track", "fade_run", "mix_sends_job"], 0, 0),   # (0.2.16: fade_run is the fader, fade_track
    # its meter around it)
    # (0.2.9: a track whose gains hold over the block: a frame runs one of these loops in place of the two above)
    ("mix", "the mix's RAM loops at rest (mono both ways, stereo, with one send bus and two: summed), a track",
     ["fade_mono_k_ram", "fade_st_k_ram", "fade_send_k_ram"], 0, 1),
    # the per-block walks whose passes scale with the track count (0.2.3: 8 -> 12 tracks, and the device bench's mix
    # item played a voice a track, 1.5 x): the count x the passes of a block (the loops over the tracks, x the calls
    # a block), so a change of GROOVE_TRACKS or of the walk's code shows; the callees named are followed (the
    # out-of-line gates and the kit's locks, wherever the compiler puts them), the FX, the RAM loops, the voices'
    # control and the value read itself (vpool_value: the control tick's code, out of line in both) are rows apart.
    # 1d199dc (8 tracks) for comparison: 3,144 x 8 = 25,152 and 3,295 x 8 x 8 = 210,880
    ("mix", "the tracks stage's walk, a block (every track's slot gates, kit locks, fader values; x tracks)",
     ["mix_end", "mix_tracks"], 0, ("slot_live", "kit_locked", "trk_plain", "tval", "project_is_kit", "project_base",
                      "project_lanes", "project_track_lane", "seq_value", "engine_post"), ("GROOVE_TRACKS",)),
    ("mix", "the voices stage's tick, a block (the LFOs, the busy voices, the tracks' costs; x tracks x ticks)",
     ["lfo_tick", "voice_tick"], 0, ("vpool_value", "seq_value"), ("GROOVE_TRACKS", "TICKS")),   # (0.2.8: the
     # span's LFO pass and each voice's tick, render_span; the control itself is its own row)
]


def defines():
    """the walks' pass counts from app/src/groove.h: GROOVE_TRACKS, and TICKS (the control ticks a block, both
    groups': 2 x GROOVE_BLOCK / GROOVE_CTL)"""
    import os
    d = {}
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app", "src", "groove.h")
    for line in open(path):
        m = re.match(r"#define (GROOVE_[A-Z_]+) (\d+)u?\b", line)
        if m:
            d[m.group(1)] = int(m.group(2))
    d["TICKS"] = 2 * d["GROOVE_BLOCK"] // d["GROOVE_CTL"]
    return d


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
    """(weighted loop instructions, instructions) of a function; calls in a loop add the callee's (calls: 0 none, 1
    every one, a tuple of names only those)"""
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
        if calls and m and depth < 2 and m.group(1) not in seen and m.group(1) != name and (
                not isinstance(calls, tuple) or m.group(1) in calls):
            cw, cn = cost(fns, m.group(1), depth + 1, seen + (name,), calls)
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
    invalid = []
    defs = defines()
    for grp, label, names, outer, calls, *per in REPORT:
        missing = [n for n in names if n not in fns]
        c = sum(cost(fns, n, calls=calls)[0] for n in names) // NEST ** outer
        if per:                       # (a per-block walk: the count x its passes a block, the cycles from that)
            for k in per[0]:
                c *= defs[k]
            cyc = c * cpi
        else:
            cyc = c * cpi * FRAMES
        if (label.startswith("insert ") or "throw_guard" in names) and (missing or not c):
            invalid.append(label)
        got[label] = c
        note = f"  (not found: {', '.join(missing)}: inlined or renamed)" if missing else ""
        print(f"{grp + ': ' + label:66s} {c:7d} {cyc:13.0f} {100 * cyc / CORE_CYCLES:6.1f}%{note}")
    print("a voice = its engine + the chain. Every pass of a loop counts all of its instructions (both arms of an\n"
          "if): a bound, sensitive to the code's shape (a switch over models sums them). For regressions, not totals:\n"
          "the host bench (tools/bench.sh) stays the load estimate")
    if invalid:
        print("budget: missing or empty FX kernels: " + ", ".join(invalid))
        return 1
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
        print("budget: missing tests/target_budget.txt")
        return 1
    fail = 0
    expected = {k for _, k in lines}
    if expected != set(got):
        print("budget: report/baseline mismatch: " + ", ".join(sorted(expected ^ set(got))))
        fail = 1
    for v, k in lines:
        if k in got and got[k] > int(v) * 1.10:
            print(f"budget: OVER {k}: {got[k]} > {v} + 10 %")
            fail = 1
    print("budget: " + ("FAILED" if fail else f"ok ({len(lines)} lines within +10 %)"))
    return fail


if __name__ == "__main__":
    sys.exit(main(sys.argv))
