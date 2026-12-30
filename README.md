# ge-wii

A layer that runs the decompilation of a 1997 N64 game directly on the Wii, without an emulator.
A hobby project, made to learn from.

> **There is no game in here.** No ROM, no pictures, sounds or levels, no decompilation and no ready-made program.
> You need a ROM of a cartridge you own yourself.

## What works

All levels, menus, saving, sound and four players on one screen, at around 60 frames per second.
Played on a real Wii with a GameCube controller and with the N64 controller for the Switch (USB).
The Wii Remote with Nunchuk has so far only been tested in Dolphin.

## Building it yourself

You need [Git](https://git-scm.com) and [Docker](https://www.docker.com), and a Wii with the Homebrew Channel.
Docker brings the compiler; there is nothing else to install.

| | Linux and macOS | Windows (PowerShell) |
|---|---|---|
| 1. Fetch the decompilation, apply our changes, build | `./setup.sh` | `.\setup.ps1` |
| 2. Make the folder for the SD card | `./make-card.sh` | `.\make-card.ps1` |
| Build again after a change | `./build.sh ge-wii` | `.\build.ps1 ge-wii` |

3. Copy the contents of `ge-wii/build/card` to the SD card and add your own ROM as `goldeneye/baserom.u.z64`
   (American version, SHA-1 `abe01e4aeb033b6c0836819f549c791b26cfde83`).
   Put the ROM in this folder as `baserom.u.z64` and step 2 copies it along for you.
4. Start it from the Homebrew Channel. During the first intro the game makes its own icon there, from the logo in your ROM.

Git ignores the ROM, the decompilation and everything that is built, so this one folder serves for playing and for developing.

No ROM is needed for the building itself. A built `.dol` contains code of the game: keep it to yourself.

The Windows scripts and the Linux scripts have been tested. macOS uses the same scripts as Linux but has not been tried yet.
If PowerShell refuses to run scripts, use `powershell -ExecutionPolicy Bypass -File .\setup.ps1`.

## Controls

Plugging in is enough; there is nothing to set up.

| | GameCube controller | Wii Remote with Nunchuk | N64 controller for the Switch |
|---|---|---|---|
| Connecting | ports 1 to 4 | paired with the Wii | USB cable in the Wii |
| Shoot | R | B | Z |
| Aim | L | Z | R |
| Walk | stick | Nunchuk stick | stick |
| Look | stick and C-stick | point at the screen | stick and C buttons |
| Action, reload | B | A | B |
| Change weapon | A | + and - | A |
| Crouch | L and C-stick down | C | R and C down |
| Watch (pause) | Start | HOME | Start |

- Wii Remote: while aiming, the stick leans sideways and zooms up and down. A and B together set off remote mines.
- Playing alone: every connected controller controls player 1. Playing together: first the GameCube ports, then the N64
  controller, then the Wii Remotes on which a button has been pressed.
- RESET on the Wii saves your progress and goes back to the Homebrew Channel.

The code is in `ge-wii/source`: `input.c` (GameCube, and dividing the controllers over the players), `remote.c` (Wii Remote),
`usb_n64.c` and `switch_pad.c` (N64 controller).

## How it works

See [notes/technical.md](notes/technical.md) for the design, how we test and the pitfalls we found.

## Contributing

Do not post ROMs, game files, screenshots or built versions here, not in an issue either. Before every commit, run
`python3 ge-wii/tools/check-clean.py <your ROM> $(git ls-files)`: it checks that no game content has slipped in.

## Credits

- [n64decomp/007](https://github.com/n64decomp/007) ([original on GitLab](https://gitlab.com/kholdfuzion/goldeneye_src)):
  the decompilation everything rests on, by kholdfuzion and contributors.
- [goldeneye-pc-port](https://github.com/jkdansereau/goldeneye-pc-port) by James Dansereau: many bugs found and explained,
  and a few pieces of code.
- [devkitPro](https://devkitpro.org) and [libogc](https://github.com/devkitPro/libogc): the compiler and libraries for the Wii.
- [Dolphin](https://dolphin-emu.org): made testing possible.
- `hid-nintendo` in [Linux](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-nintendo.c) and
  [SDL](https://github.com/libsdl-org/SDL): how to talk to a Switch controller.

## Legal

This is a non-commercial fan project. It is not affiliated with, endorsed by or sponsored by Nintendo, Rare, Microsoft, MGM,
Danjaq, EON Productions or any other rights holder. Names and trademarks belong to their owners and are used here only to say
which game the code belongs to.

Our own work is released under the [MIT License](LICENSE); [NOTICE.md](NOTICE.md) lists what comes from others.
If you hold rights in the game and have a concern, please open an issue and it will be addressed.
