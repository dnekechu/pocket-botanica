#!/usr/bin/env python3
"""Build the Clear Cut / You Win banner sheet (ISSUES #37).

Programmatic, not diffusion: the message is fixed text and must stay
legible, and the dew count stays on the text layer. Forestry theme:
extruded gold-to-orange letters with an ink outline on a wooden sign
plank, accented with leaves, sparkles and dew drops.

Output: game/res/clearcut_banner.png - a 128x128 sheet of 64 16x16
sprites. Banner tile t (row-major over the 256x64 banner canvas,
16 cols x 4 rows) is sheet sprite t (row-major over 8 cols x 8 rows),
so the C side draws sprite t at banner position (t%16, t/16).

Run from any directory: python3 tools/art/build_clearcut_banner.py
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
OUT = os.path.join(ROOT, "game", "res", "clearcut_banner.png")
PALETTE = os.path.join(HERE, "clearcut_palette.json")

# 5x7 pixel font, only the glyphs the banner needs.
FONT = {
    "A": ("01110", "10001", "10001", "11111", "10001", "10001", "10001"),
    "C": ("01110", "10001", "10000", "10000", "10000", "10001", "01110"),
    "E": ("11111", "10000", "10000", "11110", "10000", "10000", "11111"),
    "I": ("01110", "00100", "00100", "00100", "00100", "00100", "01110"),
    "L": ("10000", "10000", "10000", "10000", "10000", "10000", "11111"),
    "N": ("10001", "11001", "10101", "10011", "10001", "10001", "10001"),
    "O": ("01110", "10001", "10001", "10001", "10001", "10001", "01110"),
    "R": ("11110", "10001", "10001", "11110", "10100", "10010", "10001"),
    "T": ("11111", "00100", "00100", "00100", "00100", "00100", "00100"),
    "U": ("10001", "10001", "10001", "10001", "10001", "10001", "01110"),
    "W": ("10001", "10001", "10001", "10101", "10101", "01010", "01010"),
    "Y": ("10001", "10001", "01010", "00100", "00100", "00100", "00100"),
    "!": ("00100", "00100", "00100", "00100", "00100", "00000", "00100"),
    " ": ("00000",) * 7,
}

SCALE = 3          # 5x7 glyph -> 15x21
ADVANCE = 17       # 15 px glyph + 2 px gap
EXTRUDE = 3        # down-right extrusion in wood_deep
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

    # --- wooden sign plank -------------------------------------------------
    canvas[4:61, 6:250] = idx("wood")
    canvas[4, 6:250] = idx("wood_lt")          # sunlit top edge
    canvas[60, 6:250] = idx("wood_dk")         # shaded bottom edge
    canvas[5:60, 6] = idx("wood_deep")
    canvas[5:60, 249] = idx("wood_deep")
    for x in (38, 70, 102, 134, 166, 198, 230):  # plank seams
        canvas[5:60, x] = idx("wood_dk")
    for (x, y) in ((10, 8), (242, 8), (10, 55), (242, 55)):  # nails
        canvas[y:y + 2, x:x + 2] = idx("ink")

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

    def leaf(cx, cy):
        for dx, dy, col in ((0, -2, "leaf"), (-1, -1, "leaf_lt"),
                            (1, -1, "leaf_lt"), (-2, 0, "leaf"),
                            (-1, 0, "leaf"), (0, 0, "leaf_lt"),
                            (1, 0, "leaf"), (2, 0, "leaf"),
                            (-1, 1, "leaf_mid"), (0, 1, "cream"),
                            (1, 1, "leaf_mid"), (0, 2, "leaf_mid")):
            canvas[cy + dy, cx + dx] = idx(col)

    def dew(cx, cy):
        for dx, dy in ((0, -3), (-1, -1), (0, -1), (1, -1), (-1, 0),
                       (0, 0), (1, 0), (-1, 1), (0, 1), (1, 1), (0, 2)):
            canvas[cy + dy, cx + dx] = idx("water")
        canvas[cy - 1, cx - 1] = idx("cream")

    sparkle(17, 13)
    sparkle(239, 13)
    sparkle(17, 51)
    sparkle(239, 51)
    leaf(26, 11)
    leaf(230, 53)
    dew(26, 53)
    dew(230, 11)

    # --- extruded letters --------------------------------------------------
    def draw_letter(ch, ox, oy):
        mask = np.zeros((7 * SCALE, 5 * SCALE), dtype=bool)
        for gy, row in enumerate(FONT[ch]):
            for gx, bit in enumerate(row):
                if bit == "1":
                    mask[gy * SCALE:(gy + 1) * SCALE,
                         gx * SCALE:(gx + 1) * SCALE] = True
        h, w = mask.shape
        # extrusion, then ink outline (1px dilation of face+extrusion)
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
        region[EXTRUDE:, EXTRUDE:] = np.where(
            mask, region[EXTRUDE:, EXTRUDE:], region[EXTRUDE:, EXTRUDE:])
        region[EXTRUDE:, EXTRUDE:][mask] = idx("wood_deep")  # extrusion
        # face: sunlit cream top row, then gold -> gold_dk -> orange -> dark
        for y in range(h):
            if y == 0:
                col = idx("cream")
            elif y < 7:
                col = idx("gold")
            elif y < 13:
                col = idx("gold_dk")
            elif y < 18:
                col = idx("orange")
            else:
                col = idx("orange_dk")
            region[y, :w][mask[y]] = col
        canvas[oy:oy + h + EXTRUDE, ox:ox + w + EXTRUDE] = region

    def draw_line(text, y):
        x = (BANNER_W - (len(text) * ADVANCE - 2)) // 2
        for ch in text:
            draw_letter(ch, x, y)
            x += ADVANCE

    draw_line("CLEAR CUT!", 6)
    draw_line("YOU WIN!", 33)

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
    tmp = os.path.join(os.path.dirname(OUT), ".clearcut_banner_tmp.png")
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
