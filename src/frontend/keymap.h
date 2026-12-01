/*
 * The keys of the host keyboard the game is played with (frontend/controls.h):
 * the arrows (the keypad's 8, 2, 4 and 6), the keypad's digits, Enter (or the
 * keypad's), Space, X and Z. The letters follow the letter printed on the
 * key, as the host keyboard layout says (on AZERTY, Z is where QWERTY has W);
 * the other keys count by their position.
 *
 * The functions only read SDL types, never call SDL: they can be tested
 * without a display.
 */
#ifndef V2_FRONTEND_KEYMAP_H
#define V2_FRONTEND_KEYMAP_H

#include <SDL3/SDL.h>

#include "frontend/controls.h"

/*
 * The control a host key gives, or 0 for a key the game is not played with.
 * `key` is what the key gives on the host layout without modifiers
 * (SDL_GetKeyFromScancode with SDL_KMOD_NONE), SDLK_UNKNOWN when unknown: a
 * letter then counts by its position.
 */
v2_host_controls v2_keymap_control(SDL_Scancode scancode, SDL_Keycode key);

#endif
