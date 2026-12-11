#!/usr/bin/env python3
"""Decode a headless-harness raw framebuffer dump to a PNG.

Usage: decode.py <in.raw> [out.png]

Raw format (see EMULATOR.md section 4): 8-byte little-endian header
(uint32 width, uint32 height) followed by `height` rows of `width` 16-bit
RGB555 pixels, red in the TOP 5 bits:

    r = ((v >> 10) & 0x1F) * 8
    g = ((v >>  5) & 0x1F) * 8
    b = ( v        & 0x1F) * 8

If the output path is omitted, <in.raw with .png> is used.
"""
import struct
import sys

from PIL import Image


def decode(path):
    data = open(path, "rb").read()
    if len(data) < 8:
        raise SystemExit(f"{path}: too small to be a frame dump")
    w, h = struct.unpack("<II", data[:8])
    rows = []
    for y in range(h):
        row = bytearray()
        off = 8 + y * w * 2
        for x in range(w):
            v = data[off + x * 2] | data[off + x * 2 + 1] << 8
            row += bytes((((v >> 10) & 0x1F) * 8,
                          ((v >> 5) & 0x1F) * 8,
                          (v & 0x1F) * 8))
        rows.append(bytes(row))
    # PIL quirk: plain frombytes('RGB',...) needs the explicit 'raw','RGB' args.
    return Image.frombytes("RGB", (w, h), b"".join(rows), "raw", "RGB")


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    src = sys.argv[1]
    dst = sys.argv[2] if len(sys.argv) > 2 else src.rsplit(".", 1)[0] + ".png"
    decode(src).save(dst)
    print(f"wrote {dst}")


if __name__ == "__main__":
    main()