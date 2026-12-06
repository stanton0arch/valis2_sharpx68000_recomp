/*
 * The action of an object for a frame (objects.h), taken by the steps of
 * kind 1: the step's duration counted, then what the object's kind does.
 *
 *  - One of Yuko's shots moves (along Yuko's facing for the directions
 *    $28-$2A), keeps its entry of the table of shots up to date (the
 *    enemies' tests read it), ends when its strength is spent or off the
 *    screen, and is drawn.
 *  - An enemy moves (unless the act holds the enemies), ends off the
 *    screen (leaving its remains if it has them), is drawn, is tested
 *    against Yuko, her shots and as ground under her feet, and dies when its
 *    health is spent (its remains spawned after it), its health shown on
 *    the status bar if it is there.
 *  - An item follows the scroll, takes its patterns of the frame, is drawn
 *    and tested against Yuko.
 *  - Yuko acts on her own (yuko.h).
 */
#include "valis2/gameplay.h"
#include "valis2/objects.h"
#include "valis2/scenery.h"

enum {
    V_SHOTS_HELD = 0x098F02, /* word: set: the shots do not act */
    V_SHOT_SPENT = 0x098F00,
    V_SCROLLING_SHOTS = 0x098F04, /* words by weapon: its shots follow the scroll */
    V_HOLD_FAR = 0x098078,        /* words: set: the enemies of the second screen end */
    V_HOLD_ENEMIES = 0x098076,
    V_PAUSE = 0x098EDA, /* word: set by touching an object of flag B8 */
    V_HIT_BY_SHOT = 0x098F64,
    V_HIT_BY_YUKO = 0x0A06C4,
    V_SHOW_HEALTH = 0x097DB6,
    V_STATUS_HEALTH = 0x0976EA,
    V_STATUS_MAX = 0x0976EC,
    SHOT_PATTERNS = 0x0A04C4, /* the pattern numbers of the block drawn */
    ENEMY_PATTERNS = 0x0A05C4,
    ITEM_PATTERN = 0x17,    /* the pattern an item's frame is copied to */
    ITEM_SOURCE = 0xE5A040, /* text VRAM: the items' patterns */
    ENEMY_MAP = 0xE15200,   /* text VRAM: a byte per object number of the act */
    SHOT_COUNT = 200,
    HIT_PALETTE = 13,
    STATUS_HEALTH = 0x088DC8, /* translated: the object's health on the status bar */
    WAIT_DISPLAY = 0x08C2D4,  /* the frame waited for: the display, then the blank */
    WAIT_BLANK = 0x08C2E0
};

/* The fields of an object of kind 4 or more noted (fields at A0). */
static void object_note_other_kind(v2r_ctx *r)
{
    o_wr32(r, V_OTHER_KIND, v2r_a(r, 0));
}

/* The number of the object removed from the list of the objects met. */
static void object_forget_number(v2r_ctx *r, uint32_t fields)
{
    uint32_t at = V_NUMBERS;
    uint16_t count = 0x1F3;
    uint16_t number;

    o_wr16(r, V_NUMBER, o_rd16(r, fields + F_NUMBER));
    number = o_rd16(r, V_NUMBER);
    v2r_set_d16(r, 1, number);
    for (;;) {
        const uint16_t entry = o_rd16(r, at);

        at += 2;
        if (entry == number || count-- == 0) {
            break;
        }
    }
    if (count != 0xFFFF) {
        o_wr16(r, at - 2, 0);
    }
    v2r_set_a(r, 0, at);
    v2r_set_d16(r, 0, count);
}

/* The object's remains (type F_REMAINS) spawned where it is, if it leaves them (flag A8). */
static void object_leave_remains(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    uint8_t type;

    v2r_set_a(r, 0, fields);
    if (o_rd8(r, fields + F_FLAG_A8) == 0) {
        return;
    }
    type = o_rd8(r, fields + F_REMAINS);
    v2r_set_d(r, 0, type);
    o_wr16(r, V_SPAWN_TYPE, type);
    o_wr16(r, V_SPAWN_X, o_rd16(r, fields + F_X));
    o_wr16(r, V_SPAWN_Y, o_rd16(r, fields + F_Y));
    o_wr8(r, V_SPAWN_DIRECTION, o_rd8(r, fields + F_DIRECTION));
    o_wr16(r, V_SPAWN_NUMBER, 0xFFFF);
    object_spawn(r);
}

/*
 * An enemy hurt: it dies when its health is negative or 256 or more (its
 * number cleared from the map of the act, its remains spawned after it, it
 * flashes unless flagged B4 or A8); else its health is shown if asked for.
 */
static void enemy_hurt(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    const uint16_t health = o_rd16(r, fields + F_HEALTH);
    uint16_t number;
    uint8_t remains;

    v2r_set_a(r, 0, fields);
    if ((int16_t)health >= 0 && (health & 0xFF00u) == 0) {
        uint8_t maximum;

        v2r_set_d16(r, 0, 0);
        if (o_rd16(r, V_SHOW_HEALTH) == 0 && o_rd8(r, fields + F_ON_STATUS_BAR) == 0) {
            return;
        }
        maximum = o_rd8(r, fields + F_HEALTH_MAX);
        v2r_set_d(r, 0, maximum);
        o_wr16(r, V_STATUS_MAX, maximum);
        o_wr16(r, V_STATUS_HEALTH, o_rd16(r, fields + F_HEALTH));
        v2r_call(r, STATUS_HEALTH);
        return;
    }
    v2r_set_d16(r, 0, (int16_t)health < 0 ? health : (uint16_t)(health & 0xFF00u));
    object_ends(r);
    o_wr16(r, V_SPRITE_PRIORITY, 0);
    number = o_rd16(r, fields + F_NUMBER);
    v2r_set_d16(r, 0, number);
    if (number != 0xFFFF) {
        v2r_set_a(r, 1, ENEMY_MAP);
        o_wr8(r, plus_word(ENEMY_MAP, number), 0);
    }
    remains = o_rd8(r, fields + F_REMAINS);
    v2r_set_d(r, 0, remains);
    if (remains == 0) {
        return;
    }
    o_wr16(r, V_SPAWN_TYPE, remains);
    o_wr16(r, V_SPAWN_X, o_rd16(r, fields + F_X));
    o_wr16(r, V_SPAWN_Y, o_rd16(r, fields + F_Y));
    o_wr8(r, V_SPAWN_DIRECTION, o_rd8(r, fields + F_DIRECTION));
    o_wr16(r, V_SPAWN_NUMBER, 0xFFFF);
    o_wr8(r, fields + F_LISTED, 0);
    o_wr8(r, fields + F_DYING, 0xFF);
    if (o_rd8(r, fields + F_FLAG_B4) == 0 && o_rd8(r, fields + F_FLAG_A8) == 0) {
        o_wr8(r, fields + F_HIT, 0xFF);
    }
    v2r_set_a(r, 0, fields - SLOT_FIELDS);
    o_wr32(r, V_SPAWN_PARENT, fields - SLOT_FIELDS);
    object_spawn_after(r);
}

/*
 * The block's size and the frame to draw (the animation advanced, when it
 * is due, for the next frame): the size W x H in D0 and V_SPRITE_COUNT,
 * the frame in D1. A2 and D3 as the routines leave them.
 */
static void block_size_and_frame(v2r_ctx *r, uint32_t fields, bool advance)
{
    const uint8_t width = o_rd8(r, fields + F_WIDTH);
    const uint8_t height = o_rd8(r, fields + F_HEIGHT);
    const uint32_t size = (uint32_t)width * height;
    const uint8_t frame = o_rd8(r, fields + F_FRAME);

    o_wr16(r, V_BLOCK_WIDTH, width);
    o_wr16(r, V_BLOCK_HEIGHT, height);
    o_wr16(r, V_SPRITE_COUNT, (uint16_t)size);
    v2r_set_d(r, 0, size);
    v2r_set_d(r, 1, frame);
    v2r_set_a(r, 0, fields);
    v2r_set_a(r, 1, fields + F_FRAME);
    if (advance) {
        const uint8_t period = o_rd8(r, fields + F_ANIM_PERIOD);
        const uint16_t count = (uint16_t)(o_rd16(r, fields + F_ANIM_COUNT) + 1u);

        v2r_set_d(r, 2, period);
        o_wr16(r, fields + F_ANIM_COUNT, count);
        if (period <= count) {
            const uint8_t next = (uint8_t)(o_rd8(r, fields + F_FRAME) + 1u);

            o_wr16(r, fields + F_ANIM_COUNT, 0);
            o_wr8(r, fields + F_FRAME, next);
            v2r_set_a(r, 2, fields + F_FRAMES);
            v2r_set_d8(r, 3, next);
            if (next >= o_rd8(r, fields + F_FRAMES)) {
                o_wr8(r, fields + F_FRAME, 0);
            }
        }
    }
}

/*
 * The sprites of the block taken (from V_SPRITE_NEXT, the first in
 * V_SPRITE_FIRST), and their colour bits set; false when they would not fit
 * in the 128 sprites. D0 as the routines leave it.
 */
static bool block_sprites(v2r_ctx *r, uint32_t fields, uint32_t d0)
{
    const uint16_t next = o_rd16(r, V_SPRITE_NEXT);
    const uint16_t end = (uint16_t)(next + o_rd16(r, V_SPRITE_COUNT));
    uint16_t offset;

    v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | end);
    if (end >= 0x80) {
        return false;
    }
    o_wr16(r, V_SPRITE_FIRST, next);
    o_wr16(r, V_SPRITE_NEXT, end);
    offset = (uint16_t)(o_rd8(r, fields + F_COLOUR) * 2u);
    v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | offset);
    o_wr16(r, V_SPRITE_COLOUR, o_rd16(r, plus_word(V_COLOURS, offset)));
    return true;
}

/* A shot drawn: its frame's patterns from $18 on. */
static void shot_draw(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    uint32_t d0;
    uint16_t count;
    uint32_t from;
    uint32_t to = SHOT_PATTERNS;

    block_size_and_frame(r, fields, o_rd8(r, fields + F_ANIMATED) != 0);
    count = (uint16_t)v2r_d(r, 0);
    v2r_set_d16(r, 2, count);
    d0 = (uint32_t)count * (uint16_t)v2r_d(r, 1);
    from = (fields + F_PATTERNS + d0) & 0xFFFFFFu;
    count = (uint16_t)(count - 1u);
    do {
        const uint8_t pattern = (uint8_t)(o_rd8(r, from++) + 0x18u);

        d0 = (d0 & 0xFFFFFF00u) | pattern;
        o_wr8(r, to++, pattern);
    } while (count-- != 0);
    v2r_set_d16(r, 2, 0xFFFF);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
    if (!block_sprites(r, fields, d0)) {
        return;
    }
    v2r_set_a(r, 0, fields + F_PALETTE);
    v2r_set_d16(r, 0, (uint16_t)(o_rd8(r, fields + F_PALETTE) << 8));
    o_wr16(r, V_SPRITE_PALETTE, (uint16_t)v2r_d(r, 0));
    o_wr32(r, V_PATTERN_LIST, SHOT_PATTERNS);
    object_draw_block(r);
}

/* A shot moved: along Yuko's facing for the directions $28-$2A (made one of 32). */
static void shot_move(v2r_ctx *r)
{
    static const uint8_t k_facing[3][2] = {{0x18, 0x08}, {0x1C, 0x04}, {0x14, 0x0C}};
    const uint32_t fields = object_fields(r);
    uint8_t direction;
    uint16_t weapon;

    v2r_set_a(r, 0, fields);
    object_screen_position(r, fields);
    direction = o_rd8(r, fields + F_DIRECTION);
    v2r_set_d(r, 0, direction);
    if (direction >= 0x28) {
        uint8_t k = (uint8_t)(direction - 0x28u);
        unsigned which = 0;
        uint16_t left;

        if (k != 0) {
            k = (uint8_t)(k - 1u);
            which = 1;
            if (k != 0) {
                k = (uint8_t)(k - 1u);
                which = k == 0 ? 2 : 0;
            }
        }
        v2r_set_d8(r, 0, k);
        left = (uint16_t)(o_rd16(r, V_YUKO_FACING) - 1u);
        v2r_set_d16(r, 1, left);
        o_wr8(r, fields + F_DIRECTION, k_facing[which][left == 0 ? 1 : 0]);
    }
    weapon = (uint16_t)((uint16_t)(o_rd16(r, V_WEAPON) - 1u) * 2u);
    v2r_set_d16(r, 0, weapon);
    v2r_set_a(r, 0, V_SCROLLING_SHOTS);
    if (o_rd16(r, plus_word(V_SCROLLING_SHOTS, weapon)) != 0) {
        object_follow_scroll(r);
    }
    object_move(r);
    v2r_set_a(r, 0, fields);
    object_store_position(r, fields);
}

/* The shot's entry of the table of shots moved with it; V_SHOT_SPENT when its strength is spent. */
static void shot_update(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    const uint16_t number = o_rd16(r, fields + F_SHOT);
    uint32_t at = V_SHOTS - 8;
    uint16_t count = SHOT_COUNT - 1;
    uint16_t strength;

    o_wr16(r, V_SHOT_SPENT, 0);
    v2r_set_a(r, 0, fields);
    v2r_set_d16(r, 1, number);
    for (;;) {
        at += 8;
        if (o_rd16(r, at) == number || count-- == 0) {
            break;
        }
    }
    v2r_set_a(r, 1, at);
    v2r_set_d16(r, 0, count);
    if (count == 0xFFFF) {
        return;
    }
    o_wr16(r, at + 2, o_rd16(r, fields + F_X));
    o_wr16(r, at + 4, o_rd16(r, fields + F_Y));
    v2r_set_a(r, 1, at + 6);
    strength = o_rd16(r, at + 6);
    if ((int16_t)strength <= 0) {
        o_wr16(r, V_SHOT_SPENT, 0xFF);
    }
}

/* One of Yuko's shots for a frame. */
static void shot_act(v2r_ctx *r)
{
    if (o_rd16(r, V_SHOTS_HELD) == 0) {
        shot_move(r);
        shot_update(r);
        if (o_rd16(r, V_SHOT_SPENT) == 0) {
            object_test_off_screen(r);
            if (o_rd16(r, V_OFF_SCREEN) == 0) {
                o_wr16(r, V_SPRITE_PRIORITY, 1);
                shot_draw(r);
                return;
            }
        }
    }
    {
        const uint32_t fields = object_fields(r);

        v2r_set_a(r, 0, fields);
        o_wr16(r, V_SHOT_TO_FREE, o_rd16(r, fields + F_SHOT));
        object_free_shot(r);
        object_ends(r);
        o_wr16(r, V_SPRITE_PRIORITY, 0);
    }
    shot_draw(r);
}

/* True when the act holds an enemy (it neither moves nor animates). */
static bool enemy_held(v2r_ctx *r, uint32_t fields)
{
    return o_rd16(r, V_HOLD_ENEMIES) != 0 && o_rd8(r, fields + F_HIT) == 0 &&
           o_rd8(r, fields + F_FLAG_B8) == 0 && o_rd8(r, fields + F_FLAG_A8) == 0 &&
           o_rd8(r, fields + F_FLAG_B4) == 0;
}

/* The frame waited for, six times (A0 on the fields): the pause of touching an object of flag B8.
 */
static void pause_six_frames(v2r_ctx *r)
{
    const uint32_t d0 = v2r_d(r, 0);

    for (unsigned i = 0; i < 6; ++i) {
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (5u - i));
        v2r_call(r, WAIT_DISPLAY);
        v2r_call(r, WAIT_BLANK);
    }
    v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | 0xFFFFu);
}

/*
 * An enemy drawn, then tested: against Yuko (unless dying), her shots and
 * as ground under her feet, as its flags say; hurt when hit (drawn in
 * palette 15), else in its palette (13 while it flashes).
 */
static void enemy_draw(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    const bool animated = o_rd8(r, fields + F_ANIMATED) != 0;
    uint32_t d0;
    uint16_t count;
    uint32_t from;
    uint32_t to = ENEMY_PATTERNS;
    enum { TEST_YUKO, TEST_SHOTS, TEST_GROUND, CHECK, COLOUR } next = TEST_YUKO;

    block_size_and_frame(r, fields, animated && !enemy_held(r, fields));
    if (gameplay_enemy_hidden(fields)) {
        return; /* enhanced: kept out of sight past the screen */
    }
    count = (uint16_t)v2r_d(r, 0);
    v2r_set_d16(r, 2, count);
    d0 = (uint32_t)count * (uint16_t)v2r_d(r, 1);
    from = (fields + F_PATTERNS + d0) & 0xFFFFFFu;
    v2r_set_d16(r, 1, 0x24);
    count = (uint16_t)(count - 1u);
    do {
        uint8_t pattern = (uint8_t)(o_rd8(r, from++) + 0x24u);

        if (pattern >= 0xC0) {
            pattern = (uint8_t)(pattern - 0xC0u);
        }
        d0 = (d0 & 0xFFFFFF00u) | pattern;
        o_wr8(r, to++, pattern);
    } while (count-- != 0);
    v2r_set_d16(r, 2, 0xFFFF);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
    if (!block_sprites(r, fields, d0)) {
        return;
    }
    v2r_set_a(r, 0, fields);
    v2r_set_a(r, 1, V_COLOURS);
    o_wr16(r, V_HIT_BY_YUKO, 0);
    if (o_rd8(r, fields + F_FLAG_B4) != 0) {
        next = TEST_SHOTS;
    } else if (o_rd8(r, fields + F_FLAG_A8) != 0) {
        o_wr8(r, fields + F_IMMUNE, 0xFF);
        next = TEST_GROUND;
    } else if (o_rd8(r, fields + F_DYING) != 0) {
        next = CHECK;
        v2r_set_a(r, 0, fields);
        if (o_rd8(r, fields + F_SOLID) != 0) {
            next = TEST_GROUND;
        }
    }
    if (next == TEST_YUKO) {
        object_touches_yuko(r);
        if (o_rd16(r, V_PAUSE) != 0) {
            pause_six_frames(r);
            next = COLOUR;
        } else {
            o_wr16(r, V_HIT_BY_SHOT, 0);
            v2r_set_a(r, 0, fields);
            next = TEST_SHOTS;
            if (o_rd8(r, fields + F_FLAG_B8) != 0 || o_rd8(r, fields + F_KIND) == 4 ||
                o_rd8(r, fields + F_KIND) == 5) {
                next = CHECK;
            }
        }
    }
    if (next == TEST_SHOTS) {
        object_hit_by_shots(r);
        v2r_set_a(r, 0, fields);
        next = o_rd8(r, fields + F_SOLID) != 0 ? TEST_GROUND : CHECK;
    }
    if (next == TEST_GROUND) {
        object_under_yuko(r);
        next = CHECK;
    }
    if (next == CHECK) {
        v2r_set_a(r, 0, fields);
        next = COLOUR;
        if (o_rd8(r, fields + F_IMMUNE) == 0 && o_rd8(r, fields + F_DYING) == 0 &&
            (o_rd16(r, V_HIT_BY_SHOT) != 0 || o_rd16(r, V_HIT_BY_YUKO) != 0)) {
            o_wr16(r, V_SPRITE_PALETTE, 0xF00);
            enemy_hurt(r);
            o_wr32(r, V_PATTERN_LIST, ENEMY_PATTERNS);
            object_draw_block(r);
            gameplay_enemy_drawn(r, fields); /* enhanced: as it fades in */
            return;
        }
    }
    {
        const uint32_t now = object_fields(r);
        const uint16_t palette =
            o_rd8(r, now + F_HIT) != 0 ? HIT_PALETTE : o_rd8(r, now + F_PALETTE);

        v2r_set_a(r, 0, now);
        v2r_set_d16(r, 0, (uint16_t)(palette << 8));
        o_wr16(r, V_SPRITE_PALETTE, (uint16_t)(palette << 8));
    }
    o_wr32(r, V_PATTERN_LIST, ENEMY_PATTERNS);
    object_draw_block(r);
    gameplay_enemy_drawn(r, fields);
}

/* An enemy (kinds 2, 4 and more) for a frame. */
static void enemy_act(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    bool ends = false;

    v2r_set_a(r, 0, fields);
    if (object_screen_position(r, fields)) {
        ends = o_rd16(r, V_HOLD_FAR) != 0 && o_rd8(r, fields + F_FLAG_A8) == 0 &&
               o_rd8(r, fields + F_FLAG_B4) == 0;
    } else {
        object_follow_scroll(r);
        if (enemy_held(r, fields)) {
            object_hold(r);
        } else {
            object_move(r);
            gameplay_enemy_moved(r, fields); /* the enhanced flight of a flyer */
        }
    }
    if (!ends) {
        v2r_set_a(r, 0, fields);
        object_store_position(r, fields);
        object_test_off_screen(r);
        ends = o_rd16(r, V_OFF_SCREEN) != 0 && !gameplay_enemy_kept(r, fields);
        if (!ends) {
            ends = gameplay_enemy_stopped(r, fields); /* enhanced: a shot meets a wall */
        }
    }
    if (ends) {
        v2r_set_a(r, 0, fields);
        if (o_rd8(r, fields + F_LISTED) != 0) {
            object_forget_number(r, fields);
        }
        object_ends(r);
        object_leave_remains(r);
        o_wr16(r, V_SPRITE_PRIORITY, 0);
    } else {
        o_wr16(r, V_SPRITE_PRIORITY, 1);
        v2r_set_a(r, 0, fields);
        if (o_rd8(r, fields + F_IN_FRONT) == 0) {
            o_wr16(r, V_SPRITE_PRIORITY, 0);
        }
    }
    gameplay_enemy_placed(r, fields); /* enhanced: how it comes into sight */
    enemy_draw(r);
}

/* An item removed: its number forgotten, the object ended. */
void item_remove(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);

    v2r_set_a(r, 0, fields);
    object_forget_number(r, fields);
    object_ends(r);
    o_wr16(r, V_SPRITE_PRIORITY, 0);
}

/* An item for a frame: its patterns of the frame copied to pattern $17 when it is animated. */
static void item_act(v2r_ctx *r)
{
    o_wr16(r, V_SPRITE_PRIORITY, 1);
    object_scrolled_position(r);
    object_test_off_screen(r);
    if (o_rd16(r, V_OFF_SCREEN) != 0) {
        item_remove(r);
    } else {
        const uint32_t fields = object_fields(r);

        v2r_set_a(r, 1, fields + F_ANIMATED);
        if (o_rd8(r, fields + F_ANIMATED) != 0) {
            uint32_t offset;
            uint32_t list;

            object_next_frame(r);
            offset = (uint32_t)o_rd16(r, V_FRAME_SIZE) * o_rd16(r, V_FRAME_NUMBER);
            v2r_set_d(r, 0, offset);
            v2r_set_d16(r, 1, o_rd16(r, V_FRAME_NUMBER));
            list = (fields + F_PATTERNS + offset) & 0xFFFFFFu;
            v2r_set_a(r, 0, list);
            o_wr32(r, V_PCG_LIST, list);
            o_wr16(r, V_PCG_PATTERN, ITEM_PATTERN);
            o_wr32(r, V_PCG_SOURCE, ITEM_SOURCE);
            o_wr16(r, V_PCG_COUNT, (uint16_t)v2r_d(r, 2));
            object_item_patterns(r);
        }
    }
    object_item_sprite(r);
    item_picked_up(r);
}

/*
 * The action of the object running for a frame: its step repeated until
 * its duration has run out, then what its kind does.
 */
void object_act(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    const uint32_t time = fields + F_TIME_LEFT;
    uint8_t left;

    v2r_set_a(r, 0, time);
    if (o_rd16(r, time) == 0xFFFF) {
        v2r_set_a(r, 1, fields + F_DURATION);
        o_wr8(r, time, o_rd8(r, fields + F_DURATION));
    }
    left = (uint8_t)(o_rd8(r, time) - 1u);
    o_wr8(r, time, left);
    if (left != 0) {
        object_step_again(r);
    } else {
        o_wr16(r, time, 0xFFFF);
    }
    v2r_set_a(r, 0, fields);
    switch (o_rd8(r, fields + F_KIND)) {
    case 0:
        yuko_act(r);
        break;
    case 1:
        item_act(r);
        break;
    case 2:
        enemy_act(r);
        break;
    case 3:
        shot_act(r);
        break;
    default:
        object_note_other_kind(r);
        enemy_act(r);
        break;
    }
}

#define A(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_object_actions[] = {
    A(0x083A30, object_act),  A(0x083A82, object_note_other_kind), A(0x083BCA, shot_update),
    A(0x083C16, shot_move),   A(0x083FF8, object_leave_remains),   A(0x084036, enemy_hurt),
    A(0x084D8A, item_remove),
};

const size_t v2_object_action_count = sizeof v2_object_actions / sizeof v2_object_actions[0];
