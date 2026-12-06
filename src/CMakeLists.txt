configure_file(base/version.h.in "${PROJECT_BINARY_DIR}/generated/v2_version.h" @ONLY)

# Platform-independent building blocks (logging, hashing, file access).
add_library(v2_base STATIC
    base/blob.c
    base/bmp.c
    base/crc32.c
    base/fs.c
    base/log.c
    base/png.c
    base/sha1.c
    base/wav.c)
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
    game/programs.c
    game/save.c)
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

# The emulated X68000: bus, memories, I/O registers, MFP, ADPCM voice, raster timing.
add_library(v2_machine STATIC
    machine/machine.c
    machine/mfp.c
    machine/msm6258.c)
target_link_libraries(v2_machine PUBLIC v2_m68k v2_x68k v2_base PRIVATE v2_options)

# Third-party YM2151 core (ymfm, BSD 3-clause), built as it comes.
add_library(v2_ymfm STATIC "${V2_YMFM_DIR}/src/ymfm_opm.cpp")
target_include_directories(v2_ymfm SYSTEM PUBLIC "${V2_YMFM_DIR}/src")
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(v2_ymfm PRIVATE /W0)
else()
    target_compile_options(v2_ymfm PRIVATE -w)
endif()

# Sound output: OPM synthesis (ymfm) and ADPCM voice, mixed from the machine's sound events.
add_library(v2_sound STATIC
    sound/opm_ymfm.cpp
    sound/sound.c)
target_link_libraries(v2_sound PUBLIC v2_machine v2_base PRIVATE v2_ymfm v2_options)
if(UNIX)
    target_link_libraries(v2_sound PRIVATE m)
endif()

# Character ROM image: BDF font reader, ROM layout, Shift-JIS codes.
add_library(v2_font STATIC
    font/bdf.c
    font/cgrom.c)
target_link_libraries(v2_font PUBLIC v2_base PRIVATE v2_options)

# Languages: the language files, Shift-JIS conversions, the texts of the main program and the
# scripts of the scenes that a language replaces.
add_library(v2_lang STATIC
    lang/ending.c
    lang/glyphs.c
    lang/images.c
    lang/lang.c
    lang/lang_file.c
    lang/scripts.c
    lang/sjis.c
    lang/texts.c)
target_link_libraries(v2_lang PUBLIC v2_disk v2_base PRIVATE v2_game v2_formats v2_options)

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

# Native code runtime: active modules, lookup from the run loop, comparison with the interpreter,
# comparison of the routines rewritten in C with the translated code.
add_library(v2_native STATIC
    native/fiber.c
    native/native.c
    native/rewrite.c)
target_link_libraries(v2_native PUBLIC v2_m68k v2_base PRIVATE v2_options)

# The game's code rewritten in C, routine by routine (checked against the translated code).
add_library(v2_valis2 STATIC
    valis2/act_frame.c
    valis2/act_loading.c
    valis2/appear.c
    valis2/boot.c
    valis2/camera.c
    valis2/collisions.c
    valis2/controls.c
    valis2/cutscene.c
    valis2/developer_menu.c
    valis2/display_libraries.c
    valis2/ending.c
    valis2/equipment.c
    valis2/facts.c
    valis2/file_loading.c
    valis2/file_system.c
    valis2/files.c
    valis2/flight.c
    valis2/game_flow.c
    valis2/gameplay.c
    valis2/items.c
    valis2/jump.c
    valis2/lzss.c
    valis2/map_objects.c
    valis2/music_mode.c
    valis2/object_actions.c
    valis2/object_commands.c
    valis2/object_motion.c
    valis2/object_sprites.c
    valis2/objects.c
    valis2/opening.c
    valis2/opening_parts.c
    valis2/overlays.c
    valis2/pages.c
    valis2/palettes.c
    valis2/pcg.c
    valis2/phase.c
    valis2/rectangles.c
    valis2/scenery.c
    valis2/script.c
    valis2/script_commands.c
    valis2/script_engines.c
    valis2/scroll.c
    valis2/sound_calls.c
    valis2/sound_driver.c
    valis2/sound_drivers.c
    valis2/sound_glang.c
    valis2/status_bar.c
    valis2/strikes.c
    valis2/text.c
    valis2/title_music.c
    valis2/visual_act3.c
    valis2/visual_act4.c
    valis2/visual_act5.c
    valis2/visual_player.c
    valis2/walls.c
    valis2/windows.c
    valis2/valis2.c
    valis2/yuko.c
    valis2/yuko_commands.c
    valis2/yuko_death.c
    valis2/yuko_magic.c
    valis2/yuko_scenery.c
    valis2/yuko_state.c)
target_link_libraries(v2_valis2 PUBLIC v2_native v2_lang PRIVATE v2_options)

# Native code of the game's programs, translated at build time from the disk
# images by valis2_recomp (derived from the game's code: never distributed).
# Without the images the executable has no native code and interprets the game.
file(GLOB V2_DISK_IMAGES "${V2_ROM_DIR}/*.dim")
if(V2_NATIVE AND V2_DISK_IMAGES)
    set(V2_NATIVE_DIR "${PROJECT_BINARY_DIR}/native")
    set(V2_NATIVE_CHUNKS 8)
    set(V2_NATIVE_SOURCES "${V2_NATIVE_DIR}/native_modules.c")
    math(EXPR last_chunk "${V2_NATIVE_CHUNKS} - 1")
    foreach(i RANGE 0 ${last_chunk})
        if(i LESS 10)
            list(APPEND V2_NATIVE_SOURCES "${V2_NATIVE_DIR}/native_code_0${i}.c")
        else()
            list(APPEND V2_NATIVE_SOURCES "${V2_NATIVE_DIR}/native_code_${i}.c")
        endif()
    endforeach()
    set(V2_HINTS "${PROJECT_SOURCE_DIR}/tools/disasm/valis2.hints")
    set(trace_args "")
    foreach(trace IN LISTS V2_NATIVE_TRACES)
        list(APPEND trace_args --trace "${trace}")
    endforeach()
    add_custom_command(
        OUTPUT ${V2_NATIVE_SOURCES} "${V2_NATIVE_DIR}/native_code.h"
        COMMAND valis2_recomp --rom "${V2_ROM_DIR}" --hints "${V2_HINTS}" --out "${V2_NATIVE_DIR}"
                --chunks ${V2_NATIVE_CHUNKS} ${trace_args}
        DEPENDS valis2_recomp ${V2_DISK_IMAGES} "${V2_HINTS}" ${V2_NATIVE_TRACES}
        COMMENT "Translating the game's programs into C"
        VERBATIM)
    add_library(v2_native_code STATIC ${V2_NATIVE_SOURCES})
    target_include_directories(v2_native_code PRIVATE "${V2_NATIVE_DIR}")
    message(STATUS "Native code: translated from the disk images in ${V2_ROM_DIR}")
else()
    add_library(v2_native_code STATIC native/no_code.c)
    message(STATUS "Native code: none (no disk images in ${V2_ROM_DIR}, or V2_NATIVE off)")
endif()
target_link_libraries(v2_native_code PUBLIC v2_native PRIVATE v2_options)

# Player input independent of the host: joystick port byte, recording and replay.
add_library(v2_input STATIC
    input/input.c)
target_link_libraries(v2_input PUBLIC v2_base PRIVATE v2_options)

# The program's menu, its settings, its tutorial, the keys and buttons of Yuko's actions, the host's
# controls given to the game by phase, the frames with nothing to see or hear, and the start menu's
# picture made smaller: SDL types only, no SDL call (tested without a display).
add_library(v2_app STATIC
    frontend/artwork.c
    frontend/bindings.c
    frontend/blank.c
    frontend/controls.c
    frontend/games.c
    frontend/menu.c
    frontend/savestates.c
    frontend/settings.c
    frontend/tutorial.c)
target_link_libraries(v2_app PUBLIC v2_input v2_font v2_lang v2_valis2 v2_base SDL3::Headers
    PRIVATE v2_options)

# The keys of the host keyboard the game is played with: SDL types only, no SDL call (tested
# without a display).
add_library(v2_keymap STATIC
    frontend/keymap.c)
target_link_libraries(v2_keymap PUBLIC v2_app v2_base SDL3::Headers PRIVATE v2_options)

# The executables: valis2, the game (its menu, no command line, a windowed program on
# Windows), and valis2_dev, the same with the command line (automated runs, diagnosis: a
# console program).
set(V2_FRONTEND_SOURCES
    frontend/main.c
    frontend/audio.c
    frontend/display.c
    frontend/gamepad.c
    frontend/preview.c)
foreach(target valis2 valis2_dev)
    set(rc_sources "")
    if(WIN32 AND CMAKE_RC_COMPILER)
        # The program's icon and the version information shown in the file's properties.
        set(V2_RC_NAME ${target})
        if(target STREQUAL "valis2")
            set(V2_RC_DESCRIPTION "Valis II (Sharp X68000), native recompilation")
        else()
            set(V2_RC_DESCRIPTION "Valis II (Sharp X68000), native recompilation: developer build")
        endif()
        set(V2_RC_ICON "${PROJECT_SOURCE_DIR}/artwork/icon.ico")
        configure_file(frontend/resources.rc.in "${PROJECT_BINARY_DIR}/generated/${target}.rc" @ONLY)
        set(rc_sources "${PROJECT_BINARY_DIR}/generated/${target}.rc")
        # The resource compiler reads the icon: compile again when it changes.
        set_source_files_properties("${rc_sources}" PROPERTIES OBJECT_DEPENDS "${V2_RC_ICON}")
    endif()
    add_executable(${target} ${V2_FRONTEND_SOURCES} ${rc_sources})
    target_link_libraries(${target} PRIVATE v2_app v2_hle v2_video v2_sound v2_font v2_game
        v2_input v2_keymap v2_valis2 v2_lang v2_native_code v2_native v2_machine v2_base v2_options
        SDL3::SDL3)
    # Copy the runtime libraries (SDL3.dll) next to the executable.
    if(WIN32)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    $<TARGET_RUNTIME_DLLS:${target}> $<TARGET_FILE_DIR:${target}>
            COMMAND_EXPAND_LISTS
            VERBATIM)
    endif()
endforeach()
target_compile_definitions(valis2_dev PRIVATE V2_DEVELOPER=1)
if(WIN32)
    set_target_properties(valis2 PROPERTIES WIN32_EXECUTABLE ON)
endif()
