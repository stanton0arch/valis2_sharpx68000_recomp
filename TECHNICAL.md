# Valis II X68000 Recomp: technical details

How the recompilation is made and how it runs: the tools, the native code, the
game's routines rewritten in C, the languages, the emulated machine and the
options of the developer executable. To build the game and play it, see
[README.md](README.md).

## Programs

- `valis2_extract` reads the original disk images, extracts and identifies
  their contents and writes an inventory;
- `valis2_disasm` disassembles the game's 68000 programs, reports the system
  calls, exception vectors and hardware registers they use, and writes a
  reassemblable source of each program;
- `valis2_reasm` assembles those sources with vasm and checks that every
  rebuilt program is identical to the original;
- `valis2_recomp` translates the game's 68000 programs into C, at build time;
- `valis2` is the game: it boots the game from the disk images and runs the
  game's code rewritten in C (or the native code translated from it, or a 68000
  interpreter), with the X68000 system software (IOCS and Human68k DOS calls)
  reimplemented in C, draws the picture line by line as the X68000 video
  circuits do (text, graphic, sprite and BG layers) and plays its music, sound
  effects and voices (YM2151 FM synthesis and MSM6258 ADPCM). It takes no
  options: it opens on its menu (a game, the music mode, the settings), which
  also opens over a game, and keeps the settings chosen;
- `valis2_dev` is the same program run by its command line, for automated
  runs, recordings and diagnosis: it logs every service or register the game
  uses that is not handled, and records which instructions ran on the
  interpreter;
- `valis2_lang` writes the language files from the disk images and the
  English translation patch.

## Game data

The repository holds no game data. The programs read the original five floppy
disk images (DIM or XDF), which must be supplied separately. The release
archives hold none of them either, but their `valis2.exe` holds the native code
translated from the game's programs, and their `lang/ja` and `lang/en` the
texts the build wrote from the disk images and from the translation patch.

The game also reads its texts from the X68000 character ROM, which is not part
of the game either. `valis2` builds an equivalent image from free 16-dot
bitmap fonts in BDF format (for instance the public domain Shinonome fonts,
see [third_party/README.md](third_party/README.md)), or uses a dump of a real
character ROM (`CGROM.DAT`, 768 KiB) when one is supplied. Without either, the
game runs but its texts stay invisible.

## Building on Windows

Requirements:

- clang (LLVM) with the Windows SDK and the Microsoft C and C++ runtime
  libraries (provided by a Visual Studio or Build Tools installation); the
  project is written in C17, only the third-party YM2151 core is C++14;
- CMake 3.29 or later and Ninja;
- the SDL3 development package and the ymfm sources, placed as described in
  [third_party/README.md](third_party/README.md).

```
cmake --preset release
cmake --build --preset release
ctest --test-dir build/release
```

The executables and `SDL3.dll` are written to `build/release/bin/`. Use the
`debug` preset for a debug build. The unit tests need no game data. `valis2`
is a windowed program (no console); `valis2_dev` is a console program.

Both executables carry the program's icon (`artwork/icon.ico`) and their
version information as Windows resources (`src/frontend/resources.rc.in`). The
icon is the first of the file: SDL gives it to the window too (title bar,
taskbar), the program sets none itself. The icon holds the drawn 256 × 256
picture (PNG) and the sizes Windows asks for most (16, 20, 24, 32, 40, 48, 64
and 96 dots: title bar, taskbar, file explorer views at the usual display
scales), each one the 256 picture reduced by area average in linear light
with premultiplied alpha (32-bit bitmaps): Windows' own scaling of the 256
picture, without smoothing, turns its dithering into moiré.

The build takes these locations from CMake cache variables (`-DNAME=VALUE`):

| Variable | Default | What it is |
|---|---|---|
| `V2_ROM_DIR` | `rom` | the disk images (`*.dim`) the native code and the languages are made from |
| `V2_TRANSLATION_PATCH` | `docs/traduction/Mugen Senshi Valis II Jap-Eng Translation.ips` | the English translation patch the English language is written from (without it, Japanese only) |
| `V2_EXTRA_LANG_DIR` | `lang` | further languages made by hand, a directory each with its `language.txt`, copied next to the executables (`bin/lang/`) and into the folder ready to play (see [Languages](#languages)) |
| `V2_MENU_PICTURE` | `artwork/title.png` (the game's box art) | the picture at the top of the start menu (PNG, with transparency), copied beside the executables as `artwork/title.png` (without it, the menu shows the game's name) |
| `V2_FONT_DIR` | `third_party/bdf` | the BDF fonts copied into the folder ready to play |
| `V2_SDL3_DIR` | `third_party/SDL3-3.4.20` | the SDL3 development package |
| `V2_YMFM_DIR` | `third_party/ymfm` | the ymfm sources |
| `V2_NATIVE` | `ON` | the game's programs translated into C when the disk images are there |

When the disk images are in the `rom` directory at build time (or in the
directory given by the CMake variable `V2_ROM_DIR`), the build translates the
game's programs into C with `valis2_recomp` and compiles them into `valis2`
(see [Native code](#native-code)). The generated sources (`build/*/native/`)
derive from the game's code: they are never versioned. Without
the images, or with `-DV2_NATIVE=OFF`, `valis2` has no native code and
interprets the game.

### A folder ready to play

```
cmake --build --preset release --target valis2_package
```

makes `build/release/package/Valis2/`, a folder that runs from anywhere:
`valis2.exe`, `SDL3.dll`, the disk images (`rom/`), the three Shinonome fonts
the game's texts are drawn with (`fonts/`), the languages (`lang/`), the start
menu's picture when there is one (`artwork/`), the licences of what it holds
(`licenses/`), a `README.txt` for the player (`cmake/package_readme.txt`:
the disk images the game needs in `rom/`, with the names, sizes, SHA-1 and
SHA-256 of those the project was made with, and the folder's files) and
RecompLauncher's `recomplauncher.json` (see [RecompLauncher](#recomplauncher)). It
needs, at build time, the disk images in `rom/` (the native code and the
languages are made from them), the English translation patch for English (see
[Languages](#languages)) and the packages of `third_party/` (the fonts from
`third_party/bdf`, or `-DV2_FONT_DIR=<path>`). Making it again keeps what the
player made there (`save/`, the log).

```
cmake --build --preset release --target valis2_release
```

then makes the release archive, `build/release/Valis2-<platform>-<version>.zip`
(`Valis2-windows-x64-1.2.1.zip` for this version on 64-bit Windows), from that
folder (`cmake/release.cmake`): a `Valis2/` folder with only `valis2.exe`,
`SDL3.dll`, `README.txt`, `recomplauncher.json`, `fonts/`, `lang/`, `artwork/`
and `licenses/`, and
a `rom/` folder that holds nothing but a note on what to put there. Neither the
disk images nor what the player made in the folder (`save/`, the log) go in;
the archive is refused if a disk image is found in it.

### RecompLauncher

`recomplauncher.json`, at the top of the repository, tells
[RecompLauncher](https://recomplauncher.com) how to set the game up, start it
and show some of its settings (the format: `docs/DEVELOPERS.md` of the
launcher's repository, and its JSON schema,
`https://recomplauncher.com/schema/recomplauncher.json`):

- **The disk images**: five inputs of role `disc` (`disc1` to `disc5`, a
  `.dim` or `.xdf` file each), which the launcher places in the game's `rom/`
  folder as `disk1.dim` to `disk5.dim` (`destination`). The game finds its
  disks there and tells them apart by what they hold, so it needs no option;
  images put there by hand do no harm (the game keeps one image of each
  disk). Each input gives the image the project was made with (`dumps`: the
  size and CRC32 of the images whose SHA-1 the player's `README.txt` lists),
  for the launcher's verified badge; another image of the same disk still
  plays.
- **The start**: `valis2.exe`, without arguments (it takes none). No
  `prepare` step: once the five images are picked, the game is set up.
- **Saves**: `save/` beside the program (`{install}/save`), the settings and
  the games, backed up by the launcher; a button opens it.
- **Settings**: Display (`fullscreen`) and Volume (`volume`), written by the
  launcher in `save/settings.dat` before each start. The file's lines of
  `key = "value"` read as TOML and are edited one by one, the others left as
  they are; `test_settings` checks that the program reads them as the
  launcher writes them.
- The game neither updates itself nor goes on the network: nothing has to be
  turned off when the launcher starts it (`RECOMPLAUNCHER=1`).

The launcher reads the file of each release, never the repository's: the
folder ready to play and the release archive carry it beside `valis2.exe`
(above).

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
exclude data ranges, give names to addresses and mark the instruction words a
program rewrites as it runs.

Neither the listings, the report nor the sources are versioned: they are
derived from the game.

`valis2_disasm --raw FILE BASE START END` disassembles a memory image instead
(for instance one saved by `valis2_dev --dump-ram`, whose BASE is 0), linearly from
START to END (hexadecimal addresses), to the standard output: this shows code
that only exists in memory, such as the programs a patch unpacks.

`valis2_disasm --coverage TRACE` (repeatable) also reads execution traces
written by `valis2_dev` and adds two files:

| File | Contents |
|---|---|
| `coverage.txt` | per program, how many of the instructions found by the analysis ran (by confidence level), code that only the traces revealed, routines never entered |
| `codemap.tsv` | the reference code map: every instruction found by the analysis or seen running, with its origin (`proven`, `table`, `pointer` or `runtime`) and whether it ran |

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

## Native code

```
valis2_recomp --out DIR [--rom DIR] [--hints FILE] [--trace FILE]... [--chunks N]
valis2_recomp --corpus FILE [--count N] [--seed S]
```

`valis2_recomp` runs the analysis of `valis2_disasm` (with its hints, and
execution traces for code the analysis did not reach) and translates every
instruction found into C. Each program becomes a module and each routine a C
function (a routine is the code an entry point reaches without passing through
another one: call targets, handlers, table entries...). Branches are `goto`s,
calls to known routines are C calls, everything else goes back to a lookup
table. An instruction is written exactly as the interpreter executes it: same
order of memory accesses, same cycle count added before each of them, same
functions for the flags (`src/m68k/m68k_alu.h`, shared by both), so that the
devices see the same accesses at the same cycles. A function can be entered at
any of its instructions: the native code stops after the instruction at which
the interpreter would stop (end of a raster line, interrupt to take, change of
the interrupt mask, exception) and resumes there.

At run time a module is active while its program is in memory: when the very
file it was generated from (same CRC-32) is loaded or unpacked at the address
it was compiled for (anywhere for the relocatable `.X` programs), until another
program is loaded over it; every entry also checks the opcode at the address.
Code without native code (a patched program, an unknown address) runs on the
interpreter, and the end-of-session log counts the instructions run each way.
The patched (translated) game is always interpreted.

The build also writes a corpus of a few thousand pseudo-random instructions
(every mnemonic, size and addressing mode, nothing of the game) translated by
`valis2_recomp --corpus`; the unit tests run each one natively and interpreted
from random states and compare registers, flags, cycle counts and memory.

## Rewritten routines

`src/valis2/` holds the game's code rewritten in C, routine by routine:
readable code (names, types, comments on what the game does), not a mimicry of
the instructions. A rewritten routine is a C function that does what one of the
game's routines does, from its entry to the `rts` that leaves it: it takes its
arguments from the registers and from memory, writes memory, and leaves the
registers as the routine does; it counts no cycles. When the game carries
several copies of a routine (one per program), one C function serves them all,
with a table of what each copy works on. The interface is
`src/native/rewrite.h`.

Every function the recompiler writes starts with a check of whether a rewrite
is attached to it (attaching needs no new translation). The rewrites either run
in place of the translated code (see [Running the rewrites](#running-the-rewrites)
below), or are only compared with it while the translated code keeps running.

In the comparison (`--rewrites check`, and before each run with `--rewrites
run-check`), each time the game enters a routine that has a rewrite, the
runtime runs, from that very state, the translated routine up to its return
and then the rewrite, each alone (no interrupt) and undone afterwards, and
compares what they did: the data and address registers (except those the
rewrite declares scratch: changed, but read by no caller), the condition codes
when they are a result, the stack pointers and the mode, every byte of main
memory and every word of video memory either one wrote (what lies below the
stack pointers the routine started with aside: its own pushes), and, in order,
the device register writes and the system calls of each. Then the routine runs
as usual (with `--rewrites check`, the translated routine: the game is then
exactly the same with or without rewrites, and a recording replays with the
same state hashes either way). The end-of-session log tells, routine by
routine, how many calls were compared and whether they all agreed; the first
differences are detailed.

In these runs, a device register write is noted and not made; a read gets the
register's value without the read's side effects (or, for the registers whose
reads give back what was written, the value the run wrote). A TRAP goes on to
its handler when that is translated code (the sound driver's TRAP #0), and the
system software completes, without making their effects, the IOCS calls that
need nothing but the registers (supervisor mode, keys, font address, cursor,
scroll registers...). A rewrite may call translated code itself (`v2r_call`,
`v2r_trap`, `v2r_iocs`): routines not rewritten yet, the sound driver, the
system. Nothing runs between two reads in these runs, so the bit of the MFP's
input port that tells the display from the vertical blank changes at each read
of it (the first read giving it as it is): a wait for the frame ends after a
read or two, and every read of that port is compared, in order, with the
device writes (a rewrite waits as its routine does). A comparison is skipped
when the translated routine goes further: another exception or system call (a
disk write, a drawing call), a register that changes how video memory
behaves, a register read back after a write when its reads do not give the
write back, code that is not translated, a stop, or more cycles than its
budget (a wait for a counter that an interrupt moves never ends in a run with
no interrupt; a rewrite that would wait so says it, `v2r_wait_for_interrupt`,
and the comparison is skipped too). The frame interrupt is the exception: when
a handler of `_VDISPST` is installed (before the call, or by the routine
itself) and the translated routine waits doing nothing (a loop that comes back
to the very same state, registers included, without writing or reading a
device), that handler is run once, as the interrupt would run it, and so on
each time; a rewrite that waits for it says so each time its condition is not
met (`v2r_wait_for_frame_interrupt`) and gets it the same way, so that both
wait for as many interrupts and the rest of the routine is compared. A
routine whose loop goes back to its own first instruction (a two-instruction
wait, a disk read tried again until it works) cannot be compared at each call
while the translated code runs: each turn would count as a call. Its rewrite
is attached only while the rewrites run (`run_only`); with `--rewrites check`
it is compared as part of its callers.

Some rewrites are never compared that way: a routine the sessions never call (a
set piece no script chooses, an error path), or one that cannot be attached.
`--rewrites probe` adds probes, a development tool: at a few of the entries of
a program's attached routines (the 200th, 5 000th, 100 000th and 1 000 000th),
each routine of that program not called yet (and each rewrite listed as
compared by probes only) is compared as if it were called from that state of
the game, a return address pushed for it, with a smaller cycle budget, until
one of its probes is identical. A probe is undone like any comparison: the game
is the same; the log counts the probes apart from the calls. The state is the
game's but not the one the routine expects, so a probe that differs may come
from a register the callers always set (and then shows what the rewrite assumes
of them), but a probe that agrees has run the routine's code in both forms.

An exception handler (an interrupt or a TRAP) is compared the same way, up to
the `rte` that returns to the code it interrupted: the runtime makes that
return after the rewrite, and the status register is compared whole. The
IOCS calls that install an interrupt handler (`_OPMINTST`, `_TIMERDST`,
`_VDISPST`) are completed without installing it, and compared with their
registers. A disk read (`_B_READ`) is completed at once: the sectors are read
from the disk image and written through the processor's bus, so that they are
compared and undone like the run's own writes (the drive's timing is not
touched); so is the text the console prints (`_B_PRINT`, `_B_PUTC`), each run
starting from the system's cursor and colour (`_B_LOCATE` and `_B_COLOR` move
the run's own). The calls that change the screen, the sprites or the drives
without being read back by the routine (`_CRTMOD`, `_G_CLR_ON`, `_FILL`,
`_SP_INIT`, `_SP_DEFCG`, `_BGCTRLST`, `_ADPCMLOT`, `_B_EJECT`, `_B_WRITE`) are
completed without their effects and compared with their registers, and the
drive's status (`_B_DRVCHK`) is read without counting the check. Text VRAM
written to several planes at once or through its bit mask (CRTC R21 and R23,
themselves written in the run and noted) lands as it would on the machine. The exception frames a run pushes are never compared,
including those that go to the system's stack after a return to user mode.

### Running the rewrites

With `--rewrites run` (the default, and `run-check`, which compares each
routine first as above), the rewrites run in place of the translated code:
each routine entered from the translated code runs its rewrite instead, and
what it calls in C runs with it. The game then runs on the C. The only
translated code that remains is the branch of GLANG's header (an address the
system software watches, which the boot program calls): a whole walk through
the game runs one translated instruction.

A rewrite makes a DOS call as the game's code does (`v2r_dos`): it pushes the
call's arguments on the stack (`v2r_push16`, `v2r_push32`, then `v2r_drop`) and
names the line-F instruction of the call in its program; the system software
reads the call's number there and serves it as the game's own, a program it
starts (`_EXEC`) running to its end in the meantime, and a call that ends the
program (`_EXIT`, `_KEEPPR`) not coming back. That is how the boot program, the
start of the sound driver, the files of the opening's driver and the
developer's recording of the keys (`C:\KYSMP.DAT`) are rewritten; such
routines cannot be compared (a DOS call cannot be made without its effects),
so they are attached only while the rewrites run.

A rewrite runs on a stack of its own (a fiber, `src/native/fiber.c`: the
system's fibers on Windows, `ucontext` elsewhere). Its accesses go through the
machine's bus as the processor's do, and take time; at the end of each slice of
time (a line of the raster) it hands the thread back to the run loop, the PC
on a resume address of the runtime (in the hook range, past the system's own
entry points), so that the devices go on and the interrupts due are taken, as
they would be between two instructions; reaching that address again resumes
it. Translated code a rewrite calls (`v2r_call`, `v2r_trap`, `v2r_iocs`) runs
from the run loop too, its return address being the resume address. A wait
for an interrupt idles to the end of the slice; a routine of two long accesses
takes them without an interrupt in between, as an instruction does. Where the
system software watches the game's code (`hle_watch.h`), the rewrite says when
it gets there (`v2r_watch`); where the system recognises a call by its return
address (the disk VAL1 asks for), the rewrite says which (`v2r_site`).

The time a rewrite takes is a model of the translated routine's:

- an access costs 12 cycles when it is next to one of the last four (a copy, a
  table walked through), 31 elsewhere (an absolute or computed address): the
  costs fitted on the witness sessions, the cycles of each translated routine
  against the accesses of its rewrite (`--rewrites check` logs both, routine by
  routine, and what the model gives);
- the busy waits of the game (loops that only let time pass: the scripts'
  WAIT, the delays of the menus, of the text writer, of the sound drivers...)
  are said by their rewrites (`v2r_delay`), to the cycle, as the 68000 takes
  them (`src/valis2/delays.h`);
- the routines whose instructions do much more, or much less, between two
  accesses than most (the decoders, the status bar's bits, the copies of
  patterns, the zoom) say what their accesses cost (`v2r_access_cost`),
  measured on the translated routine.

Over the witness sessions the model gives 86 to 104 % of the translated code's
time (97 % in all, 9 % of error routine by routine); the opening keeps the
translated code's pace to about 1 % (its events within 40 frames after a
minute), and a walk through the whole game follows its events within a few
tens of frames, but where a scripted key press falls on the other side of the
moment the game reads it (a cutscene then left some 600 frames sooner or later).
The game no longer runs to the cycle as the translated code does: a recording
made one way does not replay the other way (the course of the game is the same,
the phase of the inputs against the frames is not). A recording made with the
rewrites running replays exactly with them, compared or not (`--record` with
`--replay` makes such a reference from an older recording's inputs).

Rewritten so far:

| File | Routines |
|---|---|
| `files.c` | The file reader of VAL1, the act overlays, MMODE and ENDING: finding a file in the directory copy, following its FAT12 chain, the `_B_READ` parameters of a sector (18 copies) |
| `lzss.c` | The LZSS decoder of the `.A68` files and of the data packed the same way, with its window and its template (25 copies in 9 programs) |
| `script.c` | The script engine of the cutscenes (the opening in GLANG, its copy in VAL1): words, keyword and variable tables, numbers, expressions, conditions and assignments, argument lists, the compilation of a script (20 routines per copy) |
| `script_commands.c` | Its flow (WHILE, IF, GOSUB, RETURN, SEIGYO, END) and the commands that set palettes, clear a graphic page, scroll the text, or hand their arguments to the display and sound routines (rewritten, below) (49 routines in GLANG, 48 in VAL1) |
| `script_engines.c` | Where each copy of the engine keeps its things |
| `palettes.c` | The display library of the cutscenes (GLANG, its copy in VAL1, also used by VAL1's own screens), palettes: the graphic and text palettes kept in memory, the fades towards them (GJIWA, the text fade), GPACLS, GJALL, waits for the frame; VAL1's WAIT |
| `pages.c` | Graphic pages shown (APAGE, `_VPAGE`) and scrolled (HOME, SCROLL, `_HOME`), the text screen shown or hidden, rectangles of text VRAM filled (TFILL) |
| `rectangles.c` | Rectangles of a graphic page kept and put back (GET, PUT), whole or dissolved in eight calls, opaque or transparent |
| `text.c` | Text: glyphs from the font (`_FNTADR`) or from the program, in the planes of a colour; the writer (at a cursor or in a window, new lines, scrolling, comments); MOJI, WMOJI with its hooks (SEIGYO blocks, SEIMOJI, ENDSEI) |
| `windows.c` | The 17 windows: their definition and their frames (corners, edges, background) |
| `pcg.c` | VAL1's copies to and from the sprite patterns: Yuko's patterns from text VRAM, patterns made from blocks in text form, the pattern memory saved and refilled |
| `display_libraries.c` | Where each copy of the display library keeps its things (62 routines in GLANG, 72 in VAL1, the two waits for the frame attached only while the rewrites run) |
| `sound_driver.c` | The game's sound driver (SND_XDRV, and the copy of its core in ENDING): its commands (songs, ADPCM samples, FM effects, 32 functions), the music's tick (FM, rhythm and effect tracks: notes, voices, volumes, pan, detune, order lists), timer D (fades, FM effect steps, the OPM's timer watched), ADPCM through DMA channel 3, its installation and release; SND_XDRV's outer TRAP #0 handler (a music by number, unpacked from its archive) and ENDING's (35 routines in SND_XDRV, 36 in ENDING) |
| `sound_drivers.c` | Where each copy of the game's driver keeps its things |
| `sound_glang.c` | The opening's own driver (GLANG): 9 tracks (FM, ADPCM, FM percussion), voices with LFO, pitch in 32nds of a semitone, fade, ADPCM effects of two banks, supervisor mode around the chips; the routines its script engine calls; its files read through the DOS (the songs, the banks of samples: run only) (47 routines) |
| `sound_calls.c` | VAL1's calls to the game's driver, used by its script engine and its own code (14 routines) |
| `objects.c` | VAL1's object engine (the acts): the 63 slots of objects in text VRAM, objects spawned (after a parent, with its fields), the frame of every object, its script found in one of five banks and its steps run (instant commands, then an action that lasts), the sprites left over hidden (18 routines) |
| `object_commands.c` | The commands of the object scripts: fields set (kind, size, colour, palette, speed, direction, patterns of the frames, flags), loops, sounds, scenery scrolls, objects spawned, a direction aimed at Yuko or at an enemy, the list of the objects met, the actions and their durations (50 routines) |
| `object_actions.c` | The action of an object for a frame: the step's duration, then Yuko's shots (moved, their table kept, ended when spent or off the screen), the enemies (moved or held, ended off the screen with their remains, tested, hurt and killed), the items, and Yuko's own (`yuko.c`) (7 routines) |
| `object_motion.c` | Moves along 32 directions at a speed, the script held between two moves, objects off the screen, positions of the second screen and following the scroll, aiming (7 routines) |
| `object_sprites.c` | An object drawn as a block of 16x16 sprites, the patterns of the items and Yuko's copied to the pattern memory frame after frame, sprites and patterns cleared (8 routines) |
| `scroll.c` | VAL1's scroll of the scenery, each frame of an act: Yuko's push or the scene's own scroll (every other frame, turning back at the ends of scene 5), clamped to the map; the cells to draw as the step adds up to 8 dots; the far layer's step by its period and within its limits; both layers modulo 512 dots and their scroll registers (CRTC R12-R19, BG1); where Yuko pushes the screen and her limits on it; a scene's scroll settings (25 routines) |
| `scenery.c` | The scenery drawn from the map of the scene (blocks of 16x16 dots in text VRAM): cells of 8x8 dots into the graphic page, and as BG1 cells in the scenes that show the map there; the edges that come into view, the screen at the start of a scene, the whole page again after the equipment screen; a scene's colours (12 routines) |
| `yuko_scenery.c` | Yuko against the map: the block and its quarter at a point, its solidity (empty, floor, solid), the points under her feet and the corners on the way of her move, the drop of gravity, the move undone or a step of 8 dots climbed; her moves when a solid object pushes her (17 routines) |
| `collisions.c` | The objects against Yuko: solid objects (the side she is on and her push out of them), enemies against her body and her sword (gems counted, Yuko or the enemy hurt), enemies against her shots (strength taken off, the rest kept) (17 routines) |
| `items.c` | The items she picks up: removed, the screen's flash, the sound, then what each type gives (weapons and their levels, parts of the suits, flags of the act, health, reloads, the end of a scene) (26 routines) |
| `controls.c` | The controls, read once a frame: the keys of the numeric keypad, the attack and magic keys and the first joystick turned into flags, the direction held as a digit of the keypad, the equipment screen asked for (5 routines) |
| `yuko_commands.c` | Yuko's commands each frame of an act: the action the direction held asks for (tables with and without gravity, in the air), the knock-back, the stroke of the attack key, the landing after a fall, her object spawned again for a new action unless the running one holds; a shot of the weapon held with a stroke, as many on the screen as its level allows (7 routines) |
| `yuko_magic.c` | Her magic: forbidden in some scenes, paid from the counter of the status bar, the flash and the sound, then the four magics (enemies held, a shield, the enemies of the second screen ended, a blast) (9 routines) |
| `yuko.c` | Her action of a frame: hurt by a fall or pinned by the scene's scroll, her patterns of the frame, her block of sprites, the hurt she takes (health, armour, knock-back, invincibility and its flashing, the low-health music, death), her move along her direction with the rise of a jump, against the map (4 routines, the action itself compared within the object's) |
| `yuko_state.c` | Her state over the act: set back at the start of a scene, the timers of the invincibility and of the magics, the counter spent without gravity, the points gained, the developer keys (SHIFT with M and C, with H and Y) (14 routines) |
| `visual_player.c` | The player of the visual scenes of acts 3 to 5 (the overlays ACT3, ACT4 and ACT5): pictures of 256 colours drawn image by image, animation frames copied, the text box in BG1, the dialogue drawn as sprites (a pattern made from each glyph, with its shadow; the lines moved up), palettes and fades, the inputs (RETURN or trigger A leaves, SPACE or trigger B goes on), the size of a file, the screen and vectors of VAL1 given back; the letters of the scripts all players know; the loop the three main programs share (a script step when its delay has run out, the three animations, the delayed palette, the frame; the fade to black at the end) (16 routines in ACT3, 18 in ACT4, 20 in ACT5; the copies in MMODE, 6, and ENDING, 3) |
| `visual_act3.c` | The scene of act 3: its main program (its files read, its first pictures and animation frames drawn, then the shared loop: run only, never compared), its script steps, its 14 effects (flip-books, scrolls and flashing by frame interrupt), its 18 set pieces (pictures put up, files loaded, animations chosen), its 5 frame interrupts (18 routines, 7 set pieces compared within the steps) |
| `visual_act4.c` | The scene of act 4: its main program (likewise), its script steps (with a palette shown after a delay), its 7 effects, its 23 set pieces (one in a 256-dot wide mode), its 5 frame interrupts (16 routines, 14 set pieces compared within the steps) |
| `visual_act5.c` | The scene of act 5: its main program (likewise), its script steps (waits after a character set by the script, animations stopped), its 19 effects (files read and kept packed, scrolls, flashes and pictures in turn by frame interrupt, the waits for them, a fade to white), its 61 set pieces (pictures put up, flip-books, a lightning, a dissolve a point of each 4x4 cell at a time, three in a 256-dot wide mode), its 15 frame interrupts and the 25 routines they call (79 routines, 25 set pieces compared within the steps) |
| `file_system.c` | VAL1's second file reader and its copy in the opening (GLANG): a copy of each floppy drive's root directory and FAT (unpacked from 12 bits to words), a file found and read sector after sector; VAL1's check of the disk in a drive (its DISKNO.TXT) with a window asking for the right one (13 routines per copy, 5 of VAL1's own) |
| `file_loading.c` | Files read by number (VAL1: the list of names gives their name, disk and drive); pictures made of several files (packed, unpacked or packed by runs; 256- or 16-colour palettes), drawn a byte or a nibble a dot, at once or in eight steps, or kept in text VRAM, in VAL1 and in the opening, with the opening's own LZSS decoder (11 routines per copy, 4 of VAL1's own, 2 of the opening's) |
| `status_bar.c` | The status bar in text VRAM: its pictures read at start, the weapon, its level, the magic, the counter, Yuko's health and an enemy's on two gauges (an enemy's of no segment draws 65536 of them, as the game does) (28 routines) |
| `act_loading.c` | The files of an act and what is made of them: Yuko's patterns for her suit, the weapons' patterns, palettes and scripts, the scripts of the objects, the maps of the scene, the objects' patterns and palettes, the map's blocks as BG cells; the messages printed by the console (30 routines) |
| `yuko_death.c` | The scene played when Yuko dies: two figures of six sprites moved along lists of steps or toward points, a step every few frames (17 routines) |
| `equipment.c` | The equipment screen: its three menus and their cursor (keys, or the mouse), the weapon, suit and magic chosen (a suit refused under the health lost), the suit's numbers, its pictures, palettes turned by a frame interrupt, the CRTC and screen set up and back (90 routines) |
| `map_objects.c` | The objects placed on the map of a scene: the blocks that come into view at the edges looked at by the scanners of the scene, the objects found spawned (16 routines) |
| `act_frame.c` | The act around its frame loop: a scene prepared (music, scroll margins, maps, objects, the screen faded in), the end of a frame (the scene's end, the developer keys, the wait for the frame, the scroll registers, the points), the pause, the way to and from the equipment screen, the HELP key's two modes, the sequence when Yuko dies, the developer's recording of the keys (C:\KYSMP.DAT, DOS calls: run only); the frame loop itself (three starting frames, then the controls, F1, ESC and HELP, Yuko, the scroll, the objects, until the scene ends: run only, never compared) (65 routines) |
| `game_flow.c` | VAL1's main loop (the screen and drives made ready, the start, then the scenes one after the other: run only, never compared), its start (the command line, the developer menu asked for, the disks, the sound effects loaded, the music mode asked for by the opening), the sequence of the scenes (a scene replayed after a death, what follows an act: its disks, its cutscene or its overlay), the save (the boot sector of disk B) and its menus, a check of the program's own data (50 routines) |
| `developer_menu.c` | The developer menu (the scene to start from with its equipment, GAME-SKIP, VISUAL-SKIP, MUTEKI, written with the console) and the developer equipment (20 routines) |
| `overlays.c` | An overlay loaded and run by VAL1; the disk reader that VAL1 and each overlay carry (the FAT and directory of a drive, a file read cluster after cluster, the disk asked for again after a read error: 6 copies; the reads tried again until they work, attached only while the rewrites run); the start shared by ACT3, ACT4, ACT5 and MMODE (vectors, video, palettes, the 31 kHz mode); the overlays' exception handlers (100 routines) |
| `cutscene.c` | VAL1's script runner (the script read, compiled, run up to its end or a key), the picture commands, MODE, the special effects of TOKUSHU (a picture unrolled, a dissolve of filled rectangles, pages scrolled, a zoom whose column steps are written into its own code, a sample), BGMASK, the window scrolled up a line, the wait for RETURN when a window is full; the opening's start (69 routines in GLANG, 77 in VAL1) |
| `boot.c` | VBOOT, the boot program: its start (GLANG read through the DOS, unpacked and run, then SND_XDRV and VAL1 run by `_EXEC`), its exception handlers and its switches to supervisor mode; the start of SND_XDRV (its banner, its four files read through the DOS, its TRAP #0, `_KEEPPR`) and its same switches (10 routines; the starts and the file reader, made of DOS calls, run only) |
| `opening.c` | The opening's own routines (GLANG): its script (SAMPLE1.TXT) and its settings (CONFIG.TXT) read, its controls (4 routines; the files of its driver, read through the DOS, are in `sound_glang.c`) |
| `opening_parts.c` | The opening passed a part at a time (see [Running](#running)): the presses of the magic key noted as the machine is given them, the lines of its compiled script where the logo's fade, the story and the title screen start (by their commands, in any language), the lines that make the title screen's pictures and palettes ready, the waits of its script cut short by a press; used by `cutscene.c` (the script runner), `script_commands.c` (WAIT) and `text.c` (MOJI), only while the rewrites run |
| `music_mode.c` | The music mode's main program (MMODE): its picture read, unpacked and shown, then song after song its title (given by the driver) written in sprites, played on a trigger, never left (run only, never compared) (1 routine); unlike the game, which goes to another song at every frame a direction is held, a press goes to one song and a direction held repeats after a pause (`v2_music_mode_way`, `game.h`) |
| `delays.h` | The busy waits of the game, timed as the 68000 takes them |
| `phase.c` | The phase of the game, noted by the routines that start each part of it or read its controls (the opening, a cutscene, the window of a new game, another of its menus, the action, a visual scene): a note kept beside the machine, which neither changes the machine nor takes time, from which the program gives the game the host's keys and buttons (see [Running](#running)) |
| `jump.c`, `camera.c`, `flight.c`, `appear.c`, `walls.c`, `strikes.c`, `gameplay.c` | The enhanced gameplay (see [Running](#running)): the model of the jumps (speeds and gravity in 1/256 of a dot, the rise cut short, steering and turning in the air, a press waiting for the ground, a jump just off a ledge), the model of the camera (the margins of the scroll by the way the heroine goes and as she falls, those coming towards her slid), the model of the flying enemies (the flyers by scene and type; a hop spread over its period, a velocity eased towards the script's, diagonals as fast as the axes, the pursuers' top speed and turn, their entry slowed as they come into sight, the darts' entry), the model of how the enemies come into sight (the view, the game's limits and the enhanced ones, an enemy that shows up instead of coming in from an edge, the opacity of a fade in), the model of the walls (which objects are enemies' shots, a shot's way followed point by point against the map's quarters, the blocks of act 3 as boxes of the map), the enemies that fall at their third strike (the flyers of act 5 and their lasers by scene and type, the strokes that struck an enemy), the program's choice of gameplay (with the scenes made at full pace and the health gauge drawn in no time), the heroine's body in the air, the camera's state, the flyers', how each enemy came into sight and each enemy's shot's way, the strokes of the heroine and those each enemy took, kept beside the machine, with the opacity of the sprites fading in (given to the display); used by `yuko_commands.c` (the jump started at a press, not ended by the direction held, the presses of the attack counted), `yuko.c` (her move in the air, her move followed by the camera), `yuko_scenery.c` (that move against the map, the margins moved before she pushes the screen, the blocks of act 3 as walls), `objects.c` (the jump's crouch left out, a new object's flight), `collisions.c` (the enemies as ground only from above, the blocks of act 3 no longer solid objects, the strikes of the sword and the shots, the flyers of act 5 harmless from above), `object_commands.c` (a shot's stroke, a child's strikes), `map_objects.c` (the scanners looking beyond their blocks, the objects made from the map), `object_actions.c` (a flyer's move of the frame, an enemy kept, hidden, fading in, an enemy's shot ended at a wall) and `act_frame.c` (the frames in the air, following a slide or in a boss's scene made in no time), `yuko.c` and `items.c` (the health gauge drawn again in no time after a hit or an item), only while the rewrites run |
| `ending.c` | The ending (ENDING): its body (the scenes, the cast over a scrolling picture, the contest screen and its ticker, never left), the interpreter of its scenes (E_PACHI.ADT: an instant and a command), their pictures, mouths and voices, the text of the cast and of the ticker, the frame interrupt that scrolls the BG; the copies of the visual scenes' decoder and fades (26 routines) |

## Languages

```
valis2_lang [-o DIR] [--patch FILE] [ROM_DIRECTORY]
```

writes the directories of the game's languages, a directory per language
named by its code (default output: `lang` beside the rom directory; a build
with the disk images writes them next to the executable, in `bin/lang`, from
the patch named by `V2_TRANSLATION_PATCH` when it is there):

| Directory | Content |
|---|---|
| `ja` | the texts, scripts and pictures of the original game, read from the disk images |
| `en` | those of the English translation patch (`--patch`, the IPS file of disk 1), applied in memory |
| `README.txt` | the format of the files, and how to make a new language |

A language directory holds:

| File | Content |
|---|---|
| `language.txt` | its name and credits |
| `val1.txt` | the texts of the main program: its menus, the window asking for a disk, the messages printed over the action, the equipment screen, the developer menu, with the places of their windows (`src/lang/texts.c`) |
| `opening.txt` | the script of the opening (GLANG's `SAMPLE1.TXT`), whose MOJI lines are its subtitles |
| `cutscene_act1.txt`, `cutscene_act2.txt` | the scripts of the cutscenes after acts 1 and 2 (VAL1's `ACT1.TXT`, `ACT2.TXT`) |
| `visual_act3.txt` ... `visual_act5.txt` | the scripts of the visual scenes after acts 3 to 5 (in the overlays ACT3-ACT5), a command a line and the dialogue between quotes |
| `ending.txt` | the ending: the subtitles, the voices and steps that show them, the cast, the contest screen's ticker |
| `images/status_bar.bmp` | the status bar of the acts, its labels drawn (a bitmap of the game's 16 colours) |
| `tutorial.txt` | the program's tutorial (not the game's), written by hand: English and French only |

All are UTF-8 text but the pictures. The English translation rewrote the
scripts of the scenes, not only their sentences (when the text pauses, when a
mouth moves, how a window is laid out): a language therefore brings its own
scripts (`src/lang/scripts.c`), and its dialogue may be drawn half-width as the
translation draws it, with its own codes, in text VRAM (the cutscenes, the
opening's subtitles) or in sprites (the visual scenes, the ending's subtitles
and ticker). A character the game's character set lacks (an accented letter)
may be used in any text, and gets a code the game's own texts never use
(`src/lang/glyphs.c`), from one of three sets by the way the text is drawn:

| Set | Codes | Texts |
|---|---|---|
| half-width dialogue | 20 control codes (`$0C`, `$0E`-`$1F`, `$7F`) | the scripts' dialogue, the subtitles, the ticker |
| console | 18 bytes the console draws as one half-width character (`$80`, `$A0`, `$F0`-`$FF`) | the main program's printed texts (the messages over the action, the developer menu) |
| full-width | 66 Cyrillic codes of JIS row 7 (`$8440`-`$8491`) | the main program's written texts and records (its windows, the equipment screen), the cast of the ending |

A code is given when a language's text first needs it; at the start of each
session the glyphs of the codes given are drawn from the ISO 8859-1 bitmap
font (8×16) into the character ROM, in the half-width cell of the code or in
the middle of its full-width cell (`v2_cgrom_add_extra_half`,
`v2_cgrom_add_extra_full`). A character without a glyph in that font (the
ligature œ), or past the room of its set, is drawn as a question mark and
reported in the log.

Further languages are made by hand from those two (a copy of `en` whose quoted
texts are translated, see `lang/README.txt` next to the executable), in a
directory of `lang/` at the root of the sources (or of `V2_EXTRA_LANG_DIR`)
named by the language's code, its `language.txt` in it. The build copies each
next to the executables (`bin/lang/<code>/`), from where the folder ready to
play takes it, and the menu offers it with the others; of `ja` and `en`, only
the tutorial (`tutorial.txt`, below) is taken from there, the rest being
written by `valis2_lang`. The repository holds one, French (`lang/fr/`),
translated from the English with the Japanese at hand, and the English
tutorial (`lang/en/tutorial.txt`); the others stay local.

A language without an `images` directory of its own may take its pictures
from another one, named in its `language.txt` (`pictures = "en"`): a picture
is the game's own graphics with its labels drawn, so none is ever versioned
(`.gitignore`), and French takes the English status bar the build writes from
the patch (without the patch, the original one).

The patch packs its English into `VAL1.Z` (HLZD, see `tools/lang/hlzd.h`): an
archive of the original main program, its changes, code of its own, the English
scripts and the ending's subtitles; the tool unpacks it as the patch's loader
does, checks that the archive's program is the original one and reads each
text, script, table and picture where the patched game has it; every file it
writes is read back and must give the same bytes. Neither the language files
nor the native code are versioned: they hold the game's texts and the
translators' work.

The language of the texts, which is also that of the subtitles, is chosen in the menu of
`valis2` (default English), or with `valis2_dev --lang CODE` (default `en`);
it is taken from the `lang` directory next to the executable (or `--lang-dir
DIR`); `valis2_dev --subtitles CODE` takes the subtitles of the opening and the
ending from another language (default: that of the texts; `off`: none, the
original scenes). A missing
language, file or text is the original Japanese. What a language changes is
put in areas of main memory the game never uses (`$110000`-`$14FFFF`, 2 MiB of
memory needed), where the rewritten routines take it in place of the game's
own; the translated code keeps the original's, so a language needs the
rewrites running (`--rewrites run`, the default). With `--lang ja`, or any
language whose files are the original's, nothing changes. The languages of the
texts and of the subtitles are kept with a recording (options `lang`,
`subtitles`).

## Running

`valis2` takes no options. It opens on its menu: a new game, a game to
continue (greyed when there is none), the music mode, the settings (the volume,
the window or fullscreen: every game's), quit.

The start menu stands on black: at its top the game's artwork
(`artwork/title.png` next to the executable, from `V2_MENU_PICTURE`), as large
as the page's longest panel lets it (a new game's page keeps it at the size its
cheats leave it), the line "Valis 2 - Sharp X68000 - Native recompilation" in
yellow under it, the panel just below; without the picture, the game's name in
large letters. The menu gives the picture its place (`v2_menu_artwork_place`
in `menu.c`); the display draws it at the window's resolution, made smaller by
area averaging with premultiplied alpha (`src/frontend/artwork.h`), kept until
its size changes. The pages of the games to continue and of the controls, and
the menu over a game, show none. Behind it the music of the game's title
screen plays once, never looped (about 88 s; `src/valis2/title_music.h`): a
session of its own, the game booted as for a game with an opening script of
the program's in place of the disk's (the opening's sound driver started, the
song 43.0B asked for without its loop, then only waiting, on a black screen
never shown, with no key read); its end is read in GLANG's memory (every track
stopped), then 12 silent frames. It starts again each time the start menu
comes back, stops as a game or the music mode starts, and waits while the
window is in the background. `valis2_dev --no-window --title-music` plays it
alone (`--wav FILE` to keep it), the run ending once it has been heard to its
end.

Each game is made in its own page and keeps its own settings, cheats and saves
(`src/frontend/games.h`): the gameplay (enhanced or classic, below; it may
change during the game), the language (of the texts, and of the subtitles of
the opening and the ending; it stays the game's), the opening played or
skipped, its savestates, no or yes (below), and the cheats, no or yes (the
game's own developer features: the act it starts at, the full equipment at its
start). The page starts from the choices of the last new game (the savestates
at no the very first time), the cheats always at no; a game made before the
savestates has none. A game kept is a folder,
`save/games/NNNN` (a number never given twice): `game.txt` (its settings, and
what the menu shows of it: when it was made and left, how long it was played,
the scene of the action it was left in), the sectors the game writes (its own
saves), `thumbnail.bmp` (256x192: the picture as it was left).

The game saves in the boot sector of disk B, after an act; "Load Game", in its
window of a new game, reads it back (`src/game/save.h`). A dump of disk B may
carry the save of a game once played on it (the known one: a game saved at
scene 16, the start of the last act). A game of the menu leaves it out, in
memory: it finds only the saves it made itself, and none at first ("Load Game"
then starts from the beginning). `valis2_dev` keeps it, unless given
`--no-image-save`.

The games to continue are shown six a page, the one left last first, with
their pictures, where they were left (act and scene), their language and
cheats, and the chosen one's settings and times (and how many savestates it
holds, when it has them); Enter or A takes one up again exactly where it was
left, Del or Y deletes it after a question.

A game is taken up again from a state of the game (`state.dat` in its folder):
the whole emulation as it was at the start of the last frame of the action
before the game was left (the machine, the system software, the native code
and the rewritten routines under way, what they keep beside the machine, the
sound). The rewritten routines run on fibers whose C stacks no file can hold;
but at the start of a frame of the act (`act_loop`, its safe point,
`v2r_safe_point` in `src/native/rewrite.h`) the routines under way are known
and keep nothing on their stacks the game's memory does not hold: the act's
frame loop, the main program waiting for it, the boot program waiting for the
main program. A state is taken there at each frame (about 3.2 MB, in memory);
taken up again, each of them gets a fiber of its own at the same place, which
runs the rest of the routine from there (`v2r_resume`). A game left during a
cutscene, a visual scene, the equipment screen or a window of the game goes on
from the end of the action before it; a game never in the action starts again.
`valis2_dev --state-out FILE` writes the last state as the session ends,
`--state-in FILE` takes the game up again from one (with `--replay`, the inputs
recorded after its frame are replayed and their checkpoints checked: a
recording cut there and taken up again in another process meets them all).

A game made with its savestates has five slots, kept in its folder
(`src/frontend/savestates.h`): `savestateN.dat` (a state, as `state.dat`),
`savestateN.bmp` (its picture, 256x192) and `savestateN.txt` (when it was made,
the scene, how long the game had been played, the program and the format of
its state); about 3.5 MB a slot. In the menu over the game, "Savestates" (under
the tutorial) leads to Save or Load, then to the slots' pictures in a grid,
slots 1 to 3 above, 4 and 5 below; the one made last is tagged. LB or L opens
the grid at once to load, RB or S to save, from the game or anywhere in its
menu, and switch it from one to the other; B or Esc goes back to where it was
opened from. A slot is saved from the last state taken, the start of the frame
of the action under way (at most 32 frames before; the state is about 3.4 MB,
taken at each frame anyway): so only during the action, the menu saying so
elsewhere (the opening, a cutscene, a visual scene, a window of the game). An
empty slot is saved to at once, a used one after a question; the menu then
closes. To load, Enter or A takes the game up again from the slot chosen
without a question, the menu closed: the game under way is kept as it is left
(its `state.dat`), its session ends and another starts from the slot (about 40
ms), the path Continue takes; when the slot cannot be read, the game goes on
from that `state.dat`, where it was, the menu telling it. A slot of a state
format this program does not read is darkened and cannot be loaded. Del or Y
empties a slot after a question. What the game saved itself (disk B's sectors)
is not in a savestate: a savestate loaded undoes no save of the game made
since. `valis2_dev`, which keeps no game, has none in its menu: its
`--save-slot FRAME:FILE` writes the last state taken after a frame, its
`--load-slot FRAME:FILE` (without a window) ends the session after a frame and
starts another from a file in the same process, as a slot is loaded; with
`--replay`, the checkpoints after the state's frame are met a second time.

During a game, Esc or Backspace (Back on a gamepad) opens the menu over it, the
game waiting behind: go on, the tutorial, its savestates when it has them, its
gameplay and the program's settings, its cheats when it has them (the
heroine's health refilled, the scene ended), return to the main menu, quit;
either way (and when the window is
closed) the game is kept: its picture and what the menu shows of it are
written. The game also waits while its window is in the background. The
program keeps its own settings from one launch to the next
(`save/settings.dat`, not meant to be edited): the volume, the display, the
keys and buttons of Yuko's actions (Settings > Controls, see below), the
choices of the last new game. The menu is drawn with the
character ROM image's 16-dot fonts (as plain text without them), and the
letters of Latin-1 from the ISO 8859-1 bitmap font, put in half-width cells of
its own copy of the character ROM (`$A1`-`$FF`). Keys in the menu: the arrows
(or the D-pad and the left stick), Enter, Space or A to choose, Esc,
Backspace, B, Start or Back to go back, Del or Y to delete a game or a
savestate.

The tutorial tells what the things of the game are for, never which keys do
what: the status bar, the jewels, the magics, the weapons, the suits, the
items, a page each after a page of contents
(`src/frontend/tutorial.h`, drawn by `menu.c`). Its text is a file of the
game's language, `tutorial.txt` (the English one when the language has none):
a title and a text per page, a paragraph per quoted line, and marks at the
start of a paragraph for what goes beside it: a number tied to a part of the
status bar, a jewel, the icon of a weapon or a magic, the picture of an item,
a dash, and a line about the player's own game whose numbers (`{gems}`,
`{health}`, `{health_max}`) are filled in. The pictures are the game's own,
never kept in a file: the status bar is taken from the pictures of the action
(not while it fades), the jewels from the sprites' pattern memory and the
sprites' palette, the icons of the weapons and the magics from the main
program's memory with their palette, the items from the first frames of
their animations, which the action keeps in text VRAM (`$E5A040`, six
patterns an item in the order of their types; sprite palette 2)
(`src/valis2/facts.h`); what the game holds of the heroine (health, jewels,
weapons, suits and magics found) is read there as well, without any access
of the machine nor any time, as the menu opens. A weapon, a magic or a suit
not found yet in the game is shown as `???`; the other items are all told
from the start (the health, the high jump, the end of a scene with the
jewels it gives in acts 4 and 6, Valia's item, without which the Reiko suit
cannot be taken off). Before the action, nothing of the game is known: the
bar is drawn as outlines, the items' pictures as empty frames, and all the
weapons, magics and suits are hidden. The English and French files are written by hand
from the game's code (the costs and lengths of the magics, the scenes where
they fail, the shots each weapon may have on screen at each level, the health
of each suit, the points a hit costs, what each item does); the Japanese one
is not made. The layout breaks lines at spaces only: a no-break space (as
between "act" and its number) keeps two words together.

Nothing is waited for that only stood for the machine's slowness (instant
loading):

- disk accesses take no time;
- what the game loads (files read and unpacked, pictures and scenes made
  ready, scripts compiled) takes no emulated time: the rewritten routines mark
  those stretches as loading, and while the rewrites run their memory accesses
  there cost nothing (`v2r_loading_begin` in `src/native/rewrite.h`); waits for
  the frame, busy waits and the device registers keep their time, so the fades,
  the music and the scripted delays are as they were;
- the window asking for another disk is not shown (the disk is put in at
  once), nor the opening's notice that its data is being read;
- a frame whose picture is all black and whose sound is silent is not waited
  for: such frames run at full speed, a picture drawn every fourth one to see
  when something shows (`src/frontend/blank.h`), and the log tells each run of
  them.

`valis2_dev --original-loading` keeps the machine's times (the floppy drive
model, the CPU time of the loading, the windows and the notice, the black
silent screens); the references of the regression tests are replayed that way.

The opening passes a part at a time (`src/valis2/opening_parts.h`). It is a
single script of GLANG run by the script runner (`cutscene.c`): the logo
(RENO, about 5 s), the story (about 2 minutes), the title screen (about 2
minutes 20 s), which uses four pictures and nine palettes the story made
ready. The game reads the magic key (Enter, A or Start, given to it as RETURN
or trigger B) only after each line of the script, between two waits (`WAIT`,
up to about 0.7 s, and the subtitles' waits), and any press ends the whole
script with its fade. While the rewrites run, a press is noted as the key
goes down, as the machine is given it (a press shorter than a frame of the
game, or than the wait under way, is not lost: live and replayed alike), and
the waits of the script are cut short by it (`WAIT` and the subtitles' waits
look at it every 9 ms of the machine, at no cost: the time of a wait made in
steps is the same). Then the press passes the part under way, one part a
press:

- during the logo, its sample stops, the text shows again, page 0 is put
  back where the logo's rise leaves it and the logo's text cleared (three
  lines of the script, `TOKUSHU(6)`, `HOME(0)`, `TFILL`, run in no time),
  and the script goes on from the logo's fade: the story follows as it does
  at the end of the logo; a press during that fade is counted, nothing more;
- during the story, its sample stops and the story ends with the game's own
  fade (sound, palettes, text: about 2.4 s; another press made up to its end
  is counted, nothing more, as in the logo's fade), then, on the black screen
  and in no time, the lines that make ready what the title screen takes from
  the story (the story's palettes registered, its last bank of effects, the
  four pictures of the title) run, the text palettes kept, and the script goes
  on from the start of the title screen;
- during the title screen, the script ends as the game ends it.

The places of the parts are found in the compiled script by their commands,
the same in every language: its end, the first `END` line; the logo's fade,
the first `GHENCLS` line; the story, from the second `MODE` line; the title
screen, from the line after the last `ENDWHILE` before the first
`MSTART(43,` (the title's song). Every line skipped that sets a variable is
run (in no time); a jump to a line is otherwise safe: the script engine keeps
no stack for `WHILE` and `IF` (they look for their end in the script), and
the one of `GOSUB` is emptied. A script that has not the parts (that of the
title's music in the start menu) runs as in the game; without the lines the
title screen takes from it (a picture missing), a press in the story ends
the opening. The magic key held as the opening starts (the "Opening: No" of
a new game), and F5 (the music mode), pass it as a whole, as before.
The reads made to keep track of all that take no time and change nothing of
the time model (`v2r_peek16` in `src/native/rewrite.h`: unlike an untimed
read, they leave the recent places of the accesses as they were). The
translated version (`--patch`, interpreted) keeps the game's own skip.
`valis2_dev --opening-skip whole` does too (the references of the regression
tests are replayed that way); a recording keeps how it was made (option
`opening-skip`, absent: whole).

The heroine's jumps are enhanced by default (`src/valis2/jump.h`,
`gameplay.h`). The game builds a jump from steps of fixed speed in her
action's script: three frames crouching, a rise of 4 dots a frame, a float at
the top, a fall of 4 dots a frame at once; a jump ahead follows a fixed arc,
the speed of a walk is lost as it starts, any other direction held ends it in
a fall, and the sword waits for its end. With the enhanced gameplay, a jump
leaves the ground at the frame of the press; it rises under a gravity, as high
as the game's (76 dots), and falls faster and faster to a limit (5 dots a
frame); letting up go cuts the rise short; the direction held steers her in
the air (and turns her round) without ending the jump, and the speed she had
is kept; a jump ahead goes about as far as the game's (99 dots from a
standstill, 103 with a run-up, against 94). A press a little before landing
jumps at the
landing, a press just after walking off a ledge still jumps, holding up does
not jump again; the sword strikes at any time in the air and there is no
landing pause. Her move in the air is made a few dots at a time against the
map, each way on its own, down a row of 4 dots at a time with her feet tested
at each, so that she lands where the game's fall stops her. In the air she
moves at least a dot up or down every frame, and sideways a dot a frame at
least or not at all: the game redraws both side edges of the screen when it
is pushed straight sideways, or on a slant after a frame that was not (such
an act frame takes the time of two), one edge only when it goes on being
pushed on a slant; its own arc never goes straight sideways, and neither does
hers, so the top of a jump keeps its pace. A frame that scrolls the screen
both ways at once (the heroine at a side and at the top or the bottom of it)
redraws a column and a row and runs late as well: the whole action then goes
at half its pace, in the game itself. While she is in the air, the act's frame
makes its scroll and its objects in no time (`v2r_untimed_begin` in
`src/native/rewrite.h`: the memory accesses of the rewrites take no time,
device registers and waits keep theirs), so her jumps and falls never slow
down; on the ground the game keeps its own pace.

The game has two sets of the heroine's scripts for the scenes with a gravity
(files 11 and 12, `MOV `, loaded at `$0ACAD6`). With the first, her jump held
rises 76 dots. The second is loaded by an item of act 2 and by every scene
from act 3 on: its jump held rises 128 dots (a first move of 8 dots, then 4 a
frame, with the push of 112 dots its command 48 adds) and goes 4 dots a frame
sideways; its jump ahead rises 132 dots and goes 127 ahead before it falls.
The places to reach from then on are made for that jump (in act 2, a shaft of
ledges 72 to 88 dots above one another). As each enhanced jump starts, the
script of the game's jump on the spot is read in no time and its height
worked out as the game would move it (`v2_jump_script_height`: the speeds and
directions of its commands, the rise it pushes, its actions of duration).
Nearer 76, the jump is the one above; nearer 128, it is a high one, its speeds
scaled so that it rises 128 dots (8 dots a frame as it starts, as the game's
first move: the screen scrolls 8 dots a frame at most), goes 4 dots a frame
sideways (back to its starting height 244 dots ahead from a standstill, 256
with a run-up, against about 259 for the game's) and is steered as quickly.
The log tells the height each time it changes (`gameplay: the game's jump
held rises N dots`). The shape of a jump under way is kept in the states of
the game (the gameplay's part in its version 4; a part in version 3 takes a
jump under way up as a low one).

The enhanced gameplay changes the enemies as ground too (`gameplay.h`,
`src/valis2/collisions.c`). In the game every object is solid as it is made,
the enemies too, and what is left of one killed (an explosion, still solid)
appears where it stood: the heroine, walking into it as she strikes, counts as
above it (it is lower than she is) and is pushed 4 dots up and 4 back a frame,
and each frame she is pushed takes two. With the enhanced gameplay, what is
left of an enemy is no ground any more, and a live enemy carries her only when
she comes down onto it in the air (her feet at most 8 dots into its top), then
as long as she stands on it, lifted as the game lifts her and never pushed
sideways; any other touch leaves her where she is (it still hurts her, unless
her sword hits first). The platforms the game marks as such (flag A8) stay as
they are; its blocks (flag B4) are walls, below.

And the view (`src/valis2/camera.h`). The game scrolls the screen when the
heroine comes within a margin of the edges of its 256x192 dots of playfield:
she sees 64 dots ahead of her as she walks either way and 32 below her feet,
and a jump ahead lands out of sight. With the enhanced gameplay the margins
follow the way she goes: 135 dots in sight ahead of her, 64 below her feet on
the ground and 96 while she falls more than a block below where she left the
ground. A margin that goes away from her changes at once; one that comes
towards her slides (4 dots a frame across, only while she goes the way she
looks; 3 down), the screen following by the slide and her move together,
never more than 8 dots a frame on an axis (the scroll draws a column or a row
of cells of 8 dots a frame). A frame in which the screen follows a slide is
made in no time, as in the air. The scenes that scroll on their own keep the
game's margins.

And the flying enemies (`src/valis2/flight.h`). The game moves an enemy by
hops: every few frames (2 to 5 for most flyers) it adds its direction's step
times its speed, up to 8 dots on an axis, and its script turns it square or
back every few hops (the zigzags of act 2, the rectangles of act 4); a
diagonal goes 1.41 times as fast as an axis; some flyers aim at the heroine
as fast as she walks (act 1) or twice as fast (act 6), and the swoopers of act
6 take whatever speed the object before them in their slot had (0, 11 or 23
dots a frame). With the enhanced gameplay their scripts run as the game has
them (actions, durations, aims, shots), but each hop is spread over the frames
of its period, the velocity closes a fifth of its gap to the script's each
frame (a turn takes about ten frames), a diagonal goes as fast as an axis, the
swoopers fly at one speed (4: 5.7 dots a frame along their diagonals), and a
pursuer goes 3 dots a frame at most and turns by one of the 32 directions at
most a frame. Zigzags whose legs cancel out drift as they did, but the paths
that go diagonally on the whole are slower, by up to 29 %. The bosses, and the
enemies that walk, fall or barely move, keep their hops.

And how the enemies come into sight (`src/valis2/appear.h`). The game makes an
enemy where the map has it as soon as its block comes to an edge of the
screen (`map_objects.c`: a column past each side, a row above and below, the
corners): out of sight at the right and below, but an enemy 32 dots tall shows
up to half of itself at once at the top. It removes an enemy as soon as it
leaves the screen by a few dots and forgets it, so that the next look at its
place makes it again, often in sight (some come and go in a loop at the top of
the screen). With the enhanced gameplay, in the scenes without a boss: where
the view follows the heroine (it shows less above her than the game's), the
scanners look two rows further up and one column further left, for the
enemies only, which are then made out of sight; an enemy made from the map is
kept 64 dots past the game's limits (96 above), and as long as some of it is
in sight, out of sight there taking no sprites and nothing tested against it;
an enemy that comes into sight without coming in from an edge (made in sight,
or put there by its script, as the swoopers of act 6) fades in over 12 frames
of the act, its sprites blended by the program's display with what is behind
them (`src/video/sprite_alpha.h`: the machine has no such thing); it is hit
and hurts as the game has it. The flyers slow down as they come into sight (a
third of their speed at first, theirs again over 20 frames), and the darts of
act 6 (16 dots a frame, straight ahead) come in at 4 dots a frame up to 20
frames after they show. The scenes that scroll on their own keep the game's
scanners (looking further there would make enemies the game never makes).

And the pace of the fights. The game slows down when a frame of the act asks
more of the machine than a frame of the display: the frame then runs late and
the action goes on at half its pace or less. The bosses do it most (their
parts and their shots: about 4,000 to 7,000 cycles each a frame, on top of a
screen that scrolls on its own): measured on the translated code, the boss of
act 2 fights at 40 to 66 % of the pace, the last one at about two thirds. And
each hit the heroine takes draws her health gauge again, segment by segment,
twice: the action stops for 1 or 2 frames in act 1, 6 or 7 in act 6. With the
enhanced gameplay, the frames of the act are made in no time in the scenes of a
boss (from her timers to the objects, the frame of a push too), and the gauge
is drawn again in no time everywhere, as a hit or an item of health changes it
(with the music that follows). What the game does in each frame is unchanged:
the fights go at the pace of the display, so faster than on the machine.

And the walls (`src/valis2/walls.h`). The game moves an enemy's shot straight
through the scenery: only the heroine and the edges of the screen end it.
With the enhanced gameplay an enemy's shot ends as it meets a wall: a solid
quarter of a block of the map, a floor as it comes down onto it, or a block of
act 3 (below); it is then neither drawn nor tested for its last frame. An
enemy's shot is an object an enemy spawns (none of the map's), of one sprite,
that moves and that nothing hurts (immune, or a health of 255): the bullets of
the enemies of every act and the shots of the boss of act 2; not what the
heroine can shoot down (the bosses' bigger missiles), nor her own shots, which
go on through the walls as in the game. Its centre is followed along its way,
a point every 4 dots at most; one made in a wall (its enemy in it, or behind
it) goes on until it has come out of it, and one moved more than 64 dots at
once (by its script) starts its way again there. The blocks of act 3 that the
explosive breaks (objects of flag B4: the rocks across the way and the blocks
of floor) are tested by the game against the heroine as solid objects:
walking onto one of the floors lifts her onto its top row (16 dots above the
walkway drawn in front of it), and each frame she stands on one, or against
one, is followed by a second frame, the action at half its pace or less. With
the enhanced gameplay a block of act 3 is a wall of the map for her (each
point of her box tested against the map, `src/valis2/yuko_scenery.c`) and for
the shots, from its top (from 16 dots lower for the floors, whose top row is
the walkway): she walks over the floors at the walkway's height and stops
against the rocks at their drawn edge, at the pace of any walk; the game no
longer tests her against them as solid objects (their explosion, when the
explosive breaks one, is no wall). The blocks are noted from the objects as
each frame of the act starts. The shots' ways are kept in the states of the
game (the gameplay's part in its version 5; a part in version 4 is read,
without them).

And the strikes (`src/valis2/strikes.h`). The small flyers of act 5 (scenes 13
and 14, types `$32`-`$35`, each turning into the next at the end of its
script) zigzag and fire lasers (type `$51`); they have 15 or 20 points of
health, and the game takes off a hit's strength: a shot's (1 to 5, by weapon
and level), the sword's (1) at each frame it is in one. With the enhanced
gameplay a flyer falls at its third strike: a strike is a stroke of the
heroine's that hits it, a stroke being a press of the attack key for as long
as it is held (the game swings the sword and fires again and again while it
is). The sword and the shots of one stroke count once: a stroke number is
noted from the attack key as her action is chosen (`yuko_stroke`), given to
the objects she spawns (and to their children), and to the entry of the
table of shots each of her shots takes (`shot_take`); each flyer keeps the
strokes that struck it (`collisions.c`: the sword's hit and a shot's), and at
the third its health is spent. Each hit still takes the game's strength off;
the touch of a magic that hurts by touch counts as the last stroke; a flyer
that turns into the next hands it its strikes. Their touch, and that of their
lasers, no longer hurts the heroine as she comes down onto them or stands on
them (her feet at most 8 dots into the top, as an enemy may carry her: above);
from the side or from below it does. The strikes are kept in the states of the
game (the gameplay's part in its version 6; versions 1 to 5 are read, without
them).

The rewritten routines make all of it, only while they run (compared with the
translated code, and in the scenes where she floats, she plays as the game
makes her); the choice applies at once, even during a game. `valis2_dev
--gameplay classic` keeps the game's own play (the references of the
regression tests are replayed that way); a recording keeps the gameplay it was
made with (option `gameplay`).

`valis2_dev` is the same program run by its command line:

```
valis2_dev [--rom DIR] [--patch FILE] [--lang CODE] [--lang-dir DIR] [--subtitles CODE]
           [--original-loading] [--fast-disk] [--gameplay enhanced|classic]
           [--opening-skip parts|whole] [--no-sound] [--volume N]
           [--skip-opening] [--stage N] [--dev-menu] [--full-equipment] [--music-mode]
           [--title-music] [--interpreter] [--native-check]
           [--rewrites run|run-check|check|probe|off]
           [--wav FILE] [--font-dir DIR] [--cgrom FILE] [--ram MB] [--save-dir DIR]
           [--no-image-save] [--state-out FILE] [--state-in FILE]
           [--save-slot FRAME:FILE] [--load-slot FRAME:FILE]
           [--trace FILE] [--no-trace] [--log FILE] [--log-level LEVEL]
           [--fullscreen] [--no-vsync] [--record FILE] [--replay FILE] [--frames N]
           [--no-window] [--press FRAME:CODE[:N]] [--capture FRAME:FILE]
           [--capture-every N:PREFIX] [--screenshot FILE] [--raw-screenshot FILE]
           [--dump-ram FILE] [--dump-memory START:LENGTH:FILE] [--layers LIST] [--menu]
```

A game starts at once with these options (with `--menu`, the start menu
first, the options staying those of every game started from it); the menu
opens over it as in `valis2`, and nothing chosen there is kept. The rest of
this section describes the options.

The disk images are found next to the executable, then like the other tools
find them (or given with `--rom`). Neither the IPL ROM nor Human68k is run: the boot program named by
`TITLE.SYS` (VBOOT.X) is loaded the way Human68k starts a program, and every
later program is loaded by the DOS `_EXEC` call from the virtual floppy
drives. The game runs with two drives; disk changes are made automatically.

With `--original-loading`, disk accesses take time (1 ms per command and 37 ms
per sector), because the game uses its loading times as delays, the opening
most of all; `--fast-disk` then makes them instant. Without it (the default)
the game loads instantly, as described above; a recording keeps which way it
was made (option `loading`). `--patch FILE` applies an IPS patch to disk 1 in memory,
such as the English translation of the game (made for the headerless XDF
layout; a DIM image is patched correctly as it is). The image file is never
modified, and a patched game keeps its saves in `save/patch-CRC` and its
execution trace in `valis2_trace_patch-CRC.tsv`.

The game has development features of its own, which the following options
reach without the keys they need (the system software holds those keys for the
game at the right moment, after checking the game's code; both the original and
the translated versions are supported):

| Option | Game feature |
|---|---|
| `--skip-opening` | RETURN (or joystick trigger B) held as the opening program starts: the opening is skipped |
| `--music-mode` | F5 held as the opening program starts: the music mode (`MMODE`) instead of the game |
| `--dev-menu` | SHIFT and W held as the main program starts: its developer menu (`STAGENO` 1 to 6 starts an act with a matching equipment, `GAME-SKIP` skips the action phases, `VISUAL-SKIP` the cutscenes, `MUTEKI` makes the heroine invincible; trigger A changes a line, trigger B moves on) |
| `--stage N` | the stage number the main program reads on its command line: 1 to 9 and 13 to 16 (acts 1 to 6 begin at stages 1, 4, 7, 9, 13 and 16; the other stages need a program that only the stage before them loads) |
| `--full-equipment` | SHIFT and W held while the game shows its window of a new game ("start", "continue", the program holding them as the game notes that phase): every weapon, suit and magic, invincibility |

A new game of the menu chooses the act and the full equipment as its cheats.
The game's other developer keys, SHIFT+H+Y (the heroine's health refilled) and
SHIFT+M+C (the scene under way ended, a part of an act), are given by the menu
over a game that has its cheats (`valis2_dev`: over the game of its command
line too); no key of the keyboard gives them. The game's own developer menu is
left to `--dev-menu`.

The game's programs run as native code when the build has it (see
[Native code](#native-code)). `--interpreter` runs them on the interpreter
instead; both follow exactly the same course (a recording made one way replays
the other way with the same state hashes). `--native-check` runs every stretch
of native code, then the same instructions on the interpreter from the same
state (the device accesses replayed, not repeated), compares registers, cycle
count, memory writes and device accesses, keeps the interpreter's result and
logs the first differences: a test of the translation, a few times slower.
With native code the rewritten routines run in place of their translated code
(`--rewrites run`, the default; see [Rewritten routines](#rewritten-routines));
`--rewrites run-check` compares each one with it first; `--rewrites check`
keeps the translated code running and only compares them (the game then runs
to the cycle as translated, which the older recordings need); `--rewrites
probe` compares besides those not called yet, from states of the game
(slower); `--rewrites off` neither runs nor compares them (nor does
`--native-check`). Without native code (`--interpreter`, a build without the
disk images, the patched game) the translated code runs.

`--record FILE` together with `--replay FILE` replays the inputs of a
recording and records them again with the state hashes of this session: a
reference for another way of running the game (the rewrites running, say).

The character ROM image comes from `--cgrom FILE`, else from `CGROM.DAT` in
the disk image directory or next to the executable, else from the BDF fonts of
`--font-dir DIR`, of a `fonts` or `bdf` directory next to the executable, or of
`third_party/bdf` found above it. The log names the source used.

The sound goes to the default audio output device; `--volume N` sets its
level (0 to 100) and `--no-sound` turns it off. `--wav FILE` records it to a
WAV file (62500 Hz, 16-bit stereo), with or without a window.

What is emulated at this stage: the 68000 when the code is interpreted (every
instruction, exceptions, interrupts, execution times of the MC68000 manual,
which the native code reproduces), main memory (2 MiB by
default), the graphic and text VRAM access modes, the MFP (interrupt controller
and timers), the raster timing that drives V-DISP and the raster interrupt (line
length from the CRTC registers and the dot clocks: 55.46 frames per second in
the game's modes), the keyboard and the two joystick ports, the sound and the
video output.

The sound:

- the YM2151 (OPM) at 4 MHz: its timers and interrupt in the machine, its
  synthesis by the ymfm library, one stereo sample every 16 µs;
- the MSM6258 ADPCM voice: sample clock of 8 or 4 MHz divided by 1024, 768 or
  512 (3.9 to 15.6 kHz), 12-bit decoding, outputs switched by the PPI;
- DMAC channel 3, which feeds the voice one byte every two samples from
  memory, in single, continued, array-chained or link-chained blocks, with its
  registers kept up to date and its end and error interrupts;
- the IOCS ADPCM calls (`_ADPCMOUT`, `_ADPCMAOT`, `_ADPCMLOT`, `_ADPCMSNS`,
  `_ADPCMMOD`; recording is not emulated);
- every register write and every ADPCM sample taking effect at the CPU cycle
  it happens at, mixed at 62500 Hz: OPM and voice at equal levels, the voice
  through a 6 kHz low-pass filter, a 10 Hz high-pass filter on the output.

The video output:

- the visible area and resolution set by the CRTC (in 31 kHz modes of 256
  lines every line is shown twice; the picture keeps the logical resolution,
  512x256 or 256x256 for this game, and is shown at 4:3);
- the text layer (TVRAM, 4 planes, scrolling), the graphic layer (16, 256 or
  65536 colours, page order and enables, scrolling per page), 128 sprites of
  16x16 dots (32 per line at most) and two BG planes of 8x8 or 16x16 tiles;
- the layer priorities and enables of the video controller, colour 0 being
  transparent in every layer, graphic colour 0 showing where nothing is opaque;
- beside the machine, which has no such thing, an opacity per sprite given by
  the program (`src/video/sprite_alpha.h`, the enhanced gameplay's fade in of
  the enemies), the sprite's dots blended with the first opaque layer behind
  them while the sprite still holds the words it was given with;
- every raster line drawn at the end of that line, so that changes made during
  the frame show where they are made.

Other registers keep the values written to them.

Outputs, next to the executable unless given on the command line:

| File | Contents |
|---|---|
| `valis2.log` (`valis2_dev.log`) | the session: programs loaded, DOS calls, first use of each IOCS call, anything not handled, statistics, every I/O register accessed |
| `valis2_trace.tsv` | `valis2_dev` only: instructions the interpreter executed, one per line (`MODULE<TAB>ADDRESS`), numbered as in the `valis2_disasm` listings; accumulated over sessions (with native code, it shows what still ran interpreted) |
| `save/diskN.sectors` | `valis2_dev`: sectors the game wrote to disk N (its saves); the image files are never modified |
| `save/settings.dat` | `valis2` only: the program's settings (the keys and buttons of Yuko's actions among them), and the choices of the last new game |
| `save/games/NNNN/` | `valis2` only: a game of its menu, its `game.txt`, its `diskN.sectors`, its `state.dat` (the state it is taken up again from), its `thumbnail.bmp`, its savestates (`savestateN.dat`, `.bmp`, `.txt`, slots 1 to 5) |

The keyboard and the gamepads are no longer the X68000's keyboard and
joysticks: a few keys and buttons play the game, and the program gives them to
it as the X68000 keys and joystick it reads, by the part of the game under way
(`src/frontend/controls.h`; the rewritten routines note that part, see
`phase.c` above). Every gamepad SDL knows plays (Xbox, PlayStation, Switch
pads and many others, plugged in at any time; a joystick it cannot map is named
in the log); their buttons are named here as on an Xbox pad. By default (the
keys and buttons of Yuko's actions can be changed, see below):

| | Keyboard | Gamepad |
|---|---|---|
| Move | the arrows, or the keypad's 1 to 9 (diagonals) | D-pad or left stick |
| Jump | up (keypad 7 and 9: to a side) | A or LT (up too) |
| Attack | Space or X | B or RT |
| Magic | Z | X or Y |
| Equipment screen | Enter | Start |
| The game's menus (new game, equipment, save, developer menu) | arrows; Space or X choose; Z or Enter go back | D-pad; A or RT choose; B, X, Y or Start go back |
| Music mode: choose a song (held: one every 8 frames after 24), play it | up and down; Enter or Space | D-pad; A, B, X, Y, RT or Start |
| Opening: pass the part under way (the logo, the story, the title screen) | Enter | A or Start |
| Cutscenes: skip them | Enter | B or Start |
| Visual scenes: leave, go on at once | Enter, Space | B or Start, A |
| The program's menu | Esc or Backspace | Back |
| Savestates (a game made with them): load one, save | L, S | LB, RB |
| Fullscreen | F11 or Alt+Enter | |
| As fast as possible (held) | Tab | |

The letters follow the host keyboard layout (Z and X are where they are
printed, on AZERTY or QWERTZ keyboards as well). A key or button held as the
part of the game changes, or as the menu closes, gives nothing until let go
(Enter opens the equipment screen, where it also leaves it); the directions
always go through. The game's own pause (Esc), its 15/31 kHz switch (HELP: the
game keeps its 31 kHz modes), the music mode key of the opening (F5, the menu
has the music mode) and its developer keys (the menu has their functions) are
no longer reachable.

Yuko's seven actions (jump, down, left, right, attack, magic, the equipment
screen) take two keys and two gamepad buttons each, chosen in Settings >
Controls, from the start menu or over a game, at any time
(`src/frontend/bindings.h`, the page drawn by `menu.c`); they are kept in
`save/settings.dat` with the volume and the display, the same for every game.
A cell is chosen with the arrows, then Enter or A waits for a key (a key cell)
or a button (a button cell), Esc or Back keeping what it had; Del or Y empties
it; "Reset to defaults" brings back the table above after a question. The keys
are kept by their place on the keyboard (scan codes) and shown by the name the
host layout gives them; an action left at its defaults takes X and Z where the
layout prints them. A key or button given to an action leaves the one that had
it, the menu telling which; Esc, the Windows keys, Back, Guide and the D-pad
cannot be taken. The keypad's 1, 3, 5, 7 and 9 keep their diagonals while no
action takes them, and the D-pad and the left stick always move Yuko. A key of
the program (Backspace, Tab, F11, L, S) or a shoulder button (LB, RB) given to
an action loses its use, the menu telling it; Esc always opens the menu and
Alt+Enter always switches the display. The keys are given to the game where
the defaults were (`src/frontend/keymap.h`, `controls.h`): an action's key
gives what its default gave, so the game's windows (new game, equipment
screen, save, developer menu) and the music mode follow them on the keyboard,
the attack's keys choosing, those of magic and of the equipment screen going
back. On the gamepad, those windows keep their buttons (the D-pad, A or RT to
choose, B, X, Y or Start to go back), and the opening, the cutscenes and the
visual scenes keep Enter, Space and their buttons; the program's menu keeps
its keys. With the defaults, the game is given exactly what it was given
before the bindings (a test compares every key alone, the game's keys held
together, every set of gamepad buttons and directions, held back or not, in
every part of the game, on QWERTY, AZERTY and QWERTZ layouts). Recordings hold the X68000 keys given to
the game: the bindings change nothing in a replay, and nothing in a state.

The title bar of `valis2_dev` shows the running program,
the frame number, the frame rate and the speed; its `--press` still gives
X68000 keys by scan code.

`--record FILE` writes the inputs of a session (keys and joysticks, with the
frame they change at) and `--replay FILE` plays them back: the emulation being
deterministic, the replay follows the same course, given the same disk images
and options. A recording also holds a hash of the machine state (main memory,
CPU registers and cycle count) every 64 frames; a replay compares them and logs
the first frame where it left the recorded course, which turns a recording
into a regression test (without a window, the exit code is then 3). Recordings
are text files: an input script can also be written by hand or by a program.
`--no-window --frames N` runs N frames without a window (a replay alone runs to
its end), `--press FRAME:CODE[:N]` presses a key (X68000 scan code,
hexadecimal) at a given frame, for N frames, `--capture FRAME:FILE` and
`--capture-every N:PREFIX` save pictures, `--dump-ram FILE` saves the main
memory at the end and `--dump-memory START:LENGTH:FILE` a range of main memory,
graphic VRAM (`C00000`, one word per pixel position), text VRAM, palettes
(`E82000`) or sprite memory, for automated runs and diagnosis. `--layers` shows
only some layers (`t` text, `g` graphics, `s` sprites, `b` BG).

## Source layout

| Path | Contents |
|---|---|
| `src/base/` | Platform-independent helpers: logging, CRC-32, SHA-1, UTF-8 file access, PNG writer |
| `src/disk/` | Disk image containers (DIM, XDF), the Human68k FAT file system, the game's disk set |
| `src/formats/` | Game and Human68k file formats: `.A68` packed files, `.X` and `.Z` programs, IPS patches |
| `src/game/` | The game's programs: where each one is stored and how to read it; disk patches |
| `src/input/` | Player input independent of the host: joystick port byte, input recording and replay |
| `src/m68k/` | Motorola 68000 instruction decoder, Motorola-syntax formatter and interpreter; arithmetic and condition codes shared with the native code |
| `src/native/` | Native code runtime: active modules, lookup, comparison with the interpreter; what the generated code is written with; the rewritten routines compared with the translated code or run in its place (on fibers), and what they are written with |
| `src/valis2/` | The game's code rewritten in C, routine by routine, one file per subject; what the tutorial reads of the game (`facts.h`) |
| `src/x68k/` | Names of the X68000 system calls, exception vectors and I/O registers |
| `src/machine/` | The emulated X68000: bus and memory map, video memories, MFP, OPM timers, DMAC, MSM6258 ADPCM voice, raster timing |
| `src/video/` | The video output: text, graphic, sprite and BG layers drawn line by line, priorities, display geometry |
| `src/sound/` | The sound output: OPM synthesis (ymfm behind a C interface) and ADPCM voice, mixed from the machine's timed sound events |
| `src/font/` | The character ROM image: BDF font reader, ROM layout, Shift-JIS codes |
| `src/lang/` | Languages: the language files, Shift-JIS and UTF-8 conversions (a table of JIS X 0208 kept in the sources), the texts of the main program, the scripts of the scenes, the texts of the ending and the pictures a language replaces, the codes given to characters the game's set lacks |
| `src/hle/` | The system software in C: IOCS and DOS calls, processes and memory, virtual floppy drives, boot, start options of the game's programs, execution trace |
| `src/frontend/` | Host layer: entry point (the program with its window, its games, its menu), window, audio output, keyboard, gamepads, raw video memory view; the menu, the tutorial, the settings, the games and their savestates kept, and the controls given to the game by phase (no SDL call) |
| `tools/extract/` | The disk image extractor |
| `tools/disasm/` | The program analyser and source generator, coverage of the analysis by execution traces |
| `tools/reasm/` | The program rebuilder |
| `tools/recomp/` | The recompiler: functions, C code of each instruction, tables, test corpus |
| `tools/lang/` | The language files tool: the packed files of the English translation patch, the writing of the languages (texts, scripts, ending, pictures, each read back); the generator of the Shift-JIS table |
| `tools/common/` | Shared by the tools: running another program |
| `tests/` | Unit tests; `tests/cpu/` holds the sources of the 68000 test programs |
| `cmake/` | The making of the folder ready to play, and its README |
| `recomplauncher.json` | How RecompLauncher sets the game up, copied into the folder ready to play |
| `third_party/` | Locally provided third-party packages (not versioned) |

The third-party components and their licences are listed in
[README.md](README.md#credits).
