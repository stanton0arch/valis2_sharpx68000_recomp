/*
 * The program's menu: shown as the program starts (a new game, a game to
 * continue, the music mode, the program's settings) and over a game, which
 * waits behind it (to go on, change the gameplay or the program's settings,
 * use the game's cheats when it has them, return to the start menu or quit;
 * the game is kept in either case).
 *
 * A new game is made in its own page: its gameplay, language, opening and
 * cheats (an act to start at, the full equipment: the game's own developer
 * functions), kept with the game (frontend/games.h). The games to continue
 * are shown in a page of their thumbnails, the one left last first.
 *
 * It knows nothing of the host: it is moved through with seven keys
 * (v2_menu_press), tells what was chosen (v2_menu_event), changes the
 * settings and the game it is given, and draws itself into a picture of its
 * own, laid over the game's (v2_menu_draw), with the 16-dot fonts of the
 * character ROM image; without them, as plain lines of text (v2_menu_text).
 *
 * The start menu is on black: at its top, the game's artwork when the
 * program has it (drawn by the host where v2_menu_artwork_place says, at the
 * size it takes on the screen), else the game's name in large letters; below
 * it, in yellow, what the program is; just under that, the page's lines.
 *
 * Over a game, when it is given one (v2_menu_set_tutorial), the menu shows a
 * tutorial (frontend/tutorial.h) under "Resume": its contents, then a page a
 * topic, left and right going from one page to the next, up and down
 * scrolling a page, with the pictures and numbers of the game under way.
 *
 * Over a game made with its savestates (frontend/savestates.h), when it is
 * given its slots (v2_menu_set_slots), the menu shows "Savestates" under the
 * tutorial: a page to save or to load, then the slots' thumbnails in a grid,
 * where a slot is saved to, loaded or deleted. Two keys of their own open the
 * grid at once, to load or to save (v2_menu_show_slots), and switch it from
 * one to the other.
 *
 * Its settings, from the start menu and over a game, have a page "Controls":
 * the keys and buttons of Yuko's actions (frontend/bindings.h), a line an
 * action, two keys of the keyboard and two buttons of a gamepad in four
 * columns. The confirm key on a cell waits for the key or the button to give
 * it (v2_menu_waiting): the host hands it over (v2_menu_take_key,
 * v2_menu_take_button) or gives up (v2_menu_stop_waiting).
 */
#ifndef V2_FRONTEND_MENU_H
#define V2_FRONTEND_MENU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "frontend/games.h"
#include "frontend/savestates.h"
#include "frontend/settings.h"
#include "frontend/tutorial.h"

enum {
    V2_MENU_WIDTH = 512, /* its picture: 4:3 at square pixels, 64 columns of 8 dots */
    V2_MENU_HEIGHT = 384,
    V2_MENU_COLUMNS = 64,
    V2_MENU_LANGUAGES = 32,
    V2_MENU_ACTS = V2_GAME_ACTS,
    V2_MENU_GRID_COLUMNS = 3, /* the page of the games to continue */
    V2_MENU_GRID_ROWS = 2
};

typedef enum v2_menu_key {
    V2_MENU_UP,
    V2_MENU_DOWN,
    V2_MENU_LEFT,
    V2_MENU_RIGHT,
    V2_MENU_CONFIRM,
    V2_MENU_BACK,
    V2_MENU_DELETE,    /* a game to continue, or a savestate, deleted (after a question) */
    V2_MENU_LOAD_MODE, /* over a game with savestates: their grid, to load one */
    V2_MENU_SAVE_MODE  /* over a game with savestates: their grid, to save in a slot */
} v2_menu_key;

typedef enum v2_menu_event {
    V2_MENU_EVENT_NONE,
    V2_MENU_EVENT_NEW_GAME,      /* a new game, made of v2_menu.new_game */
    V2_MENU_EVENT_CONTINUE,      /* the game v2_menu.games[v2_menu.chosen] */
    V2_MENU_EVENT_DELETE_GAME,   /* the game v2_menu.games[v2_menu.chosen] deleted (confirmed) */
    V2_MENU_EVENT_MUSIC_MODE,    /* the game's music mode */
    V2_MENU_EVENT_RESUME,        /* the menu closed: the game goes on */
    V2_MENU_EVENT_REFILL_HEALTH, /* cheat: Yuko's health back to its maximum */
    V2_MENU_EVENT_END_SCENE,     /* cheat: the scene under way ended at once */
    V2_MENU_EVENT_END_GAME,      /* the game left (kept): the start menu */
    V2_MENU_EVENT_QUIT,          /* (a game under way kept) */
    V2_MENU_EVENT_SETTINGS,      /* a setting of the program changed (the volume, the display) */
    V2_MENU_EVENT_GAMEPLAY,      /* the gameplay of the game under way changed (v2_menu.game) */
    V2_MENU_EVENT_SAVE_STATE,    /* the game saved in the slot v2_menu.slot (replaced: confirmed) */
    V2_MENU_EVENT_LOAD_STATE,    /* the game taken up again from the slot v2_menu.slot */
    V2_MENU_EVENT_DELETE_STATE,  /* the slot v2_menu.slot emptied (confirmed) */
    V2_MENU_EVENT_CONTROLS       /* a key or a button of Yuko's actions changed (the settings') */
} v2_menu_event;

/* What the page of the controls waits for. */
typedef enum v2_menu_wait {
    V2_MENU_WAIT_NONE,
    V2_MENU_WAIT_KEY,   /* a key of the keyboard */
    V2_MENU_WAIT_BUTTON /* a button of a gamepad */
} v2_menu_wait;

typedef struct v2_menu_language {
    char code[V2_SETTINGS_CODE];
    char name[96];
} v2_menu_language;

/* A place in the menu's picture, in its dots. */
typedef struct v2_menu_place {
    int x;
    int y;
    int width;
    int height;
} v2_menu_place;

/* A game to continue: what is kept of it, its thumbnail (or NULL). */
typedef struct v2_menu_game {
    v2_game game;
    const uint32_t *thumbnail; /* V2_THUMBNAIL_WIDTH x V2_THUMBNAIL_HEIGHT, 0x00RRGGBB */
    unsigned savestates;       /* how many of its slots hold a savestate */
} v2_menu_game;

/* A slot of the game under way: what it holds, whether it can be loaded, its thumbnail (or NULL). */
typedef struct v2_menu_slot {
    v2_savestate savestate; /* savestate.used false: empty */
    bool usable;            /* its state is of a format this program reads */
    const uint32_t *thumbnail;
} v2_menu_slot;

typedef struct v2_menu {
    v2_settings *settings; /* the program's, and the choices of the last new game */
    v2_menu_language languages[V2_MENU_LANGUAGES];
    unsigned language_count;
    bool in_game;    /* over a game (else the start menu) */
    v2_game *game;   /* over a game: its settings (the gameplay changes there; cheats: a page) */
    unsigned page;   /* the page shown (menu.c) */
    unsigned cursor; /* its line chosen */
    unsigned back_cursor;      /* the line of the page before, to go back to */
    v2_game new_game;          /* the choices of the page "New game" */
    const v2_menu_game *games; /* the games to continue, the one left last first */
    unsigned game_count;
    unsigned chosen;                   /* the game chosen among them */
    char message[V2_MENU_COLUMNS + 1]; /* a line shown under the menu until the next key */
    const char *version;               /* shown at the foot of the start menu */
    int artwork_width;                 /* the start menu's artwork (0: none) */
    int artwork_height;
    bool latin1; /* the fonts' half-width cells $A1-$FF hold the Latin-1 letters of those codes */
    const v2_tutorial *tutorial; /* over a game (NULL: none) */
    const v2_facts *facts;       /* what it shows of the game under way (NULL: nothing) */
    unsigned tutorial_page;      /* the page shown (v2_tutorial_page_id) */
    unsigned tutorial_topic;     /* the page chosen on the contents */
    int tutorial_scroll;         /* how far the page is scrolled, in dots */
    const v2_menu_slot *slots;   /* over a game: its V2_SAVESTATE_SLOTS slots (NULL: none) */
    unsigned slot;               /* the slot chosen, from 0 (slot 1) */
    bool slots_save;             /* the grid saves in a slot (else it loads one) */
    bool slots_quick;            /* it was opened by its own key: back returns to the game */
    char slots_help[2][V2_MENU_COLUMNS + 1]; /* the grid's keys: when it loads, when it saves */
    unsigned controls_column; /* the page of the controls: 0-1 the keyboard's, 2-3 the gamepad's */
    v2_menu_wait waiting;     /* a key or a button awaited for the cell chosen */
    /* A key's name (NULL: "Key 44"), what the program does with it (NULL: nothing). */
    void (*key_name)(unsigned scancode, char *out, size_t capacity);
    const char *(*key_use)(unsigned scancode);
} v2_menu;

void v2_menu_init(v2_menu *m, v2_settings *settings, const char *version);
/* A language the texts may be in (sorted by name; a code given twice is kept once). */
void v2_menu_add_language(v2_menu *m, const char *code, const char *name);
/* The games to continue (the menu keeps the pointer: they must outlive their use). */
void v2_menu_set_games(v2_menu *m, const v2_menu_game *games, unsigned count);
/* The menu shown: the start menu, or over the game given (its settings, its cheats). */
void v2_menu_open(v2_menu *m, bool in_game, v2_game *game);
/* A line shown under the menu until the next key. */
void v2_menu_set_message(v2_menu *m, const char *message);
/* The artwork the start menu shows at its top: its size in pixels (0, 0: none). */
void v2_menu_set_artwork(v2_menu *m, int width, int height);
/*
 * The tutorial shown over a game (NULL: none) and what it shows of the game
 * under way (NULL: nothing); the menu keeps the pointers.
 */
void v2_menu_set_tutorial(v2_menu *m, const v2_tutorial *tutorial, const v2_facts *facts);
/*
 * The slots of the game under way (V2_SAVESTATE_SLOTS of them; NULL: none, the
 * game has no savestates); the menu keeps the pointer.
 */
void v2_menu_set_slots(v2_menu *m, const v2_menu_slot *slots);
/* Over a game with slots: true. */
bool v2_menu_has_slots(const v2_menu *m);
/*
 * Over a game with slots, the grid shown at once: to save in a slot (else to
 * load one); quick: back returns to the game rather than to the menu.
 */
void v2_menu_show_slots(v2_menu *m, bool save, bool quick);
/* A key: what was chosen (V2_MENU_EVENT_NONE: the menu goes on). */
v2_menu_event v2_menu_press(v2_menu *m, v2_menu_key key);

/*
 * The names of the keys of the keyboard and what the program does with them
 * (either NULL: none known); the page of the controls shows them.
 */
void v2_menu_set_key_names(v2_menu *m, void (*name)(unsigned scancode, char *out, size_t capacity),
                           const char *(*use)(unsigned scancode));
/*
 * The keys that open the grid of the savestates, to load and to save ("L / LB";
 * "" or NULL: none any more), shown on the grid.
 */
void v2_menu_set_shortcuts(v2_menu *m, const char *load, const char *save);
/* What the page of the controls waits for. */
v2_menu_wait v2_menu_waiting(const v2_menu *m);
/*
 * The key (a scancode) or the button (v2_pad_button; V2_PAD_NONE: one no
 * action may take, as the D-pad) awaited, given to the cell chosen:
 * V2_MENU_EVENT_CONTROLS when it changed something. Either ends the wait.
 */
v2_menu_event v2_menu_take_key(v2_menu *m, unsigned scancode);
v2_menu_event v2_menu_take_button(v2_menu *m, unsigned button);
/* The wait given up: the cell keeps what it had. */
void v2_menu_stop_waiting(v2_menu *m);

/* The stage the game starts at for an act (1 to V2_MENU_ACTS). */
unsigned v2_menu_act_stage(unsigned act);

/*
 * The menu drawn into pixels (V2_MENU_WIDTH x V2_MENU_HEIGHT, 0xAARRGGBB, to
 * lay over the game: the alpha its opacity) with the 16-dot fonts of a
 * character ROM image (font/cgrom.h).
 */
void v2_menu_draw(const v2_menu *m, const uint8_t *cgrom, uint32_t *pixels);

/*
 * Where the artwork goes in the menu's picture, its proportions kept: at the
 * top of the start menu's pages, but that of the games to continue, as tall
 * as the page's longest form leaves room for (it keeps its size when lines
 * come and go). False when it is not shown: over a game, on the page of the
 * games to continue, without an artwork.
 */
bool v2_menu_artwork_place(const v2_menu *m, v2_menu_place *place);

/* The menu as lines of text (ASCII, a '>' before the line chosen); returns their number. */
size_t v2_menu_text(const v2_menu *m, char lines[][V2_MENU_COLUMNS + 1], size_t capacity);

#endif
