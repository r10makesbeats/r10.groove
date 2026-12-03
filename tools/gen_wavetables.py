#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 r10makesbeats
"""Generate the WAVETABLE engine's tables (app/src/engines/wt_tables.c): 12 tables of 8 frames, each frame
mip-mapped by octave, as int16 C arrays. Every table is built here from first principles (classic shapes, additive
recipes, a sung vowel's formants, FM, hard sync, a quantised sine): no table is copied from anywhere.

A frame is a spectrum (harmonics 1..64 of a fine-grid waveform's FFT, or an additive recipe). Mip level l keeps
harmonics 1..H = 64 >> l, the top half of them tapered, and is stored at L = 4 H samples (2x oversampled: the
engine's cubic interpolation then leaves its images far down), with guard samples for the cubic (the last before
the first, the first two after the last). A table whose content stops below 64 harmonics
starts at a higher level (TOP): its first stored level holds all it has, the levels above it read that one.
Each frame is peak-normalised over all its levels to 0.95 of full scale.

Run: python3 tools/gen_wavetables.py   (needs numpy)
"""
import math
import os
import numpy as np

FRAMES = 8
LEVELS = 7            # H = 64, 32, 16, 8, 4, 2, 1
HMAX = 64
FINE = 4096

NAMES = ["BASIC", "PWM", "FORMNT", "VOCAL", "ORGAN", "HARMS", "ODDS", "DIGI", "FM", "SYNC", "WARM", "GLASS"]
TOP_H = {"BASIC": 64, "PWM": 64, "FORMNT": 32, "VOCAL": 32, "ORGAN": 16, "HARMS": 32, "ODDS": 64, "DIGI": 64,
         "FM": 32, "SYNC": 64, "WARM": 32, "GLASS": 32}


def spectrum_of(wave):
    """complex harmonics 1..HMAX of a fine-grid periodic waveform (DC dropped)"""
    c = np.fft.rfft(wave) / (len(wave) / 2.0)
    return c[1:HMAX + 1]


def additive(amps, phases=None):
    """complex harmonics for sine amplitudes amps[h-1] (h = 1..): sin(2 pi h t + phase)"""
    s = np.zeros(HMAX, dtype=complex)
    for i, a in enumerate(amps[:HMAX]):
        p = 0.0 if phases is None else phases[i]
        s[i] = a * np.exp(1j * (p - math.pi / 2))      # sin = cos shifted by -pi/2 (rfft's convention)
    return s


T = np.arange(FINE) / FINE


def saw(t):
    return 2.0 * (t - np.floor(t)) - 1.0


def basic(x):
    """sine -> triangle -> saw -> square across the frames (waveform crossfades between the four)"""
    sine = np.sin(2 * math.pi * T)
    tri = 2.0 * np.abs(2.0 * ((T + 0.25) % 1.0) - 1.0) - 1.0
    sw = -saw(T + 0.5)
    sq = np.where(T < 0.5, 1.0, -1.0)
    keys = [sine, tri, sw, sq]
    p = x * 3.0
    i = min(int(p), 2)
    f = p - i
    return spectrum_of((1 - f) * keys[i] + f * keys[i + 1])


def pwm(x):
    w = 0.5 - 0.44 * x
    return spectrum_of(np.where(T < w, 1.0, -1.0))


def formant(x):
    hc = 2.0 + 22.0 * x
    a = [(1.0 / h) ** 0.3 / (1.0 + ((h - hc) / 2.5) ** 2) + 0.15 / h for h in range(1, HMAX + 1)]
    return additive(a)


# sung vowels (OO OH AH EH EE) as formants (Hz, bandwidth, dB) on a 110 Hz voice
VOWELS = [
    ([350, 600, 2400], [60, 100, 140], [0, -20, -32]),
    ([400, 750, 2400], [60, 100, 140], [0, -11, -21]),
    ([600, 1040, 2250], [80, 100, 150], [0, -7, -9]),
    ([400, 1620, 2400], [60, 110, 140], [0, -12, -9]),
    ([250, 1750, 2600], [70, 120, 140], [0, -30, -16]),
]


def vocal(x):
    p = x * (len(VOWELS) - 1)
    i = min(int(p), len(VOWELS) - 2)
    f = p - i
    a = []
    for h in range(1, HMAX + 1):
        hz = 110.0 * h
        v = 0.0
        for k in range(3):
            fc = VOWELS[i][0][k] * (1 - f) + VOWELS[i + 1][0][k] * f
            bw = VOWELS[i][1][k] * (1 - f) + VOWELS[i + 1][1][k] * f
            g = VOWELS[i][2][k] * (1 - f) + VOWELS[i + 1][2][k] * f
            v += 10 ** (g / 20.0) / (1.0 + ((hz - fc) / bw) ** 2)
        a.append(v / math.sqrt(h))
    return additive(a)


# drawbar harmonics (16' as the fundamental) and eight registrations, darker to fuller
DRAW_H = [1, 2, 3, 4, 6, 8, 10, 12, 16]
REGS = ["008000000", "008800000", "088800000", "868000000", "888000000", "888600000", "888800300", "888888888"]


def organ(x):
    reg = REGS[int(round(x * (FRAMES - 1)))]
    a = [0.0] * HMAX
    for d, h in zip(reg, DRAW_H):
        a[h - 1] += int(d) / 8.0
    return additive(a)


def harms(x):
    n = [1, 2, 3, 4, 6, 9, 14, 24][int(round(x * (FRAMES - 1)))]
    return additive([1.0 / math.sqrt(h) if h <= n else 0.0 for h in range(1, HMAX + 1)])


def odds(x):
    n = [1, 3, 5, 9, 15, 25, 41, 63][int(round(x * (FRAMES - 1)))]
    return additive([1.0 / h if (h & 1 and h <= n) else 0.0 for h in range(1, HMAX + 1)])


def digi(x):
    bits = [7, 6, 5, 4, 3.5, 3, 2.5, 2][int(round(x * (FRAMES - 1)))]
    q = 2 ** bits / 2
    return spectrum_of(np.round(np.sin(2 * math.pi * T) * q) / q)


def fm(x):
    idx = 5.0 * x
    return spectrum_of(np.sin(2 * math.pi * T + idx * np.sin(2 * math.pi * 2 * T)))


def sync(x):
    r = 1.0 + 4.0 * x
    return spectrum_of(saw(r * T))


def warm(x):
    p = 2.6 - 1.4 * x
    return additive([(1.0 / h ** p) * (1.15 if h & 1 else 1.0) for h in range(1, HMAX + 1)])


def glass(x):
    a = [0.0] * HMAX
    for j, h in enumerate([1, 4, 9, 16, 25, 2, 6, 12]):
        w = max(0.0, 1.0 - abs(j / 7.0 - x) * 2.2) if j else 1.0
        a[h - 1] += w * (0.8 ** j)
    return additive(a)


GEN = [basic, pwm, formant, vocal, organ, harms, odds, digi, fm, sync, warm, glass]


def level_wave(spec, h, length):
    """the waveform of harmonics 1..h at length samples, the top half of them tapered (a half cosine: the
    interpolation's images of the strongest near-Nyquist harmonics are what aliases)"""
    t = np.arange(length) / length
    y = np.zeros(length)
    for k in range(1, h + 1):
        c = spec[k - 1]
        if h >= 4 and k > h / 2:
            c = c * (0.5 + 0.5 * math.cos(math.pi * (k - h / 2) / (h / 2 + 1)))
        y += c.real * np.cos(2 * math.pi * k * t) - c.imag * np.sin(2 * math.pi * k * t)
    return y


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = os.path.join(root, "app", "src", "engines", "wt_tables.c")
    data, offs, tops = [], [], []
    for name, gen in zip(NAMES, GEN):
        top = int(round(math.log2(HMAX / TOP_H[name])))
        tops.append(top)
        frames = [gen(f / (FRAMES - 1)) for f in range(FRAMES)]
        waves = []                    # [level][frame]
        for lv in range(top, LEVELS):
            h = HMAX >> lv
            L = 4 * h
            waves.append([level_wave(fr, h, L) for fr in frames])
        scale = []
        for f in range(FRAMES):
            pk = max(np.max(np.abs(waves[j][f])) for j in range(len(waves)))
            scale.append(0.95 / max(pk, 1e-9))
        row = []
        for lv in range(LEVELS):
            j = max(lv, top) - top
            if lv < top:
                row.append(None)
                continue
            row.append(len(data))
            for f in range(FRAMES):
                w = waves[j][f] * scale[f]
                q = [int(max(-32767, min(32767, round(v * 32767.0)))) for v in w]
                data.extend([q[-1]] + q + [q[0], q[1]])
        row = [r if r is not None else row[top] for r in row]
        offs.append(row)
    with open(out, "w") as f:
        f.write("/* SPDX-License-Identifier: GPL-3.0-only\n * Copyright (C) 2026 r10makesbeats */\n")
        f.write("/* The WAVETABLE engine's tables (engines/wavetable.h): generated by tools/gen_wavetables.py, do not "
                "edit.\n * %d samples (%d bytes) in flash. */\n" % (len(data), 2 * len(data)))
        f.write('#include "wavetable.h"\n\n')
        f.write("const uint8_t WT_TOP[WT_TABLES] = {%s};\n" % ", ".join(str(t) for t in tops))
        # 16-bit offsets (0.3.4: 160 B of flash; read once a render call, never a sample): the data must stay in reach
        assert max(max(r) for r in offs) < 65536, "WT_OFF is uint16_t: the tables' samples passed 65,535"
        f.write("const uint16_t WT_OFF[WT_TABLES][WT_LEVELS] = {\n")
        for r in offs:
            f.write("    {%s},\n" % ", ".join("%du" % o for o in r))
        f.write("};\n")
        f.write("const int16_t WT_DATA[%d] = {\n" % len(data))
        for i in range(0, len(data), 16):
            f.write("    " + ", ".join(str(v) for v in data[i:i + 16]) + ",\n")
        f.write("};\n")
    print("wt_tables.c: %d samples, %d bytes" % (len(data), 2 * len(data)))


if __name__ == "__main__":
    main()
