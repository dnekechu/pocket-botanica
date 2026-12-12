# Headless snes9x Test Harness

Hand-rolled headless frontend for snes9x 1.53 that emulates N frames silently and dumps the
framebuffer as a raw file. Built because this box has no X11 input injection, no SDL2/GTK3 dev
headers, no ffmpeg/imagemagick. Used to verify ROM rendering without a display.

Location: `/tmp/opencode/snes9x-1.53/` — **treat `/tmp/opencode` as ephemeral** (server restarts
may wipe it; it survived the 2026-12-01 restart, but re-verify).

## 1. Run a ROM and capture a frame

```bash
cd /tmp/opencode/snes9x-1.53
./build/snes9x-headless <rom.sfc> <frames> <out.raw>
# e.g.:
./build/snes9x-headless /home/devon/Documents/pocket-botanica/game/pocketbotanica.sfc 900 /tmp/opencode/frame.raw
```

- 900 frames ≈ 15 s of game time at 60 fps — plenty for vblank-only VRAM uploads to complete
  (PVSnesLib uploads everything in the first frames).
- Save state goes to `~/.snes9x-headless/` (harmless).
- Normal boot log for a PVSnesLib ROM:
  `"POCKET BOTANICA" [checksum ok] LoROM, 2Mbits, ROM, NTSC` and
  `No ROM file header found` (PVSnesLib ROMs have no SNES header block — expected).
- Mesen is a dead end on this box (bundled MesenCore.so static init aborts under the .NET host;
  XTEST input injection dead). Do not retry Mesen.

## 2. Rebuild the harness (if `/tmp/opencode` was wiped)

```bash
mkdir -p /tmp/opencode && cd /tmp/opencode
curl -L -o snes9x-1.53.tar.gz https://codeload.github.com/libretro/snes9x/tar.gz/refs/tags/1.53
tar xzf snes9x-1.53.tar.gz            # → snes9x-1.53/
cd snes9x-1.53
# copy in headless.cpp + build-headless.sh + patches/ (below / from the repo), then:
./build-headless.sh                   # → build/snes9x-headless, prints "BUILD OK: <n> bytes"
```

The build needs **three** repo assets copied into the tree root: `headless.cpp`,
`build-headless.sh`, and the `patches/` directory (two modified core files —
scripted-input injection in `controls.cpp`, SPC mirror-read guard in
`apu/SNES_SPC.cpp`; `build-headless.sh` applies them automatically and fails
loudly if the `LOCAL PATCH` markers are missing). Never patch the tree by
hand — hand patches are lost on the next rebuild-from-tarball.

The existing `headless.cpp` and `build-headless.sh` in the tree are the working versions; if the
tree is gone, the essentials are below. (Keep the file headers/credits from the snes9x sources
when recreating.)

### build-headless.sh (the version that worked on this box, glibc 2.39)

```bash
#!/bin/bash
# Build the snes9x 1.53 core with a headless frontend.
cd "$(dirname "$0")" || exit 1

# Apply vendored core patches (patches/README.md). The stock core needs two
# local modifications for headless runs: scripted-input injection in
# controls.cpp and the SPC mirror-read guard in apu/SNES_SPC.cpp. Idempotent:
# re-copying over an already-patched tree is a no-op.
if [ -f patches/controls.cpp ] && [ -f patches/SNES_SPC.cpp ]; then
  cp patches/controls.cpp controls.cpp || exit 1
  cp patches/SNES_SPC.cpp apu/SNES_SPC.cpp || exit 1
  grep -q "LOCAL PATCH" controls.cpp && grep -q "LOCAL PATCH" apu/SNES_SPC.cpp || {
    echo "ERROR: vendored patches lack LOCAL PATCH markers - wrong files?"
    exit 1
  }
  echo "applied vendored core patches (controls.cpp, apu/SNES_SPC.cpp)"
else
  echo "WARNING: patches/ not found - building with STOCK core."
  echo "         Scene-script input and SPC mirror reads will not work."
fi

rm -rf build
mkdir -p build/apu build/filter
cd build

CXX=g++
CC=gcc
CFLAGS="-O2 -std=gnu++14 -w -fpermissive -DMITSHM -include cstdint -include unistd.h -I.. -I../apu -I../filter"
CFLAGS_C="-O2 -w -fpermissive -DMITSHM -include stdint.h -include unistd.h -I.. -I../apu -I../filter"

fails=0
job_done() { local st=$1; if [ "$st" -ne 0 ]; then fails=$((fails+1)); echo "COMPILE FAILED (exit $st)"; fi; }

$CXX $CFLAGS -c ../headless.cpp -o headless.o & pids=($!)
for src in apu/apu apu/SNES_SPC apu/SNES_SPC_misc apu/SNES_SPC_state apu/SPC_DSP apu/SPC_Filter; do
  $CXX $CFLAGS -c "../$src.cpp" -o "${src%.cpp}.o" & pids+=($!)
done
for src in bsx c4 cheats cheats2 clip conffile controls cpu cpuexec cpuops crosshairs dma dsp dsp1 dsp2 dsp3 dsp4 fxinst fxemu gfx globals logger memmap movie obc1 ppu reader sa1 sa1cpu screenshot sdd1 sdd1emu seta seta010 seta011 seta018 snapshot snes9x spc7110 srtc tile; do
  $CXX $CFLAGS -c "../$src.cpp" -o "$src.o" & pids+=($!)
done
$CXX $CFLAGS -c ../c4emu.cpp -o c4emu.o & pids+=($!)
$CC $CFLAGS_C -c ../filter/snes_ntsc.c -o filter/snes_ntsc.o & pids+=($!)
for src in 2xsai blit epx hq2x; do
  $CXX $CFLAGS -c "../filter/$src.cpp" -o "filter/$src.o" & pids+=($!)
done

for pid in "${pids[@]}"; do wait "$pid" || fails=$((fails+1)); done
if [ "$fails" -ne 0 ]; then
  echo "$fails compile job(s) failed"
  exit 1
fi

CORE_OBJS="
apu/apu.o apu/SNES_SPC.o apu/SNES_SPC_misc.o apu/SNES_SPC_state.o apu/SPC_DSP.o apu/SPC_Filter.o
bsx.o c4.o c4emu.o cheats.o cheats2.o clip.o conffile.o controls.o cpu.o cpuexec.o cpuops.o
crosshairs.o dma.o dsp.o dsp1.o dsp2.o dsp3.o dsp4.o fxinst.o fxemu.o gfx.o globals.o logger.o
memmap.o movie.o obc1.o ppu.o reader.o sa1.o sa1cpu.o screenshot.o sdd1.o sdd1emu.o seta.o
seta010.o seta011.o seta018.o snapshot.o snes9x.o spc7110.o srtc.o tile.o
filter/2xsai.o filter/blit.o filter/epx.o filter/hq2x.o filter/snes_ntsc.o
"

$CXX $CFLAGS -o snes9x-headless headless.o $CORE_OBJS -lm -lpthread || exit 1
echo "BUILD OK: $(stat -c%s snes9x-headless) bytes"
```

Notes: the core sources live at the tarball root (no `src/` subdir in 1.53); the frontend GUI
files (`unix/`, `win32/`, `gtk/`, `macosx/`) are NOT compiled — `headless.cpp` replaces them.
`-include cstdint -include unistd.h` and `-fpermissive -w` are what made it compile on this box.

## 3. Port facts (what headless.cpp does, and why)

Ported from the unix frontend; the non-obvious parts:

- **Pixel format**: `S9xSetRenderPixelFormat(RGB555)` is called in `main()` and IS active —
  `GFX_MULTI_FORMAT` is unconditionally defined by `port.h:198` (only macOS undefs it). The dump
  is therefore standard **RGB555: red in the TOP 10 bits**
  (`pixform.h:236`: `BUILD_PIXEL_RGB555(R,G,B) = (R<<10)|(G<<5)|B`). Do not re-derive the format
  from frame colors; if colors ever look "swapped" again, that's a ROM/palette issue, not the
  dump (see NOTES.md §5.4, §6.2).
- **Framebuffer setup** in `S9xInitDisplay` (mirrors unix/x11.cpp InitGUI):
  1. `GFX.Pitch = SNES_WIDTH * 2 * 2;` — in **bytes** (1024 B/row, sized for hi-res width).
  2. `snes_buffer = calloc(GFX.Pitch * ((SNES_HEIGHT_EXTENDED + 4) * 2), 1);` — front + back.
  3. `GFX.Screen = (uint16 *)(snes_buffer + GFX.Pitch * 2 * 2);` — the back buffer.
  4. `S9xGraphicsInit();`
- **Capture**: our `S9xPutImage(width,height)` copies each rendered row from `GFX.Screen`
  (row stride `GFX.Pitch >> 1` pixels) into a private `captured[]` buffer; the display-refresh
  hook `S9xDeinitUpdate(width,height)` is what triggers `S9xPutImage`. After the frame loop,
  `dump_raw()` writes `captured` out — so the dump doesn't depend on deinit ordering.
- **Stubs**: all GUI/interactive entry points (`S9xChooseFilename`, `S9xStringInput`,
  `S9xProcessEvents`, input polling → all buttons up, etc.) are no-ops returning safe defaults.
- **Ported statics** from `unix/unix.cpp`: `_splitpath`, `_makepath`, `NSRTControllerSetup`
  (controller setup from the NSRT header; harmless — no input is ever polled).
- **Settings** are zeroed then set to the unix defaults (NTSC 16667 µs, 32 kHz audio, hi-res
  support, etc.) with `Settings.StopEmulation` driving the frame loop; sound is opened then
  muted (`S9xOpenSoundDevice` returns FALSE).
- `base_dir` = `$HOME/.snes9x-headless` (created with mkdir 0755); `.srm`/`.cht` land there.

## 4. Frame dump format + decode + PNG conversion

Raw file: **8-byte LE header** (uint32 width, uint32 height) followed by `height` rows of
`width` 16-bit pixels (256×224 → 114,688 payload bytes; total 114,696).

**Pixel layout: RGB555 — red in the TOP 10 bits** (source-verified, §3):

```
r = ((v >> 10) & 0x1F) * 8
g = ((v >> 5) & 0x1F) * 8
b = (v & 0x1F) * 8
```

> PVSnesLib palette caveat (NOTES.md §6.2): PVSnesLib ROMs must ship palettes in **blue-top
> word format** (the prebuilt gfx4snes's native output); the runtime swaps them on upload.
> After the planned v0.2 fix, a plain RGB555 decode of headless frames matches the art 1:1.
> The v0.1 ROM on disk predates that fix, so its frames show R/B-swapped colors
> (e.g. the cream wall `0x7B98` appears as `0x639E`).

Convert to PNG (Python; PIL quirk — plain `Image.frombytes('RGB',...)` fails and needs the
`'raw', 'RGB'` decoder args):

```python
import struct
from PIL import Image
data = open('/tmp/opencode/frame.raw','rb').read()
w, h = struct.unpack('<II', data[:8])
rows = []
for y in range(h):
    row = bytearray()
    off = 8 + y*w*2
    for x in range(w):
        v = data[off + x*2] | data[off + x*2 + 1] << 8
        r = ((v >> 10) & 0x1F) * 8
        g = ((v >> 5) & 0x1F) * 8
        b = (v & 0x1F) * 8
        row += bytes((r, g, b))
    rows.append(bytes(row))
img = Image.frombytes('RGB', (w, h), b''.join(rows), 'raw', 'RGB')
img.save('/tmp/opencode/frame.png')
```

### Quick palette-coverage sanity check

Count raw 16-bit values in the frame, then for each expected art-palette color compute its
16-bit word — 5-bit quantized with `x>>3` per channel:
`word = ((r8>>3)<<10) | ((g8>>3)<<5) | (b8>>3)` — and count occurrences. The correct pipeline =
art colors covering most pixels **directly** (no channel swap needed).

Expected dominant values for the FIXED v0.2 scene (plain RGB555): wall `0x7b98` (~56k px),
sky `0x577d`, wood `0x4566`, sky-light `0x67be`, white `0x7fff`.
For the current v0.1 ROM (color-defective): those same clusters appear R/B-swapped:
`0x639e` / `0x7775` / `0x1971` / `0x7bb9`.

## 5. Known-good reference data

- v0.1 frame: `/tmp/opencode/frame.raw` + `/tmp/opencode/pocket-botanica-v0.1.png` (if they
  survived the restart; otherwise re-capture with §1). NOTE: the old PNG was made with the
  now-known-wrong "BGR555" decode — it shows correct-looking colors, which is exactly why the
  palette defect was missed. Re-derive any reference PNG with the §4 script.
- Reference ROMs for comparison tests: the PVSnesLib sample ROMs, e.g.
  `pvsneslib-home/pvsneslib/snes-examples/graphics/Backgrounds/Mode1Png/` (build with its own
  Makefile: `make` → `Mode1.sfc`; uses the prebuilt unpatched converter, so it should decode
  with correct colors — a useful end-to-end sanity check of the harness + converter pair).
