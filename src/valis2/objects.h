/*
 * VAL1's object engine, shared by the files that rewrite it.
 *
 * Everything that moves during an act is an object: Yuko, the enemies, the
 * items, Yuko's shots, explosions, and invisible objects that drive the act
 * (events). The objects live in text VRAM, plane 3: 63 slots of $400 bytes
 * from $E70000, slot 0 being Yuko's. A slot starts with the object's type
 * (a word, 0: free slot) and the number of the step its script is at (a
 * word); the object's fields follow (enum object_field, offsets from there).
 *
 * The type chooses a script in one of five banks, each a table of offsets
 * (little-endian words) followed by the scripts: types 1-$1E, $1F-$31 (kept
 * in text VRAM), $32-$C8, $C9-$F0 and from $F1. A script is a list of steps
 * of 16 bytes: a kind, a command number and its arguments. Each frame, the
 * engine runs every object's steps from the one it is at:
 *  - kind 0: an instant command (one of 50: set a field, play a sound,
 *    spawn an object, mark or close a loop...), then the next step;
 *  - kind 1: an action that lasts (one of 21, nearly all the same: set its
 *    duration, then act for this frame), which ends the object's frame; the
 *    step repeats until its duration has run out;
 *  - any other kind: the end of the script, the slot is freed.
 * Acting for a frame depends on the object's kind (its first field): Yuko
 * (0), an item (1), an enemy (2, and 4 and more), one of Yuko's shots (3).
 * It moves the object along its direction (32 directions, a speed), tests
 * whether it left the screen, counts its animation frames and puts it on the
 * screen as a block of 16x16 sprites, taken in turn from sprite 36 on.
 *
 * The tests of the objects against Yuko, her sword, her shots and as ground
 * under her feet, and the items she picks up, are those of scenery.h; Yuko's
 * own action is that of yuko.h. The status bar is not rewritten yet: the C
 * calls the translated code for it.
 */
#ifndef V2_VALIS2_OBJECTS_H
#define V2_VALIS2_OBJECTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native/rewrite.h"

/* The slots. */
enum {
    OBJECT_SLOTS = 0xE70000, /* text VRAM, plane 3 */
    OBJECT_SLOT_SIZE = 0x400,
    OBJECT_SLOT_COUNT = 63,
    OBJECT_YUKO_FIELDS = 0xE70404, /* the fields of slot 1 (tested by an action) */
    SLOT_TYPE = 0,                 /* word, 0: free */
    SLOT_STEP = 2,                 /* word */
    SLOT_FIELDS = 4
};

/* The fields of an object, from SLOT_FIELDS (bytes unless said otherwise). */
enum object_field {
    F_KIND = 0x00,  /* 0 Yuko, 1 item, 2 enemy, 3 shot, 4 and more: enemies */
    F_SHOT = 0x02,  /* word: a shot's entry in the table of shots */
    F_WIDTH = 0x04, /* in sprites of 16x16 */
    F_HEIGHT = 0x05,
    F_COLOUR = 0x08,      /* index in the table of sprite colour bits */
    F_PALETTE = 0x0C,     /* sprite palette block */
    F_MOVE_PERIOD = 0x10, /* frames between two moves */
    F_MOVE_COUNT = 0x12,  /* word */
    F_FRAMES = 0x18,      /* animation frames */
    F_DYING = 0x1C,
    F_HEALTH_MAX = 0x20,
    F_HEALTH = 0x22, /* word */
    F_IMMUNE = 0x2C,
    F_SPEED = 0x48,
    F_ANIMATED = 0x4C,
    F_DIRECTION = 0x50, /* 0-31; $28-$2A: along Yuko's facing (shots) */
    F_ON_STATUS_BAR = 0x60,
    F_FRAME = 0x64,
    F_TIME_LEFT = 0x68, /* word, $FFFF: idle; else the frames left, high byte */
    F_DURATION = 0x6C,  /* frames of the current action */
    F_LOOP_STEP = 0x70, /* three loops: word step, byte count, every 4 bytes */
    F_LOOP_COUNT = 0x72,
    F_X = 0x8C,       /* word */
    F_Y = 0x8E,       /* word */
    F_LISTED = 0x90,  /* its number is in the list of numbers met */
    F_NUMBER = 0x92,  /* word: its number in the act ($FFFF: none) */
    F_REMAINS = 0x98, /* type of the object left when it ends */
    F_ANIM_PERIOD = 0xA0,
    F_ANIM_COUNT = 0xA2, /* word */
    F_FLAG_A4 = 0xA4,
    F_FLAG_A8 = 0xA8,  /* leaves its remains as it ends, never hurt */
    F_IN_FRONT = 0xAC, /* sprites in front of the backgrounds */
    F_SOLID = 0xB0,    /* Yuko stands on it */
    F_FLAG_B4 = 0xB4,
    F_FLAG_B8 = 0xB8, /* touching it pauses the game */
    F_STAYS = 0xBC,   /* not ended when off the screen */
    F_HIT = 0xC4,     /* flashes (palette 13) */
    F_PATTERNS = 0xCC /* pattern numbers: frame after frame, W x H bytes each */
};

/* VAL1's variables of the engine. */
enum {
    V_SLOT = 0x082EE6,         /* long: the slot of the object running */
    V_SCRIPT = 0x098EEE,       /* long: its script */
    V_STEP = 0x098EF2,         /* long: its step */
    V_FIELDS = 0x098EF6,       /* long: its fields */
    V_LOOPED = 0x098EFA,       /* word: set by a loop going back */
    V_OTHER_KIND = 0x098EFC,   /* long: the fields of an object of kind 4 or more */
    V_OBJECT_RUNS = 0x098252,  /* word: $FF while it runs, 0 when its slot is freed */
    V_OBJECT_ENDS = 0x098254,  /* word: set: free the slot after this step */
    V_SHOT_TO_FREE = 0x098256, /* word */
    V_SHOTS = 0x098258,        /* 200 shots of 8 bytes: number, X, Y, strength */
    V_BANK_LOW = 0x098250,     /* words: set when a bank of scripts is loaded */
    V_BANK_TEXT = 0x09824E,
    V_BANK_MAIN = 0x09824A,    /* types $32-$C8 and from $F1 */
    V_BANK_HIGH = 0x09824C,    /* types $C9-$F0 */
    V_EVENT_RUNS = 0x0981F0,   /* word: V_OBJECT_RUNS of the last object of type < $1F */
    V_EVENT_SLOT = 0x0981EC,   /* long */
    V_STEPS_RESET = 0x097B1E,  /* word: set: objects of type $1F on restart their script */
    V_YUKO_RAN = 0x097DC0,     /* word */
    V_SPRITE_NEXT = 0x098F2E,  /* word: the next free sprite */
    V_SPRITE_COUNT = 0x098F30, /* word */
    V_SPRITE_FIRST = 0x085B0C, /* word: the first sprite of the block drawn */
    V_SCREEN_X = 0x099046,     /* words: the object's position on the screen */
    V_SCREEN_Y = 0x099048,
    V_DRAW_X = 0x09904A,
    V_DRAW_Y = 0x09904C,
    V_BLOCK_WIDTH = 0x09904E,
    V_BLOCK_HEIGHT = 0x099050,
    V_SPRITE_COLOUR = 0x098FC0, /* word: colour bits of the sprites */
    V_SPRITE_PALETTE = 0x098FC2,
    V_SPRITE_PRIORITY = 0x098FC4,
    V_PATTERN_LIST = 0x098F92, /* long */
    V_COLOURS = 0x098FB8,      /* table of words */
    V_DIRECTIONS = 0x098FC6,   /* 32 steps (X, Y words), 4 a component at most */
    V_SCROLL_X = 0x09A772,
    V_SCROLL_Y = 0x09A774,
    V_YUKO_X = 0x085B8E,
    V_YUKO_Y = 0x085B90,
    V_YUKO_FACING = 0x0981B8, /* word: 1 right */
    V_OFF_SCREEN = 0x098F7C,
    V_SPAWN_TYPE = 0x098EEA,
    V_SPAWN_NUMBER = 0x0A00BA,
    V_SPAWN_X = 0x0A00BC,
    V_SPAWN_Y = 0x0A00BE,
    V_SPAWN_DIRECTION = 0x0A00C0, /* byte */
    V_SPAWN_PARENT = 0x0981F4,    /* long: the slot after which to spawn */
    V_SPAWN_COPY = 0x0981FC,      /* word: set: the parent's fields copied */
    V_SPAWNED = 0x0981F8,         /* long: the slot of the object spawned */
    V_NUMBER = 0x0A00C6,
    V_NUMBERS = 0x0A00C8,    /* 500 words: numbers of the objects met */
    V_DURATIONS = 0x0A04B0,  /* bytes: durations set by a command, taken by an action */
    V_PCG_SOURCE = 0x085B06, /* long */
    V_PCG_COUNT = 0x085B0A,
    V_PCG_PATTERN = 0x085B0E,
    V_PCG_FRAME = 0x085B10,  /* byte */
    V_PCG_LIST = 0x085B12,   /* long */
    V_FRAME_SIZE = 0x098F78, /* words: an item's patterns by frame, its frame */
    V_FRAME_NUMBER = 0x098F7A,
    V_WEAPON = 0x0975EC,
    V_WEAPON_LEVEL = 0x0975EE
};

enum {
    SPRITES = 0xEB0000, /* 128 sprites of 4 words: X, Y, pattern and colour, priority */
    PCG = 0xEB8000,
    SPRITE_SIZE = 8,
    PATTERN_SIZE = 0x80
};

/* Memory, as the rewrites read it. */
static inline uint8_t o_rd8(v2r_ctx *r, uint32_t address)
{
    return v2r_rd8(r, address);
}

static inline uint16_t o_rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static inline uint32_t o_rd32(v2r_ctx *r, uint32_t address)
{
    return v2r_rd32(r, address);
}

static inline void o_wr8(v2r_ctx *r, uint32_t address, uint8_t value)
{
    v2r_wr8(r, address, value);
}

static inline void o_wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

static inline void o_wr32(v2r_ctx *r, uint32_t address, uint32_t value)
{
    v2r_wr32(r, address, value);
}

/* The fields of the object running. */
static inline uint32_t object_fields(v2r_ctx *r)
{
    return o_rd32(r, V_FIELDS);
}

/* A word added to an address, as ADDA.W does (sign-extended). */
static inline uint32_t plus_word(uint32_t address, uint16_t offset)
{
    return (address + (uint32_t)(int32_t)(int16_t)offset) & 0xFFFFFFu;
}

/* objects.c */
void object_step_next(v2r_ctx *r);
void object_step_again(v2r_ctx *r);
void object_ends(v2r_ctx *r);
void object_spawn(v2r_ctx *r);
void object_spawn_after(v2r_ctx *r);
void object_free_shot(v2r_ctx *r);
void objects_run(v2r_ctx *r);
void event_spawn(v2r_ctx *r);
void event_remove(v2r_ctx *r);

/* object_actions.c */
void object_act(v2r_ctx *r);
void item_remove(v2r_ctx *r);

/* object_motion.c */
void object_move(v2r_ctx *r);
void object_hold(v2r_ctx *r);
void object_test_off_screen(v2r_ctx *r);
void object_aim(v2r_ctx *r);
void object_find_enemy(v2r_ctx *r);
void object_follow_scroll(v2r_ctx *r);
bool object_screen_position(v2r_ctx *r, uint32_t fields);
void object_store_position(v2r_ctx *r, uint32_t fields);
void object_scrolled_position(v2r_ctx *r);

/* object_sprites.c */
void object_draw_block(v2r_ctx *r);
void object_next_frame(v2r_ctx *r);
void object_item_sprite(v2r_ctx *r);
void object_item_patterns(v2r_ctx *r);
void object_yuko_patterns(v2r_ctx *r);

/* yuko.c: Yuko's action of a frame */
void yuko_act(v2r_ctx *r);

/* The tables of each file. */
extern const v2r_routine v2_objects_table[];
extern const size_t v2_objects_table_count;
extern const v2r_routine v2_object_commands[];
extern const size_t v2_object_command_count;
extern const v2r_routine v2_object_actions[];
extern const size_t v2_object_action_count;
extern const v2r_routine v2_object_motion[];
extern const size_t v2_object_motion_count;
extern const v2r_routine v2_object_sprites[];
extern const size_t v2_object_sprite_count;

#endif
