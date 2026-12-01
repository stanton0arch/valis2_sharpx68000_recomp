/*
 * The developer functions of VAL1 (game.h): the menu (SHIFT+W held at the
 * start: the scene to start from with its equipment, GAME-SKIP, VISUAL-SKIP,
 * MUTEKI, written with the console of the system) and the developer
 * equipment (SHIFT+W held at a new game: every weapon, suit and magic).
 *
 * The menu waits for the keys: the attack key changes the line, the magic key
 * goes to the next one. Those waits are never compared (nothing changes the
 * keys in a run alone). It notes the phase of a menu (phase.h).
 */
#include "valis2/game.h"

#include "valis2/act.h"
#include "valis2/phase.h"

#include "lang/texts.h"

enum {
    V_START_CHOICE = 0x09A3AE,  /* word: the line of STAGENO chosen, 1-6 */
    START_STAGES = 0x09A536,    /* words by line: the scene */
    START_EQUIPMENT = 0x09A3B0, /* by line from 2: $4C bytes of equipment (below) */
    V_WEAPONS = 0x0975F0,       /* 6 words: the weapons owned */
    V_WEAPON_LEVELS = 0x0975FC,
    V_SUITS = 0x09763E, /* 8 words: the suits owned */
    V_SUIT_LEVELS = 0x09764E,
    V_MAGICS = 0x0976D2, /* 5 words: the magics owned */
    V_MAGIC_LEVELS = 0x0976DC,
    TEXT_DIGIT = 0x09A534, /* the digit of STAGENO, printed over the first line */
    WEAPON_SHOWN = 0x085C20,
    SHIFT_HELD = 0x0818D0,
    READ_INPUT = 0x091C22
};

/* ---------------------------------------------------------------------------------------------
 * The console of the system
 */

static void locate(v2r_ctx *r, uint16_t x, uint16_t y)
{
    v2r_set_d16(r, 1, x);
    v2r_set_d16(r, 2, y);
    v2r_iocs(r, 0x23); /* _B_LOCATE */
}

static void colour(v2r_ctx *r, uint16_t c)
{
    v2r_set_d16(r, 1, c);
    v2r_iocs(r, 0x22); /* _B_COLOR */
}

static void print(v2r_ctx *r, uint32_t text)
{
    v2r_set_a(r, 1, text);
    v2r_iocs(r, 0x21); /* _B_PRINT */
}

/* "ON" or "OFF" at line y. */
static void on_off(v2r_ctx *r, uint16_t y, uint32_t flag)
{
    locate(r, 0x14, y);
    colour(r, 6);
    print(r, v2r_rd16(r, flag) != 0 ? v2_text_at(V2_TEXT_DEVELOPER_ON)
                                    : v2_text_at(V2_TEXT_DEVELOPER_OFF));
}

static void game_skip_shown(v2r_ctx *r)
{
    on_off(r, 1, V_GAME_SKIP);
}

static void visual_skip_shown(v2r_ctx *r)
{
    on_off(r, 2, V_VISUAL_SKIP);
}

static void muteki_shown(v2r_ctx *r)
{
    on_off(r, 3, V_MUTEKI);
}

/* The scene of the line chosen. */
static void start_stage(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)((uint16_t)(v2r_rd16(r, V_START_CHOICE) - 1u) * 2u);

    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, START_STAGES);
    v2r_wr16(r, V_STAGE, v2r_rd16(r, game_indexed(START_STAGES, offset)));
}

/* The line of STAGENO shown (its digit), its scene taken. */
static void start_choice_shown(v2r_ctx *r)
{
    const uint16_t digit = (uint16_t)(v2r_rd16(r, V_START_CHOICE) + 0x30u);

    v2r_set_d16(r, 0, digit);
    v2r_wr8(r, TEXT_DIGIT, (uint8_t)digit);
    start_stage(r);
    locate(r, 0x14, 0);
    colour(r, 6);
    print(r, TEXT_DIGIT);
}

/* The four lines of the menu, 31 bytes apart (from the language, lang/texts.h). */
static void menu_lines(v2r_ctx *r)
{
    const uint32_t lines = v2_text_at(V2_TEXT_DEVELOPER_LINES);

    for (uint16_t y = 0; y < 4; ++y) {
        locate(r, 0, y);
        colour(r, 7);
        print(r, lines + 0x1Fu * y);
    }
}

/* The screen of the menu: mode 8 (512x512, 16 colours), the graphics cleared. */
static void screen_mode(v2r_ctx *r)
{
    v2r_set_d16(r, 1, 8);
    v2r_iocs(r, 0x10); /* _CRTMOD */
}

static void graphics_cleared(v2r_ctx *r)
{
    v2r_iocs(r, 0xFFFFFF90u); /* _G_CLR_ON */
}

static void menu_screen(v2r_ctx *r)
{
    screen_mode(r);
    graphics_cleared(r);
}

/* ---------------------------------------------------------------------------------------------
 * The keys
 */

/* Four frames, the keys read at each; D0's low word the direction key. */
static void frames_and_keys(v2r_ctx *r)
{
    const uint32_t d0 = v2r_d(r, 0);

    for (int16_t n = 3; n >= 0; --n) {
        v2r_call(r, WAIT_BLANK);
        v2r_call(r, WAIT_DISPLAY);
        controls_read(r);
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)n);
    }
    v2r_set_d16(r, 0, v2r_rd16(r, V_DIRECTION_KEY));
}

/* A line that the attack key switches on and off, until the magic key. */
static void switch_line(v2r_ctx *r, uint32_t flag, void (*shown)(v2r_ctx *r))
{
    v2r_wr16(r, flag, 0);
    shown(r);
    for (;;) {
        frames_and_keys(r);
        if (v2r_rd16(r, V_ATTACK_KEY) != 0) {
            v2r_wr16(r, flag, (uint16_t)~v2r_rd16(r, flag));
            shown(r);
        } else if (v2r_rd16(r, V_MAGIC_KEY) != 0) {
            return;
        }
    }
}

static void muteki_line(v2r_ctx *r)
{
    switch_line(r, V_MUTEKI, muteki_shown);
}

static void visual_skip_line(v2r_ctx *r)
{
    switch_line(r, V_VISUAL_SKIP, visual_skip_shown);
}

static void game_skip_line(v2r_ctx *r)
{
    switch_line(r, V_GAME_SKIP, game_skip_shown);
}

/* The equipment of the line chosen (from line 2), the counter at 99. */
static void start_equipment(v2r_ctx *r)
{
    static const struct {
        uint32_t to;
        unsigned words;
    } parts[6] = {{V_WEAPONS, 6},     {V_WEAPON_LEVELS, 6}, {V_SUITS, 8},
                  {V_SUIT_LEVELS, 8}, {V_MAGICS, 5},        {V_MAGIC_LEVELS, 5}};
    const uint16_t choice = v2r_rd16(r, V_START_CHOICE);
    uint32_t product;
    uint32_t from;
    uint32_t to = 0;

    if (choice <= 1) {
        return;
    }
    product = (uint32_t)(uint16_t)(choice - 2u) * 0x4Cu;
    from = game_indexed(START_EQUIPMENT, product);
    for (unsigned p = 0; p < 6; ++p) {
        to = parts[p].to;
        for (unsigned i = 0; i < parts[p].words; ++i) {
            v2r_wr16(r, to, v2r_rd16(r, from));
            to += 2;
            from += 2;
        }
    }
    v2r_set_d(r, 0, (product & 0xFFFF0000u) | 0xFFFFu);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
    v2r_wr16(r, V_COUNTER, 0x63);
}

/* STAGENO: the attack key goes through lines 1-6, the magic key takes the line. */
static void start_line(v2r_ctx *r)
{
    v2r_wr16(r, V_START_CHOICE, 1);
    start_choice_shown(r);
    for (;;) {
        frames_and_keys(r);
        if (v2r_rd16(r, V_ATTACK_KEY) != 0) {
            if (!(v2r_rd16(r, V_START_CHOICE) < 6)) {
                v2r_wr16(r, V_START_CHOICE, 0);
            }
            v2r_wr16(r, V_START_CHOICE, (uint16_t)(v2r_rd16(r, V_START_CHOICE) + 1u));
            start_choice_shown(r);
        } else if (v2r_rd16(r, V_MAGIC_KEY) != 0) {
            start_equipment(r);
            return;
        }
    }
}

/* The four lines, two frames of keys between them. */
static void menu_choices(v2r_ctx *r)
{
    start_line(r);
    frames_and_keys(r);
    frames_and_keys(r);
    game_skip_line(r);
    frames_and_keys(r);
    frames_and_keys(r);
    visual_skip_line(r);
    frames_and_keys(r);
    frames_and_keys(r);
    muteki_line(r);
}

void developer_menu(v2r_ctx *r)
{
    v2_phase_note(V2_PHASE_MENU);
    menu_screen(r);
    menu_lines(r);
    menu_choices(r);
}

/* ---------------------------------------------------------------------------------------------
 * SHIFT+W: the developer equipment
 */

/* D0's low byte $FF when W is the only key held of Q, W, E, R (key group 2). */
void developer_shift_w(v2r_ctx *r)
{
    v2r_set_d16(r, 1, 2);
    v2r_iocs(r, 0x04); /* _BITSNS */
    v2r_set_d8(r, 0, (v2r_d(r, 0) & 0xFu) == 4 ? 0xFF : 0);
}

/* Every weapon (level 2), every suit, the second magic, invincible, the counter full. */
static void developer_equipment(v2r_ctx *r)
{
    v2r_wr16(r, V_WEAPONS, 0);
    for (unsigned i = 1; i <= 5; ++i) {
        v2r_wr16(r, V_WEAPONS + 2u * i, 0xFF);
    }
    v2r_wr16(r, V_WEAPON_LEVELS, 0);
    for (unsigned i = 1; i <= 5; ++i) {
        v2r_wr16(r, V_WEAPON_LEVELS + 2u * i, 2);
    }
    for (unsigned i = 0; i < 8; ++i) {
        v2r_wr16(r, V_SUITS + 2u * i, 0xFF);
    }
    for (unsigned i = 0; i < 8; ++i) {
        v2r_wr16(r, V_SUIT_LEVELS + 2u * i, 1);
    }
    v2r_set_a(r, 0, V_SUIT_LEVELS + 0x10u);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_wr16(r, V_MUTEKI, 0xFF);
    v2r_wr16(r, 0x0975EC, 1);
    v2r_wr16(r, 0x0975EE, 1);
    v2r_wr16(r, V_COUNTER, 0x63);
    v2r_wr16(r, V_COUNTER, 0xFF);
    v2r_wr16(r, 0x0976D4, 0xFF);
    v2r_wr16(r, V_MAGIC, 1);
    v2r_call(r, SUPER_ENTER);
    v2r_call(r, WEAPON_SHOWN);
    v2r_call(r, SUPER_LEAVE);
}

/* At a new game, unless already invincible: SHIFT and W held give the developer equipment. */
void developer_equipment_asked(v2r_ctx *r)
{
    if (v2r_rd16(r, V_MUTEKI) != 0) {
        return;
    }
    v2r_wr16(r, V_MUTEKI, 0);
    v2r_call(r, SHIFT_HELD);
    if ((uint16_t)v2r_d(r, 0) == 0) {
        return;
    }
    developer_shift_w(r);
    if ((uint16_t)v2r_d(r, 0) == 0) {
        return;
    }
    developer_equipment(r);
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_developer_menu_table[] = {
    S(0x0803A4, developer_equipment_asked),
    S(0x0803C6, developer_shift_w),
    S(0x0803DA, developer_equipment),
    S(0x086904, developer_menu),
    S(0x086910, menu_choices),
    S(0x08692A, frames_and_keys),
    S(0x086954, muteki_line),
    S(0x086980, visual_skip_line),
    S(0x0869AC, game_skip_line),
    S(0x0869DA, start_line),
    S(0x086A1C, start_equipment),
    S(0x086AA4, game_skip_shown),
    S(0x086AD2, visual_skip_shown),
    S(0x086B00, muteki_shown),
    S(0x086B2E, start_choice_shown),
    S(0x086B60, start_stage),
    S(0x086B7A, menu_lines),
    S(0x086BF4, menu_screen),
    S(0x086BFA, screen_mode),
    S(0x086C04, graphics_cleared),
};

const size_t v2_developer_menu_table_count =
    sizeof v2_developer_menu_table / sizeof v2_developer_menu_table[0];
