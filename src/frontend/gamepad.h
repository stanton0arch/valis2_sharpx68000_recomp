/*
 * The host's gamepads: Xbox (XInput) and PlayStation pads, Switch pads and
 * the many others SDL knows the buttons of, plugged in or out at any time.
 * Every one of them plays the game, as one gamepad: the D-pad or the left
 * stick, the four face buttons, the two triggers and Start
 * (frontend/controls.h). The buttons are named after their place, as on an
 * Xbox pad: A at the bottom, B on the right, X on the left, Y at the top.
 *
 * Back (the program's menu) and the shoulder buttons (the savestates, to load
 * with the left one, to save with the right one) are the program's: their
 * presses come as events (SDL_EVENT_GAMEPAD_BUTTON_DOWN).
 * A joystick SDL cannot read as a gamepad (no mapping of its buttons) is
 * named in the log and left aside.
 */
#ifndef V2_FRONTEND_GAMEPAD_H
#define V2_FRONTEND_GAMEPAD_H

#include <SDL3/SDL.h>

#include <stdbool.h>

#include "frontend/controls.h"

enum { V2_GAMEPAD_MAX = 8 };

typedef struct v2_gamepads {
    SDL_Gamepad *pad[V2_GAMEPAD_MAX];
    SDL_JoystickID id[V2_GAMEPAD_MAX];
} v2_gamepads;

/* Opens the gamepads already connected (SDL_INIT_GAMEPAD must be initialised). */
void v2_gamepads_open(v2_gamepads *g);
void v2_gamepads_close(v2_gamepads *g);

/* Handles connection events; returns true when the event was one of them. */
bool v2_gamepads_event(v2_gamepads *g, const SDL_Event *event);

/* The controls held on all the gamepads together. */
v2_host_controls v2_gamepads_controls(const v2_gamepads *g);

/* How many gamepads are open. */
unsigned v2_gamepads_count(const v2_gamepads *g);

#endif
