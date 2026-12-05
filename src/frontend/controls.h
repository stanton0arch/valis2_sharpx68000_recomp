/*
 * The host's keys and buttons given to the game.
 *
 * The keys of the keyboard and the buttons of the gamepads are held or not
 * (v2_host_controls: every gamepad counts as the same one); they become the
 * X68000 keys and the joystick the game reads, as the part of the game under
 * way wants them (valis2/phase.h). Yuko's actions are the player's
 * (frontend/bindings.h: their defaults below); the rest is fixed:
 *
 *   phase        keyboard                    gamepad
 *   action       jump, down, left, right:    D-pad, left stick (up jumps);
 *                the keypad's 8, 2, 4, 6     jump: up; down, left, right
 *                (arrows, keypad)
 *                attack (Space, X)           attack (B, RT): trigger A
 *                magic (Z)                   magic (X, Y): trigger B
 *                                            jump (A, LT): up
 *                equipment (Enter): F1       equipment (Start): F1
 *   menus        the same directions         D-pad, left stick
 *                attack: choose              A, RT: choose (trigger A)
 *                magic, equipment: back      B, X, Y, Start: back, leave (trigger B)
 *   opening      Enter: skip it              A, Start: skip it (trigger B)
 *   cutscene     Enter: skip it              B, Start: skip it (trigger B)
 *   visual scene Enter: leave it             B, Start: leave it (trigger A)
 *                Space: go on at once        A: go on at once (trigger B)
 *
 * The menus are the game's: the window of a new game, the equipment screen,
 * the save window, the developer menu, the music mode; also what comes before
 * any phase is noted. On the keyboard they take Yuko's keys (the attack's
 * first key is the game's Space, its second its X; magic is its Z, the
 * equipment its RETURN); on a gamepad they keep the buttons above. The keypad's
 * 1, 3, 5, 7 and 9 keep their directions while no action takes them. Esc,
 * Backspace, the gamepad's Back (the program's menu), Tab, F11, the shoulder
 * buttons and, over a game with savestates, L and S are the program's, unless
 * an action takes them.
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

#include "frontend/bindings.h"
#include "valis2/phase.h"

typedef uint64_t v2_host_controls;

/* The keyboard's directions as the keypad's digit d (1-9): jump 8, down 2, left 4, right 6. */
#define V2_HOST_KEYPAD(d) ((v2_host_controls)1u << ((d) - 1u))
#define V2_HOST_KEYPAD_ALL ((v2_host_controls)0x1FFu)

/* The keyboard's other actions: the attack by its slot, magic, the equipment screen. */
#define V2_HOST_ATTACK ((v2_host_controls)1u << 9)
#define V2_HOST_ATTACK_2 ((v2_host_controls)1u << 10)
#define V2_HOST_MAGIC ((v2_host_controls)1u << 11)
#define V2_HOST_EQUIPMENT ((v2_host_controls)1u << 12)

/* The keys Enter (or the keypad's) and Space themselves: the scenes. */
#define V2_HOST_ENTER ((v2_host_controls)1u << 13)
#define V2_HOST_SPACE ((v2_host_controls)1u << 14)

/* A gamepad's D-pad or left stick. */
#define V2_HOST_PAD_UP ((v2_host_controls)1u << 16)
#define V2_HOST_PAD_DOWN ((v2_host_controls)1u << 17)
#define V2_HOST_PAD_LEFT ((v2_host_controls)1u << 18)
#define V2_HOST_PAD_RIGHT ((v2_host_controls)1u << 19)

/* A gamepad's buttons themselves: the game's menus and the scenes. */
#define V2_HOST_PAD_A ((v2_host_controls)1u << 20) /* the bottom face button */
#define V2_HOST_PAD_B ((v2_host_controls)1u << 21) /* right */
#define V2_HOST_PAD_X ((v2_host_controls)1u << 22) /* left */
#define V2_HOST_PAD_Y ((v2_host_controls)1u << 23) /* top */
#define V2_HOST_PAD_LT ((v2_host_controls)1u << 24)
#define V2_HOST_PAD_RT ((v2_host_controls)1u << 25)
#define V2_HOST_PAD_START ((v2_host_controls)1u << 26)

/*
 * An action of a gamepad's buttons (v2_action), by the slot of its button: one
 * button held back as the phase changes leaves the other free, as two keys do.
 */
#define V2_HOST_PAD_ACTION(a, slot)                                                                \
    ((v2_host_controls)1u << (32u + (unsigned)(a) * V2_BINDING_SLOTS + (unsigned)(slot)))
#define V2_HOST_PAD_ACTIONS(a) (V2_HOST_PAD_ACTION(a, 0) | V2_HOST_PAD_ACTION(a, 1))

#define V2_HOST_DIRECTIONS                                                                         \
    (V2_HOST_KEYPAD_ALL | V2_HOST_PAD_UP | V2_HOST_PAD_DOWN | V2_HOST_PAD_LEFT |                   \
     V2_HOST_PAD_RIGHT | V2_HOST_PAD_ACTIONS(V2_ACTION_DOWN) |                                     \
     V2_HOST_PAD_ACTIONS(V2_ACTION_LEFT) | V2_HOST_PAD_ACTIONS(V2_ACTION_RIGHT))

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

/*
 * The controls a gamepad holds: its buttons (a bit (1 << v2_pad_button)
 * each), its D-pad or left stick, given to Yuko's actions as b says.
 */
v2_host_controls v2_pad_controls(const v2_bindings *b, unsigned buttons, bool up, bool down,
                                 bool left, bool right);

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
