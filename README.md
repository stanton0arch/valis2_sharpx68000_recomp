# Valis II X68000 Recomp

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

<a href="https://playported.com/ports/3326-mugen-senshi-valis-ii/"><img src="https://playported.com/email-badge.png" width="168" height="24" alt="Listed on PlayPorted" ></a>

Trailer : https://www.youtube.com/watch?v=_N1NzVcw9J0

A native Windows version of *Mugen Senshi Valis II* (Telenet, 1989), as
released on the Sharp X68000.

The game's 68000 programs were disassembled, translated into C, then rewritten
routine by routine into readable C (some 1,500 routines). The machine around
them (video and sound chips, system software) is reimplemented in C as the
platform the game runs on. No emulator and no X68000 ROM are needed: only the
game's own disks.

This repository holds no game data, apart from a French translation of the
game's texts (`lang/fr/`). The game is built from your own dumps of its five
floppy disks.

## Features

- **Native**: the game runs as C code compiled for Windows. The X68000 picture
  is drawn line by line (text, graphics, sprites, backgrounds) and its sound is
  synthesised as on the machine (YM2151 FM music, ADPCM voices).
- **English, French or Japanese**: texts, cutscenes, visual scenes and ending
  in English (from the 2009 fan translation) or in French (translated from
  the English, the Japanese at hand), with subtitles added to the opening and
  the ending; or the original Japanese. Further languages can be made the same
  way, their accented letters drawn from the fonts (see
  [TECHNICAL.md](TECHNICAL.md#languages)).
- **Game launcher**: each game keeps its own settings, cheats and saves.
  Continue takes a game up again exactly where it was left, shown with a
  picture of that moment.
- **Savestates**, optional for each game: five slots with their pictures,
  saved and loaded from the menu or at once with the shoulder buttons (L and S
  on the keyboard).
- **Instant loading**: no disk swaps, no loading times, no waiting on black
  screens.
- **The opening a part at a time**: a press passes the logo, the story or the
  title screen, whichever is showing, instead of all three at once.
- **Keyboard and gamepads**: simple controls, and any gamepad SDL supports
  (Xbox, PlayStation, Switch and others), plugged in at any time. The keys and
  buttons of the heroine's actions can be changed in the settings.
- **Enhanced gameplay**, optional (Classic keeps the original game's play):
  - jumps with gravity, control in the air and no crouch before take-off;
  - a camera that looks ahead (135 dots instead of 64) and further down;
  - no more bounce when striking an enemy at close range;
  - flying enemies that glide and turn instead of leaping;
  - enemies that come in from the edges of the screen or fade in, instead
    of popping up;
  - bosses fought without slowdown, and hits taken without freezing the
    action;
  - enemy shots stopped by the walls (the heroine's still go through);
  - the breakable blocks of act 3 walked on and run into like the rest of
    the scenery, without a lift or a slowdown;
  - the small laser-firing flyers of act 5 downed in three strikes, and
    safe to land and stand on.
- **Tutorial** in the in-game menu: what the status bar, the jewels, the
  magics, the weapons, the suits and the items are for, shown with the game's
  own pictures; the weapons, magics and suits not found yet stay hidden.
- **Cheats**, from the game's own developer features: start at any act, full
  equipment, refill the health, end the scene.
- **Music mode**, window or fullscreen, and the title screen's music on the
  start menu.

## Download

Each version is on the
[Releases page](https://github.com/stanton0arch/valis2_sharpx68000_recomp/releases)
as `Valis2-windows-x64-<version>.zip`, without the disk images: unzip it, put the
five disk images of your own copy of the game in its `rom/` folder (their names
and SHA-1 are listed under [What you need](#what-you-need)), then run
`valis2.exe`. With [RecompLauncher](https://recomplauncher.com), its setup asks
for the five disk images and puts them in `rom/` itself.

## Build

Windows 10 or 11, 64-bit. Linux and macOS are not supported yet.

### What you need

- **Tools**: LLVM clang with the Windows SDK and the Microsoft C/C++ runtime
  libraries (from Visual Studio or its Build Tools, "Desktop development with
  C++"), CMake 3.29 or later, and Ninja, all in the `PATH`.
- **The game**: the five disk images of *Mugen Senshi Valis II* for the
  X68000, as DIM files, in `rom/` (the game finds each disk by what it holds,
  whatever its name). The images the project was made and checked with:

| Disk image | SHA-1 |
|---|---|
| `Mugen Senshi Valis II (1989)(Telenet)(Disk 1 of 5)(Disk A).dim` | `fa208a73a12a44e8dfeb5dfeb55feb670bdb07a4` |
| `Mugen Senshi Valis II (1989)(Telenet)(Disk 2 of 5)(Disk B).dim` | `80bb57573970bcac0643ff3c63aa212ea976d5cb` |
| `Mugen Senshi Valis II (1989)(Telenet)(Disk 3 of 5)(Disk C).dim` | `f35b293e71edde0fc9791a53052bbf1c3f51bd55` |
| `Mugen Senshi Valis II (1989)(Telenet)(Disk 4 of 5)(Disk D).dim` | `771f6a34295dbc273d0780139dcac7f590dbbd67` |
| `Mugen Senshi Valis II (1989)(Telenet)(Disk 5 of 5)(Disk E).dim` | `bf6161123907e756a671f791705e8a485e71dd42` |

- **The English translation** (optional; without it there is no English, and
  the French status bar keeps the original labels): the IPS patch of the fan
  translation by M.I.J.E.T., named
  `Mugen Senshi Valis II Jap-Eng Translation.ips`, in `docs/traduction/`.
- **Third-party packages**, in `third_party/` (details in
  [third_party/README.md](third_party/README.md)):

| Directory | What to put there |
|---|---|
| `third_party/SDL3-3.4.20/` | the SDL3 3.4.20 development package for Visual Studio, `SDL3-devel-3.4.20-VC.zip` from the [SDL releases](https://github.com/libsdl-org/SDL/releases), unzipped |
| `third_party/ymfm/` | a clone of [ymfm](https://github.com/aaronsgiles/ymfm) |
| `third_party/bdf/` | the Shinonome bitmap fonts (BDF files; `shnmk16.bdf`, `shnm8x16r.bdf` and `shnm8x16a.bdf` are the ones used) |

The start menu's picture and the program's icon come with the repository
(`artwork/title.png`, `artwork/icon.ico`).
The disk images, the patch and the picture can be taken from elsewhere with
`-DV2_ROM_DIR=...`, `-DV2_TRANSLATION_PATCH=...` and `-DV2_MENU_PICTURE=...`
(a PNG, with transparency) on the first command below.

### Commands

```
cmake --preset release
cmake --build --preset release --target valis2_package
```

The first build translates the game's code into C and takes a while. The game
is then in `build/release/package/Valis2/`: run `valis2.exe`. That folder runs
from anywhere, its disk images in its own `rom/` folder; its `README.txt`
names them, with their SHA-1 and SHA-256.

`cmake --build --preset release --target valis2_release` then makes
`build/release/Valis2-windows-x64-<version>.zip`: the same folder without the disk
images.

## Technical details

How the project works (extraction, disassembly, reassembly and recompilation
tools, native code, rewritten routines, languages, the emulated machine, the
options of the developer executable `valis2_dev`, the unit tests): see
[TECHNICAL.md](TECHNICAL.md).

## Credits

- *Mugen Senshi Valis II* (Telenet, 1989) and its box art, shown on the start
  menu (`artwork/title.png`), belong to their rights holders. This project is
  unofficial; its repository contains none of the game's code, pictures or
  sounds, only a French translation of its texts (`lang/fr/`).
- The program's icon (`artwork/icon.ico`) was drawn for this project.
- The English translation patch by M.I.J.E.T. (2009): the source of the English
  texts, scripts and subtitles, and of the French translation made from them.
- [SDL3](https://libsdl.org) (zlib licence): window, rendering, input and audio
  output; `SDL3.dll` ships with the game.
- [ymfm](https://github.com/aaronsgiles/ymfm) by Aaron Giles (BSD 3-clause
  licence): YM2151 FM synthesis, built into the game. Its licence text goes
  with any binary.
- The Shinonome fonts (public domain): the game's texts, in place of the
  X68000 character ROM.
- vasm by Volker Barthelmann and Frank Wille, from the vbcc distribution:
  development only, used by `valis2_reasm` to reassemble the disassembled
  programs; not needed to build the game.
