#!/usr/bin/env python3
"""Quantize a background source onto the master palette (BG standard).

This replaces ad-hoc prepare_art.py runs for new background/title art:
instead of shipping a free median-cut palette per asset (which wanders
between scenes and drifts toward gray on soft gradients -- PROGRESS.md
E3), the 15 visible colors are constrained to
tools/art/master_palette.json:

  1. median cut finds which colors the art actually uses (it is good at
     finding structure, bad at choosing pleasant colors);
  2. each median-cut color snaps to its nearest master color (deduped,
     largest cluster wins the slot); colors given with --pin are taken
     first, unconditionally (identity colors that cover too small an
     area to form a median-cut cluster, e.g. porcelain cobalt);
  3. remaining slots backfill greedily with the master colors that cut
     mean OKLab error the most;
  4. deterministic hill-climb refinement: swap one slot at a time (slot
     order, master order) while mean OKLab error strictly decreases;
     pinned slots are never swapped. Refinement only ever replaces a
     slot with another master color, so the palette stays on-grid and
     the result cannot drift off the house palette;
  5. pixels get nearest-color assignment among the chosen colors.

Pure greedy "minimize mean error" selection over the master was tried
first and rejected: it optimizes average pixels, drops small-but-
important regions (tree greens) and overshoots pastels into saturated
neighbors. Median-cut discovery keeps scene structure; master snapping
gives cross-location consistency, saturation discipline and 5-bit-grid
exactness; the selection is deterministic (no seed, no knobs).

Steps: LANCZOS resize to the engine size (256x224) -> select 15 master
colors as above -> index 0 = #FF00FF dummy (mode-1 BG transparency slot,
never referenced). Output is a P-mode PNG ready for gfx4snes.

Usage:
  prepare_master.py SOURCE OUT [--size W H] [--master PATH] [--colors 15]
                          [--pin NAME ...]
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snescolor as sc


def select_colors(img, master01, n, px_flat, pinned=()):
    """Master-constrained palette discovery (see module docstring).
    `pinned` = master indices that must be in the result.
    Returns indices into master01."""
    q = img.quantize(colors=n, method=Image.MEDIANCUT)
    qidx = np.asarray(q)
    mc = np.array([tuple(q.getpalette()[i * 3:i * 3 + 3])
                   for i in range(n)], dtype=np.float64) / 255.0
    counts = np.bincount(qidx.ravel(), minlength=n)

    snap = sc.oklab_distances(mc, master01).argmin(axis=1)
    chosen, seen = [], set()
    for c in pinned:                                # identity colors first
        if c not in seen:
            seen.add(c)
            chosen.append(c)
    for i in np.argsort(-counts):                   # biggest clusters first
        c = int(snap[i])
        if c not in seen and len(chosen) < n:
            seen.add(c)
            chosen.append(c)

    d2 = sc.oklab_distances(px_flat, master01)
    best = d2[:, chosen].min(axis=1)
    while len(chosen) < n:                          # greedy backfill
        gain = np.clip(best[:, None] - d2, 0.0, None).sum(axis=0)
        gain[chosen] = -1.0
        pick = int(gain.argmax())
        if gain[pick] <= 0:
            break
        chosen.append(pick)
        best = np.minimum(best, d2[:, pick])

    # deterministic hill-climb refinement (docstring step 4)
    def mean_err(ch):
        return float(np.sqrt(d2[:, ch].min(axis=1)).mean())

    cur = mean_err(chosen)
    improved = True
    while improved:
        improved = False
        for slot in range(len(chosen)):
            if chosen[slot] in pinned:
                continue
            for c in range(master01.shape[0]):
                if c in chosen:
                    continue
                trial = chosen[:slot] + [c] + chosen[slot + 1:]
                e = mean_err(trial)
                if e < cur - 1e-9:
                    cur = e
                    chosen = trial
                    improved = True
    return chosen, d2


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("source")
    ap.add_argument("out")
    ap.add_argument("--size", nargs=2, type=int, metavar=("W", "H"),
                    default=[256, 224])
    ap.add_argument("--master", default=sc.MASTER_PATH)
    ap.add_argument("--colors", type=int, default=15,
                    help="visible colors (SNES max is 15 + dummy index 0)")
    ap.add_argument("--pin", action="append", default=[], metavar="NAME",
                    help="master color name that must appear in the result "
                         "(repeatable; for identity colors too small to "
                         "form a median-cut cluster)")
    a = ap.parse_args()

    master = sc.load_palette_json(a.master)
    off = [c["name"] for c in master if not sc.is_5bit_grid(c["rgb"])]
    if off:
        print(f"WARNING: master colors off the 5-bit grid: {off}",
              file=sys.stderr)

    img = sc.resize_lanczos(Image.open(a.source), tuple(a.size))
    px = sc.image_pixels01(img)
    h, w = px.shape[:2]
    flat = px.reshape(-1, 3)

    master01 = sc.palette_rgb(master) / 255.0
    names = [c["name"] for c in master]
    pinned = []
    for nm in a.pin:
        if nm not in names:
            raise SystemExit(f"prepare_master: unknown master color {nm!r}")
        i = names.index(nm)
        if i not in pinned:
            pinned.append(i)
    chosen, d2 = select_colors(img, master01, a.colors, flat, pinned)
    sub = d2[:, chosen]
    idx = sub.argmin(axis=1)
    err = np.sqrt(sub.min(axis=1))                      # OKLab distance

    out_idx = (idx + 1).reshape(h, w).astype(np.uint8)
    pal16 = [sc.DUMMY] + [master[c]["rgb"] for c in chosen]
    sc.save_indexed(a.out, out_idx, pal16)

    usage = np.bincount(out_idx.reshape(-1), minlength=16)
    assert usage[0] == 0, "dummy slot leaked into art indices"
    names = ", ".join(master[c]["name"] for c in chosen)
    print(f"{a.out}: size={w}x{h} colors_used={int((usage[1:] > 0).sum())} "
          f"deltaE(mean/p95/max)="
          f"{err.mean():.4f}/{np.percentile(err, 95):.4f}/{err.max():.4f}")
    print(f"  palette: {names}")


if __name__ == "__main__":
    main()
