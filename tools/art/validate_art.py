#!/usr/bin/env python3
"""Quality gate for every art asset before it may enter game/res/.

Checks (background mode, default):
  * P-mode PNG, exactly 256x224 (or --size), width/height multiple of 8;
  * palette entry 0 is the #FF00FF dummy and NO pixel references it
    (mode-1 BG index 0 is the transparent color — the E1 black-hole bug);
  * every palette color actually used is a master-palette member (exact
    RGB; master is 5-bit gridded so no epsilon is needed);
  * <= 15 visible colors;
  * unique 8x8 tile count <= --max-tiles (default 896 = the shared 32 KB
    VRAM window at 4bpp);
  * with --source: perceptual fidelity vs the source art (OKLab delta-E,
    mean/p95/max), failing above --max-delta-mean / --max-delta-p95.

Sprite mode (--mode obj) additionally: expects 16x16 (or --size), checks
membership in the OBJ palette, and treats index 0 as transparent
(usage expected, not an error).

Exit code 0 = PASS, 1 = FAIL. Reads stdout is a report for humans and
agents alike.

Usage:
  validate_art.py ASSET.png [--mode bg|obj] [--source SRC.png]
      [--size W H] [--max-tiles 896] [--master PATH] [--obj-palette PATH]
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snescolor as sc


def png_palette(im):
    raw = im.getpalette() or []
    n = (len(raw) + 2) // 3
    return [tuple(raw[i * 3:i * 3 + 3]) for i in range(n)]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("asset")
    ap.add_argument("--mode", choices=("bg", "obj"), default="bg")
    ap.add_argument("--source", help="source art to compare delta-E against")
    ap.add_argument("--size", nargs=2, type=int, metavar=("W", "H"))
    ap.add_argument("--master", default=sc.MASTER_PATH)
    ap.add_argument("--obj-palette", default=sc.OBJ_PATH)
    ap.add_argument("--max-tiles", type=int, default=896)
    ap.add_argument("--max-delta-mean", type=float, default=0.06)
    ap.add_argument("--max-delta-p95", type=float, default=0.12)
    a = ap.parse_args()

    fails, notes = [], []
    im = Image.open(a.asset)
    idx = np.asarray(im.convert("P", palette=Image.IMAGES, dither=Image.NONE)) \
        if im.mode != "P" else np.asarray(im)

    if not a.size:
        a.size = [16, 16] if a.mode == "obj" else [256, 224]
    exp_size = tuple(a.size)
    if im.mode != "P":
        fails.append(f"mode: {im.mode}, must be P (palette-locked)")
    if im.size != tuple(exp_size):
        fails.append(f"size: {im.size}, expected {tuple(exp_size)}")
    if im.width % 8 or im.height % 8:
        fails.append(f"size {im.size} not a multiple of 8")

    pal = png_palette(im)
    usage = np.bincount(idx.reshape(-1), minlength=16)
    used = [i for i in range(len(usage)) if usage[i]]

    if not pal or pal[0] != tuple(sc.DUMMY):
        fails.append(f"palette[0] is {pal[:1]}, must be the dummy {sc.DUMMY}")
    off_grid = [c for c in pal[1:16] if c and c != (0, 0, 0)
                and not sc.is_5bit_grid(c)]
    if off_grid:
        fails.append(f"palette colors off the 5-bit grid: {off_grid}")

    ref_path = a.obj_palette if a.mode == "obj" else a.master
    ref = sc.load_palette_json(ref_path)
    ref_rgbs = {c["rgb"]: c["name"] for c in ref}
    bad = sorted({pal[i] for i in used if i >= 1} - set(ref_rgbs))
    if bad:
        fails.append(f"colors outside the reference palette: {bad}")

    visible = [i for i in used if i >= 1]
    if len(visible) > 15:
        fails.append(f"{len(visible)} visible colors, max 15")
    if a.mode == "bg" and usage[0]:
        fails.append(f"{int(usage[0])} pixels use index 0 (BG transparency slot)")

    if im.mode == "P" and im.width % 8 == 0 and im.height % 8 == 0:
        tiles = {idx[y:y + 8, x:x + 8].tobytes()
                 for y in range(0, im.height, 8) for x in range(0, im.width, 8)}
        notes.append(f"unique 8x8 tiles: {len(tiles)} / {a.max_tiles}")
        if len(tiles) > a.max_tiles:
            fails.append(f"tile budget: {len(tiles)} > {a.max_tiles}")

    if a.source and im.mode == "P":
        src = sc.resize_lanczos(Image.open(a.source), im.size)
        pal16 = np.array((pal + [(0, 0, 0)] * 16)[:256], dtype=np.float64) / 255.0
        q = pal16[idx]                                     # quantized colors
        # direct per-pixel OKLab distance src vs quantized
        ds = sc.rgb_to_oklab(sc.image_pixels01(src).reshape(-1, 3)) \
            - sc.rgb_to_oklab(q.reshape(-1, 3))
        de = np.sqrt((ds * ds).sum(axis=1))
        if a.mode == "obj":
            de = de[idx.reshape(-1) > 0]                   # skip transparent
        mean, p95, mx = de.mean(), np.percentile(de, 95), de.max()
        notes.append(f"deltaE vs source (mean/p95/max): "
                     f"{mean:.4f}/{p95:.4f}/{mx:.4f}")
        if a.mode == "obj":
            notes.append("note: obj deltaE is informational (soft 512px source "
                         "vs 16px sprite); the gate is OBJ-palette membership "
                         "+ preview review")
        else:
            if mean > a.max_delta_mean:
                fails.append(f"deltaE mean {mean:.4f} > {a.max_delta_mean}")
            if p95 > a.max_delta_p95:
                fails.append(f"deltaE p95 {p95:.4f} > {a.max_delta_p95}")

    names = sorted({ref_rgbs.get(pal[i], f"#{pal[i][0]:02X}{pal[i][1]:02X}{pal[i][2]:02X}")
                    for i in visible})
    notes.append(f"colors ({len(visible)}/15): {', '.join(names)}")

    for n in notes:
        print(f"  {n}")
    if fails:
        for f in fails:
            print(f"FAIL {f}")
        sys.exit(1)
    print(f"PASS {a.asset}")


if __name__ == "__main__":
    main()
