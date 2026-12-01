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
    snprintf(s->language, sizeof s->language, "%s", V2_LANGUAGE_DEFAULT);
    snprintf(s->subtitles, sizeof s->subtitles, "%s", V2_SUBTITLES_SAME);
    s->skip_opening = false;
    s->volume = 100;
    s->fullscreen = false;
    s->pause_inactive = true;
    s->full_equipment = false;
}

/* The value of a key: its one quoted line, or NULL. */
static const char *value_of(const v2_lang_file *f, const char *key)
{
    const v2_lang_entry *e = v2_lang_file_find(f, key);

    return e != NULL && e->line_count == 1 ? e->lines[0] : NULL;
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
    value = value_of(&f, "language");
    if (value != NULL && strlen(value) < sizeof s->language && v2_language_code_valid(value)) {
        snprintf(s->language, sizeof s->language, "%s", value);
    }
    value = value_of(&f, "subtitles");
    if (value != NULL && strlen(value) < sizeof s->subtitles &&
        (value[0] == '\0' || strcmp(value, V2_SUBTITLES_OFF) == 0 ||
         v2_language_code_valid(value))) {
        snprintf(s->subtitles, sizeof s->subtitles, "%s", value);
    }
    if (parse_switch(value_of(&f, "skip_opening"), &flag)) {
        s->skip_opening = flag;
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
    if (parse_switch(value_of(&f, "pause_inactive"), &flag)) {
        s->pause_inactive = flag;
    }
    if (parse_switch(value_of(&f, "full_equipment"), &flag)) {
        s->full_equipment = flag;
    }
    v2_lang_file_free(&f);
}

size_t v2_settings_format(const v2_settings *s, char *out, size_t capacity)
{
    const int length = snprintf(out, capacity,
                                "# Valis II: settings kept by the program (chosen in its menu).\n"
                                "\n"
                                "language = \"%s\"\n"
                                "subtitles = \"%s\"\n"
                                "skip_opening = \"%s\"\n"
                                "volume = \"%u\"\n"
                                "fullscreen = \"%s\"\n"
                                "pause_inactive = \"%s\"\n"
                                "full_equipment = \"%s\"\n",
                                s->language, s->subtitles, s->skip_opening ? "on" : "off",
                                s->volume, s->fullscreen ? "on" : "off",
                                s->pause_inactive ? "on" : "off", s->full_equipment ? "on" : "off");

    if (length < 0 || capacity == 0) {
        return 0;
    }
    return (size_t)length < capacity ? (size_t)length : capacity - 1;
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
    char text[1024];
    const size_t length = v2_settings_format(s, text, sizeof text);
    char dir[1024];

    if (v2_path_parent(dir, sizeof dir, path) && dir[0] != '\0') {
        v2_fs_make_dirs(dir);
    }
    return v2_fs_write_file(path, text, length);
}

bool v2_settings_equal(const v2_settings *a, const v2_settings *b)
{
    return strcmp(a->language, b->language) == 0 && strcmp(a->subtitles, b->subtitles) == 0 &&
           a->skip_opening == b->skip_opening && a->volume == b->volume &&
           a->fullscreen == b->fullscreen && a->pause_inactive == b->pause_inactive &&
           a->full_equipment == b->full_equipment;
}
