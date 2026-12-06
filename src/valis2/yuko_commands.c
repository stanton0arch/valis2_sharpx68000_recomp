/*
 * Yuko's commands (yuko.h): each frame of the act, the action the controls
 * ask for, the event object spawned again for a new action, a shot fired
 * with a stroke, the magic, then every object's frame; once more if the
 * event object ended during it.
 *
 * The direction held (0-9 from the keypad's digit, 4 when none) picks an
 * entry of 4 bytes in the table of the scene (with or without gravity): an
 * action and a facing (1 right, 2 left, 0 kept). In the air, the direction
 * first goes through a table of its own; a knock-back takes over (action
 * $13 or $16, by the facing); the attack key turns the action into its
 * stroke (a table by action, a word each, 0: none); a landing after three
 * frames of fall gives action $0B. The action is the entry's plus the
 * facing less one.
 *
 * With the enhanced jumps (gameplay.h), a jump starts at a press of up only
 * (or one made a little before landing, or a little after walking off a
 * ledge), whatever Yuko was doing on the ground; up held is otherwise its
 * side alone. In the air, a jump is not ended by the direction held, only by
 * a turn (the fall's action, facing the other way), the sword (the strokes in
 * the air, at any time) or a knock-back; on the ground again, a jump or a
 * fall ends at once (no landing action).
 */
#include "valis2/yuko.h"

#include "valis2/gameplay.h"

enum {
    DIRECTIONS = 0x098144,       /* (action, facing) by direction, with gravity */
    FLOAT_DIRECTIONS = 0x098180, /* without */
    AIR_DIRECTIONS = 0x097B24,   /* words by direction: the entry taken in the air */
    STROKES = 0x0980B0,          /* words by action: its stroke, with gravity */
    FLOAT_STROKES = 0x0980EC,
    SHOT_LIMITS = 0x098080, /* words by weapon (8 bytes each, from 0) and level: shots at most */
    NO_DIRECTION = 4,
    ACTION_LANDING = 0x0B,
    ACTION_KNOCKED = 0x13,
    ACTION_KNOCKED_LEFT = 0x16,
    STROKE_CROUCHING = 0x11, /* and $12: the strokes crouching */
    FIRST_SHOT_TYPE = 0xC9,  /* the shots' types: by level and facing, from $C9 */
    SHOT_LOW = 8,            /* the type's offset of weapon 4's shot of a stroke crouching */
    SECOND_SCREEN = 0x7D0,   /* added to an X spawned on the screen */
    WEAPON_LOW_SHOT = 4,
    LEVEL_MAX = 4,
    JUMP_FIRST = 5, /* the jumps' actions: 5, 6 on the spot, 7, 8 ahead (odd: facing right) */
    JUMP_LAST = 8,
    AIR_FIRST = 0x17, /* the falls': $17, $18 straight, $19, $1A sideways */
    AIR_LAST = 0x1A,
    KEY_UP = 7 /* the direction up on the keypad (8), from 0; 6 and 8 its diagonals */
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

/* In the air (gravity, nothing underfoot), the direction D0 turned into the entry to take. */
static void yuko_air_direction(v2r_ctx *r)
{
    if (rd16(r, V_GRAVITY) != 0 && rd16(r, V_ON_GROUND) == 0) {
        const uint16_t offset = (uint16_t)((uint16_t)v2r_d(r, 0) * 2u);

        v2r_set_a(r, 1, AIR_DIRECTIONS);
        v2r_set_d16(r, 0, rd16(r, plus_word(AIR_DIRECTIONS, offset)));
        wr16(r, V_LANDED, 0);
    } else {
        wr16(r, V_RISE, 0);
    }
}

/*
 * The attack key held: the sword is out, and the action D0 becomes its stroke
 * if it has one. Whether it is held is told to the enhanced gameplay (its
 * presses counted).
 */
static void yuko_stroke(v2r_ctx *r)
{
    uint32_t stroke;
    uint16_t offset;
    bool held;

    wr16(r, V_SWORD_OUT, 0);
    held = rd16(r, V_ATTACK_KEY) != 0;
    gameplay_attack_key(held);
    if (!held) {
        return;
    }
    wr16(r, V_SWORD_OUT, 0xFF);
    offset = (uint16_t)(((uint16_t)v2r_d(r, 0) - 1u) * 2u);
    v2r_set_d16(r, 1, offset);
    stroke = plus_word(rd16(r, V_GRAVITY) != 0 ? STROKES : FLOAT_STROKES, offset);
    v2r_set_a(r, 0, stroke);
    if (rd16(r, stroke) == 0) {
        return;
    }
    v2r_set_d16(r, 0, rd16(r, stroke));
    v2r_set_a(r, 0, stroke + 2);
}

/*
 * A landing: the fall of the frame (V_STEPPED) noted in turn in three
 * words; after three frames of fall, a frame without it and without a move
 * up or down gives the landing action (D0) and lets it interrupt any other.
 */
static void yuko_landing(v2r_ctx *r)
{
    uint16_t turn = (uint16_t)(rd16(r, V_FALL_TURN) + 1u);
    uint16_t first;
    uint16_t a;
    uint16_t b;
    uint16_t c;

    if (turn == 3) {
        turn = 0;
    }
    wr16(r, V_FALL_TURN, turn);
    if (turn == 0) {
        first = 0;
    } else if (turn == 1) {
        first = 1;
    } else {
        first = 2;
    }
    v2r_set_d16(r, 5, turn == 0 ? 0 : (uint16_t)(turn - 1u));
    a = rd16(r, V_FALLS + 2u * first);
    b = rd16(r, V_FALLS + 2u * ((first + 1u) % 3u));
    c = rd16(r, V_FALLS + 2u * ((first + 2u) % 3u));
    v2r_set_d16(r, 2, a);
    v2r_set_d16(r, 3, b);
    v2r_set_d16(r, 4, c);
    wr16(r, V_FALLS + 2u * first, rd16(r, V_STEPPED));
    if (a == 0 || b == 0 || c == 0 || rd16(r, V_STEPPED) != 0 || rd16(r, V_MOVE_Y) != 0) {
        return;
    }
    {
        const uint16_t facing = (uint16_t)(rd16(r, V_YUKO_FACING) - 1u);

        v2r_set_d16(r, 1, facing);
        v2r_set_d16(r, 0, (uint16_t)(ACTION_LANDING + facing));
        wr16(r, V_ACTION_HOLDS, 0);
        wr16(r, V_LANDED, 0xFF);
    }
}

/*
 * Too many shots on the screen for the weapon's level: the entries of the
 * table of shots in use counted (D1), against the weapon's limit.
 */
static void yuko_shots_full(v2r_ctx *r)
{
    uint16_t used = 0;
    uint16_t offset;

    wr16(r, V_SHOTS_FULL, 0);
    for (unsigned i = 0; i < 200; ++i) {
        if (rd16(r, V_SHOTS + 8u * i) != 0) {
            ++used;
        }
    }
    v2r_set_a(r, 0, SHOT_LIMITS);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, used);
    v2r_set_d16(r, 3, (uint16_t)((uint16_t)(rd16(r, V_WEAPON_LEVEL) - 1u) * 2u));
    offset = (uint16_t)((uint16_t)(rd16(r, V_WEAPON) << 3) + (uint16_t)v2r_d(r, 3));
    v2r_set_d16(r, 2, offset);
    if (used >= rd16(r, plus_word(SHOT_LIMITS, offset))) {
        wr16(r, V_SHOTS_FULL, 0xFF);
    }
}

/*
 * A shot of the weapon held, unless too many are on the screen: spawned at
 * Yuko's hand (lower for a stroke crouching, lower still for weapon 4,
 * which has a shot of its own then), its type by the level and the facing.
 */
static void yuko_fire_shot(v2r_ctx *r)
{
    uint16_t x;
    uint16_t y;
    uint16_t type;
    uint16_t facing;
    const uint16_t action = rd16(r, V_YUKO_ACTION);

    if (rd16(r, V_WEAPON) == 0) {
        return;
    }
    if (rd16(r, V_WEAPON_LEVEL) > LEVEL_MAX) {
        wr16(r, V_WEAPON_LEVEL, LEVEL_MAX);
    }
    yuko_shots_full(r);
    if (rd16(r, V_SHOTS_FULL) != 0) {
        return;
    }
    x = (uint16_t)(rd16(r, V_YUKO_X) + 0x10u);
    y = rd16(r, V_YUKO_Y);
    wr16(r, V_STROKE_SHOT_LOW, 0);
    if (action == STROKE_CROUCHING || action == STROKE_CROUCHING + 1) {
        y = (uint16_t)(y + 0x18u);
        if (rd16(r, V_WEAPON) == WEAPON_LOW_SHOT) {
            y = (uint16_t)(y + 0x10u);
            wr16(r, V_STROKE_SHOT_LOW, 0xFF);
        }
    } else {
        y = (uint16_t)(y + 0x10u);
    }
    if (rd16(r, V_YUKO_FACING) == 2) {
        x = (uint16_t)(x - 0x18u);
    }
    x = (uint16_t)(x + SECOND_SCREEN);
    wr16(r, V_SPAWN_X, x);
    wr16(r, V_SPAWN_Y, y);
    type = (uint16_t)((uint16_t)(rd16(r, V_WEAPON_LEVEL) - 1u) * 2u);
    facing = rd16(r, V_YUKO_FACING);
    if (facing == 0) {
        wr16(r, V_YUKO_FACING, 1);
    }
    facing = (uint16_t)(facing - 1u);
    type = (uint16_t)(type + facing);
    if (rd16(r, V_STROKE_SHOT_LOW) != 0) {
        type = SHOT_LOW;
    }
    type = (uint16_t)(type + FIRST_SHOT_TYPE);
    v2r_set_d16(r, 0, type);
    v2r_set_d16(r, 1, facing);
    wr16(r, V_SPAWN_TYPE, type);
    object_spawn(r);
}

/* A shot fired when the sword is out. */
void yuko_fire(v2r_ctx *r)
{
    if (rd16(r, V_SWORD_OUT) != 0) {
        yuko_fire_shot(r);
    }
}

/* Whether the direction D0 goes on with the jump of the frame before (held up in the air). */
static bool jump_goes_on(v2r_ctx *r, uint16_t direction)
{
    if (o_rd16(r, V_EVENT_RUNS) == 0 || rd16(r, V_GRAVITY) == 0 || rd16(r, V_ON_GROUND) != 0 ||
        direction != rd16(r, V_LAST_DIRECTION)) {
        return false;
    }
    return direction == 7 || direction == 6 || direction == 8;
}

/* Whether the action running may hold against the new one (D0). */
static bool action_may_hold(v2r_ctx *r, uint16_t action)
{
    const uint16_t running = rd16(r, V_YUKO_ACTION);

    if (running >= 5 && running <= 8) {
        return true; /* a jump */
    }
    if (rd16(r, V_GRAVITY) == 0 && (running == 0x1D || running == 0x1E)) {
        return true;
    }
    return (action >= 1 && action <= 4) || action == 0xD || action == 0xE;
}

/*
 * The action the direction held and the keys ask for, in D0 (in the air,
 * the direction through the air's table, unless AIR is false: a jump).
 */
static void choose_action(v2r_ctx *r, uint32_t table, bool air)
{
    uint16_t action;

    if (air) {
        yuko_air_direction(r);
    }
    wr16(r, V_LAST_DIRECTION, (uint16_t)v2r_d(r, 0));
    if (rd16(r, V_KNOCKED) != 0) {
        const uint16_t left = (uint16_t)(rd16(r, V_KNOCKED_FRAMES) - 1u);

        wr16(r, V_KNOCKED_FRAMES, left);
        if ((int16_t)left <= 0) {
            wr16(r, V_KNOCKED, 0);
            wr16(r, V_KNOCKED_FRAMES, 0);
        }
        v2r_set_d16(r, 0, ACTION_KNOCKED);
        v2r_set_d16(r, 1, (uint16_t)(rd16(r, V_YUKO_FACING) - 1u));
        if ((uint16_t)v2r_d(r, 1) != 0) {
            v2r_set_d16(r, 0, ACTION_KNOCKED_LEFT);
        }
        return;
    }
    {
        const uint16_t offset = (uint16_t)((uint16_t)v2r_d(r, 0) << 2);
        const uint32_t entry = plus_word(table, offset);
        uint16_t facing;

        action = rd16(r, entry);
        v2r_set_a(r, 0, entry + 2);
        if (rd16(r, entry + 2) != 0) {
            wr16(r, V_YUKO_FACING, rd16(r, entry + 2));
        }
        facing = (uint16_t)(rd16(r, V_YUKO_FACING) - 1u);
        v2r_set_d16(r, 1, facing);
        v2r_set_d16(r, 0, (uint16_t)(action + facing));
        yuko_stroke(r);
    }
}

static void yuko_choose_action(v2r_ctx *r, uint32_t table)
{
    choose_action(r, table, true);
}

static bool is_jump(uint16_t action)
{
    return action >= JUMP_FIRST && action <= JUMP_LAST;
}

static bool is_fall(uint16_t action)
{
    return action >= AIR_FIRST && action <= AIR_LAST;
}

/* The side of a direction of the keypad (0-8, 4: none): -1 left, 0, 1 right. */
static int key_side(uint16_t key)
{
    return key % 3u == 0 ? -1 : key % 3u == 2 ? 1 : 0;
}

/*
 * Whether the action running goes on in place of the new one D0 (the event
 * object running), with the enhanced jumps.
 */
static bool enhanced_keeps(v2r_ctx *r, uint16_t action)
{
    const uint16_t running = rd16(r, V_YUKO_ACTION);
    const bool holds = o_rd8(r, V_ACTION_HOLDS) != 0;

    if (action == running) {
        return true;
    }
    if (gameplay_body()->airborne) {
        if (is_jump(running)) {
            /* The jump goes on while Yuko faces the same way (the fall's action turns her). */
            return is_fall(action) && ((running & 1u) != 0) == (rd16(r, V_YUKO_FACING) == 1);
        }
        return holds && action_may_hold(r, action);
    }
    /* On the ground: a jump or a fall ends there. */
    return !is_jump(running) && !is_fall(running) && holds && action_may_hold(r, action);
}

/*
 * A command of the enhanced jumps: the action asked for (a jump when JUMP,
 * else the direction held, up as its side alone), then the event object
 * spawned again for a new action, and a jump made.
 */
static void enhanced_command(v2r_ctx *r, uint32_t table, bool jump)
{
    const uint16_t key = (uint16_t)v2r_d(r, 0);
    bool keep = false;

    if (jump) {
        v2r_set_d16(r, 0, (uint16_t)(KEY_UP + key_side(key)));
    } else if (key >= KEY_UP - 1 && key <= KEY_UP + 1) {
        v2r_set_d16(r, 0, (uint16_t)(key - 3u));
    }
    choose_action(r, table, !jump);
    jump = jump && is_jump((uint16_t)v2r_d(r, 0)); /* not knocked back */
    if (o_rd16(r, V_EVENT_RUNS) != 0) {
        wr16(r, V_LANDED, 0);
        keep = !jump && enhanced_keeps(r, (uint16_t)v2r_d(r, 0));
        if (!keep) {
            event_remove(r);
        }
    }
    if (!keep) {
        wr16(r, V_YUKO_ACTION, (uint16_t)v2r_d(r, 0));
        yuko_fire(r);
        event_spawn(r);
    }
    if (jump) {
        gameplay_jump_start(r);
    }
}

/* Every object's frame, the banks of scripts as the act's frame has them. */
static void objects_frame(v2r_ctx *r)
{
    wr16(r, V_BANK_MAIN, 0);
    wr16(r, V_BANK_HIGH, 0);
    wr16(r, V_BANK_TEXT, 0);
    wr16(r, V_BANK_LOW, 0xFF);
    wr16(r, V_STEPS_RESET, 0);
    objects_run(r);
}

/*
 * Yuko's commands of a frame, then every object's frame; again while the
 * event object is not running (it ended during the frame).
 */
static void yuko_command(v2r_ctx *r)
{
    const bool enhanced = gameplay_enhanced(r);
    bool jump = false;

    if (enhanced) {
        const uint16_t digit = rd16(r, V_DIRECTION_KEY);

        jump = v2_jump_controls(gameplay_body(), digit == '7' || digit == '8' || digit == '9');
    }
    wr16(r, V_POINTS_GAINED, 0);
    wr16(r, V_DEAD, 0);
    do {
        const uint32_t table = rd16(r, V_GRAVITY) != 0 ? DIRECTIONS : FLOAT_DIRECTIONS;
        const uint16_t key = (uint16_t)(rd16(r, V_DIRECTION_KEY) - '1');
        bool keep = false;

        wr16(r, V_PUSH_X, 0);
        wr16(r, V_PUSH_Y, 0);
        v2r_set_a(r, 0, table);
        v2r_set_d16(r, 0, (int16_t)key < 0 || key >= 10 ? NO_DIRECTION : key);
        if (enhanced) {
            enhanced_command(r, table, jump);
            jump = false; /* once a frame */
            yuko_magic(r);
            objects_frame(r);
            continue;
        }
        keep = jump_goes_on(r, (uint16_t)v2r_d(r, 0));
        if (!keep) {
            yuko_choose_action(r, table);
            if (o_rd16(r, V_EVENT_RUNS) != 0) {
                wr16(r, V_LANDED, 0);
                yuko_landing(r);
                if ((uint16_t)v2r_d(r, 0) == rd16(r, V_YUKO_ACTION)) {
                    keep = true;
                } else if (action_may_hold(r, (uint16_t)v2r_d(r, 0)) &&
                           o_rd8(r, V_ACTION_HOLDS) != 0) {
                    keep = true;
                } else {
                    event_remove(r);
                }
            }
            if (!keep) {
                wr16(r, V_YUKO_ACTION, (uint16_t)v2r_d(r, 0));
                yuko_fire(r);
                event_spawn(r);
            }
        }
        yuko_magic(r);
        objects_frame(r);
    } while (o_rd16(r, V_EVENT_RUNS) == 0);
}

#define K(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_yuko_command_table[] = {
    K(0x0805AE, yuko_air_direction), K(0x08158A, yuko_command),   K(0x082276, yuko_stroke),
    K(0x0823E4, yuko_fire),          K(0x0823F0, yuko_fire_shot), K(0x0824C4, yuko_shots_full),
    K(0x08251A, yuko_landing),
};

const size_t v2_yuko_command_table_count =
    sizeof v2_yuko_command_table / sizeof v2_yuko_command_table[0];
