/*
 * The host's keys and buttons given to the game (controls.h).
 */
#include "frontend/controls.h"

#include <string.h>

#include "input/input.h"

/* X68000 scan codes of the keypad's digits 1 to 9. */
static const uint8_t k_keypad[9] = {0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49, 0x43, 0x44, 0x45};

static bool any(v2_host_controls held, v2_host_controls which)
{
    return (held & which) != 0;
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

/* The joystick byte: the gamepad's directions (up added), its two triggers. */
static uint8_t joystick(v2_host_controls held, bool directions, bool up, bool trigger_a,
                        bool trigger_b)
{
    if (!directions) {
        return v2_joy_port_byte(false, false, false, false, 0, 0, trigger_a, trigger_b);
    }
    return v2_joy_port_byte(any(held, V2_HOST_PAD_UP) || up, any(held, V2_HOST_PAD_DOWN),
                            any(held, V2_HOST_PAD_LEFT), any(held, V2_HOST_PAD_RIGHT), 0, 0,
                            trigger_a, trigger_b);
}

void v2_controls_map(v2_phase phase, v2_host_controls held, v2_game_inputs *out)
{
    const bool enter = any(held, V2_HOST_ENTER);
    const bool start = any(held, V2_HOST_PAD_START);

    memset(out->keys, 0, sizeof out->keys);
    switch (phase) {
    case V2_PHASE_ACT:
        keypad(held, out);
        out->keys[V2_X68_KEY_SPACE] = any(held, V2_HOST_SPACE);
        out->keys[V2_X68_KEY_X] = any(held, V2_HOST_KEY_X);
        out->keys[V2_X68_KEY_Z] = any(held, V2_HOST_KEY_Z);
        out->keys[V2_X68_KEY_F1] = enter || start;
        out->joystick = joystick(held, true, any(held, V2_HOST_PAD_A | V2_HOST_PAD_LT),
                                 any(held, V2_HOST_PAD_B | V2_HOST_PAD_RT),
                                 any(held, V2_HOST_PAD_X | V2_HOST_PAD_Y));
        break;
    case V2_PHASE_OPENING:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->joystick = joystick(held, false, false, false, any(held, V2_HOST_PAD_A) || start);
        break;
    case V2_PHASE_CUTSCENE:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->joystick = joystick(held, false, false, false, any(held, V2_HOST_PAD_B) || start);
        break;
    case V2_PHASE_VISUAL:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->keys[V2_X68_KEY_SPACE] = any(held, V2_HOST_SPACE);
        out->joystick = joystick(held, false, false, any(held, V2_HOST_PAD_B) || start,
                                 any(held, V2_HOST_PAD_A));
        break;
    case V2_PHASE_NONE:
    case V2_PHASE_NEW_GAME:
    case V2_PHASE_MENU:
    default:
        keypad(held, out);
        out->keys[V2_X68_KEY_SPACE] = any(held, V2_HOST_SPACE);
        out->keys[V2_X68_KEY_X] = any(held, V2_HOST_KEY_X);
        out->keys[V2_X68_KEY_Z] = any(held, V2_HOST_KEY_Z);
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->joystick = joystick(held, true, false, any(held, V2_HOST_PAD_A | V2_HOST_PAD_RT),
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
