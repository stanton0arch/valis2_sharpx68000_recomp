/*
 * The text files of a language (UTF-8): one entry per text, made of an
 * identifier and a value.
 *
 *   # a comment, up to the end of the line
 *   menu.save = "Save Game"        a text of one line
 *   message.00 =                   a text of several lines: one quoted line
 *       "first line"               each, on the lines after the identifier
 *       "second line"
 *   menu.save.window = 3 6 13 7    numbers (a place on the screen...), which
 *       14 15                      may go on on the lines after it
 *
 * In a quoted line, \" is a double quote and \\ a backslash. What a text's
 * lines become (lines of a window, of a message...) is up to the text.
 */
#ifndef V2_LANG_LANG_FILE_H
#define V2_LANG_LANG_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

typedef struct v2_lang_entry {
    char *id;
    unsigned line; /* where the entry starts in its file */
    char **lines;  /* the quoted lines (UTF-8), line_count of them */
    size_t line_count;
    long *numbers; /* or the numbers, number_count of them */
    size_t number_count;
} v2_lang_entry;

typedef struct v2_lang_file {
    char *path;
    v2_lang_entry *entries;
    size_t count;
} v2_lang_file;

/* What is wrong with a line of a file (context: the caller's). */
typedef void (*v2_lang_report)(void *context, const char *path, unsigned line, const char *what);

/*
 * Reads a file's text (size bytes, a UTF-8 byte order mark allowed). Entries
 * that cannot be read are reported and left out; an identifier given twice
 * keeps its last value. False only when out of memory.
 */
bool v2_lang_file_parse(v2_lang_file *f, const char *path, const char *text, size_t size,
                        v2_lang_report report, void *context);

/* Reads a file from disk; false when it cannot be read (nothing reported then). */
bool v2_lang_file_load(v2_lang_file *f, const char *path, v2_lang_report report, void *context);

/* The entry of an identifier, NULL when the file has none. */
const v2_lang_entry *v2_lang_file_find(const v2_lang_file *f, const char *id);

void v2_lang_file_free(v2_lang_file *f);

/* Writes a quoted line, with the escapes above (for the tools that write language files). */
void v2_lang_write_quoted(FILE *out, const char *utf8);

#endif
