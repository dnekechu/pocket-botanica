#!/usr/bin/env python3
"""Assemble the plant + water OBJ sheets from diffusion sprites.

Two-step contract (art/jobs/README.md): the human runs comfy_gen.sh
(--jobs art/jobs/spr_plant_stages.json); this script is the deterministic
second step. It converts every artwork_source/sprites/plant_f{f}_st{s}.png
to a 16x16 OBJ sprite on the default OBJ palette and packs all 32 into
game/res/plant_stages.png (128x64, sprite k at (k%8)*16, (k/8)*16), and
packs water_drop/water_splash (drop_palette.json) into
game/res/water_objs.png (32x16). Every assembled sheet is gated through
validate_art.py --mode obj before it is written; a failed gate aborts
without touching game/res/.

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


def convert(src, out, palette):
    subprocess.run(
        [sys.executable, CONVERT, src, out, "--size", "16",
         "--palette", palette, "--no-preview"],
        check=True)


def validate(sheet, width, height, palette):
    subprocess.run(
        [sys.executable, VALIDATE, sheet, "--mode", "obj",
         "--size", str(width), str(height), "--obj-palette", palette],
        check=True)


def assemble(sprites, width, height, out):
    """Paste 16x16 P-mode sprites left-to-right, top-to-bottom. All
    sprites must share one palette (same --palette input), like the
    forest_objs sheet rule."""
    sheet = Image.new("P", (width, height))
    sheet.putpalette(Image.open(sprites[0]).getpalette())
    for i, path in enumerate(sprites):
        spr = Image.open(path)
        if spr.getpalette() != sheet.getpalette():
            raise SystemExit("sprite palette mismatch: %s" % path)
        sheet.paste(spr, ((i % (width // 16)) * 16, (i // (width // 16)) * 16))
    sheet.save(out)


def build_plants(tmp):
    sprites = []
    for fam in range(8):
        for stage in range(4):
            src = os.path.join(SRC, "plant_f%d_st%d.png" % (fam, stage))
            if not os.path.exists(src):
                raise SystemExit("missing diffusion sprite: %s" % src)
            out = os.path.join(tmp, "plant_f%d_st%d.png" % (fam, stage))
            convert(src, out, OBJ_PALETTE)
            sprites.append(out)
    sheet = os.path.join(tmp, "plant_stages.png")
    assemble(sprites, 128, 64, sheet)
    validate(sheet, 128, 64, OBJ_PALETTE)
    # copyfile, not replace: /tmp and the repo may be different filesystems.
    shutil.copyfile(sheet, os.path.join(RES, "plant_stages.png"))
    print("Wrote %s (32 sprites, 128x64)" % os.path.join(RES, "plant_stages.png"))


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
    assemble(sprites, 32, 16, sheet)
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
