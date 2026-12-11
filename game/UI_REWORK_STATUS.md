# UI rework — status: SHIPPED as build 010 / v0.9 (2026-12-09)

The v0.9 text-readability surgery is implemented, headless-verified, user-
confirmed on the emulator, and formalized as build 010 (`ISSUES.md` build
log, archive `pocketbotanica.sfc.010`).

This document keeps the debug findings — they are expensive to re-derive and
relevant to any future UI/PPU work.

## What shipped in the tree (uncommitted -> committed with this doc)

1. `tools/art/gen_ui_tiles.py` — rewritten to emit **true SNES 4bpp planar
   tiles (32 B/tile)**, same packing as gfx4snes `.pic` sheets:
   `row r: bytes d[2r], d[2r+1], d[2r+16], d[2r+17] = planes 0-3,
   pixel N = plane bit (7-N)`. Tile 0 (space) = all-zero (blank).
   Glyph tiles: navy backing idx 1 + white ink idx 2. Box tiles: 9 designs,
   indices 0-3. Mask source now committed at `tools/art/font_glyphs.raw`
   (96x64 binary grid, extracted from the probe-ROM framebuffer dump).
2. `game/res/ui_tiles.inc` — regenerated: font 3072 B (95 non-blank tiles),
   box 288 B.
3. `game/src/main.c`:
   - `text_commit()` fixup now treats `(cell & 0x1FFF) == 0` as empty, so
     **space cells** (0x2000 = tile 0 | priority) inside panel rects also get
     BOX_FILL — no art bleed through spaces.
   - `text_pal_ext` fixed to SNES CGRAM word format `xBBBBB_GGGGG_RRRRR`:
     fill navy `0x5862` (R2,G3,B22), white `0x7FFF`, steel-blue `0x6A08`
     (R8,G16,B26). **Old values were RGB555-style (R at bit 10) and rendered
     dark maroon.** Comment added to prevent recurrence.
   - Temp probe removed; stale comments corrected (panels are text-layer
     tiles, 4bpp; no art-layer tile window games).
4. `game/ISSUES.md` — tracker rebuilt: #1/#2/#7/#9 closed (v0.9 section),
   new cosmetic #10 (text layer VOffset=1 -> UI sits 1 px high; internally
   consistent, harmless).

## Headless verification results (snes9x fork, RGB555 captures)

- Title: art renders 100% (43008/43008 counted px non-black; 0 before fix).
- Save-slot panel census: navy (2,3,22) n=10619, white n=1561, steel n=480;
  art only at intentional corner clips; all 3 space cells pure navy fill;
  **all 16 glyphs of "Choose a save slot:" pixel-exact vs the font mask**.
- Hub: VRAM/WRAM text maps consistent; menu/status/reveal panels render.

## Root cause (was: black screen)

16 B/tile (2bpp) font under the mode-1 text layer's 32 B/tile (4bpp) fetch:
tile 0 (empty cells) decoded as glyph0+glyph1 = **non-blank** -> BG0 painted
the whole screen at depth 43 with black pixels (CGRAM entries 0) -> invisible
but Z-blocking -> BG1 art (depth 42) lost every Z-test -> black screen.
Blank tile 0 in the correct 4bpp format is what makes empty cells safe.

## Durable facts (verified; trust these)

- **4bpp tile format**: as packed by `gen_ui_tiles.py` / gfx4snes
  `tiles_save()`; cache row bytes are palette indices; pixel index 0 is
  transparent; all-zero decode = BLANK_TILE = layer skips the cell (no Z write).
- **CGRAM words are `xBBBBB_GGGGG_RRRRR`** (blue high). The harness framebuffer
  and CGRAM->ScreenColors conversion are channel-faithful:
  `ScreenColors = SNES channels re-encoded R@bit10`. (The earlier
  "R/B mirrored framebuffer" handoff note was WRONG.)
- **Text layer fetches 32 B/tile** (TileShift=5) in mode 1. (The earlier
  "16 bytes/tile" handoff note was WRONG — it was the *symptom*, misattributed.)
- `consoleDrawText` map cell = `(char - 0x20) | 0x2000`; bit 13 = priority
  (text Zh=47 > art Zl=42; harmless). Glyph tile = char - 0x20 (tiles 0-95).
- Text layer VOffset=1 (library): text+panels shift 1 px up as a unit (#10).
- VRAM word layout (main.c): font 0x5000-0x55FF, boxes 0x5600-0x571F,
  text map 0x5800-0x5BFF, art tiles 0x1000, art map 0x6800, scratch 0x7800.

## Harness / tooling state (all in /tmp/opencode — EPHEMERAL)

snes9x 1.53 fork `/tmp/opencode/snes9x-1.53` (build `build/`): PATCH_FONTTEST/
CACHEFLUSH/PATCH_ART/PATCH_TXT/PATCH_TILE0 hooks, `[conv]/[conv0b]/[dt16]/[dtx0]`
probes, `<frame> DUMP=` scripts (`.vram .cgram .regs .regs2 .oam .wram .dsp
.ppu .ippu` sidecars), input scripts `"<frame> A"`, f=45/60/85 pv_* snapshots.
Gotchas: arm probe flags AFTER the cache flush; `Z1` is a macro (`#define Z1
GFX.Z1`); link list must include `tile.o`; frame hooks run at frame boundaries
(f=90 never fires in a 90-frame run — dump at f=88).
Rebuild: `g++ -O2 -std=gnu++14 -w -fpermissive -DMITSHM -include cstdint
-include unistd.h -I.. -I../apu -I../filter -c ../FILE.cpp` then full relink.
Run: `rm -f ~/.snes9x-headless/*.srm && timeout 120 ./snes9x-headless <rom>
<frames> <out.raw> <script>`.
**Consider porting the harness into the repo** (tools/harness) if UI debugging
continues — /tmp is not durable.

## Dead ends — do NOT re-test

INIDISP/blanking; static PPU/IPPU/OAM/regs state; VRAM churn; stale tile cache;
ZBuffer staleness; palette routing; CGDATA/ScreenColors staleness; stale ROM;
window-register writes; "CGRAM entry 0 zeroed" (transparent-by-design);
"16 B/tile text layer" (misread); "R/B mirrored framebuffer" (misread);
capstone 65816 mode (broken).

## Next

1. ~~User emulator pass~~ done 2026-12-09: boxes render correctly; the
   character-swap follow-up was caught on the user's emulator and fixed.
2. ~~Formalize build 010~~ done: archived `.sfc.010` = `pocketbotanica-v0.9.sfc`,
   ISSUES.md build log updated. Pushed (v0.11 = 7fa7a58; v0.12 = build 013 follow-up).
3. Open backlog afterwards: #10, #8, #3, #6, loop throttling re-check.
