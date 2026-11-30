/*
 * The display services of the cutscenes: rectangles of a graphic page kept
 * and put back (see display.h).
 *
 * GET(x1,y1,x2,y2,page) NAME keeps a rectangle under a name (a script
 * variable whose value numbers it); PUT(x,y,mode,effect,page) NAME copies
 * it to (x, y) of a page. Without an effect the copy is whole; with one, a
 * call copies an eighth of it only, one column out of each 8 on a line and
 * another on the next, so that eight calls dissolve the picture in; in
 * mode 1 only its pixels that are not 0 are copied. A graphic page has
 * lines of 512 pixels, a word each.
 */
#include "valis2/display.h"
#include "valis2/routines.h"

enum { RECTANGLE_SIZE = 10, PAGE_LINE = 0x400, ORDERS = 8 };

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

/* The script argument in a slot of the argument block. */
static uint16_t arg(v2r_ctx *r, const script_engine *s, unsigned slot)
{
    return rd16(r, s->args + slot);
}

/*
 * The rectangle named by the script variable of the command's name
 * argument; a variable met for the first time gets the next number. Leaves
 * A0 on the rectangle and D0 = its number times 10.
 */
static void rectangle_slot(v2r_ctx *r, const display_library *d)
{
    const script_engine *s = d->script;
    uint16_t number;
    uint32_t at;

    for (unsigned i = 0; i < 8; ++i) {
        v2r_wr8(r, s->word + i, v2r_rd8(r, s->args + SCRIPT_NAME + i));
    }
    v2r_set_a(r, 0, s->args + SCRIPT_NAME + 8);
    v2r_set_a(r, 1, s->word + 8);
    v2r_set_d16(r, 0, 0xFFFF);
    script_find_variable(r, s);
    if (rd16(r, s->term) == 0) {
        number = (uint16_t)(rd16(r, d->rectangle_count) + 1u);
        wr16(r, d->rectangle_count, number);
        wr16(r, s->term, number);
        wr16(r, s->values + 2u * rd16(r, s->variable), number);
    }
    number = rd16(r, s->term);
    at = d->rectangles + RECTANGLE_SIZE * (uint32_t)number;
    v2r_set_d(r, 0, RECTANGLE_SIZE * (uint32_t)number);
    v2r_set_a(r, 0, at);
}

static void rectangle_slot_routine(v2r_ctx *r)
{
    rectangle_slot(r, v2r_data(r));
}

/* GET: the rectangle's corners and page kept under its name. Leaves A0 past them. */
static void command_get(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    uint32_t at;

    rectangle_slot(r, d);
    at = v2r_a(r, 0);
    for (unsigned i = 0; i < 5; ++i) {
        wr16(r, at + 2u * i, arg(r, d->script, SCRIPT_ARG1 + 2u * i));
    }
    v2r_set_a(r, 0, at + RECTANGLE_SIZE);
}

/*
 * The address of a pixel of a graphic page: x in D0 (all 32 bits, doubled),
 * y in D1.w, the page in D4.w. Leaves A0 on it, D1 = y * $400 + D0, D4.w = 0.
 */
static void page_address(v2r_ctx *r)
{
    uint32_t address = GRAPHIC_VRAM;
    uint16_t page = (uint16_t)v2r_d(r, 4);
    uint32_t d0 = v2r_d(r, 0) << 1;
    uint32_t d1 = (uint32_t)(uint16_t)v2r_d(r, 1) * PAGE_LINE + d0;

    while (page != 0) {
        address += GRAPHIC_PAGE;
        --page;
    }
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    v2r_set_d16(r, 4, 0);
    v2r_set_a(r, 0, address + d1);
}

/*
 * The registers of a copy, kept as the routine keeps them: lines in A0 (to)
 * and A1 (from), the pixels of a line in A3 and A2, counts in D0-D3.
 */
typedef struct copy_state {
    uint32_t to_line, from_line, to, from;
    uint16_t d0, d1, d2;
    uint32_t d3;
} copy_state;

/*
 * One line of the dissolve: every 8th pixel from a column, groups + 1 times
 * (once more when the column comes before the edge of the last group); in
 * the transparent mode only the pixels that are not 0. Then the next line.
 */
static void dissolve_line(v2r_ctx *r, copy_state *c, uint16_t column, uint16_t edge,
                          bool transparent, bool next_line)
{
    c->d2 = c->d0;
    c->to = c->to_line;
    c->from = c->from_line;
    c->d3 = column;
    if (column < edge) {
        ++c->d2;
    }
    c->d3 <<= 1;
    c->from += (uint32_t)(int32_t)(int16_t)(uint16_t)c->d3;
    c->to += (uint32_t)(int32_t)(int16_t)(uint16_t)c->d3;
    do {
        const uint16_t pixel = rd16(r, c->from);

        if (!transparent || pixel != 0) {
            wr16(r, c->to, pixel);
        }
        c->from += 0x10;
        c->to += 0x10;
    } while (c->d2-- != 0);
    if (next_line) {
        c->to_line += PAGE_LINE;
        c->from_line += PAGE_LINE;
    }
}

/*
 * The rectangle at A0 (x1, y1, x2, y2, page) copied to the place of the
 * arguments (x in the first, y in the second, the page in the fifth), the
 * fourth choosing the dissolve and the third the transparent mode, in
 * supervisor mode, which it leaves.
 */
static void put_rectangle_body(v2r_ctx *r, const display_library *d)
{
    const script_engine *s = d->script;
    const uint32_t rectangle = v2r_a(r, 0);
    const uint16_t x1 = rd16(r, rectangle);
    const uint16_t y1 = rd16(r, rectangle + 2);
    const uint16_t x2 = rd16(r, rectangle + 4);
    const uint16_t y2 = rd16(r, rectangle + 6);
    const uint16_t page = rd16(r, rectangle + 8);
    const uint16_t width = (uint16_t)(x2 - x1 + 1u);
    const uint16_t height = (uint16_t)(y2 - y1 + 1u);
    copy_state c;

    wr16(r, d->put_size, width);
    wr16(r, d->put_size + 2, height);
    v2r_set_d(r, 0, x1);
    v2r_set_d(r, 1, y1);
    v2r_set_d(r, 2, x2);
    v2r_set_d(r, 3, y2);
    v2r_set_d(r, 4, page);
    v2r_set_d16(r, 5, y1);
    v2r_set_d16(r, 6, height);
    v2r_set_a(r, 0, rectangle + RECTANGLE_SIZE);
    page_address(r);
    c.from_line = v2r_a(r, 0);
    v2r_set_d16(r, 0, arg(r, s, SCRIPT_ARG1));
    v2r_set_d16(r, 1, arg(r, s, SCRIPT_ARG2));
    v2r_set_d16(r, 4, arg(r, s, SCRIPT_ARG5));
    page_address(r);
    c.to_line = v2r_a(r, 0);
    c.d3 = v2r_d(r, 3);

    if (arg(r, s, SCRIPT_ARG4) == 0) {
        /* The whole rectangle, line after line. */
        c.d0 = (uint16_t)(width - 1u);
        c.d1 = (uint16_t)(height - 1u);
        do {
            c.d2 = c.d0;
            c.to = c.to_line;
            c.from = c.from_line;
            do {
                wr16(r, c.to, rd16(r, c.from));
                c.from += 2;
                c.to += 2;
            } while (c.d2-- != 0);
            c.to_line += PAGE_LINE;
            c.from_line += PAGE_LINE;
        } while (c.d1-- != 0);
    } else {
        const bool transparent = arg(r, s, SCRIPT_ARG3) != 0;
        const uint16_t phase = (uint16_t)((rd16(r, d->put_phase) + 1u) & 7u);
        const uint32_t order = d->put_orders + 4u * phase;
        uint16_t edge;
        bool odd;

        wr16(r, d->put_phase, phase);
        v2r_set_d(r, 2, (v2r_d(r, 2) & 0xFFFF0000u) << 2 | (uint32_t)phase << 2);
        v2r_set_a(r, 2, order);
        v2r_wr32(r, d->put_columns, v2r_rd32(r, order));
        odd = (height & 1u) != 0;
        wr16(r, d->put_odd, odd ? 0xFF : 0);
        edge = (uint16_t)(width & 7u);
        wr16(r, d->put_edge, edge);
        c.d0 = (uint16_t)((width >> 3) - 1u);
        c.d1 = (uint16_t)((height >> 1) - 1u);
        do {
            dissolve_line(r, &c, rd16(r, d->put_columns), edge, transparent, true);
            dissolve_line(r, &c, rd16(r, d->put_columns + 2), edge, transparent, true);
            c.to = c.to_line;
            c.from = c.from_line;
        } while (c.d1-- != 0);
        if (odd) {
            dissolve_line(r, &c, rd16(r, d->put_columns), edge, transparent, false);
        }
    }
    v2r_set_d16(r, 0, c.d0);
    v2r_set_d16(r, 1, c.d1);
    v2r_set_d16(r, 2, c.d2);
    v2r_set_d(r, 3, c.d3);
    v2r_set_a(r, 0, c.to_line);
    v2r_set_a(r, 1, c.from_line);
    v2r_set_a(r, 2, c.from);
    v2r_set_a(r, 3, c.to);
    script_leave_supervisor(r, s);
}

/* VAL1: the body alone, called by the game with A0 on a rectangle, in supervisor mode. */
static void put_rectangle(v2r_ctx *r)
{
    put_rectangle_body(r, v2r_data(r));
}

/*
 * PUT: the rectangle named copied (see above). VAL1 reads the input first
 * and puts nothing when the cutscene is being skipped.
 */
static void command_put(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    const script_engine *s = d->script;
    uint32_t rectangle;

    if (d->code.read_input != 0) {
        script_enter_supervisor(r, s);
        v2r_set_a(r, 0, v2r_address(r, d->code.read_input));
        v2r_call(r, d->code.read_input);
        script_leave_supervisor(r, s);
        if (rd16(r, d->skip_flag) != 0) {
            return;
        }
    }
    rectangle_slot(r, d);
    rectangle = v2r_a(r, 0);
    v2r_wr32(r, d->put_from, rectangle);
    script_enter_supervisor(r, s);
    v2r_set_a(r, 0, rectangle);
    put_rectangle_body(r, d);
}

/* The address of a pixel of a graphic page, as a routine (D0 x, D1 y, D4 page). */
static void page_address_routine(v2r_ctx *r)
{
    page_address(r);
}

#define CODE(field) offsetof(display_code, field)

const display_routine v2_display_rectangles[] = {
    {CODE(rectangle_slot), rectangle_slot_routine, "display_rectangle_slot", 0, false},
    {CODE(command_get), command_get, "display_GET", 0, false},
    {CODE(command_put), command_put, "display_PUT", 0, false},
    {CODE(put_rectangle), put_rectangle, "display_put_rectangle", 0, false},
    {CODE(page_address), page_address_routine, "display_page_address", 0, false},
};

const size_t v2_display_rectangle_count =
    sizeof v2_display_rectangles / sizeof v2_display_rectangles[0];
