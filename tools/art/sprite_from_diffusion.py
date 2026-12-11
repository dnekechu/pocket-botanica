#!/usr/bin/env python3
"""Turn a diffusion sprite (512x512 on a flat background) into a 16x16
SNES OBJ sprite PNG on the OBJ palette.

Standard sprite source: Qwen-Image generation on a flat #FF00FF field
(the reserved dummy color, deliberately absent from the master palette,
so background keying never eats sprite colors).

Steps:
  1. key out the background (OKLab distance to the background color);
  2. fill keyed pixels with the median sprite color (prevents halo bleed
     when downscaling), crop to the bounding box;
  3. pixelize to --pixelize (default 64, LANCZOS) and snap to the OBJ
     palette — this is the human-review stage;
  4. box-downscale to --size (default 16) and re-snap (idempotent on a
     palette-locked image); background alpha thresholded;
  5. save P-mode PNG: index 0 = #FF00FF = OBJ transparent, 1..15 = OBJ
     palette; plus a nearest-neighbor preview PNG for eyeballing.

Usage:
  sprite_from_diffusion.py SOURCE OUT [--size 16] [--bg auto|#RRGGBB]
      [--palette tools/art/obj_palette.json] [--anchor bottom|center]
      [--preview-scale 8] [--no-preview]
"""
import argparse
import os
import sys

import numpy as np
from PIL import Image, ImageFilter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snescolor as sc


def hex_rgb(s):
    s = s.lstrip("#")
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))


def bg_color(img_rgb, spec):
    if spec != "auto":
        return hex_rgb(spec)
    a = np.asarray(img_rgb)
    h, w = a.shape[:2]
    corners = [a[y, x] for y in (2, h - 3) for x in (2, w - 3)]
    # majority corner color
    uniq, counts = np.unique(np.stack(corners), axis=0, return_counts=True)
    return tuple(int(v) for v in uniq[counts.argmax()])


def snap_to_palette(img_rgb, pal01):
    """RGB image -> RGB image with every pixel replaced by its nearest
    palette color (OKLab)."""
    px = sc.image_pixels01(img_rgb)
    flat = px.reshape(-1, 3)
    d2 = sc.oklab_distances(flat, pal01)
    idx = d2.argmin(axis=1)
    out = (pal01[idx] * 255).round().astype(np.uint8)
    return Image.fromarray(out.reshape(*px.shape[:2], 3), "RGB"), idx


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("source")
    ap.add_argument("out")
    ap.add_argument("--size", type=int, default=16)
    ap.add_argument("--bg", default="auto", help="auto | #RRGGBB")
    ap.add_argument("--bg-tol", type=float, default=0.12,
                    help="OKLab distance threshold for background keying")
    ap.add_argument("--palette", default=sc.OBJ_PATH)
    ap.add_argument("--pixelize", type=int, default=64,
                    help="intermediate pixel-art stage, 0 = straight to --size")
    ap.add_argument("--erode", type=int, default=3,
                    help="MinFilter diameter (px) to eat the background "
                         "fringe from soft edges; 0/1 = off")
    ap.add_argument("--anchor", choices=("bottom", "center"), default="bottom")
    ap.add_argument("--alpha-threshold", type=float, default=0.5)
    ap.add_argument("--preview-scale", type=int, default=8)
    ap.add_argument("--no-preview", action="store_true")
    a = ap.parse_args()

    pal = sc.load_palette_json(a.palette)
    if len(pal) > 15:
        raise SystemExit(f"OBJ palette has {len(pal)} colors; max is 15 + dummy")
    pal01 = sc.palette_rgb(pal) / 255.0

    src = Image.open(a.source)
    rgb = src.convert("RGB")
    bg = bg_color(rgb, a.bg)
    bg01 = np.array(bg, dtype=np.float64) / 255.0

    # 1. key the background
    # oklab_distances returns SQUARED distance; --bg-tol is in OKLab JND,
    # so take sqrt before comparing (a squared-vs-linear mixup keyed out
    # brown trunks as "background", 2026-12-11 forest sprite incident).
    dbg = np.sqrt(sc.oklab_distances(sc.image_pixels01(rgb), bg01[None, :])[:, 0])
    mask = dbg.reshape(rgb.size[1], rgb.size[0]) > a.bg_tol
    alpha = Image.fromarray((mask * 255).astype(np.uint8), "L")
    if mask.sum() < 0.001 * mask.size:
        raise SystemExit("nothing left after background keying — check --bg/--bg-tol")
    if a.erode >= 3:      # eat the background-color fringe soft edges pick up
        alpha = alpha.filter(ImageFilter.MinFilter(a.erode))
        mask = np.asarray(alpha) > 127
    med = np.median(np.asarray(rgb)[mask], axis=0).round().astype(np.uint8)
    filled = np.asarray(rgb).copy()
    filled[~mask] = med
    rgb = Image.fromarray(filled, "RGB")

    # 2. crop to content
    ys, xs = np.where(mask)
    box = (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1)
    rgb = rgb.crop(box)
    alpha = alpha.crop(box)

    # 3. pixelize + snap (human-review stage), then box-downscale + re-snap
    stage = a.pixelize if a.pixelize else a.size
    fit = stage / max(rgb.size)
    stage_img = rgb.resize((max(1, round(rgb.width * fit)),
                            max(1, round(rgb.height * fit))), Image.LANCZOS)
    stage_img, _ = snap_to_palette(stage_img, pal01)
    fit2 = a.size / max(stage_img.size)
    small = stage_img.resize((max(1, round(stage_img.width * fit2)),
                              max(1, round(stage_img.height * fit2))), Image.BOX)
    small, sidx = snap_to_palette(small, pal01)

    # 4. alpha, anchored paste onto a size x size canvas
    afit = a.size / max(alpha.size)
    small_alpha = alpha.resize(small.size, Image.BOX)
    amask = np.asarray(small_alpha) / 255.0 > a.alpha_threshold
    if not amask.any():
        raise SystemExit("sprite fully transparent after downscale — check --bg")
    canvas = Image.new("RGB", (a.size, a.size), sc.DUMMY)
    off = ((a.size - small.width) // 2,
           a.size - small.height if a.anchor == "bottom" else (a.size - small.height) // 2)
    canvas.paste(small, off)
    amask_full = np.zeros((a.size, a.size), bool)
    amask_full[off[1]:off[1] + small.height, off[0]:off[0] + small.width] = amask

    # 5. indices: 0 = dummy/transparent, 1..15 = palette
    d2 = sc.oklab_distances(sc.image_pixels01(canvas), pal01)
    idx = np.where(amask_full.reshape(-1), d2.argmin(axis=1) + 1, 0).astype(np.uint8)
    pal16 = [sc.DUMMY] + [c["rgb"] for c in pal]
    sc.save_indexed(a.out, idx.reshape(a.size, a.size), pal16)

    usage = np.bincount(idx.reshape(-1), minlength=16)
    used = [pal[i - 1]["name"] for i in range(1, 16) if usage[i]]
    opaque = int(amask_full.sum())
    print(f"{a.out}: {a.size}x{a.size} bg={'#%02X%02X%02X' % bg} "
          f"coverage={opaque / (a.size * a.size):.0%} "
          f"colors_used={len(used)} [{', '.join(used)}]")

    if not a.no_preview and a.preview_scale > 1:
        prev = Image.fromarray(idx.reshape(a.size, a.size), "P").resize(
            (a.size * a.preview_scale,) * 2, Image.NEAREST)
        prev.putpalette([c for rgbv in pal16 for c in rgbv] + [0] * 720)
        ppath = os.path.splitext(a.out)[0] + ".preview.png"
        prev.save(ppath)
        print(f"preview: {ppath}")


if __name__ == "__main__":
    main()
