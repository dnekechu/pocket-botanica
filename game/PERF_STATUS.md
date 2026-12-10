# Pocket Botanica — Performance Worklog / Session Status

_Last updated: build-012 prep session (retained-mode rollout COMPLETE + verified; diagnostics
cleaned; production ROM rebuilt). Resumable handoff._

## Goal
Get the main loop to a solid 60 Hz on all screens (was 18–26 Hz originally), as part of
polishing the game toward a mainline SNES release. Build/release numbering: 010=v0.9,
011=v0.10 approved; **next formal build is 012 (v0.11) — do NOT archive/tag until the user
approves.**

**STATUS: the perf work is DONE and verified. All screens run 1.00 f/iter steady-state with
correct pixels. The production source is clean (no probes, `spcProcess` active, ROM exactly
262144 B). Remaining: user emulator test + "Garden Within" ear-check, then formalize 012.**

---

## 1. Root cause (MEASURED — do not re-derive)

Instrumented headless snes9x with per-function opcode counting. Per-frame cost on the old
immediate-mode renderer: `text_panel` (static panel, 198 cells) ~3.6k ops + `text_overlay`
2 KB memset ~3.1k ops + ISR/loop/DMA ~7.9k ≈ **~14.6k ops/frame ≈ right at the ~357k-cycle
NTSC budget → frame drops**. Bisection showed each piece alone fits the budget; their sum
overruns it.

**Architectural root cause:** every screen re-cleared the whole 2 KB text map AND re-stamped
its *static* panels every frame, and `text_commit()` DMAs the full 2 KB every frame (because
`text_overlay()` sets `text_cleared=1` every frame). Redrawing static content 60×/sec is the
waste. A full redraw measures ≈66k ops ≈5 frames (E12 force-redraw test) — so per-frame full
redraw is architecturally excluded; retained mode is the only viable path.

**Fix = retained mode:** the map persists in WRAM; a screen redraws (and DMAs) only when its
content changes. Static/idle frames do ~zero text work and skip the DMA entirely.

---

## 2. Retained-mode mechanism (IMPLEMENTED in game/src/main.c)

```c
static u16 text_gen = 1;
static u16 text_gen_drawn = 0;
static void text_invalidate(void) { text_gen++; }
static u8  text_needs_draw(void)  { return (u8)(text_gen != text_gen_drawn); }

/* screen-identity tracker: invalidate on game_state/title_substate/hub_mode change */
static u8 txt_id_gs = 0xFF, txt_id_ts = 0xFF, txt_id_hm = 0xFF;
static void text_screen_sync(void) {
    if (game_state != txt_id_gs || title_substate != txt_id_ts || hub_mode != txt_id_hm) {
        txt_id_gs = game_state; txt_id_ts = title_substate; txt_id_hm = hub_mode;
        text_invalidate();
    }
}
```

`text_screen_sync()` runs once per frame in the main loop **immediately before
`switch (game_state)`**, auto-covering every screen/mode/substate transition so newly entered
screens always draw.

Per-screen contract:
- Gate the render: `if (text_needs_draw()) { text_gen_drawn = text_gen; ...existing draw... }`.
- `text_invalidate()` on fresh presses that change the display (cursor/travel) and on timer
  crossings that show/hide an element.
- Per-frame side effects (timer ticks) run OUTSIDE the gate; invalidate only on the crossing
  that changes what is on screen.
- Exits (state/substate/mode changes) are covered by `text_screen_sync()`.

### Animated screens: targeted micro-updates (NOT full redraws)
- **Water ANIM:** droplets move 3 cells every 4 frames via `water_anim_step()` — direct WRAM
  cell writes (`water_droplet_cell`) + `scr_txt_dirty=1` so `text_commit()` DMAs; no memset /
  panel re-stamp. Droplets live in map rows 2–4, **outside** every panel rect (header rows 0–1,
  prompt rows 9–13), so the commit fill-loop never touches them.
- **No per-frame OAM rewrites** in tight loops: pvsneslib `oamSet`/`oamSetEx` port writes cost
  ~10k+ ops per `clear_oam`+`draw_loc_sprites` pass. Water ANIM draws plants once via the
  entry full render (OAM persists); hub keeps per-frame sprites (measured 1.00 there).

### Per-screen status — ALL DONE + VERIFIED
| screen | function | retained | notes |
|---|---|---|---|
| title case 0 (boot/art) | `title_update` case 0 | n/a (runs once) | loads art, one `text_overlay` |
| title case 1 (title) | `title_update` case 1 | draw-once | no per-frame text |
| title case 2 (save slot) | `title_update` case 2 | **DONE** | gated; invalidate on UP/DOWN |
| title case 3 (continue/new) | `title_update` case 3 | **DONE** | static, drawn on entry |
| hub main menu | `hub_main_update` | **DONE** | text gated; sprites per-frame |
| arrange | `arrange_update` | **DONE** | cursor move invalidates (DOWN=+GRID_COLS) |
| water INIT/ANIM/RESULT | `water_update` | **DONE** | ANIM via micro-updates |
| shop | `shop_update` | **DONE** | |
| encyclopedia sub0/sub1 | `enc_update` | **DONE** | |
| forest | `forest_update` | **DONE** | draw-once, unchanged code |
| sleep case 0 / case 2 | `sleep_update` | **DONE** | case 0 draw-once; case 2 gated, invalidate 1→2 |
| transition | `transition_update` | **DONE** | draw-once on entry; 120-frame timer → dest |

---

## 3. Verification (build-012 prep)

**Rate sweep** (v0.12 with `spcProcess` stubbed for headless input alignment; iter/lag read
from the `.wram` sidecar): **steady-state 1.00 f/iter on every screen** — title, hub, arrange,
water, shop, enc, forest, sleep. Occasional transient 1.1–2.0 spikes coincide with
lag-counter increments on input / screen-entry frames (the known redraw hitch, issue #13),
not steady-state lag. vs. 18–26 Hz (2.3–3.3 f/iter) before the work.

**Pixels:** v0.12 renders correctly on all panel screens — hub, water (droplets over art),
sleep, title case 2 (save-slot), shop — all opaque FFVI-style panels, clean borders, legible
text. Transition screen verified (draw-once, 1.00, → hub after 120 frames).

**Frame-timed v0.10↔v0.12 pixel parity is NOT a valid test:** v0.10 (immediate-mode) runs
18–26 Hz on some screens while v0.12 runs 60 Hz, so the same frame number lands on different
game states (different `current_loc` → different scene art). Observed as huge diffs early that
converge to ~111 px (art-column) later. Verify v0.12 against its own correct rendering, not
against v0.10 frame-by-frame.

**Fill-loop:** `text_commit()` must keep the panel-interior fill (spaces written by
`consoleDrawText` as tile-0|priority `0x2000` become `BOX_FILL` or art bleeds through). It was
briefly removed during cleanup and restored; it runs only on commit frames and is a no-op when
`panel_nrects==0` (e.g. water ANIM micro-update frames).

---

## 4. Production state (game/src/main.c) — CLEAN

- No probes, no `diag_force`, no `g_panel_cells`, no `c0_runs`/`tu_runs`/`tu_last_sub`, no
  `g_loop_iter`, no `probe_regs`. The only "probe" left is `slot_probe_day()` (a real
  save-slot helper).
- `spcProcess()` **active** in the main loop; `nmiSet(vblank_idle)`; music management active.
- `text_overlay()` uses `memset` (+ `#include <string.h>`) — intentional (cheapest clear; runs
  only on redraw frames).
- `text_commit()`: conditional (`scr_txt_dirty || panel_nrects || text_cleared`) panel
  fill-loop + flag consumption + sets `txt_dma_pending`; **the 2 KB `dmaCopyVram` itself runs
  in the vblank NMI** (`vblank_idle()`), never in main-loop context. Reason: the loop's phase
  vs vblank drifts after `load_background()`'s blocking `setScreenOn()`, and emulators
  (snes9x default) silently discard VRAM writes landing during active display — a
  main-loop-context commit was dropped on some transitions and the text layer froze on the
  previous screen (ISSUES #14 + save-select-over-windowsill). NMI-fired DMA always lands in
  vblank. Verified headless with blocking ON: hub/forest/water commits land, 1.00 f/iter.
- Build: `cd game && unset PVSNESLIB_HOME && make` → ROM exactly **262144 B**; only the 7
  pre-existing pointer-qualifier warnings (~lines 1501,1507,1509,1519,2147,2252,2254; issue #5).

### Headless SPC caveat (harness-only, NOT a ROM defect)
`spcProcess()` stalls the headless snes9x harness to ~7 f/iter. **Pre-existing** — confirmed by
building clean v0.10 (HEAD) with a rate probe: it also runs ~7 f/iter on this harness with
`spcProcess` on. On the user's real emulator v0.10-with-music was playable, so this is a
headless-harness SPC-emulation artifact. **Consequence:** any headless test that navigates by
frame-timed input must stub `spcProcess` (so the loop runs 60 Hz and the script aligns); the
production ROM ships it enabled. Rate/pixel verification builds therefore differ from the
production ROM only by that stub + the rate probe.

---

## 5. Tooling / harness quick reference
- **Game build:** `cd game && unset PVSNESLIB_HOME && make` (errors if PVSNESLIB_HOME is
  preset). ROM must be exactly 256 KB. Toolchain at `pvsneslib-home/pvsneslib` (v4.8.0, untracked).
- **Headless snes9x (instrumented, EPHEMERAL /tmp):** `/tmp/opencode/snes9x-1.53/build/snes9x-headless`.
  Run: `cd /tmp/opencode/snes9x-1.53/build && rm -f ~/.snes9x-headless/*.srm && timeout 180 \
  ./snes9x-headless <rom> <frames> <out.raw> <script>`.
- **Input script:** `<frame> [BUTTONS] [DUMP=<path>]`; BUTTON replaces mask (bare frame =
  release); `padsDown` is EDGE-triggered, so a hold = one toggle; use 20+ frame holds to survive
  lag-frame input skips. **Script-parser gotcha:** two events on the same frame — the second
  overwrites the first's mask (a DUMP-only line eats a press). Always merge: `140 A DUMP=/path`.
- **Rate probe (`.wram` sidecar, NO forced DMA needed):** with a probe writing iter/lag to text
  -map cells 0/1 each frame, read `struct.unpack_from('<HH', d, 0x8008)` from `<dump>.wram`
  (`scr_txt_font_map` = `$7E:8008`; the sidecar dumps `Memory.RAM[0x0000..0xA000]`). rate =
  frames/(iter Δ). Place the probe LAST in the loop body so a redraw memset can't clobber it
  before the sidecar samples. (The old `.vram`@0xB000 method required `diag_force`; gone now.)
- **Framebuffer (.raw):** 8-byte header (W,H uint32 LE) + RGB555 rows (uint16/px). Convert with
  PIL: `r=(p>>10)&31; g=(p>>5)&31; b=p&31;` scale `(v<<3)|(v>>2)`. **No BGR swap** (verified).
  Exclude stripe cols x%8∈{3,4} when analyzing (pre-existing artifact #8).
- **Verification scripts:** `/tmp/opencode/art/ratesweep.py` (rate via .wram),
  `/tmp/opencode/art/parity.py` (v0.10↔v0.12 framebuffer diff — see §3 caveat), input scripts
  `s_arr/s_wat/s_shp/s_enc/s_for/s_slp/s_tv/hub2p/memset/c2move.scr`.
- **Harness gotchas (fixed this session, re-apply if /tmp wiped):** script `DUMP=` lines used
  to zero the injected button mask mid-frame (presses co-scheduled with a dump never reached
  the game — the old "#12 input drop" mystery); DUMP-only events now leave the mask alone.
  Buttons must be **held ≥4 frames** in scripts (lag frames still skip ISR pad reads).
  `ALLOW_INVALID_VRAM=1` toggles `BlockInvalidVRAMAccess` (default ON = emulator-typical);
  `REGTRACE=1` enables the DMA-exec / NMI traces used to root-cause #14. Text-map VRAM byte
  offset = **0xB000** (word addr 0x5800 ×2); map cell = `(char-0x20)|0x2000`, but **spaces are
  not 0x2000** — never put spaces in scan patterns (false negatives).
- **Opcode counters (in /tmp snes9x, re-apply if /tmp wiped):** `cpuexec.cpp` opcode-count hooks
  + `headless.cpp` `OPS=1`/`FNCHK` printing; PC ranges from `game/pocketbotanica.sym`. Rebuild
  per `build-headless.sh` CORE_OBJS. (Only needed if re-profiling; the perf question is settled.)

---

## 6. Next steps (ordered)
1. **User emulator test** of the production ROM: 60 Hz feel on all screens + the two freeze
   fixes (**save-select→windowsill** and **forest entry**, ISSUES #14 — root-caused to
   mid-active-display VRAM writes being discarded; commit DMA now NMI-deferred) + the hub
   status-panel fix. ~~"Garden Within" ear-check~~ **DONE — user confirmed "Music is good"**.
2. Address any user observations; fix `tools/music/build_garden_it.py` if the track needs work.
3. **Formalize as build 012 / v0.11 ONLY after user approval** (ISSUES.md build section +
   `archive-builds/pocketbotanica.sfc.012` + tag).
4. Backlog: #11 (forest stall), #12 (lag-frame input drops), #13 (entry redraw hitch),
   #10 (text VOffset 1px), #8 (stripes), #3 (location art), #6 (art refinement), #5 (qualifier warns).

---

## 7. Constraints & workflow reminders
- **tcc-816:** no stdint.h (use u8/u16/s8/s16), no anonymous enums, no C99 for-loop decls, no
  malloc/printf/float, no `static const` in switch cases, C89 + static helpers, non-blocking
  state machines.
- `artwork_source/`, `samples/`, `pvsneslib-home/`, `start.md`, `inspiration.md` stay local/gitignored.
- User is **audio/visual ground truth** (headless harness is muted); user records to
  `musiclab/recordings/`.
- UI text backed by opaque FFVI-style panels, clean borders.
- GitHub PAT in `~/.git-credentials` (outside repo, `credential.helper=store`); expires ~Jan 8 2027;
  on 403 push, swap the token line.
- Dead ends (do NOT re-test): INIDISP/blanking, static regs state, VRAM churn, stale tile cache,
  ZBuffer staleness, palette routing, CGDATA staleness, window regs, "CGRAM entry 0 zeroed",
  "16 B/tile text layer", "R/B mirrored framebuffer", capstone 65816 mode, DMA trace undercounting,
  full-map commit DMA as case-2 bottleneck, text_panel iteration-count bug, Floyd–Steinberg
  dither, per-frame full redraw (5 frames), per-frame OAM rewrite in water ANIM, frame-timed
  v0.10↔v0.12 pixel parity (loop-rate skew).
- PPU facts: `scr_txt_font_map` = `$7E:8008` (WRAM, fast); `.wram` sidecar offset for it = 0x8008.
  VRAM words: font 0x5000-0x55FF, boxes 0x5600-0x571F, text map 0x5800-0x5BFF, art tiles 0x1000,
  art map 0x6800, scratch 0x7800. SNES CGRAM word format `xBBBBB_GGGGG_RRRRR`. Text-map cell =
  `(char - 0x20) | 0x2000`; space = `0x2000`; index = `row*32 + col`.