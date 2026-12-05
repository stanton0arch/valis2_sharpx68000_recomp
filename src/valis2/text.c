/*
 * The display services of the cutscenes: text (see display.h).
 *
 * The writer draws a text, a string of 2-byte Shift-JIS characters ended by
 * $8159, at a cursor counted in characters: at the cursor as it is, or in
 * the current window (from the window's own cursor, kept in the window
 * after the text), where CR LF ($0D0A) and the window's right edge start a
 * new line and the bottom one scrolls the window up; $8147 ... $8147 is a
 * comment, not drawn. Half-width characters are not drawn.
 *
 * MOJI(x,y,...,delay,...,colour) *"..." draws its string at (x, y), with a
 * delay loop after each character. WMOJI(text,hook) writes, character by
 * character in window 1, the text block that follows the line "BUNS text"
 * (its lines are label lines, the text between quotes); before each
 * character the script runs the block "SEIGYO hook" ... "ENDSEI" from its
 * first line, where SEIMOJI "x" lines test the character (the lines after
 * one, up to ENDSM, run only for that character) and may keep it from being
 * drawn; ENDSEI then draws it (unless kept) and goes on with the next one.
 */
#include "valis2/delays.h"
#include "valis2/display.h"
#include "valis2/language.h"
#include "valis2/opening_parts.h"
#include "valis2/routines.h"
#include "valis2/valis2.h"

enum {
    TEXT_END = 0x8159,
    NEW_LINE = 0x0D0A,
    COMMENT = 0x8147,
    SPECIAL_FIRST = 0x83E0, /* the glyphs of the program: $83E0-$83E7 */
    SPECIAL_LAST = 0x83E7,
    SPECIAL_SIZE = 0x40,
    GLYPH_LINES = 16,
    CELL_LINES = 16,
    IOCS_FNTADR = 0x16,
    FONT_16 = 8, /* _FNTADR: the 16-dot font */
    KEY_RETURN = 0x0D,
    LABEL_COMMAND = 0x16 /* the lines of a text block are label lines */
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

static uint16_t arg(v2r_ctx *r, const script_engine *s, unsigned slot)
{
    return rd16(r, s->args + slot);
}

/* ---------------------------------------------------------------------------------------------
 * The writer of a language's script (display.h): its state
 */

static bool g_language_writer[2]; /* GLANG, VAL1 */
static uint32_t g_seigyo_found;   /* VAL1: the line after "SEIGYO n" of this WMOJI, 0 not yet */

static unsigned library_index(const display_library *d)
{
    return d == &v2_display_val1 ? 1u : 0u;
}

void display_set_language_writer(const display_library *d, bool on)
{
    g_language_writer[library_index(d)] = on;
}

bool display_language_writer(const display_library *d)
{
    return g_language_writer[library_index(d)];
}

void v2_text_save_state(v2_blob *b)
{
    v2_blob_bool(b, g_language_writer[0]);
    v2_blob_bool(b, g_language_writer[1]);
}

void v2_text_load_state(v2_blob_reader *r)
{
    g_language_writer[0] = v2_blob_get_bool(r);
    g_language_writer[1] = v2_blob_get_bool(r);
}

void language_writer_val1(bool on)
{
    display_set_language_writer(&v2_display_val1, on);
}

void language_writer_glang(bool on)
{
    display_set_language_writer(&v2_display_glang, on);
}

/* The writer of the translation in VAL1 (WMOJI). */
static bool val1_language(const display_library *d)
{
    return d == &v2_display_val1 && g_language_writer[1];
}

/* The writer of the translation in GLANG (MOJI). */
static bool glang_language(const display_library *d)
{
    return d == &v2_display_glang && g_language_writer[0];
}

/* ---------------------------------------------------------------------------------------------
 * Glyphs
 */

/*
 * The glyph into one plane at the target: each of its 16 lines ORed with
 * itself shifted right by a dot (a bold glyph). Leaves A0 past the glyph,
 * A1 past the 16 lines, A2 on the first, D0 = 0 and D1.w the last line
 * shifted.
 */
void display_glyph_plane(v2r_ctx *r, const glyph_set *g)
{
    const uint32_t target = v2r_rd32(r, g->target);
    uint32_t glyph = v2r_rd32(r, g->glyph);
    uint32_t at = target;
    uint16_t line = 0;

    for (unsigned i = 0; i < GLYPH_LINES; ++i) {
        line = rd16(r, glyph);
        glyph += 2;
        wr16(r, at, line);
        line >>= 1;
        wr16(r, at, rd16(r, at) | line);
        at += TEXT_LINE;
    }
    v2r_set_a(r, 0, glyph);
    v2r_set_a(r, 1, at);
    v2r_set_a(r, 2, target);
    v2r_set_d(r, 0, 0);
    v2r_set_d16(r, 1, line);
}

/*
 * Plane 3 behind the glyph: a full box, or for a glyph of the program its
 * outline (the second half of its 64 bytes), plane 0 getting the outline's
 * complement. Leaves A1 past the 16 lines, D0 = 0, and for an outline A0
 * past it and D1.w its last line shifted.
 */
void display_glyph_box(v2r_ctx *r, const glyph_set *g)
{
    const uint16_t character = rd16(r, g->character);
    uint32_t at = v2r_rd32(r, g->target);

    if (character < SPECIAL_FIRST || character > SPECIAL_LAST) {
        for (unsigned i = 0; i < GLYPH_LINES; ++i) {
            wr16(r, at, 0xFFFF);
            at += TEXT_LINE;
        }
    } else {
        uint32_t outline =
            g->specials + SPECIAL_SIZE * (uint32_t)(character - SPECIAL_FIRST) + SPECIAL_SIZE / 2;
        uint16_t line = 0;

        for (unsigned i = 0; i < GLYPH_LINES; ++i) {
            const uint32_t plane0 = at - 3u * TEXT_PLANE;

            line = rd16(r, outline);
            outline += 2;
            wr16(r, at, line);
            wr16(r, plane0, rd16(r, plane0) | (uint16_t)~line);
            line >>= 1;
            wr16(r, at, rd16(r, at) | line);
            at += TEXT_LINE;
        }
        v2r_set_a(r, 0, outline);
        v2r_set_d16(r, 1, line);
    }
    v2r_set_a(r, 1, at);
    v2r_set_d(r, 0, 0);
}

/*
 * After a glyph of the writer: when asked, a pause (a delay loop), cut short
 * by RETURN when the keys are looked at. Leaves D0 = 0, or 1 after RETURN.
 */
static void text_pause(v2r_ctx *r, const display_library *d)
{
    if (rd16(r, d->pause_on) == 0) {
        return;
    }
    if (rd16(r, d->pause_keys) != 0) {
        v2r_set_a(r, 0, v2r_address(r, d->keys));
        v2r_call(r, d->keys);
        if (rd16(r, d->key) == KEY_RETURN) {
            v2r_set_d(r, 0, 1);
            return;
        }
    }
    v2r_delay(r, delay_count_down(0xA000)); /* about 74 ms */
    v2r_set_d(r, 0, 0);
}

/*
 * The character of a glyph set drawn at its cell, in the planes of its
 * colour (see display.h): the glyph from the program's own for $83E0-$83E7,
 * else from the set's fallback or the font (IOCS _FNTADR, 16 dots).
 */
void display_draw_glyph(v2r_ctx *r, const display_library *d, const glyph_set *g)
{
    const uint16_t character = rd16(r, g->character);
    uint32_t target;
    uint16_t colour;
    unsigned planes;
    bool box;

    if (g->half_width != 0) {
        const uint8_t lead = (uint8_t)(character >> 8);

        v2r_set_d(r, 0, ((v2r_d(r, 0) & 0xFFFF0000u) | character) >> 8);
        if (lead >= 0xA0 && lead < 0xE0) {
            wr16(r, g->half_width, 0xFF);
            return;
        }
    }
    v2r_set_d(r, 0, IOCS_FNTADR);
    v2r_set_d16(r, 1, character);
    if (character >= SPECIAL_FIRST && character <= SPECIAL_LAST) {
        v2r_wr32(r, g->glyph, g->specials + SPECIAL_SIZE * (uint32_t)(character - SPECIAL_FIRST));
    } else if (g->fallback != 0) {
        v2r_wr32(r, g->glyph, g->fallback);
    } else {
        wr16(r, g->half_width, 0);
        v2r_set_d(r, 2, FONT_16);
        v2r_iocs(r, IOCS_FNTADR);
        v2r_wr32(r, g->glyph, v2r_d(r, 0));
    }
    target = TEXT_VRAM + (uint32_t)(uint16_t)(rd16(r, g->y) * CELL_LINES) * TEXT_LINE +
             2u * rd16(r, g->x);
    v2r_set_d(r, 1, 2u * rd16(r, g->x));
    v2r_wr32(r, g->target, target);
    script_enter_supervisor(r, d->script);
    colour = rd16(r, g->colour);
    v2r_set_d16(r, 0, colour);
    /* Colour 0: the glyph in the four planes; else bits 0-2 the planes, bit 3 the box. */
    planes = colour == 0 ? 0xF : (colour > 15 ? 15u : colour) & 7u;
    box = colour != 0 && (colour > 15 || (colour & 8u) != 0);
    for (unsigned p = 0; p < 4; ++p) {
        if ((planes & (1u << p)) != 0) {
            v2r_wr32(r, g->target, target + TEXT_PLANE * p);
            display_glyph_plane(r, g);
        }
    }
    if (box) {
        v2r_wr32(r, g->target, target + 3u * TEXT_PLANE);
        display_glyph_box(r, g);
    }
    if (g->pauses) {
        text_pause(r, d);
    }
    script_leave_supervisor(r, d->script);
}

static void text_glyph(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    display_draw_glyph(r, d, &d->text_glyphs);
}

static void text_glyph_plane(v2r_ctx *r)
{
    display_glyph_plane(r, &((const display_library *)v2r_data(r))->text_glyphs);
}

static void text_glyph_box(v2r_ctx *r)
{
    display_glyph_box(r, &((const display_library *)v2r_data(r))->text_glyphs);
}

static void text_pause_routine(v2r_ctx *r)
{
    text_pause(r, v2r_data(r));
}

/* ---------------------------------------------------------------------------------------------
 * The writer
 */

/*
 * The current window's entry. Leaves A1 and D0 on it, D1 = its offset, D2 =
 * the window number minus one.
 */
static uint32_t window_entry(v2r_ctx *r, const display_library *d)
{
    const uint16_t index = (uint16_t)(rd16(r, d->window) - 1u);
    const uint32_t offset = 16u * index;
    const uint32_t entry = d->windows + offset;

    v2r_set_d(r, 0, entry);
    v2r_set_d(r, 1, offset);
    v2r_set_d(r, 2, index);
    v2r_set_a(r, 1, entry);
    v2r_wr32(r, d->window_at, entry);
    return entry;
}

/* The next word of the text. Leaves A0 past it, D0.w = it. */
static uint16_t next_word(v2r_ctx *r, const display_library *d)
{
    const uint32_t at = v2r_rd32(r, d->text_at);
    const uint16_t word = rd16(r, at);

    v2r_wr32(r, d->text_at, at + 2u);
    v2r_set_a(r, 0, at + 2u);
    v2r_set_d16(r, 0, word);
    return word;
}

/* The cursor as it was before the text. */
static void restore_cursor(v2r_ctx *r, const display_library *d)
{
    wr16(r, d->text_glyphs.x, rd16(r, d->saved_x));
    wr16(r, d->text_glyphs.y, rd16(r, d->saved_x + 2));
}

/* The window scrolled up a line (by the routine of the game, not rewritten). */
static void scroll_window(v2r_ctx *r, const display_library *d)
{
    v2r_call(r, d->code.text_scroll);
}

/*
 * A new line in the window, at its left edge: the next line, or at the
 * bottom the window scrolled (unless that is turned off), or in page mode a
 * wait for a key, the page then scrolled away.
 */
static void new_line(v2r_ctx *r, const display_library *d)
{
    const glyph_set *g = &d->text_glyphs;
    const uint32_t bottom = d->bounds + 6;
    uint16_t y;

    wr16(r, g->x, rd16(r, d->bounds));
    y = (uint16_t)(rd16(r, g->y) + 1u);
    wr16(r, g->y, y);
    v2r_set_d16(r, 1, y);
    if (rd16(r, d->page_mode) != 0xFF) {
        if (y == rd16(r, bottom) && rd16(r, d->no_scroll) == 0) {
            scroll_window(r, d);
            wr16(r, g->y, (uint16_t)(rd16(r, g->y) - 1u));
        }
        return;
    }
    v2r_set_d16(r, 2, rd16(r, bottom));
    if ((int16_t)y < (int16_t)rd16(r, bottom)) {
        return;
    }
    if (rd16(r, d->page_wait) != 0xFF) {
        const uint16_t lines = (uint16_t)(rd16(r, bottom) - rd16(r, d->bounds + 2));

        wr16(r, d->page_wait, 0xFF);
        v2r_set_d16(r, 0, rd16(r, d->bounds + 2));
        v2r_set_d16(r, 1, lines);
        wr16(r, d->page_lines, lines);
        v2r_call(r, d->code.wait_page);
        wr16(r, g->y, (uint16_t)(rd16(r, g->y) + 1u));
    }
    scroll_window(r, d);
    wr16(r, d->page_lines, (uint16_t)(rd16(r, d->page_lines) - 1u));
    if (rd16(r, d->page_lines) == 0) {
        scroll_window(r, d);
        wr16(r, g->y, (uint16_t)(rd16(r, g->y) - 1u));
        wr16(r, d->page_wait, 0);
    }
    wr16(r, g->y, (uint16_t)(rd16(r, g->y) - 1u));
}

/* The writer: the text at text_from drawn (see above). */
static void write_text(v2r_ctx *r, const display_library *d)
{
    const glyph_set *g = &d->text_glyphs;
    uint32_t entry;
    uint16_t word;

    v2r_wr32(r, d->text_at, v2r_rd32(r, d->text_from));
    wr16(r, d->saved_x, rd16(r, g->x));
    wr16(r, d->saved_x + 2, rd16(r, g->y));
    v2r_set_d(r, 0, rd16(r, d->window));
    if (rd16(r, d->text_window) == 0) {
        /* At the cursor, on one line. */
        while ((word = next_word(r, d)) != TEXT_END) {
            wr16(r, g->character, word);
            display_draw_glyph(r, d, g);
            wr16(r, g->x, (uint16_t)(rd16(r, g->x) + 1u));
        }
        restore_cursor(r, d);
        return;
    }

    /* In the window: its bounds, the cursor from the window when none is given. */
    entry = window_entry(r, d);
    wr16(r, d->bounds, rd16(r, entry));
    wr16(r, d->bounds + 2, rd16(r, entry + 2));
    wr16(r, d->bounds + 4, (uint16_t)(rd16(r, entry + 4) + 1u));
    wr16(r, d->bounds + 6, (uint16_t)(rd16(r, entry + 6) + 1u));
    if (rd16(r, g->x) == 0xFF && rd16(r, g->y) == 0xFF) {
        wr16(r, g->x, rd16(r, entry + 8));
        wr16(r, g->y, rd16(r, entry + 10));
    }
    v2r_set_a(r, 1, entry + 12);
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, d->bounds) + rd16(r, g->x)));
    wr16(r, g->x, (uint16_t)v2r_d(r, 0));
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, d->bounds + 2) + rd16(r, g->y)));
    wr16(r, g->y, (uint16_t)v2r_d(r, 0));
    wr16(r, d->bounds + 6, (uint16_t)(rd16(r, d->bounds + 6) - 1u));
    for (;;) {
        word = next_word(r, d);
        if (word == NEW_LINE) {
            new_line(r, d);
        } else if (word == TEXT_END) {
            break;
        } else if (word == COMMENT) {
            while (next_word(r, d) != COMMENT) {
            }
        } else {
            uint16_t x;

            wr16(r, g->character, word);
            display_draw_glyph(r, d, g);
            x = (uint16_t)(rd16(r, g->x) + 1u);
            wr16(r, g->x, x);
            v2r_set_d16(r, 1, x);
            if (x == rd16(r, d->bounds + 4)) {
                new_line(r, d);
            }
        }
    }
    /* The cursor kept in the window, relative to it, when it came from it. */
    if (rd16(r, d->saved_x) == 0xFF && rd16(r, d->saved_x + 2) == 0xFF) {
        entry = window_entry(r, d);
        v2r_set_d16(r, 0, (uint16_t)(rd16(r, g->x) - rd16(r, d->bounds)));
        wr16(r, g->x, (uint16_t)v2r_d(r, 0));
        v2r_set_d16(r, 0, (uint16_t)(rd16(r, g->y) - rd16(r, d->bounds + 2)));
        wr16(r, g->y, (uint16_t)v2r_d(r, 0));
        wr16(r, entry + 8, rd16(r, g->x));
        wr16(r, entry + 10, rd16(r, g->y));
        v2r_set_a(r, 1, entry + 12);
    }
    restore_cursor(r, d);
}

static void write_text_routine(v2r_ctx *r)
{
    write_text(r, v2r_data(r));
}

/* ---------------------------------------------------------------------------------------------
 * The half-width writer of a language's script (VAL1's WMOJI: see display.h)
 */

/* A glyph of the 8x16 font into one plane at `at`, bold as the writer draws (16 bytes). */
static void half_width_plane(v2r_ctx *r, uint32_t glyph, uint32_t at)
{
    for (unsigned i = 0; i < GLYPH_LINES; ++i) {
        const uint8_t line = v2r_rd8(r, glyph + i);

        v2r_wr8(r, at, line);
        v2r_wr8(r, at, (uint8_t)(v2r_rd8(r, at) | (line >> 1)));
        at += TEXT_LINE;
    }
}

/*
 * The character of the text glyphs drawn half-width at byte column `column`
 * of the window's line: the font's 8x16 glyph in planes 0-1 for colour 3, 0-2
 * otherwise, text colours 8 and 9 made opaque (dark blue) for the window's
 * background. The cursor's x is left as that byte column.
 */
static void half_width_glyph(v2r_ctx *r, const display_library *d, uint16_t column)
{
    const glyph_set *g = &d->text_glyphs;
    const uint16_t character = rd16(r, g->character);
    const uint16_t x = (uint16_t)(rd16(r, d->bounds) * 2u + column);
    uint32_t glyph;
    uint32_t target;
    unsigned planes;

    wr16(r, g->y, rd16(r, g->y));
    wr16(r, g->x, x);
    if ((int16_t)character < 0) {
        display_draw_glyph(r, d, g);
        return;
    }
    wr16(r, g->half_width, 0);
    v2r_set_d16(r, 1, character);
    v2r_set_d(r, 2, FONT_16);
    v2r_iocs(r, IOCS_FNTADR);
    glyph = v2r_d(r, 0);
    target = TEXT_VRAM + (uint32_t)(uint16_t)(rd16(r, g->y) << 4) * TEXT_LINE + x;
    script_enter_supervisor(r, d->script);
    wr16(r, TEXT_PALETTE + 2u * 8u, 1);
    wr16(r, TEXT_PALETTE + 2u * 9u, 1);
    planes = rd16(r, g->colour) == 3 ? 2u : 3u;
    for (unsigned p = 0; p < planes; ++p) {
        half_width_plane(r, glyph, target + TEXT_PLANE * p);
    }
    script_leave_supervisor(r, d->script);
}

/*
 * The writer of the translation: a text in the current window, half-width:
 * the window's cursor counts byte columns; CR LF and the right edge start a
 * new line, the bottom scrolls the window up a line. The text is read from
 * text_from, or from `words` when given.
 */
static void half_width_write(v2r_ctx *r, const display_library *d, const uint16_t *words)
{
    const glyph_set *g = &d->text_glyphs;
    const uint16_t saved_x = rd16(r, g->x);
    const uint16_t saved_y = rd16(r, g->y);
    const uint32_t entry = d->windows + 16u * (uint16_t)(rd16(r, d->window) - 1u);
    uint32_t at = words == NULL ? v2r_rd32(r, d->text_from) : 0;
    uint16_t width;
    uint16_t column;
    uint16_t row;

    v2r_wr32(r, d->window_at, entry);
    wr16(r, d->bounds, rd16(r, entry));
    wr16(r, d->bounds + 2, rd16(r, entry + 2));
    wr16(r, d->bounds + 4, (uint16_t)(rd16(r, entry + 4) + 1u));
    wr16(r, d->bounds + 6, (uint16_t)(rd16(r, entry + 6) + 1u));
    width = (uint16_t)((uint16_t)(rd16(r, d->bounds + 4) - rd16(r, d->bounds)) << 1);
    if (saved_x == 0xFF && saved_y == 0xFF) {
        wr16(r, g->x, rd16(r, entry + 8));
        wr16(r, g->y, rd16(r, entry + 10));
    }
    column = rd16(r, g->x);
    row = rd16(r, g->y);
    wr16(r, g->x, (uint16_t)(rd16(r, d->bounds) + rd16(r, g->x)));
    wr16(r, g->y, (uint16_t)(rd16(r, d->bounds + 2) + rd16(r, g->y)));
    wr16(r, d->bounds + 6, (uint16_t)(rd16(r, d->bounds + 6) - 1u));
    for (;;) {
        uint16_t word;
        bool line_end;

        if (words != NULL) {
            word = words[at++];
        } else {
            word = rd16(r, at);
            at += 2;
        }
        if (word == TEXT_END) {
            break;
        }
        if (word == COMMENT) {
            do {
                if (words != NULL) {
                    word = words[at++];
                } else {
                    word = rd16(r, at);
                    at += 2;
                }
            } while (word != COMMENT);
            continue;
        }
        line_end = word == NEW_LINE;
        if (!line_end) {
            wr16(r, g->character, word);
            half_width_glyph(r, d, column);
            ++column;
            line_end = !(column < width);
        }
        if (line_end) {
            uint16_t y;

            column = 0;
            ++row;
            y = (uint16_t)(rd16(r, g->y) + 1u);
            wr16(r, g->y, y);
            if (y == rd16(r, d->bounds + 6)) {
                scroll_window(r, d);
                wr16(r, g->y, (uint16_t)(rd16(r, g->y) - 1u));
                --row;
            }
        }
    }
    if (saved_x == 0xFF && saved_y == 0xFF) {
        const uint32_t kept = v2r_rd32(r, d->window_at);

        wr16(r, kept + 8, column);
        wr16(r, kept + 10, row);
    }
    wr16(r, g->x, saved_x);
    wr16(r, g->y, saved_y);
}

/*
 * WMOJI's character with the translation's writer: a full-width one by the
 * game's writer; an ASCII one takes a byte of the text (not two), and is
 * drawn half-width, but for its codes; the last character of a quoted line
 * ends the window's line.
 */
static void language_character(v2r_ctx *r, const display_library *d)
{
    static const uint16_t k_new_line[] = {NEW_LINE, TEXT_END};
    const uint16_t word = rd16(r, d->wmoji_text);
    uint32_t at;
    uint8_t c;

    if ((int16_t)word < 0) {
        write_text(r, d);
        return;
    }
    at = v2r_rd32(r, d->wmoji_at) - 1u;
    v2r_wr32(r, d->wmoji_at, at);
    if (word == 0x2622) { /* '&' before the closing quote */
        return;
    }
    c = (uint8_t)(word >> 8);
    if (c != '#') {
        if (c == ',') {
            /* Read again as '@' (drawn as a comma), after its hooks ran for ','. */
            --at;
            v2r_wr8(r, at, '@');
            v2r_wr32(r, d->wmoji_at, at);
            return;
        }
        if (c == '@') {
            c = ',';
        } else if (c == '_') {
            c = '"';
        }
        v2r_wr8(r, d->wmoji_text + 1, c);
        v2r_wr8(r, d->wmoji_text, 0);
        half_width_write(r, d, NULL);
    }
    if ((uint8_t)word == '"') {
        half_width_write(r, d, k_new_line);
    }
}

/* ---------------------------------------------------------------------------------------------
 * MOJI
 */

/* MOJI's character at its cursor, through the writer. A0 kept. */
static void moji_character(v2r_ctx *r, const display_library *d)
{
    const script_engine *s = d->script;
    const uint32_t a0 = v2r_a(r, 0);

    wr16(r, d->moji_text + 2, TEXT_END);
    v2r_wr32(r, d->text_from, d->moji_text);
    wr16(r, d->text_window, 0);
    wr16(r, d->text_glyphs.x, rd16(r, d->moji_x));
    wr16(r, d->text_glyphs.y, arg(r, s, SCRIPT_ARG2));
    wr16(r, d->text_glyphs.colour, arg(r, s, SCRIPT_ARG7));
    wr16(r, d->pause_on, 0);
    v2r_set_a(r, 0, v2r_address(r, d->code.write_text));
    write_text(r, d);
    v2r_set_a(r, 0, a0);
}

static void moji_character_routine(v2r_ctx *r)
{
    moji_character(r, v2r_data(r));
}

/* Supervisor mode entered (IOCS _B_SUPER, A1 = 0): the stack pointer to go back with. */
static uint32_t super_in(v2r_ctx *r)
{
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, 0x81);
    return v2r_d(r, 0);
}

static void super_out(v2r_ctx *r, uint32_t kept)
{
    v2r_set_a(r, 1, kept);
    v2r_iocs(r, 0x81);
}

/*
 * A half-width character of the translation's MOJI at (x, y): x in bytes of
 * a line, y in 8 lines; the font's 8x16 glyph in planes 0-2, plane 3 filled
 * behind it (a box of colour 8).
 */
static void half_width_moji_character(v2r_ctx *r, const display_library *d, uint8_t c, uint16_t x,
                                      uint16_t y)
{
    uint32_t glyph;
    uint32_t target;
    uint32_t kept;

    wr16(r, d->text_glyphs.half_width, 0);
    v2r_set_d16(r, 1, c);
    v2r_set_d(r, 2, FONT_16);
    v2r_iocs(r, IOCS_FNTADR);
    glyph = v2r_d(r, 0);
    target = TEXT_VRAM + (uint32_t)(uint16_t)(y << 3) * TEXT_LINE + x;
    kept = super_in(r);
    for (unsigned p = 0; p < 3; ++p) {
        half_width_plane(r, glyph, target + TEXT_PLANE * p);
    }
    for (unsigned i = 0; i < GLYPH_LINES; ++i) {
        v2r_wr8(r, target + 3u * TEXT_PLANE + TEXT_LINE * i, 0xFF);
    }
    super_out(r, kept);
}

/*
 * MOJI with the translation's writer (GLANG): text colours 8 and 9 made
 * opaque; a string starting with an ASCII character drawn half-width, from
 * (x, y) = the first two arguments, with no delay. False when the string is
 * full-width: the game's MOJI draws it.
 */
static bool half_width_moji(v2r_ctx *r, const display_library *d, uint32_t at)
{
    const script_engine *s = d->script;
    uint32_t kept = super_in(r);
    uint16_t x;
    uint16_t y;

    wr16(r, TEXT_PALETTE + 2u * 8u, 1);
    wr16(r, TEXT_PALETTE + 2u * 9u, 1);
    super_out(r, kept);
    if (v2r_rd8(r, at) == '"') {
        return true;
    }
    if ((v2r_rd8(r, at) & 0x80u) != 0) {
        return false;
    }
    x = arg(r, s, SCRIPT_ARG1);
    y = arg(r, s, SCRIPT_ARG2);
    for (;;) {
        const uint8_t c = v2r_rd8(r, at++);

        if (c == 0 || c == '"') {
            break;
        }
        half_width_moji_character(r, d, c, x, y);
        ++x;
    }
    return true;
}

/*
 * The opening's notice that its data is being read: the one text it draws at
 * the top row (y = 0), before it reads its pictures and its voices (in the
 * original and in the translation alike). With instant loading
 * (native/rewrite.h) there is nothing to wait for: it is not drawn.
 */
static bool loading_notice(v2r_ctx *r, const display_library *d)
{
    return d == &v2_display_glang && v2r_instant_loading(r) && arg(r, d->script, SCRIPT_ARG2) == 0;
}

/*
 * MOJI: the string after '*' and the opening quote, character by character
 * from x = the first argument, with a delay loop of n times 65536 turns
 * after each (n the fifth argument). Leaves A0 on the closing quote.
 */
static void command_moji(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    const script_engine *s = d->script;
    uint32_t at = v2r_rd32(r, s->line);

    while (v2r_rd8(r, at++) != '*') {
    }
    while (v2r_rd8(r, at++) != '"') {
    }
    v2r_set_a(r, 0, at);
    if (loading_notice(r, d)) {
        while (v2r_rd8(r, at) != '"') {
            ++at;
        }
        v2r_set_a(r, 0, at);
        return;
    }
    if (glang_language(d)) {
        if (half_width_moji(r, d, at)) {
            return;
        }
    } else if (v2r_rd8(r, at) == '"') {
        return;
    }
    wr16(r, d->moji_x, arg(r, s, SCRIPT_ARG1));
    do {
        uint16_t delay;

        v2r_wr8(r, d->moji_text, v2r_rd8(r, at));
        v2r_wr8(r, d->moji_text + 1, v2r_rd8(r, at + 1u));
        at += 2;
        v2r_set_a(r, 0, at);
        moji_character(r, d);
        wr16(r, d->moji_x, (uint16_t)(rd16(r, d->moji_x) + 1u));
        delay = arg(r, s, SCRIPT_ARG5);
        v2r_set_d16(r, 1, delay);
        if (delay != 0) {
            const uint64_t cycles = delay_nop_loops(delay, 0xFFFF);

            if (d == &v2_display_glang) {
                opening_wait(r, cycles); /* cut short by a press (opening_parts.h) */
            } else {
                v2r_delay(r, cycles);
            }
            v2r_set_d16(r, 0, 0xFFFF);
            v2r_set_d16(r, 1, 0xFFFF);
        }
    } while (v2r_rd8(r, at) != '"');
}

/* ---------------------------------------------------------------------------------------------
 * WMOJI, SEIMOJI, ENDSEI
 */

/* Spaces passed over from A0. Leaves A0 on what follows them and returns it. */
static uint32_t skip_spaces(v2r_ctx *r)
{
    uint32_t at = v2r_a(r, 0);

    while (v2r_rd8(r, at++) == ' ') {
    }
    --at;
    v2r_set_a(r, 0, at);
    return at;
}

/* Moves A0 past a pattern (the language's search), A1 on the pattern. */
static void past(v2r_ctx *r, uint32_t pattern)
{
    v2r_set_a(r, 1, pattern);
    script_skip_past(r, pattern);
}

/*
 * From the line being run, the first line "line_command n" whose number n
 * is the word at wanted: A0 left on the number, the number read in found.
 * The search goes on from where the last one stopped.
 */
static void find_numbered(v2r_ctx *r, const script_engine *s, uint32_t line_command,
                          uint32_t search, uint32_t found, uint32_t wanted, bool search_after)
{
    do {
        uint32_t at;

        past(r, line_command);
        if (search_after) {
            v2r_wr32(r, search, v2r_a(r, 0));
        }
        at = skip_spaces(r);
        v2r_wr32(r, s->digits_text, at);
        if (!search_after) {
            v2r_wr32(r, search, at);
        }
        v2r_wr32(r, s->number_out, found);
        script_parse_decimal(r, s);
        if (!search_after) {
            v2r_set_a(r, 0, v2r_rd32(r, search));
        }
        v2r_set_d16(r, 0, rd16(r, found));
        if (search_after) {
            v2r_set_a(r, 0, v2r_rd32(r, search));
        }
    } while (rd16(r, found) != rd16(r, wanted));
}

/* WMOJI's text block: the line after "BUNS n" (n = WMOJI's first argument). */
static void wmoji_find_text(v2r_ctx *r, const display_library *d)
{
    const script_engine *s = d->script;
    const uint32_t line = v2r_rd32(r, s->line);

    v2r_set_a(r, 0, line);
    v2r_wr32(r, d->wmoji_search, line);
    find_numbered(r, s, d->buns_line, d->wmoji_search, d->wmoji_found, d->wmoji_number, true);
    past(r, s->line_end);
    v2r_wr32(r, d->wmoji_at, v2r_a(r, 0));
}

static void wmoji_find_text_routine(v2r_ctx *r)
{
    wmoji_find_text(r, v2r_data(r));
}

/* WMOJI's character written in window 1, its cursor from the window. */
static void wmoji_character(v2r_ctx *r, const display_library *d)
{
    v2r_wr32(r, d->text_from, d->wmoji_text);
    wr16(r, d->text_window, 0xFF);
    wr16(r, d->text_glyphs.x, 0xFF);
    wr16(r, d->text_glyphs.y, 0xFF);
    wr16(r, d->text_glyphs.colour, rd16(r, d->script->text_colour));
    wr16(r, d->window, 1);
    wr16(r, d->pause_on, 0);
    wr16(r, d->no_scroll, 0);
    v2r_set_a(r, 0, v2r_address(r, d->code.write_text));
    if (val1_language(d)) {
        language_character(r, d);
    } else {
        write_text(r, d);
    }
}

static void wmoji_character_routine(v2r_ctx *r)
{
    wmoji_character(r, v2r_data(r));
}

/*
 * Before a character: the script goes on at the line after "SEIGYO n" (n =
 * WMOJI's second argument) found from the line being run, which is kept to
 * come back to; the interpreter runs that block next. The translation's
 * writer finds the block once per WMOJI.
 */
static void run_hooks(v2r_ctx *r, const display_library *d)
{
    const script_engine *s = d->script;
    const uint32_t line = v2r_rd32(r, s->line);

    v2r_wr32(r, d->wmoji_line, line);
    if (val1_language(d) && g_seigyo_found != 0) {
        v2r_set_a(r, 0, g_seigyo_found);
    } else {
        v2r_set_a(r, 0, line);
        find_numbered(r, s, d->seigyo_line, d->seigyo_at, d->seigyo_found, d->seigyo_number,
                      false);
        past(r, s->line_end);
        if (val1_language(d)) {
            g_seigyo_found = v2r_a(r, 0);
        }
    }
    wr16(r, d->endsei_pending, 0xFF);
    v2r_wr32(r, s->line, v2r_a(r, 0));
    wr16(r, s->jumped, 0xFF);
}

static void wmoji_text_line(v2r_ctx *r, const display_library *d);

/*
 * The next character of WMOJI's text: the hooks run for it (the interpreter
 * takes over), or at the closing quote the next text line, if any.
 */
static void wmoji_next(v2r_ctx *r, const display_library *d)
{
    const script_engine *s = d->script;
    const uint32_t at = v2r_rd32(r, d->wmoji_at);

    v2r_set_a(r, 0, at);
    if (v2r_rd8(r, at) == '"') {
        uint32_t next;

        past(r, s->line_end);
        next = v2r_a(r, 0);
        v2r_set_a(r, 0, next + 1u);
        if (v2r_rd8(r, next) == 0xFE && v2r_rd8(r, next + 1u) == LABEL_COMMAND) {
            wmoji_text_line(r, d);
        }
        return;
    }
    v2r_wr8(r, d->wmoji_text, v2r_rd8(r, at));
    v2r_wr8(r, d->wmoji_text + 1, v2r_rd8(r, at + 1u));
    v2r_set_a(r, 0, at + 2u);
    v2r_wr32(r, d->wmoji_at, at + 2u);
    wr16(r, d->wmoji_done, 0);
    run_hooks(r, d);
}

/* A text line of the block: its characters from the opening quote. */
static void wmoji_text_line(v2r_ctx *r, const display_library *d)
{
    past(r, d->quote);
    v2r_wr32(r, d->wmoji_at, v2r_a(r, 0));
    wmoji_next(r, d);
}

/* WMOJI(text,hook): see above. */
static void command_wmoji(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    const script_engine *s = d->script;

    wr16(r, d->wmoji_number, arg(r, s, SCRIPT_ARG5));
    wr16(r, d->seigyo_number, arg(r, s, SCRIPT_ARG7));
    wmoji_find_text(r, d);
    v2r_set_a(r, 0, v2r_rd32(r, d->wmoji_at));
    if (val1_language(d)) {
        g_seigyo_found = 0;
    }
    past(r, d->text_line);
    wmoji_text_line(r, d);
}

/* ENDSEI: after the hooks of a character, back to WMOJI's line; the character drawn unless kept. */
static void command_endsei(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    if (rd16(r, d->endsei_pending) == 0) {
        return;
    }
    wr16(r, d->endsei_pending, 0);
    v2r_wr32(r, d->script->line, v2r_rd32(r, d->wmoji_line));
    if (rd16(r, d->wmoji_done) == 0) {
        wmoji_character(r, d);
    }
    wmoji_next(r, d);
}

/*
 * SEIMOJI "x" (flag): when WMOJI's character is x (one byte compared for a
 * one-character string, else two), the lines after it run, and a flag not 0
 * keeps the character from being drawn; else the script goes on after the
 * next ENDSM.
 */
static void command_seimoji(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    const script_engine *s = d->script;
    uint32_t at = s->args + SCRIPT_NAME;
    uint32_t first;
    uint16_t count = 0xFFFF;
    bool same;

    while (v2r_rd8(r, at++) != '"') {
    }
    first = at;
    do {
        ++count;
    } while (v2r_rd8(r, at++) != '"');
    count = (uint16_t)(count - 1u);
    wr16(r, d->seimoji_count, count);
    v2r_set_a(r, 0, at);
    v2r_set_a(r, 1, first);
    if (count == 0) {
        const uint8_t byte = v2r_rd8(r, first);

        v2r_set_d8(r, 0, byte);
        same = byte == v2r_rd8(r, d->wmoji_text);
    } else {
        const uint8_t high = v2r_rd8(r, first);
        const uint8_t low = v2r_rd8(r, first + 1u);
        const uint32_t d1 = ((v2r_d(r, 1) & 0xFFFFFF00u) | high) << 8;
        const uint16_t character = (uint16_t)(low | (d1 & 0xFFFFu));

        v2r_set_d(r, 1, d1);
        v2r_set_d(r, 0, character);
        v2r_set_a(r, 1, first + 2u);
        same = character == rd16(r, d->wmoji_text);
    }
    if (same) {
        if (arg(r, s, SCRIPT_ARG5) != 0) {
            wr16(r, d->wmoji_done, 0xFF);
        }
        return;
    }
    v2r_set_a(r, 0, v2r_rd32(r, s->line));
    past(r, d->endsm_line);
    past(r, s->line_end);
    v2r_wr32(r, s->line, v2r_a(r, 0));
    wr16(r, s->jumped, 0xFF);
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

#define CODE(field) offsetof(display_code, field)

const display_routine v2_display_texts[] = {
    {CODE(text_glyph), text_glyph, "display_text_glyph", 0, false},
    {CODE(text_glyph_plane), text_glyph_plane, "display_text_glyph_plane", 0, false},
    {CODE(text_glyph_box), text_glyph_box, "display_text_glyph_box", 0, false},
    {CODE(text_pause), text_pause_routine, "display_text_pause", 0, false},
    {CODE(write_text), write_text_routine, "display_write_text", 0, false},
    {CODE(moji_character), moji_character_routine, "display_moji_character", 0, false},
    {CODE(command_moji), command_moji, "display_MOJI", 400000000, false},
    {CODE(wmoji_find_text), wmoji_find_text_routine, "display_wmoji_find_text", 0, false},
    {CODE(wmoji_character), wmoji_character_routine, "display_wmoji_character", 0, false},
    {CODE(command_wmoji), command_wmoji, "display_WMOJI", 0, false},
    {CODE(command_endsei), command_endsei, "display_ENDSEI", 0, false},
    {CODE(command_seimoji), command_seimoji, "display_SEIMOJI", 0, false},
};

const size_t v2_display_text_count = sizeof v2_display_texts / sizeof v2_display_texts[0];
