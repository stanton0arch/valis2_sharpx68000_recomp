/*
 * The texts of the main program that a language replaces (see texts.h).
 */
#include "lang/texts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lang/glyphs.h"
#include "lang/sjis.h"

enum {
    END_MARK = 0x8159,      /* the writer's end of text */
    FULL_SPACE = 0x8140,    /* full-width space */
    FULL_QUESTION = 0x8148, /* what a character the program cannot show becomes */
    MAX_WRITTEN = 2048      /* bytes of a written text looked through for its end */
};

#define MESSAGE(n, name, at)                                                                       \
    [V2_TEXT_MESSAGE_FIRST + n] = {"message." name,                                                \
                                   "Printed over the action: six lines of 30 characters "          \
                                   "(half-width), from column 1 of row 5 (counted from 0)",                         \
                                   V2_TEXT_LINES,                                                  \
                                   at,                                                             \
                                   6,                                                              \
                                   31,                                                             \
                                   {0},                                                            \
                                   {NULL, NULL},                                                   \
                                   {0, 0}}

const v2_text v2_texts[V2_TEXT_COUNT] = {
    [V2_TEXT_DISK_ASK] = {"disk.ask",
                          "A disk asked for, in a window (disk.ask.window): {disk} is the "
                          "disk's letter, {drive} the drive's number",
                          V2_TEXT_WRITTEN,
                          0x091322,
                          0,
                          0,
                          {0},
                          {"disk", "drive"},
                          {0x09134C, 0x09135C}},
    [V2_TEXT_MENU_START] = {"menu.start",
                            "The menu as a game starts (new game, saved game): a line each in "
                            "its window (menu.start.window)",
                            V2_TEXT_WRITTEN,
                            0x097B36,
                            0,
                            0,
                            {0},
                            {NULL, NULL},
                            {0, 0}},
    [V2_TEXT_MENU_SAVE] = {"menu.save",
                           "The menu after an act (save, do not save): a line each in its "
                           "window (menu.save.window)",
                           V2_TEXT_WRITTEN,
                           0x097B5E,
                           0,
                           0,
                           {0},
                           {NULL, NULL},
                           {0, 0}},
    [V2_TEXT_EQUIPMENT_TITLE] = {"equipment.title",
                                 "Equipment screen: the title and its three menus, a line each in "
                                 "a window 13 characters wide (a star marks a menu)",
                                 V2_TEXT_WRITTEN,
                                 0x09ADF2,
                                 0,
                                 0,
                                 {0},
                                 {NULL, NULL},
                                 {0, 0}},
    [V2_TEXT_EQUIPMENT_LABELS] = {"equipment.labels",
                                  "Printed over the action as the equipment screen opens, a line "
                                  "under the other from equipment.labels.at (up to 6 lines)",
                                  V2_TEXT_LIST,
                                  0x09ADB8,
                                  6,
                                  0,
                                  {0x09ADB8, 0x09ADC6, 0x09ADD7, 0x09ADE3},
                                  {NULL, NULL},
                                  {0, 0}},
    [V2_TEXT_EQUIPMENT_WEAPONS] = {"equipment.weapons",
                                   "Equipment screen: the six weapons, 13 full-width characters "
                                   "each (a star first); an L as the 12th puts the level after it",
                                   V2_TEXT_RECORDS,
                                   0x09ABC4,
                                   6,
                                   26,
                                   {0},
                                   {NULL, NULL},
                                   {0, 0}},
    [V2_TEXT_EQUIPMENT_SUITS] = {"equipment.suits",
                                 "Equipment screen: the eight suits, 13 full-width characters each "
                                 "(a star first); an L as the 12th puts the level after it",
                                 V2_TEXT_RECORDS,
                                 0x09AC60,
                                 8,
                                 26,
                                 {0},
                                 {NULL, NULL},
                                 {0, 0}},
    [V2_TEXT_EQUIPMENT_MAGICS] = {"equipment.magics",
                                  "Equipment screen: the five magic items, 13 full-width "
                                  "characters each (a star first); an L as the 12th puts the level "
                                  "after it",
                                  V2_TEXT_RECORDS,
                                  0x09AD30,
                                  5,
                                  26,
                                  {0},
                                  {NULL, NULL},
                                  {0, 0}},
    [V2_TEXT_EQUIPMENT_STATUS] = {"equipment.status",
                                  "Equipment screen: a suit's numbers, a line each in a window 13 "
                                  "characters wide (the numbers are drawn from its 10th column)",
                                  V2_TEXT_WRITTEN,
                                  0x09AB20,
                                  0,
                                  0,
                                  {0},
                                  {NULL, NULL},
                                  {0, 0}},
    [V2_TEXT_EQUIPMENT_NO_HP] = {"equipment.no_hp",
                                 "Equipment screen: a suit refused (equipment.no_hp.window)",
                                 V2_TEXT_WRITTEN,
                                 0x09A94E,
                                 0,
                                 0,
                                 {0},
                                 {NULL, NULL},
                                 {0, 0}},
    [V2_TEXT_EQUIPMENT_TRAP] = {"equipment.trap",
                                "Equipment screen: the cursed suit put on, Megas speaks "
                                "(equipment.trap.window)",
                                V2_TEXT_WRITTEN,
                                0x09A962,
                                0,
                                0,
                                {0},
                                {NULL, NULL},
                                {0, 0}},
    [V2_TEXT_EQUIPMENT_TRAP_VALIA] = {"equipment.trap.valia",
                                      "Then Valia answers, the help item not found yet "
                                      "(equipment.valia.window)",
                                      V2_TEXT_WRITTEN,
                                      0x09AA04,
                                      0,
                                      0,
                                      {0},
                                      {NULL, NULL},
                                      {0, 0}},
    [V2_TEXT_EQUIPMENT_TRAP_ITEM] = {"equipment.trap.item",
                                     "Then Valia answers, the help item found "
                                     "(equipment.valia.window)",
                                     V2_TEXT_WRITTEN,
                                     0x09AA7E,
                                     0,
                                     0,
                                     {0},
                                     {NULL, NULL},
                                     {0, 0}},
    [V2_TEXT_DEVELOPER_LINES] = {"developer.lines",
                                 "Developer menu: its four lines, 30 characters each; the settings "
                                 "are printed over them from column 21",
                                 V2_TEXT_LINES,
                                 0x09A542,
                                 4,
                                 31,
                                 {0},
                                 {NULL, NULL},
                                 {0, 0}},
    [V2_TEXT_DEVELOPER_ON] = {"developer.on",
                              "Developer menu: a setting on (3 characters at most, printed over "
                              "developer.off: keep a space if shorter)",
                              V2_TEXT_PRINTED,
                              0x09A52C,
                              0,
                              4,
                              {0},
                              {NULL, NULL},
                              {0, 0}},
    [V2_TEXT_DEVELOPER_OFF] = {"developer.off",
                               "Developer menu: a setting off (3 characters at most)",
                               V2_TEXT_PRINTED,
                               0x09A530,
                               0,
                               4,
                               {0},
                               {NULL, NULL},
                               {0, 0}},
    MESSAGE(0, "00", 0x0990B6),
    MESSAGE(1, "01", 0x099170),
    MESSAGE(2, "02", 0x09922A),
    MESSAGE(3, "03", 0x0992E4),
    MESSAGE(4, "04", 0x09939E),
    MESSAGE(5, "05", 0x099458),
    MESSAGE(6, "06", 0x099512),
    MESSAGE(7, "07", 0x0995CC),
    MESSAGE(8, "08", 0x099686),
    MESSAGE(9, "09", 0x099740),
    MESSAGE(10, "10", 0x0997FA),
    MESSAGE(11, "11", 0x0998B4),
    MESSAGE(12, "12", 0x09996E),
    MESSAGE(13, "13", 0x099A28),
    MESSAGE(14, "14", 0x099AE2),
    MESSAGE(15, "15", 0x099B9C),
    MESSAGE(16, "16", 0x099C56),
    MESSAGE(17, "17", 0x099D10),
    MESSAGE(18, "18", 0x099DCA),
    MESSAGE(19, "19", 0x099E84),
    MESSAGE(20, "20", 0x099F5C),
    MESSAGE(21, "21", 0x09A016),
};

const v2_layout v2_layouts[V2_LAYOUT_COUNT] = {
    [V2_LAYOUT_DISK_ASK_WINDOW] = {"disk.ask.window",
                                   "The window of disk.ask: left, top, right, bottom (characters)",
                                   4,
                                   {8, 13, 23, 16},
                                   0,
                                   63,
                                   0x091284},
    [V2_LAYOUT_MENU_START_WINDOW] = {"menu.start.window",
                                     "The window of menu.start: left, top, right, bottom",
                                     4,
                                     {3, 4, 11, 5},
                                     0,
                                     63,
                                     0x080658},
    [V2_LAYOUT_MENU_SAVE_WINDOW] = {"menu.save.window",
                                    "The window of menu.save: left, top, right, bottom",
                                    4,
                                    {1, 1, 11, 2},
                                    0,
                                    63,
                                    0x08071E},
    [V2_LAYOUT_EQUIPMENT_LABELS_AT] = {"equipment.labels.at",
                                       "Where equipment.labels starts: column, row",
                                       2,
                                       {8, 5, 0, 0},
                                       0,
                                       63,
                                       0x08872E},
    [V2_LAYOUT_EQUIPMENT_NO_HP_WINDOW] = {"equipment.no_hp.window",
                                          "The window of equipment.no_hp: left, top, right, bottom",
                                          4,
                                          {12, 7, 20, 7},
                                          0,
                                          63,
                                          0x088326},
    [V2_LAYOUT_EQUIPMENT_TRAP_WINDOW] = {"equipment.trap.window",
                                         "The window of equipment.trap: left, top, right, bottom",
                                         4,
                                         {8, 5, 23, 9},
                                         0,
                                         63,
                                         0x0883A4},
    [V2_LAYOUT_EQUIPMENT_VALIA_WINDOW] = {"equipment.valia.window",
                                          "The window of equipment.trap.valia and "
                                          "equipment.trap.item: left, top, right, bottom",
                                          4,
                                          {10, 7, 29, 10},
                                          0,
                                          63,
                                          0x088458},
};

/* ---------------------------------------------------------------------------------------------
 * Bytes
 */

typedef struct buffer {
    uint8_t *data;
    size_t size, capacity;
    bool failed;
} buffer;

static void put(buffer *b, const void *bytes, size_t n)
{
    if (b->failed) {
        return;
    }
    if (b->size + n > b->capacity) {
        size_t capacity = b->capacity != 0 ? b->capacity * 2 : 64;
        uint8_t *data;

        while (capacity < b->size + n) {
            capacity *= 2;
        }
        data = realloc(b->data, capacity);
        if (data == NULL) {
            b->failed = true;
            return;
        }
        b->data = data;
        b->capacity = capacity;
    }
    memcpy(b->data + b->size, bytes, n);
    b->size += n;
}

static void put_byte(buffer *b, uint8_t value)
{
    put(b, &value, 1);
}

static void put_word(buffer *b, uint16_t value)
{
    const uint8_t bytes[2] = {(uint8_t)(value >> 8), (uint8_t)value};

    put(b, bytes, 2);
}

void v2_text_bytes_free(v2_text_bytes *b)
{
    free(b->data);
    memset(b, 0, sizeof *b);
}

void v2_text_lines_free(char **lines, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        free(lines[i]);
    }
    free(lines);
}

static void say(v2_text_report report, void *context, const v2_text *t, const v2_lang_entry *entry,
                const char *what)
{
    if (report != NULL) {
        report(context, t->id, entry != NULL ? entry->line : 0, what);
    }
}

/*
 * One line of a language entry encoded into b: full-width when asked (the
 * writer's characters), every character in two bytes when `double_only`; the
 * fields of a written text recorded. A character the game's set has no code
 * for takes a code of its own (glyphs.h): a full-width one, or a byte of the
 * console's. Returns false when a character could not be encoded (it was
 * replaced).
 */
static bool encode_line(const v2_text *t, const char *line, bool full_width, bool double_only,
                        buffer *b, size_t field_offset[V2_TEXT_FIELDS], bool field_seen[])
{
    const size_t length = strlen(line);
    bool all = true;

    for (size_t i = 0; i < length;) {
        uint32_t cp;
        uint8_t out[2];
        size_t n;
        bool field = false;

        if (line[i] == '{' && field_offset != NULL) {
            for (unsigned f = 0; f < V2_TEXT_FIELDS && t->fields[f] != NULL; ++f) {
                const size_t name = strlen(t->fields[f]);

                if (i + name + 2 <= length && strncmp(line + i + 1, t->fields[f], name) == 0 &&
                    line[i + 1 + name] == '}') {
                    field_offset[f] = b->size;
                    field_seen[f] = true;
                    put_word(b, FULL_SPACE);
                    i += name + 2;
                    field = true;
                    break;
                }
            }
            if (field) {
                continue;
            }
        }
        i += v2_utf8_decode(line + i, length - i, &cp);
        if (full_width) {
            cp = v2_full_width(cp);
        }
        n = cp == V2_UNICODE_REPLACEMENT ? 0 : v2_sjis_encode(cp, out);
        if (n == 0 && cp != V2_UNICODE_REPLACEMENT) {
            if (full_width) {
                const uint16_t code = v2_glyph_full_code(cp);

                if (code != 0) {
                    put_word(b, code);
                    continue;
                }
            } else if (!double_only) {
                const uint8_t code = v2_glyph_console_code(cp);

                if (code != 0) {
                    put_byte(b, code);
                    continue;
                }
            }
        }
        if (n == 0 || (double_only && n != 2) || (full_width && n == 1 && cp >= 0x20)) {
            put_word(b, FULL_QUESTION);
            all = false;
            continue;
        }
        put(b, out, n);
    }
    return all;
}

/* The bytes of b cut to at most `limit`, at a character's end (a console code is one byte). */
static void cut(buffer *b, size_t start, size_t limit)
{
    size_t at = start;

    while (at < b->size) {
        uint32_t cp;
        const size_t n = v2_glyph_console_in_use(b->data[at])
                             ? 1
                             : v2_sjis_decode(b->data + at, b->size - at, &cp);

        if (at + n - start > limit) {
            break;
        }
        at += n;
    }
    b->size = at;
}

bool v2_text_encode(const v2_text *t, const v2_lang_entry *entry, v2_text_bytes *out,
                    v2_text_report report, void *context)
{
    buffer b = {0};
    bool encoded = true;
    char what[160];

    memset(out, 0, sizeof *out);
    if (entry->number_count != 0) {
        say(report, context, t, entry, "a text is expected here, not numbers");
        return false;
    }
    switch (t->kind) {
    case V2_TEXT_WRITTEN: {
        bool seen[V2_TEXT_FIELDS] = {false, false};

        for (size_t i = 0; i < entry->line_count; ++i) {
            if (i != 0) {
                put_byte(&b, '\r');
                put_byte(&b, '\n');
            }
            encoded &= encode_line(t, entry->lines[i], true, false, &b, out->field_offset, seen);
        }
        put_word(&b, END_MARK);
        for (unsigned f = 0; f < V2_TEXT_FIELDS && t->fields[f] != NULL; ++f) {
            if (!seen[f]) {
                /* The program writes the field anyway: past the end mark, where nothing shows. */
                snprintf(what, sizeof what, "the field {%s} is missing", t->fields[f]);
                say(report, context, t, entry, what);
                out->field_offset[f] = b.size;
                put_word(&b, FULL_SPACE);
            }
        }
        break;
    }
    case V2_TEXT_PRINTED:
        if (entry->line_count > 1) {
            say(report, context, t, entry, "one line is expected: the others are left out");
        }
        if (entry->line_count != 0) {
            encoded &= encode_line(t, entry->lines[0], false, false, &b, NULL, NULL);
        }
        if (t->width != 0 && b.size > (size_t)t->width - 1u) {
            snprintf(what, sizeof what, "too long: %u characters at most", t->width - 1u);
            say(report, context, t, entry, what);
            cut(&b, 0, (size_t)t->width - 1u);
        }
        put_byte(&b, 0);
        break;
    case V2_TEXT_LINES:
        if (entry->line_count > t->count) {
            snprintf(what, sizeof what, "%u lines at most: the others are left out", t->count);
            say(report, context, t, entry, what);
        }
        for (unsigned i = 0; i < t->count; ++i) {
            const size_t start = b.size;

            if (i < entry->line_count) {
                encoded &= encode_line(t, entry->lines[i], false, false, &b, NULL, NULL);
            }
            if (b.size - start > (size_t)t->width - 1u) {
                snprintf(what, sizeof what, "line %u is too long: %u characters at most", i + 1,
                         t->width - 1u);
                say(report, context, t, entry, what);
                cut(&b, start, (size_t)t->width - 1u);
            }
            while (b.size - start < (size_t)t->width - 1u) {
                put_byte(&b, ' ');
            }
            put_byte(&b, 0);
        }
        break;
    case V2_TEXT_RECORDS:
        if (entry->line_count != t->count) {
            snprintf(what, sizeof what, "%u lines are expected (one per entry)", t->count);
            say(report, context, t, entry, what);
        }
        for (unsigned i = 0; i < t->count; ++i) {
            const size_t start = b.size;

            if (i < entry->line_count) {
                encoded &= encode_line(t, entry->lines[i], true, true, &b, NULL, NULL);
            }
            if (b.size - start > t->width) {
                snprintf(what, sizeof what, "line %u is too long: %u characters at most", i + 1,
                         t->width / 2u);
                say(report, context, t, entry, what);
                b.size = start + t->width;
            }
            while (b.size - start < t->width) {
                put_word(&b, FULL_SPACE);
            }
        }
        break;
    case V2_TEXT_LIST:
        if (entry->line_count > t->count) {
            snprintf(what, sizeof what, "%u lines at most: the others are left out", t->count);
            say(report, context, t, entry, what);
        }
        for (size_t i = 0; i < entry->line_count && i < t->count; ++i) {
            out->line_offset[i] = b.size;
            encoded &= encode_line(t, entry->lines[i], false, false, &b, NULL, NULL);
            put_byte(&b, 0);
        }
        out->line_count = (unsigned)(entry->line_count < t->count ? entry->line_count : t->count);
        break;
    }
    if (!encoded) {
        say(report, context, t, entry,
            "a character the game cannot show was replaced by a question mark");
    }
    if (b.failed) {
        free(b.data);
        return false;
    }
    out->data = b.data;
    out->size = b.size;
    return true;
}

/* The bytes of the image at a listing address, NULL when out of it. */
static const uint8_t *image_at(const uint8_t *image, size_t size, uint32_t base, uint32_t address,
                               size_t n)
{
    if (address < base || address - base > size || n > size - (address - base)) {
        return NULL;
    }
    return image + (address - base);
}

/* A string of the image ended by 0, its end included; 0 when not ended within it. */
static size_t string_size(const uint8_t *image, size_t size, uint32_t base, uint32_t address)
{
    const uint8_t *s = image_at(image, size, base, address, 1);

    if (s == NULL) {
        return 0;
    }
    for (size_t n = 0; address - base + n < size; ++n) {
        if (s[n] == 0) {
            return n + 1;
        }
    }
    return 0;
}

bool v2_text_original(const v2_text *t, const uint8_t *image, size_t size, uint32_t base,
                      v2_text_bytes *out)
{
    buffer b = {0};
    const uint8_t *at;
    size_t n = 0;

    memset(out, 0, sizeof *out);
    switch (t->kind) {
    case V2_TEXT_WRITTEN:
        at = image_at(image, size, base, t->address, 2);
        if (at == NULL) {
            return false;
        }
        while (n + 2 <= MAX_WRITTEN && t->address - base + n + 2 <= size) {
            uint32_t cp;

            if ((at[n] << 8 | at[n + 1]) == END_MARK) {
                n += 2;
                break;
            }
            n += v2_sjis_decode(at + n, size - (t->address - base) - n, &cp);
        }
        if (n < 2 || (at[n - 2] << 8 | at[n - 1]) != END_MARK) {
            return false;
        }
        put(&b, at, n);
        for (unsigned f = 0; f < V2_TEXT_FIELDS && t->fields[f] != NULL; ++f) {
            out->field_offset[f] = t->field_at[f] - t->address;
        }
        break;
    case V2_TEXT_PRINTED:
        n = string_size(image, size, base, t->address);
        if (n == 0) {
            return false;
        }
        put(&b, image + (t->address - base), n);
        break;
    case V2_TEXT_LINES:
    case V2_TEXT_RECORDS:
        n = (size_t)t->count * t->width;
        at = image_at(image, size, base, t->address, n);
        if (at == NULL) {
            return false;
        }
        put(&b, at, n);
        break;
    case V2_TEXT_LIST:
        for (unsigned i = 0; i < t->count && t->lines[i] != 0; ++i) {
            n = string_size(image, size, base, t->lines[i]);
            if (n == 0) {
                free(b.data);
                return false;
            }
            out->line_offset[i] = b.size;
            put(&b, image + (t->lines[i] - base), n);
            out->line_count = i + 1;
        }
        break;
    }
    if (b.failed) {
        free(b.data);
        return false;
    }
    out->data = b.data;
    out->size = b.size;
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Bytes back to lines (for the tool that writes the language files)
 */

typedef struct lines {
    char **lines;
    size_t count;
    buffer current;
    bool failed;
} lines;

static void line_char(lines *l, uint32_t cp)
{
    char out[4];

    put(&l->current, out, v2_utf8_encode(cp, out));
}

static void line_text(lines *l, const char *s)
{
    put(&l->current, s, strlen(s));
}

static void line_end(lines *l, bool strip_spaces)
{
    char **grown;
    char *s;

    if (strip_spaces) {
        while (l->current.size > 0 && l->current.data[l->current.size - 1] == ' ') {
            --l->current.size;
        }
    }
    put_byte(&l->current, 0);
    if (l->current.failed) {
        l->failed = true;
        return;
    }
    s = (char *)l->current.data;
    memset(&l->current, 0, sizeof l->current);
    grown = realloc(l->lines, (l->count + 1) * sizeof *grown);
    if (grown == NULL) {
        free(s);
        l->failed = true;
        return;
    }
    l->lines = grown;
    l->lines[l->count++] = s;
}

/* Decodes n bytes as a line's characters (half-width forms of the writer's when asked). */
static void decode_chars(lines *l, const uint8_t *p, size_t n, bool half_width)
{
    for (size_t i = 0; i < n;) {
        uint32_t cp;

        i += v2_sjis_decode(p + i, n - i, &cp);
        line_char(l, half_width ? v2_half_width(cp) : cp);
    }
}

/* True when byte i of a text is part of a field (the program writes it before the text shows). */
static bool in_field(const v2_text *t, const v2_text_bytes *b, size_t i)
{
    for (unsigned f = 0; f < V2_TEXT_FIELDS && t->fields[f] != NULL; ++f) {
        if (i >= b->field_offset[f] && i < b->field_offset[f] + 2u) {
            return true;
        }
    }
    return false;
}

/* Two texts the same for the program (whatever their fields hold). */
static bool same_bytes(const v2_text *t, const v2_text_bytes *a, const v2_text_bytes *b)
{
    if (a->size != b->size) {
        return false;
    }
    for (unsigned f = 0; f < V2_TEXT_FIELDS && t->fields[f] != NULL; ++f) {
        if (a->field_offset[f] != b->field_offset[f]) {
            return false;
        }
    }
    for (size_t i = 0; i < a->size; ++i) {
        if (a->data[i] != b->data[i] && !in_field(t, a, i)) {
            return false;
        }
    }
    if (t->kind == V2_TEXT_LIST) {
        if (a->line_count != b->line_count) {
            return false;
        }
        for (unsigned i = 0; i < a->line_count; ++i) {
            if (a->line_offset[i] != b->line_offset[i]) {
                return false;
            }
        }
    }
    return true;
}

bool v2_text_decode(const v2_text *t, const v2_text_bytes *bytes, char ***out_lines,
                    size_t *line_count)
{
    lines l;
    const uint8_t *p = bytes->data;
    v2_lang_entry entry;
    v2_text_bytes again;
    bool same;

    memset(&l, 0, sizeof l);
    *out_lines = NULL;
    *line_count = 0;
    switch (t->kind) {
    case V2_TEXT_WRITTEN: {
        const size_t end = bytes->size >= 2 ? bytes->size - 2 : 0;

        for (size_t i = 0; i < end;) {
            uint32_t cp;
            bool field = false;

            for (unsigned f = 0; f < V2_TEXT_FIELDS && t->fields[f] != NULL; ++f) {
                if (bytes->field_offset[f] == i) {
                    line_text(&l, "{");
                    line_text(&l, t->fields[f]);
                    line_text(&l, "}");
                    i += 2;
                    field = true;
                }
            }
            if (field) {
                continue;
            }
            if (p[i] == '\r' && i + 1 < end && p[i + 1] == '\n') {
                line_end(&l, false);
                i += 2;
                continue;
            }
            i += v2_sjis_decode(p + i, end - i, &cp);
            line_char(&l, v2_half_width(cp));
        }
        line_end(&l, false);
        break;
    }
    case V2_TEXT_PRINTED:
        decode_chars(&l, p, bytes->size - 1, false);
        line_end(&l, false);
        break;
    case V2_TEXT_LINES:
        for (unsigned i = 0; i < t->count; ++i) {
            const uint8_t *line = p + (size_t)i * t->width;
            size_t n = 0;

            while (n < (size_t)t->width - 1u && line[n] != 0) {
                ++n;
            }
            decode_chars(&l, line, n, false);
            line_end(&l, true);
        }
        /* Blank lines at the end are left out. */
        while (l.count > 0 && l.lines[l.count - 1][0] == '\0') {
            free(l.lines[--l.count]);
        }
        break;
    case V2_TEXT_RECORDS:
        for (unsigned i = 0; i < t->count; ++i) {
            decode_chars(&l, p + (size_t)i * t->width, t->width, true);
            line_end(&l, true);
        }
        break;
    case V2_TEXT_LIST:
        for (unsigned i = 0; i < bytes->line_count; ++i) {
            const size_t start = bytes->line_offset[i];
            const size_t stop = i + 1 < bytes->line_count ? bytes->line_offset[i + 1] : bytes->size;

            decode_chars(&l, p + start, stop - start - 1, false);
            line_end(&l, false);
        }
        break;
    }
    if (l.failed || l.current.failed) {
        free(l.current.data);
        v2_text_lines_free(l.lines, l.count);
        return false;
    }
    free(l.current.data);
    /* Exact only when the lines give the same bytes back. */
    memset(&entry, 0, sizeof entry);
    entry.lines = l.lines;
    entry.line_count = l.count;
    if (!v2_text_encode(t, &entry, &again, NULL, NULL)) {
        v2_text_lines_free(l.lines, l.count);
        return false;
    }
    same = same_bytes(t, bytes, &again);
    v2_text_bytes_free(&again);
    if (!same) {
        v2_text_lines_free(l.lines, l.count);
        return false;
    }
    *out_lines = l.lines;
    *line_count = l.count;
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * The texts in use
 */

static uint32_t g_at[V2_TEXT_COUNT];
static uint32_t g_field_at[V2_TEXT_COUNT][V2_TEXT_FIELDS];
static uint32_t g_line_at[V2_TEXT_COUNT][V2_TEXT_LIST_LINES];
static unsigned g_line_count[V2_TEXT_COUNT];
static uint16_t g_layout[V2_LAYOUT_COUNT][V2_LAYOUT_VALUES];
static bool g_layout_set[V2_LAYOUT_COUNT];

void v2_texts_reset(void)
{
    memset(g_at, 0, sizeof g_at);
    memset(g_field_at, 0, sizeof g_field_at);
    memset(g_line_at, 0, sizeof g_line_at);
    memset(g_line_count, 0, sizeof g_line_count);
    memset(g_layout_set, 0, sizeof g_layout_set);
}

bool v2_text_replaced(v2_text_id id)
{
    return g_at[id] != 0;
}

uint32_t v2_text_at(v2_text_id id)
{
    return g_at[id] != 0 ? g_at[id] : v2_texts[id].address;
}

uint32_t v2_text_field_at(v2_text_id id, unsigned n)
{
    return g_at[id] != 0 ? g_field_at[id][n] : v2_texts[id].field_at[n];
}

unsigned v2_text_line_count(v2_text_id id)
{
    unsigned n = 0;

    if (g_at[id] != 0) {
        return g_line_count[id];
    }
    while (n < V2_TEXT_LIST_LINES && v2_texts[id].lines[n] != 0) {
        ++n;
    }
    return n;
}

uint32_t v2_text_line_at(v2_text_id id, unsigned n)
{
    return g_at[id] != 0 ? g_line_at[id][n] : v2_texts[id].lines[n];
}

uint16_t v2_layout_value(v2_layout_id id, unsigned n)
{
    return (uint16_t)(g_layout_set[id] ? g_layout[id][n] : v2_layouts[id].original[n]);
}

static void install_layouts(const v2_lang_file *file, v2_text_report report, void *context,
                            v2_texts_report *done)
{
    for (unsigned i = 0; i < V2_LAYOUT_COUNT; ++i) {
        const v2_layout *l = &v2_layouts[i];
        const v2_lang_entry *e = v2_lang_file_find(file, l->id);
        bool ok = true;
        bool same = true;
        char what[120];

        if (e == NULL) {
            continue;
        }
        if (e->number_count != l->count) {
            snprintf(what, sizeof what, "%u numbers are expected", l->count);
            ok = false;
        }
        for (size_t k = 0; ok && k < e->number_count; ++k) {
            if (e->numbers[k] < l->low || e->numbers[k] > l->high) {
                snprintf(what, sizeof what, "the numbers go from %d to %d", l->low, l->high);
                ok = false;
            }
        }
        if (!ok) {
            if (report != NULL) {
                report(context, l->id, e->line, what);
            }
            continue;
        }
        for (unsigned k = 0; k < l->count; ++k) {
            g_layout[i][k] = (uint16_t)e->numbers[k];
            same &= e->numbers[k] == l->original[k];
        }
        if (!same) {
            g_layout_set[i] = true;
            ++done->layouts;
        }
    }
}

bool v2_texts_install(const v2_lang_file *file, const uint8_t *image, size_t image_size,
                      uint8_t *memory, size_t memory_size, v2_text_report report, void *context,
                      v2_texts_report *done)
{
    size_t used = 0;

    v2_texts_reset();
    memset(done, 0, sizeof *done);
    if (file == NULL) {
        return true;
    }
    if (memory_size < (size_t)V2_TEXT_AREA + V2_TEXT_AREA_SIZE) {
        return false;
    }
    memset(memory + V2_TEXT_AREA, 0, V2_TEXT_AREA_SIZE);
    for (unsigned i = 0; i < V2_TEXT_COUNT; ++i) {
        const v2_text *t = &v2_texts[i];
        const v2_lang_entry *e = v2_lang_file_find(file, t->id);
        v2_text_bytes made;
        v2_text_bytes original;
        bool same;

        if (e == NULL || !v2_text_encode(t, e, &made, report, context)) {
            continue;
        }
        same = image != NULL &&
               v2_text_original(t, image, image_size, V2_TEXTS_PROGRAM_BASE, &original);
        if (same) {
            same = same_bytes(t, &made, &original);
            v2_text_bytes_free(&original);
        }
        if (same) {
            v2_text_bytes_free(&made);
            continue;
        }
        if (used + made.size > V2_TEXT_AREA_SIZE) {
            v2_text_bytes_free(&made);
            v2_texts_reset();
            return false;
        }
        {
            const uint32_t at = V2_TEXT_AREA + (uint32_t)used;

            memcpy(memory + at, made.data, made.size);
            g_at[i] = at;
            for (unsigned f = 0; f < V2_TEXT_FIELDS; ++f) {
                g_field_at[i][f] = at + (uint32_t)made.field_offset[f];
            }
            for (unsigned k = 0; k < made.line_count; ++k) {
                g_line_at[i][k] = at + (uint32_t)made.line_offset[k];
            }
            g_line_count[i] = made.line_count;
        }
        used += (made.size + 1u) & ~(size_t)1; /* the writer reads words: even addresses */
        ++done->replaced;
        v2_text_bytes_free(&made);
    }
    install_layouts(file, report, context, done);
    done->bytes = used;
    return true;
}
