/*
 * The scenery drawn from the map (scenery.h): cells of 8x8 dots, each a
 * quarter of a block of the map, into the graphic page (and, in the scenes
 * that show the map on BG1, into BG1), at their place modulo 64 cells.
 * Drawn: the cells that come into view as the screen scrolls, the whole
 * screen when a scene starts, and the screen again with its fixed parts.
 */
#include "valis2/scenery.h"

enum {
    STAGE_STARTS = 0x09A6EA,  /* by scene: the screen's first column and row of cells (words) */
    REDRAWN_PARTS = 0x09A746, /* 4 x (column, row, columns, rows) from V_CELL_X, Y */
    STAGE_FLAGS = 0x09A798,   /* words by scene */
    V_STAGE_FLAG = 0x09A796,
    STAGE_PALETTES = 0x09A82E, /* words by scene: offset of its colours, 0: none */
    PALETTES = 0x09BE72,
    SPRITE_PALETTE_14 = 0xE823C0,
    BG_PALETTE = 0x0E00,     /* the cells' palette (14) */
    BG_FIRST_BLOCK = 0xE0,   /* the first block with cells on BG1 */
    BG_FIRST_BLOCK_7 = 0xD0, /* in scene 7 */
    SCREEN_CELLS = 0x22,     /* a screen and its edges: 34 cells */
    WHOLE_PAGE_CELLS = 0x40, /* the whole page: 64 cells */
    LOAD_MAP = 0x0878F8,     /* translated: the scene's map loaded */
    SUPER_ENTER = 0x08C2AE,
    SUPER_LEAVE = 0x08C2C4,
    BIG_BUDGET = 100000000
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

static void add16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    wr16(r, address, (uint16_t)(rd16(r, address) + value));
}

/* The registers a cell leaves (the routine draws cell after cell in them). */
typedef struct cell_registers {
    uint32_t d0, d1, d2, d5, d6, a0, a1;
} cell_registers;

/*
 * The cell at V_CELL_COLUMN, V_CELL_ROW (both 0 or more): a quarter of the
 * map's block, its four BG cells when the map shows on BG1 (for the blocks
 * that have them; the others clear them), then its 8x8 dots.
 */
static void draw_cell(v2r_ctx *r, cell_registers *k)
{
    const uint16_t column = rd16(r, V_CELL_COLUMN);
    const uint16_t row = rd16(r, V_CELL_ROW);
    const uint16_t quarter = (uint16_t)((row & 1u) + (column & 1u) * 2u);
    uint32_t index;
    uint16_t block;
    uint32_t picture;
    uint32_t page;

    wr16(r, V_BLOCK_Y, (uint16_t)(row >> 1));
    wr16(r, V_BLOCK_X, (uint16_t)(column >> 1));
    wr16(r, V_QUARTER, quarter);
    index = (uint16_t)(rd16(r, V_BLOCK_X) + (uint32_t)rd16(r, V_BLOCK_Y) * rd16(r, V_MAP_WIDTH));
    block = o_rd8(r, MAP_BLOCKS + index);
    k->d0 = index;
    k->a0 = MAP_BLOCKS;
    if (rd16(r, V_BG_BLOCKS) != 0) {
        const uint16_t first = rd16(r, V_STAGE) == 7 ? BG_FIRST_BLOCK_7 : BG_FIRST_BLOCK;
        const uint16_t at = (uint16_t)(((row & 0x3Eu) << 7) + ((column & 0x3Eu) << 1));
        uint16_t cell = block >= first ? (uint16_t)(block - first + 1u) : 0;

        cell = (uint16_t)(cell << 2 | BG_PALETTE);
        k->d5 = (k->d5 & 0xFFFF0000u) | at;
        k->d6 = (k->d6 & 0xFFFF0000u) | at;
        k->a0 = BG1_CELLS + at + 0x82u;
        k->d0 = cell;
        if (k->a0 < BG1_CELLS + 0x2000u) { /* always: the last cells end at $EBFFFF */
            o_wr16(r, BG1_CELLS + at, cell);
            o_wr16(r, BG1_CELLS + 0x80u + at, (uint16_t)(cell + 1u));
            o_wr16(r, BG1_CELLS + 2u + at, (uint16_t)(cell + 2u));
            o_wr16(r, BG1_CELLS + 0x82u + at, (uint16_t)(cell + 3u));
            k->d0 = (uint16_t)(cell + 3u);
            k->a0 = BG1_CELLS + 0x82u;
        }
    }
    /* The picture: eight blocks a row of 16 lines, the blocks from $80 on in the right half. */
    picture = block < 0x80 ? BLOCK_PICTURES : BLOCK_PICTURES + 0x80u;
    if (block >= 0x80) {
        block = (uint16_t)(block - 0x80u);
    }
    picture += (uint32_t)(block >> 3) << 12;
    picture += (uint32_t)(block & 7u) << 4;
    picture += o_rd32(r, plus_word(QUARTER_OFFSETS, (uint16_t)(quarter << 2)));
    k->d2 = (uint32_t)(rd16(r, V_CELL_COLUMN) & 0x3Fu) << 4;
    k->d1 = ((uint32_t)(rd16(r, V_CELL_ROW) & 0x3Fu) << 13) + k->d2;
    page = GRAPHIC_PAGE + k->d1;
    /* Eight lines of eight dots, a byte each, into the low bytes of the page's words. */
    for (uint32_t line = 0; line < 8; ++line) {
        for (uint32_t half = 0; half < 2; ++half) {
            const uint32_t dots = o_rd32(r, picture + line * 0x100u + half * 4u);

            for (uint32_t i = 0; i < 4; ++i) {
                o_wr8(r, page + line * 0x400u + half * 8u + 1u + 2u * i,
                      (uint8_t)(dots >> (24u - 8u * i)));
            }
            k->d0 = dots;
        }
    }
    k->a0 = picture;
    k->a1 = page;
}

/*
 * The cells from V_CELL_COLUMN, V_CELL_ROW, V_CELL_COLUMNS across and
 * V_CELL_ROWS down; those of a negative column or row are left out. The
 * column and row end past the last cell drawn (the column back to the
 * first one).
 */
void scenery_draw_cells(v2r_ctx *r)
{
    cell_registers k = {v2r_d(r, 0), v2r_d(r, 1), v2r_d(r, 2), v2r_d(r, 5),
                        v2r_d(r, 6), v2r_a(r, 0), v2r_a(r, 1)};
    uint16_t rows;

    wr16(r, V_FIRST_COLUMN, rd16(r, V_CELL_COLUMN));
    rows = (uint16_t)(rd16(r, V_CELL_ROWS) - 1u);
    for (;;) {
        uint16_t columns = (uint16_t)(rd16(r, V_CELL_COLUMNS) - 1u);

        for (;;) {
            if ((int16_t)rd16(r, V_CELL_COLUMN) >= 0 && (int16_t)rd16(r, V_CELL_ROW) >= 0) {
                draw_cell(r, &k);
            }
            add16(r, V_CELL_COLUMN, 1);
            if (columns-- == 0) {
                break;
            }
        }
        wr16(r, V_CELL_COLUMN, rd16(r, V_FIRST_COLUMN));
        add16(r, V_CELL_ROW, 1);
        if (rows-- == 0) {
            break;
        }
    }
    v2r_set_d(r, 0, k.d0);
    v2r_set_d(r, 1, k.d1);
    v2r_set_d(r, 2, k.d2);
    v2r_set_d16(r, 3, 0xFFFF);
    v2r_set_d16(r, 4, 0xFFFF);
    v2r_set_d(r, 5, k.d5);
    v2r_set_d(r, 6, k.d6);
    v2r_set_a(r, 0, k.a0);
    v2r_set_a(r, 1, k.a1);
}

/* The cells of part I of a table (column, row, columns, rows), from the screen's cell on. */
static void draw_part(v2r_ctx *r, uint32_t table, unsigned i)
{
    const uint32_t part = table + 8u * i;

    wr16(r, V_CELL_COLUMN, rd16(r, part));
    wr16(r, V_CELL_ROW, rd16(r, part + 2));
    wr16(r, V_CELL_COLUMNS, rd16(r, part + 4));
    wr16(r, V_CELL_ROWS, rd16(r, part + 6));
    v2r_set_a(r, 0, part + 8);
    v2r_set_d16(r, 0, rd16(r, V_CELL_X));
    add16(r, V_CELL_COLUMN, rd16(r, V_CELL_X));
    v2r_set_d16(r, 0, rd16(r, V_CELL_Y));
    add16(r, V_CELL_ROW, rd16(r, V_CELL_Y));
    scenery_draw_cells(r);
}

/* The edges come into view, those asked for (V_EDGES), from the last one to the first. */
void scenery_draw_edges(v2r_ctx *r)
{
    const uint32_t d0 = v2r_d(r, 0);

    for (unsigned i = 4; i-- > 0;) {
        v2r_set_a(r, 0, V_EDGES + 2u * i);
        if (rd16(r, V_EDGES + 2u * i) != 0) {
            draw_part(r, V_EDGE_CELLS, i);
        }
    }
    v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | 0xFFFFu);
}

/* The screen drawn: its four edges, then the row of cells above it. */
static void scenery_draw_screen(v2r_ctx *r)
{
    for (unsigned i = 0; i < 4; ++i) {
        wr16(r, V_EDGES + 2u * i, 0xFF);
    }
    scenery_draw_edges(r);
    wr16(r, V_CELL_COLUMN, 0xFFFF);
    wr16(r, V_CELL_ROW, 0xFFFF);
    wr16(r, V_CELL_COLUMNS, SCREEN_CELLS);
    wr16(r, V_CELL_ROWS, 1);
    v2r_set_d16(r, 0, rd16(r, V_CELL_X));
    add16(r, V_CELL_COLUMN, rd16(r, V_CELL_X));
    v2r_set_d16(r, 0, rd16(r, V_CELL_Y));
    add16(r, V_CELL_ROW, rd16(r, V_CELL_Y));
    scenery_draw_cells(r);
}

/* The scene's first cell (column, row): A0 past the column. */
static uint32_t stage_start(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) << 2);
    const uint32_t from = plus_word(STAGE_STARTS, offset);

    v2r_set_a(r, 0, from + 2);
    return from;
}

/*
 * The screen where the scene starts (two cells below the row of the table):
 * its place in the map, as the scroll of this frame too; its cells drawn,
 * and the scroll registers set.
 */
static void scenery_stage_position(v2r_ctx *r)
{
    uint32_t from;
    uint16_t column;
    uint16_t row;

    wr16(r, V_CELL_COLUMNS, SCREEN_CELLS);
    wr16(r, V_CELL_ROWS, SCREEN_CELLS);
    from = stage_start(r);
    column = rd16(r, from);
    wr16(r, V_CELL_COLUMN, column);
    wr16(r, V_CELL_X, column);
    wr16(r, V_SCENERY_X, (uint16_t)(column << 3));
    wr16(r, V_SCROLL_X, (uint16_t)(column << 3));
    row = (uint16_t)(rd16(r, from + 2) + 2u);
    wr16(r, V_CELL_ROW, row);
    wr16(r, V_CELL_Y, row);
    wr16(r, V_SCENERY_Y, (uint16_t)(row << 3));
    wr16(r, V_SCROLL_Y, (uint16_t)(row << 3));
    v2r_set_d16(r, 0, (uint16_t)(row << 3));
    scenery_draw_cells(r);
    scroll_near_position(r);
    scroll_near_registers(r);
}

/* The scene's start drawn, in supervisor mode. */
static void scenery_stage_start(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    scenery_stage_position(r);
    scenery_draw_screen(r);
    v2r_call(r, SUPER_LEAVE);
}

/* The next scene's cells at the place of its table (the screen's place kept). */
static void scenery_next_position(v2r_ctx *r)
{
    uint32_t from;
    uint16_t row;

    wr16(r, V_CELL_COLUMNS, SCREEN_CELLS);
    wr16(r, V_CELL_ROWS, SCREEN_CELLS);
    from = stage_start(r);
    wr16(r, V_CELL_COLUMN, rd16(r, from));
    wr16(r, V_CELL_X, rd16(r, from));
    row = rd16(r, from + 2);
    wr16(r, V_CELL_ROW, row);
    wr16(r, V_CELL_Y, row);
    v2r_set_d16(r, 0, row);
    scenery_draw_cells(r);
}

/* The next scene's map loaded and drawn (the scene that scrolls into the next one). */
static void scenery_next_stage(v2r_ctx *r)
{
    wr16(r, V_STAGE, rd16(r, V_STAGE));
    v2r_call(r, LOAD_MAP);
    scenery_next_position(r);
    scenery_draw_screen(r);
}

/* The whole page drawn again (64 x 64 cells) from the screen's place, in supervisor mode. */
static void scenery_redraw_page(v2r_ctx *r)
{
    wr16(r, V_CELL_COLUMNS, WHOLE_PAGE_CELLS);
    wr16(r, V_CELL_ROWS, WHOLE_PAGE_CELLS);
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_SCENERY_X) >> 3));
    wr16(r, V_CELL_COLUMN, (uint16_t)(rd16(r, V_SCENERY_X) >> 3));
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_SCENERY_Y) >> 3));
    wr16(r, V_CELL_ROW, (uint16_t)(rd16(r, V_SCENERY_Y) >> 3));
    v2r_call(r, SUPER_ENTER);
    scenery_draw_cells(r);
    v2r_call(r, SUPER_LEAVE);
}

/* Four parts of the screen drawn again (table REDRAWN_PARTS), in supervisor mode. */
static void scenery_redraw_parts(v2r_ctx *r)
{
    uint32_t d0;

    v2r_call(r, SUPER_ENTER);
    d0 = v2r_d(r, 0);
    for (unsigned i = 4; i-- > 0;) {
        draw_part(r, REDRAWN_PARTS, i);
    }
    v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | 0xFFFFu);
    v2r_call(r, SUPER_LEAVE);
}

static void scenery_redraw(v2r_ctx *r)
{
    scenery_redraw_page(r);
    scenery_redraw_parts(r);
}

/* The scene's flag of its table noted. */
static void scenery_stage_flag(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) * 2u);

    wr16(r, V_STAGE_FLAG, 0);
    v2r_set_a(r, 0, STAGE_FLAGS);
    v2r_set_d16(r, 0, offset);
    if (rd16(r, plus_word(STAGE_FLAGS, offset)) != 0) {
        wr16(r, V_STAGE_FLAG, 0xFF);
    }
}

/* The scene's colours (if it has them) to sprite palette 14, colour 0 cleared, in supervisor mode.
 */
static void scenery_palette(v2r_ctx *r)
{
    uint16_t offset;

    v2r_call(r, SUPER_ENTER);
    offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) * 2u);
    v2r_set_a(r, 0, STAGE_PALETTES);
    offset = rd16(r, plus_word(STAGE_PALETTES, offset));
    v2r_set_d16(r, 0, offset);
    if (offset != 0) {
        const uint32_t from = plus_word(PALETTES, offset) + 2u;

        wr16(r, SPRITE_PALETTE_14, 0);
        for (uint32_t i = 0; i < 15; ++i) {
            wr16(r, SPRITE_PALETTE_14 + 2u + 2u * i, rd16(r, from + 2u * i));
        }
        v2r_set_a(r, 0, from + 30u);
        v2r_set_a(r, 1, SPRITE_PALETTE_14 + 32u);
        v2r_set_d16(r, 0, 0xFFFF);
    }
    v2r_call(r, SUPER_LEAVE);
}

#define D(entry, run, budget) {"VAL1", entry, run, #run, NULL, 0, false, budget, false, false}

const v2r_routine v2_scenery_table[] = {
    D(0x087158, scenery_stage_start, BIG_BUDGET),    D(0x08716E, scenery_next_stage, BIG_BUDGET),
    D(0x0871E2, scenery_stage_position, BIG_BUDGET), D(0x08724C, scenery_next_position, BIG_BUDGET),
    D(0x087290, scenery_redraw, BIG_BUDGET),         D(0x087296, scenery_redraw_page, BIG_BUDGET),
    D(0x0872D0, scenery_redraw_parts, BIG_BUDGET),   D(0x087326, scenery_draw_screen, BIG_BUDGET),
    D(0x087386, scenery_draw_cells, BIG_BUDGET),     D(0x087A38, scenery_stage_flag, 0),
    D(0x087A60, scenery_draw_edges, BIG_BUDGET),     D(0x087B3A, scenery_palette, 0),
};

const size_t v2_scenery_table_count = sizeof v2_scenery_table / sizeof v2_scenery_table[0];
