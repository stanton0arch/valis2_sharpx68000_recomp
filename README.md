# Valis II X68000 Recomp

A native recompilation of *Mugen Senshi Valis II* (Telenet, 1989) for the
Sharp X68000, targeting Windows first.

The project is at an early stage. Four programs exist so far:

- `valis2_extract` reads the original disk images, extracts and identifies
  their contents and writes an inventory;
- `valis2_disasm` disassembles the game's 68000 programs, reports the system
  calls, exception vectors and hardware registers they use, and writes a
  reassemblable source of each program;
- `valis2_reasm` assembles those sources with vasm and checks that every
  rebuilt program is identical to the original;
- `valis2` boots the game from the disk images on a 68000 interpreter, with
  the X68000 system software (IOCS and Human68k DOS calls) reimplemented in C,
  and draws the picture line by line as the X68000 video circuits do (text,
  graphic, sprite and BG layers). It logs every service or register the game
  uses that is not handled, and records which instructions ran.

## Game data

No game data is included or distributed. The programs read the original five
floppy disk images (DIM or XDF), which must be supplied separately.

The game also reads its texts from the X68000 character ROM, which is not part
of the game either. `valis2` builds an equivalent image from free 16-dot
bitmap fonts in BDF format (for instance the public domain Shinonome fonts,
see [third_party/README.md](third_party/README.md)), or uses a dump of a real
character ROM (`CGROM.DAT`, 768 KiB) when one is supplied. Without either, the
game runs but its texts stay invisible.

## Building on Windows

Requirements:

- clang (LLVM) with the Windows SDK and the Microsoft C runtime libraries
  (provided by a Visual Studio or Build Tools installation);
- CMake 3.29 or later and Ninja;
- the SDL3 development package, placed as described in
  [third_party/README.md](third_party/README.md).

```
cmake --preset release
cmake --build --preset release
ctest --test-dir build/release
```

The executables and `SDL3.dll` are written to `build/release/bin/`. Use the
`debug` preset for a debug build. The unit tests need no game data.

## Extracting the disk images

```
valis2_extract [-o DIR] [--list] [--no-recover] [IMAGE|DIRECTORY]...
```

Without arguments, the images are read from a `rom` directory found in the
current directory, next to the executable or in one of its parents, and the
output goes to an `extracted` directory beside it. For each disk N:

| Path | Contents |
|---|---|
| `diskN/files/` | every file as stored on the disk |
| `diskN/unpacked/` | decoded packed files (`.z` for programs, `.bin` otherwise) |
| `diskN/text/` | UTF-8 copies of the Shift-JIS text files |
| `diskN/deleted/` | deleted files recovered from the free space, when possible |
| `diskN/boot_sector.bin`, `free_space.bin` | boot sector, unallocated clusters |

`inventory.txt` describes the disks, every file with its CRC32 and SHA-1, the
programs, packed files, texts and deleted entries; `inventory.tsv` holds the
same items in tab-separated form.

## Analysing the programs

```
valis2_disasm [-o DIR] [--hints FILE] [--no-speculate] [--no-sources] [ROM_DIRECTORY]
```

The tool reads the programs straight from the disk images (found like the
extractor finds them) and writes to an `analysis` directory beside the `rom`
directory:

| File | Contents |
|---|---|
| `report.txt` | programs and code coverage, IOCS and DOS calls, traps, vectors and handlers, hardware registers with the values written, jump tables, self-modifying code, display modes |
| `NAME.lst` | annotated disassembly of each program, in Motorola syntax |
| `asm/NAME.s` | reassemblable source of each program (see below) |
| `symbols.tsv` | every label, with its kind and number of references |
| `events.tsv` | every analysis event (call, register access, vector...), one per line |

The analysis follows the control flow from each entry point (recursive
descent), resolves indirect jumps through jump tables and constant registers,
and tracks the constants loaded just before system calls. Code found only by
heuristics is marked as such. `tools/disasm/valis2.hints` can add entry points,
exclude data ranges and give names to addresses.

Neither the listings, the report nor the sources are versioned: they are
derived from the game.

## Rebuilding the programs

The sources in `analysis/asm` are written for vasm (Motorola syntax). Each
one assembles back into the original program file, byte for byte:

```
vasmm68k_mot -quiet -no-opt -m68000 -Fbin -o VAL1.Z VAL1.s           (.Z programs)
vasmm68k_mot -quiet -no-opt -m68000 -nosym -Fxfile -o VBOOT.X VBOOT.s (.X programs)
```

For a program stored as a packed `.A68` file, the result is the unpacked
program. References to the program itself are written as labels; the
relocations of the `.X` programs are rebuilt by vasm from the symbols.
Encodings an assembler would not reproduce (bits the 68000 ignores) are kept
as `dc.w` with the instruction in a comment.

```
valis2_reasm [-s DIR] [-o DIR] [--vasm FILE] [--program NAME] [--no-self-test] [ROM_DIRECTORY]
```

`valis2_reasm` runs vasm on every source, writes the rebuilt programs to
`analysis/build` and compares each one with the original on the disks. It
first checks the instruction set: every 68000 encoding the decoder accepts is
written as text and assembled back, which must give the same bytes. vasm is
looked for in `third_party/vbcc/bin` (see
[third_party/README.md](third_party/README.md)), then in the PATH. The exit
code is 0 when every program is identical.

## Running

```
valis2 [--rom DIR] [--font-dir DIR] [--cgrom FILE] [--ram MB] [--save-dir DIR]
       [--trace FILE] [--no-trace] [--log FILE] [--log-level LEVEL]
       [--fullscreen] [--no-vsync] [--frames N] [--no-window]
       [--press FRAME:CODE] [--capture FRAME:FILE] [--screenshot FILE]
       [--raw-screenshot FILE] [--layers LIST]
```

The disk images are found like the other tools find them (or given with
`--rom`). Neither the IPL ROM nor Human68k is run: the boot program named by
`TITLE.SYS` (VBOOT.X) is loaded the way Human68k starts a program, and every
later program is loaded by the DOS `_EXEC` call from the virtual floppy
drives. The game runs with two drives; disk changes are made automatically.

The character ROM image comes from `--cgrom FILE`, else from `CGROM.DAT` in
the disk image directory or next to the executable, else from the BDF fonts of
`--font-dir DIR`, of a `fonts` or `bdf` directory next to the executable, or of
`third_party/bdf` found above it. The log names the source used.

What is emulated at this stage: the 68000 (every instruction, exceptions,
interrupts, approximate cycle counts), main memory (2 MiB by default), the
graphic and text VRAM access modes, the MFP (interrupt controller and timers),
the raster timing that drives V-DISP (about 55.5 frames per second), the OPM
timers, the DMA transfer time of the ADPCM channel, and the video output:

- the visible area and resolution set by the CRTC (in 31 kHz modes of 256
  lines every line is shown twice; the picture keeps the logical resolution,
  512x256 or 256x256 for this game, and is shown at 4:3);
- the text layer (TVRAM, 4 planes, scrolling), the graphic layer (16, 256 or
  65536 colours, page order and enables, scrolling per page), 128 sprites of
  16x16 dots (32 per line at most) and two BG planes of 8x8 or 16x16 tiles;
- the layer priorities and enables of the video controller, colour 0 being
  transparent in every layer;
- every raster line drawn at the end of that line, so that changes made during
  the frame show where they are made.

Other registers keep the values written to them.

Outputs, next to the executable unless given on the command line:

| File | Contents |
|---|---|
| `valis2.log` | the session: programs loaded, DOS calls, first use of each IOCS call, anything not handled, statistics, every I/O register accessed |
| `valis2_trace.tsv` | executed instructions, one per line (`MODULE<TAB>ADDRESS`), numbered as in the `valis2_disasm` listings; accumulated over sessions |
| `save/diskN.sectors` | sectors the game wrote to disk N (its saves); the image files are never modified |
| `valis2_screenshot_NNN.png` | pictures saved with F12, at the logical resolution |
| `valis2_vram_NNN.png` | raw views of the video memories saved with Shift+F12 (graphic page 0, and the whole text VRAM in a fixed palette); the log then lists the video registers and the displayed sprites |

The keyboard is the X68000 keyboard (by key position), except the arrow keys:
they give the numeric keypad 8, 2, 4 and 6, where the game reads its
directions (it never reads the X68000 cursor keys). Enter and Space are the
two buttons of the game (Z and X too in its first program). Tab (held) runs as
fast as possible, F12 saves a screenshot, F11 or Alt+Enter toggles fullscreen,
Esc quits. The title bar shows the running program, the frame number, the frame
rate and the speed. `--no-window --frames N` runs N frames without a window,
`--press FRAME:CODE` presses a key (X68000 scan code, hexadecimal) at a given
frame and `--capture FRAME:FILE` saves the picture of a given frame, for
automated runs. `--layers` shows only some layers (`t` text, `g` graphics, `s`
sprites, `b` BG), for diagnosis.

## Source layout

| Path | Contents |
|---|---|
| `src/base/` | Platform-independent helpers: logging, CRC-32, SHA-1, UTF-8 file access, PNG writer |
| `src/disk/` | Disk image containers (DIM, XDF), the Human68k FAT file system, the game's disk set |
| `src/formats/` | Game and Human68k file formats: `.A68` packed files, `.X` and `.Z` programs |
| `src/game/` | The game's programs: where each one is stored and how to read it |
| `src/m68k/` | Motorola 68000 instruction decoder, Motorola-syntax formatter and interpreter |
| `src/x68k/` | Names of the X68000 system calls, exception vectors and I/O registers |
| `src/machine/` | The emulated X68000: bus and memory map, video memories, MFP, OPM timers, DMAC, raster timing |
| `src/video/` | The video output: text, graphic, sprite and BG layers drawn line by line, priorities, display geometry |
| `src/font/` | The character ROM image: BDF font reader, ROM layout, Shift-JIS codes |
| `src/hle/` | The system software in C: IOCS and DOS calls, processes and memory, virtual floppy drives, boot, execution trace |
| `src/frontend/` | Host layer: entry point, window, keyboard, raw video memory view |
| `tools/extract/` | The disk image extractor |
| `tools/disasm/` | The program analyser and source generator |
| `tools/reasm/` | The program rebuilder |
| `tools/common/` | Shared by the tools: running another program |
| `tests/` | Unit tests; `tests/cpu/` holds the sources of the 68000 test programs |
| `third_party/` | Locally provided third-party packages (not versioned) |
