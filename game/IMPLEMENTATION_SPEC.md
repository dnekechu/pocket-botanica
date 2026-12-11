# Pocket Botanica — Implementation Spec (v0.4 → v0.7)

## Current Status (v0.7) — calm theme + text panels

**Build**: `cd game && unset PVSNESLIB_HOME && make` → `game/pocketbotanica.sfc`
(262144 B); copies: `game/pocketbotanica-v0.7.sfc`,
`game/archive-builds/pocketbotanica.sfc.008`.

### Title screen art fix (upper-left corruption)

The stray desk/plant patch in the title art's upper-left was baked into the
exported assets, not a render bug. Fixed surgically (gfx4snes binary
unavailable): `/tmp/opencode/fix_title_art.py` remapped the 25 stray map cells
in `res/title_bg.map` to a solid-sky tile appended to `title_bg.pic`, patched
`title_bg.png`, and flat-filled the stray rect in the high-res source
`Pocket_Botanica.png` so a future re-export stays clean. Row 0 (the letterbox
bar) is untouched.

### Music: purpose-built calm theme "Succulent Dreams" (v0.7)

- Shipped module: `res/pocket_botanica_calm.it` (title **Succulent Dreams**).
  Built for calmness — *gentle melody + soft pads, no percussion*. It reuses
  pollen8.it's proven scaffolding (samples, instruments, BRR data and every byte
  offset untouched) and replaces **only** the pattern section, the order table
  and the tempo, so the soundbank conversion stays byte-stable.
- Why a new track instead of another re-arrangement: every prior candidate was
  derived from pvsneslib's energetic demo "pollen resurrection" (pollen8.it),
  whose patterns are **all** dense (~1.4+ notes/row × 8 channels) and read as
  machine-gun drums no matter how they are re-ordered or slowed. The v0.6
  "relaxed" pass (tempo 66, only the least-dense patterns {14–17}) still drummed,
  so v0.7 replaces the pattern content entirely.
- Composition: I–vi–IV–V (Cmaj–Amin–Fmaj–Gmaj), one chord per pattern, 4 unique
  32-row patterns; orders `[0,1,2,3,0,1,2,3]` (two cycles). Pads = open fifths on
  ch0 (root) + ch1 (fifth), instrument 6 "lp rectangle" @ vol 0x22, re-struck at
  rows 0 and 16. Melody = sparse stepwise line on ch3, instrument 10 "quiet
  3-step" @ vol 0x2a, ~1 note per 8 rows. Tempo 52, speed 3. Overall density
  **0.25 notes/row** vs the old track's 1.4+.
- Soundbank symbol: `MOD_POCKET_BOTANICA_CALM` (size 38554 B; see `spcLoad` in
  `src/main.c`). `spcPlay(0)` / volume / loop behaviour unchanged (player loops
  the single module; default = restart from beginning).
- Generator: `tools/music/build_calm_it.py` — regenerates the .it deterministically
  from `res/pocket_botanica.it` (edit there to iterate on the music, then rebuild).
- Original kept twice: `res/pocket_botanica.it` (untouched in place) and the
  durable archive `res/music_archive/` (`pocket_botanica_energetic_v1.it` +
  matching standalone `.spc` + `MUSIC_ARCHIVE.md` with exact restore steps:
  point `AUDIOFILES` in the Makefile back and switch the `spcLoad` symbol). The
  interim v0.6 `res/pocket_botanica_relaxed.it` is left in place but superseded.
- Constraint: only ONE module fits in the soundbank — each reserves a 28 KB
  echo region (two modules = ~88 KB > the ~58 KB available), which is why the
  calm track replaces the active module instead of coexisting.

#### Emulator note: SPC700 address overflow (snes9x 1.53)

- The calm player issues a handful of reads at SPC addresses ≥ 0x10000
  (0x10001–0x1000A). snes9x 1.53 **asserts** on these (`apu/SNES_SPC.cpp`), which
  can look like a crash. On real SPC700 hardware the 16-bit address bus simply
  truncates/wraps these to low RAM, so they are harmless; the player performs all
  its correct I/O reads in parallel and the music plays. Verified with a
  hardware-accurate 16-bit truncation in the test emulator: the ROM runs 3000
  frames cleanly with key-on note triggers firing on the pad/melody voices. This
  is a test-harness quirk, not a ROM defect.

### Text panels (readability over the background art)

- `text_panel(x, y, w, h)` writes a bordered, shaded panel into the RAM text
  map and is called on every text screen: slot select/confirm, hub status +
  menu + reveal banner, arrange, water, shop, encyclopedia, forest, transition.
- Box tiles: nine 8x8 4bpp tiles (fill / 4 edges / 4 corners) in
  `box_tile_gfx[]`, uploaded once at init to VRAM `0x5600` (chars 96..104,
  the gap right after the 96-glyph font block). Map cells use attribute
  `0x3000` = **palette group 4** (map bits 10-12 = 4) + the priority bit.
- **SNES 4bpp tile bytes are ROW-MAJOR**: each of the 8 rows is 4 consecutive
  bytes (plane0, plane1, plane2, plane3), bit 7 = leftmost pixel. An earlier
  build wrote them plane-major (8 bytes/plane) and every panel misrendered as
  stripes; that encoding — not the palette — was the bug. Verified by decoding
  the font glyphs both ways (row-major decodes cleanly).
- Color indices: only index 0 is transparent; `0x0000` palette words render as
  opaque black. The font owns index 1 (white) in group 0, so the panel uses its
  own group 4 (`panel_pal[]`, uploaded at `dmaCopyCGram(..., 64, ...)`):
  word 5 = dark slate fill (index 5, plane0+plane2), word 8 = light frame
  (index 8, plane3). Frame bars are 2px along each panel edge.
- Known limitation: `consoleDrawText` rewrites the text cells to group 0 with a
  transparent background, so the panel fill does not show *behind the glyphs
  themselves* (thin art bleed on text rows). A fully clean box would need the
  panel on a layer below BG1; acceptable for v0.6.

### Verification notes / harness limitations (v0.6)

- Data-level verification passed: headless DUMP files confirm the text-map
  cells, the box-tile pixel data and the CGRAM palette words all match intent
  byte-for-byte, and the full input flow runs without hangs.
- Harness frames are the ground truth (the user's emulator reproduces them
  exactly). The solid dark panel + light frame + white text are confirmed in
  frames; the only residual is the text-row bleed noted above.
- Tooling: harness frame files are **BGR555** (`/tmp/opencode/raw2png.py`
  fixed accordingly); the `.vram`/`.cgram` dumps are reliable.

## Historical Status (v0.5) — DONE

**Build**: `cd game && unset PVSNESLIB_HOME && make` → `game/pocketbotanica.sfc` (262144 B, 8×32 KB banks); also copied to `game/pocketbotanica-v0.5.sfc`. (Makefile line 1-3 has an *inverted* `PVSNESLIB_HOME` check — the env var **must not** be set.) Deliverable build: **v0.5**.

### ✅ v0.5 title-screen hang + rendering fix — VERIFIED (supersedes the "video_setup" notes below)

The previous per-frame `video_setup()` pattern (`setMode` + `setScreenOn` at all 11 screen sites) plus a per-frame `consoleInitDefaultText()` made the v0.5 title screen **hang** (no NMI re-enabled after `spcBoot`), **flicker** (brightness forced to 0 + mid-frame font DMA) and **render incorrectly** (large VRAM uploads dropped during active display; title tiles at 0x8000 wrapped to 0x0000). Fixed by:

1. **One-time init in `main()`**: `consoleInit()` → `spcBoot()`/`spcSetBank`/`spcLoad` → `consoleSetTextGfxPtr/MapPtr/Offset` + `consoleInitDefaultText(0)` → `video_init()` (`setMode` + BG1 pointers + BG3 disable; also re-enables the NMI/auto-joypad that `spcBoot` cleared) → `succ_gfx_load()` → `clear_oam()` → `setScreenOn()`. `spcBoot()` is **never** called again — it clears `$4200`/NMI and would hang `WaitForVBlank()`.
2. **Final VRAM layout** (everything < 0x8000; BG char bases 0x1000-word aligned, tilemap bases 0x400-word aligned): sprites 0x0800–0x0A00 (OAM tile 128); title tiles 0x1000–0x39B0; hub art tiles 0x4000–0x45C0; font 0x5000–0x5600; visible text map 0x5800–0x5C00; shared art/title map 0x6800–0x6C00; throwaway text scratch map 0x7800–0x7C00. Title tiles moved **0x8000 → 0x1000** (the PPU address is 15 bits, so 0x8000 wraps to 0x0000).
3. **Forced blank for large uploads**: `load_background()` and the title-art load run under `setScreenOff()`/`setScreenOn()` — the PPU ignores VRAM writes during active display (the headless harness sets `BlockInvalidVRAMAccessMaster`, matching real hardware).
4. **Text layer**: initialized once in `main()`. `text_overlay()` now only clears the RAM map (`scr_txt_font_map`, 16-bit stores) and sets `scr_txt_dirty`. The NMI is pointed at a **scratch** map (0x7800); a new `text_commit()` — called immediately after `WaitForVBlank` — DMAs the finished 0x800-byte map to the visible map (0x5800), so a long render that overruns into vblank cannot DMA a half-built map over the visible one.
5. **Map-size bug**: `(&x_mapend - &x_map)` is computed in `unsigned short` units (half the byte count); all map sizes now use `(u16)((u8 *)&x_mapend - (u8 *)&x_map)`.
6. **RNG bug**: the old LCG stored a 32-bit-multiplier result in a `u16` and returned `>> 16` (always 0), so every "random" value was 0 (the shop always stocked Aloe). Replaced with a 16-bit LCG (`state = state*25173 + 13849`).
7. **BG2 re-enable**: `bgSetEnable(1)` after art loads (sleep's `clear_bg()` disables BG2).
8. **Shop/Enc text overflow**: item list + control hints shortened to stay within 32 columns (cursor `>` at col 16, labels at col 18; two-line footers).

### ✅ All 6 bugs fixed + 4 stubbed modes implemented
1. **Arrange mode** — grid nav, SELECT/PLACE swap, PLANT from seed stock; discovery on first planting; SPEC 1 info panel; footer "D: move   A: act   B: back".
2. **Water mode** — once/day/location via `save->watered_today` bitmask (reset in `sleep_update` case 1); stage<3→stage++, stage 3→seed_stock++; dew += plants + same-species 4-neighbor pairs; 45-frame anim; already-watered guard; SPEC 2 summary.
3. **Shop** — merchant (succulent_01 stand-in); 5 random distinct items from pool of 44; A buy; X sell 1 seed at half price (ceil); B leave; non-blocking; footer "D: pick   A: buy   X: sell   B: leave". (SPEC swap noted: `MENU_SHOP`→shop.)
4. **Encyclopedia** — 40 species, 8/page × 5 pages; `set_number = species/5 + 1`; growth 4 days; "???" undiscovered; silhouette placeholder; stats "Found: X/40   Sets: Y/8"; L/R page, A info, B back. (SPEC swap noted: `MENU_ENC`→encyclopedia.) Discovery on first planting; `new_save` does NOT preset discovered flags.
5. **Location backgrounds & scene switching** — L/R travel cycles unlocked locations; `hub_dirty` re-load; 180-frame reveal banner; "New location unlocked!" on `save->day == location_unlock_day[loc]`; unlock days {1,10,25,50,100}; slot counts {8,8,12,16,20}. (Per-location art intentionally NOT built — backgrounds are single-color placeholders; production art will be supplied later. WindowSill art used as fallback.)
6. **Plant sprite system** — succ gfx uploaded once (`succ_gfx_loaded`); `plant_gfx_offset()` → 128 (sprite tile 128 at VRAM 0x0800); sprite palette OBJ group 0. (Per-species growth-stage art pending.)

### ✅ Bugs 1-6 fixed
1. moved `slot_x/slot_y` to file scope. 2. single input pass per frame. 3. `oamInitGfxSet` called once (`succ_gfx_loaded`). 4. `consoleDrawText` character units (col 0-31, row 0-27); menu rows 20-25; row26 footer; "Day N  Dew: X" row0; location name row1. 5. sleep waits for **A or START** only. 6. forest all-trees-down → `clear_oam()` + `TRANS_CLEARCUT`, `transition_timer=120`, dest `STATE_HUB`, renders "CLEAR CUT!! / Earned %d dew!".

### ✅ SAVE_SIZE
`savegame_t` = **200** bytes at v0.12+ (magic u16 + version u8 added, dead fields
removed; tcc-816 even-pads; verified via generated asm); `SAVE_SIZE=sizeof`; 2 slots =
400 B ≪ the 1 KB SRAM the header declares (CARTRIDGETYPE 02 / SRAMSIZE 02). Pre-v0.12
structs were 206 B and carried no magic/version - they are rejected on load (new game). Initial state: dew=10, day=1, Windowsill, plants[0]=species1 st0, plants[1]=species8 st0, seed_stock[1]=3, seed_stock[8]=3, discovered clear.

### ⚠️ Rendering fix (v0.5 regression: text + sprites invisible) — SUPERSEDED by the title-hang fix above
> **Note:** the architecture described in this section (per-frame `video_setup()`, title tiles 0x8000, font 0x3000 / text map 0x6800, per-frame `consoleInitDefaultText`) was the *intermediate* state and is what caused the title hang/flicker. It has been replaced — see "v0.5 title-screen hang + rendering fix" at the top. The root-cause list below is still valid history.

Root causes found in PVSnesLib source: (a) `consoleInit` was never called → `consoleVblank` NMI (text-map DMA) never hooked + OAM/text pointers uninitialized; (b) `consoleInitDefaultText` does NOT set hardware BG1 pointers; (c) art was on **BG1** which shares one map with the text layer; (d) art tiles 0x4000/0x0000 + sprite tiles 0x0000 clobbered font/text-map/art-map VRAM; (e) `consoleInitDefaultText` re-DMAs font palette to CGRAM 0-15 clobbering art palette; (f) `consoleInitDefaultText` calls `setBrightness(0)`→`DSP_FORCEVBL`; a restore `setScreenOn()` is required after drawing; (g) `consoleInitDefaultText` map-palette + art palette placement.

**Architecture (mode 1, `setMode(BG_MODE1,0)`):** hw BG mode 1; **BG1 = text** (font tiles 0x3000, text map 0x6800, palette group 0 / CGRAM 0-15); **BG2 = art** (tiles 0x4000 windowsill / 0x8000 title, map 0x1000, palette group 1 / CGRAM 16-31, tilemap palette bit10→1 patch); **OBJ sprites on** (tiles 0x0800 / tile 128, OBJ palette group 0 / CGRAM 128-143); BG3 disabled.

**Important correction vs. initial assumption:** this PVSnesLib's `setMode(BG_MODE1,0)` writes `$2105 = 0x01` (mode **1**, not "hw mode 9") and `REG_TM($212C) = BG1|BG2|BG3|OBJ = 0x17`; hardware BG mode comes only from `$2105` bits 0-2; **BG2 is 16-color in mode 1 with no extra register change**; **OBJ enable is `REG_TM` bit 4**, not `$2105`. `bgSetEnable/Disable(n)` OR/AND `1<<n` in `REG_TM` (n: 0=BG1,1=BG2,2=BG3,3=BG4,4=OBJ). Correct per-frame pattern here is simply `setMode(BG_MODE1,0); bgSetGfxPtr(0,0x3000); bgSetMapPtr(0,0x6800,SC_32x32); bgSetDisable(2); setScreenOn();` (factored as `video_setup()`, applied to all 11 sites). NOT `REG_TM &= ~1` (would kill BG1 text) and NOT `REG_BGMODE |= OBJ_ENABLE` (would set BG1 16×16); SNES has no mode 9.

**Art palette/nibble**: gfx4snes `PALETTE_OFS=10`; art palette uploaded at CGRAM color 16 (`bgInitTileSet(..., paletteEntry=1, ..., BG_16COLORS, ...)`; `palOffset` in colors); `.map` words are `0x000N`; runtime `map_copy_patch_pal()` patches palette→1 (`(w & 0xE3FF) | 0x0400`). Title tiles 0x8000. Sprite palette via `oamInitGfxSet(..., tilePaletteNumber=0, 0x0800, OBJ_SIZE16_L32)` → CGRAM 128.

**clear_bg/sleep rework**: `clear_bg()` disables **BG2** (art), never resets BG1 text pointers; sleep `clear_oam` + `clear_bg`, order `text_overlay`→draw→`video_setup`→`clear_bg`. `text_overlay()` = `consoleInitDefaultText(0)` + explicit BG1 `bgSetGfxPtr(0,0x3000)/bgSetMapPtr(0,0x6800,SC_32x32)`. `video_setup`→`setScreenOn` must follow drawing (restores brightness + DMAs text map).

**Verification** (snes9x-headless harness; this session cannot view PNGs — verified quantitatively on raw RGB555 dumps): clean hub = **76 distinct colors, ~56.7% non-black, text ink in menu rows 20-25, sprite pixels**; stable across frames; art+text+sprite coexist. **Note**: PVSnesLib font `consoleInitDefaultText` re-DMAs font+palette every frame. Art gaps (per-location art, per-species sprites, tree types, merchant, silhouettes) flagged as user-supplied-later; backgrounds left as placeholders.

---

## Current Status (v0.4)

### ✅ Working
- **Title screen**: Renders title_bg, waits for button press
- **Hub**: Renders windowsill BG, draws plant sprites (succulent_01), menu text, D-pad navigation
- **Forest minigame**: Spawns 4-8 trees, A chops (3 hits), "CLEAR CUT!!" on completion, earns dew, returns to hub
- **Sleep/Day advance**: "Goodnight..." → advance day → unlock locations by day threshold → save to SRAM → return to title
- **Save/Load**: 2 SRAM slots (200 B each at v0.12+; 148 B was pre-v0.5), magic+version+checksum validation, field clamping, auto-new-game on invalid/corrupt save
- **Music**: SPC boot/play/process in title, hub, forest states
- **State machine**: Non-blocking enter/update pattern with substates

### ⚠️ Partially Working
- **Hub always uses windowsill BG**: Should switch background per location (office, patio, etc.)
- **Sprites all show same succulent**: Should show species-specific sprites at correct growth stage
- **Forest trees all show succulent sprite**: Should show 4 distinct tree types

### ❌ Stubbed (TODO)
1. **Arrange mode** — Enter/exit, select slot, display plant info, adjacency bonus, plant from seed stock
2. **Water mode** — Hydrate plants, set watered_today flag, dew earned, growth tick indicator
3. **Shop** — Merchant NPC, 5 random items, buy/sell/trade UI
4. **Encyclopedia** — Discovery bitmask, silhouette for undiscovered, set completion tracking

### 🔧 Bugs/Issues
1. `static const s16 slot_x[4]` and `slot_y[2]` inside `hub_update()` — works but could cause duplicate symbols if copied to other functions. Should be moved to file scope.
2. `hub_input()` called at end of `hub_update()` but hub_update runs every frame — input should only be processed once per frame, not stacked.
3. `oamInitGfxSet` called in the per-plant loop inside `hub_update()` — inefficient, should be called once.
4. `consoleDrawText` column values like `24 + i` use logical coordinates, not pixel — confirm this matches PVSnesLib console behavior.
5. Sleep screen: case 2 waits for ANY button press (`pads != 0`) — should probably wait for A or START specifically.
6. Transition state declared but never actually used — `STATE_TRANSITION` is referenced but the substate 2 in forest doesn't actually enter it (falls through to default which resets to hub).

---

## High-Complexity Implementation Needed

### 1. Arrange Mode (Menu Arranger)

**Files**: `game/src/main.c` — replace `case MENU_ARRANGE:` stub

**State machine addition**:
- New substates for `arrange_mode`:
  - `ARRANGE_IDLE` (0): Show slot grid, highlight selected slot, show plant info
  - `ARRANGE_SELECT` (1): Highlight slot to move from, wait for target selection
  - `ARRANGE_PLACE` (2): Highlight target slot, confirm placement with A, cancel with B
  - `ARRANGE_PLANT` (3): Show seed stock, let player select species to plant in empty slot

**Core logic**:
```
When A pressed in ARRANGE_IDLE:
  - If slot has plant: enter ARRANGE_SELECT mode (move/swap)
  - If slot is empty: enter ARRANGE_PLANT mode (plant from seed stock)

When in ARRANGE_SELECT:
  - D-pad: highlight target slot
  - A: swap plants between source and target slots
  - B: cancel, return to ARRANGE_IDLE
  
When in ARRANGE_PLACE (confirm swap):
  - A: execute swap, return to ARRANGE_IDLE
  - B: cancel swap, return to ARRANGE_IDLE

When in ARRANGE_PLANT:
  - D-pad: cycle through available seeds (non-zero stock)
  - A: plant selected species in empty slot, decrement seed stock
  - B: cancel, return to ARRANGE_IDLE
```

**Adjacency bonus display**:
- When in ARRANGE mode, after swap calculation, check if the moved plant gains adjacency bonus
- Adjacency = same species neighbor (up/down/left/right in slot grid)
- Display: "Adjacent bonus: +1 dew/day" or "No bonus"

**UI elements needed**:
- Slot grid highlighting (cursor box around selected slot)
- Plant info panel (species name, growth stage, health)
- Seed stock indicator (species name + count)
- Adjacency bonus indicator
- "Move: L | Plant: R | Confirm: A | Cancel: B" footer

**Data structures**:
- `arrange_source_slot` — the slot being moved (or -1 if planting)
- `arrange_plant_species` — species ID for planting mode

**SRAM impact**: None extra — just modifies existing plants[] array

---

### 2. Water Mode

**Files**: `game/src/main.c` — replace `case MENU_WATER:` stub

**Core logic**:
```
On enter WATER mode:
  - Count watered plants at current location
  - If any plants exist: show water icon + "Watering..." text
  - For each plant at current location: set bit in watered_today bitmask
  - Set save->watered_today flag for location
  - Dew earned: 1 per plant watered
  - Growth: next day, watered plants advance to next stage (0→1→2→3)
  - Stage 3 = mature, produces seed (add 1 to seed_stock for that species)
```

**Non-blocking substates**:
- `WATER_INIT` (0): Show "Water [Location]?" prompt with A confirm
- `WATER_ANIM` (1): Show watering animation (dew drop particles)
- `WATER_RESULT` (2): Show "Watered X plants! +Y dew!" summary, wait for A to return

**Visual elements**:
- Watering can / dew drop sprite overlay
- Per-plant growth tick indicator (small arrow or sparkle)
- Dew count display

**Sprite API needed**:
- Dew drop particle effect (3-5 drops falling, 2 frames each)
- Sparkle effect for growth advancement (4-frame cycle)

---

### 3. Shop Screen

**Files**: `game/src/main.c` — replace `case MENU_ENC:` stub

**Shop catalog** (~30 items, fixed pool):
```
Seed items (species 0-39):
  Each species has a seed type, price 1-3 dew, sold randomly

Equipment:
  Pot (type 0-3): +1 slot bonus at location, 5 dew
  Soil (type 0-2): +1 growth stage per water, 3 dew  
  Fertilizer: +1 adjacency bonus, 4 dew
  Scenery item: cosmetic only, 2 dew

Special:
  Dew voucher (10 dew): 20 dew
  Seed pack (random 5 seeds): 8 dew
```

**Shop UI**:
- Merchant NPC sprite (left side of screen)
- Item grid (right side, 3×2 items visible at once)
- Item details panel (name, description, price)
- Player dew display (top-right)
- Navigation: D-pad scroll, A buy, B leave, X sell selected item

**Shop mechanics**:
- 5 random items per session from full pool
- Items refresh when returning to hub and re-entering shop
- Sell: sell duplicate seeds at half price
- Trade: trade 3 identical seeds for 1 different seed
- Inventory limit: tracked by pots_owned, soils_owned, scenery_owned bitfields

**Data structures needed**:
```c
typedef struct {
    u8 type;           // ITEM_SEED, ITEM_POT, ITEM_SOIL, etc.
    u8 id;             // species ID for seeds, item subtype for equipment
    u8 price;          // dew cost
    u8 stock;          // quantity available in shop
} shop_item_t;
```

**Sprite needed**: Merchant NPC sprite (32×32, idle animation)

---

### 4. Encyclopedia

**Files**: `game/src/main.c` — replace `case MENU_SHOP:` stub

**Encyclopedia data**:
- 40 species, each with: name, set number (1-8), growth duration, description text
- Discovered bitmask: `save->discovered[5]` (40 bits)
- Set completion: each set has 5 species, track completion with set_bonuses bitfield

**UI screens**:
- Species list (scrollable, 8 per page)
- Species detail (name, set, growth info, illustration, description)
- Set progress (show which sets are complete)
- Discovery stats (X/40 discovered, X sets complete)

**Visual elements**:
- Silhouette sprite for undiscovered species (gray outline)
- Full-color illustration for discovered species
- Set completion star indicator
- Page navigation (L/R for pages, A for detail, B for back)

**Data structure**:
```c
typedef struct {
    u8 set_number;     // 1-8
    u8 growth_days;    // stages × days per stage
    const char *desc;  // short description
} species_info_t;
```

---

### 5. Location Backgrounds & Scene Switching

**Files**: `game/src/main.c` — `hub_update()`, plus new art assets

**Current bug**: Always uses windowsill BG even when at other locations.

**Fix**: Add `load_location_bg(u8 loc)` function that loads the appropriate background:
- LOC_WINDOWSILL → windowsill.inc
- LOC_OFFICE → office.inc (new art)
- LOC_PATIO → patio.inc (new art)
- LOC_BASEMENT → basement.inc (new art)
- LOC_GREENHOUSE → greenhouse.inc (new art)

**Transition effect**:
- When switching locations, show 1-frame fade (set all sprites to transparent, reload BG)
- Display location name: "Office Grow Station" with 3-second reveal
- If newly unlocked, show "New Location Unlocked!" overlay

---

### 6. Plant Sprite System

**Files**: `game/src/main.c` — `hub_update()`, `new_save()`, `load_background()`

**Current bug**: All plants render as succulent_01 regardless of species or stage.

**Fix**: Create species-to-tile mapping:
```c
/* Each species has 4 growth stage sprites */
/* Stage 0: seed/small, Stage 1: sprout, Stage 2: growing, Stage 3: mature */
/* Total: 40 species × 4 stages = 160 tile sets */
/* Each tile set: 1 tile × 1 palette (8x8 sprite for stage 0, 16x16 for stage 3) */
```

**Implementation approach** (memory-conscious):
- Only load sprites for species present at current location
- Cache loaded species in a small buffer (max 8 species × 4 stages = 32 tile sets)
- When hub_dirty or location changes, reload species tiles

**Alternative**: Use a single "generic plant" tileset with species encoded in tile index:
- 16x16 sprite, 1 tile for each of 4 stages = 4 tiles
- Species differentiation via palette color (16 palettes available)
- This is simpler and uses less VRAM

---

## Art Asset Requirements

### Priority 1 (Required for playable v0.5)
| Asset | Count | Size | Details |
|-------|-------|------|---------|
| 4 tree types × 3 states | 12 | 16×16 each | Tree sprites (full, damaged, stumped) |
| Generic plant sprites | 4 | 16×16 each | Growth stages (seed → mature) |
| Office BG | 1 | 256×224 | Indoor grow room |
| Patio BG | 1 | 256×224 | Outdoor balcony |
| Basement BG | 1 | 256×224 | Dark grow room |
| Greenhouse BG | 1 | 256×224 | Glass structure |
| Seed stock UI | 1 | 32×32 | Seed pod icon |

### Priority 2 (Enhanced experience)
| Asset | Count | Size | Details |
|-------|-------|------|---------|
| Merchant NPC | 1 | 32×32 | Shopkeeper, 2-frame idle |
| Water drop particle | 4 | 8×8 each | Animated falling drops |
| Sparkle particle | 4 | 8×8 each | Growth advancement sparkle |
| Menu cursor | 1 | 16×8 | Arrow/bracket cursor |
| Dew counter BG | 1 | 48×16 | Semi-transparent panel |
| Pot icon | 1 | 16×16 | Pot emoji |
| Soil icon | 1 | 16×16 | Soil bag |
| Fertilizer icon | 1 | 16×16 | Bag icon |
| Encyclopedia bg | 1 | 256×224 | Book/archive background |
| Silhouette template | 1 | 16×16 | Gray plant outline |

---

## Memory Budget

| Resource | v0.4 Usage | v0.5 Projected | Limit |
|----------|-----------|----------------|-------|
| WRAM | ~3.2 KB | ~5.5 KB | 12 KB |
| VRAM | ~8 KB | ~64 KB | 100 KB |
| CGRAM | ~0.5 KB | ~2 KB | 640 bytes ⚠️ |
| ROM | ~256 KB | ~512 KB | 256 KB ⚠️ |

**Note**: v0.5 art requirements may exceed ROM/CGRAM limits. Consider:
- Using fewer species (reduce to 24)
- Shared tilesets between species
- Procedural palette assignment
- Compression (LZ77) for art assets

---

## tcc-816 Constraints (Always Enforce)

1. **NO stdint.h**: Use `u8`, `u16`, `s8`, `s16` only
2. **NO anonymous enums**: Must use `typedef enum { ... } name_t;`
3. **NO C99 for-loops**: Declare loop vars at function start
4. **NO malloc/printf/floats**
5. **NO `static const` inside switch cases**: Causes duplicate assembler symbols
6. **VRAM writes only in VBlank**: All bgInit/* calls must be in WaitForVBlank scope
