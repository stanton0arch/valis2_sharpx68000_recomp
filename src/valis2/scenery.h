/*
 * The scenery of the acts (VAL1): the map of the scene, its scroll, and what
 * runs into what (Yuko against the map, the objects against Yuko, her sword
 * and her shots, the items she picks up).
 *
 * The map is a grid of blocks of 16x16 dots kept in text VRAM: its width and
 * height in blocks (words at $E10000), then a byte per block from $E10004,
 * row after row. A block number chooses
 *  - its picture, 16x16 dots of a byte each, kept in text VRAM from $E28000
 *    (eight blocks a row of $100 bytes, the blocks from $80 on in the right
 *    half): the scenery is drawn into the graphic page (one byte a dot);
 *  - in the scenes where the map shows on BG1 as well, a block of four BG
 *    cells (palette 14) for the numbers from $E0 on ($D0 in scene 7);
 *  - its solidity, a byte per block (the table loaded at $0B06D6): two bits
 *    for each quarter of 8x8 dots, 0 empty, 2 a floor Yuko lands on but
 *    goes up through, 1 or 3 solid.
 * The screen shows 256 dots of the map across and 192 down (the status bar
 * takes the rest). It scrolls by the moves Yuko makes near the edges of the
 * screen, or on its own: each frame, the step is clamped to the map, the
 * cells of 8x8 dots that come into view are drawn (a column or a row each
 * time the step adds up to 8 dots; the graphic page and BG1 wrap around at
 * 512 dots), and the scroll registers are set. A far layer (graphic pages 2
 * and 3) scrolls one dot for so many dots of the scenery.
 */
#ifndef V2_VALIS2_SCENERY_H
#define V2_VALIS2_SCENERY_H

#include "valis2/objects.h"

/* The map and the scenery drawn. */
enum {
    MAP = 0xE10000,            /* text VRAM: width and height in blocks, then the blocks */
    MAP_BLOCKS = 0xE10004,     /* a byte per block of 16x16 dots */
    BLOCK_PICTURES = 0xE28000, /* text VRAM: the blocks' pictures, a byte a dot */
    BLOCK_SOLIDITY = 0x0B06D6, /* a byte per block: two bits per quarter */
    GRAPHIC_PAGE = 0xC00000,   /* the scenery: $400 bytes a line, the dot in the low byte */
    BG1_CELLS = 0xEBE000,      /* BG data area 1: 64 cells of a word a line */
    SCREEN_WIDTH = 0x100,
    SCREEN_HEIGHT = 0xC0
};

/* VAL1's variables of the scenery and its scroll. */
enum {
    V_STAGE = 0x0975E2,     /* word: the scene, from 1 */
    V_MAP_WIDTH = 0x0879B8, /* words: the map's size in blocks */
    V_MAP_HEIGHT = 0x0879BA,
    V_MAP_RIGHT = 0x0879BC, /* words: the map's size in dots */
    V_MAP_BOTTOM = 0x0879BE,
    V_CELL_COLUMN = 0x08760E, /* words: the cells to draw, from this column and row */
    V_CELL_ROW = 0x087612,
    V_CELL_COLUMNS = 0x08760A, /* words: how many columns and rows */
    V_CELL_ROWS = 0x08760C,
    V_FIRST_COLUMN = 0x087610,
    V_BLOCK_X = 0x0875F4, /* words: the cell's block, and its quarter (0-3) */
    V_BLOCK_Y = 0x0875F6,
    V_QUARTER = 0x0875F8,
    QUARTER_OFFSETS = 0x0875FA, /* longs: where each quarter's dots start in a picture */
    V_BG_BLOCKS = 0x0981FE,     /* word: set: the map shows on BG1 too */
    V_PUSH_X = 0x09A5C2,        /* words: the scroll asked for (Yuko's push, the scene's) */
    V_PUSH_Y = 0x09A5C4,
    V_PUSH_SCROLLS_X = 0x09A5BE, /* words: set: the push scrolls (else it is dropped) */
    V_PUSH_SCROLLS_Y = 0x09A5C0,
    V_FAR_PERIOD_X = 0x09A5EA, /* words: dots of the scenery for a dot of the far layer */
    V_FAR_PERIOD_Y = 0x09A5EC,
    V_FAR_LIMITED_X = 0x09A5EE, /* words: set: the far layer stops at V_FAR_LIMIT_X, Y */
    V_FAR_LIMITED_Y = 0x09A5F0,
    V_FAR_COUNT_X = 0x09A5F2, /* words: the scenery's dots counted for the far layer */
    V_FAR_COUNT_Y = 0x09A5F4,
    V_SCENERY_X = 0x09A766, /* words: the screen's place in the map, in dots */
    V_SCENERY_Y = 0x09A768,
    V_NEXT_X = 0x09A76A,
    V_NEXT_Y = 0x09A76C,
    V_CELL_STEP_X = 0x09A76E, /* words: the dots scrolled since the last column, row drawn */
    V_CELL_STEP_Y = 0x09A770,
    V_FAR_STEP_X = 0x09A776, /* words: the far layer's step this frame */
    V_FAR_STEP_Y = 0x09A778,
    V_DIAGONALS = 0x09A77A, /* 4 words: frames scrolled down-left, down-right, up-left, up-right */
    V_AT_LEFT = 0x09A782,   /* words: set: the scroll stopped by an edge of the map */
    V_AT_TOP = 0x09A784,
    V_AT_RIGHT = 0x09A786,
    V_AT_BOTTOM = 0x09A788,
    V_NEAR_X = 0x09A78E, /* words: the scroll registers of the scenery (pages 0-1, BG1) */
    V_NEAR_Y = 0x09A790,
    V_FAR_X = 0x09A792, /* words: those of the far layer (pages 2-3) */
    V_FAR_Y = 0x09A794,
    V_EDGES = 0x09A7C2,      /* 4 words: set: draw the cells come in right, left, below, above */
    V_EDGE_CELLS = 0x09A7CA, /* 4 x (column, row, columns, rows) from V_CELL_X, Y */
    V_CELL_X = 0x09A82A,     /* words: the screen's place in the map, in cells */
    V_CELL_Y = 0x09A82C,
    V_FAR_LIMIT_X = 0x09A918,
    V_FAR_LIMIT_Y = 0x09A91A,
    V_AUTO_SCROLL = 0x097C74, /* word: set: the scene scrolls on its own */
    V_AUTO_ENDED = 0x097C76,
    V_AUTO_STEP = 0x097DB8, /* word: its step, every other frame */
    V_AUTO_FRAME = 0x097DBA,
    V_AUTO_MOVED = 0x097DBC,  /* word: set: this frame scrolled on its own */
    V_SCROLL_LEFT = 0x098132, /* words: where Yuko pushes the screen (from its left, top) */
    V_SCROLL_RIGHT = 0x098134,
    V_SCROLL_TOP = 0x098136,
    V_SCROLL_BOTTOM = 0x098138,
    V_HELD_LEFT = 0x09813C, /* words: set: Yuko held at an edge the map stops */
    V_HELD_RIGHT = 0x09813E,
    V_HELD_TOP = 0x098140,
    V_HELD_BOTTOM = 0x098142
};

/* VAL1's variables of Yuko against the scenery and the objects. */
enum {
    V_YUKO_ACTION = 0x098EE8,  /* word: what Yuko does ($11, $12: a sword stroke) */
    V_ON_GROUND = 0x098F88,    /* word: set: Yuko stands on something */
    V_BLOCKED = 0x098FA8,      /* word: set by a test of the map that met something solid */
    V_BLOCKED_HEAD = 0x098FAA, /* words: V_BLOCKED after the corners above, and on the right */
    V_BLOCKED_TOP_RIGHT = 0x098FA0,
    V_BLOCKED_LOW_RIGHT = 0x098FA2,
    V_TEST_X = 0x098FA4, /* words: the point of the screen tested */
    V_TEST_Y = 0x098FA6,
    V_TEST_BLOCK = 0x098FAE, /* byte: the block met */
    V_TEST_QUARTER = 0x098FB0,
    V_TEST_FEET = 0x098FB6, /* word: set: a floor counts (tested under the feet) */
    V_MOVE_X = 0x098FB2,    /* words: the move tested: 0 none, 1 right or down, 2 left or up */
    V_MOVE_Y = 0x098FB4,
    V_YUKO_WIDTH = 0x098F9A, /* words: the size of Yuko's box against the map */
    V_YUKO_HEIGHT = 0x098F9C,
    V_YUKO_FEET = 0x098F9E,
    V_STEP_DOWN = 0x098F98, /* word: the dots down to the next row of 4 */
    V_STEPPED = 0x098FAC,
    V_GRAVITY = 0x09A0E2, /* word: set: Yuko falls to the floor */
    V_CARRIED = 0x098F96, /* word: set: the scene's own scroll carries Yuko */
    V_HOLD_X = 0x097D7A,  /* words: Yuko's place and push of the frame before */
    V_HOLD_Y = 0x097D7C,
    V_HOLD_PUSH_X = 0x097D7E,
    V_HOLD_PUSH_Y = 0x097D80,
    V_STUCK_FRAMES = 0x098F6A,
    V_STUCK = 0x098F6C,
    V_GROUND_DX = 0x098F22, /* words: Yuko moved by a solid object */
    V_GROUND_DY = 0x098F24,
    V_SIDES = 0x098F26,         /* 4 words: Yuko above, below, right of, left of the object */
    V_SIDE_HANDLERS = 0x098F0E, /* 4 longs: what each side does */
    V_OBJECT_RIGHT = 0x098F1E,  /* words: the object's right and bottom on the screen */
    V_OBJECT_BOTTOM = 0x098F20,
    V_OVERLAP = 0x098F62,     /* word: set: the box tested overlaps Yuko */
    V_SWORD_KIND = 0x098F60,  /* word: 1 during a sword stroke */
    V_SWORD_BOXES = 0x098F40, /* 2 x 2 boxes (stroke or not, facing): left, top, right, bottom */
    V_SWORD_LEFT = 0x098F38,  /* words: the sword's box on the screen */
    V_SWORD_TOP = 0x098F3A,
    V_SWORD_RIGHT = 0x098F3C,
    V_SWORD_BOTTOM = 0x098F3E,
    V_SWORD_HITS = 0x098F74,
    V_SWORD_OUT = 0x098028, /* word: set: the sword hurts */
    V_SWORD_DAMAGE = 0x097638,
    V_MAGIC_SHIELD = 0x09807A, /* word: frames left of a magic: the enemies Yuko touches are hurt */
    V_MAGIC_BLAST = 0x09807C,  /* word: set: every enemy tested dies */
    V_YUKO_HURT = 0x098F6E,
    V_DAMAGE = 0x098F72,
    V_POINTS_GAINED = 0x097D86, /* word: added to the counter of the status bar */
    V_SHOT_X = 0x098F66,        /* words: the shot tested */
    V_SHOT_Y = 0x098F68,
    V_SHOT_STRENGTH = 0x098F32
};

/* scroll.c */
void scroll_near_position(v2r_ctx *r);
void scroll_near_registers(v2r_ctx *r);
void scroll_positions(v2r_ctx *r);
void scroll_registers(v2r_ctx *r);
void scroll_pushed_by_yuko(v2r_ctx *r);
void yuko_clamp(v2r_ctx *r);

/* scenery.c */
void scenery_draw_cells(v2r_ctx *r);
void scenery_draw_edges(v2r_ctx *r);

/* yuko_scenery.c */
void yuko_move_in_scenery(v2r_ctx *r);

/* What a move in the air met (yuko_move_airborne), and where it left Yuko. */
typedef struct yuko_airborne_move {
    bool wall;    /* a corner on her side: the move sideways stopped there */
    bool ceiling; /* her head: the move up stopped there */
    bool landed;  /* the ground under her feet: she stands */
    int moved_x;  /* the dots she moved */
    int moved_y;
    int x; /* her place on the screen afterwards (the screen pushed) */
    int y;
} yuko_airborne_move;

/*
 * Yuko moved in the air by DX, DY dots (the enhanced jumps; RISING: up, a
 * floor is passed sideways), against the map, then the screen pushed and her
 * place kept within her limits.
 */
void yuko_move_airborne(v2r_ctx *r, int dx, int dy, bool rising, yuko_airborne_move *met);

/* collisions.c */
void object_under_yuko(v2r_ctx *r);
void object_touches_yuko(v2r_ctx *r);
void object_hit_by_shots(v2r_ctx *r);
void yuko_overlaps_wide(v2r_ctx *r);

/* items.c */
void item_picked_up(v2r_ctx *r);
void screen_flash(v2r_ctx *r);

/* The tables of each file. */
extern const v2r_routine v2_scroll_table[];
extern const size_t v2_scroll_table_count;
extern const v2r_routine v2_scenery_table[];
extern const size_t v2_scenery_table_count;
extern const v2r_routine v2_yuko_scenery_table[];
extern const size_t v2_yuko_scenery_table_count;
extern const v2r_routine v2_collisions_table[];
extern const size_t v2_collisions_table_count;
extern const v2r_routine v2_items_table[];
extern const size_t v2_items_table_count;

#endif
