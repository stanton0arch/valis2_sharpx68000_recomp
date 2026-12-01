/*
 * The files of an act and what is made of them (act.h): Yuko's patterns and
 * the weapons', the scripts of the objects, the map of the scene, the
 * objects' patterns and palettes, the blocks of the map shown on BG1, and
 * the messages printed on the screen (game over...).
 *
 * The files are read by number (load_file) with an extension that tells
 * their kind: JDT Yuko's patterns for a suit, A68 packed pictures, XPA
 * palettes, MOV scripts, SPD and SPA sprites and their palette, AMD the map,
 * ADT the objects' patterns. Most are packed (LZSS) and unpacked to DOTS.
 */
#include "lang/texts.h"
#include "valis2/act.h"

enum {
    V_FILE_NUMBER = 0x090F24,
    V_FILE_EXTENSION = 0x091072,
    V_FILE_ADDRESS = 0x09106E,
    V_UNPACK_FROM = 0x09FB70,
    V_UNPACK_TO = 0x09FB6C,
    V_UNPACK_FLAG = 0x09FB74,
    DOTS = 0x0D5A6E,
    READ_AREA = 0x0F3A6E,
    YUKO_STARTS = 0x085B3E, /* (x, y) by scene */
    V_SUIT = 0x09A0E4,      /* word: Yuko's suit (the file of her patterns, from 1) */
    V_FILE_LOADED = 0x09A0E0,
    YUKO_PATTERNS = 0xE51000,  /* text VRAM: Yuko's patterns, copied to the PCG each frame */
    PALETTES = 0x0AC2D6,       /* 16 colours a block, kept for the sprites */
    V_PALETTE_FROM = 0x09A0DC, /* words: the block of PALETTES and of the palette */
    V_PALETTE_TO = 0x09A0DE,
    TEXT_PALETTE = 0xE82200,
    WEAPON_PATTERNS = 0x0A0AC6, /* $600 bytes a weapon */
    WEAPON_PALETTES = 0x0A2A06, /* $20 bytes a weapon */
    WEAPON_SCRIPTS = 0xE0B400,  /* text VRAM: $DAC bytes a weapon */
    WEAPON_SCRIPT = 0x0A2ACE,
    PCG_WEAPON = 0xEB8C00,
    BG_CONTROL = 0xEB0808,
    V_MESSAGE = 0x099056, /* word: the message printed */
    MESSAGES = 0x09905E,  /* longs: the messages, six lines of $1F bytes each */
    V_LINE_TEXT = 0x099052,
    V_LINE_COLUMN = 0x099058,
    V_LINE_ROW = 0x09905A,
    V_LINE_COLOUR = 0x09905C,
    CURSOR_OFF = 0x08C2A8,
    MAP_AREA = 0xE15000, /* text VRAM: the map of the scene */
    V_MAP_SIZE = 0x0A4ACE,
    V_PATTERNS_SIZE = 0x0A4AD2,
    OBJECT_PATTERNS = 0x0A4AD6,
    V_PCG_SIZE = 0x09A0D0,
    V_PCG_DONE = 0x09A0D4,
    V_PALETTE_SIZE = 0x09A0D8,
    V_ADT_NUMBER = 0x098EDC,
    PCG_CLEAR = 0x086152,
    PCG_COPY = 0x086100,
    PCG_CLEAR_PATTERN = 0x08630C,
    PCG_BLOCK = 0x086328,
    V_BLOCK_PATTERN = 0x09A0EE,
    V_BLOCK_PICTURE = 0x09A0E6,
    GRAVITY_SCRIPTS = 0x0ACAD6,
    SCRIPTS_1E = 0x0A3ECE,
    SCRIPTS_BE = 0xE08000,
    SPRITES_BE = 0xE5A000,
    EXT_JDT = 0x4A445420,
    EXT_A68 = 0x41363820,
    EXT_XPA = 0x58504120,
    EXT_MOV = 0x4D4F5620,
    EXT_SPD = 0x53504420,
    EXT_SPA = 0x53504120,
    EXT_AMD = 0x414D4420,
    EXT_ADT = 0x41445420
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return o_rd16(r, address);
}

static uint32_t rd32(v2r_ctx *r, uint32_t address)
{
    return o_rd32(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    o_wr16(r, address, value);
}

static void wr32(v2r_ctx *r, uint32_t address, uint32_t value)
{
    o_wr32(r, address, value);
}

static uint32_t plus_signed(uint32_t address, uint32_t d0)
{
    return address + (uint32_t)(int32_t)(int16_t)(uint16_t)d0;
}

/* File number, of extension (and attribute), read to address. */
static void load(v2r_ctx *r, uint16_t number, uint32_t extension, uint32_t address)
{
    wr16(r, V_FILE_NUMBER, number);
    wr32(r, V_FILE_EXTENSION, extension);
    wr32(r, V_FILE_ADDRESS, address);
    load_file(r);
}

/* Packed data at from unpacked to to. */
static void unpack(v2r_ctx *r, uint32_t from, uint32_t to)
{
    wr32(r, V_UNPACK_FROM, from);
    wr32(r, V_UNPACK_TO, to);
    wr16(r, V_UNPACK_FLAG, 0xFF);
    unpack_picture(r);
}

/* Bytes copied, a long count (SUBQ.L, BNE); A0 and A1 left past them. */
static void copy_bytes(v2r_ctx *r, uint32_t from, uint32_t to, uint32_t count)
{
    do {
        o_wr8(r, to++, o_rd8(r, from++));
    } while (--count != 0);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
}

/* Yuko's place at the start of the scene. */
static void yuko_start_position(v2r_ctx *r)
{
    const uint32_t d0 =
        (v2r_d(r, 0) & 0xFFFF0000u) | (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) << 2);
    const uint32_t entry = plus_signed(YUKO_STARTS, d0);

    v2r_set_d(r, 0, d0);
    wr16(r, V_YUKO_X, rd16(r, entry));
    wr16(r, V_YUKO_Y, rd16(r, entry + 2u));
    v2r_set_a(r, 0, entry + 4u);
    wr16(r, V_YUKO_Y, (uint16_t)(rd16(r, V_YUKO_Y) - 0x10u));
}

/* A line of a message printed by the console (IOCS). */
static void message_line(v2r_ctx *r)
{
    v2r_set_d16(r, 1, rd16(r, V_LINE_COLUMN));
    v2r_set_d16(r, 2, rd16(r, V_LINE_ROW));
    v2r_iocs(r, 0x23); /* _B_LOCATE */
    v2r_set_d16(r, 1, rd16(r, V_LINE_COLOUR));
    v2r_iocs(r, 0x22); /* _B_COLOR */
    v2r_set_a(r, 1, rd32(r, V_LINE_TEXT));
    v2r_iocs(r, 0x21); /* _B_PRINT */
}

/*
 * Message V_MESSAGE: its six lines from row 5, column 1, colour 1; the cursor
 * off. The language's lines when it replaced the message (lang/texts.h).
 */
static void show_message(v2r_ctx *r)
{
    const uint16_t number = rd16(r, V_MESSAGE);
    const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | (uint16_t)(number << 2);
    uint32_t line = rd32(r, plus_signed(MESSAGES, d0));

    if (number < V2_TEXT_MESSAGES && v2_text_replaced(V2_TEXT_MESSAGE_FIRST + number)) {
        line = v2_text_at(V2_TEXT_MESSAGE_FIRST + number);
    }
    wr16(r, V_LINE_COLUMN, 1);
    wr16(r, V_LINE_ROW, 5);
    wr16(r, V_LINE_COLOUR, 1);
    for (int16_t n = 5; n >= 0; --n) {
        wr32(r, V_LINE_TEXT, line);
        message_line(r);
        wr16(r, V_LINE_ROW, (uint16_t)(rd16(r, V_LINE_ROW) + 1u));
        line += 0x1Fu;
    }
    v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | 0xFFFFu);
    v2r_set_a(r, 0, line);
    v2r_call(r, CURSOR_OFF);
}

/* Text palette block 15 all white. */
static void palette_15_white(v2r_ctx *r)
{
    for (unsigned i = 0; i < 16; ++i) {
        o_wr16(r, TEXT_PALETTE + 0x1E0u + 2u * i, 0xFFFF);
    }
    v2r_set_a(r, 0, TEXT_PALETTE + 0x200u);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* Block V_PALETTE_FROM of PALETTES copied to text palette block V_PALETTE_TO. */
static void palette_block(v2r_ctx *r)
{
    const uint32_t from = PALETTES + (uint32_t)rd16(r, V_PALETTE_FROM) * 0x10u;
    const uint32_t to = TEXT_PALETTE + (uint32_t)rd16(r, V_PALETTE_TO) * 0x20u;

    for (unsigned i = 0; i < 16; ++i) {
        o_wr16(r, to + 2u * i, rd16(r, from + 2u * i));
    }
    v2r_set_a(r, 0, from + 0x20u);
    v2r_set_a(r, 1, to + 0x20u);
    v2r_set_d(r, 0, ((uint32_t)rd16(r, V_PALETTE_TO) * 0x20u & 0xFFFF0000u) | 0xFFFFu);
}

/* The patterns of the weapon held put in the PCG (BG off meanwhile), its palette in block 3. */
static void weapon_patterns(v2r_ctx *r)
{
    uint32_t d0 = (uint32_t)(uint16_t)(rd16(r, V_WEAPON) - 1u) * 0x600u;
    uint32_t from = plus_signed(WEAPON_PATTERNS, d0);

    for (unsigned i = 0; i < 0x300; ++i) {
        if (i == 0) {
            o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) & 0xFDFFu));
        }
        o_wr16(r, PCG_WEAPON + 2u * i, rd16(r, from + 2u * i));
    }
    o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) | 0x200u));
    d0 = (uint16_t)((uint16_t)(rd16(r, V_WEAPON) - 1u) << 5);
    from = plus_signed(WEAPON_PALETTES, d0);
    for (unsigned i = 0; i < 16; ++i) {
        wr16(r, PALETTES + 2u * i, rd16(r, from + 2u * i));
    }
    v2r_set_d(r, 0, 0xFFFF);
    v2r_set_a(r, 0, from + 0x20u);
    v2r_set_a(r, 1, PALETTES + 0x20u);
    wr16(r, V_PALETTE_FROM, 0);
    wr16(r, V_PALETTE_TO, 3);
    palette_block(r);
}

/* The script of the weapon held copied from text VRAM (none without a weapon). */
static void weapon_script(v2r_ctx *r)
{
    const uint16_t weapon = rd16(r, V_WEAPON);
    uint32_t from;

    v2r_set_d16(r, 0, weapon);
    if (weapon == 0) {
        return;
    }
    v2r_set_d(r, 0, (uint32_t)(uint16_t)(weapon - 1u) * 0xDACu);
    from = WEAPON_SCRIPTS + v2r_d(r, 0);
    for (unsigned i = 0; i < 0x6D6; ++i) {
        wr16(r, WEAPON_SCRIPT + 2u * i, rd16(r, from + 2u * i));
    }
    v2r_set_a(r, 0, from + 2u * 0x6D6);
    v2r_set_a(r, 1, WEAPON_SCRIPT + 2u * 0x6D6);
    v2r_set_d16(r, 1, 0xFFFF);
}

/* The weapon held shown: its patterns, palette and script. */
static void weapon_shown(v2r_ctx *r)
{
    weapon_patterns(r);
    weapon_script(r);
}

/* Scripts $1E. */
static void load_scripts_1e(v2r_ctx *r)
{
    load(r, 0x1E, EXT_MOV, SCRIPTS_1E);
}

static void load_scripts_start(v2r_ctx *r)
{
    load_scripts_1e(r);
}

/*
 * Yuko's patterns for her suit (JDT, suit + 1): its palette (32 bytes after
 * the packed patterns) in block 1, the patterns unpacked into text VRAM.
 */
static void load_suit(v2r_ctx *r)
{
    uint32_t packed_size;

    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_SUIT) + 1u));
    load(r, (uint16_t)v2r_d(r, 0), EXT_JDT, READ_AREA);
    packed_size = rd32(r, READ_AREA);
    v2r_set_d(r, 1, packed_size);
    v2r_set_d(r, 2, rd32(r, READ_AREA + 4u));
    for (unsigned i = 0; i < 0x20; ++i) {
        o_wr8(r, PALETTES + i, o_rd8(r, READ_AREA + 8u + packed_size + i));
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, READ_AREA + 8u);
    wr32(r, V_UNPACK_FROM, READ_AREA + 8u);
    wr32(r, V_UNPACK_TO, DOTS);
    wr16(r, V_UNPACK_FLAG, 0xFF);
    v2r_call(r, SUPER_ENTER);
    unpack_picture(r);
    for (unsigned i = 0; i < 0x2000; ++i) {
        wr32(r, YUKO_PATTERNS + 4u * i, rd32(r, DOTS + 4u * i));
    }
    v2r_set_a(r, 0, DOTS + 0x8000u);
    v2r_set_a(r, 1, YUKO_PATTERNS + 0x8000u);
    v2r_set_d(r, 0, 0);
    wr16(r, V_PALETTE_FROM, 0);
    wr16(r, V_PALETTE_TO, 1);
    palette_block(r);
    v2r_call(r, SUPER_LEAVE);
}

/* The weapons' patterns (A68 $14, unpacked) and palettes (XPA $14). */
static void load_weapons(v2r_ctx *r)
{
    load(r, 0x14, EXT_A68, READ_AREA);
    unpack(r, READ_AREA, DOTS);
    for (unsigned i = 0; i < 0x780; ++i) {
        wr32(r, WEAPON_PATTERNS + 4u * i, rd32(r, DOTS + 4u * i));
    }
    v2r_set_a(r, 0, DOTS + 4u * 0x780);
    v2r_set_a(r, 1, WEAPON_PATTERNS + 4u * 0x780);
    v2r_set_d16(r, 0, 0xFFFF);
    load(r, 0x14, EXT_XPA, WEAPON_PALETTES);
}

/* The weapons' scripts (MOV $15-$19) kept in text VRAM. */
static void load_weapon_scripts(v2r_ctx *r)
{
    for (uint16_t n = 0; n < 5; ++n) {
        const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | n;
        uint32_t to;

        v2r_set_d16(r, 0, (uint16_t)(n + 0x15u));
        load(r, (uint16_t)(n + 0x15u), EXT_MOV, DOTS);
        v2r_set_d(r, 0, d0);
        to = WEAPON_SCRIPTS + (uint32_t)n * 0xDACu;
        for (unsigned i = 0; i < 0x6D6; ++i) {
            wr16(r, to + 2u * i, rd16(r, DOTS + 2u * i));
        }
        v2r_set_d(r, 1, ((uint32_t)n * 0xDACu & 0xFFFF0000u) | 0xFFFFu);
        v2r_set_a(r, 0, DOTS + 2u * 0x6D6);
        v2r_set_a(r, 1, to + 2u * 0x6D6);
        v2r_set_d16(r, 0, (uint16_t)(n + 1u));
    }
}

/* The sprites $BE (SPD, into text VRAM) and their palette (SPA, block 2). */
static void load_sprites_be(v2r_ctx *r)
{
    wr16(r, V_FILE_NUMBER, 0xBE);
    wr32(r, V_FILE_EXTENSION, EXT_SPD);
    wr32(r, V_FILE_ADDRESS, SPRITES_BE);
    v2r_call(r, SUPER_ENTER);
    load_file(r);
    load(r, 0xBE, EXT_SPA, PALETTES);
    wr16(r, V_PALETTE_FROM, 0);
    wr16(r, V_PALETTE_TO, 2);
    palette_block(r);
    v2r_call(r, SUPER_LEAVE);
}

/* The scripts $BE into text VRAM. */
static void load_scripts_be(v2r_ctx *r)
{
    wr16(r, V_FILE_NUMBER, 0xBE);
    wr32(r, V_FILE_EXTENSION, EXT_MOV);
    wr32(r, V_FILE_ADDRESS, SCRIPTS_BE);
    v2r_call(r, SUPER_ENTER);
    load_file(r);
    v2r_call(r, SUPER_LEAVE);
}

static void load_be(v2r_ctx *r)
{
    load_sprites_be(r);
    load_scripts_be(r);
}

/* The map's area of text VRAM cleared ($B000 bytes). */
static void map_clear(v2r_ctx *r)
{
    for (unsigned i = 0; i < 0x2C00; ++i) {
        wr32(r, MAP_AREA + 4u * i, 0);
    }
    v2r_set_a(r, 0, MAP_AREA + 0xB000u);
    v2r_set_d(r, 1, 0);
    v2r_set_d(r, 0, 0xFFFF);
}

/* The scene's map (AMD $C8 + scene): unpacked into text VRAM, its size in the file's header. */
static void load_map(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    map_clear(r);
    v2r_call(r, SUPER_LEAVE);
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_STAGE) + 0xC8u));
    load(r, (uint16_t)v2r_d(r, 0), EXT_AMD, READ_AREA);
    v2r_call(r, SUPER_ENTER);
    v2r_set_a(r, 0, READ_AREA);
    wr32(r, V_MAP_SIZE, rd32(r, READ_AREA + 4u));
    unpack(r, READ_AREA, DOTS);
    v2r_set_d(r, 0, rd32(r, V_MAP_SIZE));
    copy_bytes(r, DOTS, MAP_AREA, v2r_d(r, 0));
    v2r_set_d(r, 0, 0);
    v2r_call(r, SUPER_LEAVE);
}

/* The scene's ADT ($10E + scene) read to DOTS. */
static void load_objects_file(v2r_ctx *r)
{
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_STAGE) + 0x10Eu));
    load(r, (uint16_t)v2r_d(r, 0), EXT_ADT, DOTS);
}

/*
 * An ADT holds three parts after a header of their sizes: the PCG patterns
 * (packed), the palette, the objects' patterns (packed, their unpacked size
 * first): the last unpacked to OBJECT_PATTERNS.
 */
static void objects_patterns(v2r_ctx *r)
{
    const uint32_t d0 = rd32(r, DOTS);
    const uint32_t d1 = rd32(r, DOTS + 4u);
    uint32_t part;
    uint32_t size = 0;

    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 2, rd32(r, DOTS + 8u));
    part = DOTS + 0xCu + d0 + d1;
    for (unsigned i = 4; i < 8; ++i) {
        size = size << 8 | o_rd8(r, part + i);
    }
    v2r_set_d(r, 0, size);
    wr32(r, V_PATTERNS_SIZE, size);
    v2r_set_a(r, 0, part);
    unpack(r, part, READ_AREA);
    v2r_set_d(r, 2, rd32(r, V_PATTERNS_SIZE));
    copy_bytes(r, READ_AREA, OBJECT_PATTERNS, v2r_d(r, 2));
    v2r_set_d(r, 2, 0);
}

/* The PCG patterns of an ADT: copied out, unpacked, put in the PCG (BG off meanwhile). */
static void objects_pcg(v2r_ctx *r)
{
    const uint32_t count = rd32(r, DOTS);

    v2r_set_d(r, 0, count);
    copy_bytes(r, DOTS + 0xCu, READ_AREA, count);
    v2r_set_d(r, 0, 0);
    v2r_set_a(r, 0, READ_AREA);
    wr32(r, V_PCG_SIZE, rd32(r, READ_AREA + 4u));
    unpack(r, READ_AREA, DOTS);
    wr32(r, V_PCG_DONE, 0);
    v2r_set_d(r, 0, rd32(r, V_PCG_SIZE));
    o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) & 0xFDFFu));
    {
        const uint32_t d0 = v2r_d(r, 0);

        v2r_call(r, PCG_CLEAR);
        v2r_set_d(r, 0, d0);
    }
    v2r_call(r, PCG_COPY);
    o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) | 0x200u));
}

/* The palette of an ADT (A0 on it, D1 its size): into text palette blocks 4 on ($180 bytes at
 * most). */
static void objects_palette_copy(v2r_ctx *r)
{
    uint32_t words;

    copy_bytes(r, v2r_a(r, 0), READ_AREA, v2r_d(r, 1));
    v2r_set_d(r, 1, 0);
    words = rd32(r, V_PALETTE_SIZE);
    if (words >= 0x180u) {
        words = 0x180u;
    }
    words >>= 1;
    for (uint32_t i = 0; i < words; ++i) {
        o_wr16(r, TEXT_PALETTE + 0x80u + 2u * i, rd16(r, READ_AREA + 2u * i));
    }
    v2r_set_a(r, 0, READ_AREA + 2u * words);
    v2r_set_a(r, 1, TEXT_PALETTE + 0x80u + 2u * words);
    v2r_set_d(r, 0, 0);
    palette_15_white(r);
}

static void objects_palette(v2r_ctx *r)
{
    const uint32_t d0 = rd32(r, DOTS);
    const uint32_t d1 = rd32(r, DOTS + 4u);

    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    wr32(r, V_PALETTE_SIZE, d1);
    v2r_set_a(r, 0, DOTS + 0xCu + d0);
    objects_palette_copy(r);
}

/* Colour 15 of text palette blocks 4-14 made 1 where it is 0 (black). */
static void objects_palette_fix(v2r_ctx *r)
{
    uint32_t block = TEXT_PALETTE + 0x80u;

    for (unsigned i = 0; i < 11; ++i) {
        if (o_rd16(r, block + 0x1Eu) == 0) {
            o_wr16(r, block + 0x1Eu, 1);
        }
        block += 0x20u;
    }
    v2r_set_a(r, 0, block);
    v2r_set_d16(r, 0, 0xFFFF);
}

static void objects_setup(v2r_ctx *r)
{
    objects_palette(r);
    objects_pcg(r);
    objects_palette_fix(r);
}

/* The scene's objects: their file, patterns, palette, PCG. */
static void load_objects(v2r_ctx *r)
{
    load_objects_file(r);
    objects_patterns(r);
    objects_setup(r);
}

/* Another ADT ($124 + V_ADT_NUMBER) loaded by a script. */
static void load_objects_file_by_number(v2r_ctx *r)
{
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_ADT_NUMBER) + 0x124u));
    load(r, (uint16_t)v2r_d(r, 0), EXT_ADT, DOTS);
}

/* (During the action, at a script's demand: a loading scope, native/rewrite.h.) */
static void load_objects_by_number(v2r_ctx *r)
{
    v2r_loading_begin(r);
    load_objects_file_by_number(r);
    objects_setup(r);
    v2r_loading_end(r);
}

/* The scripts of the scene (MOV $0B + V_FILE_LOADED) to GRAVITY_SCRIPTS. */
static void load_scene_scripts(v2r_ctx *r)
{
    v2r_set_d16(r, 0, (uint16_t)(0xBu + rd16(r, V_FILE_LOADED)));
    load(r, (uint16_t)v2r_d(r, 0), EXT_MOV, GRAVITY_SCRIPTS);
}

/*
 * In a scene that shows its map on BG1, the blocks from $E0 ($D0 in scene 7)
 * made BG cells: 2 rows of 8 blocks of the pictures in text VRAM.
 */
static void bg_blocks(v2r_ctx *r)
{
    uint32_t picture;

    if (rd16(r, V_BG_BLOCKS) == 0) {
        return;
    }
    v2r_call(r, SUPER_ENTER);
    wr16(r, V_BLOCK_PATTERN, 1);
    v2r_call(r, PCG_CLEAR_PATTERN);
    v2r_set_d(r, 0, rd16(r, V_STAGE) == 7 ? 0xD0 : 0xE0);
    picture = BLOCK_PICTURES + (v2r_d(r, 0) << 8) + 0x80u;
    v2r_set_d(r, 0, v2r_d(r, 0) << 8);
    v2r_set_a(r, 0, picture);
    wr32(r, V_BLOCK_PICTURE, picture);
    for (int16_t row = 1; row >= 0; --row) {
        const uint32_t d0_row = (v2r_d(r, 0) & 0xFFFF0000u) | (uint16_t)row;

        for (int16_t n = 7; n >= 0; --n) {
            const uint32_t d0 = (d0_row & 0xFFFF0000u) | (uint16_t)n;

            v2r_set_d(r, 0, d0);
            v2r_call(r, PCG_BLOCK);
            wr16(r, V_BLOCK_PATTERN, (uint16_t)(rd16(r, V_BLOCK_PATTERN) + 1u));
            wr32(r, V_BLOCK_PICTURE, rd32(r, V_BLOCK_PICTURE) + 0x10u);
            v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)(n - 1));
        }
        picture += 0x1000u;
        v2r_set_a(r, 0, picture);
        wr32(r, V_BLOCK_PICTURE, picture);
        v2r_set_d(r, 0, (d0_row & 0xFFFF0000u) | (uint16_t)(row - 1));
    }
    v2r_call(r, SUPER_LEAVE);
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_act_loading_table[] = {
    S(0x085B16, yuko_start_position),
    S(0x085B92, show_message),
    S(0x085BE6, message_line),
    S(0x085C0C, palette_15_white),
    S(0x085C20, weapon_shown),
    S(0x085C2A, load_scripts_start),
    S(0x085C30, load_suit),
    S(0x085CD4, load_weapons),
    S(0x085D52, weapon_patterns),
    S(0x085DC0, load_weapon_scripts),
    S(0x085E18, weapon_script),
    S(0x085E40, load_scripts_1e),
    S(0x085E64, load_be),
    S(0x085E6A, load_sprites_be),
    S(0x085ED0, load_scripts_be),
    S(0x085F00, load_map),
    S(0x085F90, map_clear),
    S(0x085FA6, load_objects),
    S(0x085FB0, load_objects_file),
    S(0x085FDC, objects_patterns),
    S(0x08604A, load_objects_by_number),
    S(0x086050, load_objects_file_by_number),
    S(0x08607C, objects_setup),
    S(0x086088, objects_pcg),
    S(0x0861A6, objects_palette),
    S(0x0861C4, objects_palette_copy),
    S(0x0861FE, objects_palette_fix),
    S(0x086226, palette_block),
    S(0x086256, load_scene_scripts),
    S(0x086282, bg_blocks),
};

const size_t v2_act_loading_table_count =
    sizeof v2_act_loading_table / sizeof v2_act_loading_table[0];
