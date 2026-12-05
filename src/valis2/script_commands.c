/*
 * The script engine of the cutscenes: the flow of a script and the commands.
 *
 * A command reads its arguments from the argument block (script.h). The
 * commands that move to another line set the line pointer and the "jumped"
 * flag, so that the interpreter does not go on to the next line. Many
 * commands only pass their arguments to the display or sound routines that
 * do the work, rewritten too (display.h, sound.h); BGMASK's is called as
 * it is (v2r_call).
 */
#include "valis2/delays.h"
#include "valis2/display.h"
#include "valis2/opening_parts.h"
#include "valis2/routines.h"
#include "valis2/script.h"

enum { CR = 0x0D, LF = 0x0A, LINE = 0xFE, JUMPED = 0xFF };

enum {
    COMMAND_WHILE = 5,
    COMMAND_ENDWHILE = 6,
    COMMAND_IF = 7,
    COMMAND_ENDIF = 8,
    COMMAND_LABEL = 22 /* "*" */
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

/* The line now run is another one: the interpreter does not move on. */
static void jump_to(v2r_ctx *r, const script_engine *s, uint32_t line)
{
    v2r_wr32(r, s->line, line);
    wr16(r, s->jumped, JUMPED);
}

/* ---------------------------------------------------------------------------------------------
 * Flow
 */

/*
 * From the line being run (a block's opening command), the compiled line of
 * the command that closes the block, nested blocks passed over. Leaves A0
 * after that command's number, D0.b = the number.
 */
static void skip_block(v2r_ctx *r, const script_engine *s, uint8_t open, uint8_t close)
{
    uint32_t at = v2r_rd32(r, s->line);
    int16_t depth = 0;
    uint8_t command;

    for (;;) {
        while (v2r_rd8(r, at++) != LINE) {
        }
        command = v2r_rd8(r, at++);
        if (command == open) {
            ++depth;
        } else if (command == close && --depth == 0) {
            break;
        }
    }
    wr16(r, s->depth, (uint16_t)depth);
    v2r_set_d8(r, 0, command);
    v2r_set_a(r, 0, at);
}

/*
 * Back from the line being run (a block's closing command) to the compiled
 * line of the command that opens the block, nested blocks passed over.
 * Leaves A0 on that line, A2 on the line run, D0.b = the opening command.
 */
static void back_to_block(v2r_ctx *r, const script_engine *s, uint8_t open, uint8_t close)
{
    const uint32_t from = v2r_rd32(r, s->line);
    uint32_t at = from;
    int16_t depth = 1;
    uint8_t command;

    for (;;) {
        while (v2r_rd8(r, --at) != LINE) {
        }
        command = v2r_rd8(r, at + 1u);
        if (command == close) {
            ++depth;
        } else if (command == open && --depth == 0) {
            break;
        }
    }
    wr16(r, s->depth, 0);
    v2r_set_d8(r, 0, command);
    v2r_set_a(r, 0, at);
    v2r_set_a(r, 2, from);
}

/* After a block skipped: the line that follows the closing command. */
static void past_block(v2r_ctx *r, const script_engine *s)
{
    v2r_set_a(r, 1, s->line_end);
    script_skip_past(r, s->line_end);
    jump_to(r, s, v2r_a(r, 0));
}

static void skip_while(v2r_ctx *r)
{
    skip_block(r, v2r_data(r), COMMAND_WHILE, COMMAND_ENDWHILE);
}

static void skip_if(v2r_ctx *r)
{
    skip_block(r, v2r_data(r), COMMAND_IF, COMMAND_ENDIF);
}

static void back_to_while(v2r_ctx *r)
{
    back_to_block(r, v2r_data(r), COMMAND_WHILE, COMMAND_ENDWHILE);
}

/* WHILE condition: the lines up to ENDWHILE run while it holds. */
static void command_while(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    v2r_wr32(r, s->loop_line, v2r_rd32(r, s->line));
    script_condition(r, s);
    if (rd16(r, s->condition) != 0) {
        return;
    }
    skip_block(r, s, COMMAND_WHILE, COMMAND_ENDWHILE);
    past_block(r, s);
}

/* ENDWHILE: back to its WHILE, which tests its condition again. */
static void command_endwhile(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    back_to_block(r, s, COMMAND_WHILE, COMMAND_ENDWHILE);
    jump_to(r, s, v2r_a(r, 0));
}

/* IF condition: the lines up to ENDIF run when it holds. */
static void command_if(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    script_condition(r, s);
    if (rd16(r, s->condition) != 0) {
        return;
    }
    skip_block(r, s, COMMAND_IF, COMMAND_ENDIF);
    past_block(r, s);
}

/* ENDIF, ";" (a comment), "*" (a label) and a few others do nothing when run. */
static void command_nothing(v2r_ctx *r)
{
    (void)r;
}

/* END: the script ends after this line. */
static void command_end(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->ended, 0xFF);
}

/*
 * GOSUB *NAME: on to the label line "*NAME", the line after this one kept
 * to return to. A line is a label when its compiled form starts with $FE
 * and the label command, followed by the name up to CR exactly. Leaves A0
 * on the return line's place in the return stack, A1 on that line, A2 and
 * A1 at the ends of the names compared, A3 on the label line.
 */
static void gosub(v2r_ctx *r, const script_engine *s)
{
    uint32_t name = v2r_rd32(r, s->line);
    uint32_t at;
    uint32_t label;
    uint32_t a2;
    uint32_t slot;
    uint32_t after;
    uint16_t calls;

    while (v2r_rd8(r, name++) != '*') {
    }
    /* Line after line: the search goes on from where the last comparison stopped. */
    at = name;
    for (;;) {
        bool same = true;

        a2 = name;
        while (v2r_rd8(r, at++) != CR) {
        }
        while (v2r_rd8(r, at++) != LF) {
        }
        label = at;
        if (v2r_rd8(r, at++) != LINE || v2r_rd8(r, at++) != COMMAND_LABEL) {
            continue;
        }
        while (v2r_rd8(r, a2) != CR) {
            if (v2r_rd8(r, at++) != v2r_rd8(r, a2++)) {
                --at; /* the letter that differs is where the search goes on */
                same = false;
                break;
            }
        }
        if (same && v2r_rd8(r, at) == CR) {
            break;
        }
    }
    calls = (uint16_t)(rd16(r, s->calls) + 1u);
    wr16(r, s->calls, calls);
    v2r_set_d16(r, 0, calls);
    v2r_set_d(r, 0, v2r_d(r, 0) << 2);
    slot = s->returns + (uint32_t)(int32_t)(int16_t)(uint16_t)v2r_d(r, 0);
    after = v2r_rd32(r, s->line);
    while (v2r_rd8(r, after++) != CR) {
    }
    while (v2r_rd8(r, after++) != LF) {
    }
    v2r_wr32(r, slot, after);
    jump_to(r, s, label);
    v2r_set_a(r, 0, slot);
    v2r_set_a(r, 1, after);
    v2r_set_a(r, 2, a2);
    v2r_set_a(r, 3, label);
}

static void command_gosub(v2r_ctx *r)
{
    /* Its search loops test each byte of the script: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 22);

    gosub(r, v2r_data(r));
    v2r_access_cost(r, cost);
}

/* RETURN: back to the line after the last GOSUB. */
static void command_return(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);
    const uint16_t calls = rd16(r, s->calls);
    uint32_t slot;

    v2r_set_d16(r, 0, calls);
    v2r_set_d(r, 0, v2r_d(r, 0) << 2);
    slot = s->returns + (uint32_t)(int32_t)(int16_t)(uint16_t)v2r_d(r, 0);
    v2r_set_a(r, 0, slot);
    v2r_wr32(r, s->line, v2r_rd32(r, slot));
    wr16(r, s->calls, (uint16_t)(calls - 1u));
    wr16(r, s->jumped, JUMPED);
}

/* SEIGYO: on to the line after the next ENDSEI (the block between is not run in order). */
static void command_seigyo(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    v2r_set_a(r, 0, v2r_rd32(r, s->line));
    v2r_set_a(r, 1, s->endsei_line);
    script_skip_past(r, s->endsei_line);
    past_block(r, s);
}

/* ---------------------------------------------------------------------------------------------
 * Supervisor mode, cursor
 */

/* The video registers and memories are reached in supervisor mode (IOCS _B_SUPER). */
void script_enter_supervisor(v2r_ctx *r, const script_engine *s)
{
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, 0x81);
    v2r_wr32(r, s->saved_ssp, v2r_d(r, 0));
}

void script_leave_supervisor(v2r_ctx *r, const script_engine *s)
{
    v2r_set_a(r, 1, v2r_rd32(r, s->saved_ssp));
    v2r_iocs(r, 0x81);
}

static void enter_supervisor_routine(v2r_ctx *r)
{
    script_enter_supervisor(r, v2r_data(r));
}

static void leave_supervisor_routine(v2r_ctx *r)
{
    script_leave_supervisor(r, v2r_data(r));
}

/* CURON, CUROFF: the text cursor (IOCS _B_CURON, _B_CUROFF). */
static void cursor_on(v2r_ctx *r)
{
    v2r_iocs(r, 0x1E);
}

static void cursor_off(v2r_ctx *r)
{
    v2r_iocs(r, 0x1F);
}

/* ---------------------------------------------------------------------------------------------
 * Graphics, palettes, text
 */

/*
 * Clears a graphic page (its 512 KiB of words), page n at $C00000 + n *
 * $80000. Leaves A0 past it, D0 and A1 as leaving supervisor mode does.
 */
static void clear_page(v2r_ctx *r, const script_engine *s)
{
    const uint16_t page = rd16(r, s->clear_page);
    const uint32_t base = 0xB80000u + 0x80000u * ((uint32_t)page + 1u);

    script_enter_supervisor(r, s);
    {
        /* `clr.w (a0)+` and a count down each word: 30 cycles a word. */
        const unsigned cost = v2r_access_cost(r, 30);

        for (uint32_t i = 0; i < 0x40000u; ++i) {
            wr16(r, base + 2u * i, 0);
        }
        v2r_access_cost(r, cost);
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, base + 0x80000u);
    v2r_set_d(r, 0, 0);
    script_leave_supervisor(r, s);
}

static void clear_page_routine(v2r_ctx *r)
{
    clear_page(r, v2r_data(r));
}

/* GCLS(page): clears that graphic page. */
static void command_gcls(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->clear_page, arg(r, s, SCRIPT_ARG5));
    clear_page(r, s);
}

/* GPASET(colour,index): one colour of the graphic palette. */
static void command_gpaset(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);
    const uint32_t address = 0xE82000u + (uint16_t)(arg(r, s, SCRIPT_ARG7) << 1);

    script_enter_supervisor(r, s);
    v2r_set_d(r, 0, (uint16_t)(arg(r, s, SCRIPT_ARG7) << 1));
    v2r_set_a(r, 0, address);
    v2r_set_d16(r, 1, arg(r, s, SCRIPT_ARG5));
    wr16(r, address, arg(r, s, SCRIPT_ARG5));
    script_leave_supervisor(r, s);
}

/*
 * WAIT(n): a delay loop of n times 16 turns (GLANG's: the key looked at
 * meanwhile when the opening is passed over a part at a time,
 * opening_parts.h). Leaves D0.w = 0 and, when n is not 0, D1.b = 0.
 */
static void command_wait(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);
    const uint16_t count = arg(r, s, SCRIPT_ARG5);

    v2r_set_d16(r, 0, 0);
    if (count != 0) {
        opening_wait(r, delay_script_wait(count));
        v2r_set_d8(r, 1, 0);
    }
}

/* GHSET(colour,index): one colour of the palette kept in memory. */
static void command_ghset(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);
    const uint16_t offset = (uint16_t)(arg(r, s, SCRIPT_ARG7) << 1);
    const uint32_t address = s->palettes + (uint32_t)(int32_t)(int16_t)offset;

    v2r_set_d16(r, 0, offset);
    v2r_set_d16(r, 1, arg(r, s, SCRIPT_ARG5));
    v2r_set_a(r, 0, address);
    wr16(r, address, arg(r, s, SCRIPT_ARG5));
}

/* Copies 256 palette words; leaves D0.w = $FFFF, A0 and A1 past them. */
static void copy_palette(v2r_ctx *r, uint32_t to, uint32_t from)
{
    for (uint32_t i = 0; i < 0x200u; i += 2) {
        wr16(r, to + i, rd16(r, from + i));
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, to + 0x200u);
    v2r_set_a(r, 1, from + 0x200u);
}

/* GHSETM(bank): the palette in memory from one of the banks kept. */
static void command_ghsetm(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);
    const uint32_t shifted = ((v2r_d(r, 0) & 0xFFFF0000u) | arg(r, s, SCRIPT_ARG5)) << 9;

    v2r_set_d(r, 0, shifted);
    copy_palette(r, s->palettes, s->palette_banks + (uint32_t)(int32_t)(int16_t)shifted);
}

/* The palette in memory kept aside, and put back. */
static void keep_palette(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    copy_palette(r, s->palette_kept, s->palettes);
}

static void restore_palette(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    copy_palette(r, s->palettes, s->palette_kept);
}

/* MOJIC(colour): the colour of the texts drawn. */
static void command_mojic(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->text_colour, arg(r, s, SCRIPT_ARG5));
}

/* TSCROLL: the text screen one line further down (of 1024, then from the top). */
static void command_tscroll(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);
    uint16_t y = (uint16_t)(rd16(r, s->text_scroll_y) + 1u);

    if (y == 0x400) {
        y = 0;
    }
    wr16(r, s->text_scroll_y, y);
    v2r_set_d16(r, 1, 8);
    v2r_set_d16(r, 2, rd16(r, s->text_scroll_x));
    v2r_set_d16(r, 3, y);
    v2r_iocs(r, 0x1D); /* _SCROLL of the text screen */
}

/* ---------------------------------------------------------------------------------------------
 * Commands that hand their arguments over
 */

/* SCROLL(x,y,page,mode): a graphic page scrolled to (x, y). */
static void command_scroll(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->scroll_args + 2, arg(r, s, SCRIPT_ARG1));
    wr16(r, s->scroll_args + 4, arg(r, s, SCRIPT_ARG2));
    wr16(r, s->scroll_args + 0, arg(r, s, SCRIPT_ARG5));
    wr16(r, s->scroll_args + 6, arg(r, s, SCRIPT_ARG7));
    display_scroll(r, s->display);
}

/* HOME(page): a graphic page back to its origin. */
static void command_home(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->scroll_args + 0, arg(r, s, SCRIPT_ARG5));
    display_home(r, s->display);
}

/* TFILL(x1,y1,x2,y2,colour): a rectangle of the text screen filled. */
static void command_tfill(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->fill_args + 0, arg(r, s, SCRIPT_ARG1));
    v2r_set_d16(r, 0, arg(r, s, SCRIPT_ARG2));
    wr16(r, s->fill_args + 2, arg(r, s, SCRIPT_ARG2));
    wr16(r, s->fill_args + 4, arg(r, s, SCRIPT_ARG3));
    v2r_set_d16(r, 0, arg(r, s, SCRIPT_ARG4));
    wr16(r, s->fill_args + 6, arg(r, s, SCRIPT_ARG4));
    wr16(r, s->fill_args + 8, arg(r, s, SCRIPT_ARG7));
    display_fill(r, s->display);
}

/* MSTART(music,loop): a music started, looped when the second argument is not 0. */
static void command_mstart(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->music_number, arg(r, s, SCRIPT_ARG5));
    v2r_wr8(r, s->music_loop, arg(r, s, SCRIPT_ARG7) != 0 ? 0xFF : 0);
    s->sound->music_start(r, v2r_a(r, 7) - 4);
}

/* MOFF: the music stopped. */
static void command_moff(v2r_ctx *r)
{
    ((const script_engine *)v2r_data(r))->sound->music_stop(r, v2r_a(r, 7) - 4);
}

/* MMACHI(n): waits for the music to reach a point. */
static void command_mmachi(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->music_wait, arg(r, s, SCRIPT_ARG5));
    s->sound->music_wait(r, v2r_a(r, 7) - 4);
}

/* MKOUKA(n): a sound effect. */
static void command_mkouka(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->effect_number, arg(r, s, SCRIPT_ARG5));
    s->sound->effect(r, v2r_a(r, 7) - 4);
}

/* MKLOAD(n): sound effects loaded. */
static void command_mkload(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->effects_loaded, arg(r, s, SCRIPT_ARG5));
    s->sound->effects_load(r, v2r_a(r, 7) - 4);
}

/* MLOOP(on): whether the music loops. */
static void command_mloop(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    v2r_wr8(r, s->music_loop, arg(r, s, SCRIPT_ARG5) != 0 ? 0xFF : 0);
}

/* MFOUT: the music faded out. */
static void command_mfout(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    v2r_wr8(r, s->fade_flag, 0xFF);
    s->sound->fade_out(r, v2r_a(r, 7) - 4);
}

/* FMKOUKA(a,b): an FM sound effect. */
static void command_fmkouka(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    v2r_set_d16(r, 0, arg(r, s, SCRIPT_ARG7));
    v2r_set_d16(r, 1, arg(r, s, SCRIPT_ARG5));
    wr16(r, s->fm_effect_args + 0, arg(r, s, SCRIPT_ARG7));
    wr16(r, s->fm_effect_args + 2, arg(r, s, SCRIPT_ARG5));
    s->sound->fm_effect(r, v2r_a(r, 7) - 4);
}

/* GHENCLS, GPACLS: graphic effects done by their routines. */
static void command_ghencls(v2r_ctx *r)
{
    display_clear_palette(r, ((const script_engine *)v2r_data(r))->display);
}

static void command_gpacls(v2r_ctx *r)
{
    display_clear_graphic_palette(r, ((const script_engine *)v2r_data(r))->display);
}

/* GJIWA(steps,mode): an effect routine run once per step. */
static void command_gjiwa(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);
    uint16_t steps = arg(r, s, SCRIPT_ARG1);

    wr16(r, s->gjiwa_mode, arg(r, s, SCRIPT_ARG5));
    wr16(r, s->gjiwa_steps, steps);
    while (steps != 0) {
        display_fade_step(r, s->display);
        steps = (uint16_t)(rd16(r, s->gjiwa_steps) - 1u);
        wr16(r, s->gjiwa_steps, steps);
    }
}

/*
 * WINDOW(x1,y1,x2,y2): a text window opened and drawn. With the writer of a
 * language's script (VAL1, display.h), WINDOW(x1,y1,x2,y2,0) has no
 * background.
 */
static void command_window(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);
    const display_library *d = s->display;

    for (unsigned i = 0; i < 4; ++i) {
        wr16(r, s->window_args + 2u * i, arg(r, s, SCRIPT_ARG1 + 2u * i));
    }
    wr16(r, s->window_flag, 0);
    wr16(r, s->window_mode, 1);
    display_window_open(r, d);
    if (d == &v2_display_val1 && display_language_writer(d) && arg(r, s, SCRIPT_ARG5) == 0) {
        const uint16_t kept = rd16(r, d->back_when);

        wr16(r, d->back_when, 0);
        display_window_define(r, d);
        wr16(r, d->back_when, kept);
        return;
    }
    display_window_define(r, d);
}

/* BGMASK(x1,y1,x2,y2,on): a mask of the background screen. */
static void command_bgmask(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    for (unsigned i = 0; i < 4; ++i) {
        wr16(r, s->bgmask_args + 2u + 2u * i, arg(r, s, SCRIPT_ARG1 + 2u * i));
    }
    if (arg(r, s, SCRIPT_ARG5) != 0) {
        wr16(r, s->args + SCRIPT_ARG5, 1);
    }
    wr16(r, s->bgmask_args, arg(r, s, SCRIPT_ARG5));
    v2r_call(r, s->code.bgmask_routine);
}

/*
 * SCROLLM(x,y,steps,delay,pages): SCROLL for each graphic page whose bit is
 * set in pages (bit 4 for page 3 down to bit 1 for page 0), steps times,
 * with a delay loop of delay times 101 turns after each step.
 */
static void command_scrollm(v2r_ctx *r)
{
    const script_engine *s = v2r_data(r);

    wr16(r, s->scrollm_pages, arg(r, s, SCRIPT_ARG5));
    while (arg(r, s, SCRIPT_ARG3) != 0) {
        uint16_t delay;

        wr16(r, s->scrollm_bit, 4);
        do {
            const uint16_t bit = rd16(r, s->scrollm_bit);
            const uint16_t pages = rd16(r, s->scrollm_pages);

            v2r_set_d16(r, 0, (uint16_t)(pages >> bit));
            v2r_set_d16(r, 1, bit);
            if (bit != 0 && ((pages >> (bit - 1u)) & 1u) != 0) {
                v2r_set_d16(r, 1, (uint16_t)(bit - 1u));
                wr16(r, s->args + SCRIPT_ARG5, (uint16_t)(bit - 1u));
                command_scroll(r);
            }
            wr16(r, s->scrollm_bit, (uint16_t)(rd16(r, s->scrollm_bit) - 1u));
        } while (rd16(r, s->scrollm_bit) != 0);
        delay = arg(r, s, SCRIPT_ARG4);
        v2r_set_d16(r, 0, delay);
        if (delay != 0) {
            v2r_delay(r, delay_nop_loops(delay, 0x64));
            v2r_set_d16(r, 0, 0xFFFF);
            v2r_set_d16(r, 1, 0xFFFF);
        }
        wr16(r, s->args + SCRIPT_ARG3, (uint16_t)(arg(r, s, SCRIPT_ARG3) - 1u));
    }
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

#define CODE(field) offsetof(script_code, field)

const script_routine v2_script_commands[] = {
    {CODE(skip_while), skip_while, "script_skip_while", 0},
    {CODE(skip_if), skip_if, "script_skip_if", 0},
    {CODE(back_to_while), back_to_while, "script_back_to_while", 0},
    {CODE(command_while), command_while, "script_WHILE", 0},
    {CODE(command_endwhile), command_endwhile, "script_ENDWHILE", 0},
    {CODE(command_if), command_if, "script_IF", 0},
    {CODE(command_endif), command_nothing, "script_ENDIF", 0},
    {CODE(command_comment), command_nothing, "script_comment", 0},
    {CODE(command_label), command_nothing, "script_label", 0},
    {CODE(command_buns), command_nothing, "script_BUNS", 0},
    {CODE(command_bune), command_nothing, "script_BUNE", 0},
    {CODE(command_endsm), command_nothing, "script_ENDSM", 0},
    {CODE(command_end), command_end, "script_END", 0},
    {CODE(command_gosub), command_gosub, "script_GOSUB", 0},
    {CODE(command_return), command_return, "script_RETURN", 0},
    {CODE(command_seigyo), command_seigyo, "script_SEIGYO", 0},
    {CODE(enter_supervisor), enter_supervisor_routine, "script_enter_supervisor", 0},
    {CODE(leave_supervisor), leave_supervisor_routine, "script_leave_supervisor", 0},
    {CODE(cursor_on), cursor_on, "script_cursor_on", 0},
    {CODE(cursor_off), cursor_off, "script_cursor_off", 0},
    {CODE(command_curon), cursor_on, "script_CURON", 0},
    {CODE(command_curoff), cursor_off, "script_CUROFF", 0},
    {CODE(clear_page), clear_page_routine, "script_clear_page", 0},
    {CODE(command_gcls), command_gcls, "script_GCLS", 0},
    {CODE(command_gpaset), command_gpaset, "script_GPASET", 0},
    {CODE(command_wait), command_wait, "script_WAIT", 0},
    {CODE(command_ghset), command_ghset, "script_GHSET", 0},
    {CODE(command_ghsetm), command_ghsetm, "script_GHSETM", 0},
    {CODE(keep_palette), keep_palette, "script_keep_palette", 0},
    {CODE(restore_palette), restore_palette, "script_restore_palette", 0},
    {CODE(command_mojic), command_mojic, "script_MOJIC", 0},
    {CODE(command_tscroll), command_tscroll, "script_TSCROLL", 0},
    {CODE(command_scroll), command_scroll, "script_SCROLL", 0},
    {CODE(command_home), command_home, "script_HOME", 0},
    {CODE(command_tfill), command_tfill, "script_TFILL", 0},
    {CODE(command_mstart), command_mstart, "script_MSTART", 0},
    {CODE(command_moff), command_moff, "script_MOFF", 0},
    {CODE(command_mmachi), command_mmachi, "script_MMACHI", 0},
    {CODE(command_mkouka), command_mkouka, "script_MKOUKA", 0},
    {CODE(command_mkload), command_mkload, "script_MKLOAD", 0},
    {CODE(command_mloop), command_mloop, "script_MLOOP", 0},
    {CODE(command_mfout), command_mfout, "script_MFOUT", 0},
    {CODE(command_fmkouka), command_fmkouka, "script_FMKOUKA", 0},
    {CODE(command_ghencls), command_ghencls, "script_GHENCLS", 0},
    {CODE(command_gpacls), command_gpacls, "script_GPACLS", 0},
    {CODE(command_gjiwa), command_gjiwa, "script_GJIWA", 0},
    {CODE(command_window), command_window, "script_WINDOW", 0},
    {CODE(command_bgmask), command_bgmask, "script_BGMASK", 0},
    {CODE(command_scrollm), command_scrollm, "script_SCROLLM", 0},
};

const size_t v2_script_command_count = sizeof v2_script_commands / sizeof v2_script_commands[0];
