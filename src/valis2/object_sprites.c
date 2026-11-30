/*
 * The objects on the screen (objects.h): an object drawn as a block of
 * 16x16 sprites, the patterns of the items and of Yuko copied to the
 * pattern memory (PCG) frame after frame, and the sprites and patterns
 * cleared.
 *
 * A sprite is 4 words: X, Y, pattern and colour (pattern number in the low
 * byte, palette block in bits 8-11, flips in bits 14-15), priority (0:
 * hidden, 1 behind the backgrounds, 2 or 3 in front... as the video
 * controller has it). The engine fills sprite after sprite from
 * V_SPRITE_FIRST, a row of the block after the other, a pattern number of
 * the list V_PATTERN_LIST per sprite.
 */
#include "valis2/objects.h"

enum {
    BG_CONTROL = 0xEB0808,
    VIDEO_R2 = 0xE82600,        /* video controller: layers shown */
    SPRITE_PALETTES = 0xE82280, /* palette blocks 4 to 13 of the sprites */
    SPRITE_PALETTE_WORDS = 160,
    ITEM_SPRITE = 6,
    ITEM_PATTERN = 0x17,
    ITEM_PATTERN_LIST = 0x098F34,
    YUKO_PATTERN = 0x11, /* Yuko's six patterns, from her frames in text VRAM */
    YUKO_PATTERN_COUNT = 6,
    YUKO_SOURCE = 0xE51000
};

/* An OR into a sprite word (read back from the sprite memory). */
static void or16(v2r_ctx *r, uint32_t address, uint16_t bits)
{
    o_wr16(r, address, (uint16_t)(o_rd16(r, address) | bits));
}

/*
 * The block of the object (V_BLOCK_WIDTH x V_BLOCK_HEIGHT sprites) put at
 * V_SCREEN_X, V_SCREEN_Y, from sprite V_SPRITE_FIRST, in the colour bits,
 * palette and priority of the engine's variables.
 */
void object_draw_block(v2r_ctx *r)
{
    const uint16_t colour = o_rd16(r, V_SPRITE_COLOUR);
    const uint16_t palette = o_rd16(r, V_SPRITE_PALETTE);
    uint32_t list = o_rd32(r, V_PATTERN_LIST);
    uint8_t pattern = o_rd8(r, list++);
    uint16_t rows;
    uint32_t offset = 0;

    v2r_set_a(r, 0, SPRITES);
    v2r_set_d16(r, 3, colour);
    v2r_set_d16(r, 4, palette);
    o_wr16(r, V_DRAW_X, o_rd16(r, V_SCREEN_X));
    o_wr16(r, V_DRAW_Y, o_rd16(r, V_SCREEN_Y));
    rows = (uint16_t)(o_rd16(r, V_BLOCK_HEIGHT) - 1u);
    do {
        uint16_t columns = (uint16_t)(o_rd16(r, V_BLOCK_WIDTH) - 1u);

        do {
            uint32_t sprite;

            offset = (uint32_t)o_rd16(r, V_SPRITE_FIRST) << 3;
            sprite = (SPRITES + offset) & 0xFFFFFFu;
            o_wr16(r, sprite, o_rd16(r, V_DRAW_X));
            o_wr16(r, sprite + 2, o_rd16(r, V_DRAW_Y));
            o_wr16(r, sprite + 4, 0);
            or16(r, sprite + 4, colour);
            or16(r, sprite + 4, palette);
            or16(r, sprite + 4, pattern);
            o_wr16(r, sprite + 6, o_rd16(r, V_SPRITE_PRIORITY));
            pattern = o_rd8(r, list++);
            o_wr16(r, V_SPRITE_FIRST, (uint16_t)(o_rd16(r, V_SPRITE_FIRST) + 1u));
            o_wr16(r, V_DRAW_X, (uint16_t)(o_rd16(r, V_DRAW_X) + 16u));
        } while (columns-- != 0);
        o_wr16(r, V_DRAW_X, o_rd16(r, V_SCREEN_X));
        o_wr16(r, V_DRAW_Y, (uint16_t)(o_rd16(r, V_DRAW_Y) + 16u));
    } while (rows-- != 0);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_d(r, 2, offset);
    v2r_set_d(r, 5, pattern);
    v2r_set_a(r, 1, list);
}

/* An item drawn: one sprite (6), pattern $17, in its colour bits and palette. */
void object_item_sprite(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    const uint16_t offset = (uint16_t)(o_rd8(r, fields + F_COLOUR) * 2u);
    const uint16_t palette = (uint16_t)(o_rd8(r, fields + F_PALETTE) << 8);

    o_wr16(r, V_PCG_PATTERN, ITEM_PATTERN);
    o_wr16(r, V_SPRITE_FIRST, ITEM_SPRITE);
    o_wr16(r, V_BLOCK_WIDTH, 1);
    o_wr16(r, V_BLOCK_HEIGHT, 1);
    v2r_set_a(r, 0, fields);
    v2r_set_a(r, 1, V_COLOURS);
    o_wr16(r, V_SPRITE_COLOUR, o_rd16(r, plus_word(V_COLOURS, offset)));
    v2r_set_d(r, 0, palette);
    o_wr16(r, V_SPRITE_PALETTE, palette);
    o_wr32(r, V_PATTERN_LIST, ITEM_PATTERN_LIST);
    object_draw_block(r);
}

/*
 * The object's frame (in V_FRAME_NUMBER, its size W x H in V_FRAME_SIZE and
 * D2.w), the next one made current.
 */
void object_next_frame(v2r_ctx *r)
{
    const uint32_t fields = object_fields(r);
    const uint32_t size = (uint32_t)o_rd8(r, fields + F_WIDTH) * o_rd8(r, fields + F_HEIGHT);
    const uint8_t frame = o_rd8(r, fields + F_FRAME);
    const uint8_t next = (uint8_t)(frame + 1u);

    o_wr16(r, V_FRAME_SIZE, (uint16_t)size);
    o_wr16(r, V_FRAME_NUMBER, frame);
    o_wr8(r, fields + F_FRAME, next);
    if (next >= o_rd8(r, fields + F_FRAMES)) {
        o_wr8(r, fields + F_FRAME, 0);
    }
    v2r_set_d(r, 0, size);
    v2r_set_d(r, 1, frame);
    v2r_set_d16(r, 2, (uint16_t)size);
    v2r_set_d8(r, 3, next);
    v2r_set_a(r, 0, fields + F_HEIGHT + 1);
    v2r_set_a(r, 1, fields + F_FRAME);
    v2r_set_a(r, 2, fields + F_FRAMES);
}

/* A pattern copied: frame V_PCG_FRAME of V_PCG_SOURCE to pattern V_PCG_PATTERN. */
static void object_copy_pattern(v2r_ctx *r)
{
    const uint32_t from =
        (o_rd32(r, V_PCG_SOURCE) + (uint32_t)o_rd8(r, V_PCG_FRAME) * PATTERN_SIZE) & 0xFFFFFFu;
    const uint32_t offset = (uint32_t)o_rd16(r, V_PCG_PATTERN) * PATTERN_SIZE;
    const uint32_t to = (PCG + offset) & 0xFFFFFFu;
    /* Longs moved from one to the other in a row: about 5 cycles a word. */
    const unsigned cost = v2r_access_cost(r, 5);

    for (uint32_t i = 0; i < PATTERN_SIZE; i += 4) {
        o_wr32(r, to + i, o_rd32(r, from + i));
    }
    v2r_access_cost(r, cost);
    v2r_set_d(r, 0, offset);
    v2r_set_a(r, 0, from + PATTERN_SIZE);
    v2r_set_a(r, 1, to + PATTERN_SIZE);
}

/* The frame of the list V_PCG_LIST taken, the pattern copied. */
static void take_frame_and_copy(v2r_ctx *r)
{
    const uint32_t list = o_rd32(r, V_PCG_LIST);

    o_wr8(r, V_PCG_FRAME, o_rd8(r, list));
    o_wr32(r, V_PCG_LIST, list + 1);
    v2r_set_a(r, 0, list + 1);
}

/* V_PCG_COUNT patterns of an item copied, frame numbers from V_PCG_LIST, to V_PCG_PATTERN on. */
void object_item_patterns(v2r_ctx *r)
{
    const uint32_t high = v2r_d(r, 0) & 0xFFFF0000u;
    uint16_t count = (uint16_t)(o_rd16(r, V_PCG_COUNT) - 1u);

    do {
        take_frame_and_copy(r);
        object_copy_pattern(r);
        v2r_set_d(r, 0, high | count);
        o_wr16(r, V_PCG_PATTERN, (uint16_t)(o_rd16(r, V_PCG_PATTERN) + 1u));
    } while (count-- != 0);
    v2r_set_d(r, 0, high | 0xFFFFu);
}

/* Yuko's six patterns of the frame copied from text VRAM to patterns $11-$16. */
void object_yuko_patterns(v2r_ctx *r)
{
    o_wr16(r, V_PCG_PATTERN, YUKO_PATTERN);
    o_wr32(r, V_PCG_SOURCE, YUKO_SOURCE);
    for (unsigned i = 0; i < YUKO_PATTERN_COUNT; ++i) {
        take_frame_and_copy(r);
        object_copy_pattern(r);
        o_wr16(r, V_PCG_PATTERN, (uint16_t)(o_rd16(r, V_PCG_PATTERN) + 1u));
    }
}

/* The sprites shown again (the BG hidden) and all 128 cleared. */
static void sprites_clear(v2r_ctx *r)
{
    o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) & 0xFDFFu));
    o_wr16(r, VIDEO_R2, (uint16_t)(o_rd16(r, VIDEO_R2) | 0x40u));
    for (uint32_t i = 0; i < 128u * SPRITE_SIZE; i += 2) {
        o_wr16(r, SPRITES + i, 0);
    }
    v2r_set_a(r, 0, SPRITES + 128u * SPRITE_SIZE);
    v2r_set_d(r, 1, 0);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* Likewise, with the pattern memory and the sprite palette blocks 4-13 cleared. */
static void patterns_clear(v2r_ctx *r)
{
    o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) & 0xFDFFu));
    o_wr16(r, VIDEO_R2, (uint16_t)(o_rd16(r, VIDEO_R2) | 0x40u));
    for (uint32_t i = 0; i < 256u * PATTERN_SIZE; i += 2) {
        o_wr16(r, PCG + i, 0);
    }
    for (uint32_t i = 0; i < SPRITE_PALETTE_WORDS; ++i) {
        o_wr16(r, SPRITE_PALETTES + 2u * i, 0);
    }
    v2r_set_a(r, 0, SPRITE_PALETTES + 2u * SPRITE_PALETTE_WORDS);
    v2r_set_d(r, 1, 0);
    v2r_set_d16(r, 0, 0xFFFF);
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_object_sprites[] = {
    S(0x082DCA, sprites_clear),        S(0x082DEE, patterns_clear),
    S(0x0846B0, object_item_sprite),   S(0x084D44, object_next_frame),
    S(0x0856CE, object_draw_block),    S(0x085770, object_item_patterns),
    S(0x0857A2, object_yuko_patterns), S(0x085A9E, object_copy_pattern),
};

const size_t v2_object_sprite_count = sizeof v2_object_sprites / sizeof v2_object_sprites[0];
