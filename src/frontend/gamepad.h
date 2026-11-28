/*
 * Host gamepads on the X68000 joystick ports.
 *
 * The first gamepad connected drives joystick port 1, the second port 2;
 * gamepads can come and go at any time. Directions come from the D-pad or the
 * left stick; the bottom and left face buttons are trigger A, the right and
 * top ones trigger B. Start and Back stand for two keyboard keys the game
 * reads, ESC (pause) and F1 (equipment screen).
 */
#ifndef V2_FRONTEND_GAMEPAD_H
#define V2_FRONTEND_GAMEPAD_H

#include <SDL3/SDL.h>

#include <stdbool.h>
#include <stdint.h>

enum { V2_GAMEPAD_PORTS = 2 };

typedef struct v2_gamepads {
    SDL_Gamepad *pad[V2_GAMEPAD_PORTS];
    SDL_JoystickID id[V2_GAMEPAD_PORTS];
} v2_gamepads;

/* Opens the gamepads already connected (SDL_INIT_GAMEPAD must be initialised). */
void v2_gamepads_open(v2_gamepads *g);
void v2_gamepads_close(v2_gamepads *g);

/* Handles connection events; returns true when the event was one of them. */
bool v2_gamepads_event(v2_gamepads *g, const SDL_Event *event);

/* Joystick port byte (active low, see input/input.h) of a port: all idle without a gamepad. */
uint8_t v2_gamepads_port(const v2_gamepads *g, unsigned port);

/* State of the keyboard keys the gamepads stand for: start = ESC, back = F1. */
void v2_gamepads_keys(const v2_gamepads *g, bool *start, bool *back);

#endif
