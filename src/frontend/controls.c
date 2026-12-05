/*
 * The host's keys and buttons given to the game (controls.h).
 */
#include "frontend/controls.h"

#include <string.h>

#include "input/input.h"

/* X68000 scan codes of the keypad's digits 1 to 9. */
static const uint8_t k_keypad[9] = {0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49, 0x43, 0x44, 0x45};

/* The gamepad's buttons themselves. */
static const v2_host_controls k_pad_buttons[V2_PAD_BUTTONS] = {
    [V2_PAD_A] = V2_HOST_PAD_A,         [V2_PAD_B] = V2_HOST_PAD_B,   [V2_PAD_X] = V2_HOST_PAD_X,
    [V2_PAD_Y] = V2_HOST_PAD_Y,         [V2_PAD_LT] = V2_HOST_PAD_LT, [V2_PAD_RT] = V2_HOST_PAD_RT,
    [V2_PAD_START] = V2_HOST_PAD_START,
};

static bool any(v2_host_controls held, v2_host_controls which)
{
    return (held & which) != 0;
}

v2_host_controls v2_pad_controls(const v2_bindings *b, unsigned buttons, bool up, bool down,
                                 bool left, bool right)
{
    v2_host_controls held = 0;

    held |= up ? V2_HOST_PAD_UP : 0;
    held |= down ? V2_HOST_PAD_DOWN : 0;
    held |= left ? V2_HOST_PAD_LEFT : 0;
    held |= right ? V2_HOST_PAD_RIGHT : 0;
    for (unsigned p = V2_PAD_NONE + 1u; p < V2_PAD_BUTTONS; ++p) {
        v2_action action;
        unsigned slot;

        if ((buttons & (1u << p)) == 0) {
            continue;
        }
        held |= k_pad_buttons[p];
        if (b != NULL && v2_bindings_find_button(b, p, &action, &slot)) {
            held |= V2_HOST_PAD_ACTION(action, slot);
        }
    }
    return held;
}

/* The keypad's digits held: the directions as the game reads them on the keyboard. */
static void keypad(v2_host_controls held, v2_game_inputs *out)
{
    for (unsigned d = 1; d <= 9; ++d) {
        if (any(held, V2_HOST_KEYPAD(d))) {
            out->keys[k_keypad[d - 1]] = true;
        }
    }
}

/* The joystick byte: its directions, its two triggers. */
static uint8_t joystick(bool up, bool down, bool left, bool right, bool trigger_a, bool trigger_b)
{
    return v2_joy_port_byte(up, down, left, right, 0, 0, trigger_a, trigger_b);
}

/* A gamepad's action held. */
static bool pad_action(v2_host_controls held, v2_action action)
{
    return any(held, V2_HOST_PAD_ACTIONS(action));
}

/* Yuko's keys of the keyboard in the action, or in a menu of the game. */
static void keyboard_actions(v2_host_controls held, bool action, v2_game_inputs *out)
{
    keypad(held, out);
    out->keys[V2_X68_KEY_SPACE] = any(held, V2_HOST_ATTACK);
    out->keys[V2_X68_KEY_X] = any(held, V2_HOST_ATTACK_2);
    out->keys[V2_X68_KEY_Z] = any(held, V2_HOST_MAGIC);
    if (action) {
        out->keys[V2_X68_KEY_F1] = any(held, V2_HOST_EQUIPMENT);
    } else {
        out->keys[V2_X68_KEY_RETURN] = any(held, V2_HOST_EQUIPMENT);
    }
}

void v2_controls_map(v2_phase phase, v2_host_controls held, v2_game_inputs *out)
{
    const bool enter = any(held, V2_HOST_ENTER);
    const bool start = any(held, V2_HOST_PAD_START);

    memset(out->keys, 0, sizeof out->keys);
    switch (phase) {
    case V2_PHASE_ACT:
        keyboard_actions(held, true, out);
        if (pad_action(held, V2_ACTION_EQUIPMENT)) {
            out->keys[V2_X68_KEY_F1] = true;
        }
        out->joystick =
            joystick(any(held, V2_HOST_PAD_UP) || pad_action(held, V2_ACTION_JUMP),
                     any(held, V2_HOST_PAD_DOWN) || pad_action(held, V2_ACTION_DOWN),
                     any(held, V2_HOST_PAD_LEFT) || pad_action(held, V2_ACTION_LEFT),
                     any(held, V2_HOST_PAD_RIGHT) || pad_action(held, V2_ACTION_RIGHT),
                     pad_action(held, V2_ACTION_ATTACK), pad_action(held, V2_ACTION_MAGIC));
        break;
    case V2_PHASE_OPENING:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->joystick =
            joystick(false, false, false, false, false, any(held, V2_HOST_PAD_A) || start);
        break;
    case V2_PHASE_CUTSCENE:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->joystick =
            joystick(false, false, false, false, false, any(held, V2_HOST_PAD_B) || start);
        break;
    case V2_PHASE_VISUAL:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->keys[V2_X68_KEY_SPACE] = any(held, V2_HOST_SPACE);
        out->joystick = joystick(false, false, false, false, any(held, V2_HOST_PAD_B) || start,
                                 any(held, V2_HOST_PAD_A));
        break;
    case V2_PHASE_NONE:
    case V2_PHASE_NEW_GAME:
    case V2_PHASE_MENU:
    default:
        keyboard_actions(held, false, out);
        out->joystick = joystick(any(held, V2_HOST_PAD_UP), any(held, V2_HOST_PAD_DOWN),
                                 any(held, V2_HOST_PAD_LEFT), any(held, V2_HOST_PAD_RIGHT),
                                 any(held, V2_HOST_PAD_A | V2_HOST_PAD_RT),
                                 any(held, V2_HOST_PAD_B | V2_HOST_PAD_X | V2_HOST_PAD_Y) || start);
        break;
    }
}

void v2_controls_init(v2_controls *c)
{
    c->phase = V2_PHASE_NONE;
    c->waiting = 0;
}

void v2_controls_hold_back(v2_controls *c, v2_host_controls held)
{
    c->waiting |= held & ~(v2_host_controls)V2_HOST_DIRECTIONS;
}

bool v2_controls_update(v2_controls *c, v2_phase phase, v2_host_controls held, v2_game_inputs *out)
{
    const bool changed = phase != c->phase;

    if (changed) {
        c->phase = phase;
        v2_controls_hold_back(c, held);
    }
    c->waiting &= held; /* let go: free again */
    v2_controls_map(phase, held & ~c->waiting, out);
    return changed;
}
