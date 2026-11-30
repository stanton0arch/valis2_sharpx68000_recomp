/*
 * The display services of the cutscenes: waits for the frame, palettes and
 * fades (see display.h).
 *
 * A colour is a word GGGGG RRRRR BBBBB I: green in bits 11-15, red in bits
 * 6-10, blue in bits 1-5, bit 0 the intensity. The library keeps the
 * graphic palette (256 colours) and the text palette (16) in memory; a fade
 * moves each colour shown towards the one kept, one unit of each of its
 * components at a time, and the palettes are written to the video
 * controller at the start of a vertical blank.
 */
#include "valis2/delays.h"
#include "valis2/display.h"
#include "valis2/routines.h"

enum { GRAPHIC_COLOURS = 256, TEXT_COLOURS = 16 };

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

/* ---------------------------------------------------------------------------------------------
 * Waits for the frame
 */

/* Until the display (MFP input port, bit 4 set). */
static void wait_display(v2r_ctx *r)
{
    while ((v2r_rd8(r, MFP_GPIP) & GPIP_VDISP) == 0) {
    }
}

/* Until the vertical blank (bit 4 clear). */
static void wait_blank(v2r_ctx *r)
{
    while ((v2r_rd8(r, MFP_GPIP) & GPIP_VDISP) != 0) {
    }
}

/* The start of the next vertical blank: the display first, then the blank. */
void display_wait_frame(v2r_ctx *r)
{
    wait_display(r);
    wait_blank(r);
}

/* ---------------------------------------------------------------------------------------------
 * Palettes in memory and in the video controller
 */

/*
 * Copies count words; leaves A0 and A1 (from and to, in the order given)
 * past them and D0.w = $FFFF.
 */
static void copy_words(v2r_ctx *r, unsigned from_register, uint32_t from, uint32_t to,
                       unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        wr16(r, to + 2u * i, rd16(r, from + 2u * i));
    }
    v2r_set_a(r, from_register, from + 2u * count);
    v2r_set_a(r, from_register ^ 1u, to + 2u * count);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* The text palette the library starts with. */
static void text_palette_init(v2r_ctx *r)
{
    static const uint16_t colours[TEXT_COLOURS] = {0x0000, 0x0001, 0x07C1, 0x07FF, 0xFFFF, 0xF83F,
                                                   0xFFC1, 0xFFFF, 0x0031, 0x0031, 0x07C1, 0x07FF,
                                                   0x8421, 0xF83F, 0xFFC1, 0xF7BD};
    const display_library *d = v2r_data(r);

    script_enter_supervisor(r, d->script);
    for (unsigned i = 0; i < TEXT_COLOURS; ++i) {
        wr16(r, TEXT_PALETTE + 2u * i, colours[i]);
    }
    v2r_set_a(r, 0, TEXT_PALETTE + 2u * TEXT_COLOURS);
    v2r_set_d16(r, 0, colours[TEXT_COLOURS - 1]);
    script_leave_supervisor(r, d->script);
}

/* The graphic palette in memory cleared (black). Leaves D1.w = $FFFF, A0 past it. */
void display_clear_palette(v2r_ctx *r, const display_library *d)
{

    for (unsigned i = 0; i < GRAPHIC_COLOURS; ++i) {
        wr16(r, d->script->palettes + 2u * i, 0);
    }
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_a(r, 0, d->script->palettes + 2u * GRAPHIC_COLOURS);
}

/* The text palette in memory cleared. Leaves D1.w = 0, A0 past it. */
static void clear_text_palette(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    for (unsigned i = 0; i < TEXT_COLOURS; ++i) {
        wr16(r, d->text_palettes + 2u * i, 0);
    }
    v2r_set_d16(r, 1, 0);
    v2r_set_a(r, 0, d->text_palettes + 2u * TEXT_COLOURS);
}

/* The graphic palette in memory from the library's table, colour 0 black. */
static void palette_from_table(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    const uint32_t palettes = d->script->palettes;

    wr16(r, palettes, 0);
    for (unsigned i = 1; i < GRAPHIC_COLOURS; ++i) {
        wr16(r, palettes + 2u * i, rd16(r, d->palette_table + 2u * i));
    }
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_a(r, 0, d->palette_table + 2u * GRAPHIC_COLOURS);
    v2r_set_a(r, 1, palettes + 2u * GRAPHIC_COLOURS);
}

/* GPACLS: at the next blank, the graphic palette black. Leaves A0 past it. */
void display_clear_graphic_palette(v2r_ctx *r, const display_library *d)
{

    script_enter_supervisor(r, d->script);
    display_wait_frame(r);
    for (unsigned i = 0; i < GRAPHIC_COLOURS; i += 2) {
        v2r_wr32(r, GRAPHIC_PALETTE + 2u * i, 0);
    }
    v2r_set_a(r, 0, GRAPHIC_PALETTE + 2u * GRAPHIC_COLOURS);
    script_leave_supervisor(r, d->script);
}

/* GJALL: at the next blank, the graphic palette from the one in memory. */
static void command_gjall(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    script_enter_supervisor(r, d->script);
    display_wait_frame(r);
    copy_words(r, 0, d->script->palettes, GRAPHIC_PALETTE, GRAPHIC_COLOURS);
    script_leave_supervisor(r, d->script);
}

/* VAL1: at the next blank, the text palette black. Leaves D1 = 0, D0.w = $FFFF, A0 past it. */
static void text_palette_off(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    script_enter_supervisor(r, d->script);
    display_wait_frame(r);
    for (unsigned i = 0; i < TEXT_COLOURS; ++i) {
        wr16(r, TEXT_PALETTE + 2u * i, 0);
    }
    v2r_set_a(r, 0, TEXT_PALETTE + 2u * TEXT_COLOURS);
    v2r_set_d(r, 1, 0);
    v2r_set_d16(r, 0, 0xFFFF);
    script_leave_supervisor(r, d->script);
}

/* ---------------------------------------------------------------------------------------------
 * Fades
 */

/*
 * One unit of a component of the colour shown towards the colour kept: by
 * step when the component (mask) of shown is lower, back by step when it is
 * higher. Leaves the components compared in *x and *y (the shown and the
 * kept), as the routine leaves them in D2 and D3.
 */
static uint16_t towards(uint16_t shown, uint16_t kept, uint16_t mask, uint16_t step,
                        bool unsigned_test, uint16_t *x, uint16_t *y)
{
    const uint16_t a = (uint16_t)(shown & mask);
    const uint16_t b = (uint16_t)(kept & mask);
    bool lower;

    *x = a;
    *y = b;
    if (a == b) {
        return shown;
    }
    /* Blue and red are compared as signed words, green (the top bits) as unsigned. */
    lower = unsigned_test ? a < b : (int16_t)(uint16_t)(a - b) < 0;
    return (uint16_t)(lower ? shown + step : shown - step);
}

/*
 * The colours shown (count words at shown) moved towards those kept (count
 * words at kept, the same order): by steps units of each component (65536
 * for 0) when counted, else by one (the step count, in D4, is then left
 * alone). The intensity bit is set when the kept colour has it, never
 * cleared. Leaves D0.w, D1, D2.w, D3.w, D4.w and the variables as the
 * routine does.
 */
static void fade_colours(v2r_ctx *r, const display_library *d, uint32_t kept, uint32_t shown,
                         unsigned count, bool counted, uint16_t steps)
{
    uint16_t target = 0;
    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t left = 0;
    uint32_t at = 0;
    /* Three components compared and moved for each colour: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 53);

    for (unsigned i = 0; i < count; ++i) {
        uint16_t colour;

        at = shown + 2u * i;
        target = rd16(r, kept + 2u * i);
        v2r_wr32(r, d->fade_entry, kept + 2u * i);
        wr16(r, d->fade_target, target);
        v2r_wr32(r, d->fade_current, at);
        colour = rd16(r, at);
        if ((target & 1u) != 0) {
            colour |= 1u;
        }
        left = counted ? steps : 1;
        do {
            colour = towards(colour, target, 0x003E, 0x0002, false, &x, &y);
            colour = towards(colour, target, 0x07C0, 0x0040, false, &x, &y);
            colour = towards(colour, target, 0xF800, 0x0800, true, &x, &y);
        } while (--left != 0);
        wr16(r, at, colour);
    }
    /* The entry after the last one is read before the loop ends. */
    v2r_wr32(r, d->fade_entry, kept + 2u * count);
    v2r_set_d16(r, 0, rd16(r, kept + 2u * count));
    v2r_set_d(r, 1, (at & 0xFFFF0000u) | target);
    v2r_set_d16(r, 2, x);
    v2r_set_d16(r, 3, y);
    if (counted) {
        v2r_set_d16(r, 4, left);
    }
    v2r_access_cost(r, cost);
}

/*
 * GJIWA, one step: the graphic palette shown, taken at the next blank, moved
 * towards the one in memory by GJIWA's step count, then shown at the blank
 * after.
 */
void display_fade_step(v2r_ctx *r, const display_library *d)
{
    const uint32_t shown = d->palette_shown;

    script_enter_supervisor(r, d->script);
    display_wait_frame(r);
    copy_words(r, 1, GRAPHIC_PALETTE, shown, GRAPHIC_COLOURS);
    fade_colours(r, d, d->script->palettes, shown, GRAPHIC_COLOURS, true,
                 rd16(r, d->script->gjiwa_mode));
    display_wait_frame(r);
    copy_words(r, 0, shown, GRAPHIC_PALETTE, GRAPHIC_COLOURS);
    script_leave_supervisor(r, d->script);
}

/* The text palette shown kept, at the next blank. */
static void text_palette_keep(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    display_wait_frame(r);
    copy_words(r, 0, TEXT_PALETTE, d->palette_shown + 2u * GRAPHIC_COLOURS, TEXT_COLOURS);
}

/* The text palette kept shown again, at the next blank. */
static void text_palette_back(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);

    display_wait_frame(r);
    copy_words(r, 0, d->palette_shown + 2u * GRAPHIC_COLOURS, TEXT_PALETTE, TEXT_COLOURS);
}

/* The text palette shown moved by one unit towards the one in memory. */
static void text_fade(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    const uint32_t shown = d->palette_shown + 2u * GRAPHIC_COLOURS;

    script_enter_supervisor(r, d->script);
    text_palette_keep(r);
    fade_colours(r, d, d->text_palettes, shown, TEXT_COLOURS, false, 1);
    text_palette_back(r);
    script_leave_supervisor(r, d->script);
}

/*
 * VAL1's WAIT(n): reads the input (the cutscene may be skipped), then, unless
 * skipped, a delay loop of n times 16 turns. Leaves D0.w = 0 and D1.b = 0
 * after the loop.
 */
static void command_wait(v2r_ctx *r)
{
    const display_library *d = v2r_data(r);
    uint16_t count;

    script_enter_supervisor(r, d->script);
    v2r_set_a(r, 0, v2r_address(r, d->code.read_input));
    v2r_call(r, d->code.read_input);
    script_leave_supervisor(r, d->script);
    if (rd16(r, d->skip_flag) != 0) {
        return;
    }
    count = rd16(r, d->script->args + SCRIPT_ARG5);
    v2r_set_d16(r, 0, count);
    if (count != 0) {
        v2r_delay(r, delay_script_wait(count));
        v2r_set_d16(r, 0, 0);
        v2r_set_d8(r, 1, 0);
    }
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 *
 * The two waits are not among them: their loop goes back to their first
 * instruction, where the comparisons start, so that each turn would count
 * as a call. They are compared as part of the routines that call them.
 */

static void clear_palette(v2r_ctx *r)
{
    display_clear_palette(r, v2r_data(r));
}

static void clear_graphic_palette(v2r_ctx *r)
{
    display_clear_graphic_palette(r, v2r_data(r));
}

static void fade_step(v2r_ctx *r)
{
    display_fade_step(r, v2r_data(r));
}

#define CODE(field) offsetof(display_code, field)

/* The two waits for the frame loop back to their first instruction: attached while running only. */
const display_routine v2_display_palettes[] = {
    {CODE(wait_display), wait_display, "display_wait_display", 0, true},
    {CODE(wait_blank), wait_blank, "display_wait_blank", 0, true},
    {CODE(text_palette_init), text_palette_init, "display_text_palette_init", 0, false},
    {CODE(clear_palette), clear_palette, "display_clear_palette", 0, false},
    {CODE(clear_text_palette), clear_text_palette, "display_clear_text_palette", 0, false},
    {CODE(palette_from_table), palette_from_table, "display_palette_from_table", 0, false},
    {CODE(clear_graphic_palette), clear_graphic_palette, "display_GPACLS", 0, false},
    {CODE(fade_step), fade_step, "display_GJIWA_step", 0, false},
    {CODE(text_fade), text_fade, "display_text_fade", 0, false},
    {CODE(text_palette_back), text_palette_back, "display_text_palette_back", 0, false},
    {CODE(text_palette_keep), text_palette_keep, "display_text_palette_keep", 0, false},
    {CODE(command_gjall), command_gjall, "display_GJALL", 0, false},
    {CODE(text_palette_off), text_palette_off, "display_text_palette_off", 0, false},
    {CODE(command_wait), command_wait, "display_WAIT", 0, false},
};

const size_t v2_display_palette_count = sizeof v2_display_palettes / sizeof v2_display_palettes[0];
