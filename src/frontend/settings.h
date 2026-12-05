/*
 * The program's own settings, kept from one launch to the next in a file
 * beside the games (never meant to be edited: a value it does not understand
 * is the default again): those of every game (the volume, fullscreen, the
 * keys and buttons of Yuko's actions), and the choices of the last new game,
 * which the page "New game" starts from.
 *
 * What belongs to one game (its gameplay, language, opening, savestates, cheats) is kept
 * with that game (frontend/games.h).
 */
#ifndef V2_FRONTEND_SETTINGS_H
#define V2_FRONTEND_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

#include "frontend/bindings.h"

enum {
    V2_SETTINGS_CODE = 16, /* a language code and its terminator */
    V2_SETTINGS_VOLUME_STEP = 10
};

#define V2_SETTINGS_FILE_NAME "settings.dat"

typedef struct v2_settings {
    /* The choices of the last new game. */
    bool enhanced_gameplay;          /* Yuko's enhanced jumps (valis2/gameplay.h), else classic */
    char language[V2_SETTINGS_CODE]; /* the language of the texts, and of the subtitles */
    bool skip_opening;               /* the game started without its opening */
    bool savestates;                 /* the game has its savestates (frontend/savestates.h) */
    /* Every game's. */
    unsigned volume; /* percent, a multiple of V2_SETTINGS_VOLUME_STEP */
    bool fullscreen;
    v2_bindings controls; /* the keys and buttons of Yuko's actions (the host layout set apart) */
} v2_settings;

void v2_settings_default(v2_settings *s);

/* Reads settings written by v2_settings_format; what it lacks or cannot use keeps its default. */
void v2_settings_parse(v2_settings *s, const char *text, size_t size);

/* Writes the settings as text; returns its length (truncated to capacity - 1). */
size_t v2_settings_format(const v2_settings *s, char *out, size_t capacity);

/* The file: false when it cannot be read (the defaults then) or written. */
bool v2_settings_load(v2_settings *s, const char *path);
bool v2_settings_save(const v2_settings *s, const char *path);

/* True when both hold the same settings. */
bool v2_settings_equal(const v2_settings *a, const v2_settings *b);

#endif
