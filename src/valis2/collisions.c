/*
 * What runs into what (scenery.h): an object's box (from its place on the
 * screen, V_SCREEN_X, V_SCREEN_Y, and its size in sprites) against Yuko's
 * box, her sword's and her shots'.
 *  - A solid object (one Yuko can stand on): the side of it Yuko is on
 *    tells how far to push her out of it, along one way only when the other
 *    overlaps by 4 dots or less.
 *  - An enemy touching Yuko hurts her, unless her sword hits it first (or a
 *    magic protects her); some objects (kinds 4 and 5) are gems, counted
 *    and removed; touching one of flag B8 pauses the game.
 *  - Her shots hurt an enemy by their strength, and keep what is left of it.
 * Yuko's box against an object: she is 32 dots wide and 48 high from her
 * place, less for her body (12 to 20 dots across, 18 to 48 down).
 * With the enhanced gameplay, the enemies are ground only from above, and
 * the blocks of act 3 (flag B4) are walls of the map instead of solid
 * objects (gameplay.h); the small flyers of act 5 that fire lasers fall at
 * their third strike, and neither they nor their lasers hurt Yuko as she
 * comes onto them from above (strikes.h).
 */
#include "valis2/scenery.h"

#include "base/log.h"
#include "valis2/gameplay.h"

enum {
    V_PAUSE = 0x098EDA,
    V_HIT_BY_SHOT = 0x098F64,
    V_HIT_BY_YUKO = 0x0A06C4,
    GEM = 4,       /* an object of kind 4: 10 points */
    SMALL_GEM = 5, /* kind 5: 1 point */
    SHOT_COUNT = 200,
    SHOT_SIZE = 8,
    FIRE_WEAPON = 4 /* the weapon that hurts the objects of flag B4 */
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

static uint16_t yuko_x(v2r_ctx *r)
{
    return rd16(r, V_YUKO_X);
}

static uint16_t yuko_y(v2r_ctx *r)
{
    return rd16(r, V_YUKO_Y);
}

/* The box tested: D0-D3 (left, top, right, bottom), unsigned words. */
typedef struct box {
    uint16_t left, top, right, bottom;
} box;

static box box_in_registers(const v2r_ctx *r)
{
    return (box){(uint16_t)v2r_d(r, 0), (uint16_t)v2r_d(r, 1), (uint16_t)v2r_d(r, 2),
                 (uint16_t)v2r_d(r, 3)};
}

/* The box D0-D3 against all of Yuko's box: V_OVERLAP. D4 as the routine leaves it. */
void yuko_overlaps_wide(v2r_ctx *r)
{
    const box b = box_in_registers(r);
    uint16_t limit;

    wr16(r, V_OVERLAP, 0);
    limit = (uint16_t)(yuko_x(r) + 0x20u);
    v2r_set_d16(r, 4, limit);
    if (b.left >= limit) {
        return;
    }
    limit = (uint16_t)(yuko_y(r) + 0x30u);
    v2r_set_d16(r, 4, limit);
    if (b.top >= limit || b.right <= yuko_x(r) || b.bottom <= yuko_y(r)) {
        return;
    }
    wr16(r, V_OVERLAP, 0xFF);
}

/* The box D0-D3 against Yuko's body, from this right and its top and bottom inside her box. */
static void yuko_overlaps_inner(v2r_ctx *r, uint16_t top, uint16_t bottom)
{
    const box b = box_in_registers(r);
    const uint16_t limits[4] = {(uint16_t)(yuko_x(r) + 0x14u), (uint16_t)(yuko_y(r) + bottom),
                                (uint16_t)(yuko_x(r) + 0xCu), (uint16_t)(yuko_y(r) + top)};

    wr16(r, V_OVERLAP, 0);
    for (unsigned i = 0; i < 4; ++i) {
        v2r_set_d16(r, 4, limits[i]);
        if ((i == 0 && b.left >= limits[0]) || (i == 1 && b.top >= limits[1]) ||
            (i == 2 && b.right <= limits[2]) || (i == 3 && b.bottom <= limits[3])) {
            return;
        }
    }
    wr16(r, V_OVERLAP, 0xFF);
}

/* Against her body (18 to 48 dots down). */
static void yuko_overlaps_body(v2r_ctx *r)
{
    yuko_overlaps_inner(r, 0x12, 0x30);
}

/* Against the small box of a pausing object (16 to 32 dots down). */
static void yuko_overlaps_small(v2r_ctx *r)
{
    yuko_overlaps_inner(r, 0x10, 0x20);
}

/* 1 during a sword stroke (actions $11 and $12), else 0. */
static void sword_kind(v2r_ctx *r)
{
    const uint16_t action = rd16(r, V_YUKO_ACTION);

    wr16(r, V_SWORD_KIND, action == 0x11 || action == 0x12 ? 1 : 0);
}

/* The sword's box on the screen, by stroke and facing (A0, D4, D5 as the routine leaves them). */
static void sword_box(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)((rd16(r, V_SWORD_KIND) << 4) +
                                       (uint16_t)((uint16_t)(rd16(r, V_YUKO_FACING) - 1u) << 3));
    const uint32_t from = plus_word(V_SWORD_BOXES, offset);
    const uint16_t bottom = (uint16_t)(rd16(r, from + 6) + yuko_y(r));

    wr16(r, V_SWORD_LEFT, (uint16_t)(rd16(r, from) + yuko_x(r)));
    wr16(r, V_SWORD_TOP, (uint16_t)(rd16(r, from + 2) + yuko_y(r)));
    wr16(r, V_SWORD_RIGHT, (uint16_t)(rd16(r, from + 4) + yuko_x(r)));
    wr16(r, V_SWORD_BOTTOM, bottom);
    v2r_set_a(r, 0, V_SWORD_BOXES);
    v2r_set_d16(r, 4, offset);
    v2r_set_d16(r, 5, bottom);
}

/* The box D0-D3 against the sword's: V_SWORD_HITS (every register kept). */
static void sword_overlaps(v2r_ctx *r)
{
    const uint32_t a0 = v2r_a(r, 0);
    const uint32_t d4 = v2r_d(r, 4);
    const uint32_t d5 = v2r_d(r, 5);
    const box b = box_in_registers(r);

    sword_kind(r);
    sword_box(r);
    wr16(r, V_SWORD_HITS, 0);
    if (b.left < rd16(r, V_SWORD_RIGHT) && b.top < rd16(r, V_SWORD_BOTTOM) &&
        b.right > rd16(r, V_SWORD_LEFT) && b.bottom > rd16(r, V_SWORD_TOP)) {
        wr16(r, V_SWORD_HITS, 0xFF);
    }
    v2r_set_a(r, 0, a0);
    v2r_set_d(r, 4, d4);
    v2r_set_d(r, 5, d5);
}

/* The object's box (A0 on its fields): its place on the screen and its size in sprites. */
static box object_box(v2r_ctx *r, uint32_t fields)
{
    const uint16_t left = rd16(r, V_SCREEN_X);
    const uint16_t top = rd16(r, V_SCREEN_Y);
    const box b = {left, top, (uint16_t)((o_rd8(r, fields + F_WIDTH) << 4) + left),
                   (uint16_t)((o_rd8(r, fields + F_HEIGHT) << 4) + top)};

    v2r_set_a(r, 0, fields);
    v2r_set_d16(r, 0, b.left);
    v2r_set_d16(r, 1, b.top);
    v2r_set_d(r, 2, b.right);
    v2r_set_d(r, 3, b.bottom);
    return b;
}

/* Yuko above a solid object: lifted onto it. */
static void ground_on_top(v2r_ctx *r)
{
    const uint16_t y = yuko_y(r);
    const uint16_t push = (uint16_t)(rd16(r, V_SCREEN_Y) - 0x30u - y + 1u);

    wr16(r, V_SIDES, 0xFF);
    v2r_set_d16(r, 1, push);
    v2r_set_d16(r, 2, y);
    wr16(r, V_GROUND_DY, push);
}

/* Below it: pushed down out of it. */
static void ground_below(v2r_ctx *r)
{
    const uint16_t y = yuko_y(r);
    const uint16_t push = (uint16_t)(rd16(r, V_OBJECT_BOTTOM) - y);

    wr16(r, V_SIDES + 2, 0xFF);
    v2r_set_d16(r, 1, push);
    v2r_set_d16(r, 2, y);
    wr16(r, V_GROUND_DY, push);
}

/* Right of it: pushed right. */
static void ground_right(v2r_ctx *r)
{
    const uint16_t x = yuko_x(r);
    const uint16_t push = (uint16_t)(rd16(r, V_OBJECT_RIGHT) - x);

    wr16(r, V_SIDES + 4, 0xFF);
    v2r_set_d16(r, 1, push);
    v2r_set_d16(r, 2, x);
    wr16(r, V_GROUND_DX, push);
}

/* Left of it: pushed left. */
static void ground_left(v2r_ctx *r)
{
    const uint16_t x = yuko_x(r);
    const uint16_t push = (uint16_t)(rd16(r, V_SCREEN_X) - 0x20u - x);

    wr16(r, V_SIDES + 6, 0xFF);
    v2r_set_d16(r, 1, push);
    v2r_set_d16(r, 2, x);
    wr16(r, V_GROUND_DX, push);
}

static const struct {
    uint32_t entry;
    void (*run)(v2r_ctx *r);
} k_sides[4] = {{0x08429A, ground_on_top},
                {0x0842BE, ground_below},
                {0x0842DC, ground_right},
                {0x0842FA, ground_left}};

/* The pushes of the sides Yuko is on, by the handlers of the game's table. */
static void ground_sides(v2r_ctx *r)
{
    const uint32_t d0 = v2r_d(r, 0);

    wr16(r, V_GROUND_DX, 0);
    wr16(r, V_GROUND_DY, 0);
    for (unsigned i = 0; i < 4; ++i) {
        v2r_set_a(r, 0, V_SIDES);
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (2u * i));
        if (rd16(r, V_SIDES + 2u * i) != 0) {
            const uint32_t handler = o_rd32(r, V_SIDE_HANDLERS + 4u * i);
            size_t k = 0;

            v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (4u * i));
            v2r_set_a(r, 0, handler);
            while (k < 4 && k_sides[k].entry != handler) {
                ++k;
            }
            if (k < 4) {
                k_sides[k].run(r);
            } else {
                v2r_call(r, handler);
            }
        }
    }
    v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | 4u);
}

static uint16_t abs16(uint16_t value)
{
    return (int16_t)value < 0 ? (uint16_t)-value : value;
}

/* Pushed both ways: a way whose push is 4 dots or less is dropped for the other. */
static void ground_small_overlaps(v2r_ctx *r)
{
    uint16_t size;

    if (rd16(r, V_GROUND_DX) == 0 || rd16(r, V_GROUND_DY) == 0) {
        return;
    }
    size = abs16(rd16(r, V_GROUND_DX));
    if (size <= 4) {
        wr16(r, V_SIDES, 0);
        wr16(r, V_SIDES + 2, 0);
        wr16(r, V_GROUND_DY, 0);
    }
    size = abs16(rd16(r, V_GROUND_DY));
    v2r_set_d16(r, 0, size);
    if (size <= 4) {
        wr16(r, V_SIDES + 4, 0);
        wr16(r, V_SIDES + 6, 0);
        wr16(r, V_GROUND_DX, 0);
    }
}

/* Above or below without a push up or down: no push sideways either. */
static void ground_side_clear(v2r_ctx *r)
{
    if (rd16(r, V_GROUND_DY) != 0) {
        return;
    }
    if (rd16(r, V_SIDES) == 0 && rd16(r, V_SIDES + 2) == 0) {
        return;
    }
    wr16(r, V_GROUND_DX, 0);
    wr16(r, V_SIDES + 4, 0);
    wr16(r, V_SIDES + 6, 0);
}

/*
 * An enemy as ground, with the enhanced gameplay (gameplay.h): what is left
 * of one killed (dying) is none; a live one carries Yuko only when she comes
 * down onto it in the air (her feet at most GAMEPLAY_ENEMY_TOP dots into its
 * top), then as long as she stands on it: lifted onto it as the game lifts
 * her, never pushed sideways. Any other touch leaves her where she is, and
 * the sides noted by the other objects as they were.
 */
static void enemy_under_yuko(v2r_ctx *r, uint32_t fields, box b)
{
    const uint16_t type = rd16(r, fields - SLOT_FIELDS + SLOT_TYPE);
    int depth;

    yuko_overlaps_body(r);
    if (rd16(r, V_OVERLAP) == 0) {
        return;
    }
    if (o_rd8(r, fields + F_DYING) != 0) {
        V2_LOGD("enemy", "touches what is left of an enemy (type $%02X): not ground", type);
        return;
    }
    depth = (int16_t)(uint16_t)(yuko_y(r) + 0x30u - b.top);
    if (depth <= 0 || depth > GAMEPLAY_ENEMY_TOP || !gameplay_enemy_may_carry()) {
        V2_LOGD("enemy", "touches an enemy (type $%02X, her feet %d dots into its top): no push",
                type, depth);
        return;
    }
    V2_LOGD("enemy", "stands on an enemy (type $%02X, her feet %d dots into its top): lifted", type,
            depth);
    gameplay_enemy_carries();
    for (unsigned i = 0; i < 4; ++i) {
        wr16(r, V_SIDES + 2u * i, 0);
    }
    wr16(r, V_GROUND_DX, 0);
    ground_on_top(r);
}

/*
 * A solid object under (or around) Yuko: when it overlaps her, the sides she
 * is on (above it unless level with it; below it unless she stands on
 * something; right or left of it) and her pushes out of it.
 */
void object_under_yuko(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    const box b = object_box(r, fields);
    uint16_t y;
    uint16_t x;

    wr16(r, V_OBJECT_RIGHT, b.right);
    wr16(r, V_OBJECT_BOTTOM, b.bottom);
    if (gameplay_block_object(r, fields)) {
        return; /* enhanced: a wall of the map for her moves (gameplay.h) */
    }
    if (o_rd8(r, fields + F_FLAG_A8) != 0 || o_rd8(r, fields + F_FLAG_B4) != 0) {
        yuko_overlaps_wide(r);
    } else if (gameplay_enhanced(r)) {
        enemy_under_yuko(r, fields, b);
        return;
    } else {
        yuko_overlaps_body(r);
    }
    if (rd16(r, V_OVERLAP) == 0) {
        return;
    }
    for (unsigned i = 0; i < 4; ++i) {
        wr16(r, V_SIDES + 2u * i, 0);
    }
    y = yuko_y(r);
    v2r_set_d16(r, 0, y);
    if (y != rd16(r, V_SCREEN_Y)) {
        if (y < rd16(r, V_SCREEN_Y)) {
            wr16(r, V_SIDES, 0xFF);
        } else if (rd16(r, V_ON_GROUND) == 0) {
            wr16(r, V_SIDES + 2, 0xFF);
        }
    }
    x = yuko_x(r);
    v2r_set_d16(r, 0, x);
    if (x != rd16(r, V_SCREEN_X)) {
        wr16(r, x >= rd16(r, V_SCREEN_X) ? V_SIDES + 4 : V_SIDES + 6, 0xFF);
    }
    ground_sides(r);
    ground_small_overlaps(r);
    ground_side_clear(r);
}

/*
 * An enemy against Yuko and her sword. Touched (or every enemy, under the
 * blast magic): a gem is counted and removed; else the sword hurts it when
 * it is out and hits (or under the magics), and Yuko is hurt otherwise (by
 * the enemy's strength, its byte F_HEALTH_MAX).
 */
void object_touches_yuko(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    box b;
    uint8_t kind;

    wr16(r, V_HIT_BY_YUKO, 0);
    b = object_box(r, fields);
    if (rd16(r, V_MAGIC_BLAST) == 0) {
        if (o_rd8(r, fields + F_FLAG_B8) != 0) {
            b.left = (uint16_t)(b.left + 0xAu);
            b.top = (uint16_t)(b.top + 0xAu);
            b.right = (uint16_t)(b.right - 0xAu);
            b.bottom = (uint16_t)(b.bottom - 0xAu);
            v2r_set_d16(r, 0, b.left);
            v2r_set_d16(r, 1, b.top);
            v2r_set_d16(r, 2, b.right);
            v2r_set_d16(r, 3, b.bottom);
            yuko_overlaps_small(r);
            if (rd16(r, V_OVERLAP) == 0) {
                return;
            }
        } else {
            sword_overlaps(r);
            yuko_overlaps_body(r);
            if (rd16(r, V_OVERLAP) == 0 &&
                (rd16(r, V_SWORD_HITS) == 0 || rd16(r, V_SWORD_OUT) == 0)) {
                return;
            }
        }
    }
    wr16(r, V_HIT_BY_YUKO, 0xFF);
    v2r_set_a(r, 0, fields);
    if (o_rd8(r, fields + F_FLAG_B8) != 0) {
        wr16(r, V_PAUSE, 0xFF);
    }
    v2r_set_a(r, 2, fields);
    kind = o_rd8(r, fields + F_KIND);
    if (kind == GEM || kind == SMALL_GEM) {
        wr16(r, V_HIT_BY_YUKO, 0);
        if (rd16(r, V_MAGIC_BLAST) != 0) {
            return;
        }
        wr16(r, V_HIT_BY_YUKO, 0xFF);
        wr16(r, V_POINTS_GAINED, (uint16_t)(rd16(r, V_POINTS_GAINED) + (kind == GEM ? 10u : 1u)));
        object_ends(r);
        wr16(r, V_SPRITE_PRIORITY, 0);
        wr16(r, V_HIT_BY_YUKO, 0);
        return;
    }
    if (rd16(r, V_MAGIC_SHIELD) == 0 && rd16(r, V_MAGIC_BLAST) == 0 &&
        (rd16(r, V_SWORD_OUT) == 0 || rd16(r, V_SWORD_HITS) == 0)) {
        uint8_t strength;

        if (gameplay_enemy_harmless(r, fields, b.top)) {
            wr16(r, V_HIT_BY_YUKO, 0); /* enhanced: she comes onto it from above */
            return;
        }
        strength = o_rd8(r, fields + F_HEALTH_MAX);
        wr16(r, V_YUKO_HURT, 0xFF);
        wr16(r, V_DAMAGE, (uint16_t)(rd16(r, V_DAMAGE) + 1u));
        wr16(r, V_HIT_BY_YUKO, 0);
        wr16(r, V_YUKO_HURT, 0xFF);
        v2r_set_d(r, 0, strength);
        wr16(r, V_DAMAGE, (uint16_t)(rd16(r, V_DAMAGE) + strength));
        return;
    }
    {
        const uint16_t health = (uint16_t)(rd16(r, fields + F_HEALTH) - rd16(r, V_SWORD_DAMAGE));

        v2r_set_d16(r, 1, health);
        wr16(r, fields + F_HEALTH, health);
        if (rd16(r, V_MAGIC_BLAST) != 0) {
            wr16(r, fields + F_HEALTH, 0xFFFF);
        } else {
            gameplay_enemy_struck(r, fields, 0); /* enhanced: a flyer's strikes */
        }
    }
}

/*
 * A shot (V_SHOT_X, V_SHOT_Y, V_SHOT_STRENGTH; its entry of the table at
 * A0) against the object's box D2-D5: a hit takes the strength off its
 * health (an object of flag B4 only by weapon 4), and leaves the strength
 * left over ($FFFF: spent). A0 is left on the object's fields after a hit.
 */
static void object_hit_by_shot(v2r_ctx *r)
{
    const uint32_t shot = v2r_a(r, 0); /* the shot's entry in the table */
    const uint16_t left = (uint16_t)v2r_d(r, 2);
    const uint16_t top = (uint16_t)v2r_d(r, 3);
    const uint16_t right = (uint16_t)v2r_d(r, 4);
    const uint16_t bottom = (uint16_t)v2r_d(r, 5);
    uint16_t d6 = (uint16_t)(rd16(r, V_SHOT_X) + 0x10u);
    uint32_t fields;
    uint16_t health;
    uint16_t before;

    v2r_set_d16(r, 6, d6);
    if (left >= d6) {
        return;
    }
    d6 = (uint16_t)(rd16(r, V_SHOT_Y) + 0x10u);
    v2r_set_d16(r, 6, d6);
    if (top >= d6 || right < rd16(r, V_SHOT_X) || bottom < rd16(r, V_SHOT_Y)) {
        return;
    }
    wr16(r, V_HIT_BY_SHOT, 0xFF);
    fields = object_fields(r);
    v2r_set_a(r, 0, fields);
    if (o_rd8(r, fields + F_FLAG_B4) != 0 && rd16(r, V_WEAPON) != FIRE_WEAPON) {
        wr16(r, V_SHOT_STRENGTH, 0);
        wr16(r, V_HIT_BY_SHOT, 0);
    }
    d6 = rd16(r, V_SHOT_STRENGTH);
    if ((int16_t)d6 < 0) {
        d6 = 0;
    }
    v2r_set_a(r, 2, fields);
    before = rd16(r, fields + F_HEALTH);
    health = (uint16_t)(before - d6);
    wr16(r, fields + F_HEALTH, health);
    if (d6 != 0) {
        gameplay_enemy_struck(r, fields, shot); /* enhanced: a flyer's strikes */
    }
    if ((int16_t)before < 0) {
        before = 0;
    }
    d6 = (uint16_t)(d6 - before);
    if ((int16_t)d6 < 0) {
        d6 = 0xFFFF;
    }
    wr16(r, V_SHOT_STRENGTH, d6);
    v2r_set_d16(r, 1, health);
    v2r_set_d16(r, 6, d6);
    v2r_set_d16(r, 7, before);
}

/*
 * The enemy's box against each of Yuko's shots in the table (number not 0).
 * After a hit, the search goes on from the enemy's fields instead of the
 * table (A0 left there by the test): the game's own slip, kept as it is.
 */
void object_hit_by_shots(v2r_ctx *r)
{
    const uint16_t left = rd16(r, V_SCREEN_X);
    const uint16_t top = rd16(r, V_SCREEN_Y);
    uint32_t at = V_SHOTS - SHOT_SIZE;
    uint16_t count = SHOT_COUNT - 1;

    v2r_set_d16(r, 2, left);
    v2r_set_d16(r, 3, top);
    v2r_set_d16(r, 4, (uint16_t)((rd16(r, V_BLOCK_WIDTH) << 4) + left));
    v2r_set_d16(r, 5, (uint16_t)((rd16(r, V_BLOCK_HEIGHT) << 4) + top));
    wr16(r, V_HIT_BY_SHOT, 0);
    for (;;) {
        at += SHOT_SIZE;
        if (rd16(r, at) != 0) {
            const uint32_t strength = at + 6;

            wr16(r, V_SHOT_X, rd16(r, at + 2));
            wr16(r, V_SHOT_Y, rd16(r, at + 4));
            wr16(r, V_SHOT_STRENGTH, rd16(r, strength));
            v2r_set_a(r, 0, at);
            v2r_set_a(r, 1, strength);
            v2r_set_d16(r, 0, count);
            object_hit_by_shot(r);
            at = v2r_a(r, 0);
            v2r_set_a(r, 1, strength);
            wr16(r, strength, rd16(r, V_SHOT_STRENGTH));
        }
        if (count-- == 0) {
            break;
        }
    }
    v2r_set_a(r, 0, at);
    v2r_set_d16(r, 0, 0xFFFF);
}

#define C(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_collisions_table[] = {
    C(0x0840F8, object_under_yuko),   C(0x0841C2, ground_side_clear),
    C(0x0841F6, ground_sides),        C(0x084238, ground_small_overlaps),
    C(0x08429A, ground_on_top),       C(0x0842BE, ground_below),
    C(0x0842DC, ground_right),        C(0x0842FA, ground_left),
    C(0x08431E, object_touches_yuko), C(0x0844A2, object_hit_by_shots),
    C(0x084514, object_hit_by_shot),  C(0x084B58, yuko_overlaps_wide),
    C(0x084B96, yuko_overlaps_body),  C(0x084BE0, sword_overlaps),
    C(0x084C22, yuko_overlaps_small), C(0x084C6C, sword_kind),
    C(0x084C94, sword_box),
};

const size_t v2_collisions_table_count = sizeof v2_collisions_table / sizeof v2_collisions_table[0];
