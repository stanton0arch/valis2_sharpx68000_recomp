/*
 * The keys of the host keyboard the game is played with (keymap.h).
 */
#include "frontend/keymap.h"

v2_host_controls v2_keymap_control(SDL_Scancode scancode, SDL_Keycode key)
{
    if (key == SDLK_UNKNOWN && scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z) {
        key = SDLK_A + (SDL_Keycode)(scancode - SDL_SCANCODE_A);
    }
    if (key == SDLK_X) {
        return V2_HOST_KEY_X;
    }
    if (key == SDLK_Z) {
        return V2_HOST_KEY_Z;
    }
    switch (scancode) {
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_KP_8:
        return V2_HOST_KEYPAD(8);
    case SDL_SCANCODE_DOWN:
    case SDL_SCANCODE_KP_2:
        return V2_HOST_KEYPAD(2);
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_KP_4:
        return V2_HOST_KEYPAD(4);
    case SDL_SCANCODE_RIGHT:
    case SDL_SCANCODE_KP_6:
        return V2_HOST_KEYPAD(6);
    case SDL_SCANCODE_KP_1:
        return V2_HOST_KEYPAD(1);
    case SDL_SCANCODE_KP_3:
        return V2_HOST_KEYPAD(3);
    case SDL_SCANCODE_KP_5:
        return V2_HOST_KEYPAD(5);
    case SDL_SCANCODE_KP_7:
        return V2_HOST_KEYPAD(7);
    case SDL_SCANCODE_KP_9:
        return V2_HOST_KEYPAD(9);
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        return V2_HOST_ENTER;
    case SDL_SCANCODE_SPACE:
        return V2_HOST_SPACE;
    default:
        return 0;
    }
}
