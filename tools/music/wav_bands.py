#!/usr/bin/env python3
"""Band-energy analysis of a headless SPC capture.

Garden Within frequency layout (from the .it): flute ch0 notes 60-72
(C4-C5, 262-523 Hz + harmonics), pad ch1-3 notes 38-50 (D2-D3, 73-147 Hz),
bass ch4 notes 26-36 (D1-A2, 37-110 Hz), pluck ch5 notes 43-47 (G2-A2).
So energy above ~180 Hz is essentially flute-only.

Usage: python3 wav_bands.py file.wav [win_ms]
"""
import struct
import sys
import numpy as np


def load_wav(path):
    d = open(path, "rb").read()
    assert d[:4] == b"RIFF" and d[8:12] == b"WAVE", "not a WAV"
    p = 12
    rate = 32000
    bits = 16
    while p + 8 <= len(d):
        cid = d[p:p + 4]
        sz, = struct.unpack_from("<I", d, p + 4)
        if cid == b"fmt ":
            fmt, ch, rate, _, _, bits = struct.unpack_from("<HHIIHH", d, p + 8)
        elif cid == b"data":
            pcm = np.frombuffer(d[p + 8:p + 8 + sz], dtype="<i2")
            break
        p += 8 + sz + (sz & 1)
    if ch == 2:
        pcm = pcm.reshape(-1, 2).mean(axis=1)
    return pcm.astype(np.float64) / 32768.0, rate


def main():
    path = sys.argv[1]
    win_ms = int(sys.argv[2]) if len(sys.argv) > 2 else 100
    x, rate = load_wav(path)
    win = int(rate * win_ms / 1000)
    n = len(x) // win
    print("%s: %.1f s, %d Hz, %d windows of %d ms" %
          (path, len(x) / rate, rate, n, win_ms))

    # band edges
    LO_HZ, HI_HZ = 180.0, 1200.0     # flute band (+ harmonics)
    PAD_LO, PAD_HI = 30.0, 160.0     # pad/bass/pluck bed

    freqs = np.fft.rfftfreq(win, 1.0 / rate)
    mhi = (freqs >= LO_HZ) & (freqs <= HI_HZ)
    mlo = (freqs >= PAD_LO) & (freqs <= PAD_HI)

    rows = []
    for i in range(n):
        seg = x[i * win:(i + 1) * win]
        sp = np.abs(np.fft.rfft(seg * np.hanning(win)))
        e_hi = float(np.sqrt(np.mean(sp[mhi] ** 2)))
        e_lo = float(np.sqrt(np.mean(sp[mlo] ** 2)))
        rows.append((i * win_ms / 1000.0, e_lo, e_hi))

    # overall
    tot_lo = max(r[1] for r in rows) or 1e-9
    tot_hi = max(r[2] for r in rows) or 1e-9
    print("peak band energy: bed(30-160Hz)=%.4f  flute(180-1200Hz)=%.4f  ratio=%.3f" %
          (tot_lo, tot_hi, tot_hi / tot_lo))
    print()
    print("  t(s)   bed     flute   | flute timeline (each # = 100ms window, flute>8%% of peak)")
    line = ""
    for (t, e_lo, e_hi) in rows:
        frac = e_hi / tot_hi
        line += "#" if frac > 0.08 else ("." if frac > 0.02 else " ")
        if len(line) == 100:
            print("           %s" % line)
            line = ""
    if line:
        print("           %s" % line)
    print()
    # top flute windows
    top = sorted(rows, key=lambda r: -r[2])[:10]
    print("top flute windows: %s" % ", ".join("%.1fs(%.3f)" % (t, e) for t, _, e in sorted(top)))
    toplo = sorted(rows, key=lambda r: -r[1])[:5]
    print("top bed windows:   %s" % ", ".join("%.1fs(%.3f)" % (t, e) for t, e, _ in sorted(toplo)))


if __name__ == "__main__":
    main()
