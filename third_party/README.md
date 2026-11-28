# Third-party packages

Third-party packages are not stored in the repository. Place them in this
directory before configuring the build.

| Directory | Package | Used for |
|---|---|---|
| `SDL3-3.4.20/` | SDL3 3.4.20 development package for Visual Studio (`SDL3-devel-3.4.20-VC.zip`, from the SDL releases page) | Window, rendering, input and audio on Windows |
| `vbcc/` | vbcc binary distribution for Windows x64, with vasm 1.9a (`bin/vasmm68k_mot.exe`, Motorola syntax) | Development only: `valis2_reasm` assembles the generated sources with it. Neither built into nor shipped with the game |
| `bdf/` | Shinonome bitmap fonts, BDF files (public domain); `shnmk16.bdf` (JIS X 0208, 16x16) and `shnm8x16r.bdf` (JIS X 0201, 8x16) are the ones used | Read by `valis2` at start-up to build the character ROM image (the game's texts). Any other set of 16-dot BDF fonts works too |
| `ymfm/` | ymfm, Yamaha FM sound cores by Aaron Giles (BSD 3-clause), a clone of its GitHub repository (`src/ymfm_opm.cpp` and the headers of `src/` are used) | YM2151 (OPM) synthesis, built into `valis2` as the `v2_ymfm` library and reached through `src/sound/opm_ymfm.h`. Its `LICENSE` file goes with any binary distribution |

The expected SDL3 layout is the one of the official archive:

```
third_party/SDL3-3.4.20/
    cmake/SDL3Config.cmake
    include/SDL3/*.h
    lib/x64/SDL3.lib
    lib/x64/SDL3.dll
```

Another location can be given with `-DV2_SDL3_DIR=<path>`. On other platforms,
an SDL3 installation found by CMake is used instead.

The ymfm sources are expected as `third_party/ymfm/src/ymfm_opm.cpp` (and the
other files of that directory); `-DV2_YMFM_DIR=<path>` gives another location.
They are compiled as they come, with their warnings silenced, and need a C++14
compiler.

The fonts are read at run time, not at build time: `valis2` looks for a `fonts`
or `bdf` directory next to the executable, then for `third_party/bdf` above it
(`--font-dir` gives another location). Among the BDF files there it keeps the
regular (neither bold nor slanted) 16-dot fonts: one JIS X 0208 font for the
full-width characters, one JIS X 0201 font for the half-width ones, and an
ISO 8859-1 font for the ASCII characters still missing.

vasm is only needed to run `valis2_reasm`, which looks for
`third_party/vbcc/bin/vasmm68k_mot.exe` (`vasmm68k_mot` outside Windows), then
for that name in the PATH; `--vasm FILE` gives another location. The build
itself does not use it.
