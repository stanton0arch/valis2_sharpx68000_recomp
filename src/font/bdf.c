/*
 * BDF font reader.
 */
#include "font/bdf.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

enum { LINE_CAPACITY = 512 };

typedef struct reader {
    const char *p;
    const char *end;
    char line[LINE_CAPACITY];
} reader;

/* Next line, NUL-terminated in r->line (truncated if too long); false at the end. */
static bool next_line(reader *r)
{
    size_t length = 0;

    if (r->p >= r->end) {
        return false;
    }
    while (r->p < r->end && *r->p != '\n') {
        if (*r->p != '\r' && length + 1 < LINE_CAPACITY) {
            r->line[length++] = *r->p;
        }
        ++r->p;
    }
    if (r->p < r->end) {
        ++r->p; /* the newline */
    }
    r->line[length] = '\0';
    return true;
}

/* If line starts with the keyword (followed by a blank or the end), returns the rest; else NULL. */
static const char *keyword(const char *line, const char *word)
{
    const size_t length = strlen(word);

    if (strncmp(line, word, length) != 0 || (line[length] != '\0' && line[length] != ' ' &&
                                             line[length] != '\t')) {
        return NULL;
    }
    line += length;
    while (*line == ' ' || *line == '\t') {
        ++line;
    }
    return line;
}

/* Property value without its quotes. */
static void copy_value(char *out, size_t capacity, const char *value, bool upper)
{
    size_t length = 0;

    if (*value == '"') {
        ++value;
    }
    while (*value != '\0' && *value != '"' && length + 1 < capacity) {
        out[length++] = upper ? (char)toupper((unsigned char)*value) : *value;
        ++value;
    }
    out[length] = '\0';
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* Handles a header line; returns true when the line was a header keyword. */
static bool header_line(const char *line, v2_bdf_font *font, bool *have_pixel_size,
                        bool *have_ascent, bool *have_descent)
{
    const char *rest;

    if ((rest = keyword(line, "FONTBOUNDINGBOX")) != NULL) {
        char *end = NULL;

        font->box_width = (int)strtol(rest, &end, 10);
        font->box_height = (int)strtol(end, &end, 10);
        font->box_x = (int)strtol(end, &end, 10);
        font->box_y = (int)strtol(end, &end, 10);
    } else if ((rest = keyword(line, "CHARSET_REGISTRY")) != NULL) {
        copy_value(font->registry, sizeof font->registry, rest, true);
    } else if ((rest = keyword(line, "CHARSET_ENCODING")) != NULL) {
        copy_value(font->encoding, sizeof font->encoding, rest, true);
    } else if ((rest = keyword(line, "FAMILY_NAME")) != NULL) {
        copy_value(font->family, sizeof font->family, rest, false);
    } else if ((rest = keyword(line, "WEIGHT_NAME")) != NULL) {
        copy_value(font->weight, sizeof font->weight, rest, false);
    } else if ((rest = keyword(line, "SLANT")) != NULL) {
        copy_value(font->slant, sizeof font->slant, rest, true);
    } else if ((rest = keyword(line, "PIXEL_SIZE")) != NULL) {
        font->pixel_size = (int)strtol(rest, NULL, 10);
        *have_pixel_size = true;
    } else if ((rest = keyword(line, "FONT_ASCENT")) != NULL) {
        font->ascent = (int)strtol(rest, NULL, 10);
        *have_ascent = true;
    } else if ((rest = keyword(line, "FONT_DESCENT")) != NULL) {
        font->descent = (int)strtol(rest, NULL, 10);
        *have_descent = true;
    } else if ((rest = keyword(line, "CHARS")) != NULL) {
        font->glyphs = (unsigned)strtoul(rest, NULL, 10);
    } else {
        return false;
    }
    return true;
}

static void finish_header(v2_bdf_font *font, bool have_pixel_size, bool have_ascent,
                          bool have_descent)
{
    if (!have_ascent) {
        font->ascent = font->box_height + font->box_y;
    }
    if (!have_descent) {
        font->descent = -font->box_y;
    }
    if (!have_pixel_size) {
        font->pixel_size = font->box_height;
    }
}

bool v2_bdf_parse_header(const char *text, size_t size, v2_bdf_font *font)
{
    reader *r = malloc(sizeof *r);
    bool have_pixel_size = false;
    bool have_ascent = false;
    bool have_descent = false;
    bool started = false;

    memset(font, 0, sizeof *font);
    if (r == NULL) {
        return false;
    }
    r->p = text;
    r->end = text + size;
    while (next_line(r)) {
        if (!started) {
            if (keyword(r->line, "STARTFONT") == NULL) {
                free(r);
                return false;
            }
            started = true;
            continue;
        }
        if (keyword(r->line, "STARTCHAR") != NULL || keyword(r->line, "ENDFONT") != NULL) {
            break;
        }
        header_line(r->line, font, &have_pixel_size, &have_ascent, &have_descent);
    }
    free(r);
    finish_header(font, have_pixel_size, have_ascent, have_descent);
    return started;
}

bool v2_bdf_parse(const char *text, size_t size, v2_bdf_font *font, v2_bdf_visitor visit,
                  void *context)
{
    reader *r = malloc(sizeof *r);
    uint8_t bitmap[V2_BDF_MAX_GLYPH * (V2_BDF_MAX_GLYPH / 8)];
    v2_bdf_glyph glyph;
    bool have_pixel_size = false;
    bool have_ascent = false;
    bool have_descent = false;
    bool started = false;
    bool in_header = true;
    bool in_char = false;
    bool in_bitmap = false;
    int row = 0;

    memset(font, 0, sizeof *font);
    memset(&glyph, 0, sizeof glyph);
    if (r == NULL) {
        return false;
    }
    r->p = text;
    r->end = text + size;
    while (next_line(r)) {
        const char *rest;

        if (!started) {
            if (keyword(r->line, "STARTFONT") == NULL) {
                free(r);
                return false;
            }
            started = true;
            continue;
        }
        if (in_bitmap) {
            if (keyword(r->line, "ENDCHAR") != NULL) {
                if (row == glyph.height && glyph.encoding >= 0) {
                    visit(context, font, &glyph);
                }
                in_bitmap = false;
                in_char = false;
                continue;
            }
            if (row < glyph.height) {
                uint8_t *out = bitmap + (size_t)row * glyph.row_bytes;

                for (unsigned b = 0; b < glyph.row_bytes; ++b) {
                    const int hi = hex_digit(r->line[2 * b]);
                    const int lo = hi < 0 ? -1 : hex_digit(r->line[2 * b + 1]);

                    out[b] = (hi < 0 || lo < 0) ? 0 : (uint8_t)(hi << 4 | lo);
                    if (hi < 0 || lo < 0) {
                        break;
                    }
                }
                ++row;
            }
            continue;
        }
        if (in_header) {
            if (keyword(r->line, "STARTCHAR") == NULL) {
                header_line(r->line, font, &have_pixel_size, &have_ascent, &have_descent);
                continue;
            }
            in_header = false;
            finish_header(font, have_pixel_size, have_ascent, have_descent);
        }
        if (keyword(r->line, "STARTCHAR") != NULL) {
            in_char = true;
            glyph.encoding = -1;
            glyph.width = font->box_width;
            glyph.height = font->box_height;
            glyph.x = font->box_x;
            glyph.y = font->box_y;
            continue;
        }
        if (!in_char) {
            continue;
        }
        if ((rest = keyword(r->line, "ENCODING")) != NULL) {
            glyph.encoding = strtol(rest, NULL, 10);
        } else if ((rest = keyword(r->line, "BBX")) != NULL) {
            char *end = NULL;

            glyph.width = (int)strtol(rest, &end, 10);
            glyph.height = (int)strtol(end, &end, 10);
            glyph.x = (int)strtol(end, &end, 10);
            glyph.y = (int)strtol(end, &end, 10);
        } else if (keyword(r->line, "BITMAP") != NULL) {
            if (glyph.width <= 0 || glyph.height <= 0 || glyph.width > V2_BDF_MAX_GLYPH ||
                glyph.height > V2_BDF_MAX_GLYPH) {
                glyph.encoding = -1; /* skipped, but its rows are read */
                glyph.height = glyph.height > V2_BDF_MAX_GLYPH ? 0 : glyph.height;
            }
            glyph.row_bytes = (unsigned)(glyph.width + 7) / 8;
            if (glyph.row_bytes > V2_BDF_MAX_GLYPH / 8) {
                glyph.row_bytes = V2_BDF_MAX_GLYPH / 8;
            }
            glyph.bitmap = bitmap;
            memset(bitmap, 0, sizeof bitmap);
            row = 0;
            in_bitmap = true;
        } else if (keyword(r->line, "ENDCHAR") != NULL) {
            in_char = false;
        }
    }
    if (in_header) {
        finish_header(font, have_pixel_size, have_ascent, have_descent);
    }
    free(r);
    return started;
}
