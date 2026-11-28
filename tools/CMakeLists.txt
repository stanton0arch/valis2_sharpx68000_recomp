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

# Program analyser: disassembles the game's 68000 programs, reports what they
# use and writes reassemblable sources of them.
add_executable(valis2_disasm
    disasm/main.c
    disasm/modules.c
    disasm/analyze.c
    disasm/listing.c
    disasm/source.c
    disasm/report.c
    disasm/coverage.c
    extract/sjis.c)
target_include_directories(valis2_disasm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(valis2_disasm PRIVATE v2_game v2_disk v2_formats v2_m68k v2_x68k v2_base
    v2_options)
if(NOT WIN32)
    target_link_libraries(valis2_disasm PRIVATE Iconv::Iconv)
endif()

# Program rebuilder: assembles the sources with vasm and compares the result
# with the original programs.
add_executable(valis2_reasm
    reasm/main.c
    reasm/selftest.c
    common/process.c)
target_include_directories(valis2_reasm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(valis2_reasm PRIVATE v2_game v2_disk v2_formats v2_m68k v2_base v2_options)
