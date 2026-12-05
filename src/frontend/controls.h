/*
 * The host's keys and buttons given to the game.
 *
 * The keys of the keyboard and the buttons of the gamepads the game uses are
 * held or not (v2_host_controls: every gamepad counts as the same one); they
 * become the X68000 keys and the joystick the game reads, as the part of the
 * game under way wants them (valis2/phase.h):
 *
 *   phase        keyboard                    gamepad
 *   action       arrows, keypad 1-9          D-pad, left stick (up jumps)
 *                Space, X: attack            B, RT: attack (trigger A)
 *                Z: magic                    X, Y: magic (trigger B)
 *                                            A, LT: jump (up)
 *                Enter: equipment screen     Start: equipment screen (F1)
 *   menus        arrows, keypad              D-pad, left stick
 *                Space, X: choose            A, RT: choose (trigger A)
 *                Z, Enter: back, leave       B, X, Y, Start: back, leave (trigger B)
 *   opening      Enter: skip it              A, Start: skip it (trigger B)
 *   cutscene     Enter: skip it              B, Start: skip it (trigger B)
 *   visual scene Enter: leave it             B, Start: leave it (trigger A)
 *                Space: go on at once        A: go on at once (trigger B)
 *
 * The menus are the game's: the window of a new game, the equipment screen,
 * the save window, the developer menu, the music mode; also what comes before
 * any phase is noted. Esc, Backspace, the gamepad's Back (the program's menu),
 * Tab, F11, the shoulder buttons and, over a game with savestates, L and S are
 * the program's, never the game's.
 *
 * A control held as the phase changes, or as the program's menu closes, gives
 * nothing until it is let go: it was pressed for something else (Enter opens
 * the equipment screen, where it leaves it). The directions are never held
 * back.
 *
 * Nothing here calls SDL: the mapping is tested without a display.
 */
#ifndef V2_FRONTEND_CONTROLS_H
#define V2_FRONTEND_CONTROLS_H

#include <stdbool.h>
#include <stdint.h>

#include "valis2/phase.h"

typedef uint32_t v2_host_controls;

/* The keypad's digit d (1-9): the arrow keys are keypad 8, 2, 4 and 6. */
#define V2_HOST_KEYPAD(d) ((v2_host_controls)1u << ((d) - 1u))

enum {
    V2_HOST_ENTER = 1u << 9, /* Enter or the keypad's Enter */
    V2_HOST_SPACE = 1u << 10,
    V2_HOST_KEY_X = 1u << 11, /* the keys printed X and Z, wherever the layout puts them */
    V2_HOST_KEY_Z = 1u << 12,
    V2_HOST_PAD_UP = 1u << 13, /* the D-pad or the left stick */
    V2_HOST_PAD_DOWN = 1u << 14,
    V2_HOST_PAD_LEFT = 1u << 15,
    V2_HOST_PAD_RIGHT = 1u << 16,
    V2_HOST_PAD_A = 1u << 17, /* the bottom face button */
    V2_HOST_PAD_B = 1u << 18, /* right */
    V2_HOST_PAD_X = 1u << 19, /* left */
    V2_HOST_PAD_Y = 1u << 20, /* top */
    V2_HOST_PAD_LT = 1u << 21,
    V2_HOST_PAD_RT = 1u << 22,
    V2_HOST_PAD_START = 1u << 23,
    V2_HOST_KEYPAD_ALL = 0x1FFu,
    V2_HOST_DIRECTIONS = V2_HOST_KEYPAD_ALL | V2_HOST_PAD_UP | V2_HOST_PAD_DOWN | V2_HOST_PAD_LEFT |
        V2_HOST_PAD_RIGHT
};

/* X68000 keys the controls give (scan codes). */
enum {
    V2_X68_KEY_RETURN = 0x1D,
    V2_X68_KEY_Z = 0x2A,
    V2_X68_KEY_X = 0x2B,
    V2_X68_KEY_SPACE = 0x35,
    V2_X68_KEY_F1 = 0x63
};

/* What the game is given for a frame. */
typedef struct v2_game_inputs {
    bool keys[128];   /* X68000 keys held */
    uint8_t joystick; /* joystick port 1 (input/input.h: active low) */
} v2_game_inputs;

/* The game's inputs for the controls held, in a phase. */
void v2_controls_map(v2_phase phase, v2_host_controls held, v2_game_inputs *out);

/* The controls across the frames: the phase they were last given for, what waits to be let go. */
typedef struct v2_controls {
    v2_phase phase;
    v2_host_controls waiting;
} v2_controls;

void v2_controls_init(v2_controls *c);

/* What is held now (but the directions) gives nothing until it is let go. */
void v2_controls_hold_back(v2_controls *c, v2_host_controls held);

/* The game's inputs for the next frame; true when the phase is not the one of the frame before. */
bool v2_controls_update(v2_controls *c, v2_phase phase, v2_host_controls held, v2_game_inputs *out);

#endif
