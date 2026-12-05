/*
 * The cutscene engine's routines left over from script.c and the display
 * library (game.h), in both copies (GLANG, VAL1), and VAL1's script runner.
 *
 *  - the runner (VAL1): the script read (from the disk, or already in text
 *    VRAM), compiled, then run line after line: each line's arguments read,
 *    its command called through the table of the 54 commands, up to END or a
 *    key (the magic key skips the cutscene; F5, at the opening, asks for the
 *    music mode); the screen faded out at the end;
 *  - the picture commands: a picture (files IPL.*) loaded at (x, y) of a
 *    graphic page, under a name of 8 letters;
 *  - MODE: the screen mode (IOCS _CRTMOD, the graphics cleared);
 *  - TOKUSHU, the special effects: two pages scrolled while rectangles are
 *    cut from one and put on the other (a picture unrolled), rectangles
 *    filled in a dissolve (IOCS _FILL), a picture zoomed out step by step (a
 *    scaling copy whose column steps the game writes into its own code), a
 *    sample played (RENO.SMP), the text shown or hidden, the music;
 *  - BGMASK: a rectangle of BG cells set to a pattern of colour 1, over the
 *    graphics (IOCS _SP_INIT, _SP_DEFCG, _BGCTRLST, _BGTEXTST);
 *  - the window scrolled up a line (text VRAM copied on three planes at
 *    once), the wait for RETURN when a window is full (its marks drawn, the
 *    colour 10 cycled meanwhile), the part of a page a scroll brings in view
 *    cleared, a picture of words drawn with its lines doubled.
 *
 * The runner notes its phase (phase.h) as it starts and each time it reads
 * the keys: the opening in GLANG, a cutscene in VAL1. The opening's runner
 * may pass it over a part at a time (opening_parts.h).
 */
#include <stddef.h>
#include <string.h>

#include "base/log.h"
#include "valis2/delays.h"
#include "valis2/display.h"
#include "valis2/game.h"
#include "valis2/opening_parts.h"
#include "valis2/phase.h"
#include "valis2/routines.h"
#include "valis2/script.h"

/* The entries of the routines in one copy (0: not in that copy). */
typedef struct cutscene_code {
    uint32_t text_cleared, text_clear, r21_all_planes, r21_off, delay, keys, picture, command_mode,
        picture_slide, fill_rectangle, picture_kept, tokushu, effect_unroll, effect_dissolve,
        effect_pages, effect_music, effect_sound, sample, effect_zoom, zoom_pages_call, zoom_call,
        pages, pages_fill, pages_get_all, pages_put_all, pages_home, pages_scroll_start,
        pages_scroll_step, pages_get, pages_put, unroll, unroll_start, dissolve, dissolve_pass,
        dissolve_wait, dissolve_four, dissolve_1, dissolve_2, dissolve_3, dissolve_4, dissolve_fill,
        unroll_scroll_1, unroll_scroll_2, unroll_get, unroll_put, unroll_next, unroll_count,
        unroll_fill, palette_bank, mode_4_cleared, mode_4, graphics_cleared, wait_page,
        colour_cycle, text_scroll, picture_rows, scroll_clear, zoom, zoom_pages, sp_on,
        bgmask_screen, bgmask, bgmask_cells, bg_cell, bg_control, bg_patterns, bg_palette, super_on,
        super_off;
    /* The runner: the script run (both), VAL1's own, the opening's start (GLANG). */
    uint32_t interpret, run, variables_cleared, script_file, mode_8_cleared, mode_10_cleared,
        mode_8, mode_10, opening;
} cutscene_code;

/* Where one copy keeps its things (listing addresses). */
typedef struct cutscene_copy {
    cutscene_code code;
    const script_engine *script;
    const display_library *display;
    v2_phase phase; /* noted as it starts and as it reads the keys: the opening, a cutscene */

    uint32_t skip;     /* word: set: the script stops (a key) */
    uint32_t key_skip; /* word: the magic key, read by read_input */
    uint32_t read_input;

    /* Pictures. */
    uint32_t picture_kind;         /* word: how its dots are drawn (file_loading.c) */
    uint32_t picture_slot;         /* word: where it is kept */
    uint32_t picture_x, picture_y; /* words: its place (y in lines x 2) */
    uint32_t picture_size;         /* words: width (words), height */
    uint32_t picture_name;         /* 8 letters and a 0 */
    uint32_t picture_name_at;      /* long: the name's address */
    uint32_t picture_page;         /* long: the graphic page drawn to */
    uint32_t picture_at;           /* long: where the next dots are read */
    uint32_t picture_to;           /* long: where its first line goes */
    uint32_t read_area;            /* the file's dots */
    uint32_t load_picture;
    uint32_t picture_flags[3]; /* words: kept in text VRAM, no palette, no fade */

    /* TOKUSHU. */
    uint32_t fill;         /* 5 words for IOCS _FILL: x1, y1, x2, y2, colour */
    uint32_t effects;      /* the 9 effects, a long each */
    uint32_t vars;         /* the effects' variables (below) */
    uint32_t zoom_page;    /* longs: the pages zoomed from and to */
    uint32_t zoom_rows;    /* words: per line, the step to the next one (0 or $400) */
    uint32_t zoom_steps;   /* the column steps in the zoom's own code, every 6 bytes */
    uint32_t sample_name;  /* RENO.SMP */
    uint32_t sample_chain; /* its ADPCM chain */
    uint32_t sample_area;
    uint32_t effect_music_call, effect_sound_call;

    /* The file reader of the program. */
    uint32_t fs_drive_a, fs_open, fs_read_file, fs_name, fs_found, fs_to;

    /* Text. */
    uint32_t page_count; /* word: the marks left to draw */
    uint32_t scroll_passes;
    uint32_t scroll_entry; /* long: the scroll entry of the page cleared */
    uint32_t scroll_up;    /* word: set: the scroll goes up */

    /* BGMASK. */
    uint32_t bgmask_done;             /* word */
    uint32_t bgmask_vars;             /* words: mode, x1, y1, x2, y2, then the loop's */
    uint32_t pattern_on, pattern_off; /* the two sprite patterns */
    uint32_t bg_palette;              /* 17 words */
    uint32_t bg_ssp;                  /* long: the system stack pointer kept */

    /* VAL1: the runner. */
    uint32_t script_name;   /* the file of the script */
    uint32_t script_loaded; /* word: set: the script is already in text VRAM */
    uint32_t runner_bgmask; /* word cleared at the start */
    uint32_t commands;      /* the 54 commands, a long each */
    uint32_t sound_status;  /* byte: busy while the driver fades */
    uint32_t unpack_from, unpack_to, unpack_flag;
} cutscene_copy;

/* The variables of the effects, from cutscene_copy.vars. */
enum {
    E_SCALE = 0x00,  /* long */
    E_SHRINK = 0x04, /* word: subtracted from the scale at each step */
    E_STEPS = 0x06,
    E_X = 0x08, /* unroll: the column */
    E_PAGE_Y = 0x0A,
    E_PAGE_Y2 = 0x0C,
    E_HEIGHT = 0x0E,
    E_COUNT = 0x10,
    E_STEP = 0x12, /* dissolve, zoom: the counters */
    E_SIZE = 0x14,
    E_MIDDLE = 0x16,
    E_TOP = 0x18,
    E_BOTTOM = 0x1A,
    E_COLOUR_A = 0x1C,
    E_COLOUR_B = 0x1E,
    E_CENTRE = 0x20
};

enum { KEYS_RTS = 0x4E }; /* the keys' RTS, from their entry (both copies) */

static const cutscene_copy *copy_of(const v2r_ctx *r)
{
    return v2r_data(r);
}

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

static uint16_t var(v2r_ctx *r, const cutscene_copy *c, uint32_t offset)
{
    return rd16(r, c->vars + offset);
}

static void set_var(v2r_ctx *r, const cutscene_copy *c, uint32_t offset, uint16_t value)
{
    wr16(r, c->vars + offset, value);
}

static uint32_t arg_at(const cutscene_copy *c, uint32_t slot)
{
    return c->script->args + slot;
}

static uint16_t arg(v2r_ctx *r, const cutscene_copy *c, uint32_t slot)
{
    return rd16(r, arg_at(c, slot));
}

static void set_arg(v2r_ctx *r, const cutscene_copy *c, uint32_t slot, uint16_t value)
{
    wr16(r, arg_at(c, slot), value);
}

static void super_enter(v2r_ctx *r, const cutscene_copy *c)
{
    script_enter_supervisor(r, c->script);
}

static void super_leave(v2r_ctx *r, const cutscene_copy *c)
{
    script_leave_supervisor(r, c->script);
}

/* A routine of the copy called in C when it is rewritten here. */
typedef void (*cutscene_fn)(v2r_ctx *r, const cutscene_copy *c);

/* ---------------------------------------------------------------------------------------------
 * Text VRAM, waits
 */

static void r21_all_planes(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    v2r_wr16(r, 0xE8002A, 0x1F0);
}

static void r21_off(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    v2r_wr16(r, 0xE8002A, 0);
}

/* Text VRAM cleared ($8000 longs: all four planes when written at once). */
static void text_clear(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    for (uint32_t i = 0; i < 0x8000u; ++i) {
        v2r_wr32(r, 0xE00000u + 4u * i, 0);
    }
    v2r_set_a(r, 0, 0xE20000);
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0);
}

static void text_cleared(v2r_ctx *r, const cutscene_copy *c)
{
    super_enter(r, c);
    r21_all_planes(r, c);
    text_clear(r, c);
    r21_off(r, c);
    super_leave(r, c);
}

/* A busy wait of 4 nop loops of $8001 turns. */
static void delay(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    v2r_delay(r, T_MOVE_W_IMM + delay_nop_loops(3, 0x8000) + T_RTS);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, 0xFFFF);
}

/* The keys: the magic key stops the script; F5 too, asking for the music mode. */
static void read_keys(v2r_ctx *r, const cutscene_copy *c)
{
    v2_phase_note(c->phase);
    wr16(r, c->skip, 0);
    super_enter(r, c);
    v2r_call(r, c->read_input);
    super_leave(r, c);
    if (rd16(r, c->key_skip) != 0) {
        wr16(r, c->skip, 0xFF);
        wr16(r, V_DEVELOPER, 0);
        return;
    }
    v2r_set_d16(r, 1, 0xC);
    v2r_iocs(r, 0x04); /* _BITSNS: F5 */
    if (v2r_d(r, 0) & 0x80u) {
        wr16(r, c->skip, 0xFF);
        wr16(r, V_DEVELOPER, 0xFFFF);
    }
}

/*
 * The system software watches GLANG's copy (hle_watch.h): its start, where
 * it holds the keys of the start options, and its RTS, where it lets them go.
 */
static void keys(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_watch(r, c->code.keys);
    read_keys(r, c);
    v2r_watch(r, c->code.keys + KEYS_RTS);
}

/* ---------------------------------------------------------------------------------------------
 * Screen modes
 */

static void graphics_cleared(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    v2r_iocs(r, 0xFFFFFF90u); /* _G_CLR_ON */
}

static void crt_mode(v2r_ctx *r, uint16_t mode)
{
    v2r_set_d16(r, 1, mode);
    v2r_iocs(r, 0x10); /* _CRTMOD */
}

static void mode_4(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    crt_mode(r, 4);
}

static void mode_8(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    crt_mode(r, 8);
}

static void mode_10(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    crt_mode(r, 0xA);
}

static void mode_4_cleared(v2r_ctx *r, const cutscene_copy *c)
{
    mode_4(r, c);
    graphics_cleared(r, c);
}

static void mode_8_cleared(v2r_ctx *r, const cutscene_copy *c)
{
    mode_8(r, c);
    graphics_cleared(r, c);
}

static void mode_10_cleared(v2r_ctx *r, const cutscene_copy *c)
{
    mode_10(r, c);
    graphics_cleared(r, c);
}

/* MODE(n): 2 the 512x512 mode of 256 colours (8, then CRTC R20 $111), 3 mode 10, else (n + 1) x 4.
 */
static void command_mode(v2r_ctx *r, const cutscene_copy *c)
{
    const uint16_t n = arg(r, c, SCRIPT_ARG5);

    if (n == 2) {
        v2r_set_d(r, 1, 8);
    } else if (n == 3) {
        v2r_set_d(r, 1, 0xA);
    } else {
        v2r_set_d16(r, 1, (uint16_t)((uint16_t)(n + 1u) << 2));
    }
    v2r_iocs(r, 0x10); /* _CRTMOD */
    graphics_cleared(r, c);
    if (arg(r, c, SCRIPT_ARG5) == 2) {
        v2r_set_a(r, 0, c->script->code.enter_supervisor);
        super_enter(r, c);
        v2r_wr16(r, 0xE80028, 0x111);
        v2r_set_a(r, 0, c->script->code.leave_supervisor);
        super_leave(r, c);
    }
    v2r_call(r, c->display->code.text_palette_init);
    super_enter(r, c);
    v2r_wr16(r, 0xE82500, 0x12E4);
    super_leave(r, c);
}

/* The 256x256 mode of the acts (VAL1's start and its cutscenes' end). */
void cutscene_mode_256(v2r_ctx *r)
{
    crt_mode(r, 0xA);
    v2r_iocs(r, 0xFFFFFF90u);
}

/* ---------------------------------------------------------------------------------------------
 * Pictures
 */

/*
 * A picture loaded: its kind (argument 7), its slot (3), its place (1, 2:
 * the lines counted twice), its name (8 letters, blank padded), its page
 * (5); then the routine of the program that reads and draws it.
 */
static void picture(v2r_ctx *r, const cutscene_copy *c)
{
    uint32_t d0 = v2r_d(r, 0);
    uint32_t from = arg_at(c, SCRIPT_NAME);
    uint32_t to = c->picture_name;
    uint32_t page = 0;
    uint16_t count;

    wr16(r, c->picture_kind, arg(r, c, SCRIPT_ARG7));
    wr16(r, c->picture_slot, arg(r, c, SCRIPT_ARG3));
    wr16(r, c->picture_x, arg(r, c, SCRIPT_ARG1));
    d0 = ((d0 & 0xFFFF0000u) | arg(r, c, SCRIPT_ARG2)) << 1;
    wr16(r, c->picture_y, (uint16_t)d0);
    v2r_wr32(r, c->picture_name, 0x20202020);
    v2r_wr32(r, c->picture_name + 4u, 0x20202020);
    count = 7;
    for (;;) {
        v2r_wr8(r, to++, v2r_rd8(r, from++));
        if (v2r_rd8(r, from) == 0) {
            break;
        }
        if (count-- == 0) {
            break;
        }
    }
    (void)count;
    d0 = (d0 & 0xFFFF0000u) | 0xFFFFu; /* the page's DBRA */
    v2r_wr32(r, c->picture_name_at, c->picture_name);
    for (uint16_t n = arg(r, c, SCRIPT_ARG5);; --n) {
        page += 0x80000u;
        if (n == 0) {
            break;
        }
    }
    page = page - 0x80000u + 0xC00000u;
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, page);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
    v2r_wr32(r, c->picture_page, page);
    v2r_wr32(r, c->picture_at, c->read_area);
    v2r_call(r, c->load_picture);
    wr16(r, c->picture_flags[0], 0);
    wr16(r, c->picture_flags[1], 0);
}

/* A picture slid in: its palette's flag from argument 7. */
static void picture_slide(v2r_ctx *r, const cutscene_copy *c)
{
    wr16(r, c->picture_flags[0], 0xFF);
    wr16(r, c->picture_flags[2], arg(r, c, SCRIPT_ARG7) != 0 ? 0xFF : 0);
    set_arg(r, c, SCRIPT_ARG7, 0);
    picture(r, c);
}

/* A picture without its palette. */
static void picture_kept(v2r_ctx *r, const cutscene_copy *c)
{
    set_arg(r, c, SCRIPT_ARG7, 0);
    wr16(r, c->picture_flags[1], 0xFF);
    picture(r, c);
}

/* A picture whose palette goes to bank 5 (argument 5), the palette shown kept. */
static void palette_bank(v2r_ctx *r, const cutscene_copy *c)
{
    uint32_t d0;
    uint32_t bank;

    v2r_call(r, c->script->code.keep_palette);
    set_arg(r, c, SCRIPT_ARG7, 0);
    wr16(r, c->picture_flags[1], 0xFF);
    picture(r, c);
    d0 = ((v2r_d(r, 0) & 0xFFFF0000u) | arg(r, c, SCRIPT_ARG5)) << 9;
    bank = game_indexed(c->script->palette_banks, d0);
    for (uint32_t i = 0; i < 0x100u; ++i) {
        wr16(r, bank + 2u * i, rd16(r, c->script->palettes + 2u * i));
    }
    v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | 0xFFFFu);
    v2r_set_a(r, 0, bank + 0x200u);
    v2r_set_a(r, 1, c->script->palettes + 0x200u);
    v2r_call(r, c->script->code.restore_palette);
}

/* A picture of the file (words at picture_at) drawn at (x, y), its lines doubled. */
static void picture_rows(v2r_ctx *r, const cutscene_copy *c)
{
    const uint32_t width = rd16(r, c->picture_size);
    uint32_t to = (uint32_t)rd16(r, c->picture_y) * 0x400u + (uint32_t)rd16(r, c->picture_x) * 2u +
                  v2r_rd32(r, c->picture_page);
    uint32_t from;
    uint32_t rows;
    uint32_t line;

    v2r_wr32(r, c->picture_to, 0);
    v2r_wr32(r, c->picture_to, to);
    super_enter(r, c);
    rows = (uint16_t)(rd16(r, c->picture_size + 2u) >> 1);
    from = v2r_rd32(r, c->picture_at);
    line = to;
    do {
        for (uint32_t i = 0; i < width; ++i) {
            wr16(r, line + 2u * i, rd16(r, from));
            from += 2;
        }
        for (uint32_t i = 0; i < width; ++i) {
            wr16(r, line + 0x400u + 2u * i, rd16(r, line + 2u * i));
        }
        v2r_set_a(r, 3, line + 0x400u + 2u * width);
        line += 0x800u;
    } while (--rows != 0);
    v2r_set_d(r, 0, width);
    v2r_set_d(r, 1, width);
    v2r_set_d(r, 2, 0);
    v2r_set_d(r, 4, width << 1);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, line);
    v2r_set_a(r, 2, line);
    v2r_wr32(r, c->picture_at, from);
    super_leave(r, c);
}

/* ---------------------------------------------------------------------------------------------
 * TOKUSHU: the bricks
 */

/* A rectangle of page (argument 5) filled in colour (argument 7): IOCS _APAGE, _FILL. */
static void fill_rectangle(v2r_ctx *r, const cutscene_copy *c)
{
    wr16(r, c->fill, arg(r, c, SCRIPT_ARG1));
    v2r_set_d16(r, 0, arg(r, c, SCRIPT_ARG2));
    wr16(r, c->fill + 2u, (uint16_t)v2r_d(r, 0));
    wr16(r, c->fill + 4u, arg(r, c, SCRIPT_ARG3));
    v2r_set_d16(r, 0, arg(r, c, SCRIPT_ARG4));
    wr16(r, c->fill + 6u, (uint16_t)v2r_d(r, 0));
    wr16(r, c->fill + 8u, arg(r, c, SCRIPT_ARG7));
    v2r_set_d16(r, 1, arg(r, c, SCRIPT_ARG5));
    v2r_iocs(r, 0xB1); /* _APAGE */
    v2r_set_a(r, 1, c->fill);
    v2r_iocs(r, 0xBA); /* _FILL */
}

/* The rectangle (D0, D1)-(D2, D3) of page D4 filled in colour D5. */
static void fill_from_registers(v2r_ctx *r, const cutscene_copy *c)
{
    set_arg(r, c, SCRIPT_ARG1, (uint16_t)v2r_d(r, 0));
    set_arg(r, c, SCRIPT_ARG2, (uint16_t)v2r_d(r, 1));
    set_arg(r, c, SCRIPT_ARG3, (uint16_t)v2r_d(r, 2));
    set_arg(r, c, SCRIPT_ARG4, (uint16_t)v2r_d(r, 3));
    set_arg(r, c, SCRIPT_ARG7, (uint16_t)v2r_d(r, 5));
    set_arg(r, c, SCRIPT_ARG5, (uint16_t)v2r_d(r, 4));
    fill_rectangle(r, c);
}

/* The arguments of GET and PUT: a rectangle named "name    ". */
static void named(v2r_ctx *r, const cutscene_copy *c, uint32_t name)
{
    const uint32_t at = arg_at(c, SCRIPT_NAME);

    v2r_wr32(r, at, name);
    v2r_wr32(r, at + 4u, 0x31202020);
    v2r_set_a(r, 0, at + 8u);
}

static void get_rectangle(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_call(r, c->display->code.command_get);
}

static void put_rectangle(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_call(r, c->display->code.command_put);
}

/* The scroll of page 0 by (dx, dy) (display_scroll's arguments). */
static void scroll_by(v2r_ctx *r, const cutscene_copy *c, uint16_t dx, uint16_t dy, uint16_t page)
{
    const uint32_t a = c->script->scroll_args;

    wr16(r, a + 2u, dx);
    wr16(r, a + 4u, dy);
    wr16(r, a, page);
    wr16(r, a + 6u, 0);
    display_scroll(r, c->display);
}

/* Page 0 put back at (0, 0). */
static void pages_home(v2r_ctx *r, const cutscene_copy *c)
{
    wr16(r, c->script->scroll_args, 0);
    display_home(r, c->display);
}

/* The text fill (TFILL's routine) of rectangle (x1, y1)-(x2, y2) in colour 0. */
static void text_fill(v2r_ctx *r, const cutscene_copy *c, uint16_t x1, uint16_t y1, uint16_t x2,
                      uint16_t y2)
{
    const uint32_t a = c->script->fill_args;

    wr16(r, a, x1);
    wr16(r, a + 2u, y1);
    wr16(r, a + 4u, x2);
    wr16(r, a + 6u, y2);
    wr16(r, a + 8u, 0);
    display_fill(r, c->display);
}

/* ---------------------------------------------------------------------------------------------
 * TOKUSHU 1: a picture unrolled (rectangles of "PART1" cut and put while page 0 scrolls)
 */

static void unroll_start(v2r_ctx *r, const cutscene_copy *c)
{
    set_var(r, c, E_STEP, 0);
    set_var(r, c, E_SIZE, 0x32);
    set_var(r, c, E_MIDDLE, 0x80);
    set_var(r, c, E_TOP, 0x100);
    set_var(r, c, E_BOTTOM, 0);
}

static void unroll_scroll_1(v2r_ctx *r, const cutscene_copy *c)
{
    scroll_by(r, c, 0, 1, 0);
}

static void unroll_scroll_2(v2r_ctx *r, const cutscene_copy *c)
{
    scroll_by(r, c, 0, 0xFFFF, 1);
}

/* The line at top + size of page 0 cut (GET "PART1"). */
static void unroll_get(v2r_ctx *r, const cutscene_copy *c)
{
    uint16_t y;

    named(r, c, 0x50415254);
    set_arg(r, c, SCRIPT_ARG1, 0);
    y = (uint16_t)(var(r, c, E_TOP) + var(r, c, E_SIZE));
    set_arg(r, c, SCRIPT_ARG2, y);
    set_arg(r, c, SCRIPT_ARG3, 0x1FF);
    set_arg(r, c, SCRIPT_ARG4, y);
    set_arg(r, c, SCRIPT_ARG5, 0);
    v2r_set_d16(r, 0, y);
    v2r_set_d16(r, 1, var(r, c, E_SIZE));
    get_rectangle(r, c);
}

/* It put back at bottom + size (PUT "PART1"). */
static void unroll_put(v2r_ctx *r, const cutscene_copy *c)
{
    uint16_t y;

    named(r, c, 0x50415254);
    set_arg(r, c, SCRIPT_ARG1, 0);
    y = (uint16_t)(var(r, c, E_BOTTOM) + var(r, c, E_SIZE));
    v2r_set_d16(r, 0, y);
    v2r_set_d16(r, 1, var(r, c, E_SIZE));
    set_arg(r, c, SCRIPT_ARG2, y);
    set_arg(r, c, SCRIPT_ARG5, 0);
    set_arg(r, c, SCRIPT_ARG3, 0);
    set_arg(r, c, SCRIPT_ARG4, 0);
    put_rectangle(r, c);
}

static void unroll_next(v2r_ctx *r, const cutscene_copy *c)
{
    set_var(r, c, E_SIZE, (uint16_t)(var(r, c, E_SIZE) + 1u));
}

static void unroll_count(v2r_ctx *r, const cutscene_copy *c)
{
    set_var(r, c, E_STEP, (uint16_t)(var(r, c, E_STEP) + 1u));
}

/* The two text lines at middle - step and middle + step - 1 cleared. */
static void unroll_fill(v2r_ctx *r, const cutscene_copy *c)
{
    uint16_t y = (uint16_t)(var(r, c, E_MIDDLE) - var(r, c, E_STEP));

    v2r_set_d16(r, 0, (uint16_t)(y + 1u));
    v2r_set_d16(r, 1, var(r, c, E_STEP));
    text_fill(r, c, 0, y, 0x1FF, (uint16_t)(y + 1u));
    y = (uint16_t)(var(r, c, E_MIDDLE) + var(r, c, E_STEP) - 1u);
    v2r_set_d16(r, 0, (uint16_t)(y + 1u));
    v2r_set_d16(r, 1, var(r, c, E_STEP));
    text_fill(r, c, 0, y, 0x1FF, (uint16_t)(y + 1u));
}

static void unroll(v2r_ctx *r, const cutscene_copy *c)
{
    unroll_start(r, c);
    set_var(r, c, E_STEP, 0);
    do {
        unroll_scroll_1(r, c);
        unroll_scroll_2(r, c);
        unroll_get(r, c);
        unroll_put(r, c);
        unroll_next(r, c);
        unroll_scroll_1(r, c);
        unroll_scroll_2(r, c);
        unroll_fill(r, c);
        unroll_get(r, c);
        unroll_put(r, c);
        unroll_next(r, c);
        unroll_count(r, c);
        unroll_count(r, c);
    } while (var(r, c, E_STEP) < 0x4E);
}

/* ---------------------------------------------------------------------------------------------
 * TOKUSHU 2: a dissolve (thin rectangles filled from the centre outwards)
 */

static void dissolve_strip(v2r_ctx *r, const cutscene_copy *c, uint16_t x1, uint16_t x2,
                           uint32_t colour)
{
    v2r_set_d16(r, 0, x1);
    v2r_set_d16(r, 1, var(r, c, E_MIDDLE));
    v2r_set_d16(r, 2, x2);
    v2r_set_d16(r, 3, var(r, c, E_MIDDLE));
    v2r_set_d16(r, 4, 0);
    v2r_set_d16(r, 5, var(r, c, colour));
    fill_from_registers(r, c);
}

static void dissolve_1(v2r_ctx *r, const cutscene_copy *c)
{
    const uint16_t x = (uint16_t)(var(r, c, E_CENTRE) - var(r, c, E_STEP));

    dissolve_strip(r, c, x, (uint16_t)(x + 2u), E_COLOUR_A);
}

static void dissolve_2(v2r_ctx *r, const cutscene_copy *c)
{
    const uint16_t x = (uint16_t)(var(r, c, E_CENTRE) + var(r, c, E_STEP));

    dissolve_strip(r, c, (uint16_t)(x - 2u), x, E_COLOUR_A);
}

static void dissolve_3(v2r_ctx *r, const cutscene_copy *c)
{
    const uint16_t x = (uint16_t)(var(r, c, E_CENTRE) - var(r, c, E_STEP));

    dissolve_strip(r, c, (uint16_t)(x + 2u), (uint16_t)(x + 4u), E_COLOUR_B);
}

static void dissolve_4(v2r_ctx *r, const cutscene_copy *c)
{
    const uint16_t x = (uint16_t)(var(r, c, E_CENTRE) + var(r, c, E_STEP));

    dissolve_strip(r, c, (uint16_t)(x - 4u), (uint16_t)(x - 2u), E_COLOUR_B);
}

static void dissolve_four(v2r_ctx *r, const cutscene_copy *c)
{
    dissolve_1(r, c);
    dissolve_2(r, c);
    dissolve_3(r, c);
    dissolve_4(r, c);
}

/* A nop loop of $401 turns. */
static void dissolve_wait(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    v2r_delay(r, T_MOVE_W_IMM + delay_nop_dbra(0x400) + T_RTS);
    v2r_set_d16(r, 0, 0xFFFF);
}

static void dissolve_pass(v2r_ctx *r, const cutscene_copy *c)
{
    set_var(r, c, E_MIDDLE, 0);
    set_var(r, c, E_STEP, 0);
    do {
        dissolve_four(r, c);
        set_var(r, c, E_MIDDLE, (uint16_t)(var(r, c, E_MIDDLE) + 2u));
        dissolve_four(r, c);
        set_var(r, c, E_MIDDLE, (uint16_t)(var(r, c, E_MIDDLE) - 2u));
        dissolve_wait(r, c);
        set_var(r, c, E_STEP, (uint16_t)(var(r, c, E_STEP) + 2u));
    } while (var(r, c, E_STEP) < 0xC8);
}

static void dissolve(v2r_ctx *r, const cutscene_copy *c)
{
    set_var(r, c, E_CENTRE, 0x100);
    set_var(r, c, E_COLOUR_A, 0xFD);
    set_var(r, c, E_COLOUR_B, 0xFF);
    dissolve_pass(r, c);
    set_var(r, c, E_COLOUR_A, 0xFD);
    set_var(r, c, E_COLOUR_B, 0);
    dissolve_pass(r, c);
}

/* ---------------------------------------------------------------------------------------------
 * TOKUSHU 3: page 0 scrolled while columns of "VJI11" go from its lower half to the upper
 */

static void pages_scroll_start(v2r_ctx *r, const cutscene_copy *c)
{
    scroll_by(r, c, 0xFE01, 0, 0);
}

static void pages_scroll_step(v2r_ctx *r, const cutscene_copy *c)
{
    scroll_by(r, c, 1, 0, 0);
}

static void pages_get(v2r_ctx *r, const cutscene_copy *c)
{
    uint16_t x = var(r, c, E_X);

    named(r, c, 0x564A4931);
    set_arg(r, c, SCRIPT_ARG1, x);
    set_arg(r, c, SCRIPT_ARG2, var(r, c, E_PAGE_Y2));
    v2r_set_d16(r, 0, (uint16_t)(x + 8u));
    set_arg(r, c, SCRIPT_ARG3, (uint16_t)(x + 8u));
    v2r_set_d16(r, 0, (uint16_t)(var(r, c, E_PAGE_Y2) + var(r, c, E_HEIGHT)));
    set_arg(r, c, SCRIPT_ARG4, (uint16_t)v2r_d(r, 0));
    set_arg(r, c, SCRIPT_ARG5, 0);
    get_rectangle(r, c);
}

static void pages_put(v2r_ctx *r, const cutscene_copy *c)
{
    named(r, c, 0x564A4931);
    set_arg(r, c, SCRIPT_ARG1, var(r, c, E_X));
    set_arg(r, c, SCRIPT_ARG2, var(r, c, E_PAGE_Y));
    set_arg(r, c, SCRIPT_ARG5, 0);
    set_arg(r, c, SCRIPT_ARG3, 0);
    set_arg(r, c, SCRIPT_ARG4, 0);
    put_rectangle(r, c);
}

static void pages_get_all(v2r_ctx *r, const cutscene_copy *c)
{
    named(r, c, 0x564A4931);
    set_arg(r, c, SCRIPT_ARG1, 0);
    set_arg(r, c, SCRIPT_ARG2, var(r, c, E_PAGE_Y));
    set_arg(r, c, SCRIPT_ARG3, 0x1FF);
    v2r_set_d16(r, 0, (uint16_t)(var(r, c, E_PAGE_Y) + var(r, c, E_HEIGHT)));
    set_arg(r, c, SCRIPT_ARG4, (uint16_t)v2r_d(r, 0));
    set_arg(r, c, SCRIPT_ARG5, 0);
    get_rectangle(r, c);
}

static void pages_put_all(v2r_ctx *r, const cutscene_copy *c)
{
    named(r, c, 0x564A4931);
    set_arg(r, c, SCRIPT_ARG1, 0);
    set_arg(r, c, SCRIPT_ARG2, var(r, c, E_PAGE_Y));
    set_arg(r, c, SCRIPT_ARG5, 1);
    set_arg(r, c, SCRIPT_ARG3, 0);
    set_arg(r, c, SCRIPT_ARG4, 0);
    put_rectangle(r, c);
}

/* The band of page 0 cleared (colour 0). */
static void pages_fill(v2r_ctx *r, const cutscene_copy *c)
{
    wr16(r, c->fill, 0);
    wr16(r, c->fill + 2u, var(r, c, E_PAGE_Y));
    wr16(r, c->fill + 4u, 0x1FF);
    v2r_set_d16(r, 0, (uint16_t)(var(r, c, E_PAGE_Y) + var(r, c, E_HEIGHT)));
    wr16(r, c->fill + 6u, (uint16_t)v2r_d(r, 0));
    wr16(r, c->fill + 8u, 0);
    v2r_set_d16(r, 1, 0);
    v2r_iocs(r, 0xB1); /* _APAGE */
    v2r_set_a(r, 1, c->fill);
    v2r_iocs(r, 0xBA); /* _FILL */
}

static void pages(v2r_ctx *r, const cutscene_copy *c)
{
    set_var(r, c, E_PAGE_Y, arg(r, c, SCRIPT_ARG1));
    set_var(r, c, E_HEIGHT, arg(r, c, SCRIPT_ARG2));
    pages_home(r, c);
    pages_scroll_start(r, c);
    v2r_set_d16(r, 0, (uint16_t)(var(r, c, E_PAGE_Y) + 0x100u));
    set_var(r, c, E_PAGE_Y2, (uint16_t)v2r_d(r, 0));
    set_var(r, c, E_X, 0);
    set_var(r, c, E_COUNT, 0);
    do {
        for (unsigned i = 0; i < 8; ++i) {
            pages_scroll_step(r, c);
        }
        pages_get(r, c);
        pages_put(r, c);
        set_var(r, c, E_X, (uint16_t)(var(r, c, E_X) + 8u));
        set_var(r, c, E_COUNT, (uint16_t)(var(r, c, E_COUNT) + 1u));
    } while (var(r, c, E_COUNT) != 0x3F);
    for (unsigned i = 0; i < 7; ++i) {
        pages_scroll_step(r, c);
    }
    pages_get(r, c);
    pages_put(r, c);
    set_var(r, c, E_X, (uint16_t)(var(r, c, E_X) + 8u));
    pages_get_all(r, c);
    pages_put_all(r, c);
    pages_fill(r, c);
    pages_home(r, c);
}

/* ---------------------------------------------------------------------------------------------
 * TOKUSHU 4: a picture zoomed out
 */

/* The zoom's pages from two words on the stack (the pages zoomed from and to). */
static void zoom_set_pages(v2r_ctx *r, const cutscene_copy *c, uint16_t to, uint16_t from)
{
    uint32_t page = 0xB80000;
    uint16_t n = to;

    do {
        page += 0x80000u;
    } while (n-- != 0);
    v2r_wr32(r, c->zoom_page, page);
    page = 0xB80000;
    n = from;
    do {
        page += 0x80000u;
    } while (n-- != 0);
    v2r_wr32(r, c->zoom_page + 4u, page);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, page);
}

/* The routine: its two arguments on the stack (longs; their low words used). */
static void zoom_pages(v2r_ctx *r, const cutscene_copy *c)
{
    const uint32_t sp = v2r_a(r, 7);

    zoom_set_pages(r, c, rd16(r, sp + 6u), rd16(r, sp + 0xAu));
}

/*
 * The zoom: from page zoom_page[1] around (cx, cy), to page zoom_page[0]
 * around (tx, ty), a square of 2 x half + 1 dots on a side scaled by
 * scale / 256: per destination column, the source moves on a word or not,
 * as the error of D1's low byte overflows (its starting value is what the
 * caller left); those steps are written into the zoom's own code (a
 * displacement every 6 bytes), the steps of the lines into a table. Seven
 * longs on the stack: tx, ty, half, cx, cy, then a long unused, scale.
 */
static void zoom_run(v2r_ctx *r, const cutscene_copy *c, uint32_t args)
{
    const uint32_t tx = v2r_rd32(r, args), ty = v2r_rd32(r, args + 4u);
    const uint32_t half = v2r_rd32(r, args + 8u);
    const uint32_t cx = v2r_rd32(r, args + 0xCu), cy = v2r_rd32(r, args + 0x10u);
    const uint16_t scale = rd16(r, args + 0x1Au);
    uint32_t d0 = (half & 0xFFFFu) * scale;
    uint32_t d2;
    uint32_t d3;
    uint32_t d4 = v2r_d(r, 4);
    uint32_t source;
    uint32_t dest;
    uint8_t error = (uint8_t)v2r_d(r, 1);
    uint16_t columns;
    uint16_t twice;
    uint32_t step_at = c->zoom_steps;
    uint32_t row_at = c->zoom_rows;
    uint32_t row_start;
    /*
     * One instruction a column in the game (its step written into it): the
     * step read here as an access is part of that instruction there.
     */
    const unsigned cost = v2r_access_cost(r, 7);

    d0 = (uint32_t)((int32_t)d0 >> 8);
    d2 = (cx - d0) << 1;
    d3 = (cy - d0) << 10;
    source = v2r_rd32(r, c->zoom_page + 4u) + d2 + d3;
    d2 = (tx - half) << 1;
    d3 = (ty - half) << 10;
    dest = v2r_rd32(r, c->zoom_page) + d2 + d3;
    twice = (uint16_t)(rd16(r, args + 0xAu) << 1);
    columns = twice;
    wr16(r, args + 0xAu, twice);
    d2 = (d2 & 0xFFFF0000u) | twice;
    d3 = (d3 & 0xFFFF0000u) | twice;
    d4 &= 0xFFFF0000u;
    for (uint32_t i = 0; i <= columns; ++i) {
        const bool carry = error < (uint8_t)scale;

        wr16(r, step_at, 0);
        wr16(r, row_at, 0);
        error = (uint8_t)(error - (uint8_t)scale);
        if (carry) {
            wr16(r, step_at, 2);
            wr16(r, row_at, 0x400);
            d4 = (d4 & 0xFFFFFF00u) | (uint8_t)(d4 + 2u);
        }
        step_at += 6;
        row_at += 2;
    }
    d2 = (d2 & 0xFFFF0000u) | 0xFFFFu;
    {
        const uint16_t rows = (uint16_t)d3;
        const uint16_t skip = (uint16_t)(0x400u - ((rows << 1) + 4u));
        uint32_t rows_at = c->zoom_rows;
        uint32_t a2 = source;

        row_start = dest;
        for (int32_t row = rows; row >= 0; --row) {
            uint32_t from = source;

            for (unsigned k = 0; k < 182; ++k) {
                wr16(r, dest, rd16(r, from));
                dest += 2;
                from += (uint32_t)(int32_t)(int16_t)rd16(r, c->zoom_steps + 6u * k);
            }
            a2 = from;
            source += (uint32_t)(int32_t)(int16_t)rd16(r, rows_at);
            rows_at += 2;
            dest += (uint32_t)(int32_t)(int16_t)skip;
        }
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | 0xFFFFu);
        v2r_set_d(r, 1, (v2r_d(r, 1) & 0xFFFF0000u) | rows);
        v2r_set_d(r, 2, d2);
        v2r_set_d(r, 3, (d3 & 0xFFFF0000u) | skip);
        v2r_set_d(r, 4, (d4 & 0xFFFF0000u) | (uint16_t)(0u - ((rows << 1) + 4u)));
        v2r_set_a(r, 0, step_at);
        v2r_set_a(r, 1, source);
        v2r_set_a(r, 2, a2);
        v2r_set_a(r, 4, row_start);
        v2r_set_a(r, 5, dest);
        v2r_set_a(r, 6, rows_at);
    }
    (void)error;
    v2r_access_cost(r, cost);
}

static void zoom(v2r_ctx *r, const cutscene_copy *c)
{
    zoom_run(r, c, v2r_a(r, 7) + 4u);
}

/* One step of the zoom (the registers kept): the scale of now, around (127, 127), half 90. */
static void zoom_step(v2r_ctx *r, const cutscene_copy *c)
{
    const game_registers kept = game_keep(r);
    /* The game pushes its registers (60 bytes), then the seven longs, below its stack pointer. */
    const uint32_t args = v2r_a(r, 7) - 60u - 0x1Cu;
    static const uint32_t values[6] = {0x7F, 0x7F, 0x5A, 0x7F, 0x7F, 0};

    for (unsigned i = 0; i < 6; ++i) {
        v2r_wr32(r, args + 4u * i, values[i]);
    }
    v2r_wr32(r, args + 0x18u, v2r_rd32(r, c->vars + E_SCALE));
    zoom_run(r, c, args);
    game_restore(r, &kept, GAME_ALL_D, GAME_ALL_A);
}

static void zoom_pages_call(v2r_ctx *r, const cutscene_copy *c)
{
    zoom_set_pages(r, c, 0, 1);
}

/* The zoom from scale arg1 down by arg2 at each of arg3 steps. */
static void effect_zoom(v2r_ctx *r, const cutscene_copy *c)
{
    uint32_t scale;

    v2r_wr32(r, c->vars + E_SCALE, 0);
    v2r_set_d16(r, 0, arg(r, c, SCRIPT_ARG1));
    v2r_set_a(r, 0, c->vars + E_SCALE);
    set_var(r, c, E_SCALE + 2u, (uint16_t)v2r_d(r, 0));
    set_var(r, c, E_SHRINK, arg(r, c, SCRIPT_ARG2));
    set_var(r, c, E_STEPS, arg(r, c, SCRIPT_ARG3));
    super_enter(r, c);
    zoom_pages_call(r, c);
    do {
        zoom_step(r, c);
        scale = v2r_rd32(r, c->vars + E_SCALE) - var(r, c, E_SHRINK);
        v2r_set_d(r, 1, scale);
        v2r_set_d(r, 0, var(r, c, E_SHRINK));
        v2r_wr32(r, c->vars + E_SCALE, scale);
        set_var(r, c, E_STEPS, (uint16_t)(var(r, c, E_STEPS) - 1u));
    } while (var(r, c, E_STEPS) != 0);
    super_leave(r, c);
}

/* ---------------------------------------------------------------------------------------------
 * TOKUSHU: the sample, the music, the dispatch
 */

/* RENO.SMP read (from drive A) and played (IOCS _ADPCMLOT), if found. */
static void sample(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_call(r, c->fs_drive_a);
    v2r_wr32(r, c->fs_name, c->sample_name);
    v2r_call(r, c->fs_open);
    if (rd16(r, c->fs_found) == 0xFFFF) {
        return;
    }
    super_enter(r, c);
    v2r_wr32(r, c->fs_to, c->sample_area);
    v2r_call(r, c->fs_read_file);
    v2r_set_a(r, 1, c->sample_chain);
    v2r_set_d(r, 1, 0x403);
    v2r_iocs(r, 0x64); /* _ADPCMLOT */
    super_leave(r, c);
}

static void effect_unroll(v2r_ctx *r, const cutscene_copy *c)
{
    unroll(r, c);
}

static void effect_dissolve(v2r_ctx *r, const cutscene_copy *c)
{
    dissolve(r, c);
}

static void effect_pages(v2r_ctx *r, const cutscene_copy *c)
{
    pages(r, c);
}

static void effect_music(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_call(r, c->effect_music_call);
}

static void effect_sound(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_set_a(r, 0, c->effect_sound_call);
    v2r_call(r, c->effect_sound_call);
}

/* TOKUSHU(n): the special effect n (1-9) of the table, nothing for 0. */
static void tokushu(v2r_ctx *r, const cutscene_copy *c)
{
    static const struct {
        size_t entry;
        cutscene_fn run;
    } k_effects[9] = {
        {offsetof(cutscene_code, effect_unroll), effect_unroll},
        {offsetof(cutscene_code, effect_dissolve), effect_dissolve},
        {offsetof(cutscene_code, effect_pages), effect_pages},
        {offsetof(cutscene_code, effect_zoom), effect_zoom},
        {0, NULL}, /* the text hidden (display library) */
        {0, NULL}, /* the text shown */
        {offsetof(cutscene_code, sample), sample},
        {offsetof(cutscene_code, effect_music), effect_music},
        {offsetof(cutscene_code, effect_sound), effect_sound},
    };
    const uint16_t n = arg(r, c, SCRIPT_ARG5);
    uint32_t pointer;
    uint32_t expected = 0;

    v2r_set_d(r, 0, n);
    if (n == 0) {
        return;
    }
    v2r_set_d(r, 0, (uint16_t)((uint16_t)(n - 1u) << 2));
    pointer = v2r_rd32(r, game_indexed(c->effects, v2r_d(r, 0)));
    v2r_set_a(r, 0, pointer);
    if (n <= 9 && k_effects[n - 1].run != NULL) {
        memcpy(&expected, (const char *)&c->code + k_effects[n - 1].entry, sizeof expected);
    }
    if (expected != 0 && expected == pointer) {
        k_effects[n - 1].run(r, c);
    } else {
        v2r_call(r, pointer);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Text: the window scrolled, the wait for RETURN
 */

/* The current window's lines moved up a line (planes 0-2 at once, twice), from bounds. */
static void text_scroll(v2r_ctx *r, const cutscene_copy *c)
{
    const display_library *d = c->display;
    const uint16_t window = rd16(r, d->window);
    const uint32_t entry = d->windows + (uint32_t)(uint16_t)(window - 1u) * 0x10u;
    const uint16_t left = rd16(r, d->bounds);
    const uint16_t top = rd16(r, d->bounds + 2u);
    const uint16_t right = rd16(r, d->bounds + 4u);
    const uint16_t bottom = rd16(r, d->bounds + 6u);
    const uint32_t line =
        ((uint32_t)(uint16_t)((uint32_t)top * 0x10u) * 0x80u) + (uint32_t)left * 2u;
    const uint32_t dest = line + 0xE00000u;
    const uint32_t from = line + 8u * 0x80u + 0xE00000u;
    const uint16_t width = (uint16_t)(right - left);
    const uint32_t d1 = (uint32_t)left * 2u;
    const uint32_t d1_width = (d1 & 0xFFFF0000u) | width;
    const uint32_t d6 = 0x80u - (d1_width << 1);
    const uint32_t d5 = ((d1_width << 1) & 0xFFFF0000u) | (uint16_t)d6;
    const uint16_t rows = (uint16_t)(bottom - top);

    v2r_wr32(r, d->window_at, entry);
    v2r_set_a(r, 1, entry);
    super_enter(r, c);
    v2r_wr16(r, 0xE8002A, (uint16_t)(v2r_rd16(r, 0xE8002A) & 0xFE0Fu));
    v2r_wr16(r, 0xE8002A, (uint16_t)(v2r_rd16(r, 0xE8002A) | 0x170u));
    wr16(r, c->scroll_passes, 2);
    do {
        uint32_t a0 = from;
        uint32_t a1 = dest;
        uint16_t n = rows;

        do {
            for (unsigned l = 0; l < 0x10u; ++l) {
                uint16_t w = width;

                do {
                    wr16(r, a1, rd16(r, a0));
                    a0 += 2;
                    a1 += 2;
                } while (--w != 0);
                a0 += d5;
                a1 += d5;
            }
        } while (--n != 0);
        wr16(r, c->scroll_passes, (uint16_t)(rd16(r, c->scroll_passes) - 1u));
    } while (rd16(r, c->scroll_passes) != 0);
    v2r_wr16(r, 0xE8002A, (uint16_t)(v2r_rd16(r, 0xE8002A) & 0xFEFFu));
    v2r_wr16(r, 0xE8002A, (uint16_t)(v2r_rd16(r, 0xE8002A) | 0xF0u));
    v2r_set_d(r, 0, (dest & 0xFFFF0000u) | width);
    v2r_set_d(r, 1, d1_width);
    v2r_set_d(r, 2, rows);
    v2r_set_d(r, 3, rows);
    v2r_set_d(r, 4, 0);
    v2r_set_d(r, 5, d5);
    v2r_set_d(r, 6, 0x20000);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, dest);
    v2r_set_a(r, 2, from);
    v2r_set_a(r, 3, dest);
    super_leave(r, c);
}

/* Colour 10 of the text palette cycled through 32 values, a busy wait each. */
static void colour_cycle(v2r_ctx *r, const cutscene_copy *c)
{
    uint16_t colour = 1;

    super_enter(r, c);
    for (unsigned n = 0; n < 0x20u; ++n) {
        v2r_wr16(r, 0xE82214, colour);
        colour = (uint16_t)(colour + 0x40u);
        /* add.w #$40,d0; a count down from $4000; subq.w #1,d1; bne.s */
        v2r_delay(r, 8u + delay_count_down(0x4000) + T_SUBQ_W + T_BCC_BACK);
    }
    v2r_set_d(r, 0, colour);
    v2r_set_d16(r, 1, 0);
    v2r_set_d(r, 2, 0);
    v2r_set_a(r, 0, 0xE82214);
    super_leave(r, c);
}

/* The window full: its bottom line of marks ($81AE, then $81A5) in colour 10, until RETURN. */
static void wait_page(v2r_ctx *r, const cutscene_copy *c)
{
    const display_library *d = c->display;
    const glyph_set *g = &d->text_glyphs;
    const uint16_t left = rd16(r, d->bounds);
    const uint16_t marks = (uint16_t)(((uint16_t)(rd16(r, d->bounds + 4u) - left) >> 1) - 1u);

    wr16(r, g->colour, 0xA);
    v2r_set_d16(r, 0, left);
    v2r_set_d16(r, 1, marks);
    wr16(r, c->page_count, marks);
    do {
        wr16(r, g->character, 0x81AE);
        display_draw_glyph(r, d, g);
        wr16(r, g->x, (uint16_t)(rd16(r, g->x) + 1u));
        wr16(r, c->page_count, (uint16_t)(rd16(r, c->page_count) - 1u));
    } while (rd16(r, c->page_count) != 0);
    wr16(r, g->character, 0x81A5);
    display_draw_glyph(r, d, g);
    wr16(r, g->x, rd16(r, d->bounds));
    do {
        v2r_set_d(r, 1, 0);
        v2r_iocs(r, 0x03); /* _KEY_INIT */
        colour_cycle(r, c);
        super_enter(r, c);
        v2r_set_a(r, 0, c->read_input);
        v2r_call(r, c->read_input);
        super_leave(r, c);
        v2r_set_d16(r, 0, rd16(r, d->key));
    } while ((uint16_t)v2r_d(r, 0) != 0xD);
    wr16(r, g->colour, 0xF);
}

/* ---------------------------------------------------------------------------------------------
 * The part of a page a scroll brings in view cleared (display_scroll's routine)
 */

static void scroll_clear(v2r_ctx *r, const cutscene_copy *c)
{
    const game_registers kept = game_keep(r);
    const uint32_t entry = v2r_a(r, 0);
    const uint32_t a = c->script->scroll_args;
    uint32_t base = 0xB80000;
    uint16_t n;
    uint16_t dy;
    uint16_t dx;

    v2r_wr32(r, c->scroll_entry, entry);
    super_enter(r, c);
    n = rd16(r, a);
    do {
        base += 0x80000u;
    } while (n-- != 0);
    wr16(r, c->scroll_up, 0);
    dy = rd16(r, a + 4u);
    {
        uint16_t lines = dy;
        uint16_t d1 = 0;

        if ((int16_t)dy < 0) {
            d1 = (uint16_t)(dy + 0x200u);
            lines = (uint16_t)-dy;
            wr16(r, c->scroll_up, 0xFF);
        }
        if (lines != 0) {
            uint32_t at;

            d1 = (uint16_t)(d1 - rd16(r, v2r_rd32(r, c->scroll_entry) + 2u));
            d1 = (uint16_t)((uint16_t)(d1 + 2u) & 0x1FFu);
            d1 = (uint16_t)(0x1FFu - d1);
            at = base + ((uint32_t)d1 << 10);
            for (uint32_t l = 0; l < lines; ++l) {
                for (uint32_t i = 0; i < 0x200u; ++i) {
                    wr16(r, at, 0);
                    at += 2;
                }
            }
        }
    }
    dx = rd16(r, a + 2u);
    {
        uint16_t columns = dx;
        bool none = dx == 0;

        if ((int16_t)dx < 0) {
            columns = (uint16_t)-dx;
            none = (uint16_t)(dx + 0x200u) == 0; /* the test reads the flags of that sum */
        }
        if (!none) {
            /* The place computed is not used: each column clears one word of a page
             * after another (the game's slip). */
            uint32_t column = base - 2u;

            for (uint32_t k = 0; k < columns; ++k) {
                column += 2u;
                wr16(r, column, 0);
                column += 0x200u * 0x400u;
            }
        }
    }
    super_leave(r, c);
    game_restore(r, &kept, GAME_ALL_D, GAME_ALL_A);
}

/* ---------------------------------------------------------------------------------------------
 * BGMASK
 */

static void sp_on(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    v2r_iocs(r, 0xC0); /* _SP_INIT */
    v2r_iocs(r, 0xC1); /* _SP_ON */
}

static void super_on(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, 0x81);
    v2r_wr32(r, c->bg_ssp, v2r_d(r, 0));
}

static void super_off(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_set_a(r, 1, v2r_rd32(r, c->bg_ssp));
    v2r_iocs(r, 0x81);
}

/* Palette block 1 of the sprites (and the first colour of block 2: 17 words). */
static void bg_palette(v2r_ctx *r, const cutscene_copy *c)
{
    super_on(r, c);
    for (uint32_t i = 0; i < 17u; ++i) {
        wr16(r, 0xE82220u + 2u * i, rd16(r, c->bg_palette + 2u * i));
    }
    v2r_set_a(r, 0, 0xE82220u + 2u * 17u);
    v2r_set_a(r, 1, c->bg_palette + 2u * 17u);
    v2r_set_d16(r, 0, 0xFFFF);
    super_off(r, c);
}

/* Pattern 0 empty, pattern 1 of colour 1 (16x16). */
static void bg_patterns(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_set_d(r, 1, 0);
    v2r_set_d(r, 2, 1);
    v2r_set_a(r, 1, c->pattern_off);
    v2r_iocs(r, 0xC4); /* _SP_DEFCG */
    v2r_set_d(r, 1, 1);
    v2r_set_d(r, 2, 1);
    v2r_set_a(r, 1, c->pattern_on);
    v2r_iocs(r, 0xC4);
}

/* BG0 on page 0, shown. */
static void bg_control(v2r_ctx *r, const cutscene_copy *c)
{
    (void)c;
    v2r_set_d(r, 1, 0);
    v2r_set_d(r, 2, 0);
    v2r_set_d(r, 3, 1);
    v2r_iocs(r, 0xCA); /* _BGCTRLST */
}

/* The cell of the loop set to pattern mode + $100. */
static void bg_cell(v2r_ctx *r, const cutscene_copy *c)
{
    const uint32_t v = c->bgmask_vars;

    v2r_set_d(r, 1, 0);
    v2r_set_d(r, 2, rd16(r, v + 0x10u));
    v2r_set_d(r, 3, rd16(r, v + 0x12u));
    v2r_set_d(r, 4, (uint16_t)(rd16(r, v) | 0x100u));
    v2r_iocs(r, 0xCD); /* _BGTEXTST */
}

/* The cells of the rectangle (x1, y1)-(x2, y2), row after row. */
static void bgmask_cells(v2r_ctx *r, const cutscene_copy *c)
{
    const uint32_t v = c->bgmask_vars;
    const uint16_t width = (uint16_t)(rd16(r, v + 6u) - rd16(r, v + 2u) + 1u);

    wr16(r, c->bgmask_done, 0xFF);
    v2r_set_d16(r, 0, width);
    wr16(r, v + 0xAu, width);
    wr16(r, v + 0xCu, width);
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, v + 8u) - rd16(r, v + 4u) + 1u));
    wr16(r, v + 0xEu, (uint16_t)v2r_d(r, 0));
    wr16(r, v + 0x12u, rd16(r, v + 4u));
    do {
        wr16(r, v + 0xAu, rd16(r, v + 0xCu));
        wr16(r, v + 0x10u, rd16(r, v + 2u));
        do {
            bg_cell(r, c);
            wr16(r, v + 0x10u, (uint16_t)(rd16(r, v + 0x10u) + 1u));
            wr16(r, v + 0xAu, (uint16_t)(rd16(r, v + 0xAu) - 1u));
        } while (rd16(r, v + 0xAu) != 0);
        wr16(r, v + 0x12u, (uint16_t)(rd16(r, v + 0x12u) + 1u));
        wr16(r, v + 0xEu, (uint16_t)(rd16(r, v + 0xEu) - 1u));
    } while (rd16(r, v + 0xEu) != 0);
}

/* The whole screen of cells cleared (pattern 0). */
static void bgmask_screen(v2r_ctx *r, const cutscene_copy *c)
{
    const uint32_t v = c->bgmask_vars;

    wr16(r, v + 2u, 0);
    wr16(r, v + 4u, 0);
    wr16(r, v + 6u, 0x1F);
    wr16(r, v + 8u, 0x1F);
    wr16(r, v, 0);
    bgmask_cells(r, c);
}

/* BGMASK: the first time, the sprites, BG and patterns set up and the screen cleared; the cells. */
static void bgmask(v2r_ctx *r, const cutscene_copy *c)
{
    const uint32_t v = c->bgmask_vars;

    if (rd16(r, c->bgmask_done) == 0) {
        uint32_t kept[5];

        /* D0-D4 loaded (their low words) and pushed, the screen set up, then pulled back. */
        for (unsigned i = 0; i < 5; ++i) {
            kept[i] = (v2r_d(r, i) & 0xFFFF0000u) | rd16(r, v + 2u * i);
        }
        sp_on(r, c);
        bg_palette(r, c);
        bg_patterns(r, c);
        bg_control(r, c);
        bgmask_screen(r, c);
        for (unsigned i = 0; i < 5; ++i) {
            v2r_set_d(r, i, kept[i]);
            wr16(r, v + 2u * i, (uint16_t)kept[i]);
        }
    }
    bgmask_cells(r, c);
}

/* ---------------------------------------------------------------------------------------------
 * VAL1: the script runner
 */

/* The variables of the script forgotten. */
static void variables_cleared(v2r_ctx *r, const cutscene_copy *c)
{
    const script_engine *s = c->script;

    for (uint32_t i = 0; i < 0x640u; ++i) {
        v2r_wr8(r, s->names + i, 0);
    }
    for (uint32_t i = 0; i < 0xC8u; ++i) {
        wr16(r, s->values + 2u * i, 0);
    }
    v2r_set_a(r, 0, s->values + 0x190u);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* The script read from the disk (packed) into text VRAM ($E08000). */
static void script_file(v2r_ctx *r, const cutscene_copy *c)
{
    v2r_wr32(r, c->fs_name, c->script_name);
    v2r_call(r, c->fs_open);
    if (rd16(r, c->fs_found) == 0xFFFF) {
        return;
    }
    v2r_call(r, c->script->code.enter_supervisor);
    v2r_wr32(r, c->fs_to, c->sample_area);
    v2r_call(r, c->fs_read_file);
    v2r_wr32(r, c->unpack_from, c->sample_area);
    v2r_wr32(r, c->unpack_to, c->read_area);
    wr16(r, c->unpack_flag, 0xFF);
    unpack_picture(r);
    for (uint32_t i = 0; i < 0x2000u; ++i) {
        v2r_wr32(r, 0xE08000u + 4u * i, v2r_rd32(r, c->read_area + 4u * i));
    }
    v2r_set_a(r, 0, c->read_area + 0x8000u);
    v2r_set_a(r, 1, 0xE10000);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_call(r, c->script->code.leave_supervisor);
}

/* The screen at the end: the sound's fade waited for, the palettes faded out, the text cleared. */
static void script_ends(v2r_ctx *r, const cutscene_copy *c)
{
    delay(r, c);
    v2r_call(r, c->script->code.enter_supervisor);
    for (;;) {
        v2r_set_d8(r, 0, (uint8_t)(v2r_rd8(r, c->sound_status) & 0x7Fu));
        if ((uint8_t)v2r_d(r, 0) == 0) {
            break;
        }
        v2r_wait_for_interrupt(r);
    }
    v2r_call(r, c->script->code.leave_supervisor);
    v2r_call(r, c->display->code.clear_palette);
    v2r_call(r, c->display->code.clear_text_palette);
    wr16(r, c->script->gjiwa_mode, 1);
    for (int16_t n = 0x1F; n >= 0; --n) {
        const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | (uint16_t)n;

        v2r_set_d(r, 0, d0);
        v2r_call(r, c->display->code.fade_step);
        v2r_call(r, c->display->code.text_fade);
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)(n - 1));
    }
    text_cleared(r, c);
    v2r_call(r, c->script->code.music_stop);
}

/*
 * The line at the line pointer run: its command (its arguments evaluated)
 * or assignment, then the pointer on to the next line unless the command
 * moved it. True when the line ends the script (END); *line, where it is.
 */
static bool run_line(v2r_ctx *r, const cutscene_copy *c, uint32_t *line)
{
    const script_engine *s = c->script;
    uint32_t at;
    bool next_line = true;

    wr16(r, s->jumped, 0);
    at = v2r_rd32(r, s->line);
    *line = at;
    v2r_set_d(r, 0, v2r_rd8(r, at++));
    if ((uint8_t)v2r_d(r, 0) == 0xFF) {
        v2r_set_a(r, 0, at);
        v2r_wr32(r, s->text, at);
        script_condition(r, s);
    } else {
        uint32_t command;

        v2r_set_d8(r, 0, v2r_rd8(r, at++));
        v2r_set_a(r, 0, at);
        v2r_wr32(r, s->text, at);
        wr16(r, s->command, (uint16_t)v2r_d(r, 0));
        v2r_call(r, s->code.split_arguments);
        v2r_call(r, s->code.evaluate_arguments);
        v2r_set_d16(r, 0, (uint16_t)(rd16(r, s->command) - 1u));
        v2r_set_d(r, 0, v2r_d(r, 0) << 2);
        v2r_set_a(r, 1, c->commands + v2r_d(r, 0));
        command = v2r_rd32(r, v2r_a(r, 1));
        v2r_set_a(r, 0, command);
        v2r_call(r, command);
        if (rd16(r, s->ended) != 0) {
            return true;
        }
        next_line = rd16(r, s->jumped) == 0;
    }
    if (next_line) {
        at = v2r_rd32(r, s->line);
        for (;;) {
            uint8_t b;

            do {
                b = v2r_rd8(r, at++);
            } while (b != 0x0D);
            b = v2r_rd8(r, at++);
            if (b == 0x0A) {
                break;
            }
            --at;
        }
        v2r_set_d8(r, 0, 0x0A);
        v2r_set_a(r, 0, at);
        v2r_wr32(r, s->line, at);
    }
    return false;
}

/* ---------------------------------------------------------------------------------------------
 * The opening passed over a part at a time (opening_parts.h)
 */

enum {
    /* GLANG's room for the compiled script, from its start: the lines run before a part are put
       past its end. */
    GLANG_COMPILED_ROOM = 0xB800,
    /* The routine of GLANG's driver that stops its sample. */
    GLANG_SAMPLE_STOP = 0x04A232,
    IOCS_ADPCMMOD = 0x67,
    /* How long a wait of the script lasts between two looks at the presses: about half a frame. */
    WAIT_LOOK_CYCLES = 90000,
    TITLE_LINES_ROOM = 0x800,
    CPU_HZ = 10000000 /* the machine's clock, for the log */
};

/* While GLANG's script runs. */
static struct {
    bool on;          /* a parted opening runs: the rewrites running, the choice made, its parts */
    bool first;       /* the keys not read yet */
    uint32_t taken;   /* the presses noted that have been taken (opening_presses) */
    uint32_t line;    /* the last line run before the script's end (offset) */
    uint32_t size;    /* of the compiled script */
    int logged;       /* the part last told of in the log (-1: none) */
    opening_marks marks;
} g_parts;
static uint8_t g_compiled[GLANG_COMPILED_ROOM]; /* the compiled script, as it is in memory */

/* A press noted that the script has not taken yet. */
static bool parts_press_waiting(void)
{
    return g_parts.on && opening_presses() != g_parts.taken;
}

/* The part of the last line run told of in the log when it is a new one. */
static void parts_log(const v2r_ctx *r)
{
    static const char *const names[] = {"the logo", "the logo's fade", "the story",
                                        "the title screen"};
    const opening_part part = opening_part_of(&g_parts.marks, g_parts.line);

    if ((int)part != g_parts.logged) {
        g_parts.logged = (int)part;
        V2_LOGI("opening", "%s from %.2f s of machine time", names[part],
                (double)v2r_cycles(r) / (double)CPU_HZ);
    }
}

/* The opening's script compiled: its parts found when it is to be passed over a part at a time. */
static void parts_start(v2r_ctx *r, const cutscene_copy *c)
{
    const script_engine *s = c->script;
    uint32_t end;

    memset(&g_parts, 0, sizeof g_parts);
    if (c->phase != V2_PHASE_OPENING || !v2r_running(r) || !v2_opening_parted()) {
        return;
    }
    /* Looked at aside from the game: its time and its course unchanged until a press. */
    end = v2r_peek32(r, s->output);
    if (end > s->compiled && end - s->compiled < GLANG_COMPILED_ROOM) {
        g_parts.size = end - s->compiled;
        for (uint32_t i = 0; i < g_parts.size; ++i) {
            g_compiled[i] = v2r_peek8(r, s->compiled + i);
        }
        g_parts.on = opening_find_marks(g_compiled, g_parts.size, &g_parts.marks);
    }
    g_parts.first = true;
    g_parts.taken = opening_presses(); /* those before the opening: not its own */
    g_parts.logged = -1;
    if (!g_parts.on) {
        V2_LOGI("opening", "the script run has not the opening's three parts: a press ends it, as "
                           "in the game");
        return;
    }
    V2_LOGI("opening",
            "passed over a part at a time: the logo up to $%X, its fade up to $%X, the story up to "
            "$%X, the title screen up to $%X (offsets in the compiled script)%s",
            (unsigned)g_parts.marks.logo_fade, (unsigned)g_parts.marks.story,
            (unsigned)g_parts.marks.title, (unsigned)g_parts.marks.end,
            g_parts.marks.title_made ? ""
                                     : "; the story lacks what the title screen takes from it: "
                                       "a press in the story ends the opening");
}

/*
 * On to the line at target (an offset in the compiled script), from the last
 * line run: the lines skipped that set variables run, the subroutines'
 * returns forgotten, then the lines given (compiled), put past the script's
 * end; true when they fit there.
 */
static bool parts_jump(v2r_ctx *r, const cutscene_copy *c, uint32_t target, const uint8_t *lines,
                       uint32_t size)
{
    const script_engine *s = c->script;
    const uint32_t past_end = s->compiled + g_parts.size;
    uint32_t line;
    uint32_t run;

    if (size > GLANG_COMPILED_ROOM - g_parts.size) {
        return false;
    }
    wr16(r, s->calls, 0);
    wr16(r, c->display->endsei_pending, 0);
    for (line = opening_next_line(g_compiled, g_parts.size, g_parts.line); line < target;
         line = opening_next_line(g_compiled, g_parts.size, line)) {
        if (g_compiled[line] == 0xFF) {
            v2r_wr32(r, s->line, s->compiled + line);
            run_line(r, c, &run);
        }
    }
    for (uint32_t i = 0; i < size; ++i) {
        v2r_wr8(r, past_end + i, lines[i]);
    }
    v2r_wr32(r, s->line, past_end);
    while (v2r_rd32(r, s->line) < past_end + size) {
        if (run_line(r, c, &run)) {
            break; /* (none of them is END) */
        }
    }
    v2r_wr32(r, s->line, s->compiled + target);
    g_parts.line = target;
    return true;
}

/* A press in the logo: its sample stopped, then on to its fade (in no time); false if it cannot. */
static bool pass_logo(v2r_ctx *r, const cutscene_copy *c)
{
    uint8_t lines[64];
    const uint32_t size = opening_logo_lines(lines, sizeof lines);
    bool passed;

    if (size == 0 || size > GLANG_COMPILED_ROOM - g_parts.size) {
        return false;
    }
    V2_LOGI("opening", "the logo passed at %.2f s of machine time: on to its fade, then the story",
            (double)v2r_cycles(r) / (double)CPU_HZ);
    v2r_untimed_begin(r);
    v2r_set_d(r, 1, 0);
    v2r_iocs(r, IOCS_ADPCMMOD); /* the logo's sample stopped */
    passed = parts_jump(r, c, g_parts.marks.logo_fade, lines, size);
    v2r_untimed_end(r);
    return passed;
}

/* The text palette shown (16 words) and the one kept in memory (16): read, or put back. */
static void text_palettes_kept(v2r_ctx *r, const cutscene_copy *c, uint16_t kept[32], bool back)
{
    super_enter(r, c);
    for (uint32_t i = 0; i < 16u; ++i) {
        const uint32_t shown = TEXT_PALETTE + 2u * i;
        const uint32_t memory = c->display->text_palettes + 2u * i;

        if (back) {
            wr16(r, shown, kept[i]);
            wr16(r, memory, kept[16u + i]);
        } else {
            kept[i] = rd16(r, shown);
            kept[16u + i] = rd16(r, memory);
        }
    }
    super_leave(r, c);
}

/*
 * A press in the story: its sample stopped, the screen faded out as at the
 * end of the opening (the other presses made up to then counting for
 * nothing), then (in no time, on a black screen) the text palettes put back,
 * what the title screen takes from the story made again, and on to the title
 * screen. False when that cannot be made (nothing done then).
 */
static bool pass_story(v2r_ctx *r, const cutscene_copy *c)
{
    static uint8_t lines[TITLE_LINES_ROOM];
    const uint32_t size = opening_title_lines(g_compiled, g_parts.size, &g_parts.marks, lines,
                                              sizeof lines);
    uint16_t kept[32];

    if (size == 0 || size > GLANG_COMPILED_ROOM - g_parts.size) {
        return false;
    }
    V2_LOGI("opening",
            "the story passed at %.2f s of machine time: faded out, the title screen made ready, "
            "then shown from its start",
            (double)v2r_cycles(r) / (double)CPU_HZ);
    super_enter(r, c);
    v2r_call(r, GLANG_SAMPLE_STOP);
    super_leave(r, c);
    v2r_untimed_begin(r);
    text_palettes_kept(r, c, kept, false);
    v2r_untimed_end(r);
    script_ends(r, c);
    /* The presses made after the one taken, up to the end of the fade, count for nothing (as
       those of the logo's fade): the title screen shows from its start. */
    if (opening_presses() != g_parts.taken) {
        V2_LOGI("opening", "%u more press(es) as the story was passed: counted for nothing",
                (unsigned)(opening_presses() - g_parts.taken));
        g_parts.taken = opening_presses();
    }
    v2r_untimed_begin(r);
    text_palettes_kept(r, c, kept, true);
    parts_jump(r, c, g_parts.marks.title, lines, size);
    v2r_untimed_end(r);
    return true;
}

/*
 * The keys read after a line held a key, or a press is waiting: true when
 * the script goes on (the key held since the press taken last, a part
 * passed), false when it ends (a press in the title screen, the magic key
 * at the first reading of the keys, F5, a part that cannot be passed).
 */
static bool parts_pass(v2r_ctx *r, const cutscene_copy *c)
{
    const bool first = g_parts.first;
    bool magic;
    bool developer;

    g_parts.first = false;
    magic = v2r_peek16(r, c->key_skip) != 0;
    developer = !magic && v2r_peek16(r, c->skip) != 0; /* F5, read without the magic key only */
    if (developer || (first && magic)) {
        V2_LOGI("opening", "passed as a whole at %.2f s of machine time (%s)",
                (double)v2r_cycles(r) / (double)CPU_HZ,
                developer ? "F5: the music mode" : "the magic key held as the opening starts");
        return false;
    }
    if (opening_presses() != g_parts.taken) {
        ++g_parts.taken;
        switch (opening_part_of(&g_parts.marks, g_parts.line)) {
        case OPENING_LOGO:
            if (!pass_logo(r, c)) {
                V2_LOGI("opening", "the logo cannot be passed alone: the opening ends, as in the game");
                return false;
            }
            break;
        case OPENING_LOGO_FADE:
            V2_LOGI("opening", "a press during the logo's fade at %.2f s of machine time: the story "
                               "comes next",
                    (double)v2r_cycles(r) / (double)CPU_HZ);
            break;
        case OPENING_STORY:
            if (!g_parts.marks.title_made || !pass_story(r, c)) {
                V2_LOGI("opening", "the story cannot be passed alone: the opening ends, as in the game");
                return false;
            }
            break;
        case OPENING_TITLE:
        default:
            V2_LOGI("opening", "ended by a press in the title screen at %.2f s of machine time",
                    (double)v2r_cycles(r) / (double)CPU_HZ);
            return false;
        }
    }
    v2r_untimed_begin(r);
    wr16(r, c->skip, 0);
    v2r_untimed_end(r);
    return true;
}

/*
 * The compiled script run: each line's command (its arguments evaluated)
 * or assignment, then the next line unless the command moved; the keys
 * after each; until END or a key (or, parted, a key in the title screen).
 */
static void interpret(v2r_ctx *r, const cutscene_copy *c)
{
    const script_engine *s = c->script;

    v2r_wr32(r, s->line, s->compiled);
    parts_start(r, c);
    for (;;) {
        uint32_t line;

        if (run_line(r, c, &line)) {
            script_ends(r, c);
            return;
        }
        if (g_parts.on && line - s->compiled < g_parts.marks.end) {
            g_parts.line = line - s->compiled;
            parts_log(r);
        }
        keys(r, c);
        if (rd16(r, c->skip) == 0 && !parts_press_waiting()) {
            g_parts.first = false;
            continue;
        }
        if (g_parts.on && parts_pass(r, c)) {
            continue;
        }
        script_ends(r, c);
        return;
    }
}

/*
 * A cutscene of VAL1: the script read (unless already in text VRAM), its
 * variables forgotten, compiled, run.
 */
static void run(v2r_ctx *r, const cutscene_copy *c)
{
    const script_engine *s = c->script;

    v2_phase_note(c->phase);
    v2r_loading_begin(r); /* up to the run (native/rewrite.h) */
    wr16(r, c->runner_bgmask, 0);
    variables_cleared(r, c);
    wr16(r, c->display->back_when, 0xFF);
    wr16(r, s->ended, 0);
    if (rd16(r, c->script_loaded) == 0) {
        mode_4_cleared(r, c);
        v2r_call(r, c->display->code.text_palette_init);
        v2r_call(r, c->fs_drive_a);
        script_file(r, c);
        v2r_call(r, 0x090DB8); /* a routine left empty */
    }
    v2r_call(r, c->fs_drive_a);
    v2r_wr32(r, s->start, 0xE08000);
    wr16(r, s->variables, 0);
    wr16(r, c->display->rectangle_count, 0);
    v2r_set_a(r, 0, s->code.enter_supervisor);
    v2r_call(r, s->code.enter_supervisor);
    v2r_call(r, s->code.compile);
    v2r_set_a(r, 0, s->code.leave_supervisor);
    v2r_call(r, s->code.leave_supervisor);
    v2r_loading_end(r);
    interpret(r, c);
    if (rd16(r, c->script_loaded) == 0) {
        v2r_call(r, 0x089428); /* DOS _EXIT */
    }
}

/* ---------------------------------------------------------------------------------------------
 * The copies
 */

static const cutscene_copy k_glang = {
    .code =
        {
            .text_cleared = 0x0400FE,
            .text_clear = 0x040112,
            .r21_all_planes = 0x040128,
            .r21_off = 0x040132,
            .delay = 0x04022C,
            .keys = 0x040240,
            .picture = 0x0402E6,
            .command_mode = 0x0409D8,
            .picture_slide = 0x040C1A,
            .fill_rectangle = 0x040C48,
            .picture_kept = 0x040CC2,
            .tokushu = 0x040D18,
            .effect_unroll = 0x040D34,
            .effect_dissolve = 0x040D3A,
            .effect_pages = 0x040D40,
            /* .effect_music, .effect_sound: GLANG's start and stop of its driver (sound_glang.c) */
            .sample = 0x040D7A,
            .effect_zoom = 0x040DD6,
            .zoom_pages_call = 0x040E30,
            .zoom_call = 0x040E44,
            .pages = 0x040E80,
            .pages_fill = 0x040F32,
            .pages_get_all = 0x040F82,
            .pages_put_all = 0x040FCE,
            .pages_home = 0x041010,
            .pages_scroll_start = 0x04101E,
            .pages_scroll_step = 0x041044,
            .pages_get = 0x04106A,
            .pages_put = 0x0410BE,
            .unroll = 0x041102,
            .unroll_start = 0x04114C,
            .dissolve = 0x041176,
            .dissolve_pass = 0x0411A4,
            .dissolve_wait = 0x0411D8,
            .dissolve_four = 0x0411E4,
            .dissolve_1 = 0x0411F0,
            .dissolve_2 = 0x041226,
            .dissolve_3 = 0x04125A,
            .dissolve_4 = 0x041290,
            .dissolve_fill = 0x0412C6,
            .unroll_scroll_1 = 0x0412F0,
            .unroll_scroll_2 = 0x041316,
            .unroll_get = 0x04133C,
            .unroll_put = 0x041394,
            .unroll_next = 0x0413E0,
            .unroll_count = 0x0413E8,
            .unroll_fill = 0x0413F0,
            .palette_bank = 0x041840,
            .mode_4_cleared = 0x042DF2,
            .mode_4 = 0x042E08,
            .graphics_cleared = 0x042E1C,
            .wait_page = 0x043D88,
            .colour_cycle = 0x043E06,
            .text_scroll = 0x044470,
            .picture_rows = 0x044844,
            .scroll_clear = 0x044EB6,
            .zoom = 0x0454D4,
            .zoom_pages = 0x0459C0,
            .sp_on = 0x045AC4,
            .bgmask_screen = 0x045AE8,
            .bgmask = 0x045B42,
            .bgmask_cells = 0x045BA2,
            .bg_cell = 0x045C18,
            .bg_control = 0x045C66,
            .bg_patterns = 0x045C76,
            .bg_palette = 0x045D9C,
            .super_on = 0x045DD8,
            .super_off = 0x045DEE,
            .interpret = 0x04013C,
            .opening = 0x040000,
        },
    .script = &v2_script_glang,
    .display = &v2_display_glang,
    .phase = V2_PHASE_OPENING,
    .skip = 0x04A2D4,
    .key_skip = 0x04E5C6,
    .read_input = 0x0491F4,
    .picture_kind = 0x0477D8,
    .picture_slot = 0x04DDE2,
    .picture_x = 0x042FD4,
    .picture_y = 0x042FD6,
    .picture_size = 0x042FD0,
    .picture_name = 0x04038A,
    .picture_name_at = 0x047D54,
    .picture_page = 0x0448D8,
    .picture_at = 0x04381C,
    .picture_to = 0x0448DC,
    .read_area = 0x0DC9F0,
    .load_picture = 0x047754,
    .picture_flags = {0x047FB2, 0x047FB4, 0x047EF2},
    .fill = 0x040C9C,
    .effects = 0x04A6D6,
    .vars = 0x04A6FA,
    .zoom_page = 0x04ADBE,
    .zoom_rows = 0x04AFC6,
    .zoom_steps = 0x045576,
    .sample_name = 0x040DBE,
    .sample_chain = 0x040DCC,
    .sample_area = 0x0BE9F0,
    .fs_drive_a = 0x042D56,
    .fs_open = 0x04305A,
    .fs_read_file = 0x043622,
    .fs_name = 0x0435B8,
    .fs_found = 0x0433B8,
    .fs_to = 0x0437F8,
    .page_count = 0x044614,
    .scroll_passes = 0x04459E,
    .scroll_entry = 0x044F92,
    .scroll_up = 0x044F96,
    .bgmask_done = 0x045C16,
    .bgmask_vars = 0x045C40,
    .pattern_on = 0x045C9C,
    .pattern_off = 0x045D1C,
    .bg_palette = 0x045DB8,
    .bg_ssp = 0x045DFE,
    .script_loaded = 0x04A2CC,
    .commands = 0x04207A,
    .sound_status = 0x04E9AE,
};

static const cutscene_copy k_val1 = {
    .code =
        {
            .text_cleared = 0x0894DC,
            .text_clear = 0x0894F0,
            .r21_all_planes = 0x089506,
            .r21_off = 0x089510,
            .delay = 0x08960A,
            .keys = 0x08961E,
            .picture = 0x0896C4,
            .command_mode = 0x089DE8,
            .picture_slide = 0x08A02A,
            .fill_rectangle = 0x08A058,
            .picture_kept = 0x08A0D2,
            .tokushu = 0x08A128,
            .effect_unroll = 0x08A144,
            .effect_dissolve = 0x08A14A,
            .effect_pages = 0x08A150,
            .effect_music = 0x08A17A,
            .effect_sound = 0x08A180,
            .sample = 0x08A18A,
            .effect_zoom = 0x08A1E6,
            .zoom_pages_call = 0x08A240,
            .zoom_call = 0x08A254,
            .pages = 0x08A290,
            .pages_fill = 0x08A342,
            .pages_get_all = 0x08A392,
            .pages_put_all = 0x08A3DE,
            .pages_home = 0x08A420,
            .pages_scroll_start = 0x08A42E,
            .pages_scroll_step = 0x08A454,
            .pages_get = 0x08A47A,
            .pages_put = 0x08A4CE,
            .unroll = 0x08A512,
            .unroll_start = 0x08A55C,
            .dissolve = 0x08A586,
            .dissolve_pass = 0x08A5B4,
            .dissolve_wait = 0x08A5E8,
            .dissolve_four = 0x08A5F4,
            .dissolve_1 = 0x08A600,
            .dissolve_2 = 0x08A636,
            .dissolve_3 = 0x08A66A,
            .dissolve_4 = 0x08A6A0,
            .dissolve_fill = 0x08A6D6,
            .unroll_scroll_1 = 0x08A700,
            .unroll_scroll_2 = 0x08A726,
            .unroll_get = 0x08A74C,
            .unroll_put = 0x08A7A4,
            .unroll_next = 0x08A7F0,
            .unroll_count = 0x08A7F8,
            .unroll_fill = 0x08A800,
            .palette_bank = 0x08AC50,
            .mode_4_cleared = 0x08C272,
            .mode_4 = 0x08C288,
            .graphics_cleared = 0x08C29C,
            .wait_page = 0x08D228,
            .colour_cycle = 0x08D2A6,
            .text_scroll = 0x08D910,
            .picture_rows = 0x08DCE4,
            .scroll_clear = 0x08E356,
            .zoom = 0x08E974,
            .zoom_pages = 0x08EE60,
            .sp_on = 0x08F6C0,
            .bgmask_screen = 0x08F6E4,
            .bgmask = 0x08F73E,
            .bgmask_cells = 0x08F79E,
            .bg_cell = 0x08F814,
            .bg_control = 0x08F862,
            .bg_patterns = 0x08F872,
            .bg_palette = 0x08F998,
            .super_on = 0x08F9D4,
            .super_off = 0x08F9EA,
            .run = 0x0893B4,
            .variables_cleared = 0x0894A0,
            .interpret = 0x08951A,
            .script_file = 0x08C036,
            .mode_8_cleared = 0x08C26C,
            .mode_10_cleared = 0x08C278,
            .mode_8 = 0x08C27E,
            .mode_10 = 0x08C292,
        },
    .script = &v2_script_val1,
    .display = &v2_display_val1,
    .phase = V2_PHASE_CUTSCENE,
    .skip = 0x09B7A6,
    .key_skip = 0x09FB7E,
    .read_input = 0x091C22,
    .picture_kind = 0x0913F8,
    .picture_slot = 0x09F38E,
    .picture_x = 0x08C454,
    .picture_y = 0x08C456,
    .picture_size = 0x08C450,
    .picture_name = 0x089768,
    .picture_name_at = 0x091974,
    .picture_page = 0x08DD78,
    .picture_at = 0x08CC9C,
    .picture_to = 0x08DD7C,
    .read_area = 0x0F3A6E,
    .load_picture = 0x091374,
    .picture_flags = {0x091BD2, 0x091BD4, 0x091B12},
    .fill = 0x08A0AC,
    .effects = 0x09BBA8,
    .vars = 0x09BBCC,
    .zoom_page = 0x09C2BE,
    .zoom_rows = 0x09C4C6,
    .zoom_steps = 0x08EA16,
    .sample_name = 0x08A1CE,
    .sample_chain = 0x08A1DC,
    .sample_area = 0x0D5A6E,
    .effect_music_call = 0x08C184,
    .effect_sound_call = 0x08C1BC,
    .fs_drive_a = 0x08C1D6,
    .fs_open = 0x08C4DA,
    .fs_read_file = 0x08CAA2,
    .fs_name = 0x08CA38,
    .fs_found = 0x08C838,
    .fs_to = 0x08CC78,
    .page_count = 0x08DAB4,
    .scroll_passes = 0x08DA3E,
    .scroll_entry = 0x08E432,
    .scroll_up = 0x08E436,
    .bgmask_done = 0x08F812,
    .bgmask_vars = 0x08F83C,
    .pattern_on = 0x08F898,
    .pattern_off = 0x08F918,
    .bg_palette = 0x08F9B4,
    .bg_ssp = 0x08F9FA,
    .script_name = 0x09BC1A,
    .script_loaded = 0x09B79E,
    .runner_bgmask = 0x08F812,
    .commands = 0x08B48A,
    .sound_status = 0x09BC46,
    .unpack_from = 0x09FB70,
    .unpack_to = 0x09FB6C,
    .unpack_flag = 0x09FB74,
};

/*
 * The opening (GLANG's program): the text cleared, then, unless its script
 * is already in text VRAM, the screen mode, the text palette, the script
 * (SAMPLE1.TXT), the list of names and the settings read from drive A
 * (opening.c, file_loading.c); the script compiled and run to its end. Up
 * to the run, a loading scope (native/rewrite.h).
 * Never compared: the system starts it, and it plays the whole opening.
 */
static void opening(v2r_ctx *r, const cutscene_copy *c)
{
    const script_engine *s = c->script;

    v2_phase_note(c->phase);
    v2r_loading_begin(r);
    text_cleared(r, c);
    wr16(r, c->display->back_when, 0xFF);
    wr16(r, s->ended, 0);
    if (rd16(r, c->script_loaded) == 0) {
        mode_4_cleared(r, c);
        v2r_call(r, c->display->code.text_palette_init);
        v2r_call(r, c->fs_drive_a);
        v2r_call(r, 0x042C26); /* the script */
        v2r_call(r, 0x047138); /* the list of names */
        v2r_call(r, 0x0471BC); /* the settings */
    }
    v2r_call(r, c->fs_drive_a);
    v2r_wr32(r, s->start, 0xE08000);
    wr16(r, s->variables, 0);
    wr16(r, c->display->rectangle_count, 0);
    v2r_set_a(r, 0, s->code.enter_supervisor);
    v2r_call(r, s->code.enter_supervisor);
    v2r_call(r, s->code.compile);
    v2r_set_a(r, 0, s->code.leave_supervisor);
    v2r_call(r, s->code.leave_supervisor);
    v2r_loading_end(r);
    interpret(r, c);
}

void cutscene_run_val1(v2r_ctx *r)
{
    run(r, &k_val1);
}

/*
 * A wait of GLANG's script (opening_parts.h): while a parted opening runs,
 * the delay made in steps (the same time as at once), a press noted and not
 * taken yet ending it; the next reading of the keys takes the press.
 */
void opening_wait(v2r_ctx *r, uint64_t cycles)
{
    if (!g_parts.on || !v2r_running(r)) {
        v2r_delay(r, cycles);
        return;
    }
    while (cycles > 0 && !parts_press_waiting()) {
        const uint64_t step = cycles < WAIT_LOOK_CYCLES ? cycles : WAIT_LOOK_CYCLES;

        v2r_delay(r, step);
        cycles -= step;
    }
}

/* The routines, as the game calls them, their copy as their data. */
#define AS_ROUTINE(name)                                                                           \
    static void name##_routine(v2r_ctx *r)                                                         \
    {                                                                                              \
        name(r, copy_of(r));                                                                       \
    }

AS_ROUTINE(text_cleared)
AS_ROUTINE(text_clear)
AS_ROUTINE(r21_all_planes)
AS_ROUTINE(r21_off)
AS_ROUTINE(delay)
AS_ROUTINE(keys)
AS_ROUTINE(picture)
AS_ROUTINE(command_mode)
AS_ROUTINE(picture_slide)
AS_ROUTINE(fill_rectangle)
AS_ROUTINE(picture_kept)
AS_ROUTINE(tokushu)
AS_ROUTINE(effect_unroll)
AS_ROUTINE(effect_dissolve)
AS_ROUTINE(effect_pages)
AS_ROUTINE(effect_music)
AS_ROUTINE(effect_sound)
AS_ROUTINE(sample)
AS_ROUTINE(effect_zoom)
AS_ROUTINE(zoom_pages_call)
AS_ROUTINE(zoom_step)
AS_ROUTINE(pages)
AS_ROUTINE(pages_fill)
AS_ROUTINE(pages_get_all)
AS_ROUTINE(pages_put_all)
AS_ROUTINE(pages_home)
AS_ROUTINE(pages_scroll_start)
AS_ROUTINE(pages_scroll_step)
AS_ROUTINE(pages_get)
AS_ROUTINE(pages_put)
AS_ROUTINE(unroll)
AS_ROUTINE(unroll_start)
AS_ROUTINE(dissolve)
AS_ROUTINE(dissolve_pass)
AS_ROUTINE(dissolve_wait)
AS_ROUTINE(dissolve_four)
AS_ROUTINE(dissolve_1)
AS_ROUTINE(dissolve_2)
AS_ROUTINE(dissolve_3)
AS_ROUTINE(dissolve_4)
AS_ROUTINE(fill_from_registers)
AS_ROUTINE(unroll_scroll_1)
AS_ROUTINE(unroll_scroll_2)
AS_ROUTINE(unroll_get)
AS_ROUTINE(unroll_put)
AS_ROUTINE(unroll_next)
AS_ROUTINE(unroll_count)
AS_ROUTINE(unroll_fill)
AS_ROUTINE(palette_bank)
AS_ROUTINE(mode_4_cleared)
AS_ROUTINE(mode_4)
AS_ROUTINE(graphics_cleared)
AS_ROUTINE(wait_page)
AS_ROUTINE(colour_cycle)
AS_ROUTINE(text_scroll)
AS_ROUTINE(picture_rows)
AS_ROUTINE(scroll_clear)
AS_ROUTINE(zoom)
AS_ROUTINE(zoom_pages)
AS_ROUTINE(sp_on)
AS_ROUTINE(bgmask_screen)
AS_ROUTINE(bgmask)
AS_ROUTINE(bgmask_cells)
AS_ROUTINE(bg_cell)
AS_ROUTINE(bg_control)
AS_ROUTINE(bg_patterns)
AS_ROUTINE(bg_palette)
AS_ROUTINE(super_on)
AS_ROUTINE(super_off)
AS_ROUTINE(run)
AS_ROUTINE(variables_cleared)
AS_ROUTINE(interpret)
AS_ROUTINE(script_file)
AS_ROUTINE(mode_8_cleared)
AS_ROUTINE(mode_10_cleared)
AS_ROUTINE(mode_8)
AS_ROUTINE(mode_10)
AS_ROUTINE(opening)

/* A routine: its entry in cutscene_code, its rewrite, name and budget. */
typedef struct cutscene_routine {
    size_t entry;
    void (*run)(v2r_ctx *r);
    const char *name;
    uint32_t budget;
} cutscene_routine;

#define CODE(field) offsetof(cutscene_code, field)
#define R(field, fn) {CODE(field), fn##_routine, "cutscene_" #fn, 0}
/* Busy waits, whole effects, a whole cutscene: a larger budget. */
#define LONG(field, fn) {CODE(field), fn##_routine, "cutscene_" #fn, 300000000u}

/*
 * Not attached: the waits for the display and the blank (a loop on their
 * first instruction), the copy of the SEIGYO hooks' search (it returns past
 * its caller: $0416DC, $08AAEC, compared in WMOJI and ENDSEI), the picture
 * loaders' loop (VAL1 $0913FC, GLANG $0477DC).
 */
static const cutscene_routine k_routines[] = {
    R(text_cleared, text_cleared),
    R(text_clear, text_clear),
    R(r21_all_planes, r21_all_planes),
    R(r21_off, r21_off),
    R(delay, delay),
    R(keys, keys),
    LONG(picture, picture),
    R(command_mode, command_mode),
    LONG(picture_slide, picture_slide),
    R(fill_rectangle, fill_rectangle),
    LONG(picture_kept, picture_kept),
    LONG(tokushu, tokushu),
    LONG(effect_unroll, effect_unroll),
    LONG(effect_dissolve, effect_dissolve),
    LONG(effect_pages, effect_pages),
    R(effect_music, effect_music),
    R(effect_sound, effect_sound),
    R(sample, sample),
    LONG(effect_zoom, effect_zoom),
    R(zoom_pages_call, zoom_pages_call),
    LONG(zoom_call, zoom_step),
    LONG(pages, pages),
    R(pages_fill, pages_fill),
    R(pages_get_all, pages_get_all),
    R(pages_put_all, pages_put_all),
    R(pages_home, pages_home),
    R(pages_scroll_start, pages_scroll_start),
    R(pages_scroll_step, pages_scroll_step),
    R(pages_get, pages_get),
    R(pages_put, pages_put),
    LONG(unroll, unroll),
    R(unroll_start, unroll_start),
    LONG(dissolve, dissolve),
    LONG(dissolve_pass, dissolve_pass),
    R(dissolve_wait, dissolve_wait),
    R(dissolve_four, dissolve_four),
    R(dissolve_1, dissolve_1),
    R(dissolve_2, dissolve_2),
    R(dissolve_3, dissolve_3),
    R(dissolve_4, dissolve_4),
    R(dissolve_fill, fill_from_registers),
    R(unroll_scroll_1, unroll_scroll_1),
    R(unroll_scroll_2, unroll_scroll_2),
    R(unroll_get, unroll_get),
    R(unroll_put, unroll_put),
    R(unroll_next, unroll_next),
    R(unroll_count, unroll_count),
    R(unroll_fill, unroll_fill),
    LONG(palette_bank, palette_bank),
    R(mode_4_cleared, mode_4_cleared),
    R(mode_4, mode_4),
    R(graphics_cleared, graphics_cleared),
    LONG(wait_page, wait_page),
    LONG(colour_cycle, colour_cycle),
    R(text_scroll, text_scroll),
    R(picture_rows, picture_rows),
    R(scroll_clear, scroll_clear),
    R(zoom, zoom),
    R(zoom_pages, zoom_pages),
    R(sp_on, sp_on),
    R(bgmask_screen, bgmask_screen),
    R(bgmask, bgmask),
    R(bgmask_cells, bgmask_cells),
    R(bg_cell, bg_cell),
    R(bg_control, bg_control),
    R(bg_patterns, bg_patterns),
    R(bg_palette, bg_palette),
    R(super_on, super_on),
    R(super_off, super_off),
    LONG(run, run),
    R(variables_cleared, variables_cleared),
    LONG(interpret, interpret),
    LONG(script_file, script_file),
    R(mode_8_cleared, mode_8_cleared),
    R(mode_10_cleared, mode_10_cleared),
    R(mode_8, mode_8),
    R(mode_10, mode_10),
    LONG(opening, opening),
};

size_t v2_valis2_cutscene_routines(v2r_routine *out)
{
    static const struct {
        const char *module;
        const cutscene_copy *copy;
    } copies[] = {{"GLANG", &k_glang}, {"VAL1", &k_val1}};
    size_t n = 0;

    for (size_t c = 0; c < sizeof copies / sizeof copies[0]; ++c) {
        for (size_t i = 0; i < sizeof k_routines / sizeof k_routines[0]; ++i) {
            const cutscene_routine *routine = &k_routines[i];
            uint32_t entry;

            memcpy(&entry, (const char *)&copies[c].copy->code + routine->entry, sizeof entry);
            if (entry == 0) {
                continue;
            }
            if (out != NULL) {
                out[n].module = copies[c].module;
                out[n].entry = entry;
                out[n].run = routine->run;
                out[n].name = routine->name;
                out[n].data = copies[c].copy;
                out[n].scratch = 0;
                out[n].flags = false;
                out[n].budget = routine->budget;
                out[n].handler = false;
                out[n].run_only = false;
            }
            ++n;
        }
    }
    return n;
}
