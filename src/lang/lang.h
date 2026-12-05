/*
 * The languages of the game: a directory each, lang/<code>/, with
 *   language.txt  its name and who made it (name = "...", credits = "..."),
 *                 and the language it takes its pictures from when it has
 *                 none of its own (pictures = "en");
 *   val1.txt      the texts of the main program (see texts.h);
 *   opening.txt, cutscene_act1.txt...   the scripts of the scenes (scripts.h);
 *   ending.txt    the texts of the ending (ending.h);
 *   images/       pictures with text (images.h).
 * A file a language does not have, or a text it leaves out, is the game's own
 * (the original Japanese).
 */
#ifndef V2_LANG_LANG_H
#define V2_LANG_LANG_H

#include <stdbool.h>
#include <stddef.h>

#include "lang/lang_file.h"

enum { V2_LANGUAGE_PATH = 1024, V2_LANGUAGE_CODE = 16, V2_LANGUAGE_NAME = 96 };

/* The language of the original game: its texts are the game's own. */
#define V2_LANGUAGE_ORIGINAL "ja"
/* The language chosen when none is asked for. */
#define V2_LANGUAGE_DEFAULT "en"

typedef struct v2_language {
    char code[V2_LANGUAGE_CODE];
    char dir[V2_LANGUAGE_PATH];
    char name[V2_LANGUAGE_NAME];        /* from language.txt, else the code */
    char credits[V2_LANGUAGE_NAME * 2]; /* from language.txt, else empty */
    /*
     * The directory its pictures are taken from: its own, or that of the
     * language named by `pictures` when it has no images directory and that
     * language is in the same root; pictures_code names that language.
     */
    char pictures[V2_LANGUAGE_PATH];
    char pictures_code[V2_LANGUAGE_CODE];
    v2_lang_file val1; /* val1.txt, empty when absent */
    bool has_val1;
} v2_language;

/*
 * The directory of the languages: lang next to the executable, in the
 * current directory or in a parent of the executable's directory.
 */
bool v2_language_find_root(char *out, size_t capacity);

/* True when code names a language: letters, digits and '-' ('en', 'pt-br'). */
bool v2_language_code_valid(const char *code);

/* True when root holds a directory for code. */
bool v2_language_exists(const char *root, const char *code);

/*
 * Reads the language code of root (its files, problems reported). False when
 * it has no directory there.
 */
bool v2_language_open(v2_language *l, const char *root, const char *code, v2_lang_report report,
                      void *context);

void v2_language_close(v2_language *l);

#endif
