/*
 * The texts of the main program (VAL1) that a language replaces, and the
 * places on the screen that go with them.
 *
 * Each text has an identifier (the key of the language file val1.txt), the
 * address of the original in VAL1, and a kind that says how the program
 * reads it:
 *  - written: drawn by the text writer of the display services, Shift-JIS
 *    ended by $8159, its lines joined by CR LF. The writer only draws
 *    full-width characters: in the language file, an ASCII character stands
 *    for its full-width form (v2_full_width), so "Save Game" is drawn as the
 *    original game draws "Ｓａｖｅ Ｇａｍｅ". A window wraps a full line by
 *    itself. Some have fields, {disk} and {drive}: a character the program
 *    writes there (the disk letter, the drive number);
 *  - printed: one line printed by the system's console, ended by 0;
 *  - lines: lines of the console of a fixed width (padded with spaces);
 *  - records: entries of a table of the writer, a fixed number of full-width
 *    characters each;
 *  - list: lines of the console printed one under the other.
 *
 * A language's texts are put together in main memory, in an area the game
 * never uses (V2_TEXT_AREA), when the game starts; the rewritten routines
 * then take a text from there (v2_text_at) rather than from the program. A
 * text the language does not give, or gives as the original is, stays the
 * program's own: with the original language nothing changes at all.
 *
 * Layouts are the numbers that go with the texts: a window's corners (left,
 * top, right, bottom, in characters), a place (column, row).
 */
#ifndef V2_LANG_TEXTS_H
#define V2_LANG_TEXTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lang/lang_file.h"

/* Where the texts of a language are put in main memory (2 MiB of memory needed). */
enum { V2_TEXT_AREA = 0x110000, V2_TEXT_AREA_SIZE = 0x10000 };

typedef enum v2_text_kind {
    V2_TEXT_WRITTEN,
    V2_TEXT_PRINTED,
    V2_TEXT_LINES,
    V2_TEXT_RECORDS,
    V2_TEXT_LIST
} v2_text_kind;

typedef enum v2_text_id {
    V2_TEXT_DISK_ASK,
    V2_TEXT_MENU_START,
    V2_TEXT_MENU_SAVE,
    V2_TEXT_EQUIPMENT_TITLE,
    V2_TEXT_EQUIPMENT_LABELS,
    V2_TEXT_EQUIPMENT_WEAPONS,
    V2_TEXT_EQUIPMENT_SUITS,
    V2_TEXT_EQUIPMENT_MAGICS,
    V2_TEXT_EQUIPMENT_STATUS,
    V2_TEXT_EQUIPMENT_NO_HP,
    V2_TEXT_EQUIPMENT_TRAP,
    V2_TEXT_EQUIPMENT_TRAP_VALIA,
    V2_TEXT_EQUIPMENT_TRAP_ITEM,
    V2_TEXT_DEVELOPER_LINES,
    V2_TEXT_DEVELOPER_ON,
    V2_TEXT_DEVELOPER_OFF,
    V2_TEXT_MESSAGE_FIRST, /* the 22 messages printed over the action */
    V2_TEXT_MESSAGE_LAST = V2_TEXT_MESSAGE_FIRST + 21,
    V2_TEXT_COUNT
} v2_text_id;

enum {
    V2_TEXT_MESSAGES = V2_TEXT_MESSAGE_LAST - V2_TEXT_MESSAGE_FIRST + 1,
    V2_TEXT_FIELDS = 2,
    V2_TEXT_LIST_LINES = 6 /* lines of a list at most */
};

typedef struct v2_text {
    const char *id;
    const char *about; /* what it is, for the language files */
    v2_text_kind kind;
    uint32_t address; /* the original in VAL1 (list: its first line) */
    uint16_t count;   /* lines or records (list: at most) */
    uint16_t width;   /* bytes of a line or record (printed: at most, 0 and its end included) */
    uint32_t lines[V2_TEXT_LIST_LINES]; /* list: the original's lines */
    const char *fields[V2_TEXT_FIELDS]; /* written: the fields' names ("disk") */
    uint32_t field_at[V2_TEXT_FIELDS];  /* and where the program writes them in the original */
} v2_text;

typedef enum v2_layout_id {
    V2_LAYOUT_DISK_ASK_WINDOW,
    V2_LAYOUT_MENU_START_WINDOW,
    V2_LAYOUT_MENU_SAVE_WINDOW,
    V2_LAYOUT_EQUIPMENT_LABELS_AT,
    V2_LAYOUT_EQUIPMENT_NO_HP_WINDOW,
    V2_LAYOUT_EQUIPMENT_TRAP_WINDOW,
    V2_LAYOUT_EQUIPMENT_VALIA_WINDOW,
    V2_LAYOUT_COUNT
} v2_layout_id;

enum { V2_LAYOUT_VALUES = 4 };

typedef struct v2_layout {
    const char *id;
    const char *about;
    uint16_t count;                     /* values */
    int16_t original[V2_LAYOUT_VALUES]; /* the program's own */
    int16_t low, high;                  /* the range of a value */
    uint32_t code; /* the first of the instructions of VAL1 that set the values (MOVE.W #n,addr,
                      8 bytes apart: value k is the word at code + 2 + 8k) */
} v2_layout;

extern const v2_text v2_texts[V2_TEXT_COUNT];
extern const v2_layout v2_layouts[V2_LAYOUT_COUNT];

/* The program the texts belong to, as in the listings, and its load address. */
#define V2_TEXTS_PROGRAM "VAL1"
enum { V2_TEXTS_PROGRAM_BASE = 0x080000 };

/* ---------------------------------------------------------------------------------------------
 * Converting
 */

/* What is wrong with a text of a language file (context: the caller's). */
typedef void (*v2_text_report)(void *context, const char *id, unsigned line, const char *what);

/* Bytes made from a text, and where its fields and lines are in them. */
typedef struct v2_text_bytes {
    uint8_t *data;
    size_t size;
    size_t field_offset[V2_TEXT_FIELDS];
    size_t line_offset[V2_TEXT_LIST_LINES]; /* list */
    unsigned line_count;                    /* list */
} v2_text_bytes;

/*
 * The program's bytes of a text from a language entry, in the text's kind
 * (problems reported, the text made as well as possible). False only when out
 * of memory or when the entry has numbers rather than text.
 */
bool v2_text_encode(const v2_text *t, const v2_lang_entry *entry, v2_text_bytes *out,
                    v2_text_report report, void *context);

/*
 * The original text from the program's image (image holds the bytes loaded at
 * base): its bytes and fields, as v2_text_encode() makes them. False when the
 * image does not hold it.
 */
bool v2_text_original(const v2_text *t, const uint8_t *image, size_t size, uint32_t base,
                      v2_text_bytes *out);

/*
 * The lines of a language entry for a text's bytes (in the text's kind):
 * malloc'ed UTF-8 lines, line_count of them, each to free. False when the
 * bytes cannot be read back exactly from such lines.
 */
bool v2_text_decode(const v2_text *t, const v2_text_bytes *bytes, char ***lines,
                    size_t *line_count);

void v2_text_bytes_free(v2_text_bytes *b);
void v2_text_lines_free(char **lines, size_t count);

/* ---------------------------------------------------------------------------------------------
 * The texts in use
 */

/* What v2_texts_install() did. */
typedef struct v2_texts_report {
    unsigned replaced; /* texts taken from the language */
    unsigned layouts;  /* layouts taken from the language */
    size_t bytes;      /* used in the area */
} v2_texts_report;

/*
 * Puts the texts of a language file (val1.txt) in memory (memory: the main
 * memory of the machine, memory_size bytes), those that differ from the
 * program's image only, and takes its layouts. Without a file (NULL), or
 * before any call, the program's own texts and layouts are in use. False
 * when the area is too small or memory too short (nothing replaced then).
 */
bool v2_texts_install(const v2_lang_file *file, const uint8_t *image, size_t image_size,
                      uint8_t *memory, size_t memory_size, v2_text_report report, void *context,
                      v2_texts_report *done);

/* Back to the program's own texts and layouts. */
void v2_texts_reset(void);

/* True when the language replaced a text (v2_text_at then gives its area). */
bool v2_text_replaced(v2_text_id id);

/* Where the program finds a text: in the language's area, or its own. */
uint32_t v2_text_at(v2_text_id id);

/* Where the program writes field n of a written text. */
uint32_t v2_text_field_at(v2_text_id id, unsigned n);

/* A list's lines: how many, and where line n is. */
unsigned v2_text_line_count(v2_text_id id);
uint32_t v2_text_line_at(v2_text_id id, unsigned n);

/* Value n of a layout. */
uint16_t v2_layout_value(v2_layout_id id, unsigned n);

#endif
