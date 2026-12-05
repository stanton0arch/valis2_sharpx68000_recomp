/*
 * The games of the program: their directories, their game.txt (lines of
 * `key = "value"`, as the settings have them), their thumbnails.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* localtime_r */
#endif

#include "frontend/games.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "base/bmp.h"
#include "base/fs.h"
#include "lang/lang.h"
#include "lang/lang_file.h"

#define LAST_FILE_NAME "last.txt" /* the last number given, in the root */

enum { GAME_FILE_MAX = 64 * 1024, NUMBER_DIGITS_MAX = 9 };

/* The stages acts 1 to 6 begin at. */
static const unsigned k_act_stages[V2_GAME_ACTS] = {1, 4, 7, 9, 13, 16};

void v2_game_default(v2_game *g)
{
    memset(g, 0, sizeof *g);
    g->enhanced_gameplay = true;
    snprintf(g->language, sizeof g->language, "%s", V2_LANGUAGE_DEFAULT);
    g->start_act = 1;
}

unsigned v2_game_act_stage(unsigned act)
{
    return act >= 1 && act <= V2_GAME_ACTS ? k_act_stages[act - 1] : 1;
}

bool v2_game_stage_act(unsigned stage, unsigned *act, unsigned *scene)
{
    if (stage < 1 || stage > V2_GAME_STAGES) {
        return false;
    }
    for (unsigned i = V2_GAME_ACTS; i-- > 0;) {
        if (stage >= k_act_stages[i]) {
            *act = i + 1;
            *scene = stage - k_act_stages[i] + 1;
            return true;
        }
    }
    return false;
}

/* ---------------------------------------------------------------------------------------------
 * game.txt
 */

/* The value of a key: its one quoted line, or NULL. */
static const char *value_of(const v2_lang_file *f, const char *key)
{
    const v2_lang_entry *e = v2_lang_file_find(f, key);

    return e != NULL && e->line_count == 1 ? e->lines[0] : NULL;
}

static bool parse_switch(const char *value, bool *out)
{
    if (value != NULL && strcmp(value, "on") == 0) {
        *out = true;
        return true;
    }
    if (value != NULL && strcmp(value, "off") == 0) {
        *out = false;
        return true;
    }
    return false;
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

void v2_game_parse(v2_game *g, const char *text, size_t size)
{
    v2_lang_file f;
    const char *value;
    bool flag;
    uint64_t n;

    memset(&f, 0, sizeof f);
    if (!v2_lang_file_parse(&f, V2_GAME_FILE_NAME, text, size, NULL, NULL)) {
        v2_lang_file_free(&f);
        return;
    }
    value = value_of(&f, "gameplay");
    if (value != NULL && (strcmp(value, "enhanced") == 0 || strcmp(value, "classic") == 0)) {
        g->enhanced_gameplay = strcmp(value, "enhanced") == 0;
    }
    value = value_of(&f, "language");
    if (value != NULL && strlen(value) < sizeof g->language && v2_language_code_valid(value)) {
        snprintf(g->language, sizeof g->language, "%s", value);
    }
    if (parse_switch(value_of(&f, "skip_opening"), &flag)) {
        g->skip_opening = flag;
    }
    if (parse_switch(value_of(&f, "savestates"), &flag)) {
        g->savestates = flag; /* (none in the games made before them) */
    }
    if (parse_switch(value_of(&f, "cheats"), &flag)) {
        g->cheats = flag;
    }
    if (parse_number(value_of(&f, "start_act"), V2_GAME_ACTS, &n) && n >= 1) {
        g->start_act = (unsigned)n;
    }
    if (parse_switch(value_of(&f, "full_equipment"), &flag)) {
        g->full_equipment = flag;
    }
    if (parse_number(value_of(&f, "created"), INT64_MAX, &n)) {
        g->created = (int64_t)n;
    }
    if (parse_number(value_of(&f, "left"), INT64_MAX, &n)) {
        g->left = (int64_t)n;
    }
    if (parse_number(value_of(&f, "play_seconds"), UINT64_MAX, &n)) {
        g->play_seconds = n;
    }
    if (parse_number(value_of(&f, "stage"), V2_GAME_STAGES, &n)) {
        g->stage = (unsigned)n;
    }
    v2_lang_file_free(&f);
}

size_t v2_game_format(const v2_game *g, char *out, size_t capacity)
{
    const int length = snprintf(
        out, capacity,
        "# Valis II: a game kept by the program (made in its menu, \"New game\").\n"
        "\n"
        "# Its settings.\n"
        "gameplay = \"%s\"\n"
        "language = \"%s\"\n"
        "skip_opening = \"%s\"\n"
        "savestates = \"%s\"\n"
        "cheats = \"%s\"\n"
        "start_act = \"%u\"\n"
        "full_equipment = \"%s\"\n"
        "\n"
        "# What the menu shows of it (times in seconds since 1970).\n"
        "created = \"%lld\"\n"
        "left = \"%lld\"\n"
        "play_seconds = \"%llu\"\n"
        "stage = \"%u\"\n",
        g->enhanced_gameplay ? "enhanced" : "classic", g->language, g->skip_opening ? "on" : "off",
        g->savestates ? "on" : "off", g->cheats ? "on" : "off", g->start_act,
        g->full_equipment ? "on" : "off",
        (long long)(g->created > 0 ? g->created : 0), (long long)(g->left > 0 ? g->left : 0),
        (unsigned long long)g->play_seconds, g->stage);

    if (length < 0 || capacity == 0) {
        return 0;
    }
    return (size_t)length < capacity ? (size_t)length : capacity - 1;
}

/* ---------------------------------------------------------------------------------------------
 * Directories
 */

bool v2_game_dir(const char *root, unsigned number, char *out, size_t capacity)
{
    char name[16];

    snprintf(name, sizeof name, "%04u", number);
    return v2_path_join(out, capacity, root, name);
}

/* A file of a game's directory. */
static bool game_file(const char *root, unsigned number, const char *name, char *out,
                      size_t capacity)
{
    char dir[V2_PATH_CAPACITY];

    return v2_game_dir(root, number, dir, sizeof dir) && v2_path_join(out, capacity, dir, name);
}

/* The number a directory's name stands for (digits only), 0 for none. */
static unsigned number_of_name(const char *name)
{
    const size_t length = strlen(name);
    unsigned n = 0;

    if (length == 0 || length > NUMBER_DIGITS_MAX) {
        return 0;
    }
    for (size_t i = 0; i < length; ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return 0;
        }
        n = n * 10u + (unsigned)(name[i] - '0');
    }
    return n;
}

typedef struct number_list {
    unsigned *numbers;
    size_t count;
    size_t capacity;
    bool failed;
} number_list;

static bool collect_number(void *context, const char *name, bool is_dir)
{
    number_list *list = context;
    const unsigned n = is_dir ? number_of_name(name) : 0;

    if (n == 0) {
        return true;
    }
    if (list->count == list->capacity) {
        const size_t capacity = list->capacity == 0 ? 16 : list->capacity * 2;
        unsigned *bigger = realloc(list->numbers, capacity * sizeof *bigger);

        if (bigger == NULL) {
            list->failed = true;
            return false;
        }
        list->numbers = bigger;
        list->capacity = capacity;
    }
    list->numbers[list->count++] = n;
    return true;
}

/* The numbers of the directories of the root (none when it does not exist). */
static number_list numbers_of(const char *root)
{
    number_list list;

    memset(&list, 0, sizeof list);
    if (v2_fs_is_dir(root)) {
        v2_fs_list_dir(root, collect_number, &list);
    }
    return list;
}

/* A text file written through a file of its own, then renamed: never half written. */
static bool write_safely(const char *path, const void *data, size_t size)
{
    char temporary[V2_PATH_CAPACITY];

    if ((size_t)snprintf(temporary, sizeof temporary, "%s.tmp", path) >= sizeof temporary) {
        errno = ENAMETOOLONG;
        return false;
    }
    if (!v2_fs_write_file(temporary, data, size)) {
        return false;
    }
    if (!v2_fs_rename(temporary, path)) {
        v2_fs_remove_file(temporary);
        return false;
    }
    return true;
}

/* The last number given (root/last.txt), 0 when none. */
static unsigned last_number(const char *root)
{
    char path[V2_PATH_CAPACITY];
    uint8_t *data = NULL;
    size_t size = 0;
    v2_lang_file f;
    uint64_t n = 0;

    if (!v2_path_join(path, sizeof path, root, LAST_FILE_NAME) ||
        !v2_fs_read_file(path, GAME_FILE_MAX, &data, &size)) {
        return 0;
    }
    memset(&f, 0, sizeof f);
    if (v2_lang_file_parse(&f, LAST_FILE_NAME, (const char *)data, size, NULL, NULL)) {
        parse_number(value_of(&f, "last"), 999999999u, &n); /* n untouched when none */
    }
    v2_lang_file_free(&f);
    free(data);
    return (unsigned)n;
}

static bool write_last_number(const char *root, unsigned number)
{
    char path[V2_PATH_CAPACITY];
    char text[128];
    const int length =
        snprintf(text, sizeof text,
                 "# Valis II: the number of the last game made (none is given twice).\n"
                 "last = \"%u\"\n",
                 number);

    return v2_path_join(path, sizeof path, root, LAST_FILE_NAME) &&
           write_safely(path, text, (size_t)length);
}

bool v2_game_write(const char *root, const v2_game *g)
{
    char path[V2_PATH_CAPACITY];
    char text[2048];
    const size_t length = v2_game_format(g, text, sizeof text);

    return g->number != 0 && game_file(root, g->number, V2_GAME_FILE_NAME, path, sizeof path) &&
           write_safely(path, text, length);
}

bool v2_game_create(const char *root, v2_game *g)
{
    const number_list list = numbers_of(root);
    unsigned number = last_number(root);
    char dir[V2_PATH_CAPACITY];

    for (size_t i = 0; i < list.count; ++i) {
        number = list.numbers[i] > number ? list.numbers[i] : number;
    }
    free(list.numbers);
    if (!v2_fs_make_dirs(root)) {
        return false;
    }
    do {
        if (++number > 999999999u || !v2_game_dir(root, number, dir, sizeof dir)) {
            errno = ENOSPC;
            return false;
        }
    } while (v2_fs_is_dir(dir) || v2_fs_is_file(dir));
    if (!v2_fs_make_dirs(dir)) {
        return false;
    }
    write_last_number(root, number);
    g->number = number;
    if (g->created == 0) {
        g->created = (int64_t)time(NULL);
    }
    return v2_game_write(root, g);
}

bool v2_game_read(const char *root, unsigned number, v2_game *g)
{
    char path[V2_PATH_CAPACITY];
    uint8_t *data = NULL;
    size_t size = 0;

    v2_game_default(g);
    if (!game_file(root, number, V2_GAME_FILE_NAME, path, sizeof path) ||
        !v2_fs_read_file(path, GAME_FILE_MAX, &data, &size)) {
        return false;
    }
    v2_game_parse(g, (const char *)data, size);
    g->number = number;
    free(data);
    return true;
}

typedef struct remove_context {
    const char *dir;
    bool ok;
} remove_context;

static bool remove_entry(void *context, const char *name, bool is_dir)
{
    remove_context *rc = context;
    char path[V2_PATH_CAPACITY];

    if (is_dir || !v2_path_join(path, sizeof path, rc->dir, name) || !v2_fs_remove_file(path)) {
        rc->ok = false; /* a game's directory holds files only */
    }
    return true;
}

bool v2_game_delete(const char *root, unsigned number)
{
    char dir[V2_PATH_CAPACITY];
    remove_context rc;

    if (number == 0 || !v2_game_dir(root, number, dir, sizeof dir) || !v2_fs_is_dir(dir)) {
        errno = ENOENT;
        return false;
    }
    rc.dir = dir;
    rc.ok = true;
    if (!v2_fs_list_dir(dir, remove_entry, &rc)) {
        return false;
    }
    return rc.ok && v2_fs_remove_dir(dir);
}

int64_t v2_game_last_time(const v2_game *g)
{
    return g->left > 0 ? g->left : g->created;
}

/* The one left last first, then the newest. */
static int compare_games(const void *a, const void *b)
{
    const v2_game *x = a;
    const v2_game *y = b;
    const int64_t tx = v2_game_last_time(x);
    const int64_t ty = v2_game_last_time(y);

    if (tx != ty) {
        return tx > ty ? -1 : 1;
    }
    return x->number > y->number ? -1 : (x->number < y->number ? 1 : 0);
}

v2_game *v2_games_list(const char *root, size_t *count)
{
    const number_list list = numbers_of(root);
    v2_game *games = list.count != 0 ? malloc(list.count * sizeof *games) : NULL;
    size_t n = 0;

    *count = 0;
    if (games == NULL) {
        free(list.numbers);
        return NULL;
    }
    for (size_t i = 0; i < list.count; ++i) {
        if (v2_game_read(root, list.numbers[i], &games[n])) {
            ++n; /* a directory without its game.txt is not a game */
        }
    }
    free(list.numbers);
    if (n == 0) {
        free(games);
        return NULL;
    }
    qsort(games, n, sizeof *games, compare_games);
    *count = n;
    return games;
}

/* ---------------------------------------------------------------------------------------------
 * What the menu shows
 */

void v2_game_format_date(int64_t seconds, char *out, size_t capacity)
{
    const time_t t = (time_t)seconds;
    struct tm local;
    bool ok;

#if defined(_WIN32)
    ok = localtime_s(&local, &t) == 0;
#else
    ok = localtime_r(&t, &local) != NULL;
#endif
    if (!ok || strftime(out, capacity, "%Y-%m-%d %H:%M", &local) == 0) {
        snprintf(out, capacity, "?");
    }
}

void v2_game_format_duration(uint64_t seconds, char *out, size_t capacity)
{
    const uint64_t minutes = seconds / 60u;

    if (minutes == 0) {
        snprintf(out, capacity, "less than a minute");
    } else if (minutes < 60u) {
        snprintf(out, capacity, "%llu min", (unsigned long long)minutes);
    } else if (minutes % 60u == 0) {
        snprintf(out, capacity, "%llu h", (unsigned long long)(minutes / 60u));
    } else {
        snprintf(out, capacity, "%llu h %llu min", (unsigned long long)(minutes / 60u),
                 (unsigned long long)(minutes % 60u));
    }
}

/* ---------------------------------------------------------------------------------------------
 * Thumbnails
 */

void v2_thumbnail_from_picture(const uint32_t *picture, int width, int height, int pitch,
                               uint32_t *thumbnail)
{
    for (int ty = 0; ty < V2_THUMBNAIL_HEIGHT; ++ty) {
        int y0 = ty * height / V2_THUMBNAIL_HEIGHT;
        int y1 = (ty + 1) * height / V2_THUMBNAIL_HEIGHT;

        if (y1 <= y0) {
            y1 = y0 + 1;
        }
        for (int tx = 0; tx < V2_THUMBNAIL_WIDTH; ++tx) {
            int x0 = tx * width / V2_THUMBNAIL_WIDTH;
            int x1 = (tx + 1) * width / V2_THUMBNAIL_WIDTH;
            uint32_t r = 0;
            uint32_t g = 0;
            uint32_t b = 0;
            uint32_t n = 0;

            if (x1 <= x0) {
                x1 = x0 + 1;
            }
            for (int y = y0; y < y1 && y < height; ++y) {
                for (int x = x0; x < x1 && x < width; ++x) {
                    const uint32_t p = picture[(size_t)y * (size_t)pitch + (size_t)x];

                    r += (p >> 16) & 0xFFu;
                    g += (p >> 8) & 0xFFu;
                    b += p & 0xFFu;
                    ++n;
                }
            }
            thumbnail[(size_t)ty * V2_THUMBNAIL_WIDTH + (size_t)tx] =
                n == 0 ? 0 : (r / n) << 16 | (g / n) << 8 | (b / n);
        }
    }
}

bool v2_thumbnail_write_file(const char *path, const uint32_t *thumbnail)
{
    char temporary[V2_PATH_CAPACITY];

    if ((size_t)snprintf(temporary, sizeof temporary, "%s.tmp", path) >= sizeof temporary) {
        errno = ENAMETOOLONG;
        return false;
    }
    if (!v2_bmp_write(temporary, thumbnail, V2_THUMBNAIL_WIDTH, V2_THUMBNAIL_HEIGHT)) {
        return false;
    }
    if (!v2_fs_rename(temporary, path)) {
        v2_fs_remove_file(temporary);
        return false;
    }
    return true;
}

bool v2_thumbnail_read_file(const char *path, uint32_t *thumbnail)
{
    return v2_bmp_read(path, thumbnail, V2_THUMBNAIL_WIDTH, V2_THUMBNAIL_HEIGHT);
}

bool v2_thumbnail_write(const char *root, unsigned number, const uint32_t *thumbnail)
{
    char path[V2_PATH_CAPACITY];

    return game_file(root, number, V2_THUMBNAIL_FILE_NAME, path, sizeof path) &&
           v2_thumbnail_write_file(path, thumbnail);
}

bool v2_thumbnail_read(const char *root, unsigned number, uint32_t *thumbnail)
{
    char path[V2_PATH_CAPACITY];

    return game_file(root, number, V2_THUMBNAIL_FILE_NAME, path, sizeof path) &&
           v2_thumbnail_read_file(path, thumbnail);
}
