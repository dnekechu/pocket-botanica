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
