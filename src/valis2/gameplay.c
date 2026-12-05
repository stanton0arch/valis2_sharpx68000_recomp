/*
 * The program's choice of gameplay, Yuko's body in the air, the camera's
 * state, the flyers', how the enemies come into sight and the pace
 * (gameplay.h).
 */
#include "valis2/gameplay.h"

#include <string.h>

#include "base/log.h"
#include "valis2/appear.h"
#include "valis2/flight.h"
#include "valis2/yuko.h"

enum {
    JUMP_FIRST = 5, /* the jumps' actions: 5, 6 on the spot, 7, 8 ahead */
    JUMP_LAST = 8,
    YUKO_SCRIPTS = 0x0ACAD6 + 0x200, /* the bank of types 1-$1E: offsets (low byte first), scripts */
    JUMP_STEPS = 64,                 /* steps of its script read at most (the game's have 50) */
    JUMP_STEP_SIZE = 16,
    DIRECTION_WORDS = 64 /* the game's 32 steps of direction (V_DIRECTIONS) */
};

static bool g_enhanced;
static v2_jump_body g_body;
static int g_jump_height_told; /* the height of the game's jump last told in the log (0: none) */
static bool g_on_enemy;        /* an enemy carried Yuko in this frame of the act */
static bool g_on_enemy_before; /* in the frame before */

/* The objects, one a slot: a flyer's flight, how an enemy came into sight (appear.h). */
typedef struct slot_state {
    v2_flight flight;
    uint16_t type; /* the type of the object it is the flight of */
    bool from_map; /* spawned from the map of the scene */
    bool acted;    /* it had a frame: its place at the last one known */
    bool shown;    /* it has come into sight */
    bool hidden;   /* kept out of sight past the game's limits: neither drawn nor tested */
    int16_t x;     /* its place on the screen at its last frame */
    int16_t y;
    uint8_t fade; /* the frame of its fade in, 0 without one */
} slot_state;

static slot_state g_slots[OBJECT_SLOT_COUNT];
static bool g_map_spawning;     /* the objects spawned now come from the map */
static v2_sprite_alpha g_alpha; /* the opacity of the sprites of the enemies fading in */
static unsigned g_full_pace;    /* the boss's scene last told to be made at full pace, 0 none */

static void slot_forget(slot_state *s)
{
    v2_flight_reset(&s->flight);
    s->type = 0;
    s->from_map = false;
    s->acted = false;
    s->shown = false;
    s->hidden = false;
    s->x = 0;
    s->y = 0;
    s->fade = 0;
}

static void slots_forget(void)
{
    for (size_t i = 0; i < OBJECT_SLOT_COUNT; ++i) {
        slot_forget(&g_slots[i]);
    }
    memset(&g_alpha, 0, sizeof g_alpha);
    memset(g_alpha.alpha, V2_SPRITE_OPAQUE, sizeof g_alpha.alpha);
}

/* The slot (0 to 62) of the object whose fields are at FIELDS, OBJECT_SLOT_COUNT if none. */
static uint32_t slot_of(uint32_t fields)
{
    const uint32_t slot = fields - SLOT_FIELDS;

    if (fields < SLOT_FIELDS || slot < OBJECT_SLOTS) {
        return OBJECT_SLOT_COUNT;
    }
    return (slot - OBJECT_SLOTS) / OBJECT_SLOT_SIZE < OBJECT_SLOT_COUNT
               ? (slot - OBJECT_SLOTS) / OBJECT_SLOT_SIZE
               : OBJECT_SLOT_COUNT;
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
    g_jump_height_told = 0;
    g_on_enemy = false;
    g_on_enemy_before = false;
    g_view.camera.look = 0; /* (margins changed are put back by the act's next frame) */
    g_view.moving = false;
    g_full_pace = 0;
    slots_forget();
}

bool v2_gameplay_enhanced(void)
{
    return g_enhanced;
}

const v2_sprite_alpha *v2_gameplay_sprite_alpha(void)
{
    return &g_alpha;
}

enum {
    STATE_VERSION = 4,   /* the shape of the jump added */
    STATE_NO_SHAPE = 3,  /* still read: a jump under way goes on as a low one */
    STATE_NO_ENTRY = 2,  /* still read: the flyers are taken as in sight, the enemies as come */
    STATE_NO_FLYERS = 1  /* still read: the flyers start again */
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
    v2_blob_u16(b, (uint16_t)g_body.shape);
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
        const slot_state *s = &g_slots[i];
        const v2_flight *f = &s->flight;

        v2_blob_bool(b, f->flying);
        v2_blob_u16(b, s->type);
        put_int(b, f->vx);
        put_int(b, f->vy);
        put_int(b, f->fx);
        put_int(b, f->fy);
        v2_blob_bool(b, f->seen);
        v2_blob_u16(b, (uint16_t)f->entry);
        v2_blob_bool(b, s->from_map);
        v2_blob_bool(b, s->acted);
        v2_blob_bool(b, s->shown);
        v2_blob_bool(b, s->hidden);
        v2_blob_u16(b, (uint16_t)s->x);
        v2_blob_u16(b, (uint16_t)s->y);
        v2_blob_u16(b, s->fade);
    }
}

bool v2_gameplay_load_state(v2_blob_reader *r)
{
    const unsigned version = v2_blob_get_u16(r);

    if (version != STATE_VERSION && version != STATE_NO_SHAPE && version != STATE_NO_ENTRY &&
        version != STATE_NO_FLYERS) {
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
    g_body.shape = V2_JUMP_LOW;
    if (version == STATE_VERSION) {
        g_body.shape = v2_blob_get_u16(r) == V2_JUMP_HIGH ? V2_JUMP_HIGH : V2_JUMP_LOW;
    }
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
    slots_forget();
    if (version == STATE_NO_FLYERS) {
        return !r->failed;
    }
    for (size_t i = 0; i < OBJECT_SLOT_COUNT; ++i) {
        slot_state *s = &g_slots[i];
        v2_flight *f = &s->flight;

        f->flying = v2_blob_get_bool(r);
        s->type = v2_blob_get_u16(r);
        f->vx = get_int(r);
        f->vy = get_int(r);
        f->fx = get_int(r);
        f->fy = get_int(r);
        if (version == STATE_NO_ENTRY) {
            /* Taken as come into sight already: no entry, no fade, the game's limits. */
            f->seen = f->flying;
            f->entry = V2_FLIGHT_ENTRY_FRAMES;
            s->shown = true;
            continue;
        }
        f->seen = v2_blob_get_bool(r);
        f->entry = v2_blob_get_u16(r);
        s->from_map = v2_blob_get_bool(r);
        s->acted = v2_blob_get_bool(r);
        s->shown = v2_blob_get_bool(r);
        s->hidden = v2_blob_get_bool(r);
        s->x = (int16_t)v2_blob_get_u16(r);
        s->y = (int16_t)v2_blob_get_u16(r);
        s->fade = (uint8_t)v2_blob_get_u16(r);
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

/*
 * The height of the game's jump held now: its script for the jump on the
 * spot. Its reads take no time: they are the program's, not the game's.
 */
static int game_jump_height(v2r_ctx *r)
{
    uint8_t steps[JUMP_STEPS * JUMP_STEP_SIZE];
    int16_t directions[DIRECTION_WORDS];
    uint16_t offset;
    uint32_t script;

    v2r_untimed_begin(r);
    offset = o_rd16(r, YUKO_SCRIPTS + 2u * (JUMP_FIRST - 1u));
    offset = (uint16_t)(offset << 8 | offset >> 8);
    script = plus_word(YUKO_SCRIPTS, offset);
    for (size_t i = 0; i < sizeof steps; ++i) {
        steps[i] = o_rd8(r, (script + (uint32_t)i) & 0xFFFFFFu);
    }
    for (size_t i = 0; i < DIRECTION_WORDS; ++i) {
        directions[i] = (int16_t)o_rd16(r, V_DIRECTIONS + 2u * (uint32_t)i);
    }
    v2r_untimed_end(r);
    return v2_jump_script_height(steps, JUMP_STEPS, directions);
}

void gameplay_jump_start(v2r_ctx *r)
{
    const int height = game_jump_height(r);
    const v2_jump_shape shape = v2_jump_shape_for(height);

    if (height != g_jump_height_told) {
        g_jump_height_told = height;
        V2_LOGI("gameplay", "the game's jump held rises %d dots: the enhanced jumps %s", height,
                shape == V2_JUMP_HIGH ? "rise 128 dots, 4 dots a frame sideways"
                                      : "rise 76 dots, 2.25 dots a frame sideways");
    }
    v2_jump_start(&g_body, g_body.vx, shape);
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
    g_full_pace = 0;
    camera_forget();
    slots_forget();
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

static const char *const k_flight_names[] = {"none", "smooth", "swoop", "pursue", "dart"};

/* The dots of a hop along the component C of a direction, at SPEED: as the game's move makes it. */
static int hop(int16_t c, unsigned speed)
{
    const int dots = (int)(((unsigned)(c < 0 ? -c : c) * speed & 0xFFFFu) >> 2);

    return c < 0 ? -dots : dots;
}

/* The block of the enemy (fields at FIELDS) at X, Y on the screen. */
static v2_appear_box enemy_box(v2r_ctx *r, uint32_t fields, int x, int y)
{
    v2_appear_box b;

    b.x = x;
    b.y = y;
    b.width = o_rd8(r, fields + F_WIDTH) * 16;
    b.height = o_rd8(r, fields + F_HEIGHT) * 16;
    return b;
}

/* The block of the enemy at its place of the frame (V_SCREEN_X, V_SCREEN_Y). */
static v2_appear_box enemy_box_now(v2r_ctx *r, uint32_t fields)
{
    return enemy_box(r, fields, (int16_t)o_rd16(r, V_SCREEN_X), (int16_t)o_rd16(r, V_SCREEN_Y));
}

void gameplay_enemy_moved(v2r_ctx *r, uint32_t fields)
{
    const uint32_t index = slot_of(fields);
    const uint32_t slot = fields - SLOT_FIELDS;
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
    v2_appear_box before;

    if (!g_enhanced || !v2r_running(r) || index >= OBJECT_SLOT_COUNT) {
        return;
    }
    v2r_untimed_begin(r);
    type = o_rd16(r, slot + SLOT_TYPE);
    stage = o_rd16(r, V_STAGE);
    kind = v2_flight_kind_of(stage, type);
    f = &g_slots[index].flight;
    if (kind == V2_FLIGHT_NONE) {
        v2_flight_reset(f);
        v2r_untimed_end(r);
        return;
    }
    if (g_slots[index].type != type) {
        v2_flight_reset(f);
        g_slots[index].type = type;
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
    /* In sight as the frame starts: its place with the scroll, before its own move. */
    before = enemy_box(r, fields, (int16_t)o_rd16(r, V_SCREEN_X) - moved_x,
                       (int16_t)o_rd16(r, V_SCREEN_Y) - moved_y);
    if (v2_appear_in_sight(&before) && !f->seen) {
        V2_LOGD("flight", "slot %u: type $%02X comes into sight at %d, %d: its entry", (unsigned)index,
                type, before.x, before.y);
    }
    v2_flight_step(f, kind, hx, hy, o_rd8(r, fields + F_MOVE_PERIOD),
                   v2_appear_in_sight(&before), &dx, &dy);
    o_wr16(r, V_SCREEN_X, (uint16_t)(o_rd16(r, V_SCREEN_X) + dx - moved_x));
    o_wr16(r, V_SCREEN_Y, (uint16_t)(o_rd16(r, V_SCREEN_Y) + dy - moved_y));
    v2r_untimed_end(r);
}

void gameplay_object_spawned(uint32_t slot)
{
    const uint32_t index = slot_of(slot + SLOT_FIELDS);

    if (index < OBJECT_SLOT_COUNT) {
        slot_forget(&g_slots[index]);
        g_slots[index].from_map = g_map_spawning;
    }
}

void gameplay_map_spawn(bool on)
{
    g_map_spawning = on;
}

/*
 * How the enemies come into sight (appear.h). Their reads and writes of the
 * game's variables take no time.
 */

bool gameplay_appear(v2r_ctx *r)
{
    unsigned stage;

    if (!g_enhanced || !v2r_running(r)) {
        return false;
    }
    v2r_untimed_begin(r);
    stage = o_rd16(r, V_STAGE);
    v2r_untimed_end(r);
    return !v2_appear_boss_scene(stage);
}

/* The pace. The reads of the game's variables take no time. */

bool gameplay_full_pace(v2r_ctx *r)
{
    unsigned stage;

    if (!g_enhanced || !v2r_running(r)) {
        return false;
    }
    v2r_untimed_begin(r);
    stage = o_rd16(r, V_STAGE);
    v2r_untimed_end(r);
    if (!v2_appear_boss_scene(stage)) {
        return false;
    }
    if (stage != g_full_pace) {
        g_full_pace = stage;
        V2_LOGI("gameplay", "scene %u, a boss's: its frames made at full pace", stage);
    }
    return true;
}

bool gameplay_quick_gauge(v2r_ctx *r)
{
    return g_enhanced && v2r_running(r);
}

static bool scrolls_on_its_own(v2r_ctx *r);

bool gameplay_looks_beyond(v2r_ctx *r)
{
    bool own;

    if (!gameplay_appear(r)) {
        return false;
    }
    v2r_untimed_begin(r);
    own = scrolls_on_its_own(r);
    v2r_untimed_end(r);
    return !own;
}

bool gameplay_enemy_kept(v2r_ctx *r, uint32_t fields)
{
    const uint32_t index = slot_of(fields);
    v2_appear_box b;
    bool kept;

    if (index >= OBJECT_SLOT_COUNT || !g_slots[index].from_map || !gameplay_appear(r)) {
        return false;
    }
    v2r_untimed_begin(r);
    b = enemy_box_now(r, fields);
    kept = v2_appear_kept(&b);
    if (kept) {
        o_wr16(r, V_OFF_SCREEN, 0);
    }
    v2r_untimed_end(r);
    return kept;
}

void gameplay_enemy_placed(v2r_ctx *r, uint32_t fields)
{
    const uint32_t index = slot_of(fields);
    slot_state *s;
    v2_appear_box b;
    bool stays;
    bool in_sight;
    uint16_t type;

    if (index >= OBJECT_SLOT_COUNT) {
        return;
    }
    s = &g_slots[index];
    if (!gameplay_appear(r)) {
        s->acted = false;
        s->hidden = false;
        s->fade = 0;
        return;
    }
    v2r_untimed_begin(r);
    b = enemy_box_now(r, fields);
    stays = o_rd8(r, fields + F_STAYS) != 0;
    type = o_rd16(r, fields - SLOT_FIELDS + SLOT_TYPE);
    v2r_untimed_end(r);
    in_sight = v2_appear_in_sight(&b);
    s->hidden = s->from_map && !stays && !in_sight && v2_appear_past_game(&b);
    if (in_sight && !s->shown) {
        s->shown = true;
        if (s->from_map && !stays &&
            v2_appear_pops(&b, s->acted ? b.x - s->x : 0, s->acted ? b.y - s->y : 0)) {
            s->fade = 1;
            V2_LOGD("appear", "slot %u: type $%02X shows at %d, %d (%dx%d) as it comes: it fades in",
                    (unsigned)index, type, b.x, b.y, b.width, b.height);
        }
    }
    s->x = (int16_t)b.x;
    s->y = (int16_t)b.y;
    s->acted = true;
}

bool gameplay_enemy_hidden(uint32_t fields)
{
    const uint32_t index = slot_of(fields);

    return index < OBJECT_SLOT_COUNT && g_slots[index].hidden;
}

void gameplay_enemy_drawn(v2r_ctx *r, uint32_t fields)
{
    const uint32_t index = slot_of(fields);
    slot_state *s;
    uint8_t alpha;
    unsigned width;
    unsigned height;
    unsigned end;
    unsigned first;
    uint16_t x;
    uint16_t y;
    uint16_t colour;
    uint32_t list;

    if (index >= OBJECT_SLOT_COUNT || !gameplay_appear(r)) {
        return; /* (no fade: the sprites' opacity was all put back as the scene started) */
    }
    s = &g_slots[index];
    alpha = v2_appear_alpha(s->fade);
    v2r_untimed_begin(r);
    width = o_rd16(r, V_BLOCK_WIDTH);
    height = o_rd16(r, V_BLOCK_HEIGHT);
    end = o_rd16(r, V_SPRITE_FIRST);
    if (width == 0 || height == 0 || width * height > end) {
        v2r_untimed_end(r);
        return;
    }
    first = end - width * height;
    /* The sprites' words as the block was drawn (object_draw_block). */
    x = o_rd16(r, V_SCREEN_X);
    y = o_rd16(r, V_SCREEN_Y);
    colour = (uint16_t)(o_rd16(r, V_SPRITE_COLOUR) | o_rd16(r, V_SPRITE_PALETTE));
    list = o_rd32(r, V_PATTERN_LIST);
    for (unsigned n = 0; n < width * height && first + n < V2_SPRITE_ALPHA_COUNT; ++n) {
        const unsigned sprite = first + n;

        g_alpha.alpha[sprite] = alpha;
        if (alpha != V2_SPRITE_OPAQUE) {
            g_alpha.words[sprite][0] = (uint16_t)(x + 16u * (n % width));
            g_alpha.words[sprite][1] = (uint16_t)(y + 16u * (n / width));
            g_alpha.words[sprite][2] = (uint16_t)(colour | o_rd8(r, list + n));
        }
    }
    v2r_untimed_end(r);
    if (s->fade != 0 && ++s->fade >= V2_APPEAR_FADE_FRAMES) {
        s->fade = 0;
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
