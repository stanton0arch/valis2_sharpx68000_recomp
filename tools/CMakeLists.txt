# Disk image extractor: lists and extracts the game's disk images.
add_executable(valis2_extract
    extract/main.c
    extract/extract.c
    extract/inventory.c
    extract/sjis.c)
target_include_directories(valis2_extract PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(valis2_extract PRIVATE v2_disk v2_formats v2_base v2_options)
if(NOT WIN32)
    # Shift-JIS conversion goes through iconv outside Windows.
    find_package(Iconv REQUIRED)
    target_link_libraries(valis2_extract PRIVATE Iconv::Iconv)
endif()

# Static analysis of the game's 68000 programs, shared by the analyser and the
# recompiler: program loading, control flow, hints, traces, listings.
add_library(v2_analysis STATIC
    disasm/modules.c
    disasm/analyze.c
    disasm/listing.c
    disasm/source.c
    disasm/report.c
    disasm/coverage.c
    extract/sjis.c)
target_include_directories(v2_analysis PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(v2_analysis PUBLIC v2_game v2_disk v2_formats v2_m68k v2_x68k v2_base
    PRIVATE v2_options)
if(NOT WIN32)
    target_link_libraries(v2_analysis PUBLIC Iconv::Iconv)
endif()

# Program analyser: disassembles the game's 68000 programs, reports what they
# use and writes reassemblable sources of them.
add_executable(valis2_disasm disasm/main.c)
target_link_libraries(valis2_disasm PRIVATE v2_analysis v2_options)

# Recompiler: translates the analysed programs into C for the native executable,
# and writes the instruction corpus of the translation's unit test.
add_executable(valis2_recomp
    recomp/main.c
    recomp/emit.c
    recomp/program.c
    recomp/corpus.c)
target_link_libraries(valis2_recomp PRIVATE v2_analysis v2_options)

# Program rebuilder: assembles the sources with vasm and compares the result
# with the original programs.
add_executable(valis2_reasm
    reasm/main.c
    reasm/selftest.c
    common/process.c)
target_include_directories(valis2_reasm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(valis2_reasm PRIVATE v2_game v2_disk v2_formats v2_m68k v2_base v2_options)

# Language files: writes the directories of the game's languages (the original Japanese from
# the disk images, English from the translation patch).
add_executable(valis2_lang
    lang/main.c
    lang/hlzd.c)
target_include_directories(valis2_lang PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(valis2_lang PRIVATE v2_lang v2_game v2_disk v2_formats v2_base v2_options)

# The languages written next to the executable at build time when the disk images are
# present (never distributed: they hold the game's texts and the translators' work).
set(V2_TRANSLATION_PATCH "${PROJECT_SOURCE_DIR}/docs/traduction/Mugen Senshi Valis II Jap-Eng Translation.ips"
    CACHE FILEPATH "English translation patch the English language is written from (IPS)")
file(GLOB V2_LANG_IMAGES "${V2_ROM_DIR}/*.dim")
if(V2_LANG_IMAGES)
    set(V2_LANG_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/lang")
    set(lang_outputs "${V2_LANG_DIR}/README.txt" "${V2_LANG_DIR}/ja/val1.txt"
        "${V2_LANG_DIR}/ja/language.txt")
    set(lang_args --no-pause --log "${PROJECT_BINARY_DIR}/valis2_lang.log" -o "${V2_LANG_DIR}")
    set(lang_depends ${V2_LANG_IMAGES})
    if(EXISTS "${V2_TRANSLATION_PATCH}")
        list(APPEND lang_outputs "${V2_LANG_DIR}/en/val1.txt" "${V2_LANG_DIR}/en/language.txt")
        list(APPEND lang_args --patch "${V2_TRANSLATION_PATCH}")
        list(APPEND lang_depends "${V2_TRANSLATION_PATCH}")
        message(STATUS "Languages: Japanese and English (${V2_TRANSLATION_PATCH})")
    else()
        message(STATUS "Languages: Japanese only (no translation patch at ${V2_TRANSLATION_PATCH})")
    endif()
    add_custom_command(
        OUTPUT ${lang_outputs}
        COMMAND valis2_lang ${lang_args} "${V2_ROM_DIR}"
        DEPENDS valis2_lang ${lang_depends}
        COMMENT "Writing the language files"
        VERBATIM)
    add_custom_target(valis2_languages ALL DEPENDS ${lang_outputs})
endif()