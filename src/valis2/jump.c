/*
 * The enhanced jumps (jump.h): speeds, gravity and the controls of a jump.
 */
#include "valis2/jump.h"

#include <string.h>

void v2_jump_reset(v2_jump_body *b)
{
    const bool up = b->up;

    memset(b, 0, sizeof *b);
    b->up = up; /* a control held through a reset is not a new press */
}

bool v2_jump_controls(v2_jump_body *b, bool up)
{
    const bool pressed = up && !b->up;

    b->up = up;
    if (pressed) {
        b->buffer = V2_JUMP_BUFFER_FRAMES;
    } else if (b->buffer > 0) {
        --b->buffer;
    }
    if (b->airborne && !b->jumped && b->coyote > 0) {
        --b->coyote;
    }
    return b->buffer > 0 && (!b->airborne || (!b->jumped && b->coyote > 0));
}

static int32_t clamp(int32_t value, int32_t limit)
{
    return value > limit ? limit : value < -limit ? -limit : value;
}

void v2_jump_start(v2_jump_body *b, int32_t vx)
{
    b->airborne = true;
    b->jumped = true;
    b->held = true;
    b->skip_windup = true;
    b->vx = clamp(vx, V2_JUMP_AIR_SPEED);
    b->vy = -V2_JUMP_SPEED;
    b->fy = 0;
    b->coyote = 0;
    b->buffer = 0;
}

void v2_jump_fall(v2_jump_body *b, int32_t vx)
{
    b->airborne = true;
    b->jumped = false;
    b->held = false;
    b->skip_windup = false;
    b->vx = clamp(vx, V2_JUMP_WALK_SPEED);
    b->vy = V2_JUMP_FALL_START;
    b->fx = 0;
    b->fy = 0;
    b->coyote = V2_JUMP_COYOTE_FRAMES;
}

/*
 * The speed sideways moved towards the direction held, or slowed down; never
 * less than a dot a frame (see jump.h): stopped below it, a dot a frame at
 * once the way held.
 */
static int32_t steer(int32_t vx, int direction, int32_t top)
{
    if (direction == 0) {
        vx = vx > 0 ? vx - V2_JUMP_DRAG : vx + V2_JUMP_DRAG;
        return vx > -V2_JUMP_DOT && vx < V2_JUMP_DOT ? 0 : vx;
    }
    {
        const int32_t target = direction < 0 ? -top : top;
        const bool against = vx != 0 && (vx < 0) != (direction < 0);
        const int32_t step = against ? V2_JUMP_TURN : V2_JUMP_ACCEL;

        /* Already as fast the way held (a fall off a ledge at the walk's speed): kept. */
        if (direction > 0) {
            vx = vx >= target ? vx : (vx + step < target ? vx + step : target);
            return vx >= 0 && vx < V2_JUMP_DOT ? V2_JUMP_DOT : vx;
        }
        vx = vx <= target ? vx : (vx - step > target ? vx - step : target);
        return vx <= 0 && vx > -V2_JUMP_DOT ? -V2_JUMP_DOT : vx;
    }
}

/* Whole dots of a position in 1/256 (rounded down), the fraction left. */
static int whole_dots(int32_t *fraction)
{
    const int32_t dots =
        *fraction >= 0 ? *fraction / V2_JUMP_DOT : -((-*fraction + V2_JUMP_DOT - 1) / V2_JUMP_DOT);

    *fraction -= dots * V2_JUMP_DOT;
    return (int)dots;
}

void v2_jump_step(v2_jump_body *b, int direction, bool up, bool knocked, int *dx, int *dy)
{
    int32_t gravity;

    if (b->held && !up) {
        b->held = false;
        if (b->vy < -V2_JUMP_CUT_SPEED) {
            b->vy = -V2_JUMP_CUT_SPEED;
        }
    }
    if (knocked) {
        b->held = false;
        b->vx = 0;
        if (b->vy < 0) {
            b->vy = 0;
        }
    } else {
        b->vx = steer(b->vx, direction, b->jumped ? V2_JUMP_AIR_SPEED : V2_JUMP_WALK_SPEED);
    }
    b->fx += b->vx;
    b->fy += b->vy;
    *dx = whole_dots(&b->fx);
    *dy = whole_dots(&b->fy);
    if (*dy == 0) {
        /* A dot up or down at least, taken from the frames after: see jump.h. */
        *dy = b->vy < 0 ? -1 : 1;
        b->fy -= *dy * V2_JUMP_DOT;
    }
    gravity = b->held && b->vy < 0 ? V2_JUMP_GRAVITY_HELD : V2_JUMP_GRAVITY;
    b->vy = b->vy + gravity > V2_JUMP_FALL_MAX ? V2_JUMP_FALL_MAX : b->vy + gravity;
}

void v2_jump_land(v2_jump_body *b)
{
    b->airborne = false;
    b->jumped = false;
    b->held = false;
    b->skip_windup = false;
    b->vx = 0;
    b->vy = 0;
    b->fx = 0;
    b->fy = 0;
    b->coyote = 0;
}

void v2_jump_wall(v2_jump_body *b)
{
    b->vx = 0;
    b->fx = 0;
}

void v2_jump_ceiling(v2_jump_body *b)
{
    if (b->vy < 0) {
        b->vy = 0;
        b->fy = 0;
    }
    b->held = false;
}
