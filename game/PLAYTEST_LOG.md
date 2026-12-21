# Pocket Botanica — Autopilot Playtest Log

Free-form headless playtesting session started 2026-12-19 (user-directed
autopilot; user will interrupt when ready to test again). Entries are
appended as bugs are found/fixed. ROM under test at start:
`3c6b20adcdede0064ca4b54d6da113f3` (clean build, pushed `1a1e83c`).

## User-reported seeds

1. Music stops looping at some point.
2. Day 2: forest minigame wouldn't start.
3. "Goodnight" screen is black background + text only; wants diffusion
   art: comfy bed in corner of log cabin, roaring fireplace, candlelight.

## Findings & fixes

### #35 — Hub music stops looping (~23s) — FIXED (headless-verified)

- Hub capture: steady RMS ~0.04 until ~23s, then flat stuck drone
  (RMS 0.0182, identical every second). DSP voice dumps at 40s/50s
  byte-identical → SPC sequencer stalled, not looping. Musiclab
  stalled identically → module data, not game code.
- Root cause: `tools/music/build_garden_it.py` put a note *release*
  and the next note on the same row/channel. smconv appends both
  events to the SPC row buffer, but `Module_ReadPattern` consumes at
  most one event per channel per row → stream desyncs into garbage
  flags/commands → sequencer freeze.
- Fix: generator now emits one event per (row, channel); notes win
  over releases. All 4 patterns decode consumed == spacing, zero
  commands. 90s capture steady (RMS ~0.035-0.038); final ROM re-checked
  at 23s/28s: RMS 0.0357/0.0359. Garden `.it` regenerated
  (md5 `8c2908f3…`); musiclab shares the file. ISSUES #35.

### #2 — Day-2 forest wouldn't start — NO BUG REPRODUCED headlessly

- Day-1 → sleep → wake → title → slot → Continue → hub Day 2 →
  forest scripted run: forest starts cleanly (7 trees, OAM tile 128).
  Sloppy-input variants (held A through wake/title, 4-frame holds)
  also reach the forest. `forest_enter` has no day/lock gate;
  `load_game` falls back to `new_save()` safely on bad magic.
- Likely device-side: a dropped/timed-out press on the wake → title
  → slot → Continue chain (4-frame holds lose ~2/3 of presses in the
  harness; `pad_keysdown` is edge-computed in the NMI ISR, so a tap
  landing on a lag frame is lost). No state bug found; no code
  change. Left open for user device re-test; if it recurs, latch
  pad edges in the ISR unconditionally (cf. #12 note).

### #36 — Goodnight cabin art — CODE DONE, art pending (human comfy run)

- Job written: `art/jobs/bg_sleep_cabin.json` (1152×864, seed
  20260001, `pb/bg_sleep_cabin`, out
  `artwork_source/sleep_cabin_hires.png`).
- `HAVE_SLEEP_CABIN` gated wiring (Makefile wildcard, own
  `.rodata_sleep` bank, placeholder `.as` stub + gitignore entry):
  `sleep_update` case 0 loads the cabin on BG2 under the
  "Goodnight..." text instead of `clear_bg()`; morning screen
  retains it; title case 0 overwrites with title art. Fallback
  build clean, 256 KB, md5 `4167edb5…`. Gated path proven headless
  with a stand-in asset, then removed. ISSUES #36.
- **SHIPPED 2026-12-19:** human ran the comfy job (source
  `artwork_source/sleep_cabin_hires.png`, md5
  `d97de65ec6ca9f7499000546fcf53389`, seed 20260001).
  `prepare_master.py` PASS (ΔE 0.0492/0.0779/0.1723, 15 colors);
  `validate_art.py` PASS (382/896 tiles). Clean rebuild with
  `HAVE_SLEEP_CABIN` flipped, no warnings, 256 KB, ROM md5
  `742e55952201d88add5188cf612022d1`; `sleep_cabin.pic` found in
  ROM at 0x18000. Headless dumps: Goodnight and Day 2 morning both
  render the cabin (bed left, fireplace + candle right, dusk
  window) under the text layer. Prepared PNG md5
  `4acc704dfbe393b96a3b2f8b5818121f`.

### #37 — Clear Cut banner (user-directed, 2026-12-19)

Programmatic wood-sign banner (not diffusion) over the forest
clearing: extruded gold/orange letters, ink outline, leaf/sparkle/dew
accents, 64 OBJ sprites. Headless-verified via `forest_twice.script`.
ROM md5 `1035e0dd…`. ISSUES #37.

**Follow-up (user emulator screenshot, 2026-12-19):** top/bottom
strips garbled + bare white-on-blue dew/prompt lines. Root causes:
banner at VRAM 0x0800 clobbered BG2 art tiles 0x1000-0x1800 (canopy/
edge art) and a single 8 KB DMA garbled tiles 183-255. Fixed: banner
moved to word 0x0000 (invalidates drop sheet), upload split into two
4 KB halves, dew/prompt boxed with `text_panel(1,9,30,6)`. Headless
dump 14: 0 bad tiles, art byte-identical to forest-only dump.
ROM md5 `ff6b54bc…`.

### #38 — Second Clear Cut garble + Goodnight banner (user reports, 2026-12-20)

Clear Cut banner garbled on second play: `clearcut_gfx_loaded` never
reset by plant/drop/forest uploads. Fixed by invalidating banner flags
from every OBJ set loader. Goodnight: bare white-on-blue text replaced
with a programmatic night-sky OBJ banner (moon/stars/Zzz, indigo plank)
over the cabin; morning case 2 clears the banner OAM. Headless:
goodnight case 0 + second Clear Cut both 0 bad VRAM tiles, exact OAM
grids. ROM md5 `7e3554dd…`. ISSUES #38.

### #39 — Banner/text-box corruption on SuperZSNES (user report, 2026-12-20)

Triage: headless snes9x rendered both banners cleanly; corruption was
core-specific. Root cause: `oamInitGfxSet` reprograms channel 7 for the
palette DMA immediately after starting the tile DMA, and the NMI
text-map DMA can be pending at upload start — deferred-DMA cores fire
transfers with swapped $43xx/$2116 regs. Fixed with vblank-sequenced
`dma7_vram`/`dma7_cgram`/`obj_set_upload` (pointer split via
`dmaMemory` union) for all five OBJ set loaders. Headless: VRAM +
CGRAM byte-exact vs .pic/.pal for forest, clearcut, goodnight, water;
second Clear Cut clean. ROM md5 `95bce76a…`. ISSUES #39.

### Morning text below cabin, white only (user-directed, 2026-12-20)

Sleep case 2 text moved from rows 8/10 to rows 22/24 (cabin art is
solid ink from y=168) and rendered with a new transparent-backing
font variant (`ui_font_clear_bin`, `gen_ui_tiles.py` backing=0),
uploaded to VRAM 0x5000 via `dma7_vram`; normal font restored on
wake. Headless: morning font VRAM byte-exact vs clear variant, title
font restored byte-exact. ROM md5 `cef0181b…`.

### Vesey's Catalog (user-directed, 2026-12-20)

Encyclopedia reworked into a full-screen "Vesey's Catalog": one
species per page, D-pad L/R page flips (wrap 0..39), B back. Stage
panel draws all 4 family stage sprites (plant_gfx_offset(sp, 0..3))
with Leaf/Sprout/Young/Bloom captions; info panel shows name, set,
family, growth, description. Undiscovered pages show ???. Menu entry
renamed "Vesey's". Headless `catalog.script`: page 1 (Barrel Cactus,
planted to discover) OAM grid exact for all 4 stages; page 0 ???
verified. ROM md5 `812d3094…`.

### Catalog dedicated background (#40, 2026-12-20)

Human ran `art/jobs/bg_catalog.json` (seed 20260002, source md5
`ebc5c794…`). `prepare_master.py` PASS (deltaE 0.0397/0.0621/0.0873,
12 colors); `validate_art.py` PASS (158/896 tiles); prepared PNG md5
`502377d6…`. Sprite x re-aligned to the four pot stands in the art
(centers 74/110/146/182, x=66+s*36); stage captions staggered over
rows 10/11 to fit 36px pot spacing. Headless: catalog art VRAM
0x1000 byte-exact (158 tiles), clear font byte-exact, stage OAM grid
exact; B-exit restores hub art (0 bad windowsill tiles) and normal
font. ROM md5 `9f952ef4…`.

### Basement Grow Room (user-directed, 2026-12-20)

Second location live, per user decisions: unlock day 2 (was 50),
8 slots (was 16, SAVE_VERSION 2->3), pure slot expansion (no LED
mechanic). Art: user-supplied `Pixel-Art Grow Shelf Workshop.png`
(source md5 `56176684…`, already plant-free) -> prepare_master.py
PASS (deltaE 0.0584/0.0902/0.2272, 15 colors) -> validate_art.py
PASS (773/896 tiles) -> gfx4snes (in ROM at 0x10000). Per-location
slot rows: `loc_slot_y` (Basement {118, 130} measured off the tray
surface/plank front edge; others keep Windowsill {134, 152});
draw_plant_sprite + water droplets take loc. L/R shoulder travel in
hub main was already implemented and now reaches the Basement.
Headless `basement.script`: day-2 unlock banner, basement VRAM
byte-exact (773 tiles), planted sprite OAM exact at (42, 102).
ROM md5 `6dfb90b9…`.

### Goodnight banner: title overdraw + readability (user-reported, 2026-12-20)

(1) Banner persisted over the title screen after waking: `title_enter`
never cleared OAM (title case 0 reloads BG only). `clear_oam()` added
to `title_enter`. (2) Readability: letter face gradient
cream->gold->gold_dk->water sank the bottom half of each glyph into
the dark plank; `build_goodnight_banner.py` now draws a bright cream
face (gold floor shadow only) with gold_dk extrusion. Headless:
morning banner VRAM byte-exact + exact OAM grid; title after wake
shows 0 OAM entries. ROM md5 `8bbbec50…`.

### 4 slots per location (user-directed, 2026-12-20)

Windowsill 8 plants was crowded; Basement plants off-center. All
locations capped at 4 slots (one row); SAVE_VERSION 3->4. Per-location
geometry measured off prepared art: `loc_slot_x`/`loc_slot_y`
(Windowsill {50,96,142,188} @ y=138 centered in the visible tabletop
strip; Basement {64,107,149,192} @ y=120 spanning the tray 43..213).
draw_plant_sprite + water droplets use the loc helpers. Headless
`four_slots.script`: Windowsill and Basement OAM exact at the new
positions. ROM md5 `5eb23435…`.

### Freeplay round (headless, 2026-12-20)

Exercised: hub/arrange (plant, swap, seed list), water (Windowsill +
Basement droplet geometry, result, empty-shelf prompt), shop (buy x2,
detail panel), catalog, forest (pips/stump), sleep->day 2->travel->
Basement, title slot select/Continue. No crashes; all verified flows
work. Findings (suggestions, not yet fixed):

1. **Shop equipment is a money sink.** Buying Pot/Soil/Fert/Decor only
   increments `pots_owned`/`soils_owned`/`fertilizer`/`scenery_owned`
   (main.c:2629-2640); nothing reads them. Worse, "Pot: Sturdy +1 slot
   pot." contradicts the new 4-slot cap. Either implement effects
   (pot = +1 slot? soil = faster growth, fert = adjacency bonus) or
   hide equipment until effects land.
2. **Stage names disagree between screens.** Arrange `stage_text` =
   Sprout/Growing/Almost/Mature; Catalog captions = Leaf/Sprout/Young/
   Bloom (art stage 0 is a leaf cutting). One vocabulary please.
3. **Watering an empty shelf burns the day.** Prompt offers "0 plants:
   +1 dew each." and confirming sets `watered_today`, locking the
   location for 0 dew. Disable watering (or show a "no plants" note)
   when `nplants == 0`.
4. **Polish nits:** "Watered 1 plants!" (pluralize); Arrange grid
   panel rows 4-11 now hold a single row of 4 slots (empty space
   below); hub footer/D-pad paging code for >8-slot locations is dead
   since the 4-slot cap (harmless, could be removed).

### Freeplay suggestions implemented + Clear Cut jingle (2026-12-20)

(1) Shop now stocks seeds only (equipment entries 40+ hidden until
effects exist; buying them only incremented unread counters).
(2) stage_text unified to Leaf/Sprout/Young/Bloom (Catalog/art
vocabulary). (3) Watering an empty shelf shows "No plants here."
and does not burn the day. (4) "Watered 1 plant!" pluralization;
Arrange panels tightened for the 4-slot single row; dead >8-slot
paging removed. Also found+fixed: transition exit left forest art
on BG2 behind the hub menu (load_location_bg now called on exit).

Victory jingle: tools/music/build_jingle_it.py (flute arpeggio
C5 E5 G5 C6 E6 D6 C6 + C-major pad chord, 16 rows, speed 6 /
tempo 200, from the First Light module) -> res/clearcut_jingle.it
(smconv MOD_CLEARCUT_JINGLE; Makefile pins soundbank.h as a
main.ps prerequisite so the new constant is never stale). spcLoad
is asynchronous (~105 frames), so a jingle_wait hold (160 frames)
precedes the countdown/A-skip in transition_update; hub theme
resumes after. Headless PB_AUDIO: exact pitch sequence 21.9-23.1s,
one-shot, silence until hub theme at 27.2s. ROM md5 `49e0f81b…`.

## Pending

- #36 art generation (human) → prepare/validate/gfx4snes/dump.
- #30 device review (pan fix, headless-verified only).
- #28 three new locations (after playtesting/art review).

## Dec 20 (evening) — 32x32 potted plants, basement reposition, dither, wood header

32x32 plant window (OBJ_LARGE): gfx4snes -s 32 + repack_plant32.py
(sprite-contiguous 16 tiles/sprite, 128x32 chunk fold model verified
against marker sheets). Window loader bug found headless: dst stride
was 0x200 WORDS (1024 B) vs the 16-tile (512 B = 0x100 words) slot
stride, so slot 1 DMA'd to word 0x0A00 while OAM pointed at 0x0900
(slot 1 zero, slot 2 holding slot 1's sprite). Fixed with
linker-resolved plant_src_tab/plant_dst_tab (stride 0x100); window
now byte-exact vs repacked .pic for hub, basement, catalog.
plant_stages.png regenerated at 32x32 with programmatic pots:
stage 0 glass jar, stages 1-3 clay pots (v2 diffusion job
art/jobs/spr_plant_stages_v2.json awaits human comfy run).
Plant sheet moved to its own .rodata_plants bank (16 KB overflowed
bank 0). dma7_vram/dma7_cgram double-wait both ends (stale NMI flag).

Basement: loc_slot_x {70,108,148,186} @ y=112, clear of the tray
front lip. Catalog sprites y=36, x=58+s*36.

Dither: 4x4 Bayer, 25%->75% top->bottom, BOX_FILL/BOX_FILL2 in
text_panel + text_commit empty cells.

Wood-plank hub header (rows 0-2): 39-glyph wood-backed font
(ui_font_wood_bin) + HDR_TOP/FILL/BOT plank tiles. Three bugs
found headless: (1) append_u16 returned n after the reverse-copy
decremented it to 0, so day/dew digits were overwritten by spaces;
(2) loc_short mixed-case names not in the uppercase charset;
(3) header font at word 0x4800 is below the BG1 tile base 0x5000
(negative tile index) - moved to 0x6000 (text index 256). Wood
palette idx 7/8/9 re-authored as true RGB555 browns (0x1551 /
0x0CC9 / 0x225C; the previous hex values were blue-dominant).

Verified: clean rebuild, 256 KB ROM md5 `cb45b1f99092bcebc1e2ebd7ae3d5893`,
plant_stages.pic (16384 B) in ROM at 0x30000; headless four_slots
(hub + basement window byte-exact, header "DAY 2 DEW: 10
WINDOWSILL/BASEMENT"), catalog page 1 (stage sprites 8-11), forest_twice
(second visit clean), water_anim prompt. Pending: user emulator
review; #30 device review; v2 pot-baked diffusion (human).

## Dec 21 — playtest sweep on 32x32 build (f762cd5)

- water_timeline: droplet fall/splash over 32px plants, "Watered
  2 plants!" result renders (ISSUES #25 still fixed).
- New tools/harness/scenes/sleep.script: Goodnight banner over
  cabin; morning "Day 2 / A or START: wake up" white in the black
  letterbox below the cabin, banner persists; wake -> clean title.
- New tools/harness/scenes/shop.script: buy x2 deducts dew
  (10->9->8), B returns to hub. Item list uses 4-char species
  codes by design (full name in detail panel) - not a bug.
- New tools/harness/scenes/catalog2.script: BUG FOUND - fresh
  save showed Found: 0/40 and starter species 8 (Echeveria)
  undiscovered. Root cause: discover_species() only fired on
  seed planting in Arrange; new_save() never marked starter
  plants 1/8. Fixed: discover_species(1)/(8) in new_save() +
  sanitize_save() marks every planted species (heals old saves).
  Re-verified: Found: 2/40, Echeveria 4 stages render.
- forest_pip: pips decrement, stump renders correctly.

## Dec 21 — user hitbox marks applied

Diffed artwork_source/*_hitbox_base.png pixel-for-pixel against
game/res/ (marks all exactly (224,27,36), 4 boxes per image).
Bottom line = pot-base y, centers = placement; widths/heights
ignored. Windowsill: centers {57,105,157,206} @ y=144 (bottoms
143-145). Basement: centers {74,107,149,185} @ y=111 (all
bottoms 111). Replaced measured values (Windowsill {50,96,142,
188} @ 138; Basement {70,108,148,186} @ 112). Headless
four_slots: OAM x=center-16, y=base-32 exact on all planted
slots; pots visually on the tabletop/tray. ROM md5
26de21ac0bdb9e86841a89acb0fa29a5.

## Dec 21 — dither + wood header rework (user-reported: dither
## "completely broken", header low quality / clobbering ornaments)

Dither root cause: dither_tile() density was computed on a 0..255
scale (64..179) but compared against 4x4 Bayer values 0..15, so
`bayer < density` was always true - every panel fill cell was
BOX_FILL2, no dither at all (and idx 6 was a grey-teal clash).
Fixed: density on the Bayer scale, 3 (~19%) top -> 7 (~44%)
bottom, and idx 6 re-authored one step lighter than idx 1
(0x5C83, r3 g4 b23 vs r2 g3 b22) for a faint speckle gradient.

Header: inset to cols 3-28 (x 24..231) so the plank no longer
covers the corner flower/leaf ornaments (dense ornament pixels
end at x=25 left, start at x=231 right). Detailed plank tiles:
highlight/shadow rows, grain streaks/dips, board seams via
HDR_FILL_B variant every 6 cols, HDR_END end caps with nail
heads (right cap mirrored; HDR_END_R hardcoded 175 because
tcc/816-opt folded `HDR_END | 0x40` back to 111). Glyph backing
is grainy (idx 7/8/9/10/11, highlight top row, shadow bottom
row, per-glyph grain/knot pattern). Wood palette re-authored:
mid 0x156A, dark 0x0CCA, hi 0x267C, streak 0x1DF7, knot 0x0866
(SNES CGRAM is xBBBBB_GGGGG_RRRRR). Compact format
"DAY %d DEW:%d %s". No Comfy image needed: the glyph row shares
the plank tiles, so programmatic grain stays coherent.
Headless verified: header inset + ornaments clear on Windowsill
and Basement; panel dither reads as subtle gradient. ROM md5
21c954973a7e86b73087b8474a50852d.

## Dec 21 — five-issue triage (user-reported)

1) Panel dither macroblocks: D0-D3 flat-shade tiles switched per
   panel row produced 8x8 bands. Replaced with two 8x8-Bayer
   pixel-speckle tiles (D0 ~12% / D1 ~31% idx 6), level 0->1 only.
   Box tiles moved to VRAM 0x6300 (BOX_TILE_BASE 304) to fit.
2) Wood header: brighter RGB555 wood palette (mid r20 g12 b5, hi
   r28 g17 b8...), three plank tones (FILL/FILL_C/FILL_B seams
   every 3 cols), grainy glyph backing (streaks/dips/knots).
3) Pots/jars invisible - ROOT CAUSE: repack_plant32 used 4x4
   row-major order, but the hardware fetches 32x32 subtile (c,r)
   as tile base + c + 16*r. Rows 1-3 fetched neighbours' tiles.
   Fixed: repack stores 64-tile-pitch layout (32KB per 16-sprite
   half, sheets A/B, own banks); plant_window_load DMA's 1024 B
   per sprite into 4 slots of 0x80 words. Offsets applied at
   runtime (dma7_vram_off, bank-carry) after link-time symbol+offset
   overflowed 16 bits. ROM enlarged 256KB -> 512KB (ROMBANKS 16,
   ROMSIZE 09; LoROM max 1MB, HiROM 2MB). stamp_pot jar-highlight
   dead-code bug fixed; sheet regenerated (gate PASS). Headless:
   VRAM slot decode shows jar/pot; hub/catalog/basement pots
   visible.
4) Shop: merchant plant sprite at (16,72) overlapped the detail
   panel (OBJ priority 3 > text layer). Sprite removed; panels
   own the screen.
5) Location reveal: moved below the wood header (panel row 3,
   h=3, centered name, no dashes; h=4 only when announcing an
   unlock). Headless verified on Windowsill + Basement.
ROM: 512 KB, md5 1f7feeca06cbd5d781d32bb981df0825.

## Dec 21 — pot corruption root cause + wood banner Comfy pipeline

Pots/jars squashed in Windowsill, corrupted in Basement (user
screenshots, reproduced headless): the 64-tile pitch-64 repack was
right, but plant_window_load DMA'd 1024 B per sprite - only 32 of
64 tiles (rows 0-1); rows 2-3 stayed stale. Fixed: upload 2048 B.
Window moved to VRAM 0x0080 (slots 0x0080/0x0480/0x0880/0x0C00,
last ends exactly at 0x1000; clears the 8 droplet tiles at 0x0000).
Headless: full 32x32 plants with jars/pots on Windowsill + Basement.

Wood banner: Comfy job art/jobs/ui_wood_plank.json (seed 20260006,
1152x96 plank strip) + tools/art/build_wood_tiles.py (area-average
downscale to 256x24, quantize to wood indices 7-11, emits
ui_wood.inc: top 32 + mid 8 + bot 32 tiles). HAVE_WOOD_TILES gated
(VRAM 0x6C00, bases 448/480/488); fallback = programmatic HDR_*.
Pipeline validated with a synthetic texture (textmap rows use
texture tiles, caps intact); awaiting human comfy run.

## Dec 21 — Comfy wood plank live (ui_wood_plank.json, seed 20260006)
Human ran the job (artwork_source/wood_plank.png md5
4225ecd464af5401ba53ca0e3b725af7, 1152x96). build_wood_tiles.py
first pass collapsed to 3 shades and speckled green: palette decode
error - text_pal_ext idx 9/10 are greens (leaf accents), only 7/8/11
are browns. Fixed quantizer to {7,8,11} + Bayer dither, and
header_font_tiles glyph backing 9/10 -> 7/8 (green fringe around
letters). Headless: wood VRAM byte-exact vs ui_wood.inc, green px in
header 183 -> 43 (caps only). ROM md5 3fd3558945fb79db2001ea38b68566c9.
Note: headless framebuffer dump drops the top scanline (y=6 shows
tile row 7) - harness artifact, not a game offset; no scroll set.
