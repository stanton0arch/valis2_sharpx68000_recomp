/*
 * VAL1's object engine (objects.h): the slots, the objects spawned, the
 * frame of every object and the steps of its script.
 */
#include "valis2/objects.h"

#include "valis2/gameplay.h"

enum {
    V_EVENT_TYPE = 0x098EE8, /* word: the type of the event object of the act */
    BANK_HEADER = 0x200,     /* a bank's table of offsets, then its scripts */
    STEP_SIZE = 16,
    COPIED_FIELDS = 800, /* bytes of the parent's fields an object spawned after it takes */
    SHOT_COUNT = 200,
    SHOT_SIZE = 8,
    NUMBER_COUNT = 500,
    COMMAND_TABLE = 0x083186, /* 50 handlers of the steps of kind 0 */
    ACTION_TABLE = 0x08324E,  /* 21 handlers of the steps of kind 1 */
    SUPER_ENTER = 0x08C2AE,   /* _B_SUPER in, then out */
    SUPER_LEAVE = 0x08C2C4
};

/* The bank of scripts of a range of types. */
typedef struct bank {
    uint16_t first;  /* the first type of the bank */
    uint32_t base;   /* where the bank starts */
    uint32_t loaded; /* word set when the bank is there */
} bank;

static const bank k_banks[] = {
    {0x01, 0x0ACAD6, V_BANK_LOW},  {0x1F, 0xE08000, V_BANK_TEXT}, {0x32, 0x0A4AD6, V_BANK_MAIN},
    {0xC9, 0x0A2ACE, V_BANK_HIGH}, {0xF1, 0x0A3ECE, V_BANK_MAIN},
};

/* The step of the object running: V_STEP, V_FIELDS. Leaves A0 on the step, A1 on the fields. */
static void object_locate_step(v2r_ctx *r)
{
    const uint32_t slot = o_rd32(r, V_SLOT);
    const uint16_t step = o_rd16(r, slot + SLOT_STEP);
    const uint32_t at = (o_rd32(r, V_SCRIPT) + (uint32_t)step * STEP_SIZE) & 0xFFFFFFu;

    o_wr32(r, V_STEP, at);
    o_wr32(r, V_FIELDS, slot + SLOT_FIELDS);
    v2r_set_d(r, 0, (uint32_t)step * STEP_SIZE);
    v2r_set_a(r, 0, at);
    v2r_set_a(r, 1, slot + SLOT_FIELDS);
}

void object_step_next(v2r_ctx *r)
{
    const uint32_t step = o_rd32(r, V_SLOT) + SLOT_STEP;

    o_wr16(r, step, (uint16_t)(o_rd16(r, step) + 1u));
    v2r_set_a(r, 1, step);
}

void object_step_again(v2r_ctx *r)
{
    const uint32_t step = o_rd32(r, V_SLOT) + SLOT_STEP;

    o_wr16(r, step, (uint16_t)(o_rd16(r, step) - 1u));
    v2r_set_a(r, 1, step);
}

void object_ends(v2r_ctx *r)
{
    o_wr16(r, V_OBJECT_ENDS, 0xFF);
}

/* The handler of a step, from the table the game reads (the translated code if not rewritten). */
static void run_handler(v2r_ctx *r, uint32_t handler)
{
    for (size_t i = 0; i < v2_object_command_count; ++i) {
        if (v2_object_commands[i].entry == handler) {
            v2_object_commands[i].run(r);
            return;
        }
    }
    v2r_call(r, handler);
}

/* A step of kind 0 or 1: its handler (A0 on its arguments), then the next step. */
static void object_handle_step(v2r_ctx *r, uint32_t table)
{
    const uint32_t step = o_rd32(r, V_STEP);
    const uint8_t number = o_rd8(r, step + 1);
    const uint32_t handler = o_rd32(r, plus_word(table, (uint16_t)(number * 4u)));

    o_wr16(r, V_LOOPED, 0);
    v2r_set_d(r, 0, (uint32_t)number * 4u);
    v2r_set_a(r, 0, step + 2);
    v2r_set_a(r, 2, handler);
    run_handler(r, handler);
    object_step_next(r);
}

static void object_command(v2r_ctx *r)
{
    object_handle_step(r, COMMAND_TABLE);
}

static void object_action(v2r_ctx *r)
{
    object_handle_step(r, ACTION_TABLE);
}

/*
 * The entry of the table of shots whose number is V_SHOT_TO_FREE cleared
 * (the search looks at the entries in use only).
 */
void object_free_shot(v2r_ctx *r)
{
    uint32_t at = V_SHOTS - SHOT_SIZE;
    uint16_t count = SHOT_COUNT - 1;

    for (;;) {
        at += SHOT_SIZE;
        if (o_rd16(r, at) == 0) {
            if (count-- == 0) {
                break; /* every entry looked at */
            }
            continue;
        }
        v2r_set_d16(r, 1, o_rd16(r, V_SHOT_TO_FREE));
        if (o_rd16(r, at) == o_rd16(r, V_SHOT_TO_FREE)) {
            for (unsigned i = 0; i < 4; ++i) {
                o_wr16(r, at + 2u * i, 0);
            }
            at += SHOT_SIZE;
            break;
        }
        if (count-- == 0) {
            break;
        }
    }
    v2r_set_d16(r, 0, count);
    v2r_set_a(r, 0, at);
}

/*
 * The steps of the object running, from the one it is at: the commands
 * (kind 0) one after the other, up to an action (kind 1), which ends its
 * frame; any other kind ends its script and frees its slot (a shot's entry
 * freed too), as does an object ended by a step.
 */
static void object_steps(v2r_ctx *r)
{
    for (;;) {
        uint32_t step;
        uint8_t kind;

        object_locate_step(r);
        o_wr16(r, V_OBJECT_ENDS, 0);
        o_wr16(r, V_OBJECT_RUNS, 0xFF);
        step = o_rd32(r, V_STEP);
        kind = o_rd8(r, step);
        v2r_set_a(r, 0, step + 1);
        v2r_set_d8(r, 0, kind);
        if (kind == 0) {
            object_command(r);
            if (o_rd16(r, V_OBJECT_ENDS) == 0) {
                continue;
            }
        } else if (kind == 1) {
            if (gameplay_skips_step(r)) {
                continue; /* the crouch of an enhanced jump */
            }
            object_action(r);
            if (o_rd16(r, V_OBJECT_ENDS) == 0) {
                return;
            }
        } else {
            const uint32_t fields = o_rd32(r, V_FIELDS);

            v2r_set_a(r, 1, fields);
            if (o_rd8(r, fields + F_KIND) == 3) {
                o_wr16(r, V_SHOT_TO_FREE, o_rd16(r, fields + F_SHOT));
                object_free_shot(r);
            }
        }
        {
            const uint32_t slot = o_rd32(r, V_FIELDS) - SLOT_FIELDS;

            v2r_set_a(r, 1, slot);
            o_wr16(r, slot + SLOT_TYPE, 0);
            o_wr16(r, V_OBJECT_RUNS, 0);
        }
        return;
    }
}

/*
 * The frame of the object in V_SLOT: its script found in the bank of its
 * type (nothing if the bank is not there), then its steps.
 */
static void object_run(v2r_ctx *r)
{
    const uint32_t slot = o_rd32(r, V_SLOT);
    const uint16_t type = o_rd16(r, slot + SLOT_TYPE);
    const bank *b = &k_banks[0];
    uint32_t table;
    uint16_t offset;

    v2r_set_a(r, 1, slot + SLOT_STEP);
    v2r_set_d16(r, 0, type);
    if (type >= 0x1F) {
        if (o_rd16(r, V_STEPS_RESET) != 0) {
            o_wr16(r, slot + SLOT_STEP, 0);
        }
        for (size_t i = 1; i < sizeof k_banks / sizeof k_banks[0]; ++i) {
            if (type >= k_banks[i].first) {
                b = &k_banks[i];
            }
        }
    }
    if (o_rd16(r, b->loaded) == 0) {
        return;
    }
    table = b->base + BANK_HEADER;
    offset = o_rd16(r, plus_word(table, (uint16_t)((uint16_t)(type - b->first) * 2u)));
    offset = (uint16_t)(offset << 8 | offset >> 8);
    v2r_set_d16(r, 0, offset);
    o_wr32(r, V_SCRIPT, plus_word(table, offset));
    object_steps(r);
    if (b->first == 0x01) {
        o_wr16(r, V_EVENT_RUNS, o_rd16(r, V_OBJECT_RUNS));
    }
}

/*
 * The sprites from V_SPRITE_NEXT to 128 hidden (priority 0), once the
 * objects have taken theirs: the last one cleared is past the 128 sprites
 * (a word of the registers that follow them).
 */
static void objects_hide_sprites(v2r_ctx *r)
{
    uint16_t next;
    uint16_t count;
    uint16_t offset = 0;
    uint32_t at = 0;

    if (o_rd16(r, V_BANK_MAIN) == 0 && o_rd16(r, V_BANK_HIGH) == 0) {
        return;
    }
    next = o_rd16(r, V_SPRITE_NEXT);
    count = (uint16_t)(0x80u - next);
    v2r_set_d16(r, 1, next);
    v2r_set_d16(r, 0, count);
    if ((int16_t)count < 0) {
        return;
    }
    do {
        offset = (uint16_t)((uint16_t)(count + o_rd16(r, V_SPRITE_NEXT)) << 3);
        at = plus_word(SPRITES, offset);
        o_wr16(r, at + 6, 0);
    } while (count-- != 0);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, offset);
    v2r_set_a(r, 0, at);
}

/* The frame of every object, slot after slot, then the sprites left hidden. */
void objects_run(v2r_ctx *r)
{
    uint32_t slot = OBJECT_SLOTS;
    uint16_t count = OBJECT_SLOT_COUNT - 1;

    o_wr16(r, V_SPRITE_NEXT, 36);
    o_wr16(r, V_YUKO_RAN, 0);
    v2r_set_d16(r, 0, count);
    v2r_set_a(r, 0, slot);
    for (;;) {
        if (o_rd16(r, slot + SLOT_TYPE) != 0) {
            const uint32_t d0 = v2r_d(r, 0);

            o_wr32(r, V_SLOT, slot);
            object_run(r);
            v2r_set_d(r, 0, d0);
            v2r_set_a(r, 0, slot);
        }
        slot += OBJECT_SLOT_SIZE;
        v2r_set_a(r, 0, slot);
        v2r_set_d16(r, 0, --count);
        if (count == 0xFFFF) {
            break;
        }
    }
    objects_hide_sprites(r);
}

/* The parent's fields copied into the object spawned (fields at A0), if asked for. */
static void object_copy_parent(v2r_ctx *r)
{
    const uint32_t to = v2r_a(r, 0);
    const uint32_t from = o_rd32(r, V_SPAWN_PARENT) + SLOT_FIELDS;

    if (o_rd16(r, V_SPAWN_COPY) == 0) {
        return;
    }
    for (uint32_t i = 0; i < COPIED_FIELDS; i += 4) {
        o_wr32(r, to + i, o_rd32(r, from + i));
    }
    v2r_set_a(r, 3, to + COPIED_FIELDS);
    v2r_set_a(r, 1, from + COPIED_FIELDS);
    v2r_set_d16(r, 0, 0xFFFF);
}

/*
 * An object of type V_SPAWN_TYPE put in the first free slot from A0 on (D0.w
 * more slots looked at): its fields set (or copied from its parent), at
 * V_SPAWN_X, V_SPAWN_Y, going along V_SPAWN_DIRECTION, numbered
 * V_SPAWN_NUMBER. Leaves A0 on its fields (past the slots looked at if none
 * was free).
 */
static void object_spawn_from(v2r_ctx *r, uint32_t slot, uint16_t count)
{
    static const struct {
        uint8_t field, value;
    } k_flags[] = {{F_MOVE_PERIOD, 0}, {F_ANIM_PERIOD, 1}, {F_FLAG_A4, 1}, {F_REMAINS, 0},
                   {F_FLAG_A8, 0},     {F_IN_FRONT, 1},    {F_SOLID, 1},   {F_FLAG_B4, 0},
                   {F_STAYS, 0},       {F_DYING, 0},       {F_IMMUNE, 0},  {F_HIT, 0}};
    uint32_t fields;

    v2r_set_a(r, 0, slot);
    v2r_set_d16(r, 0, count);
    for (;;) {
        if (o_rd16(r, slot + SLOT_TYPE) == 0) {
            break;
        }
        slot += OBJECT_SLOT_SIZE;
        v2r_set_a(r, 0, slot);
        v2r_set_d16(r, 0, --count);
        if (count == 0xFFFF) {
            return; /* no free slot */
        }
    }
    o_wr32(r, V_SPAWNED, slot);
    gameplay_object_spawned(slot);
    o_wr16(r, slot + SLOT_TYPE, o_rd16(r, V_SPAWN_TYPE));
    o_wr16(r, slot + SLOT_STEP, 0);
    fields = slot + SLOT_FIELDS;
    v2r_set_a(r, 0, fields);
    for (size_t i = 0; i < sizeof k_flags / sizeof k_flags[0]; ++i) {
        o_wr8(r, fields + k_flags[i].field, k_flags[i].value);
    }
    object_copy_parent(r);
    o_wr8(r, fields + F_HEALTH_MAX, 0);
    o_wr16(r, fields + F_HEALTH, 0);
    o_wr16(r, fields + F_ON_STATUS_BAR, 0);
    o_wr16(r, fields + F_MOVE_COUNT, 0);
    o_wr16(r, fields + F_TIME_LEFT, 0xFFFF);
    o_wr8(r, fields + F_ANIMATED, 0xFF);
    o_wr16(r, fields + F_X, o_rd16(r, V_SPAWN_X));
    o_wr16(r, fields + F_Y, o_rd16(r, V_SPAWN_Y));
    o_wr8(r, fields + F_DIRECTION, o_rd8(r, V_SPAWN_DIRECTION));
    o_wr16(r, fields + F_NUMBER, o_rd16(r, V_SPAWN_NUMBER));
}

/* An object spawned in the first free slot. */
void object_spawn(v2r_ctx *r)
{
    o_wr16(r, V_SPAWN_COPY, 0);
    object_spawn_from(r, OBJECT_SLOTS, OBJECT_SLOT_COUNT - 1);
}

/* An object spawned in the first free slot after V_SPAWN_PARENT, with the parent's fields. */
void object_spawn_after(v2r_ctx *r)
{
    const uint32_t parent = o_rd32(r, V_SPAWN_PARENT);
    const uint32_t index = ((parent - OBJECT_SLOTS) & 0xFFFFFFFFu) >> 10;
    const uint16_t after = (uint16_t)(index + 1u);
    const uint16_t left = (uint16_t)(0x3Fu - after);

    v2r_set_d(r, 1, left);
    o_wr16(r, V_SPAWN_COPY, 0xFF);
    v2r_set_d(r, 0, (index & 0xFFFF0000u) | (uint16_t)(left - 1u));
    object_spawn_from(r, plus_word(parent, OBJECT_SLOT_SIZE), (uint16_t)(left - 1u));
}

/* Every slot cleared (all of plane 3), in supervisor mode. */
static void objects_clear(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    for (uint32_t i = 0; i < 16u * OBJECT_SLOT_SIZE * 4u; i += 4) {
        o_wr32(r, OBJECT_SLOTS + i, 0);
    }
    v2r_set_a(r, 0, OBJECT_SLOTS + 16u * OBJECT_SLOT_SIZE * 4u);
    v2r_set_d(r, 1, 0);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_call(r, SUPER_LEAVE);
}

/* The list of the numbers of the objects met cleared. */
static void object_numbers_clear(v2r_ctx *r)
{
    for (uint32_t i = 0; i < NUMBER_COUNT; ++i) {
        o_wr16(r, V_NUMBERS + 2u * i, 0);
    }
    v2r_set_a(r, 0, V_NUMBERS + 2u * NUMBER_COUNT);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* The event object of the act removed. */
void event_remove(v2r_ctx *r)
{
    const uint32_t slot = o_rd32(r, V_EVENT_SLOT);

    v2r_set_a(r, 0, slot);
    o_wr16(r, slot + SLOT_TYPE, 0);
    o_wr16(r, V_EVENT_RUNS, 0);
}

/* The object of the event spawned (a routine of its own that calls object_spawn). */
static void event_spawn_object(v2r_ctx *r)
{
    object_spawn(r);
}

/* The event object of the act (type V_EVENT_TYPE) spawned. */
void event_spawn(v2r_ctx *r)
{
    o_wr16(r, V_SPAWN_TYPE, o_rd16(r, V_EVENT_TYPE));
    event_spawn_object(r);
    o_wr16(r, V_EVENT_RUNS, 0xFF);
    o_wr32(r, V_EVENT_SLOT, o_rd32(r, V_SPAWNED));
}

#define O(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}
/* An enemy's status bar gauge of no segment draws 65536 of them: a larger budget. */
#define HUGE(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 1500000000u, false, false}

const v2r_routine v2_objects_table[] = {
    O(0x082BCE, event_spawn),          O(0x082BF2, event_spawn_object),
    O(0x082BF6, event_remove),         O(0x082C0A, object_spawn_after),
    O(0x082C3C, object_spawn),         O(0x082D00, object_copy_parent),
    O(0x082D24, objects_clear),        HUGE(0x082E2A, objects_run),
    O(0x082E58, objects_hide_sprites), HUGE(0x082F10, object_run),
    O(0x083092, object_locate_step),   HUGE(0x08311E, object_command),
    O(0x083146, object_action),        O(0x08316E, object_step_next),
    O(0x08317A, object_step_again),    O(0x083304, object_free_shot),
    O(0x083718, object_numbers_clear), O(0x084DCA, object_ends),
};

const size_t v2_objects_table_count = sizeof v2_objects_table / sizeof v2_objects_table[0];
