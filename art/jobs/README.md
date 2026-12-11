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
| `bg_forest_clearing.json` | forest clearing background for the forest minigame (open middle clearing, tree line + stumps at the edges; UI keeps top 4 rows / top-right clear) | seed 0, awaiting first run |
| `spr_forest_tree.json` | two sprites in one session: `forest_tree` (round canopy, thick trunk) and `forest_stump` (cut stump) for the minigame's chop targets | seed 0, awaiting first run |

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
