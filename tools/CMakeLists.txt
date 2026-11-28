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
