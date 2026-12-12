# Vendored snes9x core patches

The headless harness needs **two** modifications to the stock snes9x 1.53
core. They live here as full-file copies (byte-identical to the working
build), each carrying a `LOCAL PATCH` comment at the change site explaining
why. `build-headless.sh` copies these over the stock sources automatically
when this directory sits next to it — do not patch the tree by hand, or the
next rebuild-from-tarball will silently lose the changes (that failure mode
already killed the perf instrumentation once; ISSUES.md post-013).

| File | Target in tree | Change |
| --- | --- | --- |
| `controls.cpp` | `controls.cpp` | `S9xDoAutoJoypad` consumes `g_headless_buttons` (published by `headless.cpp`) so scene scripts can drive the game. Stock core only reads `joypad[].buttons` from GUI input events, which a headless run never generates. |
| `SNES_SPC.cpp` | `apu/SNES_SPC.cpp` | SPC port-mirror reads landing outside 0x00–0xFF return 0xFF (floating-bus default) instead of tripping the stock `assert`. The smconv-generated SPC firmware in Pocket Botanica issues such mirror reads; stock 1.53 aborts the headless run on them. |

Rebuild recipe (see EMULATOR.md §2 / README.md): after untarring 1.53, copy
`headless.cpp`, `build-headless.sh`, and this whole `patches/` directory
into the tree root, then run `./build-headless.sh`. The script verifies the
`LOCAL PATCH` markers are present after copying, so a wrong/missing file
fails the build loudly instead of producing a silently-unpatched core.