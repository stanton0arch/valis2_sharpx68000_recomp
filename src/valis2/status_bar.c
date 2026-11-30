/*
 * The status bar (act.h): the bottom of the screen during an act, drawn in
 * text VRAM (the four planes, 16 colours from the text palette).
 *
 * Its pictures are files read by number when the act starts (301-306, .XGT
 * without their 4-byte header; the palette 400, .XPA): the bar itself (512
 * dots by 32 lines from line $C0), the weapons and the magics (16x16), the
 * gauges' segments (8x7, a half each for the upper and the lower gauge), the
 * digits (16x16). A picture has 4 bits a dot, two dots a byte, the high
 * nibble first; drawn into the planes, a dot of colour 0 becomes colour 3.
 *
 * On the bar: the weapon (shown when there is one) and its level, the magic
 * held, the counter (two digits), Yuko's health on the upper gauge (the
 * maximum in empty segments, then the health in full ones, a segment for two
 * points, 28 at most) and an enemy's on the lower gauge.
 */
#include "valis2/act.h"

enum {
    V_SEGMENT = 0x09B77E,      /* word: the segment drawn, from 0 */
    V_SEGMENT_KIND = 0x09B792, /* word: 0 none, 1 empty, 2 full */
    V_BAR_X = 0x09B780,        /* words: where a picture goes, in dots */
    V_BAR_Y = 0x09B782,
    V_BAR_SOURCE = 0x09B784, /* long: the picture */
    V_BAR_AT = 0x09B788,     /* long: its first byte in text VRAM plane 0 */
    V_BAR_ROWS = 0x09B78C,   /* word: its lines */
    V_ROWS_LEFT = 0x09B78E,
    V_BAR_BYTES = 0x09B790,    /* word: its width, in bytes of a plane (8 dots) */
    V_SHOWN_WEAPON = 0x09B794, /* words: what the bar shows */
    V_SHOWN_LEVEL = 0x09B796,
    V_SHOWN_MAGIC = 0x09B798,
    V_PART = 0x09B79A, /* words: the file loaded (from 301), the palette (from 400) */
    V_PALETTE_PART = 0x09B79C,
    V_ENEMY_HEALTH = 0x0976EA, /* words: the enemy shown on the lower gauge */
    V_ENEMY_HEALTH_MAX = 0x0976EC,
    V_FILE_NUMBER = 0x090F24,
    V_FILE_EXTENSION = 0x091072,
    V_FILE_ADDRESS = 0x09106E,
    V_FILE_SIZE = 0x08C83C,
    DOTS = 0x0D5A6E, /* where a file is read */
    BAR_PICTURE = 0x0B7ED6,
    ICONS = 0x0BA1FE,    /* weapons, then magics from the 11th, $80 bytes each */
    SEGMENTS = 0x0BADB6, /* by kind: the upper half, the lower half, $1C bytes each */
    DIGITS = 0x0BAE7E,   /* $40 bytes each */
    PART_6 = 0x0BB13A,
    PALETTE = 0x0BB45A,
    TEXT_PALETTE = 0xE82200,
    TEXT_VRAM = 0xE00000,
    TEXT_PLANE = 0x20000,
    TEXT_LINE = 0x80,
    GAUGE_SEGMENTS = 0x1C,
    XGT = 0x58475420, /* "XGT ": the extension and attribute of a file's name */
    XPA = 0x58504120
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

/* Where the picture goes in text VRAM: line V_BAR_Y, byte V_BAR_X / 8. */
static void status_address(v2r_ctx *r)
{
    const uint32_t line = (uint32_t)rd16(r, V_BAR_Y) * TEXT_LINE;
    const uint16_t column = (uint16_t)(rd16(r, V_BAR_X) >> 3);
    const uint32_t offset = (line & 0xFFFF0000u) | (uint16_t)((uint16_t)line + column);

    v2r_set_d(r, 0, offset);
    v2r_set_d(r, 1, column);
    v2r_set_a(r, 0, TEXT_VRAM + offset);
    wr32(r, V_BAR_AT, TEXT_VRAM + offset);
}

/*
 * The picture V_BAR_SOURCE drawn at V_BAR_AT: V_BAR_ROWS lines of
 * V_BAR_BYTES bytes in each plane, four bytes of the picture (eight dots)
 * for a byte of each plane. Bit 3 of a dot goes to plane 3, bit 0 to plane
 * 0; a dot of colour 0 is drawn in colour 3.
 */
static void status_draw(v2r_ctx *r)
{
    uint32_t from;
    uint32_t line;
    uint32_t d0 = 0;
    uint32_t d1 = 0;
    uint32_t d2 = 0;
    uint32_t d3 = 0;
    uint32_t d4 = 0;
    uint32_t d5 = v2r_d(r, 5);
    /* Each byte of the picture split into four planes bit by bit: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 92);

    status_address(r);
    from = rd32(r, V_BAR_SOURCE);
    line = rd32(r, V_BAR_AT);
    wr16(r, V_ROWS_LEFT, rd16(r, V_BAR_ROWS));
    do {
        const uint16_t bytes = rd16(r, V_BAR_BYTES);
        uint32_t at = line;

        d5 = (d5 & 0xFFFF0000u) | (uint16_t)(bytes - 1u);
        for (uint16_t n = 0; n <= (uint16_t)(bytes - 1u); ++n) {
            d1 = d2 = d3 = d4 = 0;
            for (int bit = 7; bit >= 0; bit -= 2) {
                const uint8_t pair = o_rd8(r, from++);

                d0 = (d0 & 0xFFFFFF00u) | pair;
                for (int half = 0; half < 2; ++half) {
                    const uint8_t dot = (uint8_t)(half == 0 ? pair >> 4 : pair & 0xFu);
                    const int b = bit - half;

                    if (dot & 8u) {
                        d1 |= 1u << b;
                    }
                    if (dot & 4u) {
                        d2 |= 1u << b;
                    }
                    if (dot & 2u) {
                        d3 |= 1u << b;
                    }
                    if (dot & 1u) {
                        d4 |= 1u << b;
                    }
                }
            }
            d0 = (uint8_t)~(d1 | d2 | d3 | d4); /* the dots of colour 0 */
            d3 |= d0;
            d4 |= d0;
            o_wr8(r, at, (uint8_t)d4);
            o_wr8(r, at + TEXT_PLANE, (uint8_t)d3);
            o_wr8(r, at + 2u * TEXT_PLANE, (uint8_t)d2);
            o_wr8(r, at + 3u * TEXT_PLANE, (uint8_t)d1);
            ++at;
        }
        d5 = (d5 & 0xFFFF0000u) | 0xFFFFu;
        line += TEXT_LINE;
        wr16(r, V_ROWS_LEFT, (uint16_t)(rd16(r, V_ROWS_LEFT) - 1u));
    } while (rd16(r, V_ROWS_LEFT) != 0);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, line);
    v2r_set_a(r, 2, line + TEXT_PLANE);
    v2r_set_a(r, 3, line + 2u * TEXT_PLANE);
    v2r_set_a(r, 4, line + 3u * TEXT_PLANE);
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    v2r_set_d(r, 2, d2);
    v2r_set_d(r, 3, d3);
    v2r_set_d(r, 4, d4);
    v2r_set_d(r, 5, d5);
    v2r_set_d(r, 6, 0xFFFF);
    v2r_set_d16(r, 7, 0xFFFF);
    v2r_access_cost(r, cost);
}

/* A picture of the bar drawn: place, picture, lines and width (in bytes of a plane). */
static void draw_at(v2r_ctx *r, uint16_t x, uint16_t y, uint32_t picture, uint16_t rows,
                    uint16_t bytes)
{
    wr16(r, V_BAR_X, x);
    wr16(r, V_BAR_Y, y);
    v2r_set_a(r, 0, picture);
    wr32(r, V_BAR_SOURCE, picture);
    wr16(r, V_BAR_ROWS, rows);
    wr16(r, V_BAR_BYTES, bytes);
    status_draw(r);
}

/* Segment V_SEGMENT of the upper gauge, of kind V_SEGMENT_KIND. */
static void status_upper_segment(v2r_ctx *r)
{
    const uint16_t x = (uint16_t)((uint16_t)(rd16(r, V_SEGMENT) << 3) + 0x20u);
    const uint32_t offset = (uint32_t)rd16(r, V_SEGMENT_KIND) * 0x38u;

    v2r_set_d(r, 0, offset);
    draw_at(r, x, 0xF1, SEGMENTS + (uint32_t)(int32_t)(int16_t)(uint16_t)offset, 7, 1);
}

/* The same on the lower gauge. */
static void status_lower_segment(v2r_ctx *r)
{
    const uint16_t x = (uint16_t)((uint16_t)(rd16(r, V_SEGMENT) << 3) + 0x20u);
    const uint32_t offset = ((uint32_t)rd16(r, V_SEGMENT_KIND) * 0x38u & 0xFFFF0000u) |
                            (uint16_t)((uint16_t)(rd16(r, V_SEGMENT_KIND) * 0x38u) + 0x1Cu);

    v2r_set_d(r, 0, offset);
    draw_at(r, x, 0xF8, SEGMENTS + (uint32_t)(int32_t)(int16_t)(uint16_t)offset, 7, 1);
}

/* Both gauges cleared: their 28 segments drawn as none. */
static void status_gauges_clear(v2r_ctx *r)
{
    wr16(r, V_SEGMENT, 0);
    wr16(r, V_SEGMENT_KIND, 0);
    for (int16_t n = GAUGE_SEGMENTS - 1; n >= 0; --n) {
        const uint32_t d0 = v2r_d(r, 0);

        status_upper_segment(r);
        status_lower_segment(r);
        wr16(r, V_SEGMENT, (uint16_t)(rd16(r, V_SEGMENT) + 1u));
        v2r_set_d(r, 0, (d0 & 0xFFFF0000u) | (uint16_t)(n - 1));
    }
}

/*
 * Segments from the first, a segment for two points (28 at most), drawn by
 * draw of kind. The count is that of a DBRA loop: no segment at all makes
 * 65536 of them (the gauge of an enemy whose maximum is 0: the game stops
 * for a minute or so).
 */
static void gauge(v2r_ctx *r, uint16_t points, uint16_t kind, void (*draw)(v2r_ctx *r))
{
    uint16_t n = (uint16_t)(points >> 1);

    if (n >= GAUGE_SEGMENTS) {
        n = GAUGE_SEGMENTS;
    }
    wr16(r, V_SEGMENT, 0);
    wr16(r, V_SEGMENT_KIND, kind);
    --n;
    do {
        const uint32_t d1 = (v2r_d(r, 1) & 0xFFFF0000u) | n;

        draw(r);
        wr16(r, V_SEGMENT, (uint16_t)(rd16(r, V_SEGMENT) + 1u));
        v2r_set_d(r, 1, (d1 & 0xFFFF0000u) | (uint16_t)(n - 1u));
    } while (n-- != 0);
}

/* The maximum: empty segments. */
static void gauge_max(v2r_ctx *r, uint32_t address, void (*draw)(v2r_ctx *r))
{
    const uint16_t points = rd16(r, address);

    v2r_set_d16(r, 1, (uint16_t)(points >> 1));
    gauge(r, points, 1, draw);
}

/* The current points: nothing when not positive (or under 2). */
static void gauge_now(v2r_ctx *r, uint32_t address, void (*draw)(v2r_ctx *r))
{
    const uint16_t points = rd16(r, address);

    v2r_set_d16(r, 1, points);
    if ((int16_t)points <= 0) {
        return;
    }
    v2r_set_d16(r, 1, (uint16_t)(points >> 1));
    if ((int16_t)(points >> 1) <= 0) {
        return;
    }
    gauge(r, points, 2, draw);
}

static void status_health_max(v2r_ctx *r)
{
    gauge_max(r, V_HEALTH_MAX, status_upper_segment);
}

static void status_health_now(v2r_ctx *r)
{
    gauge_now(r, V_HEALTH, status_upper_segment);
}

/* Yuko's health on the upper gauge. */
static void status_health(v2r_ctx *r)
{
    status_health_max(r);
    status_health_now(r);
}

static void status_enemy_max(v2r_ctx *r)
{
    gauge_max(r, V_ENEMY_HEALTH_MAX, status_lower_segment);
}

static void status_enemy_now(v2r_ctx *r)
{
    gauge_now(r, V_ENEMY_HEALTH, status_lower_segment);
}

/* An enemy's health on the lower gauge. */
static void status_enemy(v2r_ctx *r)
{
    status_enemy_max(r);
    status_enemy_now(r);
}

/*
 * DIVU.W of a register by a word: the remainder in the high word and the
 * quotient in the low one; unchanged when the quotient does not fit a word.
 */
static uint32_t divu_w(uint32_t dividend, uint16_t divisor)
{
    const uint32_t quotient = dividend / divisor;

    if (quotient > 0xFFFFu) {
        return dividend;
    }
    return (dividend % divisor) << 16 | quotient;
}

/*
 * The counter (99 at most): its two digits. The tens are divided from the
 * whole of D0 (its high word as the caller left it), as the routine does.
 */
static void status_counter(v2r_ctx *r)
{
    uint32_t d0;

    if (rd16(r, V_COUNTER) >= 0x63) {
        wr16(r, V_COUNTER, 0x63);
    }
    wr16(r, V_BAR_X, 0xA8);
    wr16(r, V_BAR_Y, 0xD6);
    d0 = divu_w((v2r_d(r, 0) & 0xFFFF0000u) | rd16(r, V_COUNTER), 10);
    d0 = (d0 & 0xFFFFu) * 0x40u;
    v2r_set_d(r, 0, d0);
    draw_at(r, 0xA8, 0xD6, DIGITS + (uint32_t)(int32_t)(int16_t)(uint16_t)d0, 0x10, 1);
    wr16(r, V_BAR_X, 0xB0);
    wr16(r, V_BAR_Y, 0xD6);
    d0 = divu_w((v2r_d(r, 0) & 0xFFFF0000u) | rd16(r, V_COUNTER), 10);
    d0 = (d0 >> 16 | d0 << 16) & 0xFFFFu;
    d0 *= 0x40u;
    v2r_set_d(r, 0, d0);
    draw_at(r, 0xB0, 0xD6, DIGITS + (uint32_t)(int32_t)(int16_t)(uint16_t)d0, 0x10, 1);
}

/* An icon (16x16, $80 bytes): number from 1 (0: nothing drawn), first in the icons. */
static void icon(v2r_ctx *r, uint16_t x, uint16_t number, uint16_t first)
{
    uint32_t d0;

    wr16(r, V_BAR_X, x);
    wr16(r, V_BAR_Y, 0xD6);
    v2r_set_a(r, 0, ICONS);
    v2r_set_d16(r, 0, number);
    if (number == 0) {
        return;
    }
    d0 = (uint32_t)(uint16_t)(number - 1u + first) * 0x80u;
    v2r_set_d(r, 0, d0);
    draw_at(r, x, 0xD6, ICONS + (uint32_t)(int32_t)(int16_t)(uint16_t)d0, 0x10, 2);
}

static void status_weapon(v2r_ctx *r)
{
    icon(r, 0x58, rd16(r, V_SHOWN_WEAPON), 0);
}

static void status_magic(v2r_ctx *r)
{
    icon(r, 0x98, rd16(r, V_SHOWN_MAGIC), 10);
}

/* The weapon's level: a digit. */
static void status_level(v2r_ctx *r)
{
    const uint32_t d0 = (uint32_t)rd16(r, V_SHOWN_LEVEL) * 0x40u;

    v2r_set_d(r, 0, d0);
    draw_at(r, 0x50, 0xD6, DIGITS + (uint32_t)(int32_t)(int16_t)(uint16_t)d0, 0x10, 1);
}

/* What the bar shows: the weapon, its level, the magic, the counter, the health. */
static void status_bar(v2r_ctx *r)
{
    wr16(r, V_SHOWN_WEAPON, rd16(r, V_WEAPON));
    wr16(r, V_SHOWN_LEVEL, rd16(r, V_WEAPON_LEVEL));
    wr16(r, V_SHOWN_MAGIC, rd16(r, V_MAGIC));
    status_weapon(r);
    status_level(r);
    status_magic(r);
    status_counter(r);
    status_health(r);
}

/* The bar itself, 512 dots by 32 lines, from line $C0. */
static void status_frame(v2r_ctx *r)
{
    draw_at(r, 0, 0xC0, BAR_PICTURE, 0x40, 0x20);
}

/* The text palette's first block: the bar's colours, or black. */
static void status_palette(v2r_ctx *r)
{
    for (unsigned i = 0; i < 16; ++i) {
        o_wr16(r, TEXT_PALETTE + 2u * i, rd16(r, PALETTE + 2u * i));
    }
    v2r_set_a(r, 0, PALETTE + 0x20u);
    v2r_set_a(r, 1, TEXT_PALETTE + 0x20u);
    v2r_set_d16(r, 0, 0xFFFF);
}

static void status_palette_black(v2r_ctx *r)
{
    for (unsigned i = 0; i < 16; ++i) {
        o_wr16(r, TEXT_PALETTE + 2u * i, 0);
    }
    v2r_set_a(r, 0, PALETTE);
    v2r_set_a(r, 1, TEXT_PALETTE + 0x20u);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* The bar drawn whole: black, the frame, the colours, the gauges cleared, what it shows. */
static void status_setup(v2r_ctx *r)
{
    status_palette_black(r);
    status_frame(r);
    status_palette(r);
    status_gauges_clear(r);
    status_bar(r);
}

/* File 300 + V_PART (.XGT) read to DOTS. */
static void status_load_part(v2r_ctx *r)
{
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_PART) + 0x12Cu));
    wr16(r, V_FILE_NUMBER, (uint16_t)v2r_d(r, 0));
    wr32(r, V_FILE_EXTENSION, XGT);
    wr32(r, V_FILE_ADDRESS, DOTS);
    load_file(r);
}

/* File 400 + V_PALETTE_PART (.XPA) read to PALETTE. */
static void status_load_palette(v2r_ctx *r)
{
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, V_PALETTE_PART) + 0x190u));
    wr16(r, V_FILE_NUMBER, (uint16_t)v2r_d(r, 0));
    wr32(r, V_FILE_EXTENSION, XPA);
    wr32(r, V_FILE_ADDRESS, PALETTE);
    load_file(r);
}

/* The file read copied without its header (bytes, D0 + 1 of them, D0 the file's size). */
static void copy_part(v2r_ctx *r, uint32_t to)
{
    uint32_t count = rd32(r, V_FILE_SIZE);
    uint32_t from = DOTS + 4u;

    do {
        o_wr8(r, to++, o_rd8(r, from++));
        count = (count & 0xFFFF0000u) | (uint16_t)(count - 1u);
    } while ((uint16_t)count != 0xFFFF);
    v2r_set_d(r, 0, count);
    v2r_set_a(r, 0, from);
    v2r_set_a(r, 1, to);
}

/* Part 1, the frame: its $8CA longs copied; with it the palette. */
static void status_load_frame(v2r_ctx *r)
{
    wr16(r, V_PART, 1);
    status_load_part(r);
    wr16(r, V_PALETTE_PART, 1);
    status_load_palette(r);
    for (uint32_t i = 0; i < 0x8CA; ++i) {
        wr32(r, BAR_PICTURE + 4u * i, rd32(r, DOTS + 4u + 4u * i));
    }
    v2r_set_a(r, 0, DOTS + 4u + 4u * 0x8CA);
    v2r_set_a(r, 1, BAR_PICTURE + 4u * 0x8CA);
    v2r_set_d16(r, 0, 0xFFFF);
}

/* Parts 2 and 3: the weapons, then the magics after them. */
static void status_load_icons(v2r_ctx *r)
{
    uint32_t end;

    wr16(r, V_PART, 2);
    status_load_part(r);
    copy_part(r, ICONS);
    end = v2r_a(r, 1);
    wr16(r, V_PART, 3);
    status_load_part(r);
    copy_part(r, end);
}

static void status_load_segments(v2r_ctx *r)
{
    wr16(r, V_PART, 4);
    status_load_part(r);
    copy_part(r, SEGMENTS);
}

static void status_load_digits(v2r_ctx *r)
{
    wr16(r, V_PART, 5);
    status_load_part(r);
    copy_part(r, DIGITS);
}

static void status_load_part6(v2r_ctx *r)
{
    wr16(r, V_PART, 6);
    status_load_part(r);
    copy_part(r, PART_6);
}

/* The bar's pictures and palette read at the start of the game. */
static void status_load(v2r_ctx *r)
{
    status_load_frame(r);
    status_load_icons(r);
    status_load_segments(r);
    status_load_digits(r);
    status_load_part6(r);
}

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}
/* An enemy gauge of no segment draws 65536 of them: a minute of the game's time. */
#define LONG(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 1500000000u, false, false}

const v2r_routine v2_status_bar_table[] = {
    S(0x088D66, status_load),          S(0x088D7C, status_setup),
    S(0x088D90, status_bar),           S(0x088DC2, status_health),
    LONG(0x088DC8, status_enemy),      S(0x088DD2, status_health_max),
    S(0x088E0E, status_health_now),    LONG(0x088E54, status_enemy_max),
    S(0x088E90, status_enemy_now),     S(0x088ED6, status_counter),
    S(0x088F6C, status_weapon),        S(0x088FAE, status_level),
    S(0x088FEC, status_magic),         S(0x089062, status_gauges_clear),
    S(0x089090, status_upper_segment), S(0x0890D8, status_lower_segment),
    S(0x08912E, status_load_frame),    S(0x089160, status_load_icons),
    S(0x0891AE, status_load_segments), S(0x0891D6, status_load_digits),
    S(0x0891FE, status_load_part6),    S(0x089226, status_frame),
    S(0x089254, status_palette),       S(0x08926C, status_palette_black),
    S(0x089286, status_draw),          S(0x089338, status_address),
    S(0x089360, status_load_part),     S(0x08938A, status_load_palette),
};

const size_t v2_status_bar_table_count = sizeof v2_status_bar_table / sizeof v2_status_bar_table[0];
