# How it works

Source: `n64decomp/007`, commit `c4356466`. Compiler: devkitPPC in Docker. All 216 files we need compile and together form one
program. 97 files are left out on purpose: N64 drivers, the N64 operating system and Nintendo's own libc.

Our changes to the decompilation are in `ge-wii/patches/ge007-wii.patch`, behind `TARGET_WII` wherever they would change
behaviour or the N64 build. The code calls about 400 functions without declaring them; `tools/genprotos.sh` has the compiler
write those declarations to `include/wii_protos.h`. That file is made from the decompilation, so it is not in this repository.

## Game files: pointed at, not unpacked

`tools/genrom.py` records the address of every game file in the ROM (2657 addresses, 793 separate files). At startup the whole
ROM (12 MB) is loaded into the Wii's extra memory. After that nothing is read from SD or USB while you play.

The table for changing the pitch of sounds (512 bytes) is packed inside the ROM; `main.c` unpacks it at startup.

`./build.sh ge-wii checkrom ROM=<path>` compares nine tables with the ROM byte for byte, and checks that every packed file
starts at the expected place. Docker only sees this folder, so the ROM has to be in here (git ignores it).

## The files in `ge-wii/source`

- `main.c`: loads the ROM from SD or USB (`goldeneye/baserom.u.z64`) and starts the game.
- `os.c`, `pi.c`, `rcp.c`: the N64 system functions, rebuilt on libogc.
- `fast3d_gx.c`: reads the game's display lists and draws with GX.
- `rdp_texture.c`, `rdp_combiner.c`: the N64's texture memory and colour formulas.
- `audio_mix.c` mixes the sound, `audio_out.c` plays it at 48 kHz.
- `storage.c`: writes `goldeneye/save.eep` on SD or USB, first to a new file which is then renamed.
- `input.c`: divides the controllers over the players. `remote.c`: Wii Remote and Nunchuk. `usb_n64.c`, `switch_pad.c`: the N64
  controller for the Switch (USB 057E:2019), in a thread of its own so that USB does not hold up the picture.
- `icon.c`: makes `icon.png` for the Homebrew Channel from the logo in the intro, if there is no icon yet. The logo is
  not in this repository.
- `crash_report.c`: after a crash, shows the place and call chain on the screen and writes them to the log.
- `game_glue.c`: replaces game code that can only work on an N64.
- `test_script.c`: lets the game control itself for tests.

Pointing with the Wii Remote bypasses the sticks and goes straight to the game (`moveDataFromPointer` in `bondview2.c`, and
`front.c` for the menu). Tune it with the `POINTER_` values at the top of that function.
Diagonally the Nunchuk gives full speed both ways (`nunchukWalk`), like the stick plus a C button on the N64; the scripts
`speed-n64` and `speed-remote` must end up in the same place.

## Log and crashes

The game keeps a log on the card as long as `goldeneye/log.txt` exists; the previous one stays as `log-previous.txt`.
A crash shows a screen with addresses. `bash ge-wii/tools/where.sh <addresses>` translates them to functions and lines; keep the
`build/ge-wii.elf` that belongs to the version on your card. If a crash happens during an interrupt, only the screen shows it.

## Testing

The Dolphin scripts are for Windows (PowerShell). They expect Dolphin in `dolphin/Dolphin-x64` with a `User` folder, and the ROM in
`User/Load/WiiSDSync/goldeneye/baserom.u.z64`. `source/test_script.h` explains the test scripts in `ge-wii/tests`.

- `mk.sh misaligned`: a strict build that crashes at every misaligned address. Not every report is a real bug: ordinary integers at a
  multiple of 4 are fine. `where.sh -m <address>` finds the place.
- `mk.sh padtest`: checks the conversation with the N64 controller against an imitation, on the computer itself.
- `types.sh`: has the linker compare all files for functions described in two different ways. One report remains
  (`sub_GAME_7F0B4F9C`), from code that is never used.
- `levels.ps1 33,34`: plays a little of each level, four at a time.
- `wander.ps1 33,34 -Seed 7`: a test player plays at random with changing weapons. The same seed gives the same game.
- `tour.ps1 33,34`: jumps to 36 places in each level and puts them on one sheet; `-Extra pink` makes empty parts pink.
- `scripts.ps1 idle,pause`: runs scripts from `ge-wii/tests`.
- `scripts.ps1 icon`: the icon. Only works if Dolphin really writes the picture to memory: `XFBToTextureEnable = False` and
  `DeferEFBCopies = False` under `[Hacks]` in `GFX.ini`.
- `saves.ps1` tests saving and reading back; `sound.ps1` records the sound.
- `check-clean.py`: checks that no game content is in the files you are about to publish.

Level numbers: 33 Dam, 34 Facility, 35 Runway, 36 Surface, 9 Bunker, 20 Silo, 26 Frigate, 43 Surface 2, 27 Bunker 2, 22 Statue,
24 Archives, 29 Streets, 30 Depot, 25 Train, 37 Jungle, 23 Control, 39 Caverns, 41 Cradle, 28 Aztec, 32 Egypt, 54 Cuba.

Tested so far: in Dolphin all levels, weapons, menus, films, mission reports, dying, saving and four players. On a real Wii: Dam and
Facility completed, about 59 frames per second, with a GameCube controller and the N64 controller for the Switch.
The Wii Remote with Nunchuk and the icon work there too, and the log of that Wii shows a
Nunchuk dropping out in Runway and coming back by itself (`nunchuk_link.c`). After signing on again you could not aim; the
camera is now restarted, which still has to be confirmed there: the log should end with `camera form 1`. Not tested yet: the other levels on a real Wii, and most multiplayer maps.

## One tick per picture

The N64 mostly ran two or more ticks per picture, the Wii one. An animation that had stopped at its end frame did not go on when that end moved,
because one tick is less than a whole frame: guards could freeze while aiming and the film after the Depot never ended. Solved in `modelTickAnim`;
the test is `depot-film` (co-op build, one player).

## Fog and things beside the camera

`fogGetPropDistColor` divides by the distance in front of the camera. An object whose middle is exactly beside the camera has distance -0, which came out as
"completely in the fog": the object vanished for one picture, for example the crate you stand on. The N64 code has the same division. Distance 0 now counts as behind the camera.

## Co-op

The code is in `ge-wii/coop`; the places in the game that call it are marked with `#ifdef COOP`, `COOP_ON`, `RULES_PLAYER_COUNT()` or
`VIEW_COUNT()`. The game sees two players on the screen, but plays by the rules of one. The normal game must stay the same byte for byte:
compare the checksum of `ge-wii.dol` before and after a change.

- `.\ge-wii\tools\tour.ps1 33,34 -Coop -Difficulty 2 -Seconds 50` walks through levels with two players.
- The tests `coop-*` cover the rules: `.\ge-wii\tools\tour.ps1 coop-tank -Dol ge-wii-coop.dol -Pads 2 -Name '' -Seconds 45`.
- In a test, `do <frame> <what> <a> <b>` puts a player somewhere, completes the objectives and so on; see `coop_test` in `coop.c`.
- The scripts of a mission ask about "Bond". Someone counts as Bond when one living player meets the condition. Frigate (leave the boat,
  then come back), the jump from the dam and the falls of Cradle needed their own rules.
- Films (`coop_film.c`): the game steers one body, the first living player. The other one gets the same moves a few pictures later, next to the
  first; `choose_place` has the exceptions per mission. `films` in a test turns the films on, `do <frame> ending` starts the closing film. Statue needs `ending 0 1056`; for Cradle use the test `coop-cradle-film`.
- The watch: its pages keep their state in globals, so `coop_take_watch` swaps those per player. The pages are drawn for a full screen;
  `fast3d_gx.c` shrinks them into one half, between two `gDPNoOpTag` commands.
- The game sets the depth test and the alpha test once per picture. The watch leaves both changed, so `lvlRender` sets them again for the second view.
- The names of picked-up mission items (`textoverrides`) are kept for both players. Gadgets look for what is in view after the view has been set up (`coop_find_used_object`).
- A player who dies gives mission items and mines to the other (`coop_leave_items`), and keeps none of them: an objective such as "leave it behind" looks
  at the dead one too. An item is an object, a weapon and sometimes one round of ammunition; all three move. The other can set off remote mines
  that the dead one had already placed (`coop_mines_left_behind`, test `coop-mines`).
- The GoldenEye key: whether it was copied is kept per player. The objective asked the player whose turn it was, so it jumped between completed and
  incomplete with every picture. Now one copy counts for both, and the one with the analyser gets the key from the other (`coop_hand_over_key`, tests `coop-key1` to `5`).
- `coop.eep` has two parts of 512 bytes: the progress of two players, then that of one (`use_save`). A file of 512 bytes, from co-op preview 3 or older, is the first part.
  The folders in the menu show the best of the two; copying and erasing a folder does both.
- `coop_meets` in `coop.c` lists who appears in which mission; those characters cannot be picked there.
- The game has one model per weapon, with the hand and sleeve of Bond in it. `coop_hand.c` changes it right after loading: a slimmer and fairer
  hand for a woman, a dark one for a dark character, and a sleeve in the colour of the clothes. A new character needs a line in `looks`.
- Fog, sky and view distance are looked up by number of players (`bgfog.c`). Most missions have no entry for two, so co-op uses the ones for one player;
  otherwise there is no fog, and Jungle drops to 25 frames per second.
- libogc frees the Wii Remotes on exit while a last message can still arrive, which sometimes crashes. The co-op game skips that
  (`__wrap_wiiuse_cleanup` in `nunchuk_link.c`); the normal game still has libogc's behaviour.

## A real Wii compared to Dolphin

- Reading or writing a float at an address that is not a multiple of 4 crashes a real Wii (kind 6). Dolphin allows it.
- Without `Dolphin.Core.MMU=True`, Dolphin silently carries on after reading an invalid address. The test scripts set it.
- When a program returns to the Homebrew Channel, Dolphin does not stop at once but first runs on into random code. That can look like a crash of the game (`kind 4 at 00000000`) right after `game stopped`. The test scripts prevent it with `Dolphin.Core.EnableCheats=True`.

## Pitfalls

Numbers such as D96 refer to `docs/dev/findings.md` of goldeneye-pc-port. If something behaves oddly, look there first.

Compiler:
- The game reads and writes into neighbouring variables in many places. Hence `-fno-data-sections`,
  `-fno-zero-initialized-in-bss` and `-fno-toplevel-reorder`, which keep the order of the source code.
- Names that are a ROM address need `-G0`. Address 0 is valid, so `-fno-delete-null-pointer-checks` as well.
- An enum without negative values becomes unsigned in GCC, so `head >= 0` was always true. `WII_SIGNED` solves this (D417).
- Eight functions in `bondinv.c` return `int` in the decompilation while `options.c` expects `f32`. That happens to work on the N64,
  but not on PowerPC: a grey shape covered the watch.

Picture:
- D579: GX clips at the near plane, the N64 draws up to the camera. Close to a wall you could see through it.
  `add_close_triangle` draws that part separately with the smallest depth.
- The game rounds the corners of bullet holes, so they sink partly behind the wall. `DECAL_EDGE` always draws decals right in front
  of the camera.
- The game clears the depth buffer through address `00xxxxxx` and sets it as `80xxxxxx`: the same memory. With two or more players
  the buffer also starts half a screen earlier (`depth_clear_row`).
- D229: with a palette on, a 16 bit texel is a palette number too (the high byte). Without that the sea at Frigate was green.
- Palettes are often behind the texture: `G_LOADTLUT` uses uls/ult as the starting point.
- `GX_GetTexBufferSize` leaves out the last mipmap size; add up the sizes yourself, or the next texture overwrites it (pink stripes).
- Rectangles with a fractional edge must be rounded up, otherwise lines appear.
- `sky.c`: the sky stopped a quarter pixel before the edge (`SKY_EDGE`), which gave a white line on the right.

Memory:
- D96: the room list of an object had 4 places for up to 7 rooms and a terminator. Result: an endless drawing loop.
- `objecthandler.c`: a list of 600 was cut up into separate variables; now it is a real list.
- `music.c`: the unpacking table of 8 bytes was too small; now it is 8448 bytes.
- `front.c`: read through `legal_text_ptr` before it had a value.

Speed: the N64 managed 20 to 30 frames per second, we do 60. Whatever counted per frame therefore went too fast. Solved for automatic
weapons (D427, D451), their sound (D432), zoom (D485), demos (D634) and the hitch after loading (D155).

Other findings taken over: D89, D90, D189, D253, D221, D310, D420, D425, D490, D496, D545, D549, D156 and D311.

Controllers:
- `PAD_Read` gives zeros with error -3 if there is no new answer yet; `input.c` then keeps the previous state.
- libogc's `PAD_ScanPads` disturbs controllers signing on; `input.c` reads them itself.
