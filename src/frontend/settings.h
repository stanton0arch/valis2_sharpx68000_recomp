/*
 * The player's settings, chosen in the menu and kept by the program from one
 * launch to the next, in a file of its own beside the saves (never meant to
 * be edited: a value it does not understand is the default again).
 *
 * The settings that change the course of the game (the languages, the
 * opening) apply when a game starts; the others (volume, fullscreen, pause
 * in the background) at once; the full equipment at the next window of a new
 * game.
 */
#ifndef V2_FRONTEND_SETTINGS_H
#define V2_FRONTEND_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

enum {
    V2_SETTINGS_CODE = 16, /* a language code and its terminator */
    V2_SETTINGS_VOLUME_STEP = 10
};

/* The subtitles of the opening and the ending: those of the texts' language, or none. */
#define V2_SUBTITLES_SAME ""
#define V2_SUBTITLES_OFF "off"

#define V2_SETTINGS_FILE_NAME "settings.dat"

typedef struct v2_settings {
    char language[V2_SETTINGS_CODE];  /* the language of the texts */
    char subtitles[V2_SETTINGS_CODE]; /* V2_SUBTITLES_SAME, V2_SUBTITLES_OFF or a language */
    bool skip_opening;                /* the game started without its opening */
    unsigned volume;                  /* percent, a multiple of V2_SETTINGS_VOLUME_STEP */
    bool fullscreen;
    bool pause_inactive; /* the game paused while its window is in the background */
    bool full_equipment; /* developer: every weapon, suit and magic at a new game */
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
