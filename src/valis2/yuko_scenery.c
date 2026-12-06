/*
 * Yuko against the map (scenery.h). Her place on the screen is the point
 * (16, 16) of her box; a move (D0, D1) is made, then points of her box are
 * tested against the solidity of the map's blocks, a quarter at a time:
 *  - under her feet: whether she stands on something;
 *  - with gravity and nothing under her, she drops to the next row of 4;
 *  - the corners on the way of the move: met, the move is undone (or,
 *    sideways on the ground, she climbs a step of 8 dots if it is free);
 * then she pushes the screen (scroll.c) and is kept within her limits. The
 * same moves carry her when a solid object pushes her.
 *
 * In the air, with the enhanced jumps (gameplay.h), her move is made a few
 * dots at a time, each way on its own: sideways until a corner on that side
 * meets something, up until her head does, down a row of 4 dots at a time
 * until her feet do. Before she pushes the screen, the enhanced camera moves
 * the margins by her own move (gameplay.h). Enhanced, a block of act 3 that
 * the explosive breaks (an object of flag B4) is a wall of the map for each
 * point tested (walls.h).
 */
#include "valis2/scenery.h"

#include <string.h>

#include "valis2/gameplay.h"

enum {
    STUCK_STAGE = 0x0E, /* the scene that tests whether Yuko is stuck */
    STUCK_FRAMES = 0x0C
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

/* A word register loaded back by MOVEM.W: sign-extended. */
static void set_word_extended(v2r_ctx *r, unsigned n, uint16_t value)
{
    v2r_set_d(r, n, (uint32_t)(int32_t)(int16_t)value);
}

/*
 * The block of the map at the point V_TEST_X, V_TEST_Y of the screen, and
 * the quarter of the block the point is in.
 */
static void scenery_block_at(v2r_ctx *r)
{
    const uint16_t x = (uint16_t)(rd16(r, V_SCENERY_X) + rd16(r, V_TEST_X));
    const uint16_t y = (uint16_t)(rd16(r, V_SCENERY_Y) + rd16(r, V_TEST_Y));
    const uint16_t quarter = (uint16_t)(((x & 0xFu) >= 8 ? 2u : 0u) + ((y & 0xFu) >= 8 ? 1u : 0u));
    const uint32_t row = (uint32_t)(uint16_t)(y >> 4) * rd16(r, V_MAP_WIDTH);
    const uint16_t index = (uint16_t)((x >> 4) + row);

    wr16(r, V_TEST_QUARTER, quarter);
    o_wr8(r, V_TEST_BLOCK, o_rd8(r, MAP_BLOCKS + index));
    v2r_set_d(r, 0, index);
    v2r_set_d(r, 1, row);
    v2r_set_d16(r, 2, x & 0xFu);
    v2r_set_d16(r, 3, y & 0xFu);
    v2r_set_a(r, 0, MAP_BLOCKS + index);
}

/*
 * The quarter of the block met: solid, V_BLOCKED set. A floor counts only
 * under the feet and not on the way up.
 */
static void scenery_block_solid(v2r_ctx *r)
{
    const uint8_t block = o_rd8(r, V_TEST_BLOCK);
    const uint16_t shift = (uint16_t)(rd16(r, V_TEST_QUARTER) << 1);
    const uint16_t bits = o_rd8(r, BLOCK_SOLIDITY + block);
    const uint16_t solidity = (uint16_t)((shift & 63u) < 16 ? (bits >> (shift & 63u)) & 3u : 0);

    v2r_set_a(r, 0, BLOCK_SOLIDITY + block);
    v2r_set_d16(r, 0, solidity);
    v2r_set_d16(r, 1, shift);
    if (solidity == 0) {
        return;
    }
    if (solidity == 2 && (rd16(r, V_TEST_FEET) == 0 || rd16(r, V_MOVE_Y) == 2)) {
        return;
    }
    wr16(r, V_BLOCKED, 0xFF);
}

/* The point X, Y of the screen tested (FEET: a floor counts). */
static void test_point(v2r_ctx *r, uint16_t x, uint16_t y, bool feet)
{
    v2r_set_d16(r, 0, x);
    v2r_set_d16(r, 1, y);
    wr16(r, V_TEST_X, x);
    wr16(r, V_TEST_Y, y);
    wr16(r, V_TEST_FEET, feet ? 0xFF : 0);
    scenery_block_at(r);
    scenery_block_solid(r);
    if (gameplay_block_wall(r, x, y)) { /* enhanced: a block of the act stands there */
        v2r_untimed_begin(r);
        wr16(r, V_BLOCKED, 0xFF);
        v2r_untimed_end(r);
    }
}

/* Yuko's box: her left and top. */
static uint16_t box_left(v2r_ctx *r)
{
    return (uint16_t)(rd16(r, V_YUKO_X) - 0x10u);
}

static uint16_t box_top(v2r_ctx *r)
{
    return (uint16_t)(rd16(r, V_YUKO_Y) - 0x10u);
}

/* The way of the move D0, D1: 0 none, 1 right (down), 2 left (up). */
static void yuko_move_directions(v2r_ctx *r)
{
    const int16_t dx = (int16_t)v2r_d(r, 0);
    const int16_t dy = (int16_t)v2r_d(r, 1);

    wr16(r, V_MOVE_X, dx == 0 ? 0 : dx < 0 ? 2 : 1);
    wr16(r, V_MOVE_Y, dy == 0 ? 0 : dy < 0 ? 2 : 1);
}

/*
 * Under Yuko's feet: two points of the bottom of her box (the left one 12
 * dots in, except in scenes 1 and 5).
 */
static void yuko_test_feet(v2r_ctx *r)
{
    const uint16_t stage = rd16(r, V_STAGE);
    const uint16_t feet = (uint16_t)(rd16(r, V_YUKO_HEIGHT) + rd16(r, V_YUKO_FEET));
    uint16_t x = box_left(r);

    wr16(r, V_BLOCKED, 0);
    if (stage != 1 && stage != 5) {
        x = (uint16_t)(x + 0xCu);
    }
    v2r_set_d16(r, 2, feet);
    test_point(r, x, (uint16_t)(box_top(r) + feet), true);
    v2r_set_d16(r, 2, rd16(r, V_YUKO_WIDTH));
    v2r_set_d16(r, 2, feet);
    test_point(r, (uint16_t)(box_left(r) + rd16(r, V_YUKO_WIDTH)), (uint16_t)(box_top(r) + feet),
               true);
}

/*
 * The corners on the way of the move: the top left (moving left or up),
 * the top right (right or up), the bottom right (right or down), the
 * bottom left (left or down), the bottom ones as feet.
 */
static void yuko_test_sides(v2r_ctx *r)
{
    const uint16_t way_x = rd16(r, V_MOVE_X);
    const uint16_t way_y = rd16(r, V_MOVE_Y);

    wr16(r, V_BLOCKED, 0);
    wr16(r, V_BLOCKED_HEAD, 0);
    wr16(r, V_BLOCKED_TOP_RIGHT, 0);
    wr16(r, V_BLOCKED_LOW_RIGHT, 0);
    if (way_x == 2 || way_y == 2) {
        test_point(r, (uint16_t)(box_left(r) + 8u), box_top(r), false);
        wr16(r, V_BLOCKED_HEAD, rd16(r, V_BLOCKED));
    }
    if (way_x == 1 || way_y == 2) {
        v2r_set_d16(r, 2, rd16(r, V_YUKO_WIDTH));
        test_point(r, (uint16_t)(box_left(r) + rd16(r, V_YUKO_WIDTH)), box_top(r), false);
        wr16(r, V_BLOCKED_TOP_RIGHT, rd16(r, V_BLOCKED));
        wr16(r, V_BLOCKED_HEAD, rd16(r, V_BLOCKED));
    }
    if (way_x == 1 || way_y == 1) {
        v2r_set_d16(r, 2, rd16(r, V_YUKO_HEIGHT));
        test_point(r, (uint16_t)(box_left(r) + 4u + rd16(r, V_YUKO_WIDTH)),
                   (uint16_t)(box_top(r) + rd16(r, V_YUKO_HEIGHT)), true);
        wr16(r, V_BLOCKED_LOW_RIGHT, rd16(r, V_BLOCKED));
    }
    if (way_x == 2 || way_y == 1) {
        v2r_set_d16(r, 2, rd16(r, V_YUKO_HEIGHT));
        test_point(r, (uint16_t)(box_left(r) + 0xCu),
                   (uint16_t)(box_top(r) + rd16(r, V_YUKO_HEIGHT)), true);
    }
}

/* The move D0, D1 taken back (the push of the screen dropped). */
static void yuko_move_back(v2r_ctx *r)
{
    wr16(r, V_PUSH_X, 0);
    wr16(r, V_PUSH_Y, 0);
    wr16(r, V_YUKO_X, (uint16_t)(rd16(r, V_YUKO_X) - (uint16_t)v2r_d(r, 0)));
    wr16(r, V_YUKO_Y, (uint16_t)(rd16(r, V_YUKO_Y) - (uint16_t)v2r_d(r, 1)));
}

/* The step up to the right (the point above it, ahead) tested. */
static void yuko_test_step_right(v2r_ctx *r)
{
    wr16(r, V_BLOCKED, 0);
    test_point(r, (uint16_t)(box_left(r) + 0x18u), (uint16_t)(box_top(r) + 0x20u), false);
}

static void yuko_test_step_left(v2r_ctx *r)
{
    wr16(r, V_BLOCKED, 0);
    test_point(r, (uint16_t)(box_left(r) + 8u), (uint16_t)(box_top(r) + 0x20u), false);
}

/* A step climbed when it is free: Yuko 8 dots up and 8 ahead (DX: +8 or -8). */
static void yuko_climb(v2r_ctx *r, void (*test)(v2r_ctx *), uint16_t dx)
{
    const uint16_t d0 = (uint16_t)v2r_d(r, 0);
    const uint16_t d1 = (uint16_t)v2r_d(r, 1);

    test(r);
    set_word_extended(r, 0, d0);
    set_word_extended(r, 1, d1);
    if (rd16(r, V_BLOCKED) != 0) {
        return;
    }
    add16(r, V_PUSH_Y, (uint16_t)-8);
    add16(r, V_YUKO_Y, (uint16_t)-8);
    add16(r, V_PUSH_X, dx);
    add16(r, V_YUKO_X, dx);
}

static void yuko_step_up_right(v2r_ctx *r)
{
    yuko_climb(r, yuko_test_step_right, 8);
}

static void yuko_step_up_left(v2r_ctx *r)
{
    yuko_climb(r, yuko_test_step_left, (uint16_t)-8);
}

/*
 * The move undone when a corner met something: back, then (the drop of
 * gravity kept) a step tried when she went sideways with her head free.
 */
static void yuko_undo_move(v2r_ctx *r)
{
    if (rd16(r, V_BLOCKED) == 0) {
        return;
    }
    if (rd16(r, V_BLOCKED_HEAD) != 0 || rd16(r, V_PUSH_Y) != 0) {
        yuko_move_back(r);
        if (rd16(r, V_STEPPED) != 0) {
            const uint16_t drop = rd16(r, V_STEP_DOWN);

            v2r_set_d16(r, 2, drop);
            add16(r, V_PUSH_Y, drop);
        }
        return;
    }
    {
        const bool left = (int16_t)rd16(r, V_PUSH_X) < 0;

        yuko_move_back(r);
        if (rd16(r, V_STEPPED) != 0) {
            const uint16_t drop = rd16(r, V_STEP_DOWN);

            v2r_set_d16(r, 2, drop);
            add16(r, V_YUKO_Y, (uint16_t)-drop);
        }
        if (left) {
            yuko_step_up_left(r);
        } else {
            yuko_step_up_right(r);
        }
    }
}

/*
 * Yuko moved by D0, D1 against the map, then the screen pushed and her
 * place kept within her limits.
 */
void yuko_move_in_scenery(v2r_ctx *r)
{
    const uint16_t dx = (uint16_t)v2r_d(r, 0);
    const uint16_t dy = (uint16_t)v2r_d(r, 1);

    wr16(r, V_PUSH_X, dx);
    wr16(r, V_PUSH_Y, dy);
    add16(r, V_YUKO_X, dx);
    add16(r, V_YUKO_Y, dy);
    yuko_move_directions(r);
    yuko_test_feet(r);
    set_word_extended(r, 0, dx);
    set_word_extended(r, 1, dy);
    wr16(r, V_ON_GROUND, rd16(r, V_BLOCKED));
    if (rd16(r, V_MOVE_Y) != 0) {
        wr16(r, V_BLOCKED, 0xFF);
    }
    wr16(r, V_STEPPED, 0);
    if (rd16(r, V_BLOCKED) == 0 && rd16(r, V_GRAVITY) != 0) {
        /* Nothing under her: down to the next row of 4 dots of the map. */
        const uint16_t y = (uint16_t)(rd16(r, V_SCENERY_Y) + rd16(r, V_YUKO_Y));
        const uint16_t drop = (y & 3u) == 0 ? 4 : (uint16_t)-(uint16_t)((y & 3u) - 4u);

        v2r_set_d16(r, 3, y);
        wr16(r, V_STEP_DOWN, drop);
        v2r_set_d16(r, 2, drop);
        add16(r, V_YUKO_Y, drop);
        add16(r, V_PUSH_Y, drop);
        wr16(r, V_STEPPED, 0xFF);
        wr16(r, V_MOVE_Y, 1);
    }
    {
        const uint16_t d0 = (uint16_t)v2r_d(r, 0);
        const uint16_t d1 = (uint16_t)v2r_d(r, 1);

        yuko_test_sides(r);
        set_word_extended(r, 0, d0);
        set_word_extended(r, 1, d1);
    }
    yuko_undo_move(r);
    if (rd16(r, V_CARRIED) != 0 && rd16(r, V_AUTO_MOVED) != 0) {
        const uint16_t step = rd16(r, V_AUTO_STEP);

        v2r_set_d16(r, 0, step);
        add16(r, V_YUKO_X, (uint16_t)-step);
    }
    gameplay_before_push(r); /* the enhanced camera's margins (her own move only) */
    scroll_pushed_by_yuko(r);
    yuko_clamp(r);
    if (rd16(r, V_SIDES) != 0) {
        wr16(r, V_ON_GROUND, 0xFF);
    }
}

/*
 * A move in the air of the enhanced jumps (gameplay.h)
 */

enum { AIR_STEP = 4 /* dots at a time, less than a quarter of a block: nothing is passed */ };

/*
 * A corner of her box on the way of a move sideways (WAY 1 right, 2 left),
 * the top one and the bottom one, as the game's test of the corners has
 * them; a floor counts unless she rises.
 */
static bool airborne_side_met(v2r_ctx *r, uint16_t way, bool rising)
{
    const uint16_t width = rd16(r, V_YUKO_WIDTH);
    const uint16_t bottom = (uint16_t)(box_top(r) + rd16(r, V_YUKO_HEIGHT));

    wr16(r, V_MOVE_X, way);
    wr16(r, V_MOVE_Y, rising ? 2 : 0);
    wr16(r, V_BLOCKED, 0);
    if (way == 2) {
        test_point(r, (uint16_t)(box_left(r) + 8u), box_top(r), false);
        test_point(r, (uint16_t)(box_left(r) + 0xCu), bottom, true);
    } else {
        test_point(r, (uint16_t)(box_left(r) + width), box_top(r), false);
        test_point(r, (uint16_t)(box_left(r) + 4u + width), bottom, true);
    }
    return rd16(r, V_BLOCKED) != 0;
}

/* The corners above her head met something. */
static bool airborne_head_met(v2r_ctx *r)
{
    wr16(r, V_MOVE_X, 0);
    wr16(r, V_MOVE_Y, 2);
    wr16(r, V_BLOCKED, 0);
    test_point(r, (uint16_t)(box_left(r) + 8u), box_top(r), false);
    test_point(r, (uint16_t)(box_left(r) + rd16(r, V_YUKO_WIDTH)), box_top(r), false);
    return rd16(r, V_BLOCKED) != 0;
}

/* Something under her feet (a floor counts). */
static bool airborne_feet_met(v2r_ctx *r)
{
    wr16(r, V_MOVE_X, 0);
    wr16(r, V_MOVE_Y, 1);
    yuko_test_feet(r);
    return rd16(r, V_BLOCKED) != 0;
}

void yuko_move_airborne(v2r_ctx *r, int dx, int dy, bool rising, yuko_airborne_move *met)
{
    const bool carried = rd16(r, V_AUTO_MOVED) != 0;
    const int step = carried ? (int)(int16_t)rd16(r, V_AUTO_STEP) : 0;
    int left = dx + step;
    int moved_x = 0;
    int moved_y = 0;

    memset(met, 0, sizeof *met);
    wr16(r, V_CARRIED, carried ? 0xFF : 0);
    wr16(r, V_STEPPED, 0);
    /* Sideways (the scene's own scroll carrying her, as the game's move has it). */
    while (left != 0) {
        const int part = left > AIR_STEP ? AIR_STEP : left < -AIR_STEP ? -AIR_STEP : left;

        add16(r, V_YUKO_X, (uint16_t)part);
        if (airborne_side_met(r, part < 0 ? 2 : 1, rising)) {
            add16(r, V_YUKO_X, (uint16_t)-part);
            met->wall = true;
            break;
        }
        moved_x += part;
        left -= part;
    }
    if (carried) {
        add16(r, V_YUKO_X, (uint16_t)-step);
    }
    if (dy < 0 || (dy == 0 && rising)) {
        /* Up, until the head meets something (a floor is passed). */
        int up = dy;

        while (up != 0) {
            const int part = up < -AIR_STEP ? -AIR_STEP : up;

            add16(r, V_YUKO_Y, (uint16_t)part);
            if (airborne_head_met(r)) {
                add16(r, V_YUKO_Y, (uint16_t)-part);
                met->ceiling = true;
                break;
            }
            moved_y += part;
            up -= part;
        }
    } else {
        /*
         * Down, to the next row of 4 dots of the map at a time, the feet tested
         * at each: she stands where the game's fall would have stopped her.
         */
        int down = dy;

        for (;;) {
            const uint16_t y = (uint16_t)(rd16(r, V_SCENERY_Y) + rd16(r, V_YUKO_Y));

            if (airborne_feet_met(r)) {
                const int below = (int)((4u - (y & 3u)) & 3u);

                add16(r, V_YUKO_Y, (uint16_t)below);
                moved_y += below;
                met->landed = true;
                break;
            }
            if (down == 0) {
                break;
            }
            {
                const int to_row = 4 - (int)(y & 3u);
                const int part = down < to_row ? down : to_row;

                add16(r, V_YUKO_Y, (uint16_t)part);
                moved_y += part;
                down -= part;
            }
        }
    }
    /* The move as the game notes it; she stands only once landed. */
    wr16(r, V_MOVE_X, moved_x == 0 ? 0 : moved_x < 0 ? 2 : 1);
    wr16(r, V_MOVE_Y, moved_y == 0 ? 0 : moved_y < 0 ? 2 : 1);
    wr16(r, V_ON_GROUND, met->landed ? 0xFF : 0);
    wr16(r, V_PUSH_X, (uint16_t)moved_x);
    wr16(r, V_PUSH_Y, (uint16_t)moved_y);
    gameplay_before_push(r);
    scroll_pushed_by_yuko(r);
    yuko_clamp(r);
    met->moved_x = moved_x;
    met->moved_y = moved_y;
    met->x = (int16_t)rd16(r, V_YUKO_X);
    met->y = (int16_t)rd16(r, V_YUKO_Y);
}

/* A push of a solid object kept to 4 dots either way (D1: its size, D2: the push). */
static void push_limit(v2r_ctx *r, uint32_t push)
{
    const uint16_t value = rd16(r, push);
    const uint16_t size = (int16_t)value < 0 ? (uint16_t)-value : value;

    v2r_set_d16(r, 1, size);
    v2r_set_d16(r, 2, value);
    if (size > 4) {
        wr16(r, push, (int16_t)value < 0 ? 0xFFFC : 4);
    }
}

static void yuko_push_limit_x(v2r_ctx *r)
{
    push_limit(r, V_GROUND_DX);
}

static void yuko_push_limit_y(v2r_ctx *r)
{
    push_limit(r, V_GROUND_DY);
}

/* Yuko's place and push noted, to tell whether she is stuck. */
static void yuko_note_position(v2r_ctx *r)
{
    wr16(r, V_HOLD_X, rd16(r, V_YUKO_X));
    wr16(r, V_HOLD_Y, rd16(r, V_YUKO_Y));
    wr16(r, V_HOLD_PUSH_X, rd16(r, V_PUSH_X));
    wr16(r, V_HOLD_PUSH_Y, rd16(r, V_PUSH_Y));
}

/* In scene 14, Yuko pushed by an object but not moved for 12 frames is stuck. */
static void yuko_test_stuck(v2r_ctx *r)
{
    if (rd16(r, V_STAGE) == STUCK_STAGE) {
        const uint16_t x = rd16(r, V_HOLD_X);
        const uint16_t y = rd16(r, V_HOLD_Y);
        const uint16_t push_x = rd16(r, V_HOLD_PUSH_X);
        const uint16_t push_y = rd16(r, V_HOLD_PUSH_Y);

        v2r_set_d16(r, 0, x);
        v2r_set_d16(r, 1, y);
        v2r_set_d16(r, 2, push_x);
        v2r_set_d16(r, 3, push_y);
        if (x == rd16(r, V_YUKO_X) && y == rd16(r, V_YUKO_Y) && push_x == rd16(r, V_PUSH_X) &&
            push_y == rd16(r, V_PUSH_Y)) {
            add16(r, V_STUCK_FRAMES, 1);
            if (rd16(r, V_STUCK_FRAMES) >= STUCK_FRAMES && rd16(r, V_STAGE) != 7) {
                wr16(r, V_STUCK, 0xFF);
            }
            return;
        }
    }
    wr16(r, V_STUCK_FRAMES, 0);
    wr16(r, V_STUCK, 0);
}

/* Yuko moved by the solid object she touches (without gravity). */
static void yuko_pushed(v2r_ctx *r)
{
    uint16_t gravity;

    yuko_push_limit_x(r);
    yuko_push_limit_y(r);
    yuko_note_position(r);
    v2r_set_d16(r, 0, rd16(r, V_GROUND_DX));
    v2r_set_d16(r, 1, rd16(r, V_GROUND_DY));
    wr16(r, V_CARRIED, 0);
    gravity = rd16(r, V_GRAVITY);
    wr16(r, V_GRAVITY, 0);
    yuko_move_in_scenery(r);
    wr16(r, V_GRAVITY, gravity);
    yuko_test_stuck(r);
}

#define Y(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_yuko_scenery_table[] = {
    Y(0x0813F8, yuko_pushed),          Y(0x081432, yuko_note_position),
    Y(0x08145C, yuko_test_stuck),      Y(0x0814D4, yuko_push_limit_x),
    Y(0x0814FE, yuko_push_limit_y),    Y(0x085142, yuko_move_in_scenery),
    Y(0x085230, yuko_move_back),       Y(0x08524E, yuko_undo_move),
    Y(0x0852BA, yuko_step_up_right),   Y(0x0852E6, yuko_step_up_left),
    Y(0x085312, yuko_test_step_right), Y(0x085354, yuko_test_step_left),
    Y(0x085394, yuko_test_feet),       Y(0x08543A, yuko_test_sides),
    Y(0x0855C0, scenery_block_at),     Y(0x085640, scenery_block_solid),
    Y(0x085684, yuko_move_directions),
};

const size_t v2_yuko_scenery_table_count =
    sizeof v2_yuko_scenery_table / sizeof v2_yuko_scenery_table[0];
