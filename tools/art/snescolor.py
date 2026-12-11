#!/usr/bin/env python3
"""Shared color helpers for the Pocket Botanica art pipeline.

One palette convention everywhere:

  * Master palette: tools/art/master_palette.json — the house palette.
    Every committed asset color must be a member (BG and OBJ alike).
  * All master entries are 5-bit grid colors: each channel is
    round(k * 255 / 31), k in 0..31, so a palette word survives the
    8->5 bit converter conversion exactly once, and validate_art.py can
    compare hexes without an epsilon.
  * Index 0 of every asset PNG palette is the dummy color #FF00FF
    (BG: never referenced; OBJ: the transparent slot). It is deliberately
    absent from the master palette so it can never be snapped to.

Color distance is OKLab (perceptual, cheap, no dependencies beyond numpy).
"""
import json
import os

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
MASTER_PATH = os.path.join(HERE, "master_palette.json")
OBJ_PATH = os.path.join(HERE, "obj_palette.json")

DUMMY = (255, 0, 255)          # index-0 reserved color; never a real color
LEVELS_5BIT = [round(k * 255 / 31) for k in range(32)]


def load_palette_json(path):
    """Load master/obj palette JSON. Returns list of dicts
    (name/family/hex/rgb)."""
    doc = json.load(open(path))
    colors = doc["colors"] if isinstance(doc, dict) else doc
    for c in colors:
        c["rgb"] = tuple(c["rgb"])
    return colors


def load_master(path=MASTER_PATH):
    return load_palette_json(path)


def is_5bit_grid(rgb):
    return all(v in LEVELS_5BIT for v in rgb)


def snap_to_5bit_grid(rgb):
    return tuple(min(LEVELS_5BIT, key=lambda lv: abs(lv - v)) for v in rgb)


def palette_rgb(colors):
    return np.array([c["rgb"] for c in colors], dtype=np.float64)


def srgb_to_linear(a):
    a = np.asarray(a, dtype=np.float64)
    return np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)


def rgb_to_oklab(rgb):
    """rgb: (..., 3) floats in 0..1 -> OKLab (..., 3)."""
    lin = srgb_to_linear(rgb)
    l = 0.4122214708 * lin[..., 0] + 0.5363325363 * lin[..., 1] + 0.0514459929 * lin[..., 2]
    m = 0.2119034982 * lin[..., 0] + 0.6806995451 * lin[..., 1] + 0.1073969566 * lin[..., 2]
    s = 0.0883024619 * lin[..., 0] + 0.2817188376 * lin[..., 1] + 0.6299787005 * lin[..., 2]
    l, m, s = np.cbrt(l), np.cbrt(m), np.cbrt(s)
    return np.stack([
        0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
        1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
        0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s,
    ], axis=-1)


def oklab_distances(px01, pal01):
    """Squared OKLab distance matrix (N, K) for pixels x palette entries.

    Both args are (..., 3) sRGB floats in 0..1. Callers comparing "same
    color" should use dist2 < ~1e-4 (jnd is roughly 2e-4 at sqrt scale 0.014).
    """
    lo = rgb_to_oklab(px01.reshape(-1, 3))
    po = rgb_to_oklab(pal01)
    d = lo[:, None, :] - po[None, :, :]
    return (d * d).sum(axis=2)


def image_pixels01(img):
    """PIL RGB image -> (H, W, 3) floats 0..1."""
    return np.asarray(img, dtype=np.float64) / 255.0


def resize_lanczos(img, size):
    return img.convert("RGB").resize(size, Image.LANCZOS)


def save_indexed(path, idx, palette16):
    """Save HxW uint8 index array as a P-mode PNG with an exact 16-color
    palette (list of 16 (r, g, b))."""
    h, w = idx.shape
    im = Image.fromarray(idx.astype(np.uint8).reshape(h, w), mode="P")
    flat = [c for rgb in palette16 for c in rgb] + [0] * (768 - 48)
    im.putpalette(flat)
    im.save(path)
