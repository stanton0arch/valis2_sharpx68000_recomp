/*
 * Unit tests of the platform-independent libraries, and of the keyboard mapping
 * (SDL types only). They build their inputs in memory and need no game data.
 */
#include <stdio.h>

#include "test.h"

int g_test_checks;
int g_test_failures;

void test_fail(const char *file, int line, const char *expression)
{
    fprintf(stderr, "%s:%d: check failed: %s\n", file, line, expression);
    ++g_test_failures;
}

int main(void)
{
    test_base();
    test_disk();
    test_formats();
    test_m68k();
    test_x68k();
    test_cpu();
    test_machine();
    test_video();
    test_font();
    test_input();
    test_keymap();
    test_sound();
    test_hle();
    test_native();
    test_rewrite();
    test_valis2();
    test_lang();
    test_app();
    printf("%d checks, %d failures\n", g_test_checks, g_test_failures);
    return g_test_failures == 0 ? 0 : 1;
}
