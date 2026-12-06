/*
 * The commands of the object scripts (objects.h): the 50 handlers of the
 * steps of kind 0 (table at $083186) and the 21 of the steps of kind 1
 * ($08324E). A handler starts with A0 on the step's arguments and A1 on the
 * object's fields; most set a field from the first argument.
 */
#include "valis2/gameplay.h"
#include "valis2/objects.h"
#include "valis2/scenery.h"

enum {
    V_SHOT_STRENGTHS = 0x097608, /* words: by weapon (8 bytes) and level */
    V_STATUS_RESET = 0x098ED8,
    V_STATUS_HEALTH = 0x0976EA, /* words: the health shown on the status bar, its maximum */
    V_STATUS_MAX = 0x0976EC,
    V_STATUS_ASKED = 0x098030,
    V_FM_EFFECT = 0x09BC2A,
    V_FM_REQUEST = 0x09BC2C,
    V_SCROLL_A_X = 0x09A776,
    V_SCROLL_A_Y = 0x09A778,
    V_SCROLL_B_X = 0x09A792,
    V_SCROLL_B_Y = 0x09A794,
    V_FILE_NUMBER = 0x098EDC,
    V_COUNTER = 0x097D78,
    V_SCENE_FLAG = 0x0981F2, /* byte */
    V_FRAME_COUNT = 0x097D84,
    V_SPAWN_TOGGLE_A = 0x098EE0,
    V_SPAWN_TOGGLE_B = 0x098EE2,
    V_SPAWN_COUNT = 0x098EDE,
    V_STAYS = 0x09802E,
    V_PUSH = 0x098EE4,
    TEXT_PALETTE_0 = 0xE82200,    /* colour 0 of the text palette */
    SPRITE_PALETTE_14 = 0xE823C0, /* colour 0 of sprite palette block 14 */
    STATUS_HEALTH = 0x088DC8,     /* translated: the object's health on the status bar */
    FM_EFFECT = 0x08C0E2,         /* the FM effect V_FM_EFFECT (sound_calls.c) */
    LOAD_FILE = 0x08156A, /* translated: a file of the act loaded */
    SHOT_COUNT = 200
};

static uint32_t args(v2r_ctx *r)
{
    return v2r_a(r, 0);
}

/* A1 on the fields of the object running. */
static uint32_t fields_in_a1(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);

    v2r_set_a(r, 1, fields);
    return fields;
}

/* The first argument written to a field. */
static void set_field(v2r_ctx *r, unsigned field)
{
    o_wr8(r, fields_in_a1(r) + field, o_rd8(r, args(r)));
}

/* A word of the arguments, little-endian (as the routines put the bytes together). */
static uint16_t little_word(v2r_ctx *r, uint32_t at)
{
    return (uint16_t)(o_rd8(r, at + 1) << 8 | o_rd8(r, at));
}

/* A byte of the arguments, sign-extended to a word (the upper word left 0). */
static uint32_t signed_byte(v2r_ctx *r, uint32_t at)
{
    return (uint16_t)(int16_t)(int8_t)o_rd8(r, at);
}

/*
 * A free entry of the table of shots taken for the object running (one of
 * Yuko's shots): its number (the count left in the search; 0 for the last
 * entry, which then looks free), position and strength (by weapon and level).
 * With the enhanced gameplay, the entry takes the stroke the shot comes from.
 */
static void shot_take(v2r_ctx *r)
{
    uint32_t at = V_SHOTS - 8;
    uint16_t count = SHOT_COUNT - 1;
    uint32_t fields;
    uint16_t offset;
    uint16_t level;

    for (;;) {
        at += 8;
        if (o_rd16(r, at) == 0 || count-- == 0) {
            break;
        }
    }
    v2r_set_a(r, 0, at);
    v2r_set_d16(r, 0, count);
    if (count == 0xFFFF) {
        return; /* table full */
    }
    fields = fields_in_a1(r);
    gameplay_shot_taken(fields, at); /* the entry of the shot's stroke (strikes.h) */
    o_wr16(r, fields + F_SHOT, count);
    o_wr16(r, at, count);
    o_wr16(r, at + 2, o_rd16(r, fields + F_X));
    o_wr16(r, at + 4, o_rd16(r, fields + F_Y));
    level = (uint16_t)(o_rd16(r, V_WEAPON_LEVEL) * 2u);
    offset = (uint16_t)((uint16_t)(o_rd16(r, V_WEAPON) << 3) + level);
    o_wr16(r, at + 6, o_rd16(r, plus_word(V_SHOT_STRENGTHS, offset)));
    v2r_set_a(r, 0, at + 8);
    v2r_set_a(r, 2, V_SHOT_STRENGTHS);
    v2r_set_d16(r, 0, offset);
    v2r_set_d16(r, 1, level);
}

/* 0: the object's kind; one of Yuko's shots takes an entry of the table of shots. */
static void cmd_kind(v2r_ctx *r)
{
    set_field(r, F_KIND);
    if (o_rd8(r, args(r)) == 3) {
        shot_take(r);
    }
}

/* 1: its size in sprites (width, height). */
static void cmd_size(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);
    const uint32_t from = args(r);

    o_wr8(r, fields + F_WIDTH, o_rd8(r, from));
    o_wr8(r, fields + F_HEIGHT, o_rd8(r, from + 1));
    v2r_set_d16(r, 0, F_WIDTH);
    v2r_set_a(r, 0, from + 2);
    v2r_set_a(r, 1, fields + F_HEIGHT + 1);
}

/* 2: its colour bits. */
static void cmd_colour(v2r_ctx *r)
{
    set_field(r, F_COLOUR);
}

/* 3: its palette. */
static void cmd_palette(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);

    o_wr8(r, fields + F_PALETTE, o_rd8(r, args(r)));
    v2r_set_d16(r, 0, F_PALETTE);
    v2r_set_a(r, 0, args(r) + 1);
    v2r_set_a(r, 1, fields + F_PALETTE + 1);
}

/* 4: the frames between two moves. */
static void cmd_move_period(v2r_ctx *r)
{
    set_field(r, F_MOVE_PERIOD);
}

/* 5: the pattern numbers of an animation frame (the first argument), W x H of them. */
static void cmd_patterns(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);
    uint32_t from = args(r);
    const uint8_t width = o_rd8(r, fields + F_WIDTH);
    const uint8_t height = o_rd8(r, fields + F_HEIGHT);
    const uint32_t size = (uint32_t)width * height;
    const uint32_t offset = (uint32_t)o_rd8(r, from++) * (uint16_t)size;
    uint32_t to = (fields + F_PATTERNS + offset) & 0xFFFFFFu;
    uint16_t count = (uint16_t)(size - 1u);

    do {
        o_wr8(r, to++, o_rd8(r, from++));
    } while (count-- != 0);
    v2r_set_d(r, 0, offset);
    v2r_set_d(r, 1, (size & 0xFFFF0000u) | 0xFFFFu);
    v2r_set_d(r, 2, height);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
}

/* 6: its number of animation frames, from frame 0. */
static void cmd_frames(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);

    o_wr8(r, fields + F_FRAMES, o_rd8(r, args(r)));
    v2r_set_a(r, 0, args(r) + 1);
    o_wr16(r, fields + F_FRAME, 0);
    v2r_set_a(r, 1, fields + F_FRAME);
}

/* 7: dying. */
static void cmd_dying(v2r_ctx *r)
{
    set_field(r, F_DYING);
}

/* 8: its health and maximum. */
static void cmd_health(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);
    const uint8_t health = o_rd8(r, args(r));

    v2r_set_d(r, 0, health);
    o_wr8(r, fields + F_HEALTH_MAX, health);
    o_wr16(r, fields + F_HEALTH, health);
}

/* 9: its position. */
static void cmd_position(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);
    const uint32_t from = args(r);
    const uint8_t x = o_rd8(r, from);
    const uint8_t y = o_rd8(r, from + 1);

    v2r_set_d(r, 0, x);
    v2r_set_d(r, 1, y);
    v2r_set_a(r, 0, from + 2);
    o_wr16(r, fields + F_X, x);
    o_wr16(r, fields + F_Y, y);
}

/* 10: the object's gauge of the status bar emptied. */
static void cmd_status_reset(v2r_ctx *r)
{
    o_wr16(r, V_STATUS_RESET, 0xFF);
    o_wr16(r, V_STATUS_HEALTH, 0);
    v2r_call(r, STATUS_HEALTH);
}

/* 11: not hurt. */
static void cmd_immune(v2r_ctx *r)
{
    set_field(r, F_IMMUNE);
}

/* 12: a byte of the table of durations that an action can take (number, value). */
static void cmd_duration_entry(v2r_ctx *r)
{
    const uint32_t from = args(r);
    const uint8_t number = o_rd8(r, from);
    const uint8_t value = o_rd8(r, from + 1);

    v2r_set_d(r, 0, number);
    v2r_set_d(r, 1, value);
    v2r_set_a(r, 0, from + 2);
    v2r_set_a(r, 1, V_DURATIONS);
    o_wr8(r, plus_word(V_DURATIONS, number), value);
}

/* 13: a command of the sound driver (D0.w, D1.w). */
static void cmd_sound(v2r_ctx *r)
{
    const uint32_t from = args(r);

    v2r_set_d(r, 0, little_word(r, from));
    v2r_set_d(r, 1, little_word(r, from + 2));
    v2r_set_a(r, 0, from + 4);
    v2r_trap(r, 0);
}

/* 14: colour 0 of the text palette and of sprite palette block 14. */
static void cmd_flash_colour(v2r_ctx *r)
{
    o_wr16(r, TEXT_PALETTE_0, o_rd16(r, args(r)));
    o_wr16(r, SPRITE_PALETTE_14, o_rd16(r, args(r)));
}

/* 15: an FM effect (number, priority; priority 10 when 0). */
static void cmd_fm_effect(v2r_ctx *r)
{
    const uint32_t from = args(r);
    const uint8_t number = o_rd8(r, from);
    const uint8_t priority = o_rd8(r, from + 1);

    v2r_set_d(r, 0, number);
    v2r_set_d(r, 1, priority);
    v2r_set_a(r, 0, from + 2);
    o_wr16(r, V_FM_EFFECT, number);
    o_wr16(r, V_FM_REQUEST, priority != 0 ? priority : 10);
    v2r_call(r, FM_EFFECT);
}

/* 16, 17: scrolls of the scenery. */
static void scroll(v2r_ctx *r, uint32_t x, uint32_t y, bool add)
{
    const uint32_t from = args(r);
    const uint16_t dx = little_word(r, from);
    const uint16_t dy = little_word(r, from + 2);

    v2r_set_d(r, 0, dx);
    v2r_set_d(r, 1, dy);
    v2r_set_a(r, 0, from + 4);
    o_wr16(r, x, dx);
    o_wr16(r, y, dy);
    if (add) {
        scroll_positions(r);
    }
    scroll_registers(r);
}

static void cmd_scroll_add(v2r_ctx *r)
{
    scroll(r, V_SCROLL_A_X, V_SCROLL_A_Y, true);
}

static void cmd_scroll_set(v2r_ctx *r)
{
    scroll(r, V_SCROLL_B_X, V_SCROLL_B_Y, false);
}

/* 18: its speed. */
static void cmd_speed(v2r_ctx *r)
{
    set_field(r, F_SPEED);
}

/* 19: animated. */
static void cmd_animated(v2r_ctx *r)
{
    set_field(r, F_ANIMATED);
}

/* 20: its direction. */
static void cmd_direction(v2r_ctx *r)
{
    set_field(r, F_DIRECTION);
}

/* The position of the fields at A for an aim (D2, D3), X brought back from the second screen. */
static void aim_from(v2r_ctx *r, uint32_t fields)
{
    uint16_t x = o_rd16(r, fields + F_X);

    if ((int16_t)x >= 0x7D0) {
        x = (uint16_t)(x - 0x7D0u);
    }
    v2r_set_d16(r, 2, x);
    v2r_set_d16(r, 3, o_rd16(r, fields + F_Y));
}

/*
 * 21: the object's direction aimed (mode, X, Y): mode 0 at Yuko; X $FF at
 * the first enemy above or below (along its own direction); else at the
 * point given. Stops the object if the target is within its speed.
 */
static void cmd_aim(v2r_ctx *r)
{
    const uint32_t from = args(r);
    const uint8_t mode = o_rd8(r, from);
    const uint8_t x = o_rd8(r, from + 1);
    const uint8_t y = o_rd8(r, from + 2);
    uint32_t fields;

    v2r_set_d(r, 0, x);
    v2r_set_d(r, 1, y);
    v2r_set_d(r, 2, mode);
    v2r_set_d(r, 3, 0);
    v2r_set_d(r, 4, 0);
    v2r_set_d(r, 5, 0);
    v2r_set_a(r, 0, from + 3);
    if (mode == 0) {
        v2r_set_d16(r, 0, o_rd16(r, V_YUKO_X));
        v2r_set_d16(r, 1, o_rd16(r, V_YUKO_Y));
        aim_from(r, fields_in_a1(r));
    } else if (x == 0xFF) {
        const uint32_t self = v2r_a(r, 1);

        aim_from(r, self);
        v2r_set_d(r, 4, o_rd8(r, self + F_DIRECTION));
        object_find_enemy(r);
    } else {
        aim_from(r, fields_in_a1(r));
    }
    object_aim(r);
    fields = fields_in_a1(r);
    if ((uint16_t)v2r_d(r, 1) == 0xFF) {
        o_wr8(r, fields + F_SPEED, 0);
    }
    o_wr8(r, fields + F_DIRECTION, (uint8_t)v2r_d(r, 1));
}

/* 22: a file of the act loaded. */
static void cmd_load(v2r_ctx *r)
{
    const uint8_t number = o_rd8(r, args(r));

    v2r_set_d(r, 0, number);
    v2r_set_a(r, 0, args(r) + 1);
    o_wr16(r, V_FILE_NUMBER, number);
    v2r_call(r, LOAD_FILE);
}

/* 23: a counter of the act counted. */
static void cmd_count(v2r_ctx *r)
{
    o_wr16(r, V_COUNTER, (uint16_t)(o_rd16(r, V_COUNTER) + 1u));
}

/* 24: its health shown on the status bar (or not). */
static void cmd_on_status_bar(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);
    const uint8_t shown = o_rd8(r, args(r));
    uint8_t maximum;

    o_wr8(r, fields + F_ON_STATUS_BAR, shown);
    if (shown == 0) {
        return;
    }
    o_wr16(r, V_STATUS_ASKED, 0xFF);
    maximum = o_rd8(r, fields + F_HEALTH_MAX);
    v2r_set_d(r, 0, maximum);
    o_wr16(r, V_STATUS_MAX, maximum);
    o_wr16(r, V_STATUS_HEALTH, o_rd16(r, fields + F_HEALTH));
    v2r_call(r, STATUS_HEALTH);
}

/* A loop's start marked (its count from the argument) at the step running. */
static void loop_mark(v2r_ctx *r, unsigned loop)
{
    const uint32_t fields = object_fields(r);
    const uint32_t count = fields + F_LOOP_COUNT + 4u * loop;
    const uint16_t step = o_rd16(r, fields - 2);

    o_wr8(r, count, o_rd8(r, args(r)));
    o_wr16(r, count - 2, step);
    v2r_set_d16(r, 0, step);
    v2r_set_a(r, 0, fields - 2);
    v2r_set_a(r, 1, count - 2);
}

/* A loop closed: back to its start unless its count runs out (a count of 0 loops for ever). */
static void loop_back(v2r_ctx *r, unsigned loop)
{
    const uint32_t fields = object_fields(r);
    const uint32_t count = fields + F_LOOP_COUNT + 4u * loop;
    const uint8_t left = o_rd8(r, count);

    v2r_set_a(r, 1, count);
    if (left != 0) {
        o_wr8(r, count, (uint8_t)(left - 1u));
        if (left == 1) {
            return;
        }
    }
    v2r_set_a(r, 1, count - 2);
    v2r_set_a(r, 0, fields - 2);
    o_wr16(r, fields - 2, o_rd16(r, count - 2));
    o_wr16(r, V_LOOPED, 0xFF);
}

/* 25-28, 29, 30: loops 1 (four entries), 2 and 3 marked. */
static void cmd_loop1(v2r_ctx *r)
{
    loop_mark(r, 0);
}

static void cmd_loop2(v2r_ctx *r)
{
    loop_mark(r, 1);
}

static void cmd_loop3(v2r_ctx *r)
{
    loop_mark(r, 2);
}

/* 31, 32, 33: loops 1, 2 and 3 closed. */
static void cmd_end_loop1(v2r_ctx *r)
{
    loop_back(r, 0);
}

static void cmd_end_loop2(v2r_ctx *r)
{
    loop_back(r, 1);
}

static void cmd_end_loop3(v2r_ctx *r)
{
    loop_back(r, 2);
}

/* 34: a flag of the act (the high byte of its word). */
static void cmd_scene_flag(v2r_ctx *r)
{
    o_wr8(r, V_SCENE_FLAG, o_rd8(r, args(r)));
}

/*
 * 35, 36: the object listed by its number: if its number is in the list of
 * the objects met already, it ends; else its number takes the first free
 * entry. (A search that runs to the last entry without finding the number,
 * through entries in use, ends the object as well.)
 */
static void cmd_listed(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);
    const uint8_t listed = o_rd8(r, args(r));
    uint32_t at = V_NUMBERS;
    uint16_t count = 0x1F3;
    uint16_t number;

    o_wr8(r, fields + F_LISTED, listed);
    if (listed == 0) {
        return;
    }
    o_wr16(r, V_NUMBER, o_rd16(r, fields + F_NUMBER));
    number = o_rd16(r, V_NUMBER);
    v2r_set_d16(r, 1, number);
    for (;;) {
        const uint16_t entry = o_rd16(r, at);

        at += 2;
        if (entry == 0) {
            if (count-- == 0) {
                break; /* no entry in use left: not met */
            }
            continue;
        }
        if (entry == number || count-- == 0) {
            v2r_set_a(r, 0, at);
            v2r_set_d16(r, 0, count);
            object_ends(r);
            return;
        }
    }
    at = V_NUMBERS;
    count = 0x1F3;
    for (;;) {
        const uint16_t entry = o_rd16(r, at);

        at += 2;
        if (entry == 0 || count-- == 0) {
            break;
        }
    }
    v2r_set_d16(r, 0, count);
    if (count == 0xFFFF) {
        v2r_set_a(r, 0, at);
        return; /* list full */
    }
    at -= 2;
    v2r_set_a(r, 0, at);
    o_wr16(r, at, number);
}

/*
 * 37: an object spawned after this one (type, X and Y offsets), with its
 * fields (and, with the enhanced gameplay, its strikes: gameplay.h).
 */
static void cmd_spawn_child(v2r_ctx *r)
{
    const uint32_t from = args(r);
    const uint32_t fields = fields_in_a1(r);
    const uint8_t type = o_rd8(r, from);
    const uint32_t dx = signed_byte(r, from + 1);
    const uint32_t dy = signed_byte(r, from + 2);
    const uint16_t x = (uint16_t)(dx + o_rd16(r, fields + F_X));
    const uint16_t y = (uint16_t)(dy + o_rd16(r, fields + F_Y));

    v2r_set_d(r, 0, type);
    v2r_set_d(r, 1, x);
    v2r_set_d(r, 2, y);
    v2r_set_a(r, 0, from + 3);
    o_wr8(r, fields + F_HIT, 0);
    o_wr16(r, V_SPAWN_TYPE, type);
    o_wr16(r, V_SPAWN_X, x);
    o_wr16(r, V_SPAWN_Y, y);
    o_wr8(r, V_SPAWN_DIRECTION, o_rd8(r, fields + F_DIRECTION));
    o_wr16(r, V_SPAWN_NUMBER, 0xFFFF);
    v2r_set_a(r, 1, fields - SLOT_FIELDS);
    o_wr32(r, V_SPAWN_PARENT, fields - SLOT_FIELDS);
    gameplay_child_spawn(fields);
    object_spawn_after(r);
    gameplay_child_spawn(0);
}

/* 38: the type of its remains. */
static void cmd_remains(v2r_ctx *r)
{
    set_field(r, F_REMAINS);
}

/* 39: the object moved by (X, Y), X brought back from the second screen first. */
static void cmd_shift(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);
    const uint32_t from = args(r);
    const uint32_t dx = signed_byte(r, from);
    const uint32_t dy = signed_byte(r, from + 1);

    o_wr16(r, V_SCREEN_X, o_rd16(r, fields + F_X));
    o_wr16(r, V_SCREEN_Y, o_rd16(r, fields + F_Y));
    if ((int16_t)o_rd16(r, V_SCREEN_X) > 0x7CF) {
        o_wr16(r, V_SCREEN_X, (uint16_t)(o_rd16(r, V_SCREEN_X) - 0x7D0u));
    }
    v2r_set_d(r, 0, dx);
    v2r_set_d(r, 1, dy);
    v2r_set_a(r, 0, from + 2);
    o_wr16(r, V_SCREEN_X, (uint16_t)(o_rd16(r, V_SCREEN_X) + dx));
    o_wr16(r, V_SCREEN_Y, (uint16_t)(o_rd16(r, V_SCREEN_Y) + dy));
    o_wr16(r, fields + F_X, o_rd16(r, V_SCREEN_X));
    o_wr16(r, fields + F_Y, o_rd16(r, V_SCREEN_Y));
}

/* 40: the frames between two animation frames. */
static void cmd_anim_period(v2r_ctx *r)
{
    set_field(r, F_ANIM_PERIOD);
}

/*
 * 41: every N frames (and every fourth time of those, through two toggles),
 * an object spawned 16 dots right of this one: type $F1 every fifth time,
 * else $F2.
 */
static void cmd_spawn_every(v2r_ctx *r)
{
    const uint8_t period = o_rd8(r, args(r));
    const uint32_t fields = object_fields(r);
    uint16_t frames;
    uint16_t count;
    uint16_t toggle;
    uint32_t q;

    v2r_set_d(r, 0, period);
    v2r_set_d(r, 1, 0);
    if (period == 0) {
        return;
    }
    frames = o_rd16(r, V_FRAME_COUNT);
    q = (uint32_t)(frames / period) << 16;
    v2r_set_d(r, 1, q | (uint16_t)(frames % period));
    if (frames % period != 0) {
        return;
    }
    toggle = (uint16_t)~o_rd16(r, V_SPAWN_TOGGLE_A);
    o_wr16(r, V_SPAWN_TOGGLE_A, toggle);
    if (toggle == 0) {
        return;
    }
    toggle = (uint16_t)~o_rd16(r, V_SPAWN_TOGGLE_B);
    o_wr16(r, V_SPAWN_TOGGLE_B, toggle);
    if (toggle == 0) {
        return;
    }
    count = (uint16_t)(o_rd16(r, V_SPAWN_COUNT) + 1u);
    o_wr16(r, V_SPAWN_COUNT, count);
    o_wr16(r, V_SPAWN_TYPE, count % 5 == 0 ? 0xF1 : 0xF2);
    v2r_set_a(r, 1, fields);
    v2r_set_d(r, 0, (uint32_t)(count / 5) << 16 | (uint16_t)(o_rd16(r, fields + F_X) + 0x10u));
    o_wr16(r, V_SPAWN_X, (uint16_t)v2r_d(r, 0));
    v2r_set_d(r, 1, q | o_rd16(r, fields + F_Y));
    o_wr16(r, V_SPAWN_Y, o_rd16(r, fields + F_Y));
    o_wr8(r, V_SPAWN_DIRECTION, o_rd8(r, fields + F_DIRECTION));
    o_wr16(r, V_SPAWN_NUMBER, 0xFFFF);
    object_spawn(r);
}

/* 42-46: flags. */
static void cmd_flag_a8(v2r_ctx *r)
{
    set_field(r, F_FLAG_A8);
}

static void cmd_in_front(v2r_ctx *r)
{
    set_field(r, F_IN_FRONT);
}

static void cmd_solid(v2r_ctx *r)
{
    set_field(r, F_SOLID);
}

static void cmd_flag_b4(v2r_ctx *r)
{
    set_field(r, F_FLAG_B4);
}

static void cmd_flag_b8(v2r_ctx *r)
{
    set_field(r, F_FLAG_B8);
}

/* 47: kept when off the screen (noted for the act too). */
static void cmd_stays(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);
    const uint8_t stays = o_rd8(r, args(r));

    o_wr8(r, fields + F_STAYS, stays);
    v2r_set_d(r, 0, stays);
    o_wr16(r, V_STAYS, stays);
}

/* 48: a push given to Yuko. */
static void cmd_push(v2r_ctx *r)
{
    const uint8_t push = o_rd8(r, args(r));

    v2r_set_d(r, 0, push);
    o_wr16(r, V_PUSH, push);
}

/* 49 and kind 1, 0-3: an action of the duration given, acted for this frame. */
static void cmd_act(v2r_ctx *r)
{
    const uint32_t duration = object_fields(r) + F_DURATION;

    v2r_set_a(r, 1, duration);
    o_wr8(r, duration, o_rd8(r, args(r)));
    object_act(r);
}

/* Kind 1, 5: an action whose duration is taken from the table of durations. */
static void cmd_act_from_table(v2r_ctx *r)
{
    const uint32_t fields = fields_in_a1(r);
    const uint8_t number = o_rd8(r, args(r));

    v2r_set_d(r, 0, number);
    v2r_set_a(r, 2, V_DURATIONS);
    o_wr8(r, fields + F_DURATION, o_rd8(r, plus_word(V_DURATIONS, number)));
    object_act(r);
}

/* Kind 1, 4 and 6-20. */
static void cmd_nothing(v2r_ctx *r)
{
    (void)r;
}

#define C(entry, run) {"VAL1", entry, run, "object_" #run, NULL, 0, false, 0, false, false}
/* The status bar reset: an enemy gauge of no segment draws 65536 of them. */
#define HUGE(entry, run)                                                                           \
    {"VAL1", entry, run, "object_" #run, NULL, 0, false, 1500000000u, false, false}

const v2r_routine v2_object_commands[] = {
    C(0x0832A2, cmd_kind),
    C(0x0832B4, shot_take),
    C(0x083344, cmd_size),
    C(0x08335A, cmd_colour),
    C(0x083366, cmd_palette),
    C(0x08337A, cmd_move_period),
    C(0x083386, cmd_patterns),
    C(0x0833BC, cmd_frames),
    C(0x0833D8, cmd_dying),
    C(0x0833E4, cmd_health),
    C(0x0833F8, cmd_position),
    HUGE(0x083410, cmd_status_reset),
    C(0x083428, cmd_immune),
    C(0x083434, cmd_duration_entry),
    C(0x083448, cmd_sound),
    C(0x083460, cmd_flash_colour),
    C(0x08346E, cmd_fm_effect),
    C(0x083494, cmd_scroll_add),
    C(0x0834C2, cmd_scroll_set),
    C(0x0834EA, cmd_speed),
    C(0x0834F6, cmd_animated),
    C(0x083502, cmd_direction),
    C(0x08350E, cmd_aim),
    C(0x0835A2, cmd_load),
    C(0x0835B2, cmd_count),
    C(0x0835BA, cmd_on_status_bar),
    C(0x0835EA, cmd_loop1),
    C(0x083606, cmd_loop2),
    C(0x083622, cmd_loop3),
    C(0x08363E, cmd_end_loop1),
    C(0x083666, cmd_end_loop2),
    C(0x08368E, cmd_end_loop3),
    C(0x0836B6, cmd_scene_flag),
    C(0x0836BE, cmd_listed),
    C(0x08372C, cmd_spawn_child),
    C(0x083780, cmd_remains),
    C(0x08378C, cmd_shift),
    C(0x0837DE, cmd_anim_period),
    C(0x0837EA, cmd_spawn_every),
    C(0x08386C, cmd_flag_a8),
    C(0x083878, cmd_in_front),
    C(0x083884, cmd_solid),
    C(0x083890, cmd_flag_b4),
    C(0x08389C, cmd_flag_b8),
    C(0x0838A8, cmd_stays),
    C(0x0838BE, cmd_push),
    C(0x0838CA, cmd_act),
    C(0x0838DC, cmd_nothing),
    C(0x0838DE, cmd_act_from_table),
    C(0x083918, cmd_nothing),
};

const size_t v2_object_command_count = sizeof v2_object_commands / sizeof v2_object_commands[0];
