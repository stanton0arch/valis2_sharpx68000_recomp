/*
 * The scene played when Yuko dies (act.h): two figures of six sprites each
 * (16x16, 2 across and 3 down), drawn from patterns $32 and $62 on: the
 * first at Yuko's place, the second coming from the right of the screen.
 * They move along lists of steps (a direction of the 32 and a speed), or
 * toward a point a step each so many frames until they are within 4 dots of
 * it; the first figure sometimes follows the second.
 */
#include "valis2/act.h"

enum {
    V_FIGURE_X = 0x09A2F6, /* words: the first figure's place */
    V_FIGURE_Y = 0x09A2F8,
    V_OTHER_X = 0x09A2FA, /* words: the second figure's place */
    V_OTHER_Y = 0x09A2FC,
    V_STEP_X = 0x09A2FE, /* words: the step of the move */
    V_STEP_Y = 0x09A300,
    V_FOLLOWS = 0x09A302,   /* word: set: the first figure follows the second */
    V_FRAMES = 0x09A0FA,    /* word: frames waited between two steps */
    V_PATTERN_A = 0x09A0F2, /* words: the first pattern of each figure, less $24 */
    V_PATTERN_B = 0x09A0F4,
    V_STEPS = 0x09A0F6,    /* long: the list of steps (direction, speed; $FF ends it) */
    V_POINTS = 0x09A0FC,   /* long: a list of points to go to ($FF ends it) */
    V_SPEED = 0x09A100,    /* word: the speed toward a point */
    V_TARGET_X = 0x09A102, /* words: the point */
    V_TARGET_Y = 0x09A104,
    V_DIRECTION = 0x09A106,
    V_WHICH = 0x09A0F0,    /* word: 0 the first figure, 1 the second */
    PATTERNS_A = 0x09A2DE, /* six words each: the figures' patterns */
    PATTERNS_B = 0x09A2EA,
    PIECES = 0x09A384,     /* six (x, y) words: each sprite's place in a figure */
    DIRECTIONS = 0x09A304, /* 32 (x, y) words */
    STEPS_1 = 0x09A108,
    STEPS_2 = 0x09A132,
    STEPS_3 = 0x09A2A6,
    POINTS = 0x09A2B0,
    PCG_FROM_TEXT = 0x0868B0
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

/* Sprites from first on hidden (priority 0), count of them. */
static void hide_sprites(v2r_ctx *r, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        o_wr16(r, SPRITES + SPRITE_SIZE * i + 6u, 0);
    }
    v2r_set_a(r, 0, SPRITES + SPRITE_SIZE * (count - 1u));
    v2r_set_d16(r, 0, 0xFFFF);
}

static void hide_seven(v2r_ctx *r)
{
    hide_sprites(r, 7);
}

static void hide_thirteen(v2r_ctx *r)
{
    hide_sprites(r, 13);
}

/*
 * A figure's six patterns from first ($24 more than V_PATTERN_x): two
 * across, three down, a row of 16 patterns apart, mirrored when Yuko faces
 * left.
 */
static void figure_patterns(v2r_ctx *r, uint32_t pattern_variable, uint32_t to)
{
    uint32_t d0 = low_word(v2r_d(r, 0), rd16(r, pattern_variable) + 0x24u);
    const bool right = (uint16_t)(rd16(r, V_YUKO_FACING) - 1u) == 0;

    for (unsigned row = 0; row < 3; ++row) {
        if (row != 0) {
            d0 = low_word(d0, d0 + 0x10u);
        }
        if (right) {
            wr16(r, to, (uint16_t)d0);
            d0 = low_word(d0, d0 + 1u);
            wr16(r, to + 2u, (uint16_t)d0);
            if (row != 2) {
                d0 = low_word(d0, d0 - 1u);
            }
        } else {
            d0 = low_word(d0, d0 + 1u);
            wr16(r, to, (uint16_t)d0);
            d0 = low_word(d0, d0 - 1u);
            wr16(r, to + 2u, (uint16_t)d0);
        }
        to += 4u;
    }
    v2r_set_d(r, 0, d0);
    v2r_set_a(r, 0, to);
}

static void patterns_a(v2r_ctx *r)
{
    figure_patterns(r, V_PATTERN_A, PATTERNS_A);
}

static void patterns_b(v2r_ctx *r)
{
    figure_patterns(r, V_PATTERN_B, PATTERNS_B);
}

/* The figures' frames waited for (V_FRAMES of them). */
static void wait_frames(v2r_ctx *r)
{
    uint16_t frames = rd16(r, V_FRAMES);

    v2r_set_d16(r, 0, frames);
    while (frames != 0) {
        const uint32_t d0 = v2r_d(r, 0);

        v2r_call(r, WAIT_DISPLAY);
        v2r_call(r, WAIT_BLANK);
        v2r_set_d(r, 0, low_word(d0, --frames));
    }
}

/* The step of direction and speed: each component times the speed, divided by 4. */
static void step_of(v2r_ctx *r, uint16_t direction, uint16_t speed)
{
    const uint32_t d0 = low_word(v2r_d(r, 0), (uint16_t)(direction << 2));
    const uint32_t entry = DIRECTIONS + (uint32_t)(int32_t)(int16_t)(uint16_t)d0;
    const uint32_t x = (uint32_t)((int32_t)(int16_t)rd16(r, entry) * (int16_t)speed);
    const uint32_t y = (uint32_t)((int32_t)(int16_t)rd16(r, entry + 2u) * (int16_t)speed);
    const uint32_t d2 = low_word(x, (uint16_t)((int16_t)x >> 2));
    const uint32_t d3 = low_word(y, (uint16_t)((int16_t)y >> 2));

    v2r_set_d(r, 0, d0);
    v2r_set_d16(r, 1, speed);
    v2r_set_d(r, 2, d2);
    v2r_set_d(r, 3, d3);
    v2r_set_a(r, 1, DIRECTIONS);
    wr16(r, V_STEP_X, (uint16_t)d2);
    wr16(r, V_STEP_Y, (uint16_t)d3);
}

/* The step of the list's entry. */
static void step_of_list(v2r_ctx *r)
{
    const uint32_t entry = rd32(r, V_STEPS);

    step_of(r, rd16(r, entry), rd16(r, entry + 2u));
    v2r_set_a(r, 0, entry + 4u);
}

/* The step toward the point: the direction aimed at, the speed V_SPEED. */
static void step_to_point(v2r_ctx *r)
{
    step_of(r, rd16(r, V_DIRECTION), rd16(r, V_SPEED));
}

/*
 * A figure's six sprites (V_WHICH: the first, sprites 0-5, or the second,
 * sprites 6-11) at its place: palette block 1, mirrored when Yuko faces left.
 */
static void draw_figure(v2r_ctx *r)
{
    const bool second = rd16(r, V_WHICH) != 0;
    uint32_t patterns = second ? PATTERNS_B : PATTERNS_A;
    uint32_t pieces = PIECES;
    uint32_t d0 = (uint32_t)rd16(r, V_WHICH) * 6u;
    uint32_t d2 = v2r_d(r, 2);
    uint32_t d3 = v2r_d(r, 3);
    uint32_t d4 = v2r_d(r, 4);
    uint32_t d5 = v2r_d(r, 5);

    for (unsigned i = 0; i < 6; ++i) {
        uint32_t sprite;

        d3 = low_word(d3, rd16(r, patterns));
        patterns += 2u;
        if (second) {
            d4 = low_word(d4, rd16(r, V_OTHER_X));
            d5 = low_word(d5, rd16(r, V_OTHER_Y));
        } else {
            d4 = low_word(d4, rd16(r, V_FIGURE_X));
            d5 = low_word(d5, rd16(r, V_FIGURE_Y));
        }
        d4 = low_word(d4, d4 + rd16(r, pieces));
        d5 = low_word(d5, d5 + rd16(r, pieces + 2u));
        pieces += 4u;
        d2 = low_word(d2, d0) << 3;
        sprite = SPRITES + (uint32_t)(int32_t)(int16_t)(uint16_t)d2;
        o_wr16(r, sprite, (uint16_t)d4);
        o_wr16(r, sprite + 2u, (uint16_t)d5);
        o_wr16(r, sprite + 4u, 0);
        d4 = (uint32_t)(uint16_t)(rd16(r, V_YUKO_FACING) - 1u) * 0x4000u;
        o_wr16(r, sprite + 4u, (uint16_t)(o_rd16(r, sprite + 4u) | (uint16_t)d4));
        o_wr16(r, sprite + 4u, (uint16_t)(o_rd16(r, sprite + 4u) | 0x100u));
        o_wr16(r, sprite + 4u, (uint16_t)(o_rd16(r, sprite + 4u) | (uint16_t)d3));
        o_wr16(r, sprite + 6u, 2);
        d0 = low_word(d0, d0 + 1u);
    }
    v2r_set_a(r, 0, SPRITES);
    v2r_set_a(r, 1, patterns);
    v2r_set_a(r, 2, pieces);
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 2, d2);
    v2r_set_d(r, 3, d3);
    v2r_set_d(r, 4, d4);
    v2r_set_d(r, 5, d5);
    v2r_set_d16(r, 6, 0xFFFF);
}

/* A step of the first figure along the list: the frames waited, moved, drawn. */
static void figure_step(v2r_ctx *r)
{
    wait_frames(r);
    step_of_list(r);
    v2r_set_d16(r, 0, rd16(r, V_STEP_X));
    wr16(r, V_FIGURE_X, (uint16_t)(rd16(r, V_FIGURE_X) + (uint16_t)v2r_d(r, 0)));
    v2r_set_d16(r, 0, rd16(r, V_STEP_Y));
    wr16(r, V_FIGURE_Y, (uint16_t)(rd16(r, V_FIGURE_Y) + (uint16_t)v2r_d(r, 0)));
    wr16(r, V_WHICH, 0);
    draw_figure(r);
}

/* The figures' patterns made, then the first figure moved along the list V_STEPS. */
static void follow_steps(v2r_ctx *r)
{
    patterns_a(r);
    patterns_b(r);
    for (;;) {
        v2r_set_a(r, 0, rd32(r, V_STEPS));
        if (rd16(r, v2r_a(r, 0)) == 0xFF) {
            return;
        }
        figure_step(r);
        wr32(r, V_STEPS, rd32(r, V_STEPS) + 8u);
    }
}

/* Whether a place is within 4 dots of the target (x - 4 < target <= x + 4), D0-D2 left so. */
static bool near(v2r_ctx *r, uint32_t place, uint32_t target)
{
    const uint16_t at = rd16(r, place);
    const uint16_t low = (uint16_t)(at - 4u);
    const uint16_t high = (uint16_t)(at + 4u);

    v2r_set_d16(r, 0, at);
    v2r_set_d16(r, 1, low);
    v2r_set_d16(r, 2, high);
    return !(high < rd16(r, target)) && low < rd16(r, target);
}

/*
 * The second figure moved toward the point, a step every V_FRAMES frames
 * (the first following it when V_FOLLOWS), until within 4 dots of it (not
 * attached: it goes back to its first instruction for each step).
 */
static void go_to_point(v2r_ctx *r)
{
    do {
        v2r_set_d16(r, 0, rd16(r, V_TARGET_X));
        v2r_set_d16(r, 1, rd16(r, V_TARGET_Y));
        v2r_set_d16(r, 2, rd16(r, V_OTHER_X));
        v2r_set_d16(r, 3, rd16(r, V_OTHER_Y));
        object_aim(r);
        wr16(r, V_DIRECTION, (uint16_t)v2r_d(r, 1));
        step_to_point(r);
        v2r_set_d16(r, 0, rd16(r, V_STEP_X));
        wr16(r, V_OTHER_X, (uint16_t)(rd16(r, V_OTHER_X) + (uint16_t)v2r_d(r, 0)));
        v2r_set_d16(r, 0, rd16(r, V_STEP_Y));
        wr16(r, V_OTHER_Y, (uint16_t)(rd16(r, V_OTHER_Y) + (uint16_t)v2r_d(r, 0)));
        wr16(r, V_WHICH, 1);
        draw_figure(r);
        if (rd16(r, V_FOLLOWS) != 0) {
            v2r_set_d16(r, 0, rd16(r, V_STEP_X));
            wr16(r, V_FIGURE_X, (uint16_t)(rd16(r, V_FIGURE_X) + (uint16_t)v2r_d(r, 0)));
            v2r_set_d16(r, 0, rd16(r, V_STEP_Y));
            wr16(r, V_FIGURE_Y, (uint16_t)(rd16(r, V_FIGURE_Y) + (uint16_t)v2r_d(r, 0)));
            wr16(r, V_WHICH, 0);
            draw_figure(r);
        }
        wait_frames(r);
    } while (!(near(r, V_OTHER_X, V_TARGET_X) && near(r, V_OTHER_Y, V_TARGET_Y)));
}

/* The points of V_POINTS gone to, one after the other (not attached: it loops on its entry). */
static void go_to_points(v2r_ctx *r)
{
    do {
        const uint32_t point = rd32(r, V_POINTS);

        wr16(r, V_TARGET_X, rd16(r, point));
        wr16(r, V_TARGET_Y, rd16(r, point + 2u));
        wr32(r, V_POINTS, point + 4u);
        go_to_point(r);
        v2r_set_a(r, 0, rd32(r, V_POINTS));
    } while (rd16(r, v2r_a(r, 0)) != 0xFF);
}

/* The second figure from (300, 0) along the points, a step a frame. */
static void other_comes(v2r_ctx *r)
{
    wr16(r, V_FOLLOWS, 0);
    wr16(r, V_FRAMES, 1);
    wr32(r, V_POINTS, POINTS);
    wr16(r, V_OTHER_X, 0x12C);
    wr16(r, V_OTHER_Y, 0);
    wr16(r, V_SPEED, 4);
    v2r_set_a(r, 0, rd32(r, V_POINTS));
    go_to_points(r);
}

/* The second figure to Yuko, a step every 2 frames. */
static void other_to_yuko(v2r_ctx *r)
{
    wr16(r, V_FOLLOWS, 0);
    wr16(r, V_FRAMES, 2);
    wr16(r, V_TARGET_X, rd16(r, V_YUKO_X));
    wr16(r, V_TARGET_Y, rd16(r, V_YUKO_Y));
    go_to_point(r);
}

/* Both to (128, 64), the first following. */
static void both_to_middle(v2r_ctx *r)
{
    wr16(r, V_FOLLOWS, 0xFF);
    wr16(r, V_FRAMES, 2);
    wr16(r, V_TARGET_X, 0x80);
    wr16(r, V_TARGET_Y, 0x40);
    go_to_point(r);
}

/* Both back along the points mirrored (x: 256 - x), from the last, then to (5, 5). */
static void both_go_back(v2r_ctx *r)
{
    uint32_t point = rd32(r, V_POINTS) - 4u;
    uint16_t count = 0xFFFF;

    do {
        ++count;
        point += 4u;
    } while (rd16(r, point) != 0xFF);
    v2r_set_d16(r, 0, count);
    v2r_set_d16(r, 1, (uint16_t)(count << 2));
    point = rd32(r, V_POINTS) + (uint32_t)(int32_t)(int16_t)(uint16_t)(count << 2) - 4u;
    wr32(r, V_POINTS, point);
    do {
        const uint32_t d0 = low_word(v2r_d(r, 0), count);
        const uint32_t entry = rd32(r, V_POINTS);

        v2r_set_d16(r, 0, rd16(r, entry));
        v2r_set_d16(r, 1, (uint16_t)(0x100u - rd16(r, entry)));
        wr16(r, V_TARGET_X, (uint16_t)v2r_d(r, 1));
        wr16(r, V_TARGET_Y, rd16(r, entry + 2u));
        v2r_set_a(r, 0, entry - 4u);
        wr32(r, V_POINTS, entry - 4u);
        go_to_point(r);
        v2r_set_d(r, 0, low_word(d0, --count));
    } while (count != 0);
    wr16(r, V_TARGET_X, 5);
    wr16(r, V_TARGET_Y, 5);
    go_to_point(r);
}

static void both_away(v2r_ctx *r)
{
    wr16(r, V_FOLLOWS, 0xFF);
    wr16(r, V_FRAMES, 1);
    wr32(r, V_POINTS, POINTS);
    wr16(r, V_SPEED, 4);
    both_go_back(r);
}

/* The scene: the figures' moves, then the sprites hidden. */
static void death_scene(v2r_ctx *r)
{
    wr16(r, V_FIGURE_X, rd16(r, V_YUKO_X));
    wr16(r, V_FIGURE_Y, rd16(r, V_YUKO_Y));
    wr16(r, V_OTHER_X, 0);
    wr16(r, V_OTHER_Y, 0);
    wr16(r, V_FRAMES, 3);
    wr16(r, V_PATTERN_A, 0xE);
    wr16(r, V_PATTERN_B, 0x3E);
    wr32(r, V_STEPS, STEPS_1);
    follow_steps(r);
    wr16(r, V_PATTERN_A, 0x38);
    wr32(r, V_STEPS, STEPS_2);
    follow_steps(r);
    other_comes(r);
    other_to_yuko(r);
    wr16(r, V_PATTERN_A, 0x68);
    wr32(r, V_STEPS, STEPS_3);
    wr16(r, V_WHICH, 0);
    follow_steps(r);
    both_to_middle(r);
    both_away(r);
    hide_thirteen(r);
}

/* Sprites 0-6 hidden, the patterns made from text VRAM, the scene played. */
static void death(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    hide_seven(r);
    v2r_call(r, PCG_FROM_TEXT);
    death_scene(r);
    v2r_call(r, SUPER_LEAVE);
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

/* Not attached, compared in their callers: go_to_point and go_to_points (they loop on their entry).
 */
const v2r_routine v2_yuko_death_table[] = {
    S(0x0863D4, death),         S(0x0863EC, death_scene),    S(0x08647A, other_comes),
    S(0x0864B0, other_to_yuko), S(0x0864DA, both_to_middle), S(0x086500, both_away),
    S(0x08654E, both_go_back),  S(0x08667A, follow_steps),   S(0x08669A, patterns_a),
    S(0x086706, patterns_b),    S(0x086772, figure_step),    S(0x08679E, step_of_list),
    S(0x0867CE, step_to_point), S(0x086800, wait_frames),    S(0x086822, draw_figure),
    S(0x0868D0, hide_seven),    S(0x0868EA, hide_thirteen),
};

const size_t v2_yuko_death_table_count = sizeof v2_yuko_death_table / sizeof v2_yuko_death_table[0];
