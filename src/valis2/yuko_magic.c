/*
 * Yuko's magic (yuko.h): with the magic key, in a scene that allows it and
 * while no magic of a time lasts, the magic chosen (1-4) is paid from the
 * counter of the status bar (5, 10, 15 or 20), the screen flashes, a sound
 * plays, and its handler (the game's table at $098066) acts:
 *  1: the enemies held for 300 frames;
 *  2: a shield for 300 frames: the enemies Yuko touches are hurt, and she
 *     is invincible as long;
 *  3: the enemies of the second screen ended, for 300 frames;
 *  4: a blast, every enemy tested dies; given back when cast again within
 *     30 frames of the last one.
 */
#include "valis2/yuko.h"

enum {
    MAGIC_SCENES = 0x098032,   /* words by scene: set: no magic */
    MAGIC_COSTS = 0x09805E,    /* words by magic */
    MAGIC_HANDLERS = 0x098066, /* longs by magic */
    MAGIC_FRAMES = 0x12C,
    BLAST_INTERVAL = 0x1E,
    BLAST_REFUND = 0x14
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

/* Whether the scene forbids the magic. */
static void magic_forbidden(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) * 2u);

    wr16(r, V_MAGIC_FORBIDDEN, 0);
    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, MAGIC_SCENES);
    if (rd16(r, plus_word(MAGIC_SCENES, offset)) != 0) {
        wr16(r, V_MAGIC_FORBIDDEN, 0xFF);
    }
}

/* The magic chosen paid from the counter, if it is enough (else V_MAGIC_SHORT). */
static void magic_pay(v2r_ctx *r)
{
    const uint16_t magic = rd16(r, V_MAGIC);
    uint16_t offset;
    uint16_t counter;
    uint16_t cost;

    wr16(r, V_MAGIC_SHORT, 0);
    v2r_set_d16(r, 0, magic);
    if (magic == 0) {
        return;
    }
    offset = (uint16_t)((uint16_t)(magic - 1u) * 2u);
    counter = rd16(r, V_COUNTER);
    cost = rd16(r, plus_word(MAGIC_COSTS, offset));
    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, MAGIC_COSTS);
    v2r_set_d16(r, 1, counter);
    if (counter < cost) {
        wr16(r, V_MAGIC_SHORT, 0xFF);
        return;
    }
    counter = (uint16_t)(counter - cost);
    v2r_set_d16(r, 1, counter);
    wr16(r, V_COUNTER, counter);
}

/* The sound of a magic. */
static void magic_sound(v2r_ctx *r)
{
    wr16(r, V_FM_EFFECT, 0x18);
    wr16(r, V_FM_REQUEST, 0x14);
    v2r_call(r, FM_EFFECT);
}

static void magic_hold_enemies(v2r_ctx *r)
{
    wr16(r, V_HOLD_ENEMIES, MAGIC_FRAMES);
}

static void magic_hold_far(v2r_ctx *r)
{
    wr16(r, V_HOLD_FAR, MAGIC_FRAMES);
}

static void magic_shield(v2r_ctx *r)
{
    wr16(r, V_MAGIC_SHIELD, MAGIC_FRAMES);
    wr16(r, V_INVINCIBLE, MAGIC_FRAMES);
}

static void magic_blast(v2r_ctx *r)
{
    if (rd16(r, V_MAGIC_FRAMES) >= BLAST_INTERVAL) {
        wr16(r, V_MAGIC_BLAST, 0xFF);
        wr16(r, V_MAGIC_FRAMES, 0);
    } else {
        wr16(r, V_COUNTER, (uint16_t)(rd16(r, V_COUNTER) + BLAST_REFUND));
    }
}

static const struct {
    uint32_t entry;
    void (*run)(v2r_ctx *r);
} k_magics[] = {
    {0x082398, magic_hold_enemies},
    {0x0823A2, magic_hold_far},
    {0x0823AC, magic_shield},
    {0x0823BE, magic_blast},
};

/* The magic paid for cast: the flash, the sound, its handler, the counter drawn again. */
static void magic_cast(v2r_ctx *r)
{
    uint16_t offset;
    uint32_t handler;
    size_t k = 0;

    if (rd16(r, V_MAGIC_SHORT) != 0) {
        return;
    }
    v2r_set_d16(r, 0, rd16(r, V_MAGIC));
    if (rd16(r, V_MAGIC) == 0) {
        return;
    }
    screen_flash(r);
    magic_sound(r);
    offset = (uint16_t)((uint16_t)(rd16(r, V_MAGIC) - 1u) << 2);
    handler = o_rd32(r, plus_word(MAGIC_HANDLERS, offset));
    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, handler);
    while (k < sizeof k_magics / sizeof k_magics[0] && k_magics[k].entry != handler) {
        ++k;
    }
    if (k < sizeof k_magics / sizeof k_magics[0]) {
        k_magics[k].run(r);
    } else {
        v2r_call(r, handler);
    }
    v2r_call(r, STATUS_COUNTER);
}

/* The magic of the frame, if the key asks for it and the scene and the magics running allow. */
void yuko_magic(v2r_ctx *r)
{
    magic_forbidden(r);
    if (rd16(r, V_MAGIC_FORBIDDEN) != 0) {
        return;
    }
    wr16(r, V_MAGIC_FRAMES, (uint16_t)(rd16(r, V_MAGIC_FRAMES) + 1u));
    if (rd16(r, V_MAGIC_KEY) == 0) {
        return;
    }
    if (rd16(r, V_HOLD_ENEMIES) != 0 || rd16(r, V_HOLD_FAR) != 0 || rd16(r, V_MAGIC_SHIELD) != 0) {
        return;
    }
    magic_pay(r);
    magic_cast(r);
}

#define M(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_yuko_magic_table[] = {
    M(0x0822B2, yuko_magic),     M(0x0822E8, magic_forbidden), M(0x082310, magic_pay),
    M(0x08234C, magic_cast),     M(0x082380, magic_sound),     M(0x082398, magic_hold_enemies),
    M(0x0823A2, magic_hold_far), M(0x0823AC, magic_shield),    M(0x0823BE, magic_blast),
};

const size_t v2_yuko_magic_table_count = sizeof v2_yuko_magic_table / sizeof v2_yuko_magic_table[0];
