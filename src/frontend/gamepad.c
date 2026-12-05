/*
 * The host's gamepads (gamepad.h).
 */
#include "frontend/gamepad.h"

#include "base/log.h"
#include "input/input.h"

#define LOG_TAG "input"

/* A trigger counts as pressed past half way (0 to 32767). */
enum { TRIGGER_THRESHOLD = 16384 };

static int free_slot(const v2_gamepads *g)
{
    for (int i = 0; i < V2_GAMEPAD_MAX; ++i) {
        if (g->pad[i] == NULL) {
            return i;
        }
    }
    return -1;
}

static const char *type_name(SDL_GamepadType type)
{
    switch (type) {
    case SDL_GAMEPAD_TYPE_XBOX360:
        return "Xbox 360";
    case SDL_GAMEPAD_TYPE_XBOXONE:
        return "Xbox One";
    case SDL_GAMEPAD_TYPE_PS3:
        return "PlayStation 3";
    case SDL_GAMEPAD_TYPE_PS4:
        return "PlayStation 4";
    case SDL_GAMEPAD_TYPE_PS5:
        return "PlayStation 5";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        return "Switch Pro";
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return "Joy-Con";
    case SDL_GAMEPAD_TYPE_GAMECUBE:
        return "GameCube";
    case SDL_GAMEPAD_TYPE_STEAM:
        return "Steam";
    default:
        return "generic";
    }
}

static void attach(v2_gamepads *g, SDL_JoystickID id)
{
    int slot;
    SDL_Gamepad *pad;

    for (int i = 0; i < V2_GAMEPAD_MAX; ++i) {
        if (g->pad[i] != NULL && g->id[i] == id) {
            return; /* already attached */
        }
    }
    slot = free_slot(g);
    if (slot < 0) {
        V2_LOGI(LOG_TAG, "gamepad \"%s\" ignored: %d gamepads are in use already",
                SDL_GetGamepadNameForID(id), V2_GAMEPAD_MAX);
        return;
    }
    pad = SDL_OpenGamepad(id);
    if (pad == NULL) {
        V2_LOGW(LOG_TAG, "cannot open the gamepad \"%s\": %s", SDL_GetGamepadNameForID(id),
                SDL_GetError());
        return;
    }
    g->pad[slot] = pad;
    g->id[slot] = id;
    V2_LOGI(LOG_TAG, "gamepad \"%s\" connected (%s layout, %u in use)", SDL_GetGamepadName(pad),
            type_name(SDL_GetGamepadType(pad)), v2_gamepads_count(g));
}

static void detach(v2_gamepads *g, SDL_JoystickID id)
{
    for (int i = 0; i < V2_GAMEPAD_MAX; ++i) {
        if (g->pad[i] != NULL && g->id[i] == id) {
            V2_LOGI(LOG_TAG, "gamepad \"%s\" removed", SDL_GetGamepadName(g->pad[i]));
            SDL_CloseGamepad(g->pad[i]);
            g->pad[i] = NULL;
            g->id[i] = 0;
        }
    }
}

void v2_gamepads_open(v2_gamepads *g)
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetJoysticks(&count);

    SDL_zerop(g);
    if (ids == NULL) {
        return;
    }
    for (int i = 0; i < count; ++i) {
        if (SDL_IsGamepad(ids[i])) {
            attach(g, ids[i]);
        } else {
            V2_LOGI(LOG_TAG, "joystick \"%s\" left aside: SDL knows no mapping of its buttons",
                    SDL_GetJoystickNameForID(ids[i]));
        }
    }
    SDL_free(ids);
}

void v2_gamepads_close(v2_gamepads *g)
{
    for (int i = 0; i < V2_GAMEPAD_MAX; ++i) {
        if (g->pad[i] != NULL) {
            SDL_CloseGamepad(g->pad[i]);
        }
    }
    SDL_zerop(g);
}

bool v2_gamepads_event(v2_gamepads *g, const SDL_Event *event)
{
    switch (event->type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        attach(g, event->gdevice.which);
        return true;
    case SDL_EVENT_GAMEPAD_REMOVED:
        detach(g, event->gdevice.which);
        return true;
    case SDL_EVENT_JOYSTICK_ADDED:
        if (!SDL_IsGamepad(event->jdevice.which)) {
            V2_LOGI(LOG_TAG, "joystick \"%s\" left aside: SDL knows no mapping of its buttons",
                    SDL_GetJoystickNameForID(event->jdevice.which));
        }
        return true;
    default:
        return false;
    }
}

v2_pad_button v2_gamepad_button(SDL_GamepadButton button)
{
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return V2_PAD_A;
    case SDL_GAMEPAD_BUTTON_EAST:
        return V2_PAD_B;
    case SDL_GAMEPAD_BUTTON_WEST:
        return V2_PAD_X;
    case SDL_GAMEPAD_BUTTON_NORTH:
        return V2_PAD_Y;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return V2_PAD_LB;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return V2_PAD_RB;
    case SDL_GAMEPAD_BUTTON_START:
        return V2_PAD_START;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        return V2_PAD_LS;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        return V2_PAD_RS;
    default:
        return V2_PAD_NONE;
    }
}

/* The controls held on one gamepad. */
static v2_host_controls pad_controls(SDL_Gamepad *pad, const v2_bindings *b)
{
    static const SDL_GamepadButton buttons[] = {
        SDL_GAMEPAD_BUTTON_SOUTH,         SDL_GAMEPAD_BUTTON_EAST,
        SDL_GAMEPAD_BUTTON_WEST,          SDL_GAMEPAD_BUTTON_NORTH,
        SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
        SDL_GAMEPAD_BUTTON_START,         SDL_GAMEPAD_BUTTON_LEFT_STICK,
        SDL_GAMEPAD_BUTTON_RIGHT_STICK,
    };
    unsigned held = 0;
    const int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
    const int y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);

    for (size_t i = 0; i < SDL_arraysize(buttons); ++i) {
        if (SDL_GetGamepadButton(pad, buttons[i])) {
            held |= 1u << v2_gamepad_button(buttons[i]);
        }
    }
    if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >= TRIGGER_THRESHOLD) {
        held |= 1u << V2_PAD_LT;
    }
    if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >= TRIGGER_THRESHOLD) {
        held |= 1u << V2_PAD_RT;
    }
    return v2_pad_controls(
        b, held,
        SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP) || y <= -V2_JOY_AXIS_THRESHOLD,
        SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y >= V2_JOY_AXIS_THRESHOLD,
        SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x <= -V2_JOY_AXIS_THRESHOLD,
        SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x >= V2_JOY_AXIS_THRESHOLD);
}

v2_host_controls v2_gamepads_controls(const v2_gamepads *g, const v2_bindings *b)
{
    v2_host_controls held = 0;

    for (int i = 0; i < V2_GAMEPAD_MAX; ++i) {
        if (g->pad[i] != NULL) {
            held |= pad_controls(g->pad[i], b);
        }
    }
    return held;
}

bool v2_gamepads_trigger(const v2_gamepads *g, bool right)
{
    for (int i = 0; i < V2_GAMEPAD_MAX; ++i) {
        if (g->pad[i] != NULL &&
            SDL_GetGamepadAxis(g->pad[i], right ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER
                                                : SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >=
                TRIGGER_THRESHOLD) {
            return true;
        }
    }
    return false;
}

unsigned v2_gamepads_count(const v2_gamepads *g)
{
    unsigned n = 0;

    for (int i = 0; i < V2_GAMEPAD_MAX; ++i) {
        n += g->pad[i] != NULL ? 1u : 0u;
    }
    return n;
}
