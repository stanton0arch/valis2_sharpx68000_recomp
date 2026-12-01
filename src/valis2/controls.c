/*
 * The controls (yuko.h), read once a frame by the act and by the screens
 * that take keys: every flag cleared, then the keyboard (_BITSNS, a group of
 * eight keys at a time) and the first joystick set them:
 *  - the keypad's digits and the joystick's directions, then the direction
 *    held made of them (a diagonal key first, then two keys at once, then a
 *    single one);
 *  - attack: SPACE, X or trigger A; magic: RETURN, Z or trigger B;
 *  - F1, or the magic key with down: the equipment screen; and '@'.
 * The controls of a frame of the act note the phase of the action (phase.h).
 */
#include "valis2/yuko.h"

#include "valis2/phase.h"

enum {
    V_ACT_ATTACK = 0x097CCC, /* word: set: the attack key also sets V_ACT_ATTACKED */
    V_ACT_ATTACKED = 0x097CCE,
    BITSNS = 0x04 /* IOCS: the keys of a group held */
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

/* The keys of group GROUP held (a bit a key), as _BITSNS gives them in D0. */
static uint8_t key_group(v2r_ctx *r, uint16_t group)
{
    v2r_set_d16(r, 1, group);
    v2r_iocs(r, BITSNS);
    return (uint8_t)v2r_d(r, 0);
}

/* The flag at ADDRESS set when BIT of KEYS is. */
static void flag_if(v2r_ctx *r, uint8_t keys, unsigned bit, uint32_t address)
{
    if ((keys >> bit) & 1u) {
        wr16(r, address, 0xFF);
    }
}

/* Every flag cleared, then set by the keys and the first joystick held. */
static void controls_read_keys(v2r_ctx *r)
{
    uint8_t keys;
    /* A bit tested and a branch for each flag: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 58);

    for (uint32_t address = V_KEY_AT; address <= V_HELD_9; address += 2) {
        wr16(r, address, 0);
    }
    v2r_set_d(r, 2, 0);
    keys = key_group(r, 3);
    flag_if(r, keys, 5, V_MAGIC_KEY); /* RETURN */
    flag_if(r, keys, 3, V_KEY_AT);
    keys = key_group(r, 0xC);
    flag_if(r, keys, 3, V_EQUIPMENT_KEY); /* F1 */
    keys = key_group(r, 6);
    flag_if(r, keys, 5, V_ATTACK_KEY); /* SPACE */
    keys = key_group(r, 8);
    flag_if(r, keys, 7, V_HELD_4);
    flag_if(r, keys, 3, V_HELD_7);
    flag_if(r, keys, 4, V_HELD_8);
    flag_if(r, keys, 5, V_HELD_9);
    keys = key_group(r, 9);
    flag_if(r, keys, 0, V_HELD_5);
    flag_if(r, keys, 1, V_HELD_6);
    flag_if(r, keys, 3, V_HELD_1);
    flag_if(r, keys, 4, V_HELD_2);
    flag_if(r, keys, 5, V_HELD_3);
    keys = key_group(r, 5);
    flag_if(r, keys, 3, V_ATTACK_KEY); /* X */
    flag_if(r, keys, 2, V_MAGIC_KEY);  /* Z */
    keys = (uint8_t)~o_rd8(r, JOYSTICK_1);
    v2r_set_d8(r, 0, keys);
    flag_if(r, keys, 0, V_HELD_8);
    flag_if(r, keys, 1, V_HELD_2);
    flag_if(r, keys, 2, V_HELD_4);
    flag_if(r, keys, 3, V_HELD_6);
    flag_if(r, keys, 6, V_MAGIC_KEY);  /* trigger B */
    flag_if(r, keys, 5, V_ATTACK_KEY); /* trigger A */
    v2r_access_cost(r, cost);
}

/* Both keys held. */
static bool held(v2r_ctx *r, uint32_t a, uint32_t b)
{
    return rd16(r, a) != 0 && rd16(r, b) != 0;
}

/* The direction held: a diagonal key, else two keys at once, else a single key. */
static void controls_direction(v2r_ctx *r)
{
    uint16_t digit = 0;

    if (rd16(r, V_HELD_1) != 0) {
        digit = '1';
    } else if (rd16(r, V_HELD_3) != 0) {
        digit = '3';
    } else if (rd16(r, V_HELD_7) != 0) {
        digit = '7';
    } else if (rd16(r, V_HELD_9) != 0) {
        digit = '9';
    } else if (held(r, V_HELD_4, V_HELD_2)) {
        digit = '1';
    } else if (held(r, V_HELD_2, V_HELD_6)) {
        digit = '3';
    } else if (held(r, V_HELD_6, V_HELD_8)) {
        digit = '9';
    } else if (held(r, V_HELD_8, V_HELD_4)) {
        digit = '7';
    } else if (rd16(r, V_HELD_2) != 0) {
        digit = '2';
    } else if (rd16(r, V_HELD_4) != 0) {
        digit = '4';
    } else if (rd16(r, V_HELD_6) != 0) {
        digit = '6';
    } else if (rd16(r, V_HELD_8) != 0) {
        digit = '8';
    }
    if (digit != 0) {
        wr16(r, V_DIRECTION_KEY, digit);
    }
}

/* The magic key with down asks for the equipment screen (and casts nothing). */
static void controls_equipment_key(v2r_ctx *r)
{
    if (rd16(r, V_MAGIC_KEY) != 0 && rd16(r, V_DIRECTION_KEY) == '2') {
        wr16(r, V_EQUIPMENT_KEY, 0xFF);
        wr16(r, V_MAGIC_KEY, 0);
    }
}

/* The controls of the frame. */
void controls_read(v2r_ctx *r)
{
    wr16(r, V_DIRECTION_KEY, 0);
    controls_read_keys(r);
    controls_direction(r);
    controls_equipment_key(r);
}

/* The controls of a frame of the act. */
static void act_controls(v2r_ctx *r)
{
    v2_phase_note(V2_PHASE_ACT);
    controls_read(r);
    if (rd16(r, V_ATTACK_KEY) != 0 && rd16(r, V_ACT_ATTACK) != 0) {
        wr16(r, V_ACT_ATTACKED, 0xFF);
    }
}

#define C(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_controls_table[] = {
    C(0x0811EC, act_controls),           C(0x091C22, controls_read),
    C(0x091C34, controls_equipment_key), C(0x091C7E, controls_direction),
    C(0x091D88, controls_read_keys),
};

const size_t v2_controls_table_count = sizeof v2_controls_table / sizeof v2_controls_table[0];
