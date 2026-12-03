/*
 * The scripts of the scenes that a language replaces whole (see scripts.h).
 */
#include "lang/scripts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "formats/human_exe.h"
#include "game/programs.h"
#include "lang/glyphs.h"
#include "lang/sjis.h"

const v2_script v2_scripts[V2_SCRIPT_COUNT] = {
    {"opening.txt",
     "the opening, run by GLANG (SAMPLE1.TXT of disk 1): its subtitles are MOJI lines",
     V2_SCRIPT_TEXT, 1, "SAMPLE1.TXT", 0, 0, 0x120000, 0x8000, true},
    {"cutscene_act1.txt", "the cutscene after act 1, run by VAL1 (ACT1.TXT of disk 3)",
     V2_SCRIPT_TEXT, 3, "ACT1.TXT", 0, 0, 0x128000, 0x8000, false},
    {"cutscene_act2.txt", "the cutscene after act 2, run by VAL1 (ACT2.TXT of disk 5)",
     V2_SCRIPT_TEXT, 5, "ACT2.TXT", 0, 0, 0x130000, 0x8000, false},
    {"visual_act3.txt", "the visual scene after act 3, played by the overlay ACT3",
     V2_SCRIPT_VISUAL, 3, "ACT3", 0x00878E, 3, 0x138000, 0x4000, false},
    {"visual_act4.txt", "the visual scene after act 4, played by the overlay ACT4",
     V2_SCRIPT_VISUAL, 3, "ACT4", 0x00881E, 4, 0x13C000, 0x4000, false},
    {"visual_act5.txt", "the visual scene after act 5, played by the overlay ACT5",
     V2_SCRIPT_VISUAL, 4, "ACT5", 0x0089EE, 5, 0x140000, 0x4000, false},
};

enum { TEXT_END = 0x1A, VISUAL_END = '!' };

/* ---------------------------------------------------------------------------------------------
 * Bytes and text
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
    if (b->size + n + 1 > b->capacity) {
        size_t capacity = b->capacity != 0 ? b->capacity * 2 : 256;
        uint8_t *data;

        while (capacity < b->size + n + 1) {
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
    b->data[b->size] = 0; /* text stays ended */
}

static void put_byte(buffer *b, uint8_t value)
{
    put(b, &value, 1);
}

static void put_text(buffer *b, const char *s)
{
    put(b, s, strlen(s));
}

static void put_code_point(buffer *b, uint32_t cp)
{
    char utf8[4];

    put(b, utf8, v2_utf8_encode(cp, utf8));
}

/* The Shift-JIS bytes of a code point as a script holds them (1 or 2), 0 when it has none. */
static size_t script_char(uint32_t cp, uint8_t out[2])
{
    if (cp >= 0xFF61 && cp <= 0xFF9F) {
        out[0] = (uint8_t)(cp - 0xFF61 + 0xA1);
        return 1;
    }
    return v2_sjis_encode(cp, out);
}

static void say(v2_script_report report, void *context, const v2_script *s, unsigned line,
                const char *what)
{
    if (report != NULL) {
        report(context, s->file, line, what);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Visual scripts: the letters of the players
 */

typedef struct letter {
    char name;
    uint8_t args;
} letter;

static const letter k_letters_all[] = {{'W', 1}, {'M', 1}, {'F', 0}, {'A', 0}, {'a', 0},
                                       {'B', 0}, {'C', 0}, {'P', 0}, {'Q', 0}, {'R', 0},
                                       {'S', 1}, {'X', 1}, {'@', 1}, {'*', 1}, {'!', 0}};
static const letter k_letters_3[] = {{'Z', 0}};
static const letter k_letters_4[] = {{'Y', 0}, {'Z', 0}, {'V', 0}, {'z', 3}, {'v', 1}};
static const letter k_letters_5[] = {{'b', 0}, {'c', 0}, {'Y', 0}, {'m', 1}, {'n', 1},
                                     {'y', 1}, {'Z', 0}, {'V', 0}, {'z', 3}, {'v', 1}};

/* True when byte is a letter of the act's player: *args the bytes that follow it. */
static bool visual_letter(unsigned act, uint8_t byte, unsigned *args)
{
    const letter *own = act == 3 ? k_letters_3 : act == 4 ? k_letters_4 : k_letters_5;
    const size_t own_count = act == 3   ? sizeof k_letters_3 / sizeof k_letters_3[0]
                             : act == 4 ? sizeof k_letters_4 / sizeof k_letters_4[0]
                                        : sizeof k_letters_5 / sizeof k_letters_5[0];

    for (size_t i = 0; i < sizeof k_letters_all / sizeof k_letters_all[0]; ++i) {
        if ((uint8_t)k_letters_all[i].name == byte) {
            *args = k_letters_all[i].args;
            return true;
        }
    }
    for (size_t i = 0; i < own_count; ++i) {
        if ((uint8_t)own[i].name == byte) {
            *args = own[i].args;
            return true;
        }
    }
    return false;
}

/* The size of a visual script (full-width dialogue) up to its '!', 0 when it has none. */
static size_t visual_size(unsigned act, const uint8_t *p, size_t size)
{
    size_t i = 0;

    while (i < size) {
        unsigned args;

        if (p[i] >= 0x80) {
            i += 2;
        } else if (visual_letter(act, p[i], &args)) {
            if (p[i] == VISUAL_END) {
                return i + 1;
            }
            i += 1u + args;
        } else {
            return 0;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------------
 * Encoding
 */

/* A text script: the file's lines in Shift-JIS, each ended by CR LF. */
static bool encode_text(const v2_script *s, const char *text, size_t size, buffer *out,
                        bool *half_width, v2_script_report report, void *context)
{
    size_t at = 0;
    unsigned line = 1;
    bool line_open = false;
    bool quoted = false;

    if (size >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) {
        at = 3;
    }
    while (at < size) {
        uint32_t cp;
        const size_t n = v2_utf8_decode(text + at, size - at, &cp);
        uint8_t bytes[2];
        size_t count;

        at += n;
        if (cp == '\r' || cp == '\n') {
            if (cp == '\r' && at < size && text[at] == '\n') {
                ++at;
            }
            put(out, "\r\n", 2);
            ++line;
            line_open = false;
            quoted = false;
            continue;
        }
        line_open = true;
        if (cp == '"') {
            quoted = !quoted;
        } else if (quoted && cp >= 0x20 && cp < 0x7F) {
            *half_width = true;
        }
        count = cp == V2_UNICODE_REPLACEMENT ? 0 : script_char(cp, bytes);
        if (count == 0 && quoted && cp != V2_UNICODE_REPLACEMENT &&
            (bytes[0] = v2_glyph_code(cp)) != 0) {
            count = 1; /* a character of the dialogue given a code of its own (glyphs.h) */
            *half_width = true;
        }
        if (count == 0) {
            char what[96];

            snprintf(what, sizeof what, "U+%04X has no character in the game's set: '?' instead",
                     (unsigned)cp);
            say(report, context, s, line, what);
            bytes[0] = '?';
            count = 1;
        }
        put(out, bytes, count);
    }
    if (line_open) {
        put(out, "\r\n", 2);
    }
    return !out->failed;
}

static int hex_digit(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                  : -1;
}

/*
 * A {...} code of a visual script's dialogue (at the brace): its bytes into
 * out; the length of the code, 0 when it is none.
 */
static size_t visual_code(const char *p, size_t size, buffer *out)
{
    const char *end = memchr(p, '}', size);
    size_t n;

    if (end == NULL) {
        return 0;
    }
    n = (size_t)(end - p) + 1;
    if (n == 3 && p[1] == ',') {
        put_byte(out, V2_VISUAL_COMMA);
        return n;
    }
    if (n >= 5 && p[1] == 'x' && p[2] == ' ') {
        unsigned value = 0;

        for (size_t i = 3; i + 1 < n; ++i) {
            if (p[i] < '0' || p[i] > '9' || value > 25) {
                return 0;
            }
            value = value * 10u + (unsigned)(p[i] - '0');
        }
        if (value > 255) {
            return 0;
        }
        put_byte(out, V2_VISUAL_COLUMN);
        put_byte(out, (uint8_t)value);
        return n;
    }
    if (n == 4 || n == 6) {
        for (size_t i = 1; i + 1 < n; i += 2) {
            const int high = hex_digit(p[i]);
            const int low = hex_digit(p[i + 1]);

            if (high < 0 || low < 0) {
                return 0;
            }
        }
        for (size_t i = 1; i + 1 < n; i += 2) {
            put_byte(out, (uint8_t)(hex_digit(p[i]) << 4 | hex_digit(p[i + 1])));
        }
        return n;
    }
    return 0;
}

/* The dialogue of a quoted line (after its opening quote); false when it is not closed. */
static bool visual_dialogue(const v2_script *s, const char *p, size_t size, unsigned line,
                            buffer *out, bool *half, bool *full, v2_script_report report,
                            void *context)
{
    size_t at = 0;

    while (at < size) {
        uint32_t cp;
        size_t n = v2_utf8_decode(p + at, size - at, &cp);

        if (cp == '"') {
            at += n;
            while (at < size && (p[at] == ' ' || p[at] == '\t')) {
                ++at;
            }
            if (at < size && p[at] != '#') {
                say(report, context, s, line, "text after the closing quote left out");
            }
            return true;
        }
        if (cp == '\\' && at + 1 < size) {
            const char next = p[at + 1];

            if (next == 'n') {
                put_byte(out, V2_VISUAL_NEW_LINE);
                *half = true;
                at += 2;
                continue;
            }
            if (next == '"' || next == '\\' || next == '{') {
                put_byte(out, (uint8_t)(next | 0x80));
                *half = true;
                at += 2;
                continue;
            }
        }
        if (cp == '{') {
            const size_t code = visual_code(p + at, size - at, out);

            if (code != 0) {
                at += code;
                continue;
            }
            say(report, context, s, line, "an unknown {code}: written as it is");
        }
        at += n;
        if (cp >= 0x20 && cp < 0x7F) {
            put_byte(out, (uint8_t)(cp | 0x80));
            *half = true;
        } else {
            uint8_t bytes[2];
            const size_t count = cp == V2_UNICODE_REPLACEMENT ? 0 : v2_sjis_encode(cp, bytes);
            const uint8_t own = count != 2 && cp != V2_UNICODE_REPLACEMENT ? v2_glyph_code(cp) : 0;

            if (own != 0) {
                put_byte(out, (uint8_t)(own | 0x80)); /* a code of its own (glyphs.h) */
                *half = true;
                continue;
            }
            if (count != 2) {
                char what[96];

                snprintf(what, sizeof what,
                         "U+%04X has no full-width character in the game's set: left out",
                         (unsigned)cp);
                say(report, context, s, line, what);
                continue;
            }
            put(out, bytes, 2);
            *full = true;
        }
    }
    say(report, context, s, line, "a quoted line not closed");
    return false;
}

/* A command line of a visual script: its letter and its arguments. */
static void visual_command(const v2_script *s, const char *p, size_t size, unsigned line,
                           buffer *out, bool *ended, v2_script_report report, void *context)
{
    unsigned args;
    unsigned given = 0;
    size_t at = 1;

    if (!visual_letter(s->act, (uint8_t)p[0], &args) || (size > 1 && p[1] != ' ')) {
        say(report, context, s, line, "not a command of this scene: left out");
        return;
    }
    put_byte(out, (uint8_t)p[0]);
    for (;;) {
        unsigned value = 0;
        size_t digits = 0;

        while (at < size && p[at] == ' ') {
            ++at;
        }
        if (at >= size || p[at] == '#') {
            break;
        }
        while (at < size && p[at] >= '0' && p[at] <= '9' && digits < 4) {
            value = value * 10u + (unsigned)(p[at++] - '0');
            ++digits;
        }
        if (digits == 0 || value > 255 || (at < size && p[at] != ' ')) {
            say(report, context, s, line, "an argument is not a number from 0 to 255");
            break;
        }
        if (given < args) {
            put_byte(out, (uint8_t)value);
        }
        ++given;
    }
    if (given != args) {
        char what[80];

        snprintf(what, sizeof what, "'%c' takes %u argument%s", p[0], args, args == 1 ? "" : "s");
        say(report, context, s, line, what);
        for (; given < args; ++given) {
            put_byte(out, 0);
        }
    }
    if (p[0] == VISUAL_END) {
        *ended = true;
    }
}

static bool encode_visual(const v2_script *s, const char *text, size_t size, buffer *out,
                          bool *half_width, v2_script_report report, void *context)
{
    size_t at = 0;
    unsigned line = 0;
    bool half = false;
    bool full = false;
    bool ended = false;

    if (size >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0) {
        at = 3;
    }
    while (at < size) {
        const char *start = text + at;
        const char *end = memchr(start, '\n', size - at);
        size_t n = end != NULL ? (size_t)(end - start) : size - at;

        at += n + (end != NULL ? 1 : 0);
        ++line;
        if (n > 0 && start[n - 1] == '\r') {
            --n;
        }
        while (n > 0 && (*start == ' ' || *start == '\t')) {
            ++start;
            --n;
        }
        while (n > 0 && (start[n - 1] == ' ' || start[n - 1] == '\t')) {
            --n;
        }
        if (n == 0 || *start == '#') {
            continue;
        }
        if (ended) {
            say(report, context, s, line, "after the end of the script ('!'): left out");
            break;
        }
        if (*start == '"') {
            visual_dialogue(s, start + 1, n - 1, line, out, &half, &full, report, context);
        } else {
            visual_command(s, start, n, line, out, &ended, report, context);
        }
    }
    if (!ended) {
        say(report, context, s, line, "the script does not end with '!': one added");
        put_byte(out, VISUAL_END);
    }
    if (half && full) {
        say(report, context, s, 0,
            "half-width and full-width dialogue mixed: the full-width characters cannot be "
            "drawn half-width");
    }
    *half_width = half;
    return !out->failed;
}

bool v2_script_encode(const v2_script *s, const char *text, size_t size, uint8_t **out,
                      size_t *size_out, bool *half_width, v2_script_report report, void *context)
{
    buffer b = {0};
    bool ok;

    *out = NULL;
    *size_out = 0;
    *half_width = false;
    ok = s->kind == V2_SCRIPT_TEXT ? encode_text(s, text, size, &b, half_width, report, context)
                                   : encode_visual(s, text, size, &b, half_width, report, context);
    if (!ok) {
        free(b.data);
        return false;
    }
    if (b.data == NULL) {
        b.data = malloc(1);
        if (b.data == NULL) {
            return false;
        }
    }
    *out = b.data;
    *size_out = b.size;
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Decoding
 */

static bool decode_text(const uint8_t *p, size_t size, buffer *out, char *why, size_t why_capacity)
{
    size_t at = 0;

    while (at < size) {
        uint32_t cp;
        size_t n;

        if (p[at] == '\r' && at + 1 < size && p[at + 1] == '\n') {
            put_byte(out, '\n');
            at += 2;
            continue;
        }
        if (p[at] == '\r' || p[at] == '\n') {
            snprintf(why, why_capacity, "a line break other than CR LF at byte %zu", at);
            return false;
        }
        n = v2_sjis_decode(p + at, size - at, &cp);
        if (cp == V2_UNICODE_REPLACEMENT) {
            snprintf(why, why_capacity, "byte %zu ($%02X) is no character of the game's set", at,
                     p[at]);
            return false;
        }
        put_code_point(out, cp);
        at += n;
    }
    if (size >= 2 && !(p[size - 2] == '\r' && p[size - 1] == '\n')) {
        snprintf(why, why_capacity, "the last line has no CR LF");
        return false;
    }
    return true;
}

static bool decode_visual(const v2_script *s, const uint8_t *p, size_t size, bool half_width,
                          buffer *out, char *why, size_t why_capacity)
{
    size_t at = 0;
    bool in_text = false;
    unsigned run = 0; /* characters on the current quoted line */

    while (at < size) {
        const uint8_t b = p[at];
        unsigned args;

        if (b < 0x80) {
            char line[40];
            int n;

            if (!visual_letter(s->act, b, &args) || at + args >= size + (b == VISUAL_END)) {
                snprintf(why, why_capacity, "byte %zu ($%02X) is no command of this scene", at, b);
                return false;
            }
            if (in_text) {
                put_text(out, "\"\n");
                in_text = false;
            }
            n = snprintf(line, sizeof line, "%c", (char)b);
            for (unsigned i = 0; i < args; ++i) {
                n += snprintf(line + n, sizeof line - (size_t)n, " %u", p[at + 1 + i]);
            }
            put_text(out, line);
            put_byte(out, '\n');
            at += 1u + args;
            if (b == VISUAL_END) {
                break;
            }
            continue;
        }
        if (!in_text) {
            put_byte(out, '"');
            in_text = true;
            run = 0;
        }
        if (half_width) {
            const uint8_t c = (uint8_t)(b & 0x7F);
            char code[16];
            bool line_end = false;

            if (b == V2_VISUAL_NEW_LINE) {
                put_text(out, "\\n");
                line_end = true;
            } else if (c == '%') {
                put_byte(out, '%'); /* the window cleared: a new line of the file too */
                line_end = true;
            } else if (b == V2_VISUAL_COMMA) {
                put_text(out, "{,}");
            } else if (b == V2_VISUAL_COLUMN && at + 1 < size) {
                snprintf(code, sizeof code, "{x %u}", p[at + 1]);
                put_text(out, code);
                ++at;
            } else if (c == '"' || c == '\\' || c == '{') {
                put_byte(out, '\\');
                put_byte(out, c);
            } else if (c >= 0x20 && c < 0x7F) {
                put_byte(out, c);
            } else {
                snprintf(code, sizeof code, "{%02X}", b);
                put_text(out, code);
            }
            ++at;
            if (line_end) {
                put_text(out, "\"\n");
                in_text = false;
            }
            continue;
        }
        if (at + 1 >= size) {
            snprintf(why, why_capacity, "the script ends inside a character");
            return false;
        }
        {
            const uint16_t code = (uint16_t)(b << 8 | p[at + 1]);
            const uint32_t cp = v2_sjis_double_to_unicode(code);

            if (cp == 0 || (cp >= 0x20 && cp < 0x7F)) {
                char escape[16];

                snprintf(escape, sizeof escape, "{%04X}", code);
                put_text(out, escape);
            } else {
                put_code_point(out, cp);
            }
            at += 2;
            ++run;
            /* A long string of dialogue cut after its sentences, for reading. */
            if ((cp == 0x3002 || cp == 0xFF01 || cp == 0xFF1F || run >= 40) && at < size &&
                p[at] >= 0x80) {
                put_text(out, "\"\n\"");
                run = 0;
            }
        }
    }
    if (in_text) {
        put_text(out, "\"\n");
    }
    if (at != size) {
        snprintf(why, why_capacity, "bytes after the end of the script ('!')");
        return false;
    }
    return true;
}

bool v2_script_decode(const v2_script *s, const uint8_t *bytes, size_t size, bool half_width,
                      char **text, char *why, size_t why_capacity)
{
    buffer b = {0};
    bool ok;

    *text = NULL;
    why[0] = '\0';
    put_text(&b, "");
    ok = s->kind == V2_SCRIPT_TEXT
             ? decode_text(bytes, size, &b, why, why_capacity)
             : decode_visual(s, bytes, size, half_width, &b, why, why_capacity);
    if (!ok || b.failed) {
        if (b.failed) {
            snprintf(why, why_capacity, "out of memory");
        }
        free(b.data);
        return false;
    }
    /* Read back: the bytes must come again exactly. */
    {
        uint8_t *again = NULL;
        size_t again_size = 0;
        bool again_half = false;
        bool same;

        if (!v2_script_encode(s, (const char *)b.data, b.size, &again, &again_size, &again_half,
                              NULL, NULL)) {
            snprintf(why, why_capacity, "out of memory");
            free(b.data);
            return false;
        }
        same = again_size == size && memcmp(again, bytes, size) == 0;
        free(again);
        if (!same) {
            snprintf(why, why_capacity, "the text written does not give the script back");
            free(b.data);
            return false;
        }
    }
    *text = (char *)b.data;
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * The originals
 */

bool v2_script_original(const v2_script *s, const v2_disk_set *set, uint8_t **bytes, size_t *size,
                        char *why, size_t why_capacity)
{
    uint8_t *file = NULL;
    size_t file_size = 0;

    *bytes = NULL;
    *size = 0;
    if (s->kind == V2_SCRIPT_TEXT) {
        const char *reason = NULL;
        const uint8_t *end;

        if (!v2_disk_set_read(set, s->disk, s->original, &file, &file_size, &reason)) {
            snprintf(why, why_capacity, "disk %u, %s: %s", s->disk, s->original,
                     reason != NULL ? reason : "?");
            return false;
        }
        end = memchr(file, TEXT_END, file_size);
        *bytes = file;
        *size = end != NULL ? (size_t)(end - file) : file_size;
        return true;
    }
    {
        const game_program *p = game_program_find(s->original);
        v2_exe_info info;
        uint32_t address;
        size_t offset;
        size_t length;
        uint8_t *script;

        if (p == NULL || !game_program_read(p, set, &file, &file_size, why, why_capacity)) {
            if (p == NULL) {
                snprintf(why, why_capacity, "no program %s", s->original);
            }
            return false;
        }
        if (v2_exe_parse(file, file_size, &info) != V2_EXE_OK || s->pointer < info.base ||
            s->pointer + 4u > info.base + info.text_size + info.data_size) {
            snprintf(why, why_capacity, "%s is not the program of the original game", p->path);
            free(file);
            return false;
        }
        offset = info.image_offset + (s->pointer - info.base);
        address = (uint32_t)file[offset] << 24 | (uint32_t)file[offset + 1] << 16 |
                  (uint32_t)file[offset + 2] << 8 | file[offset + 3];
        if (address < info.base || address >= info.base + info.text_size + info.data_size) {
            snprintf(why, why_capacity, "%s: no script at $%06X", p->path, (unsigned)address);
            free(file);
            return false;
        }
        offset = info.image_offset + (address - info.base);
        length = visual_size(s->act, file + offset,
                             info.text_size + info.data_size - (address - info.base));
        if (length == 0 || (script = malloc(length)) == NULL) {
            snprintf(why, why_capacity, "%s: the script at $%06X has no end", p->path,
                     (unsigned)address);
            free(file);
            return false;
        }
        memcpy(script, file + offset, length);
        free(file);
        *bytes = script;
        *size = length;
        return true;
    }
}

/* ---------------------------------------------------------------------------------------------
 * The scripts in use
 */

static uint32_t g_at[V2_SCRIPT_COUNT];
static bool g_half_width[V2_SCRIPT_COUNT];

void v2_scripts_reset(void)
{
    memset(g_at, 0, sizeof g_at);
    memset(g_half_width, 0, sizeof g_half_width);
}

uint32_t v2_script_at(v2_script_id id)
{
    return (unsigned)id < V2_SCRIPT_COUNT ? g_at[id] : 0;
}

bool v2_script_half_width(v2_script_id id)
{
    return (unsigned)id < V2_SCRIPT_COUNT && g_at[id] != 0 && g_half_width[id];
}

bool v2_scripts_install_text(v2_script_id id, const char *text, uint8_t *memory,
                             size_t memory_size)
{
    const v2_script *s;
    uint8_t *made = NULL;
    size_t made_size = 0;
    bool half = false;

    if ((unsigned)id >= V2_SCRIPT_COUNT || text == NULL ||
        memory_size < (size_t)V2_SCRIPT_AREA + V2_SCRIPT_AREA_SIZE) {
        return false;
    }
    s = &v2_scripts[id];
    if (!v2_script_encode(s, text, strlen(text), &made, &made_size, &half, NULL, NULL)) {
        return false;
    }
    if (made_size + 1 > s->capacity) {
        free(made);
        return false;
    }
    memset(memory + s->address, 0, s->capacity);
    memcpy(memory + s->address, made, made_size);
    if (s->kind == V2_SCRIPT_TEXT) {
        memory[s->address + made_size] = TEXT_END;
    }
    free(made);
    g_at[id] = s->address;
    g_half_width[id] = half;
    return true;
}

bool v2_scripts_install(const char *dir, const char *subtitles_dir, const v2_disk_set *set,
                        uint8_t *memory, size_t memory_size, v2_script_report report, void *context,
                        v2_scripts_report *done)
{
    v2_scripts_reset();
    memset(done, 0, sizeof *done);
    if (memory_size < (size_t)V2_SCRIPT_AREA + V2_SCRIPT_AREA_SIZE) {
        return false;
    }
    for (unsigned i = 0; i < V2_SCRIPT_COUNT; ++i) {
        const v2_script *s = &v2_scripts[i];
        const char *from = s->subtitles ? subtitles_dir : dir;
        char path[V2_PATH_CAPACITY];
        uint8_t *text = NULL;
        size_t text_size = 0;
        uint8_t *made = NULL;
        size_t made_size = 0;
        bool half = false;
        uint8_t *original = NULL;
        size_t original_size = 0;
        char why[160];
        bool same;

        if (from == NULL || !v2_path_join(path, sizeof path, from, s->file) ||
            !v2_fs_read_file(path, 4u * 1024u * 1024u, &text, &text_size)) {
            continue;
        }
        if (!v2_script_encode(s, (const char *)text, text_size, &made, &made_size, &half, report,
                              context)) {
            free(text);
            continue;
        }
        free(text);
        if (!v2_script_original(s, set, &original, &original_size, why, sizeof why)) {
            say(report, context, s, 0, why);
            same = false;
        } else {
            same = original_size == made_size && memcmp(original, made, made_size) == 0;
        }
        free(original);
        if (same) {
            ++done->same;
            free(made);
            continue;
        }
        if (made_size + 1 > s->capacity) {
            char what[96];

            snprintf(what, sizeof what, "%zu bytes, more than the %u the game has room for",
                     made_size, (unsigned)s->capacity - 1u);
            say(report, context, s, 0, what);
            free(made);
            continue;
        }
        memset(memory + s->address, 0, s->capacity);
        memcpy(memory + s->address, made, made_size);
        if (s->kind == V2_SCRIPT_TEXT) {
            memory[s->address + made_size] = TEXT_END;
        }
        free(made);
        g_at[i] = s->address;
        g_half_width[i] = half;
        ++done->replaced;
        done->bytes += made_size;
        if (strlen(done->names) + strlen(s->file) + 2 < sizeof done->names) {
            if (done->names[0] != '\0') {
                strcat(done->names, " ");
            }
            strcat(done->names, s->file);
        }
    }
    return true;
}
