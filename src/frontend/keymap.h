/*
 * The keys of the host keyboard the game is played with (frontend/controls.h):
 * the keys of Yuko's actions (frontend/bindings.h: by default the arrows, the
 * keypad's 8, 2, 4 and 6, Space, X, Z, Enter and the keypad's Enter), the
 * keypad's 1, 3, 5, 7 and 9 while no action takes them, and Enter and Space
 * themselves for the scenes. The keys count by their position (scancodes); the
 * defaults of X and Z follow the host layout (v2_bindings_set_layout).
 *
 * The functions only read SDL types, never call SDL: they can be tested
 * without a display.
 */
#ifndef V2_FRONTEND_KEYMAP_H
#define V2_FRONTEND_KEYMAP_H

#include <SDL3/SDL.h>

#include "frontend/bindings.h"
#include "frontend/controls.h"

/* The control a host key gives, or 0 for a key the game is not played with. */
v2_host_controls v2_keymap_control(const v2_bindings *b, SDL_Scancode scancode);

#endif
