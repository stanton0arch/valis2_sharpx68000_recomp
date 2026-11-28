/*
 * Host gamepads on the X68000 joystick ports.
 */
#include "frontend/gamepad.h"

#include "base/log.h"
#include "input/input.h"

#define LOG_TAG "input"

static int free_port(const v2_gamepads *g)
{
    for (int port = 0; port < V2_GAMEPAD_PORTS; ++port) {
        if (g->pad[port] == NULL) {
            return port;
        }
    }
    return -1;
}

static void attach(v2_gamepads *g, SDL_JoystickID id)
{
    const int port = free_port(g);
    SDL_Gamepad *pad;

    for (int i = 0; i < V2_GAMEPAD_PORTS; ++i) {
        if (g->pad[i] != NULL && g->id[i] == id) {
            return; /* already attached */
        }
    }
    if (port < 0) {
        V2_LOGI(LOG_TAG, "gamepad \"%s\" ignored: both joystick ports are taken",
                SDL_GetGamepadNameForID(id));
        return;
    }
    pad = SDL_OpenGamepad(id);
    if (pad == NULL) {
        V2_LOGW(LOG_TAG, "cannot open the gamepad \"%s\": %s", SDL_GetGamepadNameForID(id),
                SDL_GetError());
        return;
    }
    g->pad[port] = pad;
    g->id[port] = id;
    V2_LOGI(LOG_TAG, "gamepad \"%s\" on joystick port %d", SDL_GetGamepadName(pad), port + 1);
}

static void detach(v2_gamepads *g, SDL_JoystickID id)
{
    for (int port = 0; port < V2_GAMEPAD_PORTS; ++port) {
        if (g->pad[port] != NULL && g->id[port] == id) {
            V2_LOGI(LOG_TAG, "gamepad \"%s\" removed from joystick port %d",
                    SDL_GetGamepadName(g->pad[port]), port + 1);
            SDL_CloseGamepad(g->pad[port]);
            g->pad[port] = NULL;
            g->id[port] = 0;
        }
    }
}

void v2_gamepads_open(v2_gamepads *g)
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);

    SDL_zerop(g);
    if (ids == NULL) {
        return;
    }
    for (int i = 0; i < count; ++i) {
        attach(g, ids[i]);
    }
    SDL_free(ids);
}

void v2_gamepads_close(v2_gamepads *g)
{
    for (int port = 0; port < V2_GAMEPAD_PORTS; ++port) {
        if (g->pad[port] != NULL) {
            SDL_CloseGamepad(g->pad[port]);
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
    default:
        return false;
    }
}

uint8_t v2_gamepads_port(const v2_gamepads *g, unsigned port)
{
    SDL_Gamepad *pad;

    if (port >= V2_GAMEPAD_PORTS || g->pad[port] == NULL) {
        return V2_JOY_IDLE;
    }
    pad = g->pad[port];
    return v2_joy_port_byte(SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_UP),
                            SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN),
                            SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT),
                            SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT),
                            SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX),
                            SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY),
                            SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_SOUTH) ||
                                SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_WEST),
                            SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_EAST) ||
                                SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_NORTH));
}

void v2_gamepads_keys(const v2_gamepads *g, bool *start, bool *back)
{
    *start = false;
    *back = false;
    for (int port = 0; port < V2_GAMEPAD_PORTS; ++port) {
        if (g->pad[port] != NULL) {
            *start = *start || SDL_GetGamepadButton(g->pad[port], SDL_GAMEPAD_BUTTON_START);
            *back = *back || SDL_GetGamepadButton(g->pad[port], SDL_GAMEPAD_BUTTON_BACK);
        }
    }
}
