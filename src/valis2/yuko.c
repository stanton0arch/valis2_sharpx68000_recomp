/*
 * Yuko's action of a frame (yuko.h), the one of her object (kind 0):
 *  - hurt when she falls below the screen, or when the scene's own scroll
 *    pins her against the left edge (8 points of damage noted);
 *  - her patterns of the frame copied into the PCG (an animated action);
 *  - her block of 2x3 sprites (from sprite 0, priority 1), in her colour;
 *    hurt and not invincible: two points of health off (one with an
 *    armour), unless she is already dead or invincible by the developer
 *    menu; then knocked back and invincible for 20 frames, the sound of the
 *    hit, the music of low health below 3 points; dead at 0. Invincible,
 *    her sprites flash (palette 15 every other 8 frames);
 *  - her move: the step of her direction (32 directions, 4 dots a
 *    component at most) times her speed in quarters of dots, the rise of a
 *    jump, the scene's own scroll, against the map (scenery.h), without
 *    gravity while she stands on a solid object.
 *
 * With the enhanced jumps (gameplay.h), on the ground her step sideways is
 * her script's, without the drop of the gravity: when nothing holds her up
 * any more, the jumps' model takes her, as it does from a jump on; in the air
 * her move is the model's (jump.h), against the map, until she lands (on the
 * map or on a solid object). Her actions that the game moves otherwise
 * (beyond those of the controls) keep the game's move. The camera (camera.h)
 * follows her move of the frame, whichever makes it.
 */
#include "valis2/yuko.h"

#include "base/log.h"
#include "valis2/gameplay.h"

enum {
    YUKO_PATTERN_LIST = 0x098F8C, /* her block's 6 pattern numbers */
    HURT_PALETTE = 0xF00,
    FELL_BELOW = 0xC0,  /* her place on the screen from which she fell out of it */
    PINNED_LEFT = 0x14, /* and against the left edge */
    FALL_DAMAGE = 8,
    STUCK_DAMAGE = 0x3E8,
    INVINCIBLE_FRAMES = 0x14,
    KNOCKED_FRAMES = 0x14,
    HIT_SOUND = 0x4F,
    HIT_REQUEST = 0x1E,
    LOW_HEALTH = 3,
    LOW_HEALTH_MUSIC = 3,
    RISE_STEP = 4,
    /* Her actions of the controls (the tables of yuko_commands.c), moved by the enhanced jumps. */
    ACTION_KNOCKED_LAST = 0x13, /* standing to the knock-back facing right */
    ACTION_KNOCKED_LEFT = 0x16, /* to the strokes in the air */
    ACTION_AIR_STROKE_LAST = 0x1E
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

static void hurt(v2r_ctx *r, uint16_t damage)
{
    wr16(r, V_YUKO_HURT, 0xFF);
    wr16(r, V_DAMAGE, (uint16_t)(rd16(r, V_DAMAGE) + damage));
}

/* Fallen below the screen: hurt. */
static void yuko_fell(v2r_ctx *r)
{
    if (rd16(r, V_YUKO_Y) >= FELL_BELOW) {
        hurt(r, FALL_DAMAGE);
    }
}

/* Pinned by the scene's own scroll against the left edge (a corner on the right met): hurt. */
static void yuko_pinned(v2r_ctx *r)
{
    if (rd16(r, V_AUTO_SCROLL) == 0) {
        return;
    }
    if (rd16(r, V_BLOCKED_TOP_RIGHT) == 0 && rd16(r, V_BLOCKED_LOW_RIGHT) == 0) {
        return;
    }
    if (rd16(r, V_YUKO_X) < PINNED_LEFT) {
        hurt(r, FALL_DAMAGE);
    }
}

/* Invincible: her sprites flash, palette 15 every other 8 frames (D0: the frames left / 8). */
static void yuko_blink(v2r_ctx *r)
{
    const uint16_t left = rd16(r, V_INVINCIBLE);

    v2r_set_d16(r, 0, left);
    if (left == 0) {
        return;
    }
    v2r_set_d16(r, 0, (uint16_t)(left >> 3));
    if ((left >> 2) & 1u) {
        wr16(r, V_BLINK, (uint16_t)~rd16(r, V_BLINK));
    }
    if (rd16(r, V_BLINK) != 0) {
        wr16(r, V_SPRITE_PALETTE, HURT_PALETTE);
    }
}

/*
 * The rise of a jump (V_RISE): 4 dots a frame taken off the move up D1
 * while she does not move up or down otherwise (spent 4 dots a frame when
 * she does).
 */
static void yuko_rise(v2r_ctx *r)
{
    uint16_t rise = rd16(r, V_RISE);

    v2r_set_d16(r, 2, rise);
    if (rise == 0 || (int16_t)rise < 0) {
        wr16(r, V_RISE, 0);
        return;
    }
    if ((uint16_t)v2r_d(r, 1) != 0) {
        wr16(r, V_RISE, (uint16_t)(rise - RISE_STEP));
        return;
    }
    if (rise < RISE_STEP) {
        wr16(r, V_RISE, 0);
    } else {
        wr16(r, V_RISE, (uint16_t)(rise - RISE_STEP));
        rise = RISE_STEP;
        v2r_set_d16(r, 2, rise);
    }
    v2r_set_d16(r, 1, (uint16_t)((uint16_t)v2r_d(r, 1) - rise));
}

/* Her patterns of the frame (an animated action): the frame's list given to the PCG copy. */
static void yuko_patterns(v2r_ctx *r, uint32_t fields)
{
    const uint8_t width = o_rd8(r, fields + F_WIDTH);
    const uint8_t height = o_rd8(r, fields + F_HEIGHT);
    const uint32_t size = (uint32_t)width * height;
    const uint8_t frame = o_rd8(r, fields + F_FRAME);
    const uint8_t next = (uint8_t)(frame + 1u);
    const uint32_t offset = (uint32_t)(uint16_t)size * frame;
    const uint32_t list = (fields + F_PATTERNS + offset) & 0xFFFFFFu;

    o_wr8(r, fields + F_FRAME, next);
    if (next >= o_rd8(r, fields + F_FRAMES)) {
        o_wr8(r, fields + F_FRAME, 0);
    }
    v2r_set_d(r, 0, offset);
    v2r_set_d(r, 1, frame);
    v2r_set_d16(r, 2, (uint16_t)size);
    v2r_set_d8(r, 3, next);
    v2r_set_a(r, 0, list);
    v2r_set_a(r, 1, fields + F_FRAME);
    v2r_set_a(r, 2, fields + F_FRAMES);
    o_wr32(r, V_PCG_LIST, list);
    object_yuko_patterns(r);
}

/*
 * Her health lowered: shown (the gauge drawn again, twice), her death, or
 * the sound of the hit and, under the low health, its music.
 */
static void yuko_hurt_shown(v2r_ctx *r)
{
    int16_t health;

    v2r_call(r, STATUS_HEALTH);
    health = (int16_t)rd16(r, V_HEALTH);
    if (health <= 0) {
        wr16(r, V_DEAD, 0xFF);
        return;
    }
    v2r_call(r, STATUS_HEALTH);
    wr16(r, V_FM_EFFECT, HIT_SOUND);
    wr16(r, V_FM_REQUEST, HIT_REQUEST);
    v2r_call(r, FM_EFFECT);
    if ((int16_t)rd16(r, V_HEALTH) >= LOW_HEALTH) {
        return;
    }
    wr16(r, V_MUSIC, LOW_HEALTH_MUSIC);
    v2r_call(r, MUSIC_START);
    wr16(r, V_YUKO_HURT, 0);
    wr16(r, V_DAMAGE, 0);
    wr16(r, V_STUCK_FRAMES, 0);
    wr16(r, V_STUCK, 0);
}

/*
 * The hurt she took, if she is not invincible. With the enhanced gameplay
 * (gameplay.h), her health is shown in no time: the gauge drawn again segment
 * by segment, twice, stops the action on the machine (up to 7 frames when
 * the gauge is long).
 */
static void yuko_hurt(v2r_ctx *r)
{
    uint16_t loss;
    bool quick;

    if (rd16(r, V_YUKO_HURT) == 0 || rd16(r, V_INVINCIBLE) != 0) {
        return;
    }
    wr16(r, V_SPRITE_PALETTE, HURT_PALETTE);
    if (rd16(r, V_DEAD) != 0 || rd16(r, V_MUTEKI) != 0) {
        return;
    }
    wr16(r, V_KNOCKED, 0xFF);
    wr16(r, V_KNOCKED_FRAMES, KNOCKED_FRAMES);
    wr16(r, V_INVINCIBLE, INVINCIBLE_FRAMES);
    loss = rd16(r, V_ARMOUR) != 0 ? 1 : 2;
    v2r_set_d16(r, 0, loss);
    wr16(r, V_HEALTH, (uint16_t)(rd16(r, V_HEALTH) - loss));
    quick = gameplay_quick_gauge(r);
    if (quick) {
        v2r_untimed_begin(r);
    }
    yuko_hurt_shown(r);
    if (quick) {
        v2r_untimed_end(r);
    }
}

/* Her sprites: the block of 2x3 at her place, her colour, hurt or flashing. */
static void yuko_sprites(v2r_ctx *r, uint32_t fields)
{
    uint16_t colour;

    o_wr16(r, V_SPRITE_PRIORITY, 1);
    o_wr16(r, V_SPRITE_FIRST, 0);
    o_wr16(r, V_SCREEN_X, rd16(r, V_YUKO_X));
    o_wr16(r, V_SCREEN_Y, rd16(r, V_YUKO_Y));
    o_wr16(r, V_BLOCK_WIDTH, 2);
    o_wr16(r, V_BLOCK_HEIGHT, 3);
    v2r_set_a(r, 0, fields);
    colour = (uint16_t)(o_rd8(r, fields + F_COLOUR) * 2u);
    v2r_set_d16(r, 0, colour);
    v2r_set_a(r, 1, V_COLOURS);
    o_wr16(r, V_SPRITE_COLOUR, rd16(r, plus_word(V_COLOURS, colour)));
    if (rd16(r, V_STUCK) != 0) {
        wr16(r, V_YUKO_HURT, 0xFF);
        wr16(r, V_DAMAGE, STUCK_DAMAGE);
    }
    yuko_hurt(r);
    v2r_set_a(r, 0, fields);
    v2r_set_d16(r, 0, (uint16_t)(o_rd8(r, fields + F_PALETTE) << 8));
    wr16(r, V_SPRITE_PALETTE, (uint16_t)v2r_d(r, 0));
    yuko_blink(r);
    o_wr32(r, V_PATTERN_LIST, YUKO_PATTERN_LIST);
    if (rd16(r, V_SPRITES_SHOWN) != 0) {
        object_draw_block(r);
    }
}

/* A component of her step: its size times her speed, in quarters of dots, with its sign. */
static uint32_t step_component(uint16_t step, uint8_t speed)
{
    const uint16_t size = (int16_t)step < 0 ? (uint16_t)-step : step;
    uint32_t product = (uint32_t)((int32_t)(int16_t)size * speed);

    product = (product & 0xFFFF0000u) | (uint16_t)((uint16_t)product >> 2);
    if ((int16_t)step < 0) {
        product = (product & 0xFFFF0000u) | (uint16_t)-(uint16_t)product;
    }
    return product;
}

/* The side of the direction held: -1 left, 0, 1 right. */
static int direction_side(v2r_ctx *r)
{
    const uint16_t digit = rd16(r, V_DIRECTION_KEY);

    if (digit == '1' || digit == '4' || digit == '7') {
        return -1;
    }
    return digit == '3' || digit == '6' || digit == '9' ? 1 : 0;
}

/*
 * Her move of the frame with the enhanced jumps (the script's step sideways
 * DX); false when the game's move is to be made (an action of her own).
 */
static bool yuko_move_enhanced(v2r_ctx *r, uint16_t dx)
{
    v2_jump_body *b = gameplay_body();
    const uint16_t action = rd16(r, V_YUKO_ACTION);

    if (action == 0 || (action > ACTION_KNOCKED_LAST && action < ACTION_KNOCKED_LEFT) ||
        action > ACTION_AIR_STROKE_LAST || rd16(r, V_DEAD) != 0) {
        v2_jump_reset(b);
        return false;
    }
    wr16(r, V_RISE, 0);
    if (b->airborne && b->vy >= 0 && rd16(r, V_SIDES) != 0) {
        v2_jump_land(b); /* on a solid object (lifted onto it by the frame before) */
    }
    if (!b->airborne) {
        uint16_t gravity;

        v2r_set_d16(r, 0, dx);
        v2r_set_d16(r, 1, 0);
        wr16(r, V_CARRIED, 0);
        if (rd16(r, V_AUTO_MOVED) != 0) {
            v2r_set_d16(r, 0, (uint16_t)((uint16_t)v2r_d(r, 0) + rd16(r, V_AUTO_STEP)));
            wr16(r, V_CARRIED, 0xFF);
        }
        gravity = rd16(r, V_GRAVITY);
        wr16(r, V_GRAVITY, 0);
        yuko_move_in_scenery(r);
        wr16(r, V_GRAVITY, gravity);
        b->vx = (int32_t)(int16_t)dx * V2_JUMP_DOT;
        if (rd16(r, V_ON_GROUND) == 0) {
            v2_jump_fall(b, b->vx);
        }
        return true;
    }
    {
        int move_x;
        int move_y;
        yuko_airborne_move met;

        v2_jump_step(b, direction_side(r), rd16(r, V_DIRECTION_KEY) >= '7',
                     rd16(r, V_KNOCKED) != 0, &move_x, &move_y);
        yuko_move_airborne(r, move_x, move_y, move_y < 0 || (move_y == 0 && b->vy < 0), &met);
        if (met.wall) {
            v2_jump_wall(b);
        }
        if (met.ceiling || (rd16(r, V_SIDES + 2) != 0 && b->vy < 0)) {
            v2_jump_ceiling(b);
        }
        if (met.landed) {
            v2_jump_land(b);
        }
        /* (Nothing more read for the log: the time the game takes does not depend on it.) */
        V2_LOGD("jump", "%s at %d, %d: moved %+d, %+d of %+d, %+d, speed %+.2f, %+.2f%s%s%s",
                b->jumped || met.landed ? "jump" : "fall", met.x, met.y, met.moved_x, met.moved_y,
                move_x, move_y, (double)b->vx / V2_JUMP_DOT, (double)b->vy / V2_JUMP_DOT,
                met.wall ? ", wall" : "", met.ceiling ? ", ceiling" : "",
                met.landed ? ", landed" : "");
    }
    return true;
}

/* Her move of the frame along her direction, then against the map. */
static void yuko_move(v2r_ctx *r, uint32_t fields)
{
    const uint16_t offset = (uint16_t)(o_rd8(r, fields + F_DIRECTION) << 2);
    const uint32_t step = plus_word(V_DIRECTIONS, offset);
    const uint16_t step_x = rd16(r, step);
    const uint16_t step_y = rd16(r, step + 2);
    const uint8_t speed = o_rd8(r, fields + F_SPEED);
    const bool enhanced = gameplay_enhanced(r);
    uint16_t gravity;

    v2r_set_a(r, 0, fields);
    v2r_set_a(r, 1, step + 4);
    v2r_set_d16(r, 3, step_x);
    v2r_set_d16(r, 4, step_y);
    v2r_set_d(r, 2, speed);
    v2r_set_d(r, 0, step_component(step_x, speed));
    v2r_set_d(r, 1, step_component(step_y, speed));
    if (enhanced) {
        gameplay_move_begin(r); /* the camera follows her own move */
        if (yuko_move_enhanced(r, (uint16_t)v2r_d(r, 0))) {
            gameplay_move_end();
            return;
        }
    }
    yuko_rise(r);
    wr16(r, V_CARRIED, 0);
    if (rd16(r, V_AUTO_MOVED) != 0) {
        v2r_set_d16(r, 0, (uint16_t)((uint16_t)v2r_d(r, 0) + rd16(r, V_AUTO_STEP)));
        wr16(r, V_CARRIED, 0xFF);
    }
    gravity = rd16(r, V_GRAVITY);
    if (rd16(r, V_SIDES) != 0 || rd16(r, V_SIDES + 2) != 0) {
        wr16(r, V_GRAVITY, 0);
    }
    yuko_move_in_scenery(r);
    wr16(r, V_GRAVITY, gravity);
    if (enhanced) {
        gameplay_move_end();
    }
}

/* Yuko's action of the frame (the fields of her object at V_FIELDS). */
void yuko_act(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);

    yuko_fell(r);
    yuko_pinned(r);
    o_wr16(r, V_YUKO_RAN, 0xFF);
    v2r_set_a(r, 0, fields);
    if (o_rd8(r, fields + F_ANIMATED) != 0) {
        yuko_patterns(r, fields);
    }
    yuko_sprites(r, fields);
    yuko_move(r, fields);
}

#define Y(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

/* The action itself is a branch of the object's action (objects.h), compared with it. */
const v2r_routine v2_yuko_table[] = {
    Y(0x085090, yuko_rise),
    Y(0x0850D0, yuko_blink),
    Y(0x0850F4, yuko_fell),
    Y(0x08510E, yuko_pinned),
};

const size_t v2_yuko_table_count = sizeof v2_yuko_table / sizeof v2_yuko_table[0];
