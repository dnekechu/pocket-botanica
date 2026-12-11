# Pocket Botanica — Code & Architecture Review

**Reviewed:** v0.11 / build 012 (git `7fa7a58`, working tree clean), 2026-12-10.
**Scope:** `game/` (ROM + toolchain integration), `musiclab/`, `tools/` (art + music pipelines, gfx4snes), build system, repo hygiene, and the supporting docs (`ISSUES.md`, `IMPLEMENTATION_SPEC.md`, `PERF_STATUS.md`, `UI_REWORK_STATUS.md`, `EMULATOR.md`). No code was changed by this review.
**Method:** full read of `game/src/main.c` (2,744 lines) and `musiclab/src/main.c`; cross-checks against the pinned PVSnesLib v4.8.0 headers/`snes_rules`; a clean-copy rebuild; targeted math verification of game logic. Findings are logged below as **R-##** items for the coding agents. R-ids are stable; where an item maps to an existing `ISSUES.md` id, that is noted.

---

## 1. Executive summary

This is a healthy, well-documented homebrew project. The hard parts (SNES 4bpp text layer, VRAM layout discipline, SPC boot ordering, the retained-mode renderer, deterministic art/music pipelines) were solved carefully and the reasoning is captured in unusually good comments and status docs. A clean-copy `make` reproduces the released ROM **byte-identically** (`md5 51cab06dfe3e3896733db3ca69377847`), which is a strong release-engineering property worth protecting.

Three findings stand out:

1. **The ROM header declares no SRAM and no battery** while the game saves to SRAM — saves work on snes9x only because of its BSRAM auto-detect heuristic; strict emulators and carts will not persist saves (**blocker for a "mainline release"**, R-01).
2. **The forest minigame can never be completed** — root cause of open issue #11 is a `closest_dist` sentinel smaller than two trees' squared distances, making tree 0 unchoppable and CLEAR CUT (and the whole reward/transition flow) unreachable (**blocker for that game feature**, R-02).
3. **`make clean && make` is broken** — `cleanGfxRes` deletes `res/ui_tiles.inc`, which has no build rule (**onboarding blocker**, R-03).

Beyond fixes, the main architectural debt is the single 2,744-line `main.c`, hand-maintained layout constants, a save format without versioning or field validation, and repo hygiene items (committed binaries). None of these threaten the current build; all of them tax the next feature.

### Strengths (keep doing)

- **Format knowledge is encoded, not re-derived.** The 4bpp planar text format, SNES CGRAM word order (`xBBBBB_GGGGG_RRRRR`), the PPU-drops-VRAM-writes-during-display rule (and the NMI-deferred text DMA that fixes it), the `oamSet` byte-offset quirk, the `spcBoot`/NMI ordering, and the `spcFlush`/`spcProcessMessages` stack hazard are all documented at the call sites with root causes. This is the project's most valuable asset.
- **Retained-mode text layer** (perf doc §2) is a correct and cheap architecture for this CPU: generation counters, a screen-identity sync, micro-updates for animation, DMA deferred into the vblank NMI. Measured result: 18–26 Hz → steady 1.00 f/iter.
- **Reproducible, deterministic pipelines**: gfx4snes-from-PNG and Python IT generators rebuild the exact release ROM from sources; the Makefile explicitly tracks generated `.inc` deps and chains `.asm → .bnk → .it` after getting bitten by staleness.
- **Honest, numbered issue tracking with severity + root-cause notes** (`game/ISSUES.md`), including recorded misdiagnoses (#12) — a model for handing work between agents.
- **C89 + tcc-friendly style**: no recursion, static allocation, fixed-size buffers, no dynamic memory.

---

## 2. Findings register

Severity scale matches `ISSUES.md`: `[blocker] [major] [minor] [cosmetic]`.
Tags: `[build] [save] [logic] [render] [ux] [perf] [arch] [hygiene] [docs]`.

---

### R-01 `[blocker][save]` ROM header declares no SRAM / no battery — saves are not portable

**Evidence.** `game/hdr.asm` (auto-generated) contains:

```
CARTRIDGETYPE $00    ; ROM only — no RAM, no battery
SRAMSIZE      $00    ; no SRAM
```

`game/Makefile` never sets `CARTRIDGETYPE`/`SRAMSIZE`; `devkitsnes/snes_rules` defaults them to `00`. Meanwhile `save_game()`/`load_game()` (`main.c:657-677`) use `consoleCopySramWithOffset`/`consoleLoadSramWithOffset`, needing 2 × `sizeof(savegame_t)` ≈ **412 B**.

**Impact.** snes9x (including the team's headless fork — its own boot log prints `LoROM, 2Mbits, ROM`, i.e. no RAM) masks this with its BSRAM auto-detect write heuristic. bsnes/Mesen-type cores that honor the header will not map battery-backed RAM: saves silently never persist. On flash carts the header mismatch likewise invites a no-save or wrong-size mapping. The upstream pvsneslib SRAM samples set `export SRAMSIZE := 01` — and note `01` = 256 B would still be **too small for this game's 412 B**.

**Fix.** In `game/Makefile` before the `snes_rules` include:

```make
export CARTRIDGETYPE := 02   ; ROM + RAM + battery
export SRAMSIZE      := 02   ; 8-Kbit (1 KB) >= 2 x 206-byte slots
```

Regenerate `hdr.asm`, rebuild, and confirm the snes9x boot log reports the RAM/battery cart type; have the user re-verify save persistence in a fresh SRAM file (`rm ~/.snes9x*/…`) as ground truth. Same change for `musiclab/` only if it ever gains saves (not required today).

---

### R-02 `[blocker][logic]` Forest minigame is unwinnable — root cause of ISSUES #11

**Evidence.** `forest_update()` (`main.c:2432-2449`) picks the "closest" tree to fixed point (128, 112) with sentinel `s16 closest_dist = 9999`, comparing squared distance. Squared distances of the static `forest_tree_x/y` slots:

| tree | (x, y) | dx²+dy² | selectable (< 9999)? |
|---|---|---|---|
| 0 | (32, 40) | **11 840** | **never** |
| 1 | (64, 80) | 3 712 | yes |
| 2 | (96, 120) | 832 | yes |
| 3 | (128, 50) | 2 980 | yes |
| 4 | (160, 100) | 1 616 | yes |
| 5 | (192, 140) | 6 480 | yes |
| 6 | (224, 60) | **12 752** | **never** |
| 7 | (144, 90) | 772 | yes |

`forest_enter()` spawns trees `0..count-1` with `count = rand_range(4, 8)`, so **tree 0 is always present**, is the farthest (except tree 6), and is therefore always among the last standing — when it (or tree 6) is the last target, `forest_target` stays `-1` and A presses do nothing. The `all_down` branch, the dew award, `STATE_TRANSITION`, and the CLEAR CUT screen are consequently **unreachable in normal play**. This matches #11's report ("last tree cannot be chopped, A presses unresponsive") exactly; the "health 2" detail in the report is imprecise — tree 0 never registers its first chop either way.

**Fix.** One line: initialize `closest_dist = 0x7FFF` (max reachable dist ≤ 14 912), or use a `found` flag instead of a sentinel. Then verify headless: spawn sizes 4–8 all reach the transition; the forest→transition→hub flow (#6-era Bug 6 path) gets live coverage for the first time. Also consider (design, see R-18) whether "closest to screen center" is meaningful gameplay — there is no player avatar; any fixed point makes two of eight layouts deterministic filler.

---

### R-03 `[blocker][build]` `make clean && make` is broken (missing `ui_tiles.inc` rule)

**Evidence** (reproduced in a clean copy at `/tmp/opencode/review`):

```
make: *** No rule to make target 'res/ui_tiles.inc', needed by 'src/main.obj'.  Stop.
```

`cleanGfxRes` deletes `res/*.inc`, including the manually generated `ui_tiles.inc` (only producer: `python tools/art/gen_ui_tiles.py` run from the repo root — its `OUT = "game/res/ui_tiles.inc"` is CWD-relative, which is itself a small footgun). The Makefile lists the `.inc` files as deps of `main.obj` (correctly, after the stale-object incident) but has no rule to build that one. A fresh contributor who follows the README (`setup_toolchain.sh`, then `make`) succeeds, but anyone who runs `make clean` gets a dead tree with no documented recovery.

**Fix.** Add a rule chaining the tracked inputs to the output, e.g.:

```make
res/ui_tiles.inc: ../tools/art/gen_ui_tiles.py ../tools/art/font_glyphs.raw
	cd .. && python3 tools/art/gen_ui_tiles.py && cd game
```

(or make the script output-path independent of CWD and call it with absolute paths). Also consider a `docs/onboarding` or README note listing the exact clean-build steps once the rule exists.

---

### R-04 `[major][save]` Save format has no magic/version and no field validation

**Evidence.** `savegame_t` (`main.c:236-270`) is stored raw with only an additive-byte checksum (`calc_checksum`). Consequences:

- Additive checksums cannot distinguish permutations, and any *self-consistent* stale/foreign block passes.
- There is no format version: the moment the struct changes in any way (planned: per-species art stage data, equipment effects, more locations), existing SRAM from a valid older build loads with valid checksum and garbage fields.
- `load_game()` applies zero sanity clamps: a checksum-valid but hostile `current_loc = 200` makes `get_slot_offset()` read `location_slots[i]` out of bounds; `stages > 3` indexes `stage_text[]` out of bounds in `arrange_render()` (`main.c:1645`).

**Fix.** Add `u16 magic; u8 version;` (steal from `pad1`), bump/invalidate on mismatch (this also becomes the migration hook), and clamp after load: `current_loc < NUM_LOCATIONS`, `loc_unlocked &= (1 << NUM_LOCATIONS) - 1`, `stages[i] <= 3`, `day >= 1`. Keep the checksum; consider Fletcher-16 (cheap, order-sensitive) for the version bump. Coordinate with R-01 so the SRAM size is right while touching saves.

---

### R-05 `[major][arch]` Single 2,744-line translation unit; logic untestable off-target

`main.c` mixes: state machine, six screen state machines, a text/panel renderer, VRAM layout management, save/SRAM code, RNG, content tables (40 species, shop pool, locations), and per-screen layout constants. `snes_rules` already globs `src/*.c` (`CFILES += $(wildcard $(SRC)/*.c)`), so modularization is free at the build level. Suggested seams, in order of payoff:

1. `ui_text.c/h` — VRAM layout defines, `text_overlay/panel/commit`, `vblank_idle`, retained-mode contract, droplet micro-update helper. This is the most fragile, most-reused, most-documented layer; wall it off.
2. `save.c/h` — `savegame_t`, checksum, load/save/probe + validation (pairs with R-04).
3. `content.c/h` — species names/desc, `shop_pool`, `location_name/slots/unlock_day`, equip tables, menu/location arrays as pure data (no logic).
4. `rng.c/h`, `grid.c/h` — RNG and the adjacency/slot-offset math.
5. `screens_*.c` — one per hub mode/title/sleep/forest/transition, with a shared `screen_t { enter; update; }` table replacing the hand-written dispatch + `text_screen_sync()` field list (see R-17).

Bonus: items 2–4 are host-compilable (pure C89, no `snes.h`), enabling cheap native unit tests for growth/economy/adjacency/save-round-trip — currently the only test loop is a headless emulator run. Even a small `tests/` Makefile on the host would have caught R-02.

**Risk notes for whoever does this:** static data lives in WRAM (128 KB — plenty), large `const` tables must keep landing in `rodata` banks like `data.asm` does today; split incrementally and rebuild-compare the ROM, since tcc's cross-object static handling and `816-opt` interprocedural optimizations can change codegen. Expect (and diff) a non-identical binary; verify with the existing headless pixel checks.

---

### R-06 `[major][render][logic]` Sprite layer can't represent the game data it's given

- `draw_loc_sprites()` (`main.c:1158-1189`) caps at **8 sprites**, while locations define 12/16/20 slots (`location_slots`) — plants 9+ are invisible.
- `slot_y[]` has **2 rows** but `GRID_ROWS = 5`; `if (row >= 2) row = 1;` (`main.c:1175`) stacks all rows ≥ 2 on top of row 1 → overlapping sprites on Patio and beyond.
- `plant_gfx_offset()` ignores species/stage (known art TODO, #17-adjacent), so growth is invisible in the hub. Note `stage_text` and `stages[]` already carry the data — the sprite path is the blocker for the core growth loop's readability, not the data.

Not visible today because only the 8-slot Windowsill + one sprite asset exist, but the moment art ships, every later location renders wrong. Fix together with the sprite sheet work: per-row y positions, a viewport/paging rule (or 2-row grid redesign per location), and species/stage → tile-index mapping.

---

### R-07 `[minor][save]` Dead fields and dead code inside the save game and around it

Verified never read: `plant_watered[8]`, `visited_today` (only ever written 0), `set_bonuses` (never written; sets are computed live by `sets_complete()`), plus `save->watered_today` is used but the per-plant variant is vestigial. Dead code: `clear_bit()` (never called), `forest_trees[]` (written with `rand_range(0,3)`, never read — "tree types" do nothing), `bg_map_src`/`bg_map_size` (only ever read back the value just written in `title_update`; the comment at `main.c:733-737` describes a per-frame restore behavior that no longer exists — stale).

**Fix.** Delete `clear_bit`, `forest_trees`, and the `bg_map_*` pair (pass `&title_bg_map` locally), or gate them behind the feature that will need them; remove dead save fields **as part of the R-04 version bump** (removing them silently invalidates existing saves otherwise — `pad1` shrinks are also a size change).

---

### R-08 `[minor][logic]` Arrange grid: DOWN wrap moves to the wrong place

`arrange_grid_nav()` (`main.c:1587-1593`): from the last row, DOWN sets `arrange_cur = slots - last_row` = **first slot of the last row**, not the first row (`slots - last_row` is the start of the last row by construction). From row-bottom col 3 the cursor jumps to bottom-left; pressing DOWN again is a no-op. UP at the top clamps to row 0 same-column (via `%= GRID_COLS`) — the two behaviors are inconsistent with each other and neither matches the wrap used by LEFT/RIGHT. Pick one semantic (suggest: wrap to same column of the first row, `arrange_cur %= GRID_COLS`, symmetric with UP's clamp or a real wrap) and unit-test the 8/12/16/20-slot grids.

---

### R-09 `[minor][logic][ux]` "New location unlocked!" re-shows on the unlock day

`travel_loc()` (`main.c:1230`) sets `reveal_new = (save->day == location_unlock_day[loc])` on **every** travel, so traveling away and back to Office on day 10 re-announces it as new each time. Unlock state is already tracked (`loc_unlocked` bits). Use a one-shot: e.g. a `reveal_seen` bitmask in the save (with R-04), or set a transient "announced this session" flag when the banner is shown.

---

### R-10 `[cosmetic][logic]` Reveal banner timer freezes inside submenus

`reveal_timer` is only decremented in `hub_main_update()` (`main.c:1501-1505`). Enter Arrange on frame 20 of the 180-frame banner, spend 3 minutes, press B → the banner re-appears for the remaining 160 frames. Move the tick (with its crossing-invalidate) into the per-frame hub path outside the mode switch.

---

### R-11 `[cosmetic][ux]` Shop sell message is hardcoded

`shop_action_sell()` computes `half = (price + 1) / 2` but reports `str_copy(shop_msg, "Sold for 1+ dew.")` (`main.c:2106`). Sell price varies 1–2; print it (`"Sold for %d dew."`). Related economy notes, fine as-is but worth knowing: buying a price-1 seed and selling it is a net-0 loop (no exploit); equipment purchases (`pots_owned`, `soils_owned`, `fertilizer`, `scenery_owned`) are currently counted but have **no gameplay effect** despite their descriptions ("+1 slot pot", "+1 growth per water") — either wire them up or soften the item text until they exist (see R-20).

---

### R-12 `[cosmetic][render]` Border-only (h=2) header panels reintroduce the "cut-off box" look

Build 012 fixed exactly this for the hub status panel (`h=2` → `h=4`, both border rows were being overwritten by text), but the same pattern remains:

- `arrange_render`: `text_panel(1, 0, 22, 2)` + text rows 0 and 1 (`main.c:1607-1612`)
- `water_render`: `text_panel(1, 0, 23, 2)` + text rows 0 and 1 (`main.c:1826-1829`)
- `enc_render`: `text_panel(1, 0, 28, 2)` + text rows 0 and 1 (`main.c:2244-2248`)
- `enc_render` footer: text on row 27 overwrites the footer panel's bottom border (`main.c:2269-2270`)

Cosmetic only (glyphs carry their own navy backing, so text stays readable), but inconsistent with the hub/shop treatment. Normalize panel heights to `border + rows + border`.

---

### R-13 `[minor][logic]` RNG: deterministic seed per day, weak extraction

`rand_state = (u16)(save->day * 1000 + 42)` (`main.c:1367, 1392`) — for new games `day == 1`, i.e. **every new game on every slot starts at 1042** (and the title "New game" path hardcodes 1042). Shop inventory and forest spawns are then identical across all saves until the sequences diverge; two saves at the same day produce identical shop streams. Also `rand_range` takes low bits of a 16-bit LCG (weakest bits) with modulo bias.

**Fix.** Mix in a free entropy source: `REG_RDNMI`-style counters don't exist, but you can sample before the first `WaitForVBlank` (a boot counter incremented in the vblank handler, or SPc700 DMA timing / palette-CGRAM hash — simplest is a frame counter in `vblank_idle()` sampled at `new_save`/load), and extract with `(rand_next() >> 8)`. Deterministic is fine; identical-across-saves is a bummer for a cozy replay game.

---

### R-14 `[minor][ux]` "New game" overwrites an existing save with no confirmation

Title case 3 (`main.c:1395-1400`): pressing **B** on `Slot 2: Day 57 → A: Continue B: New game` immediately `new_save()` + `save_game()` — the old save is gone before the player reaches the hub. Add a hold-to-confirm or "Are you sure? A/B" step, or defer the first `save_game()` to sleep. Cheap to do now; cheap to regret later.

---

### R-15 `[minor][render]` Per-tile priority bit makes sprite-vs-UI stacking arbitrary

Glyph cells are written by `consoleDrawText` with the tile-priority bit (`0x2000` → objects draw **above** glyphs); `text_panel` box/fill cells have no priority bit (objects draw **below** panels). A sprite overlapping a panel therefore slices: hidden by fill, popping above any glyph cell it touches. Today the only overlap is the shop merchant sprite (y 88-103) vs the detail panel (ends y 95) — a few rows where it correctly hides behind the panel — but this is a trap for the next screen that overlaps sprites and text (forest, encyclopedia illustration frames). Decide a global rule (recommend: text layer always above OBJ, i.e. stop writing `0x2000`… but see the fill-loop interaction in `text_commit()`, and document it).

---

### R-16 `[minor][build]` 7 compiler warnings (ISSUES #5) — quantified

Rebuilt clean; `tcc -Wall` emits exactly:

```
src/main.c:1527, 1533, 1535, 1545, 2173, 2278, 2280:
warning: assignment discards qualifiers from pointer target type
```

All are `const char *` table entries (`menu_text`, `location_name`, `stage_text`, `species_name`, `equip_desc`) passed to pvsneslib's non-const `consoleDrawText(char *fmt, ...)`. A one-line wrapper (`dt(const char *f, …) { consoleDrawText-ish }`) or a single `(char *)` cast helper clears them; do it before the module split (R-05) so the split can be done warning-free.

---

### R-17 `[minor][arch]` Retained-mode invalidation is correct today but fragile tomorrow

`text_screen_sync()` tracks only `game_state / title_substate / hub_mode`. Sub-mode displays that live inside a tracked field (arrange substates, shop cursor/message, water substates, enc pages) depend on every update path remembering `if (pads) text_invalidate()` or an explicit crossing-invalidate. All current call sites were checked and look correct (including the `u16` generation counter's safe wrap), but the contract is comment-enforced only. When the screens move into `screens_*.c` (R-05), centralize: a screen vtable whose dispatch invalidates on (state, mode, substate, cursor) tuple changes would make forgetting structurally impossible. Also note the entry-frame redraw hitch (#13) is the known ~5-frame worst case — acceptable, document as accepted.

---

### R-18 `[cosmetic][design]` Forest gameplay is a fixed-layout waiting game

"Chop the tree closest to point (128,112)" — there is no avatar; every visit is the same 4-8 static positions with no player agency beyond mashing A (each visit always awards exactly `count` dew). Even after R-02 this is a 10-second non-game. Suggest (design task, not a defect): shuffle/respawn positions per visit, a per-tree chop animation, or a real mini-interaction. `forest_trees[]` (random types, unused) shows this was already intended (R-07).

---

### R-19 `[minor][perf]` Every hub-menu exit re-uploads the full background art

`hub_exit_to_main()` sets `hub_dirty = 1` → `hub_update()` runs `load_location_bg()` (force-blank + ~24 KB tile DMA + map + palette + `setScreenOn`'s blocking `WaitForVBlank`) on **every B-exit from any sub-mode**, not just on travel. Visible black flash + one redraw hitch per menu exit. `hub_dirty` should only force an art reload when `current_loc` actually changed (travel); sub-mode exits need at most the box-tile re-stamp (and even that is only defensive per the comment at `main.c:78-84`). Optional: replace hard blank with a fade for cozy-ness.

---

## 3. Repo hygiene & tooling

### R-20 `[minor][hygiene]` Binaries and noise tracked in git

- `tools/gfx4snes/gfx4snes` (1.4 MB prebuilt, itself a build artifact) and 14 `tools/gfx4snes/build/*.o` files. The source + `Makefile` are tracked — build it instead (`tools/gfx4snes/Makefile`), `git rm --cached` the binaries. Note `game/Makefile`'s `GFXCONV` then needs a `make` hook or a documented "build the converter first" step (ties into R-03's clean-build fix).
- `art/scripts/__pycache__/palette.cpython-312.pyc` is tracked (gitignore `__pycache__/` doesn't untrack it). `git rm --cached`.
- `game/archive-builds/` — 12 × 256 KB ROMs growing every release (~3 MB now). Deliberate? If yes, note the policy in README; if not, move to GitHub releases.
- Stray/stale files: `game/res/windowsill_old.png`, `game/res/intro_bg.png` + its orphan `res/intro_bg.pic` Makefile rule, `game/Pocket_Botanica.png` sitting in `game/` (README art lives at `game/res/title_bg.png`). Decide delete-vs-document.
- Two untracked local toolchain copies (`pvsneslib/` upstream clone + `pvsneslib-home/` pinned install) — README only mentions the latter; delete the former locally to stop `find`/grep noise.

### R-21 `[cosmetic][docs]` Documentation drift

- `ISSUES.md:10`: "The next build to be made is **012**" — 012 shipped (its own Build Log says so).
- `IMPLEMENTATION_SPEC.md`: line 127 says `savegame_t` = **206** bytes while `main.c:233` comment says **205** (and `SAVE_SIZE = sizeof` keeps the code honest — the comments/ spec should agree on one number); line 153 still says "2 SRAM slots (148B each)" — stale pre-v0.5 text next to the corrected section.
- `main.c:1276-1277` misindented block (cosmetic, inside `title_update` case 0).
- `tools/art/` vs legacy `art/scripts/` + `art/palettes/`: README documents only `tools/`; either fold `art/scripts` into `tools/art/` or mark it archived in a README line.
- `tools/art/gen_ui_tiles.py` hardcodes CWD-relative `OUT` (see R-03); a `--out` arg or repo-root resolution would fix both.
- `UI_REWORK_STATUS.md` "Next #2: … Push to GitHub pending credentials" — status of that push is now stale.

### R-22 `[minor][build]` The verification harness lives in `/tmp`

`EMULATOR.md` and `UI_REWORK_STATUS.md` both note the instrumented headless snes9x fork (`/tmp/opencode/snes9x-1.53`) is ephemeral, and its rebuild recipe is a 90-line markdown transcription of shell scripts. Every pixel-level verification loop in this project depends on it. Recommend porting (or vendoring, it's GPL with the fork's scripts on top) into `tools/harness/` with the probe patches as a `.patch` file + `build.sh`, keeping `EMULATOR.md` as the interface doc. This is also what would let CI run "build ROM → headless pixel check" on every PR.

---

## 4. Suggested work order

| # | Items | Why this order |
|---|-------|----------------|
| 1 | **R-01** (header SRAM/battery) + **R-04** (magic/version/validation) together | Both touch saves/header; one release note, one emulator verification pass. Highest user-loss risk. |
| 2 | **R-02** (forest sentinel) | One-line fix; unblocks a whole game feature and gives `STATE_TRANSITION` its first real coverage. |
| 3 | **R-03** (clean-build) + **R-20** (untrack binaries, build gfx4snes) | Restores "clone → setup → clean build" end to end. |
| 4 | **R-16** (warnings) + R-12 (panel heights) + R-08/09/10/11/14 | Small, safe, shippable as one polish build (013). |
| 5 | **R-05** (module split) + **R-17** (centralize invalidation) + **R-07** (dead data, with the version bump) | Structural pass; do before any content-heavy feature (real per-location art, sprite sheet, equipment effects) so new code lands in the right module. |
| 6 | R-06 + sprite-sheet art, R-13, R-15, R-18, R-19, R-21, R-22 | Roadmap/quality items as capacity allows. |

---

## 5. Verification appendix (what was actually run during this review)

1. **Clean-copy build**: `cp -r game → /tmp/opencode/review/game` (toolchain + tools symlinked), `env -u PVSNESLIB_HOME make` → exit 0, `pocketbotanica.sfc` exactly 262 144 B, `md5 51cab06dfe3e3896733db3ca69377847` — identical to `archive-builds/pocketbotanica.sfc.012` and to `ISSUES.md` build-012. Art `.pic/.inc` files regenerated from the tracked PNGs during the build and still byte-matched → pipeline determinism confirmed.
2. **Warnings**: `touch src/main.c && make` → exactly the 7 qualifier warnings listed in R-16.
3. **Clean-build break**: `make clean && make` → `No rule to make target 'res/ui_tiles.inc'` (R-03).
4. **Forest math**: squared-distance table in R-02 computed from the actual `forest_tree_x/y` arrays against the `(128,112)` target and the `9999` sentinel.
5. **Header/library cross-checks**: `game/hdr.asm` vs `devkitsnes/snes_rules` (`CARTRIDGETYPE ?= 00`, `SRAMSIZE ?= 00` are Makefile-settable); pvsneslib `sramoffset` sample sets `SRAMSIZE := 01`; `padsDown` is a macro over ISR-updated `pad_keysdown` (edge semantics used by the game are correct); `.snes_rules` globs `src/*.c` (R-05 modularity is free).
6. **Full read**: `game/src/main.c` (all 2,744 lines), `musiclab/src/main.c`, both Makefiles, `hdr.asm`, `data.asm`, `soundbank.h`, `ISSUES.md`, `PERF_STATUS.md` (through §3), `UI_REWORK_STATUS.md`, `EMULATOR.md`, `README.md`, `DESIGN.md`, spec headings, `tools/art/gen_ui_tiles.py` + `prepare_art.py` + `tools/music/build_garden_it.py` (head sections), `tools/setup_toolchain.sh`, `.gitignore`, and the tracked-file inventory.

*No files in the repository were modified by this review except this report.*
