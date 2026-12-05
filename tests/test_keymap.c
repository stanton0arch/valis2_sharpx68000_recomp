/*
 * The keys of the host keyboard the game is played with (frontend/keymap.h):
 * the keys of Yuko's actions by their place, the defaults of X and Z on the
 * host layout, the keypad's other digits, Enter and Space themselves.
 */
#include "frontend/keymap.h"
#include "test.h"

static void test_keys(void)
{
    v2_bindings b;

    v2_bindings_default(&b);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_UP) == V2_HOST_KEYPAD(8));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_DOWN) == V2_HOST_KEYPAD(2));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_LEFT) == V2_HOST_KEYPAD(4));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_RIGHT) == V2_HOST_KEYPAD(6));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_KP_8) == V2_HOST_KEYPAD(8));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_KP_7) == V2_HOST_KEYPAD(7));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_KP_1) == V2_HOST_KEYPAD(1));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_KP_5) == V2_HOST_KEYPAD(5));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_KP_9) == V2_HOST_KEYPAD(9));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_RETURN) == (V2_HOST_EQUIPMENT | V2_HOST_ENTER));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_KP_ENTER) == (V2_HOST_EQUIPMENT | V2_HOST_ENTER));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_SPACE) == (V2_HOST_ATTACK | V2_HOST_SPACE));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_X) == V2_HOST_ATTACK_2);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_Z) == V2_HOST_MAGIC);
    /* Keys the game is not played with: the program's, the X68000's others, the letters. */
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_ESCAPE) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_BACKSPACE) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_TAB) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_F1) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_F5) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_LSHIFT) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_APPLICATION) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_W) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_M) == 0);
}

static void test_layouts(void)
{
    v2_bindings b;

    /* AZERTY: Z where QWERTY has W. */
    v2_bindings_default(&b);
    v2_bindings_set_layout(&b, SDL_SCANCODE_X, SDL_SCANCODE_W);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_W) == V2_HOST_MAGIC);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_Z) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_X) == V2_HOST_ATTACK_2);
    /* QWERTZ: Z and Y change places. */
    v2_bindings_set_layout(&b, SDL_SCANCODE_X, SDL_SCANCODE_Y);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_Y) == V2_HOST_MAGIC);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_Z) == 0 && v2_keymap_control(&b, SDL_SCANCODE_W) == 0);
    /* Layouts without the letters: where QWERTY has them. */
    v2_bindings_set_layout(&b, SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_Z) == V2_HOST_MAGIC);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_X) == V2_HOST_ATTACK_2);
}

static void test_chosen_keys(void)
{
    v2_bindings b;

    v2_bindings_default(&b);
    v2_bindings_set_layout(&b, SDL_SCANCODE_X, SDL_SCANCODE_W);
    /* The jump on K instead of Up: Up gives nothing any more, the keypad's 8 still jumps. */
    v2_bindings_set_key(&b, V2_ACTION_JUMP, 0, SDL_SCANCODE_K);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_K) == V2_HOST_KEYPAD(8));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_UP) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_KP_8) == V2_HOST_KEYPAD(8));
    /* The keypad's 7 taken by the attack: no longer up and left. */
    v2_bindings_set_key(&b, V2_ACTION_ATTACK, 1, SDL_SCANCODE_KP_7);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_KP_7) == V2_HOST_ATTACK_2);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_X) == 0);
    /* Enter given to magic: magic in the action, still Enter in the scenes. */
    v2_bindings_set_key(&b, V2_ACTION_MAGIC, 0, SDL_SCANCODE_RETURN);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_RETURN) == (V2_HOST_MAGIC | V2_HOST_ENTER));
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_W) == 0);
    /* Chosen keys stay where they are when the layout changes. */
    v2_bindings_set_layout(&b, SDL_SCANCODE_X, SDL_SCANCODE_Z);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_Z) == 0);
    CHECK(v2_keymap_control(&b, SDL_SCANCODE_RETURN) == (V2_HOST_MAGIC | V2_HOST_ENTER));
}

void test_keymap(void)
{
    test_keys();
    test_layouts();
    test_chosen_keys();
}
