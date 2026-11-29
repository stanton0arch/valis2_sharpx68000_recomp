/*
 * Yuko in the acts (VAL1): the controls, her commands, her action of each
 * frame, her health, her weapons and her magic.
 *
 * Each frame the controls are read into flags: the keys of the numeric
 * keypad and the first joystick give the direction held, as the digit of
 * the keypad ('1' to '9', none: 0), other keys and the joystick's triggers
 * the attack and the magic. Yuko is the event object of the act (objects.h)
 * and her action is its type: the direction held chooses an action and a
 * facing in a table (stand, walk, crouch, jump, jump ahead...; other tables
 * in the air and when the scene has no gravity), the attack key turns it
 * into a stroke of the sword, a knock-back or a landing after a fall take
 * over, and the action number counts the facing (+0 right, +1 left). A new
 * action spawns her object again (its script starts over), unless the
 * action running holds against it (a jump, or what its script asks for).
 * A stroke also fires a shot of the weapon held, as many on the screen as
 * its level allows; the magic chosen costs points of the counter of the
 * status bar.
 *
 * Her action of a frame (the object's of kind 0): her patterns of the frame
 * copied into the PCG, her block of 2x3 sprites, the hurt she took (two
 * points of health, one with an armour, then 20 frames of invincibility,
 * flashing), her move along her direction at her speed (the rise of a jump
 * spent 4 dots a frame), against the map (scenery.h).
 */
#ifndef V2_VALIS2_YUKO_H
#define V2_VALIS2_YUKO_H

#include "valis2/scenery.h"

/* The controls. */
enum {
    V_DIRECTION_KEY = 0x09FB78, /* word: the direction held, '1'-'9' as on the keypad, 0: none */
    V_KEY_AT = 0x09FB7A,        /* words: $FF while held */
    V_ATTACK_KEY = 0x09FB7C,
    V_MAGIC_KEY = 0x09FB7E,
    V_EQUIPMENT_KEY = 0x09FB80, /* F1, or the magic key with down: the equipment screen */
    V_HELD_1 = 0x09FB82,        /* words: the keys of the keypad held, by digit */
    V_HELD_2 = 0x09FB84,
    V_HELD_3 = 0x09FB86,
    V_HELD_4 = 0x09FB88,
    V_HELD_5 = 0x09FB8A,
    V_HELD_6 = 0x09FB8C,
    V_HELD_7 = 0x09FB8E,
    V_HELD_8 = 0x09FB90,
    V_HELD_9 = 0x09FB92,
    JOYSTICK_1 = 0xE9A001 /* PPI port A: the first joystick, bits at 0 while pressed */
};

/* Yuko's state. */
enum {
    V_LAST_DIRECTION = 0x097B22, /* word: the direction of the frame before (0-9) */
    V_ACTION_HOLDS = 0x0981F2,   /* byte: set by the action's script: it is not interrupted */
    V_LANDED = 0x098130,         /* word: set: a landing chose the action */
    V_FALLS = 0x098128,          /* 3 words: V_STEPPED of the last three frames, in turn */
    V_FALL_TURN = 0x09812E,
    V_KNOCKED = 0x098F7E, /* word: set: knocked back (for V_KNOCKED_FRAMES) */
    V_KNOCKED_FRAMES = 0x098F80,
    V_INVINCIBLE = 0x098F82, /* word: frames left of invincibility */
    V_BLINK = 0x098F84,
    V_DEAD = 0x098F70,
    V_RISE = 0x098EE4, /* word: the dots of a jump still to rise */
    V_SPRITES_SHOWN = 0x098F86,
    V_FRAME_COUNT = 0x097D84,
    V_MUTEKI = 0x097B20, /* word: set: invincible (the developer menu) */
    V_HEALTH = 0x0975E6,
    V_HEALTH_MAX = 0x0975E8,
    V_ARMOUR = 0x0975EA,
    V_COUNTER = 0x0975E4, /* word: the counter of the status bar (gems) */
    V_STROKE_SHOT_LOW = 0x0A00C2,
    V_SHOTS_FULL = 0x0A00C4
};

/* The magic. */
enum {
    V_MAGIC = 0x0976CE,           /* word: the magic chosen, 1-4, 0: none */
    V_MAGIC_FORBIDDEN = 0x09802C, /* word: set: no magic in this scene */
    V_MAGIC_SHORT = 0x09805C,     /* word: set: the counter does not pay for it */
    V_MAGIC_FRAMES = 0x09807E,    /* word: frames since the last blast */
    V_HOLD_ENEMIES = 0x098076,    /* words: frames left of the magics */
    V_HOLD_FAR = 0x098078
};

/* The sound. */
enum {
    V_FM_EFFECT = 0x09BC2A,
    V_FM_REQUEST = 0x09BC2C,
    V_MUSIC = 0x09BC30,
    FM_EFFECT = 0x08C0E2, /* the FM effect V_FM_EFFECT (sound_calls.c) */
    MUSIC_START = 0x08C0A2
};

/* Translated code the rewrites call. */
enum {
    STATUS_HEALTH = 0x088DC2,  /* Yuko's health on the status bar */
    STATUS_COUNTER = 0x088ED6, /* the counter on it */
    LOAD_FILE = 0x091016
};

/* controls.c */
void controls_read(v2r_ctx *r);

/* yuko_commands.c */
void yuko_fire(v2r_ctx *r);

/* yuko_magic.c */
void yuko_magic(v2r_ctx *r);

/* The tables of each file. */
extern const v2r_routine v2_controls_table[];
extern const size_t v2_controls_table_count;
extern const v2r_routine v2_yuko_table[];
extern const size_t v2_yuko_table_count;
extern const v2r_routine v2_yuko_command_table[];
extern const size_t v2_yuko_command_table_count;
extern const v2r_routine v2_yuko_magic_table[];
extern const size_t v2_yuko_magic_table_count;
extern const v2r_routine v2_yuko_state_table[];
extern const size_t v2_yuko_state_table_count;

#endif
