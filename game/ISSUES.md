# Pocket Botanica — Issues & Build Tracker

A running list of open issues, to-dos, and per-build observations.

## How this file works

- **Numbering scheme.** Every build gets a sequential **build number**
  (`001`, `002`, …) that matches `game/archive-builds/pocketbotanica.sfc.NNN`.
  Major-revision labels (v0.4, v0.5, v0.6, …) are noted on top of a build when
  one applies. The next build to be made is **013**.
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
| #6 | minor | art | **resolved 2026-12-11** | Ground-truth revert: artwork_source/ is now the color authority; the build-010 vibrancy pass was reverted (prepare_art knobs default to 1.0) and the on-screen R/B mirror was root-caused to gfx4snes packing R into CGRAM bits 10-14 (fixed in tools/gfx4snes/src/palettes.c; .pal verified bit-exact vs source PNGs). Remaining backlog: office/patio/basement/greenhouse art still placeholders (#3). Full log in `tools/art/PROGRESS.md` (E6-E10). |
| #8 | minor | art | open | Pre-existing artifact: vertical 2px-wide black dashed stripes at x ≡ 3,4 (mod 8), full screen height, over the art layer — visible in user emulator screenshots too, so not harness-only. Suspect systematic zero bits in the `.pic` sheet (index-0 pixels at columns 3-4) or an interlace-like fetch artifact. Present since at least v0.6; investigate with the art pipeline pass (#6). |
| #10 | cosmetic | render | open | The text layer carries VOffset=1 (library default), so text/panels sit 1 px higher than the art grid. Both text and panel cells share the layer, so the UI is internally consistent and the shift is visually negligible; zero it (consoleSetTextOffset / BG1OInMode) if a future screen needs pixel-precise alignment with art. |
| #11 | major | logic | **fixed (headless-verified v0.12)** | **Forest clear-cut stall:** after felling all but one tree the last tree cannot be chopped — A presses go unresponsive (observed: 4 trees, 3 downed, the 4th frozen at health 2 with chops no longer registering). Found while verifying the transition screen during build-012 prep. The forest chop logic is byte-identical to v0.10 (`git diff` clean), so this is **pre-existing, not a perf regression** — but it blocks the clear-cut → transition reward flow. Needs ground-truth confirmation on a real emulator + a logic fix. |
| #12 | minor | logic | **closed (misdiagnosis)** | **Lag-frame input drops:** the original observations were a headless-harness artifact — script `DUMP=` lines clobbered the injected button mask mid-frame (#15), not the game. User emulator re-test at v0.11 shows no drops. The library ISR still skips pad reads on lag frames, but retained mode (1.00 f/iter) makes those rare; if drops ever recur, latch pad state in the ISR unconditionally or edge-detect from a persistent snapshot. |
| #13 | minor | render | open | **Screen-entry redraw hitch:** entering a screen redraws the whole text layer (2 KB memset + panel stamp + text + 0x800 DMA ≈ 66k ops, up to ~5 frames worst case), a brief hitch measured as transient 1.1–2.0 f/iter on entry/input frames. Steady state is 1.00. Could spread a redraw across frames or pre-render static screens to hide it. |
| #14 | major | render | **fixed (user-confirmed, v0.11)** | **Forest minigame never displays + save-select freeze over windowsill (user-reported):** ROOT CAUSE FOUND (was not a DMA-channel interaction): `text_commit()` DMAs the 2 KB text map from main-loop context, but the loop's phase vs vblank is not stable across screens — `load_background()`'s `setScreenOn()` contains a blocking `WaitForVBlank()`, which leaves the loop top landing mid-active-display on some transitions (traced: commit DMA executed at V_Counter=155 vs 226 on working screens). Emulators (snes9x and friends block invalid VRAM access by default) **silently discard VRAM writes that land during active display**, so the map DMA was issued, completed on channel 0, and wrote nothing — the text layer stayed frozen on the previous screen while the art layer updated. Fix: the map DMA is deferred to the vblank NMI (`txt_dma_pending` flag; `vblank_idle()` runs the `dmaCopyVram`), which always fires inside vblank. Verified headless with blocking ON: save-select→hub and hub→forest commits now land; water ANIM micro-updates and 1.00 f/iter unchanged. |
| #16 | major | logic | **fixed (user-confirmed, v0.11)** | **Forest minigame invisible + forest/shop panel sizing (user-reported, 2nd screenshot round):** ROOT CAUSE of the missing trees: pvsneslib `oamSet(id,...)`/`oamSetEx(id,...)` take the sprite id as a **byte offset into oamMemory (sprite index * 4)** (see `oamGetX(id) = oamMemory[id+0]`), but every call site passed the raw index — all 8 forest writes (and hub/water plant writes) collided into sprite 0, so at most one sprite ever reached the PPU. Fixed all call sites (`i * 4`, `slot * 4`, `sprite_idx * 4`, `forest_target * 4`). Also resized the border-only h=2 forest panels to real interiors (`text_panel(3,0,19,4)` + `(3,21,10,3)`, text on rows 1/2/22) and the shop panels to match their text rows (header 4 rows, merchant 5, list 7 at col 18, detail 3, footer 5; labels moved to col 20, cursor col 19). Verified headless: 4 distinct tree sprites in OAM + rendered; shop panels match content; "B:leave" fully visible. Note: forest "trees" render with the only existing plant sprite (succulent_01) — dedicated tree art is a future art task. |
| #17 | minor | render | **fixed (forest scene)** | **Forest tree art:** forest minigame drew its trees with `plant_gfx_offset(0,0)` (succulent_01), so "trees" looked like potted succulents. Fixed 2026-12-11: art via art/jobs/spr_forest_tree.json (seed 0); tree+stump combined into one 32x16 OBJ sheet (res/forest_objs.png, shared OBJ palette), loaded by forest_gfx_load(); chopped trees swap to the stump in place (oamSetGfxOffset); tree positions moved inside the clearing (y 104/136 rows, x 60..188). Hub plants still use succulent_01 for all species/stages - that is #21. |
| #18 | major | build | **fixed (v0.12)** | **Stale unpatched gfx4snes binary silently swapped R/B in regenerated palettes (found during build-013 verification):** the converter binary tracked in-tree (Dec 5 build) swapped red/blue in palette output; the tracked `res/*.pal` artifacts were correct, so nothing looked wrong until `make clean && make` (build-013 prep, R-03) forced regeneration with the bad binary - arrange/water/shop art then rendered with R and B channels swapped (hub art too, but the swap is easy to miss on some palettes). Fixed by rebuilding the converter from the tracked (patched) sources and adding a real prerequisite to the `$(GFXCONV)` hook (a prerequisite-less rule only fires when the binary is missing). Regenerated `.pal/.pic/.map/.as` now byte-match the tracked artifacts. |
| #19 | minor | tooling | open | **Headless harness never persists SRAM:** `~/.snes9x-headless/` stays empty across runs, so every headless run starts from a blank SRAM. Save persistence (R-01 / save magic+version) therefore cannot be verified headlessly - it needs a real emulator run with a fresh `.srm`. Erase-confirm (title case 4) and the load path are likewise unreachable headlessly (empty SRAM means the title always takes the new-game branch). |
| #20 | major | arch | open | **Module split (review R-05) + centralized invalidation (R-17):** split the 2,700-line `main.c` into `ui_text`, `save`, `content`, `rng/grid`, `screens_*` (snes_rules globs `src/*.c`, so the split is free at build level); host-compilable pure-logic modules enable native unit tests (would have caught R-02). Expect a non-identical binary; verify with the headless pixel suite. Scheduled before any content-heavy feature (per-location art, sprite sheet, equipment effects). |
| #21 | major | render | **shipped 2026-12-19; pending user emulator review** | **Sprite layer can't represent game data (review R-06):** `draw_loc_sprites` caps at 8 sprites vs 12/16/20 slots; `slot_y` has 2 rows vs `GRID_ROWS=5` (rows >=2 stack on row 1); `plant_gfx_offset` ignores species/stage so growth is invisible. Fix together with the sprite-sheet art work (per-row y, paging rule, species/stage tile mapping). **CODE DONE 2026-12-19:** `draw_loc_sprites(loc, page)` pages 8 slots/page; hub main pages with D-pad L/R (shoulders still travel), status panel widened to 25 with "P%d" indicator and paging footer; `plant_gfx_offset` maps species->family (40-species table cross-checked vs `art/jobs/README.md`) x stage to the 32-sprite sheet (idx = fam*4+stage, gfxoffset = SPRITE_TILE_BASE + 2*(idx%8) + 32*(idx/8), max 238). Slot rows still clamp to 2 visible rows (slot_y has 2 rows; paging covers the 12/16/20-slot locations, per-row y deferred - the 2-row strip is the windowsill layout). Verified: clean rebuild fallback (succulent_01) and sheet-enabled build (synthetic art, then removed) both green; sheet `.pic` bytes found in built .sfc; boots headless. **SHIPPED 2026-12-19:** real art converted (`build_plant_sheets.py plants` PASS, 128 unique tiles, 14 colors); clean rebuild with HAVE_* flipped, no warnings, 256 KB; `plant_stages.pic` found in built .sfc at 0x18420. Headless `water_anim.script`: hub OAM shows tile 160 (species 1, family 2, stage 0) and tile 128 (species 8, family 0, stage 0); during watering both advance to stage 1 (162/130). Pending: user emulator review. |
| #22 | cosmetic | design | open | **Forest gameplay is a fixed-layout waiting game (review R-18):** no avatar, static tree positions, always `count` dew. Design task: shuffle/respawn positions per visit, chop animation, or a real mini-interaction. |
| #23 | minor | tooling | **harness vendored 2026-12-11; core patches vendored 2026-12-12** | **Verification harness lives in /tmp (review R-22):** the headless frontend (`headless.cpp`), build script, `EMULATOR.md`, `decode.py`, and scene scripts now live in `tools/harness/` (durable, checked in). The core is no longer fully stock: the two local modifications it needs (scripted-input injection in `controls.cpp`, SPC mirror-read guard in `apu/SNES_SPC.cpp`) are vendored as full-file copies in `tools/harness/patches/` and applied automatically by `build-headless.sh` (with a LOCAL PATCH marker check), so a rebuild-from-tarball can no longer lose them - that failure mode already killed the perf instrumentation once. Rebuild = upstream tarball + `headless.cpp` + `build-headless.sh` + `patches/` (EMULATOR.md §2). Remaining: wire CI to run build-ROM-then-pixel-check on every PR, and add more scene scripts. |
| #24 | minor | audio | **fixed + user-confirmed 2026-12-11** | **Forest mini-game needs its own music:** play the original unused title track "pollen resurrection" (`res/music_archive/pocket_botanica_energetic_v1.it`, tag `pollen resurrection (R)`) when the forest mini-game starts, looped, until the player returns to the Windowsill, at which point the existing windowsill music resumes. Notes: today every scene shares one soundbank/`music_playing` flag (`src/main.c` ~L428, title manages its own music); a second song means a multi-song soundbank or a second spc + switch in `forest_enter()`/exit restore. Verify with the headless harness that the swap state machine doesn't stall (audio itself needs the user's ears). |
| #25 | major | render | **fixed + user-confirmed 2026-12-12** | **Watering animation visual corruption (user-reported):** ROOT CAUSE was two text-layer bugs in the WATER_ANIM micro-update path, not tiles/OAM/palettes. (1) `water_prev_dr[]` was seeded only in the WATER_ANIM case's redraw branch, which never runs on ANIM entry (entry happens inside the WATER_INIT case), so the first micro-step erased at stale `[0,0,0]` rows and wrote spaces over the header top border (cols 10/15/20); micro frames register no panel rects, so `text_commit()` has no BOX_FILL to repair the tile-0 cells and the holes were permanent for the whole anim. (2) Droplet rows 2-4 overlapped the header panel (rows 0-3), so every droplet move erased header text/border cells the same unrecoverable way and droplets drew over "Day 1" and the bottom border; "Watering..." also sat on the prompt panel's top border row (9). Fix in `main.c`: seed `water_prev_dr` in `water_render()`'s ANIM branch (single source of truth = what was actually drawn), move droplet rows to 4-6 (clear of both panels; a tile-0 erase there is transparent by design), move "Watering..." to row 11 inside the panel. Verified: `tools/harness/scenes/water_timeline.script` (44 dumps, frames 332-500) asserts header+panel intact, droplets only at rows 4-6/cols 10-20, "Watering..." on row 11, RESULT screen clean on all 14 ANIM frames; `water_anim.script` covers hub/prompt/anim x3/result/back. ROM md5 `dce66b6486d20cc99fb60b4ede698567` (256 KB, clean rebuild). |
| #26 | major | gameplay | **shipped 2026-12-19; pending user emulator review** | **Plants need 3 growth stages (user-directed):** sprouting leaf -> small succulent -> blooming larger succulent. Today the plant gfx ignores species/stage (see #21: `plant_gfx_offset` ignores species/stage so growth is invisible). Needs: stage advance logic (per watering/day rules), and the sprite mapping to pick per-stage tiles - land together with #27's art and #21's renderer fix. **CODE DONE 2026-12-19:** stage model locked to 4 data stages (0 leaf cutting rooting its own roots, 1 sprout, 2 young, 3 bloom); stage advance on watering already existed in `water_update`; `plant_gfx_offset` now selects the stage sprite via the 8-family sheet (see #21). **SHIPPED 2026-12-19:** real art in place; headless `water_anim.script` shows stage 0 -> stage 1 tile change on watering. Pending: user emulator review. |
| #27 | major | art | **shipped 2026-12-19; pending user emulator review** | **Sprite generation task: art for ALL succulents in the game (user-directed):** generate 3-stage sprite sets for every species, following the two-step contract (agent writes job files + exact command, human runs `comfy_gen.sh --jobs <ABS>`): 512x512 diffusion, magenta key, `sprite_from_diffusion.py --size 16`, OBJ palette subset of the master palette, `validate_art.py` gate. Depends on #26 (stage design) and #21 (how many slots/rows the sheet must cover); tile budget must stay under the shared 32 KB VRAM ceiling (forest already at 885/896). **PIPELINE DONE 2026-12-19:** `art/jobs/spr_plant_stages.json` frozen (34 jobs: 8 families x 4 stages, seeds 20250000+f*100 + water seed 20259900); `tools/art/build_plant_sheets.py` converts + validates + assembles the 128x64 plant sheet and 32x16 water sheet (gate aborts without touching `game/res/`; synthetic-art end-to-end test PASS, then inputs removed). Makefile auto-assembles + converts + flips `HAVE_PLANT_SHEET`/`HAVE_DROPS_SHEET` when the sheet PNGs exist; `data.asm` includes both `.as` files with placeholder fallbacks until then. **SHIPPED 2026-12-19:** human ran the comfy job (34 sprites, provenance = job file + frozen seeds 20250000+f*100 / 20259900; source md5s in commit message); `build_plant_sheets.py plants` PASS (128 unique 8x8 tiles, 14/15 colors), `drops` PASS (8 tiles); sheets + gfx4snes outputs committed, ROM rebuilt clean with HAVE_* flipped. Pending: user emulator review. |
| #28 | major | content | open | **Three additional locations (user-directed):** a patio table, an indoor growing room with LED grow lights, and an outdoor greenhouse. Related to #3 (placeholder backgrounds for office/patio/basement/greenhouse) - reconcile scope when starting. Each needs: BG art via the master pipeline (1152x864 source -> 256x224, <=896 unique tiles), location logic/unlock in the hub, and headless scene-script verification. |
| #29 | minor | art | **shipped 2026-12-19; pending user emulator review** | **Watering animation art polish (user-directed):** the watering animation currently draws water as three "\|" text glyphs falling down rows 4-6 (cols 10/15/20) of the text layer plus a "Watering..." label; the plants stay static. Make it visually appealing: e.g. proper water-droplet sprites falling from above the plants into the pots, a splash where drops land, and a plant reaction (sway/brighten) while being watered. Constraints: follow the two-step art contract (agent writes job files + exact `comfy_gen.sh --jobs` command, human runs it); sprite pipeline = 512x512 diffusion, magenta key, `sprite_from_diffusion.py --size 16`, OBJ palette subset of the master palette, `validate_art.py` gate; respect OAM limits (128 sprites, 32/scanline) and the windowsill tile headroom (~771/896); keep the #25 micro-frame perf contract (no per-frame text-panel work - sprite OAM updates are the established animation path). Natural to land together with the #26/#27/#21 sprite unit (same pipeline, same screen). Verify with a headless scene script + user emulator review. **CODE DONE 2026-12-19:** `water_anim_step` (HAVE_DROPS_SHEET) drives per-plant sprite droplets on OAM entries 8..15 over page 0: 16-frame fall (slot_y-48 -> slot_y-16, staggered 3 frames/plant), 6-frame splash, then hflip sway; `drop_gfx_load` uploads the 2-sprite sheet at VRAM word 0x0000, OBJ palette group 1 (`tools/art/drop_palette.json`); text layer untouched during ANIM (OAM-only, #25 perf contract kept). Legacy `"|"` glyph path retained under `#else` (water_prev_dr/water_droplet_cell gated). **SHIPPED 2026-12-19:** real art in place; headless `water_anim.script` OAM confirms fall (droplet tile 0, y 94/88), splash (tile 2 at pot y=118, palette group 1), then plant sway (hflip bit set). Pending: user emulator review. |
| #30 | major | audio | **fixed 2026-12-19 (headless-verified; pending user device review)** | **Title music fails on R36S/ArkOS handheld (user-reported, hardware-in-the-loop - no direct device access):** on PC SuperZSNES v0.321 (`/home/devon/Documents/SNES/SuperZSNES_v0.321`) both tracks play perfectly. On the R36S handheld (ARM, ArkOS firmware; wiki: christianhaitian/arkos) the forest track ("pollen resurrection") plays identically to PC, but the title/hub track ("Garden Within") comes out as "a low-note bass rumble at a very slow pace" - unclear whether only the lowest notes play. **Established facts:** single soundbank (one `smconv` conversion), single SPC driver (snesmod `spcLoad`/`spcPlay`/`spcProcess`), single ROM - so the difference is module data or core-specific emulation, not the driver or load code. MOD 0 "Garden Within" (`res/pocket_botanica_garden.it`, tempo 150 / speed 9) is generated by `tools/music/build_garden_it.py` from `pocket_botanica_dawn_flute.it`: patched patterns/order table, new synthesized 264-byte 8-bit pluck sample (slot 12) with hand-patched header (flags bit 0x10 set / bit 2 cleared, length 264, loop 0-264, C5-speed field 8678, pointer to data appended at EOF), patched instrument-12 envelope. MOD 1 "pollen resurrection" (`res/pollen_ressurrection.it`, md5 `08d0cf97acfa5f12d3cce8b3254ba2a4` = the original v0.5 energetic module, tempo 110 / speed 3, inherited samples) plays everywhere. R36S/ArkOS runs the RetroArch snes9x core family (community defaults: snes9x-current or snes9x2010; bsnes "too slow on this chip") - snes9x2010's SPC code predates years of upstream SPC accuracy fixes, so a data-dependent emulation gap is plausible. Load-path note: the title module is loaded once at boot in `main()` (spcSetBank+spcLoad before the loop) and the hub reuses it without reloading; only hub-after-forest does a fresh mid-game `spcStop`+`spcLoad` of the same Garden Within module - a built-in discriminator. **Open device questions (user):** exact core + version on the R36S (RetroArch -> Information -> Core Info); does the hub theme also rumble, or only the title screen; does the hub sound right after returning from the forest (mid-game reload of the same module)? **Triage plan:** (1) collect the device facts above; (2) cheapest test first - try a different SNES core on the device (snes9x-current vs snes9x2010 vs bsnes) with the same ROM; (3) reproduce on PC with the same RetroArch core(s) - if it reproduces, debug locally (the vendored headless snes9x-1.53 harness shares the SPC DSP lineage; can add SPC audio/register capture and bisect against the core's spc.cpp); (4) module bisect via small test ROMs (musiclab playground hosts multiple modules): garden with tempo/speed normalized to 110/3, garden with the synthesized pluck sample muted, garden re-converted with different smconv version/flags - user flashes each via SD and reports; (5) if a core bug is confirmed, file upstream (RetroArch core issue) with a minimal repro (.it + converted bank or test ROM). Reference ROMs: build 014 md5 `a7eb52e977880d36e06973a04d0e0119` and post-#25 md5 `dce66b6486d20cc99fb60b4ede698567` (music unchanged between them). **Progress 2026-12-12 (session 2) — LOCAL REPRO ACHIEVED, bug is snes9x-core-specific:** (a) device triage round 1 (user, R36S/ArkOS): game + controller.sfc boot fine; musiclab ROM — Pollen plays perfectly, Garden Within = base line only (correct timing/pitch, flute channel silent); PC SuperZSNES v0.321 — both tracks perfect. (b) bank provenance cleared: module 0 (garden) byte-identical across all bank versions; committed bank is the device-tested one (embedded at 0x28000 in musiclab.sfc). (c) headless snes9x-1.53 now captures SPC output (PB_AUDIO WAV tap in headless.cpp, 16-bit stereo 32 kHz, time-accurate: 1200 frames = 20.0 s). (d) **decisive mute A/B:** stripped all ch0 (flute) packets at pattern level (`tools/music/it_strip_ch.py`, layout-preserving re-encoder validated by unused-channel round-trip), rebuilt musiclab via `make AUDIOFILES=...` override, captured, diffed vs full capture: during flute note spans the flute-band (500–1000 Hz) energy ratio full/mute = **0.99** — removing the flute changed nothing in its own band, i.e. **the flute contributes ~zero sound in snes9x; snes9x reproduces the bug**. Positive control: stripping the audible bass (ch4) raises its band ratio to 1.13, so the method detects audible channels. (e) note-off/sustain theory dead: variant with ch0 note-off/notecut packets dropped (sustained flute, 101 note-ons kept) also ratio 0.99 everywhere — flute silent in every snes9x variant (full, muted, no-note-off). Earlier correlation p=0.005 was a loudness/density confound (flute indicator correlates ~0.3 with ALL bands); pluck ruled out as confound (r≈0.07–0.12). (f) **key insight:** ZSNES (SuperZSNES) plays the flute, snes9x does not → the fault is in the **snes9x SPC core lineage**, shared by the R36S RetroArch snes9x cores and my headless harness. Not R36S-specific, not module-data-corrupt, not load-path. Next: bisect module content against local snes9x (flute sample format/flags, envelope, pitchbase 496/freq table, voice allocation, 8-bit vs BRR sample handling) to find the exact trigger; then file upstream with a minimal repro. Still pending from user: does musiclab track 1 (First Light/dawn_flute) play its flute on the device; is the pluck audible in Garden on-device; exact RetroArch core + version. **Progress 2026-12-12 (session 2, late) — flute silence is GENERAL, trigger isolated to DOUCHE/flute instrument:** (1) harness determinism control PASSED: same ROM run twice -> byte-identical WAV (md5 fab01076...), so all A/B diffs are real. (2) dawn_flute A/B (booted via temp `load_track(1)` edit, since reverted): full vs ch0-stripped band ratios 0.998-1.0004 across ALL bands (60-3000 Hz), best envelope lag 1 hop corr 0.98 -> **dawn's flute is ALSO silent on snes9x**. The large lag-0 time diff (RMS 0.056) is the 16 ms offset + voice-cascade, not spectral. (3) garden and dawn use the IDENTICAL flute: ins 10 = DOUCHE = smp 10 (flags 0x11 = 8-bit mono uncompressed looped, len 5838, loop 0-5838, c5speed 13081, ptr 0x72B9). DOUCHE is the only long sample (others 66-264 B) and the only high-c5speed one. -> bug is NOT garden-specific construction; it is the flute sample/instrument under snes9x. (4) **PitchBase formula nailed** (smconv `it2spc.c:816-817`): `PitchBase = floor(log2(C5Speed*tuning/8363)*768 + 0.5)`; verified against bank: DOUCHE 13081 -> 496 (+7.74 semitones) matches, saw/pluck 8678 -> 41 matches, PISS/SPLAT 8363 -> 0 matches. The flute's anomalous pitchbase comes SOLELY from DOUCHE's c5speed field. **Morning bisect plan:** (a) patch DOUCHE c5speed 13081->8678 (u32 at `sam_table[9]+60`), rebuild, capture, flute-band ratio -> tests the pitch/pitchbase hypothesis (snes9x mishandling note+496 total pitch, e.g. ftab/octave indexing, while ZSNES tolerates it); (b) swap flute instrument sample ref 10->1 (saw, byte at `ins_table[9]+185`) -> tests DOUCHE data itself; (c) inspect snes9x SPC pitch engine (`/tmp/opencode/snes9x-1.53/apu/SPC_DSP.cpp`) for behavior at high pitch values. Artifacts: `/tmp/opencode/dawn_full.wav`, `dawn_mute.wav`, `dawnmute/dawn_flute.it`, `det_a.wav`/`det_b.wav` (determinism control). Tree restored: main.c reverted, soundbank.asm/h restored, musiclab rebuilt clean (md5 72566442312ef97b69c96a06e0f626c1). **Progress 2026-12-18 (session 3) — ROOT CAUSE FOUND: it was never silent — SURROUND MODE (anti-phase L/R), and my analysis tools were mono-downmixing it away:** (1) Bisect (a) DOUCHE c5speed 13081->8678: bank PitchBase 496->41 verified, audio unchanged -> pitchbase disproven. (2) Bisect (b) flute instrument -> saw1 sample (all 120 note-map entries 10->1): unchanged -> DOUCHE data/length disproven. (3) Envelope disable (ins 10 flags 0x05->0x00, bank ins 9 envlen=0 verified, t_env=255): unchanged -> envelope disproven. (4) Player review: volume chain, vcmd (29-42), key-on all correct; chvol[0]=36 non-zero. (5) **New PB_DSP_FRAMES dump hook in /tmp headless.cpp** (voice regs via spc_core->dsp_reg_value/dsp_envx_value, inserted after the E5 block in S9xPutImage; repo copy NOT yet synced): **voice 0 IS active** — pitch 083E (659 Hz, note 64) for the whole first note, then 09CD (784 Hz, note 67), envx 240->272, outx non-zero throughout. The DSP plays the flute correctly. (6) Flute-only isolation (strip ch1-5): 659 Hz peak present, but `load_wav_mono` (L+R)/2 average reported RMS 0.0001 while stereo L/R each had RMS 0.017 — **L/R correlation = -1.000, perfectly anti-phase**. (7) **Root cause: ch0 channel pan = 100** (IT header offset 0x40; table [100,32,32,20,44,44,32,32]). Player Module_Start _copy_cpan: pan>=65 -> CF_SURROUND (ch_panning=32, right channel negated: volr=255-voll). DSP voice_output applies volr as signed int8 (-64) -> R phase-inverted. Cancels completely in mono; very quiet/centered in stereo. **The flute was never silent in snes9x — every earlier A/B (mute, nooff, c5, saw, noenv) was invalidated by the mono-downmix in load_wav_mono/stft.** Decisive proof: in (L-R)/2 during the first note, full capture 659 Hz = 44.73 vs mute = 0.15; in (L+R)/2 both = 3.41/3.42 (identical). (8) Fix hypothesis: patch ch0 pan 100->32 (matches ch1-3). Panfix build+capture made (/tmp/opencode/garden_panfix.wav) but NOT yet verified (paused before analysis). **Morning tasks:** (i) verify panfix L/R corr positive + mono RMS normal; (ii) apply fix to source .it files (musiclab/res/dawn_flute.it pan table @0x40; game/res/pocket_botanica_garden.it via tools/music/build_garden_it.py — check where the pan comes from), rebuild game + musiclab, verify; (iii) fix load_wav_mono/stft tools to use stereo-aware analysis (e.g. (L-R)/2 difference or per-channel), and re-run the mute A/B sanity check; (iv) sync repo tools/harness/headless.cpp with /tmp version (PB_AUDIO tap + drain fix + PB_DSP_FRAMES hook); (v) commit tools + harness + ISSUES.md; then resume plant-art unit. **FIXED 2026-12-19:** root cause = ch0 channel pan 100 -> snesmod surround (right channel phase-inverted, L/R corr -1.000), cancelling the flute in mono and sounding very quiet/centered in stereo. Fix = ch0 pan 100->32 in `tools/music/build_garden_it.py` (generator, idempotent) + patched `game/res/pocket_botanica_dawn_flute.it` and `musiclab/res/dawn_flute.it` @0x40; regenerated garden differs by exactly 1 byte (offset 64). Verified end-to-end: musiclab capture L/R corr 0.877, 659 Hz in mono sum 43.31 (was 3.41); game ROM capture L/R corr 0.743, mono RMS 0.0333. Game rebuilt clean: 262144 B md5 `718f32fff25e51d655a704aa009a88b3`. Tools fixed: `flute_detect.py` now has `load_wav_stereo`/`load_wav_power` (power signal never cancels anti-phase content) and warns on `load_wav_mono`; repo `tools/harness/headless.cpp` synced with the /tmp version (PB_AUDIO tap + drain fix + PB_DSP_FRAMES DSP voice dump hook). LESSON: never mono-average stereo captures for energy detection — surround panning is anti-phase. The "flute silent on snes9x" conclusion from sessions 2-3 was an analysis artifact; the flute was playing correctly in snes9x all along (DSP dump: correct pitches, healthy envelope). Pending: user device review on R36S (mono vs stereo playback) and the remaining plant-art unit (#26/#27/#21/#29 -> #28). |
| #31 | minor | render | **fixed (headless-verified 2026-12-12)** | **Chopped trees vanish instead of leaving a stump:** `FOREST_STUMP_GFX` was `SPRITE_TILE_BASE + 4`, but pvsneslib's gfxoffset counts 32-byte TILE units and gfx4snes packs sprite k into 8x8-tile slots 2k/2k+1 (top strips) + 16+2k/16+2k+1 (bottom strips) of its 1024 B block, so the stump (sprite 1) lives at +2; +4 pointed into the block's zero padding (fully transparent). Found while designing the #21/#27 sheet mapping; confirmed with headless `forest_pip.script`: pre-chop dump shows the tree, post-chop dump showed an empty slot. Fix: constant -> `SPRITE_TILE_BASE + 2`, plus corrected the stale "16-byte units" comments in main.c and the Makefile. Verified: re-ran forest_pip; post-chop dump now shows the stump sprite in place. Interim build md5 `524307b8d9ab8ac0060f26cfe8bfd06e` (256 KB). |
| #32 | major | render | **fixed (headless-verified 2026-12-19)** | **Arrange screen panels overlapped and text ran off panels (user report 2026-12-19):** `arrange_render` drew the slot-grid panel at (2,2,27,7) over the header panel (1,0,22,4), info text at row 9 on the info panel's own top border, header text "Arrange - %s" (up to 29 chars) past its 22-wide panel, and "Stage: ... Adj: +%d dew/day" (up to 32 chars) past the 32-col screen. Fix: non-overlapping layout - header (1,0,30,4), grid (1,4,30,8) rows 5-9, info (1,13,30,10) rows 14-21 (substates 17-18, seed list 18-21), footer (1,25,30,3); title shortened to "Arrange: %s", stage line to "Adj: +%d/day". Same overflow class fixed in `water_render` header (1,0,23,4) -> (1,0,30,4). Verified headless with new `tools/harness/scenes/arrange.script`: panels separated, all text inside interiors. |
| #33 | major | art | **fixed (headless-verified 2026-12-19)** | **Windowsill background greens rendered brown (user report 2026-12-19):** `game/res/windowsill.png` was a free median-cut `prepare_art.py` quantize whose 15-color palette contained no green at all (nearest slots: mint/teal + clay), so pot plants and corner ornaments quantized to browns. Root cause was the asset, not gfx4snes: `.pal` was bit-exact vs the PNG. Fix: re-prepared from `artwork_source/windowsill_256x224.png` (md5 `5e9cefd8...`) with `prepare_master.py` (master-palette snap; deltaE mean/p95/max 0.0487/0.0925/0.2247 PASS, palette incl. sage_soft); gfx4snes re-convert, `.pal` verified 16/16 bit-exact vs PNG, `windowsill.pic` found in built .sfc at 0x10000. Headless hub dump confirms green pot plants, corner ornaments, and window foliage. |
| #34 | major | render | **fixed (headless-verified 2026-12-19)** | **Forest minigame rendering (user report 2026-12-19): (a) Clear Cut box rendered behind the stump sprites; (b) second forest visit showed succulent sprites instead of trees/stumps.** Root causes: (a) forest sprites use OBJ priority 3 (D+12 in the core's depth table) while `text_commit` clears the text tiles' priority bit (BG1 low = D+11), so sprites win; (b) `forest_gfx_loaded` was never reset - after the hub uploaded the plant sheet to the shared VRAM 0x0800/OBJ palette group 0, re-entering the forest skipped `forest_gfx_load()` and rendered plant tiles. Fixes: uploading either OBJ set now invalidates the other's loaded flag (symmetric resets in `plant_gfx_load`/`forest_gfx_load`); the Clear Cut celebration calls `clear_oam()` before drawing so no sprite pokes through the panel, and the panel itself is now a full-width (1,6,30,12) letter-spaced "C L E A R   C U T ! ! / Y O U   W I N !" celebration with centered dew line and A/B skip (the font is fixed 8x8 ASCII, so bubble letters = spaced caps). Verified headless with new `tools/harness/scenes/forest_twice.script`: second visit shows trees (OAM tile 128, pips), Clear Cut dump shows the panel with all sprites hidden. ROM md5 `3c6b20adcdede0064ca4b54d6da113f3` (clean builds reproducible). |
| #35 | major | audio | **fixed (headless-verified 2026-12-19)** | **Hub music stops looping after ~23s (autopilot playtest, user-reported):** hub capture showed steady RMS ~0.04 until ~23s, then a flat stuck drone (RMS 0.0182, identical every second); DSP voice dumps at 40s/50s were byte-identical — the SPC sequencer had stalled, not looped. Musiclab stalled identically, so it was module data, not game code. Root cause: `tools/music/build_garden_it.py` emitted a note *release* and the next note on the **same row/channel**; smconv appends both events to the SPC row buffer, but `Module_ReadPattern` consumes at most one event per channel per row, so the stream desynced into garbage flags/commands and the sequencer froze mid-pattern. Fixed in the generator: one event per (row, channel), notes win over releases (a retrigger releases anyway). All 4 patterns now decode with consumed == pattern spacing and zero commands; 90s headless capture plays steadily (RMS ~0.035-0.038 throughout, vs freeze at 23s before). Garden `.it` regenerated (md5 `8c2908f3…`); musiclab shares the same file. |
| #39 | render | dma | **fixed (headless-verified 2026-12-20)** | **Banner + text-box corruption on SuperZSNES (user report):** headless snes9x rendered both banners cleanly, but `oamInitGfxSet` reprograms channel 7 for the palette DMA immediately after starting the tile DMA, and the NMI text-map DMA (channel 0) can be pending at upload start; on deferred-DMA cores the transfers fire with swapped $43xx/$2116 regs, garbling banner tiles and panel/text maps. Fix: `dma7_vram`/`dma7_cgram`/`obj_set_upload` in `game/src/main.c` bracket every channel-7 transfer with `WaitForVBlank()` (pointer split via the `dmaMemory` union), used by all five OBJ set loaders (plant, drop, forest, clearcut, goodnight). Verified: clean rebuild, 256 KB, ROM md5 `95bce76a…`; VRAM + CGRAM byte-exact vs `.pic`/`.pal` for forest, clearcut, goodnight, water (plant + drops), forest art intact, art region identical to forest-only dump; second Clear Cut dump 0 bad tiles + exact OAM grid. |
| #38 | cosmetic | render | **fixed (headless-verified 2026-12-20)** | **Clear Cut banner garbles on second+ play (user report):** `clearcut_gfx_loaded` was never reset by `plant_gfx_load`/`drop_gfx_load`/`forest_gfx_load`, so re-entry skipped the VRAM 0x0000 upload and rendered plant/forest/drop tiles. Fix: banner flags declared early and invalidated by every competing OBJ set upload. **Goodnight text white-on-blue, no border (user report):** replaced `consoleDrawText(5,10,"Goodnight...")` with a programmatic night-sky OBJ banner (crescent moon, stars, Zzz, cream-to-gold letters on an indigo plank, `tools/art/build_goodnight_banner.py` + `goodnight_palette.json`, same 64-sprite/0x0000/split-DMA pattern as #37); morning case 2 now `clear_oam()`s the banner. Verified: clean rebuild, 256 KB, ROM md5 `7e3554dd…`; headless: goodnight case-0 dump 0 bad VRAM tiles + exact OAM grid over cabin; second Clear Cut dump 0 bad tiles + exact grid. |
| #36 | minor | art | **shipped 2026-12-19; pending user emulator review** | **Goodnight screen is black + text only (user-directed):** cozy log-cabin diffusion art wanted (bed in corner, roaring fireplace, candlelight). Job written: `art/jobs/bg_sleep_cabin.json` (1152x864, seed 20260001, `pb/bg_sleep_cabin`). Code gated on `HAVE_SLEEP_CABIN` (Makefile `wildcard res/sleep_cabin.png`, own `.rodata_sleep` bank, placeholder `.as` stub until then): `sleep_update` case 0 loads the cabin on BG2 under the "Goodnight..." text (morning screen retains it; title case 0 reloads title art over it) instead of `clear_bg()`. Fallback build clean, 256 KB, md5 `4167edb5…`; gated path proven headless with a stand-in asset (art under Day 2 text, `.pic` in ROM) then removed. Next: human runs comfy, then `prepare_master.py` -> `validate_art.py` gate -> gfx4snes -> headless dump. |
| #37 | cosmetic | render | **fixed (headless-verified 2026-12-19)** | **Clear Cut! You Win! popup too plain (user-directed):** letter-spaced ASCII text in a panel. Path chosen: programmatic, not diffusion (message is fixed text that must stay legible; the dew count stays dynamic on the text layer; a BG overlay would blow the forest scene's 885/896 tile budget). `tools/art/build_clearcut_banner.py` generates a forestry-themed wood-sign banner: extruded gold-to-orange letters with ink outline, cream sunlit top row, leaf/sparkle/dew accents, all on a 16-color palette (`tools/art/clearcut_palette.json`). Packaged as 64 16x16 OBJ sprites (128x128 sheet, banner tile t = sheet sprite t); `validate_art.py --mode obj` gate runs before writing. `clearcut_gfx_load`/`clearcut_banner_draw` in `transition_update` replace the text panel; dew line + "A: back to hub" stay on the text layer below. Verified: clean rebuild, no warnings, 256 KB, ROM md5 `1035e0dd…`; `clearcut_banner.pic` in ROM at 0x19c80; `forest_twice.script` dumps 14-15 show the exact 64-sprite OAM grid over the forest clearing. **Follow-up (user emulator screenshot, 2026-12-19): top/bottom strips garbled, dew/prompt bare white-on-blue.** Two causes: (1) the 256-tile banner at VRAM 0x0800 spanned 0x0800-0x1800, clobbering the first 128 BG2 art tiles (forest canopy/edge tiles) — headless VRAM dumps confirmed 0x1000-0x1800 differed from the forest-only dump; moved the banner to word 0x0000 (ends exactly at the 0x1000 art boundary; invalidates `drop_gfx_loaded`). (2) A single 8 KB channel-7 DMA left VRAM tiles 183-255 garbled (deterministic; ROM data correct) — upload now split into two 4 KB halves. Also boxed the dew/prompt lines in `text_panel(1,9,30,6)`. Verified: clean rebuild, 256 KB, ROM md5 `ff6b54bc…`; headless dump 14: 0 bad banner tiles, art region byte-identical to forest-only dump, exact OAM grid, banner + panel render over intact forest. |
| #15 | minor | tooling | open | **Headless harness script bug (found while debugging #14):** `DUMP=` script lines share frame slots with button events and were zeroing the injected button mask mid-frame, so any press coinciding with a dump never reached the game — misdiagnosed earlier as lag-frame input drops (#12). Fixed in the harness (DUMP-only events no longer clobber the mask). Also: `ALLOW_INVALID_VRAM` env var added to toggle `BlockInvalidVRAMAccess`, and joypad/NMI traces gated behind `REGTRACE`. Headless input scripts must hold buttons ≥4 frames (lag frames still skip ISR pad reads). |

---

## Build Log

### Build 014 — v0.13 (current)

- **ROM:** `game/pocketbotanica.sfc` md5 `a7eb52e977880d36e06973a04d0e0119`
  = `game/archive-builds/pocketbotanica.sfc.014` = `game/pocketbotanica-v0.13.sfc`
- **Date:** 2026-12-11 — user-directed release. User emulator review
  confirmed the requantized title art and the forest music; clean rebuild
  (`make clean && make`): 0 warnings, 262144 B, regenerated res artifacts
  byte-match the tracked copies.

Contents (post-013 fixes):

User emulator report on v0.12: hub palette "completely off" vs source art,
and plant sprites sitting on the windowsill instead of the table.

- **Forest clearing scene + forest sprite art (formal workflow, first
  end-to-end run):** jobs `bg_forest_clearing.json` / `spr_forest_tree.json`
  (seeds 0), human-run generation. Bg: 15/15 master colors, ΔE mean 0.0525,
  885/896 tiles, validate PASS; wired into `forest_enter()` (BG2 swap; both
  exit paths already restore the location bg via `hub_dirty`). Sprites:
  `sprite_from_diffusion.py` bg-keying bug fixed (squared-vs-linear OKLab
  mixup keyed brown trunks as background); tree/stump PASS obj gate;
  promoted to res/ + converter rules (sheet wiring: next bullet).
  `comfy_gen.sh --jobs` now documented as absolute-path-only.
  ROM md5 `2fc54e30c59296a3183c9f30a712f118`, 262144 B, 0 warnings,
  clean rebuild deterministic. Background user-approved on emulator
  2026-12-11 ("background is perfect").

- **Forest sprites wired (#17):** tree+stump OBJ sheet (res/forest_objs,
  32x16, one 16-color OBJ palette) replaces the succulent placeholder in
  the forest; chopped trees swap to stumps in place; tree grid moved
  inside the clearing (measured off the quantized bg: open grass y 96..168
  / x 48..208). Leaving the forest clears succ_gfx_loaded so the hub
  reloads the succulent set + palette. ROM md5
  `1954b178c0087e6bfc9f1806981cc727`, 262144 B, 0 warnings, deterministic.
  Awaiting user emulator review.

- **Forest health pips:** per-tree 3-chip indicator on the text layer
  (BG1), not OAM: one new 8x8 pip tile in gen_ui_tiles.py (tile 105,
  lime fill + dark-green outline so it reads on grass and dirt; palette
  slots 4/5 added to text_pal_ext), drawn as map cells in the row under
  each tree (rows 15/19), erased+rewritten on entry and every chop.
  Tree row-2 x nudged 4px so the 3-pip run centers under the 16px sprite
  on the 8px map grid. ROM md5 `c2439a86fab58d7d76de4404745c59d4`,
  262144 B, 0 warnings, deterministic. Headless-verified; forest reviewed
  again at build-014 sign-off (music check) with no pip complaint.

- **Pip triage + stale-intermediate build fix (user-reported "no pips"):**
  headless self-triage showed the pip path (map cells -> text_commit ->
  vblank DMA -> BG1 fetch) was correct all along and pips render in a clean
  build (15 pips x 16 lime px, 3->2->1->stump per chop). The discrepancy
  traced to a BUILD bug, not a render bug: the generated `.inc` files feed
  the tcc step (`main.c -> main.ps`), but the Makefile pinned them to
  `src/main.obj`, so make rebuilt main.obj from a STALE main.ps (its only
  prerequisite is main.c). snes_rules deletes main.ps/main.asm only on a
  SUCCESSFUL build, so an interrupted build (e.g. `make | head`, SIGPIPE)
  strands a stale main.ps that later builds silently reuse -- the
  regenerated blob never reaches the ROM. Fixed by pinning the .inc list to
  `src/main.ps` (first link of the chain). Verified: a stranded garbage
  main.ps + touched .inc now forces tcc to re-run.

- **Title requantized on the master flow (user: "muted and dull"):**
  source re-supplied at /home/devon/comfy/output/title/ is byte-identical
  to artwork_source/title_hires.png (md5 a7749950a4e9f060e703ae7a18031814),
  so this was a pure requantization. The shipped title was legacy
  free-palette art (off-grid, tan logo, beige pots). The master flow
  exposed a palette gap: no ultramarine, so the porcelain pots (median
  #121A7A, hue ~235 deg) split into violet/plum; and a 15-cluster median
  cut never isolates the cobalt. Fixed via master palette v3 (+cobalt
  family) and prepare_master.py `--pin` + deterministic hill-climb
  refinement (PROGRESS.md E11). New art: deltaE 0.0604/0.1160 vs old
  0.0666/0.1430, tiles 794/896; promoted with the documented per-asset
  gate margin `--max-delta-mean 0.061`. ROM verified (cobalt word 0x3C62
  in title .pal slot 1, old words gone; headless boot frame shows cobalt
  pots). User-confirmed 2026-12-11 (build 014).

- **Forest music (#24):** the soundbank now carries two modules -
  `res/pollen_ressurrection.it` (copy of `res/music_archive/
  pocket_botanica_energetic_v1.it`, md5 08d0cf97acfa5f12d3cce8b3254ba2a4)
  as `MOD_POLLEN_RESSURRECTION`. `main.c` music management is state-driven:
  forest entry spcStops/spcLoads the pollen module and loops it
  (`spcSetMusicLoop(1)`), hub entry restores `MOD_POCKET_BOTANICA_GARDEN`,
  sleep/transitions stay silent, and the title path reloads the garden
  module if pollen was left loaded. Headless forest scene still completes
  all frames (the spcLoad swap does not stall the state machine); audio
  itself awaits the user's ears.

- **Palette ground truth (#6):** vibrancy pass reverted (prepare_art.py
  defaults sat/pal-sat/pal-val = 1.0); windowsill regenerated from
  artwork_source/windowsill_256x224.png.
- **R/B mirror root-caused and fixed:** gfx4snes `palette_convert_snes()`
  packed R into CGRAM bits 10-14 / B into 0-4; fixed in
  tools/gfx4snes/src/palettes.c (upstream bug; explains why only gfx4snes
  assets mirrored while gen_ui_tiles.py text/panels were correct). All
  .pal regenerated in true SNES order, verified 15/15 vs PNG palettes;
  on-screen hub/title now match artwork_source hues (orange table,
  lavender walls, green trees, terracotta pots).
- **Sprite placement:** slot_y {88,138} -> {134,152} (pot bases on the
  table wood; panel top at y=152) and slot_x {24,72,120,168} ->
  {50,96,142,188} (col 0 was left of the table's slanted back-left edge);
  coordinates measured off the source art, wood spans y 124..166 /
  x 34..202 at the back edge.
- **Title regenerated** from artwork_source/title_hires.png with neutral
  knobs (--size 256 224); title_bg.pic 26,304 B, within the 28,672 B
  tile-budget. On-screen title now source-faithful too.
- **ROM:** `game/pocketbotanica.sfc` md5 `3df24d4f9b17d85eee9115f0f664f221`
  (clean rebuild deterministic); headless battery: hub/arrange/water/title
  renders verified against source hues; 0 warnings; 262144 B.

### Build 013 — v0.12

- **ROM:** `game/pocketbotanica.sfc` (md5 `1c4f265c0e794de7b1cb854d36e90c63`)
  = `game/archive-builds/pocketbotanica.sfc.013` = `game/pocketbotanica-v0.12.sfc`
- **Date:** 2026-12-10 — code-review remediation; user-directed release.

Code-review remediation (`CODE_REVIEW_2026-12-10.md`, R-01..R-22):

- **R-01:** header now declares RAM + battery SRAM (`CARTRIDGETYPE 02`,
  `SRAMSIZE 02` in game/Makefile; hdr.asm regenerated). Saves were only
  working on snes9x via its BSRAM auto-detect heuristic; strict emulators
  and flash carts would not persist them.
- **R-02 (#11):** forest chop sentinel `9999` -> `32767`; trees 0/6 were
  unselectable, making CLEAR CUT unreachable. Headless: forest now clears
  to "CLEAR CUT!! / Earned N dew!".
- **R-03:** `res/ui_tiles.inc` Makefile rule + CWD-independent output path
  in `gen_ui_tiles.py`; `make clean && make` works end to end.
- **R-04/R-07:** save format gets magic (`'PB'`) + version (2) + field
  clamping (`sanitize_save`); dead fields (`set_bonuses`, `visited_today`,
  `plant_watered`) and dead code (`clear_bit`, `forest_trees`, `bg_map_*`)
  removed. Old-format saves are rejected -> new game.
- **R-08..R-16, R-19:** arrange DOWN wrap symmetry; one-shot unlock banner
  (`seen_mask`); reveal timer ticks in every hub mode; shop sell prints the
  real price; arrange/water/enc panels normalized to border+rows+border
  (enc list/detail shifted below the 4-row header); RNG high-bit extraction
  + boot-entropy seeding; erase-confirm substate before overwriting a save;
  text layer made uniformly OBJ-behind (priority-bit strip per commit);
  zero compiler warnings; sub-mode exits no longer re-upload the background.
- **R-20/R-21:** gfx4snes binary + objects + `__pycache__` untracked and
  ignored (converter built on demand); `windowsill_old.png` deleted and the
  orphan `intro_bg.pic` rule removed; README documents the archive policy
  and the legacy `art/scripts/` folder; SPEC/UI_REWORK_STATUS/ISSUES drift
  fixed.
- **Incident found while verifying (#18):** clean rebuild regenerated
  palettes with the stale unpatched gfx4snes binary (R/B swapped);
  converter rebuilt from source + hook prerequisite added; regenerated art
  byte-matches the tracked artifacts.
- **Deferred to 014+ (tracked):** R-05/R-17 module split (#20), R-06 sprite
  layer (#21), R-18 forest design (#22), R-22 harness vendoring (#23).
- **Verification:** headless battery on the final ROM - forest clear, all
  six screens' panels, sell message, water ANIM commits, erase-confirm UI,
  `make clean && make`, 0 warnings, 262144 B. Save persistence itself needs
  a real-emulator check (#19): the headless harness never writes SRAM.

### Build 012 — v0.11

- **ROM:** `game/pocketbotanica.sfc` (md5 `51cab06dfe3e3896733db3ca69377847`)
  = `game/archive-builds/pocketbotanica.sfc.012` = `game/pocketbotanica-v0.11.sfc`
- **Date:** 2026-12-10 — approved by user (emulator re-test of the freeze,
  forest and shop fixes passed).
- **Changes:**
  - **Fix #14 + save-select freeze:** text-map commit DMA deferred to the
    vblank NMI (`txt_dma_pending` + `vblank_idle()` performs the
    `dmaCopyVram`). Root cause: main-loop-context commits can execute
    mid-active-display (loop phase drifts after `load_background()`'s
    blocking `setScreenOn()`), and emulators discard VRAM writes during
    active display — the text layer froze on the previous screen while
    art updated. See #14.
  - **Hub status panel resize** (pre-existing since v0.10): `text_panel(1,0,18,2)`
    (two border rows, no interior) → `text_panel(1,0,18,4)` with text on
    rows 1-2.
  - **OAM sprite-id fix (#16):** every `oamSet`/`oamSetEx` call site now
    passes `index * 4` (pvsneslib ids are byte offsets). Previously all
    plant/tree sprites collided into sprite 0 — forest minigame showed no
    trees and hub/water showed at most one plant sprite.
  - **Forest + shop panel sizing (#16):** border-only panels replaced with
    interiors that match their text rows; shop item list/cursor/labels
    repositioned to fit the 32-col screen.
  - Retained-mode rollout, diagnostics cleanup, `vblank_idle` NMI and the
    rest of the build-012 prep carry over from the perf work
    (see PERF_STATUS.md).
- **Verification (headless, blocking ON = emulator default):**
  title→save-select→hub commits land (frame-traced: title text out of VRAM,
  hub text in at +8 frames); hub→forest commits land (#14); water ANIM
  micro-updates land every 4 frames; steady 1.00 f/iter on hub/forest/water;
  ROM exactly 262144 B, 7 pre-existing qualifier warnings only.
### Build 011 — v0.10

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
  - **(user, build-012 prep) "Music is good."** — "Garden Within" ear-check PASSED on the
    user's emulator; the track is accepted as the mainline theme. Music item closed.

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
