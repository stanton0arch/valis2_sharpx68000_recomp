# Third-party packages

Third-party packages are not stored in the repository. Place them in this
directory before configuring the build.

| Directory | Package | Used for |
|---|---|---|
| `SDL3-3.4.20/` | SDL3 3.4.20 development package for Visual Studio (`SDL3-devel-3.4.20-VC.zip`, from the SDL releases page) | Window, rendering, input and audio on Windows |
| `vbcc/` | vbcc binary distribution for Windows x64, with vasm 1.9a (`bin/vasmm68k_mot.exe`, Motorola syntax) | Development only: `valis2_reasm` assembles the generated sources with it. Neither built into nor shipped with the game |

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

vasm is only needed to run `valis2_reasm`, which looks for
`third_party/vbcc/bin/vasmm68k_mot.exe` (`vasmm68k_mot` outside Windows), then
for that name in the PATH; `--vasm FILE` gives another location. The build
itself does not use it.
