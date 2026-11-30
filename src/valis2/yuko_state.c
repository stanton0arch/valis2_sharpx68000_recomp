/*
 * Yuko's state over the act (yuko.h):
 *  - set back at the start of a scene (the magics, the hurt, the
 *    invincibility, the knock-back, the keys...);
 *  - counted down each frame: the invincibility and the magics of a time;
 *  - in a scene without gravity the counter of the status bar is spent, a
 *    point every 256 frames; spent out, the scripts with gravity are loaded
 *    and gravity comes back;
 *  - the points the frame gained added to the counter;
 *  - the developer keys, with SHIFT alone among SHIFT, CTRL, OPT.1 and
 *    OPT.2: M and C end the act's scene, H and Y fill the health.
 */
#include "valis2/yuko.h"

enum {
    V_ACT_ENDED = 0x097DB2,  /* word: set: the developer keys ended the scene */
    V_SCENE_ENDS = 0x098EDA, /* words: set: the scene ends (an object of flag B8, a script) */
    V_SCRIPT_ENDS = 0x098ED8,
    V_SCENE_COUNT = 0x097D78, /* word: counted by a command of the scripts */
    V_SCENE_COUNTED = 0x097DBE,
    SCENE_COUNT_LIMIT = 4,
    V_SCROLL_ENDED = 0x097DB4, /* words: flags of the act's scroll and scripts */
    V_SCRIPT_VALUE = 0x09802E,
    V_BOSS_SHOWN = 0x098030,
    V_SHOW_HEALTH = 0x097DB6,
    BG_SCENES = 0x098220, /* words by scene: V_BG_BLOCKS */
    V_FILE_NUMBER = 0x090F24,
    V_FILE_NAME = 0x091072,
    V_FILE_ADDRESS = 0x09106E,
    GRAVITY_SCRIPTS = 0x0ACAD6,
    GRAVITY_FILE = 0x0B,
    GRAVITY_NAME = 0x4D4F5620, /* "MOV " */
    BITSNS = 0x04
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

/* Whether the scene shows its map on BG1 too, by the scene's entry. */
static void scene_bg_blocks(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) * 2u);

    v2r_set_a(r, 0, BG_SCENES);
    v2r_set_d16(r, 0, offset);
    wr16(r, V_BG_BLOCKS, rd16(r, plus_word(BG_SCENES, offset)));
}

/* Yuko's state at the start of a scene. */
static void yuko_reset(v2r_ctx *r)
{
    static const uint32_t cleared[] = {
        V_SCRIPT_ENDS, V_SCENE_ENDS,    V_INVINCIBLE,   V_HOLD_ENEMIES,
        V_HOLD_FAR,    V_MAGIC_SHIELD,  V_MAGIC_BLAST,  V_MAGIC_FRAMES,
        V_SCENE_COUNT, V_SCENE_COUNTED, V_SCROLL_ENDED,
    };
    static const uint32_t cleared_after[] = {
        V_SCRIPT_VALUE, V_BOSS_SHOWN, V_ATTACK_KEY, V_MAGIC_KEY, V_KNOCKED, V_KNOCKED_FRAMES,
        V_STUCK_FRAMES, V_STUCK,      V_YUKO_HURT,  V_DEAD,      V_DAMAGE,  V_SHOW_HEALTH,
    };

    for (size_t i = 0; i < sizeof cleared / sizeof cleared[0]; ++i) {
        wr16(r, cleared[i], 0);
    }
    wr16(r, V_AUTO_STEP, 1);
    for (size_t i = 0; i < sizeof cleared_after / sizeof cleared_after[0]; ++i) {
        wr16(r, cleared_after[i], 0);
    }
    scene_bg_blocks(r);
}

/* A count of frames down to 0 (one that is not positive set to 0). */
static void count_down(v2r_ctx *r, uint32_t address)
{
    const uint16_t left = rd16(r, address);

    wr16(r, address, (int16_t)left > 0 ? (uint16_t)(left - 1u) : 0);
}

static void timer_invincible(v2r_ctx *r)
{
    count_down(r, V_INVINCIBLE);
}

static void timer_hold_enemies(v2r_ctx *r)
{
    count_down(r, V_HOLD_ENEMIES);
}

static void timer_hold_far(v2r_ctx *r)
{
    count_down(r, V_HOLD_FAR);
}

static void timer_shield(v2r_ctx *r)
{
    count_down(r, V_MAGIC_SHIELD);
}

/* The timers of the frame, and the frames counted. */
static void yuko_timers(v2r_ctx *r)
{
    if (rd16(r, V_SCENE_COUNT) >= SCENE_COUNT_LIMIT) {
        wr16(r, V_SCENE_COUNTED, 0xFF);
    }
    timer_invincible(r);
    timer_hold_enemies(r);
    timer_hold_far(r);
    timer_shield(r);
    wr16(r, V_FRAME_COUNT, (uint16_t)(rd16(r, V_FRAME_COUNT) + 1u));
}

/* Gravity back: the scripts of the act loaded again (file "MOV " $0B). */
static void yuko_gravity_back(v2r_ctx *r)
{
    wr16(r, V_FILE_NUMBER, GRAVITY_FILE);
    o_wr32(r, V_FILE_NAME, GRAVITY_NAME);
    o_wr32(r, V_FILE_ADDRESS, GRAVITY_SCRIPTS);
    v2r_call(r, LOAD_FILE);
    wr16(r, V_ACTION_HOLDS, 0);
    wr16(r, V_GRAVITY, 0xFF);
}

/* Without gravity, the counter spent a point every 256 frames; gravity back when it is out. */
static void yuko_counter_spent(v2r_ctx *r)
{
    if (rd16(r, V_GRAVITY) != 0) {
        return;
    }
    if ((int16_t)rd16(r, V_COUNTER) <= 0) {
        yuko_gravity_back(r);
        return;
    }
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_FRAME_COUNT) & 0xFFu));
    if ((uint16_t)v2r_d(r, 0) != 0) {
        return;
    }
    wr16(r, V_COUNTER, (uint16_t)(rd16(r, V_COUNTER) - 1u));
    v2r_call(r, STATUS_COUNTER);
}

/* The points the frame gained added to the counter. */
static void yuko_points(v2r_ctx *r)
{
    const uint16_t points = rd16(r, V_POINTS_GAINED);

    if (points == 0) {
        return;
    }
    v2r_set_d16(r, 0, points);
    wr16(r, V_COUNTER, (uint16_t)(rd16(r, V_COUNTER) + points));
    v2r_call(r, STATUS_COUNTER);
}

/* The keys of group GROUP held, as _BITSNS gives them in D0. */
static uint8_t key_group(v2r_ctx *r, uint16_t group)
{
    v2r_set_d16(r, 1, group);
    v2r_iocs(r, BITSNS);
    return (uint8_t)v2r_d(r, 0);
}

/* SHIFT held alone among SHIFT, CTRL, OPT.1 and OPT.2: D0's low byte $FF, else 0. */
static void developer_shift(v2r_ctx *r)
{
    const uint8_t keys = (uint8_t)(key_group(r, 0xE) & 0xFu);

    v2r_set_d8(r, 0, keys == 1 ? 0xFF : 0);
}

/* M alone of its group and C alone of its own: the scene ends. */
static void developer_end_act(v2r_ctx *r)
{
    if (key_group(r, 6) != 0x01) {
        return;
    }
    if (key_group(r, 5) != 0x10) {
        return;
    }
    wr16(r, V_ACT_ENDED, 0xFF);
    wr16(r, V_SCENE_ENDS, 0xFF);
}

/* H alone of its group and Y alone of its own: the health filled. */
static void developer_refill(v2r_ctx *r)
{
    if (key_group(r, 4) != 0x08) {
        return;
    }
    if (key_group(r, 2) != 0x40) {
        return;
    }
    wr16(r, V_HEALTH, rd16(r, V_HEALTH_MAX));
}

static void developer_keys(v2r_ctx *r)
{
    wr16(r, V_ACT_ENDED, 0);
    developer_shift(r);
    if ((uint16_t)v2r_d(r, 0) != 0) {
        developer_end_act(r);
        developer_refill(r);
    }
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_yuko_state_table[] = {
    S(0x08125E, yuko_counter_spent), S(0x081298, yuko_timers),       S(0x0812C2, yuko_reset),
    S(0x081388, timer_hold_enemies), S(0x0813A4, timer_hold_far),    S(0x0813C0, timer_shield),
    S(0x0813DC, timer_invincible),   S(0x081570, yuko_points),       S(0x0818BC, developer_keys),
    S(0x0818D0, developer_shift),    S(0x0818E4, developer_end_act), S(0x081912, developer_refill),
    S(0x082D78, scene_bg_blocks),    S(0x084AFA, yuko_gravity_back),
};

const size_t v2_yuko_state_table_count = sizeof v2_yuko_state_table / sizeof v2_yuko_state_table[0];
