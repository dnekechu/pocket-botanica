#!/usr/bin/env python3
"""Prepare source artwork for the SNES BG pipeline (game/res/*.png).

Steps per asset:
  1. resize to the SNES screen size (LANCZOS) when the source is hi-res;
     a 4:3 source maps directly onto 256x224 and reads correct on a 4:3
     display (no crop, no letterbox);
  2. pre-enhance saturation (ImageEnhance.Color, default x1.35): median-cut
     quantization was measured pulling mean saturation 0.46 -> 0.33 on the
     title art (cluster averages drift toward gray on soft-gradient art),
     so the source is boosted to compensate end-to-end;
  3. quantize to 15 visible colors (median cut), then stretch the resulting
     palette away from gray (--pal-sat) and lift it slightly (--pal-val):
     median cut spends slots on muddy mid-tone averages of big soft regions,
     which read as "dull" next to v0.5's punchy discrete colors even at equal
     mean saturation; stretching the palette entries and reassigning pixels
     to their nearest stretched color restores the accent punch. Floyd-
     Steinberg dithering was prototyped and rejected (--dither exists, off by
     default): Pillow's own quantize()/convert() dither kwarg is a silent
     no-op in 10.2, and the hand-rolled FS fallback measures 48% of pixels
     changed (tiles 784 -> 813) but reads as speckle noise on the textured/
     dark regions with no visible banding for it to remove;
  4. reserve palette index 0 for an unused dummy color. In SNES mode 1
     palette entry 0 is the transparent color for BGs, so no visible pixel
     may reference it -- using index 0 as a real color was the old title's
     "corrupted pixels, upper left" (black backdrop holes). Art indices are
     shifted +1 so the 15 quantized colors land in slots 1..15.

gfx4snes then consumes the P-mode PNG as-is (verified: its .pal output is
bit-exact vs the input palette at 5-bit precision).

Color policy (2026-12-11): the user designated artwork_source/ as the ground
truth for artwork colors, so the c9bf506 "vibrancy pass" (sat 1.35 + palette
HSV stretch 1.25/1.25) is reverted and the knobs default to neutral 1.0 --
faithful 15-color quantization, nothing else. The knobs remain for future
experiments; see tools/art/PROGRESS.md E10.

Usage: prepare_art.py SOURCE OUT [--size W H] [--sat S] [--dither]
"""
import argparse
import colorsys

import numpy as np
from PIL import Image, ImageEnhance

DUMMY = [255, 0, 255]          # never referenced by any art pixel


def stretch_palette(pal, pal_sat, pal_val):
    """Push each palette color away from gray and lift its value.

    Median-cut palettes on soft-gradient art land on muddy mid-tone
    averages; stretching saturation/value here (then reassigning pixels to
    the nearest stretched color) restores the accent punch."""
    out = []
    for r, g, b in pal:
        h, s, v = colorsys.rgb_to_hsv(r / 255.0, g / 255.0, b / 255.0)
        s = min(1.0, s * pal_sat)
        v = min(1.0, v * pal_val)
        rr, gg, bb = colorsys.hsv_to_rgb(h, s, v)
        out.append((round(rr * 255), round(gg * 255), round(bb * 255)))
    return out


def fs_dither(img, pal_list):
    """Floyd-Steinberg error diffusion of an RGB image onto pal_list (K x 3).

    Returns a (H, W) uint8 array of palette indices 0..K-1. Kept for
    reference; not used by default (see module docstring)."""
    arr = np.asarray(img, dtype=np.float32)
    h, w, _ = arr.shape
    pal = np.asarray(pal_list, dtype=np.float32)
    buf = arr.copy()
    out = np.empty((h, w), dtype=np.uint8)
    for y in range(h):
        for x in range(w):
            px = buf[y, x]
            d = pal - px
            ci = int(((d * d).sum(axis=1)).argmin())
            out[y, x] = ci
            err = px - pal[ci]
            if x + 1 < w:
                buf[y, x + 1] += err * 0.4375          # 7/16
            if y + 1 < h:
                if x > 0:
                    buf[y + 1, x - 1] += err * 0.1875  # 3/16
                buf[y + 1, x] += err * 0.3125          # 5/16
                if x + 1 < w:
                    buf[y + 1, x + 1] += err * 0.0625  # 1/16
    return out


def prepare(src_path, out_path, size=None, sat=1.0, dither=False,
            pal_sat=1.0, pal_val=1.0):
    img = Image.open(src_path).convert('RGB')
    if size:
        img = img.resize(size, Image.LANCZOS)
    if sat != 1.0:
        img = ImageEnhance.Color(img).enhance(sat)
    q = img.quantize(colors=15, method=Image.MEDIANCUT)
    pal15 = [tuple(q.getpalette()[i * 3:i * 3 + 3]) for i in range(15)]
    if dither:
        idx = fs_dither(img, pal15).astype(int) + 1
    else:
        # stretch the palette, then reassign every pixel to its nearest
        # stretched color (vectorized nearest-color lookup)
        pal15 = stretch_palette(pal15, pal_sat, pal_val)
        px = np.asarray(img, dtype=np.float32).reshape(-1, 3)
        pal = np.asarray(pal15, dtype=np.float32)
        dist = ((px[:, None, :] - pal[None, :, :]) ** 2).sum(axis=2)
        idx = dist.argmin(axis=1).astype(int) + 1      # 1..15 visible
    im = Image.fromarray(idx.astype(np.uint8).reshape(img.size[1], img.size[0]),
                         mode='P')
    im.putpalette(DUMMY + [c for t in pal15 for c in t])
    im.save(out_path)
    usage = np.bincount(idx.reshape(-1), minlength=16)
    assert usage[0] == 0, "dummy slot leaked into art indices"
    print(f"{out_path}: size={img.size} sat={sat} pal_sat={pal_sat} "
          f"pal_val={pal_val} dither={dither} "
          f"colors_used={int((usage[1:] > 0).sum())}")


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description="prepare SNES BG art")
    ap.add_argument('source')
    ap.add_argument('out')
    ap.add_argument('--size', nargs=2, type=int, metavar=('W', 'H'))
    ap.add_argument('--sat', type=float, default=1.0)
    ap.add_argument("--pal-sat", type=float, default=1.0)
    ap.add_argument("--pal-val", type=float, default=1.0)
    ap.add_argument('--dither', action='store_true',
                    help='Floyd-Steinberg dither (prototyped, off by default)')
    a = ap.parse_args()
    prepare(a.source, a.out, tuple(a.size) if a.size else None, a.sat,
            a.dither, a.pal_sat, a.pal_val)