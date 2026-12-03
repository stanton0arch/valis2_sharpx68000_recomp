/*
 * The program's choice of gameplay, Yuko's body in the air, the camera's
 * state and the flyers' (gameplay.h).
 */
#include "valis2/gameplay.h"

#include <string.h>

#include "base/log.h"
#include "valis2/flight.h"
#include "valis2/yuko.h"

enum {
    JUMP_FIRST = 5, /* the jumps' actions: 5, 6 on the spot, 7, 8 ahead */
    JUMP_LAST = 8
};

static bool g_enhanced;
static v2_jump_body g_body;
static bool g_on_enemy;        /* an enemy carried Yuko in this frame of the act */
static bool g_on_enemy_before; /* in the frame before */

/* The flyers, one a slot of the objects. */
static struct {
    v2_flight flight;
    uint16_t type; /* the type of the object it is the flight of */
} g_flyers[OBJECT_SLOT_COUNT];

static void flyers_forget(void)
{
    for (size_t i = 0; i < OBJECT_SLOT_COUNT; ++i) {
        v2_flight_reset(&g_flyers[i].flight);
        g_flyers[i].type = 0;
    }
}

/* The camera, beside the machine (the margins themselves are the game's variables). */
static struct {
    v2_camera camera; /* the way Yuko goes; its margins read from the game's at each move */
    bool changed;     /* the game's margins changed by the camera */
    bool moving;      /* Yuko's own move of the frame runs: its push moves the margins */
    bool may_slide;   /* this move may slide the margins coming towards her */
    bool on_object;   /* she stood on a solid object as the move before started */
    bool slid;        /* a margin slid since the last frame of the act */
    uint16_t x;       /* her place on the screen as the move started */
    uint16_t y;
    int below; /* the dots she went down since she left the ground */
} g_view;

static void camera_forget(void)
{
    memset(&g_view, 0, sizeof g_view);
    v2_camera_reset(&g_view.camera);
}

void v2_gameplay_set_enhanced(bool on)
{
    g_enhanced = on;
    v2_jump_reset(&g_body);
    g_on_enemy = false;
    g_on_enemy_before = false;
    g_view.camera.look = 0; /* (margins changed are put back by the act's next frame) */
    g_view.moving = false;
    flyers_forget();
}

bool v2_gameplay_enhanced(void)
{
    return g_enhanced;
}

enum {
    STATE_VERSION = 2,  /* the flyers' added */
    STATE_NO_FLYERS = 1 /* still read: the flyers start again */
};

static void put_int(v2_blob *b, int value)
{
    v2_blob_u32(b, (uint32_t)(int32_t)value);
}

static int get_int(v2_blob_reader *r)
{
    return (int)(int32_t)v2_blob_get_u32(r);
}

void v2_gameplay_save_state(v2_blob *b)
{
    v2_blob_u16(b, STATE_VERSION);
    v2_blob_bool(b, g_body.airborne);
    v2_blob_bool(b, g_body.jumped);
    v2_blob_bool(b, g_body.held);
    v2_blob_bool(b, g_body.up);
    v2_blob_bool(b, g_body.skip_windup);
    put_int(b, g_body.vx);
    put_int(b, g_body.vy);
    put_int(b, g_body.fx);
    put_int(b, g_body.fy);
    v2_blob_u32(b, g_body.coyote);
    v2_blob_u32(b, g_body.buffer);
    v2_blob_bool(b, g_on_enemy);
    v2_blob_bool(b, g_on_enemy_before);
    put_int(b, g_view.camera.look);
    put_int(b, g_view.camera.left);
    put_int(b, g_view.camera.right);
    put_int(b, g_view.camera.bottom);
    v2_blob_bool(b, g_view.changed);
    v2_blob_bool(b, g_view.moving);
    v2_blob_bool(b, g_view.may_slide);
    v2_blob_bool(b, g_view.on_object);
    v2_blob_bool(b, g_view.slid);
    v2_blob_u16(b, g_view.x);
    v2_blob_u16(b, g_view.y);
    put_int(b, g_view.below);
    for (size_t i = 0; i < OBJECT_SLOT_COUNT; ++i) {
        const v2_flight *f = &g_flyers[i].flight;

        v2_blob_bool(b, f->flying);
        v2_blob_u16(b, g_flyers[i].type);
        put_int(b, f->vx);
        put_int(b, f->vy);
        put_int(b, f->fx);
        put_int(b, f->fy);
    }
}

bool v2_gameplay_load_state(v2_blob_reader *r)
{
    const unsigned version = v2_blob_get_u16(r);

    if (version != STATE_VERSION && version != STATE_NO_FLYERS) {
        return false;
    }
    g_body.airborne = v2_blob_get_bool(r);
    g_body.jumped = v2_blob_get_bool(r);
    g_body.held = v2_blob_get_bool(r);
    g_body.up = v2_blob_get_bool(r);
    g_body.skip_windup = v2_blob_get_bool(r);
    g_body.vx = get_int(r);
    g_body.vy = get_int(r);
    g_body.fx = get_int(r);
    g_body.fy = get_int(r);
    g_body.coyote = v2_blob_get_u32(r);
    g_body.buffer = v2_blob_get_u32(r);
    g_on_enemy = v2_blob_get_bool(r);
    g_on_enemy_before = v2_blob_get_bool(r);
    g_view.camera.look = get_int(r);
    g_view.camera.left = get_int(r);
    g_view.camera.right = get_int(r);
    g_view.camera.bottom = get_int(r);
    g_view.changed = v2_blob_get_bool(r);
    g_view.moving = v2_blob_get_bool(r);
    g_view.may_slide = v2_blob_get_bool(r);
    g_view.on_object = v2_blob_get_bool(r);
    g_view.slid = v2_blob_get_bool(r);
    g_view.x = v2_blob_get_u16(r);
    g_view.y = v2_blob_get_u16(r);
    g_view.below = get_int(r);
    flyers_forget();
    if (version == STATE_VERSION) {
        for (size_t i = 0; i < OBJECT_SLOT_COUNT; ++i) {
            v2_flight *f = &g_flyers[i].flight;

            f->flying = v2_blob_get_bool(r);
            g_flyers[i].type = v2_blob_get_u16(r);
            f->vx = get_int(r);
            f->vy = get_int(r);
            f->fx = get_int(r);
            f->fy = get_int(r);
        }
    }
    return !r->failed;
}

bool gameplay_enhanced(v2r_ctx *r)
{
    if (!g_enhanced || !v2r_running(r)) {
        return false;
    }
    if (o_rd16(r, V_GRAVITY) == 0) {
        if (g_body.airborne) {
            v2_jump_reset(&g_body);
        }
        return false;
    }
    return true;
}

bool gameplay_airborne(v2r_ctx *r)
{
    return g_enhanced && g_body.airborne && gameplay_enhanced(r);
}

v2_jump_body *gameplay_body(void)
{
    return &g_body;
}

bool gameplay_enemy_may_carry(void)
{
    return (g_body.airborne && g_body.vy >= 0) || g_on_enemy || g_on_enemy_before;
}

void gameplay_enemy_carries(void)
{
    g_on_enemy = true;
}

void gameplay_reset(void)
{
    v2_jump_reset(&g_body);
    g_on_enemy = false;
    g_on_enemy_before = false;
    camera_forget();
    flyers_forget();
}

bool gameplay_skips_step(v2r_ctx *r)
{
    uint32_t fields;
    uint16_t type;

    if (!g_body.skip_windup || !gameplay_enhanced(r)) {
        return false;
    }
    fields = object_fields(r);
    if (o_rd8(r, fields + F_KIND) != 0) {
        return false; /* not Yuko */
    }
    type = o_rd16(r, fields - SLOT_FIELDS + SLOT_TYPE);
    if (type < JUMP_FIRST || type > JUMP_LAST || o_rd8(r, fields + F_SPEED) != 0) {
        g_body.skip_windup = false; /* the jump moves (or was replaced): its script goes on */
        return false;
    }
    if (o_rd8(r, fields + F_ANIMATED) != 0) {
        const uint8_t frame = (uint8_t)(o_rd8(r, fields + F_FRAME) + 1u);

        o_wr8(r, fields + F_FRAME, frame >= o_rd8(r, fields + F_FRAMES) ? 0 : frame);
    }
    object_step_next(r);
    return true;
}

/*
 * The flyers. Their reads and writes of the game's variables take no time:
 * they are the program's, not the game's.
 */

static const char *const k_flight_names[] = {"none", "smooth", "swoop", "pursue"};

/* The dots of a hop along the component C of a direction, at SPEED: as the game's move makes it. */
static int hop(int16_t c, unsigned speed)
{
    const int dots = (int)(((unsigned)(c < 0 ? -c : c) * speed & 0xFFFFu) >> 2);

    return c < 0 ? -dots : dots;
}

void gameplay_enemy_moved(v2r_ctx *r, uint32_t fields)
{
    const uint32_t slot = fields - SLOT_FIELDS;
    const uint32_t index = (slot - OBJECT_SLOTS) / OBJECT_SLOT_SIZE;
    uint16_t type;
    unsigned stage;
    v2_flight_kind kind;
    v2_flight *f;
    uint8_t direction;
    unsigned speed;
    int hx = 0;
    int hy = 0;
    int moved_x = 0;
    int moved_y = 0;
    int dx;
    int dy;

    if (!g_enhanced || !v2r_running(r) || slot < OBJECT_SLOTS || index >= OBJECT_SLOT_COUNT) {
        return;
    }
    v2r_untimed_begin(r);
    type = o_rd16(r, slot + SLOT_TYPE);
    stage = o_rd16(r, V_STAGE);
    kind = v2_flight_kind_of(stage, type);
    f = &g_flyers[index].flight;
    if (kind == V2_FLIGHT_NONE) {
        v2_flight_reset(f);
        v2r_untimed_end(r);
        return;
    }
    if (g_flyers[index].type != type) {
        v2_flight_reset(f);
        g_flyers[index].type = type;
    }
    if (!f->flying) {
        V2_LOGD("flight", "slot %u: type $%02X of scene %u flies (%s)", (unsigned)index, type,
                stage, k_flight_names[kind]);
    }
    if (o_rd16(r, fields + F_MOVE_COUNT) == 0) {
        moved_x = (int16_t)(uint16_t)v2r_d(r, 0); /* the move was due: the game's hop (D0, D1) */
        moved_y = (int16_t)(uint16_t)v2r_d(r, 1);
    }
    direction = o_rd8(r, fields + F_DIRECTION);
    speed = kind == V2_FLIGHT_SWOOP ? V2_FLIGHT_SWOOP_SPEED : o_rd8(r, fields + F_SPEED);
    if (direction < 32) {
        const uint32_t step = V_DIRECTIONS + direction * 4u;

        hx = hop((int16_t)o_rd16(r, step), speed);
        hy = hop((int16_t)o_rd16(r, step + 2), speed);
    }
    v2_flight_step(f, kind, hx, hy, o_rd8(r, fields + F_MOVE_PERIOD), &dx, &dy);
    o_wr16(r, V_SCREEN_X, (uint16_t)(o_rd16(r, V_SCREEN_X) + dx - moved_x));
    o_wr16(r, V_SCREEN_Y, (uint16_t)(o_rd16(r, V_SCREEN_Y) + dy - moved_y));
    v2r_untimed_end(r);
}

void gameplay_object_spawned(uint32_t slot)
{
    const uint32_t index = (slot - OBJECT_SLOTS) / OBJECT_SLOT_SIZE;

    if (slot >= OBJECT_SLOTS && index < OBJECT_SLOT_COUNT) {
        v2_flight_reset(&g_flyers[index].flight);
        g_flyers[index].type = 0;
    }
}

/*
 * The camera. Its own reads and writes of the game's variables take no time:
 * they are the program's, not the game's.
 */

/* True in the scenes that scroll on their own (or did, to their end): the game's margins. */
static bool scrolls_on_its_own(v2r_ctx *r)
{
    return o_rd16(r, V_AUTO_SCROLL) != 0 || o_rd16(r, V_AUTO_ENDED) != 0;
}

bool gameplay_act_frame(v2r_ctx *r)
{
    bool slid;

    if (!v2r_running(r)) {
        return false; /* compared: the game as it is */
    }
    g_on_enemy_before = g_on_enemy;
    g_on_enemy = false;
    if (!g_view.changed) {
        g_view.slid = false;
        return false;
    }
    v2r_untimed_begin(r);
    if (!gameplay_enhanced(r) || scrolls_on_its_own(r)) {
        o_wr16(r, V_SCROLL_LEFT, V2_CAMERA_LEFT);
        o_wr16(r, V_SCROLL_RIGHT, V2_CAMERA_RIGHT);
        o_wr16(r, V_SCROLL_BOTTOM, V2_CAMERA_BOTTOM);
        v2r_untimed_end(r);
        V2_LOGD("camera", "the game's margins back");
        camera_forget();
        return false;
    }
    v2r_untimed_end(r);
    slid = g_view.slid;
    g_view.slid = false;
    return slid;
}

void gameplay_move_begin(v2r_ctx *r)
{
    v2r_untimed_begin(r);
    g_view.moving = !scrolls_on_its_own(r);
    if (g_view.moving) {
        /*
         * Standing on a solid object, the frame of the act ends with a second
         * one, whose push of the object replaces the push of her move before
         * it: that move does not slide the margins (the slide would be lost).
         */
        const bool on_object = o_rd16(r, V_SIDES) != 0 || o_rd16(r, V_SIDES + 2) != 0;

        g_view.may_slide = on_object || !g_view.on_object;
        g_view.on_object = on_object;
        g_view.x = o_rd16(r, V_YUKO_X);
        g_view.y = o_rd16(r, V_YUKO_Y);
        if (!g_body.airborne) {
            g_view.below = 0;
        }
    }
    v2r_untimed_end(r);
}

void gameplay_move_end(void)
{
    g_view.moving = false;
}

void gameplay_before_push(v2r_ctx *r)
{
    v2_camera *c = &g_view.camera;
    v2_camera before;
    int dx;
    int dy;
    bool falling;
    const char *look;

    if (!g_view.moving) {
        return;
    }
    g_view.moving = false; /* one push a move */
    v2r_untimed_begin(r);
    dx = (int16_t)(uint16_t)(o_rd16(r, V_YUKO_X) - g_view.x);
    dy = (int16_t)(uint16_t)(o_rd16(r, V_YUKO_Y) - g_view.y);
    if (g_body.airborne) {
        g_view.below += dy;
    }
    falling = g_body.airborne && dy > 0 && g_view.below > V2_CAMERA_FALL_DEPTH;
    c->left = (int16_t)o_rd16(r, V_SCROLL_LEFT);
    c->right = (int16_t)o_rd16(r, V_SCROLL_RIGHT);
    c->bottom = (int16_t)o_rd16(r, V_SCROLL_BOTTOM);
    before = *c;
    g_view.slid |= v2_camera_move(c, dx, dy, falling, g_view.may_slide);
    if (c->left != before.left || c->right != before.right || c->bottom != before.bottom) {
        o_wr16(r, V_SCROLL_LEFT, (uint16_t)c->left);
        o_wr16(r, V_SCROLL_RIGHT, (uint16_t)c->right);
        o_wr16(r, V_SCROLL_BOTTOM, (uint16_t)c->bottom);
        g_view.changed = true;
        look = c->look < 0 ? "left" : "right";
        V2_LOGD("camera", "margins %d, %d, %d (moved %+d, %+d, looks %s%s)", c->left, c->right,
                c->bottom, dx, dy, c->look == 0 ? "ahead" : look, falling ? ", falling" : "");
    }
    v2r_untimed_end(r);
}
