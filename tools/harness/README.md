# Headless test harness

Pixel-exact, display-free verification of the SNES ROM. This is the project's
primary render-verification path: it emulates the ROM headlessly, drives it
with a scripted input sequence, and dumps the framebuffer so changes can be
triaged without a display or a human in the loop.

Everything here is durable (checked in); the *built* binary and the snes9x
source tree live outside the repo and are rebuilt on demand.

## Contents

- `headless.cpp` — the headless frontend (input scripts + framebuffer dump).
  Replaces the snes9x GUI frontends; all instrumentation lives here.
- `build-headless.sh` — compiles `headless.cpp` against the snes9x 1.53 core,
  applying the vendored core patches from `patches/` first.
- `patches/` — the two modified snes9x core files (full-file copies with
  `LOCAL PATCH` comments); see `patches/README.md`.
- `EMULATOR.md` — full reference: rebuild-from-upstream recipe, port facts,
  raw dump format, palette caveats, known-good reference data.
- `decode.py` — raw frame dump -> PNG (`decode.py in.raw [out.png]`).
- `scenes/` — scripted input sequences (frame number, buttons held, `DUMP=`
  points). `forest_pip.script` walks title -> forest and chops a tree.

## Rebuild (after a /tmp wipe or on a new box)

```bash
mkdir -p /tmp/opencode && cd /tmp/opencode
curl -L -o snes9x-1.53.tar.gz \
  https://codeload.github.com/libretro/snes9x/tar.gz/refs/tags/1.53
tar xzf snes9x-1.53.tar.gz && cd snes9x-1.53
cp <repo>/tools/harness/headless.cpp .
cp <repo>/tools/harness/build-headless.sh .
cp -r <repo>/tools/harness/patches .
./build-headless.sh        # -> build/snes9x-headless, prints "BUILD OK"
```

The snes9x core is stock 1.53 plus two vendored core patches under
`patches/` (scripted-input injection in `controls.cpp`, SPC mirror-read
guard in `apu/SNES_SPC.cpp`); `build-headless.sh` applies them
automatically. The upstream tarball + these files is a complete,
reproducible build (EMULATOR.md §2, patches/README.md). Never patch the
tree by hand — hand patches are lost on the next rebuild.

## Run a scene and look at it

```bash
cd /tmp/opencode/snes9x-1.53
./build/snes9x-headless <repo>/game/pocketbotanica.sfc 700 out.raw \
    <repo>/tools/harness/scenes/forest_pip.script
python3 <repo>/tools/harness/decode.py dump_forest_3pips.raw
```

Buttons must be held >=4 frames (lag frames skip ISR pad reads); `DUMP=`-only
events do not clobber a held mask. See EMULATOR.md §1 and ISSUES.md #15.

## Definition of done (render-affecting changes)

A change that touches tiles, palettes, maps, OBJ sheets, or scene wiring is
not "done" until, on the ROM you are about to ship:

1. `make` from clean, and the ROM blob you expect is actually **in the .sfc**
   (grep the built ROM for the generated tile bytes — a stale `main.ps`
   intermediate once shipped a wrong blob while the source was correct;
   see ISSUES.md post-013 "stale-intermediate build fix").
2. Run the relevant scene script headlessly, decode the dumps, and eyeball
   the frames (or assert on pixel counts) before handing off.
3. Only then ask the user for emulator ground-truth review.

A headed emulator adds little here: the headless dump is pixel-exact (better
than a screenshot for triage), and this harness reproduced and verified the
forest-pip bug end-to-end without a display.