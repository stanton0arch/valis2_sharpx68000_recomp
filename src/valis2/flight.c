/*
 * The enhanced flight of the flying enemies (flight.h).
 */
#include "valis2/flight.h"

#include <stddef.h>

/* The flyers: a range of types in a range of scenes (a type's number means another enemy
 * elsewhere). */
typedef struct flyer {
    uint8_t first_stage;
    uint8_t last_stage;
    uint8_t first_type;
    uint8_t last_type;
    v2_flight_kind kind;
} flyer;

static const flyer k_flyers[] = {
    /* act 1, scene 2 */
    {2, 2, 0x32, 0x32, V2_FLIGHT_SMOOTH}, /* stairs */
    {2, 2, 0x33, 0x33, V2_FLIGHT_PURSUE}, /* a loop, then after Yuko */
    {2, 2, 0x38, 0x38, V2_FLIGHT_SMOOTH}, /* stairs, shooting */
    {2, 2, 0x44, 0x44, V2_FLIGHT_SMOOTH}, /* an up and down piston */
    /* act 2, scene 4 */
    {4, 4, 0x32, 0x34, V2_FLIGHT_SMOOTH}, /* a zigzag, a diagonal descent, a wave */
    {4, 4, 0x51, 0x52, V2_FLIGHT_SMOOTH}, /* slow patrols, shooting */
    /* act 3, scene 7 */
    {7, 7, 0x51, 0x51, V2_FLIGHT_SMOOTH},
    /* act 4, scenes 9 to 11 */
    {9, 11, 0x3D, 0x3D, V2_FLIGHT_SMOOTH},  /* rises by leaps */
    {9, 11, 0x40, 0x44, V2_FLIGHT_SMOOTH},  /* rectangles, descents, straight lines */
    {10, 10, 0x4A, 0x4C, V2_FLIGHT_SMOOTH}, /* loops, a circle */
    {10, 10, 0x4E, 0x50, V2_FLIGHT_SMOOTH}, /* diagonal descents, then one aim at Yuko */
    /* act 5, scenes 13 and 14 */
    {13, 14, 0x32, 0x35, V2_FLIGHT_SMOOTH}, /* small zigzags */
    /* act 6, scenes 16 to 20 */
    {16, 17, 0x33, 0x33, V2_FLIGHT_DART}, /* straight left, 16 dots a frame */
    {16, 17, 0x34, 0x35, V2_FLIGHT_SWOOP},
    {19, 19, 0x33, 0x33, V2_FLIGHT_DART},
    {19, 19, 0x34, 0x35, V2_FLIGHT_SWOOP},
    {19, 19, 0x38, 0x38, V2_FLIGHT_PURSUE}, /* after Yuko, a shot at each aim */
    {20, 20, 0x38, 0x38, V2_FLIGHT_DART},
    {20, 20, 0x39, 0x39, V2_FLIGHT_SWOOP},
};

v2_flight_kind v2_flight_kind_of(unsigned stage, unsigned type)
{
    for (size_t i = 0; i < sizeof k_flyers / sizeof k_flyers[0]; ++i) {
        const flyer *f = &k_flyers[i];

        if (stage >= f->first_stage && stage <= f->last_stage && type >= f->first_type &&
            type <= f->last_type) {
            return f->kind;
        }
    }
    return V2_FLIGHT_NONE;
}

void v2_flight_reset(v2_flight *f)
{
    f->flying = false;
    f->vx = 0;
    f->vy = 0;
    f->fx = 0;
    f->fy = 0;
    f->seen = false;
    f->entry = 0;
}

/* The square root of N (at least 0), rounded down. */
static int64_t root(int64_t n)
{
    int64_t result = 0;
    int64_t bit = (int64_t)1 << 62;

    if (n <= 0) {
        return 0;
    }
    while (bit > n) {
        bit >>= 2;
    }
    while (bit != 0) {
        if (n >= result + bit) {
            n -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }
        bit >>= 2;
    }
    return result;
}

/* N over D (D above 0), rounded to the nearest (halves away from 0). */
static int64_t divide(int64_t n, int64_t d)
{
    return n >= 0 ? (n + d / 2) / d : -((-n + d / 2) / d);
}

/* The largest whole number of dots in V (1/256 of a dot), at most V: rounded towards minus. */
static int whole_dots(int v)
{
    return v >= 0 ? v / V2_FLIGHT_ONE : -((V2_FLIGHT_ONE - 1 - v) / V2_FLIGHT_ONE);
}

/* FROM brought closer to TO by V2_FLIGHT_EASE/256 of the gap, TO itself once the share is 0. */
static int ease(int from, int to)
{
    const int share = (int)divide((int64_t)(to - from) * V2_FLIGHT_EASE, 256);

    return share == 0 ? to : from + share;
}

/* The vector X, Y given the length LENGTH (none if it has none). */
static void scale_to(int64_t *x, int64_t *y, int64_t length)
{
    const int64_t now = root(*x * *x + *y * *y);

    if (now == 0) {
        *x = 0;
        *y = 0;
        return;
    }
    *x = divide(*x * length, now);
    *y = divide(*y * length, now);
}

/* A pursuer's velocity, towards TX, TY: its length eased, its way turned by one direction at most.
 */
static void pursue(v2_flight *f, int64_t tx, int64_t ty)
{
    const int64_t target = root(tx * tx + ty * ty);
    const int64_t now = root((int64_t)f->vx * f->vx + (int64_t)f->vy * f->vy);
    const int length = ease((int)now, (int)target);
    int64_t x;
    int64_t y;

    if (now == 0) {
        x = tx;
        y = ty;
    } else if (target == 0) {
        x = f->vx;
        y = f->vy;
    } else {
        const int64_t vx = f->vx;
        const int64_t vy = f->vy;
        const int64_t dot = vx * tx + vy * ty;
        const int64_t cross = vx * ty - vy * tx;

        if (dot * V2_FLIGHT_TURN_ONE >= (int64_t)V2_FLIGHT_TURN_COS * now * target) {
            x = tx; /* within one turn: the script's way */
            y = ty;
        } else {
            /* One turn towards it (either way when it is straight behind). */
            const int64_t s = cross >= 0 ? V2_FLIGHT_TURN_SIN : -V2_FLIGHT_TURN_SIN;

            x = vx * V2_FLIGHT_TURN_COS - vy * s;
            y = vx * s + vy * V2_FLIGHT_TURN_COS;
        }
    }
    scale_to(&x, &y, length);
    f->vx = (int)x;
    f->vy = (int)y;
}

/* The vector X, Y no longer than LIMIT. */
static void limit_to(int64_t *x, int64_t *y, int64_t limit)
{
    if (*x * *x + *y * *y > limit * limit) {
        scale_to(x, y, limit);
    }
}

/*
 * The entry: the velocity aimed at (TX, TY) made smaller while the flyer
 * comes in (from its first frame in sight, IN_SIGHT, and from its start for a
 * dart); at its first frame in sight, its own velocity too.
 */
static void enter(v2_flight *f, v2_flight_kind kind, bool in_sight, int64_t *tx, int64_t *ty)
{
    const unsigned frames = V2_FLIGHT_ENTRY_FRAMES;

    if (in_sight && !f->seen) {
        f->seen = true;
        f->entry = 0;
        if (f->flying && kind != V2_FLIGHT_DART) {
            f->vx = (int)divide(f->vx, V2_FLIGHT_ENTRY_SHARE);
            f->vy = (int)divide(f->vy, V2_FLIGHT_ENTRY_SHARE);
        }
    }
    if (kind == V2_FLIGHT_DART) {
        if (!f->seen || f->entry < frames) {
            limit_to(tx, ty, V2_FLIGHT_DART_ENTRY);
        }
    } else if (f->seen && f->entry < frames) {
        /* From a third of the script's velocity to all of it, along the entry. */
        const int64_t share = frames + (int64_t)(V2_FLIGHT_ENTRY_SHARE - 1) * f->entry;
        const int64_t whole = (int64_t)V2_FLIGHT_ENTRY_SHARE * frames;

        *tx = divide(*tx * share, whole);
        *ty = divide(*ty * share, whole);
    }
    if (f->seen && f->entry < frames) {
        ++f->entry;
    }
}

void v2_flight_step(v2_flight *f, v2_flight_kind kind, int hx, int hy, unsigned period,
                    bool in_sight, int *dx, int *dy)
{
    const int64_t frames = period != 0 ? period : 1;
    int64_t tx = divide((int64_t)hx * V2_FLIGHT_ONE, frames);
    int64_t ty = divide((int64_t)hy * V2_FLIGHT_ONE, frames);

    if (kind != V2_FLIGHT_SWOOP && tx != 0 && ty != 0) {
        /* A diagonal as fast as an axis: the length of the larger component. */
        scale_to(&tx, &ty, tx * tx > ty * ty ? (tx < 0 ? -tx : tx) : (ty < 0 ? -ty : ty));
    }
    if (kind == V2_FLIGHT_PURSUE) {
        limit_to(&tx, &ty, V2_FLIGHT_PURSUE_MAX);
    }
    enter(f, kind, in_sight, &tx, &ty);
    if (!f->flying) {
        f->flying = true;
        f->vx = (int)tx;
        f->vy = (int)ty;
    } else if (kind == V2_FLIGHT_PURSUE) {
        pursue(f, tx, ty);
    } else {
        f->vx = ease(f->vx, (int)tx);
        f->vy = ease(f->vy, (int)ty);
    }
    f->fx += f->vx;
    f->fy += f->vy;
    *dx = whole_dots(f->fx);
    *dy = whole_dots(f->fy);
    f->fx -= *dx * V2_FLIGHT_ONE;
    f->fy -= *dy * V2_FLIGHT_ONE;
}
