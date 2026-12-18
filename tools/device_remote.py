# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""r10.groove's own SysEx from the computer (docs/REMOTE.md § The app's frames): the on-device bench and the telemetry.
Run through tools/device_bench.sh and tools/device_telemetry.sh. Needs mido + python-rtmidi; finds the FM-1 with
fm1-base's tools/fm1ports.py (read-only use). Sends only r10.groove's frames F0 7D 52 47 (telemetry on / off, the
bench) and fm1-base's screen-reader HELLO (to find the port): never a button, a key or an update.

  device_remote.py bench [--port NAME] [--out build/device_bench.txt] [--core2] [--only KINDS] [--load N]
                         [--pattern P] [--old]
  device_remote.py telemetry [SECONDS] [--port NAME] [--hz N] [--prof]

--only KINDS (firmware 0.2.9): a comma list of the rows' first words (pool c2 eng post fx send master pin mix micro
stage mixst cont song mixq mixp mixn mixcp cache live livex): the bench runs those items only (and what they stand on:
the empty pool for eng and cache, the cache rows' own single eng and fx rows). In 1.0 use --dev-live for
live,livex,song, --dev-lab for cache,cont,micro, and --dev for calibration including noteon and span. --load N (0.2.9): first load saved slot N (1..4) into the stopped FM-1, as its LOAD does (the
project in RAM is replaced; N becomes the slot SAVE writes and the FM-1 starts with). --pattern P (0.2.10): the
pattern the song and live rows play, picked first as the panel picks one while stopped: its number 1..64 or its name
on the screen (A1 = 1 .. A16 = 16, B1 = 17 .. D16 = 64); it stays picked after the bench. 0.2.10 adds the kind noteon
(what a note-on costs for 17 engines, cold, warm, a chord, by part; and the span row).
The bench is a dev build's only since 0.4.3 (./build.sh --dev): on a release it refuses before sending anything, by
the telemetry's DEV flag; --old runs it on firmware 0.4.2 or older (which has no such flag and the bench in every build).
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
TELEMETRY, BENCH, LOAD, TEXT, END = 0x01, 0x03, 0x06, 0x10, 0x11
# the bench request's mask (0.2.9, app/src/core/bench.h BK_*, BENCH_ONLY_LIVEX): a bit a kind of row, by its first word
BENCH_KINDS = {"pool": 0, "c2": 1, "eng": 2, "post": 3, "fx": 4, "send": 5, "master": 6, "pin": 7, "mix": 8, "micro": 9,
               "stage": 10, "mixst": 11, "cont": 12, "song": 13, "mixq": 14, "mixp": 15, "mixn": 15, "mixcp": 16,
               "cache": 17, "live": 18, "livex": 19, "noteon": 20, "span": 20}


def bench_mask(kinds):
    """--only's comma list -> the request's mask (0: everything)"""
    m = 0
    for k in (kinds or "").replace(" ", "").split(","):
        if not k:
            continue
        if k not in BENCH_KINDS:
            raise LookupError(f"--only: no kind '{k}' (one of: {' '.join(BENCH_KINDS)})")
        m |= 1 << BENCH_KINDS[k]
    return m


def pattern_number(p):
    """--pattern's value -> 1..64 (0: none): a number, or the screen's name (A1 .. D16)"""
    if p is None or p == "":
        return 0
    t = str(p).strip().upper()
    n = (ord(t[0]) - 65) * 16 + int(t[1:]) if t[0] in "ABCD" and t[1:].isdigit() and 1 <= int(t[1:]) <= 16 else \
        int(t) if t.isdigit() else 0
    if not 1 <= n <= 64:
        raise LookupError(f"--pattern: '{p}' is not 1..64 or A1..D16")
    return n


def bench_request(core2=False, mask=0, pattern=0):
    """the bench request's body after the command: nothing; the flags; the flags and the mask, 7 bits a byte; or
    those and the pattern (0.2.10: 1..64)"""
    if mask or pattern:
        return [1 if core2 else 0, mask & 0x7F, (mask >> 7) & 0x7F, (mask >> 14) & 0x7F] + ([pattern] if pattern else [])
    return [1] if core2 else []

ENGINES = ["KIT", "BASS", "VA", "FM2", "STRINGS", "BRASS", "KEYS", "MIDI", "SUB", "ORGAN", "MALLETS", "ENSEMBLE",
           "FLUTE", "CHOIR", "-", "TEXTURE", "PIANO", "HORN", "ACID"]   # (id 14: WAVETABLE until 0.5.2, retired)
FLAG_PLAYING, FLAG_BENCH, FLAG_MIRROR, FLAG_LOWLAT = 1, 2, 4, 8   # LOWLAT: CPU MODE LOW LAT (0.2.5; clear: POWER)
FLAG_DEV = 16                         # (0.4.3) a dev build: the bench is built in (releases leave it out)
NO_BENCH = ("this FM-1's firmware has no bench: r10.groove 0.4.3 and later leave it out of releases. Build a dev\n"
            "build of the same version, which keeps every other function where the release has it, and flash it:\n"
            "  ./build.sh --dev --release X.Y.Z    (app/build/r10.groove-X.Y.Z-dev.fwsc; docs/REMOTE.md § The bench)\n"
            "then run this again. Firmware 0.4.2 or older has the bench in every build: add --old.")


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


# the stage profile's stages (version 3, app/src/core/core.h CP_*): the first core's, then the second core's job
STAGES1 = ["begin", "seq", "split", "disp", "voices", "tracks", "wait", "faders", "sends", "pins", "master", "click",
           "tail1", "total"]
STAGES2 = ["hand", "voices", "tracks", "tail", "total"]


def parse_tel(b):
    """a telemetry body (core/remote.h, docs/REMOTE.md § Telemetry: version 5, 4's and the editor's block; version 4, version 3's and each track's voice time;
    version 3, version 2's 55 bytes and the stage profile; version 2, 12 tracks, 55 bytes; version 1, 8 tracks, 43)
    -> dict, or None"""
    n = 12 if b and b[0] >= 2 else 8 if b and b[0] == 1 else 0   # (5, 0.5.0: version 4's and the editor's block)
    if not n or len(b) < 8 + 3 * n + 11:
        return None
    o = 8 + 3 * n
    t = {"cpu": (b[1], b[2]), "est": (b[3], b[4]), "xruns": u14(b, 5), "cores": b[7], "voices": list(b[8:8 + n]),
         "engines": list(b[8 + n:8 + 2 * n]), "peaks": list(b[8 + 2 * n:o]), "out": b[o],
         "sends": (b[o + 1], b[o + 2]), "sheds": u14(b, o + 3),
         "ratio": (u14(b, o + 5) / 100.0, u14(b, o + 7) / 100.0), "flags": b[o + 9],
         "bench": None if b[o + 10] == 127 else b[o + 10], "prof": None}
    p = o + 11
    if b[0] >= 3 and len(b) >= p + 6 and len(b) >= p + 6 + 4 * b[p + 5]:
        k = b[p + 5]
        t["prof"] = {"win": b[p], "blocks": u14(b, p + 1), "xruns": u14(b, p + 3),
                     "avg": [u14(b, p + 6 + 4 * i) for i in range(k)], "max": [u14(b, p + 8 + 4 * i) for i in range(k)],
                     "tracks": None}
        q = p + 6 + 4 * k
        if b[0] >= 4 and len(b) > q and len(b) >= q + 1 + 7 * b[q]:
            t["prof"]["tracks"] = [{"avg": u14(b, q + 1 + 7 * i), "max": u14(b, q + 3 + 7 * i),
                                    "voices": u14(b, q + 5 + 7 * i) / 10.0, "vmax": b[q + 7 + 7 * i]}
                                   for i in range(b[q])]
    return t


def track_lines(wins, engines):
    """each track's voices in the windows heard (version 4): engine, voices on average (most), avg/worst per mille"""
    ws = [w for w in wins if w.get("tracks")]
    if not ws:
        return []
    nb = sum(w["blocks"] for w in ws) or 1
    out = []
    for i in range(len(ws[0]["tracks"])):
        avg = sum(w["tracks"][i]["avg"] * w["blocks"] for w in ws) / nb
        mx = max(w["tracks"][i]["max"] for w in ws)
        v = sum(w["tracks"][i]["voices"] * w["blocks"] for w in ws) / nb
        vm = max(w["tracks"][i]["vmax"] for w in ws)
        e = engines[i] if i < len(engines) else 0
        name = ENGINES[e][:3] if e < len(ENGINES) else str(e)
        out.append(f"T{i + 1} {name} v{v:.1f}({vm}) {avg:.0f}/{mx}")
    return ["  tracks: " + "  ".join(out[:6]), "          " + "  ".join(out[6:])]


def prof_lines(wins):
    """the windows heard in the last second (version 3's stage profile), as three lines: per stage avg/worst per mille
    of a 5.8 ms block (avg weighted by the windows' blocks, worst the worst block of any)"""
    nb = sum(w["blocks"] for w in wins)
    k = min(len(w["avg"]) for w in wins)
    avg = [sum(w["avg"][i] * w["blocks"] for w in wins) / nb if nb else 0 for i in range(k)]
    mx = [max(w["max"][i] for w in wins) for i in range(k)]
    n1 = len(STAGES1)
    other = avg[n1 - 1] - sum(avg[:n1 - 1]) if k >= n1 else 0
    c1 = " ".join(f"{s} {avg[i]:.0f}/{mx[i]}" for i, s in enumerate(STAGES1) if i < k)
    c2 = " ".join(f"{s} {avg[n1 + i]:.0f}/{mx[n1 + i]}" for i, s in enumerate(STAGES2) if n1 + i < k)
    return [f"  core 1: {c1} other {other:.0f}", f"  core 2: {c2}",
            f"  {len(wins)} windows, {nb} blocks, {sum(w['xruns'] for w in wins)} xruns (per mille of a block, avg/worst)"]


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
    """the estimate's tables as the firmware holds them (per mille of a core): the generated header
    (app/src/voice/cost_tables.h, tools/calibrate.py), parsed"""
    g = {}
    for m in re.finditer(r"^#define CT_(\w+) (.*)$", src("app/src/voice/cost_tables.h"), re.M):
        v = m.group(2).strip()
        if v.startswith("{{"):
            g[m.group(1)] = [nums(x) for x in re.findall(r"\{([^{}]*)\}", v)]
        elif v.startswith("{"):
            g[m.group(1)] = nums(v)
        else:
            g[m.group(1)] = int(nums(v)[0])
    return g


def estimate(g, w):
    """the governor's figure for a bench row (its words), per mille; None where it has none (tools/calibrate.py's
    reading of the same tables)"""
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import calibrate
    return calibrate.predict(g, w)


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
    if not t["flags"] & FLAG_DEV and not args.old:   # (before anything is sent: --load would replace the project)
        print(NO_BENCH)
        return 2
    mask = bench_mask(args.only)
    pat = pattern_number(args.pattern)
    frames(inp)
    if args.load is not None:         # (0.2.9: a saved slot into the stopped FM-1 first, as its LOAD does)
        send(mido, out, LOAD, args.load - 1)
        said, end = None, time.monotonic() + 5.0
        while said is None and time.monotonic() < end:
            for cmd, body in frames(inp):
                if cmd == TEXT:
                    said = bytes(b for b in body if b < 128).decode("ascii")
            time.sleep(0.02)
        if said is None:
            print("--load: no answer (r10.groove 0.2.9 adds it): nothing loaded, no bench run")
            return 3
        print(said)
        if not said.startswith("load: done"):
            return 2
        time.sleep(0.5)               # (the load's own work, its screen)
        frames(inp)
    print("stopped: starting the bench (the FM-1 is silent and ignores its panel until it ends, "
          + ("its --only part)" if mask else "about 6 minutes)"))
    send(mido, out, BENCH, *bench_request(args.core2, mask, pat))   # (core2 opt-in: the engines on core 2 too)
    rows, last, done = [], time.monotonic(), False
    while not done:
        got = frames(inp)
        for cmd, body in got:
            if cmd == TEXT:
                text = bytes(b for b in body if b < 128).decode("ascii")
                rows.append(text)
                if text.startswith("bench: "):
                    print(text)
                    if "not in this build" in text and "choose --dev" not in text:
                        print(NO_BENCH)
                elif (len(rows) % 25 == 0 or text.startswith("bench ") or text.startswith("live")
                      or text.startswith("noteon") or text.startswith("span")):
                    print(f"  {len(rows)}: {text}")
                if text.startswith("bench start") and mask and " only" not in text:
                    print("  (this firmware does not know --only: it runs the whole bench, about 6 minutes; "
                          "r10.groove 0.2.9 adds it)")
                if text.startswith("bench start") and pat and f" pat {pat}" not in text:
                    print(f"  (this firmware did not pick pattern {args.pattern}: r10.groove 0.2.10 adds --pattern; "
                          "the rows are of the pattern it had)")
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
    t, heard, wins, last = None, False, [], None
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
                    if t and t["prof"] and t["prof"]["win"] != last:   # (a window once: 10 a second repeat it)
                        last = t["prof"]["win"]
                        wins.append(t["prof"])
            if now - shown >= 1.0:
                shown = now
                if t is None:
                    print("  (no telemetry yet: r10.groove 0.1.4 or later?)")
                else:
                    pk = " ".join("--" if p >= 127 else f"{-p:3d}" for p in t["peaks"])
                    eng = " ".join(ENGINES[e][:3] if e < len(ENGINES) else str(e) for e in t["engines"])
                    st = ("PLAY" if t["flags"] & FLAG_PLAYING else "stop") + (" BENCH %d%%" % t["bench"]
                                                                            if t["flags"] & FLAG_BENCH else "")
                    st += " LOWLAT" if t["flags"] & FLAG_LOWLAT else " POWER"   # (CPU MODE; before 0.2.5: POWER)
                    st += " DEV" if t["flags"] & FLAG_DEV else ""   # (0.4.3: a dev build, the bench in it)
                    head = (f"{time.strftime('%H:%M:%S')} {st:4} cpu {t['cpu'][0]:3}/{t['cpu'][1]:3} est "
                            f"{t['est'][0]:3}/{t['est'][1]:3} x{t['ratio'][0]:.2f}/{t['ratio'][1]:.2f} cores "
                            f"{t['cores']} xruns {t['xruns']} sheds {t['sheds']}")
                    if args.prof:     # (the stage profile in place of the per-track line: 0.2.6 or later)
                        print(head)
                        print("\n".join(prof_lines(wins) + track_lines(wins, t["engines"])) if wins
                              else "  (no stage profile: r10.groove 0.2.6 or later?)")
                        wins = []
                    else:
                        print(f"{head} | v {' '.join(str(v) for v in t['voices'])} | {eng} "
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
    b.add_argument("--only", metavar="KINDS", help="a comma list of row kinds to run (0.2.9): " + " ".join(BENCH_KINDS))
    b.add_argument("--load", metavar="N", type=int, help="load saved slot N (1..4) into the FM-1 first (0.2.9)")
    b.add_argument("--pattern", metavar="P", help="pick pattern P first (0.2.10): 1..64, or its name A1..D16")
    b.add_argument("--old", action="store_true",
                   help="firmware 0.4.2 or older: the bench in every build, no DEV flag in its telemetry")
    t = sub.add_parser("telemetry")
    t.add_argument("seconds", nargs="?", type=float, default=30.0)
    t.add_argument("--port")
    t.add_argument("--hz", type=int, default=4)
    t.add_argument("--prof", action="store_true",
                   help="each second the render's stage profile (avg/worst per mille of a block), not the tracks")
    b.set_defaults(fn=bench)
    t.set_defaults(fn=telemetry)
    a = ap.parse_args()
    if a.what == "bench" and a.out and not os.path.isabs(a.out):
        a.out = os.path.join(ROOT, a.out)
    if a.what == "bench" and a.load is not None and not 1 <= a.load <= 4:
        print("--load is 1..4")
        return 2
    try:
        return a.fn(a)
    except LookupError as e:
        print(e)
        return 4


if __name__ == "__main__":
    sys.exit(main())
