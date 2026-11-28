/*
 * Host keyboard to X68000 keys: letters by the host layout, the rest by
 * position. The layouts are given as the key codes SDL reports for them.
 */
#include "frontend/keymap.h"
#include "test.h"

enum {
    X68_A = 0x1E,
    X68_C = 0x2C,
    X68_M = 0x30,
    X68_Q = 0x11,
    X68_W = 0x12,
    X68_Y = 0x16,
    X68_Z = 0x2A,
    X68_1 = 0x02,
    X68_COMMA = 0x31,
    X68_SEMICOLON = 0x27,
    X68_SHIFT = 0x70,
    X68_KEYPAD_8 = 0x44
};

static void test_qwerty(void)
{
    CHECK(v2_keymap_key(SDL_SCANCODE_A, SDLK_A) == X68_A);
    CHECK(v2_keymap_key(SDL_SCANCODE_M, SDLK_M) == X68_M);
    CHECK(v2_keymap_key(SDL_SCANCODE_C, SDLK_C) == X68_C);
    CHECK(v2_keymap_key(SDL_SCANCODE_SEMICOLON, SDLK_SEMICOLON) == X68_SEMICOLON);
    CHECK(v2_keymap_key(SDL_SCANCODE_COMMA, SDLK_COMMA) == X68_COMMA);
    CHECK(v2_keymap_key(SDL_SCANCODE_1, SDLK_1) == X68_1);
    for (int scancode = SDL_SCANCODE_A; scancode <= SDL_SCANCODE_Z; ++scancode) {
        const SDL_Keycode key = SDLK_A + (SDL_Keycode)(scancode - SDL_SCANCODE_A);

        CHECK(v2_keymap_key((SDL_Scancode)scancode, key) ==
              v2_keymap_scancode((SDL_Scancode)scancode));
    }
}

static void test_azerty(void)
{
    /* Letters where they are printed: A, Z, Q, W and M move. */
    CHECK(v2_keymap_key(SDL_SCANCODE_Q, SDLK_A) == X68_A);
    CHECK(v2_keymap_key(SDL_SCANCODE_A, SDLK_Q) == X68_Q);
    CHECK(v2_keymap_key(SDL_SCANCODE_W, SDLK_Z) == X68_Z);
    CHECK(v2_keymap_key(SDL_SCANCODE_Z, SDLK_W) == X68_W);
    CHECK(v2_keymap_key(SDL_SCANCODE_SEMICOLON, SDLK_M) == X68_M);
    CHECK(v2_keymap_key(SDL_SCANCODE_C, SDLK_C) == X68_C);
    /* The comma key stands where QWERTY has M: not a second M. */
    CHECK(v2_keymap_key(SDL_SCANCODE_M, SDLK_COMMA) == 0);
    /* Other keys by position: the digits row gives & é " ' ... without Shift. */
    CHECK(v2_keymap_key(SDL_SCANCODE_1, SDLK_AMPERSAND) == X68_1);
    CHECK(v2_keymap_key(SDL_SCANCODE_COMMA, SDLK_SEMICOLON) == X68_COMMA);
}

static void test_qwertz_and_others(void)
{
    CHECK(v2_keymap_key(SDL_SCANCODE_Y, SDLK_Z) == X68_Z);
    CHECK(v2_keymap_key(SDL_SCANCODE_Z, SDLK_Y) == X68_Y);
    /* Unknown key code: the position decides, letter places included. */
    CHECK(v2_keymap_key(SDL_SCANCODE_M, SDLK_UNKNOWN) == X68_M);
    CHECK(v2_keymap_key(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT) == X68_SHIFT);
    CHECK(v2_keymap_key(SDL_SCANCODE_RSHIFT, SDLK_RSHIFT) == X68_SHIFT);
    CHECK(v2_keymap_key(SDL_SCANCODE_UP, SDLK_UP) == X68_KEYPAD_8);
    CHECK(v2_keymap_key(SDL_SCANCODE_F11, SDLK_F11) == 0);
}

void test_keymap(void)
{
    test_qwerty();
    test_azerty();
    test_qwertz_and_others();
}
