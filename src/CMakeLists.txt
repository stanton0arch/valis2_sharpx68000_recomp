configure_file(base/version.h.in "${PROJECT_BINARY_DIR}/generated/v2_version.h" @ONLY)

# Platform-independent building blocks (logging, hashing, file access).
add_library(v2_base STATIC
    base/crc32.c
    base/fs.c
    base/log.c
    base/png.c
    base/sha1.c)
target_include_directories(v2_base PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${PROJECT_BINARY_DIR}/generated")
target_link_libraries(v2_base PRIVATE v2_options)

# Disk image containers and the Human68k file system.
add_library(v2_disk STATIC
    disk/disk_image.c
    disk/disk_set.c
    disk/human_fat.c)
target_link_libraries(v2_disk PUBLIC v2_base PRIVATE v2_options)

# File formats of the game and of Human68k (packed files, programs).
add_library(v2_formats STATIC
    formats/a68.c
    formats/human_exe.c
    formats/ips.c)
target_link_libraries(v2_formats PUBLIC v2_base PRIVATE v2_options)

# The game's programs: where they are stored and how to read them; disk patches.
add_library(v2_game STATIC
    game/patch.c
    game/programs.c)
target_link_libraries(v2_game PUBLIC v2_disk v2_formats v2_base PRIVATE v2_options)

# Motorola 68000 instruction decoder, formatter and interpreter.
add_library(v2_m68k STATIC
    m68k/m68k_cpu.c
    m68k/m68k_decode.c
    m68k/m68k_format.c)
target_link_libraries(v2_m68k PUBLIC v2_base PRIVATE v2_options)

# Names of the X68000 system services, vectors and I/O registers.
add_library(v2_x68k STATIC
    x68k/x68k_names.c)
target_link_libraries(v2_x68k PUBLIC v2_base PRIVATE v2_options)

# The emulated X68000: bus, memories, I/O registers, MFP, raster timing.
add_library(v2_machine STATIC
    machine/machine.c
    machine/mfp.c)
target_link_libraries(v2_machine PUBLIC v2_m68k v2_x68k v2_base PRIVATE v2_options)

# Character ROM image: BDF font reader, ROM layout, Shift-JIS codes.
add_library(v2_font STATIC
    font/bdf.c
    font/cgrom.c)
target_link_libraries(v2_font PUBLIC v2_base PRIVATE v2_options)

# Video output: text, graphic, sprite and BG layers drawn line by line.
add_library(v2_video STATIC
    video/video.c)
target_link_libraries(v2_video PUBLIC v2_machine v2_base PRIVATE v2_options)

# System software reimplemented in C: IOCS, Human68k DOS, floppy drives, boot, trace.
add_library(v2_hle STATIC
    hle/dos.c
    hle/fdd.c
    hle/hle.c
    hle/iocs.c
    hle/trace.c)
target_link_libraries(v2_hle PUBLIC v2_machine v2_game v2_disk v2_formats v2_font v2_x68k v2_base
    PRIVATE v2_options)

# Player input independent of the host: joystick port byte, recording and replay.
add_library(v2_input STATIC
    input/input.c)
target_link_libraries(v2_input PUBLIC v2_base PRIVATE v2_options)

# Main executable.
add_executable(valis2
    frontend/main.c
    frontend/display.c
    frontend/gamepad.c
    frontend/keymap.c
    frontend/preview.c)
target_link_libraries(valis2 PRIVATE v2_hle v2_video v2_font v2_game v2_input v2_machine v2_base
    v2_options SDL3::SDL3)
if(WIN32 AND NOT V2_CONSOLE)
    set_target_properties(valis2 PROPERTIES WIN32_EXECUTABLE ON)
endif()

# Copy the runtime libraries (SDL3.dll) next to the executable.
if(WIN32)
    add_custom_command(TARGET valis2 POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                $<TARGET_RUNTIME_DLLS:valis2> $<TARGET_FILE_DIR:valis2>
        COMMAND_EXPAND_LISTS
        VERBATIM)
endif()
