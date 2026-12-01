/*
 * The program's menu: shown as the program starts (to start a game, the
 * music mode, the settings, the developer functions) and over a game, which
 * waits behind it (to go on, change the settings, use the developer
 * functions, end the game or quit).
 *
 * It knows nothing of the host: it is moved through with six keys
 * (v2_menu_press), tells what was chosen (v2_menu_event), changes the
 * settings it is given, and draws itself into a picture of its own, laid
 * over the game's (v2_menu_draw), with the 16-dot fonts of the character ROM
 * image; without them, as plain lines of text (v2_menu_text).
 */
#ifndef V2_FRONTEND_MENU_H
#define V2_FRONTEND_MENU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "frontend/settings.h"

enum {
    V2_MENU_WIDTH = 512, /* its picture: 4:3 at square pixels, 64 columns of 8 dots */
    V2_MENU_HEIGHT = 384,
    V2_MENU_COLUMNS = 64,
    V2_MENU_LANGUAGES = 32,
    V2_MENU_ACTS = 6
};

typedef enum v2_menu_key {
    V2_MENU_UP,
    V2_MENU_DOWN,
    V2_MENU_LEFT,
    V2_MENU_RIGHT,
    V2_MENU_CONFIRM,
    V2_MENU_BACK
} v2_menu_key;

typedef enum v2_menu_event {
    V2_MENU_EVENT_NONE,
    V2_MENU_EVENT_START,          /* a game, with the settings */
    V2_MENU_EVENT_MUSIC_MODE,     /* the game's music mode */
    V2_MENU_EVENT_DEVELOPER_MENU, /* a game that opens the game's own developer menu */
    V2_MENU_EVENT_ACT,            /* a game from the act v2_menu.act */
    V2_MENU_EVENT_RESUME,         /* the menu closed: the game goes on */
    V2_MENU_EVENT_REFILL_HEALTH,  /* developer: Yuko's health back to its maximum */
    V2_MENU_EVENT_END_SCENE,      /* developer: the scene under way ended at once */
    V2_MENU_EVENT_END_GAME,       /* the game ended: the start menu */
    V2_MENU_EVENT_QUIT,
    V2_MENU_EVENT_SETTINGS /* a setting changed */
} v2_menu_event;

typedef struct v2_menu_language {
    char code[V2_SETTINGS_CODE];
    char name[96];
} v2_menu_language;

typedef struct v2_menu {
    v2_settings *settings;
    v2_menu_language languages[V2_MENU_LANGUAGES];
    unsigned language_count;
    bool in_game;         /* over a game (else the start menu) */
    unsigned page;        /* the page shown (menu.c) */
    unsigned cursor;      /* its line chosen */
    unsigned back_cursor; /* the line of the page before, to go back to */
    unsigned act;         /* 1 to V2_MENU_ACTS: the act of the developer page */
    bool later;           /* a setting changed over a game that applies to the next one */
    char message[V2_MENU_COLUMNS + 1]; /* a line shown under the menu until the next key */
    const char *version;               /* shown at the foot of the start menu */
} v2_menu;

void v2_menu_init(v2_menu *m, v2_settings *settings, const char *version);
/* A language the texts may be in (sorted by name; a code given twice is kept once). */
void v2_menu_add_language(v2_menu *m, const char *code, const char *name);
/* The menu shown: the start menu, or over a game. */
void v2_menu_open(v2_menu *m, bool in_game);
/* A line shown under the menu until the next key. */
void v2_menu_set_message(v2_menu *m, const char *message);
/* A key: what was chosen (V2_MENU_EVENT_NONE: the menu goes on). */
v2_menu_event v2_menu_press(v2_menu *m, v2_menu_key key);

/* The stage the game starts at for an act (1 to V2_MENU_ACTS). */
unsigned v2_menu_act_stage(unsigned act);

/*
 * The menu drawn into pixels (V2_MENU_WIDTH x V2_MENU_HEIGHT, 0xAARRGGBB, to
 * lay over the game: the alpha its opacity) with the 16-dot fonts of a
 * character ROM image (font/cgrom.h).
 */
void v2_menu_draw(const v2_menu *m, const uint8_t *cgrom, uint32_t *pixels);

/* The menu as lines of text (ASCII, a '>' before the line chosen); returns their number. */
size_t v2_menu_text(const v2_menu *m, char lines[][V2_MENU_COLUMNS + 1], size_t capacity);

#endif
