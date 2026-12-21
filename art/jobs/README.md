# art/jobs — runnable image-generation job files

One **`.json` file per generation request** lives here and is committed to
git. A job file is exactly the `--jobs` array that
`/home/devon/comfy/comfy_gen.sh` consumes (see `tools/art/ART_WORKFLOW.md`
§1 and §5). Committing them gives the generation a provenance record the
generated PNG itself lacks: prompt, model resolution, seed, and the
intended output path are all reviewable in `git log`.

## Layout

```
art/jobs/
  schema.md                     # field reference
  TEMPLATE_bg.json              # copy for a background/title asset
  TEMPLATE_sprite.json          # copy for a sprite asset
  examples/                     # worked examples (not meant to run verbatim)
```

Naming: `<class>_<slug>.json`, e.g. `bg_shelf.json`, `bg_greenhouse.json`,
`spruce_stage3.json`. The `out` path inside the file mirrors the slug.

## Current jobs

| file | asset | status |
|---|---|---|
| `bg_forest_clearing.json` | forest clearing background for the forest minigame (open middle clearing, tree line + stumps at the edges; UI keeps top 4 rows / top-right clear) | shipped (seed 0 frozen; `res/forest_clearing.*`) |
| `spr_forest_tree.json` | two sprites in one session: `forest_tree` (round canopy, thick trunk) and `forest_stump` (cut stump) for the minigame's chop targets | shipped (seed 0 frozen; `res/forest_objs.*`) |
| `spr_plant_stages.json` | 34 sprites in one session: 8 succulent art families x 4 growth stages (leaf cutting / sprout / young / bloom; per-family seeds 20250000+f*100 shared across a family's 4 stages) for ISSUES #26/#27, plus `water_drop` + `water_splash` (seed 20259900) for #29. Plants convert with the default OBJ palette; the two water sprites convert with `--obj-palette tools/art/drop_palette.json` (they carry the sky/water blues the plant palette lacks). | shipped (32x32 now, pots stamped programmatically in `build_plant_sheets.py`) |
| `spr_plant_stages_v2.json` | 32 plant sprites, same families/stages, fresh seeds 20251000+f*100, prompts bake the pot in (glass propagation jar stage 0, terracotta clay pot stages 1-3) for 32x32 rendering. Outputs `plant2_f{f}_st{s}.png` (v1 sources untouched); `build_plant_sheets.py` prefers `plant2_*` when present. | awaiting human comfy run |

### Art families (spr_plant_stages.json)

The 40 species are compressed into 8 shape families (botanical, not the
alphabetical encyclopedia sets) so 4 stages cost 32 sprites instead of 120
(120 cannot fit the 32-sprite VRAM budget). Species -> family:

| family | shape language | species |
|---|---|---|
| f0 rosette | symmetrical star rosette of pointed leaves | Aloe, Bird's Nest, Echeveria, Queen Victoria, Rosette, Hens & Chicks |
| f1 trailing | bead-leaf cascade on trailing stems | Burro's Tail, Ice Plant, String of Hearts, Trailing Donkey |
| f2 columnar | upright ribbed cactus column / pads | Barrel Cactus, Giant's Spine, Unicorn Plant, Wishbone, Xerosiphobes, Bunny Ear, Devil's Backbone |
| f3 beaded | stacked paired coin-like leaves | Elephant Bush, Fastian, Lithops, African Milk |
| f4 fuzzy/spotted | velvety spotted leaves | Panda Plant, Copper Spots, Ghost Plant |
| f5 flowering | leaf mound + open flower cluster | Blue Star, Crown of Thorns, Kalanchoe, Fairy Wings |
| f6 banded | sword leaves with zebra banding | Haworthia, Nerve Plant, Ox-Tongue, Snake Plant, Variegated, Zebra Plant |
| f7 tree/caudex | swollen trunk crowned with leaves | Dragon Tree, Mammoth Pine, Jude Plant, Yucca, Elephant Foot, Ivory Tree |

Stage art direction (user-directed): stage 0 = a single leaf plucked from a
mature plant rooting its own first roots (leaf cutting), stage 1 = sprout,
stage 2 = small young plant, stage 3 = blooming larger succulent. Pots:
stage 0 in a clear glass propagation jar, stages 1-3 in a terracotta clay
pot (v2 jobs bake this in; v1 sources get the pot stamped in
`build_plant_sheets.py:stamp_pot` until then).

When a run is approved, freeze the winning seed in the file and note the
source md5 in the promotion commit (ART_WORKFLOW.md §3.4).

## The two-step contract (agent prepares, human runs)

The agent **writes the job file** and shows the exact command, but does
**not** execute it: ComfyUI and the Qwen4 LLM share one GPU with no swap,
so a human unloads the LLM first, then runs:

```bash
/home/devon/comfy/comfy_gen.sh --jobs art/jobs/bg_shelf.json
```

Then the agent picks the approved PNG up into `artwork_source/` (the file
`out` names) and runs the deterministic quantization + validation steps
(`tools/art/ART_WORKFLOW.md` §3, §6). The diffusion step is non-deterministic;
everything after it is reproducible.
