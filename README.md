# GoldenEyeN64-Wii-Port

GoldenEye 007 (Nintendo 64, 1997) running directly on the Wii, without an emulator. An unofficial hobby project, made to learn from.
Made with [Claude Code](https://claude.com/claude-code).

> **There is no game in here.** No ROM, no pictures, sounds or levels, no decompilation and no ready-made program.
> You need a ROM of a cartridge you own yourself.

## What works

All levels, menus, saving, sound and four players on one screen, at around 60 frames per second.
Played on a real Wii with a GameCube controller, a Wii Remote with Nunchuk and the N64 controller for the Switch (USB).

There is also a **modified co-op version**: all twenty missions for two players on a split screen, as a separate game next to the normal one.
See [Co-op](#co-op).

## Getting it on your Wii

You build the game on your computer first. After that, everything goes onto the SD card in one go.

**What you need**

- A Wii with the [Homebrew Channel](https://wiibrew.org/wiki/Homebrew_Channel) and an SD card (or USB drive) formatted as FAT32.
- Your own GoldenEye ROM: the American version, as a `.z64` file.
- A computer with [Git](https://git-scm.com) and [Docker](https://www.docker.com). Make sure Docker is running.

**Step 1. Download this project**

```
git clone https://github.com/dylandb1/GoldenEyeN64-Wii-Port.git
cd GoldenEyeN64-Wii-Port
```

**Step 2. Add your ROM**

Copy your ROM into the `GoldenEyeN64-Wii-Port` folder you just downloaded and name it `baserom.u.z64`.

**Step 3. Build the game**

Windows (PowerShell):

```powershell
powershell -ExecutionPolicy Bypass -File .\setup.ps1
```

Linux or macOS:

```sh
./setup.sh
```

This downloads everything that is needed and builds the game. The first time Docker also downloads the compiler, which can take a
while. It is finished when you see `Done`.

**Step 4. Make the files for the SD card**

Windows (PowerShell):

```powershell
powershell -ExecutionPolicy Bypass -File .\make-card.ps1
```

Linux or macOS:

```sh
./make-card.sh
```

**Step 5. Copy them to the SD card**

Open the new folder `sd-card`. It holds two folders, `apps` and `goldeneye`. Copy both to the top level of your SD card, so that it
looks like this:

```
SD card
├── apps
│   └── goldeneye
│       ├── boot.dol          the game
│       └── meta.xml          its description in the Homebrew Channel
└── goldeneye
    ├── baserom.u.z64         your ROM
    └── log.txt               messages from the game, useful if something goes wrong
```

If there already is an `apps` folder on the card, let them merge.

**Step 6. Play**

Put the card in your Wii, open the Homebrew Channel and start GoldenEye 007. Let the intro play once: when the logo appears, the
game makes its own icon for the Homebrew Channel from it.

Your progress is saved on the card as `goldeneye/save.eep`.

### If something does not work

- **"This is not the American .z64 version"**: you have a different ROM. The right one has SHA-1
  `abe01e4aeb033b6c0836819f549c791b26cfde83`.
- **"Put your ROM on the card"**: `baserom.u.z64` is not in the `goldeneye` folder on the card.
- **The build stops at Docker**: check that Docker is running. To start over, delete the folder `ge007-decomp` and repeat step 3.

### Updating to a newer version

Run `git pull`, delete the folder `ge007-decomp` and repeat steps 3 to 5. Your progress on the card is kept.

The steps have been tested on Windows and in a Linux container. macOS uses the same scripts as Linux, but nobody has tried it yet.

Please do not share the game you built: `boot.dol` contains code of the original game.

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

## Co-op

An extra of our own: all twenty missions for two players, on a split screen, on Agent, Secret Agent and 00 Agent. It is a second game
next to the normal one, with its own icon and its own save, so the normal game stays as it was. You start at Dam and unlock the rest.
This is a preview: tested in Dolphin on all missions, on a real Wii on the first six so far, Dam to Silo.

To add it, do this after step 3 and then continue with step 4:

```powershell
.\build.ps1 ge-wii coop
```

```sh
./build.sh ge-wii coop
```

The first is for Windows, the second for Linux and macOS. The card then also gets `apps/goldeneye-coop`.

Choose Co-op in the main menu; it needs two controllers. If one of you dies the other goes on, and the mission is lost when both
are dead. You cannot hurt each other. Start (HOME on the Wii Remote) opens your watch.

- One player finishing the mission is enough, and an item or objective that one of you gets counts for both.
- Both players pick a character before the mission, from the same ones as in multiplayer: 8 at first, 33 once you have finished Cradle.
  Whoever you will meet in the mission itself cannot be picked there.
- Your sleeve has the colour of your character's clothes, and the hand goes with the character.
- When a player dies, the other gets that player's weapons, ammunition and items.
- This game also has the missions for one player. Your progress alone and your progress together are kept apart.
- Only one player fits in a tank; the other can take it over once it is empty.
- The films at the start and the end of a mission show both characters.
- Each player has a watch, in their own half of the screen. While you read it nothing can hurt you, and the other plays on; the game
  only stands still when both are reading. The inventory page is where you pick things such as the modem and the camera.

## For developers

After changing the code, build again with `.\build.ps1 ge-wii` or `./build.sh ge-wii`. See [notes/technical.md](notes/technical.md) for
the design, how to test and the pitfalls we found.

The code for the controllers is in `ge-wii/source`: `input.c` (GameCube, and dividing the controllers over the players), `remote.c` (Wii Remote),
`usb_n64.c` and `switch_pad.c` (N64 controller).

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
