/*
 * The equipment screen (act.h), opened with F1 during an act: three menus
 * (weapon, suit, magic) in windows, each listing what Yuko owns with its
 * level; a choice is made with up and down, taken with the attack key, left
 * with the magic key. The screen shows Yuko in her suit, the suit's numbers
 * (health and its maximum, armour, the counter), and turns its palette over
 * four sets each frame (an interrupt of the frame). A suit whose maximum is
 * under what Yuko has lost is refused with a warning.
 *
 * The menus' cursor is a bar of text VRAM inverted on planes 1-3, moved by
 * the keys (or the mouse, never used). The screen notes the phase of a menu
 * (phase.h) as it opens; the act notes its own again once it is left.
 */
#include "lang/texts.h"
#include "valis2/act.h"
#include "valis2/delays.h"
#include "valis2/phase.h"

enum {
    V_WINDOW_KIND = 0x09035C, /* word: which of the display services' windows */
    V_WINDOW_LEFT = 0x08FA24,
    V_WINDOW_TOP = 0x08FA26,
    V_WINDOW_WIDTH = 0x08FA28,
    V_WINDOW_HEIGHT = 0x08FA2A,
    V_WINDOW_FRAMED = 0x09C774,
    V_TEXT = 0x08DAC6, /* the text writer's text and settings */
    V_TEXT_FRAME = 0x08CFD0,
    V_TEXT_X = 0x08DADA,
    V_TEXT_Y = 0x08DADC,
    V_TEXT_COLOUR = 0x08DAE2,
    V_TEXT_SPEED = 0x08D838,
    V_TEXT_WAIT = 0x08D1A6,
    V_MENU_KEEP = 0x08CF12,  /* word: set: the menu keeps its line (else from the first) */
    V_MENU_MOUSE = 0x08CF18, /* word: set: the mouse moves the cursor */
    V_MENU_TAKEN = 0x08CF14, /* word: set when the menu is left by a key */
    V_CHOICE = 0x08CF08,     /* word: the line of the cursor */
    V_CURSOR_COLUMN = 0x08CF06,
    V_CURSOR_LEFT = 0x08CF0E, /* words: the menu's place and size in text VRAM */
    V_CURSOR_TOP = 0x08CF10,
    V_CURSOR_WIDTH = 0x08CF0A,
    V_CURSOR_HEIGHT = 0x08CF0C,
    V_LAST_LINE = 0x08CF16,
    V_CURSOR_SHOWN = 0x08CE0E,
    V_MOUSE_LINE = 0x08CE0C,
    MENU_PLACES = 0x090B0E,  /* by window kind: left, top, right, bottom, ..., width, height */
    V_MOUSE_LEFT = 0x090D28, /* words: the mouse */
    V_MOUSE_RIGHT = 0x090D2A,
    V_MOUSE_X = 0x090D2C,
    V_MOUSE_Y = 0x090D2E,
    V_MOUSE_COLUMN = 0x090D30,
    V_MOUSE_ROW = 0x090D32,
    V_EFFECT = 0x09BC2E, /* word: the ADPCM effect played */
    ADPCM_EFFECT = 0x08C100,
    V_FM_EFFECT_ARG = 0x09BC2C,
    MENUS = 0x09A91C,   /* longs: the menus of the first window */
    CHOICES = 0x09A928, /* longs: what each menu does with the line chosen */
    V_MENU = 0x09A934,
    WEAPONS_OWNED = 0x0975F0, /* words: set for each weapon owned (6), suit (8), magic (5) */
    WEAPON_LEVELS = 0x0975FC,
    SUITS_OWNED = 0x09763E,
    SUIT_LEVELS = 0x09764E,
    SUIT_STATS = 0x09765E, /* by suit, by level: the health's maximum, the armour */
    MAGICS_OWNED = 0x0976D2,
    MAGIC_LEVELS = 0x0976DC,
    V_WEAPON_HELD = 0x0975EC,
    V_WEAPON_HELD_LEVEL = 0x0975EE,
    V_SUIT_WORN = 0x09763A,
    V_SUIT_LEVEL = 0x09763C,
    V_MAGIC_HELD = 0x0976CE,
    V_MAGIC_HELD_LEVEL = 0x0976D0,
    V_SUIT_6_FLAG = 0x0976E6,
    V_SUIT_CHOSEN = 0x09A938,
    V_SUIT_REFUSED = 0x09A93A,
    V_OLD_MAXIMUM = 0x09A936,
    V_NEW_MAXIMUM = 0x09A93C,
    V_SUIT_FILE = 0x09A0E4,
    LOAD_SUIT = 0x085C30,
    V_OWNED = 0x09ABA6, /* word: how many are owned (the window's height) */
    LINE = 0x09ABA8,    /* the line written: a name, its level */
    V_LEVEL_AT = 0x09A93E,
    NUMBER = 0x09A948, /* two full-width digits */
    V_NUMBER_X = 0x09A944,
    V_NUMBER_Y = 0x09A946,
    V_SCREEN_OPEN = 0x09C776,
    V_PALETTE_FRAME = 0x09ADB2,
    PALETTE_SETS = 0x09AF40, /* four graphic palettes, turned each frame */
    GRAPHIC_PALETTE = 0xE82000,
    V_LABEL = 0x09ADB4,
    PUT_RECTANGLE = 0x089AD2,
    RECTANGLE_ARGS = 0x08B002,
    PICTURE_LOAD = 0x091374,
    V_PICTURE_KIND = 0x0913F8,
    V_PICTURE_X = 0x08C454,
    V_PICTURE_Y = 0x08C456,
    V_NAME_FOUND = 0x091974,
    V_PAGE = 0x08DD78,
    V_DOTS_AT = 0x08CC9C,
    V_KEPT_COUNT = 0x09F38E,
    KEPT_LIST = 0x09F390,
    V_CRTC_SET = 0x09B740,
    CRTC_SETS = 0x09B742, /* R0-R8 and R20, $14 bytes a set */
    CRTC = 0xE80000,
    CRTC_R12 = 0xE80018,
    CRTC_R13 = 0xE8001A,
    CRTC_R14 = 0xE8001C,
    CRTC_R15 = 0xE8001E,
    CRTC_R20 = 0xE80028,
    CRTC_R21 = 0xE8002A,
    VC_R1 = 0xE82500,
    VC_R2 = 0xE82600,
    BG_CONTROL = 0xEB0808,
    CURSOR_OFF = 0x08C2A8,
    CLEAR_PALETTE = 0x08DD80,
    CLEAR_TEXT_PALETTE = 0x08DD92,
    TEXT_FADE = 0x08DFD0,
    TEXT_PALETTE_OFF = 0x08DE8C,
    GPACLS = 0x08DDE6,
    V_FADE_STEP = 0x08DFCE,
    TEXT_PALETTE_INIT = 0x08DA40,
    CONTROLS_READ = 0x091C22,
    PALETTE_HANDLER = 0x0886CE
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

static uint32_t low_word(uint32_t reg, uint32_t value)
{
    return (reg & 0xFFFF0000u) | (value & 0xFFFFu);
}

static uint32_t plus_signed(uint32_t address, uint32_t d0)
{
    return address + (uint32_t)(int32_t)(int16_t)(uint16_t)d0;
}

/* A window of the display services opened: place, size, framed or not, kind. */
static void window(v2r_ctx *r, uint16_t left, uint16_t top, uint16_t width, uint16_t height,
                   uint16_t framed, uint16_t kind)
{
    wr16(r, V_WINDOW_LEFT, left);
    wr16(r, V_WINDOW_TOP, top);
    wr16(r, V_WINDOW_WIDTH, width);
    wr16(r, V_WINDOW_HEIGHT, height);
    wr16(r, V_WINDOW_FRAMED, framed);
    wr16(r, V_WINDOW_KIND, kind);
    v2r_call(r, WINDOW_OPEN);
    v2r_call(r, WINDOW_DEFINE);
}

enum { NO_COLOUR = -1 };

/* The text writer called: x and y $FF for the window's cursor; colour NO_COLOUR left as it is. */
static void write_text(v2r_ctx *r, uint16_t x, uint16_t y, int colour, uint16_t kind, uint16_t wait)
{
    wr16(r, V_TEXT_FRAME, 0xFF);
    if (colour != NO_COLOUR) {
        wr16(r, V_TEXT_COLOUR, (uint16_t)colour);
    }
    wr16(r, V_TEXT_X, x);
    wr16(r, V_TEXT_Y, y);
    wr16(r, V_WINDOW_KIND, kind);
    wr16(r, V_TEXT_SPEED, 0);
    wr16(r, V_TEXT_WAIT, wait);
    v2r_set_a(r, 0, WRITE_TEXT);
    v2r_call(r, WRITE_TEXT);
}

/* The frame of window kind put back. */
static void frame_back(v2r_ctx *r, uint16_t kind)
{
    wr16(r, V_WINDOW_KIND, kind);
    v2r_call(r, FRAME_BACK);
}

/* The controls read, in supervisor mode. */
static void read_controls(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    v2r_call(r, CONTROLS_READ);
    v2r_call(r, SUPER_LEAVE);
}

static void equipment_pictures(v2r_ctx *r);
static void write_number(v2r_ctx *r);
static void title_windows(v2r_ctx *r);

/* ---------------------------------------------------------------------------------------------
 * The cursor of a menu
 */

/* The cursor's bar inverted (planes 1-3), V_CURSOR_WIDTH words by 16 lines. */
static void cursor_bar(v2r_ctx *r)
{
    uint32_t d0;
    uint32_t d1;
    uint32_t at;
    uint32_t step;
    const uint16_t width = rd16(r, V_CURSOR_WIDTH);

    v2r_call(r, SUPER_ENTER);
    d0 = (uint16_t)(rd16(r, V_CURSOR_COLUMN) + rd16(r, V_CURSOR_LEFT));
    d1 = (uint32_t)(uint16_t)(rd16(r, V_CHOICE) + rd16(r, V_CURSOR_TOP)) * 0x800u;
    d0 <<= 1;
    at = d1 + d0 + 0xE00000u;
    v2r_set_d(r, 0, low_word(d0, rd16(r, V_CURSOR_COLUMN)));
    v2r_set_d(r, 1, low_word(at, rd16(r, V_CHOICE)));
    step = 0x80u - ((uint32_t)width << 1);
    for (uint16_t line = 0x10; line != 0; --line) {
        uint16_t n = width;

        do {
            for (unsigned plane = 1; plane <= 3; ++plane) {
                const uint32_t word = at + plane * 0x20000u;

                o_wr16(r, word, (uint16_t)~o_rd16(r, word));
            }
            at += 2u;
        } while (--n != 0);
        at += step;
    }
    v2r_set_a(r, 0, at);
    v2r_set_a(r, 1, step);
    v2r_set_d(r, 2, width);
    v2r_set_d(r, 3, 0);
    v2r_set_d16(r, 4, width);
    v2r_call(r, SUPER_LEAVE);
}

/* The cursor a line up, unless on the first. */
static void cursor_up(v2r_ctx *r)
{
    v2r_set_d16(r, 0, rd16(r, V_CHOICE));
    if (rd16(r, V_CHOICE) == 0) {
        return;
    }
    cursor_bar(r);
    wr16(r, V_CHOICE, (uint16_t)(rd16(r, V_CHOICE) - 1u));
    cursor_bar(r);
}

/* The cursor a line down, unless on the last. */
static void cursor_down(v2r_ctx *r)
{
    v2r_set_d16(r, 0, rd16(r, V_CHOICE));
    v2r_set_d16(r, 1, rd16(r, V_LAST_LINE));
    if (rd16(r, V_CHOICE) == rd16(r, V_LAST_LINE)) {
        return;
    }
    cursor_bar(r);
    wr16(r, V_CHOICE, (uint16_t)(rd16(r, V_CHOICE) + 1u));
    cursor_bar(r);
}

/* The sound of the cursor moved (FM effect $14). */
static void cursor_sound(v2r_ctx *r)
{
    wr16(r, V_FM_EFFECT, 0x14);
    wr16(r, V_FM_EFFECT_ARG, 0xA);
    v2r_call(r, FM_EFFECT);
}

static void mouse_on(v2r_ctx *r)
{
    v2r_iocs(r, 0x71); /* _MS_CURON */
}

static void mouse_off(v2r_ctx *r)
{
    v2r_iocs(r, 0x72); /* _MS_CUROF */
}

/* The mouse's buttons and place (in cells of 16 dots). */
static void mouse_read(v2r_ctx *r)
{
    uint32_t d0;

    wr16(r, V_MOUSE_LEFT, 0);
    wr16(r, V_MOUSE_RIGHT, 0);
    v2r_iocs(r, 0x74); /* _MS_GETDT */
    d0 = v2r_d(r, 0);
    wr16(r, V_MOUSE_LEFT, (uint8_t)d0 != 0 ? 0xFF : 0);
    d0 >>= 8;
    wr16(r, V_MOUSE_RIGHT, (uint8_t)d0 != 0 ? 0xFF : 0);
    v2r_set_d(r, 0, d0);
    v2r_iocs(r, 0x75); /* _MS_CURGT */
    d0 = v2r_d(r, 0);
    wr16(r, V_MOUSE_Y, (uint16_t)d0);
    d0 >>= 16;
    wr16(r, V_MOUSE_X, (uint16_t)d0);
    d0 = low_word(d0, rd16(r, V_MOUSE_X));
    d0 = (d0 / 0x10u > 0xFFFFu) ? d0 : ((d0 % 0x10u) << 16 | d0 / 0x10u);
    wr16(r, V_MOUSE_COLUMN, (uint16_t)d0);
    d0 = rd16(r, V_MOUSE_Y);
    d0 = (d0 % 0x10u) << 16 | d0 / 0x10u;
    wr16(r, V_MOUSE_ROW, (uint16_t)d0);
    v2r_set_d(r, 0, d0);
}

/*
 * A line of the menu of window V_WINDOW_KIND chosen: up and down (direction 8
 * and 2) move the cursor (V_MENU_KEEP: one move and back), the attack or the
 * magic key end it (V_MENU_TAKEN set). With the mouse, its buttons.
 */
static void menu_select(v2r_ctx *r)
{
    uint32_t place;
    uint32_t d0;

    wr16(r, V_MENU_TAKEN, 0);
    wr16(r, V_CURSOR_SHOWN, 0);
    d0 = (uint32_t)(uint16_t)(rd16(r, V_WINDOW_KIND) - 1u) * 0x10u;
    place = MENU_PLACES + d0;
    v2r_set_d(r, 0, low_word(d0, rd16(r, place)));
    v2r_set_d16(r, 1, rd16(r, place + 2u));
    v2r_set_d16(r, 2, rd16(r, place + 4u));
    v2r_set_d16(r, 3, (uint16_t)(rd16(r, place + 6u) - rd16(r, place + 2u)));
    wr16(r, V_CURSOR_LEFT, rd16(r, place));
    wr16(r, V_CURSOR_TOP, rd16(r, place + 2u));
    wr16(r, V_LAST_LINE, (uint16_t)v2r_d(r, 3));
    if (rd16(r, V_MENU_KEEP) == 0) {
        wr16(r, V_CURSOR_COLUMN, 0);
        wr16(r, V_CHOICE, 0);
    }
    wr16(r, V_CURSOR_WIDTH, rd16(r, place + 0xCu));
    wr16(r, V_CURSOR_HEIGHT, rd16(r, place + 0xEu));
    v2r_set_a(r, 0, place + 0x10u);
    if (rd16(r, V_MENU_MOUSE) == 0) {
        cursor_bar(r);
        wr16(r, V_CURSOR_SHOWN, 0xFF);
    }
    if (rd16(r, V_MENU_MOUSE) != 0) {
        v2r_set_a(r, 0, 0x090C24);
        mouse_on(r);
    }
    for (;;) {
        if (rd16(r, V_MENU_MOUSE) == 0) {
            uint8_t direction;

            v2r_delay(r, delay_count_down(0xA000)); /* about 74 ms between two looks */
            v2r_set_d(r, 0, 0);
            v2r_call(r, SUPER_ENTER);
            v2r_set_a(r, 0, CONTROLS_READ);
            v2r_call(r, CONTROLS_READ);
            v2r_call(r, SUPER_LEAVE);
            direction = (uint8_t)rd16(r, V_DIRECTION_KEY);
            v2r_set_d16(r, 0, rd16(r, V_DIRECTION_KEY));
            if (rd16(r, V_ATTACK_KEY) != 0 || rd16(r, V_MAGIC_KEY) != 0) {
                wr16(r, V_MENU_TAKEN, 0xFF);
                return;
            }
            if (direction == '8' || direction == '2') {
                if (direction == '8') {
                    cursor_up(r);
                } else {
                    cursor_down(r);
                }
                cursor_sound(r);
                if (rd16(r, V_MENU_KEEP) != 0) {
                    return;
                }
            }
            continue;
        }
        /* The mouse. */
        v2r_set_a(r, 0, 0x090C30);
        mouse_read(r);
        if (rd16(r, V_MOUSE_RIGHT) == 0 && rd16(r, V_MOUSE_LEFT) == 0) {
            return;
        }
        {
            const uint16_t line = (uint16_t)(rd16(r, V_MOUSE_ROW) - rd16(r, V_CURSOR_TOP));

            v2r_set_d16(r, 0, rd16(r, V_MOUSE_COLUMN));
            v2r_set_d16(r, 1, line);
            if ((int16_t)line < 0) {
                if (rd16(r, V_CURSOR_SHOWN) == 0) {
                    continue;
                }
                mouse_off(r);
                cursor_bar(r);
                mouse_on(r);
                wr16(r, V_CURSOR_SHOWN, 0);
                continue;
            }
            if (line != rd16(r, V_LAST_LINE) && (int16_t)(line - rd16(r, V_LAST_LINE)) >= 0) {
                continue;
            }
            wr16(r, V_MOUSE_LINE, line);
            if (rd16(r, V_CURSOR_SHOWN) != 0) {
                v2r_set_d16(r, 0, rd16(r, V_MOUSE_LINE));
                if (rd16(r, V_MOUSE_LINE) == rd16(r, V_CHOICE)) {
                    continue;
                }
                mouse_off(r);
                cursor_bar(r);
                mouse_on(r);
            }
            wr16(r, V_CURSOR_SHOWN, 0xFF);
            wr16(r, V_CHOICE, rd16(r, V_MOUSE_LINE));
            mouse_off(r);
            cursor_bar(r);
            mouse_on(r);
        }
    }
}

/* ---------------------------------------------------------------------------------------------
 * The menus
 */

/* How many of count are owned (from owned), noted for the window's height. */
static void count_owned(v2r_ctx *r, uint32_t owned, uint16_t count)
{
    uint16_t number = 0;

    for (uint16_t i = 0; i < count; ++i) {
        if (rd16(r, owned + 2u * i) != 0) {
            ++number;
        }
    }
    v2r_set_a(r, 0, owned + 2u * count);
    v2r_set_d16(r, 0, number);
    v2r_set_d16(r, 1, 0xFFFF);
    wr16(r, V_OWNED, number);
}

static void count_weapons(v2r_ctx *r)
{
    count_owned(r, WEAPONS_OWNED, 6);
}

static void count_suits(v2r_ctx *r)
{
    count_owned(r, SUITS_OWNED, 8);
}

static void count_magics(v2r_ctx *r)
{
    count_owned(r, MAGICS_OWNED, 5);
}

/* The window of a list, as high as the things owned. */
static void list_window(v2r_ctx *r)
{
    wr16(r, V_WINDOW_LEFT, 1);
    wr16(r, V_WINDOW_TOP, 7);
    wr16(r, V_WINDOW_WIDTH, 0xD);
    v2r_set_d16(r, 0, (uint16_t)(7u + rd16(r, V_OWNED) - 1u));
    window(r, 1, 7, 0xD, (uint16_t)v2r_d(r, 0), 0xFF, 1);
}

static void open_list_window(v2r_ctx *r)
{
    list_window(r);
}

static void weapon_window(v2r_ctx *r)
{
    count_weapons(r);
    open_list_window(r);
}

static void suit_window(v2r_ctx *r)
{
    count_suits(r);
    open_list_window(r);
}

static void magic_window(v2r_ctx *r)
{
    count_magics(r);
    open_list_window(r);
}

/* The line LINE written in the list window. */
static void write_line(v2r_ctx *r)
{
    wr32(r, V_TEXT, LINE);
    write_text(r, 0xFF, 0xFF, NO_COLOUR, 1, 0xFF);
}

/*
 * A line of a list: the name of thing D1 (from names in A0), its level (from
 * levels in A2) after it when the name ends with an L.
 */
static void item_line(v2r_ctx *r)
{
    const uint16_t index = (uint16_t)v2r_d(r, 1);
    const uint32_t d2 = low_word(v2r_d(r, 2), (uint16_t)(index * 2u));
    const uint32_t level_at = v2r_a(r, 2) + d2;
    const uint32_t d1 = (uint32_t)index * 0x1Au;
    uint32_t name = plus_signed(v2r_a(r, 0), d1);
    uint32_t to = LINE;

    wr16(r, V_TEXT_COLOUR, 7);
    v2r_set_d(r, 2, d2);
    v2r_set_a(r, 2, level_at);
    wr32(r, V_LEVEL_AT, level_at);
    v2r_set_d(r, 1, d1);
    for (unsigned i = 0; i < 11; ++i) {
        wr16(r, to, rd16(r, name));
        to += 2u;
        name += 2u;
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, name);
    if (rd16(r, name) == 0x826B) { /* Ｌ */
        wr16(r, to, 0x8159);
        v2r_set_a(r, 1, to + 2u);
        write_line(r);
        wr16(r, V_TEXT_COLOUR, 6);
        wr16(r, LINE, 0x826B);
        v2r_set_a(r, 0, rd32(r, V_LEVEL_AT));
        v2r_set_d16(r, 0, (uint16_t)(rd16(r, v2r_a(r, 0)) + 0x824Fu)); /* full-width digit */
        wr16(r, LINE + 2u, (uint16_t)v2r_d(r, 0));
        wr16(r, LINE + 4u, 0x8159);
        v2r_set_a(r, 1, LINE + 6u);
        write_line(r);
        return;
    }
    wr16(r, to, rd16(r, name));
    wr16(r, to + 2u, rd16(r, name + 2u));
    v2r_set_a(r, 0, name + 4u);
    v2r_set_a(r, 1, to + 4u);
    write_line(r);
}

/* The lines of the things owned (count of them from owned), names and levels. */
static void list_owned(v2r_ctx *r, uint32_t owned, uint16_t count, uint32_t names, uint32_t levels)
{
    uint32_t at = owned;
    uint16_t index = 0xFFFF;
    uint16_t left = (uint16_t)(count - 1u);

    for (;;) {
        bool found = false;

        for (;;) {
            ++index;
            if (rd16(r, at) != 0) {
                at += 2u;
                found = true;
                break;
            }
            at += 2u;
            if (left-- == 0) {
                break;
            }
        }
        v2r_set_d16(r, 0, found ? left : 0xFFFF);
        v2r_set_d16(r, 1, index);
        v2r_set_a(r, 2, at);
        if (!found) {
            return;
        }
        {
            const uint32_t d0 = v2r_d(r, 0);
            const uint32_t d1 = v2r_d(r, 1);

            v2r_set_a(r, 0, names);
            v2r_set_a(r, 2, levels);
            item_line(r);
            v2r_set_d(r, 0, d0);
            v2r_set_d(r, 1, d1);
            v2r_set_a(r, 2, at);
        }
        if (left-- == 0) {
            v2r_set_d16(r, 0, 0xFFFF);
            return;
        }
        v2r_set_d16(r, 0, left);
    }
}

static void list_weapons(v2r_ctx *r)
{
    list_owned(r, WEAPONS_OWNED, 6, v2_text_at(V2_TEXT_EQUIPMENT_WEAPONS), WEAPON_LEVELS);
}

static void list_suits(v2r_ctx *r)
{
    list_owned(r, SUITS_OWNED, 8, v2_text_at(V2_TEXT_EQUIPMENT_SUITS), SUIT_LEVELS);
}

static void list_magics(v2r_ctx *r)
{
    list_owned(r, MAGICS_OWNED, 5, v2_text_at(V2_TEXT_EQUIPMENT_MAGICS), MAGIC_LEVELS);
}

/*
 * The thing owned of line V_CHOICE: D2 its number. The search goes on past
 * the things while it finds owned ones (a DBNE loop that only counts the
 * others). False when there is none.
 */
static bool find_chosen(v2r_ctx *r, uint32_t owned, uint16_t count)
{
    uint32_t at = owned;
    uint16_t left = (uint16_t)(count - 1u);
    uint16_t line = 0xFFFF;
    uint16_t number = 0xFFFF;

    for (;;) {
        for (;;) {
            ++number;
            if (rd16(r, at) != 0) {
                at += 2u;
                break;
            }
            at += 2u;
            if (left-- == 0) {
                left = 0xFFFF;
                break;
            }
        }
        v2r_set_d16(r, 0, left);
        v2r_set_d16(r, 2, number);
        v2r_set_a(r, 2, at);
        if (left == 0xFFFF) {
            v2r_set_d16(r, 1, line);
            return false;
        }
        ++line;
        v2r_set_d16(r, 1, line);
        if (line == rd16(r, V_CHOICE)) {
            return true;
        }
    }
}

/* The weapon of the line chosen held, with its level. */
static void choose_weapon(v2r_ctx *r)
{
    uint16_t number;

    if (!find_chosen(r, WEAPONS_OWNED, 6)) {
        return;
    }
    number = (uint16_t)v2r_d(r, 2);
    wr16(r, V_WEAPON_HELD, number);
    v2r_set_d16(r, 2, (uint16_t)(number * 2u));
    v2r_set_a(r, 0, plus_signed(WEAPON_LEVELS, (uint16_t)(number * 2u)) + 2u);
    wr16(r, V_WEAPON_HELD_LEVEL, rd16(r, plus_signed(WEAPON_LEVELS, (uint16_t)(number * 2u))));
}

/* The magic of the line chosen held, with its level. */
static void choose_magic(v2r_ctx *r)
{
    uint16_t number;

    if (!find_chosen(r, MAGICS_OWNED, 5)) {
        return;
    }
    number = (uint16_t)v2r_d(r, 2);
    wr16(r, V_MAGIC_HELD, number);
    v2r_set_d16(r, 2, (uint16_t)(number * 2u));
    v2r_set_a(r, 0, plus_signed(MAGIC_LEVELS, (uint16_t)(number * 2u)) + 2u);
    wr16(r, V_MAGIC_HELD_LEVEL, rd16(r, plus_signed(MAGIC_LEVELS, (uint16_t)(number * 2u))));
}

/* The magic key waited for (not attached: it loops on its entry). */
static void wait_magic_key(v2r_ctx *r)
{
    do {
        read_controls(r);
    } while (rd16(r, V_MAGIC_KEY) == 0);
}

/* The window of the refusal. */
static void refusal_window(v2r_ctx *r)
{
    window(r, v2_layout_value(V2_LAYOUT_EQUIPMENT_NO_HP_WINDOW, 0),
           v2_layout_value(V2_LAYOUT_EQUIPMENT_NO_HP_WINDOW, 1),
           v2_layout_value(V2_LAYOUT_EQUIPMENT_NO_HP_WINDOW, 2),
           v2_layout_value(V2_LAYOUT_EQUIPMENT_NO_HP_WINDOW, 3), 0xFF, 2);
}

static void refusal_text(v2r_ctx *r)
{
    wr32(r, V_TEXT, v2_text_at(V2_TEXT_EQUIPMENT_NO_HP));
    write_text(r, 0xFF, 0xFF, NO_COLOUR, 2, 0xFF);
}

/* A suit refused: the warning until the magic key, which then leaves the screen. */
static void suit_refused(v2r_ctx *r)
{
    refusal_window(r);
    refusal_text(r);
    wait_magic_key(r);
    frame_back(r, 2);
    wr16(r, V_MAGIC_KEY, 0xFF);
    wr16(r, V_ATTACK_KEY, 0);
}

/* The suit chosen refused when its maximum is not over what Yuko has lost. */
static void suit_check(v2r_ctx *r)
{
    const uint16_t suit = rd16(r, V_SUIT_CHOSEN);
    uint32_t d0 = (uint16_t)(rd16(r, plus_signed(SUIT_LEVELS, (uint16_t)(suit * 2u))) - 1u);
    const uint32_t d2 = (uint32_t)suit * 0xCu;
    uint16_t lost;

    d0 = low_word(d2, (uint16_t)((uint16_t)(d0 << 2) + (uint16_t)d2));
    wr16(r, V_NEW_MAXIMUM, rd16(r, plus_signed(SUIT_STATS, d0)));
    v2r_set_a(r, 0, SUIT_STATS);
    v2r_set_d16(r, 0, rd16(r, V_NEW_MAXIMUM));
    v2r_set_d16(r, 1, rd16(r, V_HEALTH_MAX));
    v2r_set_d(r, 2, low_word(d2, rd16(r, V_HEALTH_MAX)));
    if (rd16(r, V_NEW_MAXIMUM) >= rd16(r, V_HEALTH_MAX)) {
        return;
    }
    v2r_set_d16(r, 3, rd16(r, V_HEALTH));
    lost = (uint16_t)(rd16(r, V_HEALTH_MAX) - rd16(r, V_HEALTH));
    v2r_set_d16(r, 1, lost);
    if (rd16(r, V_NEW_MAXIMUM) > lost) {
        return;
    }
    wr16(r, V_SUIT_REFUSED, 0xFF);
    suit_refused(r);
}

/*
 * The suit of the line chosen worn (unless refused, or suit 6 without its
 * flag): its level (3 at most) chooses its maximum and armour; the health
 * follows the maximum (what was lost stays lost, 0 at least). Its picture
 * and Yuko's patterns for it loaded.
 */
static void choose_suit(v2r_ctx *r)
{
    uint16_t suit;
    uint32_t d0;
    uint32_t d2;

    wr16(r, V_SUIT_REFUSED, 0);
    if (!find_chosen(r, SUITS_OWNED, 8)) {
        return;
    }
    wr16(r, V_SUIT_CHOSEN, (uint16_t)v2r_d(r, 2));
    if (rd16(r, V_SUIT_WORN) == 6 && rd16(r, V_SUIT_6_FLAG) == 0) {
        return;
    }
    if ((uint16_t)v2r_d(r, 2) != rd16(r, V_SUIT_WORN) && rd16(r, V_SUIT_CHOSEN) != 6) {
        suit_check(r);
        if (rd16(r, V_SUIT_REFUSED) != 0) {
            return;
        }
    }
    suit = rd16(r, V_SUIT_CHOSEN);
    wr16(r, V_SUIT_WORN, suit);
    v2r_set_d16(r, 0, (uint16_t)(suit * 2u));
    wr16(r, V_SUIT_LEVEL, rd16(r, plus_signed(SUIT_LEVELS, (uint16_t)(suit * 2u))));
    if (rd16(r, V_SUIT_LEVEL) >= 3) {
        wr16(r, V_SUIT_LEVEL, 3);
    }
    d2 = (uint32_t)suit * 0xCu;
    d0 = rd16(r, V_SUIT_LEVEL);
    if ((uint16_t)d0 != 0) {
        d0 = (uint16_t)(d0 - 1u);
    }
    d0 = low_word(v2r_d(r, 0), (uint16_t)((uint16_t)(d0 << 2) + (uint16_t)d2));
    wr16(r, V_OLD_MAXIMUM, rd16(r, V_HEALTH_MAX));
    wr16(r, V_HEALTH_MAX, rd16(r, plus_signed(SUIT_STATS, d0)));
    wr16(r, V_ARMOUR, rd16(r, plus_signed(SUIT_STATS, d0) + 2u));
    v2r_set_a(r, 0, SUIT_STATS);
    {
        const uint16_t maximum = rd16(r, V_HEALTH_MAX);
        const uint16_t old = rd16(r, V_OLD_MAXIMUM);

        if (maximum >= old) {
            v2r_set_d16(r, 1, old);
            d0 = low_word(d0, (uint16_t)(maximum - old));
            wr16(r, V_HEALTH, (uint16_t)(rd16(r, V_HEALTH) + (uint16_t)d0));
        } else {
            const uint16_t lost = (uint16_t)(old - rd16(r, V_HEALTH));
            const uint16_t health = (uint16_t)(maximum - lost);

            d2 = low_word(d2, rd16(r, V_HEALTH));
            v2r_set_d16(r, 1, lost);
            d0 = low_word(d0, health);
            wr16(r, V_HEALTH, (int16_t)health < 0 ? 0 : health);
        }
    }
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 2, d2);
    equipment_pictures(r);
    wr16(r, V_SUIT_FILE, rd16(r, V_SUIT_WORN));
    v2r_call(r, LOAD_SUIT);
}

/* ---------------------------------------------------------------------------------------------
 * The suit's numbers
 */

/* A number of two full-width digits at (9, row). */
static void number_at(v2r_ctx *r, uint32_t variable, uint16_t row)
{
    uint32_t d0 = rd16(r, variable);
    uint32_t d1;

    d0 = (d0 % 10u) << 16 | d0 / 10u;
    d1 = d0;
    d0 = low_word(d0, (uint16_t)d0 + 0x824Fu); /* full-width 0 */
    wr16(r, NUMBER, (uint16_t)d0);
    d1 = d1 >> 16 | d1 << 16;
    d1 = low_word(d1, (uint16_t)d1 + 0x824Fu);
    wr16(r, NUMBER + 2u, (uint16_t)d1);
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    wr16(r, V_NUMBER_X, 9);
    wr16(r, V_NUMBER_Y, row);
    write_number(r);
}

static void write_number(v2r_ctx *r)
{
    wr32(r, V_TEXT, NUMBER);
    wr16(r, V_TEXT_FRAME, 0xFF);
    wr16(r, V_TEXT_X, rd16(r, V_NUMBER_X));
    wr16(r, V_TEXT_Y, rd16(r, V_NUMBER_Y));
    wr16(r, V_TEXT_COLOUR, 6);
    wr16(r, V_WINDOW_KIND, 1);
    wr16(r, V_TEXT_SPEED, 0);
    wr16(r, V_TEXT_WAIT, 0xFF);
    v2r_set_a(r, 0, WRITE_TEXT);
    v2r_call(r, WRITE_TEXT);
}

static void number_maximum(v2r_ctx *r)
{
    number_at(r, V_HEALTH_MAX, 1);
}

static void number_health(v2r_ctx *r)
{
    number_at(r, V_HEALTH, 2);
}

static void number_armour(v2r_ctx *r)
{
    number_at(r, V_ARMOUR, 3);
}

static void number_counter(v2r_ctx *r)
{
    number_at(r, V_COUNTER, 4);
}

static void stats_window(v2r_ctx *r)
{
    window(r, 1, 7, 0xD, 0xB, 0xFF, 1);
}

static void stats_labels(v2r_ctx *r)
{
    wr32(r, V_TEXT, v2_text_at(V2_TEXT_EQUIPMENT_STATUS));
    write_text(r, 0xFF, 0xFF, NO_COLOUR, 1, 0xFF);
}

/* A short delay ($1F41 turns of a nop loop). */
static void short_delay(v2r_ctx *r)
{
    v2r_delay(r, T_MOVE_W_IMM + delay_nop_dbra(0x1F40) + T_RTS);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* The attack or the magic key waited for, after a short delay. */
static void wait_key(v2r_ctx *r)
{
    short_delay(r);
    do {
        read_controls(r);
    } while (rd16(r, V_ATTACK_KEY) == 0 && rd16(r, V_MAGIC_KEY) == 0);
}

/* The window of suit 6's messages, and its text. */
static void suit6_window(v2r_ctx *r)
{
    window(r, v2_layout_value(V2_LAYOUT_EQUIPMENT_TRAP_WINDOW, 0),
           v2_layout_value(V2_LAYOUT_EQUIPMENT_TRAP_WINDOW, 1),
           v2_layout_value(V2_LAYOUT_EQUIPMENT_TRAP_WINDOW, 2),
           v2_layout_value(V2_LAYOUT_EQUIPMENT_TRAP_WINDOW, 3), 0xFF, 2);
    wr32(r, V_TEXT, v2_text_at(V2_TEXT_EQUIPMENT_TRAP));
    write_text(r, 0xFF, 0xFF, 2, 2, 0xFF);
}

static void suit6_text_window(v2r_ctx *r)
{
    window(r, v2_layout_value(V2_LAYOUT_EQUIPMENT_VALIA_WINDOW, 0),
           v2_layout_value(V2_LAYOUT_EQUIPMENT_VALIA_WINDOW, 1),
           v2_layout_value(V2_LAYOUT_EQUIPMENT_VALIA_WINDOW, 2),
           v2_layout_value(V2_LAYOUT_EQUIPMENT_VALIA_WINDOW, 3), 0xFF, 3);
}

static void suit6_text(v2r_ctx *r)
{
    write_text(r, 0xFF, 0xFF, 2, 3, 0xFF);
}

static void suit6_message(v2r_ctx *r, uint32_t text)
{
    suit6_text_window(r);
    wr32(r, V_TEXT, text);
    suit6_text(r);
}

static void suit6_message_a(v2r_ctx *r)
{
    suit6_message(r, v2_text_at(V2_TEXT_EQUIPMENT_TRAP_VALIA));
}

static void suit6_message_b(v2r_ctx *r)
{
    suit6_message(r, v2_text_at(V2_TEXT_EQUIPMENT_TRAP_ITEM));
}

static void suit6_close(v2r_ctx *r)
{
    frame_back(r, 2);
    frame_back(r, 3);
}

static void suit6_without_flag(v2r_ctx *r)
{
    suit6_window(r);
    wait_magic_key(r);
    suit6_message_a(r);
    wait_magic_key(r);
    suit6_close(r);
}

static void suit6_with_flag(v2r_ctx *r)
{
    suit6_window(r);
    wait_magic_key(r);
    suit6_message_b(r);
    wait_magic_key(r);
    suit6_close(r);
}

/* Suit 6 worn: its messages. */
static void suit6(v2r_ctx *r)
{
    if (rd16(r, V_SUIT_WORN) != 6) {
        return;
    }
    if (rd16(r, V_SUIT_6_FLAG) == 0) {
        suit6_without_flag(r);
    } else {
        suit6_with_flag(r);
    }
}

/* The suit's numbers shown until a key (not after a refusal or the magic key). */
static void suit_stats(v2r_ctx *r)
{
    if (rd16(r, V_MAGIC_KEY) != 0 || rd16(r, V_SUIT_REFUSED) != 0) {
        return;
    }
    stats_window(r);
    stats_labels(r);
    number_maximum(r);
    number_health(r);
    number_armour(r);
    number_counter(r);
    wait_key(r);
    suit6(r);
    frame_back(r, 1);
}

/* ---------------------------------------------------------------------------------------------
 * The menus
 */

/* The routine at a listing address of a table: C when rewritten, else the translated code. */
static void call_entry(v2r_ctx *r, uint32_t entry);

/* The line chosen in a menu's window taken (the magic key: nothing). */
static void menu_choose(v2r_ctx *r)
{
    uint32_t entry;

    wr16(r, V_WINDOW_KIND, 1);
    wr16(r, V_MENU_KEEP, 0);
    wr16(r, V_MENU_MOUSE, 0);
    menu_select(r);
    if (rd16(r, V_MAGIC_KEY) != 0) {
        return;
    }
    wr16(r, V_EFFECT, 2);
    v2r_call(r, ADPCM_EFFECT);
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_MENU) << 2));
    entry = rd32(r, plus_signed(CHOICES, v2r_d(r, 0)));
    v2r_set_a(r, 0, entry);
    call_entry(r, entry);
}

static void weapon_menu(v2r_ctx *r)
{
    weapon_window(r);
    list_weapons(r);
    wr16(r, V_MENU, 0);
    menu_choose(r);
    frame_back(r, 1);
}

static void suit_menu(v2r_ctx *r)
{
    suit_window(r);
    list_suits(r);
    wr16(r, V_MENU, 1);
    menu_choose(r);
    frame_back(r, 1);
    suit_stats(r);
}

static void magic_menu(v2r_ctx *r)
{
    magic_window(r);
    list_magics(r);
    wr16(r, V_MENU, 2);
    menu_choose(r);
    frame_back(r, 1);
}

static void call_entry(v2r_ctx *r, uint32_t entry)
{
    switch (entry) {
    case 0x087BF4:
        weapon_menu(r);
        break;
    case 0x087C1E:
        suit_menu(r);
        break;
    case 0x087C4E:
        magic_menu(r);
        break;
    case 0x087CEC:
        choose_weapon(r);
        break;
    case 0x087D2E:
        choose_suit(r);
        break;
    case 0x087EF6:
        choose_magic(r);
        break;
    default:
        v2r_call(r, entry);
        break;
    }
}

/* The first window's menu, until the magic key (not attached: it loops on its entry). */
static void main_menu(v2r_ctx *r)
{
    for (;;) {
        uint32_t entry;

        wr16(r, V_WINDOW_KIND, 1);
        wr16(r, V_MENU_KEEP, 0);
        wr16(r, V_MENU_MOUSE, 0);
        menu_select(r);
        if (rd16(r, V_ATTACK_KEY) == 0) {
            return;
        }
        wr16(r, V_EFFECT, 1);
        v2r_call(r, ADPCM_EFFECT);
        v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_CHOICE) << 2));
        entry = rd32(r, plus_signed(MENUS, v2r_d(r, 0)));
        v2r_set_a(r, 0, entry);
        call_entry(r, entry);
        title_windows(r);
    }
}

static void main_menu_call(v2r_ctx *r)
{
    main_menu(r);
}

/* ---------------------------------------------------------------------------------------------
 * The screen
 */

static void title_window(v2r_ctx *r)
{
    window(r, 1, 1, 0xD, 4, 0xFF, 1);
    wr32(r, V_TEXT, v2_text_at(V2_TEXT_EQUIPMENT_TITLE));
    write_text(r, 0xFF, 0xFF, 7, 1, 0xFF);
}

static void menu_window(v2r_ctx *r)
{
    window(r, 1, 2, 0xD, 4, 0, 1);
}

static void title_windows(v2r_ctx *r)
{
    title_window(r);
    menu_window(r);
}

/* A label printed by the console at (V_TEXT_X, V_TEXT_Y) in V_TEXT_COLOUR. */
static void label_line(v2r_ctx *r)
{
    v2r_set_d16(r, 1, rd16(r, V_TEXT_X));
    v2r_set_d16(r, 2, rd16(r, V_TEXT_Y));
    v2r_iocs(r, 0x23); /* _B_LOCATE */
    v2r_set_d16(r, 1, rd16(r, V_TEXT_COLOUR));
    v2r_iocs(r, 0x22); /* _B_COLOR */
    v2r_set_a(r, 1, rd32(r, V_LABEL));
    v2r_iocs(r, 0x21); /* _B_PRINT */
}

/*
 * The labels, a line under the other from column 8 of row 5 (four in the
 * original game; their lines and place from the language); the cursor off.
 */
static void labels(v2r_ctx *r)
{
    const unsigned count = v2_text_line_count(V2_TEXT_EQUIPMENT_LABELS);
    const uint16_t column = v2_layout_value(V2_LAYOUT_EQUIPMENT_LABELS_AT, 0);
    const uint16_t row = v2_layout_value(V2_LAYOUT_EQUIPMENT_LABELS_AT, 1);

    for (unsigned i = 0; i < count; ++i) {
        wr16(r, V_TEXT_X, column);
        wr16(r, V_TEXT_Y, (uint16_t)(row + i));
        wr16(r, V_TEXT_COLOUR, 1);
        wr32(r, V_LABEL, v2_text_line_at(V2_TEXT_EQUIPMENT_LABELS, i));
        label_line(r);
    }
    v2r_call(r, CURSOR_OFF);
}

/* A rectangle put sixteen times (a fade), supervisor mode entered each time. */
static void put_sixteen(v2r_ctx *r, uint32_t name, uint32_t args)
{
    for (int16_t n = 0xF; n >= 0; --n) {
        const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | (uint16_t)n;

        v2r_set_a(r, 0, name);
        wr16(r, RECTANGLE_ARGS, rd16(r, args));
        wr16(r, RECTANGLE_ARGS + 2u, rd16(r, args + 2u));
        wr16(r, RECTANGLE_ARGS + 8u, rd16(r, args + 4u));
        wr16(r, RECTANGLE_ARGS + 4u, rd16(r, args + 6u));
        wr16(r, RECTANGLE_ARGS + 6u, rd16(r, args + 8u));
        v2r_set_a(r, 1, args + 10u);
        v2r_call(r, SUPER_ENTER);
        v2r_call(r, PUT_RECTANGLE);
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)(n - 1));
    }
}

static void put_first(v2r_ctx *r)
{
    put_sixteen(r, 0x09AE5C, 0x09AE66);
}

static void put_second(v2r_ctx *r)
{
    put_sixteen(r, 0x09AE70, 0x09AE7A);
}

/* Yuko in the suit worn: its picture (kind 3) at the suit's place. */
static void suit_picture(v2r_ctx *r)
{
    const uint16_t suit = rd16(r, V_SUIT_WORN);

    wr16(r, V_PICTURE_KIND, 3);
    v2r_set_d16(r, 0, (uint16_t)(suit * 2u));
    wr16(r, V_PICTURE_X, rd16(r, plus_signed(0x09AE84, (uint16_t)(suit * 2u))));
    wr16(r, V_PICTURE_Y, 0x217);
    v2r_set_d16(r, 0, (uint16_t)(suit << 2));
    v2r_set_a(r, 0, rd32(r, plus_signed(0x09AE94, (uint16_t)(suit << 2))));
    wr32(r, V_NAME_FOUND, v2r_a(r, 0));
    wr32(r, V_PAGE, 0xC00000);
    wr32(r, V_DOTS_AT, 0x0F3A6E);
    v2r_loading_begin(r); /* read and drawn (native/rewrite.h) */
    v2r_call(r, PICTURE_LOAD);
    v2r_loading_end(r);
}

static void equipment_pictures(v2r_ctx *r)
{
    put_first(r);
    suit_picture(r);
    put_second(r);
}

/* The equipment screen's three pictures (kept in memory, kind 5) drawn, its palettes kept. */
static void kept_picture(v2r_ctx *r, uint32_t dots, uint16_t x, uint16_t y, uint32_t name)
{
    wr16(r, V_KEPT_COUNT, 0);
    wr32(r, KEPT_LIST, dots);
    wr32(r, KEPT_LIST + 4u, 0);
    wr16(r, KEPT_LIST + 8u, 0xFF);
    v2r_set_a(r, 0, KEPT_LIST + 10u);
    wr16(r, V_PICTURE_KIND, 5);
    wr16(r, V_PICTURE_X, x);
    wr16(r, V_PICTURE_Y, y);
    wr32(r, V_NAME_FOUND, name);
    wr32(r, V_PAGE, 0xC00000);
    wr32(r, V_DOTS_AT, 0x0F3A6E);
    v2r_call(r, PICTURE_LOAD);
}

static void screen_pictures(v2r_ctx *r)
{
    kept_picture(r, 0x0B0AD6, 0, 0, 0x09AF24);
    kept_picture(r, 0x0B4AD6, 0, 0x200, 0x09AF32);
    kept_picture(r, 0x0B4AD6, 0x100, 0x200, 0x09AF32);
    for (uint32_t i = 0; i < 0x800; ++i) {
        o_wr8(r, PALETTE_SETS + i, o_rd8(r, 0x0B72D6 + i));
    }
    v2r_set_a(r, 0, 0x0B72D6 + 0x800u);
    v2r_set_a(r, 1, PALETTE_SETS + 0x800u);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* The equipment screen's pictures and palette read at the start of the game. */
static void load_screen_files(v2r_ctx *r)
{
    static const struct {
        uint16_t number;
        uint32_t extension, address;
    } files[] = {
        {0x28, 0x41363820, 0x0B0AD6}, /* A68 */
        {0x29, 0x41363820, 0x0B4AD6},
        {0x2A, 0x58504120, 0x0B72D6}, /* XPA */
    };

    for (size_t i = 0; i < sizeof files / sizeof files[0]; ++i) {
        wr16(r, 0x090F24, files[i].number);
        wr32(r, 0x091072, files[i].extension);
        wr32(r, 0x09106E, files[i].address);
        load_file(r);
    }
}

/* The scroll of graphic pages 0 and 1 at the origin, or back to the scenery's. */
static void scroll_origin(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    o_wr16(r, CRTC_R12, 0);
    o_wr16(r, CRTC_R14, 0);
    o_wr16(r, CRTC_R13, 0);
    o_wr16(r, CRTC_R15, 0);
    v2r_call(r, SUPER_LEAVE);
}

static void scroll_back(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    o_wr16(r, CRTC_R12, rd16(r, V_NEAR_X));
    o_wr16(r, CRTC_R14, rd16(r, V_NEAR_X));
    o_wr16(r, CRTC_R13, rd16(r, V_NEAR_Y));
    o_wr16(r, CRTC_R15, rd16(r, V_NEAR_Y));
    v2r_call(r, SUPER_LEAVE);
}

/* Graphic pages 0 and 1 cleared, the graphic layers 2 and 3 hidden. */
static void graphics_clear(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    for (uint32_t i = 0; i < 0x20000; ++i) {
        wr32(r, GRAPHIC_PAGE + 4u * i, 0);
    }
    v2r_set_a(r, 0, GRAPHIC_PAGE + 0x80000u);
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0);
    o_wr16(r, VC_R2, (uint16_t)(o_rd16(r, VC_R2) & 0xFFF3u));
    v2r_call(r, SUPER_LEAVE);
}

static void graphics_shown(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    o_wr16(r, VC_R2, (uint16_t)(o_rd16(r, VC_R2) | 0xFu));
    v2r_call(r, SUPER_LEAVE);
}

/* CRTC set V_CRTC_SET (R0-R8, R20) written after the blank. */
static void crtc_set(v2r_ctx *r)
{
    uint32_t from;

    v2r_call(r, SUPER_ENTER);
    v2r_call(r, WAIT_BLANK);
    v2r_set_d(r, 0, (uint32_t)rd16(r, V_CRTC_SET) * 0x14u);
    from = plus_signed(CRTC_SETS, v2r_d(r, 0));
    for (unsigned i = 0; i < 9; ++i) {
        o_wr16(r, CRTC + 2u * i, rd16(r, from + 2u * i));
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 1, CRTC + 0x12u);
    o_wr16(r, CRTC_R20, rd16(r, from + 0x12u));
    v2r_set_a(r, 0, from + 0x14u);
    v2r_call(r, SUPER_LEAVE);
}

static void crtc_screen(v2r_ctx *r)
{
    wr16(r, V_CRTC_SET, 0);
    crtc_set(r);
}

static void crtc_act(v2r_ctx *r)
{
    wr16(r, V_CRTC_SET, 1);
    crtc_set(r);
}

/* Sixteen steps of a palette fade. */
static void fade_steps(v2r_ctx *r)
{
    wr16(r, V_FADE_STEP, 1);
    for (int16_t n = 0xF; n >= 0; --n) {
        const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | (uint16_t)n;

        v2r_set_d(r, 0, d0);
        v2r_call(r, GJIWA_STEP);
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)(n - 1));
    }
}

static void fade_twice(v2r_ctx *r)
{
    fade_steps(r);
    fade_steps(r);
}

/* The palettes cleared and faded, BG off between the fades. */
static void palettes_cleared(v2r_ctx *r)
{
    v2r_call(r, CLEAR_PALETTE);
    fade_steps(r);
    v2r_call(r, SUPER_ENTER);
    o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) & 0xFDFFu));
    v2r_call(r, SUPER_LEAVE);
    fade_steps(r);
}

/* The text palette cleared, then faded in 32 steps. */
static void text_palette_fade(v2r_ctx *r)
{
    v2r_call(r, CLEAR_TEXT_PALETTE);
    for (int16_t n = 0x1F; n >= 0; --n) {
        const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | (uint16_t)n;

        v2r_set_d(r, 0, d0);
        v2r_call(r, TEXT_FADE);
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)(n - 1));
    }
}

/* Both palettes cleared, faded together 16 steps, BG off, 16 steps more. */
static void palettes_fade(v2r_ctx *r)
{
    v2r_call(r, CLEAR_PALETTE);
    v2r_call(r, CLEAR_TEXT_PALETTE);
    wr16(r, V_FADE_STEP, 1);
    for (unsigned pass = 0; pass < 2; ++pass) {
        if (pass == 1) {
            v2r_call(r, SUPER_ENTER);
            o_wr16(r, BG_CONTROL, (uint16_t)(o_rd16(r, BG_CONTROL) & 0xFDFFu));
            v2r_call(r, SUPER_LEAVE);
        }
        v2r_set_d16(r, 0, 0xF);
        for (int16_t n = 0xF; n >= 0; --n) {
            const uint32_t d0 = (v2r_d(r, 0) & 0xFFFF0000u) | (uint16_t)n;

            v2r_set_d(r, 0, d0);
            v2r_call(r, TEXT_FADE);
            v2r_call(r, GJIWA_STEP);
            v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)(n - 1));
        }
    }
}

/* Text VRAM's first $8000 bytes cleared on the four planes at once (CRTC R21). */
static void text_clear_words(v2r_ctx *r)
{
    for (uint32_t i = 0; i < 0x2000; ++i) {
        wr32(r, 0xE00000u + 4u * i, 0);
    }
    v2r_set_a(r, 0, 0xE08000);
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0);
}

static void text_all_planes(v2r_ctx *r)
{
    o_wr16(r, CRTC_R21, 0x1F0);
}

static void text_one_plane(v2r_ctx *r)
{
    o_wr16(r, CRTC_R21, 0);
}

static void text_clear(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    text_all_planes(r);
    text_clear_words(r);
    text_one_plane(r);
    v2r_call(r, SUPER_LEAVE);
}

static void keys_cleared(v2r_ctx *r)
{
    wr16(r, V_ATTACK_KEY, 0);
    wr16(r, V_MAGIC_KEY, 0);
}

/* The equipment screen's music (4), and the sound driver's function -8. */
static void screen_music(v2r_ctx *r)
{
    wr16(r, V_MUSIC, 4);
    v2r_call(r, MUSIC_START);
    v2r_set_d(r, 0, 0xFFFFFFF8u);
    v2r_set_d(r, 1, 0);
    v2r_trap(r, 0);
}

static void screen_opening(v2r_ctx *r)
{
    wr16(r, V_SCREEN_OPEN, 0);
}

static void screen_closing(v2r_ctx *r)
{
    wr16(r, V_SCREEN_OPEN, 0xFF);
}

/* The palette turned by the frame interrupt: installed (every 4 frames' count), removed. */
static void palette_turning(v2r_ctx *r)
{
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, 0x6C); /* _VDISPST */
    v2r_set_a(r, 1, PALETTE_HANDLER);
    v2r_set_d(r, 1, 4);
    v2r_iocs(r, 0x6C);
}

static void palette_still(v2r_ctx *r)
{
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, 0x6C);
}

/* The frame interrupt: the next of four palettes set, its colour $99 made $C7E6 first. */
static void palette_turn(v2r_ctx *r)
{
    uint32_t from;

    wr16(r, V_PALETTE_FRAME, (uint16_t)(rd16(r, V_PALETTE_FRAME) + 1u));
    from = PALETTE_SETS + (uint32_t)((rd16(r, V_PALETTE_FRAME) & 3u) << 9);
    wr16(r, from + 0x132u, 0xC7E6);
    for (unsigned i = 0; i < 0x100; ++i) {
        o_wr16(r, GRAPHIC_PALETTE + 2u * i, rd16(r, from + 2u * i));
    }
}

static void layers_order(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
    o_wr8(r, VC_R1, 0x12);
    v2r_call(r, SUPER_LEAVE);
}

/*
 * The screen set up: its labels, palettes, pictures, music, windows and
 * turning palette. What is made ready behind the black screen is a loading
 * scope (native/rewrite.h); the fades and the windows keep their time.
 */
static void screen_enter(v2r_ctx *r)
{
    screen_opening(r);
    labels(r);
    v2r_call(r, 0x08C0CA); /* the music faded out */
    palettes_cleared(r);
    v2r_loading_begin(r);
    graphics_clear(r);
    screen_music(r);
    screen_pictures(r);
    text_clear(r);
    v2r_call(r, TEXT_PALETTE_INIT);
    scroll_origin(r);
    crtc_screen(r);
    v2r_loading_end(r);
    title_windows(r);
    fade_twice(r);
    palette_turning(r);
    equipment_pictures(r);
}

/* Back to the act: the turning stopped, the palettes, text VRAM, CRTC and scroll set back. */
static void screen_leave(v2r_ctx *r)
{
    screen_closing(r);
    palette_still(r);
    v2r_call(r, 0x08C0CA);
    v2r_loading_begin(r);
    v2r_call(r, GPACLS);
    v2r_call(r, TEXT_PALETTE_OFF);
    text_clear(r);
    crtc_act(r);
    scroll_back(r);
    graphics_shown(r);
    layers_order(r);
    v2r_loading_end(r);
    keys_cleared(r);
}

/* The equipment screen: set up, its menus, left. */
static void equipment_screen(v2r_ctx *r)
{
    v2_phase_note(V2_PHASE_MENU);
    screen_enter(r);
    main_menu_call(r);
    screen_leave(r);
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}
#define H(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, true, false}
/* Routines that unpack large pictures (LZSS): a larger budget. */
#define LONG(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 300000000u, false, false}

/*
 * Not attached, compared in their callers (they go back to their first
 * instruction): main_menu ($087B98), wait_magic_key ($087ED8).
 */
const v2r_routine v2_equipment_table[] = {
    S(0x087B7C, equipment_screen),   S(0x087B90, main_menu_call),    S(0x087BF4, weapon_menu),
    S(0x087C1E, suit_menu),          S(0x087C4E, magic_menu),        S(0x087C78, weapon_window),
    S(0x087C86, suit_window),        S(0x087C94, magic_window),      S(0x087CA2, menu_choose),
    S(0x087CEC, choose_weapon),      LONG(0x087D2E, choose_suit),    S(0x087E4C, suit_check),
    S(0x087EA6, suit_refused),       S(0x087EF6, choose_magic),      S(0x087F3A, list_weapons),
    S(0x087F76, list_suits),         S(0x087FB2, list_magics),       S(0x087FEE, item_line),
    S(0x088060, write_line),         S(0x0880A4, suit_stats),        S(0x0880F4, suit6),
    S(0x088116, suit6_without_flag), S(0x088136, suit6_with_flag),   S(0x088156, suit6_close),
    S(0x088174, wait_key),           S(0x0881A0, short_delay),       S(0x0881AC, number_maximum),
    S(0x0881E8, number_health),      S(0x088224, number_armour),     S(0x088260, number_counter),
    S(0x08829C, write_number),       S(0x0882EC, stats_window),      S(0x088326, refusal_window),
    S(0x088360, refusal_text),       S(0x0883A4, suit6_window),      S(0x088428, suit6_message_a),
    S(0x088440, suit6_message_b),    S(0x088458, suit6_text_window), S(0x088492, suit6_text),
    S(0x0884D4, stats_labels),       S(0x088518, count_weapons),     S(0x08853E, count_suits),
    S(0x088564, count_magics),       S(0x08858A, open_list_window),  S(0x088592, list_window),
    LONG(0x0885D6, screen_enter),    S(0x088632, screen_leave),      S(0x088676, keys_cleared),
    S(0x088688, screen_music),       S(0x08869E, screen_opening),    S(0x0886A8, screen_closing),
    S(0x0886B2, palette_turning),    S(0x0886C6, palette_still),     H(0x0886CE, palette_turn),
    S(0x08870A, layers_order),       S(0x088720, title_windows),     S(0x08872E, labels),
    S(0x0887D6, label_line),         S(0x0887FC, title_window),      S(0x088880, menu_window),
    S(0x0888BA, equipment_pictures), S(0x0888CE, put_first),         S(0x08895E, suit_picture),
    S(0x088916, put_second),         S(0x0889B8, scroll_origin),     S(0x0889E6, scroll_back),
    S(0x088A1C, graphics_clear),     S(0x088A46, graphics_shown),    S(0x088A5C, load_screen_files),
    S(0x088AC4, screen_pictures),    S(0x088BEA, crtc_screen),       S(0x088BFA, crtc_act),
    S(0x088C0A, crtc_set),           S(0x088C46, fade_twice),        S(0x088C54, text_palette_fade),
    S(0x088C72, text_clear),         S(0x088C92, text_clear_words),  S(0x088CA8, text_all_planes),
    S(0x088CB2, text_one_plane),     S(0x088CBC, palettes_cleared),  S(0x088CE4, fade_steps),
    S(0x088D04, palettes_fade),      S(0x08CCCE, menu_select),       S(0x08CE86, cursor_up),
    S(0x08CEA2, cursor_down),        S(0x08CEEE, cursor_sound),      S(0x08CF1A, cursor_bar),
    S(0x090C24, mouse_on),           S(0x090C2A, mouse_off),         S(0x090C30, mouse_read),
};

const size_t v2_equipment_table_count = sizeof v2_equipment_table / sizeof v2_equipment_table[0];
