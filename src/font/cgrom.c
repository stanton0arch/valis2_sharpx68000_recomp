/*
 * Character ROM image: ROM dump or 16-dot fonts built from BDF files.
 */
#include "font/cgrom.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "base/log.h"
#include "font/bdf.h"

#define LOG_TAG "font"

enum {
    HEADER_BYTES = 16384, /* enough for the properties of any usual BDF file */
    MAX_FILES = 256,
    HALF_GLYPHS = 256
};

/* ---------------------------------------------------------------------------------------------
 * Character codes and ROM layout
 */

unsigned v2_sjis_to_jis(unsigned sjis)
{
    const unsigned s1 = (sjis >> 8) & 0xFFu;
    const unsigned s2 = sjis & 0xFFu;
    unsigned row;
    unsigned cell;

    if (sjis > 0xFFFFu || !((s1 >= 0x81 && s1 <= 0x9F) || (s1 >= 0xE0 && s1 <= 0xEF))) {
        return 0;
    }
    if (s2 < 0x40 || s2 == 0x7F || s2 > 0xFC) {
        return 0;
    }
    row = (s1 >= 0xE0 ? s1 - 0xC1u : s1 - 0x81u) * 2u + 0x21u;
    if (s2 >= 0x9F) {
        ++row;
        cell = s2 - 0x9Fu + 0x21u;
    } else {
        cell = s2 - 0x40u + 0x21u;
        if (s2 > 0x7F) {
            --cell;
        }
    }
    return row << 8 | cell;
}

bool v2_cgrom_full16_index(unsigned jis, unsigned *index)
{
    const unsigned row = jis >> 8;
    const unsigned cell = jis & 0xFFu;

    if (cell < 0x21 || cell > 0x7E) {
        return false;
    }
    if (row >= 0x21 && row <= 0x28) {
        *index = (row - 0x21u) * 94u + (cell - 0x21u);
        return true;
    }
    if (row >= 0x30 && row <= 0x74) {
        *index = (row - 0x30u + 8u) * 94u + (cell - 0x21u);
        return true;
    }
    return false;
}

v2_font_location v2_cgrom_locate16(unsigned code)
{
    v2_font_location where;
    unsigned index = 0;

    code &= 0xFFFFu;
    if (code < 0x100) {
        where.offset = V2_CGROM_HALF16 + code * 16u;
        where.bytes_per_row = 1;
    } else {
        if (!v2_cgrom_full16_index(v2_sjis_to_jis(code), &index)) {
            index = 0; /* full-width space */
        }
        where.offset = V2_CGROM_FULL16 + index * 32u;
        where.bytes_per_row = 2;
    }
    where.rows = 16;
    return where;
}

/* ---------------------------------------------------------------------------------------------
 * Glyph placement
 */

typedef enum font_class {
    CLASS_NONE,
    CLASS_FULL16,       /* JIS X 0208, 16x16 */
    CLASS_HALF16_JIS,   /* JIS X 0201 (roman and katakana), 8x16 */
    CLASS_HALF16_LATIN, /* ISO 8859-1, ISO 10646 or ASCII, 8x16: ASCII part only */
    CLASS_COUNT
} font_class;

typedef struct place_context {
    uint8_t *image;
    font_class kind;
    uint8_t *full_filled; /* V2_CGROM_FULL16_GLYPHS flags */
    uint8_t *half_filled; /* HALF_GLYPHS flags */
    unsigned placed;
} place_context;

static bool starts_with(const char *text, const char *prefix)
{
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static bool contains_ignore_case(const char *text, const char *word)
{
    const size_t length = strlen(word);

    for (; *text != '\0'; ++text) {
        size_t i = 0;

        while (i < length && text[i] != '\0' &&
               tolower((unsigned char)text[i]) == tolower((unsigned char)word[i])) {
            ++i;
        }
        if (i == length) {
            return true;
        }
    }
    return false;
}

static font_class classify(const v2_bdf_font *f)
{
    const bool regular = !contains_ignore_case(f->weight, "bold") &&
                         (f->slant[0] == '\0' || strcmp(f->slant, "R") == 0);
    const bool dots16 = f->pixel_size == 16 || f->ascent + f->descent == 16;

    if (!regular || !dots16) {
        return CLASS_NONE;
    }
    if (starts_with(f->registry, "JISX0208") && f->box_width <= 16) {
        return CLASS_FULL16;
    }
    if (f->box_width > 8) {
        return CLASS_NONE;
    }
    if (starts_with(f->registry, "JISX0201")) {
        return CLASS_HALF16_JIS;
    }
    if ((starts_with(f->registry, "ISO8859") && strcmp(f->encoding, "1") == 0) ||
        starts_with(f->registry, "ISO10646") || starts_with(f->registry, "ASCII")) {
        return CLASS_HALF16_LATIN;
    }
    return CLASS_NONE;
}

/* A glyph drawn into a cell of 16 rows (cell_width dots, row_bytes bytes a row), cleared first. */
static void render_glyph(uint8_t *cell, unsigned cell_width, unsigned row_bytes,
                         const v2_bdf_font *font, const v2_bdf_glyph *g)
{
    int top;

    memset(cell, 0, 16u * row_bytes);
    /* Cell rows: the ascent above the baseline, the descent below it. */
    top = font->ascent - (g->y + g->height);
    for (int i = 0; i < g->height; ++i) {
        const int cy = top + i;

        if (cy < 0 || cy >= 16) {
            continue;
        }
        for (int j = 0; j < g->width; ++j) {
            const int cx = g->x + j;
            const unsigned bit = (g->bitmap[(size_t)i * g->row_bytes + (unsigned)j / 8u] >>
                                  (7u - (unsigned)j % 8u)) & 1u;

            if (bit && cx >= 0 && cx < (int)cell_width) {
                cell[(unsigned)cy * row_bytes + (unsigned)cx / 8u] |= (uint8_t)(0x80u >> (cx % 8));
            }
        }
    }
}

static void place_glyph(void *context, const v2_bdf_font *font, const v2_bdf_glyph *g)
{
    place_context *c = context;
    uint8_t *cell;
    unsigned cell_width;
    unsigned row_bytes;
    uint8_t *filled;

    if (c->kind == CLASS_FULL16) {
        unsigned index;

        if (g->encoding < 0 || g->encoding > 0xFFFF ||
            !v2_cgrom_full16_index((unsigned)g->encoding, &index)) {
            return;
        }
        filled = &c->full_filled[index];
        cell = c->image + V2_CGROM_FULL16 + index * 32u;
        cell_width = 16;
        row_bytes = 2;
    } else {
        if (g->encoding < 0 || g->encoding >= HALF_GLYPHS) {
            return;
        }
        if (c->kind == CLASS_HALF16_LATIN && (g->encoding < 0x20 || g->encoding > 0x7E)) {
            return;
        }
        filled = &c->half_filled[g->encoding];
        cell = c->image + V2_CGROM_HALF16 + (unsigned)g->encoding * 16u;
        cell_width = 8;
        row_bytes = 1;
    }
    if (*filled) {
        return;
    }
    *filled = 1;
    render_glyph(cell, cell_width, row_bytes, font, g);
    ++c->placed;
}

static unsigned place_font(uint8_t *image, const char *text, size_t size, font_class kind,
                           uint8_t *full_filled, uint8_t *half_filled)
{
    place_context c;
    v2_bdf_font font;

    c.image = image;
    c.kind = kind;
    c.full_filled = full_filled;
    c.half_filled = half_filled;
    c.placed = 0;
    if (!v2_bdf_parse(text, size, &font, place_glyph, &c)) {
        return 0;
    }
    return c.placed;
}

unsigned v2_cgrom_add_bdf(uint8_t *image, const char *text, size_t size)
{
    v2_bdf_font font;
    uint8_t *full = calloc(V2_CGROM_FULL16_GLYPHS, 1);
    uint8_t *half = calloc(HALF_GLYPHS, 1);
    unsigned placed = 0;

    if (full != NULL && half != NULL && v2_bdf_parse_header(text, size, &font)) {
        const font_class kind = classify(&font);

        if (kind != CLASS_NONE) {
            placed = place_font(image, text, size, kind, full, half);
        }
    }
    free(full);
    free(half);
    return placed;
}

/* ---------------------------------------------------------------------------------------------
 * ROM dump
 */

bool v2_cgrom_load_dump(uint8_t *image, const char *path, v2_cgrom_report *report)
{
    uint8_t *data = NULL;
    size_t size = 0;

    memset(report, 0, sizeof *report);
    if (!v2_fs_read_file(path, V2_CGROM_IMAGE_SIZE, &data, &size)) {
        return false;
    }
    if (size != V2_CGROM_IMAGE_SIZE) {
        V2_LOGW(LOG_TAG, "%s: %zu bytes, a character ROM dump has %u: ignored", path, size,
                (unsigned)V2_CGROM_IMAGE_SIZE);
        free(data);
        return false;
    }
    memcpy(image, data, size);
    free(data);
    report->dump = true;
    snprintf(report->source, sizeof report->source, "%s", path);
    report->full16 = V2_CGROM_FULL16_GLYPHS;
    report->half16 = HALF_GLYPHS;
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * Fonts of a directory
 */

typedef struct candidate {
    char name[128];
    font_class kind;
    int rank;
} candidate;

typedef struct listing {
    char names[MAX_FILES][128];
    size_t count;
} listing;

static bool collect_bdf(void *context, const char *name, bool is_dir)
{
    listing *l = context;
    const size_t length = strlen(name);

    if (!is_dir && length > 4 && length < sizeof l->names[0] && l->count < MAX_FILES &&
        tolower((unsigned char)name[length - 3]) == 'b' &&
        tolower((unsigned char)name[length - 2]) == 'd' &&
        tolower((unsigned char)name[length - 1]) == 'f' && name[length - 4] == '.') {
        memcpy(l->names[l->count++], name, length + 1);
    }
    return true;
}

/* Lower is better: the reference fonts of each kind first, then gothic designs. */
static int rank_font(const char *name, const v2_bdf_font *font, font_class kind)
{
    static const char *const preferred[CLASS_COUNT][2] = {
        {NULL, NULL},
        {"shnmk16.bdf", "jiskan16.bdf"},
        {"shnm8x16r.bdf", "8x16rk.bdf"},
        {"shnm8x16a.bdf", "8x16.bdf"},
    };

    for (int i = 0; i < 2; ++i) {
        const char *p = preferred[kind][i];

        if (p != NULL && strlen(p) == strlen(name) && contains_ignore_case(name, p)) {
            return i;
        }
    }
    return contains_ignore_case(font->family, "gothic") ? 10 : 20;
}

static bool read_header(const char *path, v2_bdf_font *font)
{
    FILE *f = v2_fs_open(path, "rb");
    char *buffer;
    size_t length;
    bool ok;

    if (f == NULL) {
        return false;
    }
    buffer = malloc(HEADER_BYTES);
    if (buffer == NULL) {
        fclose(f);
        return false;
    }
    length = fread(buffer, 1, HEADER_BYTES, f);
    fclose(f);
    ok = v2_bdf_parse_header(buffer, length, font);
    free(buffer);
    return ok;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

bool v2_cgrom_build_from_bdf_dir(uint8_t *image, const char *dir, v2_cgrom_report *report)
{
    listing *files = calloc(1, sizeof *files);
    candidate best[CLASS_COUNT];
    uint8_t *full = calloc(V2_CGROM_FULL16_GLYPHS, 1);
    uint8_t *half = calloc(HALF_GLYPHS, 1);
    size_t source_length = 0;
    bool ok = false;

    memset(report, 0, sizeof *report);
    memset(best, 0, sizeof best);
    if (files == NULL || full == NULL || half == NULL || !v2_fs_list_dir(dir, collect_bdf, files)) {
        goto done;
    }
    qsort(files->names, files->count, sizeof files->names[0], compare_names);
    for (size_t i = 0; i < files->count; ++i) {
        char path[V2_PATH_CAPACITY];
        v2_bdf_font font;
        font_class kind;
        int rank;

        if (!v2_path_join(path, sizeof path, dir, files->names[i]) || !read_header(path, &font)) {
            continue;
        }
        kind = classify(&font);
        if (kind == CLASS_NONE) {
            continue;
        }
        rank = rank_font(files->names[i], &font, kind);
        if (best[kind].kind == CLASS_NONE || rank < best[kind].rank) {
            snprintf(best[kind].name, sizeof best[kind].name, "%s", files->names[i]);
            best[kind].kind = kind;
            best[kind].rank = rank;
        }
    }
    for (int kind = CLASS_FULL16; kind < CLASS_COUNT; ++kind) {
        char path[V2_PATH_CAPACITY];
        uint8_t *data = NULL;
        size_t size = 0;
        unsigned placed;

        if (best[kind].kind == CLASS_NONE ||
            !v2_path_join(path, sizeof path, dir, best[kind].name) ||
            !v2_fs_read_file(path, 64u * 1024u * 1024u, &data, &size)) {
            continue;
        }
        placed = place_font(image, (const char *)data, size, (font_class)kind, full, half);
        free(data);
        V2_LOGD(LOG_TAG, "%s: %u glyphs placed", best[kind].name, placed);
        if (kind == CLASS_FULL16) {
            report->full16 += placed;
        } else {
            report->half16 += placed;
        }
        if (placed > 0 && source_length + strlen(best[kind].name) + 3 < sizeof report->source) {
            source_length += (size_t)snprintf(report->source + source_length,
                                              sizeof report->source - source_length, "%s%s",
                                              source_length > 0 ? ", " : "", best[kind].name);
        }
    }
    ok = report->full16 + report->half16 > 0;

done:
    free(files);
    free(full);
    free(half);
    return ok;
}

/* ---------------------------------------------------------------------------------------------
 * Characters with no code of their own
 */

typedef struct extra_context {
    uint8_t *image;
    const uint32_t *code_points;
    const uint8_t *half_codes;  /* half-width codes, or NULL */
    const uint16_t *full_codes; /* Shift-JIS codes, or NULL */
    size_t count;
    unsigned placed;
} extra_context;

/* An 8x16 glyph put in the middle of a 16x16 cell (dots 4 to 11), as the ROM's full-width letters. */
static void render_in_full_cell(uint8_t *cell, const v2_bdf_font *font, const v2_bdf_glyph *g)
{
    uint8_t half[16];

    render_glyph(half, 8, 1, font, g);
    for (unsigned row = 0; row < 16; ++row) {
        cell[2u * row] = (uint8_t)(half[row] >> 4);
        cell[2u * row + 1u] = (uint8_t)(half[row] << 4);
    }
}

static void place_extra(void *context, const v2_bdf_font *font, const v2_bdf_glyph *g)
{
    extra_context *c = context;

    for (size_t i = 0; i < c->count; ++i) {
        if (g->encoding < 0 || (uint32_t)g->encoding != c->code_points[i]) {
            continue;
        }
        if (c->half_codes != NULL) {
            render_glyph(c->image + V2_CGROM_HALF16 + (unsigned)c->half_codes[i] * 16u, 8, 1, font,
                         g);
            ++c->placed;
        } else {
            unsigned index;

            if (v2_cgrom_full16_index(v2_sjis_to_jis(c->full_codes[i]), &index)) {
                render_in_full_cell(c->image + V2_CGROM_FULL16 + index * 32u, font, g);
                ++c->placed;
            }
        }
    }
}

/* The glyphs of c->code_points placed from the best 8x16 Latin font of a directory. */
static unsigned add_extra(const char *dir, extra_context *c)
{
    listing *files = calloc(1, sizeof *files);
    candidate best;
    char path[V2_PATH_CAPACITY];
    uint8_t *data = NULL;
    size_t size = 0;
    v2_bdf_font font;
    const size_t count = c->count;

    memset(&best, 0, sizeof best);
    if (files == NULL || count == 0 || !v2_fs_list_dir(dir, collect_bdf, files)) {
        free(files);
        return 0;
    }
    qsort(files->names, files->count, sizeof files->names[0], compare_names);
    for (size_t i = 0; i < files->count; ++i) {
        int rank;

        if (!v2_path_join(path, sizeof path, dir, files->names[i]) || !read_header(path, &font) ||
            classify(&font) != CLASS_HALF16_LATIN) {
            continue;
        }
        rank = rank_font(files->names[i], &font, CLASS_HALF16_LATIN);
        if (best.kind == CLASS_NONE || rank < best.rank) {
            snprintf(best.name, sizeof best.name, "%s", files->names[i]);
            best.kind = CLASS_HALF16_LATIN;
            best.rank = rank;
        }
    }
    free(files);
    if (best.kind == CLASS_NONE || !v2_path_join(path, sizeof path, dir, best.name) ||
        !v2_fs_read_file(path, 64u * 1024u * 1024u, &data, &size)) {
        return 0;
    }
    v2_bdf_parse((const char *)data, size, &font, place_extra, c);
    free(data);
    return c->placed;
}

unsigned v2_cgrom_add_extra_half(uint8_t *image, const char *dir, const uint32_t *code_points,
                                 const uint8_t *codes, size_t count)
{
    extra_context c = {image, code_points, codes, NULL, count, 0};

    return add_extra(dir, &c);
}

unsigned v2_cgrom_add_extra_full(uint8_t *image, const char *dir, const uint32_t *code_points,
                                 const uint16_t *codes, size_t count)
{
    extra_context c = {image, code_points, NULL, codes, count, 0};

    return add_extra(dir, &c);
}