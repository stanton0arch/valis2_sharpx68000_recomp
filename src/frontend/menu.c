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
    PAGE_GAME_CHEATS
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
    ITEM_YES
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
};

enum { ITEMS_MAX = 10 };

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
        out[n++] = ITEM_BACK;
        break;
    case PAGE_GAME:
        out[n++] = ITEM_RESUME;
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
        out[n++] = ITEM_BACK;
        break;
    case PAGE_GAME_CHEATS:
        out[n++] = ITEM_REFILL_HEALTH;
        out[n++] = ITEM_END_SCENE;
        out[n++] = ITEM_BACK;
        break;
    }
    return n;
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

/* The page a page goes back to: the games' thumbnails for the question, else the menu's root. */
static void go_back(v2_menu *m)
{
    if (m->page == PAGE_DELETE) {
        m->page = PAGE_CONTINUE;
        return;
    }
    m->page = m->in_game ? PAGE_GAME : PAGE_START;
    m->cursor = m->back_cursor;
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
    case ITEM_CHEATS:
        go_to(m, PAGE_GAME_CHEATS, 0);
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
    }
    return V2_MENU_EVENT_NONE;
}

v2_menu_event v2_menu_press(v2_menu *m, v2_menu_key key)
{
    item_id item;

    m->message[0] = '\0';
    if (m->page == PAGE_CONTINUE) {
        return press_continue(m, key);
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
} canvas;

static void fill(const canvas *c, int x, int y, int w, int h, uint32_t color)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < V2_MENU_HEIGHT; ++j) {
        for (int i = x < 0 ? 0 : x; i < x + w && i < V2_MENU_WIDTH; ++i) {
            c->pixels[(size_t)j * V2_MENU_WIDTH + (size_t)i] = color;
        }
    }
}

/* The glyph of a character: its rows, how wide it is (8 or 16 dots); false when none. */
static bool glyph_of(const canvas *c, uint32_t cp, const uint8_t **rows, unsigned *width)
{
    if (cp >= 0x20 && cp < 0x7F) {
        *rows = c->cgrom + V2_CGROM_HALF16 + cp * 16u;
        *width = 8;
        return true;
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

/* The page of the thumbnails: six games a page, the one chosen framed, its details below. */
static void draw_continue(const v2_menu *m, const canvas *c)
{
    const unsigned page = m->chosen / GRID_PER_PAGE;
    const unsigned pages = (m->game_count + GRID_PER_PAGE - 1u) / GRID_PER_PAGE;
    const v2_game *chosen = m->chosen < m->game_count ? &m->games[m->chosen].game : NULL;
    char line[96];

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
        game_time_line(chosen, line, sizeof line);
        draw_centered(c, 0, V2_MENU_WIDTH, GRID_DETAILS + 16, line, COLOR_DIM);
    }
    draw_centered(c, 0, V2_MENU_WIDTH, V2_MENU_HEIGHT - 18, help_line(m), COLOR_DIM);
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

    if (m->in_game || m->page == PAGE_CONTINUE || m->artwork_width <= 0 ||
        m->artwork_height <= 0) {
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
    const canvas c = {pixels, cgrom};
    const page_def *page = page_of(m);
    item_id items[ITEMS_MAX];
    const unsigned count = items_of(m, (page_id)m->page, items);
    const int panel_w = PANEL_COLUMNS * GLYPH;
    const int panel_x = (V2_MENU_WIDTH - panel_w) / 2;
    const int panel_h = panel_height(panel_rows(m, count));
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
        draw_centered(&c, panel_x, panel_w, y, page->title, COLOR_TITLE);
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
    return count;
}

size_t v2_menu_text(const v2_menu *m, char lines[][V2_MENU_COLUMNS + 1], size_t capacity)
{
    const page_def *page = page_of(m);
    item_id items[ITEMS_MAX];
    const unsigned item_count = items_of(m, (page_id)m->page, items);
    size_t count = 0;

    if (capacity == 0) {
        return 0;
    }
    snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", page->title);
    if (page->question != NULL && count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", page->question);
    }
    if (m->page == PAGE_CONTINUE) {
        count = continue_text(m, lines, capacity, count);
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
