#!/usr/bin/env python3
"""Onset-correlated flute detection for a headless snes9x capture (#30).

Question: is the flute channel (ch0) audible in this WAV, or is it silent
like on the R36S device?

Frequency model (decoded from it2spc.c + sm_spc_wla.asm + snes9x SPC_DSP):
  - the player's pitch pipeline maps note N of an instrument to a BRR/PCM
    consumption rate of C5Speed * 2^((N-60)/12) samples per second;
  - the flute sample "DOUCHE" is 8-bit PCM with waveform period 25 samples,
    so its acoustic fundamental is
        f0(N) = 13081/25 * 2^((N-60)/12) = 523.24 * 2^((N-60)/12) Hz
    (notes 60..71 -> C5..B5, 523..988 Hz);
  - the sample is near-sinusoidal (autocorr 0.98 at lag 25), so the
    fundamental carries almost all the energy.

Row clock: the SNESMOD player derives rows/sec from SPC timer0
(reload = 0x5000/tempo), whose exact rate depends on emulator timer
modeling; we therefore SCAN (t0, row_len) for the alignment that maximizes
the flute band-energy jump at predicted note onsets, rather than assuming
the IT-ideal 2.5*speed/tempo.

Method: for every flute note-on at time t with note N:
    E_during = mean band power in [f0*0.94, f0*1.06] over [t+0.05, t_off]
    E_before = same band over [t-0.30, t-0.05]
    delta    = E_during - E_before
A working flute gives delta >> 0 at every note; a silent one gives ~0.
A shuffled-note-time null distribution gives the p-value.

Usage: python3 flute_detect.py CAPTURE.WAV MODULE.it [--png OUT.png]
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import it_dump  # noqa: E402

SR = 32000
FLUTE_CH = 0
FLUTE_ROOT_HZ = 13081.0 / 25.0  # C5Speed / waveform period


def _wav_pcm(path):
    d = open(path, "rb").read()
    assert d[0:4] == b"RIFF" and d[8:12] == b"WAVE", "not a WAV"
    i = 12
    while i + 8 <= len(d):
        cid = d[i:i + 4]
        sz = struct.unpack_from("<I", d, i + 4)[0]
        if cid == b"data":
            return np.frombuffer(d[i + 8:i + 8 + sz], dtype="<i2").astype(np.float64) / 32768.0
        i += 8 + sz + (sz & 1)
    raise SystemExit("no data chunk")


def load_wav_stereo(path):
    """Return (L, R) float arrays in [-1, 1]. Use for any analysis where
    L/R phase matters (surround voices are phase-inverted on R)."""
    pcm = _wav_pcm(path).reshape(-1, 2)
    return pcm[:, 0].copy(), pcm[:, 1].copy()


def load_wav_power(path):
    """Per-sample power signal sqrt((L^2+R^2)/2) in [-1, 1] scale.

    Preferred for energy/band-power comparisons: unlike load_wav_mono it
    never cancels content whose L and R are anti-phase (surround panning,
    e.g. ch0 pan>=65 -> CF_SURROUND). The #30 "flute is silent" scare was
    exactly this artifact: L/R corr -1.000 made the mono average vanish."""
    L, R = load_wav_stereo(path)
    return np.sqrt((L * L + R * R) / 2.0)


def load_wav_mono(path):
    """(L+R)/2 average. HAZARD: cancels anti-phase (surround) content to
    near zero. Prefer load_wav_power for energy detection."""
    L, R = load_wav_stereo(path)
    return (L + R) / 2.0


def stft(x, win=2048, hop=512):
    n = (len(x) - win) // hop + 1
    w = np.hanning(win)
    S = np.empty((win // 2 + 1, n))
    for k in range(n):
        S[:, k] = np.abs(np.fft.rfft(x[k * hop:k * hop + win] * w))
    return S


def flute_events(itpath):
    """Return (notes, offs): paired (note, noteoff) row numbers (absolute,
    order-indexed) for the flute channel, in play order."""
    d = open(itpath, "rb").read()
    h = it_dump.parse_header(d)
    pats = it_dump.decode_patterns(d, h)
    orders = [o for o in h["orders"] if o != 255]
    notes, offs = [], []
    cur = None
    row_base = 0
    for oi, order in enumerate(orders):
        pat = pats[order]
        if pat is None:
            row_base += 128
            continue
        for (row, ch, kind, note, *_rest) in pat["events"]:
            if ch != FLUTE_CH:
                continue
            t = row_base + row
            if kind == "note":
                if cur is not None:
                    offs.append(t)  # overlapping note: close previous
                cur = (note, t)
            elif kind in ("noteoff", "notecut"):
                if cur is not None:
                    notes.append(cur)
                    offs.append(t)
                    cur = None
        row_base += pat["rows"]
    if cur is not None:
        notes.append(cur)
        offs.append(row_base)
    return notes, offs


def score_alignment(S, freqs, ftime, notes, offs, t0, row_len, dur_min=0.12):
    """Sum of (E_during - E_before) over flute notes; None if notes fall
    outside the capture."""
    tot, n_used = 0.0, 0
    for (note, r_on), r_off in zip(notes, offs):
        t_on = t0 + r_on * row_len
        t_off = t0 + r_off * row_len
        if t_off - t_on < dur_min:
            t_off = t_on + dur_min
        if t_on < 0.35 or t_on > ftime[-1] - 0.4:
            continue
        f0 = FLUTE_ROOT_HZ * 2 ** ((note - 60) / 12.0)
        hop = ftime[1] - ftime[0]
        i_on = int(round((t_on + 0.05) / hop))
        i_off = int(round(t_off / hop))
        i_b0 = int(round((t_on - 0.30) / hop))
        i_b1 = int(round((t_on - 0.05) / hop))
        if i_on >= len(ftime) or i_b1 <= 0 or i_off <= i_on:
            continue
        lo = max(0, int(f0 * 0.94 / (SR / 2) * (len(freqs) - 1)))
        hi = min(len(freqs) - 1, int(f0 * 1.06 / (SR / 2) * (len(freqs) - 1)) + 1)
        e_dur = S[lo:hi + 1, i_on:min(i_off, len(ftime) - 1)].mean()
        e_bef = S[lo:hi + 1, i_b0:i_b1].mean()
        tot += e_dur - e_bef
        n_used += 1
    return (tot / n_used) if n_used else None


def write_png(path, rgb):
    """rgb: HxWx3 uint8 array -> PNG (minimal writer, zlib)."""
    import zlib
    h, w, _ = rgb.shape
    raw = b"".join(b"\x00" + rgb[y].tobytes() for y in range(h))

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 6))
           + chunk(b"IEND", b""))
    open(path, "wb").write(png)


def render_png(path, S, freqs, ftime, notes, offs, t0, row_len, fmax=4000):
    h, w = S.shape
    keep = freqs <= fmax
    Sk = np.log10(S[keep] + 1e-7)
    lo, hi = Sk.min(), np.percentile(Sk, 99.5)
    g = np.clip((Sk - lo) / (hi - lo), 0, 1)
    img = np.zeros((g.shape[0], g.shape[1], 3), np.uint8)
    for c, (a, b) in enumerate([(30, 0), (0, 160), (200, 255)]):  # R,G,B ramps
        img[..., c] = (np.clip(g * 1.6 - c * 0.25, 0, 1) * 255).astype(np.uint8)
    img = np.flipud(img)  # low freqs at bottom
    # overlay flute note spans in red
    for (note, r_on), r_off in zip(notes, offs):
        x0 = int((t0 + r_on * row_len) / ftime[1])
        x1 = min(img.shape[1] - 1, int((t0 + r_off * row_len) / ftime[1]))
        f0 = FLUTE_ROOT_HZ * 2 ** ((note - 60) / 12.0)
        y = img.shape[0] - 1 - int(f0 / fmax * (img.shape[0] - 1))
        img[max(0, y - 2):y + 3, max(0, x0):x1 + 1, 0] = 255
        img[max(0, y - 2):y + 3, max(0, x0):x1 + 1, 1] //= 4
        img[max(0, y - 2):y + 3, max(0, x0):x1 + 1, 2] //= 4
        img[0:6, x0:x0 + 2] = 255  # onset tick at top
    write_png(path, img)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    png = None
    if "--png" in sys.argv:
        png = sys.argv[sys.argv.index("--png") + 1]
        args = [a for a in args if a != png]
    wav, itpath = args[0], args[1]

    x = load_wav_mono(wav)
    dur = len(x) / SR
    print("capture: %s  %.3f s @ %d Hz" % (wav, dur, SR))

    notes, offs = flute_events(itpath)
    print("flute events: %d note/note-off pairs" % len(notes))

    S = stft(x)
    freqs = np.fft.rfftfreq(2048, 1.0 / SR)
    ftime = np.arange(S.shape[1]) * (512.0 / SR)

    # coarse scan then refine
    best = None
    for row_len in np.arange(0.130, 0.1901, 0.002):
        for t0 in np.arange(0.0, 3.001, 0.05):
            sc = score_alignment(S, freqs, ftime, notes, offs, t0, row_len)
            if sc is not None and (best is None or sc > best[0]):
                best = (sc, t0, row_len)
    sc0, t0c, rl_c = best
    for row_len in np.arange(rl_c - 0.002, rl_c + 0.0021, 0.0002):
        for t0 in np.arange(t0c - 0.05, t0c + 0.0501, 0.005):
            sc = score_alignment(S, freqs, ftime, notes, offs, t0, row_len)
            if sc is not None and sc > best[0]:
                best = (sc, t0, row_len)
    sc, t0, row_len = best
    print("best alignment: t0=%.3f s  row_len=%.4f s (%.2f rows/s)"
          % (t0, row_len, 1.0 / row_len))
    print("mean band-energy jump at flute onsets: %.3e" % sc)

    # per-note deltas at best alignment
    deltas = []
    for (note, r_on), r_off in zip(notes, offs):
        t_on = t0 + r_on * row_len
        t_off = t0 + r_off * row_len
        if t_off - t_on < 0.12:
            t_off = t_on + 0.12
        if t_on < 0.35 or t_on > dur - 0.4:
            continue
        f0 = FLUTE_ROOT_HZ * 2 ** ((note - 60) / 12.0)
        hop = 512.0 / SR
        i_on = int(round((t_on + 0.05) / hop))
        i_off = int(round(t_off / hop))
        i_b0 = int(round((t_on - 0.30) / hop))
        i_b1 = int(round((t_on - 0.05) / hop))
        if i_on >= S.shape[1] or i_b1 <= 0 or i_off <= i_on:
            continue
        lo = max(0, int(f0 * 0.94 / (SR / 2) * (len(freqs) - 1)))
        hi = min(len(freqs) - 1, int(f0 * 1.06 / (SR / 2) * (len(freqs) - 1)) + 1)
        e_dur = S[lo:hi + 1, i_on:min(i_off, S.shape[1] - 1)].mean()
        e_bef = S[lo:hi + 1, i_b0:i_b1].mean()
        deltas.append((note, t_on, e_bef, e_dur, (e_dur - e_bef) / max(e_bef, 1e-12)))
    print("\n  note   t_on    E_before   E_during   rel.delta")
    for note, t_on, eb, ed, rd in deltas:
        print("  %4d  %6.2f  %9.3e  %9.3e  %+7.1f%%" % (note, t_on, eb, ed, rd * 100))
    if deltas:
        rds = [d[4] for d in deltas]
        pos = sum(1 for r in rds if r > 0.3)
        print("\n%d notes in window: %d with rel.delta > +30%%, median %+0.1f%%"
              % (len(rds), pos, 100 * float(np.median(rds))))

        # null distribution: shuffle note times across the capture
        rng = np.random.default_rng(30)
        span = dur - 1.0
        nulls = []
        for _ in range(200):
            tot = 0.0
            n = 0
            for (note, _r) in notes:
                t_on = rng.uniform(0.4, dur - 0.5)
                f0 = FLUTE_ROOT_HZ * 2 ** ((note - 60) / 12.0)
                hop = 512.0 / SR
                i_on = int(round((t_on + 0.05) / hop))
                i_off = min(S.shape[1] - 1, i_on + int(round(0.25 / hop)))
                i_b0 = int(round((t_on - 0.30) / hop))
                i_b1 = int(round((t_on - 0.05) / hop))
                if i_on >= S.shape[1] or i_b1 <= 0 or i_off <= i_on:
                    continue
                lo = max(0, int(f0 * 0.94 / (SR / 2) * (len(freqs) - 1)))
                hi = min(len(freqs) - 1, int(f0 * 1.06 / (SR / 2) * (len(freqs) - 1)) + 1)
                tot += (S[lo:hi + 1, i_on:i_off].mean() - S[lo:hi + 1, i_b0:i_b1].mean())
                n += 1
            if n:
                nulls.append(tot / n)
        nulls = np.array(nulls)
        p = (np.sum(nulls >= sc) + 1) / (len(nulls) + 1)
        print("null (shuffled times, 200x): mean %+.3e  p95 %+.3e  ->  p = %.3f"
              % (nulls.mean(), np.percentile(nulls, 95), p))
        verdict = "FLUTE AUDIBLE" if (p < 0.05 and np.median(rds) > 0.3) else \
                  ("INCONCLUSIVE" if p < 0.2 else "FLUTE SILENT (or masked)")
        print("VERDICT: %s" % verdict)

    if png:
        render_png(png, S, freqs, ftime, notes, offs, t0, row_len)
        print("spectrogram written to %s (red = flute note spans)" % png)


if __name__ == "__main__":
    main()
