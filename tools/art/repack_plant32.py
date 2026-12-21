#!/usr/bin/env python3
"""Repack a gfx4snes -s 32 .pic into sprite-contiguous tile order.

gfx4snes folds the sheet into 128x64 chunks (2x2 32px sprites per
chunk row, 4 chunk rows of 8x8 blocks). Within a chunk, 8x8 blocks are
stored block-row-major: block (bx, by) of a 16x8 block chunk lands at
tile bx + 16*by, and chunks are stacked in x-fold then y order
(verified empirically on 64x32 and 256x32 marker sheets). The SNES
hardware fetches a 32x32 sprite's 8x8 subtile at (col c, row r) as
tile base + c + 16*r (row stride 16), so a sprite spans 52 tiles with
a 64-tile pitch - but that layout is a VRAM concern, not a ROM one:
this repack stores each sprite's 16 tiles compactly in row-major
4x4 order (512 B/sprite, 16 KB for all 32), and the window loader in
game/src/main.c DMA's the four 128-byte rows into hardware positions
(dst word + 0x100*r). The Dec 20 version DMA'd the compact layout
contiguously, so rows 1-3 fetched neighbouring sprites' tiles and
pots/jars (rows 20-31) never rendered. Only the .pic bytes change;
the gfx4snes .inc/.as symbols are unaffected."""
import sys

TILE = 32


def src_tile(px, py):
    """Source tile index for the 8x8 block at pixel (px, py): chunks of
    128x32 px (16x4 blocks, 64 tiles, block-row-major bx + 16*by),
    stacked x-fold first then y (matches 64x32, 256x32 and 256x128
    marker sheets)."""
    bx = (px // 8) % 16
    by = (py // 8) % 4
    return 64 * ((px // 128) + 2 * (py // 32)) + by * 16 + bx


def main():
    if len(sys.argv) != 5:
        raise SystemExit("usage: repack_plant32.py IN.pic WIDTH HEIGHT SPRITES_PER_ROW")
    path, w, h, cols = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
    data = open(path, "rb").read()
    if len(data) != (w // 8) * (h // 8) * TILE:
        raise SystemExit("unexpected .pic size %d for %dx%d" % (len(data), w, h))
    if (w // 32) != cols or (h // 32) * cols != (w // 32) * (h // 32):
        raise SystemExit("grid mismatch: cols=%d for %dx%d" % (cols, w, h))
    # Scatter into 64-tile-pitch slots: tile (c, r) of sprite k lands
    # at k*64 + c + 16*r; unused slot tiles stay zero (transparent).
    # (Row-major compact storage was tried Dec 21 and DMA'd
    # contiguously by mistake - rows 1-3 fetched neighbours' tiles.)
    out = bytearray()
    for k in range((w // 32) * (h // 32)):
        ox, oy = (k % cols) * 32, (k // cols) * 32
        for r in range(4):
            for c in range(4):
                s = src_tile(ox + c * 8, oy + r * 8) * TILE
                d = (k * 64 + c + 16 * r) * TILE
                out += b"\x00" * (d - len(out))
                out += data[s:s + TILE]
    out += b"\x00" * ((w // 32) * (h // 32) * 64 * TILE - len(out))
    open(path, "wb").write(bytes(out))
    print("repacked %s: %d sprites of 32x32 -> sprite-contiguous tiles"
          % (path, (w // 32) * (h // 32)))


if __name__ == "__main__":
    main()
