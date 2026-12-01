# Instruction corpus of the native code test, translated by valis2_recomp (no game data).
set(V2_CORPUS "${CMAKE_CURRENT_BINARY_DIR}/native_corpus.c")
add_custom_command(
    OUTPUT "${V2_CORPUS}"
    COMMAND valis2_recomp --corpus "${V2_CORPUS}" --count 4000
    DEPENDS valis2_recomp
    COMMENT "Writing the instruction corpus of the native code test"
    VERBATIM)

add_executable(valis2_tests
    test_main.c
    test_app.c
    test_base.c
    test_cpu.c
    test_disk.c
    test_font.c
    test_formats.c
    test_hle.c
    test_input.c
    test_keymap.c
    test_lang.c
    test_m68k.c
    test_machine.c
    test_native.c
    test_rewrite.c
    test_sound.c
    test_valis2.c
    test_video.c
    test_x68k.c
    "${PROJECT_SOURCE_DIR}/tools/lang/hlzd.c"
    "${V2_CORPUS}")
# The packed files of the translation patch are read by a tool (tools/lang).
target_include_directories(valis2_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools")
target_link_libraries(valis2_tests PRIVATE v2_app v2_hle v2_video v2_sound v2_font v2_input v2_keymap
    v2_valis2 v2_lang v2_native v2_machine v2_disk v2_formats v2_m68k v2_x68k v2_base v2_options)

add_test(NAME unit_tests COMMAND valis2_tests WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
