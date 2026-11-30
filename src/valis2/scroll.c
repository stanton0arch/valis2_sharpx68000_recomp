/*
 * The scroll of the scenery (scenery.h), each frame of an act:
 *  - the push asked for (Yuko near an edge of the screen, or the scene
 *    scrolling on its own every other frame) is clamped to the map; the
 *    screen's place in the map moves by what is left of it, and the cells
 *    that come into view are drawn (scenery.c);
 *  - the far layer counts the dots scrolled and moves a dot each time they
 *    reach its period, within its limits;
 *  - the positions of both layers are kept modulo 512 dots and written to
 *    the scroll registers (CRTC R12-R19, BG1).
 * Also here: where Yuko pushes the screen, her place kept on the screen,
 * and the settings of a scene's scroll.
 */
#include "valis2/scenery.h"

enum {
    STAGE_FAR_PERIODS = 0x09A5F6, /* by scene: periods X, Y, limited X, Y (words) */
    STAGE_FAR_STEPS = 0x09A69E,   /* by scene: the far layer's first step X, Y (words) */
    YUKO_LIMITS = 0x0827DC,       /* words: her least and greatest X, then Y, on the screen */
    V_STATUS_ASKED = 0x098030,
    V_STATUS_HEALTH = 0x0976EA,
    V_STATUS_MAX = 0x0976EC,
    V_SHOW_HEALTH = 0x097DB6,
    V_LAST_STAGE_DONE = 0x097DBE, /* words of the scene that scrolls on its own to its end */
    V_LAST_STAGE_BOSS = 0x097DB4,
    CRTC_R12 = 0xE80018, /* graphic page 0 X, then Y, page 1 X, Y, ... */
    BG1_SCROLL_X = 0xEB0804,
    BG1_SCROLL_Y = 0xEB0806,
    AUTO_STAGE = 5, /* the scene whose end scrolls to the next one */
    SCENERY_NEXT = 0x08716E,
    STATUS_HEALTH = 0x088DC8, /* translated: a health on the status bar */
    SUPER_ENTER = 0x08C2AE,
    SUPER_LEAVE = 0x08C2C4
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

/*
 * A layer's position moved by D0, D1, kept within 512 dots. A position that
 * went below 0 reads 512 or more and loses 512 as well: the registers keep
 * nine bits only, so it still wraps around.
 */
static void layer_add(v2r_ctx *r, uint32_t x, uint32_t y)
{
    const uint32_t at[2] = {x, y};
    const uint16_t step[2] = {(uint16_t)v2r_d(r, 0), (uint16_t)v2r_d(r, 1)};

    add16(r, x, step[0]);
    add16(r, y, step[1]);
    for (unsigned i = 0; i < 2; ++i) {
        const uint16_t position = rd16(r, at[i]);

        if (position >= 0x200) {
            wr16(r, at[i], (uint16_t)(position - 0x200u));
        } else if ((int16_t)position < 0) {
            wr16(r, at[i], (uint16_t)(position + 0x200u)); /* never: caught above */
        }
    }
}

static void scroll_near_add(v2r_ctx *r)
{
    layer_add(r, V_NEAR_X, V_NEAR_Y);
}

static void scroll_far_add(v2r_ctx *r)
{
    layer_add(r, V_FAR_X, V_FAR_Y);
}

/* The scenery's position moved by its step of the frame. */
void scroll_near_position(v2r_ctx *r)
{
    v2r_set_d16(r, 0, rd16(r, V_SCROLL_X));
    v2r_set_d16(r, 1, rd16(r, V_SCROLL_Y));
    scroll_near_add(r);
}

/* The far layer's position moved by its step. */
static void scroll_far_position(v2r_ctx *r)
{
    v2r_set_d16(r, 0, rd16(r, V_FAR_STEP_X));
    v2r_set_d16(r, 1, rd16(r, V_FAR_STEP_Y));
    scroll_far_add(r);
}

/* Both layers moved. */
void scroll_positions(v2r_ctx *r)
{
    scroll_near_position(r);
    scroll_far_position(r);
}

/* The scenery's scroll registers: graphic pages 0 and 1, BG1. */
static void scroll_write_near(v2r_ctx *r)
{
    const uint16_t x = rd16(r, V_NEAR_X);
    const uint16_t y = rd16(r, V_NEAR_Y);

    wr16(r, CRTC_R12, x);
    wr16(r, CRTC_R12 + 4, x);
    wr16(r, CRTC_R12 + 2, rd16(r, V_NEAR_Y));
    wr16(r, CRTC_R12 + 6, y);
    wr16(r, BG1_SCROLL_X, rd16(r, V_NEAR_X));
    wr16(r, BG1_SCROLL_Y, rd16(r, V_NEAR_Y));
}

/* The far layer's: graphic pages 2 and 3. */
static void scroll_write_far(v2r_ctx *r)
{
    const uint16_t x = rd16(r, V_FAR_X);
    const uint16_t y = rd16(r, V_FAR_Y);

    wr16(r, CRTC_R12 + 8, x);
    wr16(r, CRTC_R12 + 12, x);
    wr16(r, CRTC_R12 + 10, y);
    wr16(r, CRTC_R12 + 14, y);
}

void scroll_near_registers(v2r_ctx *r)
{
    scroll_write_near(r);
}

static void scroll_far_registers(v2r_ctx *r)
{
    scroll_write_far(r);
}

void scroll_registers(v2r_ctx *r)
{
    scroll_near_registers(r);
    scroll_far_registers(r);
}

/*
 * The step D0, D1 clamped to the map: a step that would take the screen
 * past an edge is dropped (that coordinate's step made 0) and the edge
 * noted. D2 as the routine leaves it.
 */
static void scroll_clamp(v2r_ctx *r)
{
    uint16_t dx = (uint16_t)v2r_d(r, 0);
    uint16_t dy = (uint16_t)v2r_d(r, 1);
    uint16_t x = (uint16_t)(rd16(r, V_SCENERY_X) + dx);
    uint16_t y = (uint16_t)(rd16(r, V_SCENERY_Y) + dy);
    uint16_t end;

    wr16(r, V_NEXT_X, x);
    wr16(r, V_NEXT_Y, y);
    if ((int16_t)x < 0) {
        x = (uint16_t)(x - dx);
        wr16(r, V_NEXT_X, x);
        dx = 0;
        wr16(r, V_AT_LEFT, 0xFF);
    }
    if ((int16_t)y < 0) {
        y = (uint16_t)(y - dy);
        wr16(r, V_NEXT_Y, y);
        dy = 0;
        wr16(r, V_AT_TOP, 0xFF);
    }
    end = (uint16_t)(x + SCREEN_WIDTH);
    if (end >= rd16(r, V_MAP_RIGHT)) {
        wr16(r, V_NEXT_X, (uint16_t)(x - dx));
        dx = 0;
        wr16(r, V_AT_RIGHT, 0xFF);
    }
    end = (uint16_t)(y + SCREEN_HEIGHT);
    if (end >= rd16(r, V_MAP_BOTTOM)) {
        wr16(r, V_NEXT_Y, (uint16_t)(y - dy));
        dy = 0;
        wr16(r, V_AT_BOTTOM, 0xFF);
    }
    v2r_set_d16(r, 0, dx);
    v2r_set_d16(r, 1, dy);
    v2r_set_d16(r, 2, end);
}

/* The far layer's step dropped where it would leave its limits (when the scene has them). */
static void scroll_far_clamp(v2r_ctx *r)
{
    static const struct {
        uint32_t limited, position, step, limit;
    } k_axes[2] = {{V_FAR_LIMITED_X, V_FAR_X, V_FAR_STEP_X, V_FAR_LIMIT_X},
                   {V_FAR_LIMITED_Y, V_FAR_Y, V_FAR_STEP_Y, V_FAR_LIMIT_Y}};

    for (unsigned i = 0; i < 2; ++i) {
        uint16_t next;

        if (rd16(r, k_axes[i].limited) == 0) {
            continue;
        }
        next = (uint16_t)(rd16(r, k_axes[i].position) + rd16(r, k_axes[i].step));
        v2r_set_d16(r, 0, next);
        if ((int16_t)next < 0 || next >= rd16(r, k_axes[i].limit)) {
            wr16(r, k_axes[i].step, 0);
        }
    }
}

/*
 * One coordinate of the cells to draw: the dots scrolled since the last
 * column (row) drawn; past 7 either way, the column (row) coming in is drawn
 * and 8 dots are counted off. D2 as the routine leaves it.
 */
static void count_cell_step(v2r_ctx *r, uint32_t count, uint32_t forward, uint32_t back)
{
    uint16_t d2 = rd16(r, count);

    if ((int16_t)d2 > 7) {
        wr16(r, forward, 0xFF);
        wr16(r, count, (uint16_t)(rd16(r, count) - 8u));
    } else {
        d2 = (uint16_t)-d2;
        if ((int16_t)d2 > 7) {
            wr16(r, back, 0xFF);
            d2 = (uint16_t)-(uint16_t)(d2 - 8u);
            wr16(r, count, d2);
        }
    }
    v2r_set_d16(r, 2, d2);
}

/*
 * One coordinate of the far layer: the dots scrolled counted; at its period
 * (either way) the layer moves a dot and the count starts again.
 */
static void count_far_step(v2r_ctx *r, uint32_t count, uint32_t period, uint32_t step)
{
    uint16_t d0 = rd16(r, count);

    v2r_set_d16(r, 0, d0);
    if (rd16(r, period) == 0) {
        return;
    }
    if ((int16_t)d0 >= (int16_t)rd16(r, period)) {
        wr16(r, step, 1);
        wr16(r, count, 0);
        return;
    }
    d0 = (uint16_t)-d0;
    v2r_set_d16(r, 0, d0);
    if ((int16_t)d0 >= (int16_t)rd16(r, period)) {
        wr16(r, step, 0xFFFF);
        wr16(r, count, 0);
    } else {
        wr16(r, step, 0);
    }
}

/*
 * The scroll of a frame. A diagonal push counts its frames (one count per
 * way, the others cleared): on its second frame the count drops back to 1
 * and two of the edges are not drawn this time.
 */
static void scroll_step(v2r_ctx *r)
{
    /* The edges left out on a diagonal's second frame, by diagonal. */
    static const uint32_t k_left_out[4][2] = {{0, 3}, {1, 3}, {0, 2}, {1, 2}};
    const int16_t push_x = (int16_t)rd16(r, V_PUSH_X);
    const int16_t push_y = (int16_t)rd16(r, V_PUSH_Y);
    uint16_t dx;
    uint16_t dy;

    v2r_set_d16(r, 0, 0);
    wr16(r, V_SCROLL_X, 0);
    wr16(r, V_SCROLL_Y, 0);
    wr16(r, V_FAR_STEP_X, 0);
    wr16(r, V_FAR_STEP_Y, 0);
    v2r_set_d16(r, 1, 0);
    wr16(r, V_AT_LEFT, 0);
    wr16(r, V_AT_TOP, 0);
    wr16(r, V_AT_RIGHT, 0);
    wr16(r, V_AT_BOTTOM, 0);
    if (push_x != 0 && push_y != 0) {
        /* Down-left, down-right, up-left, up-right (the keypad's 1, 3, 7, 9). */
        const unsigned diagonal = push_x < 0 ? (push_y < 0 ? 2u : 0u) : (push_y < 0 ? 3u : 1u);

        for (unsigned i = 0; i < 4; ++i) {
            const uint32_t at = V_DIAGONALS + 2u * i;

            wr16(r, at, i == diagonal ? (uint16_t)(rd16(r, at) + 1u) : 0);
        }
    } else {
        for (unsigned i = 0; i < 4; ++i) {
            wr16(r, V_DIAGONALS + 2u * i, 0);
        }
    }
    dx = rd16(r, V_PUSH_SCROLLS_X) != 0 ? (uint16_t)push_x : 0;
    dy = rd16(r, V_PUSH_SCROLLS_Y) != 0 ? (uint16_t)push_y : 0;
    v2r_set_d16(r, 0, dx);
    v2r_set_d16(r, 1, dy);
    scroll_clamp(r);
    dx = (uint16_t)v2r_d(r, 0);
    dy = (uint16_t)v2r_d(r, 1);
    add16(r, V_SCENERY_X, dx);
    add16(r, V_SCENERY_Y, dy);
    wr16(r, V_SCROLL_X, dx);
    wr16(r, V_SCROLL_Y, dy);
    wr16(r, V_CELL_X, (uint16_t)(rd16(r, V_SCENERY_X) >> 3));
    wr16(r, V_CELL_Y, (uint16_t)(rd16(r, V_SCENERY_Y) >> 3));
    add16(r, V_CELL_STEP_X, dx);
    add16(r, V_CELL_STEP_Y, dy);
    for (unsigned i = 0; i < 4; ++i) {
        wr16(r, V_EDGES + 2u * i, 0);
    }
    count_cell_step(r, V_CELL_STEP_X, V_EDGES, V_EDGES + 2);
    count_cell_step(r, V_CELL_STEP_Y, V_EDGES + 4, V_EDGES + 6);
    /* A move draws both edges of its way, unless a diagonal's second frame leaves two out. */
    if (dx != 0) {
        wr16(r, V_EDGES, 0xFF);
        wr16(r, V_EDGES + 2, 0xFF);
    }
    if (dy != 0) {
        wr16(r, V_EDGES + 4, 0xFF);
        wr16(r, V_EDGES + 6, 0xFF);
    }
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t at = V_DIAGONALS + 2u * i;

        if (rd16(r, at) == 2) {
            wr16(r, at, 1);
            wr16(r, V_EDGES + 2u * k_left_out[i][0], 0);
            wr16(r, V_EDGES + 2u * k_left_out[i][1], 0);
            break;
        }
    }
    add16(r, V_FAR_COUNT_X, dx);
    add16(r, V_FAR_COUNT_Y, dy);
    count_far_step(r, V_FAR_COUNT_X, V_FAR_PERIOD_X, V_FAR_STEP_X);
    count_far_step(r, V_FAR_COUNT_Y, V_FAR_PERIOD_Y, V_FAR_STEP_Y);
    scroll_far_clamp(r);
    scenery_draw_edges(r);
}

/* The scene scrolling on its own, this frame: its step pushed along X. */
static void scroll_auto(v2r_ctx *r)
{
    const uint16_t step = rd16(r, V_AUTO_STEP);

    v2r_set_d16(r, 0, step);
    wr16(r, V_PUSH_X, step);
    wr16(r, V_PUSH_SCROLLS_X, 0xFF);
    wr16(r, V_AUTO_MOVED, 0xFF);
}

/* The health of the scene's boss shown on the status bar (60 of 60). */
static void scroll_boss_health(v2r_ctx *r)
{
    wr16(r, V_STATUS_ASKED, 0xFF);
    wr16(r, V_STATUS_MAX, 0x3C);
    wr16(r, V_STATUS_HEALTH, 0x3C);
    v2r_call(r, STATUS_HEALTH);
    wr16(r, V_SHOW_HEALTH, 0xFF);
}

/*
 * The scroll on its own reached the right edge of the map: it ends, except
 * in scene 5, which turns back and, once the scene is done, draws the next
 * scene's map and shows the boss's health.
 */
static void scroll_right_end(v2r_ctx *r)
{
    if (rd16(r, V_STAGE) != AUTO_STAGE) {
        wr16(r, V_AUTO_SCROLL, 0);
        wr16(r, V_AUTO_ENDED, 0xFF);
        return;
    }
    wr16(r, V_AUTO_STEP, 0xFFFF);
    wr16(r, V_AT_RIGHT, 0);
    if (rd16(r, V_LAST_STAGE_DONE) == 0) {
        return;
    }
    add16(r, V_STAGE, 1);
    v2r_call(r, SCENERY_NEXT);
    scroll_boss_health(r);
    wr16(r, V_LAST_STAGE_BOSS, 0xFF);
    add16(r, V_STAGE, 0xFFFF);
}

/* The scroll on its own reached the left edge: scene 5 turns back once more, else it ends. */
static void scroll_left_end(v2r_ctx *r)
{
    if (rd16(r, V_STAGE) == AUTO_STAGE && rd16(r, V_LAST_STAGE_BOSS) == 0) {
        wr16(r, V_AUTO_STEP, 1);
        wr16(r, V_AT_LEFT, 0);
        return;
    }
    add16(r, V_STAGE, 1);
    wr16(r, V_AUTO_SCROLL, 0);
    wr16(r, V_AUTO_ENDED, 0xFF);
}

/*
 * The scroll of the frame: Yuko's push, or the scene's own scroll (every
 * other frame, until it meets an edge of the map); then both layers moved.
 */
static void scroll_frame(v2r_ctx *r)
{
    bool frame_off = false;

    wr16(r, V_AUTO_MOVED, 0);
    if (rd16(r, V_AUTO_ENDED) != 0) {
        frame_off = true;
    } else if (rd16(r, V_AUTO_SCROLL) != 0) {
        if (rd16(r, V_AT_RIGHT) != 0) {
            scroll_right_end(r);
        } else if (rd16(r, V_AT_LEFT) != 0) {
            scroll_left_end(r);
        } else {
            const uint16_t frame = (uint16_t)(rd16(r, V_AUTO_FRAME) + 1u);

            wr16(r, V_AUTO_FRAME, frame);
            v2r_set_d16(r, 0, frame & 1u);
            if ((frame & 1u) == 0) {
                frame_off = true;
            } else {
                scroll_auto(r);
            }
        }
    }
    if (frame_off) {
        /* No push along X this frame (Y as Yuko pushes). */
        wr16(r, V_PUSH_X, 0);
        wr16(r, V_YUKO_X, rd16(r, V_YUKO_X));
        wr16(r, V_PUSH_SCROLLS_X, 0xFF);
        wr16(r, V_AUTO_MOVED, 0);
    }
    scroll_step(r);
    scroll_positions(r);
}

/* No scroll this frame. */
static void scroll_stop(v2r_ctx *r)
{
    wr16(r, V_SCROLL_X, 0);
    wr16(r, V_SCROLL_Y, 0);
}

/* Every variable of the scroll cleared (the counts of cell steps start at 8 and 4). */
static void scroll_reset(v2r_ctx *r)
{
    static const uint32_t k_cleared[] = {
        V_PUSH_SCROLLS_X, V_PUSH_SCROLLS_Y, V_PUSH_X,        V_PUSH_Y,       V_FAR_PERIOD_X,
        V_FAR_PERIOD_Y,   V_FAR_LIMITED_X,  V_FAR_LIMITED_Y, V_FAR_COUNT_X,  V_FAR_COUNT_Y,
        V_BLOCK_X,        V_BLOCK_Y,        V_QUARTER,       V_CELL_COLUMNS, V_CELL_ROWS,
        V_CELL_COLUMN,    V_FIRST_COLUMN,   V_CELL_ROW,      V_SCENERY_X,    V_SCENERY_Y,
        V_NEXT_X,         V_NEXT_Y};

    v2r_set_d16(r, 0, 0);
    for (size_t i = 0; i < sizeof k_cleared / sizeof k_cleared[0]; ++i) {
        wr16(r, k_cleared[i], 0);
    }
    wr16(r, V_CELL_STEP_X, 8);
    wr16(r, V_CELL_STEP_Y, 4);
    /* From the steps of the frame to the far layer's position, words in a row. */
    for (uint32_t at = V_SCROLL_X; at <= V_FAR_Y; at += 2) {
        wr16(r, at, 0);
    }
    for (unsigned i = 0; i < 4; ++i) {
        wr16(r, V_EDGES + 2u * i, 0);
    }
    wr16(r, V_CELL_X, 0);
    wr16(r, V_CELL_Y, 0);
}

/* The scene's far layer: its periods and limits. */
static void scroll_stage_far(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) << 3);
    const uint32_t from = plus_word(STAGE_FAR_PERIODS, offset);

    v2r_set_d16(r, 0, offset);
    wr16(r, V_FAR_PERIOD_X, rd16(r, from));
    wr16(r, V_FAR_PERIOD_Y, rd16(r, from + 2));
    wr16(r, V_FAR_LIMITED_X, rd16(r, from + 4));
    wr16(r, V_FAR_LIMITED_Y, rd16(r, from + 6));
    v2r_set_a(r, 0, from + 8);
}

/* The far layer's first step, made at once (in supervisor mode). */
static void scroll_stage_far_start(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) << 2);
    const uint32_t from = plus_word(STAGE_FAR_STEPS, offset);

    v2r_set_d16(r, 0, offset);
    wr16(r, V_FAR_STEP_X, rd16(r, from));
    wr16(r, V_FAR_STEP_Y, rd16(r, from + 2));
    v2r_set_a(r, 0, from + 4);
    v2r_call(r, SUPER_ENTER);
    scroll_far_position(r);
    scroll_far_registers(r);
    v2r_call(r, SUPER_LEAVE);
}

static void scroll_stage_setup(v2r_ctx *r)
{
    scroll_stage_far(r);
    scroll_stage_far_start(r);
}

/*
 * Yuko pushing the screen: past a margin from an edge of the screen, she is
 * put back on it and the screen asked to scroll by what she went past,
 * unless the map stops it there (she is then held, once, until she leaves
 * the margin; the hold of the top and bottom is not let go while she
 * pushes). D0-D2 as the routine leaves them.
 */
void scroll_pushed_by_yuko(v2r_ctx *r)
{
    uint16_t d0 = (uint16_t)v2r_d(r, 0);
    uint16_t d1 = (uint16_t)v2r_d(r, 1);
    uint16_t d2 = (uint16_t)v2r_d(r, 2);
    uint16_t edge;

    wr16(r, V_PUSH_SCROLLS_X, 0);
    wr16(r, V_PUSH_SCROLLS_Y, 0);

    /* Left. */
    d0 = (uint16_t)(rd16(r, V_SCROLL_LEFT) + 0x10u);
    d2 = rd16(r, V_YUKO_X);
    if (d2 >= d0) {
        wr16(r, V_HELD_LEFT, 0);
    } else if (rd16(r, V_AT_LEFT) != 0) {
        wr16(r, V_HELD_LEFT, 0xFF);
    } else if (rd16(r, V_HELD_LEFT) == 0) {
        edge = (uint16_t)(rd16(r, V_SCROLL_LEFT) + 0x10u);
        d0 = (uint16_t)(rd16(r, V_YUKO_X) - edge);
        d1 = edge;
        wr16(r, V_PUSH_X, d0);
        wr16(r, V_YUKO_X, d1);
        wr16(r, V_PUSH_SCROLLS_X, 0xFF);
        wr16(r, V_HELD_LEFT, 0);
    }

    /* Right. */
    d0 = (uint16_t)(rd16(r, V_SCROLL_RIGHT) + 0x30u);
    d1 = rd16(r, V_YUKO_X);
    if (d1 < d0) {
        wr16(r, V_HELD_RIGHT, 0);
    } else if (rd16(r, V_AT_RIGHT) != 0) {
        wr16(r, V_HELD_RIGHT, 0xFF);
    } else if (rd16(r, V_HELD_RIGHT) == 0) {
        edge = (uint16_t)(rd16(r, V_SCROLL_RIGHT) + 0x30u);
        d0 = (uint16_t)(rd16(r, V_YUKO_X) - edge);
        d1 = edge;
        wr16(r, V_PUSH_X, d0);
        wr16(r, V_YUKO_X, d1);
        wr16(r, V_PUSH_SCROLLS_X, 0xFF);
        wr16(r, V_HELD_RIGHT, 0);
    }

    /* Top. */
    d1 = (uint16_t)(rd16(r, V_SCROLL_TOP) + 0x10u);
    d2 = rd16(r, V_YUKO_Y);
    if (d2 >= d1) {
        wr16(r, V_HELD_TOP, 0);
    } else if (rd16(r, V_AT_TOP) != 0) {
        wr16(r, V_HELD_TOP, 0xFF);
    } else if (rd16(r, V_HELD_TOP) == 0) {
        edge = (uint16_t)(rd16(r, V_SCROLL_TOP) + 0x10u);
        d0 = (uint16_t)(rd16(r, V_YUKO_Y) - edge);
        d1 = edge;
        wr16(r, V_PUSH_Y, d0);
        wr16(r, V_YUKO_Y, d1);
        wr16(r, V_PUSH_SCROLLS_Y, 0xFF);
    }

    /* Bottom. */
    d0 = (uint16_t)(rd16(r, V_SCROLL_BOTTOM) + 0x10u);
    d1 = rd16(r, V_YUKO_Y);
    if (d1 < d0) {
        wr16(r, V_HELD_BOTTOM, 0);
    } else if (rd16(r, V_AT_BOTTOM) != 0) {
        wr16(r, V_HELD_BOTTOM, 0xFF);
    } else if (rd16(r, V_HELD_BOTTOM) == 0) {
        edge = (uint16_t)(rd16(r, V_SCROLL_BOTTOM) + 0x10u);
        d1 = edge;
        d0 = (uint16_t)(rd16(r, V_YUKO_Y) - edge);
        wr16(r, V_PUSH_Y, d0);
        d0 = edge;
        wr16(r, V_YUKO_Y, d0);
        wr16(r, V_PUSH_SCROLLS_Y, 0xFF);
    }
    v2r_set_d16(r, 0, d0);
    v2r_set_d16(r, 1, d1);
    v2r_set_d16(r, 2, d2);
}

/* Yuko kept within her limits on the screen (D0: the last limit read). */
void yuko_clamp(v2r_ctx *r)
{
    const uint16_t least_x = rd16(r, YUKO_LIMITS);
    const uint16_t most_x = rd16(r, YUKO_LIMITS + 2);
    const uint16_t least_y = rd16(r, YUKO_LIMITS + 4);
    const uint16_t most_y = rd16(r, YUKO_LIMITS + 6);

    if (least_x >= rd16(r, V_YUKO_X)) {
        wr16(r, V_YUKO_X, least_x);
    }
    if (most_x < rd16(r, V_YUKO_X)) {
        wr16(r, V_YUKO_X, most_x);
    }
    if (least_y >= rd16(r, V_YUKO_Y)) {
        wr16(r, V_YUKO_Y, least_y);
    }
    if (most_y < rd16(r, V_YUKO_Y)) {
        wr16(r, V_YUKO_Y, most_y);
    }
    v2r_set_d16(r, 0, most_y);
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_scroll_table[] = {
    S(0x0819E8, scroll_frame),
    S(0x081A5A, scroll_right_end),
    S(0x081AAC, scroll_boss_health),
    S(0x081AD4, scroll_left_end),
    S(0x081B10, scroll_auto),
    S(0x081B2E, scroll_stop),
    S(0x0825D8, scroll_pushed_by_yuko),
    S(0x08278A, yuko_clamp),
    S(0x086C0A, scroll_step),
    S(0x086FF4, scroll_positions),
    S(0x086FFE, scroll_registers),
    S(0x087008, scroll_reset),
    S(0x087138, scroll_stage_setup),
    S(0x087186, scroll_stage_far),
    S(0x0871B2, scroll_stage_far_start),
    S(0x087614, scroll_clamp),
    S(0x0876B6, scroll_far_clamp),
    S(0x0877A0, scroll_near_position),
    S(0x0877B0, scroll_near_registers),
    S(0x0877B4, scroll_far_position),
    S(0x0877C6, scroll_far_registers),
    S(0x0877CC, scroll_near_add),
    S(0x08782E, scroll_write_near),
    S(0x08786C, scroll_far_add),
    S(0x0878CE, scroll_write_far),
};

const size_t v2_scroll_table_count = sizeof v2_scroll_table / sizeof v2_scroll_table[0];
