#!/usr/bin/env python3
"""Build the Goodnight banner sheet (sleep screen).

Programmatic, like the Clear Cut banner: fixed text that must stay
legible. Night-sky theme: a deep-indigo plank with a crescent moon,
stars and drifting Z's, cream-to-gold letters with an ink outline and
water extrusion. The cabin art stays behind it on BG2.

Output: game/res/goodnight_banner.png - a 128x128 sheet of 64 16x16
sprites. Banner tile t (row-major over the 256x64 banner canvas,
16 cols x 4 rows) is sheet sprite t (row-major over 8 cols x 8 rows),
so the C side draws sprite t at banner position (t%16, t/16).

Run from any directory: python3 tools/art/build_goodnight_banner.py
The validate_art.py --mode obj gate runs before the sheet is written.
"""
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(ROOT, "game", "res", "goodnight_banner.png")
PALETTE = os.path.join(HERE, "goodnight_palette.json")

# 5x7 pixel font, only the glyphs the banner needs.
FONT = {
    "A": ("01110", "10001", "10001", "11111", "10001", "10001", "10001"),
    "D": ("11110", "10001", "10001", "10001", "10001", "10001", "11110"),
    "E": ("11111", "10000", "10000", "11110", "10000", "10000", "11111"),
    "G": ("01110", "10001", "10000", "10111", "10001", "10001", "01110"),
    "H": ("10001", "10001", "10001", "11111", "10001", "10001", "10001"),
    "I": ("01110", "00100", "00100", "00100", "00100", "00100", "01110"),
    "M": ("10001", "11011", "10101", "10101", "10001", "10001", "10001"),
    "N": ("10001", "11001", "10101", "10011", "10001", "10001", "10001"),
    "O": ("01110", "10001", "10001", "10001", "10001", "10001", "01110"),
    "R": ("11110", "10001", "10001", "11110", "10100", "10010", "10001"),
    "S": ("01111", "10000", "10000", "01110", "00001", "00001", "11110"),
    "T": ("11111", "00100", "00100", "00100", "00100", "00100", "00100"),
    "W": ("10001", "10001", "10001", "10101", "10101", "01010", "01010"),
    "Z": ("11111", "00001", "00010", "00100", "01000", "10000", "11111"),
    " ": ("00000",) * 7,
}

SCALE = 3          # 5x7 glyph -> 15x21
ADVANCE = 17       # 15 px glyph + 2 px gap
EXTRUDE = 3        # down-right extrusion in water
BANNER_W, BANNER_H = 256, 64


def idx(name):
    """Palette index of a color name (0 = dummy/transparent)."""
    for i, c in enumerate(json.load(open(PALETTE))["colors"]):
        if c["name"] == name:
            return i
    raise KeyError(name)


def main():
    pal = json.load(open(PALETTE))["colors"]
    flat = []
    for c in pal:
        flat += list(c["rgb"])
    flat += [0] * (768 - len(flat))

    canvas = np.zeros((BANNER_H, BANNER_W), dtype=np.uint8)  # 0 = transparent

    # --- indigo night-sky plank -------------------------------------------
    canvas[4:61, 6:250] = idx("water_deep")
    canvas[4, 6:250] = idx("water")          # moonlit top edge
    canvas[60, 6:250] = idx("ink")           # shaded bottom edge
    canvas[5:60, 6] = idx("ink")
    canvas[5:60, 249] = idx("ink")
    for x in (38, 70, 102, 134, 166, 198, 230):  # plank seams
        canvas[5:60, x] = idx("water")

    def sparkle(cx, cy, r=4):
        for k in range(1, r + 1):
            canvas[cy - k, cx] = idx("cream")
            canvas[cy + k, cx] = idx("cream")
            canvas[cy, cx - k] = idx("cream")
            canvas[cy, cx + k] = idx("cream")
        canvas[cy - 2, cx - 2] = idx("gold")
        canvas[cy - 2, cx + 2] = idx("gold")
        canvas[cy + 2, cx - 2] = idx("gold")
        canvas[cy + 2, cx + 2] = idx("gold")
        canvas[cy, cx] = idx("gold")

    def star(cx, cy, col="cream"):
        canvas[cy - 1, cx] = idx(col)
        canvas[cy + 1, cx] = idx(col)
        canvas[cy, cx - 1] = idx(col)
        canvas[cy, cx + 1] = idx(col)
        canvas[cy, cx] = idx("gold")

    # --- crescent moon (left margin, clear of the text columns) -----------
    for dy in range(-7, 8):
        for dx in range(-7, 8):
            if dx * dx + dy * dy <= 49:
                canvas[32 + dy, 17 + dx] = idx("gold")
    for dy in range(-6, 7):
        for dx in range(-6, 7):
            if (dx - 3) ** 2 + (dy - 2) ** 2 <= 36:
                canvas[32 + dy, 17 + dx] = idx("water_deep")

    sparkle(17, 13)
    sparkle(239, 13)
    sparkle(239, 51)
    star(48, 12)
    star(210, 12, "sage")
    star(48, 52, "pink")
    star(210, 52)
    star(128, 12)
    star(128, 52, "sage")

    # --- small Z's drifting up from the moon ------------------------------
    def draw_z(ox, oy, scale, col):
        for gy, row in enumerate(FONT["Z"]):
            for gx, bit in enumerate(row):
                if bit == "1":
                    canvas[oy + gy * scale:oy + (gy + 1) * scale,
                           ox + gx * scale:ox + (gx + 1) * scale] = idx(col)

    draw_z(28, 8, 2, "cream")
    draw_z(36, 4, 1, "gold")
    draw_z(222, 8, 2, "cream")

    # --- extruded letters --------------------------------------------------
    def draw_letter(ch, ox, oy):
        mask = np.zeros((7 * SCALE, 5 * SCALE), dtype=bool)
        for gy, row in enumerate(FONT[ch]):
            for gx, bit in enumerate(row):
                if bit == "1":
                    mask[gy * SCALE:(gy + 1) * SCALE,
                         gx * SCALE:(gx + 1) * SCALE] = True
        h, w = mask.shape
        union = np.zeros((h + EXTRUDE, w + EXTRUDE), dtype=bool)
        union[:h, :w] |= mask
        union[EXTRUDE:, EXTRUDE:] |= mask
        dil = union.copy()
        dil[1:, :] |= union[:-1, :]
        dil[:-1, :] |= union[1:, :]
        dil[:, 1:] |= union[:, :-1]
        dil[:, :-1] |= union[:, 1:]
        region = canvas[oy:oy + h + EXTRUDE, ox:ox + w + EXTRUDE]
        region[dil & ~union] = idx("ink")
        region[EXTRUDE:, EXTRUDE:][mask] = idx("water")  # extrusion
        # face: moonlit cream top row, then gold -> gold_dk -> water
        for y in range(h):
            if y == 0:
                col = idx("cream")
            elif y < 7:
                col = idx("gold")
            elif y < 13:
                col = idx("gold_dk")
            else:
                col = idx("water")
            region[y, :w][mask[y]] = col
        canvas[oy:oy + h + EXTRUDE, ox:ox + w + EXTRUDE] = region

    def draw_line(text, y):
        x = (BANNER_W - (len(text) * ADVANCE - 2)) // 2
        for ch in text:
            draw_letter(ch, x, y)
            x += ADVANCE

    draw_line("GOODNIGHT", 6)
    draw_line("SWEET DREAMS", 33)

    # --- pack into a 128x128 sheet: banner tile t -> sheet sprite t --------
    sheet = Image.new("P", (128, 128), 0)
    sheet.putpalette(flat)
    for t in range(64):
        tile = Image.fromarray(canvas[(t // 16) * 16:(t // 16 + 1) * 16,
                                      (t % 16) * 16:(t % 16 + 1) * 16],
                               mode="P")
        tile.putpalette(flat)
        sheet.paste(tile, ((t % 8) * 16, (t // 8) * 16))

    # Gate before writing: fail here and game/res/ stays untouched.
    tmp = os.path.join(os.path.dirname(OUT), ".goodnight_banner_tmp.png")
    sheet.save(tmp)
    r = subprocess.run(
        [sys.executable, os.path.join(HERE, "validate_art.py"), tmp,
         "--mode", "obj", "--size", "128", "128",
         "--obj-palette", PALETTE], capture_output=True, text=True)
    print(r.stdout, end="")
    if r.returncode != 0:
        os.unlink(tmp)
        raise SystemExit("validate_art FAILED; not writing %s" % OUT)
    os.replace(tmp, OUT)
    print("wrote %s (64 sprites, 128x128)" % OUT)


if __name__ == "__main__":
    main()
