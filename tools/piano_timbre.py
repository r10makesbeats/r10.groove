# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""Timbre numbers for piano notes: a recorded reference against the PIANO engine's render (docs/DESIGN.md § Engines).

Each WAV is one struck note left to ring (16 / 24-bit PCM or float; a stereo file is summed). Give its MIDI note as
FILE@NOTE (else the note is found: the best fit of a stretched harmonic comb, A0 .. C8). Prints, per file:
  f0 / cents   the first partial found, and its distance from equal temperament (A 440)
  B            the inharmonicity: partial k at k f0 sqrt(1 + B k^2), a least-squares fit over the partials found
  lvl          the partials' levels 40-340 ms in, dB under the strongest of them (k = 1 ..)
  T60 k        each partial's decay time over its first 20 dB, s (the first stage)
  knee         the first partial's two-stage decay: the first stage's T60, the second's, and the level under the
               peak where the second takes over (dB); "-" when one line fits as well (no second stage)
  onset        10 % .. 90 % of the peak of the level (1 ms smoothing), ms
  cent         the spectral centroid 50 ms and 500 ms in, Hz
  thump        the energy under 0.6 f0 in the first 60 ms over the note's own in that time, dB (the hammer's knock)
and with several files a line per register (A0-B1, C2-B3, C4-B5, C6 up): the medians. --json FILE writes every
number; --against FILE (another run's --json) prints the register medians side by side: model first, the reference
second.

  python3 tools/piano_timbre.py --json ref.json ref/C3.wav@48 ref/C4.wav@60
  python3 tools/piano_timbre.py --against ref.json model/C3.wav@48 model/C4.wav@60
"""
import argparse
import json
import struct
import sys

import numpy as np

KMAX = 12


def read_wav(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        sys.exit(f"{path}: not a WAV")
    pos, fmt, sr, x, ch, bits = 12, None, None, None, 1, 16
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt, ch, sr = struct.unpack("<HHI", body[:8])
            bits = struct.unpack("<H", body[14:16])[0]
            if fmt == 0xFFFE and len(body) >= 26:      # (extensible: the real format follows)
                fmt = struct.unpack("<H", body[24:26])[0]
        elif cid == b"data":
            if fmt == 3 and bits == 32:
                x = np.frombuffer(body[:len(body) // 4 * 4], "<f4").astype(np.float64)
            elif fmt == 1 and bits == 16:
                x = np.frombuffer(body[:len(body) // 2 * 2], "<i2").astype(np.float64) / 32768.0
            elif fmt == 1 and bits == 24:
                b = np.frombuffer(body[:len(body) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32)
                v = b[:, 0] | b[:, 1] << 8 | b[:, 2] << 16
                x = (v - ((v & 0x800000) << 1)).astype(np.float64) / 8388608.0
            else:
                sys.exit(f"{path}: format {fmt}/{bits} not read")
            x = x[:len(x) // ch * ch].reshape(-1, ch).mean(axis=1)
        pos += 8 + size + (size & 1)
    if x is None:
        sys.exit(f"{path}: no data")
    return x, sr


def start(x, sr):
    """the strike: the first sample over 3 % of the peak, less 1 ms"""
    pk = np.abs(x).max()
    if pk <= 0:
        return 0
    return max(0, int(np.argmax(np.abs(x) > 0.03 * pk)) - sr // 1000)


def spec(x, sr, t0, dur, pad=4):
    n = int(dur * sr)
    seg = x[int(t0 * sr):int(t0 * sr) + n]
    seg = np.pad(seg, (0, max(0, n - len(seg))))
    m = 1 << int(np.ceil(np.log2(n * pad)))
    s = np.abs(np.fft.rfft(seg * np.hanning(n), m))
    return np.fft.rfftfreq(m, 1.0 / sr), s


def peak(f, s, lo, hi):
    """the strongest bin in lo .. hi Hz, its frequency by a parabola through the log magnitudes"""
    a, b = np.searchsorted(f, lo), np.searchsorted(f, hi)
    if b - a < 3:
        return None, 0.0
    i = a + int(np.argmax(s[a:b]))
    if i <= 0 or i >= len(s) - 1 or s[i] <= 0:
        return None, 0.0
    y0, y1, y2 = (np.log(max(v, 1e-30)) for v in (s[i - 1], s[i], s[i + 1]))
    d = 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2) if (y0 - 2 * y1 + y2) != 0 else 0.0
    return float(f[i] + d * (f[1] - f[0])), float(s[i])


def et(note):
    return 440.0 * 2.0 ** ((note - 69) / 12.0)


def find_note(x, sr):
    f, s = spec(x, sr, 0.03, 0.5)
    ls = np.log(s + 1e-9 * s.max())
    best, bn = -1e30, 60
    for n in range(21, 109):
        f0 = et(n)
        ks = [k for k in range(1, 9) if k * f0 < 0.45 * sr]
        sc = np.mean([ls[np.searchsorted(f, k * f0 * 0.985):np.searchsorted(f, k * f0 * 1.03) + 1].max() for k in ks])
        sc -= np.mean([ls[np.searchsorted(f, (k + 0.5) * f0)] for k in ks])   # (a comb an octave down fits too: no)
        if sc > best:
            best, bn = sc, n
    return bn


def partials(x, sr, note):
    """[(k, Hz, amplitude)] 40-340 ms in (longer in the bass: the comb has to be resolved), f0 and B"""
    f0 = et(note)
    dur = min(max(0.3, 12.0 / f0), 1.5)
    f, s = spec(x, sr, 0.04, dur)
    p1, _ = peak(f, s, f0 * 0.96, f0 * 1.04)
    f0 = p1 or f0
    out, B = [], 0.0
    for k in range(1, KMAX + 1):
        fk = k * f0 * np.sqrt(1.0 + B * k * k)
        if fk > 0.45 * sr:
            break
        w = min(0.35 * f0, 0.03 * fk + 3.0)
        pf, pa = peak(f, s, fk - w, fk + w)
        if pf is None:
            continue
        out.append((k, pf, pa))
        if len(out) >= 3:              # refit as they come: the comb's stretch grows with k
            kk = np.array([o[0] for o in out], float)
            y = (np.array([o[1] for o in out]) / kk) ** 2
            wt = np.array([o[2] for o in out]) ** 0.5
            A = np.vstack([np.ones_like(kk), kk * kk]).T * wt[:, None]
            a, b = np.linalg.lstsq(A, y * wt, rcond=None)[0]
            if a > 0:
                f0, B = float(np.sqrt(a)), float(max(0.0, b / a))
    return out, f0, B


def track(x, sr, hz, bw):
    """a partial's level over time, dB: (times, dB)"""
    n = 4096 if hz > 150 else 8192
    hop = n // 8
    w = np.hanning(n)
    fr = np.fft.rfftfreq(n, 1.0 / sr)
    a, b = max(1, np.searchsorted(fr, hz - bw) - 1), np.searchsorted(fr, hz + bw) + 2
    t, d = [], []
    for i in range(0, max(1, len(x) - n), hop):
        m = np.abs(np.fft.rfft(x[i:i + n] * w))[a:b]
        t.append((i + n / 2) / sr)
        d.append(20 * np.log10(max(float(np.sqrt((m * m).sum())), 1e-12)))
    return np.array(t), np.array(d)


def fit_t60(t, d, lo, hi):
    """T60 from the line through the levels between lo and hi dB under the peak (after it), s"""
    i0 = int(np.argmax(d))
    pk = d[i0]
    floor = np.median(d[-max(4, len(d) // 20):]) + 8.0
    m = (np.arange(len(d)) >= i0) & (d <= pk - lo) & (d >= max(pk - hi, floor))
    if m.sum() >= 2:                  # (only up to where it first leaves the range: no noise tail)
        last = np.where(~m & (np.arange(len(d)) > np.argmax(m)))[0]
        if len(last):
            m[last[0]:] = False
    if m.sum() < 4:
        return None
    k = np.polyfit(t[m], d[m], 1)[0]
    return float(-60.0 / k) if k < -1e-6 else None


def two_stage(t, d):
    """(T60 first stage, T60 second, knee dB under the peak) of a level track, or (T60, None, None)"""
    i0 = int(np.argmax(d))
    floor = np.median(d[-max(4, len(d) // 20):]) + 10.0
    low = d[i0:] < max(floor, d[i0] - 60.0)
    end = i0 + int(np.argmax(low)) if low.any() else len(d)
    tt, dd = t[i0:end], d[i0:end]
    if len(tt) < 12:
        return None, None, None
    one = np.polyfit(tt, dd, 1)
    e1 = ((np.polyval(one, tt) - dd) ** 2).sum()
    best = None
    for j in range(4, len(tt) - 4):
        a, b = np.polyfit(tt[:j], dd[:j], 1), np.polyfit(tt[j:], dd[j:], 1)
        e = ((np.polyval(a, tt[:j]) - dd[:j]) ** 2).sum() + ((np.polyval(b, tt[j:]) - dd[j:]) ** 2).sum()
        if best is None or e < best[0]:
            best = (e, a, b, j)
    t1 = float(-60.0 / one[0]) if one[0] < -1e-6 else None
    if best is None or best[0] > 0.5 * e1 or best[1][0] > -1e-6 or best[2][0] > -1e-6 or best[2][0] < 0.8 * best[1][0]:
        return t1, None, None         # (one line fits, or the second stage is no slower)
    return float(-60.0 / best[1][0]), float(-60.0 / best[2][0]), float(dd[0] - np.polyval(best[1], tt[best[3]]))


def onset(x, sr):
    n = max(1, sr // 1000)
    env = np.convolve(np.abs(x[:sr // 2]), np.ones(n) / n, "same")
    pk = env.max()
    if pk <= 0:
        return None
    ip = int(np.argmax(env))
    a = int(np.argmax(env[:ip + 1] >= 0.1 * pk))
    b = int(np.argmax(env[:ip + 1] >= 0.9 * pk))
    return 1000.0 * (b - a) / sr


def centroid(x, sr, t):
    f, s = spec(x, sr, t, 0.046, 4)
    m = (f > 20) & (f < 0.45 * sr)
    s = s * s
    return float((f[m] * s[m]).sum() / max(s[m].sum(), 1e-30))


def thump(x, sr, f0):
    f, s = spec(x, sr, 0.0, 0.06, 8)
    s = s * s
    lo = s[(f > 40) & (f < 0.6 * f0)].sum()
    return float(10 * np.log10(max(lo, 1e-30) / max(s[(f >= 0.6 * f0) & (f < 0.45 * sr)].sum(), 1e-30)))


def analyse(path, note):
    x, sr = read_wav(path)
    x = x[start(x, sr):]
    if note is None:
        note = find_note(x, sr)
    ps, f0, B = partials(x, sr, note)
    r = {"file": path, "note": note, "f0": f0, "cents": 1200 * np.log2(f0 / et(note)), "B": B}
    top = max(p[2] for p in ps) if ps else 1.0
    r["lvl"] = {p[0]: 20 * np.log10(max(p[2] / top, 1e-9)) for p in ps}
    r["t60"] = {}
    tr1 = None
    for k, hz, _ in ps[:8]:
        t, d = track(x, sr, hz, max(0.2 * f0, 12.0) if f0 > 60 else 0.3 * f0)
        if k == 1:
            tr1 = (t, d)
        r["t60"][k] = fit_t60(t, d, 1.0, 21.0)
    r["knee"] = two_stage(*tr1) if tr1 else (None, None, None)
    r["onset"] = onset(x, sr)
    r["cent50"], r["cent500"] = centroid(x, sr, 0.05), centroid(x, sr, 0.5)
    r["thump"] = thump(x, sr, f0)
    return r


REG = (("A0-B1", 21, 35), ("C2-B3", 36, 59), ("C4-B5", 60, 83), ("C6 up", 84, 108))


def med(v):
    v = [a for a in v if a is not None]
    return float(np.median(v)) if v else None


def summary(rs):
    out = {}
    for name, lo, hi in REG:
        g = [r for r in rs if lo <= r["note"] <= hi]
        if not g:
            continue
        s = {"n": len(g), "B": med([r["B"] for r in g]), "onset": med([r["onset"] for r in g]),
             "cent50": med([r["cent50"] for r in g]), "cent500": med([r["cent500"] for r in g]),
             "thump": med([r["thump"] for r in g]),
             "t1": med([r["knee"][0] for r in g]), "t2": med([r["knee"][1] for r in g]),
             "knee": med([r["knee"][2] for r in g])}
        for k in range(1, 9):
            s[f"l{k}"] = med([r["lvl"].get(k, r["lvl"].get(str(k))) for r in g])
            s[f"d{k}"] = med([r["t60"].get(k, r["t60"].get(str(k))) for r in g])
        out[name] = s
    return out


def fmt(v, f="%.2f"):
    return "-" if v is None else f % v


NOTE = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--json")
    ap.add_argument("--against")
    ap.add_argument("--quiet", action="store_true", help="the register lines only")
    ap.add_argument("wavs", nargs="+", help="FILE or FILE@NOTE")
    a = ap.parse_args()
    rs = []
    for w in a.wavs:
        path, _, n = w.rpartition("@") if "@" in w and w.rpartition("@")[2].isdigit() else (w, "", "")
        r = analyse(path, int(n) if n else None)
        rs.append(r)
        if a.quiet:
            continue
        print(f"{path}")
        print(f"  {NOTE[r['note'] % 12]}{r['note'] // 12 - 1} f0 {r['f0']:.2f} Hz ({r['cents']:+.1f} c)  B {r['B']:.2e}"
              f"  onset {fmt(r['onset'], '%.1f')} ms  cent {r['cent50']:.0f} / {r['cent500']:.0f} Hz"
              f"  thump {r['thump']:+.1f} dB")
        print("  lvl  " + " ".join(f"{k}:{v:+.0f}" for k, v in sorted(r["lvl"].items())))
        print("  T60  " + " ".join(f"{k}:{fmt(v)}" for k, v in sorted(r["t60"].items())))
        k = r["knee"]
        print(f"  knee T60 {fmt(k[0])} s then {fmt(k[1])} s from {fmt(k[2], '%.0f')} dB under the peak")
    sm = summary(rs)
    ref = None
    if a.against:
        with open(a.against, encoding="utf-8") as f:
            ref = summary(json.load(f)["notes"])
    cols = (("B", "%.1e"), ("onset", "%.1f"), ("cent50", "%.0f"), ("cent500", "%.0f"), ("thump", "%+.0f"),
            ("t1", "%.2f"), ("t2", "%.1f"), ("knee", "%.0f"), ("l2", "%+.0f"), ("l3", "%+.0f"), ("l4", "%+.0f"),
            ("l6", "%+.0f"), ("l8", "%+.0f"), ("d1", "%.2f"), ("d2", "%.2f"), ("d4", "%.2f"))
    print("register  n  " + "  ".join(c[0] for c in cols) + ("   (model / reference)" if ref else ""))
    for name, s in sm.items():
        cells = []
        for c, f in cols:
            cells.append(fmt(s.get(c), f) + ("/" + fmt(ref[name].get(c), f) if ref and name in ref else ""))
        print(f"{name:8s} {s['n']:2d}  " + "  ".join(cells))
    if a.json:
        with open(a.json, "w", encoding="utf-8") as f:
            json.dump({"notes": rs, "registers": sm}, f, indent=1, default=lambda o: None)


if __name__ == "__main__":
    main()
