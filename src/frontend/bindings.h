/*
 * The keys and buttons that control Yuko during the action, chosen by the
 * player (the menu's page "Controls", frontend/menu.h) and kept with the
 * program's settings (frontend/settings.h): seven actions, each with at most
 * two keys of the keyboard and two buttons of a gamepad.
 *
 *   action      keyboard (defaults)       gamepad (defaults)
 *   jump        Up, keypad 8              A, LT
 *   down        Down, keypad 2
 *   left        Left, keypad 4
 *   right       Right, keypad 6
 *   attack      Space, X                  B, RT
 *   magic       Z                         X, Y
 *   equipment   Enter, keypad Enter       Start
 *
 * Jumping is the game's up: up with a side is a jump to that side. The
 * gamepad's D-pad and left stick always move Yuko as well; the keypad's 1, 3,
 * 5, 7 and 9 keep their directions while no action takes them. The keys
 * printed X and Z are looked for on the host layout (v2_bindings_set_layout)
 * as long as the player has not changed the keys of their action.
 *
 * A key or a button belongs to one action at most. Esc and the Windows keys
 * are never taken (the program's menu, the system), nor the gamepad's Back,
 * guide button and D-pad (the program's menu, the system, the directions).
 * The program's other keys and buttons may be: they then lose their use
 * (v2_bindings_button_use; the keys' are the host's).
 *
 * The keys are SDL scancodes, their place on the keyboard; nothing here calls
 * SDL.
 */
#ifndef V2_FRONTEND_BINDINGS_H
#define V2_FRONTEND_BINDINGS_H

#include <SDL3/SDL_scancode.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { V2_BINDING_SLOTS = 2 };

typedef enum v2_action {
    V2_ACTION_JUMP,
    V2_ACTION_DOWN,
    V2_ACTION_LEFT,
    V2_ACTION_RIGHT,
    V2_ACTION_ATTACK,
    V2_ACTION_MAGIC,
    V2_ACTION_EQUIPMENT,
    V2_ACTIONS
} v2_action;

/* A gamepad's buttons an action can take, named after their place on an Xbox pad. */
typedef enum v2_pad_button {
    V2_PAD_NONE,
    V2_PAD_A, /* the bottom face button */
    V2_PAD_B, /* right */
    V2_PAD_X, /* left */
    V2_PAD_Y, /* top */
    V2_PAD_LB,
    V2_PAD_RB,
    V2_PAD_LT,
    V2_PAD_RT,
    V2_PAD_START,
    V2_PAD_LS, /* the left stick pressed */
    V2_PAD_RS,
    V2_PAD_BUTTONS
} v2_pad_button;

typedef enum v2_binding_device { V2_BINDING_KEYBOARD, V2_BINDING_GAMEPAD } v2_binding_device;

typedef struct v2_bindings {
    uint16_t keys[V2_ACTIONS][V2_BINDING_SLOTS];   /* scancodes, 0: none */
    uint8_t buttons[V2_ACTIONS][V2_BINDING_SLOTS]; /* v2_pad_button, V2_PAD_NONE: none */
    bool keys_chosen[V2_ACTIONS];    /* by the player; else its defaults (with the layout's X, Z) */
    bool buttons_chosen[V2_ACTIONS]; /* by the player; else its defaults */
    uint16_t layout_x;               /* where the host layout has the keys printed X and Z */
    uint16_t layout_z;
} v2_bindings;

/* What changed as a key or a button was given to an action. */
typedef struct v2_binding_change {
    bool changed;
    bool taken;           /* it was another action's (or in the other slot of the same one) */
    v2_action taken_from; /* that action */
    bool left_empty;      /* which has no key (or button) any more */
} v2_binding_change;

/* The defaults, the keys X and Z where a QWERTY keyboard has them. */
void v2_bindings_default(v2_bindings *b);

/*
 * Where the host layout has the keys printed X and Z (0: where QWERTY has
 * them); the actions whose keys the player has not chosen follow.
 */
void v2_bindings_set_layout(v2_bindings *b, unsigned x, unsigned z);

/* Every action's keys and buttons back to their defaults (the layout kept). */
void v2_bindings_reset(v2_bindings *b);

/* An action's name ("Jump"), a button's ("LB", "-" for none). */
const char *v2_action_name(v2_action action);
const char *v2_pad_button_name(unsigned button);

/* The action and the slot a key or a button is given to; false: none. */
bool v2_bindings_find_key(const v2_bindings *b, unsigned scancode, v2_action *action,
                          unsigned *slot);
bool v2_bindings_find_button(const v2_bindings *b, unsigned button, v2_action *action,
                             unsigned *slot);

/* A key no action may take: Esc, the Windows keys, none at all. */
bool v2_bindings_key_refused(unsigned scancode);

/* What the program does with a button an action takes away from it (NULL: nothing). */
const char *v2_bindings_button_use(unsigned button);

/* An action's keys or buttons of a slot given, taken from where they were. */
v2_binding_change v2_bindings_set_key(v2_bindings *b, v2_action action, unsigned slot,
                                      unsigned scancode);
v2_binding_change v2_bindings_set_button(v2_bindings *b, v2_action action, unsigned slot,
                                         unsigned button);

/* An action's key or button of a slot taken away; false when it had none. */
bool v2_bindings_clear(v2_bindings *b, v2_binding_device device, v2_action action, unsigned slot);

/* True when an action has no key (or button) of the device. */
bool v2_bindings_empty(const v2_bindings *b, v2_binding_device device, v2_action action);

/*
 * The settings' lines: `keys_jump = "82 96"` (scancodes, 0 for an empty slot)
 * and `buttons_jump = "a lt"` ("-" for an empty slot) for the actions the
 * player chose, "default" for the others. Returns the length written
 * (truncated to capacity - 1).
 */
size_t v2_bindings_format(const v2_bindings *b, char *out, size_t capacity);

/*
 * Reads those lines through value_of (NULL: no such key); what is missing or
 * cannot be used keeps its defaults.
 */
void v2_bindings_parse(v2_bindings *b, const char *(*value_of)(void *context, const char *key),
                       void *context);

/* True when both give the same keys and buttons to the same actions, chosen the same way. */
bool v2_bindings_equal(const v2_bindings *a, const v2_bindings *b);

#endif
