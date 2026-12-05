/*
 * The keys and buttons that control Yuko (bindings.h).
 */
#include "frontend/bindings.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/compiler.h"

static const char *const k_action_names[V2_ACTIONS] = {
    [V2_ACTION_JUMP] = "Jump",           [V2_ACTION_DOWN] = "Down",     [V2_ACTION_LEFT] = "Left",
    [V2_ACTION_RIGHT] = "Right",         [V2_ACTION_ATTACK] = "Attack", [V2_ACTION_MAGIC] = "Magic",
    [V2_ACTION_EQUIPMENT] = "Equipment",
};

/* The settings' names of the actions. */
static const char *const k_action_keys[V2_ACTIONS] = {
    [V2_ACTION_JUMP] = "jump",           [V2_ACTION_DOWN] = "down",     [V2_ACTION_LEFT] = "left",
    [V2_ACTION_RIGHT] = "right",         [V2_ACTION_ATTACK] = "attack", [V2_ACTION_MAGIC] = "magic",
    [V2_ACTION_EQUIPMENT] = "equipment",
};

static const char *const k_button_names[V2_PAD_BUTTONS] = {
    [V2_PAD_NONE] = "-", [V2_PAD_A] = "A",         [V2_PAD_B] = "B",   [V2_PAD_X] = "X",
    [V2_PAD_Y] = "Y",    [V2_PAD_LB] = "LB",       [V2_PAD_RB] = "RB", [V2_PAD_LT] = "LT",
    [V2_PAD_RT] = "RT",  [V2_PAD_START] = "Start", [V2_PAD_LS] = "LS", [V2_PAD_RS] = "RS",
};

/* The settings' names of the buttons. */
static const char *const k_button_keys[V2_PAD_BUTTONS] = {
    [V2_PAD_NONE] = "-", [V2_PAD_A] = "a",         [V2_PAD_B] = "b",   [V2_PAD_X] = "x",
    [V2_PAD_Y] = "y",    [V2_PAD_LB] = "lb",       [V2_PAD_RB] = "rb", [V2_PAD_LT] = "lt",
    [V2_PAD_RT] = "rt",  [V2_PAD_START] = "start", [V2_PAD_LS] = "ls", [V2_PAD_RS] = "rs",
};

/* The defaults; the attack's second key and the magic's first are X and Z, wherever they are. */
static const uint16_t k_default_keys[V2_ACTIONS][V2_BINDING_SLOTS] = {
    [V2_ACTION_JUMP] = {SDL_SCANCODE_UP, SDL_SCANCODE_KP_8},
    [V2_ACTION_DOWN] = {SDL_SCANCODE_DOWN, SDL_SCANCODE_KP_2},
    [V2_ACTION_LEFT] = {SDL_SCANCODE_LEFT, SDL_SCANCODE_KP_4},
    [V2_ACTION_RIGHT] = {SDL_SCANCODE_RIGHT, SDL_SCANCODE_KP_6},
    [V2_ACTION_ATTACK] = {SDL_SCANCODE_SPACE, 0},
    [V2_ACTION_MAGIC] = {0, 0},
    [V2_ACTION_EQUIPMENT] = {SDL_SCANCODE_RETURN, SDL_SCANCODE_KP_ENTER},
};

static const uint8_t k_default_buttons[V2_ACTIONS][V2_BINDING_SLOTS] = {
    [V2_ACTION_JUMP] = {V2_PAD_A, V2_PAD_LT},
    [V2_ACTION_DOWN] = {V2_PAD_NONE, V2_PAD_NONE},
    [V2_ACTION_LEFT] = {V2_PAD_NONE, V2_PAD_NONE},
    [V2_ACTION_RIGHT] = {V2_PAD_NONE, V2_PAD_NONE},
    [V2_ACTION_ATTACK] = {V2_PAD_B, V2_PAD_RT},
    [V2_ACTION_MAGIC] = {V2_PAD_X, V2_PAD_Y},
    [V2_ACTION_EQUIPMENT] = {V2_PAD_START, V2_PAD_NONE},
};

static bool valid_key(unsigned scancode)
{
    return scancode < SDL_SCANCODE_COUNT && !v2_bindings_key_refused(scancode);
}

/* The keys and buttons of the actions the player did not choose, then each given once only. */
static void settle(v2_bindings *b)
{
    bool key_seen[SDL_SCANCODE_COUNT];
    bool button_seen[V2_PAD_BUTTONS];

    for (unsigned a = 0; a < V2_ACTIONS; ++a) {
        if (!b->keys_chosen[a]) {
            memcpy(b->keys[a], k_default_keys[a], sizeof b->keys[a]);
            if (a == V2_ACTION_ATTACK) {
                b->keys[a][1] = b->layout_x;
            } else if (a == V2_ACTION_MAGIC) {
                b->keys[a][0] = b->layout_z;
            }
        }
        if (!b->buttons_chosen[a]) {
            memcpy(b->buttons[a], k_default_buttons[a], sizeof b->buttons[a]);
        }
    }
    /* A key or a button twice: kept where the player chose it, else where it comes first. */
    memset(key_seen, 0, sizeof key_seen);
    memset(button_seen, 0, sizeof button_seen);
    for (int pass = 0; pass < 2; ++pass) {
        for (unsigned a = 0; a < V2_ACTIONS; ++a) {
            for (unsigned s = 0; s < V2_BINDING_SLOTS; ++s) {
                if (b->keys_chosen[a] == (pass == 0) && b->keys[a][s] != 0) {
                    const unsigned k = b->keys[a][s];

                    if (!valid_key(k) || key_seen[k]) {
                        b->keys[a][s] = 0;
                    } else {
                        key_seen[k] = true;
                    }
                }
                if (b->buttons_chosen[a] == (pass == 0) && b->buttons[a][s] != V2_PAD_NONE) {
                    const unsigned p = b->buttons[a][s];

                    if (p >= V2_PAD_BUTTONS || button_seen[p]) {
                        b->buttons[a][s] = V2_PAD_NONE;
                    } else {
                        button_seen[p] = true;
                    }
                }
            }
        }
    }
}

void v2_bindings_default(v2_bindings *b)
{
    memset(b, 0, sizeof *b);
    b->layout_x = SDL_SCANCODE_X;
    b->layout_z = SDL_SCANCODE_Z;
    settle(b);
}

void v2_bindings_set_layout(v2_bindings *b, unsigned x, unsigned z)
{
    b->layout_x = (uint16_t)(valid_key(x) ? x : SDL_SCANCODE_X);
    b->layout_z = (uint16_t)(valid_key(z) && z != b->layout_x ? z : SDL_SCANCODE_Z);
    if (b->layout_z == b->layout_x) {
        b->layout_x = SDL_SCANCODE_X;
        b->layout_z = SDL_SCANCODE_Z;
    }
    settle(b);
}

void v2_bindings_reset(v2_bindings *b)
{
    memset(b->keys_chosen, 0, sizeof b->keys_chosen);
    memset(b->buttons_chosen, 0, sizeof b->buttons_chosen);
    settle(b);
}

const char *v2_action_name(v2_action action)
{
    return action < V2_ACTIONS ? k_action_names[action] : "?";
}

const char *v2_pad_button_name(unsigned button)
{
    return button < V2_PAD_BUTTONS ? k_button_names[button] : "?";
}

bool v2_bindings_find_key(const v2_bindings *b, unsigned scancode, v2_action *action,
                          unsigned *slot)
{
    if (scancode == 0) {
        return false;
    }
    for (unsigned a = 0; a < V2_ACTIONS; ++a) {
        for (unsigned s = 0; s < V2_BINDING_SLOTS; ++s) {
            if (b->keys[a][s] == scancode) {
                *action = (v2_action)a;
                *slot = s;
                return true;
            }
        }
    }
    return false;
}

bool v2_bindings_find_button(const v2_bindings *b, unsigned button, v2_action *action,
                             unsigned *slot)
{
    if (button == V2_PAD_NONE) {
        return false;
    }
    for (unsigned a = 0; a < V2_ACTIONS; ++a) {
        for (unsigned s = 0; s < V2_BINDING_SLOTS; ++s) {
            if (b->buttons[a][s] == button) {
                *action = (v2_action)a;
                *slot = s;
                return true;
            }
        }
    }
    return false;
}

bool v2_bindings_key_refused(unsigned scancode)
{
    return scancode == SDL_SCANCODE_UNKNOWN || scancode == SDL_SCANCODE_ESCAPE ||
           scancode == SDL_SCANCODE_LGUI || scancode == SDL_SCANCODE_RGUI;
}

const char *v2_bindings_button_use(unsigned button)
{
    return button == V2_PAD_LB || button == V2_PAD_RB ? "no longer opens the savestates" : NULL;
}

bool v2_bindings_empty(const v2_bindings *b, v2_binding_device device, v2_action action)
{
    for (unsigned s = 0; s < V2_BINDING_SLOTS; ++s) {
        if (device == V2_BINDING_KEYBOARD ? b->keys[action][s] != 0
                                          : b->buttons[action][s] != V2_PAD_NONE) {
            return false;
        }
    }
    return true;
}

v2_binding_change v2_bindings_set_key(v2_bindings *b, v2_action action, unsigned slot,
                                      unsigned scancode)
{
    v2_binding_change change = {false, false, action, false};

    if (action >= V2_ACTIONS || slot >= V2_BINDING_SLOTS || !valid_key(scancode) ||
        b->keys[action][slot] == scancode) {
        return change;
    }
    for (unsigned a = 0; a < V2_ACTIONS; ++a) {
        for (unsigned s = 0; s < V2_BINDING_SLOTS; ++s) {
            if (b->keys[a][s] == scancode) {
                b->keys[a][s] = 0;
                b->keys_chosen[a] = true; /* what it has left */
                change.taken = true;
                change.taken_from = (v2_action)a;
            }
        }
    }
    b->keys[action][slot] = (uint16_t)scancode;
    b->keys_chosen[action] = true;
    change.changed = true;
    change.left_empty = change.taken && change.taken_from != action &&
                        v2_bindings_empty(b, V2_BINDING_KEYBOARD, change.taken_from);
    return change;
}

v2_binding_change v2_bindings_set_button(v2_bindings *b, v2_action action, unsigned slot,
                                         unsigned button)
{
    v2_binding_change change = {false, false, action, false};

    if (action >= V2_ACTIONS || slot >= V2_BINDING_SLOTS || button == V2_PAD_NONE ||
        button >= V2_PAD_BUTTONS || b->buttons[action][slot] == button) {
        return change;
    }
    for (unsigned a = 0; a < V2_ACTIONS; ++a) {
        for (unsigned s = 0; s < V2_BINDING_SLOTS; ++s) {
            if (b->buttons[a][s] == button) {
                b->buttons[a][s] = V2_PAD_NONE;
                b->buttons_chosen[a] = true;
                change.taken = true;
                change.taken_from = (v2_action)a;
            }
        }
    }
    b->buttons[action][slot] = (uint8_t)button;
    b->buttons_chosen[action] = true;
    change.changed = true;
    change.left_empty = change.taken && change.taken_from != action &&
                        v2_bindings_empty(b, V2_BINDING_GAMEPAD, change.taken_from);
    return change;
}

bool v2_bindings_clear(v2_bindings *b, v2_binding_device device, v2_action action, unsigned slot)
{
    if (action >= V2_ACTIONS || slot >= V2_BINDING_SLOTS) {
        return false;
    }
    if (device == V2_BINDING_KEYBOARD) {
        if (b->keys[action][slot] == 0) {
            return false;
        }
        b->keys[action][slot] = 0;
        b->keys_chosen[action] = true;
        return true;
    }
    if (b->buttons[action][slot] == V2_PAD_NONE) {
        return false;
    }
    b->buttons[action][slot] = V2_PAD_NONE;
    b->buttons_chosen[action] = true;
    return true;
}

/* Text added at out + *length, the length kept within capacity - 1. */
static void append(char *out, size_t capacity, size_t *length, const char *format, ...)
    V2_PRINTF_LIKE(4, 5);

static void append(char *out, size_t capacity, size_t *length, const char *format, ...)
{
    va_list args;
    int n;

    if (*length + 1 >= capacity) {
        return;
    }
    va_start(args, format);
    n = vsnprintf(out + *length, capacity - *length, format, args);
    va_end(args);
    if (n > 0) {
        *length = *length + (size_t)n < capacity ? *length + (size_t)n : capacity - 1;
    }
}

size_t v2_bindings_format(const v2_bindings *b, char *out, size_t capacity)
{
    size_t length = 0;

    if (capacity == 0) {
        return 0;
    }
    out[0] = '\0';
    for (unsigned a = 0; a < V2_ACTIONS; ++a) {
        if (b->keys_chosen[a]) {
            append(out, capacity, &length, "keys_%s = \"%u %u\"\n", k_action_keys[a],
                   (unsigned)b->keys[a][0], (unsigned)b->keys[a][1]);
        } else {
            append(out, capacity, &length, "keys_%s = \"default\"\n", k_action_keys[a]);
        }
    }
    for (unsigned a = 0; a < V2_ACTIONS; ++a) {
        if (b->buttons_chosen[a]) {
            append(out, capacity, &length, "buttons_%s = \"%s %s\"\n", k_action_keys[a],
                   k_button_keys[b->buttons[a][0]], k_button_keys[b->buttons[a][1]]);
        } else {
            append(out, capacity, &length, "buttons_%s = \"default\"\n", k_action_keys[a]);
        }
    }
    return length;
}

/* A slot's key: a scancode, 0 for none. */
static bool parse_key(const char **text, uint16_t *out)
{
    char *end = NULL;
    unsigned long value;

    while (**text == ' ') {
        ++*text;
    }
    if (**text < '0' || **text > '9') {
        return false;
    }
    value = strtoul(*text, &end, 10);
    if (end == *text || (value != 0 && !valid_key((unsigned)value)) ||
        value >= SDL_SCANCODE_COUNT) {
        return false;
    }
    *out = (uint16_t)value;
    *text = end;
    return true;
}

/* A slot's button: its settings' name, "-" for none. */
static bool parse_button(const char **text, uint8_t *out)
{
    size_t length = 0;

    while (**text == ' ') {
        ++*text;
    }
    while ((*text)[length] != '\0' && (*text)[length] != ' ') {
        ++length;
    }
    for (unsigned p = 0; p < V2_PAD_BUTTONS; ++p) {
        if (strlen(k_button_keys[p]) == length && strncmp(*text, k_button_keys[p], length) == 0) {
            *out = (uint8_t)p;
            *text += length;
            return true;
        }
    }
    return false;
}

void v2_bindings_parse(v2_bindings *b, const char *(*value_of)(void *context, const char *key),
                       void *context)
{
    char key[32];

    for (unsigned a = 0; a < V2_ACTIONS; ++a) {
        const char *value;

        snprintf(key, sizeof key, "keys_%s", k_action_keys[a]);
        value = value_of(context, key);
        if (value != NULL && strcmp(value, "default") == 0) {
            b->keys_chosen[a] = false;
        } else if (value != NULL) {
            uint16_t keys[V2_BINDING_SLOTS];
            bool ok = true;

            for (unsigned s = 0; s < V2_BINDING_SLOTS && ok; ++s) {
                ok = parse_key(&value, &keys[s]);
            }
            if (ok && *value == '\0') {
                memcpy(b->keys[a], keys, sizeof keys);
                b->keys_chosen[a] = true;
            }
        }
        snprintf(key, sizeof key, "buttons_%s", k_action_keys[a]);
        value = value_of(context, key);
        if (value != NULL && strcmp(value, "default") == 0) {
            b->buttons_chosen[a] = false;
        } else if (value != NULL) {
            uint8_t buttons[V2_BINDING_SLOTS];
            bool ok = true;

            for (unsigned s = 0; s < V2_BINDING_SLOTS && ok; ++s) {
                ok = parse_button(&value, &buttons[s]);
            }
            if (ok && *value == '\0') {
                memcpy(b->buttons[a], buttons, sizeof buttons);
                b->buttons_chosen[a] = true;
            }
        }
    }
    settle(b);
}

bool v2_bindings_equal(const v2_bindings *a, const v2_bindings *b)
{
    return memcmp(a->keys, b->keys, sizeof a->keys) == 0 &&
           memcmp(a->buttons, b->buttons, sizeof a->buttons) == 0 &&
           memcmp(a->keys_chosen, b->keys_chosen, sizeof a->keys_chosen) == 0 &&
           memcmp(a->buttons_chosen, b->buttons_chosen, sizeof a->buttons_chosen) == 0;
}
