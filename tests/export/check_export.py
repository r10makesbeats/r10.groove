# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""Checks of an export (tests/export/test_export.sh): check_export.py OUTDIR; and the restore scenario for the host
simulator: check_export.py --restore-script BACKUP SCRIPT; and a project past a slot region's first extent
through the app: --big-script BACKUP SCRIPT DUMPDIR, then --big-check BACKUP DUMPDIR. Needs numpy (python3)."""
import glob
import os
import struct
import subprocess
import sys

import numpy as np

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import export_project  # noqa: E402  (its frames: the same code the FM-1 gets)

RENDER = os.path.join(ROOT, "app", "build", "host", "r10.groove_render")
fails = 0


def check(ok, what):
    global fails
    if not ok:
        fails += 1
        print(f"  FAIL export: {what}")
    return ok


def wav(path):
    """(rate, frames x 2 floats) of a 24-bit stereo WAV"""
    with open(path, "rb") as f:
        b = f.read()
    assert b[:4] == b"RIFF" and b[8:16] == b"WAVEfmt "
    fmt, ch, rate, _, _, bits = struct.unpack("<HHIIHH", b[20:36])
    check(fmt == 1 and ch == 2 and bits == 24, f"{path}: 24-bit stereo PCM ({fmt} {ch} {bits})")
    n = struct.unpack("<I", b[40:44])[0]
    a = np.frombuffer(b[44:44 + n], dtype=np.uint8).reshape(-1, 3).astype(np.int32)
    v = a[:, 0] | (a[:, 1] << 8) | (a[:, 2] << 16)
    v = np.where(v >= 1 << 23, v - (1 << 24), v)
    return rate, v.reshape(-1, 2) / 8388607.0


def db(x):
    return 20 * np.log10(np.max(np.abs(x)) + 1e-12)


def smf(path):
    """a tiny SMF reader: (format, division, tempo, {track name: [(tick, channel, note, velocity, length)]}, end)"""
    with open(path, "rb") as f:
        b = f.read()
    assert b[:4] == b"MThd"
    fmt, ntr, div = struct.unpack(">HHH", b[8:14])
    i, tempo, tracks, end = 14, None, {}, 0
    for _ in range(ntr):
        assert b[i:i + 4] == b"MTrk"
        n = struct.unpack(">I", b[i + 4:i + 8])[0]
        p, e, tick, name, on, notes, run = i + 8, i + 8 + n, 0, None, {}, [], 0
        while p < e:
            d = 0
            while True:
                c = b[p]
                p += 1
                d = d << 7 | (c & 0x7F)
                if not c & 0x80:
                    break
            tick += d
            st = b[p]
            if st == 0xFF:
                typ, ln = b[p + 1], b[p + 2]
                data = b[p + 3:p + 3 + ln]
                p += 3 + ln
                if typ == 3:
                    name = data.decode()
                elif typ == 0x51:
                    tempo = int.from_bytes(data, "big")
                elif typ == 0x2F:
                    end = max(end, tick)
                continue
            if st & 0x80:
                run, p = st, p + 1
            k, v = b[p], b[p + 1]
            p += 2
            ch = run & 15
            if run & 0xF0 == 0x90 and v:
                on.setdefault((ch, k), []).append((tick, v))
            elif run & 0xF0 in (0x80, 0x90):
                t0, v0 = on[(ch, k)].pop(0)
                notes.append((t0, ch, k, v0, tick - t0))
        check(not any(on.values()), f"{path}: every note ends")
        if name:
            tracks[name] = sorted(notes)
        i = e
    return fmt, div, tempo, tracks, end


def check_export(out):
    readme = open(os.path.join(out, "README.txt")).read()
    check("Tempo 120 BPM" in readme and "P01 (A1)  4 bars (64 steps)" in readme, "README.txt: tempo, P01's length")
    check(os.path.getsize(os.path.join(out, "current.r10g")) > 1000, "the .r10g backup is there")
    d = os.path.join(out, "P01")
    check(sorted(os.listdir(out)) == ["P01", "README.txt", "backup.log", "current.r10g", "export.log"],
          f"only the starter's pattern: {sorted(os.listdir(out))}")
    want = ["T1 KIT.wav", "T2 BASS.wav", "T3 KEYS.wav", "master.wav", "pattern.mid", "premaster.wav", "T1 KIT"]
    check(sorted(os.listdir(d)) == sorted(want), f"P01: {sorted(os.listdir(d))}")
    rate, master = wav(os.path.join(d, "master.wav"))
    _, pre = wav(os.path.join(d, "premaster.wav"))
    n = round(64 * 15 / 120 * 44100)
    check(rate == 44100 and len(master) == n and len(pre) == n, f"4 bars at 120 BPM, 44.1 kHz: {len(master)} of {n}")
    check(-12 < db(master) < -0.1, f"master.wav's peak {db(master):.1f} dBFS")
    stems = {os.path.basename(p): wav(p)[1] for p in glob.glob(os.path.join(d, "T*.wav"))}
    for k, v in stems.items():
        check(len(v) == n and db(v) > -40, f"{k}: {len(v)} frames, peak {db(v):.1f} dBFS")
    err = db(sum(stems.values()) - pre)
    check(err < -90, f"the stems sum to the mix before the master chain: error {err:.1f} dBFS")
    kit = {os.path.basename(p): wav(p)[1] for p in glob.glob(os.path.join(d, "T1 KIT", "*.wav"))}
    check(sorted(kit) == ["closed hat.wav", "kick.wav", "open hat.wav", "snare.wav"], f"the kit's split: {sorted(kit)}")
    kerr = db(sum(kit.values()) - stems["T1 KIT.wav"])
    check(kerr < -90, f"the kit's sounds sum to its stem: error {kerr:.1f} dBFS")
    check(db(master - pre) > -60, "master.wav went through the master chain")
    print(f"  export: P01 {len(master)} frames, master peak {db(master):.1f} dBFS, stems' sum error {err:.0f} dB, "
          f"kit's {kerr:.0f} dB")
    # the MIDI file: read back, the kit on channel 10 by model, the notes where the audio hits
    fmt, div, tempo, tracks, end = smf(os.path.join(d, "pattern.mid"))
    check(fmt == 1 and div == 960 and tempo == 500000 and end == 64 * 240, f"SMF 1, 960, 120 BPM, end {end}")
    check(sorted(tracks) == ["T1 KIT", "T2 BASS", "T3 KEYS", "r10.groove"], f"the MIDI tracks: {sorted(tracks)}")
    kitn = tracks.get("T1 KIT", [])
    check(kitn and all(ch == 9 for _, ch, _, _, _ in kitn), "the kit on channel 10")
    check({k for _, _, k, _, _ in kitn} == {36, 38, 42, 46}, f"kick 36, snare 38, hats 42 / 46: "
          f"{sorted({k for _, _, k, _, _ in kitn})}")
    check(all(ch == 1 for _, ch, _, _, _ in tracks.get("T2 BASS", [])), "the bass on channel 2")
    check(all(0 <= t < 64 * 240 and 0 < ln and 1 <= v <= 127 for t, _, _, v, ln in sum(tracks.values(), [])),
          "every note inside the loop, a length and a velocity")
    kicks = [t for t, _, k, _, _ in kitn if k == 36]
    kick = np.abs(kit["kick.wav"][:, 0])
    sec = lambda t: t / 960 * 0.5          # (ticks to seconds at 120 BPM)
    hits = 0
    for t in kicks:
        a = int(sec(t) * 44100)
        before = kick[max(0, a - 600):max(1, a - 40)].max() if a > 600 else 0.0
        after = kick[a:a + 900].max()
        hits += after > 0.05 and after > 2 * before
    check(kicks and hits == len(kicks), f"each kick note on a kick hit in kick.wav: {hits} of {len(kicks)}")
    print(f"  export: pattern.mid {sum(len(v) for v in tracks.values())} notes ({len(kicks)} kicks on their hits)")
    # the loop-length rule
    rule = {("4", "16"): "64 16 16", ("4", "16", "12"): "96 48 48", ("4", "16", "15"): "240 240 240",
            ("2", "64", "48"): "192 192 192", ("4", "13", "7", "5"): "52 13 0", ("1", "64", "3"): "192 192 192",
            ("4", "16", "3/16"): "64 16 16", ("4", "16", "32/12"): "96 48 48"}   # (LEN/RESET: the reset is its loop)
    for a, w in rule.items():
        got = subprocess.run([RENDER, "--rule", *a], capture_output=True, text=True).stdout.strip()
        check(got == w, f"the length rule {a}: {got} (want {w})")


def restore_script(backup, script):
    with open(backup, "rb") as f:
        data = f.read()
    frames = list(export_project.restore_frames(data, 2))
    hx = lambda fr: "sysex F0 " + " ".join(f"{b:02X}" for b in fr) + " F7"
    text = lambda s: "expect_sysex F0 7D 52 47 10 " + " ".join(f"{ord(c):02X}" for c in s) + " F7"
    L = ["# generated by tests/export/check_export.py: a restore into slot 3, cut off, then whole",
         "wait 600", "expect prj_used 0", "sysex_out", hx(frames[0]), "wait 30", text(f"restore: ready {len(data)}"),
         "expect restoring 1"]
    for fr in frames[1:len(frames) // 2]:
        L += [hx(fr), "wait 20"]
    L += ["expect restoring 1", "reboot", "wait 600", "expect restoring 0", "expect prj_used 0", "sysex_out"]
    for fr in frames:
        L += [hx(fr), "wait 20"]
    L += [text("restore: done slot 3"), "expect restoring 0", "expect prj_used 4", "reboot", "wait 600",
          "expect prj_used 4", "expect prj_slot 0",
          "press HOME", "tap SAVE", "release HOME", "wait 50", "spin PRESET 2", "spin K2 -1", "wait 50", "listen",
          "tap SAVE", "wait 300", "said LOADED", "expect prj_slot 2", "expect trig1 1", "expect dirty 0"]
    with open(script, "w") as f:
        f.write("\n".join(L) + "\n")


def big_script(backup, script, outdir):
    """a project past a slot region's first extent (0.3.5: the 64 PATTERNS load test, its 40,000-byte bank full)
    through the app on the host simulator: restored into slot 3, found by a reboot, loaded, dumped from the slot;
    then saved again and again (each save goes to the one free region and its tail: all five take their turn), a
    reboot loading it from the flash in between, and dumped again. --big-check compares the two dumps"""
    with open(backup, "rb") as f:
        data = f.read()
    frames = list(export_project.restore_frames(data, 2))
    hx = lambda fr: "sysex F0 " + " ".join(f"{b:02X}" for b in fr) + " F7"
    text = lambda s: "expect_sysex F0 7D 52 47 10 " + " ".join(f"{ord(c):02X}" for c in s) + " F7"
    bank = len(data) - 3996                       # (store/projfile.h PROJFILE_HEAD_BYTES)
    dump = lambda name: [f"sysex_log {outdir}/{name}", "sysex F0 7D 52 47 04 02 F7", "wait 20", "expect dumping 1",
                         "wait 9000", "expect dumping 0", "sysex_log off"]
    L = ["# generated by tests/export/check_export.py --big-script", "wait 600", "expect prj_used 0", "sysex_out"]
    for fr in frames:
        L += [hx(fr), "wait 20"]
    L += [text("restore: done slot 3"), "expect prj_used 4", "reboot", "wait 600", "expect prj_used 4",
          "expect prj_slot 0", "expect bank 0", "sysex F0 7D 52 47 06 02 F7", "wait 300", "expect prj_slot 2",
          f"expect bank {bank}", "expect dirty 0"]
    L += dump("big_restored.syx")
    for k in range(7):
        L += ["listen", "tap SAVE", "wait 400", "said SAVED", "expect dirty 0", "expect prj_used 4"]
        if k in (1, 4):
            L += ["reboot", "wait 600", "expect prj_slot 2", f"expect bank {bank}", "expect prj_used 4"]
    L += dump("big_saved.syx")
    with open(script, "w") as f:
        f.write("\n".join(L) + "\n")


def big_check(backup, outdir):
    with open(backup, "rb") as f:
        data = f.read()
    check(len(data) > 28640, f"{backup}: {len(data)} B, past a region's first extent (28,640 B)")
    a = bytes(export_project.from_syx(os.path.join(outdir, "big_restored.syx")))
    b = bytes(export_project.from_syx(os.path.join(outdir, "big_saved.syx")))
    check(a == data, "the slot's dump after the restore is the backup, byte for byte")
    check(b == data, "the slot's dump after seven saves and two reboots is the backup, byte for byte")
    if not fails:
        print(f"  ok   export big project ({len(data)} B in a slot's two extents: restore, load, 7 saves, 2 dumps)")


if __name__ == "__main__":
    if sys.argv[1] == "--restore-script":
        restore_script(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "--big-script":
        big_script(sys.argv[2], sys.argv[3], sys.argv[4])
    elif sys.argv[1] == "--big-check":
        big_check(sys.argv[2], sys.argv[3])
    else:
        check_export(sys.argv[1])
        print("  ok   export" if not fails else f"  FAIL export: {fails} checks")
    sys.exit(1 if fails else 0)
