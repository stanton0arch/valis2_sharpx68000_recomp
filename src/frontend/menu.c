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
    PAGE_GAME,
    PAGE_SETTINGS,
    PAGE_DEVELOPER,      /* from the start menu: games that start otherwise */
    PAGE_GAME_DEVELOPER, /* over a game: what changes it */
    PAGE_CONFIRM_END,
    PAGE_CONFIRM_QUIT
} page_id;

typedef enum item_id {
    ITEM_START,
    ITEM_MUSIC,
    ITEM_SETTINGS,
    ITEM_DEVELOPER,
    ITEM_QUIT,
    ITEM_RESUME,
    ITEM_END_GAME,
    ITEM_LANGUAGE,
    ITEM_SUBTITLES,
    ITEM_OPENING,
    ITEM_VOLUME,
    ITEM_DISPLAY,
    ITEM_BACKGROUND,
    ITEM_BACK,
    ITEM_DEVELOPER_MENU,
    ITEM_ACT,
    ITEM_FULL_EQUIPMENT,
    ITEM_REFILL_HEALTH,
    ITEM_END_SCENE,
    ITEM_NO,
    ITEM_YES
} item_id;

static const char *const k_labels[] = {
    [ITEM_START] = "Start the game",
    [ITEM_MUSIC] = "Music mode",
    [ITEM_SETTINGS] = "Settings",
    [ITEM_DEVELOPER] = "Developer",
    [ITEM_QUIT] = "Quit",
    [ITEM_RESUME] = "Resume",
    [ITEM_END_GAME] = "End this game",
    [ITEM_LANGUAGE] = "Language",
    [ITEM_SUBTITLES] = "Subtitles",
    [ITEM_OPENING] = "Opening",
    [ITEM_VOLUME] = "Volume",
    [ITEM_DISPLAY] = "Display",
    [ITEM_BACKGROUND] = "In the background",
    [ITEM_BACK] = "Back",
    [ITEM_DEVELOPER_MENU] = "The game's developer menu",
    [ITEM_ACT] = "Start at act",
    [ITEM_FULL_EQUIPMENT] = "Full equipment",
    [ITEM_REFILL_HEALTH] = "Refill the health",
    [ITEM_END_SCENE] = "End the scene",
    [ITEM_NO] = "No",
    [ITEM_YES] = "Yes",
};

static const item_id k_start_items[] = {ITEM_START, ITEM_MUSIC, ITEM_SETTINGS, ITEM_DEVELOPER,
                                        ITEM_QUIT};
static const item_id k_game_items[] = {ITEM_RESUME, ITEM_SETTINGS, ITEM_DEVELOPER, ITEM_END_GAME,
                                       ITEM_QUIT};
static const item_id k_settings_items[] = {ITEM_LANGUAGE, ITEM_SUBTITLES, ITEM_OPENING,
                                           ITEM_VOLUME,   ITEM_DISPLAY,   ITEM_BACKGROUND,
                                           ITEM_BACK};
static const item_id k_developer_items[] = {ITEM_DEVELOPER_MENU, ITEM_ACT, ITEM_FULL_EQUIPMENT,
                                            ITEM_BACK};
static const item_id k_game_developer_items[] = {ITEM_REFILL_HEALTH, ITEM_END_SCENE,
                                                 ITEM_FULL_EQUIPMENT, ITEM_BACK};
static const item_id k_confirm_items[] = {ITEM_NO, ITEM_YES};

typedef struct page_def {
    const char *title;
    const char *question; /* above the lines, or NULL */
    const item_id *items;
    unsigned count;
} page_def;

#define ITEMS(list) list, (unsigned)(sizeof list / sizeof list[0])

static const page_def k_pages[] = {
    [PAGE_START] = {"VALIS II", NULL, ITEMS(k_start_items)},
    [PAGE_GAME] = {"PAUSE", NULL, ITEMS(k_game_items)},
    [PAGE_SETTINGS] = {"SETTINGS", NULL, ITEMS(k_settings_items)},
    [PAGE_DEVELOPER] = {"DEVELOPER", NULL, ITEMS(k_developer_items)},
    [PAGE_GAME_DEVELOPER] = {"DEVELOPER", NULL, ITEMS(k_game_developer_items)},
    [PAGE_CONFIRM_END] = {"END THIS GAME", "What was not saved is lost.", ITEMS(k_confirm_items)},
    [PAGE_CONFIRM_QUIT] = {"QUIT", "What was not saved is lost.", ITEMS(k_confirm_items)},
};

/* The stages acts 1 to 6 begin at. */
static const unsigned k_act_stages[V2_MENU_ACTS] = {1, 4, 7, 9, 13, 16};

unsigned v2_menu_act_stage(unsigned act)
{
    return act >= 1 && act <= V2_MENU_ACTS ? k_act_stages[act - 1] : 1;
}

void v2_menu_init(v2_menu *m, v2_settings *settings, const char *version)
{
    memset(m, 0, sizeof *m);
    m->settings = settings;
    m->act = 1;
    m->version = version;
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

void v2_menu_open(v2_menu *m, bool in_game)
{
    m->in_game = in_game;
    m->page = in_game ? PAGE_GAME : PAGE_START;
    m->cursor = 0;
    m->back_cursor = 0;
    m->later = false;
    m->message[0] = '\0';
}

void v2_menu_set_message(v2_menu *m, const char *message)
{
    snprintf(m->message, sizeof m->message, "%s", message);
}

static const page_def *page_of(const v2_menu *m)
{
    return &k_pages[m->page];
}

static item_id item_at(const v2_menu *m)
{
    return page_of(m)->items[m->cursor];
}

/* The page a sub-page goes back to: the menu's root. */
static void go_back(v2_menu *m)
{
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
 * The settings' values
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

static void change_language(v2_menu *m, int direction)
{
    v2_settings *s = m->settings;
    const int i = language_index(m, s->language);
    unsigned next;

    if (m->language_count == 0) {
        return;
    }
    next = i < 0 ? 0 : step((unsigned)i, m->language_count, direction);
    snprintf(s->language, sizeof s->language, "%s", m->languages[next].code);
}

/* The subtitles' choices: as the texts, each language, none. */
static void change_subtitles(v2_menu *m, int direction)
{
    v2_settings *s = m->settings;
    const unsigned n = m->language_count + 2u;
    unsigned at;

    if (strcmp(s->subtitles, V2_SUBTITLES_SAME) == 0) {
        at = 0;
    } else if (strcmp(s->subtitles, V2_SUBTITLES_OFF) == 0) {
        at = n - 1u;
    } else {
        const int i = language_index(m, s->subtitles);

        at = i < 0 ? 0 : (unsigned)i + 1u;
    }
    at = step(at, n, direction);
    if (at == 0) {
        snprintf(s->subtitles, sizeof s->subtitles, "%s", V2_SUBTITLES_SAME);
    } else if (at == n - 1u) {
        snprintf(s->subtitles, sizeof s->subtitles, "%s", V2_SUBTITLES_OFF);
    } else {
        snprintf(s->subtitles, sizeof s->subtitles, "%s", m->languages[at - 1u].code);
    }
}

/* A choice changed (direction -1 or +1; wrap: the confirm key, which goes round). */
static v2_menu_event change(v2_menu *m, item_id item, int direction, bool wrap)
{
    v2_settings *s = m->settings;

    switch (item) {
    case ITEM_LANGUAGE:
        change_language(m, direction);
        m->later = m->later || m->in_game;
        return V2_MENU_EVENT_SETTINGS;
    case ITEM_SUBTITLES:
        change_subtitles(m, direction);
        m->later = m->later || m->in_game;
        return V2_MENU_EVENT_SETTINGS;
    case ITEM_OPENING:
        s->skip_opening = !s->skip_opening;
        m->later = m->later || m->in_game;
        return V2_MENU_EVENT_SETTINGS;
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
    case ITEM_BACKGROUND:
        s->pause_inactive = !s->pause_inactive;
        return V2_MENU_EVENT_SETTINGS;
    case ITEM_FULL_EQUIPMENT:
        s->full_equipment = !s->full_equipment;
        return V2_MENU_EVENT_SETTINGS;
    case ITEM_ACT:
        m->act = step(m->act - 1u, V2_MENU_ACTS, direction) + 1u;
        return V2_MENU_EVENT_NONE;
    default:
        return V2_MENU_EVENT_NONE;
    }
}

static bool is_choice(item_id item)
{
    return (item >= ITEM_LANGUAGE && item <= ITEM_BACKGROUND) || item == ITEM_ACT ||
           item == ITEM_FULL_EQUIPMENT;
}

/* The value shown for a choice, or NULL. */
static const char *value_of(const v2_menu *m, item_id item, char *out, size_t capacity)
{
    const v2_settings *s = m->settings;

    switch (item) {
    case ITEM_LANGUAGE:
        return language_name(m, s->language);
    case ITEM_SUBTITLES:
        if (strcmp(s->subtitles, V2_SUBTITLES_SAME) == 0) {
            return "As the texts";
        }
        if (strcmp(s->subtitles, V2_SUBTITLES_OFF) == 0) {
            return "None";
        }
        return language_name(m, s->subtitles);
    case ITEM_OPENING:
        return s->skip_opening ? "Skipped" : "Played";
    case ITEM_VOLUME:
        if (s->volume == 0) {
            return "Muted";
        }
        snprintf(out, capacity, "%u %%", s->volume);
        return out;
    case ITEM_DISPLAY:
        return s->fullscreen ? "Fullscreen" : "Window";
    case ITEM_BACKGROUND:
        return s->pause_inactive ? "Paused" : "Running";
    case ITEM_FULL_EQUIPMENT:
        return s->full_equipment ? "On" : "Off";
    case ITEM_ACT:
        snprintf(out, capacity, "%u", m->act);
        return out;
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
    case ITEM_START:
        return V2_MENU_EVENT_START;
    case ITEM_MUSIC:
        return V2_MENU_EVENT_MUSIC_MODE;
    case ITEM_SETTINGS:
        go_to(m, PAGE_SETTINGS, 0);
        return V2_MENU_EVENT_NONE;
    case ITEM_DEVELOPER:
        go_to(m, m->in_game ? PAGE_GAME_DEVELOPER : PAGE_DEVELOPER, 0);
        return V2_MENU_EVENT_NONE;
    case ITEM_QUIT:
        if (m->in_game) {
            go_to(m, PAGE_CONFIRM_QUIT, 0);
            return V2_MENU_EVENT_NONE;
        }
        return V2_MENU_EVENT_QUIT;
    case ITEM_RESUME:
        return V2_MENU_EVENT_RESUME;
    case ITEM_REFILL_HEALTH:
        return V2_MENU_EVENT_REFILL_HEALTH;
    case ITEM_END_SCENE:
        return V2_MENU_EVENT_END_SCENE;
    case ITEM_END_GAME:
        go_to(m, PAGE_CONFIRM_END, 0);
        return V2_MENU_EVENT_NONE;
    case ITEM_BACK:
    case ITEM_NO:
        go_back(m);
        return V2_MENU_EVENT_NONE;
    case ITEM_DEVELOPER_MENU:
        return V2_MENU_EVENT_DEVELOPER_MENU;
    case ITEM_ACT:
        return V2_MENU_EVENT_ACT;
    case ITEM_YES:
        return m->page == PAGE_CONFIRM_QUIT ? V2_MENU_EVENT_QUIT : V2_MENU_EVENT_END_GAME;
    default:
        return change(m, item, 1, true);
    }
}

v2_menu_event v2_menu_press(v2_menu *m, v2_menu_key key)
{
    const page_def *page = page_of(m);
    const item_id item = item_at(m);

    m->message[0] = '\0';
    switch (key) {
    case V2_MENU_UP:
        m->cursor = step(m->cursor, page->count, -1);
        return V2_MENU_EVENT_NONE;
    case V2_MENU_DOWN:
        m->cursor = step(m->cursor, page->count, 1);
        return V2_MENU_EVENT_NONE;
    case V2_MENU_LEFT:
    case V2_MENU_RIGHT:
        if (is_choice(item)) {
            return change(m, item, key == V2_MENU_LEFT ? -1 : 1, false);
        }
        return V2_MENU_EVENT_NONE;
    case V2_MENU_CONFIRM:
        return choose(m, item);
    case V2_MENU_BACK:
        if (m->page == PAGE_GAME) {
            return V2_MENU_EVENT_RESUME;
        }
        if (m->page != PAGE_START) {
            go_back(m);
        }
        return V2_MENU_EVENT_NONE;
    }
    return V2_MENU_EVENT_NONE;
}

/* ---------------------------------------------------------------------------------------------
 * The picture
 */

/* Colours, 0xAARRGGBB. */
#define COLOR_OVER_GAME UINT32_C(0xB0000000) /* the game behind, darkened */
#define COLOR_START_BACK UINT32_C(0xFF080A12)
#define COLOR_PANEL UINT32_C(0xF0141C2C)
#define COLOR_BORDER UINT32_C(0xFF5A6A8A)
#define COLOR_TITLE UINT32_C(0xFFFFD866)
#define COLOR_TEXT UINT32_C(0xFFC8D0E0)
#define COLOR_BAR UINT32_C(0xFF2C4A86)
#define COLOR_CHOSEN UINT32_C(0xFFFFFFFF)
#define COLOR_VALUE UINT32_C(0xFF9FD0FF)
#define COLOR_DIM UINT32_C(0xFF8088A0)
#define COLOR_NOTE UINT32_C(0xFFFFC080)

enum { PANEL_COLUMNS = 44, ROW = 18 /* a line of the panel */, GLYPH = 8 };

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

static void frame_box(const canvas *c, int x, int y, int w, int h)
{
    fill(c, x, y, w, h, COLOR_PANEL);
    fill(c, x, y, w, 1, COLOR_BORDER);
    fill(c, x, y + h - 1, w, 1, COLOR_BORDER);
    fill(c, x, y, 1, h, COLOR_BORDER);
    fill(c, x + w - 1, y, 1, h, COLOR_BORDER);
}

static const char *help_line(const v2_menu *m)
{
    if (m->page == PAGE_START) {
        return "Enter / A: choose";
    }
    if (m->page == PAGE_GAME) {
        return "Enter / A: choose    Esc / B: back to the game";
    }
    return "Enter / A: choose    Esc / B: back";
}

void v2_menu_draw(const v2_menu *m, const uint8_t *cgrom, uint32_t *pixels)
{
    const canvas c = {pixels, cgrom};
    const page_def *page = page_of(m);
    const int panel_w = PANEL_COLUMNS * GLYPH;
    const int panel_x = (V2_MENU_WIDTH - panel_w) / 2;
    /* The start menu's first page has the large title above it instead of its own. */
    const bool titled = m->in_game || m->page != PAGE_START;
    const int rows = (titled ? 2 : 0) + (page->question != NULL ? 2 : 0) + (int)page->count +
                     ((m->later || m->message[0] != '\0') ? 2 : 0);
    const int panel_h = rows * ROW + ROW;
    int panel_y;
    int y;

    fill(&c, 0, 0, V2_MENU_WIDTH, V2_MENU_HEIGHT, m->in_game ? COLOR_OVER_GAME : COLOR_START_BACK);
    if (cgrom == NULL) {
        return;
    }
    if (!m->in_game) {
        /* The title, large, over the start menu's pages. */
        const char *title = "VALIS II";
        const char *subtitle = "Sharp X68000 - native recompilation";

        draw_text(&c, (V2_MENU_WIDTH - text_width(&c, title) * 3) / 2, 28, title, COLOR_TITLE, 3);
        draw_text(&c, (V2_MENU_WIDTH - text_width(&c, subtitle)) / 2, 84, subtitle, COLOR_DIM, 1);
        panel_y = 124;
    } else {
        panel_y = (V2_MENU_HEIGHT - panel_h) / 2;
    }
    frame_box(&c, panel_x, panel_y, panel_w, panel_h);
    y = panel_y + ROW / 2 + 1;
    if (titled) {
        draw_text(&c, panel_x + (panel_w - text_width(&c, page->title)) / 2, y, page->title,
                  COLOR_TITLE, 1);
        y += 2 * ROW;
    }
    if (page->question != NULL) {
        draw_text(&c, panel_x + (panel_w - text_width(&c, page->question)) / 2, y, page->question,
                  COLOR_TEXT, 1);
        y += 2 * ROW;
    }
    for (unsigned i = 0; i < page->count; ++i) {
        const item_id item = page->items[i];
        const bool chosen = i == m->cursor;
        const uint32_t color = chosen ? COLOR_CHOSEN : COLOR_TEXT;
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
            draw_text(&c, panel_x + (panel_w - text_width(&c, k_labels[item])) / 2, y,
                      k_labels[item], color, 1);
        }
        y += ROW;
    }
    if (m->message[0] != '\0' || m->later) {
        const char *note = m->message[0] != '\0' ? m->message : "Applies to the next game";

        y += ROW;
        draw_text(&c, panel_x + (panel_w - text_width(&c, note)) / 2, y, note, COLOR_NOTE, 1);
    }
    draw_text(&c, (V2_MENU_WIDTH - text_width(&c, help_line(m))) / 2, V2_MENU_HEIGHT - 32,
              help_line(m), COLOR_DIM, 1);
    if (!m->in_game && m->version != NULL) {
        draw_text(&c, V2_MENU_WIDTH - text_width(&c, m->version) - GLYPH, V2_MENU_HEIGHT - 20,
                  m->version, COLOR_DIM, 1);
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

size_t v2_menu_text(const v2_menu *m, char lines[][V2_MENU_COLUMNS + 1], size_t capacity)
{
    const page_def *page = page_of(m);
    size_t count = 0;

    if (capacity == 0) {
        return 0;
    }
    snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", page->title);
    if (page->question != NULL && count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", page->question);
    }
    for (unsigned i = 0; i < page->count && count < capacity; ++i) {
        const item_id item = page->items[i];
        char buffer[32];
        char value[64];
        const char *v = value_of(m, item, buffer, sizeof buffer);

        if (v != NULL) {
            ascii_copy(value, sizeof value, v);
            snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s %-26s < %s >",
                     i == m->cursor ? ">" : " ", k_labels[item], value);
        } else {
            snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s %s", i == m->cursor ? ">" : " ",
                     k_labels[item]);
        }
    }
    if ((m->message[0] != '\0' || m->later) && count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s",
                 m->message[0] != '\0' ? m->message : "Applies to the next game");
    }
    if (count < capacity) {
        snprintf(lines[count++], V2_MENU_COLUMNS + 1, "%s", help_line(m));
    }
    return count;
}
