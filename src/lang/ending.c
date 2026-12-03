/*
 * The texts of the ending that a language replaces (see ending.h).
 */
#include "lang/ending.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "formats/human_exe.h"
#include "game/programs.h"
#include "lang/glyphs.h"
#include "lang/sjis.h"

enum { MAX_SUBTITLES = 200, LINES_A_PAGE = 4, END_WORD = 0xFFFF };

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
    b->data[b->size] = 0;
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

static void put_text(buffer *b, const char *s)
{
    put(b, s, strlen(s));
}

static void put_code_point(buffer *b, uint32_t cp)
{
    char utf8[4];

    put(b, utf8, v2_utf8_encode(cp, utf8));
}

static void say(v2_ending_report report, void *context, const v2_lang_entry *e, const char *what)
{
    if (report != NULL) {
        report(context, e->id, e->line, what);
    }
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(p[0] << 8 | p[1]);
}

/* ---------------------------------------------------------------------------------------------
 * Lines (the tools)
 */

typedef struct lines {
    char **items;
    size_t count, capacity;
    buffer current;
    bool failed;
} lines;

static void line_end(lines *l)
{
    char *copy;

    if (l->failed || l->current.failed) {
        l->failed = true;
        return;
    }
    if (l->count == l->capacity) {
        const size_t capacity = l->capacity != 0 ? l->capacity * 2 : 16;
        char **items = realloc(l->items, capacity * sizeof *items);

        if (items == NULL) {
            l->failed = true;
            return;
        }
        l->items = items;
        l->capacity = capacity;
    }
    copy = malloc(l->current.size + 1);
    if (copy == NULL) {
        l->failed = true;
        return;
    }
    if (l->current.size != 0) {
        memcpy(copy, l->current.data, l->current.size);
    }
    copy[l->current.size] = '\0';
    l->items[l->count++] = copy;
    l->current.size = 0;
}

static bool lines_done(lines *l, char ***out, size_t *count)
{
    free(l->current.data);
    if (l->failed) {
        for (size_t i = 0; i < l->count; ++i) {
            free(l->items[i]);
        }
        free(l->items);
        return false;
    }
    *out = l->items;
    *count = l->count;
    return true;
}

static void lines_drop(lines *l)
{
    l->failed = true;
}

bool v2_ending_subtitle_lines(const uint8_t *bytes, size_t size, char ***out, size_t *count)
{
    lines l = {0};

    for (size_t i = 0; i < size; ++i) {
        const uint8_t c = bytes[i];
        char code[24];

        if (c == 0) {
            break;
        }
        if (c == 0x0A) {
            line_end(&l);
        } else if (c < 0x0A) {
            if (i + 1 >= size) {
                lines_drop(&l);
                break;
            }
            snprintf(code, sizeof code, "{at %u %u}", c, bytes[i + 1]);
            put_text(&l.current, code);
            ++i;
        } else if (c == '{') {
            put_text(&l.current, "{{");
        } else if (c >= 0x20 && c < 0x7F) {
            put_byte(&l.current, c);
        } else {
            snprintf(code, sizeof code, "{%02X}", c);
            put_text(&l.current, code);
        }
    }
    line_end(&l);
    return lines_done(&l, out, count);
}

bool v2_ending_credits_lines(const uint8_t *words, size_t size, char ***out, size_t *count)
{
    lines l = {0};

    for (size_t i = 0; i + 1 < size; i += 2) {
        const uint16_t w = be16(words + i);
        uint32_t cp;

        if (w == END_WORD) {
            if (l.current.size != 0) {
                line_end(&l);
            }
            return lines_done(&l, out, count);
        }
        if (w == 0 || w == 0x0D0A) {
            line_end(&l);
            continue;
        }
        cp = v2_sjis_double_to_unicode(w);
        if (cp == 0) {
            lines_drop(&l);
            break;
        }
        put_code_point(&l.current, v2_half_width(cp));
    }
    lines_drop(&l);
    return lines_done(&l, out, count);
}

bool v2_ending_contest_lines(const uint8_t *bytes, size_t size, bool half_width, char ***out,
                             size_t *count)
{
    lines l = {0};

    if (half_width) {
        for (size_t i = 0; i < size && bytes[i] != 0; ++i) {
            if (bytes[i] == 0x0D && i + 1 < size && bytes[i + 1] == 0x0A) {
                line_end(&l);
                ++i;
            } else if (bytes[i] >= 0x20 && bytes[i] < 0x7F) {
                put_byte(&l.current, bytes[i]);
            } else {
                lines_drop(&l);
                break;
            }
        }
        line_end(&l);
        return lines_done(&l, out, count);
    }
    for (size_t i = 0; i + 1 < size; i += 2) {
        const uint16_t w = be16(bytes + i);
        uint32_t cp;

        if (w == V2_ENDING_TICKER_END) {
            line_end(&l);
            return lines_done(&l, out, count);
        }
        cp = v2_sjis_double_to_unicode(w);
        if (cp == 0) {
            lines_drop(&l);
            break;
        }
        put_code_point(&l.current, cp);
        /* Full-width lines are joined as they are: cut after the sentences, for reading. */
        if ((cp == 0x3002 || cp == 0xFF01) && i + 3 < size &&
            be16(bytes + i + 2) != V2_ENDING_TICKER_END) {
            line_end(&l);
        }
    }
    lines_drop(&l);
    return lines_done(&l, out, count);
}

/* ---------------------------------------------------------------------------------------------
 * Encoding
 */

static int hex_digit(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                  : -1;
}

/* A {...} code of a subtitle at p: its bytes; its length, 0 when it is none. */
static size_t subtitle_code(const char *p, size_t size, buffer *out)
{
    const char *end = memchr(p, '}', size);
    unsigned x = 0;
    unsigned y = 0;
    char tail;

    if (size >= 2 && p[1] == '{') {
        put_byte(out, '{');
        return 2;
    }
    if (end == NULL) {
        return 0;
    }
    if (sscanf(p, "{at %u %u%c", &x, &y, &tail) == 3 && tail == '}' && x >= 1 && x <= 9 &&
        y <= 255) {
        put_byte(out, (uint8_t)x);
        put_byte(out, (uint8_t)y);
        return (size_t)(end - p) + 1;
    }
    if (end - p == 3 && hex_digit(p[1]) >= 0 && hex_digit(p[2]) >= 0) {
        put_byte(out, (uint8_t)(hex_digit(p[1]) << 4 | hex_digit(p[2])));
        return 4;
    }
    return 0;
}

/* A subtitle: its lines joined by $0A, ended by 0. */
static void encode_subtitle(const v2_lang_entry *e, buffer *out, v2_ending_report report,
                            void *context)
{
    for (size_t k = 0; k < e->line_count; ++k) {
        const char *s = e->lines[k];
        const size_t n = strlen(s);
        size_t at = 0;

        if (k != 0) {
            put_byte(out, 0x0A);
        }
        while (at < n) {
            uint32_t cp;
            const size_t len = v2_utf8_decode(s + at, n - at, &cp);

            if (cp == '{') {
                const size_t code = subtitle_code(s + at, n - at, out);

                if (code != 0) {
                    at += code;
                    continue;
                }
                say(report, context, e, "an unknown {code}: written as it is");
            }
            at += len;
            if (cp >= 0x20 && cp < 0x7F) {
                put_byte(out, (uint8_t)cp);
            } else if (cp != V2_UNICODE_REPLACEMENT && v2_glyph_code(cp) != 0) {
                put_byte(out, v2_glyph_code(cp)); /* a code of its own (glyphs.h) */
            } else {
                say(report, context, e, "no code left for this character: '?' instead");
                put_byte(out, '?');
            }
        }
    }
    put_byte(out, 0);
}

/* Pairs of numbers from 0 to 65535; false (reported) when there are not. */
static bool number_pairs(const v2_lang_entry *e, uint16_t **out, size_t *pairs,
                         v2_ending_report report, void *context)
{
    *out = NULL;
    *pairs = 0;
    if (e->number_count == 0 || e->number_count % 2 != 0) {
        say(report, context, e, "pairs of numbers expected");
        return false;
    }
    *out = malloc(e->number_count * sizeof **out);
    if (*out == NULL) {
        return false;
    }
    for (size_t i = 0; i < e->number_count; ++i) {
        if (e->numbers[i] < 0 || e->numbers[i] > 0xFFFF) {
            say(report, context, e, "a number is not from 0 to 65535");
            free(*out);
            *out = NULL;
            return false;
        }
        (*out)[i] = (uint16_t)e->numbers[i];
    }
    *pairs = e->number_count / 2;
    return true;
}

static bool two_numbers(const v2_lang_entry *e, uint16_t out[2], v2_ending_report report,
                        void *context)
{
    if (e->number_count != 2 || e->numbers[0] < 0 || e->numbers[0] > 0xFFFF || e->numbers[1] < 0 ||
        e->numbers[1] > 0xFFFF) {
        say(report, context, e, "two numbers from 0 to 65535 expected");
        return false;
    }
    out[0] = (uint16_t)e->numbers[0];
    out[1] = (uint16_t)e->numbers[1];
    return true;
}

/* The cast: each line in full-width words ended by 0, pages of four lines, then $FFFF. */
static void encode_credits(const v2_lang_entry *e, buffer *out, v2_ending_report report,
                           void *context)
{
    size_t count = e->line_count;

    if (count % LINES_A_PAGE != 0) {
        say(report, context, e, "not a whole number of pages of four lines: empty lines added");
        count += LINES_A_PAGE - count % LINES_A_PAGE;
    }
    for (size_t k = 0; k < count; ++k) {
        const char *s = k < e->line_count ? e->lines[k] : "";
        const size_t n = strlen(s);
        size_t at = 0;

        while (at < n) {
            uint32_t cp;
            uint8_t bytes[2];

            at += v2_utf8_decode(s + at, n - at, &cp);
            if (v2_sjis_encode(v2_full_width(cp), bytes) != 2) {
                const uint16_t code = cp != V2_UNICODE_REPLACEMENT ? v2_glyph_full_code(cp) : 0;

                if (code != 0) {
                    bytes[0] = (uint8_t)(code >> 8); /* a code of its own (glyphs.h) */
                    bytes[1] = (uint8_t)code;
                } else {
                    say(report, context, e, "a character with no full-width form: '？' instead");
                    v2_sjis_encode(0xFF1F, bytes);
                }
            }
            put(out, bytes, 2);
        }
        put_word(out, 0);
    }
    put_word(out, END_WORD);
}

/* The ticker: ASCII (half-width) or full-width; *half_width tells which. */
static void encode_contest(const v2_lang_entry *e, buffer *out, bool *half_width,
                           v2_ending_report report, void *context)
{
    *half_width = false;
    for (size_t k = 0; k < e->line_count && !*half_width; ++k) {
        for (const char *s = e->lines[k]; *s != '\0'; ++s) {
            if ((unsigned char)*s >= 0x20 && (unsigned char)*s < 0x7F) {
                *half_width = true;
                break;
            }
        }
    }
    for (size_t k = 0; k < e->line_count; ++k) {
        const char *s = e->lines[k];
        const size_t n = strlen(s);
        size_t at = 0;

        if (k != 0 && *half_width) {
            put(out, "\r\n", 2);
        }
        while (at < n) {
            uint32_t cp;
            uint8_t bytes[2];

            at += v2_utf8_decode(s + at, n - at, &cp);
            if (*half_width) {
                if (cp >= 0x20 && cp < 0x7F) {
                    put_byte(out, (uint8_t)cp);
                } else if (cp != V2_UNICODE_REPLACEMENT && v2_glyph_code(cp) != 0) {
                    put_byte(out, v2_glyph_code(cp)); /* a code of its own (glyphs.h) */
                } else {
                    say(report, context, e, "no code left for this character: '?' instead");
                    put_byte(out, '?');
                }
            } else if (v2_sjis_encode(cp, bytes) == 2) {
                put(out, bytes, 2);
            } else {
                say(report, context, e, "a character with no full-width form: left out");
            }
        }
    }
    if (*half_width) {
        put_byte(out, 0);
    } else {
        put_word(out, V2_ENDING_TICKER_END);
    }
}

static const v2_lang_entry *entry(const v2_lang_file *f, const char *id)
{
    return f != NULL ? v2_lang_file_find(f, id) : NULL;
}

void v2_ending_data_free(v2_ending_data *d)
{
    free(d->subtitles);
    free(d->subtitle_at);
    free(d->voices);
    free(d->timing);
    free(d->credits);
    free(d->contest);
    memset(d, 0, sizeof *d);
}

bool v2_ending_encode(const v2_lang_file *file, v2_ending_data *out, v2_ending_report report,
                      void *context)
{
    buffer subtitles = {0};
    const v2_lang_entry *e;
    size_t *at = calloc(MAX_SUBTITLES, sizeof *at);
    size_t count = 0;

    memset(out, 0, sizeof *out);
    if (at == NULL) {
        return false;
    }
    for (; count < MAX_SUBTITLES; ++count) {
        char id[32];

        snprintf(id, sizeof id, "subtitle.%02u", (unsigned)count);
        if ((e = entry(file, id)) == NULL) {
            break;
        }
        at[count] = subtitles.size;
        encode_subtitle(e, &subtitles, report, context);
    }
    out->subtitles = subtitles.data;
    out->subtitles_size = subtitles.size;
    out->subtitle_count = count;
    out->subtitle_at = at;
    if (count != 0 && (e = entry(file, "voices")) != NULL &&
        number_pairs(e, &out->voices, &out->voice_count, report, context)) {
        for (size_t i = 0; i < out->voice_count; ++i) {
            if (out->voices[2 * i + 1] >= count) {
                say(report, context, e, "a subtitle that is not given: left out");
                out->voices[2 * i + 1] = 0;
            }
        }
    }
    if (count != 0 && (e = entry(file, "timing")) != NULL) {
        number_pairs(e, &out->timing, &out->timing_count, report, context);
    }
    {
        const v2_lang_entry *c = entry(file, "countdown");
        const v2_lang_entry *s = entry(file, "steps");

        out->have_timings = c != NULL && s != NULL &&
                            two_numbers(c, out->countdown, report, context) &&
                            two_numbers(s, out->steps, report, context);
    }
    if ((e = entry(file, "credits")) != NULL && e->line_count != 0) {
        buffer b = {0};

        encode_credits(e, &b, report, context);
        out->credits = b.data;
        out->credits_size = b.size;
        if (b.failed) {
            return false;
        }
    }
    if ((e = entry(file, "contest")) != NULL && e->line_count != 0) {
        buffer b = {0};

        encode_contest(e, &b, &out->contest_half_width, report, context);
        out->contest = b.data;
        out->contest_size = b.size;
        if (b.failed) {
            return false;
        }
    }
    return !subtitles.failed;
}

/* ---------------------------------------------------------------------------------------------
 * The texts in use
 */

static uint32_t g_subtitles, g_voices, g_timing, g_credits, g_contest;
static uint16_t g_countdown[2], g_steps[2];
static bool g_contest_half_width;

void v2_ending_reset(void)
{
    g_subtitles = g_voices = g_timing = g_credits = g_contest = 0;
    memset(g_countdown, 0, sizeof g_countdown);
    memset(g_steps, 0, sizeof g_steps);
    g_contest_half_width = false;
}

uint32_t v2_ending_subtitles(void)
{
    return g_subtitles;
}

uint32_t v2_ending_voices(void)
{
    return g_voices;
}

uint32_t v2_ending_timing(void)
{
    return g_timing;
}

uint16_t v2_ending_countdown(unsigned n)
{
    return n < 2 ? g_countdown[n] : 0;
}

uint16_t v2_ending_step(unsigned n)
{
    return n < 2 ? g_steps[n] : 0;
}

uint32_t v2_ending_credits(void)
{
    return g_credits;
}

uint32_t v2_ending_contest(void)
{
    return g_contest;
}

bool v2_ending_contest_half_width(void)
{
    return g_contest != 0 && g_contest_half_width;
}

/* The original cast and ticker from the overlay on the disks. */
static bool originals(const v2_disk_set *set, uint8_t **cast, size_t *cast_size, uint8_t **ticker,
                      size_t *ticker_size)
{
    const game_program *p = game_program_find("ENDING");
    uint8_t *file = NULL;
    size_t size = 0;
    char why[160];
    v2_exe_info info;
    const uint8_t *image;
    size_t image_size;
    size_t at;

    *cast = *ticker = NULL;
    if (p == NULL || !game_program_read(p, set, &file, &size, why, sizeof why)) {
        return false;
    }
    if (v2_exe_parse(file, size, &info) != V2_EXE_OK || V2_ENDING_CAST < info.base) {
        free(file);
        return false;
    }
    image = file + info.image_offset;
    image_size = info.text_size + info.data_size;
    for (at = V2_ENDING_CAST - info.base; at + 1 < image_size; at += 2) {
        if (be16(image + at) == END_WORD) {
            break;
        }
    }
    *cast_size = at + 2 - (V2_ENDING_CAST - info.base);
    for (at = V2_ENDING_TICKER - info.base; at + 1 < image_size; at += 2) {
        if (be16(image + at) == V2_ENDING_TICKER_END) {
            break;
        }
    }
    *ticker_size = at + 2 - (V2_ENDING_TICKER - info.base);
    *cast = malloc(*cast_size);
    *ticker = malloc(*ticker_size);
    if (*cast == NULL || *ticker == NULL) {
        free(*cast);
        free(*ticker);
        free(file);
        *cast = *ticker = NULL;
        return false;
    }
    memcpy(*cast, image + (V2_ENDING_CAST - info.base), *cast_size);
    memcpy(*ticker, image + (V2_ENDING_TICKER - info.base), *ticker_size);
    free(file);
    return true;
}

/* Bytes put in the area (even addresses); 0 when it is full. */
static uint32_t place(uint8_t *memory, size_t *used, const void *bytes, size_t n)
{
    const uint32_t at = V2_ENDING_AREA + (uint32_t)*used;

    if (*used + n > V2_ENDING_AREA_SIZE) {
        return 0;
    }
    memcpy(memory + at, bytes, n);
    *used += (n + 1u) & ~(size_t)1;
    return at;
}

static bool load(const char *dir, v2_lang_file *f, v2_ending_report report, void *context)
{
    char path[V2_PATH_CAPACITY];

    /* A problem of a line is reported with the file's path in place of an identifier. */
    return dir != NULL && v2_path_join(path, sizeof path, dir, "ending.txt") &&
           v2_lang_file_load(f, path, (v2_lang_report)report, context);
}

bool v2_ending_install(const char *dir, const char *subtitles_dir, const v2_disk_set *set,
                       uint8_t *memory, size_t memory_size, v2_ending_report report, void *context,
                       v2_ending_report_out *done)
{
    v2_lang_file texts = {0};
    v2_lang_file subtitles = {0};
    const bool have_texts = load(dir, &texts, report, context);
    const bool have_subtitles = load(subtitles_dir, &subtitles, report, context);
    v2_ending_data t = {0};
    v2_ending_data s = {0};
    uint8_t *cast = NULL;
    uint8_t *ticker = NULL;
    size_t cast_size = 0;
    size_t ticker_size = 0;
    size_t used = 0;
    bool ok = true;

    v2_ending_reset();
    memset(done, 0, sizeof *done);
    if (memory_size < (size_t)V2_ENDING_AREA + V2_ENDING_AREA_SIZE) {
        ok = false;
        goto finish;
    }
    memset(memory + V2_ENDING_AREA, 0, V2_ENDING_AREA_SIZE);
    if (have_subtitles && v2_ending_encode(&subtitles, &s, report, context) &&
        s.subtitle_count != 0 && s.voice_count != 0 && s.timing != NULL && s.have_timings) {
        buffer voices = {0};
        buffer timing = {0};

        for (size_t i = 0; i < s.voice_count; ++i) {
            put_word(&voices, (uint16_t)(0x300u + s.voices[2 * i]));
            put_word(&voices, (uint16_t)s.subtitle_at[s.voices[2 * i + 1]]);
        }
        put_word(&voices, END_WORD);
        put_word(&voices, END_WORD);
        for (size_t i = 0; i < 2 * s.timing_count; ++i) {
            put_word(&timing, s.timing[i]);
        }
        put_word(&timing, END_WORD);
        put_word(&timing, END_WORD);
        if (!voices.failed && !timing.failed) {
            g_subtitles = place(memory, &used, s.subtitles, s.subtitles_size);
            g_voices = place(memory, &used, voices.data, voices.size);
            g_timing = place(memory, &used, timing.data, timing.size);
            if (g_subtitles == 0 || g_voices == 0 || g_timing == 0) {
                g_subtitles = g_voices = g_timing = 0;
            } else {
                memcpy(g_countdown, s.countdown, sizeof g_countdown);
                memcpy(g_steps, s.steps, sizeof g_steps);
                done->subtitles = (unsigned)s.subtitle_count;
            }
        }
        free(voices.data);
        free(timing.data);
    }
    if (have_texts && v2_ending_encode(&texts, &t, report, context) &&
        (t.credits != NULL || t.contest != NULL)) {
        const bool have_originals = originals(set, &cast, &cast_size, &ticker, &ticker_size);

        if (t.credits != NULL && !(have_originals && cast_size == t.credits_size &&
                                   memcmp(cast, t.credits, cast_size) == 0)) {
            g_credits = place(memory, &used, t.credits, t.credits_size);
            done->credits = g_credits != 0;
        }
        if (t.contest != NULL &&
            !(have_originals && !t.contest_half_width && ticker_size == t.contest_size &&
              memcmp(ticker, t.contest, ticker_size) == 0)) {
            g_contest = place(memory, &used, t.contest, t.contest_size);
            g_contest_half_width = t.contest_half_width;
            done->contest = g_contest != 0;
        }
    }
    done->bytes = used;
finish:
    free(cast);
    free(ticker);
    v2_ending_data_free(&t);
    v2_ending_data_free(&s);
    v2_lang_file_free(&texts);
    v2_lang_file_free(&subtitles);
    return ok;
}
