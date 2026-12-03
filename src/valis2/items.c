/*
 * The items Yuko picks up (scenery.h): an item (an object of kind 1)
 * touching her box is removed (its number forgotten, also on the map of the
 * act), its sprite put away, the screen flashes, a sound plays, and its
 * type ($1F-$30) chooses what it gives, by the game's table at $084784:
 *  - $1F-$23: one of the five weapons, a level more each time (the weapon
 *    held changes only from none or to the same one);
 *  - $24-$28: parts of the suits (two of them change the health maximum and
 *    the armour at once when their suit is worn);
 *  - $29-$2C, $30: flags of the act;
 *  - $2D: the health refilled; $2E: the scripts of the act reloaded;
 *  - $2F: the end of the act's scene, with points in scenes 9 and 16.
 * The status bar is drawn again afterwards.
 */
#include "valis2/scenery.h"

#include "valis2/gameplay.h"

enum {
    ITEM_EFFECTS = 0x084784, /* 18 handlers, from type $1F */
    FIRST_TYPE = 0x1F,
    TEXT_PALETTE_0 = 0xE82200,
    SPRITE_PALETTE_14 = 0xE823C0,
    ITEM_MAP = 0xE15200, /* text VRAM: a byte per object number of the act */
    V_FM_EFFECT = 0x09BC2A,
    V_FM_REQUEST = 0x09BC2C,
    V_WEAPON_CHANGED = 0x0975F0,
    V_WEAPONS_TAKEN = 0x0975F2, /* 5 words: set: the weapon was taken */
    V_WEAPON_LEVELS = 0x0975FE, /* 5 words: the weapons' levels */
    V_PARTS_TAKEN = 0x097640,   /* words by part */
    V_PARTS_COUNT = 0x097650,
    V_SUIT = 0x09763A,       /* word: the suit worn */
    V_SUIT_PARTS = 0x09764E, /* words by suit: its parts taken */
    V_SUIT_LEVEL = 0x09763C,
    SUIT_STATS = 0x09765E, /* by suit, 3 levels: health maximum, armour (words) */
    V_HEALTH = 0x0975E6,
    V_HEALTH_MAX = 0x0975E8,
    V_ARMOUR = 0x0975EA,
    V_HEALTH_BEFORE = 0x098F36,
    V_FLAG_D4 = 0x0976D4, /* words: flags of the act */
    V_FLAG_D6 = 0x0976D6,
    V_FLAG_D8 = 0x0976D8,
    V_FLAG_DA = 0x0976DA,
    V_FLAG_E6 = 0x0976E6,
    V_FILE_NUMBER = 0x090F24, /* the file loaded: number, name, address */
    V_FILE_NAME = 0x091072,
    V_FILE_ADDRESS = 0x09106E,
    SCRIPTS = 0x0ACAD6,
    V_SCENE_FLAG = 0x0981F2,
    V_SCENE_END = 0x09A0E0,
    V_STATUS_COUNTER = 0x0975E4, /* word: the counter of the status bar (99 at most) */
    WAIT_DISPLAY = 0x08C2D4,
    WAIT_BLANK = 0x08C2E0,
    FM_EFFECT = 0x08C0E2,      /* the FM effect V_FM_EFFECT (sound_calls.c) */
    STATUS_BAR = 0x088D90,     /* translated: the status bar drawn */
    STATUS_HEALTH = 0x088DC2,  /* translated: Yuko's health on it */
    STATUS_COUNTER = 0x088ED6, /* translated: its counter */
    WEAPON_SHOWN = 0x085C20,   /* translated: the weapon held shown */
    HEALTH_SOUND = 0x080DAE,   /* translated */
    LOAD_FILE = 0x091016,      /* translated: a file loaded */
    SCENE_FILE = 0x086256      /* translated: the next scene's file loaded */
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

static void add16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    wr16(r, address, (uint16_t)(rd16(r, address) + value));
}

/* The screen flashes for a frame (colour 0 of the text and of sprite palette 14 white). */
void screen_flash(v2r_ctx *r)
{
    v2r_call(r, WAIT_DISPLAY);
    v2r_call(r, WAIT_BLANK);
    wr16(r, TEXT_PALETTE_0, 0xFFFF);
    wr16(r, SPRITE_PALETTE_14, 0xFFFF);
    v2r_call(r, WAIT_BLANK);
    v2r_call(r, WAIT_DISPLAY);
    v2r_call(r, WAIT_BLANK);
    wr16(r, TEXT_PALETTE_0, 0);
    wr16(r, SPRITE_PALETTE_14, 0);
}

/* The item's number cleared from the map of the act. */
static void item_forget_on_map(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    const uint16_t number = rd16(r, fields + F_NUMBER);

    v2r_set_d(r, 0, number);
    v2r_set_a(r, 0, fields);
    v2r_set_a(r, 2, ITEM_MAP + number);
    o_wr8(r, ITEM_MAP + number, 0);
}

/* The sound of an item picked up. */
static void item_sound(v2r_ctx *r)
{
    wr16(r, V_FM_EFFECT, 0x18);
    wr16(r, V_FM_REQUEST, 0x14);
    v2r_call(r, FM_EFFECT);
}

/*
 * Weapon N (1-5) taken: its level up; held if no weapon was, or one more
 * level if it was this one (the level held is then the weapon's).
 */
static void weapon_taken(v2r_ctx *r, unsigned n)
{
    const uint32_t level = V_WEAPON_LEVELS + 2u * (n - 1u);
    const uint16_t held = rd16(r, V_WEAPON);

    wr16(r, V_WEAPONS_TAKEN + 2u * (n - 1u), 0xFF);
    add16(r, level, 1);
    wr16(r, V_WEAPON_CHANGED, 0);
    if (held != 0) {
        if (held != n) {
            return;
        }
        add16(r, V_WEAPON_LEVEL, 1);
    }
    wr16(r, V_WEAPON, (uint16_t)n);
    wr16(r, V_WEAPON_LEVEL, rd16(r, level));
    v2r_call(r, WEAPON_SHOWN);
}

static void item_weapon_1(v2r_ctx *r)
{
    weapon_taken(r, 1);
}

static void item_weapon_2(v2r_ctx *r)
{
    weapon_taken(r, 2);
}

static void item_weapon_3(v2r_ctx *r)
{
    weapon_taken(r, 3);
}

static void item_weapon_4(v2r_ctx *r)
{
    weapon_taken(r, 4);
}

static void item_weapon_5(v2r_ctx *r)
{
    weapon_taken(r, 5);
}

/* Part N (0-5) of a suit taken. */
static void part_taken(v2r_ctx *r, unsigned n)
{
    wr16(r, V_PARTS_TAKEN + 2u * n, 0xFF);
    add16(r, V_PARTS_COUNT + 2u * n, 1);
}

/*
 * The suit worn: its level (its parts taken, 3 at most) chooses its health
 * maximum and armour; the maximum before is kept.
 */
static void suit_stats(v2r_ctx *r)
{
    const uint16_t suit = rd16(r, V_SUIT);
    const uint32_t row = (uint32_t)suit * 12u;
    uint16_t level;
    uint16_t at;

    v2r_set_a(r, 0, SUIT_STATS);
    wr16(r, V_SUIT_LEVEL, rd16(r, plus_word(V_SUIT_PARTS, (uint16_t)(suit * 2u))));
    if (rd16(r, V_SUIT_LEVEL) >= 3) {
        wr16(r, V_SUIT_LEVEL, 3);
    }
    level = rd16(r, V_SUIT_LEVEL);
    if (level != 0) {
        level = (uint16_t)(level - 1u);
    }
    at = (uint16_t)((uint16_t)(level << 2) + (uint16_t)row);
    wr16(r, V_HEALTH_BEFORE, rd16(r, V_HEALTH_MAX));
    wr16(r, V_HEALTH_MAX, rd16(r, plus_word(SUIT_STATS, at)));
    wr16(r, V_ARMOUR, rd16(r, plus_word(SUIT_STATS, at) + 2u));
    v2r_set_d(r, 2, row);
    v2r_set_d16(r, 0, at);
}

/* The health raised by what the maximum gained, and the status bar drawn. */
static void suit_health(v2r_ctx *r)
{
    const uint16_t before = rd16(r, V_HEALTH_BEFORE);
    const uint16_t gained = (uint16_t)(rd16(r, V_HEALTH_MAX) - before);

    v2r_set_d16(r, 0, before);
    v2r_set_d16(r, 1, gained);
    add16(r, V_HEALTH, gained);
    v2r_call(r, STATUS_BAR);
}

static void item_part_0(v2r_ctx *r)
{
    part_taken(r, 0);
}

static void item_part_1(v2r_ctx *r)
{
    part_taken(r, 1);
}

/* Parts 3 and 4 count at once when their suit (4, 5) is worn. */
static void item_part_3(v2r_ctx *r)
{
    part_taken(r, 3);
    if (rd16(r, V_SUIT) == 4) {
        suit_stats(r);
        suit_health(r);
    }
}

static void item_part_4(v2r_ctx *r)
{
    part_taken(r, 4);
    if (rd16(r, V_SUIT) == 5) {
        suit_stats(r);
        suit_health(r);
    }
}

static void item_part_5(v2r_ctx *r)
{
    part_taken(r, 5);
}

static void item_flag_d4(v2r_ctx *r)
{
    wr16(r, V_FLAG_D4, 0xFF);
}

static void item_flag_d6(v2r_ctx *r)
{
    wr16(r, V_FLAG_D6, 0xFF);
}

static void item_flag_d8(v2r_ctx *r)
{
    wr16(r, V_FLAG_D8, 0xFF);
}

static void item_flag_da(v2r_ctx *r)
{
    wr16(r, V_FLAG_DA, 0xFF);
}

static void item_flag_e6(v2r_ctx *r)
{
    wr16(r, V_FLAG_E6, 0xFF);
}

/*
 * The health refilled: the gauge drawn again, the scene's music back. With
 * the enhanced gameplay (gameplay.h), both in no time.
 */
static void item_health(v2r_ctx *r)
{
    const bool quick = gameplay_quick_gauge(r);

    wr16(r, V_HEALTH, rd16(r, V_HEALTH_MAX));
    if (quick) {
        v2r_untimed_begin(r);
    }
    v2r_call(r, STATUS_HEALTH);
    v2r_call(r, HEALTH_SOUND);
    if (quick) {
        v2r_untimed_end(r);
    }
}

/* The scripts of the act's objects loaded again (file 12, "MOV "). */
static void item_scripts(v2r_ctx *r)
{
    wr16(r, V_FILE_NUMBER, 0xC);
    o_wr32(r, V_FILE_NAME, 0x4D4F5620);
    o_wr32(r, V_FILE_ADDRESS, SCRIPTS);
    v2r_call(r, LOAD_FILE);
    wr16(r, V_SCENE_FLAG, 0);
}

/* The status bar's counter raised (99 at most, drawn again when it reaches it). */
static void counter_raised(v2r_ctx *r, uint16_t points)
{
    add16(r, V_STATUS_COUNTER, points);
    if (rd16(r, V_STATUS_COUNTER) >= 0x63) {
        wr16(r, V_STATUS_COUNTER, 0x63);
        v2r_call(r, STATUS_COUNTER);
    }
}

/* The end of the scene: its file loaded, no gravity; 30 points in scene 9, 60 in scene 16. */
static void item_scene_end(v2r_ctx *r)
{
    wr16(r, V_SCENE_END, 2);
    v2r_call(r, SCENE_FILE);
    wr16(r, V_SCENE_FLAG, 0);
    wr16(r, V_GRAVITY, 0);
    if (rd16(r, V_STAGE) == 9) {
        counter_raised(r, 0x1E);
    } else if (rd16(r, V_STAGE) == 0x10) {
        counter_raised(r, 0x3C);
    }
}

static const struct {
    uint32_t entry;
    void (*run)(v2r_ctx *r);
} k_effects[] = {
    {0x0847CC, item_weapon_1}, {0x084812, item_weapon_2},  {0x084858, item_weapon_3},
    {0x08489E, item_weapon_4}, {0x0848E4, item_weapon_5},  {0x08492A, item_part_0},
    {0x08493A, item_part_1},   {0x08494A, item_part_3},    {0x0849E2, item_part_4},
    {0x084A02, item_part_5},   {0x084A12, item_flag_d4},   {0x084A1C, item_flag_d6},
    {0x084A26, item_flag_d8},  {0x084A30, item_flag_da},   {0x084A3A, item_health},
    {0x084A52, item_scripts},  {0x084A7E, item_scene_end}, {0x084B2E, item_flag_e6},
};

/* What the item's type gives, by the handler of the game's table; then the status bar. */
static void item_effect(v2r_ctx *r)
{
    const uint32_t slot = object_fields(r) - SLOT_FIELDS;
    const uint16_t offset = (uint16_t)((uint16_t)(rd16(r, slot + SLOT_TYPE) - FIRST_TYPE) << 2);
    const uint32_t handler = o_rd32(r, plus_word(ITEM_EFFECTS, offset));
    size_t k = 0;

    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, handler);
    while (k < sizeof k_effects / sizeof k_effects[0] && k_effects[k].entry != handler) {
        ++k;
    }
    if (k < sizeof k_effects / sizeof k_effects[0]) {
        k_effects[k].run(r);
    } else {
        v2r_call(r, handler);
    }
    v2r_call(r, STATUS_BAR);
}

/* The item taken: removed, its sprite put away, the flash, the sound, then its effect. */
static void item_take(v2r_ctx *r)
{
    item_remove(r);
    object_item_sprite(r);
    item_forget_on_map(r);
    screen_flash(r);
    item_sound(r);
    item_effect(r);
}

/* An item against Yuko's box (its 16x16 dots from its place on the screen): taken if it touches. */
void item_picked_up(v2r_ctx *r)
{
    const uint16_t x = rd16(r, V_SCREEN_X);
    const uint16_t y = rd16(r, V_SCREEN_Y);

    v2r_set_d16(r, 0, x);
    v2r_set_d16(r, 1, y);
    v2r_set_d16(r, 2, (uint16_t)(x + 0x10u));
    v2r_set_d16(r, 3, (uint16_t)(y + 0x10u));
    yuko_overlaps_wide(r);
    if (rd16(r, V_OVERLAP) != 0) {
        item_take(r);
    }
}

#define I(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_items_table[] = {
    I(0x082B8E, screen_flash),  I(0x08470A, item_picked_up),     I(0x084732, item_take),
    I(0x084748, item_sound),    I(0x084760, item_effect),        I(0x0847CC, item_weapon_1),
    I(0x084812, item_weapon_2), I(0x084858, item_weapon_3),      I(0x08489E, item_weapon_4),
    I(0x0848E4, item_weapon_5), I(0x08492A, item_part_0),        I(0x08493A, item_part_1),
    I(0x08494A, item_part_3),   I(0x084968, suit_stats),         I(0x0849C6, suit_health),
    I(0x0849E2, item_part_4),   I(0x084A02, item_part_5),        I(0x084A12, item_flag_d4),
    I(0x084A1C, item_flag_d6),  I(0x084A26, item_flag_d8),       I(0x084A30, item_flag_da),
    I(0x084A3A, item_health),   I(0x084A52, item_scripts),       I(0x084A7E, item_scene_end),
    I(0x084B2E, item_flag_e6),  I(0x084B38, item_forget_on_map),
};

const size_t v2_items_table_count = sizeof v2_items_table / sizeof v2_items_table[0];
