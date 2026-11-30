/*
 * The display services of the cutscenes: windows (see display.h).
 *
 * There are 17 windows, each an entry of 8 words: its corners (x1, y1, x2,
 * y2, in characters), the writer's cursor in it, its width and height.
 * Windows 1-5 take their corners from WINDOW's arguments, the others have
 * fixed ones. Defining a window makes it the current one and draws its
 * frame around it in text VRAM: corners and edges made of the program's
 * glyphs $83E0-$83E7, the inside filled with the glyph $849E; window 1 has
 * its frame drawn only when asked, and may have a background first (the
 * glyph $849E over the window and its frame, in all four planes). Window 9
 * has no frame.
 */
#include "valis2/display.h"
#include "valis2/routines.h"

enum {
    WINDOWS = 17,
    WINDOW_SIZE = 16,
    ENTRY_END = 0x0D00, /* ends a line of frame glyphs */
    FRAME_COLOUR = 15,
    BACK_COLOUR = 0,
    /* The lines of frame glyphs, 4 bytes each from frame_lines. */
    TOP_LEFT = 0,
    TOP_RIGHT = 1,
    BOTTOM_LEFT = 2,
    BOTTOM_RIGHT = 3,
    TOP = 4,
    BOTTOM = 5,
    LEFT = 6,
    RIGHT = 7,
    INSIDE = 8
};

/* The fixed corners of windows 6-17 (the same in both copies). */
static const uint16_t k_fixed[WINDOWS - 5][4] = {
    {0x10, 0x06, 0x14, 0x0B}, {0x11, 0x07, 0x13, 0x09}, {0x04, 0x08, 0x12, 0x0D},
    {0x19, 0x19, 0x1D, 0x1E}, {0x11, 0x09, 0x12, 0x0F}, {0x13, 0x16, 0x15, 0x17},
    {0x05, 0x09, 0x11, 0x09}, {0x03, 0x0B, 0x0A, 0x12}, {0x09, 0x0A, 0x0F, 0x0E},
    {0x0A, 0x17, 0x1E, 0x1E}, {0x0D, 0x0B, 0x11, 0x0F}, {0x0D, 0x0C, 0x11, 0x12}};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

static void add16(v2r_ctx *r, uint32_t address, int delta)
{
    wr16(r, address, (uint16_t)(rd16(r, address) + (unsigned)delta));
}

/* ---------------------------------------------------------------------------------------------
 * Frames
 */

/*
 * A line of frame glyphs (ended by $0D00) drawn from the frame cell, which
 * is then put back. Leaves A0 past the end, D0.w = $0D00.
 */
static void frame_line(v2r_ctx *r, const display_library *d)
{
    const glyph_set *g = &d->frame_glyphs;

    v2r_wr32(r, d->frame_at, v2r_rd32(r, d->frame_text));
    wr16(r, d->frame_start, rd16(r, g->x));
    wr16(r, d->frame_start + 2, rd16(r, g->y));
    for (;;) {
        const uint32_t at = v2r_rd32(r, d->frame_at);
        const uint16_t word = rd16(r, at);

        v2r_wr32(r, d->frame_at, at + 2u);
        v2r_set_a(r, 0, at + 2u);
        v2r_set_d16(r, 0, word);
        if (word == ENTRY_END) {
            break;
        }
        wr16(r, g->character, word);
        display_draw_glyph(r, d, g);
        add16(r, g->x, 1);
    }
    wr16(r, g->x, rd16(r, d->frame_start));
    wr16(r, g->y, rd16(r, d->frame_start + 2));
}

static void frame_line_routine(v2r_ctx *r)
{
    frame_line(r, v2r_data(r));
}

/* The glyph line to draw next. */
static void use_line(v2r_ctx *r, const display_library *d, unsigned line)
{
    v2r_wr32(r, d->frame_text, d->frame_lines + 4u * line);
}

/* The glyph drawn count times along the line, the cell moving right. */
static void run_of(v2r_ctx *r, const display_library *d)
{
    do {
        frame_line(r, d);
        add16(r, d->frame_glyphs.x, 1);
        add16(r, d->frame_left, -1);
    } while (rd16(r, d->frame_left) != 0);
}

/* Back at the left of the frame, a full run of cells to come. */
static void back_left(v2r_ctx *r, const display_library *d)
{
    wr16(r, d->frame_glyphs.x, rd16(r, d->frame_corner));
    wr16(r, d->frame_left, rd16(r, d->frame_size));
}

/*
 * The current window's entry; the frame cell and corner one cell up and to
 * the left of it. Leaves A0 on the window's width, D0, D1, D2 as the
 * routine's lookup does.
 */
static void frame_start(v2r_ctx *r, const display_library *d)
{
    const uint16_t index = (uint16_t)(rd16(r, d->window) - 1u);
    const uint32_t offset = WINDOW_SIZE * (uint32_t)index;
    const uint32_t entry = d->windows + offset;
    const glyph_set *g = &d->frame_glyphs;

    wr16(r, d->frame_flag, 0);
    v2r_set_d(r, 0, entry);
    v2r_set_d(r, 1, offset);
    v2r_set_d(r, 2, index);
    wr16(r, g->x, (uint16_t)(rd16(r, entry) - 1u));
    wr16(r, g->y, (uint16_t)(rd16(r, entry + 2) - 1u));
    wr16(r, d->frame_corner, rd16(r, g->x));
    wr16(r, d->frame_corner + 2, rd16(r, g->y));
    v2r_set_a(r, 0, entry + 12);
}

/* The frame around the current window: corners, edges, the inside filled. */
static void frame(v2r_ctx *r, const display_library *d)
{
    const glyph_set *g = &d->frame_glyphs;
    uint32_t a0;

    frame_start(r, d);
    a0 = v2r_a(r, 0);
    wr16(r, d->frame_size, rd16(r, a0));
    wr16(r, d->frame_size + 2, rd16(r, a0 + 2));
    v2r_set_a(r, 0, a0 + 4);
    wr16(r, d->frame_left, rd16(r, d->frame_size));
    wr16(r, d->frame_left + 2, rd16(r, d->frame_size + 2));
    use_line(r, d, TOP_LEFT);
    wr16(r, g->colour, FRAME_COLOUR);
    frame_line(r, d);
    add16(r, g->x, 1);
    use_line(r, d, TOP);
    run_of(r, d);
    use_line(r, d, TOP_RIGHT);
    frame_line(r, d);
    back_left(r, d);
    do {
        add16(r, g->y, 1);
        use_line(r, d, LEFT);
        frame_line(r, d);
        add16(r, g->x, 1);
        use_line(r, d, INSIDE);
        run_of(r, d);
        use_line(r, d, RIGHT);
        frame_line(r, d);
        back_left(r, d);
        add16(r, d->frame_left + 2, -1);
    } while (rd16(r, d->frame_left + 2) != 0);
    add16(r, g->y, 1);
    use_line(r, d, BOTTOM_LEFT);
    frame_line(r, d);
    add16(r, g->x, 1);
    use_line(r, d, BOTTOM);
    run_of(r, d);
    use_line(r, d, BOTTOM_RIGHT);
    frame_line(r, d);
    back_left(r, d);
}

static void frame_routine(v2r_ctx *r)
{
    frame(r, v2r_data(r));
}

/* The background of window 1: the inside glyph over the window and its frame, all planes. */
static void frame_back(v2r_ctx *r, const display_library *d)
{
    const glyph_set *g = &d->frame_glyphs;
    uint32_t a0;

    frame_start(r, d);
    a0 = v2r_a(r, 0);
    wr16(r, d->frame_size, (uint16_t)(rd16(r, a0) + 2u));
    wr16(r, d->frame_size + 2, (uint16_t)(rd16(r, a0 + 2) + 2u));
    v2r_set_a(r, 0, a0 + 4);
    wr16(r, d->frame_left, rd16(r, d->frame_size));
    wr16(r, d->frame_left + 2, rd16(r, d->frame_size + 2));
    use_line(r, d, INSIDE);
    wr16(r, g->colour, BACK_COLOUR);
    do {
        run_of(r, d);
        back_left(r, d);
        add16(r, g->y, 1);
        add16(r, d->frame_left + 2, -1);
    } while (rd16(r, d->frame_left + 2) != 0);
    back_left(r, d);
}

static void frame_back_routine(v2r_ctx *r)
{
    frame_back(r, v2r_data(r));
}

static void frame_glyph(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    display_draw_glyph(r, d, &d->frame_glyphs);
}

/* ---------------------------------------------------------------------------------------------
 * Windows
 */

/*
 * Window n (1-17) defined: its entry from its corners, made the current
 * window, its frame drawn. Leaves D0.w-D3.w = x1, y1, width, height before
 * the frame.
 */
static void define_window(v2r_ctx *r, const display_library *d, unsigned n)
{
    const uint32_t entry = d->windows + WINDOW_SIZE * (n - 1u);
    uint16_t corners[4];

    for (unsigned i = 0; i < 4; ++i) {
        corners[i] =
            n <= 5 ? rd16(r, d->window_rectangles + 8u * (n - 1u) + 2u * i) : k_fixed[n - 6u][i];
        v2r_set_d16(r, i, corners[i]);
        wr16(r, entry + 2u * i, corners[i]);
    }
    wr16(r, entry + 8, 0);
    wr16(r, entry + 10, 0);
    v2r_set_d16(r, 2, (uint16_t)(corners[2] - corners[0] + 1u));
    v2r_set_d16(r, 3, (uint16_t)(corners[3] - corners[1] + 1u));
    wr16(r, entry + 12, (uint16_t)v2r_d(r, 2));
    wr16(r, entry + 14, (uint16_t)v2r_d(r, 3));
    wr16(r, d->window, (uint16_t)n);
    if (n == 1) {
        if (rd16(r, d->back_when) != 0) {
            frame_back(r, d);
        }
        if (rd16(r, d->script->window_flag) != 0) {
            frame(r, d);
        }
    } else if (n != 9) {
        frame(r, d);
    }
}

static void window_1(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 1);
}
static void window_2(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 2);
}
static void window_3(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 3);
}
static void window_4(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 4);
}
static void window_5(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 5);
}
static void window_6(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 6);
}
static void window_7(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 7);
}
static void window_8(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 8);
}
static void window_9(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 9);
}
static void window_10(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 10);
}
static void window_11(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 11);
}
static void window_12(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 12);
}
static void window_13(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 13);
}
static void window_14(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 14);
}
static void window_15(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 15);
}
static void window_16(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 16);
}
static void window_17(v2r_ctx *r)
{
    define_window(r, v2r_data(r), 17);
}

/*
 * The current window defined, through the table of the 17 routines (A0 left
 * on the routine). A window number out of the table calls what it points
 * to.
 */
void display_window_define(v2r_ctx *r, const display_library *d)
{
    const uint16_t index = (uint16_t)(rd16(r, d->window) - 1u);
    const uint32_t offset = ((v2r_d(r, 0) & 0xFFFF0000u) | index) << 2;
    const uint32_t routine =
        v2r_rd32(r, d->window_table + (uint32_t)(int32_t)(int16_t)(uint16_t)offset);

    v2r_set_d(r, 0, offset);
    v2r_set_a(r, 0, routine);
    if (index < WINDOWS) {
        define_window(r, d, index + 1u);
    } else {
        v2r_call(r, routine);
    }
}

/*
 * WINDOW's arguments kept as the corners of the current window (one of
 * 1-5). Leaves A0, A1 past them, D0.w = $FFFF.
 */
void display_window_open(v2r_ctx *r, const display_library *d)
{
    const uint32_t offset = (uint32_t)(uint16_t)(rd16(r, d->window) - 1u) << 3;
    const uint32_t rectangle = d->window_rectangles + offset;

    for (unsigned i = 0; i < 4; ++i) {
        wr16(r, rectangle + 2u * i, rd16(r, d->script->window_args + 2u * i));
    }
    v2r_set_d(r, 0, offset | 0xFFFFu);
    v2r_set_a(r, 0, rectangle + 8);
    v2r_set_a(r, 1, d->script->window_args + 8);
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

static void frame_glyph_plane(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    display_glyph_plane(r, &d->frame_glyphs);
}

static void frame_glyph_box(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    display_glyph_box(r, &d->frame_glyphs);
}

static void window_define(v2r_ctx *r)
{
    display_window_define(r, v2r_data(r));
}

static void window_open(v2r_ctx *r)
{
    display_window_open(r, v2r_data(r));
}

#define CODE(field) offsetof(display_code, field)

const display_routine v2_display_windows[] = {
    {CODE(window_open), window_open, "display_window_open", 0, false},
    {CODE(window_define), window_define, "display_window_define", 0, false},
    {CODE(window[0]), window_1, "display_window_1", 0, false},
    {CODE(window[1]), window_2, "display_window_2", 0, false},
    {CODE(window[2]), window_3, "display_window_3", 0, false},
    {CODE(window[3]), window_4, "display_window_4", 0, false},
    {CODE(window[4]), window_5, "display_window_5", 0, false},
    {CODE(window[5]), window_6, "display_window_6", 0, false},
    {CODE(window[6]), window_7, "display_window_7", 0, false},
    {CODE(window[7]), window_8, "display_window_8", 0, false},
    {CODE(window[8]), window_9, "display_window_9", 0, false},
    {CODE(window[9]), window_10, "display_window_10", 0, false},
    {CODE(window[10]), window_11, "display_window_11", 0, false},
    {CODE(window[11]), window_12, "display_window_12", 0, false},
    {CODE(window[12]), window_13, "display_window_13", 0, false},
    {CODE(window[13]), window_14, "display_window_14", 0, false},
    {CODE(window[14]), window_15, "display_window_15", 0, false},
    {CODE(window[15]), window_16, "display_window_16", 0, false},
    {CODE(window[16]), window_17, "display_window_17", 0, false},
    {CODE(frame), frame_routine, "display_frame", 0, false},
    {CODE(frame_back), frame_back_routine, "display_frame_back", 0, false},
    {CODE(frame_line), frame_line_routine, "display_frame_line", 0, false},
    {CODE(frame_glyph), frame_glyph, "display_frame_glyph", 0, false},
    {CODE(frame_glyph_plane), frame_glyph_plane, "display_frame_glyph_plane", 0, false},
    {CODE(frame_glyph_box), frame_glyph_box, "display_frame_glyph_box", 0, false},
};

const size_t v2_display_window_count = sizeof v2_display_windows / sizeof v2_display_windows[0];
