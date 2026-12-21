#!/usr/bin/env python3
"""Generate game/res/ui_tiles.inc: binary console font + FFVI-style panel tiles.

Both tile sets are emitted in the SNES 4bpp planar format (32 bytes per
8x8 tile) that the mode-1 text layer fetches at TileShift=5 -- identical to
the .pic sheets produced by gfx4snes tiles_save():

    row r reads bytes  d[2r], d[2r+1], d[2r+16], d[2r+17]
                       plane0    plane1    plane2    plane3
    pixel N (0 = leftmost) = plane_j bit (7 - N), j = 0..3

Anything else is fetched misaligned: a 16-byte-per-tile font under a 4bpp
fetch turns every tile-0 (space / cleared cell) into half of glyph 0 plus
half of glyph 1 -- non-blank, so the text layer paints the whole screen and
Z-blocks the art layer behind it (the v0.9 black screen, see
game/UI_REWORK_STATUS.md). Blank tile 0 is what makes empty map cells safe.

Font: the pvsneslib default font's AA/shading indices render as noise over
panels (ISSUES #1/#2), so we re-rasterize the library font to a pure binary
tile set. Source shapes come from tools/art/font_glyphs.raw: a 96x64 binary
mask holding chars 0x20-0x7F in a 12x8 char grid (space at cell 0, 1 = ink),
extracted from a headless framebuffer dump of a probe ROM that rendered the
library font over black (only two levels exist in the dump, so thresholding
is unambiguous). Tile i = char 0x20 + i, packed from mask cell i; tile 0
(space) is forced fully blank so cleared map cells show the art. Letter
tiles carry a navy backing (idx 1) under the white ink (idx 2) so every
glyph cell is an opaque box cell (kills the v0.6 panel bleed, ISSUES #1).

Panel tiles: 10 8x8 tiles, palette indices into text palette group 0:
  0 transparent (corner clip)  1 navy fill  2 light border  3 mid border
  4 lime (pip fill)  5 dark green (pip outline); the 10th tile is the
  forest health pip (tile index BOX_TILE_BASE+11 in main.c).
Design: 1px light outer line + 1px mid inner line, rounded (2px-clipped)
corners, FFVI-dialog-box style.

Usage: python3 tools/art/gen_ui_tiles.py [font.raw dump]
"""
import os
import struct
import sys

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
DUMP = sys.argv[1] if len(sys.argv) > 1 else os.path.join(_HERE, "font_glyphs.raw")
# Resolve the output from this file's location, not the CWD: the game Makefile
# invokes it from game/ and a manual run may happen from the repo root
# (review R-03/R-21).
ROOT = os.path.dirname(os.path.dirname(_HERE))
OUT = os.path.join(ROOT, "game", "res", "ui_tiles.inc")


def load_mask(path):
    d = open(path, "rb").read()
    w, h = struct.unpack_from("<II", d, 0)
    px = np.frombuffer(d[8:8 + w * h * 2], dtype="<u2").astype(np.uint32)
    g = (((px >> 5) & 31) << 3).reshape(h, w)
    return g > 128


def pack_tile4(px):
    """px: 8 rows x 8 cols of palette indices 0-15 -> 32 bytes, 4bpp planar.
    Byte order matches gfx4snes tiles_save() and the hardware: plane pair
    (0,1) rows top-to-bottom in bytes 0-15, pair (2,3) in bytes 16-31;
    within a row-plane byte, bit 7 is the leftmost pixel."""
    out = []
    for b in (0, 2):
        for y in range(8):
            for bb in (b, b + 1):
                data = 0
                for x in range(8):
                    data = (data << 1) | (1 if (px[y][x] & (1 << bb)) else 0)
                out.append(data)
    assert len(out) == 32
    return out


def font_tiles(mask, backing=1):
    """96 tiles x 32 B, 4bpp. Index map: 0 = transparent, `backing` =
    glyph backing, 2 = white glyph ink. The mask grid holds chars
    0x20-0x7F (96 cells, space at cell 0), so tile i (char 0x20+i)
    packs mask cell i directly. Tile 0 (char 0x20, space) is forced
    fully blank so cleared map cells show the art; letter tiles carry
    a navy backing (backing=1) under the white ink. With backing=0
    the glyph ink floats over whatever is behind the text layer
    (e.g. the black letterbox below the cabin, sleep morning screen)."""
    tiles = []
    for i in range(96):
        if i == 0:
            tiles += [0] * 32
            continue
        r, c = divmod(i, 12)
        cell = mask[r * 8:r * 8 + 8, c * 8:c * 8 + 8]
        px = [[2 if cell[row, x] else backing for x in range(8)]
              for row in range(8)]
        tiles += pack_tile4(px)
    return tiles


# Panel tile designs, one string per 8x8 row, chars = palette index.
# Order matters: main.c indexes ui_box_tiles as BOX_* = BOX_TILE_BASE+{0..8},
# FILL2 = +9, PIP = +10, HDR_* = +11..+15.
BOX_DESIGNS = [
    # FILL
    ["11111111"] * 8,
    # TOP: light line, mid line, fill
    ["22222222", "33333333"] + ["11111111"] * 6,
    # BOT
    ["11111111"] * 6 + ["33333333", "22222222"],
    # LEFT
    ["23111111"] * 8,
    # RIGHT
    ["11111132"] * 8,
    # CTL: rounded corner, 2px clip on the outer light line
    ["00222222", "02333333"] + ["23111111"] * 6,
    # CTR
    ["22222200", "33333320"] + ["11111132"] * 6,
    # CBL
    ["23111111"] * 6 + ["02333333", "00222222"],
    # CBR
    ["11111132"] * 6 + ["33333320", "22222200"],
]

# Wood-plank header banner tiles (hub main top rows, cols 3-28):
# idx 7 = wood_mid, 8 = wood_dark, 9 = wood_hi, 10 = wood_streak
# (light grain), 11 = wood_knot. Planks are built from horizontal
# grain streaks/dips, a top highlight row and a bottom shadow row;
# HDR_FILL_B carries a dark right-edge seam so alternating it every
# few columns reads as separate boards. HDR_END is a left end cap
# (dark edge + vertical grain + two nail heads); the right cap is
# the same tile mirrored with the text-map hflip bit (0x40).
# The glyph row between them uses the wood-backed font
# (ui_font_wood_bin, grainy idx 7/8/9/10/11 backing, ink idx 2).
# Pixel-level dither fill variants (palette idx 1 = navy, 6 = one-step-
# lighter navy), generated in box_tiles(): each is an 8x8 Bayer-
# speckled tile (standard 8x8 ordered-dither matrix, thresholds on
# 0..64), NOT a flat shade and not a tiled 4x4 repeat. text_panel() /
# text_commit() pick D0 (~12% idx 6) at the top row to D1 (~31%) at
# the bottom row, so the field reads as a fine-grained, gentle
# gradient instead of 8x8 macroblocks or strong bands.
DITHER_THRESHOLDS = [8, 20]
DITHER_BAYER8 = [
    [0, 32, 8, 40, 2, 34, 10, 42],
    [48, 16, 56, 24, 50, 18, 58, 26],
    [12, 44, 4, 36, 14, 46, 6, 38],
    [60, 28, 52, 20, 62, 30, 54, 22],
    [3, 35, 11, 43, 1, 33, 9, 41],
    [51, 19, 59, 27, 49, 17, 57, 25],
    [15, 47, 7, 39, 13, 45, 5, 37],
    [63, 31, 55, 23, 61, 29, 53, 21],
]


def dither_design(threshold):
    return ["".join("6" if DITHER_BAYER8[y][x] < threshold else "1"
                    for x in range(8)) for y in range(8)]


HEADER_DESIGNS = [
    # HDR_TOP: dark top edge, highlight line, grain streaks + knot
    ["88888888", "99999999", "77777777", "78777777",
     "77777777", "77777787", "77777777", "78777777"],
    # HDR_FILL: highlight row, grainy body, shadow row
    ["99999999", "77777777", "78777777", "77777777",
     "77777787", "77777777", "78777777", "88888888"],
    # HDR_BOT: grainy body, shadow + dark bottom edge
    ["77777777", "78777777", "77777777", "77777787",
     "77777777", "77787777", "88888888", "88888888"],
    # HDR_FILL_B: board seam (dark right edge), shifted grain
    ["99999998", "77777778", "77787778", "77777778",
     "77777778", "77787778", "77777778", "88888888"],
    # HDR_FILL_C: darker grain variant (deep dips + streak), used
    # between HDR_FILL and HDR_FILL_B so boards alternate in tone
    ["77777777", "78777777", "77777777", "77777777",
     "78777777", "77777777", "77777787", "88888888"],
    # HDR_END: left end cap - vertical grain, nail heads at rows 1
    # and 6, dark edge, knot shading. Right cap is the same tile
    # mirrored with the text-map hflip bit (0x40).
    ["87787777", "87789777", "87787777", "87787777",
     "87787777", "87787777", "87789777", "87787777"],
]

# Header charset: space, digits, capitals, colon, period. Tile order in
# ui_font_wood_bin follows this string; main.c header_char_index() must
# match. 39 glyphs, uploaded to VRAM 0x4800 (see VRAM_HEADER_FONT_TILES).
HEADER_CHARSET = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:."


def header_font_tiles(mask):
    """39 tiles x 32 B, 4bpp, white ink (idx 2) over a grainy wood
    backing: shadow bottom row (8), grain dips (8), knot (11),
    patterned per glyph so the text row reads as plank, not flat
    field. Only brown indices 7/8/11 are used: text_pal_ext idx 9
    and 10 decode to greens (leaf accents), which speckled the
    glyph backing green (Dec 21). Space stays all-zero
    (transparent) so hub_main_update keeps the HDR_FILL plank tile
    for spaces."""
    tiles = []
    for gi, ch in enumerate(HEADER_CHARSET):
        if ch == " ":
            tiles += [0] * 32
            continue
        i = ord(ch) - 0x20
        r, c = divmod(i, 12)
        cell = mask[r * 8:r * 8 + 8, c * 8:c * 8 + 8]
        px = []
        for row in range(8):
            line = []
            for x in range(8):
                if cell[row, x]:
                    line.append(2)
                elif row == 0:
                    line.append(7)
                elif row == 7:
                    line.append(8)
                elif row in (2, 5) and (x + gi * 2) % 4 == 0:
                    line.append(8)
                elif row in (3, 6) and (x * 3 + gi) % 7 == 0:
                    line.append(8)
                elif row == 4 and x == 3 and gi % 3 == 0:
                    line.append(11)                  # knot
                elif row == 1 and (x + gi) % 5 == 0:
                    line.append(8)                   # grain dip
                elif row == 6 and (x * 2 + gi) % 5 == 0:
                    line.append(8)                   # dark dip
                else:
                    line.append(7)
            px.append(line)
        tiles += pack_tile4(px)
    return tiles

# Health pip (forest minigame): lime fill + dark-green outline so the dot
# reads on both the clearing grass and the dirt patches. Palette slots 4/5
# in text palette group 0 (main.c text_pal_ext). Tile index BOX_TILE_BASE+11.
PIP_DESIGN = [
    "00000000",
    "00555500",
    "05444450",
    "05444450",
    "05444450",
    "05444450",
    "00555500",
    "00000000",
]


def box_tiles():
    """Panel tiles + dither fills + health pip + wood header tiles,
    18 x 32 B, 4bpp. Text palette group 0: 0 = transparent (corner
    clip), 1 = navy fill / glyph backing, 2 = white (glyph ink + light
    border line), 3 = pale blue (mid border line), 4 = lime (pip fill),
    5 = dark green (pip outline), 6 = lighter navy (dither speckle),
    7-11 = wood shades (header plank + wood-backed font). Order:
    BOX_* (0-8), dither levels D0-D1 (9-10), PIP (11), HDR_* (12-17).
    FFVI-dialog style: dark field, thin bright edge; the pip is the
    forest minigame's per-tree health marker."""
    tiles = []
    designs = BOX_DESIGNS + [dither_design(t) for t in DITHER_THRESHOLDS] \
        + [PIP_DESIGN] + HEADER_DESIGNS
    for design in designs:
        assert len(design) == 8 and all(len(r) == 8 for r in design)
        px = [[int(ch) for ch in row] for row in design]
        tiles += pack_tile4(px)
    return tiles


def emit(name, data):
    out = [f"/* Generated by tools/art/gen_ui_tiles.py - do not edit. */",
           f"static const u8 {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 16):
        out.append("    " + ",".join(f"0x{b:02X}" for b in data[i:i + 16]) + ",")
    out.append("};")
    return "\n".join(out)


def main():
    mask = load_mask(DUMP)
    font = font_tiles(mask)
    font_clear = font_tiles(mask, backing=0)
    wood_font = header_font_tiles(mask)
    box = box_tiles()
    with open(OUT, "w") as f:
        f.write("/* Pocket Botanica UI tiles: binary console font (chars 0x20-0x7F)\n"
                " * and FFVI-style panel tiles, 4bpp planar (32 B/tile). See\n"
                " * tools/art/gen_ui_tiles.py. */\n")
        f.write("#ifndef UI_TILES_INC\n#define UI_TILES_INC\n\n")
        f.write(emit("ui_font_bin", font))
        f.write("\n\n")
        f.write(emit("ui_font_clear_bin", font_clear))
        f.write("\n\n")
        f.write(emit("ui_font_wood_bin", wood_font))
        f.write("\n\n")
        f.write(emit("ui_box_tiles", box))
        f.write("\n\n#endif\n")
    used = sum(1 for t in range(96)
               if any(font[t * 32:t * 32 + 32]))
    print(f"wrote {OUT}: font {len(font)} B ({used} non-blank tiles), "
          f"box {len(box)} B")


if __name__ == "__main__":
    main()
