# What belongs to whom

**Our own work, under the MIT License (`LICENSE`):** `common/`, `ge-wii/source/`, `ge-wii/tools/`, `ge-wii/tests/`,
`ge-wii/card/`, the build scripts and the documentation, with the exceptions below.

**From [goldeneye-pc-port](https://github.com/jkdansereau/goldeneye-pc-port)** (MIT, Copyright (c) 2026 James Dansereau,
license text in [`licenses/goldeneye-pc-port.txt`](licenses/goldeneye-pc-port.txt)):

- `ge-wii/include/wii_aicommands.h` and `ge-wii/include/wii_bitflags.h`;
- in `ge-wii/source/audio_mix.c` the meaning of `aSetBuffer`;
- a few short replacement functions in `ge-wii/source/game_glue.c`;
- the written out `SWITCH()` and a number of repairs in `ge-wii/patches/ge007-wii.patch`.

**`ge-wii/patches/ge007-wii.patch`** changes the decompilation [n64decomp/007](https://github.com/n64decomp/007), which has no
license. The patch holds as little of it as possible: only the lines that change. We cannot and do not license those lines.

**Used for reference only:** `hid-nintendo.c` (Linux) and `SDL_hidapi_switch.c` (SDL), for the numbers and the order of the
conversation with the N64 controller for the Switch. The code in `switch_pad.c` is our own.

**Needed for building, not in this repository:** devkitPPC, libogc, libfat, wiiuse and lwBT from
[devkitPro](https://devkitpro.org), each under its own license.

**The game itself** belongs to its rights holders. Nothing in this repository gives you any rights to it.
