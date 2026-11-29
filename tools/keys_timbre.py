# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""Timbre numbers for KEYS renders: are the models different instruments?

Each WAV is one held note (the engine's raw output, a 16-bit or float WAV) of a known pitch, struck at t = 0.
Prints, per file:
  cent50 / cent500  spectral centroid (Hz) at 50 ms and 500 ms (46 ms Hann window)
  odd/even          energy of harmonics 3, 5 .. 11 over 2, 4 .. 12 at 150 ms (dB)
  inharm            the share of the 10-60 ms spectrum's peak energy more than 3 % of f0 away from a harmonic (%)
  t-10 / T60        time to -10 dB from the peak, and T60 from a fit of the level from -5 to -35 dB (s)
  attack            the energy above 5 f0 in the first 30 ms over that 300-330 ms in (dB): the strike transient

  python3 tools/keys_timbre.py --f0 261.63 [--hold 4.0] a.wav b.wav ...
"""
import argparse
import struct
import sys

import numpy as np


def read_wav(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        sys.exit(f"{path}: not a WAV")
    pos, fmt, sr, x = 12, None, None, None
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt, ch, sr = struct.unpack("<HHI", body[:8])
            bits = struct.unpack("<H", body[14:16])[0]
        elif cid == b"data":
            if fmt == 3 and bits == 32:
                x = np.frombuffer(body, "<f4").astype(np.float64)
            elif fmt == 1 and bits == 16:
                x = np.frombuffer(body, "<i2").astype(np.float64) / 32768.0
            else:
                sys.exit(f"{path}: format {fmt}/{bits} not read")
            x = x.reshape(-1, ch).mean(axis=1)
        pos += 8 + size + (size & 1)
    return x, sr


def spectrum(x, sr, t, n=2048, pad=8):
    i = int(t * sr)
    seg = x[max(0, i - n // 2):max(0, i - n // 2) + n]
    seg = np.pad(seg, (0, n - len(seg)))
    w = np.hanning(n)
    s = np.abs(np.fft.rfft(seg * w, n * pad)) ** 2
    f = np.fft.rfftfreq(n * pad, 1.0 / sr)
    return f, s


def centroid(x, sr, t):
    f, s = spectrum(x, sr, t)
    m = (f > 20) & (f < 20000)
    return float((f[m] * s[m]).sum() / max(s[m].sum(), 1e-30))


def harm_energy(f, s, f0, k):
    m = (f > f0 * (k - 0.25)) & (f < f0 * (k + 0.25))
    return float(s[m].max()) if m.any() else 0.0


def odd_even(x, sr, f0):
    f, s = spectrum(x, sr, 0.15, 4096)
    odd = sum(harm_energy(f, s, f0, k) for k in range(3, 12, 2) if k * f0 < sr / 2)
    even = sum(harm_energy(f, s, f0, k) for k in range(2, 13, 2) if k * f0 < sr / 2)
    return 10 * np.log10(max(odd, 1e-30) / max(even, 1e-30))


def inharm(x, sr, f0):
    f, s = spectrum(x, sr, 0.035, 2048, 16)
    floor = s.max() * 1e-5               # peaks within 50 dB of the loudest
    pk = np.where((s[1:-1] > s[:-2]) & (s[1:-1] >= s[2:]) & (s[1:-1] > floor))[0] + 1
    tot = bad = 0.0
    for p in pk:
        if f[p] < 0.5 * f0:
            continue
        h = f[p] / f0
        tot += s[p]
        if abs(f[p] - round(h) * f0) > 0.03 * f0:
            bad += s[p]
    return 100.0 * bad / max(tot, 1e-30)


def decay(x, sr, hold):
    hop = int(0.01 * sr)
    n = int(hold * sr) // hop
    e = np.array([np.mean(x[i * hop:(i + 1) * hop] ** 2) for i in range(n)]) + 1e-30
    db = 10 * np.log10(e)
    ip = int(np.argmax(db))
    db = db - db[ip]
    t = np.arange(n) * 0.01
    after = np.where(db[ip:] < -10)[0]
    t10 = float(t[ip + after[0]] - t[ip]) if len(after) else float("inf")
    m = (np.arange(n) >= ip) & (db < -5) & (db > -35)
    if m.sum() < 3:
        return t10, float("inf")
    slope = np.polyfit(t[m], db[m], 1)[0]
    return t10, float(-60.0 / slope) if slope < 0 else float("inf")


def attack(x, sr, f0):
    def hf(t0):
        seg = x[int(t0 * sr):int((t0 + 0.03) * sr)]
        s = np.abs(np.fft.rfft(seg, 8192)) ** 2
        f = np.fft.rfftfreq(8192, 1.0 / sr)
        return s[f > 5 * f0].sum() + 1e-30
    return 10 * np.log10(hf(0.0) / hf(0.3))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--f0", type=float, default=261.6256)
    ap.add_argument("--hold", type=float, default=4.0, help="seconds the note is held (decay fit window)")
    ap.add_argument("wavs", nargs="+")
    a = ap.parse_args()
    print(f"{'file':28s} {'cent50':>7s} {'cent500':>7s} {'odd/ev':>7s} {'inharm':>7s} {'t-10':>6s} {'T60':>6s}"
          f" {'attack':>7s}")
    for p in a.wavs:
        x, sr = read_wav(p)
        t10, t60 = decay(x, sr, a.hold)
        print(f"{p.split('/')[-1]:28s} {centroid(x, sr, 0.05):7.0f} {centroid(x, sr, 0.5):7.0f}"
              f" {odd_even(x, sr, a.f0):+7.1f} {inharm(x, sr, a.f0):6.1f}% {t10:6.2f} {t60:6.2f}"
              f" {attack(x, sr, a.f0):+7.1f}")


if __name__ == "__main__":
    main()
