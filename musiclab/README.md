# Pocket Botanica — Music Lab

A minimal SNES playground ROM for auditioning music tracks before integrating
them into the game. Built with the same toolchain as `game/` (pvsneslib +
smconv + tcc-816/wla), standard LoROM `.sfc` — runs in any emulator.

## Controls

| Button | Action |
|--------|--------|
| A      | next track (wraps) |
| B      | previous track (wraps) |

Each track switch calls `spcLoad()` (transfers the module to the SPC — takes a
moment; the screen freezes briefly) then `spcPlay(0)`.

## Current tracks

| # | Module symbol   | .it file            | What it is |
|---|-----------------|---------------------|------------|
| 0 | `MOD_POCKET_BOTANICA_GARDEN` | `../game/res/pocket_botanica_garden.it` | "Garden Within" — the new game theme |
| 1 | `MOD_DAWN_FLUTE` | `res/dawn_flute.it` | "First Light" — flute and sine pad |
| 2 | `MOD_POLLEN`    | `res/pollen.it`     | original pvsneslib "pollen resurrection" — the machine-gun reference |

## Adding a track

1. Put the `.it` file in `res/` (any name — the module symbol is derived from
   the filename: `foo.it` → `MOD_FOO`).
2. Add it to `AUDIOFILES` in the `Makefile` (order in the list = track number).
3. Add `MOD_FOO` to `track_mods[]` and a display name to `track_names[]` in
   `src/main.c` (keep the two arrays the same length/order).
4. `make` — the soundbank regenerates automatically.

## Size limits

- The soundbank lives in **bank 5 (32 KB)**. Each module costs roughly 7–10 KB
  of `.bnk` data (BRR-compressed samples + tables). Current bank usage: ~27 KB
  of 32 KB with the three tracks above; check the generated size before adding
  another module.
- Per-module SPC-side budget (samples + echo): 58 KB (smconv enforces/reports
  this; `MOD_x_SIZE` symbols include the echo reservation, the `.bnk` does not).
- If you need more tracks than fit: either rebuild with a rotating subset, or
  extend `soundbank.asm` to span bank 6 (the generated asm pins everything to
  `.BANK 5`; split the `.incbin` across two `.BANK`/`.SECTION` pairs — bank 5
  and 6 are contiguous in LoROM).

## Relationship to the game

- The new theme is loaded directly from `game/res/`; the older `res/*.it`
  comparison tracks are copies. Regenerate the theme with
  `python tools/music/build_garden_it.py` from the repository root.
- Nothing in this directory affects the shipped game; it exists purely to
  iterate on music (timbre, envelopes, pacing, whole songs) quickly.
- Music research notes: `../tools/music/PROGRESS.md`.

## Build

```sh
cd musiclab
unset PVSNESLIB_HOME   # the Makefile sets it; a stale env value is an error
make
# → musiclab.sfc (standard 256 KB LoROM)
```