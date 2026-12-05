/*
 * The enhanced jumps (jump.h): speeds, gravity and the controls of a jump.
 */
#include "valis2/jump.h"

#include <string.h>

/* The measures of a shape of jump. */
typedef struct shape_measures {
    int32_t speed;        /* up, as it starts */
    int32_t gravity_held; /* rising, the control held */
    int32_t air;          /* sideways */
    int32_t accel;        /* towards the direction held */
    int32_t turn;         /* against the move */
    int32_t drag;         /* no direction held */
} shape_measures;

static const shape_measures k_shapes[] = {
    {V2_JUMP_SPEED, V2_JUMP_GRAVITY_HELD, V2_JUMP_AIR_SPEED, V2_JUMP_ACCEL, V2_JUMP_TURN,
     V2_JUMP_DRAG},
    {V2_JUMP_HIGH_SPEED, V2_JUMP_HIGH_GRAVITY_HELD, V2_JUMP_HIGH_AIR_SPEED, V2_JUMP_HIGH_ACCEL,
     V2_JUMP_HIGH_TURN, V2_JUMP_HIGH_DRAG},
};

static const shape_measures *measures(v2_jump_shape shape)
{
    return &k_shapes[shape == V2_JUMP_HIGH ? 1 : 0];
}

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

void v2_jump_start(v2_jump_body *b, int32_t vx, v2_jump_shape shape)
{
    const shape_measures *m = measures(shape);

    b->airborne = true;
    b->jumped = true;
    b->held = true;
    b->skip_windup = true;
    b->shape = shape == V2_JUMP_HIGH ? V2_JUMP_HIGH : V2_JUMP_LOW;
    b->vx = clamp(vx, m->air);
    b->vy = -m->speed;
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
    b->shape = V2_JUMP_LOW;
    b->vx = clamp(vx, V2_JUMP_WALK_SPEED);
    b->vy = V2_JUMP_FALL_START;
    b->fx = 0;
    b->fy = 0;
    b->coyote = V2_JUMP_COYOTE_FRAMES;
}

/*
 * The speed sideways moved towards the direction held (up to TOP, at the
 * rates of M), or slowed down; never less than a dot a frame (see jump.h):
 * stopped below it, a dot a frame at once the way held.
 */
static int32_t steer(int32_t vx, int direction, int32_t top, const shape_measures *m)
{
    if (direction == 0) {
        vx = vx > 0 ? vx - m->drag : vx + m->drag;
        return vx > -V2_JUMP_DOT && vx < V2_JUMP_DOT ? 0 : vx;
    }
    {
        const int32_t target = direction < 0 ? -top : top;
        const bool against = vx != 0 && (vx < 0) != (direction < 0);
        const int32_t step = against ? m->turn : m->accel;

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
    const shape_measures *m = measures(b->shape);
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
        b->vx = steer(b->vx, direction, b->jumped ? m->air : V2_JUMP_WALK_SPEED, m);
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
    gravity = b->held && b->vy < 0 ? m->gravity_held : V2_JUMP_GRAVITY;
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

/*
 * The game's jumps
 */

enum {
    STEP_SIZE = 16,
    STEP_COMMAND = 0, /* kinds of steps */
    STEP_ACTION = 1,
    COMMAND_SPEED = 18,
    COMMAND_DIRECTION = 20,
    COMMAND_RISE = 48,
    ACTION_DURATION = 3, /* an action of so many frames */
    RISE_STEP = 4
};

/* A component of a step of direction at a speed, as the game's move makes it (yuko.c). */
static int component(int16_t c, unsigned speed)
{
    const unsigned size = (unsigned)(c < 0 ? -c : c);
    const int dots = (int)(((size * speed) & 0xFFFFu) >> 2);

    return c < 0 ? -dots : dots;
}

/* A frame's move up or down DY with the rise left *RISE added, as the game's (yuko.c). */
static int risen(int dy, int *rise)
{
    if (*rise <= 0) {
        *rise = 0;
        return dy;
    }
    if (dy != 0) {
        *rise -= RISE_STEP;
        return dy;
    }
    if (*rise < RISE_STEP) {
        dy -= *rise;
        *rise = 0;
        return dy;
    }
    *rise -= RISE_STEP;
    return dy - RISE_STEP;
}

int v2_jump_script_height(const uint8_t *steps, size_t count, const int16_t directions[64])
{
    unsigned speed = 0;
    unsigned direction = 0;
    int rise = 0;
    int y = 0;
    int height = 0;

    for (size_t i = 0; i < count; ++i) {
        const uint8_t *step = steps + i * STEP_SIZE;

        if (step[0] == STEP_COMMAND) {
            if (step[1] == COMMAND_SPEED) {
                speed = step[2];
            } else if (step[1] == COMMAND_DIRECTION) {
                direction = step[2] & 31u;
            } else if (step[1] == COMMAND_RISE) {
                rise = step[2];
            }
            continue;
        }
        if (step[0] != STEP_ACTION) {
            break; /* its end */
        }
        if (step[1] != ACTION_DURATION) {
            continue;
        }
        for (unsigned frame = 0; frame < step[2]; ++frame) {
            y += risen(component(directions[2u * direction + 1u], speed), &rise);
            height = -y > height ? -y : height;
        }
    }
    /* The rise left goes on after the script (in the fall's action). */
    while (rise > 0) {
        y += risen(0, &rise);
        height = -y > height ? -y : height;
    }
    return height;
}

v2_jump_shape v2_jump_shape_for(int height)
{
    return height > (V2_JUMP_GAME_HEIGHT + V2_JUMP_GAME_HIGH_HEIGHT) / 2 ? V2_JUMP_HIGH
                                                                          : V2_JUMP_LOW;
}
