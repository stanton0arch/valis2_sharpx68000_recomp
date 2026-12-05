/*
 * The keys of the host keyboard the game is played with (keymap.h).
 */
#include "frontend/keymap.h"

/* What each slot of each action gives on the keyboard. */
static const v2_host_controls k_actions[V2_ACTIONS][V2_BINDING_SLOTS] = {
    [V2_ACTION_JUMP] = {V2_HOST_KEYPAD(8), V2_HOST_KEYPAD(8)},
    [V2_ACTION_DOWN] = {V2_HOST_KEYPAD(2), V2_HOST_KEYPAD(2)},
    [V2_ACTION_LEFT] = {V2_HOST_KEYPAD(4), V2_HOST_KEYPAD(4)},
    [V2_ACTION_RIGHT] = {V2_HOST_KEYPAD(6), V2_HOST_KEYPAD(6)},
    [V2_ACTION_ATTACK] = {V2_HOST_ATTACK, V2_HOST_ATTACK_2},
    [V2_ACTION_MAGIC] = {V2_HOST_MAGIC, V2_HOST_MAGIC},
    [V2_ACTION_EQUIPMENT] = {V2_HOST_EQUIPMENT, V2_HOST_EQUIPMENT},
};

v2_host_controls v2_keymap_control(const v2_bindings *b, SDL_Scancode scancode)
{
    v2_host_controls held = 0;
    v2_action action;
    unsigned slot;

    if (v2_bindings_find_key(b, (unsigned)scancode, &action, &slot)) {
        held = k_actions[action][slot];
    } else {
        switch (scancode) {
        case SDL_SCANCODE_KP_1:
            held = V2_HOST_KEYPAD(1);
            break;
        case SDL_SCANCODE_KP_3:
            held = V2_HOST_KEYPAD(3);
            break;
        case SDL_SCANCODE_KP_5:
            held = V2_HOST_KEYPAD(5);
            break;
        case SDL_SCANCODE_KP_7:
            held = V2_HOST_KEYPAD(7);
            break;
        case SDL_SCANCODE_KP_9:
            held = V2_HOST_KEYPAD(9);
            break;
        default:
            break;
        }
    }
    if (scancode == SDL_SCANCODE_RETURN || scancode == SDL_SCANCODE_KP_ENTER) {
        held |= V2_HOST_ENTER;
    } else if (scancode == SDL_SCANCODE_SPACE) {
        held |= V2_HOST_SPACE;
    }
    return held;
}
