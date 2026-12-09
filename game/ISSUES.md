# Pocket Botanica — Issues & Build Tracker

A running list of open issues, to-dos, and per-build observations.

## How this file works

- **Numbering scheme.** Every build gets a sequential **build number**
  (`001`, `002`, …) that matches `game/archive-builds/pocketbotanica.sfc.NNN`.
  Major-revision labels (v0.4, v0.5, v0.6, …) are noted on top of a build when
  one applies. The next build to be made is **012**.
- **Open Issues** below is the live backlog (things not yet fixed). Each item
  gets a stable `[#N]` id and a tag. Move an item to a build's section (and mark
  it Fixed) when it ships.
- **Build Log** has one section per build, **newest first**. Each section lists
  what changed and leaves an empty **Observations** area for the user to tack
  findings against that specific build.
- Tags: `[art]` `[audio]` `[render]` `[logic]` `[design]` `[polish]` `[build]`.
  Severity: `[blocker]` `[major]` `[minor]` `[cosmetic]`.

---

## Open Issues & To-Dos

| ID | Sev | Tag | Status | Summary |
|----|-----|-----|--------|---------|
| #3 | major | art | open | Production art: office/patio/basement/greenhouse backgrounds are still single-color placeholders. Title + windowsill shipped real art in build 009; the rest follows the same BG pipeline (see `IMPLEMENTATION_SPEC.md`). |
| #5 | minor | build | open | Pre-existing compiler pointer-qualifier warnings (~lines 1141, 1343–1362 in `src/main.c`) are ignored. Clean up when convenient. |
| #6 | minor | art | open | Art vibrancy/hue refinement backlog: pass shipped in build 010 (v0.9); refinement backlog continues. Wall hue cast still cooler than the v0.5 reference; the on-screen R/B mirror of pipeline PNGs is unresolved; remaining locations still placeholders (#3). Full experiment log, knobs and open items in `tools/art/PROGRESS.md`. |
| #8 | minor | art | open | Pre-existing artifact: vertical 2px-wide black dashed stripes at x ≡ 3,4 (mod 8), full screen height, over the art layer — visible in user emulator screenshots too, so not harness-only. Suspect systematic zero bits in the `.pic` sheet (index-0 pixels at columns 3-4) or an interlace-like fetch artifact. Present since at least v0.6; investigate with the art pipeline pass (#6). |
| #10 | cosmetic | render | open | The text layer carries VOffset=1 (library default), so text/panels sit 1 px higher than the art grid. Both text and panel cells share the layer, so the UI is internally consistent and the shift is visually negligible; zero it (consoleSetTextOffset / BG1OInMode) if a future screen needs pixel-precise alignment with art. |

---

## Build Log

### Build 011 — v0.10 (current)

- **ROM:** `game/pocketbotanica.sfc` (md5 `f31a9718fa79a0cacfb3e6c47804215d`)
  = `game/archive-builds/pocketbotanica.sfc.011` = `game/pocketbotanica-v0.10.sfc`
- **Date:** 2026-12-09
- **Changes:**
  - **Music:** new mainline track **"Garden Within"** (PR #1, DevonNekechuk):
    module `res/pocket_botanica_garden.it`, generator
    `tools/music/build_garden_it.py`; `main()` `spcLoad()` switched to it;
    musiclab track table reordered (Garden first, triangle variant dropped).
  - **Build fix (found while packaging):** `soundbank.asm` incbin's
    `soundbank.bnk`, but smconv (which writes the .bnk) only fired from the
    tracked-`.asm` mtime rule — after the merge checkout the .asm looked
    newer than the .it (same-minute mtimes), smconv was skipped and the ROM
    linked a **stale dawn-flute bank** (v0.10 ROM was byte-identical to v0.9).
    Both Makefiles now chain `.asm -> .bnk -> .it` so a stale bank always
    forces re-conversion.
  - **Repo hygiene (post-010):** README added (title art, build + pipeline
    docs); `start.md`/`inspiration.md` local-only; PVSnesLib toolchain
    untracked + `tools/setup_toolchain.sh` (pinned v4.8.0, sha256-verified);
    Makefiles resolve `PVSNESLIB_HOME` repo-relative; `linkfile` untracked.
- **Verification:** game + musiclab build clean; headless snes9x: no
  asserts, title art 43008/43008 px; bank size 14142 -> 14762 B (garden
  module embedded); user ear-check pending (harness muted).
- **Known issues in this build:** #3, #5, #6, #8, #10 (unchanged).
- **Observations:**
  - _(user: tack findings here — "Garden Within" first listen)_

### Build 010 — v0.9

- **ROM:** `game/pocketbotanica.sfc` (md5 `85fdd7e932dec304c3b2ff86f2753a0a`)
  = `game/archive-builds/pocketbotanica.sfc.010` = `game/pocketbotanica-v0.9.sfc`
- **Date:** 2026-12-09
- **Changes — text-readability UI rework (closes #1, #2):**
  - **Black-screen root cause** (introduced mid-rework): the generated font was
    emitted 16 B/tile (2bpp) while the mode-1 text layer fetches 32 B/tile
    (4bpp). Empty map cells then fetch a *non-blank* tile 0, so the text layer
    painted the whole screen at depth 43 with black pixels and Z-blocked the
    art layer behind it. Debugged to ground truth with an instrumented snes9x
    fork; format decoded and verified three ways (converter model, on-screen
    calibration tiles, gfx4snes `tiles_save()` source). Full writeup:
    `game/UI_REWORK_STATUS.md`.
  - `tools/art/gen_ui_tiles.py` now emits true SNES 4bpp planar tiles
    (32 B/tile, bit 7 = leftmost pixel, same packing as the `.pic` sheets):
    96-glyph binary font (tile 0 = blank so cleared cells stay transparent)
    + 9 FFVI-style panel tiles. Glyph mask source committed at
    `tools/art/font_glyphs.raw`.
  - Every letter tile carries a navy backing index (1) under the white ink
    (2) — a glyph cell *is* an opaque box cell (#1 fixed without a second
    layer); shading indices removed (#2 fixed).
  - Panels live in the text tilemap itself (chars 96..104 at VRAM 0x5600):
    one layer, one map, one DMA per frame. `text_commit()` fills leftover
    empty cells *and space cells* (`cell & 0x1FFF == 0`) inside panel rects
    with the fill tile, so nothing bleeds through.
  - Text palette fixed to SNES word format `xBBBBB_GGGGG_RRRRR`: navy
    `0x5862`, white `0x7FFF`, steel-blue border `0x6A08` (the previous
    RGB555-style constants rendered as dark maroon — the CGRAM word byte
    order confused the design pass).
  - **Character-swap follow-up:** the glyph mask grid holds chars 0x20-0x7F
    (space at cell 0) but the generator indexed cell i-1 for tile i, so every
    char rendered as glyph(c-1) ("Choose" -> "Bgnnrd"). Fixed to cell i;
    verified glyph-exact (16/16 + 11/11) on the slot screen. Also: the
    Makefile now tracks the generated res/*.inc files for src/main.obj — the
    toolchain's generic rule didn't, so a regenerated .inc silently left the
    stale object in the ROM once (the fix looked like it did nothing).
- **Changes — art vibrancy pass (from the post-009 un-archived section):**
  - Title + windowsill art re-quantized through `tools/art/prepare_art.py`
    with source saturation 1.35 and a post-quantize palette HSV stretch
    (1.25/1.25); Floyd-Steinberg dither prototyped and rejected (see
    `tools/art/PROGRESS.md` for the full experiment log E1-E9).
- **Verification (headless, snes9x fork, 256x224 RGB555 captures) + user
  emulator:**
  - Title art renders fully (43008/43008 counted px non-black; was 0).
  - Save-slot panel: navy fill (2,3,22) n=10619, white ink/border n=1561,
    steel mid-line n=480, art only at the intentional corner clips; all
    space cells inside the panel pure navy fill; every glyph pixel-exact vs
    the font mask.
  - Hub: status/menu/reveal panels + text verified via VRAM/WRAM map dumps
    and color census; user confirmed boxes render correctly on real/emulated
    hardware and the character-swap fix.
- **Known issues in this build:** #3 (remaining location backgrounds), #5
  (pointer-qualifier warns), #6 (art refinement backlog), #8 (stripe
  artifact), #10 (text VOffset=1).
- **Observations:**
  - _(user: tack findings here)_

### Build 009 — v0.8

- **ROM:** `game/pocketbotanica.sfc` (md5 `e3f9e600d287a49abbaacf3a3e161312`)
  = `game/archive-builds/pocketbotanica.sfc.009` = `game/pocketbotanica-v0.8.sfc`
- **Date:** 2026-12-07
- **Changes:**
  - **Music (closes #4):** "First Light" final arrangement is now the mainline
    track — flute melody (wav sustain-loop sample, one octave up,
    swell–sustain–release envelope) over a near-pure sine pad bed with subtle
    per-cycle drift; tempo 150 / speed 35 (~607 ms/row). Module
    `res/pocket_botanica_dawn_flute.it`, generated by `tools/music/build_dawn_it.py`.
    The standalone A/B/C listening ROM used to converge on it lives in
    `musiclab/` (flute / triangle / pollen tracks, A/B switch at runtime).
  - **Sample-index fix:** the dawn generator overwrote IT sample 11 (0-based
    10) while the voice actually reads IT sample 10 (0-based 9; smconv does
    `SampleIndex = Notemap[60].Sample - 1`). Every earlier waveform swap had
    landed in an unused slot — flute ≡ triangle, and the audible voice was
    pollen8's loop-off one-shot (the "sub-bass rumble").
  - **Title art:** resampled from `artwork_source/title_hires.png`
    (1448×1086 → 256×224, aspect-correct on a 4:3 display); replaces the
    corrupted conversion (black bands, upper-left holes).
  - **Windowsill art:** `artwork_source/windowsill_256x224.png` is now the hub
    background (was a single-color placeholder; narrows #3).
  - **Transparency fix:** in SNES mode 1 palette entry 0 is the transparent
    color for BGs; the old 16-color quantizations used index 0 as a visible
    art color, punching black-backdrop holes (the old title's "corrupted
    pixels, upper left"). Both images now quantize to 15 visible colors with
    index 0 reserved for an unused dummy.
  - **VRAM:** hub art tiles time-share the title region (0x1000, 32 KB): the
    title is boot-only and both screens re-upload tiles+map+palette on entry.
  - **Linker:** `data.asm` split into `.rodata_ws` / `.rodata_title` /
    `.rodata_misc` sections — 56 KB of art no longer fits one 32 KB bank.
- **Fixed in this build:** #4 (music final listen: user approved the
  flute + sine-bed arrangement in the musiclab and in-game).
- **Known issues in this build:** #1 (panel bleed on text rows), #2 (font
  fringe), #3 (remaining location backgrounds), #5 (pointer-qualifier warns).
- **Observations:**
  - _(user: tack findings here)_

---

### Build 008 — v0.7

- **ROM:** `game/pocketbotanica.sfc` (md5 `8b464630fbee462507e886366552dff7`)
  = `game/archive-builds/pocketbotanica.sfc.008` = `game/pocketbotanica-v0.7.sfc`
- **Date:** 2026-12-05
- **Changes:**
  - Music replaced with a purpose-built calm theme **"Succulent Dreams"**
    (`res/pocket_botanica_calm.it`): gentle melody + soft pads, no percussion.
    I–vi–IV–V, tempo 52, orders `[0,1,2,3,0,1,2,3]`, density 0.25 notes/row —
    a full replacement of the dense pollen8 patterns (the v0.6 "relaxed"
    re-arrangement still drummed because *every* pollen8 pattern is dense).
  - Original + archive preserved; generator committed at
    `tools/music/build_calm_it.py`. See `IMPLEMENTATION_SPEC.md` (Music).
  - Note: the calm player triggers a few SPC reads ≥ 0x10000 that snes9x 1.53
    asserts on; real hardware truncates them harmlessly (test-harness quirk,
    not a ROM defect — see the spec's emulator note).
- **Known issues in this build:** #1 (panel bleed on text rows), #2 (font fringe),
  #4 (pending final ear-check).
- **Observations:**
  - _(user: tack findings here)_

---

### Build 007 — v0.6

- **ROM:** `game/pocketbotanica.sfc` (md5 `0f0e8e761811e8f9fcef1c2e789123c8`)
  = `game/archive-builds/pocketbotanica.sfc.007` = `game/pocketbotanica-v0.6.sfc`
- **Date:** 2026-12-05
- **Changes:**
  - Title-screen upper-left corruption fixed (25 stray map cells remapped to a
    solid-sky tile; `title_bg.png` + source `Pocket_Botanica.png` refilled).
  - Save-slot menu centered; text panel reworked to a **solid dark slate box with
    a light 2px frame** (root cause of earlier misrenders was plane-major vs
    row-major 4bpp tile encoding — now row-major; panel uses its own palette
    group 4). See `IMPLEMENTATION_SPEC.md`.
  - Music re-arranged to a calm set: tempo 66, 16 orders using only patterns
    {14,15,16,17}. Original track preserved in `res/music_archive/`.
- **Known issues in this build:** #1 (panel bleed on text rows), #2 (font fringe).
- **Observations:**
  - _(user: tack findings here)_

---

### Builds 001–006 — (historical, pre-tracker)

Archived in `game/archive-builds/` (`.001`–`.006`). Not logged in detail here;
the tracker starts at build 007. Reference these by number if needed.
