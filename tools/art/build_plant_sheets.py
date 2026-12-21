#!/usr/bin/env python3
"""Assemble the plant + water OBJ sheets from diffusion sprites.

Two-step contract (art/jobs/README.md): the human runs comfy_gen.sh
(--jobs art/jobs/spr_plant_stages.json); this script is the deterministic
second step. It converts every artwork_source/sprites/plant_f{f}_st{s}.png
to a 32x32 OBJ sprite on the default OBJ palette, stamps a pot under it
(glass jar stage 0, clay pot stages 1-3, see stamp_pot), and packs all 32
into game/res/plant_stages.png (256x128, sprite k at (k%8)*32, (k/8)*32),
and packs water_drop/water_splash (drop_palette.json) into
game/res/water_objs.png (32x16). Every assembled sheet is gated through
validate_art.py --mode obj before it is written; a failed gate aborts
without touching game/res/. The Makefile then converts with gfx4snes
-s 32 and repacks the .pic sprite-contiguously (repack_plant32.py) for
the window loader in game/src/main.c.

Usage (from any directory):
  python3 tools/art/build_plant_sheets.py plants
  python3 tools/art/build_plant_sheets.py drops
"""
import os
import shutil
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, "artwork_source", "sprites")
RES = os.path.join(ROOT, "game", "res")
HERE = os.path.dirname(os.path.abspath(__file__))
CONVERT = os.path.join(HERE, "sprite_from_diffusion.py")
VALIDATE = os.path.join(HERE, "validate_art.py")
OBJ_PALETTE = os.path.join(HERE, "obj_palette.json")
DROP_PALETTE = os.path.join(HERE, "drop_palette.json")


def convert(src, out, palette, size=32):
    subprocess.run(
        [sys.executable, CONVERT, src, out, "--size", str(size),
         "--palette", palette, "--no-preview"],
        check=True)


# Palette indices in tools/art/obj_palette.json (1..15; 0 = transparent).
INK, SAGE, LIME_HI = 1, 6, 7
CLAY, CLAY_HI, CLAY_DK, SOIL = 9, 10, 11, 12


def stamp_pot(im, stage):
    """Deterministic pot under a 32x32 plant sprite (interim until the
    v2 diffusion job bakes pots in). Stage 0 = glass propagation jar
    (frosted: lime_hi body, sage shading, ink rim); stages 1-3 = terracotta
    clay pot (rim + tapered body + soil line). Foliage above the pot is
    untouched; pot pixels overwrite whatever the diffusion sprite drew
    at the base. Palette has no glass blue, so the jar reads frosted."""
    px = im.load()
    if stage == 0:
        for x in range(8, 24):
            px[x, 20] = INK                      # rim
        for y in range(21, 31):
            for x in range(8, 24):
                px[x, y] = SAGE if x >= 20 else LIME_HI
            px[8, y] = INK
            px[23, y] = INK
            px[10, y] = LIME_HI                  # highlight
            px[11, y] = LIME_HI
        for x in range(9, 23):
            px[x, 29] = SOIL                     # water line
        for x in range(8, 24):
            px[x, 31] = INK                      # base
    else:
        for x in range(7, 25):
            px[x, 23] = SOIL                     # soil line
        for x in range(6, 26):
            px[x, 24] = CLAY_HI                  # rim
        px[6, 24] = INK
        px[25, 24] = INK
        for y in range(25, 31):
            lo = 7 + (y - 25)                    # taper: 7..13
            hi = 24 - (y - 25)                   # taper: 24..18
            for x in range(lo, hi + 1):
                px[x, y] = CLAY
            for x in range(lo + 1, lo + 3):
                px[x, y] = CLAY_HI               # left highlight
            for x in range(hi - 1, hi):
                px[x, y] = CLAY_DK               # right shade
            px[lo, y] = INK
            px[hi, y] = INK
        for x in range(9, 23):
            px[x, 31] = CLAY_DK                  # base
    return im


def validate(sheet, width, height, palette):
    subprocess.run(
        [sys.executable, VALIDATE, sheet, "--mode", "obj",
         "--size", str(width), str(height), "--obj-palette", palette],
        check=True)


def assemble(sprites, width, height, out, size):
    """Paste `size`-square P-mode sprites left-to-right, top-to-bottom.
    All sprites must share one palette (same --palette input), like the
    forest_objs sheet rule."""
    sheet = Image.new("P", (width, height))
    sheet.putpalette(Image.open(sprites[0]).getpalette())
    for i, path in enumerate(sprites):
        spr = Image.open(path)
        if spr.getpalette() != sheet.getpalette():
            raise SystemExit("sprite palette mismatch: %s" % path)
        sheet.paste(spr, ((i % (width // size)) * size, (i // (width // size)) * size))
    sheet.save(out)


def plant_source(fam, stage):
    """Prefer the v2 (pot-baked) diffusion sources when present, else v1."""
    for prefix in ("plant2_", "plant_"):
        src = os.path.join(SRC, "%sf%d_st%d.png" % (prefix, fam, stage))
        if os.path.exists(src):
            return src
    raise SystemExit("missing diffusion sprite: plant_f%d_st%d.png" % (fam, stage))


def build_plants(tmp):
    sprites = []
    for fam in range(8):
        for stage in range(4):
            out = os.path.join(tmp, "plant_f%d_st%d.png" % (fam, stage))
            convert(plant_source(fam, stage), out, OBJ_PALETTE, size=32)
            stamp_pot(Image.open(out), stage).save(out)
            sprites.append(out)
    # Two 16-sprite sheets (256x64): the repacked .pic needs 64 tiles
    # per sprite, so one 32-sprite sheet would be 64 KB and overflow a
    # single 32 KB ROM bank. Each half gets its own gfx4snes conversion
    # and data.asm section.
    for half, name in ((sprites[:16], "plant_stages_a.png"),
                       (sprites[16:], "plant_stages_b.png")):
        sheet = os.path.join(tmp, name)
        assemble(half, 256, 64, sheet, 32)
        validate(sheet, 256, 64, OBJ_PALETTE)
        # copyfile, not replace: /tmp and the repo may be different filesystems.
        shutil.copyfile(sheet, os.path.join(RES, name))
        print("Wrote %s (16 sprites, 256x64, 32x32)" % os.path.join(RES, name))


def build_drops(tmp):
    sprites = []
    for name in ("water_drop", "water_splash"):
        src = os.path.join(SRC, name + ".png")
        if not os.path.exists(src):
            raise SystemExit("missing diffusion sprite: %s" % src)
        out = os.path.join(tmp, name + ".png")
        convert(src, out, DROP_PALETTE)
        sprites.append(out)
    sheet = os.path.join(tmp, "water_objs.png")
    assemble(sprites, 32, 16, sheet, 16)
    validate(sheet, 32, 16, DROP_PALETTE)
    shutil.copyfile(sheet, os.path.join(RES, "water_objs.png"))
    print("Wrote %s (2 sprites, 32x16)" % os.path.join(RES, "water_objs.png"))


def main():
    if len(sys.argv) != 2 or sys.argv[1] not in ("plants", "drops"):
        raise SystemExit("usage: build_plant_sheets.py plants|drops")
    with tempfile.TemporaryDirectory(prefix="pb_sheets_") as tmp:
        if sys.argv[1] == "plants":
            build_plants(tmp)
        else:
            build_drops(tmp)


if __name__ == "__main__":
    main()
