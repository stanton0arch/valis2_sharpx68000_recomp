/*
 * The savestates of a game: the files of its slots, the words of each.
 */
#include "frontend/savestates.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "frontend/games.h"
#include "lang/lang_file.h"

#define INFO_NAME "savestate.txt" /* the name its file is parsed under, for reports */

enum { INFO_FILE_MAX = 16 * 1024 };

static const char *const k_extensions[] = {
    [V2_SAVESTATE_STATE] = "dat",
    [V2_SAVESTATE_PICTURE] = "bmp",
    [V2_SAVESTATE_INFO] = "txt",
};

bool v2_savestate_path(const char *dir, unsigned slot, v2_savestate_file file, char *out,
                       size_t capacity)
{
    char name[32];

    if (slot < 1 || slot > V2_SAVESTATE_SLOTS || (unsigned)file > V2_SAVESTATE_INFO) {
        return false;
    }
    snprintf(name, sizeof name, "savestate%u.%s", slot, k_extensions[file]);
    return v2_path_join(out, capacity, dir, name);
}

/* ---------------------------------------------------------------------------------------------
 * Its words
 */

/* The value of a key: its one quoted line, or NULL. */
static const char *value_of(const v2_lang_file *f, const char *key)
{
    const v2_lang_entry *e = v2_lang_file_find(f, key);

    return e != NULL && e->line_count == 1 ? e->lines[0] : NULL;
}

/* A decimal number of at most max; false when the value is none. */
static bool parse_number(const char *value, uint64_t max, uint64_t *out)
{
    char *end = NULL;
    unsigned long long n;

    if (value == NULL || value[0] < '0' || value[0] > '9') {
        return false;
    }
    errno = 0;
    n = strtoull(value, &end, 10);
    if (errno != 0 || end == value || *end != '\0' || n > max) {
        return false;
    }
    *out = (uint64_t)n;
    return true;
}

size_t v2_savestate_format(const v2_savestate *s, char *out, size_t capacity)
{
    const int length =
        snprintf(out, capacity,
                 "# Valis II: a savestate of a game (made in the program's menu).\n"
                 "\n"
                 "# When it was made (seconds since 1970), the scene of the action,\n"
                 "# how long the game had been played (seconds).\n"
                 "made = \"%lld\"\n"
                 "stage = \"%u\"\n"
                 "play_seconds = \"%llu\"\n"
                 "\n"
                 "# The program that made it, and the format of its state.\n"
                 "version = \"%s\"\n"
                 "format = \"%u\"\n",
                 (long long)(s->made > 0 ? s->made : 0), s->stage,
                 (unsigned long long)s->play_seconds, s->version, s->format);

    if (length < 0 || capacity == 0) {
        return 0;
    }
    return (size_t)length < capacity ? (size_t)length : capacity - 1;
}

void v2_savestate_parse(v2_savestate *s, const char *text, size_t size)
{
    v2_lang_file f;
    const char *value;
    uint64_t n;

    memset(&f, 0, sizeof f);
    if (!v2_lang_file_parse(&f, INFO_NAME, text, size, NULL, NULL)) {
        v2_lang_file_free(&f);
        return;
    }
    if (parse_number(value_of(&f, "made"), INT64_MAX, &n)) {
        s->made = (int64_t)n;
    }
    if (parse_number(value_of(&f, "stage"), V2_GAME_STAGES, &n)) {
        s->stage = (unsigned)n;
    }
    if (parse_number(value_of(&f, "play_seconds"), UINT64_MAX, &n)) {
        s->play_seconds = n;
    }
    value = value_of(&f, "version");
    if (value != NULL && strlen(value) < sizeof s->version) {
        snprintf(s->version, sizeof s->version, "%s", value);
    }
    if (parse_number(value_of(&f, "format"), 0xFFFFFFFFu, &n)) {
        s->format = (unsigned)n;
    }
    v2_lang_file_free(&f);
}

bool v2_savestate_write_info(const char *dir, unsigned slot, const v2_savestate *s)
{
    char path[V2_PATH_CAPACITY];
    char temporary[V2_PATH_CAPACITY];
    char text[1024];
    const size_t length = v2_savestate_format(s, text, sizeof text);

    if (!v2_savestate_path(dir, slot, V2_SAVESTATE_INFO, path, sizeof path) ||
        (size_t)snprintf(temporary, sizeof temporary, "%s.tmp", path) >= sizeof temporary) {
        errno = ENAMETOOLONG;
        return false;
    }
    if (!v2_fs_write_file(temporary, text, length)) {
        return false;
    }
    if (!v2_fs_rename(temporary, path)) {
        v2_fs_remove_file(temporary);
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * The slots
 */

/* A slot read: whether it holds a savestate, then its words (the defaults when they are missing).
 */
static void read_slot(const char *dir, unsigned slot, v2_savestate *s)
{
    char path[V2_PATH_CAPACITY];
    uint8_t *data = NULL;
    size_t size = 0;

    memset(s, 0, sizeof *s);
    s->used =
        v2_savestate_path(dir, slot, V2_SAVESTATE_STATE, path, sizeof path) && v2_fs_is_file(path);
    if (!s->used) {
        return;
    }
    if (v2_savestate_path(dir, slot, V2_SAVESTATE_INFO, path, sizeof path) &&
        v2_fs_read_file(path, INFO_FILE_MAX, &data, &size)) {
        v2_savestate_parse(s, (const char *)data, size);
        free(data);
    }
}

void v2_savestates_read(const char *dir, v2_savestate slots[V2_SAVESTATE_SLOTS],
                        uint32_t *thumbnails, bool pictured[V2_SAVESTATE_SLOTS])
{
    const size_t thumbnail_size = (size_t)V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT;

    for (unsigned i = 0; i < V2_SAVESTATE_SLOTS; ++i) {
        char path[V2_PATH_CAPACITY];
        bool read = false;

        read_slot(dir, i + 1u, &slots[i]);
        if (slots[i].used && thumbnails != NULL &&
            v2_savestate_path(dir, i + 1u, V2_SAVESTATE_PICTURE, path, sizeof path)) {
            read = v2_thumbnail_read_file(path, thumbnails + i * thumbnail_size);
        }
        if (pictured != NULL) {
            pictured[i] = read;
        }
    }
}

unsigned v2_savestates_count(const char *dir)
{
    unsigned count = 0;

    for (unsigned slot = 1; slot <= V2_SAVESTATE_SLOTS; ++slot) {
        char path[V2_PATH_CAPACITY];

        if (v2_savestate_path(dir, slot, V2_SAVESTATE_STATE, path, sizeof path) &&
            v2_fs_is_file(path)) {
            ++count;
        }
    }
    return count;
}

bool v2_savestate_delete(const char *dir, unsigned slot)
{
    /* Its state first: the slot is empty at once, whatever is left of it. */
    static const v2_savestate_file k_order[] = {V2_SAVESTATE_STATE, V2_SAVESTATE_PICTURE,
                                                V2_SAVESTATE_INFO};
    bool ok = true;

    for (size_t i = 0; i < sizeof k_order / sizeof k_order[0]; ++i) {
        char path[V2_PATH_CAPACITY];

        if (!v2_savestate_path(dir, slot, k_order[i], path, sizeof path)) {
            return false;
        }
        if (v2_fs_is_file(path) && !v2_fs_remove_file(path)) {
            ok = false;
        }
    }
    return ok;
}
