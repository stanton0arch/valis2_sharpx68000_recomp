/*
 * Host keyboard to X68000 keyboard scan codes (docs/x68000-dev-guide,
 * interrupts.md, "Keyboard Scan Codes").
 *
 * The letter keys follow the letter printed on them, as the host keyboard
 * layout says: what the game names by its letters (its developer combinations,
 * SHIFT+M+C for instance) then works on any layout, AZERTY, QWERTZ or Dvorak.
 * The other keys follow their position: the X68000 keyboard has its digits and
 * most of its punctuation where a QWERTY keyboard has them.
 *
 * The functions only read SDL types, never call SDL: they can be tested
 * without a display.
 */
#ifndef V2_FRONTEND_KEYMAP_H
#define V2_FRONTEND_KEYMAP_H

#include <SDL3/SDL.h>

/*
 * X68000 scan code of a host key, or 0 when the key has no counterpart.
 * `key` is what the key gives on the host layout without modifiers
 * (SDL_GetKeyFromScancode with SDL_KMOD_NONE), SDLK_UNKNOWN when unknown: the
 * key then counts by its position. A letter place holding no letter on the
 * host layout gives nothing, its letter being on another key.
 */
unsigned v2_keymap_key(SDL_Scancode scancode, SDL_Keycode key);

/* X68000 scan code of the key at that position of a QWERTY keyboard, or 0. */
unsigned v2_keymap_scancode(SDL_Scancode scancode);

#endif
