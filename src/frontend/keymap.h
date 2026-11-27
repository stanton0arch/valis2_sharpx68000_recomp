/*
 * Host keyboard to X68000 keyboard scan codes (docs/x68000-dev-guide,
 * interrupts.md, "Keyboard Scan Codes"), by physical key position.
 */
#ifndef V2_FRONTEND_KEYMAP_H
#define V2_FRONTEND_KEYMAP_H

#include <SDL3/SDL.h>

/* X68000 scan code of a host key, or 0 when the key has no counterpart. */
unsigned v2_keymap_scancode(SDL_Scancode scancode);

#endif
