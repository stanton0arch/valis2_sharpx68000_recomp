add_executable(valis2_tests
    test_main.c
    test_base.c
    test_cpu.c
    test_disk.c
    test_font.c
    test_formats.c
    test_hle.c
    test_input.c
    test_keymap.c
    test_m68k.c
    test_machine.c
    test_sound.c
    test_video.c
    test_x68k.c)
target_link_libraries(valis2_tests PRIVATE v2_hle v2_video v2_sound v2_font v2_input v2_keymap v2_machine
    v2_disk v2_formats v2_m68k v2_x68k v2_base v2_options)

add_test(NAME unit_tests COMMAND valis2_tests WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
