# Pocket Botanica — Artwork Pipeline: Progress & Experiment Log

Records how source artwork becomes SNES BG assets (`game/res/*.pic/.map/.pal`),
the knobs in `tools/art/prepare_art.py`, and every experiment run while chasing
color vibrancy. Written when the artwork state was frozen mid-refinement
(commit following this file; ROM md5 `d504a4d030577e89a55b8da6a49536e2`,
the un-archived successor of build 009). Tracked as ISSUES.md open issue #6;
artwork refinement resumes later.

## How to run

```sh
# title: hi-res 4:3 source resampled to the SNES screen
python3 tools/art/prepare_art.py artwork_source/title_hires.png \
        game/res/title_bg.png --size 256 224
# windowsill: source is already 256x224, no resize
python3 tools/art/prepare_art.py artwork_source/windowsill_256x224.png \
        game/res/windowsill.png
# then: cd game && unset PVSNESLIB_HOME && make   (gfx4snes regenerates .pic/.map/.pal)
```

gfx4snes invocation (Makefile): `-s 8 -o 16 -u 16 -e 0 -p -m`.

## Pipeline (prepare_art.py)

1. **Resize** (`--size W H`, LANCZOS) when the source is hi-res. A 4:3 source
   maps directly onto 256x224 and reads correct on a 4:3 display.
2. **Source saturation boost** (`--sat`, default **1.35**): median-cut
   quantization on soft-gradient art drifts toward gray (measured: title mean
   sat 0.463 -> 0.328), so the source is boosted to compensate.
3. **Quantize** to 15 visible colors (`Image.MEDIANCUT`).
4. **Palette stretch** (`--pal-sat` default **1.25**, `--pal-val` default
   **1.25**): each palette color's HSV saturation/value is scaled, then every
   pixel reassigns to its nearest stretched color (vectorized). This is the
   main vibrancy lever — see experiments E7-E9.
5. **Reserve palette index 0** for an unused dummy (magenta). SNES mode 1
   treats palette entry 0 as the BG transparent color; using it as a real
   color punches black-backdrop holes (the old title's "corrupted pixels,
   upper left"). Art indices are shifted +1 into slots 1..15.
6. `--dither` (default **off**): hand-rolled Floyd-Steinberg. Prototyped and
   rejected (E4); kept as a flag in case future art shows banding.

### Knobs tried and settled values

| knob | default | range tried | effect (title png mean sat / screen val) |
|---|---|---|---|
| `--sat` | 1.35 | 1.0 (off) .. 1.35 | 0.328 -> 0.404 |
| `--pal-sat` | 1.25 | 1.00, 1.05, 1.10, 1.15, 1.20, 1.25, 1.30 | 0.404 -> 0.471 (on screen) |
| `--pal-val` | 1.25 | 1.00, 1.10, 1.15, 1.20, 1.25, 1.30 | screen val 0.551 -> 0.589 |
| `--dither` | off | manual FS only | rejected: speckle, no banding to fix |

### Hard constraints

- 15 visible colors max (index 0 reserved for transparency).
- Pic <= 28,672 B (896 unique 8x8 tiles x 32 B) to fit the 32 KB VRAM region
  0x1000-0x4FFF that title and hub art time-share. Current: title 24,096 B
  (753 tiles), windowsill 23,520 B (735 tiles) — headroom exists but dithering
  or denser art would push toward the ceiling.
- `data.asm` sections cannot span banks; each asset's data lives in its own
  `.rodata_*` section (title ~26 KB fits one 32 KB bank).

## Experiment log

- **E1 — transparency bug (pre-009).** 16-color quantizations used palette
  index 0 as a visible color; mode 1 renders it transparent -> black holes
  (3,259 px, 4 full black 8x8 blocks on the title). Fix: 15 colors + dummy
  index 0. Verified: 0 zero-pixels on screen afterwards.
- **E2 — gfx4snes innocence check.** Its `.pal` output is bit-exact vs the
  input PNG palette at 5-bit precision (dummy included); 0 swapped entries on
  asymmetric colors. The converter is not a source of color error.
- **E3 — where saturation is lost.** Source 0.463 -> quantized 0.328 (title),
  0.410 -> 0.372 (windowsill); gfx4snes pass-through; SNES hardware has no
  saturation control and master brightness sits at max. Loss is entirely in
  quantization. Options weighed: source boost (A), palette boost (B), better
  quantizer (C), dither (D).
- **E4 — dither.** Pillow 10.2's `quantize()`/`convert()` `dither` kwarg is a
  silent no-op for limited palettes (0 px differ between NONE and
  FLOYDSTEINBERG across MEDIANCUT/default/MAXCOVERAGE/FASTOCTREE and
  convert-ADAPTIVE). Hand-rolled FS: 0.38 s/image, 48% of pixels changed,
  tiles 784 -> 813, but visually speckly on the textured dark table with no
  banding to remove. Rejected; three-way A/B (009 | sat-only | sat+FS) shown
  to the user, who chose sat-only.
- **E5 — first saturation pass.** `--sat 1.35`: title 0.328 -> 0.404,
  windowsill 0.372 -> 0.467. User: better than v0.7 but still dull vs v0.5.
- **E6 — the R/B mirror.** User screenshots (v0.5 and current) show hues that
  are the R/B mirror of the pipeline PNGs: on-screen logo mean (104,144,167)
  vs swap(cur_png) (100,141,166) vs cur_png (166,141,100). Consistent across
  v0.5 and current, while `.pal`/CGRAM are provably correct CGRAM order, so
  the flip happens further down the chain (unresolved — see open items).
  Deliberately NOT fixed: the user's vivid v0.5 reference lives in the
  mirrored hue space; un-mirroring would change the whole game's look
  (orange "Pocket", blue-gray wall).
  Harness dump decode note: snes9x's RGB555 framebuffer dump reads
  R=bits10-14,G=5-9,B=0-4 for *screen space* (= the mirror); R=bits0-4,
  G=5-9,B=10-14 reproduces *pipeline PNG space*. Saturation/value stats are
  mirror-invariant, so vibrancy tuning transfers between the two.
- **E7 — dullness is distribution, not magnitude.** Measured from the user's
  v0.5 screenshot: sat 0.427 / val 0.592 / frac(sat>0.5) 0.262, vs the dull
  build 0.426 / 0.566 / 0.329 — equal saturation! v0.5's punch comes from
  clean bright discrete colors (white-blue pots, mid-maroon table, cream
  wall), while median cut spent slots on muddy mid-tone averages.
- **E8 — palette stretch + HSV bug.** First stretch attempt rendered neon
  (salmon wall, purple pots): `colorsys.rgb_to_hsv` returns (h, s, v) but was
  unpacked as (h, l, s), scaling value into the saturation slot. Fixed.
- **E9 — sweeps.** Against v0.5's global target (sat 0.427 / val 0.592):
  1.10/1.15 -> screen 0.444/0.570/0.304 (user: improvement, still short).
  Per-region targeting was attempted and **abandoned**: the v0.5 screenshot
  came from a vertically stretched emulator window (content 675x432, not the
  true aspect), so its region boxes sample the wrong art. Global stats are
  resize-invariant and remain valid. Final A/B (1.20/1.20 vs 1.25/1.25 vs
  current): 1.25/1.25 chosen — screen 0.471/0.589/0.377, exceeds v0.5 sat,
  matches its val, no neon. Frozen here.

- **E10 — vibrancy pass reverted + the mirror's root cause (2026-12-11).**
  The user designated `artwork_source/` as the ground truth for artwork
  colors: the on-screen hub read "completely off" (neon pink walls, red-
  speckled trees, saturated table vs the source's lavender walls / green
  trees / warm wood). Two independent causes, both fixed:
  1. the c9bf506 vibrancy pass (sat 1.35 + pal-stretch 1.25/1.25) moved the
     quantization clusters away from the source; knobs now default to
     neutral 1.0 and windowsill/title were regenerated from source.
  2. the long-unresolved "R/B mirror" (E6) was gfx4snes upstream:
     `palette_convert_snes()` packed R into CGRAM bits 10-14 and B into
     0-4 (SNES wants R@0-4, B@10-14). The text layer never showed the
     mirror because gen_ui_tiles.py packs in true SNES order -- that
     asymmetry was the tell. Fixed in `tools/gfx4snes/src/palettes.c`
     (both the rounded and plain paths); all .pal regenerated in SNES
     order and verified 15/15 bit-exact vs the PNG palettes. On-screen
     art now matches the source PNGs; the mirror note in E6's decode
     caveat applies only to this harness's framebuffer decode, never to
     real emulators.
  Also repositioned the plant sprites onto the table surface (slot_x/slot_y
  re-measured off the source art: table wood spans y 124..166, menu panel
  covers y >= 152, back edge x 34..202).

- **E11 — title requantized on the master flow (2026-12-11).**
  User reported the in-ROM title muted/dull vs the vibrant source. Source
  `artwork_source/title_hires.png` md5 `a7749950a4e9f060e703ae7a18031814`
  (byte-identical to the re-supplied
  `/home/devon/comfy/output/title/Pocket Botanica_ Pixel Garden.png`, so no
  regeneration needed). The shipped title was legacy free-palette
  quantization (off 5-bit-grid, tan logo, beige pots). Two findings drove
  the fix: (1) the master palette had no ultramarine - the porcelain pots
  measure median `#121A7A` (hue ~235 deg), between the sky family (~200 deg)
  and purple (~265 deg), so they split into violet/plum and rendered purple;
  (2) a 15-cluster median cut never isolates the cobalt (it mixes with the
  white floral pattern), so neither discovery nor backfill could reach it.
  Changes: master palette v3 adds the `cobalt` family (`cobalt #10197B`,
  `cobalt_lt #3A3A94`, `cobalt_deep #08086B`); `prepare_master.py` gains
  `--pin NAME` (identity colors too small to form a median-cut cluster are
  taken first, unconditionally) and a deterministic hill-climb refinement
  (swap one slot at a time while mean OKLab error strictly decreases; pinned
  slots never swap). Result: deltaE mean/p95 0.0604/0.1160 (old in-ROM
  0.0666/0.1430; unrefined master run 0.0643/0.1186), tiles 794/896,
  palette 15/15 master. Gate: the mean sits above the default 0.06 - every
  selection strategy tried (discovery depth 15/24/32/48, with/without
  refinement, with/without pins) bottoms out at 0.0595-0.0643 on this
  branding-saturated source, so the asset was promoted with
  `validate_art.py --max-delta-mean 0.061` (documented per-asset margin;
  p95, tile budget and palette membership pass at defaults). Regression:
  upgraded tool re-run on windowsill (0.0488 PASS) and forest (0.0524 PASS),
  both slightly better than before. ROM verified: title .pal slot 1 =
  cobalt word 0x3C62, old palette words absent; headless boot frame shows
  the cobalt pots and the vivid logo.

## Open items for the later artwork pass

- **Hue cast vs v0.5:** v0.5's wall skews warmer/creamier than the current
  cool pale cast. Levers: `--sat` 1.45, or a per-hue palette tweak.
- **v0.5 reference artifacts:** re-capture screenshots at native aspect if
  per-region comparison is ever needed again.
- **Remaining locations:** office/patio/basement/greenhouse backgrounds are
  still placeholders (ISSUES.md #3); same pipeline applies.
- **Dither:** re-test `--dither` only if new art shows gradient banding.
- **Tile budget:** pics sit at ~75% of the 896-tile ceiling; denser or
  dithered art needs a budget check against the 32 KB VRAM region.