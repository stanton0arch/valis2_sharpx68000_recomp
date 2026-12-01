/*
 * The keys of the host keyboard the game is played with (frontend/keymap.h):
 * the letters by the host layout, the rest by position. The layouts are
 * given as the key codes SDL reports for them.
 */
#include "frontend/keymap.h"
#include "test.h"

static void test_keys(void)
{
    CHECK(v2_keymap_control(SDL_SCANCODE_UP, SDLK_UP) == V2_HOST_KEYPAD(8));
    CHECK(v2_keymap_control(SDL_SCANCODE_DOWN, SDLK_DOWN) == V2_HOST_KEYPAD(2));
    CHECK(v2_keymap_control(SDL_SCANCODE_LEFT, SDLK_LEFT) == V2_HOST_KEYPAD(4));
    CHECK(v2_keymap_control(SDL_SCANCODE_RIGHT, SDLK_RIGHT) == V2_HOST_KEYPAD(6));
    CHECK(v2_keymap_control(SDL_SCANCODE_KP_8, SDLK_KP_8) == V2_HOST_KEYPAD(8));
    CHECK(v2_keymap_control(SDL_SCANCODE_KP_7, SDLK_KP_7) == V2_HOST_KEYPAD(7));
    CHECK(v2_keymap_control(SDL_SCANCODE_KP_1, SDLK_KP_1) == V2_HOST_KEYPAD(1));
    CHECK(v2_keymap_control(SDL_SCANCODE_KP_5, SDLK_KP_5) == V2_HOST_KEYPAD(5));
    CHECK(v2_keymap_control(SDL_SCANCODE_RETURN, SDLK_RETURN) == V2_HOST_ENTER);
    CHECK(v2_keymap_control(SDL_SCANCODE_KP_ENTER, SDLK_KP_ENTER) == V2_HOST_ENTER);
    CHECK(v2_keymap_control(SDL_SCANCODE_SPACE, SDLK_SPACE) == V2_HOST_SPACE);
    CHECK(v2_keymap_control(SDL_SCANCODE_X, SDLK_X) == V2_HOST_KEY_X);
    CHECK(v2_keymap_control(SDL_SCANCODE_Z, SDLK_Z) == V2_HOST_KEY_Z);
    /* Keys the game is not played with: the program's, the X68000's others, the letters. */
    CHECK(v2_keymap_control(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE) == 0);
    CHECK(v2_keymap_control(SDL_SCANCODE_BACKSPACE, SDLK_BACKSPACE) == 0);
    CHECK(v2_keymap_control(SDL_SCANCODE_TAB, SDLK_TAB) == 0);
    CHECK(v2_keymap_control(SDL_SCANCODE_F1, SDLK_F1) == 0);
    CHECK(v2_keymap_control(SDL_SCANCODE_F5, SDLK_F5) == 0);
    CHECK(v2_keymap_control(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT) == 0);
    CHECK(v2_keymap_control(SDL_SCANCODE_APPLICATION, SDLK_APPLICATION) == 0);
    CHECK(v2_keymap_control(SDL_SCANCODE_W, SDLK_W) == 0);
    CHECK(v2_keymap_control(SDL_SCANCODE_M, SDLK_M) == 0);
}

static void test_layouts(void)
{
    /* AZERTY: Z where QWERTY has W, and W where it has Z. */
    CHECK(v2_keymap_control(SDL_SCANCODE_W, SDLK_Z) == V2_HOST_KEY_Z);
    CHECK(v2_keymap_control(SDL_SCANCODE_Z, SDLK_W) == 0);
    CHECK(v2_keymap_control(SDL_SCANCODE_X, SDLK_X) == V2_HOST_KEY_X);
    /* QWERTZ: Z and Y change places. */
    CHECK(v2_keymap_control(SDL_SCANCODE_Y, SDLK_Z) == V2_HOST_KEY_Z);
    CHECK(v2_keymap_control(SDL_SCANCODE_Z, SDLK_Y) == 0);
    /* Unknown key code: the letter's place decides. */
    CHECK(v2_keymap_control(SDL_SCANCODE_Z, SDLK_UNKNOWN) == V2_HOST_KEY_Z);
    CHECK(v2_keymap_control(SDL_SCANCODE_X, SDLK_UNKNOWN) == V2_HOST_KEY_X);
    CHECK(v2_keymap_control(SDL_SCANCODE_A, SDLK_UNKNOWN) == 0);
    /* The keypad by position, whatever it gives without Num Lock. */
    CHECK(v2_keymap_control(SDL_SCANCODE_KP_9, SDLK_PAGEUP) == V2_HOST_KEYPAD(9));
}

void test_keymap(void)
{
    test_keys();
    test_layouts();
}
