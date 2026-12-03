/*
 * The objects placed on the map of a scene (act.h): a byte a block of 16x16
 * dots in text VRAM (MAP_OBJECTS, as large as the map), 0 where there is
 * none, else the type of the object. Each time the screen's place in the map
 * changes block, the blocks that come into view at its edges (a column at
 * the right, at the left, a row below, above, and the corners) are looked
 * at, by the scanners each scene turns on, and the objects found listed:
 * type, place in the map, place on the screen. Those of type $1F or more
 * are then spawned (2000 added to their screen X marks their origin).
 *
 * In the enhanced gameplay (appear.h), in a scene whose view follows Yuko,
 * the scanners of the top, of the left and of their corners also look at the
 * blocks just beyond theirs, for the enemies only: listed after the scanner's
 * own finds, in no time.
 */
#include "valis2/act.h"
#include "valis2/appear.h"
#include "valis2/gameplay.h"

enum {
    MAP_OBJECTS = 0xE15200,   /* text VRAM: the map of the objects */
    V_FOUND_COUNT = 0x09FD94, /* word: the objects found */
    FOUND = 0x09FD96,         /* 8 bytes each: type, place in the map, x and y on the screen */
    V_FOUND_END = 0x0A00B6,   /* long: the next entry */
    V_BLOCK_LEFT = 0x097F78,  /* words: the screen's place, rounded to a block */
    V_BLOCK_TOP = 0x097F7A,
    V_SHIFT_X = 0x097F7C, /* words: minus the dots past the block */
    V_SHIFT_Y = 0x097F7E,
    V_LAST_BLOCK_X = 0x097DE6, /* words: the block of the last look */
    V_LAST_BLOCK_Y = 0x097DE8,
    V_BLOCK_CHANGED = 0x097DEA,
    V_LOOK_ALWAYS = 0x097DFC,
    SCANNERS = 0x097DC2,       /* 9 longs: the scanners */
    SCANNERS_ON = 0x097DEC,    /* 9 words: set for each scanner of the scene */
    SCENE_SCANNERS = 0x097DFE, /* 9 words by scene */
    FIXED_OBJECTS = 0x097F80,  /* 4 words by scene: the object of scanner 9 */
    SPAWN_X_MARK = 0x7D0,
    FIRST_SPAWNED = 0x1F,
    SCAN_LEFT = 0x081D84, /* the scanners */
    SCAN_ABOVE = 0x081E7E,
    SCAN_ABOVE_LEFT = 0x081EF6,
    SCAN_ABOVE_RIGHT = 0x081FCC,
    SCAN_BELOW_LEFT = 0x0820AE
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static uint32_t rd32(v2r_ctx *r, uint32_t address)
{
    return o_rd32(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

static void wr32(v2r_ctx *r, uint32_t address, uint32_t value)
{
    o_wr32(r, address, value);
}

static uint32_t low_word(uint32_t reg, uint32_t value)
{
    return (reg & 0xFFFF0000u) | (value & 0xFFFFu);
}

/* The registers a scanner works with, as the routine leaves them. */
typedef struct regs {
    uint32_t d[7];
    uint32_t a1;
} regs;

static void load_regs(v2r_ctx *r, regs *g)
{
    for (unsigned i = 0; i < 7; ++i) {
        g->d[i] = v2r_d(r, i);
    }
    g->a1 = v2r_a(r, 1);
}

static void store_regs(v2r_ctx *r, const regs *g)
{
    for (unsigned i = 0; i < 7; ++i) {
        v2r_set_d(r, i, g->d[i]);
    }
    v2r_set_a(r, 1, g->a1);
}

/* The block D0.w of the map (from A2, the index signed) listed if it holds an object. */
static void look(v2r_ctx *r, regs *g)
{
    const uint32_t at = v2r_a(r, 2) + (uint32_t)(int32_t)(int16_t)(uint16_t)g->d[0];
    const uint8_t type = o_rd8(r, at);

    if (type == 0) {
        return;
    }
    g->a1 = rd32(r, V_FOUND_END);
    g->d[2] = type;
    wr16(r, g->a1, (uint16_t)g->d[2]);
    wr16(r, g->a1 + 2u, (uint16_t)g->d[0]);
    wr16(r, g->a1 + 4u, (uint16_t)g->d[5]);
    wr16(r, g->a1 + 6u, (uint16_t)g->d[6]);
    g->a1 += 8u;
    wr32(r, V_FOUND_END, g->a1);
    wr16(r, V_FOUND_COUNT, (uint16_t)(rd16(r, V_FOUND_COUNT) + 1u));
}

/* D0, D1: the block's place (cleared, then the screen's place rounded). */
static void start(v2r_ctx *r, regs *g)
{
    g->d[0] = rd16(r, V_BLOCK_LEFT);
    g->d[1] = rd16(r, V_BLOCK_TOP);
}

/* D5, D6: the place on the screen of the first block looked at. */
static void screen_place(v2r_ctx *r, regs *g, uint16_t x, uint16_t y)
{
    g->d[5] = low_word(g->d[5], (uint16_t)(x + rd16(r, V_SHIFT_X)));
    g->d[6] = low_word(g->d[6], (uint16_t)(y + rd16(r, V_SHIFT_Y)));
}

/* Block (D0 / 16, D1 / 16) made an index: D1 times the width (in D_width). */
static void index_of(regs *g)
{
    g->d[0] = low_word(g->d[0], (uint16_t)g->d[0] >> 4);
    g->d[1] = low_word(g->d[1], (uint16_t)g->d[1] >> 4);
}

static void multiply(regs *g, unsigned width_reg)
{
    g->d[1] = (uint32_t)(uint16_t)g->d[1] * (uint16_t)g->d[width_reg];
    g->d[0] += g->d[1];
}

/*
 * Sixteen blocks from D0 (D4 the index): step added to D4 and 16 to D5 (a
 * row) or D6 (a column) between two.
 */
static void sixteen(v2r_ctx *r, regs *g, bool row)
{
    g->d[4] = g->d[0];
    g->d[3] = low_word(g->d[3], 0xF);
    for (int n = 0; n < 16; ++n) {
        g->d[0] = g->d[4];
        look(r, g);
        if (row) {
            g->d[5] = low_word(g->d[5], (uint16_t)g->d[5] + 0x10u);
            g->d[4] = low_word(g->d[4], (uint16_t)g->d[4] + 1u);
        } else {
            g->d[6] = low_word(g->d[6], (uint16_t)g->d[6] + 0x10u);
            g->d[4] = low_word(g->d[4], (uint16_t)g->d[4] + rd16(r, V_MAP_WIDTH));
        }
    }
    g->d[3] = low_word(g->d[3], 0xFFFF);
}

/* The column that comes in at the right (while the map goes on). */
static void scan_right(v2r_ctx *r)
{
    regs g;

    load_regs(r, &g);
    start(r, &g);
    g.d[2] = low_word(g.d[2], rd16(r, V_MAP_WIDTH));
    g.d[4] = low_word(g.d[4], (uint16_t)g.d[2]);
    g.d[3] = low_word(g.d[3], rd16(r, V_MAP_HEIGHT));
    g.d[2] = low_word(g.d[2], (uint16_t)(g.d[2] << 4));
    g.d[0] = low_word(g.d[0], (uint16_t)g.d[0] + 0x110u);
    if ((uint16_t)g.d[0] < (uint16_t)g.d[2]) {
        index_of(&g);
        multiply(&g, 4);
        screen_place(r, &g, 0x120, 0x10);
        sixteen(r, &g, false);
    }
    store_regs(r, &g);
}

/* The column that comes in at the left. */
static void scan_left(v2r_ctx *r)
{
    regs g;

    load_regs(r, &g);
    start(r, &g);
    g.d[2] = low_word(g.d[2], rd16(r, V_MAP_WIDTH));
    g.d[3] = low_word(g.d[3], rd16(r, V_MAP_HEIGHT));
    g.d[0] = low_word(g.d[0], (uint16_t)g.d[0] - 0x20u);
    if ((int16_t)g.d[0] >= 0) {
        index_of(&g);
        multiply(&g, 2);
        screen_place(r, &g, 0xFFF0, 0x10);
        sixteen(r, &g, false);
    }
    store_regs(r, &g);
}

/* The row that comes in below. */
static void scan_below(v2r_ctx *r)
{
    regs g;

    load_regs(r, &g);
    start(r, &g);
    g.d[2] = low_word(g.d[2], rd16(r, V_MAP_WIDTH));
    g.d[4] = low_word(g.d[4], (uint16_t)g.d[2]);
    g.d[3] = low_word(g.d[3], rd16(r, V_MAP_HEIGHT));
    g.d[3] = low_word(g.d[3], (uint16_t)(g.d[3] << 4));
    g.d[1] = low_word(g.d[1], (uint16_t)g.d[1] + 0x100u);
    if ((uint16_t)g.d[1] < (uint16_t)g.d[3]) {
        index_of(&g);
        multiply(&g, 4);
        screen_place(r, &g, 0x10, 0x110);
        sixteen(r, &g, true);
    }
    store_regs(r, &g);
}

/* The row that comes in above. */
static void scan_above(v2r_ctx *r)
{
    regs g;

    load_regs(r, &g);
    start(r, &g);
    g.d[2] = low_word(g.d[2], rd16(r, V_MAP_WIDTH));
    g.d[3] = low_word(g.d[3], rd16(r, V_MAP_HEIGHT));
    g.d[1] = low_word(g.d[1], (uint16_t)g.d[1] - 0x10u);
    if ((int16_t)g.d[1] >= 0) {
        index_of(&g);
        multiply(&g, 2);
        screen_place(r, &g, 0x10, 0);
        sixteen(r, &g, true);
    }
    store_regs(r, &g);
}

/* A corner's block: the screen's place moved by (dx, dy), tested against the map's edges. */
typedef enum edge { LOW, HIGH } edge;

static void corner(v2r_ctx *r, regs *g, edge x_edge, uint16_t x_move, edge y_edge, uint16_t y_move,
                   uint16_t screen_x, uint16_t screen_y)
{
    const bool keep_width = x_edge == HIGH;
    unsigned width_reg = keep_width ? 4u : 2u;

    g->d[0] = 0;
    g->d[1] = 0;
    start(r, g);
    g->d[2] = low_word(g->d[2], rd16(r, V_MAP_WIDTH));
    if (keep_width) {
        g->d[4] = low_word(g->d[4], (uint16_t)g->d[2]);
    }
    g->d[3] = low_word(g->d[3], rd16(r, V_MAP_HEIGHT));
    /* The map's size in dots: its width before the tests, its height before them too when
       the right edge is tested, else after the left edge's test (as each routine does). */
    if (x_edge == HIGH) {
        g->d[2] = low_word(g->d[2], (uint16_t)(g->d[2] << 4));
        if (y_edge == HIGH) {
            g->d[3] = low_word(g->d[3], (uint16_t)(g->d[3] << 4));
        }
    }
    if (x_edge == HIGH) {
        g->d[0] = low_word(g->d[0], (uint16_t)g->d[0] + x_move);
        if ((uint16_t)g->d[0] >= (uint16_t)g->d[2]) {
            return;
        }
    } else {
        g->d[0] = low_word(g->d[0], (uint16_t)g->d[0] - x_move);
        if ((int16_t)g->d[0] < 0) {
            return;
        }
        if (y_edge == HIGH) {
            g->d[3] = low_word(g->d[3], (uint16_t)(g->d[3] << 4));
        }
    }
    if (y_edge == HIGH) {
        g->d[1] = low_word(g->d[1], (uint16_t)g->d[1] + y_move);
        if ((uint16_t)g->d[1] >= (uint16_t)g->d[3]) {
            return;
        }
    } else {
        g->d[1] = low_word(g->d[1], (uint16_t)g->d[1] - y_move);
        if ((int16_t)g->d[1] < 0) {
            return;
        }
    }
    index_of(g);
    screen_place(r, g, screen_x, screen_y);
    multiply(g, width_reg);
    look(r, g);
}

/* The blocks above-left, and above. */
static void scan_above_left(v2r_ctx *r)
{
    regs g;

    load_regs(r, &g);
    corner(r, &g, LOW, 0x20, LOW, 0x10, 0xFFF0, 0);
    corner(r, &g, LOW, 0x10, LOW, 0x10, 0, 0);
    store_regs(r, &g);
}

/* The blocks above-right, and above the screen's last column. */
static void scan_above_right(v2r_ctx *r)
{
    regs g;

    load_regs(r, &g);
    corner(r, &g, HIGH, 0x110, LOW, 0x10, 0x120, 0);
    corner(r, &g, HIGH, 0x100, LOW, 0x10, 0x110, 0);
    store_regs(r, &g);
}

/* The blocks below-left, and below. */
static void scan_below_left(v2r_ctx *r)
{
    regs g;

    load_regs(r, &g);
    corner(r, &g, LOW, 0x20, HIGH, 0x100, 0xFFF0, 0x110);
    corner(r, &g, LOW, 0x10, HIGH, 0x100, 0, 0x110);
    store_regs(r, &g);
}

/* The blocks below-right, and below the screen's last column. */
static void scan_below_right(v2r_ctx *r)
{
    regs g;

    load_regs(r, &g);
    corner(r, &g, HIGH, 0x110, HIGH, 0x100, 0x120, 0x110);
    corner(r, &g, HIGH, 0x100, HIGH, 0x100, 0x110, 0x110);
    store_regs(r, &g);
}

/* The scene's fixed object, listed at each look (never used). */
static void scan_fixed(v2r_ctx *r)
{
    const uint32_t d0 = low_word(v2r_d(r, 0), (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) << 3));
    const uint32_t entry = FIXED_OBJECTS + (uint32_t)(int32_t)(int16_t)(uint16_t)d0;
    const uint16_t type = rd16(r, entry);
    const uint16_t x = rd16(r, entry + 2u);
    const uint16_t y = rd16(r, entry + 4u);
    const uint32_t place = (uint32_t)y * x;
    uint32_t to = rd32(r, V_FOUND_END);

    v2r_set_a(r, 0, entry + 6u);
    v2r_set_d16(r, 2, type);
    v2r_set_d16(r, 5, x);
    v2r_set_d16(r, 6, y);
    v2r_set_d(r, 0, place);
    wr16(r, to, type);
    wr16(r, to + 2u, (uint16_t)place);
    wr16(r, to + 4u, x);
    wr16(r, to + 6u, y);
    to += 8u;
    v2r_set_a(r, 1, to);
    wr32(r, V_FOUND_END, to);
    wr16(r, V_FOUND_COUNT, (uint16_t)(rd16(r, V_FOUND_COUNT) + 1u));
}

/* The look begins: no object found yet, the screen's place rounded to its block. */
static void look_begins(v2r_ctx *r)
{
    const uint16_t x = rd16(r, V_SCENERY_X);
    const uint16_t y = rd16(r, V_SCENERY_Y);

    wr16(r, V_FOUND_COUNT, 0);
    wr32(r, V_FOUND_END, FOUND);
    v2r_set_a(r, 2, MAP_OBJECTS);
    wr16(r, V_BLOCK_LEFT, (uint16_t)(x & 0xFFF0u));
    wr16(r, V_BLOCK_TOP, (uint16_t)(y & 0xFFF0u));
    wr16(r, V_SHIFT_X, (uint16_t)-(int16_t)(x & 0xFu));
    wr16(r, V_SHIFT_Y, (uint16_t)-(int16_t)(y & 0xFu));
    v2r_set_d16(r, 0, (uint16_t)(x & 0xFFF0u));
    v2r_set_d16(r, 1, (uint16_t)(y & 0xFFF0u));
    v2r_set_d16(r, 2, (uint16_t)-(int16_t)(x & 0xFu));
    v2r_set_d16(r, 3, (uint16_t)-(int16_t)(y & 0xFu));
}

/* Whether the screen's place changed block since the last look. */
static void block_changed(v2r_ctx *r)
{
    const uint16_t x = (uint16_t)(rd16(r, V_SCENERY_X) >> 4);
    const uint16_t y = (uint16_t)(rd16(r, V_SCENERY_Y) >> 4);

    wr16(r, V_BLOCK_CHANGED, 0);
    v2r_set_d16(r, 0, x);
    v2r_set_d16(r, 1, y);
    if (x != rd16(r, V_LAST_BLOCK_X) || y != rd16(r, V_LAST_BLOCK_Y)) {
        wr16(r, V_BLOCK_CHANGED, 0xFF);
    }
}

/* The block looked at noted. */
static void block_noted(v2r_ctx *r)
{
    const uint16_t x = (uint16_t)(rd16(r, V_SCENERY_X) >> 4);
    const uint16_t y = (uint16_t)(rd16(r, V_SCENERY_Y) >> 4);

    v2r_set_d16(r, 0, x);
    v2r_set_d16(r, 1, y);
    wr16(r, V_LAST_BLOCK_X, x);
    wr16(r, V_LAST_BLOCK_Y, y);
}

/* The scanners of the scene turned on. */
static void scanners_of_scene(v2r_ctx *r)
{
    const uint32_t offset = (uint32_t)(uint16_t)(rd16(r, V_STAGE) - 1u) * 0x12u;
    /* ADDA.W: the low word of the product, sign-extended (scene 0 reads before the table). */
    const uint32_t from = SCENE_SCANNERS + (uint32_t)(int32_t)(int16_t)(uint16_t)offset;

    v2r_set_d(r, 0, offset);
    for (unsigned i = 0; i < 9; ++i) {
        wr16(r, SCANNERS_ON + 2u * i, rd16(r, from + 2u * i));
    }
    v2r_set_a(r, 0, from + 0x12u);
    v2r_set_a(r, 1, SCANNERS_ON + 0x12u);
    v2r_set_d16(r, 1, 0xFFFF);
}

/*
 * Enhanced (appear.h): the blocks a scanner looks at besides its own, from
 * X0 to X1 across and Y0 to Y1 down, in blocks from the screen's block (the
 * game's row of the top is -1, its column of the left -2).
 */
typedef struct beyond {
    uint32_t scanner;
    int8_t x0;
    int8_t x1;
    int8_t y0;
    int8_t y1;
} beyond;

enum {
    BEYOND_TOP = -1 - V2_APPEAR_ROWS_ABOVE,    /* the highest row looked at */
    BEYOND_LEFT = -2 - V2_APPEAR_COLUMNS_LEFT, /* the column furthest left */
    FOUND_LIMIT = V_FOUND_END                  /* the list of the objects found ends there */
};

static const beyond k_beyond[] = {
    {SCAN_ABOVE, 0, 15, BEYOND_TOP, -2},
    {SCAN_LEFT, BEYOND_LEFT, -3, 0, 15},
    {SCAN_ABOVE_LEFT, BEYOND_LEFT, -1, BEYOND_TOP, -2},
    {SCAN_ABOVE_LEFT, BEYOND_LEFT, -3, -1, -1},
    {SCAN_ABOVE_RIGHT, 16, 17, BEYOND_TOP, -2},
    {SCAN_BELOW_LEFT, BEYOND_LEFT, -3, 16, 16},
};

/* The enemy of the block (BX, BY) of the map listed, as look does, if there is one and room. */
static void look_beyond_at(v2r_ctx *r, int bx, int by, int width, int height, int dx, int dy)
{
    uint16_t index;
    uint8_t type;
    uint32_t to;

    if (bx < 0 || by < 0 || bx >= width || by >= height) {
        return;
    }
    index = (uint16_t)(by * width + bx);
    type = o_rd8(r, MAP_OBJECTS + (uint32_t)(int32_t)(int16_t)index);
    if (type < V2_APPEAR_FIRST_ENEMY) {
        return; /* none, or an item: the game's edges */
    }
    to = rd32(r, V_FOUND_END);
    if (to + 8u > FOUND_LIMIT) {
        return;
    }
    wr16(r, to, type);
    wr16(r, to + 2u, index);
    wr16(r, to + 4u, (uint16_t)(0x10 + 16 * dx + (int16_t)rd16(r, V_SHIFT_X)));
    wr16(r, to + 6u, (uint16_t)(0x10 + 16 * dy + (int16_t)rd16(r, V_SHIFT_Y)));
    wr32(r, V_FOUND_END, to + 8u);
    wr16(r, V_FOUND_COUNT, (uint16_t)(rd16(r, V_FOUND_COUNT) + 1u));
}

/* Enhanced: the blocks beyond the scanner's own looked at, in no time. */
static void look_beyond(v2r_ctx *r, uint32_t scanner)
{
    int block_x;
    int block_y;
    int width;
    int height;

    v2r_untimed_begin(r);
    block_x = rd16(r, V_BLOCK_LEFT) >> 4;
    block_y = rd16(r, V_BLOCK_TOP) >> 4;
    width = rd16(r, V_MAP_WIDTH);
    height = rd16(r, V_MAP_HEIGHT);
    for (size_t i = 0; i < sizeof k_beyond / sizeof k_beyond[0]; ++i) {
        const beyond *b = &k_beyond[i];

        if (b->scanner != scanner) {
            continue;
        }
        for (int dy = b->y0; dy <= b->y1; ++dy) {
            for (int dx = b->x0; dx <= b->x1; ++dx) {
                look_beyond_at(r, block_x + dx, block_y + dy, width, height, dx, dy);
            }
        }
    }
    v2r_untimed_end(r);
}

/* The scanners turned on run. */
static void run_scanners(v2r_ctx *r)
{
    static void (*const scanners[9])(v2r_ctx *r) = {
        scan_right,       scan_left,       scan_below,       scan_above, scan_above_left,
        scan_above_right, scan_below_left, scan_below_right, scan_fixed,
    };
    const bool appear = gameplay_looks_beyond(r); /* enhanced: they look beyond their blocks */

    for (uint16_t n = 0; n < 9; ++n) {
        const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | n;

        v2r_set_a(r, 0, SCANNERS);
        v2r_set_a(r, 1, SCANNERS_ON);
        v2r_set_d16(r, 0, (uint16_t)(n << 1));
        if (rd16(r, SCANNERS_ON + 2u * n) != 0) {
            const uint32_t scanner = rd32(r, SCANNERS + 4u * n);

            v2r_set_d16(r, 0, (uint16_t)(n << 2));
            v2r_set_a(r, 0, scanner);
            switch (scanner) {
            case 0x081D02:
                scanners[0](r);
                break;
            case 0x081D84:
                scanners[1](r);
                break;
            case 0x081E00:
                scanners[2](r);
                break;
            case 0x081E7E:
                scanners[3](r);
                break;
            case 0x081EF6:
                scanners[4](r);
                break;
            case 0x081FCC:
                scanners[5](r);
                break;
            case 0x0820AE:
                scanners[6](r);
                break;
            case 0x08218C:
                scanners[7](r);
                break;
            case 0x081CCA:
                scanners[8](r);
                break;
            default:
                v2r_call(r, scanner);
                break;
            }
            if (appear) {
                look_beyond(r, scanner);
            }
        }
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)(n + 1u));
    }
}

/* The look of the frame: when the block changed (or always in some scenes), the edges looked at. */
static void look_at_edges(v2r_ctx *r)
{
    block_changed(r);
    scanners_of_scene(r);
    if (rd16(r, V_LOOK_ALWAYS) == 0 && rd16(r, V_BLOCK_CHANGED) == 0) {
        return;
    }
    look_begins(r);
    run_scanners(r);
    block_noted(r);
}

/* The objects found that are spawned (type $1F or more). */
static void map_objects(v2r_ctx *r)
{
    uint32_t entry = FOUND;
    uint16_t count;

    look_at_edges(r);
    v2r_set_a(r, 0, FOUND);
    count = rd16(r, V_FOUND_COUNT);
    v2r_set_d16(r, 0, count);
    if (count == 0) {
        return;
    }
    for (uint16_t n = (uint16_t)(count - 1u);; --n) {
        if (rd16(r, entry) < FIRST_SPAWNED) {
            entry += 8u;
        } else {
            const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | n;
            const uint16_t x = (uint16_t)(rd16(r, entry + 4u) + SPAWN_X_MARK);

            wr16(r, V_SPAWN_TYPE, rd16(r, entry));
            wr16(r, V_SPAWN_NUMBER, rd16(r, entry + 2u));
            v2r_set_d(r, 1, low_word(v2r_d(r, 1), x));
            v2r_set_d(r, 2, low_word(v2r_d(r, 2), rd16(r, entry + 6u)));
            wr16(r, V_SPAWN_X, x);
            wr16(r, V_SPAWN_Y, rd16(r, entry + 6u));
            entry += 8u;
            v2r_set_d(r, 0, d0);
            v2r_set_a(r, 0, entry);
            gameplay_map_spawn(true);
            object_spawn(r);
            gameplay_map_spawn(false);
            v2r_set_d(r, 0, d0);
        }
        v2r_set_a(r, 0, entry);
        v2r_set_d16(r, 0, (uint16_t)(n - 1u));
        if (n == 0) {
            break;
        }
    }
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_map_objects_table[] = {
    S(0x081B56, map_objects),       S(0x081BA4, look_at_edges),    S(0x081BC4, run_scanners),
    S(0x081BF6, scanners_of_scene), S(0x081C1C, block_noted),      S(0x081C3A, block_changed),
    S(0x081C6E, look_begins),       S(0x081CCA, scan_fixed),       S(0x081D02, scan_right),
    S(0x081D84, scan_left),         S(0x081E00, scan_below),       S(0x081E7E, scan_above),
    S(0x081EF6, scan_above_left),   S(0x081FCC, scan_above_right), S(0x0820AE, scan_below_left),
    S(0x08218C, scan_below_right),
};

const size_t v2_map_objects_table_count =
    sizeof v2_map_objects_table / sizeof v2_map_objects_table[0];
