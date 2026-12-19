#!/usr/bin/env python3
"""Decisive #30 test: is the note-locked energy in the flute band explained by
the flute channel, or by a confound (pad drone / pluck / noise)?

Method: build a 0/1 "active" time-series for each source from the score
(flute=ch0, pluck=ch5) at the empirically-fitted row clock, then correlate it
with the band-energy time-series for:
  - the flute band (union of flute f0, ~500-1000 Hz)
  - control bands where the flute never plays
If the flute is audible, corr(flute_band, flute_indicator) is high and
corr(flute_band, pluck_indicator) is low; control bands correlate with neither.
A shuffled-flute null calibrates the chance level.

Usage: python3 flute_corr.py CAPTURE.WAV MODULE.it
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import it_dump  # noqa: E402
from flute_detect import load_wav_mono, stft, flute_events, SR  # noqa: E402

T0 = 1.230
ROW = 0.1680


def active_series(n_frames, ftime, events, t0, row):
    """events: list of (note, r_on); r_off passed separately as list."""
    ind = np.zeros(n_frames)
    for (note, r_on), r_off in events:
        a = int(round((t0 + r_on * row) / (ftime[1] - ftime[0])))
        b = int(round((t0 + r_off * row) / (ftime[1] - ftime[0])))
        a = max(0, min(n_frames - 1, a))
        b = max(a + 1, min(n_frames, b))
        ind[a:b] = 1.0
    return ind


def band_series(S, freqs, lo_hz, hi_hz):
    lo = int(lo_hz / (SR / 2) * (len(freqs) - 1))
    hi = int(hi_hz / (SR / 2) * (len(freqs) - 1))
    return S[lo:hi + 1].mean(axis=0)


def main():
    wav, itpath = sys.argv[1], sys.argv[2]
    x = load_wav_mono(wav)
    S = stft(x)
    freqs = np.fft.rfftfreq(2048, 1.0 / SR)
    ftime = np.arange(S.shape[1]) * (512.0 / SR)
    hop = ftime[1] - ftime[0]
    nf = S.shape[1]

    flute_notes, flute_offs = flute_events(itpath)
    flute = list(zip(flute_notes, flute_offs))
    # pluck = ch5 note/off pairs
    d = open(itpath, "rb").read()
    h = it_dump.parse_header(d)
    pats = it_dump.decode_patterns(d, h)
    orders = [o for o in h["orders"] if o != 255]
    pluck, base = [], 0
    cur = None
    for order in orders:
        pat = pats[order]
        for (row, ch, kind, note, *_r) in pat["events"]:
            if ch != 5:
                continue
            t = base + row
            if kind == "note":
                cur = (note, t)
            elif kind in ("noteoff", "notecut") and cur:
                pluck.append((cur, t))
                cur = None
        base += pat["rows"]

    f_ind = active_series(nf, ftime, flute, T0, ROW)
    p_ind = active_series(nf, ftime, pluck, T0, ROW)

    bands = {
        "flute 500-1000": (500, 1000),
        "ctl low 150-400": (150, 400),
        "ctl mid 1100-1500": (1100, 1500),
        "ctl high 1500-3000": (1500, 3000),
    }
    print("flute onsets=%d  pluck onsets=%d  frames=%d" % (len(flute), len(pluck), nf))
    print("\n%-20s %8s %8s" % ("band", "r(flute)", "r(pluck)"))
    rng = np.random.default_rng(7)
    for name, (lo, hi) in bands.items():
        e = band_series(S, freqs, lo, hi)
        rf = np.corrcoef(e, f_ind)[0, 1]
        rp = np.corrcoef(e, p_ind)[0, 1]
        print("%-20s %+8.3f %+8.3f" % (name, rf, rp))

    # null: shuffle flute indicator block-preserving? use simple shuffle
    print("\nnull (shuffled flute indicator, 200x) for flute band:")
    e = band_series(S, freqs, 500, 1000)
    nulls = []
    for _ in range(200):
        fi = f_ind.copy()
        rng.shuffle(fi)
        nulls.append(np.corrcoef(e, fi)[0, 1])
    nulls = np.array(nulls)
    e = band_series(S, freqs, 500, 1000)
    rf = np.corrcoef(e, f_ind)[0, 1]
    p = (np.sum(nulls >= rf) + 1) / (len(nulls) + 1)
    print("  r(flute)=%.3f  null mean %+.3f  p95 %+.3f  ->  p=%.4f"
          % (rf, nulls.mean(), np.percentile(nulls, 95), p))


if __name__ == "__main__":
    main()