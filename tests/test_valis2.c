/*
 * Unit tests of the table of rewritten routines: every routine named, with
 * a function, attached once (one entry per program and address). Whether
 * each rewrite does what its routine does is checked against the translated
 * code, on the game itself (the recordings replayed).
 *
 * And the model of the enhanced jumps (jump.h): their measures against the
 * game's (both its sets of scripts), their controls; the walls of the
 * enhanced gameplay (walls.h): which objects are enemies' shots, their ways
 * against the map and the blocks of act 3; the flyers of act 5 that fall at
 * their third strike (strikes.h).
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "test.h"
#include "valis2/act.h"
#include "valis2/appear.h"
#include "valis2/ending.h"
#include "valis2/facts.h"
#include "valis2/flight.h"
#include "valis2/game.h"
#include "valis2/gameplay.h"
#include "valis2/jump.h"
#include "valis2/opening_parts.h"
#include "valis2/scenery.h"
#include "valis2/strikes.h"
#include "valis2/title_music.h"
#include "valis2/valis2.h"
#include "valis2/visual.h"
#include "valis2/walls.h"
#include "valis2/yuko.h"

/* A jump on flat ground: its height, its length, its frames (the control held HELD frames). */
typedef struct flight {
    int height;
    int length;
    int frames;
    int first_rise; /* the dots of its first frame up */
    int fastest_fall;
    int fastest_rise;
    int apex_frame; /* the first frame at its height */
} flight;

static flight fly_shaped(int held, int direction, int32_t run_up, v2_jump_shape shape)
{
    v2_jump_body b;
    flight f = {0, 0, 0, 0, 0, 0, 0};
    int x = 0;
    int y = 0;

    memset(&b, 0, sizeof b);
    v2_jump_start(&b, run_up, shape);
    for (int frame = 1; frame < 200; ++frame) {
        int dx;
        int dy;

        v2_jump_step(&b, direction, frame <= held, false, &dx, &dy);
        x += dx;
        y += dy;
        if (frame == 1) {
            f.first_rise = -dy;
        }
        f.fastest_fall = dy > f.fastest_fall ? dy : f.fastest_fall;
        f.fastest_rise = -dy > f.fastest_rise ? -dy : f.fastest_rise;
        if (-y > f.height) {
            f.height = -y;
            f.apex_frame = frame;
        }
        if (y >= 0 && frame > 1) {
            f.length = x;
            f.frames = frame;
            break;
        }
    }
    return f;
}

static flight fly(int held, int direction, int32_t run_up)
{
    return fly_shaped(held, direction, run_up, V2_JUMP_LOW);
}

/* The game's 32 steps of direction (V_DIRECTIONS): x, y. */
static const int16_t k_game_directions[64] = {
    0,  -4, 1,  -4, 2,  -4, 3,  -4, 4,  -4, 4,  -3, 4,  -2, 4,  -1, 4,  0,  4,  1,  4,
    2,  4,  3,  4,  4,  3,  4,  2,  4,  1,  4,  0,  4,  -1, 4,  -2, 4,  -3, 4,  -4, 4,
    -4, 3,  -4, 2,  -4, 1,  -4, 0,  -4, -1, -4, -2, -4, -3, -4, -4, -3, -4, -2, -4, -1, -4};

/* A step of a script made: KIND (0 a command, 1 an action, else the end), NUMBER, its argument. */
static void script_step(uint8_t *steps, size_t *count, uint8_t kind, uint8_t number, uint8_t arg)
{
    uint8_t *step = steps + *count * 16u;

    memset(step, 0, 16);
    step[0] = kind;
    step[1] = number;
    step[2] = arg;
    ++*count;
}

/* The game's scripts of the jump on the spot, as its two sets have them (their moves). */
static size_t game_jump_script(uint8_t *steps, bool high)
{
    size_t n = 0;

    script_step(steps, &n, 0, 34, 1); /* the action holds */
    script_step(steps, &n, 0, 18, 0); /* the crouch: speed 0, direction down */
    script_step(steps, &n, 0, 20, 0x10);
    script_step(steps, &n, 1, 3, 1);
    script_step(steps, &n, 0, 19, 0); /* animated */
    script_step(steps, &n, 1, 3, 2);
    script_step(steps, &n, 0, 20, 0);
    if (high) {
        script_step(steps, &n, 0, 18, 8);
        script_step(steps, &n, 1, 3, 1);
        script_step(steps, &n, 0, 48, 0x70);
        script_step(steps, &n, 0, 18, 4);
        script_step(steps, &n, 1, 3, 5);
        script_step(steps, &n, 1, 3, 1);
        script_step(steps, &n, 1, 3, 0x18);
    } else {
        script_step(steps, &n, 0, 18, 4);
        script_step(steps, &n, 1, 3, 1);
        script_step(steps, &n, 1, 3, 5);
        script_step(steps, &n, 0, 48, 0x1C);
        for (int i = 0; i < 4; ++i) {
            script_step(steps, &n, 1, 3, 2);
        }
        script_step(steps, &n, 0, 18, 2);
        script_step(steps, &n, 1, 3, 2);
        script_step(steps, &n, 1, 3, 2);
        script_step(steps, &n, 0, 18, 1);
        script_step(steps, &n, 1, 3, 8);
        script_step(steps, &n, 1, 3, 4);
    }
    script_step(steps, &n, 0xFF, 0, 0);
    return n;
}

/* The game's two sets of scripts, and the high jump of the model. */
static void test_jump_high(void)
{
    uint8_t steps[64 * 16];
    size_t count;
    flight full;
    flight ahead;
    flight run;

    /* The height of the game's jump read from its script: 76 dots, or 128. */
    count = game_jump_script(steps, false);
    CHECK(v2_jump_script_height(steps, count, k_game_directions) == V2_JUMP_GAME_HEIGHT);
    CHECK(v2_jump_shape_for(V2_JUMP_GAME_HEIGHT) == V2_JUMP_LOW);
    count = game_jump_script(steps, true);
    CHECK(v2_jump_script_height(steps, count, k_game_directions) == V2_JUMP_GAME_HIGH_HEIGHT);
    CHECK(v2_jump_shape_for(V2_JUMP_GAME_HIGH_HEIGHT) == V2_JUMP_HIGH);
    CHECK(v2_jump_shape_for(0) == V2_JUMP_LOW);
    /* Read no further than its end; the rise it pushed goes on after it (24 + 28 dots). */
    count = 0;
    script_step(steps, &count, 0, 18, 4);
    script_step(steps, &count, 1, 3, 6);
    script_step(steps, &count, 0, 48, 0x1C);
    script_step(steps, &count, 0xFF, 0, 0);
    script_step(steps, &count, 1, 3, 20);
    CHECK(v2_jump_script_height(steps, count, k_game_directions) == 52);

    /* Held: as high as the game's (128 dots), in about as many frames (31), 8 dots a frame at most. */
    full = fly_shaped(100, 0, 0, V2_JUMP_HIGH);
    CHECK(full.height >= 126 && full.height <= 130);
    CHECK(full.first_rise == 8 && full.fastest_rise <= 8);
    CHECK(full.apex_frame >= 28 && full.apex_frame <= 34);
    CHECK(full.fastest_fall <= V2_JUMP_FALL_MAX / V2_JUMP_DOT);
    CHECK(fly_shaped(1, 0, 0, V2_JUMP_HIGH).height < 25); /* let go at once: a small one */
    /* Ahead: 4 dots a frame sideways, as the game's (its 259 dots on flat ground). */
    run = fly_shaped(100, 1, 4 * V2_JUMP_DOT, V2_JUMP_HIGH);
    CHECK(run.length >= 230 && run.length <= 270);
    ahead = fly_shaped(100, 1, 0, V2_JUMP_HIGH);
    CHECK(ahead.length > 200 && ahead.length < run.length);
    /* Turned round within as many frames as the low one. */
    {
        v2_jump_body b;

        memset(&b, 0, sizeof b);
        v2_jump_start(&b, 4 * V2_JUMP_DOT, V2_JUMP_HIGH);
        CHECK(b.vx == V2_JUMP_HIGH_AIR_SPEED && b.vy == -V2_JUMP_HIGH_SPEED);
        for (int frame = 0; frame < 14; ++frame) {
            int dx;
            int dy;

            v2_jump_step(&b, -1, true, false, &dx, &dy);
        }
        CHECK(b.vx == -V2_JUMP_HIGH_AIR_SPEED);
        /* A fall off a ledge after it: steered as the low one, at the walk's speed. */
        v2_jump_fall(&b, 0);
        CHECK(b.shape == V2_JUMP_LOW);
    }
}

static void test_jump(void)
{
    v2_jump_body b;
    flight full;
    flight ahead;
    flight run;
    int previous = 0;
    bool growing = true;

    /* Held: as high as the game's jump (76 dots), at once, quicker than its 52 frames. */
    full = fly(100, 0, 0);
    CHECK(full.height >= 74 && full.height <= 78);
    CHECK(full.first_rise >= 6);
    CHECK(full.frames >= 40 && full.frames <= 50);
    CHECK(full.length == 0);
    CHECK(full.fastest_fall <= V2_JUMP_FALL_MAX / V2_JUMP_DOT);
    /* Let go sooner: lower, the longer held the higher. */
    for (int held = 1; held <= 16; ++held) {
        const flight f = fly(held, 0, 0);

        growing = growing && f.height >= previous && f.height <= full.height;
        previous = f.height;
    }
    CHECK(growing);
    CHECK(fly(1, 0, 0).height < 25);
    /* Ahead from a standstill: as far as the game's (94 dots); a run-up: a little further. */
    ahead = fly(100, 1, 0);
    CHECK(ahead.length >= 90 && ahead.length <= 100);
    run = fly(100, 1, 4 * V2_JUMP_DOT);
    CHECK(run.length > ahead.length && run.length <= 110);
    {
        const int back = fly(100, -1, 0).length; /* to the dot (whole dots rounded down) */

        CHECK(back <= -ahead.length + 1 && back >= -ahead.length - 1);
    }

    /* At least a dot up or down every frame in the air; a dot a frame at once the way held. */
    {
        bool moves = true;
        int dx;
        int dy;

        memset(&b, 0, sizeof b);
        v2_jump_start(&b, 0, V2_JUMP_LOW);
        v2_jump_step(&b, 1, true, false, &dx, &dy);
        CHECK(dx == 1 && b.vx == V2_JUMP_DOT);
        for (int frame = 0; frame < 60; ++frame) {
            v2_jump_step(&b, 1, true, false, &dx, &dy);
            moves = moves && dy != 0 && dx != 0;
        }
        CHECK(moves);
    }
    /* Turning round in the air: the other way at full speed within the jump. */
    memset(&b, 0, sizeof b);
    v2_jump_start(&b, 4 * V2_JUMP_DOT, V2_JUMP_LOW);
    CHECK(b.vx == V2_JUMP_AIR_SPEED);
    for (int frame = 0; frame < 14; ++frame) {
        int dx;
        int dy;

        v2_jump_step(&b, -1, true, false, &dx, &dy);
    }
    CHECK(b.vx == -V2_JUMP_AIR_SPEED);
    /* Nothing held: slowed down, not stopped at once. */
    {
        int dx;
        int dy;

        v2_jump_step(&b, 0, true, false, &dx, &dy);
        CHECK(b.vx < 0 && b.vx > -V2_JUMP_AIR_SPEED);
    }
    /* Never less than a dot a frame sideways: stopped below it (nothing held). */
    {
        bool whole = true;
        int frames = 0;

        while (b.vx != 0 && frames < 20) {
            int dx;
            int dy;

            v2_jump_step(&b, 0, true, false, &dx, &dy);
            whole = whole && (b.vx == 0 || b.vx <= -V2_JUMP_DOT || b.vx >= V2_JUMP_DOT);
            ++frames;
        }
        CHECK(whole && b.vx == 0 && frames <= 12);
    }
    /* Knocked back: no more rise, no more steering. */
    {
        int dx;
        int dy;

        v2_jump_step(&b, -1, true, true, &dx, &dy);
        CHECK(b.vx == 0 && b.vy >= 0);
    }
    /* A ceiling stops the rise, a wall the move sideways, the ground the model. */
    v2_jump_start(&b, V2_JUMP_AIR_SPEED, V2_JUMP_LOW);
    v2_jump_ceiling(&b);
    CHECK(b.vy == 0 && !b.held);
    v2_jump_wall(&b);
    CHECK(b.vx == 0);
    v2_jump_land(&b);
    CHECK(!b.airborne && !b.jumped && b.vy == 0);

    /* The controls: a press jumps, holding does not jump again. */
    memset(&b, 0, sizeof b);
    CHECK(v2_jump_controls(&b, true));
    v2_jump_start(&b, 0, V2_JUMP_LOW);
    CHECK(!v2_jump_controls(&b, true));
    v2_jump_land(&b);
    CHECK(!v2_jump_controls(&b, true)); /* still held at the landing */
    CHECK(!v2_jump_controls(&b, false));
    /* A press in the air waits a few frames for the ground. */
    v2_jump_start(&b, 0, V2_JUMP_LOW);
    CHECK(!v2_jump_controls(&b, true));
    CHECK(!v2_jump_controls(&b, false));
    v2_jump_land(&b);
    CHECK(v2_jump_controls(&b, false));
    v2_jump_start(&b, 0, V2_JUMP_LOW);
    CHECK(!v2_jump_controls(&b, true));
    for (int frame = 0; frame < V2_JUMP_BUFFER_FRAMES; ++frame) {
        v2_jump_controls(&b, false);
    }
    v2_jump_land(&b);
    CHECK(!v2_jump_controls(&b, false)); /* too long ago */
    /* Off a ledge: a press still jumps a few frames, then no more; no second jump. */
    v2_jump_fall(&b, 4 * V2_JUMP_DOT);
    CHECK(b.airborne && !b.jumped && b.vy == V2_JUMP_FALL_START && b.vx == 4 * V2_JUMP_DOT);
    v2_jump_controls(&b, false);
    CHECK(v2_jump_controls(&b, true));
    v2_jump_start(&b, b.vx, V2_JUMP_LOW);
    CHECK(b.vx == V2_JUMP_AIR_SPEED && b.vy == -V2_JUMP_SPEED);
    CHECK(!v2_jump_controls(&b, false));
    CHECK(!v2_jump_controls(&b, true)); /* jumped already */
    v2_jump_fall(&b, 0);
    for (int frame = 0; frame < V2_JUMP_COYOTE_FRAMES; ++frame) {
        v2_jump_controls(&b, false);
    }
    CHECK(!v2_jump_controls(&b, true));
    /* Walking off a ledge: the walk's speed kept sideways while held. */
    v2_jump_fall(&b, 4 * V2_JUMP_DOT);
    {
        int dx;
        int dy;

        v2_jump_step(&b, 1, false, false, &dx, &dy);
        CHECK(dx == 4 && dy == 2 && b.vx == 4 * V2_JUMP_DOT);
    }

    /* The choice of the program: classic by default, the body back on the ground when set. */
    CHECK(!v2_gameplay_enhanced());
    gameplay_body()->airborne = true;
    v2_gameplay_set_enhanced(true);
    CHECK(v2_gameplay_enhanced() && !gameplay_body()->airborne);
    v2_gameplay_set_enhanced(false);
    CHECK(!v2_gameplay_enhanced());
}

/* Frames of a move of DX, DY dots until no margin slides any more (at most LIMIT). */
static int camera_settles(v2_camera *c, int dx, int dy, bool falling, int limit, bool *bounded)
{
    int frames = 0;

    *bounded = true;
    for (;;) {
        const v2_camera before = *c;
        bool slid;

        if (frames == limit) {
            return frames;
        }
        slid = v2_camera_move(c, dx, dy, falling, true);
        /* The screen follows a slide and her move together: never more than 8 dots a frame. */
        if ((before.right - c->right) + (dx > 0 ? dx : 0) > V2_CAMERA_STEP ||
            (c->left - before.left) - (dx < 0 ? dx : 0) > V2_CAMERA_STEP ||
            (before.bottom - c->bottom) + (dy > 0 ? dy : 0) > V2_CAMERA_STEP) {
            *bounded = false;
        }
        if (!slid) {
            return frames;
        }
        ++frames;
    }
}

static void test_camera(void)
{
    v2_camera c;
    bool bounded;
    int frames;

    /* At first the game's margins: nothing moves while Yuko stands still. */
    v2_camera_reset(&c);
    CHECK(c.look == 0 && c.left == V2_CAMERA_LEFT && c.right == V2_CAMERA_RIGHT &&
          c.bottom == V2_CAMERA_BOTTOM);
    CHECK(!v2_camera_move(&c, 0, 0, false, true));
    CHECK(c.right == V2_CAMERA_RIGHT && c.bottom == V2_CAMERA_BOTTOM);
    /* Walking right: the margin ahead slides 4 dots a frame, the bottom one 3, to their places. */
    frames = camera_settles(&c, 4, 0, false, 100, &bounded);
    CHECK(bounded && frames == (V2_CAMERA_RIGHT - V2_CAMERA_LOOK_RIGHT + V2_CAMERA_SLIDE - 1) /
                                   V2_CAMERA_SLIDE);
    CHECK(c.look == 1 && c.right == V2_CAMERA_LOOK_RIGHT && c.left == V2_CAMERA_LEFT &&
          c.bottom == V2_CAMERA_GROUND);
    /* Faster moves leave less to the slide; 8 dots a frame leave nothing. */
    v2_camera_reset(&c);
    CHECK(v2_camera_move(&c, 7, 0, false, true) && c.right == V2_CAMERA_RIGHT - 1);
    CHECK(!v2_camera_move(&c, 8, 8, false, true) && c.right == V2_CAMERA_RIGHT - 1 &&
          c.bottom == V2_CAMERA_BOTTOM - V2_CAMERA_SLIDE_DOWN);
    /* Turning round: the margin now behind her at once, the one ahead slides as she walks. */
    v2_camera_reset(&c);
    camera_settles(&c, 4, 0, false, 100, &bounded);
    CHECK(v2_camera_move(&c, -4, 0, false, true));
    CHECK(c.look == -1 && c.right == V2_CAMERA_RIGHT && c.left == V2_CAMERA_LEFT + V2_CAMERA_SLIDE);
    /* Stopped (or a stroke of the sword the other way): the slide waits. */
    CHECK(!v2_camera_move(&c, 0, 0, false, true) && c.left == V2_CAMERA_LEFT + V2_CAMERA_SLIDE);
    frames = camera_settles(&c, -2, 0, false, 100, &bounded);
    CHECK(bounded && c.left == V2_CAMERA_LOOK_LEFT &&
          frames == (V2_CAMERA_LOOK_LEFT - V2_CAMERA_LEFT - 1) / V2_CAMERA_SLIDE);
    /* Slides left out (standing on a solid object): only the margins going away from her move. */
    CHECK(!v2_camera_move(&c, 4, 0, false, false));
    CHECK(c.look == 1 && c.left == V2_CAMERA_LEFT && c.right == V2_CAMERA_RIGHT);
    /* Falling: the bottom margin slides, 3 dots a frame at most; landed, back at once. */
    v2_camera_reset(&c);
    camera_settles(&c, 4, 0, false, 100, &bounded);
    frames = camera_settles(&c, 0, 5, true, 100, &bounded);
    CHECK(bounded && c.bottom == V2_CAMERA_FALL && frames >= 10 && frames <= 11);
    CHECK(!v2_camera_move(&c, 0, 0, false, true) && c.bottom == V2_CAMERA_GROUND);
    camera_settles(&c, 0, 6, true, 100, &bounded);
    CHECK(bounded && c.bottom == V2_CAMERA_FALL);
    CHECK(c.right == V2_CAMERA_LOOK_RIGHT); /* a fall straight down leaves the look as it was */
}

/* What a flyer did: the dots it moved, the largest of a frame on an axis. */
typedef struct flight_path {
    int x;
    int y;
    int largest;
} flight_path;

/*
 * FRAMES frames of a flyer whose script hops HX, HY every PERIOD frames, in
 * sight or not, added to P.
 */
static void flight_run_sight(v2_flight *f, v2_flight_kind kind, int hx, int hy, unsigned period,
                             bool in_sight, int frames, flight_path *p)
{
    for (int i = 0; i < frames; ++i) {
        int dx;
        int dy;

        v2_flight_step(f, kind, hx, hy, period, in_sight, &dx, &dy);
        p->x += dx;
        p->y += dy;
        dx = dx < 0 ? -dx : dx;
        dy = dy < 0 ? -dy : dy;
        if (dx > p->largest) {
            p->largest = dx;
        }
        if (dy > p->largest) {
            p->largest = dy;
        }
    }
}

/* FRAMES frames of a flyer out of sight (no entry). */
static void flight_run(v2_flight *f, v2_flight_kind kind, int hx, int hy, unsigned period,
                       int frames, flight_path *p)
{
    flight_run_sight(f, kind, hx, hy, period, false, frames, p);
}

/* A new flyer, and nothing done yet. */
static void flight_start(v2_flight *f, flight_path *p)
{
    v2_flight_reset(f);
    p->x = 0;
    p->y = 0;
    p->largest = 0;
}

/* True when the velocity went from A to B by a turn of about one of the 32 directions at most. */
static bool flight_turn_small(int ax, int ay, int bx, int by)
{
    const double dot = (double)ax * bx + (double)ay * by;
    const double a = (double)ax * ax + (double)ay * ay;
    const double b = (double)bx * bx + (double)by * by;

    if (a == 0 || b == 0) {
        return true;
    }
    return dot > 0 && dot * dot >= 0.95 * a * b; /* cos 12.9 degrees, squared */
}

/* The enhanced flight of the flying enemies. */
static void test_flight(void)
{
    v2_flight f;
    flight_path p;
    int frames;

    /* The flyers by scene and type; the bosses' scenes and the others keep their hops. */
    CHECK(v2_flight_kind_of(2, 0x32) == V2_FLIGHT_SMOOTH &&
          v2_flight_kind_of(2, 0x33) == V2_FLIGHT_PURSUE);
    CHECK(v2_flight_kind_of(4, 0x32) == V2_FLIGHT_SMOOTH &&
          v2_flight_kind_of(10, 0x4B) == V2_FLIGHT_SMOOTH);
    CHECK(v2_flight_kind_of(16, 0x35) == V2_FLIGHT_SWOOP &&
          v2_flight_kind_of(20, 0x39) == V2_FLIGHT_SWOOP);
    CHECK(v2_flight_kind_of(19, 0x38) == V2_FLIGHT_PURSUE &&
          v2_flight_kind_of(14, 0x35) == V2_FLIGHT_SMOOTH);
    CHECK(v2_flight_kind_of(1, 0x32) == V2_FLIGHT_NONE &&
          v2_flight_kind_of(3, 0x32) == V2_FLIGHT_NONE);
    CHECK(v2_flight_kind_of(9, 0x3E) == V2_FLIGHT_NONE &&
          v2_flight_kind_of(12, 0x40) == V2_FLIGHT_NONE);
    CHECK(v2_flight_kind_of(16, 0x38) == V2_FLIGHT_NONE &&
          v2_flight_kind_of(4, 0x53) == V2_FLIGHT_NONE);

    /* A hop spread over its period, from the first frame: 12 hops of 6 dots every 4 frames. */
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_SMOOTH, 6, 0, 4, 48, &p);
    CHECK(p.x == 72 && p.y == 0 && p.largest == 2);
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_SMOOTH, -6, 0, 4, 48, &p);
    CHECK(p.x == -72 && p.y == 0 && p.largest == 2);
    /* A period of 0 or 1: every frame. */
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_SMOOTH, 0, 5, 0, 10, &p);
    CHECK(p.x == 0 && p.y == 50 && p.largest == 5);

    /* A diagonal as fast as an axis: 8, 8 every 2 frames goes 4 dots a frame (2.83 an axis). */
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_SMOOTH, 8, 8, 2, 100, &p);
    CHECK(p.x >= 281 && p.x <= 284 && p.y == p.x && p.largest == 3);
    /* The swoopers keep the game's diagonals: 4, 4 a frame. */
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_SWOOP, 4, -4, 1, 10, &p);
    CHECK(p.x == 40 && p.y == -40);

    /* A turn back: the velocity eases round, 9/10 of the way in about ten frames. */
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_SMOOTH, 4, 0, 1, 20, &p);
    CHECK(p.x == 80 && f.vx == 4 * V2_FLIGHT_ONE);
    {
        bool gentle = true;

        frames = 0;
        while (f.vx > -4 * V2_FLIGHT_ONE + 8 * V2_FLIGHT_ONE / 10 && frames < 100) {
            const int before = f.vx;
            int dx;
            int dy;

            v2_flight_step(&f, V2_FLIGHT_SMOOTH, -4, 0, 1, false, &dx, &dy);
            if (before - f.vx > 8 * V2_FLIGHT_ONE * V2_FLIGHT_EASE / 256 + 1 || f.vx > before) {
                gentle = false;
            }
            ++frames;
        }
        CHECK(gentle && frames >= 9 && frames <= 13);
        flight_run(&f, V2_FLIGHT_SMOOTH, -4, 0, 1, 40, &p);
        CHECK(f.vx == -4 * V2_FLIGHT_ONE && f.vy == 0);
    }
    /* A square turn: never faster than the script on an axis. */
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_SMOOTH, 8, 0, 2, 10, &p);
    flight_run(&f, V2_FLIGHT_SMOOTH, 0, 8, 2, 40, &p);
    CHECK(p.largest == 4 && f.vx == 0 && f.vy == 4 * V2_FLIGHT_ONE);
    /* Stopped: it eases to a standstill and stays there. */
    flight_run(&f, V2_FLIGHT_SMOOTH, 0, 0, 2, 50, &p);
    CHECK(f.vx == 0 && f.vy == 0);
    {
        const flight_path still = p;

        flight_run(&f, V2_FLIGHT_SMOOTH, 0, 0, 2, 10, &p);
        CHECK(p.x == still.x && p.y == still.y);
    }

    /* A pursuer: 3 dots a frame at most, whatever its script's speed. */
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_PURSUE, 8, 8, 1, 20, &p);
    CHECK(f.vx * f.vx + f.vy * f.vy <=
          V2_FLIGHT_PURSUE_MAX * V2_FLIGHT_PURSUE_MAX + 2 * V2_FLIGHT_ONE);
    CHECK(f.vx * f.vx + f.vy * f.vy >= (V2_FLIGHT_PURSUE_MAX - 4) * (V2_FLIGHT_PURSUE_MAX - 4));
    CHECK(p.largest == 3 && p.x >= 40 && p.x <= 43 && p.y == p.x);
    /* Aimed the other way at once: it turns by one direction at most a frame. */
    {
        bool small = true;

        frames = 0;
        while (frames < 60 && !(f.vx < 0 && f.vy < 0 && f.vx == f.vy)) {
            const int ax = f.vx;
            const int ay = f.vy;
            int dx;
            int dy;

            v2_flight_step(&f, V2_FLIGHT_PURSUE, -8, -8, 1, false, &dx, &dy);
            if (!flight_turn_small(ax, ay, f.vx, f.vy)) {
                small = false;
            }
            ++frames;
        }
        CHECK(small && frames >= 16 && frames <= 18);
        CHECK(f.vx * f.vx + f.vy * f.vy <=
              V2_FLIGHT_PURSUE_MAX * V2_FLIGHT_PURSUE_MAX + 2 * V2_FLIGHT_ONE);
    }
    /* Reached (no direction): it slows down to a stop. */
    flight_run(&f, V2_FLIGHT_PURSUE, 0, 0, 1, 60, &p);
    CHECK(f.vx == 0 && f.vy == 0);

    /* The darts of act 6. */
    CHECK(v2_flight_kind_of(16, 0x33) == V2_FLIGHT_DART &&
          v2_flight_kind_of(17, 0x33) == V2_FLIGHT_DART);
    CHECK(v2_flight_kind_of(19, 0x33) == V2_FLIGHT_DART &&
          v2_flight_kind_of(20, 0x38) == V2_FLIGHT_DART);
    CHECK(v2_flight_kind_of(18, 0x33) == V2_FLIGHT_NONE &&
          v2_flight_kind_of(2, 0x33) == V2_FLIGHT_PURSUE);

    /* The entry: a third of the velocity at its first frame in sight, then all of it again. */
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_SMOOTH, 4, 0, 1, 20, &p);
    CHECK(f.vx == 4 * V2_FLIGHT_ONE && !f.seen);
    flight_start(&f, &p);
    f.flying = true;
    f.vx = 4 * V2_FLIGHT_ONE;
    flight_run_sight(&f, V2_FLIGHT_SMOOTH, 4, 0, 1, true, 1, &p);
    CHECK(f.seen && f.vx >= 4 * V2_FLIGHT_ONE / 3 - 2 && f.vx <= 4 * V2_FLIGHT_ONE / 3 + 2);
    {
        bool growing = true;

        for (int i = 1; i < V2_FLIGHT_ENTRY_FRAMES; ++i) {
            const int before = f.vx;

            flight_run_sight(&f, V2_FLIGHT_SMOOTH, 4, 0, 1, true, 1, &p);
            if (f.vx < before || f.vx > 4 * V2_FLIGHT_ONE) {
                growing = false;
            }
        }
        /* 80 dots at the script's velocity; less than two thirds of them over the entry. */
        CHECK(growing && p.x >= 30 && p.x <= 53 && f.vx < 4 * V2_FLIGHT_ONE);
    }
    flight_run_sight(&f, V2_FLIGHT_SMOOTH, 4, 0, 1, true, 40, &p);
    CHECK(f.vx == 4 * V2_FLIGHT_ONE);
    /* Once only: out of sight and back, no new entry. */
    flight_run(&f, V2_FLIGHT_SMOOTH, 4, 0, 1, 10, &p);
    flight_run_sight(&f, V2_FLIGHT_SMOOTH, 4, 0, 1, true, 1, &p);
    CHECK(f.vx == 4 * V2_FLIGHT_ONE);
    /* In sight at its first frame (a swooper put in sight by its script): a third from the start. */
    flight_start(&f, &p);
    flight_run_sight(&f, V2_FLIGHT_SWOOP, 4, 4, 1, true, 1, &p);
    CHECK(f.vx >= 4 * V2_FLIGHT_ONE / 3 - 2 && f.vx <= 4 * V2_FLIGHT_ONE / 3 + 2 && f.vy == f.vx);

    /* A dart: 4 dots a frame from its start to the end of its entry, then its own 16. */
    flight_start(&f, &p);
    flight_run(&f, V2_FLIGHT_DART, -16, 0, 1, 5, &p);
    CHECK(p.x == -20 && p.largest == 4 && !f.seen);
    flight_run_sight(&f, V2_FLIGHT_DART, -16, 0, 1, true, V2_FLIGHT_ENTRY_FRAMES, &p);
    CHECK(p.x == -20 - 4 * V2_FLIGHT_ENTRY_FRAMES && p.largest == 4);
    frames = 0;
    while (f.vx > -16 * V2_FLIGHT_ONE * 9 / 10 && frames < 60) {
        flight_run_sight(&f, V2_FLIGHT_DART, -16, 0, 1, true, 1, &p);
        ++frames;
    }
    CHECK(frames >= 8 && frames <= 12);
    flight_run_sight(&f, V2_FLIGHT_DART, -16, 0, 1, true, 30, &p);
    CHECK(f.vx == -16 * V2_FLIGHT_ONE && p.largest == 16);
    {
        /* From the right edge to Yuko 150 dots further: about 27 frames instead of 10. */
        int x = 0;

        flight_start(&f, &p);
        frames = 0;
        while (x > -150 && frames < 100) {
            int dx;
            int dy;

            v2_flight_step(&f, V2_FLIGHT_DART, -16, 0, 1, true, &dx, &dy);
            x += dx;
            ++frames;
        }
        CHECK(frames >= 24 && frames <= 30);
    }

    /* A new object in the slot: its own flight. */
    v2_flight_reset(&f);
    CHECK(!f.flying && f.vx == 0 && f.vy == 0 && f.fx == 0 && f.fy == 0 && !f.seen &&
          f.entry == 0);
}

/* A block of W x H sprites at X, Y. */
static v2_appear_box appear_box(int x, int y, int w, int h)
{
    const v2_appear_box b = {x, y, 16 * w, 16 * h};

    return b;
}

/* How the enemies come into sight in the enhanced gameplay. */
static void test_appear(void)
{
    v2_appear_box b;

    /* The scenes of a boss keep the game's. */
    CHECK(v2_appear_boss_scene(3) && v2_appear_boss_scene(12) && v2_appear_boss_scene(21));
    CHECK(!v2_appear_boss_scene(1) && !v2_appear_boss_scene(11) && !v2_appear_boss_scene(20));

    /* In sight: the playfield from 16 to 272 across, 16 to 208 down. */
    b = appear_box(0, 100, 1, 1);
    CHECK(!v2_appear_in_sight(&b));
    b = appear_box(1, 100, 1, 1);
    CHECK(v2_appear_in_sight(&b));
    b = appear_box(272, 100, 1, 1);
    CHECK(!v2_appear_in_sight(&b));
    b = appear_box(271, 100, 1, 1);
    CHECK(v2_appear_in_sight(&b));
    b = appear_box(100, 208, 1, 1);
    CHECK(!v2_appear_in_sight(&b));
    b = appear_box(100, -15, 1, 2);
    CHECK(v2_appear_in_sight(&b));
    /* Made by the game's scanners: at the left up to 32 dots wide, above up to 16 tall, out of
       sight; in the enhanced rows above, up to 48 dots tall. */
    b = appear_box(-16, 100, 2, 1);
    CHECK(!v2_appear_in_sight(&b));
    b = appear_box(100, 0, 1, 2);
    CHECK(v2_appear_in_sight(&b));
    b = appear_box(100, -32, 1, 3);
    CHECK(!v2_appear_in_sight(&b));
    b = appear_box(-32, 100, 3, 1);
    CHECK(!v2_appear_in_sight(&b));

    /* The game's limits. */
    b = appear_box(-32, 100, 1, 1);
    CHECK(v2_appear_past_game(&b));
    b = appear_box(-31, 100, 1, 1);
    CHECK(!v2_appear_past_game(&b));
    b = appear_box(289, 100, 1, 1);
    CHECK(v2_appear_past_game(&b));
    b = appear_box(288, -16, 1, 1);
    CHECK(!v2_appear_past_game(&b));
    b = appear_box(100, -17, 1, 1);
    CHECK(v2_appear_past_game(&b));
    b = appear_box(100, 289, 1, 1);
    CHECK(v2_appear_past_game(&b));

    /* Kept past them: 64 dots at the left and right, 96 above, none below; or while in sight. */
    b = appear_box(-95, 100, 2, 2);
    CHECK(v2_appear_kept(&b));
    b = appear_box(-96, 100, 2, 2);
    CHECK(!v2_appear_kept(&b));
    b = appear_box(352, 100, 2, 2);
    CHECK(v2_appear_kept(&b));
    b = appear_box(353, 100, 2, 2);
    CHECK(!v2_appear_kept(&b));
    b = appear_box(100, -112, 2, 2);
    CHECK(v2_appear_kept(&b));
    b = appear_box(100, -113, 2, 2);
    CHECK(!v2_appear_kept(&b));
    b = appear_box(100, 289, 2, 2);
    CHECK(!v2_appear_kept(&b));
    b = appear_box(-120, 100, 9, 1); /* a platform 144 dots wide, still in sight */
    CHECK(v2_appear_kept(&b));

    /* Popping up: made in sight, or showing more than it moved in by. */
    b = appear_box(100, 100, 2, 2);
    CHECK(v2_appear_pops(&b, 0, 0));
    b = appear_box(260, 100, 2, 2);
    CHECK(!v2_appear_pops(&b, -12, 0) && v2_appear_pops(&b, -8, 0));
    b = appear_box(100, -4, 2, 2);
    CHECK(v2_appear_pops(&b, 0, 0) && !v2_appear_pops(&b, 4, 12));
    b = appear_box(100, -14, 2, 2);
    CHECK(!v2_appear_pops(&b, 0, 0)); /* a sliver */

    /* The fade: growing from about a twelfth to opaque. */
    CHECK(v2_appear_alpha(0) == 255 && v2_appear_alpha(V2_APPEAR_FADE_FRAMES) == 255);
    CHECK(v2_appear_alpha(1) == 21 && v2_appear_alpha(6) == 128);
    {
        bool growing = true;

        for (unsigned k = 2; k < V2_APPEAR_FADE_FRAMES; ++k) {
            if (v2_appear_alpha(k) <= v2_appear_alpha(k - 1) || v2_appear_alpha(k) == 255) {
                growing = false;
            }
        }
        CHECK(growing);
    }
}

/* A map for the shots' ways: a wall from x = 100 on, a floor from y = 200 down, a box of blocks. */
typedef struct walls_map {
    v2_walls_blocks blocks;
} walls_map;

static bool walls_map_probe(void *context, int x, int y, bool down)
{
    const walls_map *m = context;

    if (v2_walls_blocks_at(&m->blocks, x, y)) {
        return true;
    }
    if (x >= 100) {
        return v2_walls_quarter_stops(1, down);
    }
    if (y >= 200 && y < 208) {
        return v2_walls_quarter_stops(2, down);
    }
    return false;
}

/* The shot followed from (X0, Y0) by moves of (DX, DY), FRAMES at most: the frame it ends at, 0 none. */
static unsigned walls_shot(walls_map *m, int x0, int y0, int dx, int dy, unsigned frames, int *at_x,
                           int *at_y)
{
    v2_walls_track t;

    v2_walls_track_reset(&t);
    for (unsigned f = 0; f <= frames; ++f) {
        if (v2_walls_track_step(&t, x0 + dx * (int)f, y0 + dy * (int)f, walls_map_probe, m, at_x,
                                at_y)) {
            return f;
        }
    }
    return 0;
}

/* The walls of the enhanced gameplay (walls.h). */
static void test_walls(void)
{
    const v2_walls_object bullet = {2, 1, 1, V2_WALLS_NO_NUMBER, 8, 255, false,
                                    false, false, false, false};
    v2_walls_object o;
    v2_walls_box b;
    walls_map m;
    int at_x = 0;
    int at_y = 0;

    /* The quarters: solid always, a floor for what comes down only. */
    CHECK(!v2_walls_quarter_stops(0, true) && !v2_walls_quarter_stops(0, false));
    CHECK(v2_walls_quarter_stops(1, false) && v2_walls_quarter_stops(3, false));
    CHECK(v2_walls_quarter_stops(2, true) && !v2_walls_quarter_stops(2, false));
    CHECK(v2_walls_quarter_stops(0x41, false)); /* (the two bits only) */

    /* An enemy's shot: the bullets, the immune things of one sprite that move. */
    CHECK(v2_walls_enemy_shot(&bullet));
    o = bullet;
    o.health_max = 0;
    CHECK(!v2_walls_enemy_shot(&o)); /* hurt by Yuko's shots */
    o.immune = true;
    CHECK(v2_walls_enemy_shot(&o)); /* (a boss's shot of act 2) */
    o = bullet;
    o.number = 0x123;
    CHECK(!v2_walls_enemy_shot(&o)); /* one of the map */
    o = bullet;
    o.speed = 0;
    CHECK(!v2_walls_enemy_shot(&o));
    o = bullet;
    o.width = 2;
    CHECK(!v2_walls_enemy_shot(&o));
    o = bullet;
    o.kind = 3;
    CHECK(!v2_walls_enemy_shot(&o)); /* Yuko's */
    o = bullet;
    o.dying = true;
    CHECK(!v2_walls_enemy_shot(&o));
    o = bullet;
    o.stays = true;
    CHECK(!v2_walls_enemy_shot(&o));
    o = bullet;
    o.flag_b4 = true;
    CHECK(!v2_walls_enemy_shot(&o));
    o = bullet;
    o.flag_a8 = true;
    CHECK(!v2_walls_enemy_shot(&o));

    /* The blocks of the act: a floor of scene 7 is a wall below its walkway, a rock all of it. */
    b = v2_walls_block_box(7, 0x34, 13 * 120 + 17, 120, 2, 4);
    CHECK(b.x == 17 * 16 && b.y == 13 * 16 + 16 && b.width == 32 && b.height == 48);
    b = v2_walls_block_box(7, 0x3E, 13 * 120 + 19, 120, 3, 4);
    CHECK(b.x == 19 * 16 && b.y == 13 * 16 + 16 && b.width == 48 && b.height == 48);
    b = v2_walls_block_box(7, 0x32, 6 * 120 + 63, 120, 3, 3);
    CHECK(b.x == 63 * 16 && b.y == 6 * 16 && b.width == 48 && b.height == 48);
    b = v2_walls_block_box(8, 0x34, 6 * 120 + 63, 120, 2, 4);
    CHECK(b.y == 6 * 16 && b.height == 64);
    b = v2_walls_block_box(7, 0x34, 5, 0, 2, 4);
    CHECK(b.width == 0);
    v2_walls_blocks_clear(&m.blocks);
    v2_walls_blocks_add(&m.blocks, v2_walls_block_box(7, 0x34, 13 * 120 + 17, 120, 2, 4));
    v2_walls_blocks_add(&m.blocks, b); /* (empty: left out) */
    CHECK(m.blocks.count == 1);
    CHECK(!v2_walls_blocks_at(&m.blocks, 17 * 16, 13 * 16 + 15)); /* the walkway */
    CHECK(v2_walls_blocks_at(&m.blocks, 17 * 16, 13 * 16 + 16));
    CHECK(v2_walls_blocks_at(&m.blocks, 19 * 16 - 1, 17 * 16 - 1));
    CHECK(!v2_walls_blocks_at(&m.blocks, 19 * 16, 15 * 16));
    CHECK(!v2_walls_blocks_at(&m.blocks, 17 * 16, 17 * 16));
    for (unsigned i = 0; i < V2_WALLS_BLOCKS + 5; ++i) {
        v2_walls_blocks_add(&m.blocks, v2_walls_block_box(7, 0x32, i, 120, 3, 3));
    }
    CHECK(m.blocks.count == V2_WALLS_BLOCKS);
    v2_walls_blocks_clear(&m.blocks);

    /* A shot going right meets the wall at 100: tested every 4 dots, never past it. */
    CHECK(walls_shot(&m, 40, 50, 6, 0, 30, &at_x, &at_y) == 10);
    CHECK(at_x >= 100 && at_x < 100 + V2_WALLS_STEP && at_y == 50);
    CHECK(walls_shot(&m, 40, 50, 16, 0, 30, &at_x, &at_y) == 4 && at_x == 100);
    /* Going left, away from it: never. */
    CHECK(walls_shot(&m, 90, 50, -4, 0, 20, &at_x, &at_y) == 0);
    /* Made in the wall: goes on through it, ends at the next one after coming out. */
    CHECK(walls_shot(&m, 120, 50, -8, 0, 40, &at_x, &at_y) == 0);
    v2_walls_blocks_add(&m.blocks, (v2_walls_box){20, 40, 16, 16});
    CHECK(walls_shot(&m, 120, 50, -8, 0, 40, &at_x, &at_y) == 11 && at_x == 32);
    v2_walls_blocks_clear(&m.blocks);
    /* The floor: met coming down, crossed going up or along it. */
    CHECK(walls_shot(&m, 50, 150, 0, 6, 20, &at_x, &at_y) == 9 && at_y == 201);
    CHECK(walls_shot(&m, 50, 230, 0, -6, 20, &at_x, &at_y) == 0);
    CHECK(walls_shot(&m, 10, 204, 4, 0, 20, &at_x, &at_y) == 0);
    /* The way between two frames is tested, not only its ends (here both past the floor). */
    CHECK(walls_shot(&m, 50, 192, 0, 16, 5, &at_x, &at_y) == 1 && at_y == 200);
    CHECK(walls_shot(&m, 10, 192, 16, 16, 5, &at_x, &at_y) == 1 && at_x == 18 && at_y == 200);
    /* Moved far at once (its script): starts its way again there, in the wall. */
    {
        v2_walls_track t;

        v2_walls_track_reset(&t);
        CHECK(!v2_walls_track_step(&t, 30, 50, walls_map_probe, &m, &at_x, &at_y) && !t.inside);
        CHECK(!v2_walls_track_step(&t, 30 + V2_WALLS_LEAP + 80, 50, walls_map_probe, &m, &at_x,
                                   &at_y));
        CHECK(t.inside && t.x == 30 + V2_WALLS_LEAP + 80);
        CHECK(!v2_walls_track_step(&t, 80, 50, walls_map_probe, &m, &at_x, &at_y) && !t.inside);
        CHECK(!v2_walls_track_step(&t, 80, 50, walls_map_probe, &m, &at_x, &at_y)); /* still */
        CHECK(v2_walls_track_step(&t, 104, 50, walls_map_probe, &m, &at_x, &at_y) && at_x == 100);
    }
}

/* The flyers of act 5 that fall at their third strike (strikes.h). */
static void test_strikes(void)
{
    v2_strikes s;

    /* The flyers and their lasers, in scenes 13 and 14 only. */
    for (unsigned type = 0x32; type <= 0x35; ++type) {
        CHECK(v2_strikes_kind_of(13, type) == V2_STRIKES_FLYER);
        CHECK(v2_strikes_kind_of(14, type) == V2_STRIKES_FLYER);
        CHECK(v2_strikes_kind_of(16, type) == V2_STRIKES_NONE);
        CHECK(v2_strikes_kind_of(12, type) == V2_STRIKES_NONE);
    }
    CHECK(v2_strikes_kind_of(13, 0x51) == V2_STRIKES_LASER);
    CHECK(v2_strikes_kind_of(14, 0x51) == V2_STRIKES_LASER);
    CHECK(v2_strikes_kind_of(13, 0x31) == V2_STRIKES_NONE);
    CHECK(v2_strikes_kind_of(13, 0x36) == V2_STRIKES_NONE);
    CHECK(v2_strikes_kind_of(13, 0x50) == V2_STRIKES_NONE);
    CHECK(v2_strikes_kind_of(2, 0x51) == V2_STRIKES_NONE);
    CHECK(v2_strikes_stage(13) && v2_strikes_stage(14));
    CHECK(!v2_strikes_stage(12) && !v2_strikes_stage(15) && !v2_strikes_stage(0));

    /* A stroke counts once, whatever hits with it; the third falls. */
    v2_strikes_reset(&s);
    CHECK(s.count == 0 && !v2_strikes_fatal(&s));
    CHECK(v2_strikes_hit(&s, 7));
    CHECK(!v2_strikes_hit(&s, 7)); /* the sword held in it, or the stroke's shot */
    CHECK(!v2_strikes_hit(&s, 7));
    CHECK(s.count == 1 && !v2_strikes_fatal(&s));
    CHECK(v2_strikes_hit(&s, 9));
    CHECK(!v2_strikes_hit(&s, 7)); /* a shot of the first stroke, late */
    CHECK(s.count == 2 && !v2_strikes_fatal(&s));
    CHECK(v2_strikes_hit(&s, 10));
    CHECK(s.count == 3 && v2_strikes_fatal(&s));
    CHECK(!v2_strikes_hit(&s, 11)); /* fallen: none more */
    CHECK(s.count == V2_STRIKES_FATAL);

    /* A child taken from its parent goes on from its strikes. */
    {
        v2_strikes child;

        v2_strikes_reset(&s);
        CHECK(v2_strikes_hit(&s, 1) && v2_strikes_hit(&s, 2));
        child = s;
        CHECK(!v2_strikes_hit(&child, 2));
        CHECK(v2_strikes_hit(&child, 3) && v2_strikes_fatal(&child));
    }
}

/* The reads of a direction held (or of none) the music mode goes to another song at. */
static unsigned music_mode_moves(v2_music_mode_held *held, uint32_t way, unsigned reads,
                                 unsigned *first, unsigned *last)
{
    unsigned moves = 0;

    for (unsigned i = 0; i < reads; ++i) {
        const uint32_t go = v2_music_mode_way(held, way);

        if (go != 0) {
            CHECK(go == way);
            if (moves++ == 0) {
                *first = i;
            }
            *last = i;
        }
    }
    return moves;
}

/* The music mode's directions: a press moves once, a direction held repeats after a pause. */
static void test_music_mode(void)
{
    enum { DELAY = V2_MUSIC_MODE_REPEAT_DELAY, EVERY = V2_MUSIC_MODE_REPEAT_EVERY };
    v2_music_mode_held held = {0, 0};
    unsigned first = 0;
    unsigned last = 0;

    /* Nothing held: nothing. */
    CHECK(music_mode_moves(&held, 0, 100, &first, &last) == 0);
    /* A press of a read, of a few reads, of just under the pause: one song. */
    CHECK(music_mode_moves(&held, 0x02, 1, &first, &last) == 1 && first == 0);
    CHECK(music_mode_moves(&held, 0, 1, &first, &last) == 0);
    CHECK(music_mode_moves(&held, 0x02, 6, &first, &last) == 1 && first == 0);
    CHECK(music_mode_moves(&held, 0, 1, &first, &last) == 0);
    CHECK(music_mode_moves(&held, 0x01, DELAY, &first, &last) == 1 && first == 0);
    /* Held on: the next song at the end of the pause, then one every EVERY reads. */
    CHECK(music_mode_moves(&held, 0x01, 1, &first, &last) == 1 && first == 0);
    CHECK(music_mode_moves(&held, 0x01, EVERY * 10, &first, &last) == 10 && first == EVERY - 1 &&
          last == EVERY * 10 - 1);
    /* Held from the start: 1 + 1 + (reads - DELAY - 1) / EVERY songs. */
    CHECK(music_mode_moves(&held, 0, 1, &first, &last) == 0);
    CHECK(music_mode_moves(&held, 0x02, 111, &first, &last) == 1 + 1 + (111 - DELAY - 1) / EVERY &&
          last == DELAY + EVERY * ((111 - DELAY - 1) / EVERY));
    /* The other way pressed while one is held: at once, the pause again. */
    CHECK(music_mode_moves(&held, 0x01, DELAY, &first, &last) == 1 && first == 0);
    /* Both: a change too (the game then takes the next song). */
    CHECK(music_mode_moves(&held, 0x03, 1, &first, &last) == 1);
    /* Let go then pressed again: at once. */
    CHECK(music_mode_moves(&held, 0, 1, &first, &last) == 0);
    CHECK(music_mode_moves(&held, 0x03, 1, &first, &last) == 1);
    /* The pace held: a song a few times a second, the pause under half a second. */
    CHECK(DELAY > EVERY && EVERY >= 6 && DELAY <= 28);
}

/* The title screen's music: started once, over when its nine tracks have ended. */
static void test_title_music(void)
{
    enum { RAM = 0x200000, PLAYING = 0x042CEC, ON = 0x042CEE, TRACKS = 0x0B583E };
    static uint8_t ram[RAM];
    const char *loop = strstr(v2_title_music_script, "MSTART(");

    /* The song asked for without its loop, after the driver and its samples. */
    CHECK(strncmp(v2_title_music_script, "TOKUSHU(8)\n", 11) == 0);
    CHECK(loop != NULL && strncmp(loop, "MSTART(43,0)\n", 13) == 0);
    memset(ram, 0, sizeof ram);
    CHECK(!v2_title_music_ended(ram, sizeof ram)); /* nothing started */
    ram[ON] = 0x00;
    ram[ON + 1] = 0xFF;
    ram[PLAYING + 1] = 42;
    CHECK(!v2_title_music_ended(ram, sizeof ram)); /* another song */
    ram[PLAYING + 1] = V2_TITLE_MUSIC_SONG;
    for (unsigned track = 0; track < 9; ++track) {
        ram[TRACKS + track * 0x30 + 3] = 0x10; /* the low byte alone: not where it goes on */
    }
    ram[TRACKS + 8 * 0x30 + 1] = 0x0B; /* the last track still going */
    CHECK(!v2_title_music_ended(ram, sizeof ram));
    ram[TRACKS + 8 * 0x30 + 1] = 0;
    CHECK(v2_title_music_ended(ram, sizeof ram));
    CHECK(!v2_title_music_ended(ram, TRACKS + 9 * 0x30 - 1)); /* memory too short */
    CHECK(!v2_title_music_ended(NULL, 0));
}

/* Whether the table holds every routine of a file's table. */
static bool holds(const v2r_routine *all, size_t count, const v2r_routine *part, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        size_t j = 0;

        while (j < count && !(all[j].entry == part[i].entry && all[j].run == part[i].run)) {
            ++j;
        }
        if (j == count) {
            return false;
        }
    }
    return true;
}

/*
 * A machine's memory for the tutorial's facts: main memory, the items' frames
 * in text VRAM, the sprite palettes, the PCG.
 */
typedef struct fact_memory {
    uint8_t ram[0x0C0000];
    uint8_t items[0x3600];   /* from $E5A040: 18 items of 6 frames */
    uint8_t palettes[0x200]; /* from $E82200 */
    uint8_t pcg[0x2000];     /* from $EB8000: 64 patterns */
} fact_memory;

static uint8_t fact_read(void *context, uint32_t address)
{
    const fact_memory *m = context;

    if (address < sizeof m->ram) {
        return m->ram[address];
    }
    if (address >= 0xE5A040 && address < 0xE5A040 + sizeof m->items) {
        return m->items[address - 0xE5A040];
    }
    if (address >= 0xE82200 && address < 0xE82200 + sizeof m->palettes) {
        return m->palettes[address - 0xE82200];
    }
    if (address >= 0xEB8000 && address < 0xEB8000 + sizeof m->pcg) {
        return m->pcg[address - 0xEB8000];
    }
    return 0;
}

static void fact_word(fact_memory *m, uint32_t address, uint16_t value)
{
    m->ram[address] = (uint8_t)(value >> 8);
    m->ram[address + 1] = (uint8_t)value;
}

static void test_facts(void)
{
    static fact_memory memory;
    static v2_facts f;
    static uint32_t picture[512 * 256];
    v2_facts_place place;

    memset(&memory, 0, sizeof memory);
    v2_facts_clear(&f);
    CHECK(!f.known && !f.pictures && !f.bar);

    /* Yuko's state: counters, the things found. */
    fact_word(&memory, 0x0975E2, 4);
    fact_word(&memory, 0x0975E4, 120); /* more than the counter shows */
    fact_word(&memory, 0x0975E6, 11);
    fact_word(&memory, 0x0975E8, 15);
    fact_word(&memory, 0x0975EA, 50);
    fact_word(&memory, 0x0975EC, 3);
    fact_word(&memory, 0x0975EE, 2);
    fact_word(&memory, 0x0975F0 + 2 * 3, 0xFF);
    fact_word(&memory, 0x09763A, 3);
    fact_word(&memory, 0x09763E + 2 * 0, 0xFF);
    fact_word(&memory, 0x09763E + 2 * 3, 0xFF);
    fact_word(&memory, 0x0976CE, 9); /* out of range: none */
    fact_word(&memory, 0x0976D2 + 2 * 1, 0xFF);
    fact_word(&memory, 0x0976E6, 0xFF);
    v2_facts_read_state(&f, fact_read, &memory);
    CHECK(f.known && f.stage == 4 && f.gems == 99 && f.health == 11 && f.health_max == 15);
    CHECK(f.armour == 50 && f.weapon == 3 && f.weapon_level == 2 && f.suit == 3 && f.magic == 0);
    CHECK(f.weapons[3] && !f.weapons[1] && !f.weapons[0]);
    CHECK(f.suits[0] && f.suits[3] && !f.suits[7]);
    CHECK(f.magics[1] && !f.magics[2] && f.guard);

    /* The gems: none in the PCG, nothing read. */
    CHECK(!v2_facts_read_pictures(&f, fact_read, &memory) && !f.pictures);
    /* Patterns $24 and $28: colour 1 at the top left dot of the first quarter, colour 2 in the
       bottom left one (the second quarter); palette 4: colour 1 red, colour 2 blue (GRB). */
    memory.pcg[0x24 * 0x80] = 0x10;
    memory.pcg[0x28 * 0x80 + 32] = 0x02;
    memory.palettes[4 * 32 + 2] = 0x07; /* colour 1: R = 31 (bits 10-6) */
    memory.palettes[4 * 32 + 3] = 0xC0;
    memory.palettes[4 * 32 + 4] = 0x00; /* colour 2: B = 31 (bits 5-1) */
    memory.palettes[4 * 32 + 5] = 0x3E;
    /* The icons: the first weapon's top left dot of colour 5, the rest colour 0 (drawn as 3). */
    memory.ram[0x0BA1FE] = 0x50;
    fact_word(&memory, 0x0BB45A + 2 * 5, 0xF800); /* green */
    fact_word(&memory, 0x0BB45A + 2 * 3, 0x003E); /* blue */
    /* The items: the first frame of the health (type $2D) and of Valia's item ($30), six frames
       an item from type $1F; colour 3 of sprite palette 2 white. The health's top left dot, the
       other's first dot of the top right quarter (the third). */
    memory.items[(0x2D - 0x1F) * 6 * 0x80] = 0x30;
    memory.items[(0x30 - 0x1F) * 6 * 0x80 + 64] = 0x30;
    memory.items[(0x30 - 0x1F) * 6 * 0x80 + 0x80] = 0x30; /* its second frame: not read */
    memory.palettes[2 * 32 + 6] = 0xFF;
    memory.palettes[2 * 32 + 7] = 0xFE;
    CHECK(v2_facts_read_pictures(&f, fact_read, &memory) && f.pictures);
    CHECK(f.item_pictures[0][0] == 0xFFFFFFFFu && f.item_pictures[0][1] == 0);
    CHECK(f.item_pictures[3][8] == 0xFFFFFFFFu && f.item_pictures[3][0] == 0);
    CHECK(f.item_pictures[1][0] == 0 && f.item_pictures[2][0] == 0);
    CHECK(f.gem_red[0] == 0xFFFF0000u && f.gem_red[1] == 0);
    CHECK(f.gem_blue[8 * V2_FACTS_ICON + 1] == 0xFF0000FFu && f.gem_blue[0] == 0);
    CHECK(f.weapon_icons[0][0] == 0xFF00FF00u && f.weapon_icons[0][1] == 0xFF0000FFu);
    CHECK(f.magic_icons[3][255] == 0xFF0000FFu);

    /* The status bar: the lowest quarter of the game's screen, at any size; not when dark. */
    for (int y = 0; y < 256; ++y) {
        for (int x = 0; x < 512; ++x) {
            picture[y * 512 + x] = y >= 192 ? 0x00202020u : 0x00FFFFFFu;
        }
    }
    CHECK(!v2_facts_take_bar(&f, picture, 512, 256, 512) && !f.bar);
    picture[200 * 512 + 2 * 10] = 0x00E0E0E0u;
    CHECK(v2_facts_take_bar(&f, picture, 512, 256, 512) && f.bar);
    CHECK(f.bar_picture[8 * V2_FACTS_BAR_WIDTH + 10] == 0xFFE0E0E0u);
    CHECK(f.bar_picture[0] == 0xFF202020u);
    CHECK(!v2_facts_take_bar(&f, NULL, 256, 256, 256));

    /* The parts of the bar: within it. */
    for (unsigned part = 0; part < V2_FACTS_PARTS; ++part) {
        place = v2_facts_bar_place((v2_facts_part)part);
        CHECK(place.width > 0 && place.x + place.width <= V2_FACTS_BAR_WIDTH);
        CHECK(place.height > 0 && place.y + place.height <= V2_FACTS_BAR_HEIGHT);
    }
    place = v2_facts_bar_place(V2_FACTS_PART_COUNTER);
    CHECK(place.x <= 168 && place.x + place.width >= 184 && place.y <= 214 - 192);
}

/* A compiled script made line by line: $FE, the command, the rest (or $FF and an assignment). */
typedef struct compiled_script {
    uint8_t bytes[1024];
    uint32_t size;
} compiled_script;

static uint32_t script_line(compiled_script *s, int command, const char *rest)
{
    const uint32_t at = s->size;
    const size_t length = strlen(rest);

    if (command < 0) {
        s->bytes[s->size++] = 0xFF;
    } else {
        s->bytes[s->size++] = 0xFE;
        s->bytes[s->size++] = (uint8_t)command;
    }
    memcpy(s->bytes + s->size, rest, length);
    s->size += (uint32_t)length;
    s->bytes[s->size++] = 0x0D;
    s->bytes[s->size++] = 0x0A;
    return at;
}

/* Whether out holds, from at, the line of the script at line (its CR LF included). */
static bool copied_line(const uint8_t *out, uint32_t at, const compiled_script *s, uint32_t line)
{
    const uint32_t next = opening_next_line(s->bytes, s->size, line);

    return memcmp(out + at, s->bytes + line, next - line) == 0;
}

/* The opening passed over a part at a time (opening_parts.h): its parts, the lines run. */
static void test_opening_parts(void)
{
    enum { END = 2, GLOAD = 3, WHILE = 5, ENDWHILE = 6, CUROFF = 13, MODE = 18, APAGE = 19 };
    enum { GHENCLS = 20, MSTART = 24, GFILL = 29, GPAREG = 45, MKLOAD = 52 };
    static const char *const pictures[][2] = {
        {"G", "(0,256,0,OP091,4,34)"}, {"G", "(0,384,0,OP094,4,35)"}, {"G", "(0,256,1,OP093,4,36)"},
        {"G", "(0,128,1,OP092,4,37)"}, {"F", "(0,256,511,511,1,0)"},  {"G", "(0,256,1,OP093,5,36)"},
        {"F", "(0,384,511,511,0,0)"},  {"G", "(0,384,0,OP094,5,35)"}, {"F", "(0,256,511,383,0,0)"},
        {"G", "(0,256,0,OP091,5,34)"},
    };
    compiled_script s = {{0}, 0};
    uint32_t line[40];
    uint32_t picture[10];
    uint32_t effects;
    uint32_t palette;
    uint8_t out[1024];
    opening_marks m;
    uint32_t size;
    uint32_t at;
    uint32_t presses;

    line[0] = script_line(&s, MODE, "(3)");
    line[1] = script_line(&s, CUROFF, ""); /* its number is a CR: not the line's end */
    line[2] = script_line(&s, -1, "A=0");
    line[3] = script_line(&s, GHENCLS, "");
    line[4] = script_line(&s, MODE, "(2)");
    palette = script_line(&s, GPAREG, "(OP02_1,0)");
    script_line(&s, MKLOAD, "(1)");
    script_line(&s, GLOAD, "(0,0,0,OTHER,4,1)");
    for (size_t i = 0; i < 10; ++i) {
        picture[i] = script_line(&s, pictures[i][0][0] == 'G' ? GLOAD : GFILL, pictures[i][1]);
    }
    effects = script_line(&s, MKLOAD, "(2)");
    script_line(&s, MSTART, "(5,0)");
    script_line(&s, WHILE, "A<3");
    line[5] = script_line(&s, ENDWHILE, "");
    line[6] = script_line(&s, APAGE, "(0,0)"); /* the title screen */
    script_line(&s, MSTART, "(43,1)");
    script_line(&s, WHILE, "B<9");
    script_line(&s, ENDWHILE, "");
    line[7] = script_line(&s, END, "");
    script_line(&s, MODE, "(9)"); /* after the end: a subroutine's */

    CHECK(opening_next_line(s.bytes, s.size, line[1]) == line[2]);
    CHECK(opening_next_line(s.bytes, s.size, line[7]) == line[7] + 4u);
    CHECK(opening_next_line(s.bytes, s.size, s.size - 2u) == s.size);
    CHECK(opening_find_marks(s.bytes, s.size, &m));
    CHECK(m.logo_fade == line[3]);
    CHECK(m.story == line[4]);
    CHECK(m.title == line[6]);
    CHECK(m.end == line[7]);
    CHECK(m.title_made);
    CHECK(opening_part_of(&m, line[0]) == OPENING_LOGO);
    CHECK(opening_part_of(&m, line[2]) == OPENING_LOGO);
    CHECK(opening_part_of(&m, line[3]) == OPENING_LOGO_FADE);
    CHECK(opening_part_of(&m, line[4]) == OPENING_STORY);
    CHECK(opening_part_of(&m, line[5]) == OPENING_STORY);
    CHECK(opening_part_of(&m, line[6]) == OPENING_TITLE);

    /* What the title takes from the story: its palettes, its last effects, its pictures. */
    size = opening_title_lines(s.bytes, s.size, &m, out, sizeof out);
    CHECK(size > 0);
    at = 0;
    CHECK(copied_line(out, at, &s, palette));
    at += opening_next_line(s.bytes, s.size, palette) - palette;
    CHECK(copied_line(out, at, &s, effects));
    at += opening_next_line(s.bytes, s.size, effects) - effects;
    for (size_t i = 0; i < 10; ++i) {
        CHECK(copied_line(out, at, &s, picture[i]));
        at += opening_next_line(s.bytes, s.size, picture[i]) - picture[i];
    }
    CHECK(at == size);
    CHECK(opening_title_lines(s.bytes, s.size, &m, out, size - 1u) == 0);
    CHECK(opening_title_lines(s.bytes, s.size, &m, NULL, UINT32_MAX) == size);

    /* Before the logo's fade: three lines. */
    size = opening_logo_lines(out, sizeof out);
    CHECK(size == 2u + 3u + 2u + 2u + 3u + 2u + 2u + 15u + 2u);
    CHECK(out[0] == 0xFE && out[1] == 34 && memcmp(out + 2, "(6)\r\n", 5) == 0);
    CHECK(opening_logo_lines(out, size - 1u) == 0);

    /* A picture missing: the story cannot be passed alone. */
    s.bytes[picture[3] + 2u + 13u] = '3'; /* OP092 -> OP093 */
    CHECK(opening_find_marks(s.bytes, s.size, &m));
    CHECK(!m.title_made);
    CHECK(opening_title_lines(s.bytes, s.size, &m, out, sizeof out) == 0);
    /* Without the title's song: not the opening's script. */
    s.size = line[0];
    script_line(&s, MODE, "(3)");
    script_line(&s, GHENCLS, "");
    script_line(&s, MODE, "(2)");
    script_line(&s, ENDWHILE, "");
    script_line(&s, MSTART, "(4,0)");
    script_line(&s, END, "");
    CHECK(!opening_find_marks(s.bytes, s.size, &m));

    /* The presses: each going down of RETURN or of the joystick's trigger B. */
    v2_opening_note_keys(false, 0xFF);
    presses = opening_presses();
    v2_opening_note_keys(true, 0xFF);
    CHECK(opening_presses() == presses + 1u);
    v2_opening_note_keys(true, 0xFF);
    v2_opening_note_keys(false, 0xBF); /* trigger B held as RETURN is let go: the same press */
    CHECK(opening_presses() == presses + 1u);
    v2_opening_note_keys(false, 0xFF);
    v2_opening_note_keys(false, 0xDF); /* trigger A: not the magic key */
    CHECK(opening_presses() == presses + 1u);
    v2_opening_note_keys(false, 0xBF);
    CHECK(opening_presses() == presses + 2u);
    v2_opening_note_keys(false, 0xFF);
}

void test_valis2(void)
{
    size_t count = 0;
    const v2r_routine *all = v2_valis2_routines(&count);
    bool unique = true;
    bool complete = true;

    CHECK(all != NULL);
    CHECK(count > 500);
    if (all == NULL) {
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        const v2r_routine *a = &all[i];

        if (a->module == NULL || a->name == NULL || a->run == NULL || a->name[0] == '\0') {
            complete = false;
            continue;
        }
        for (size_t j = i + 1; j < count; ++j) {
            if (all[j].module != NULL && all[j].entry == a->entry &&
                strcmp(all[j].module, a->module) == 0) {
                unique = false;
            }
        }
    }
    CHECK(complete);
    CHECK(unique);
    /* VAL1's object engine, and its scenery, scroll and collisions. */
    CHECK(v2_objects_table_count + v2_object_command_count + v2_object_action_count +
              v2_object_motion_count + v2_object_sprite_count ==
          90);
    CHECK(v2_scroll_table_count + v2_scenery_table_count + v2_yuko_scenery_table_count +
              v2_collisions_table_count + v2_items_table_count ==
          97);
    CHECK(holds(all, count, v2_scroll_table, v2_scroll_table_count));
    CHECK(holds(all, count, v2_scenery_table, v2_scenery_table_count));
    CHECK(holds(all, count, v2_yuko_scenery_table, v2_yuko_scenery_table_count));
    CHECK(holds(all, count, v2_collisions_table, v2_collisions_table_count));
    CHECK(holds(all, count, v2_items_table, v2_items_table_count));
    /* Yuko: the controls, her commands, her magic, her action and her state. */
    CHECK(v2_controls_table_count + v2_yuko_table_count + v2_yuko_command_table_count +
              v2_yuko_magic_table_count + v2_yuko_state_table_count ==
          39);
    CHECK(holds(all, count, v2_controls_table, v2_controls_table_count));
    CHECK(holds(all, count, v2_yuko_table, v2_yuko_table_count));
    CHECK(holds(all, count, v2_yuko_command_table, v2_yuko_command_table_count));
    CHECK(holds(all, count, v2_yuko_magic_table, v2_yuko_magic_table_count));
    CHECK(holds(all, count, v2_yuko_state_table, v2_yuko_state_table_count));
    /* The visual scenes: the player in the three overlays (and its copies in MMODE and ENDING),
     * the scenes of ACT3, ACT4 and ACT5 (their main programs included). */
    CHECK(v2_visual_player_table_count == 16 + 18 + 20 + 6 + 3);
    CHECK(v2_visual_act3_table_count + v2_visual_act4_table_count == 32 + 2);
    CHECK(v2_visual_act5_table_count == 78 + 1);
    CHECK(holds(all, count, v2_visual_player_table, v2_visual_player_table_count));
    CHECK(holds(all, count, v2_visual_act3_table, v2_visual_act3_table_count));
    CHECK(holds(all, count, v2_visual_act4_table, v2_visual_act4_table_count));
    CHECK(holds(all, count, v2_visual_act5_table, v2_visual_act5_table_count));
    {
        unsigned handlers = 0;
        unsigned handlers_act5 = 0;

        for (size_t i = 0; i < v2_visual_act3_table_count; ++i) {
            handlers += v2_visual_act3_table[i].handler ? 1u : 0u;
        }
        for (size_t i = 0; i < v2_visual_act4_table_count; ++i) {
            handlers += v2_visual_act4_table[i].handler ? 1u : 0u;
        }
        for (size_t i = 0; i < v2_visual_act5_table_count; ++i) {
            handlers_act5 += v2_visual_act5_table[i].handler ? 1u : 0u;
        }
        CHECK(handlers == 10);      /* the frame interrupts, left by RTE */
        CHECK(handlers_act5 == 15); /* those of ACT5 */
    }
    /* The act and its screens. */
    {
        static const struct {
            const v2r_routine *table;
            const size_t *count;
            size_t expected;
        } act[] = {
            {v2_status_bar_table, &v2_status_bar_table_count, 28},
            {v2_act_loading_table, &v2_act_loading_table_count, 30},
            {v2_yuko_death_table, &v2_yuko_death_table_count, 17},
            {v2_equipment_table, &v2_equipment_table_count, 90},
            {v2_map_objects_table, &v2_map_objects_table_count, 16},
            {v2_act_frame_table, &v2_act_frame_table_count, 65}, /* the frame loop, KYSMP.DAT */
        };
        size_t total = 0;
        unsigned handlers_act = 0;

        for (size_t t = 0; t < sizeof act / sizeof act[0]; ++t) {
            CHECK(*act[t].count == act[t].expected);
            CHECK(holds(all, count, act[t].table, *act[t].count));
            total += *act[t].count;
            for (size_t i = 0; i < *act[t].count; ++i) {
                handlers_act += act[t].table[i].handler ? 1u : 0u;
            }
        }
        CHECK(total == 246);
        /* The readers of files and pictures, made at run time: VAL1's and the opening's. */
        CHECK(v2_file_system_routines(NULL) == 13 * 2 + 5);
        CHECK(v2_file_loading_routines(NULL) == 11 * 2 + 4 + 2);
        CHECK(handlers_act == 2); /* the equipment screen's palette, the frame counter */
    }
    /* The game's flow: VAL1's start and sequence, the developer menu, the overlays' reader
     * (six copies), their start and handlers, VBOOT, the cutscene engine's rest (two copies). */
    {
        static const struct {
            const v2r_routine *table;
            const size_t *count;
            size_t expected;
        } flow[] = {
            {v2_game_flow_table, &v2_game_flow_table_count, 50}, /* the main loop included */
            {v2_developer_menu_table, &v2_developer_menu_table_count, 20},
            {v2_overlays_table, &v2_overlays_table_count, 87 + 13}, /* + the reads tried again */
            {v2_boot_table, &v2_boot_table_count, 10}, /* + the starts of VBOOT, SND_XDRV */
        };
        unsigned handlers_flow = 0;

        for (size_t t = 0; t < sizeof flow / sizeof flow[0]; ++t) {
            CHECK(*flow[t].count == flow[t].expected);
            CHECK(holds(all, count, flow[t].table, *flow[t].count));
            for (size_t i = 0; i < *flow[t].count; ++i) {
                handlers_flow += flow[t].table[i].handler ? 1u : 0u;
            }
        }
        CHECK(handlers_flow == 40 + 3); /* the overlays' exception handlers, VBOOT's */
        CHECK(v2_valis2_cutscene_routines(NULL) == 69 + 77);
    }
    /* The opening's own routines, the ending's. */
    CHECK(v2_opening_table_count == 4);
    CHECK(holds(all, count, v2_opening_table, v2_opening_table_count));
    CHECK(v2_ending_table_count == 26);
    CHECK(holds(all, count, v2_ending_table, v2_ending_table_count));
    /* The main loops: VAL1's, the act's frame loop (above), the music mode's. */
    CHECK(v2_music_mode_table_count == 1);
    CHECK(holds(all, count, v2_music_mode_table, v2_music_mode_table_count));
    /* 10.11, then the opening's copies of the readers (13 + 11), its decoder (2), its own (4),
     * its script runner and start (2), the sound driver's switches (2), the ending (26), the
     * main loops (3), the main programs of the visual scenes' players (3); attached only while
     * the rewrites run: the readers' reads tried again (13), the waits for the frame (2 copies of
     * 2), the routines made of DOS calls (VBOOT's start, SND_XDRV's start and file reader, the
     * opening driver's three file readers, the five of KYSMP.DAT). */
    CHECK(count == 1416 + 13 + 11 + 2 + 4 + 2 + 2 + 26 + 3 + 3 + 13 + 4 + 11);
    {
        size_t run_only = 0;

        for (size_t i = 0; i < count; ++i) {
            run_only += all[i].run_only ? 1u : 0u;
        }
        CHECK(run_only == 13 + 4 + 11);
    }
    /* The rewrites compared by probes only: named, with a function, never attached. */
    {
        size_t probes = 0;
        const v2r_routine *probe = v2_valis2_probe_routines(&probes);
        bool apart = true;

        CHECK(probe != NULL);
        CHECK(probes == 7 + 14 + 25 + 3 + 1 + 3 + 1);
        for (size_t i = 0; probe != NULL && i < probes; ++i) {
            for (size_t j = 0; j < count; ++j) {
                if (all[j].entry == probe[i].entry && strcmp(all[j].module, probe[i].module) == 0) {
                    apart = false;
                }
            }
            CHECK(probe[i].run != NULL && probe[i].name != NULL);
        }
        CHECK(apart);
    }
    /* The same table comes back on a second call. */
    {
        size_t again = 0;

        CHECK(v2_valis2_routines(&again) == all);
        CHECK(again == count);
    }
    test_jump();
    test_jump_high();
    test_camera();
    test_flight();
    test_appear();
    test_walls();
    test_strikes();
    test_music_mode();
    test_title_music();
    test_facts();
    test_opening_parts();
}
