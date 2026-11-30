# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""r10.groove's own SysEx from the computer (docs/REMOTE.md § The app's frames): the on-device bench and the telemetry.
Run through tools/device_bench.sh and tools/device_telemetry.sh. Needs mido + python-rtmidi; finds the FM-1 with
fm1-base's tools/fm1ports.py (read-only use). Sends only r10.groove's frames F0 7D 52 47 (telemetry on / off, the
bench) and fm1-base's screen-reader HELLO (to find the port): never a button, a key or an update.

  device_remote.py bench [--port NAME] [--out build/device_bench.txt] [--core2]
  device_remote.py telemetry [SECONDS] [--port NAME] [--hz N]
"""
import argparse
import os
import re
import sys
import time

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, os.path.join(ROOT, "fm1-base", "tools"))
import fm1ports  # noqa: E402  (fm1-base's, read only)

RG = [0x7D, 0x52, 0x47]
TELEMETRY, BENCH, TEXT, END = 0x01, 0x03, 0x10, 0x11
ENGINES = ["KIT", "BASS", "VA", "FM2", "STRINGS", "BRASS", "KEYS", "MIDI", "SUB", "ORGAN", "MALLETS", "ENSEMBLE",
           "FLUTE", "CHOIR", "WAVETABLE", "TEXTURE"]
FLAG_PLAYING, FLAG_BENCH, FLAG_MIRROR = 1, 2, 4


def connect(port):
    import mido
    inp, out, name = fm1ports.connect(port, names=("r10.groove",))
    return mido, inp, out, name


def send(mido, out, cmd, *body):
    out.send(mido.Message("sysex", data=[*RG, cmd, *[b & 0x7F for b in body]]))


def frames(inp):
    """r10.groove's frames waiting: [(cmd, body bytes)]"""
    got = []
    for m in inp.iter_pending():
        if m.type == "sysex" and list(m.data[:3]) == RG and len(m.data) >= 4:
            got.append((m.data[3], bytes(m.data[4:])))
    return got


def u14(b, o):
    return b[o] | b[o + 1] << 7


def parse_tel(b):
    """a telemetry body (version 1, 43 bytes: core/remote.h, docs/REMOTE.md § Telemetry) -> dict, or None"""
    if len(b) < 43 or b[0] != 1:
        return None
    return {"cpu": (b[1], b[2]), "est": (b[3], b[4]), "xruns": u14(b, 5), "cores": b[7], "voices": list(b[8:16]),
            "engines": list(b[16:24]), "peaks": list(b[24:32]), "out": b[32], "sends": (b[33], b[34]),
            "sheds": u14(b, 35), "ratio": (u14(b, 37) / 100.0, u14(b, 39) / 100.0), "flags": b[41],
            "bench": None if b[42] == 127 else b[42]}


def one_tel(mido, inp, out, wait=3.0):
    send(mido, out, TELEMETRY, 2)
    end = time.monotonic() + wait
    try:
        while time.monotonic() < end:
            for cmd, body in frames(inp):
                if cmd == TELEMETRY and (t := parse_tel(body)):
                    return t
            time.sleep(0.02)
    finally:
        send(mido, out, TELEMETRY, 0)
    return None


# ---------------------------------------------------------------------------------------------- the governor's figures
def src(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as f:
        return f.read()


def nums(text):
    return [int(x) for x in re.findall(r"\d+", text)]


def governor():
    """the estimate's tables as the firmware holds them (per mille of a core): parsed from the sources"""
    pool = src("app/src/voice/pool.c")
    g = {}
    g["cost"] = nums(re.search(r"VPOOL_COST_PM\[ENG_COUNT\] = \{([^}]*)\}", pool).group(1))
    g["keys"] = nums(re.search(r"KEYS_PM\[KEYS_MODELS\] = \{([^}]*)\}", pool).group(1))
    g["str"] = nums(re.search(r"STR_PM\[2\] = \{([^}]*)\}", pool).group(1))
    g["organ_low"] = int(re.search(r"ORGAN_LOW_PM (\d+)", pool).group(1))
    g["choir"] = [int(re.search(r"CHOIR_PM_%s (\d+)" % k, pool).group(1)) for k in ("BASE", "SINGER")]
    g["wt"] = {k: int(re.search(r"WT_PM_%s (\d+)" % k, pool).group(1)) for k in ("BASE", "OSC", "MIRROR", "SUB")}
    g["filter"] = int(re.search(r"VPOOL_FILTER_PM (\d+)", pool).group(1))
    rate = re.search(r"VPOOL_RATE_PCT\[ENG_COUNT\]\[ENGINE_RATES\] = \{(.*?)\};", pool, re.S).group(1)
    g["rate"] = [nums(x) for x in re.findall(r"\{([^{}]*)\}", rate)]
    ins = src("app/src/fx/fx_insert.c")
    cost = re.search(r"COST_PM\[2\]\[FX_INSERT_COUNT\] = \{(.*?)\};", ins, re.S).group(1)
    g["ins"] = [nums(re.sub(r"/\*.*?\*/", "", x)) for x in re.findall(r"\{([^{}]*)\}", cost)]
    g["pin"] = nums(re.search(r"COST_PM\[FXP_COUNT\] = \{([^}]*)\}", src("app/src/fx/fx_punch.c")).group(1))
    snd = src("app/src/fx/fx_send.c")
    m = re.search(r"DLY_LOFI\] > 0\.5f \? (\d+)u : (\d+)u", snd)
    g["delay"] = (int(m.group(2)), int(m.group(1)))
    g["reverb"] = int(re.search(r"fxr_cost_pm.*?return (\d+)u", snd, re.S).group(1))
    mst = src("app/src/fx/fx_master.c")
    m = re.search(r"return (\d+)u \+ \(uint32_t\).*?\* (\d+)u", mst, re.S)
    g["master"] = (int(m.group(1)), int(m.group(2)))
    g["post"] = {"ORGAN": int(re.search(r"ORGAN_POST = \{[^}]*?(\d+)u\}", src("app/src/engines/organ.c")).group(1)),
                 "ENSEMBLE": int(re.search(r"ENSEMBLE_POST = \{[^}]*?(\d+)u\}",
                                           src("app/src/engines/ensemble.c")).group(1))}
    g["base"] = int(re.search(r"MIX_BASE_PM (\d+)u", src("app/src/core/mix.h")).group(1))
    return g


FX = ["NONE", "SAT", "CLIP", "COMP", "CHORUS", "EQ3", "DJFILT", "CRUSH", "TAPE", "VINYL", "DUCK"]
PIN = ["STUTTER", "TAPESTOP", "SWEEPLP", "SWEEPHP", "CRUSH", "BRAKE", "CHOP", "PITCHDROP", "FREEZE", "REVERSE", "RADIO",
       "PUMP", "OCTDOWN", "WOBBLE", "HALFTIME", "ROLL"]


def estimate(g, w):
    """the governor's figure for a bench row (its words), per mille; None where it has none"""
    try:
        if w[0] == "eng":
            e, m, r = ENGINES.index(w[1]), int(w[2][1:]), {"r44": 0, "r22": 1, "r11": 2}[w[3]]
            full = g["cost"][e]
            if w[1] == "KEYS":
                full = g["keys"][m]
            elif w[1] == "STRINGS":
                full = g["str"][m]
            elif w[1] == "ORGAN":
                full = g["cost"][e] if m else g["organ_low"]
            elif w[1] == "CHOIR":           # (the variants: one singer, four)
                full = g["choir"][0] + g["choir"][1] * (4 if m else 1)
            elif w[1] == "WAVETABLE":       # (the default; UNISON 3, MIRROR, the sub)
                wt = g["wt"]
                full = wt["BASE"] + (3 * wt["MIRROR"] + wt["SUB"] if m else wt["OSC"])
            if (w[1] == "VA" and m) or (w[1] == "FM2" and m):
                full += g["filter"]     # (the variants with the filter on: the pool adds it)
            return full * g["rate"][e][r] / 100.0 if r else float(full)
        if w[0] == "fx":
            t, st = FX.index(w[1]), w[3] == "st"
            if w[1] == "EQ3":
                return (3 if w[2] == "max" else 1) * (5 if st else 4)
            return g["ins"][1 if st else 0][t]
        if w[0] == "send":
            return g["delay"][w[2] == "max"] if w[1] == "DELAY" else g["reverb"]
        if w[0] == "master":
            return g["master"][0] + (3 * g["master"][1] if w[1] == "max" else 0)
        if w[0] == "pin":
            return g["pin"][PIN.index(w[1])]
        if w[0] == "post":
            return g["post"][w[1]]
        if w[0] == "mix":
            return g["base"] + g["master"][0] + (8 * g["cost"][ENGINES.index("VA")] if w[1] == "8va" else 0)
        if w[0] == "pool":
            return g["base"]
    except (ValueError, KeyError, IndexError):
        return None
    return None


def row_values(w):
    """(name, pm, c2) of a row's words: NAME... pm X [c2 Y]"""
    if "pm" not in w:
        return " ".join(w), None, None
    i = w.index("pm")
    rest = w[i + 2:]
    c2 = float(rest[rest.index("c2") + 1]) if "c2" in rest[:-1] else None
    return " ".join(w[:i]), float(w[i + 1]), c2


def table(rows, g):
    out = [f"{'row':34} {'device':>8} {'c2':>8} {'governor':>9} {'ratio':>7} {'c2 ratio':>9}"]
    ratios = {}
    for r in rows:
        w = r.split()
        if not w or w[0].startswith("bench"):
            continue
        name, pm, c2 = row_values(w)
        est = estimate(g, w)
        q = pm / est if pm is not None and est else None
        q2 = c2 / est if c2 is not None and est else None
        if q is not None:
            ratios.setdefault(w[0], []).append(q)
        fmt = lambda v, n=8, d=1: f"{v:{n}.{d}f}" if v is not None else f"{'-':>{n}}"
        out.append(f"{name:34} {fmt(pm)} {fmt(c2)} {fmt(est, 9, 0)} {fmt(q, 7, 2)} {fmt(q2, 9, 2)}")
    out.append("")
    out.append("device / governor, by kind (median of the rows): " + ", ".join(
        f"{k} x{sorted(v)[len(v) // 2]:.2f} ({len(v)})" for k, v in ratios.items()))
    out.append("per mille of one core (5.8 ms block = 1000); eng rows: a voice, its engine + the chain, the empty pool's "
               "block taken off; c2: the same on the second core (its hand-over taken off)")
    return "\n".join(out)


def bench(args):
    mido, inp, out, name = connect(args.port)
    print(f"FM-1 on {name}")
    t = one_tel(mido, inp, out)
    if t is None:
        print("no telemetry answer: is it r10.groove 0.1.4 or later?")
        return 3
    if t["flags"] & FLAG_PLAYING:
        print("the FM-1 is playing: ask r10 to stop it (PLAY), then run this again. Nothing was sent.")
        return 2
    if t["flags"] & FLAG_BENCH:
        print("a bench is already running on the FM-1: wait for it to end.")
        return 2
    print("stopped: starting the bench (the FM-1 is silent and ignores its panel until it ends, about 3 minutes)")
    frames(inp)
    if args.core2:
        send(mido, out, BENCH, 1)     # (opt-in: the engines timed on the second core too)
    else:
        send(mido, out, BENCH)
    rows, last, done = [], time.monotonic(), False
    while not done:
        got = frames(inp)
        for cmd, body in got:
            if cmd == TEXT:
                text = bytes(b for b in body if b < 128).decode("ascii")
                rows.append(text)
                if text.startswith("bench: "):
                    print(text)
                elif len(rows) % 25 == 0 or text.startswith("bench "):
                    print(f"  {len(rows)}: {text}")
            elif cmd == END:
                done = True
        if got:
            last = time.monotonic()
        elif time.monotonic() - last > args.idle:
            print(f"nothing for {args.idle:.0f} s: gave up ({len(rows)} rows kept)")
            break
        time.sleep(0.02)
    if rows and rows[0].startswith("bench: "):
        if "stop first" in rows[0]:
            print("ask r10 to stop the FM-1 (PLAY), then run this again")
        return 2
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    tab = table(rows, governor())
    with open(args.out, "w", encoding="utf-8") as f:
        f.write(f"# r10.groove on-device bench, {time.strftime('%Y-%m-%d %H:%M:%S')}, port {name}\n")
        f.write("\n".join(rows) + "\n\n" + tab + "\n")
    print(tab)
    print(f"\nsaved {os.path.relpath(args.out, ROOT)} ({len(rows)} rows)")
    return 0 if done else 1


def telemetry(args):
    mido, inp, out, name = connect(args.port)
    print(f"FM-1 on {name}: telemetry {args.hz} a second for {args.seconds:.0f} s (one line a second)")
    send(mido, out, TELEMETRY, args.hz)
    start = renew = shown = time.monotonic()
    t, heard = None, False
    try:
        while time.monotonic() - start < args.seconds:
            now = time.monotonic()
            if now - renew > 2.0:       # (a lease: off 5 s after the last request)
                send(mido, out, TELEMETRY, args.hz)
                renew = now
            for cmd, body in frames(inp):
                if cmd == TELEMETRY:
                    t = parse_tel(body) or t
                    heard = True
            if now - shown >= 1.0:
                shown = now
                if t is None:
                    print("  (no telemetry yet: r10.groove 0.1.4 or later?)")
                else:
                    pk = " ".join("--" if p >= 127 else f"{-p:3d}" for p in t["peaks"])
                    eng = " ".join(ENGINES[e][:3] if e < len(ENGINES) else str(e) for e in t["engines"])
                    st = ("PLAY" if t["flags"] & FLAG_PLAYING else "stop") + (" BENCH %d%%" % t["bench"]
                                                                            if t["flags"] & FLAG_BENCH else "")
                    print(f"{time.strftime('%H:%M:%S')} {st:4} cpu {t['cpu'][0]:3}/{t['cpu'][1]:3} est "
                          f"{t['est'][0]:3}/{t['est'][1]:3} x{t['ratio'][0]:.2f}/{t['ratio'][1]:.2f} cores {t['cores']} "
                          f"xruns {t['xruns']} sheds {t['sheds']} | v {' '.join(str(v) for v in t['voices'])} | {eng} "
                          f"| pk {pk} out {-t['out'] if t['out'] < 127 else '--'}")
            time.sleep(0.02)
    finally:
        send(mido, out, TELEMETRY, 0)
    return 0 if heard else 3


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    b = sub.add_parser("bench")
    b.add_argument("--port")
    b.add_argument("--out", default=os.path.join(ROOT, "build", "device_bench.txt"))
    b.add_argument("--idle", type=float, default=30.0, help="seconds with nothing heard before giving up")
    b.add_argument("--core2", action="store_true", help="time the engines on the second core too (opt-in)")
    t = sub.add_parser("telemetry")
    t.add_argument("seconds", nargs="?", type=float, default=30.0)
    t.add_argument("--port")
    t.add_argument("--hz", type=int, default=4)
    b.set_defaults(fn=bench)
    t.set_defaults(fn=telemetry)
    a = ap.parse_args()
    if a.what == "bench" and a.out and not os.path.isabs(a.out):
        a.out = os.path.join(ROOT, a.out)
    try:
        return a.fn(a)
    except LookupError as e:
        print(e)
        return 4


if __name__ == "__main__":
    sys.exit(main())
