/*
 * The display services of the cutscenes: graphic pages shown and scrolled,
 * rectangles of text VRAM filled (see display.h).
 *
 * A graphic page is named by its number (0-3); the system calls that show
 * and scroll them take one bit per page. The library keeps the scroll
 * position of each page (x and y from 0 to 511), so that SCROLL can move a
 * page by a step and wrap around.
 */
#include "valis2/display.h"
#include "valis2/routines.h"

enum {
    IOCS_HOME = 0xB3,
    IOCS_VPAGE = 0xB2,
    TEXT_ON = 0x0020, /* video controller R2: the text screen shown */
    SCROLL_WRAP = 0x200
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

/* DIVU.W: remainder in the upper word, quotient in the lower; unchanged on overflow. */
static uint32_t divu(uint32_t dividend, uint16_t divisor)
{
    const uint32_t quotient = dividend / divisor;

    if (quotient > 0xFFFFu) {
        return dividend;
    }
    return (dividend % divisor) << 16 | quotient;
}

/*
 * The bit of a page as the routines make it, by rotating a byte through the
 * extend flag (a ring of 9 bits) page + 1 times, the extend flag set first:
 * bit page for pages 0-7.
 */
static uint8_t page_bit(uint16_t page)
{
    const unsigned at = page % 9u;

    return at < 8 ? (uint8_t)(1u << at) : 0;
}

/* ---------------------------------------------------------------------------------------------
 * Pages shown
 */

/*
 * APAGE(page,on): the page shown or hidden, from the next blank (IOCS
 * _VPAGE with every page shown). Leaves A0 on the routine that leaves
 * supervisor mode (called through it).
 */
static void command_apage(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    const script_engine *s = d->script;
    const uint8_t bit = page_bit(rd16(r, s->args + SCRIPT_ARG5));
    uint16_t shown = rd16(r, d->pages_shown);

    if (rd16(r, s->args + SCRIPT_ARG7) != 0) {
        shown |= bit;
    } else {
        shown = (uint16_t)(shown & ~bit);
    }
    wr16(r, d->pages_shown, shown);
    script_enter_supervisor(r, s);
    display_wait_frame(r);
    v2r_set_d(r, 1, shown);
    v2r_iocs(r, IOCS_VPAGE);
    v2r_set_a(r, 0, v2r_address(r, s->code.leave_supervisor));
    script_leave_supervisor(r, s);
}

/* The text screen hidden or shown (video controller R2). */
static void set_text_shown(v2r_ctx *r, bool shown)
{
    const display_library *d = v2r_data(r);
    const uint16_t control = rd16(r, VIDEO_CONTROL_R2);

    script_enter_supervisor(r, d->script);
    wr16(r, VIDEO_CONTROL_R2, shown ? control | TEXT_ON : (uint16_t)(control & ~TEXT_ON));
    script_leave_supervisor(r, d->script);
}

static void text_off(v2r_ctx *r)
{
    set_text_shown(r, false);
}

static void text_on(v2r_ctx *r)
{
    set_text_shown(r, true);
}

/* ---------------------------------------------------------------------------------------------
 * Scrolling
 */

/* HOME: the page of the scroll arguments back to its origin (IOCS _HOME). */
void display_home(v2r_ctx *r, const display_library *d)
{
    const uint16_t page = rd16(r, d->script->scroll_args);
    const uint32_t position = d->page_scroll + (uint16_t)(page << 2);

    v2r_wr32(r, position, 0);
    v2r_set_a(r, 0, position);
    v2r_set_d(r, 1, page_bit(page));
    v2r_set_d16(r, 2, 0);
    v2r_set_d16(r, 3, 0);
    v2r_iocs(r, IOCS_HOME);
}

/* _HOME with the pages, x and y kept in the variables. */
static void scroll_to(v2r_ctx *r, const display_library *d)
{
    v2r_set_d8(r, 1, v2r_rd8(r, d->home_pages));
    v2r_set_d16(r, 2, rd16(r, d->home_xy));
    v2r_set_d16(r, 3, rd16(r, d->home_xy + 2));
    v2r_iocs(r, IOCS_HOME);
}

/* A scroll position moved by a step, wrapped once into 0-511. */
static void move_position(v2r_ctx *r, uint32_t at, uint16_t step)
{
    int16_t value = (int16_t)(uint16_t)(rd16(r, at) + step);

    if (value > 0x1FF) {
        value = (int16_t)(value - SCROLL_WRAP);
    } else if (value < 0) {
        value = (int16_t)(value + SCROLL_WRAP);
    }
    wr16(r, at, (uint16_t)value);
}

/*
 * SCROLL's routine: the page of the scroll arguments moved by (dx, dy). When
 * the mode is not 0, the part of the page the move brings in view is
 * cleared first (by the routine of the game, not rewritten).
 */
void display_scroll(v2r_ctx *r, const display_library *d)
{
    const uint32_t args = d->script->scroll_args; /* page, dx, dy, mode */
    const uint16_t page = rd16(r, args);
    uint16_t bits = page < 16 ? (uint16_t)(1u << page) : 0;
    uint32_t position = d->home_xy;

    v2r_set_d16(r, 0, 0xFFFF);
    v2r_wr8(r, d->home_pages, (uint8_t)bits);
    /* The pages' positions follow _HOME's x and y, one long per page. */
    do {
        position += 4;
        bits = (uint16_t)((bits & 0xFF00u) | (uint8_t)((uint8_t)bits >> 1));
    } while ((uint8_t)bits != 0);
    v2r_set_d16(r, 1, bits);
    v2r_set_a(r, 0, position);
    if (rd16(r, args + 6) != 0) {
        v2r_call(r, d->code.scroll_clear);
    }
    v2r_set_d16(r, 0, rd16(r, args + 2));
    move_position(r, position, rd16(r, args + 2));
    v2r_set_d16(r, 0, rd16(r, args + 4));
    move_position(r, position + 2, rd16(r, args + 4));
    wr16(r, d->home_xy, rd16(r, position));
    wr16(r, d->home_xy + 2, rd16(r, position + 2));
    v2r_set_a(r, 0, position + 4);
    scroll_to(r, d);
}

/* ---------------------------------------------------------------------------------------------
 * Rectangles of text VRAM
 */

/*
 * One plane of the rectangle: the bits inside it cleared (fill_clear) or set
 * (fill_set), line after line; the first and last bytes of a line keep the
 * bits outside it. A width or a height of 0 counts as 65536.
 */
static void fill_plane(v2r_ctx *r, const display_library *d, bool set)
{
    const uint32_t first = v2r_rd32(r, d->fill_at);
    const uint8_t left = v2r_rd8(r, d->fill_masks);
    const uint8_t right = v2r_rd8(r, d->fill_masks + 2);
    const uint16_t width = rd16(r, d->fill_width);
    uint16_t lines = rd16(r, d->fill_height);
    uint32_t line = first;
    uint32_t at = first;
    uint8_t last = 0;
    /* A byte written, a count down and a branch each turn: more than the usual copy. */
    const unsigned cost = v2r_access_cost(r, 23);

    do {
        uint16_t bytes = width;

        at = line;
        v2r_wr8(r, at, set ? (uint8_t)(v2r_rd8(r, at) | left) : (uint8_t)(v2r_rd8(r, at) & ~left));
        ++at;
        do {
            v2r_wr8(r, at++, set ? 0xFF : 0x00);
        } while (--bytes != 0);
        last = set ? (uint8_t)(v2r_rd8(r, at) | right) : (uint8_t)(v2r_rd8(r, at) & ~right);
        v2r_wr8(r, at++, last);
        line += TEXT_LINE;
    } while (--lines != 0);
    v2r_set_a(r, 0, at);
    v2r_set_a(r, 1, line);
    v2r_set_d16(r, 2, 0xFFFF);
    if (set) {
        v2r_set_d16(r, 0, 0xFFFF);
        v2r_set_d8(r, 1, right);
    } else {
        v2r_set_d16(r, 0, (uint16_t)(0xFF00u | last));
        v2r_set_d8(r, 1, (uint8_t)~right);
    }
    v2r_access_cost(r, cost);
}

static void fill_clear(v2r_ctx *r)
{
    fill_plane(r, v2r_data(r), false);
}

static void fill_set(v2r_ctx *r)
{
    fill_plane(r, v2r_data(r), true);
}

/*
 * TFILL's routine: the text VRAM rectangle (x1, y1)-(x2, y2), x in dots, y
 * in lines, filled with a colour: in each of the four planes, the bits set
 * where the colour has its bit, cleared elsewhere. The masks of the edges
 * are made as the routine makes them, with its quirks (a right edge on a
 * byte boundary gives a full byte).
 */
/* A byte whose low (high) bits are set, as many as the turns of the loop that makes it. */
static uint8_t low_bits(uint32_t turns)
{
    return turns >= 8 ? 0xFF : (uint8_t)((1u << turns) - 1u);
}

static uint8_t high_bits(uint32_t turns)
{
    return turns >= 8 ? 0xFF : (uint8_t)(0xFF00u >> turns);
}

void display_fill(v2r_ctx *r, const display_library *d)
{
    const uint32_t args = d->script->fill_args; /* x1, y1, x2, y2, colour */
    const uint16_t x1 = rd16(r, args);
    const uint16_t y1 = rd16(r, args + 2);
    const uint16_t x2 = rd16(r, args + 4);
    const uint16_t y2 = rd16(r, args + 6);
    uint32_t d0;
    uint32_t d1;
    uint32_t d4;
    uint32_t plane;

    script_enter_supervisor(r, d->script);
    /*
     * The edges' masks, from x1 % 8 and x2 % 8 (the divisions take the
     * upper words of D0 and D1 along, as the routine's do).
     */
    d0 = divu((v2r_d(r, 0) & 0xFFFF0000u) | x1, 8) >> 16;
    d1 = (v2r_d(r, 1) & 0xFFFF0000u) | (uint16_t)(7u - d0);
    d0 = (d0 & 0xFFFFFF00u) | low_bits((uint16_t)d1 + 1u);
    v2r_wr8(r, d->fill_masks, (uint8_t)d0);
    d1 = divu((d1 & 0xFFFF0000u) | x2, 8) >> 16;
    d1 = (d1 & 0xFFFF0000u) | (uint16_t)(d1 - 1u);
    d0 = (d0 & 0xFFFFFF00u) | high_bits((uint16_t)d1 + 1u);
    v2r_wr8(r, d->fill_masks + 2, (uint8_t)d0);
    d1 |= 0xFFFFu;
    /* Whole bytes between the edges, lines. */
    d0 = ((d0 & 0xFFFF0000u) | (uint16_t)(x2 - x1 + 1u)) >> 3;
    wr16(r, d->fill_width, (uint16_t)d0);
    wr16(r, d->fill_height, (uint16_t)(y2 - y1 + 1u));
    /* The first byte in plane 0. */
    d0 = (uint32_t)y1 * TEXT_LINE;
    d1 = divu((d1 & 0xFFFF0000u) | x1, 8) & 0xFFFFu;
    plane = TEXT_VRAM + d1 + d0;
    v2r_wr32(r, d->fill_at, plane);
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    /* Each plane set where the colour has its bit, cleared elsewhere. */
    d4 = (v2r_d(r, 4) & 0xFFFF0000u) | rd16(r, args + 8);
    for (unsigned p = 0; p < 4; ++p) {
        const bool set = (d4 & 1u) != 0;

        d4 >>= 1;
        v2r_set_d(r, 4, d4);
        fill_plane(r, d, set);
        plane = v2r_rd32(r, d->fill_at) + TEXT_PLANE;
        v2r_wr32(r, d->fill_at, plane);
    }
    v2r_set_a(r, 0, plane);
    v2r_set_d16(r, 3, 0xFFFF);
    script_leave_supervisor(r, d->script);
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

static void home(v2r_ctx *r)
{
    display_home(r, v2r_data(r));
}

static void scroll(v2r_ctx *r)
{
    display_scroll(r, v2r_data(r));
}

static void fill(v2r_ctx *r)
{
    display_fill(r, v2r_data(r));
}

static void scroll_to_routine(v2r_ctx *r)
{
    scroll_to(r, v2r_data(r));
}

#define CODE(field) offsetof(display_code, field)

const display_routine v2_display_pages[] = {
    {CODE(command_apage), command_apage, "display_APAGE", 0, false},
    {CODE(text_off), text_off, "display_text_off", 0, false},
    {CODE(text_on), text_on, "display_text_on", 0, false},
    {CODE(home), home, "display_home", 0, false},
    {CODE(scroll), scroll, "display_scroll", 0, false},
    {CODE(scroll_to), scroll_to_routine, "display_scroll_to", 0, false},
    {CODE(fill), fill, "display_fill", 0, false},
    {CODE(fill_clear), fill_clear, "display_fill_clear", 0, false},
    {CODE(fill_set), fill_set, "display_fill_set", 0, false},
};

const size_t v2_display_page_count = sizeof v2_display_pages / sizeof v2_display_pages[0];
