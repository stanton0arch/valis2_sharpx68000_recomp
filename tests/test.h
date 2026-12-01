/*
 * Minimal unit test support: CHECK() records a failure and carries on.
 */
#ifndef V2_TESTS_TEST_H
#define V2_TESTS_TEST_H

#include <string.h>

extern int g_test_checks;
extern int g_test_failures;

void test_fail(const char *file, int line, const char *expression);

#define CHECK(expression)                                                                          \
    do {                                                                                           \
        ++g_test_checks;                                                                           \
        if (!(expression)) {                                                                       \
            test_fail(__FILE__, __LINE__, #expression);                                            \
        }                                                                                          \
    } while (0)

#define CHECK_STR(actual, expected) CHECK(strcmp((actual), (expected)) == 0)

void test_base(void);
void test_disk(void);
void test_formats(void);
void test_m68k(void);
void test_x68k(void);
void test_cpu(void);
void test_machine(void);
void test_video(void);
void test_font(void);
void test_input(void);
void test_keymap(void);
void test_sound(void);
void test_hle(void);
void test_native(void);
void test_rewrite(void);
void test_valis2(void);
void test_lang(void);
void test_app(void);

#endif
