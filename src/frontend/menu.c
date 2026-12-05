/*
 * The program's menu: its pages, the keys that move through them, its
 * picture.
 */
#include "frontend/menu.h"

#include <stdio.h>
#include <string.h>

#include "font/cgrom.h"
#include "lang/sjis.h"

typedef enum page_id {
    PAGE_START,
    PAGE_NEW_GAME,
    PAGE_CONTINUE, /* the thumbnails of the games */
    PAGE_DELETE,   /* the question before a game is deleted */
    PAGE_SETTINGS, /* from the start menu: the program's settings */
    PAGE_GAME,     /* over a game */
    PAGE_GAME_SETTINGS,
    PAGE_GAME_CHEATS,
    PAGE_TUTORIAL,          /* over a game: its pages (v2_menu.tutorial_page) */
    PAGE_GAME_SAVESTATES,   /* over a game: to save or to load */
    PAGE_SLOTS,             /* the thumbnails of the slots (v2_menu.slots_save) */
    PAGE_SLOT_REPLACE,      /* the question before a savestate is replaced */
    PAGE_SLOT_DELETE,       /* the question before a savestate is deleted */
    PAGE_CONTROLS,          /* the keys and buttons of Yuko's actions (from the settings) */
    PAGE_CONTROLS_RESET     /* the question before they are all back to their defaults */
} page_id;

typedef enum item_id {
    ITEM_NEW_GAME,
    ITEM_CONTINUE,
    ITEM_MUSIC,
    ITEM_SETTINGS,
    ITEM_QUIT,
    ITEM_RESUME,
    ITEM_CHEATS,
    ITEM_END_GAME,
    ITEM_GAMEPLAY, /* the choices, from here to ITEM_DISPLAY */
    ITEM_LANGUAGE,
    ITEM_OPENING,
    ITEM_SAVESTATES_ON,
    ITEM_CHEATS_ON,
    ITEM_ACT,
    ITEM_FULL_EQUIPMENT,
    ITEM_VOLUME,
    ITEM_DISPLAY,
    ITEM_LAUNCH,
    ITEM_BACK,
    ITEM_REFILL_HEALTH,
    ITEM_END_SCENE,
    ITEM_NO,
    ITEM_YES,
    ITEM_TUTORIAL,
    ITEM_SAVESTATES,
    ITEM_SAVE,
    ITEM_LOAD,
    ITEM_CONTROLS
} item_id;

static const char *const k_labels[] = {
    [ITEM_NEW_GAME] = "New game",
    [ITEM_CONTINUE] = "Continue",
    [ITEM_MUSIC] = "Music mode",
    [ITEM_SETTINGS] = "Settings",
    [ITEM_QUIT] = "Quit",
    [ITEM_RESUME] = "Resume",
    [ITEM_CHEATS] = "Cheats",
    [ITEM_END_GAME] = "Return to the main menu",
    [ITEM_GAMEPLAY] = "Gameplay",
    [ITEM_LANGUAGE] = "Language",
    [ITEM_OPENING] = "Opening",
    [ITEM_SAVESTATES_ON] = "Savestates",
    [ITEM_CHEATS_ON] = "Cheats",
    [ITEM_ACT] = "  Start at act",
    [ITEM_FULL_EQUIPMENT] = "  Full equipment",
    [ITEM_VOLUME] = "Volume",
    [ITEM_DISPLAY] = "Display",
    [ITEM_LAUNCH] = "Launch the game",
    [ITEM_BACK] = "Back",
    [ITEM_REFILL_HEALTH] = "Refill the health",
    [ITEM_END_SCENE] = "End the scene",
    [ITEM_NO] = "No",
    [ITEM_YES] = "Yes",
    [ITEM_TUTORIAL] = "Tutorial",
    [ITEM_SAVESTATES] = "Savestates",
    [ITEM_SAVE] = "Save",
    [ITEM_LOAD] = "Load",
    [ITEM_CONTROLS] = "Controls",
};

typedef struct page_def {
    const char *title;
    const char *question; /* above the lines, or NULL */
} page_def;

static const page_def k_pages[] = {
    [PAGE_START] = {"VALIS II", NULL},
    [PAGE_NEW_GAME] = {"NEW GAME", NULL},
    [PAGE_CONTINUE] = {"CONTINUE", NULL},
    [PAGE_DELETE] = {"DELETE THIS GAME", "It cannot be undone."},
    [PAGE_SETTINGS] = {"SETTINGS", NULL},
    [PAGE_GAME] = {"PAUSE", NULL},
    [PAGE_GAME_SETTINGS] = {"SETTINGS", NULL},
    [PAGE_GAME_CHEATS] = {"CHEATS", NULL},
    [PAGE_TUTORIAL] = {"TUTORIAL", NULL},
    [PAGE_GAME_SAVESTATES] = {"SAVESTATES", NULL},
    [PAGE_SLOTS] = {"SAVESTATES", NULL},                       /* (page_title: its mode) */
    [PAGE_SLOT_REPLACE] = {"REPLACE", "It cannot be undone."}, /* (page_title: its number) */
    [PAGE_SLOT_DELETE] = {"DELETE", "It cannot be undone."},
    [PAGE_CONTROLS] = {"CONTROLS", NULL},
    [PAGE_CONTROLS_RESET] = {"RESET THE CONTROLS", "The default keys and buttons again."},
};

enum { ITEMS_MAX = 10 };

/* The tutorial's panel and its text, in the menu's dots. */
enum {
    TUTORIAL_X = 16,
    TUTORIAL_Y = 8,
    TUTORIAL_W = V2_MENU_WIDTH - 2 * TUTORIAL_X,
    TUTORIAL_H = 336,
    TUTORIAL_TEXT_X = TUTORIAL_X + 16,
    TUTORIAL_TEXT_W = TUTORIAL_W - 32,
    TUTORIAL_TEXT_Y = TUTORIAL_Y + 38,
    TUTORIAL_TEXT_H = TUTORIAL_Y + TUTORIAL_H - 8 - TUTORIAL_TEXT_Y
};

/* The page of the controls: a line an action, then two of its own; four columns. */
enum {
    CONTROLS_COLUMNS = 2 * V2_BINDING_SLOTS, /* the keyboard's slots, then the gamepad's */
    CONTROLS_RESET_ROW = V2_ACTIONS,
    CONTROLS_BACK_ROW = V2_ACTIONS + 1,
    CONTROLS_ROWS = V2_ACTIONS + 2
};

/* Over a game with a tutorial. */
static bool has_tutorial(const v2_menu *m)
{
    return m->in_game && m->game != NULL && m->tutorial != NULL && m->tutorial->loaded;
}

/* Over a game with savestates, given its slots. */
static bool has_slots(const v2_menu *m)
{
    return m->in_game && m->game != NULL && m->game->savestates && m->slots != NULL;
}

/* A page of the savestates. */
static bool slots_page(unsigned page)
{
    return page == PAGE_GAME_SAVESTATES || page == PAGE_SLOTS || page == PAGE_SLOT_REPLACE ||
           page == PAGE_SLOT_DELETE;
}

/* The lines of a page, as things stand (the cheats of a game, its own lines of a new game). */
static unsigned items_of(const v2_menu *m, page_id page, item_id out[ITEMS_MAX])
{
    unsigned n = 0;

    switch (page) {
    case PAGE_START:
        out[n++] = ITEM_NEW_GAME;
        out[n++] = ITEM_CONTINUE;
        out[n++] = ITEM_MUSIC;
        out[n++] = ITEM_SETTINGS;
        out[n++] = ITEM_QUIT;
        break;
    case PAGE_NEW_GAME:
        out[n++] = ITEM_GAMEPLAY;
        out[n++] = ITEM_LANGUAGE;
        out[n++] = ITEM_OPENING;
        out[n++] = ITEM_SAVESTATES_ON;
        out[n++] = ITEM_CHEATS_ON;
        if (m->new_game.cheats) {
            out[n++] = ITEM_ACT;
            out[n++] = ITEM_FULL_EQUIPMENT;
        }
        out[n++] = ITEM_LAUNCH;
        out[n++] = ITEM_BACK;
        break;
    case PAGE_CONTINUE:
        break; /* the thumbnails */
    case PAGE_DELETE:
        out[n++] = ITEM_NO;
        out[n++] = ITEM_YES;
        break;
    case PAGE_SETTINGS:
        out[n++] = ITEM_VOLUME;
        out[n++] = ITEM_DISPLAY;
        out[n++] = ITEM_CONTROLS;
        out[n++] = ITEM_BACK;
        break;
    case PAGE_GAME:
        out[n++] = ITEM_RESUME;
        if (has_tutorial(m)) {
            out[n++] = ITEM_TUTORIAL;
        }
        if (has_slots(m)) {
            out[n++] = ITEM_SAVESTATES;
        }
        out[n++] = ITEM_SETTINGS;
        if (m->game != NULL && m->game->cheats) {
            out[n++] = ITEM_CHEATS;
        }
        out[n++] = ITEM_END_GAME;
        out[n++] = ITEM_QUIT;
        break;
    case PAGE_GAME_SETTINGS:
        if (m->game != NULL) {
            out[n++] = ITEM_GAMEPLAY;
        }
        out[n++] = ITEM_VOLUME;
        out[n++] = ITEM_DISPLAY;
        out[n++] = ITEM_CONTROLS;
        out[n++] = ITEM_BACK;
        break;
    case PAGE_GAME_CHEATS:
        out[n++] = ITEM_REFILL_HEALTH;
        out[n++] = ITEM_END_SCENE;
        out[n++] = ITEM_BACK;
        break;
    case PAGE_TUTORIAL:
        break; /* its own pages */
    case PAGE_GAME_SAVESTATES:
        out[n++] = ITEM_SAVE;
        out[n++] = ITEM_LOAD;
        out[n++] = ITEM_BACK;
        break;
    case PAGE_SLOTS:
        break; /* the thumbnails */
    case PAGE_SLOT_REPLACE:
    case PAGE_SLOT_DELETE:
    case PAGE_CONTROLS_RESET:
        out[n++] = ITEM_NO;
        out[n++] = ITEM_YES;
        break;
    case PAGE_CONTROLS:
        break; /* its own lines */
    }
    return n;
}

/* The line of a page that is an item (0 when it has none). */
static unsigned cursor_of(const v2_menu *m, page_id page, item_id item)
{
    item_id items[ITEMS_MAX];
    const unsigned count = items_of(m, page, items);

    for (unsigned i = 0; i < count; ++i) {
        if (items[i] == item) {
            return i;
        }
    }
    return 0;
}

/* A line that cannot be chosen: "Continue" without a game. */
static bool disabled(const v2_menu *m, item_id item)
{
    return item == ITEM_CONTINUE && m->game_count == 0;
}

unsigned v2_menu_act_stage(unsigned act)
{
    return v2_game_act_stage(act);
}

void v2_menu_init(v2_menu *m, v2_settings *settings, const char *version)
{
    memset(m, 0, sizeof *m);
    m->settings = settings;
    m->version = version;
    v2_game_default(&m->new_game);
    v2_menu_set_shortcuts(m, "L / LB", "S / RB");
}

void v2_menu_add_language(v2_menu *m, const char *code, const char *name)
{
    unsigned at;

    if (m->language_count == V2_MENU_LANGUAGES || strlen(code) >= V2_SETTINGS_CODE) {
        return;
    }
    for (unsigned i = 0; i < m->language_count; ++i) {
        if (strcmp(m->languages[i].code, code) == 0) {
            return;
        }
    }
    at = m->language_count;
    while (at > 0 && strcmp(m->languages[at - 1].name, name) > 0) {
        m->languages[at] = m->languages[at - 1];
        --at;
    }
    snprintf(m->languages[at].code, sizeof m->languages[at].code, "%s", code);
    snprintf(m->languages[at].name, sizeof m->languages[at].name, "%s", name);
    ++m->language_count;
}

void v2_menu_set_games(v2_menu *m, const v2_menu_game *games, unsigned count)
{
    m->games = count != 0 ? games : NULL;
    m->game_count = m->games != NULL ? count : 0;
    if (m->chosen >= m->game_count) {
        m->chosen = m->game_count != 0 ? m->game_count - 1u : 0;
    }
    if (m->game_count == 0) {
        if (m->page == PAGE_CONTINUE || m->page == PAGE_DELETE) {
            m->page = PAGE_START;
            m->cursor = 0;
        } else if (m->page == PAGE_START && m->cursor == 1u) {
            m->cursor = 0; /* "Continue" cannot be chosen any more */
        }
    }
}

void v2_menu_open(v2_menu *m, bool in_game, v2_game *game)
{
    m->in_game = in_game;
    m->game = in_game ? game : NULL;
    m->page = in_game ? PAGE_GAME : PAGE_START;
    m->cursor = 0;
    m->back_cursor = 0;
    m->message[0] = '\0';
    m->slots_quick = false;
    m->waiting = V2_MENU_WAIT_NONE;
}

void v2_menu_set_message(v2_menu *m, const char *message)
{
    snprintf(m->message, sizeof m->message, "%s", message);
}

void v2_menu_set_artwork(v2_menu *m, int width, int height)
{
    const bool some = width > 0 && height > 0;

    m->artwork_width = some ? width : 0;
    m->artwork_height = some ? height : 0;
}

void v2_menu_set_tutorial(v2_menu *m, const v2_tutorial *tutorial, const v2_facts *facts)
{
    m->tutorial = tutorial;
    m->facts = facts;
    m->tutorial_page = V2_TUTORIAL_CONTENTS;
    m->tutorial_topic = 1;
    m->tutorial_scroll = 0;
    if (m->page == PAGE_TUTORIAL && !has_tutorial(m)) {
        m->page = m->in_game ? PAGE_GAME : PAGE_START;
        m->cursor = 0;
    }
}

void v2_menu_set_slots(v2_menu *m, const v2_menu_slot *slots)
{
    m->slots = slots;
    if (m->slot >= V2_SAVESTATE_SLOTS) {
        m->slot = 0;
    }
    if (slots_page(m->page) && !has_slots(m)) {
        m->page = m->in_game ? PAGE_GAME : PAGE_START;
        m->cursor = 0;
    }
}

bool v2_menu_has_slots(const v2_menu *m)
{
    return has_slots(m);
}

/* A slot that can be loaded. */
static bool slot_loadable(const v2_menu *m, unsigned slot)
{
    return slot < V2_SAVESTATE_SLOTS && m->slots[slot].savestate.used && m->slots[slot].usable;
}

/*
 * The slot the grid starts at: to save, the first empty one, else the one
 * made first; to load, the one made last that can be loaded.
 */
static unsigned first_slot(const v2_menu *m, bool save)
{
    unsigned best = V2_SAVESTATE_SLOTS;

    for (unsigned i = 0; i < V2_SAVESTATE_SLOTS; ++i) {
        const v2_savestate *s = &m->slots[i].savestate;

        if (save) {
            if (!s->used) {
                return i;
            }
            if (best == V2_SAVESTATE_SLOTS || s->made < m->slots[best].savestate.made) {
                best = i;
            }
        } else if (slot_loadable(m, i) &&
                   (best == V2_SAVESTATE_SLOTS || s->made > m->slots[best].savestate.made)) {
            best = i;
        }
    }
    return best < V2_SAVESTATE_SLOTS ? best : 0;
}

/* The grid of the slots, to save in one or to load one. */
static void open_slots(v2_menu *m, bool save, bool quick)
{
    if (!slots_page(m->page)) {
        m->back_cursor = m->cursor;
    }
    m->page = PAGE_SLOTS;
    m->cursor = 0;
    m->slots_save = save;
    m->slots_quick = quick;
    m->slot = first_slot(m, save);
}

void v2_menu_show_slots(v2_menu *m, bool save, bool quick)
{
    if (has_slots(m)) {
        m->message[0] = '\0';
        open_slots(m, save, quick);
    }
}

static const page_def *page_of(const v2_menu *m)
{
    return &k_pages[m->page];
}

/* The line chosen of the page (ITEM_BACK when it has none). */
static item_id item_at(const v2_menu *m)
{
    item_id items[ITEMS_MAX];
    const unsigned count = items_of(m, (page_id)m->page, items);

    return m->cursor < count ? items[m->cursor] : ITEM_BACK;
}

/*
 * The page a page goes back to: the thumbnails for their questions, the page
 * of the savestates for their grid, else the menu's root.
 */
static void go_back(v2_menu *m)
{
    switch (m->page) {
    case PAGE_DELETE:
        m->page = PAGE_CONTINUE;
        return;
    case PAGE_SLOT_REPLACE:
    case PAGE_SLOT_DELETE:
        m->page = PAGE_SLOTS;
        return;
    case PAGE_SLOTS:
        m->page = PAGE_GAME_SAVESTATES;
        m->cursor = cursor_of(m, PAGE_GAME_SAVESTATES, m->slots_save ? ITEM_SAVE : ITEM_LOAD);
        return;
    case PAGE_GAME_SAVESTATES:
        m->page = PAGE_GAME;
        m->cursor = cursor_of(m, PAGE_GAME, ITEM_SAVESTATES);
        return;
    case PAGE_CONTROLS:
        m->page = m->in_game ? PAGE_GAME_SETTINGS : PAGE_SETTINGS;
        m->cursor = cursor_of(m, (page_id)m->page, ITEM_CONTROLS);
        m->waiting = V2_MENU_WAIT_NONE;
        return;
    case PAGE_CONTROLS_RESET:
        m->page = PAGE_CONTROLS;
        m->cursor = CONTROLS_RESET_ROW;
        return;
    default:
        m->page = m->in_game ? PAGE_GAME : PAGE_START;
        m->cursor = m->back_cursor;
        return;
    }
}

/* The title of the page shown: some say what they are about. */
static const char *page_title(const v2_menu *m, char *out, size_t capacity)
{
    switch (m->page) {
    case PAGE_SLOTS:
        return m->slots_save ? "SAVESTATES: SAVE" : "SAVESTATES: LOAD";
    case PAGE_SLOT_REPLACE:
        snprintf(out, capacity, "REPLACE SAVESTATE %u", m->slot + 1u);
        return out;
    case PAGE_SLOT_DELETE:
        snprintf(out, capacity, "DELETE SAVESTATE %u", m->slot + 1u);
        return out;
    default:
        return page_of(m)->title;
    }
}

static void go_to(v2_menu *m, page_id page, unsigned cursor)
{
    m->back_cursor = m->cursor;
    m->page = page;
    m->cursor = cursor;
}

/* ---------------------------------------------------------------------------------------------
 * The choices
 */

static int language_index(const v2_menu *m, const char *code)
{
    for (unsigned i = 0; i < m->language_count; ++i) {
        if (strcmp(m->languages[i].code, code) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static const char *language_name(const v2_menu *m, const char *code)
{
    const int i = language_index(m, code);

    return i >= 0 ? m->languages[i].name : code;
}

/* Steps through n choices, wrapping round. */
static unsigned step(unsigned value, unsigned n, int direction)
{
    if (n == 0) {
        return 0;
    }
    return direction < 0 ? (value + n - 1u) % n : (value + 1u) % n;
}

static void change_language(v2_menu *m, char *language, size_t capacity, int direction)
{
    const int i = language_index(m, language);
    unsigned next;

    if (m->language_count == 0) {
        return;
    }
    next = i < 0 ? 0 : step((unsigned)i, m->language_count, direction);
    snprintf(language, capacity, "%s", m->languages[next].code);
}

/* The new game's choices, from those of the last one: no cheats. */
static void new_game_choices(v2_menu *m)
{
    const v2_settings *s = m->settings;

    v2_game_default(&m->new_game);
    m->new_game.enhanced_gameplay = s->enhanced_gameplay;
    snprintf(m->new_game.language, sizeof m->new_game.language, "%s", s->language);
    m->new_game.skip_opening = s->skip_opening;
    m->new_game.savestates = s->savestates;
}

/* A choice changed (direction -1 or +1; wrap: the confirm key, which goes round). */
static v2_menu_event change(v2_menu *m, item_id item, int direction, bool wrap)
{
    v2_settings *s = m->settings;
    v2_game *g = &m->new_game;

    switch (item) {
    case ITEM_GAMEPLAY:
        if (m->page == PAGE_NEW_GAME) {
            g->enhanced_gameplay = !g->enhanced_gameplay;
            return V2_MENU_EVENT_NONE;
        }
        if (m->game != NULL) {
            m->game->enhanced_gameplay = !m->game->enhanced_gameplay;
            return V2_MENU_EVENT_GAMEPLAY;
        }
        return V2_MENU_EVENT_NONE;
    case ITEM_LANGUAGE:
        change_language(m, g->language, sizeof g->language, direction);
        return V2_MENU_EVENT_NONE;
    case ITEM_OPENING:
        g->skip_opening = !g->skip_opening;
        return V2_MENU_EVENT_NONE;
    case ITEM_SAVESTATES_ON:
        g->savestates = !g->savestates;
        return V2_MENU_EVENT_NONE;
    case ITEM_CHEATS_ON:
        g->cheats = !g->cheats;
        return V2_MENU_EVENT_NONE;
    case ITEM_ACT:
        g->start_act = step(g->start_act - 1u, V2_MENU_ACTS, direction) + 1u;
        return V2_MENU_EVENT_NONE;
    case ITEM_FULL_EQUIPMENT:
        g->full_equipment = !g->full_equipment;
        return V2_MENU_EVENT_NONE;
    case ITEM_VOLUME:
        if (direction > 0) {
            s->volume = s->volume >= 100 ? (wrap ? 0 : 100) : s->volume + V2_SETTINGS_VOLUME_STEP;
        } else {
            s->volume = s->volume == 0 ? 0 : s->volume - V2_SETTINGS_VOLUME_STEP;
        }
        return V2_MENU_EVENT_SETTINGS;
    case ITEM_DISPLAY:
        s->fullscreen = !s->fullscreen;
        return V2_MENU_EVENT_SETTINGS;
    default:
        return V2_MENU_EVENT_NONE;
    }
}

static bool is_choice(item_id item)
{
    return item >= ITEM_GAMEPLAY && item <= ITEM_DISPLAY;
}

/* The value shown for a choice, or NULL. */
static const char *value_of(const v2_menu *m, item_id item, char *out, size_t capacity)
{
    const v2_settings *s = m->settings;
    const v2_game *g = &m->new_game;

    switch (item) {
    case ITEM_GAMEPLAY: {
        const bool enhanced = m->page == PAGE_NEW_GAME
                                  ? g->enhanced_gameplay
                                  : (m->game != NULL ? m->game->enhanced_gameplay : true);

        return enhanced ? "Enhanced" : "Classic";
    }
    case ITEM_LANGUAGE:
        return language_name(m, g->language);
    case ITEM_OPENING:
        return g->skip_opening ? "Skipped" : "Played";
    case ITEM_SAVESTATES_ON:
        return g->savestates ? "Yes" : "No";
    case ITEM_CHEATS_ON:
        return g->cheats ? "Yes" : "No";
    case ITEM_ACT:
        snprintf(out, capacity, "%u", g->start_act);
        return out;
    case ITEM_FULL_EQUIPMENT:
        return g->full_equipment ? "On" : "Off";
    case ITEM_VOLUME:
        if (s->volume == 0) {
            return "Muted";
        }
        snprintf(out, capacity, "%u %%", s->volume);
        return out;
    case ITEM_DISPLAY:
        return s->fullscreen ? "Fullscreen" : "Window";
    default:
        return NULL;
    }
}

/* ---------------------------------------------------------------------------------------------
 * Keys
 */

static v2_menu_event choose(v2_menu *m, item_id item)
{
    switch (item) {
    case ITEM_NEW_GAME:
        new_game_choices(m);
        go_to(m, PAGE_NEW_GAME, 0);
        return V2_MENU_EVENT_NONE;
    case ITEM_CONTINUE:
        if (m->game_count != 0) {
            go_to(m, PAGE_CONTINUE, 0);
            m->chosen = 0; /* the one left last */
        }
        return V2_MENU_EVENT_NONE;
    case ITEM_MUSIC:
        return V2_MENU_EVENT_MUSIC_MODE;
    case ITEM_SETTINGS:
        go_to(m, m->in_game ? PAGE_GAME_SETTINGS : PAGE_SETTINGS, 0);
        return V2_MENU_EVENT_NONE;
    case ITEM_QUIT:
        return V2_MENU_EVENT_QUIT;
    case ITEM_RESUME:
        return V2_MENU_EVENT_RESUME;
    case ITEM_TUTORIAL:
        go_to(m, PAGE_TUTORIAL, 0);
        m->tutorial_page = V2_TUTORIAL_CONTENTS; /* the topic read last chosen */
        m->tutorial_scroll = 0;
        return V2_MENU_EVENT_NONE;
    case ITEM_CHEATS:
        go_to(m, PAGE_GAME_CHEATS, 0);
        return V2_MENU_EVENT_NONE;
    case ITEM_SAVESTATES:
        go_to(m, PAGE_GAME_SAVESTATES, 0);
        return V2_MENU_EVENT_NONE;
    case ITEM_SAVE:
    case ITEM_LOAD:
        open_slots(m, item == ITEM_SAVE, false);
        return V2_MENU_EVENT_NONE;
    case ITEM_CONTROLS:
        /* (not go_to: the root's line to come back to is kept; back finds this one again) */
        m->page = PAGE_CONTROLS;
        m->cursor = 0;
        m->controls_column = 0;
        m->waiting = V2_MENU_WAIT_NONE;
        return V2_MENU_EVENT_NONE;
    case ITEM_END_GAME:
        return V2_MENU_EVENT_END_GAME;
    case ITEM_LAUNCH:
        return V2_MENU_EVENT_NEW_GAME;
    case ITEM_REFILL_HEALTH:
        return V2_MENU_EVENT_REFILL_HEALTH;
    case ITEM_END_SCENE:
        return V2_MENU_EVENT_END_SCENE;
    case ITEM_BACK:
    case ITEM_NO:
        go_back(m);
        return V2_MENU_EVENT_NONE;
    case ITEM_YES:
        if (m->page == PAGE_SLOT_REPLACE || m->page == PAGE_SLOT_DELETE) {
            const bool replace = m->page == PAGE_SLOT_REPLACE;

            m->page = PAGE_SLOTS; /* the slots given again, as they are then */
            return replace ? V2_MENU_EVENT_SAVE_STATE : V2_MENU_EVENT_DELETE_STATE;
        }
        if (m->page == PAGE_CONTROLS_RESET) {
            v2_bindings_reset(&m->settings->controls);
            go_back(m);
            v2_menu_set_message(m, "The default keys and buttons are back");
            return V2_MENU_EVENT_CONTROLS;
        }
        m->page = PAGE_CONTINUE; /* the games given again, without this one */
        return m->chosen < m->game_count ? V2_MENU_EVENT_DELETE_GAME : V2_MENU_EVENT_NONE;
    default:
        return change(m, item, 1, true);
    }
}

/* The cursor moved up or down to the next line that can be chosen. */
static void move_cursor(v2_menu *m, int direction)
{
    item_id items[ITEMS_MAX];
    const unsigned count = items_of(m, (page_id)m->page, items);

    for (unsigned tries = 0; tries < count; ++tries) {
        m->cursor = step(m->cursor, count, direction);
        if (!disabled(m, items[m->cursor])) {
            return;
        }
    }
}

/* The page of the thumbnails: the arrows through the grid, a game continued or deleted. */
static v2_menu_event press_continue(v2_menu *m, v2_menu_key key)
{
    const unsigned count = m->game_count;
    const unsigned columns = V2_MENU_GRID_COLUMNS;

    switch (key) {
    case V2_MENU_LEFT:
        if (m->chosen > 0) {
            --m->chosen;
        }
        break;
    case V2_MENU_RIGHT:
        if (m->chosen + 1u < count) {
            ++m->chosen;
        }
        break;
    case V2_MENU_UP:
        if (m->chosen >= columns) {
            m->chosen -= columns;
        }
        break;
    case V2_MENU_DOWN:
        if (m->chosen + columns < count) {
            m->chosen += columns;
        } else if (count != 0 && (count - 1u) / columns > m->chosen / columns) {
            m->chosen = count - 1u; /* the row below, shorter */
        }
        break;
    case V2_MENU_CONFIRM:
        return m->chosen < count ? V2_MENU_EVENT_CONTINUE : V2_MENU_EVENT_NONE;
    case V2_MENU_DELETE:
        if (m->chosen < count) {
            m->page = PAGE_DELETE;
            m->cursor = 0; /* "No" */
        }
        break;
    case V2_MENU_BACK:
        go_back(m);
        break;
    case V2_MENU_LOAD_MODE:
    case V2_MENU_SAVE_MODE:
        break;
    }
    return V2_MENU_EVENT_NONE;
}

/*
 * The grid of the slots, 1 to 3 above, 4 and 5 below between them: the slot
 * each arrow goes to from each slot.
 */
static const uint8_t k_slot_up[V2_SAVESTATE_SLOTS] = {0, 1, 2, 0, 2};
static const uint8_t k_slot_down[V2_SAVESTATE_SLOTS] = {3, 3, 4, 3, 4};

/*
 * The page of the slots: the arrows through the grid; the confirm key saves
 * (an empty slot at once, a used one after a question) or loads; the delete
 * key empties a slot (after a question); the keys of the modes switch from
 * one to the other; back returns to the game when the grid was opened by its
 * own key.
 */
static v2_menu_event press_slots(v2_menu *m, v2_menu_key key)
{
    const v2_savestate *chosen = &m->slots[m->slot].savestate;

    switch (key) {
    case V2_MENU_LEFT:
        if (m->slot > 0) {
            --m->slot;
        }
        break;
    case V2_MENU_RIGHT:
        if (m->slot + 1u < V2_SAVESTATE_SLOTS) {
            ++m->slot;
        }
        break;
    case V2_MENU_UP:
        m->slot = k_slot_up[m->slot];
        break;
    case V2_MENU_DOWN:
        m->slot = k_slot_down[m->slot];
        break;
    case V2_MENU_CONFIRM:
        if (m->slots_save) {
            if (!chosen->used) {
                return V2_MENU_EVENT_SAVE_STATE;
            }
            m->page = PAGE_SLOT_REPLACE;
            m->cursor = 0; /* "No" */
        } else if (slot_loadable(m, m->slot)) {
            return V2_MENU_EVENT_LOAD_STATE;
        } else {
            v2_menu_set_message(m, chosen->used ? "Made by another version: it cannot be loaded"
                                                : "This slot is empty");
        }
        break;
    case V2_MENU_DELETE:
        if (chosen->used) {
            m->page = PAGE_SLOT_DELETE;
            m->cursor = 0; /* "No" */
        }
        break;
    case V2_MENU_BACK:
        if (m->slots_quick) {
            return V2_MENU_EVENT_RESUME;
        }
        go_back(m);
        break;
    case V2_MENU_LOAD_MODE:
    case V2_MENU_SAVE_MODE:
        open_slots(m, key == V2_MENU_SAVE_MODE, m->slots_quick);
        break;
    }
    return V2_MENU_EVENT_NONE;
}

/* The rows of a page of the tutorial, laid out for its panel; *height: all of them. */
static size_t tutorial_rows(const v2_menu *m, unsigned page, v2_tutorial_row *rows, int *height)
{
    return v2_tutorial_layout(m->tutorial, page, m->facts, TUTORIAL_TEXT_W, rows,
                              V2_TUTORIAL_ROWS, height);
}

/* How far the page shown can be scrolled. */
static int tutorial_max_scroll(const v2_menu *m)
{
    v2_tutorial_row rows[V2_TUTORIAL_ROWS];
    int height = 0;

    tutorial_rows(m, m->tutorial_page, rows, &height);
    return height > TUTORIAL_TEXT_H ? height - TUTORIAL_TEXT_H : 0;
}

/* The contents scrolled so that the topic chosen shows. */
static void tutorial_show_topic(v2_menu *m)
{
    v2_tutorial_row rows[V2_TUTORIAL_ROWS];
    int height = 0;
    const size_t count = tutorial_rows(m, V2_TUTORIAL_CONTENTS, rows, &height);

    for (size_t i = 0; i < count; ++i) {
        if (rows[i].style == V2_TUTORIAL_TOPIC && rows[i].topic == m->tutorial_topic) {
            if (rows[i].y < m->tutorial_scroll) {
                m->tutorial_scroll = rows[i].y;
            } else if (rows[i].y + rows[i].height > m->tutorial_scroll + TUTORIAL_TEXT_H) {
                m->tutorial_scroll = rows[i].y + rows[i].height - TUTORIAL_TEXT_H;
            }
            return;
        }
    }
}

/* The page before or after (round from the last to the contents). */
static void tutorial_turn(v2_menu *m, int direction)
{
    const unsigned from = m->tutorial_page;

    m->tutorial_page = step(from, V2_TUTORIAL_PAGES, direction);
    m->tutorial_scroll = 0;
    if (m->tutorial_page == V2_TUTORIAL_CONTENTS) {
        if (from != V2_TUTORIAL_CONTENTS) {
            m->tutorial_topic = from;
        }
        tutorial_show_topic(m);
    }
}

/*
 * The tutorial: on the contents, up and down choose a topic, the confirm key
 * reads it; on a topic, up and down scroll, the confirm key goes on to the
 * next one; left and right turn the pages; back goes to the contents, then to
 * the menu.
 */
static v2_menu_event press_tutorial(v2_menu *m, v2_menu_key key)
{
    const bool contents = m->tutorial_page == V2_TUTORIAL_CONTENTS;

    switch (key) {
    case V2_MENU_UP:
    case V2_MENU_DOWN:
        if (contents) {
            const unsigned topics = V2_TUTORIAL_PAGES - 1u;

            m->tutorial_topic = step(m->tutorial_topic - 1u, topics, key == V2_MENU_UP ? -1 : 1) + 1u;
            tutorial_show_topic(m);
        } else if (key == V2_MENU_UP) {
            m->tutorial_scroll =
                m->tutorial_scroll > V2_TUTORIAL_ROW ? m->tutorial_scroll - V2_TUTORIAL_ROW : 0;
        } else {
            const int most = tutorial_max_scroll(m);

            m->tutorial_scroll = m->tutorial_scroll + V2_TUTORIAL_ROW < most
                                     ? m->tutorial_scroll + V2_TUTORIAL_ROW
                                     : most;
        }
        break;
    case V2_MENU_LEFT:
        tutorial_turn(m, -1);
        break;
    case V2_MENU_RIGHT:
        tutorial_turn(m, 1);
        break;
    case V2_MENU_CONFIRM:
        if (contents) {
            m->tutorial_page = m->tutorial_topic;
            m->tutorial_scroll = 0;
        } else {
            tutorial_turn(m, 1);
        }
        break;
    case V2_MENU_BACK:
        if (contents) {
            go_back(m);
        } else {
            m->tutorial_topic = m->tutorial_page;
            m->tutorial_page = V2_TUTORIAL_CONTENTS;
            m->tutorial_scroll = 0;
            tutorial_show_topic(m);
        }
        break;
    case V2_MENU_DELETE:
    case V2_MENU_LOAD_MODE:
    case V2_MENU_SAVE_MODE:
        break;
    }
    return V2_MENU_EVENT_NONE;
}

/* The action of the line chosen on the page of the controls, its device, its slot. */
static v2_binding_device controls_device(const v2_menu *m)
{
    return m->controls_column < V2_BINDING_SLOTS ? V2_BINDING_KEYBOARD : V2_BINDING_GAMEPAD;
}

static unsigned controls_slot(const v2_menu *m)
{
    return m->controls_column % V2_BINDING_SLOTS;
}

/* A key's name, "-" for none. */
static void key_name(const v2_menu *m, unsigned scancode, char *out, size_t capacity)
{
    out[0] = '\0';
    if (scancode == 0) {
        snprintf(out, capacity, "-");
        return;
    }
    if (m->key_name != NULL) {
        m->key_name(scancode, out, capacity);
    }
    if (out[0] == '\0') {
        snprintf(out, capacity, "Key %u", scancode);
    }
}

/* What a cell of the page of the controls holds. */
static void cell_name(const v2_menu *m, unsigned action, unsigned column, char *out,
                      size_t capacity)
{
    const v2_bindings *b = &m->settings->controls;

    if (column < V2_BINDING_SLOTS) {
        key_name(m, b->keys[action][column], out, capacity);
    } else {
        snprintf(out, capacity, "%s",
                 v2_pad_button_name(b->buttons[action][column - V2_BINDING_SLOTS]));
    }
}

/*
 * The page of the controls: up and down choose a line, left and right a
 * column; the confirm key waits for a cell's key or button, resets them all
 * (after a question) or goes back; the delete key empties a cell.
 */
static v2_menu_event press_controls(v2_menu *m, v2_menu_key key)
{
    const bool on_action = m->cursor < V2_ACTIONS;

    switch (key) {
    case V2_MENU_UP:
    case V2_MENU_DOWN:
        m->cursor = step(m->cursor, CONTROLS_ROWS, key == V2_MENU_UP ? -1 : 1);
        break;
    case V2_MENU_LEFT:
        if (on_action && m->controls_column > 0) {
            --m->controls_column;
        }
        break;
    case V2_MENU_RIGHT:
        if (on_action && m->controls_column + 1u < CONTROLS_COLUMNS) {
            ++m->controls_column;
        }
        break;
    case V2_MENU_CONFIRM:
        if (on_action) {
            m->waiting =
                controls_device(m) == V2_BINDING_KEYBOARD ? V2_MENU_WAIT_KEY : V2_MENU_WAIT_BUTTON;
        } else if (m->cursor == CONTROLS_RESET_ROW) {
            m->page = PAGE_CONTROLS_RESET;
            m->cursor = 0; /* "No" */
        } else {
            go_back(m);
        }
        break;
    case V2_MENU_DELETE:
        if (on_action) {
            const v2_action action = (v2_action)m->cursor;
            const v2_binding_device device = controls_device(m);

            if (!v2_bindings_clear(&m->settings->controls, device, action, controls_slot(m))) {
                break;
            }
            /* (the D-pad and the left stick move Yuko whatever the gamepad's directions) */
            if (v2_bindings_empty(&m->settings->controls, device, action)) {
                if (device == V2_BINDING_KEYBOARD) {
                    snprintf(m->message, sizeof m->message, "%s: no key left on the keyboard",
                             v2_action_name(action));
                } else if (action >= V2_ACTION_ATTACK) {
                    snprintf(m->message, sizeof m->message, "%s: no button left on the gamepad",
                             v2_action_name(action));
                }
            }
            return V2_MENU_EVENT_CONTROLS;
        }
        break;
    case V2_MENU_BACK:
        go_back(m);
        break;
    case V2_MENU_LOAD_MODE:
    case V2_MENU_SAVE_MODE:
        break;
    }
    return V2_MENU_EVENT_NONE;
}

/* The message once a key or a button is given: where it was taken from, what it no longer does. */
static void given_message(v2_menu *m, const char *name, v2_binding_change change,
                          v2_binding_device device, const char *use)
{
    if (change.taken && change.taken_from != (v2_action)m->cursor) {
        snprintf(m->message, sizeof m->message, "%s: taken from %s%s", name,
                 v2_action_name(change.taken_from),
                 !change.left_empty              ? ""
                 : device == V2_BINDING_KEYBOARD ? ", which has no key now"
                                                 : ", which has no button now");
    } else if (use != NULL) {
        snprintf(m->message, sizeof m->message, "%s %s", name, use);
    }
}

v2_menu_wait v2_menu_waiting(const v2_menu *m)
{
    return m->page == PAGE_CONTROLS ? m->waiting : V2_MENU_WAIT_NONE;
}

void v2_menu_stop_waiting(v2_menu *m)
{
    m->waiting = V2_MENU_WAIT_NONE;
}

v2_menu_event v2_menu_take_key(v2_menu *m, unsigned scancode)
{
    v2_binding_change change;
    char name[48];

    if (v2_menu_waiting(m) != V2_MENU_WAIT_KEY || m->cursor >= V2_ACTIONS) {
        m->waiting = V2_MENU_WAIT_NONE;
        return V2_MENU_EVENT_NONE;
    }
    m->waiting = V2_MENU_WAIT_NONE;
    m->message[0] = '\0';
    key_name(m, scancode, name, sizeof name);
    if (v2_bindings_key_refused(scancode)) {
        snprintf(m->message, sizeof m->message, "%s cannot be given to Yuko", name);
        return V2_MENU_EVENT_NONE;
    }
    change = v2_bindings_set_key(&m->settings->controls, (v2_action)m->cursor, controls_slot(m),
                                 scancode);
    if (!change.changed) {
        return V2_MENU_EVENT_NONE;
    }
    given_message(m, name, change, V2_BINDING_KEYBOARD,
                  m->key_use != NULL ? m->key_use(scancode) : NULL);
    return V2_MENU_EVENT_CONTROLS;
}

v2_menu_event v2_menu_take_button(v2_menu *m, unsigned button)
{
    v2_binding_change change;

    if (v2_menu_waiting(m) != V2_MENU_WAIT_BUTTON || m->cursor >= V2_ACTIONS) {
        m->waiting = V2_MENU_WAIT_NONE;
        return V2_MENU_EVENT_NONE;
    }
    m->waiting = V2_MENU_WAIT_NONE;
    m->message[0] = '\0';
    if (button == V2_PAD_NONE || button >= V2_PAD_BUTTONS) {
        v2_menu_set_message(m, "The D-pad and the left stick always move Yuko");
        return V2_MENU_EVENT_NONE;
    }
    change = v2_bindings_set_button(&m->settings->controls, (v2_action)m->cursor, controls_slot(m),
                                    button);
    if (!change.changed) {
        return V2_MENU_EVENT_NONE;
    }
    given_message(m, v2_pad_button_name(button), change, V2_BINDING_GAMEPAD,
                  v2_bindings_button_use(button));
    return V2_MENU_EVENT_CONTROLS;
}

void v2_menu_set_key_names(v2_menu *m, void (*name)(unsigned scancode, char *out, size_t capacity),
                           const char *(*use)(unsigned scancode))
{
    m->key_name = name;
    m->key_use = use;
}

void v2_menu_set_shortcuts(v2_menu *m, const char *load, const char *save)
{
    static const char *const k_verbs[2] = {"load", "save"};

    for (unsigned saving = 0; saving < 2; ++saving) {
        /* The grid that loads shows the keys to save, and the other way round. */
        const char *other = saving != 0 ? load : save;

        if (other != NULL && other[0] != '\0') {
            snprintf(m->slots_help[saving], sizeof m->slots_help[saving],
                     "Enter / A: %s  Del / Y: delete  %s: %s  Esc / B: back", k_verbs[saving],
                     other, k_verbs[1u - saving]);
        } else {
            snprintf(m->slots_help[saving], sizeof m->slots_help[saving],
                     "Enter / A: %s    Del / Y: delete    Esc / B: back", k_verbs[saving]);
        }
    }
}

v2_menu_event v2_menu_press(v2_menu *m, v2_menu_key key)
{
    item_id item;

    m->message[0] = '\0';
    if (m->waiting != V2_MENU_WAIT_NONE) {
        m->waiting = V2_MENU_WAIT_NONE; /* (the host gives the key awaited otherwise) */
        return V2_MENU_EVENT_NONE;
    }
    if (m->page == PAGE_CONTROLS) {
        return press_controls(m, key);
    }
    if (key == V2_MENU_LOAD_MODE || key == V2_MENU_SAVE_MODE) {
        /* The grid of the slots from any page over a game that has them. */
        if (!has_slots(m)) {
            return V2_MENU_EVENT_NONE;
        }
        if (m->page != PAGE_SLOTS) {
            open_slots(m, key == V2_MENU_SAVE_MODE, slots_page(m->page) && m->slots_quick);
            return V2_MENU_EVENT_NONE;
        }
    }
    if (m->page == PAGE_CONTINUE) {
        return press_continue(m, key);
    }
    if (m->page == PAGE_SLOTS) {
        if (!has_slots(m)) {
            m->page = m->in_game ? PAGE_GAME : PAGE_START;
            m->cursor = 0;
            return V2_MENU_EVENT_NONE;
        }
        return press_slots(m, key);
    }
    if (m->page == PAGE_TUTORIAL) {
        if (!has_tutorial(m)) {
            go_back(m);
            return V2_MENU_EVENT_NONE;
        }
        return press_tutorial(m, key);
    }
    item = item_at(m);
    switch (key) {
    case V2_MENU_UP:
        move_cursor(m, -1);
        return V2_MENU_EVENT_NONE;
    case V2_MENU_DOWN:
        move_cursor(m, 1);
        return V2_MENU_EVENT_NONE;
    case V2_MENU_LEFT:
    case V2_MENU_RIGHT:
        if (is_choice(item)) {
            return change(m, item, key == V2_MENU_LEFT ? -1 : 1, false);
        }
        return V2_MENU_EVENT_NONE;
    case V2_MENU_CONFIRM:
        return disabled(m, item) ? V2_MENU_EVENT_NONE : choose(m, item);
    case V2_MENU_BACK:
        if (m->page == PAGE_GAME) {
            return V2_MENU_EVENT_RESUME;
        }
        if (m->page != PAGE_START) {
            go_back(m);
        }
        return V2_MENU_EVENT_NONE;
    case V2_MENU_DELETE:
    case V2_MENU_LOAD_MODE:
    case V2_MENU_SAVE_MODE:
        return V2_MENU_EVENT_NONE;
    }
    return V2_MENU_EVENT_NONE;
}

/* ---------------------------------------------------------------------------------------------
 * What a game to continue shows
 */

/* Where the game was left: "ACT 3  SCENE 2", "NOT STARTED" before the action. */
static void game_where(const v2_game *g, char *out, size_t capacity)
{
    unsigned act;
    unsigned scene;

    if (v2_game_stage_act(g->stage, &act, &scene)) {
        snprintf(out, capacity, "ACT %u  SCENE %u", act, scene);
    } else {
        snprintf(out, capacity, "NOT STARTED");
    }
}

/* Its language's code, in capitals. */
static void game_language_code(const v2_game *g, char *out, size_t capacity)
{
    size_t i = 0;

    for (; g->language[i] != '\0' && i + 1 < capacity; ++i) {
        const char c = g->language[i];

        out[i] = c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
    }
    out[i] = '\0';
}

/* Its settings: "English - Enhanced - Cheats: act 2, full equipment". */
static void game_settings_line(const v2_menu *m, const v2_game *g, char *out, size_t capacity)
{
    char cheats[48];

    if (!g->cheats) {
        snprintf(cheats, sizeof cheats, "No cheats");
    } else {
        snprintf(cheats, sizeof cheats, "Cheats: act %u%s", g->start_act,
                 g->full_equipment ? ", full equipment" : "");
    }
    snprintf(out, capacity, "%s - %s - %s", language_name(m, g->language),
             g->enhanced_gameplay ? "Enhanced" : "Classic", cheats);
}

/* When: "Played 1 h 12 min - left 2026-12-02 21:14". */
static void game_time_line(const v2_game *g, char *out, size_t capacity)
{
    char duration[32];
    char date[32];

    v2_game_format_duration(g->play_seconds, duration, sizeof duration);
    v2_game_format_date(v2_game_last_time(g), date, sizeof date);
    snprintf(out, capacity, "Played %s - %s %s", duration, g->left > 0 ? "left" : "made", date);
}

/* ---------------------------------------------------------------------------------------------
 * The picture
 */

/* Colours, 0xAARRGGBB. */
#define COLOR_OVER_GAME UINT32_C(0xB0000000) /* the game behind, darkened */
#define COLOR_START_BACK UINT32_C(0xFF000000)
#define COLOR_PANEL UINT32_C(0xF0141C2C)
#define COLOR_BORDER UINT32_C(0xFF5A6A8A)
#define COLOR_TITLE UINT32_C(0xFFFFD866)
#define COLOR_TEXT UINT32_C(0xFFC8D0E0)
#define COLOR_BAR UINT32_C(0xFF2C4A86)
#define COLOR_CHOSEN UINT32_C(0xFFFFFFFF)
#define COLOR_VALUE UINT32_C(0xFF9FD0FF)
#define COLOR_DIM UINT32_C(0xFF8088A0)
#define COLOR_NOTE UINT32_C(0xFFFFC080)
#define COLOR_DISABLED UINT32_C(0xFF4C5468)

enum {
    PANEL_COLUMNS = 44,
    ROW = 18, /* a line of the panel */
    GLYPH = 8,
    GLYPH_HEIGHT = 16,
    /* The start menu, from its top: the artwork (or the name), the subtitle, the panel. */
    START_TOP = 4,
    SUBTITLE_GAP = 2, /* between the artwork and the subtitle */
    PANEL_GAP = 4,    /* between the subtitle and the panel */
    NAME_TOP = 28,    /* the game's name in large letters, without the artwork */
    NAME_SCALE = 3,
    START_FOOT = V2_MENU_HEIGHT - 20, /* the line of the keys (or the message) and the version */
    FOOT_GAP = 6,                     /* at least, between the panel and that line */
    /* The page of the thumbnails. */
    THUMB_W = 144, /* the thumbnail drawn, 4:3 */
    THUMB_H = 108,
    CELL_W = THUMB_W + 2, /* with its frame */
    CELL_H = THUMB_H + 2,
    GRID_GAP = 20,
    GRID_LEFT = (V2_MENU_WIDTH - V2_MENU_GRID_COLUMNS * CELL_W -
                 (V2_MENU_GRID_COLUMNS - 1) * GRID_GAP) /
        2,
    GRID_TOP = 28,
    GRID_ROW = CELL_H + 4 + 32 + 6, /* the frame, two lines of text, a gap */
    GRID_DETAILS = GRID_TOP + V2_MENU_GRID_ROWS * GRID_ROW,
    GRID_PER_PAGE = V2_MENU_GRID_COLUMNS * V2_MENU_GRID_ROWS
};

typedef struct canvas {
    uint32_t *pixels;
    const uint8_t *cgrom;
    bool latin1; /* v2_menu.latin1 */
} canvas;

static void fill(const canvas *c, int x, int y, int w, int h, uint32_t color)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < V2_MENU_HEIGHT; ++j) {
        for (int i = x < 0 ? 0 : x; i < x + w && i < V2_MENU_WIDTH; ++i) {
            c->pixels[(size_t)j * V2_MENU_WIDTH + (size_t)i] = color;
        }
    }
}

/*
 * The glyph of a character: its rows, how wide it is (8 or 16 dots); false
 * when none. A Latin-1 letter is half-width when the fonts were given it.
 */
static bool glyph_of(const canvas *c, uint32_t cp, const uint8_t **rows, unsigned *width)
{
    if (cp == 0xA0) {
        cp = ' '; /* a space that does not break */
    }
    if (cp >= 0x20 && cp < 0x7F) {
        *rows = c->cgrom + V2_CGROM_HALF16 + cp * 16u;
        *width = 8;
        return true;
    }
    if (c->latin1 && cp > 0xA0 && cp <= 0xFF) {
        const uint8_t *cell = c->cgrom + V2_CGROM_HALF16 + cp * 16u;

        for (unsigned row = 0; row < 16; ++row) {
            if (cell[row] != 0) {
                *rows = cell;
                *width = 8;
                return true;
            }
        }
    }
    {
        const uint16_t sjis = v2_sjis_double_from_unicode(v2_full_width(cp));
        unsigned jis;
        unsigned index;

        if (sjis != 0 && (jis = v2_sjis_to_jis(sjis)) != 0 && v2_cgrom_full16_index(jis, &index)) {
            *rows = c->cgrom + V2_CGROM_FULL16 + index * 32u;
            *width = 16;
            return true;
        }
    }
    return false;
}

/* The width of a text in dots, at scale 1. */
static int text_width(const canvas *c, const char *text)
{
    int width = 0;
    size_t length = strlen(text);

    while (length > 0) {
        uint32_t cp = '?';
        const size_t used = v2_utf8_decode(text, length, &cp);
        const uint8_t *rows;
        unsigned w = GLYPH;

        if (used == 0) {
            break;
        }
        if (c->cgrom != NULL && !glyph_of(c, cp, &rows, &w)) {
            w = GLYPH;
        }
        width += (int)w;
        text += used;
        length -= used;
    }
    return width;
}

/* A text drawn from (x, y), its dots scale times as large; returns its width. */
static int draw_text(const canvas *c, int x, int y, const char *text, uint32_t color, int scale)
{
    const int start = x;
    size_t length = strlen(text);

    while (length > 0) {
        uint32_t cp = '?';
        const size_t used = v2_utf8_decode(text, length, &cp);
        const uint8_t *rows;
        unsigned width;

        if (used == 0) {
            break;
        }
        if (!glyph_of(c, cp, &rows, &width) && !glyph_of(c, '?', &rows, &width)) {
            break;
        }
        for (int row = 0; row < 16; ++row) {
            for (unsigned dot = 0; dot < width; ++dot) {
                const uint8_t byte = width == 16 ? rows[row * 2 + (int)(dot >> 3)] : rows[row];

                if (byte & (0x80u >> (dot & 7u))) {
                    fill(c, x + (int)dot * scale, y + row * scale, scale, scale, color);
                }
            }
        }
        x += (int)width * scale;
        text += used;
        length -= used;
    }
    return x - start;
}

static void draw_centered(const canvas *c, int left, int width, int y, const char *text,
                          uint32_t color)
{
    draw_text(c, left + (width - text_width(c, text)) / 2, y, text, color, 1);
}

static void outline(const canvas *c, int x, int y, int w, int h, int thickness, uint32_t color)
{
    fill(c, x, y, w, thickness, color);
    fill(c, x, y + h - thickness, w, thickness, color);
    fill(c, x, y, thickness, h, color);
    fill(c, x + w - thickness, y, thickness, h, color);
}

static void frame_box(const canvas *c, int x, int y, int w, int h)
{
    fill(c, x, y, w, h, COLOR_PANEL);
    outline(c, x, y, w, h, 1, COLOR_BORDER);
}

static const char *help_line(const v2_menu *m)
{
    switch (m->page) {
    case PAGE_START:
        return "Enter / A: choose";
    case PAGE_GAME:
        return "Enter / A: choose    Esc / B: back to the game";
    case PAGE_CONTINUE:
        return "Enter / A: continue    Del / Y: delete    Esc / B: back";
    case PAGE_SLOTS:
        return m->slots_help[m->slots_save ? 1 : 0];
    case PAGE_CONTROLS:
        if (m->waiting != V2_MENU_WAIT_NONE) {
            return m->waiting == V2_MENU_WAIT_KEY ? "Esc: keep the key it has"
                                                  : "Back: keep the button it has";
        }
        if (m->cursor < V2_ACTIONS) {
            return "Enter / A: change    Del / Y: remove    Esc / B: back";
        }
        return "Enter / A: choose    Esc / B: back";
    case PAGE_TUTORIAL:
        if (m->tutorial_page == V2_TUTORIAL_CONTENTS) {
            return "Up / Down: topic    Enter / A: read    Esc / B: back";
        }
        return "Left / Right: page    Up / Down: scroll    Esc / B: back";
    default:
        return "Enter / A: choose    Esc / B: back";
    }
}

/* A thumbnail (V2_THUMBNAIL_WIDTH x V2_THUMBNAIL_HEIGHT) drawn at THUMB_W x THUMB_H, averaged. */
static void draw_thumbnail(const canvas *c, int x, int y, const uint32_t *thumbnail)
{
    for (int ty = 0; ty < THUMB_H; ++ty) {
        const int y0 = ty * V2_THUMBNAIL_HEIGHT / THUMB_H;
        const int y1 = (ty + 1) * V2_THUMBNAIL_HEIGHT / THUMB_H;

        for (int tx = 0; tx < THUMB_W; ++tx) {
            const int x0 = tx * V2_THUMBNAIL_WIDTH / THUMB_W;
            const int x1 = (tx + 1) * V2_THUMBNAIL_WIDTH / THUMB_W;
            uint32_t r = 0;
            uint32_t g = 0;
            uint32_t b = 0;
            uint32_t n = 0;

            for (int sy = y0; sy < y1; ++sy) {
                for (int sx = x0; sx < x1; ++sx) {
                    const uint32_t p = thumbnail[(size_t)sy * V2_THUMBNAIL_WIDTH + (size_t)sx];

                    r += (p >> 16) & 0xFFu;
                    g += (p >> 8) & 0xFFu;
                    b += p & 0xFFu;
                    ++n;
                }
            }
            if (n != 0 && x + tx < V2_MENU_WIDTH && y + ty < V2_MENU_HEIGHT) {
                c->pixels[(size_t)(y + ty) * V2_MENU_WIDTH + (size_t)(x + tx)] =
                    UINT32_C(0xFF000000) | (r / n) << 16 | (g / n) << 8 | (b / n);
            }
        }
    }
}

/*
 * When the game chosen was played and left; how many savestates it has, when
 * it has them (at most 64 columns: "Played less than a minute - left
 * 2026-12-05 21:14 - 2 savestates").
 */
static void continue_time_line(const v2_menu_game *mg, char *out, size_t capacity)
{
    char time_line[80];

    game_time_line(&mg->game, time_line, sizeof time_line);
    if (mg->game.savestates) {
        snprintf(out, capacity, "%s - %u savestate%s", time_line, mg->savestates,
                 mg->savestates == 1 ? "" : "s");
    } else {
        snprintf(out, capacity, "%s", time_line);
    }
}

/* The page of the thumbnails: six games a page, the one chosen framed, its details below. */
static void draw_continue(const v2_menu *m, const canvas *c)
{
    const unsigned page = m->chosen / GRID_PER_PAGE;
    const unsigned pages = (m->game_count + GRID_PER_PAGE - 1u) / GRID_PER_PAGE;
    const v2_game *chosen = m->chosen < m->game_count ? &m->games[m->chosen].game : NULL;
    char line[128];

    draw_text(c, GRID_LEFT, 6, page_of(m)->title, COLOR_TITLE, 1);
    if (pages > 1) {
        snprintf(line, sizeof line, "%u/%u", page + 1u, pages);
        draw_text(c, V2_MENU_WIDTH - GRID_LEFT - text_width(c, line), 6, line, COLOR_DIM, 1);
    }
    for (unsigned i = 0; i < GRID_PER_PAGE; ++i) {
        const unsigned index = page * GRID_PER_PAGE + i;
        const int x = GRID_LEFT + (int)(i % V2_MENU_GRID_COLUMNS) * (CELL_W + GRID_GAP);
        const int y = GRID_TOP + (int)(i / V2_MENU_GRID_COLUMNS) * GRID_ROW;
        const bool is_chosen = index == m->chosen;
        const v2_menu_game *mg;
        char code[V2_SETTINGS_CODE];
        int code_w;

        if (index >= m->game_count) {
            break;
        }
        mg = &m->games[index];
        if (mg->thumbnail != NULL) {
            draw_thumbnail(c, x + 1, y + 1, mg->thumbnail);
        } else {
            fill(c, x + 1, y + 1, THUMB_W, THUMB_H, COLOR_PANEL);
            draw_centered(c, x, CELL_W, y + (CELL_H - 16) / 2, "NO PICTURE", COLOR_DIM);
        }
        if (is_chosen) {
            outline(c, x - 2, y - 2, CELL_W + 4, CELL_H + 4, 3, COLOR_TITLE);
        } else {
            outline(c, x, y, CELL_W, CELL_H, 1, COLOR_BORDER);
        }
        game_where(&mg->game, line, sizeof line);
        draw_text(c, x + 1, y + CELL_H + 4, line, is_chosen ? COLOR_CHOSEN : COLOR_TEXT, 1);
        game_language_code(&mg->game, code, sizeof code);
        code_w = draw_text(c, x + 1, y + CELL_H + 20, code, COLOR_VALUE, 1);
        if (mg->game.cheats) {
            draw_text(c, x + 1 + code_w + 2 * GLYPH, y + CELL_H + 20, "CHEATS", COLOR_NOTE, 1);
        }
    }
    if (chosen != NULL) {
        fill(c, GRID_LEFT, GRID_DETAILS - 4, V2_MENU_WIDTH - 2 * GRID_LEFT, 1, COLOR_BORDER);
        game_settings_line(m, chosen, line, sizeof line);
        draw_centered(c, 0, V2_MENU_WIDTH, GRID_DETAILS, line, COLOR_TEXT);
        continue_time_line(&m->games[m->chosen], line, sizeof line);
        draw_centered(c, 0, V2_MENU_WIDTH, GRID_DETAILS + 16, line, COLOR_DIM);
    }
    draw_centered(c, 0, V2_MENU_WIDTH, V2_MENU_HEIGHT - 18, help_line(m), COLOR_DIM);
}

/* ---------------------------------------------------------------------------------------------
 * The tutorial's pages
 */

#define COLOR_TAG_TEXT UINT32_C(0xFF141C2C)
#define COLOR_GEM_RED UINT32_C(0xFFE04040)
#define COLOR_GEM_BLUE UINT32_C(0xFF4070E0)

enum {
    TAG_W = 14, /* a number pointing at a part of the status bar */
    TAG_H = 16,
    ICON_W = 24, /* an icon of 16 x 16 of the game's dots, 4:3 like the game's screen */
    ICON_H = 18
};

static uint32_t min_u(uint32_t a, uint32_t b)
{
    return a < b ? a : b;
}

/*
 * A picture (0xAARRGGBB, sw x sh) drawn at w x h, each dot the average of
 * what it covers; a dot mostly see-through is not drawn.
 */
static void draw_scaled(const canvas *c, int x, int y, int w, int h, const uint32_t *src, int sw,
                        int sh)
{
    const uint64_t area = (uint64_t)sw * (uint64_t)sh;

    for (int dy = 0; dy < h; ++dy) {
        /* In units where a dot of the picture is h (rows) or w (columns) long. */
        const uint32_t y0 = (uint32_t)dy * (uint32_t)sh;
        const uint32_t y1 = y0 + (uint32_t)sh;

        if (y + dy < 0 || y + dy >= V2_MENU_HEIGHT) {
            continue;
        }
        for (int dx = 0; dx < w; ++dx) {
            const uint32_t x0 = (uint32_t)dx * (uint32_t)sw;
            const uint32_t x1 = x0 + (uint32_t)sw;
            uint64_t r = 0;
            uint64_t g = 0;
            uint64_t b = 0;
            uint64_t cover = 0;

            if (x + dx < 0 || x + dx >= V2_MENU_WIDTH) {
                continue;
            }
            for (uint32_t j = y0 / (uint32_t)h; j < (uint32_t)sh && j * (uint32_t)h < y1; ++j) {
                const uint32_t top = j * (uint32_t)h > y0 ? j * (uint32_t)h : y0;
                const uint32_t oy = min_u(y1, (j + 1u) * (uint32_t)h) - top;

                for (uint32_t i = x0 / (uint32_t)w; i < (uint32_t)sw && i * (uint32_t)w < x1;
                     ++i) {
                    const uint32_t left = i * (uint32_t)w > x0 ? i * (uint32_t)w : x0;
                    const uint32_t ox = min_u(x1, (i + 1u) * (uint32_t)w) - left;
                    const uint32_t p = src[(size_t)j * (size_t)sw + i];
                    const uint64_t weight = (uint64_t)ox * oy;

                    if ((p >> 24) == 0) {
                        continue;
                    }
                    r += ((p >> 16) & 0xFFu) * weight;
                    g += ((p >> 8) & 0xFFu) * weight;
                    b += (p & 0xFFu) * weight;
                    cover += weight;
                }
            }
            if (cover != 0 && cover * 2u >= area) {
                c->pixels[(size_t)(y + dy) * V2_MENU_WIDTH + (size_t)(x + dx)] =
                    UINT32_C(0xFF000000) | (uint32_t)(r / cover) << 16 |
                    (uint32_t)(g / cover) << 8 | (uint32_t)(b / cover);
            }
        }
    }
}

/* A number in a yellow box. */
static void draw_tag(const canvas *c, int x, int y, unsigned number)
{
    const char text[2] = {(char)('0' + number % 10u), '\0'};

    fill(c, x, y, TAG_W, TAG_H, COLOR_TITLE);
    draw_text(c, x + (TAG_W - GLYPH) / 2, y, text, COLOR_TAG_TEXT, 1);
}

/* A small triangle pointing up or down: more of the page that way. */
static void draw_arrow(const canvas *c, int x, int y, bool up)
{
    for (int i = 0; i < 5; ++i) {
        const int row = up ? i : 4 - i;

        fill(c, x - i, y + row, 2 * i + 1, 1, COLOR_VALUE);
    }
}

/*
 * The status bar of the game (or its place, before one was seen), its parts
 * framed and numbered: the numbers above it, the gauges' at its left.
 */
static void draw_bar(const v2_menu *m, const canvas *c, int y, int height)
{
    const int pic_x = TUTORIAL_TEXT_X;
    const int pic_y = y + V2_TUTORIAL_TAGS;
    const int pic_w = TUTORIAL_TEXT_W;
    const int pic_h = height - V2_TUTORIAL_TAGS - 6;

    if (m->facts != NULL && m->facts->bar) {
        draw_scaled(c, pic_x, pic_y, pic_w, pic_h, m->facts->bar_picture, V2_FACTS_BAR_WIDTH,
                    V2_FACTS_BAR_HEIGHT);
    } else {
        fill(c, pic_x, pic_y, pic_w, pic_h, UINT32_C(0xFF000000));
    }
    outline(c, pic_x - 1, pic_y - 1, pic_w + 2, pic_h + 2, 1, COLOR_BORDER);
    for (unsigned part = 0; part < V2_FACTS_PARTS; ++part) {
        const v2_facts_place place = v2_facts_bar_place((v2_facts_part)part);
        const int left = pic_x + place.x * pic_w / V2_FACTS_BAR_WIDTH;
        const int right = pic_x + (place.x + place.width) * pic_w / V2_FACTS_BAR_WIDTH;
        const int top = pic_y + place.y * pic_h / V2_FACTS_BAR_HEIGHT;
        const int bottom = pic_y + (place.y + place.height) * pic_h / V2_FACTS_BAR_HEIGHT;

        outline(c, left, top, right - left, bottom - top, 1, COLOR_TITLE);
        if (part == V2_FACTS_PART_GAUGES) {
            draw_tag(c, pic_x - TAG_W - 1, (top + bottom - TAG_H) / 2, part + 1u);
        } else {
            const int middle = (left + right) / 2;

            draw_tag(c, middle - TAG_W / 2, y + 1, part + 1u);
            fill(c, middle, y + 1 + TAG_H, 1, top - (y + 1 + TAG_H), COLOR_TITLE);
        }
    }
}

/* The mark of a paragraph, before its first row. */
static void draw_mark(const v2_menu *m, const canvas *c, const v2_tutorial_row *row, int y)
{
    const v2_facts *f = m->facts;
    const bool pictures = f != NULL && f->pictures;
    const int x = TUTORIAL_TEXT_X + 8;
    const uint32_t *picture = NULL;

    switch (row->mark) {
    case V2_TUTORIAL_MARK_NONE:
        return;
    case V2_TUTORIAL_MARK_NUMBER:
        draw_tag(c, x, y, row->value);
        return;
    case V2_TUTORIAL_MARK_GEM:
        if (!pictures) {
            fill(c, x + 6, y + 3, 12, 12, row->value != 0 ? COLOR_GEM_BLUE : COLOR_GEM_RED);
            return;
        }
        picture = row->value != 0 ? f->gem_blue : f->gem_red;
        break;
    case V2_TUTORIAL_MARK_WEAPON:
        if (pictures && row->value >= 1 && row->value <= V2_FACTS_WEAPONS) {
            picture = f->weapon_icons[row->value - 1u];
        }
        break;
    case V2_TUTORIAL_MARK_MAGIC:
        if (pictures && row->value >= 1 && row->value <= V2_FACTS_MAGICS) {
            picture = f->magic_icons[row->value - 1u];
        }
        break;
    case V2_TUTORIAL_MARK_ITEM:
        if (pictures && row->value >= 1 && row->value <= V2_FACTS_ITEMS) {
            picture = f->item_pictures[row->value - 1u];
        }
        break;
    case V2_TUTORIAL_MARK_DASH:
        draw_text(c, x + 8, y, "-", COLOR_DIM, 1);
        return;
    case V2_TUTORIAL_MARK_UNKNOWN:
        draw_text(c, x - 4, y, "???", COLOR_DISABLED, 1);
        return;
    }
    if (picture != NULL) {
        draw_scaled(c, x, y, ICON_W, ICON_H, picture, V2_FACTS_ICON, V2_FACTS_ICON);
    } else {
        outline(c, x, y, ICON_W, ICON_H, 1, COLOR_DIM);
    }
}

/* A page of the tutorial: its title, its rows as far as it is scrolled, arrows if there is more. */
static void draw_tutorial(const v2_menu *m, const canvas *c)
{
    v2_tutorial_row rows[V2_TUTORIAL_ROWS];
    int height = 0;
    const size_t count = tutorial_rows(m, m->tutorial_page, rows, &height);
    const int scroll = m->tutorial_scroll;
    const int arrow_x = TUTORIAL_X + TUTORIAL_W - 8;
    char line[16];

    frame_box(c, TUTORIAL_X, TUTORIAL_Y, TUTORIAL_W, TUTORIAL_H);
    draw_text(c, TUTORIAL_X + 8, TUTORIAL_Y + 9, m->tutorial->title, COLOR_DIM, 1);
    draw_centered(c, TUTORIAL_X, TUTORIAL_W, TUTORIAL_Y + 9,
                  v2_tutorial_page_title(m->tutorial, m->tutorial_page), COLOR_TITLE);
    snprintf(line, sizeof line, "%u/%u", m->tutorial_page + 1u, (unsigned)V2_TUTORIAL_PAGES);
    draw_text(c, TUTORIAL_X + TUTORIAL_W - 8 - text_width(c, line), TUTORIAL_Y + 9, line,
              COLOR_DIM, 1);
    fill(c, TUTORIAL_X + 8, TUTORIAL_TEXT_Y - 9, TUTORIAL_W - 16, 1, COLOR_BORDER);
    for (size_t i = 0; i < count; ++i) {
        const v2_tutorial_row *row = &rows[i];
        const int y = TUTORIAL_TEXT_Y + row->y - scroll;
        uint32_t color = COLOR_TEXT;

        if (y < TUTORIAL_TEXT_Y || y + row->height > TUTORIAL_TEXT_Y + TUTORIAL_TEXT_H) {
            continue; /* only rows seen whole */
        }
        switch (row->style) {
        case V2_TUTORIAL_PICTURE:
            draw_bar(m, c, y, row->height);
            continue;
        case V2_TUTORIAL_TOPIC:
            if (row->topic == m->tutorial_topic) {
                fill(c, TUTORIAL_TEXT_X, y - 1, TUTORIAL_TEXT_W, V2_TUTORIAL_ROW, COLOR_BAR);
                color = COLOR_CHOSEN;
            }
            break;
        case V2_TUTORIAL_FACTS:
            color = COLOR_VALUE;
            break;
        case V2_TUTORIAL_HIDDEN:
            color = COLOR_DIM;
            break;
        case V2_TUTORIAL_TEXT:
            break;
        }
        draw_mark(m, c, row, y);
        draw_text(c, TUTORIAL_TEXT_X + row->x, y, row->text, color, 1);
    }
    if (scroll > 0) {
        draw_arrow(c, arrow_x, TUTORIAL_TEXT_Y + 2, true);
    }
    if (height - scroll > TUTORIAL_TEXT_H) {
        draw_arrow(c, arrow_x, TUTORIAL_TEXT_Y + TUTORIAL_TEXT_H - 8, false);
    }
    draw_centered(c, 0, V2_MENU_WIDTH, V2_MENU_HEIGHT - 32, help_line(m), COLOR_DIM);
}

/* ---------------------------------------------------------------------------------------------
 * The slots of the savestates
 */

/* Where a slot's cell is: slots 1 to 3 in the top row, 4 and 5 below, between them. */
static void slot_cell(unsigned slot, int *x, int *y)
{
    const int step = CELL_W + GRID_GAP;

    if (slot < V2_MENU_GRID_COLUMNS) {
        *x = GRID_LEFT + (int)slot * step;
        *y = GRID_TOP;
    } else {
        *x = GRID_LEFT + step / 2 + (int)(slot - V2_MENU_GRID_COLUMNS) * step;
        *y = GRID_TOP + GRID_ROW;
    }
}

/* Dots darkened: the picture of a savestate that cannot be loaded. */
static void darken(const canvas *c, int x, int y, int w, int h)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < V2_MENU_HEIGHT; ++j) {
        for (int i = x < 0 ? 0 : x; i < x + w && i < V2_MENU_WIDTH; ++i) {
            uint32_t *p = &c->pixels[(size_t)j * V2_MENU_WIDTH + (size_t)i];

            *p = (*p & UINT32_C(0xFF000000)) | ((*p >> 2) & UINT32_C(0x003F3F3F));
        }
    }
}

/* The slot whose savestate was made last (V2_SAVESTATE_SLOTS: none). */
static unsigned newest_slot(const v2_menu *m)
{
    unsigned best = V2_SAVESTATE_SLOTS;

    for (unsigned i = 0; i < V2_SAVESTATE_SLOTS; ++i) {
        const v2_savestate *s = &m->slots[i].savestate;

        if (s->used && (best == V2_SAVESTATE_SLOTS || s->made > m->slots[best].savestate.made)) {
            best = i;
        }
    }
    return best;
}

/* What a slot's cell says of it: "2  ACT 2  SCENE 1", "3  EMPTY". */
static void slot_label(const v2_menu *m, unsigned slot, char *out, size_t capacity)
{
    const v2_savestate *s = &m->slots[slot].savestate;
    unsigned act;
    unsigned scene;

    if (!s->used) {
        snprintf(out, capacity, "%u  EMPTY", slot + 1u);
    } else if (v2_game_stage_act(s->stage, &act, &scene)) {
        snprintf(out, capacity, "%u  ACT %u  SCENE %u", slot + 1u, act, scene);
    } else {
        snprintf(out, capacity, "%u", slot + 1u);
    }
}

/* The details of the slot chosen: what it holds, then when and by what it was made. */
static void slot_details(const v2_menu *m, char *first, char *second, size_t capacity)
{
    const v2_menu_slot *ms = &m->slots[m->slot];
    const v2_savestate *s = &ms->savestate;
    char duration[32];
    char date[32];
    unsigned act;
    unsigned scene;

    second[0] = '\0';
    if (!s->used) {
        snprintf(first, capacity, "Savestate %u: empty", m->slot + 1u);
        return;
    }
    v2_game_format_duration(s->play_seconds, duration, sizeof duration);
    if (v2_game_stage_act(s->stage, &act, &scene)) {
        snprintf(first, capacity, "Savestate %u - act %u, scene %u - played %s", m->slot + 1u, act,
                 scene, duration);
    } else {
        snprintf(first, capacity, "Savestate %u - played %s", m->slot + 1u, duration);
    }
    if (!ms->usable) {
        snprintf(second, capacity, "Made by %s: this version cannot load it",
                 s->version[0] != '\0' ? s->version : "another version");
        return;
    }
    if (s->made > 0) {
        v2_game_format_date(s->made, date, sizeof date);
        snprintf(second, capacity, "Made %s%s%s", date, s->version[0] != '\0' ? " by " : "",
                 s->version);
    }
}

/*
 * The page of the slots: their thumbnails (or "EMPTY"), the one chosen
 * framed, the one made last marked; to load, those that cannot be loaded
 * darkened; the details of the one chosen below, then the message or the keys.
 */
static void draw_slots(const v2_menu *m, const canvas *c)
{
    const unsigned newest = newest_slot(m);
    char first[96];
    char second[96];
    char title[32];

    draw_text(c, GRID_LEFT, 6, page_title(m, title, sizeof title), COLOR_TITLE, 1);
    for (unsigned i = 0; i < V2_SAVESTATE_SLOTS; ++i) {
        const v2_menu_slot *ms = &m->slots[i];
        const bool used = ms->savestate.used;
        const bool is_chosen = i == m->slot;
        const bool dim = !m->slots_save && !slot_loadable(m, i);
        int x;
        int y;

        slot_cell(i, &x, &y);
        if (used && ms->thumbnail != NULL) {
            draw_thumbnail(c, x + 1, y + 1, ms->thumbnail);
        } else {
            fill(c, x + 1, y + 1, THUMB_W, THUMB_H, COLOR_PANEL);
            draw_centered(c, x, CELL_W, y + (CELL_H - GLYPH_HEIGHT) / 2,
                          used ? "NO PICTURE" : "EMPTY", dim ? COLOR_DISABLED : COLOR_DIM);
        }
        if (dim && used) {
            darken(c, x + 1, y + 1, THUMB_W, THUMB_H);
        }
        if (i == newest) {
            fill(c, x + 1, y + 1, 4 * GLYPH + 4, GLYPH_HEIGHT, COLOR_TITLE);
            draw_text(c, x + 3, y + 1, "LAST", COLOR_TAG_TEXT, 1);
        }
        if (is_chosen) {
            outline(c, x - 2, y - 2, CELL_W + 4, CELL_H + 4, 3, COLOR_TITLE);
        } else {
            outline(c, x, y, CELL_W, CELL_H, 1, COLOR_BORDER);
        }
        slot_label(m, i, first, sizeof first);
        draw_text(c, x + 1, y + CELL_H + 4, first,
                  dim ? COLOR_DISABLED : (is_chosen ? COLOR_CHOSEN : COLOR_TEXT), 1);
        if (used && ms->savestate.made > 0) {
            v2_game_format_date(ms->savestate.made, second, sizeof second);
            draw_text(c, x + 1, y + CELL_H + 20, second, dim ? COLOR_DISABLED : COLOR_VALUE, 1);
        }
    }
    fill(c, GRID_LEFT, GRID_DETAILS - 4, V2_MENU_WIDTH - 2 * GRID_LEFT, 1, COLOR_BORDER);
    slot_details(m, first, second, sizeof first);
    draw_centered(c, 0, V2_MENU_WIDTH, GRID_DETAILS, first, COLOR_TEXT);
    draw_centered(c, 0, V2_MENU_WIDTH, GRID_DETAILS + 16, second,
                  m->slots[m->slot].usable ? COLOR_DIM : COLOR_NOTE);
    if (m->message[0] != '\0') {
        draw_centered(c, 0, V2_MENU_WIDTH, V2_MENU_HEIGHT - 18, m->message, COLOR_NOTE);
    } else {
        draw_centered(c, 0, V2_MENU_WIDTH, V2_MENU_HEIGHT - 18, help_line(m), COLOR_DIM);
    }
}

/* ---------------------------------------------------------------------------------------------
 * The controls
 */

/* The page of the controls, in the menu's dots: the panel is the tutorial's. */
enum {
    CONTROLS_LABEL_X = TUTORIAL_X + 24,
    CONTROLS_HEAD_Y = TUTORIAL_Y + 38,
    CONTROLS_TOP = TUTORIAL_Y + 66, /* the first action's line */
    CONTROLS_ROW = 20,
    CONTROLS_GAP = 10, /* between the actions and the lines below them */
    CONTROLS_NOTE_Y = CONTROLS_TOP + CONTROLS_ROWS * CONTROLS_ROW + CONTROLS_GAP + 20,
    CONTROLS_MESSAGE_Y = CONTROLS_NOTE_Y + 26
};

static const int k_cell_x[CONTROLS_COLUMNS] = {128, 240, 360, 424};
static const int k_cell_w[CONTROLS_COLUMNS] = {104, 104, 56, 56};

/* A line's top on the page of the controls. */
static int controls_row_y(unsigned row)
{
    return CONTROLS_TOP + (int)row * CONTROLS_ROW + (row >= V2_ACTIONS ? CONTROLS_GAP : 0);
}

/* A text cut, at its end, to fit in a width. */
static void fit(const canvas *c, char *text, int width)
{
    size_t length = strlen(text);

    while (length > 0 && text_width(c, text) > width) {
        do {
            --length; /* back to the start of a character */
        } while (length > 0 && ((unsigned char)text[length] & 0xC0u) == 0x80u);
        text[length] = '\0';
    }
}

static void draw_controls(const v2_menu *m, const canvas *c)
{
    const int left = TUTORIAL_X + 8;
    const int width = TUTORIAL_W - 16;
    const int keyboard_x = k_cell_x[0];
    const int keyboard_w = k_cell_x[1] + k_cell_w[1] - keyboard_x;
    const int pad_x = k_cell_x[2];
    const int pad_w = k_cell_x[3] + k_cell_w[3] - pad_x;
    char name[48];

    frame_box(c, TUTORIAL_X, TUTORIAL_Y, TUTORIAL_W, TUTORIAL_H);
    draw_centered(c, TUTORIAL_X, TUTORIAL_W, TUTORIAL_Y + 9, page_of(m)->title, COLOR_TITLE);
    draw_centered(c, keyboard_x, keyboard_w, CONTROLS_HEAD_Y, "KEYBOARD", COLOR_DIM);
    draw_centered(c, pad_x, pad_w, CONTROLS_HEAD_Y, "GAMEPAD", COLOR_DIM);
    fill(c, left, CONTROLS_HEAD_Y + 20, width, 1, COLOR_BORDER);
    for (unsigned a = 0; a < V2_ACTIONS; ++a) {
        const int y = controls_row_y(a);
        const bool chosen_row = a == m->cursor;

        if (chosen_row) {
            fill(c, left, y - 2, width, CONTROLS_ROW, COLOR_BAR);
        }
        draw_text(c, CONTROLS_LABEL_X, y, v2_action_name((v2_action)a),
                  chosen_row ? COLOR_CHOSEN : COLOR_TEXT, 1);
        for (unsigned column = 0; column < CONTROLS_COLUMNS; ++column) {
            const bool chosen = chosen_row && column == m->controls_column;
            const bool waiting = chosen && m->waiting != V2_MENU_WAIT_NONE;
            uint32_t color = chosen ? COLOR_CHOSEN : COLOR_VALUE;

            cell_name(m, a, column, name, sizeof name);
            if (waiting) {
                snprintf(name, sizeof name, "...");
                color = COLOR_TITLE;
            } else if (strcmp(name, "-") == 0) {
                color = COLOR_DIM;
            }
            fit(c, name, k_cell_w[column] - 8);
            if (chosen) {
                fill(c, k_cell_x[column], y - 2, k_cell_w[column], CONTROLS_ROW, COLOR_PANEL);
                outline(c, k_cell_x[column], y - 2, k_cell_w[column], CONTROLS_ROW, 1, COLOR_TITLE);
            }
            draw_centered(c, k_cell_x[column], k_cell_w[column], y, name, color);
        }
    }
    fill(c, left, controls_row_y(CONTROLS_RESET_ROW) - CONTROLS_GAP / 2 - 2, width, 1,
         COLOR_BORDER);
    for (unsigned row = CONTROLS_RESET_ROW; row < CONTROLS_ROWS; ++row) {
        const int y = controls_row_y(row);
        const bool chosen = row == m->cursor;

        if (chosen) {
            fill(c, left, y - 2, width, CONTROLS_ROW, COLOR_BAR);
        }
        draw_centered(c, TUTORIAL_X, TUTORIAL_W, y,
                      row == CONTROLS_RESET_ROW ? "Reset to defaults" : k_labels[ITEM_BACK],
                      chosen ? COLOR_CHOSEN : COLOR_TEXT);
    }
    draw_centered(c, TUTORIAL_X, TUTORIAL_W, CONTROLS_NOTE_Y,
                  "The D-pad and the left stick move Yuko too.", COLOR_DIM);
    if (m->waiting != V2_MENU_WAIT_NONE && m->cursor < V2_ACTIONS) {
        snprintf(name, sizeof name, "%s: press %s", v2_action_name((v2_action)m->cursor),
                 m->waiting == V2_MENU_WAIT_KEY ? "a key" : "a button");
        draw_centered(c, TUTORIAL_X, TUTORIAL_W, CONTROLS_MESSAGE_Y, name, COLOR_TITLE);
    } else if (m->message[0] != '\0') {
        draw_centered(c, TUTORIAL_X, TUTORIAL_W, CONTROLS_MESSAGE_Y, m->message, COLOR_NOTE);
    }
    draw_centered(c, 0, V2_MENU_WIDTH, V2_MENU_HEIGHT - 32, help_line(m), COLOR_DIM);
}

/* The page's title shown in its panel: all but the start menu's first page (the artwork's). */
static bool titled(const v2_menu *m)
{
    return m->in_game || m->page != PAGE_START;
}

/*
 * The rows of the page's panel for so many lines: its title, its question,
 * the lines, and over a game the message (the start menu shows it at its
 * foot).
 */
static int panel_rows(const v2_menu *m, unsigned lines)
{
    return (titled(m) ? 2 : 0) + (page_of(m)->question != NULL ? 2 : 0) + (int)lines +
           (m->in_game && m->message[0] != '\0' ? 2 : 0);
}

static int panel_height(int rows)
{
    return rows * ROW + ROW;
}

/* The most lines the page can have: a new game's, with its cheats' own. */
static unsigned longest_form(const v2_menu *m)
{
    item_id items[ITEMS_MAX];
    unsigned count = items_of(m, (page_id)m->page, items);

    if (m->page == PAGE_NEW_GAME && !m->new_game.cheats) {
        count += 2; /* the act to start at, the full equipment */
    }
    return count;
}

bool v2_menu_artwork_place(const v2_menu *m, v2_menu_place *place)
{
    int height;
    int width;

    if (m->in_game || m->page == PAGE_CONTINUE || m->page == PAGE_CONTROLS ||
        m->artwork_width <= 0 || m->artwork_height <= 0) {
        return false;
    }
    height = START_FOOT - FOOT_GAP - panel_height(panel_rows(m, longest_form(m))) - PANEL_GAP -
             GLYPH_HEIGHT - SUBTITLE_GAP - START_TOP;
    if (height <= 0) {
        return false;
    }
    width = (int)(((long long)height * m->artwork_width + m->artwork_height / 2) /
                  m->artwork_height);
    if (width > V2_MENU_WIDTH) {
        width = V2_MENU_WIDTH;
        height =
            (int)(((long long)width * m->artwork_height + m->artwork_width / 2) / m->artwork_width);
    }
    if (width <= 0 || height <= 0) {
        return false;
    }
    place->x = (V2_MENU_WIDTH - width) / 2;
    place->y = START_TOP;
    place->width = width;
    place->height = height;
    return true;
}

void v2_menu_draw(const v2_menu *m, const uint8_t *cgrom, uint32_t *pixels)
{
    const canvas c = {pixels, cgrom, m->latin1};
    const page_def *page = page_of(m);
    item_id items[ITEMS_MAX];
    const unsigned count = items_of(m, (page_id)m->page, items);
    const int panel_w = PANEL_COLUMNS * GLYPH;
    const int panel_x = (V2_MENU_WIDTH - panel_w) / 2;
    const int panel_h = panel_height(panel_rows(m, count));
    char title[32];
    int panel_y;
    int y;

    fill(&c, 0, 0, V2_MENU_WIDTH, V2_MENU_HEIGHT, m->in_game ? COLOR_OVER_GAME : COLOR_START_BACK);
    if (cgrom == NULL) {
        return;
    }
    if (m->page == PAGE_CONTINUE) {
        draw_continue(m, &c);
        return;
    }
    if (m->page == PAGE_SLOTS && has_slots(m)) {
        draw_slots(m, &c);
        return;
    }
    if (m->page == PAGE_TUTORIAL && has_tutorial(m)) {
        draw_tutorial(m, &c);
        return;
    }
    if (m->page == PAGE_CONTROLS) {
        draw_controls(m, &c);
        return;
    }
    if (!m->in_game) {
        /*
         * At the top, the artwork (the host draws it at its place) or the game's name in
         * large letters; then what the program is, in yellow; the panel just under it.
         */
        const char *subtitle = "Valis 2 - Sharp X68000 - Native recompilation";
        v2_menu_place artwork;
        int subtitle_y;

        if (v2_menu_artwork_place(m, &artwork)) {
            subtitle_y = artwork.y + artwork.height + SUBTITLE_GAP;
        } else {
            const char *name = "VALIS II";

            draw_text(&c, (V2_MENU_WIDTH - text_width(&c, name) * NAME_SCALE) / 2, NAME_TOP, name,
                      COLOR_TITLE, NAME_SCALE);
            subtitle_y = NAME_TOP + GLYPH_HEIGHT * NAME_SCALE + 8;
        }
        draw_centered(&c, 0, V2_MENU_WIDTH, subtitle_y, subtitle, COLOR_TITLE);
        panel_y = subtitle_y + GLYPH_HEIGHT + PANEL_GAP;
    } else {
        panel_y = (V2_MENU_HEIGHT - panel_h) / 2;
    }
    frame_box(&c, panel_x, panel_y, panel_w, panel_h);
    y = panel_y + ROW / 2 + 1;
    if (titled(m)) {
        draw_centered(&c, panel_x, panel_w, y, page_title(m, title, sizeof title), COLOR_TITLE);
        y += 2 * ROW;
    }
    if (page->question != NULL) {
        draw_centered(&c, panel_x, panel_w, y, page->question, COLOR_TEXT);
        y += 2 * ROW;
    }
    for (unsigned i = 0; i < count; ++i) {
        const item_id item = items[i];
        const bool chosen = i == m->cursor;
        const uint32_t color = disabled(m, item) ? COLOR_DISABLED
                               : chosen          ? COLOR_CHOSEN
                                                 : COLOR_TEXT;
        char buffer[32];
        const char *value = value_of(m, item, buffer, sizeof buffer);

        if (chosen) {
            fill(&c, panel_x + 4, y - 1, panel_w - 8, ROW, COLOR_BAR);
        }
        if (value != NULL) {
            const int value_w = text_width(&c, value);
            const int right = panel_x + panel_w - 3 * GLYPH;

            draw_text(&c, panel_x + 3 * GLYPH, y, k_labels[item], color, 1);
            draw_text(&c, right - value_w, y, value, chosen ? COLOR_CHOSEN : COLOR_VALUE, 1);
            if (chosen) {
                draw_text(&c, right - value_w - 2 * GLYPH, y, "<", COLOR_VALUE, 1);
                draw_text(&c, right + GLYPH, y, ">", COLOR_VALUE, 1);
            }
        } else {
            draw_centered(&c, panel_x, panel_w, y, k_labels[item], color);
        }
        y += ROW;
    }
    if (m->in_game) {
        if (m->message[0] != '\0') {
            y += ROW;
            draw_centered(&c, panel_x, panel_w, y, m->message, COLOR_NOTE);
        }
        draw_centered(&c, 0, V2_MENU_WIDTH, V2_MENU_HEIGHT - 32, help_line(m), COLOR_DIM);
        return;
    }
    /* The start menu's foot: the keys, or the message in their place; the version. */
    if (m->message[0] != '\0') {
        draw_centered(&c, 0, V2_MENU_WIDTH, START_FOOT, m->message, COLOR_NOTE);
    } else {
        draw_centered(&c, 0, V2_MENU_WIDTH, START_FOOT, help_line(m), COLOR_DIM);
    }
    if (m->version != NULL) {
        draw_text(&c, V2_MENU_WIDTH - text_width(&c, m->version) - GLYPH, START_FOOT, m->version,
                  COLOR_DIM, 1);
    }
}

/* ---------------------------------------------------------------------------------------------
 * As text
 */

/* A copy keeping only ASCII (other characters as '?'). */
static void ascii_copy(char *out, size_t capacity, const char *text)
{
    size_t n = 0;
    size_t length = strlen(text);

    while (length > 0 && n + 1 < capacity) {
        uint32_t cp = '?';
        const size_t used = v2_utf8_decode(text, length, &cp);

        if (used == 0) {
            break;
        }
        out[n++] = (char)(cp >= 0x20 && cp < 0x7F ? cp : '?');
        text += used;
        length -= used;
    }
    out[n] = '\0';
}

/* The page of the slots as text: a line a slot ("*" before the one made last), then the details. */
static size_t slots_text(const v2_menu *m, char lines[][V2_MENU_COLUMNS + 1], size_t capacity,
                         size_t count)
{
    const unsigned newest = newest_slot(m);
    char first[96];
    char second[96];

    for (unsigned i = 0; i < V2_SAVESTATE_SLOTS && count < capacity; ++i) {
        const bool dim = !m->slots_save && !slot_loadable(m, i);

        slot_label(m, i, first, sizeof first);
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s%s %s%s", i == m->slot ? ">" : " ",
                 i == newest ? "*" : " ", first,
                 dim && m->slots[i].savestate.used ? " (cannot be loaded)" : "");
    }
    slot_details(m, first, second, sizeof first);
    if (count < capacity) {
        ascii_copy(lines[count++], V2_MENU_COLUMNS + 1, first);
    }
    if (second[0] != '\0' && count < capacity) {
        ascii_copy(lines[count++], V2_MENU_COLUMNS + 1, second);
    }
    return count;
}

/* The page of the thumbnails as text: a line a game, then the chosen one's details. */
static size_t continue_text(const v2_menu *m, char lines[][V2_MENU_COLUMNS + 1], size_t capacity,
                            size_t count)
{
    char line[128];

    for (unsigned i = 0; i < m->game_count && count < capacity; ++i) {
        const v2_game *g = &m->games[i].game;
        char where[32];
        char code[V2_SETTINGS_CODE];

        game_where(g, where, sizeof where);
        game_language_code(g, code, sizeof code);
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s %04u %s  %s%s",
                 i == m->chosen ? ">" : " ", g->number, where, code, g->cheats ? "  CHEATS" : "");
    }
    if (m->chosen < m->game_count && count < capacity) {
        game_settings_line(m, &m->games[m->chosen].game, line, sizeof line);
        ascii_copy(lines[count++], V2_MENU_COLUMNS + 1, line);
    }
    if (m->chosen < m->game_count && count < capacity) {
        continue_time_line(&m->games[m->chosen], line, sizeof line);
        ascii_copy(lines[count++], V2_MENU_COLUMNS + 1, line);
    }
    return count;
}

/*
 * A page of the tutorial as text: its title, then its rows as far as it is
 * scrolled, a mark before each ("[1]", "-", "???", "> " before the topic
 * chosen), then the keys.
 */
static size_t tutorial_text(const v2_menu *m, char lines[][V2_MENU_COLUMNS + 1], size_t capacity)
{
    v2_tutorial_row rows[V2_TUTORIAL_ROWS];
    int height = 0;
    const size_t row_count = tutorial_rows(m, m->tutorial_page, rows, &height);
    char text[V2_MENU_COLUMNS + 1];
    size_t count = 0;

    ascii_copy(text, sizeof text, v2_tutorial_page_title(m->tutorial, m->tutorial_page));
    snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s %u/%u", text, m->tutorial_page + 1u,
             (unsigned)V2_TUTORIAL_PAGES);
    for (size_t i = 0; i < row_count && count + 1 < capacity; ++i) {
        const v2_tutorial_row *row = &rows[i];
        char mark[8] = "";

        if (row->y < m->tutorial_scroll) {
            continue;
        }
        switch (row->mark) {
        case V2_TUTORIAL_MARK_NUMBER:
            snprintf(mark, sizeof mark, "[%u] ", row->value);
            break;
        case V2_TUTORIAL_MARK_GEM:
            snprintf(mark, sizeof mark, "(%c) ", row->value != 0 ? 'b' : 'r');
            break;
        case V2_TUTORIAL_MARK_WEAPON:
        case V2_TUTORIAL_MARK_MAGIC:
            snprintf(mark, sizeof mark, "[%c] ", row->mark == V2_TUTORIAL_MARK_WEAPON ? 'w' : 'm');
            break;
        case V2_TUTORIAL_MARK_ITEM:
            snprintf(mark, sizeof mark, "[i] ");
            break;
        case V2_TUTORIAL_MARK_DASH:
            snprintf(mark, sizeof mark, "- ");
            break;
        case V2_TUTORIAL_MARK_UNKNOWN:
            snprintf(mark, sizeof mark, "??? ");
            break;
        case V2_TUTORIAL_MARK_NONE:
            break;
        }
        if (row->style == V2_TUTORIAL_TOPIC) {
            snprintf(mark, sizeof mark, "%s", row->topic == m->tutorial_topic ? "> " : "  ");
        }
        ascii_copy(text, sizeof text, row->style == V2_TUTORIAL_PICTURE ? "[status bar]" : row->text);
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s%s", mark, text);
    }
    snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", help_line(m));
    return count;
}

/*
 * The page of the controls as text: its title, the columns' heads, a line an
 * action (the cell chosen in brackets, "..." while it waits), its own lines,
 * the message, the keys.
 */
static size_t controls_text(const v2_menu *m, char lines[][V2_MENU_COLUMNS + 1], size_t capacity)
{
    static const unsigned k_widths[CONTROLS_COLUMNS] = {12, 12, 5, 5};
    size_t count = 0;

    snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", page_of(m)->title);
    if (count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%-12s%-28s%s", "", "KEYBOARD", "GAMEPAD");
    }
    for (unsigned a = 0; a < V2_ACTIONS && count < capacity; ++a) {
        char line[V2_MENU_COLUMNS + 1];
        size_t length;

        length = (size_t)snprintf(line, sizeof line, "%s %-10s", a == m->cursor ? ">" : " ",
                                  v2_action_name((v2_action)a));
        for (unsigned column = 0; column < CONTROLS_COLUMNS && length < sizeof line; ++column) {
            const bool chosen = a == m->cursor && column == m->controls_column;
            char raw[48];
            char name[16];
            char cell[20];
            int n;

            cell_name(m, a, column, raw, sizeof raw);
            ascii_copy(name, k_widths[column] + 1u,
                       chosen && m->waiting != V2_MENU_WAIT_NONE ? "..." : raw);
            snprintf(cell, sizeof cell, chosen ? "[%s]" : " %s ", name);
            n = snprintf(line + length, sizeof line - length, "%-*s", (int)k_widths[column] + 2,
                         cell);
            length += n > 0 ? (size_t)n : 0;
        }
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", line);
    }
    for (unsigned row = CONTROLS_RESET_ROW; row < CONTROLS_ROWS && count < capacity; ++row) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s %s", row == m->cursor ? ">" : " ",
                 row == CONTROLS_RESET_ROW ? "Reset to defaults" : k_labels[ITEM_BACK]);
    }
    if (m->message[0] != '\0' && count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", m->message);
    }
    if (count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", help_line(m));
    }
    return count;
}

size_t v2_menu_text(const v2_menu *m, char lines[][V2_MENU_COLUMNS + 1], size_t capacity)
{
    const page_def *page = page_of(m);
    item_id items[ITEMS_MAX];
    const unsigned item_count = items_of(m, (page_id)m->page, items);
    char title[32];
    size_t count = 0;

    if (capacity == 0) {
        return 0;
    }
    if (m->page == PAGE_TUTORIAL && has_tutorial(m)) {
        return capacity >= 2 ? tutorial_text(m, lines, capacity) : 0;
    }
    if (m->page == PAGE_CONTROLS) {
        return controls_text(m, lines, capacity);
    }
    snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", page_title(m, title, sizeof title));
    if (page->question != NULL && count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", page->question);
    }
    if (m->page == PAGE_CONTINUE) {
        count = continue_text(m, lines, capacity, count);
    }
    if (m->page == PAGE_SLOTS && has_slots(m)) {
        count = slots_text(m, lines, capacity, count);
    }
    for (unsigned i = 0; i < item_count && count < capacity; ++i) {
        const item_id item = items[i];
        char buffer[32];
        char value[64];
        const char *v = value_of(m, item, buffer, sizeof buffer);

        if (v != NULL) {
            ascii_copy(value, sizeof value, v);
            snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s %-26s < %s >",
                     i == m->cursor ? ">" : " ", k_labels[item], value);
        } else {
            snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s %s%s", i == m->cursor ? ">" : " ",
                     k_labels[item], disabled(m, item) ? " (no game)" : "");
        }
    }
    if (m->message[0] != '\0' && count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", m->message);
    }
    if (count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", help_line(m));
    }
    return count;
}
