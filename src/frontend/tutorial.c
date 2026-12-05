/*
 * The program's tutorial: its texts and the layout of its pages (tutorial.h).
 */
#include "frontend/tutorial.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "lang/sjis.h"

static const char *const k_page_ids[V2_TUTORIAL_PAGES] = {
    [V2_TUTORIAL_CONTENTS] = "contents", [V2_TUTORIAL_BAR] = "bar",
    [V2_TUTORIAL_GEMS] = "gems",         [V2_TUTORIAL_MAGIC] = "magic",
    [V2_TUTORIAL_WEAPONS] = "weapons",   [V2_TUTORIAL_SUITS] = "suits",
    [V2_TUTORIAL_ITEMS] = "items",
};

enum {
    TEXT_MAX = 1024, /* a paragraph, its numbers put in */
    FILE_MAX = 1024 * 1024
};

/* The first line of an entry, or NULL. */
static const char *first_line(const v2_lang_file *f, const char *id)
{
    const v2_lang_entry *e = v2_lang_file_find(f, id);

    return e != NULL && e->line_count > 0 ? e->lines[0] : NULL;
}

bool v2_tutorial_parse(v2_tutorial *t, const char *path, const char *text, size_t size,
                       v2_lang_report report, void *context)
{
    char id[64];

    memset(t, 0, sizeof *t);
    if (!v2_lang_file_parse(&t->file, path, text, size, report, context)) {
        return false;
    }
    t->title = first_line(&t->file, "title");
    if (t->title == NULL) {
        if (report != NULL) {
            report(context, path, 0, "no title: the tutorial is left out");
        }
        v2_lang_file_free(&t->file);
        memset(t, 0, sizeof *t);
        return false;
    }
    t->unknown = first_line(&t->file, "unknown");
    if (t->unknown == NULL) {
        t->unknown = "???";
    }
    for (unsigned page = 0; page < V2_TUTORIAL_PAGES; ++page) {
        snprintf(id, sizeof id, "%s.title", k_page_ids[page]);
        t->page_titles[page] = first_line(&t->file, id);
        snprintf(id, sizeof id, "%s.text", k_page_ids[page]);
        t->page_texts[page] = v2_lang_file_find(&t->file, id);
    }
    t->loaded = true;
    return true;
}

bool v2_tutorial_load(v2_tutorial *t, const char *path, v2_lang_report report, void *context)
{
    uint8_t *data = NULL;
    size_t size = 0;
    bool ok;

    memset(t, 0, sizeof *t);
    if (!v2_fs_read_file(path, FILE_MAX, &data, &size)) {
        return false;
    }
    ok = v2_tutorial_parse(t, path, (const char *)data, size, report, context);
    free(data);
    return ok;
}

void v2_tutorial_free(v2_tutorial *t)
{
    if (t->loaded) {
        v2_lang_file_free(&t->file);
    }
    memset(t, 0, sizeof *t);
}

const char *v2_tutorial_page_title(const v2_tutorial *t, unsigned page)
{
    if (page >= V2_TUTORIAL_PAGES) {
        return "";
    }
    return t->page_titles[page] != NULL ? t->page_titles[page] : k_page_ids[page];
}

int v2_tutorial_bar_height(int width)
{
    /* The game's dots are 4:3 on the screen: 256 x 64 of them drawn this wide. */
    return V2_TUTORIAL_TAGS + width * V2_FACTS_BAR_HEIGHT * 3 / (V2_FACTS_BAR_WIDTH * 4) + 6;
}

/* A character's width in dots: half-width up to U+00FF (ASCII, Latin-1), full-width above. */
static int char_width(uint32_t cp)
{
    return cp < 0x100 ? 8 : 16;
}

int v2_tutorial_text_width(const char *text)
{
    size_t length = strlen(text);
    int width = 0;

    while (length > 0) {
        uint32_t cp = '?';
        const size_t used = v2_utf8_decode(text, length, &cp);

        if (used == 0) {
            break;
        }
        width += char_width(cp);
        text += used;
        length -= used;
    }
    return width;
}

typedef struct layout {
    v2_tutorial_row *rows;
    size_t capacity;
    size_t count;
    int y;
    int width;
} layout;

static v2_tutorial_row *add_row(layout *l, int height)
{
    v2_tutorial_row *row;

    if (l->count == l->capacity) {
        return NULL;
    }
    row = &l->rows[l->count++];
    memset(row, 0, sizeof *row);
    row->y = l->y;
    row->height = height;
    l->y += height;
    return row;
}

/*
 * Whether a line may be broken at the space `at` of a text starting at
 * `start`: not before a mark that French sets after a space (: ; ! ? and a
 * closing guillemet), nor after an opening guillemet.
 */
static bool breakable(const char *start, const char *at)
{
    const char *next = at;

    while (*next == ' ') {
        ++next;
    }
    if (*next == ':' || *next == ';' || *next == '!' || *next == '?' ||
        (next[0] == '\xC2' && next[1] == '\xBB')) {
        return false;
    }
    return !(at - start >= 2 && at[-2] == '\xC2' && at[-1] == '\xAB');
}

/* A paragraph's text in rows as wide as the page leaves, the mark on its first row. */
static void add_text(layout *l, const char *text, int x, v2_tutorial_mark mark, unsigned value,
                     v2_tutorial_style style)
{
    const int room = l->width - x;
    const char *p = text;
    bool first = true;

    while (*p != '\0') {
        const char *end = p;
        const char *cut = NULL;
        int width = 0;
        v2_tutorial_row *row;
        size_t bytes;

        if (!first) {
            while (*p == ' ') {
                ++p;
            }
            if (*p == '\0') {
                break;
            }
            end = p;
        }
        while (*end != '\0') {
            uint32_t cp = '?';
            const size_t used = v2_utf8_decode(end, strlen(end), &cp);

            if (used == 0) {
                break;
            }
            if (*end == ' ' && end > p && breakable(text, end)) {
                cut = end;
            }
            if (width + char_width(cp) > room) {
                break;
            }
            width += char_width(cp);
            end += used;
        }
        if (*end != '\0') {
            if (cut != NULL) {
                end = cut; /* at the last space that fits */
            } else if (end == p) {
                uint32_t cp;

                end += v2_utf8_decode(end, strlen(end), &cp); /* a character wider than the row */
            }
        }
        row = add_row(l, V2_TUTORIAL_ROW);
        if (row == NULL) {
            return;
        }
        row->x = x;
        row->style = style;
        if (first) {
            row->mark = mark;
            row->value = value;
        }
        bytes = (size_t)(end - p);
        while (bytes > 0 && p[bytes - 1] == ' ') {
            --bytes;
        }
        if (bytes >= sizeof row->text) {
            bytes = sizeof row->text - 1;
        }
        memcpy(row->text, p, bytes);
        row->text[bytes] = '\0';
        p = end;
        first = false;
    }
    if (first) {
        /* No text: the mark alone. */
        v2_tutorial_row *row = add_row(l, V2_TUTORIAL_ROW);

        if (row != NULL) {
            row->x = x;
            row->style = style;
            row->mark = mark;
            row->value = value;
        }
    }
}

/* The text with the numbers of the game under way in place of {gems}, {health}, {health_max}. */
static void put_numbers(const char *text, const v2_facts *facts, char *out, size_t capacity)
{
    static const char *const names[] = {"{gems}", "{health}", "{health_max}"};
    size_t n = 0;

    while (*text != '\0' && n + 1 < capacity) {
        bool replaced = false;

        for (unsigned i = 0; i < sizeof names / sizeof names[0] && !replaced; ++i) {
            const size_t length = strlen(names[i]);

            if (strncmp(text, names[i], length) == 0) {
                const unsigned value = i == 0   ? facts->gems
                                       : i == 1 ? facts->health
                                                : facts->health_max;
                const int written = snprintf(out + n, capacity - n, "%u", value);

                if (written > 0) {
                    n += (size_t)written < capacity - n ? (size_t)written : capacity - n - 1;
                }
                text += length;
                replaced = true;
            }
        }
        if (!replaced) {
            out[n++] = *text++;
        }
    }
    out[n] = '\0';
}

/* A number after a mark's name ("weapon 3"), or -1. */
static int mark_number(const char *tag, size_t tag_length, const char *name)
{
    const size_t length = strlen(name);
    int value = 0;

    if (tag_length <= length + 1 || strncmp(tag, name, length) != 0 || tag[length] != ' ') {
        return -1;
    }
    for (size_t i = length + 1; i < tag_length; ++i) {
        if (tag[i] < '0' || tag[i] > '9') {
            return -1;
        }
        value = value * 10 + (tag[i] - '0');
    }
    return value;
}

static bool tag_is(const char *tag, size_t tag_length, const char *name)
{
    return strlen(name) == tag_length && strncmp(tag, name, tag_length) == 0;
}

/* A paragraph of a page: its mark, then its text (or the unknown thing's). */
static void add_paragraph(layout *l, const v2_tutorial *t, const char *line, const v2_facts *facts)
{
    const bool known = facts != NULL && facts->known;
    v2_tutorial_mark mark = V2_TUTORIAL_MARK_NONE;
    v2_tutorial_style style = V2_TUTORIAL_TEXT;
    unsigned value = 0;
    bool found = true;
    const char *text = line;
    char numbers[TEXT_MAX];

    if (line[0] == '\0') {
        l->y += V2_TUTORIAL_SPACE;
        return;
    }
    if (line[0] == '[') {
        const char *close = strchr(line, ']');

        if (close != NULL) {
            const char *tag = line + 1;
            const size_t length = (size_t)(close - tag);
            int number;
            bool marked = true;

            if (tag_is(tag, length, "bar")) {
                v2_tutorial_row *row = add_row(l, v2_tutorial_bar_height(l->width));

                if (row != NULL) {
                    row->style = V2_TUTORIAL_PICTURE;
                }
                l->y += V2_TUTORIAL_GAP;
                return;
            } else if (length == 1 && tag[0] >= '1' && tag[0] <= '9') {
                mark = V2_TUTORIAL_MARK_NUMBER;
                value = (unsigned)(tag[0] - '0');
            } else if (tag_is(tag, length, "gem red") || tag_is(tag, length, "gem blue")) {
                mark = V2_TUTORIAL_MARK_GEM;
                value = tag_is(tag, length, "gem blue") ? 1u : 0u;
            } else if ((number = mark_number(tag, length, "weapon")) >= 1 &&
                       number <= V2_FACTS_WEAPONS) {
                mark = V2_TUTORIAL_MARK_WEAPON;
                value = (unsigned)number;
                found = known && facts->weapons[number];
            } else if ((number = mark_number(tag, length, "magic")) >= 1 &&
                       number <= V2_FACTS_MAGICS) {
                mark = V2_TUTORIAL_MARK_MAGIC;
                value = (unsigned)number;
                found = known && facts->magics[number];
            } else if ((number = mark_number(tag, length, "item")) >= 1 &&
                       number <= V2_FACTS_ITEMS) {
                mark = V2_TUTORIAL_MARK_ITEM;
                value = (unsigned)number;
            } else if ((number = mark_number(tag, length, "suit")) >= 0 &&
                       number < V2_FACTS_SUITS) {
                mark = V2_TUTORIAL_MARK_DASH;
                found = known && facts->suits[number];
            } else if (tag_is(tag, length, "guard")) {
                mark = V2_TUTORIAL_MARK_DASH;
                found = known && facts->guard;
            } else if (tag_is(tag, length, "-")) {
                mark = V2_TUTORIAL_MARK_DASH;
            } else if (tag_is(tag, length, "facts")) {
                if (!known) {
                    return;
                }
                style = V2_TUTORIAL_FACTS;
                put_numbers(close + 1, facts, numbers, sizeof numbers);
                text = numbers;
                close = NULL;
            } else {
                marked = false; /* not a mark: the text as it is */
            }
            if (marked && close != NULL) {
                text = close + 1;
            }
            while (*text == ' ') {
                ++text;
            }
        }
    }
    if (!found) {
        mark = V2_TUTORIAL_MARK_UNKNOWN;
        style = V2_TUTORIAL_HIDDEN;
        text = t->unknown;
    }
    add_text(l, text, mark != V2_TUTORIAL_MARK_NONE ? V2_TUTORIAL_MARK_WIDTH : 0, mark, value,
             style);
    l->y += V2_TUTORIAL_GAP;
}

size_t v2_tutorial_layout(const v2_tutorial *t, unsigned page, const v2_facts *facts, int width,
                          v2_tutorial_row *rows, size_t capacity, int *height)
{
    layout l = {rows, capacity, 0, 0, width};
    const v2_lang_entry *text = page < V2_TUTORIAL_PAGES ? t->page_texts[page] : NULL;

    if (text != NULL) {
        for (size_t i = 0; i < text->line_count; ++i) {
            add_paragraph(&l, t, text->lines[i], facts);
        }
    }
    if (page == V2_TUTORIAL_CONTENTS) {
        /* The other pages, to choose from. */
        for (unsigned topic = 1; topic < V2_TUTORIAL_PAGES; ++topic) {
            v2_tutorial_row *row = add_row(&l, V2_TUTORIAL_ROW);

            if (row == NULL) {
                break;
            }
            row->x = V2_TUTORIAL_MARK_WIDTH;
            row->style = V2_TUTORIAL_TOPIC;
            row->topic = topic;
            snprintf(row->text, sizeof row->text, "%s", v2_tutorial_page_title(t, topic));
        }
    }
    if (height != NULL) {
        *height = l.y;
    }
    return l.count;
}
