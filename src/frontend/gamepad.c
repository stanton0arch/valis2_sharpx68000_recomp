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

/* The controls held on one gamepad. */
static v2_host_controls pad_controls(SDL_Gamepad *pad)
{
    static const struct {
        SDL_GamepadButton button;
        v2_host_controls control;
    } buttons[] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, V2_HOST_PAD_UP},
        {SDL_GAMEPAD_BUTTON_DPAD_DOWN, V2_HOST_PAD_DOWN},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, V2_HOST_PAD_LEFT},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, V2_HOST_PAD_RIGHT},
        {SDL_GAMEPAD_BUTTON_SOUTH, V2_HOST_PAD_A},
        {SDL_GAMEPAD_BUTTON_EAST, V2_HOST_PAD_B},
        {SDL_GAMEPAD_BUTTON_WEST, V2_HOST_PAD_X},
        {SDL_GAMEPAD_BUTTON_NORTH, V2_HOST_PAD_Y},
        {SDL_GAMEPAD_BUTTON_START, V2_HOST_PAD_START},
    };
    v2_host_controls held = 0;
    const int x = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX);
    const int y = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);

    for (size_t i = 0; i < SDL_arraysize(buttons); ++i) {
        if (SDL_GetGamepadButton(pad, buttons[i].button)) {
            held |= buttons[i].control;
        }
    }
    if (y <= -V2_JOY_AXIS_THRESHOLD) {
        held |= V2_HOST_PAD_UP;
    } else if (y >= V2_JOY_AXIS_THRESHOLD) {
        held |= V2_HOST_PAD_DOWN;
    }
    if (x <= -V2_JOY_AXIS_THRESHOLD) {
        held |= V2_HOST_PAD_LEFT;
    } else if (x >= V2_JOY_AXIS_THRESHOLD) {
        held |= V2_HOST_PAD_RIGHT;
    }
    if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >= TRIGGER_THRESHOLD) {
        held |= V2_HOST_PAD_LT;
    }
    if (SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >= TRIGGER_THRESHOLD) {
        held |= V2_HOST_PAD_RT;
    }
    return held;
}

v2_host_controls v2_gamepads_controls(const v2_gamepads *g)
{
    v2_host_controls held = 0;

    for (int i = 0; i < V2_GAMEPAD_MAX; ++i) {
        if (g->pad[i] != NULL) {
            held |= pad_controls(g->pad[i]);
        }
    }
    return held;
}

unsigned v2_gamepads_count(const v2_gamepads *g)
{
    unsigned n = 0;

    for (int i = 0; i < V2_GAMEPAD_MAX; ++i) {
        n += g->pad[i] != NULL ? 1u : 0u;
    }
    return n;
}
