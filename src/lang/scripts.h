/*
 * The scripts of the scenes that a language replaces whole.
 *
 * The cutscenes are scripts, and a translation that only swapped their
 * sentences would keep a Japanese pace: the English translation rewrote them
 * (when the text pauses, when a mouth moves, how a window is laid out). A
 * language therefore brings its own scripts, each a text file of its
 * directory, the original's form made readable:
 *  - text scripts, the language of the cutscene engine (script.h of the
 *    rewrites) as the game's files hold it: the opening (SAMPLE1.TXT, run by
 *    GLANG) and the cutscenes after acts 1 and 2 (ACT1.TXT and ACT2.TXT, run
 *    by VAL1). The file is the script itself, in UTF-8;
 *  - visual scripts, those of the players of the visual scenes after acts 3,
 *    4 and 5 (the overlays ACT3, ACT4, ACT5): a string of bytes, letters with
 *    their arguments and the dialogue between them, written one command per
 *    line ("M 9", "@ 0") and the dialogue between quotes (see below).
 *
 * The dialogue of a script is drawn full-width, as the original draws it
 * (Shift-JIS characters, two bytes each), or half-width, as the English
 * translation draws it: there, a text script's quoted lines may hold ASCII
 * characters (8x16 glyphs, with the codes of its writer: '#' a pause drawn as
 * nothing, '@' a comma drawn after its pause, '_' a double quote...), and a
 * visual script's dialogue is ASCII, a byte each (the character + $80), with
 * codes of its own:
 *   \n       a new line              {,}      a comma without its pause
 *   {x N}    the line goes on at column N
 *   =        a pause drawn as nothing    &   the next character in a new sprite
 *   %        the window cleared          _   a space that is voiced
 *   {hh}     the byte hh (hexadecimal), {hhhh} the two bytes hhhh
 *   \"  \\  \{   a double quote, a backslash, an opening brace
 * Consecutive quoted lines make one string of dialogue (a quoted line does
 * not end a line of the window: \n does).
 *
 * A language's script is put in main memory, in an area the game never uses
 * (V2_SCRIPT_AREA), when the game starts, unless it is the original as it is;
 * the rewritten routines then take it from there (v2_script_at) in place of
 * the one on the disk, and draw its dialogue half-width when it holds any
 * (v2_script_half_width).
 */
#ifndef V2_LANG_SCRIPTS_H
#define V2_LANG_SCRIPTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "disk/disk_set.h"

/*
 * Where the scripts of a language are put in main memory (after V2_TEXT_AREA);
 * its last bytes are a workspace of the routines that draw a language's
 * dialogue (V2_SCRIPT_WORK).
 */
enum {
    V2_SCRIPT_AREA = 0x120000,
    V2_SCRIPT_AREA_SIZE = 0x30000,
    V2_SCRIPT_WORK = 0x14FF00,
    V2_SCRIPT_WORK_SIZE = 0x100
};

typedef enum v2_script_id {
    V2_SCRIPT_OPENING,
    V2_SCRIPT_CUTSCENE_1,
    V2_SCRIPT_CUTSCENE_2,
    V2_SCRIPT_VISUAL_3,
    V2_SCRIPT_VISUAL_4,
    V2_SCRIPT_VISUAL_5,
    V2_SCRIPT_COUNT
} v2_script_id;

typedef enum v2_script_kind { V2_SCRIPT_TEXT, V2_SCRIPT_VISUAL } v2_script_kind;

typedef struct v2_script {
    const char *file;  /* in the language's directory */
    const char *about; /* what it is, for the language files */
    v2_script_kind kind;
    unsigned disk;        /* where the original is: its disk, */
    const char *original; /* its file (text), or the overlay that holds it (visual) */
    uint32_t pointer;     /* visual: the long of the overlay that holds the script's address */
    unsigned act;         /* visual: the act whose player runs it (3-5) */
    uint32_t address;     /* where the language's script goes in memory */
    uint32_t capacity;    /* bytes it may take there (an end mark included) */
    bool subtitles;       /* taken from the language of the subtitles (--subtitles) */
} v2_script;

extern const v2_script v2_scripts[V2_SCRIPT_COUNT];

/* A visual script's dialogue bytes are half-width ASCII + $80 (else Shift-JIS). */
enum { V2_VISUAL_NEW_LINE = 0x8A, V2_VISUAL_COMMA = 0x8B, V2_VISUAL_COLUMN = 0x81 };

/* What is wrong with a line of a script (context: the caller's). */
typedef void (*v2_script_report)(void *context, const char *file, unsigned line, const char *what);

/*
 * The program's bytes of a script from the text of its language file (size
 * bytes of UTF-8): malloc'ed, *size_out of them; *half_width set when its
 * dialogue is half-width. Problems are reported, the script made as well as
 * possible. False only when out of memory.
 */
bool v2_script_encode(const v2_script *s, const char *text, size_t size, uint8_t **out,
                      size_t *size_out, bool *half_width, v2_script_report report, void *context);

/*
 * The text of a language file for a script's bytes: malloc'ed UTF-8 ended by
 * 0. half_width tells how a visual script's dialogue is to be read. False when
 * the bytes cannot be written so that they are read back exactly (why says
 * where).
 */
bool v2_script_decode(const v2_script *s, const uint8_t *bytes, size_t size, bool half_width,
                      char **text, char *why, size_t why_capacity);

/*
 * The original script from the disk images: its bytes (malloc'ed; a text
 * script up to its end mark, a visual script up to its last command). False
 * when it cannot be read (why says why).
 */
bool v2_script_original(const v2_script *s, const v2_disk_set *set, uint8_t **bytes, size_t *size,
                        char *why, size_t why_capacity);

/* What v2_scripts_install() did. */
typedef struct v2_scripts_report {
    unsigned replaced; /* scripts taken from the languages */
    unsigned same;     /* scripts the languages give as the original */
    size_t bytes;      /* used in the area */
    char names[160];   /* the files of the scripts replaced, separated by spaces */
} v2_scripts_report;

/*
 * Puts the scripts of the language directory dir (and those of the subtitles,
 * from subtitles_dir: NULL for none, the original scripts) in memory, those
 * that differ from the original only. Without directories, or before any call,
 * the original scripts are in use. False when memory is too short.
 */
bool v2_scripts_install(const char *dir, const char *subtitles_dir, const v2_disk_set *set,
                        uint8_t *memory, size_t memory_size, v2_script_report report, void *context,
                        v2_scripts_report *done);

/*
 * Puts one script, given as the text of its language file, in memory in place
 * of the original, whatever the original is; the others stay as they were.
 * False when memory is too short, the text cannot be encoded or the script is
 * longer than the game has room for.
 */
bool v2_scripts_install_text(v2_script_id id, const char *text, uint8_t *memory,
                             size_t memory_size);

/* Back to the original scripts. */
void v2_scripts_reset(void);

/* Where the language's script is in memory, 0 when the original is in use. */
uint32_t v2_script_at(v2_script_id id);

/* True when the language's script draws its dialogue half-width. */
bool v2_script_half_width(v2_script_id id);

#endif
