/*
 * The moves of the objects (objects.h): a step along the object's direction
 * at its speed, the hold of a script while an object waits for its next
 * move, the test of an object off the screen, and the aim of a direction
 * at a target.
 *
 * The 32 directions are steps of the table V_DIRECTIONS (X, Y words), whose
 * larger component is 4; a move adds the step times the speed over 4.
 */
#include "valis2/objects.h"

enum {
    SECOND_SCREEN = 0x7D0, /* X past this: an object of the second screen of the act */
    SECOND_SCREEN_TEST = 0x7B0
};

/* ABS by NEG then NEG again if negative (so $8000 stays $8000). */
static uint16_t abs16(uint16_t value)
{
    const uint16_t negated = (uint16_t)-value;

    return (int16_t)negated >= 0 ? negated : value;
}

/* DIVU.W: the long divided by a word, quotient low, remainder high; unchanged on overflow. */
static uint32_t divu_w(uint32_t dividend, uint16_t divisor)
{
    const uint32_t quotient = dividend / divisor;

    if (quotient > 0xFFFFu) {
        return dividend;
    }
    return (dividend % divisor) << 16 | quotient;
}

/* DIVS.W, likewise with signs (the remainder takes the dividend's sign). */
static uint32_t divs_w(uint32_t dividend, uint16_t divisor)
{
    const int64_t n = (int32_t)dividend;
    const int64_t d = (int16_t)divisor;
    const int64_t quotient = n / d;

    if (quotient < -32768 || quotient > 32767) {
        return dividend;
    }
    return (uint32_t)(uint16_t)(n % d) << 16 | (uint16_t)quotient;
}

/*
 * The script of the object at A0 held for a frame (its move is not due):
 * one more frame to its action, or, when its action has run out, the
 * action again for one frame.
 */
void object_hold(v2r_ctx *r)
{
    const uint32_t fields = v2r_a(r, 0);
    const uint32_t time = fields + F_TIME_LEFT;

    if (o_rd16(r, time) != 0xFFFF) {
        o_wr8(r, time, (uint8_t)(o_rd8(r, time) + 1u));
        return;
    }
    o_wr8(r, time, 1);
    object_step_again(r);
}

/*
 * A move of the object running along its direction, from V_SCREEN_X,
 * V_SCREEN_Y, every F_MOVE_PERIOD frames (the script held in between).
 */
void object_move(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    const uint8_t period = o_rd8(r, fields + F_MOVE_PERIOD);
    const uint16_t count = (uint16_t)(o_rd16(r, fields + F_MOVE_COUNT) + 1u);
    uint32_t step;
    uint16_t dx;
    uint16_t dy;
    uint8_t speed;
    uint32_t mx;
    uint32_t my;

    v2r_set_a(r, 0, fields);
    v2r_set_d16(r, 0, period);
    o_wr16(r, fields + F_MOVE_COUNT, count);
    if (period > count) {
        object_hold(r);
        return;
    }
    o_wr16(r, fields + F_MOVE_COUNT, 0);
    step = plus_word(V_DIRECTIONS, (uint16_t)(o_rd8(r, fields + F_DIRECTION) * 4u));
    dx = o_rd16(r, step);
    dy = o_rd16(r, step + 2);
    speed = o_rd8(r, fields + F_SPEED);
    mx = (uint32_t)((int32_t)(int16_t)abs16(dx) * speed);
    my = (uint32_t)((int32_t)(int16_t)abs16(dy) * speed);
    mx = (mx & 0xFFFF0000u) | (uint16_t)((uint16_t)mx >> 2);
    my = (my & 0xFFFF0000u) | (uint16_t)((uint16_t)my >> 2);
    if ((int16_t)dx < 0) {
        mx = (mx & 0xFFFF0000u) | (uint16_t)-(uint16_t)mx;
    }
    if ((int16_t)dy < 0) {
        my = (my & 0xFFFF0000u) | (uint16_t)-(uint16_t)my;
    }
    o_wr16(r, V_SCREEN_X, (uint16_t)(o_rd16(r, V_SCREEN_X) + mx));
    o_wr16(r, V_SCREEN_Y, (uint16_t)(o_rd16(r, V_SCREEN_Y) + my));
    v2r_set_d(r, 0, mx);
    v2r_set_d(r, 1, my);
    v2r_set_d(r, 2, speed);
    v2r_set_d16(r, 3, dx);
    v2r_set_d16(r, 4, dy);
    v2r_set_a(r, 0, fields + F_SPEED);
}

/* V_OFF_SCREEN set if V_SCREEN_X, V_SCREEN_Y is off the screen (unless the object stays). */
void object_test_off_screen(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    int16_t x;
    int16_t y;

    o_wr16(r, V_OFF_SCREEN, 0);
    v2r_set_a(r, 0, fields);
    if (o_rd8(r, fields + F_STAYS) != 0) {
        return;
    }
    x = (int16_t)o_rd16(r, V_SCREEN_X);
    y = (int16_t)o_rd16(r, V_SCREEN_Y);
    v2r_set_d16(r, 0, (uint16_t)x);
    v2r_set_d16(r, 1, (uint16_t)y);
    if (x <= -0x20 || x > 0x120 || y <= -0x11 || y > 0x120) {
        o_wr16(r, V_OFF_SCREEN, 0xFF);
    }
}

/*
 * The direction (D1.w, 0-31) from D2, D3 to D0, D1 for an object of speed
 * F_SPEED (fields at A1): the step of the table nearest the way to the
 * target, its larger component made 4; $FF if the target is within reach
 * (0 if no step matches).
 */
void object_aim(v2r_ctx *r)
{
    const uint32_t fields = v2r_a(r, 1);
    const uint16_t dx = (uint16_t)(v2r_d(r, 0) - v2r_d(r, 2));
    const uint16_t dy = (uint16_t)(v2r_d(r, 1) - v2r_d(r, 3));
    uint32_t d1 = v2r_d(r, 1);
    uint32_t d2 = v2r_d(r, 2);
    uint32_t d3 = v2r_d(r, 3);
    uint32_t d4 = v2r_d(r, 4);
    uint32_t d5 = v2r_d(r, 5);
    uint16_t far;
    uint8_t speed;

    v2r_set_d16(r, 0, dx);
    d1 = (d1 & 0xFFFF0000u) | dy;
    d4 = (d4 & 0xFFFF0000u) | dx;
    d5 = (d5 & 0xFFFF0000u) | dy;
    d2 = (d2 & 0xFFFF0000u) | abs16(dx);
    d3 = (d3 & 0xFFFF0000u) | abs16(dy);
    far = (uint16_t)d3 < (uint16_t)d2 ? (uint16_t)d2 : (uint16_t)d3;
    d3 = (d3 & 0xFFFF0000u) | far;
    speed = o_rd8(r, fields + F_SPEED);
    v2r_set_d(r, 0, speed);
    if (far > speed) {
        /* The larger distance over 4, the way divided by it: a step of 4 at most. */
        d3 = divu_w((uint32_t)(int32_t)(int16_t)far, 4) & 0xFFFFu;
        d4 = (uint32_t)(int32_t)(int16_t)(uint16_t)d4;
        d5 = (uint32_t)(int32_t)(int16_t)(uint16_t)d5;
        if ((uint16_t)d3 != 0) {
            uint32_t at = V_DIRECTIONS;
            uint32_t a1 = at;
            uint16_t count = 0x1F;
            uint16_t ax;
            uint16_t ay;

            d4 = divs_w(d4, (uint16_t)d3);
            d5 = divs_w(d5, (uint16_t)d3);
            ax = abs16((uint16_t)d4);
            ay = abs16((uint16_t)d5);
            d1 = (d1 & 0xFFFF0000u) | ax;
            d2 = (d2 & 0xFFFF0000u) | ay;
            if (ay >= ax) {
                d5 = (d5 & 0xFFFF0000u) | ((int16_t)d5 < 0 ? 0xFFFCu : 4u);
            } else {
                d4 = (d4 & 0xFFFF0000u) | ((int16_t)d4 < 0 ? 0xFFFCu : 4u);
            }
            for (;;) {
                const uint16_t sx = o_rd16(r, at);
                const uint16_t sy = o_rd16(r, at + 2);

                a1 = at + 2;
                if (sx == (uint16_t)d4) {
                    a1 = at + 4;
                    if (sy == (uint16_t)d5) {
                        d1 = (d1 & 0xFFFF0000u) | (uint16_t)(0x1Fu - count);
                        break;
                    }
                }
                at += 4;
                if (count-- == 0) {
                    d1 &= 0xFFFF0000u; /* no step of the table */
                    break;
                }
            }
            v2r_set_d16(r, 0, count);
            v2r_set_a(r, 0, at);
            v2r_set_a(r, 1, a1);
            v2r_set_d(r, 1, d1);
            v2r_set_d(r, 2, d2);
            v2r_set_d(r, 3, d3);
            v2r_set_d(r, 4, d4);
            v2r_set_d(r, 5, d5);
            return;
        }
    }
    d1 = (d1 & 0xFFFF0000u) | 0xFF;
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 2, d2);
    v2r_set_d(r, 3, d3);
    v2r_set_d(r, 4, d4);
    v2r_set_d(r, 5, d5);
}

/*
 * The first enemy (kind 2) from slot 2 on above Y (D3) when D4 is 0, else
 * below or level with it: its position in D0, D1; if none, X $12C (or 0)
 * and Y unchanged.
 */
static void object_find_enemy_in_slots(v2r_ctx *r)
{
    const uint16_t y = (uint16_t)v2r_d(r, 3);
    const uint16_t below = (uint16_t)v2r_d(r, 4);
    uint32_t slot = OBJECT_SLOTS;
    uint16_t count = OBJECT_SLOT_COUNT - 2;

    for (;;) {
        for (;;) {
            slot += OBJECT_SLOT_SIZE;
            if (o_rd16(r, slot + SLOT_TYPE) != 0 || count-- == 0) {
                break;
            }
        }
        v2r_set_a(r, 0, slot);
        v2r_set_a(r, 1, slot);
        v2r_set_d16(r, 5, count);
        if (count == 0xFFFF) {
            break;
        }
        if (o_rd8(r, slot + SLOT_FIELDS + F_KIND) == 2) {
            const uint16_t ey = o_rd16(r, slot + SLOT_FIELDS + F_Y);

            v2r_set_d16(r, 0, o_rd16(r, slot + SLOT_FIELDS + F_X));
            v2r_set_d16(r, 1, ey);
            if (below != 0 ? y >= ey : ey >= y) {
                return;
            }
        }
        v2r_set_d16(r, 5, (uint16_t)(count - 1u));
        if (count-- == 0) {
            break;
        }
    }
    v2r_set_d16(r, 0, below == 0 ? 0x12C : 0);
    v2r_set_d16(r, 1, y);
}

/* The enemy to aim at: below when the direction (D4) is 16 or more, D2, D3 kept. */
void object_find_enemy(v2r_ctx *r)
{
    const uint32_t d2 = v2r_d(r, 2);
    const uint32_t d3 = v2r_d(r, 3);

    if ((uint16_t)v2r_d(r, 4) < 0x10) {
        v2r_set_d16(r, 4, 0);
    }
    object_find_enemy_in_slots(r);
    v2r_set_d(r, 2, d2);
    v2r_set_d(r, 3, d3);
}

/* V_SCREEN_X, V_SCREEN_Y moved by the scroll of the scenery (left in D0, D1). */
void object_follow_scroll(v2r_ctx *r)
{
    const uint16_t sx = o_rd16(r, V_SCROLL_X);
    const uint16_t sy = o_rd16(r, V_SCROLL_Y);

    v2r_set_d16(r, 0, sx);
    v2r_set_d16(r, 1, sy);
    o_wr16(r, V_SCREEN_X, (uint16_t)(o_rd16(r, V_SCREEN_X) - sx));
    o_wr16(r, V_SCREEN_Y, (uint16_t)(o_rd16(r, V_SCREEN_Y) - sy));
}

/*
 * The object's position on the screen in V_SCREEN_X, V_SCREEN_Y; true for
 * an object of the second screen (brought back by $7D0), which the scroll
 * does not move.
 */
bool object_screen_position(v2r_ctx *r, uint32_t fields)
{
    o_wr16(r, V_SCREEN_X, o_rd16(r, fields + F_X));
    o_wr16(r, V_SCREEN_Y, o_rd16(r, fields + F_Y));
    if ((int16_t)o_rd16(r, V_SCREEN_X) > SECOND_SCREEN_TEST) {
        o_wr16(r, V_SCREEN_X, (uint16_t)(o_rd16(r, V_SCREEN_X) - SECOND_SCREEN));
        return true;
    }
    return false;
}

/* The position on the screen written back to the fields. */
void object_store_position(v2r_ctx *r, uint32_t fields)
{
    o_wr16(r, fields + F_X, o_rd16(r, V_SCREEN_X));
    o_wr16(r, fields + F_Y, o_rd16(r, V_SCREEN_Y));
}

/* An item's position moved with the scroll. */
void object_scrolled_position(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);

    v2r_set_a(r, 0, fields);
    if (!object_screen_position(r, fields)) {
        object_follow_scroll(r);
    }
    object_store_position(r, fields);
}

#define M(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_object_motion[] = {
    M(0x08391A, object_aim),
    M(0x0839BE, object_find_enemy),
    M(0x0839D4, object_find_enemy_in_slots),
    M(0x0845A8, object_move),
    M(0x084622, object_hold),
    M(0x084CF0, object_scrolled_position),
    M(0x084DD4, object_test_off_screen),
};

const size_t v2_object_motion_count = sizeof v2_object_motion / sizeof v2_object_motion[0];
