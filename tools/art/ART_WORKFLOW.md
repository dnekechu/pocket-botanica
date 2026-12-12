# Pocket Botanica — Art Asset Generation Workflow

**Status: canonical, 2026-12-11.** This is the standard procedure for
creating any art asset (background, title, sprite) from concept to ROM-
ready file. It replaces ad-hoc generation (which produced off-resolution
sources, drifting palettes, and inconsistent quantization). Companion
history: `ART_PIPELINE_STATE_2026-12-11.md`, `tools/art/PROGRESS.md`.
Legacy: `art/scripts/` + `art/palettes/` (early "Pocket Sill" prototypes,
not used by this pipeline) and `tools/art/prepare_art.py` (free-palette
median cut; superseded for new assets by `prepare_master.py`).

**Who does what.** A coding agent may do every step below EXCEPT run
`comfy_gen.sh`/start the ComfyUI server — ComfyUI and the Qwen4 LLM share
one GPU with no swap, so generation is a human-executed, GPU-serialized
step (§1.2). The agent writes job files, runs the deterministic
quantize/validate/convert steps, and hands the user exact commands.

---

## 0. Pipeline at a glance

```
 [AGENT]  art/jobs/<name>.json            prompt + params, committed to git
 [HUMAN]  comfy_gen.sh --jobs ...         Qwen-Image 2.1 -> artwork_source/  (~8-9 min cold)
 [AGENT]  tools/art/prepare_master.py     LANCZOS -> 256x224, 15 master colors, P-mode PNG
 [AGENT]  tools/art/validate_art.py       quality gate (palette/budget/deltaE)
 [AGENT]  copy to game/res/<name>.png     + Makefile rule  -> gfx4snes -> .pic/.map/.pal
 [HUMAN]  emulator review                 user sign-off against artwork_source/ ground truth
```

Sprites swap the middle steps for `tools/art/sprite_from_diffusion.py` (§4).

**Ground-truth rule (unchanged):** what the emulator shows must match the
`artwork_source/` file. Diffusion output is only "approved" once the user
has seen the quantized result, not just the raw PNG.

---

## 1. Running image generation (ComfyUI / Qwen-Image 2.1)

### 1.1 Install facts

Full notes: `/home/devon/comfy/SETUP_NOTES.md`. Summary: ComfyUI 0.48.0
workspace at `/home/devon/comfy`, Qwen-Image 2.1 INT8 convrot models,
Intel Arc Pro B70 (xpu). `comfy` (comfy-cli 1.30.0) manages the workspace
(`comfy check`, `comfy launch`); **generation requests are submitted via
`comfy_gen.sh` / `gen_image.py`, not `comfy` subcommands.** After any
`comfy update`, re-check `pip list | grep torch` for a CUDA wheel
overwriting the XPU one (SETUP_NOTES gotchas).

License: Qwen-Image Research License = non-commercial use only; the
project's 2026-12-11 decision puts it in scope. If the project ever goes
commercial, switch models before shipping new assets.

### 1.2 The sanctioned generation path (human runs it)

```bash
# 1. human: stop the Qwen4/strata LLM engine (shared GPU, no swap)
# 2. human runs the guarded script; it refuses to start if the LLM is
#    loaded, port 8188 is taken, or RAM < 20 GB, and ALWAYS stops the
#    server on exit:
/home/devon/comfy/comfy_gen.sh --jobs /home/devon/Documents/pocket-botanica/art/jobs/bg_shelf.json
# or a single throwaway job:
/home/devon/comfy/comfy_gen.sh --prompt "..." --width 1152 --height 864 \
    --seed 12345 --prefix pb/scratch --out /abs/path.png
# 3. human: restart Qwen4
```

- **`--jobs` must be an absolute path.** `comfy_gen.sh` does not resolve
  job paths relative to the caller's cwd (it changes directory before
  invoking `gen_image.py`), so a relative `--jobs art/jobs/x.json` fails
  with `FileNotFoundError` even from the repo root — and definitely from
  inside `art/jobs/` (observed 2026-12-11). Always use the full path:
  `/home/devon/Documents/pocket-botanica/art/jobs/<name>.json`.
- Batch mode runs all jobs in one server session, stopping on first failure.
- First run after cold start ≈ 8–9 min (model load + XPU kernel compile,
  cached afterwards); budget accordingly when batching.
- Outputs land at the job's `out` path *and* under
  `/home/devon/comfy/output/<prefix>_*.png` (the latter keeps the seed in
  its filename — useful when comparing candidates).
- The interactive web UI (`comfy launch --workspace /home/devon/comfy`,
  http://127.0.0.1:8188) is for human exploration only; agents never
  assume the server is up, and must not script against port 8188 directly
  — `comfy_gen.sh` owns the server lifecycle.

**Agent failure handling:** if the guard refuses to run, report the exact
message and the list of blocking PIDs to the user; never add
`--allow-shared-gpu`.

### 1.3 Model knobs (standard values)

| knob | std | notes |
|---|---|---|
| width x height (scene) | **1152x864** | §2 |
| width x height (sprite) | **512x512** | §4 |
| steps / cfg | 25 / 1.0 | template default; turbo variant = 8 steps if its model is ever downloaded |
| seed | record in job file | same seed + prompt ⇒ same image; the approved seed IS the provenance |
| negative | template block | §5 |

---

## 2. Standard source resolution & color policy

### 2.1 Resolutions (all fixed; per-asset deviations need a comment in the job file)

| asset class | diffusion output | engine size | ratio | notes |
|---|---|---|---|---|
| location background | **1152x864** | **256x224** | 4:3 | 4:3 maps 1:1 to the 256x224 SNES screen (hard constraint: no crop/letterbox); both dims ÷32; ~1MP keeps shared-GPU generations fast |
| title screen | **1152x864** | **256x224** | 4:3 | same, own 16-color palette |
| sprite / object | **512x512** | **16x16** | 1:1 | flat-key background; §4 |
| (future) 32x32 sprite | 512x512 | 32x32 | 1:1 | same workflow, `--size 32` |

Never generate at non-standard sizes "because it seemed enough"; the
downscale to engine size is LANCZOS and quality is monotone in source
quality. Never upscale diffusion output.

### 2.2 Color policy: the master palette

**Every color in every asset must be a member of
`tools/art/master_palette.json`** (67 curated 5-bit-grid colors, 2026-12-11
v2). This is the standing answer to the two chronic quality problems:

- *Cross-scene wandering*: per-asset free palettes gave each hub its own
  gray mix; now all 15-color asset palettes are subsets of one house
  palette, so "shelved by the window" and "greenhouse" are visibly the
  same game.
- *Muted / off-palette results*: median cut averages soft gradients
  toward gray (PROGRESS.md E3); master entries are all deliberate
  colors, so an asset palette cannot go muddy. The v2 additions
  (`mint_sage`, `sage_soft`, `moss`, `teal_soft`, `peach`, `tan`,
  `khaki_lt`, `dusty_rose`, `mauve_gray`, `dusk`) cover the muted
  pastels cozy pixel art uses, so snapping to the master doesn't
  overshoot into saturated neighbors. Measured on windowsill: mean OKLab
  ΔE vs source **0.050 (master) vs 0.074 (free median cut)**, p95
  0.101 vs 0.149 — the shared master is *more* faithful than a per-asset
  free palette, not less (67 master colors cover each scene better than
  any 15-color median-cut average), while side-by-side review confirmed
  structure (tree greens, warm wood) survives. Tiles used 771 vs 787.

Master palette rules:

1. Entries are **5-bit grid** colors: each channel ∈ `round(k·255/31)`.
   This makes every SNES CGRAM word exact (§3.3) and lets validators
   compare hexes without epsilon.
2. Families: neutral, wall (creams/lavenders), sky, green (x9), wood,
   clay (terracotta+soil), warm (gold/orange/yellow), red, pink, purple.
   The "gardening identity" = cream/lavender walls + sage/lime greens +
   terracotta + warm wood; new assets must read as that family mix.
3. `#FF00FF` is the reserved index-0 dummy / sprite key and is
   deliberately NOT in the palette.
4. Extending the palette: snap to the grid, justify the family gap, bump
   `version`, note it in `rules`, and re-validate previously shipped
   assets only if the change matters (additions are backward compatible).
5. Sprite (OBJ) palettes are fixed subsets: `tools/art/obj_palette.json`
   (plant defaults; 15 colors, all master members).

---

## 3. Standard quantization pipeline (source → ROM)

One command per asset, deterministic, reproducible:

```bash
cd /home/devon/Documents/pocket-botanica
python3 tools/art/prepare_master.py artwork_source/<name>_hires.png \
        /tmp/<name>.png                         # 256x224, 15 master colors
python3 tools/art/validate_art.py /tmp/<name>.png \
        --source artwork_source/<name>_hires.png   # must print PASS
cp /tmp/<name>.png game/res/<name>.png          # then make handles gfx4snes
```

### 3.1 `prepare_master.py` (replaces ad-hoc `prepare_art.py` runs)

LANCZOS-resize → median-cut *discovery* → snap to master (dedupe by
cluster size) → greedy backfill of remaining slots → nearest-color
assignment → index 0 = `#FF00FF` dummy, colors in 1..15, P-mode PNG.
No knobs, no seed → same source always yields the same bytes. (Design
history: pure greedy "min mean error" selection was tried first and
rejected — it drops small important regions like tree greens and turns
pastels garish; median-cut discovery is what keeps structure.)

Do NOT use `prepare_art.py` `--sat/--pal-sat/--pal-val` vibrancy knobs
on master-pipeline assets; that knob class exists only for the legacy
free-palette path (PROGRESS.md E5–E10).

Two additions (2026-12-11, PROGRESS.md E11):

- **Refinement stage:** after discovery + backfill, `prepare_master.py`
  hill-climbs the selection (swap one slot at a time while mean OKLab error
  strictly decreases; deterministic, no seed). It can only replace a slot
  with another master color, so the palette never drifts off-grid.
- **`--pin NAME`:** master color names that must appear in the result,
  taken first and never swapped. For identity colors that cover too little
  area to form a median-cut cluster (the title's porcelain cobalt mixes
  with its white floral pattern and a 15-cluster cut never isolates it).
  Used as: `--pin cobalt --pin cobalt_lt`.

### 3.2 `validate_art.py` — the quality gate (blocks promotion)

Checks: P-mode; 256x224 (bg) / 16x16 (obj); palette[0] = dummy and zero
index-0 pixels on BGs (the E1 black-hole bug); every used color is a
master (bg) / OBJ-palette (sprite) member; ≤15 visible; unique-8x8-tile
budget ≤ 896 (shared 32 KB VRAM window — title is at 794 after the E11
requant, so new art must stay under, `--max-tiles`); OKLab ΔE vs `--source`:
mean ≤ 0.06, p95 ≤ 0.12. Nonzero exit = not ROM-ready. Per-asset
threshold overrides exist (`--max-delta-mean/--max-delta-p95`) for assets
whose source is intrinsically outside the house palette's reach: the title
(branding-saturated logo + cobalt porcelain) bottoms out at ~0.060 mean on
every selection strategy and was promoted at `--max-delta-mean 0.061` with
the measured justification recorded in PROGRESS.md E11. An override is a
documented decision, never a silent one. `--mode obj` treats index 0 as
transparent and reports ΔE informationally.

### 3.3 Converter + rounding policy (RESOLVED 2026-12-11)

`gfx4snes` (vendored, patched; Makefile builds it with real prerequisites
— issue #18). ROM-side rules are game code, but the art-side policy is:

- BG rules stay `-s 8 -o 16 -u 16 -e 0 -p -m`; sprite rules `-s 16 -o 16
  -u 16 -p`.
- **8→5-bit rounding: the master palette IS the fix.** All asset colors
  are 5-bit-grid members; measured round-trip through gfx4snes' default
  packer is **exact for all 67/67 master colors**, while `--pal-rounded`
  (`-d`) corrupts 44/67 of them (it rounds up even when a value is
  already exact). So: **never pass `-d`** to converter rules for
  master-palette assets (and the old "truncation loses brightness"
  concern no longer applies — grid colors have no remainder to lose). If
  an off-grid palette ever shows up in a PNG, that's a bug upstream of
  the converter; validate_art catches it (5-bit-grid check).

### 3.4 Provenance

`artwork_source/` stays gitignored (25 GB-scale habit, but mainly user-
owned ground truth). The committed job file + recorded seed + source-file
md5 in the commit message are the provenance triple. When promoting a new
source into `game/res/`, note the source md5 in the commit message:
`art: shelf_bg from artwork_source/shelf_hires.png md5 <hash> (art/jobs/bg_shelf.json seed 12345)`.

---

## 4. Sprite workflow (ISSUES #21) — diffusion-first

Sprites are 16x16 OBJ objects with their own 16-color palette (entry 0
transparent). Primary route = diffusion → key → pixelize; fallback =
programmatic drawing (geometric/simple sprites, e.g. tools, pots: follow
`tools/art/gen_ui_tiles.py`'s palette-locked, true-SNES-order pattern).

1. **Job**: copy `art/jobs/TEMPLATE_sprite.json` → `art/jobs/<slug>.json`.
   512x512, one centered object, flat `#FF00FF` background, prompt per §5.
   Batch all species × stages for a sheet in ONE jobs array (one server
   session). Suggested grid per species: 4 growth stages on the OBJ
   palette; record species/stage in the slug: `<species>_stage<N>`.
2. **Human runs** `comfy_gen.sh --jobs ...` (§1.2). Outputs go to
   `artwork_source/sprites/<slug>.png`.
3. **Convert** each to engine size:
   ```bash
   python3 tools/art/sprite_from_diffusion.py \
       artwork_source/sprites/<slug>.png /tmp/<slug>.png --size 16
   ```
   (keying auto/`--bg`, `--erode 3` eats soft-edge fringe, 64px pixelize
   stage snaps to `obj_palette.json`, then box-downscale + re-snap;
   bottom-anchored. Writes `<slug>.preview.png` at 8x for review.)
4. **Agent reviews the preview** (it is exactly what the PPU will show):
   silhouette readable, pot/leaves distinguishable, no magenta rim. If
   poor: adjust prompt/background, re-run — never hand-fix pixels beyond
   re-running with a new seed.
5. **Gate**: `validate_art.py <out> --mode obj` → PASS.
6. **Sheet assembly + ROM integration is game work** (issue #21): the
   per-slug 16x16 PNGs are the handoff; the ROM-side tilemap of species ×
   stage × rows and OAM paging are engine tasks, not art tasks.

Consistency aids: same species across stages = same prompt text + stage
descriptor + *same seed*; new species = fresh seed. Sprites must read at
16px — prompt for "simple readable silhouette, few leaves, thick shapes",
reject botanically busy outputs even if the 512px art is pretty.

---

## 5. Prompt construction & job files

### 5.1 Anatomy of a prompt (scene)

```
[subject] + [style anchor] + [palette cue] + [lighting/mood] + [composition] + [negatives]
```

- **Style anchor (verbatim, all scene jobs):**
  `cozy hand-painted 16-bit game background, flat color shapes, simple
  readable silhouette, calm and inviting`
  Keeping the anchor string byte-identical across scenes is what makes
  locations feel related; change it for ALL scenes together or not at all.
- **Palette cue**: name master families in words — "terracotta pots,
  sage-green foliage, warm cream walls, soft lavender shadows, honey-toned
  wood" — never hex codes, never "SNES palette" (invites dithering).
- **Composition**: name the engine constraint: "tabletop/counter across
  the lower third with clear open surface" (slots live there — see the
  slot-coord lesson in ART_PIPELINE_STATE §4), "nothing important in the
  bottom 8px" (panel overlay zone), "4:3 framing, no text, no people".
- **Negative block (verbatim, scenes):** see `art/jobs/TEMPLATE_bg.json`.
  It exists to kill photoreal/gradient/neon/watermark and crop/letterbox
  classes observed in practice.
- **Sprites**: subject + anchor (`cozy hand-painted 16-bit pixel-art
  style, flat color shapes`) + "centered, full object visible, isolated
  on a plain flat solid magenta background, single object only" + the
  template negative block.

### 5.2 Iteration & seed discipline

- Seeds: start `0` (template). New seed per iteration round; when the
  user approves a result, **freeze that seed in the job file** and commit.
  Rejected candidates: keep their seeds in the commit message if worth
  noting, don't leave stray job files.
- The diffusion step is the only nondeterministic step; everything from
  `prepare_master.py` onward is byte-reproducible, so re-generating is
  only necessary when the *prompt* or *seed* changes.
- Review loop: raw PNG first (composition, wrong-color check), then
  quantize + validate + emulator screenshot before anything is "done".

### 5.3 Job files (the executable config)

- Location/naming: `art/jobs/<class>_<slug>.json` (committed), schema in
  `art/jobs/schema.md`, templates `TEMPLATE_bg.json` /
  `TEMPLATE_sprite.json` — copy, fill `PLACEHOLDER`s, keep std numbers
  unless there's a stated reason.
- A job file + its README pointer is the complete handoff: the agent's
  message to the user is literally "unpause Qwen4 guard, run
  `/home/devon/comfy/comfy_gen.sh --jobs
  /home/devon/Documents/pocket-botanica/art/jobs/bg_shelf.json`, tell me
  when done" — **the `--jobs` path in handoff messages must be absolute**
  (§1.2).
- Batching: several location scenes in one file is preferred (one ~9-min
  server spin-up), same for a species' stages.

---

## 6. Validation & quality gates (summary)

| gate | command | blocks |
|---|---|---|
| raw diffusion review | agent views `--out` PNG | wrong subject, off-style, text artifacts |
| quantize report | `prepare_master.py` stdout | (informational: colors, ΔE, palette list) |
| asset gate | `validate_art.py --mode bg/obj --source ...` | palette escape, index-0 leak, tile budget, ΔE vs source |
| on-screen match | user emulator screenshot vs `artwork_source/` | anything the harness can't see (#8-class defects) |

Known harness caveat (E6): the headless framebuffer dump decodes R/B
mirrored vs PNG space; real emulators are faithful — compare against
*user* screenshots, not harness dumps, for color.

## 7. File map (this workflow)

| path | role |
|---|---|
| `tools/art/ART_WORKFLOW.md` | this document |
| `tools/art/master_palette.json` | house palette (v2, 67 colors) — edit policy §2.2(4) |
| `tools/art/obj_palette.json` | default OBJ sprite palette (15, master subset) |
| `tools/art/snescolor.py` | shared OKLab/grid/palette helpers |
| `tools/art/prepare_master.py` | standard BG/title quantizer |
| `tools/art/sprite_from_diffusion.py` | standard sprite converter |
| `tools/art/validate_art.py` | quality gate |
| `art/jobs/` | committed, runnable prompt files (§5.3) |
| `artwork_source/` (+ `sprites/`) | diffusion sources, gitignored ground truth |
| `/home/devon/comfy/comfy_gen.sh` | the only sanctioned generation entry (human) |
| `game/res/` + `game/Makefile` | ROM integration (game work, not art work) |
