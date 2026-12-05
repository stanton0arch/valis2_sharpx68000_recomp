/*
 * The player's settings and their file: lines of `key = "value"`, as the
 * language files have them.
 */
#include "frontend/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "lang/lang.h"
#include "lang/lang_file.h"

enum { SETTINGS_FILE_MAX = 64 * 1024 };

void v2_settings_default(v2_settings *s)
{
    memset(s, 0, sizeof *s);
    s->enhanced_gameplay = true;
    snprintf(s->language, sizeof s->language, "%s", V2_LANGUAGE_DEFAULT);
    s->skip_opening = false;
    s->volume = 100;
    s->fullscreen = false;
    v2_bindings_default(&s->controls);
}

/* The value of a key: its one quoted line, or NULL. */
static const char *value_of(const v2_lang_file *f, const char *key)
{
    const v2_lang_entry *e = v2_lang_file_find(f, key);

    return e != NULL && e->line_count == 1 ? e->lines[0] : NULL;
}

/* value_of for the controls (bindings.h). */
static const char *control_value(void *context, const char *key)
{
    return value_of((const v2_lang_file *)context, key);
}

static bool parse_switch(const char *value, bool *out)
{
    if (value == NULL) {
        return false;
    }
    if (strcmp(value, "on") == 0) {
        *out = true;
        return true;
    }
    if (strcmp(value, "off") == 0) {
        *out = false;
        return true;
    }
    return false;
}

void v2_settings_parse(v2_settings *s, const char *text, size_t size)
{
    v2_lang_file f;
    const char *value;
    bool flag;

    memset(&f, 0, sizeof f);
    if (!v2_lang_file_parse(&f, V2_SETTINGS_FILE_NAME, text, size, NULL, NULL)) {
        v2_lang_file_free(&f);
        return;
    }
    value = value_of(&f, "gameplay");
    if (value != NULL && (strcmp(value, "enhanced") == 0 || strcmp(value, "classic") == 0)) {
        s->enhanced_gameplay = strcmp(value, "enhanced") == 0;
    }
    value = value_of(&f, "language");
    if (value != NULL && strlen(value) < sizeof s->language && v2_language_code_valid(value)) {
        snprintf(s->language, sizeof s->language, "%s", value);
    }
    /*
     * (Keys of earlier versions are left aside: "subtitles", "pause_inactive", and
     * "full_equipment", now a cheat of each game.)
     */
    if (parse_switch(value_of(&f, "skip_opening"), &flag)) {
        s->skip_opening = flag;
    }
    if (parse_switch(value_of(&f, "savestates"), &flag)) {
        s->savestates = flag;
    }
    value = value_of(&f, "volume");
    if (value != NULL) {
        char *end = NULL;
        const unsigned long volume = strtoul(value, &end, 10);

        if (end != value && *end == '\0' && volume <= 100 &&
            volume % V2_SETTINGS_VOLUME_STEP == 0) {
            s->volume = (unsigned)volume;
        }
    }
    if (parse_switch(value_of(&f, "fullscreen"), &flag)) {
        s->fullscreen = flag;
    }
    v2_bindings_parse(&s->controls, control_value, &f);
    v2_lang_file_free(&f);
}

size_t v2_settings_format(const v2_settings *s, char *out, size_t capacity)
{
    size_t written;
    const int length = snprintf(out, capacity,
                                "# Valis II: settings kept by the program (chosen in its menu).\n"
                                "\n"
                                "# The choices of the last new game.\n"
                                "gameplay = \"%s\"\n"
                                "language = \"%s\"\n"
                                "skip_opening = \"%s\"\n"
                                "savestates = \"%s\"\n"
                                "\n"
                                "# Every game's.\n"
                                "volume = \"%u\"\n"
                                "fullscreen = \"%s\"\n"
                                "\n"
                                "# The keys and buttons of Yuko's actions (keys by their place).\n",
                                s->enhanced_gameplay ? "enhanced" : "classic", s->language,
                                s->skip_opening ? "on" : "off", s->savestates ? "on" : "off",
                                s->volume, s->fullscreen ? "on" : "off");

    if (length < 0 || capacity == 0) {
        return 0;
    }
    written = (size_t)length < capacity ? (size_t)length : capacity - 1;
    if (written + 1 < capacity) {
        written += v2_bindings_format(&s->controls, out + written, capacity - written);
    }
    return written;
}

bool v2_settings_load(v2_settings *s, const char *path)
{
    uint8_t *data = NULL;
    size_t size = 0;

    v2_settings_default(s);
    if (!v2_fs_read_file(path, SETTINGS_FILE_MAX, &data, &size)) {
        return false;
    }
    v2_settings_parse(s, (const char *)data, size);
    free(data);
    return true;
}

bool v2_settings_save(const v2_settings *s, const char *path)
{
    char text[4096];
    const size_t length = v2_settings_format(s, text, sizeof text);
    char dir[1024];

    if (v2_path_parent(dir, sizeof dir, path) && dir[0] != '\0') {
        v2_fs_make_dirs(dir);
    }
    return v2_fs_write_file(path, text, length);
}

bool v2_settings_equal(const v2_settings *a, const v2_settings *b)
{
    return a->enhanced_gameplay == b->enhanced_gameplay && strcmp(a->language, b->language) == 0 &&
           a->skip_opening == b->skip_opening && a->savestates == b->savestates &&
           a->volume == b->volume && a->fullscreen == b->fullscreen &&
           v2_bindings_equal(&a->controls, &b->controls);
}
