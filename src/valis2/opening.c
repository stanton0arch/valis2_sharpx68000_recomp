/*
 * The opening's own routines (GLANG), besides the copies of VAL1's code
 * (cutscene engine, display library, file reader, pictures) and its sound
 * driver: the script of the opening read, its settings, its controls.
 *
 *  - the script: the file SAMPLE1.TXT, read as it is into text VRAM at
 *    $E08000, where the cutscene engine compiles it;
 *  - the settings: the file CONFIG.TXT, three lines of a name and a word, ON
 *    or another: three flags cleared by ON, set otherwise (the driver's
 *    parts: none of them read by the opening);
 *  - the controls: an earlier form of VAL1's (controls.c), every flag
 *    cleared, then the direction made of the keypad's digits and the first
 *    joystick, each key read changing the digit kept so far (a second key
 *    of a diagonal turns it); attack: SPACE or trigger A; magic: RETURN or
 *    trigger B; '@' (keypad 5 likewise) ends the reading at once.
 */
#include "valis2/game.h"

#include "lang/scripts.h"
#include "valis2/language.h"

enum {
    FILE_NAME = 0x0435B8,  /* long: the reader's name sought (file_system.c) */
    FILE_INDEX = 0x0433B8, /* word: the entry found, $FFFF: none */
    FILE_TO = 0x0437F8,    /* long: where the file goes */
    FS_DRIVE_A = 0x042D56, /* the reader's routines */
    FS_OPEN = 0x04305A,
    FS_READ_FILE = 0x043622,
    SUPER_ENTER = 0x042E2E,
    SUPER_LEAVE = 0x042E44,
    SCRIPT_NAME = 0x042C5E, /* "SAMPLE1 TXT" */
    SCRIPT_AREA = 0xE08000,
    CONFIG_NAME = 0x047256, /* "CONFIG  TXT" */
    CONFIG_AREA = 0x04CDCC,
    CONFIG_FLAGS = 0x0471FE, /* the addresses of the three flags, then 0 */
    V_DIRECTION = 0x04E5C0,  /* word: the digit of the direction ('1'-'9'), $40 '@' */
    V_ATTACK = 0x04E5C4,     /* word: $FF: attack */
    V_MAGIC = 0x04E5C6,      /* word: $FF: magic */
    JOYSTICK_1 = 0xE9A001,   /* PPI port A: the first joystick, a bit low when held */
    BITSNS = 0x04            /* IOCS: the keys of a group held */
};

/*
 * The script of the opening read into text VRAM (in supervisor mode); the
 * language's script of the subtitles copied over it when it has one
 * (lang/scripts.h), up to its end mark, its writer then the language's
 * (display.h).
 */
static void sample_script(v2r_ctx *r)
{
    const uint32_t language = v2_script_at(V2_SCRIPT_OPENING);

    v2r_wr32(r, FILE_NAME, SCRIPT_NAME);
    v2r_call(r, FS_OPEN);
    if (v2r_rd16(r, FILE_INDEX) == 0xFFFF) {
        return;
    }
    v2r_set_a(r, 0, SUPER_ENTER);
    v2r_call(r, SUPER_ENTER);
    v2r_wr32(r, FILE_TO, SCRIPT_AREA);
    v2r_call(r, FS_READ_FILE);
    language_writer_glang(language != 0 && v2_script_half_width(V2_SCRIPT_OPENING));
    if (language != 0) {
        const uint32_t capacity = v2_scripts[V2_SCRIPT_OPENING].capacity;

        for (uint32_t i = 0; i < capacity; ++i) {
            const uint8_t byte = v2r_rd8(r, language + i);

            v2r_wr8(r, SCRIPT_AREA + i, byte);
            if (byte == 0x1A) {
                break;
            }
        }
    }
    v2r_set_a(r, 0, SUPER_LEAVE);
    v2r_call(r, SUPER_LEAVE);
}

/*
 * A line of the settings at A0: past its first word and the spaces after it,
 * the flag at D2 cleared when the next two characters are ON (A0 then put at
 * the next line), set to $FF otherwise (A0 left after the two characters).
 */
static void config_flag(v2r_ctx *r)
{
    const uint32_t flag = v2r_d(r, 2);
    uint32_t a0 = v2r_a(r, 0);
    uint32_t d0 = v2r_d(r, 0);
    uint32_t d1 = v2r_d(r, 1);

    v2r_set_a(r, 1, flag);
    while (v2r_rd8(r, a0++) != ' ') {
    }
    --a0;
    while (v2r_rd8(r, a0++) == ' ') {
    }
    --a0;
    d0 = (d0 & 0xFFFFFF00u) | v2r_rd8(r, a0++);
    d1 = (d1 & 0xFFFFFF00u) | v2r_rd8(r, a0++);
    d0 = d0 << 8 | d1; /* LSL.L, then OR.L of all D1 */
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    if ((uint16_t)d0 != 0x4F4E) { /* "ON" */
        v2r_wr16(r, flag, 0xFF);
        v2r_set_a(r, 0, a0);
        return;
    }
    v2r_wr16(r, flag, 0);
    while (v2r_rd8(r, a0++) != 0x0D) {
    }
    v2r_set_a(r, 0, a0 + 1u);
}

/* The settings read from drive A, then each of their three flags set. */
static void config(v2r_ctx *r)
{
    uint32_t at = CONFIG_FLAGS;

    v2r_call(r, FS_DRIVE_A);
    v2r_wr32(r, FILE_NAME, CONFIG_NAME);
    v2r_call(r, FS_OPEN);
    if (v2r_rd16(r, FILE_INDEX) != 0xFFFF) {
        v2r_wr32(r, FILE_TO, CONFIG_AREA);
        v2r_call(r, FS_READ_FILE);
    }
    v2r_set_a(r, 0, CONFIG_AREA);
    for (;;) {
        const uint32_t flag = v2r_rd32(r, at);

        at += 4u;
        v2r_set_a(r, 2, at);
        v2r_set_d(r, 2, flag);
        if (flag == 0) {
            return;
        }
        config_flag(r);
    }
}

/* The keys of a group held (a bit a key), as _BITSNS gives them in D0. */
static uint8_t key_group(v2r_ctx *r, uint16_t group)
{
    v2r_set_d16(r, 1, group);
    v2r_iocs(r, BITSNS);
    return (uint8_t)v2r_d(r, 0);
}

/* The digit of a second key of the same axis: the diagonal when the first was `with`. */
static uint16_t turned(uint16_t digit, uint16_t with, uint16_t diagonal, uint16_t alone)
{
    return digit == with ? diagonal : alone;
}

/* The controls (see the top of the file); the digit kept so far in D2. */
static void read_input(v2r_ctx *r)
{
    uint16_t digit = 0;
    uint8_t keys;

    v2r_wr16(r, V_DIRECTION, 0);
    v2r_wr16(r, V_ATTACK, 0);
    v2r_wr16(r, V_MAGIC, 0);
    v2r_set_d(r, 2, 0);
    keys = key_group(r, 3);
    if (keys & 0x20u) { /* RETURN */
        v2r_wr16(r, V_MAGIC, 0xFF);
    }
    if (keys & 0x08u) { /* '@' */
        v2r_wr16(r, V_DIRECTION, 0x40);
        return;
    }
    keys = key_group(r, 6);
    v2r_set_d8(r, 0, (uint8_t)(keys & 0x20u)); /* AND.B */
    if (keys & 0x20u) {                        /* SPACE */
        v2r_wr16(r, V_ATTACK, 0xFF);
    }
    /* Keypad 4, 7, 8, 9. */
    keys = key_group(r, 8);
    if (keys & 0x80u) {
        digit = '4';
    }
    if (keys & 0x08u) {
        digit = '7';
    }
    if (keys & 0x10u) {
        digit = turned(digit, '4', '7', '8');
    }
    if (keys & 0x20u) {
        digit = '9';
    }
    v2r_set_d16(r, 2, digit);
    /* Keypad 5, 6, 1, 2, 3. */
    keys = key_group(r, 9);
    if (keys & 0x01u) {
        v2r_wr16(r, V_DIRECTION, '5');
        return;
    }
    if (keys & 0x02u) {
        digit = turned(digit, '8', '9', '6');
    }
    if (keys & 0x08u) {
        digit = '1';
    }
    if (keys & 0x10u) {
        digit = digit == '4' ? '1' : digit == '6' ? '3' : '2';
    }
    if (keys & 0x20u) {
        digit = '3';
    }
    /* The first joystick: up, down, left, right, triggers. */
    keys = (uint8_t)~v2r_rd8(r, JOYSTICK_1);
    v2r_set_d8(r, 0, keys);
    if (keys & 0x01u) {
        digit = '8';
    }
    if (keys & 0x02u) {
        digit = '2';
    }
    if (keys & 0x04u) {
        digit = digit == '8' ? '7' : digit == '2' ? '1' : '4';
    }
    if (keys & 0x08u) {
        digit = digit == '8' ? '9' : digit == '2' ? '3' : '6';
    }
    if (keys & 0x40u) { /* trigger B */
        v2r_wr16(r, V_MAGIC, 0xFF);
    }
    if (keys & 0x20u) { /* trigger A */
        v2r_wr16(r, V_ATTACK, 0xFF);
    }
    v2r_set_d16(r, 2, digit);
    v2r_wr16(r, V_DIRECTION, digit);
}

#define O(entry, run) {"GLANG", entry, run, "opening_" #run, NULL, 0, false, 0, false, false}

/*
 * Not rewritten: the driver's files and the development decoder's (DOS
 * calls, which a rewrite cannot make: $0480E8-$0481DC, $049428, $0494E6,
 * $049558).
 */
const v2r_routine v2_opening_table[] = {
    O(0x042C26, sample_script),
    O(0x0471BC, config),
    O(0x047214, config_flag),
    O(0x0491F4, read_input),
};

const size_t v2_opening_table_count = sizeof v2_opening_table / sizeof v2_opening_table[0];
