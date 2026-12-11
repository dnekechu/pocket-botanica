# Job-file schema

A job file is a **JSON array** of job objects (matches `gen_image.py
--jobs` / `comfy_gen.sh --jobs` exactly). One-element arrays are fine for a
single request; batch several objects to run them back-to-back under one
ComfyUI server start (the server is the slow part, ~8–9 min cold).

## Job object fields

| field | type | std value | notes |
|---|---|---|---|
| `prompt` | string | **required** | positive prompt. Build per `ART_WORKFLOW.md` §5. Put the master-palette color words in it so the model stays near palette. |
| `negative` | string | see template | reject list; standard block discourages photoreal, gradients, watermark, off-palette neon. |
| `width` | int | `1152` | **background/title**: 4:3, multiple of 32. Do not hand-edit; the resize to 256x224 is downstream and lossless from 1152x864. **Sprite**: `512` (square). |
| `height` | int | `864` (bg) / `512` (sprite) | |
| `steps` | int | `25` | the installed Qwen-Image 2.1 template default; turbo/LoRA variants go lower (SETUP_NOTES "Extra models"). |
| `cfg` | float | `1.0` | the 2.1 template runs cfg 1.0. |
| `seed` | int | **record the value that looked good** | non-determinism control. Same seed + same prompt ⇒ same image, so the review-approved seed becomes the reproducibility key. Re-roll (new seed) to iterate; lock it once approved. |
| `prefix` | string | `pb/<slug>` | output name under `/home/devon/comfy/output/`; `pb/` keeps our jobs out of the way of other ComfyUI output. |
| `out` | string | absolute path in `artwork_source/` | `comfy_gen.sh` copies the finished PNG here. **Background/title** → `artwork_source/<slug>_hires.png`. **Sprite** → `artwork_source/sprites/<slug>.png`. |
| `timeout` | int | `1800` | per-image seconds; raise for big batch first run. |

`comfy_gen.sh` reads only these keys; extra keys are ignored, but keep the
file minimal so it stays diffable.

## Why these numbers are the standard (do not change casually)

- **1152x864 for scenes** — 4:3 display aspect matching the 256x224 SNES
  screen (hard constraint #4: 1:1 mapping, no crop/letterbox), a multiple of
  32 (clean 16x VAE latents), ~1MP (fast on the shared Arc GPU), and a whole
  number of 256px blocks wide (4.5:1 downscale, ~4:1 horizontal) so LANCZOS
  reads cleanly. `prepare_master.py` resizes to 256x224 after.
- **512x512 for sprites** — square room for one centered object with a flat
  background to key out; `sprite_from_diffusion.py` crops and reduces it.
- **Palette words in the prompt** — the diffusion output is *source*, not
  final; `prepare_master.py` re-quantizes it onto the master palette. But a
  prompt that biases toward those hues lands closer, so quantization moves
  less and the result reads truer to intent. Reference the palette by
  *name/feeling* ("terracotta pots, sage-green foliage, warm cream walls,
  soft lavender shadows"), not by hex codes the model can't parse.
