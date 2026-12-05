/*
 * The program's tutorial: pages that tell what the game's things are for
 * (the status bar, the gems, the magics, the weapons, the suits, the items),
 * shown by the menu over a game.
 *
 * The texts are those of a language: the file tutorial.txt of its directory
 * (lang/<code>/), in the format of the other language files (lang/lang_file.h):
 *
 *   title = "TUTORIAL"                the tutorial's name
 *   unknown = "Not found yet."        what replaces a thing the game has not found yet
 *   bar.title = "The status bar"      a page's title...
 *   bar.text =                        ...and its paragraphs, a quoted line each
 *       "[bar]"                       ("" leaves a space)
 *       "[1]The weapon held..."
 *
 * The pages are contents, bar, gems, magic, weapons, suits and items, in that
 * order; contents lists the others after its own text.
 * A paragraph may start with a mark:
 *
 *   [bar]           the status bar of the game, the numbers below pointing at its parts
 *   [1] to [4]      a number: the weapon, the magic, the counter, the gauges of the bar
 *   [gem red]       a gem's picture (red: worth one; blue: worth ten)
 *   [weapon N]      a weapon's icon (1-5): the paragraph shown once the weapon is found
 *   [magic N]       a magic's icon (1-4): the same for a magic
 *   [item N]        an item's picture, always shown: 1 the health, 2 the high jump,
 *                   3 the end of the scene, 4 Valia's item (the Reiko suit taken off)
 *   [suit N]        a suit (0-7): the same, with a dash
 *   [guard]         the item against the cursed suit: shown once found
 *   [-]             a dash
 *   [facts]         a line about the game under way, shown once its state is known;
 *                   {gems}, {health} and {health_max} are replaced by the game's numbers
 *
 * The layout is made here in dots (a character is 8 dots wide, 16 for a
 * full-width one; a row is V2_TUTORIAL_ROW dots high), without fonts; the
 * menu draws it (frontend/menu.h).
 */
#ifndef V2_FRONTEND_TUTORIAL_H
#define V2_FRONTEND_TUTORIAL_H

#include <stdbool.h>
#include <stddef.h>

#include "lang/lang_file.h"
#include "valis2/facts.h"

#define V2_TUTORIAL_FILE_NAME "tutorial.txt"

typedef enum v2_tutorial_page_id {
    V2_TUTORIAL_CONTENTS,
    V2_TUTORIAL_BAR,
    V2_TUTORIAL_GEMS,
    V2_TUTORIAL_MAGIC,
    V2_TUTORIAL_WEAPONS,
    V2_TUTORIAL_SUITS,
    V2_TUTORIAL_ITEMS,
    V2_TUTORIAL_PAGES
} v2_tutorial_page_id;

enum {
    V2_TUTORIAL_ROW = 18,        /* a row of text */
    V2_TUTORIAL_MARK_WIDTH = 40, /* the room of a paragraph's mark, before its text */
    V2_TUTORIAL_GAP = 4,         /* between two paragraphs */
    V2_TUTORIAL_SPACE = 9,       /* an empty paragraph */
    V2_TUTORIAL_TAGS = 20,       /* above the status bar: the numbers pointing at its parts */
    V2_TUTORIAL_ROWS = 128,      /* the most rows a page has */
    V2_TUTORIAL_ROW_TEXT = 256   /* the most bytes of a row's text */
};

typedef enum v2_tutorial_mark {
    V2_TUTORIAL_MARK_NONE,
    V2_TUTORIAL_MARK_NUMBER, /* value: 1-9 */
    V2_TUTORIAL_MARK_GEM,    /* value: 0 red, 1 blue */
    V2_TUTORIAL_MARK_WEAPON, /* value: 1-5 */
    V2_TUTORIAL_MARK_MAGIC,  /* value: 1-4 */
    V2_TUTORIAL_MARK_ITEM,   /* value: 1-4 */
    V2_TUTORIAL_MARK_DASH,
    V2_TUTORIAL_MARK_UNKNOWN /* a thing not found yet */
} v2_tutorial_mark;

typedef enum v2_tutorial_style {
    V2_TUTORIAL_TEXT,
    V2_TUTORIAL_FACTS,  /* about the game under way */
    V2_TUTORIAL_HIDDEN, /* in place of a thing not found yet */
    V2_TUTORIAL_TOPIC,  /* a line of the contents: topic is its page */
    V2_TUTORIAL_PICTURE /* the status bar, its numbers above it */
} v2_tutorial_style;

/* A row of a page laid out: its place from the top left of the page's text, in dots. */
typedef struct v2_tutorial_row {
    int y;
    int height;
    int x;                 /* its text */
    v2_tutorial_mark mark; /* drawn before the text, on a paragraph's first row only */
    unsigned value;
    v2_tutorial_style style;
    unsigned topic;
    char text[V2_TUTORIAL_ROW_TEXT]; /* UTF-8 */
} v2_tutorial_row;

typedef struct v2_tutorial {
    bool loaded;
    v2_lang_file file;
    const char *title;
    const char *unknown;
    const char *page_titles[V2_TUTORIAL_PAGES];
    const v2_lang_entry *page_texts[V2_TUTORIAL_PAGES]; /* NULL: none */
} v2_tutorial;

/* The tutorial of a file's text (tests, tools); false when it has no title (or out of memory). */
bool v2_tutorial_parse(v2_tutorial *t, const char *path, const char *text, size_t size,
                       v2_lang_report report, void *context);

/* The tutorial of a file; false when it cannot be read or has no title. */
bool v2_tutorial_load(v2_tutorial *t, const char *path, v2_lang_report report, void *context);

void v2_tutorial_free(v2_tutorial *t);

/* A page's title (its identifier when the file gives none). */
const char *v2_tutorial_page_title(const v2_tutorial *t, unsigned page);

/* The height of the row of the status bar's picture for a text this wide (dots). */
int v2_tutorial_bar_height(int width);

/*
 * A page laid out for a text this many dots wide, with what is known of the
 * game under way (facts, or NULL: nothing); returns the number of rows
 * (capacity at most), *height the height of them all.
 */
size_t v2_tutorial_layout(const v2_tutorial *t, unsigned page, const v2_facts *facts, int width,
                          v2_tutorial_row *rows, size_t capacity, int *height);

/* The width of a text, in dots. */
int v2_tutorial_text_width(const char *text);

#endif
