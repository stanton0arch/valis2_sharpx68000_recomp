/*
 * The player of the visual scenes (visual.h): what the three overlays share,
 * the same code at other addresses in each.
 *
 * The routines that read the disk (a file loaded until it is, the disk asked
 * for again) loop back to their first instruction and stay translated. The
 * main program of the players (visual_play and each overlay's preparation)
 * sets CRTC R20, which changes how video memory behaves, and lasts the whole
 * scene: it is never compared, and is written for the time the rewrites run
 * in place of the translated code. The scene and its reading of the controls
 * note the phase of a visual scene (phase.h); the music mode, which reads them
 * with the same routine, notes its own.
 */
#include "valis2/visual.h"

#include "lang/glyphs.h"
#include "lang/scripts.h"

#include "valis2/delays.h"
#include "valis2/display.h"
#include "valis2/phase.h"

enum {
    IOCS_BITSNS = 0x04,
    IOCS_FNTADR = 0x16,
    IOCS_JOYGET = 0x3B,
    IOCS_VDISPST = 0x6C,
    FONT_16 = 8, /* _FNTADR: the 16-dot font */
    COLOURS = 256,
    SPRITE_COUNT = 128,
    FIRST_TEXT_SPRITE = 2,
    BG_LINE = 0x40,    /* BG cells a line of the BG data area */
    BG_END = 0xEC0000, /* end of BG data area 1 */
    BG_INSIDE = 0x100, /* the cell of the inside of the text box */
    TEXT_VRAM_END = 0xE40000,
    CRTC_R20 = 0xE80028,
    GVRAM_END = 0xC80000 /* the end of the page of 1024 x 1024 (16 colours) cleared */
};

/* The words of the cursor block (visual_player.cursor). */
enum { CURSOR_X, CURSOR_Y, CURSOR_SPRITE, WINDOW_LEFT, WINDOW_TOP, WINDOW_WIDTH, WINDOW_HEIGHT };

static uint32_t cursor_word(const visual_player *p, unsigned which)
{
    return p->cursor + 2u * which;
}

/* The registers a routine keeps (MOVEM to and from the stack). */
typedef struct saved {
    uint32_t d[8], a[7];
} saved;

static saved save_registers(const v2r_ctx *r)
{
    saved s;

    for (unsigned n = 0; n < 8; ++n) {
        s.d[n] = v2r_d(r, n);
    }
    for (unsigned n = 0; n < 7; ++n) {
        s.a[n] = v2r_a(r, n);
    }
    return s;
}

/* Puts back Dn for each bit n of d, An for each bit n of a. */
static void restore_registers(v2r_ctx *r, const saved *s, unsigned d, unsigned a)
{
    for (unsigned n = 0; n < 8; ++n) {
        if ((d >> n) & 1u) {
            v2r_set_d(r, n, s->d[n]);
        }
    }
    for (unsigned n = 0; n < 7; ++n) {
        if ((a >> n) & 1u) {
            v2r_set_a(r, n, s->a[n]);
        }
    }
}

/* MOVEM.W from the stack: the words pushed, back sign-extended. */
static void reload_words_extended(v2r_ctx *r, const uint32_t words[8])
{
    for (unsigned n = 0; n < 8; ++n) {
        v2r_set_d(r, n, (uint32_t)(int32_t)(int16_t)words[n]);
    }
}

static void or16(v2r_ctx *r, uint32_t address, uint16_t bits)
{
    v2r_wr16(r, address, (uint16_t)(v2r_rd16(r, address) | bits));
}

static void and16(v2r_ctx *r, uint32_t address, uint16_t bits)
{
    v2r_wr16(r, address, (uint16_t)(v2r_rd16(r, address) & bits));
}

/* ---------------------------------------------------------------------------------------------
 * Frames
 */

void visual_frame(v2r_ctx *r)
{
    display_wait_frame(r);
}

void visual_frames(v2r_ctx *r, uint32_t counter, uint16_t count)
{
    v2r_wr16(r, counter, count);
    do {
        visual_frame(r);
        v2r_wr16(r, counter, (uint16_t)(v2r_rd16(r, counter) - 1u));
    } while (v2r_rd16(r, counter) != 0);
}

/* ---------------------------------------------------------------------------------------------
 * The text box in BG1, a frame of an animation
 */

/*
 * BG data area 1 filled: D2.w lines of D1.w cells of the inside of the box
 * then cells of the outside (the rest of the 64 of the line), then the
 * outside up to the end of the area. Leaves A0 at the end, D2.w = $FFFF and,
 * after a line or more, D0 = $FFFF.
 */
static void bg_fill(v2r_ctx *r, uint16_t outside)
{
    uint32_t at = VISUAL_BG_DATA_1;
    const uint16_t width = (uint16_t)v2r_d(r, 1);
    uint16_t lines = (uint16_t)v2r_d(r, 2);

    for (;;) {
        uint16_t n;

        lines = (uint16_t)(lines - 1u);
        if ((int16_t)lines < 0) {
            break;
        }
        for (n = width; (int16_t)(n = (uint16_t)(n - 1u)) >= 0;) {
            v2r_wr16(r, at, BG_INSIDE);
            at += 2;
        }
        v2r_set_d16(r, 0, n);
        for (n = (uint16_t)(BG_LINE - width); (int16_t)(n = (uint16_t)(n - 1u)) >= 0;) {
            v2r_wr16(r, at, outside);
            at += 2;
        }
        v2r_set_d(r, 0, n); /* MOVEQ first: the upper word cleared */
    }
    while (at != BG_END) {
        v2r_wr16(r, at, outside);
        at += 2;
    }
    v2r_set_d16(r, 2, lines);
    v2r_set_a(r, 0, at);
}

void visual_bg_fill(v2r_ctx *r, uint16_t width, uint16_t height, uint16_t outside)
{
    v2r_set_d(r, 1, width);
    v2r_set_d(r, 2, height);
    bg_fill(r, outside);
}

static void text_box(v2r_ctx *r)
{
    bg_fill(r, *(const uint16_t *)v2r_data(r));
}

/*
 * A frame of an animation shown: frame D0 of the table at A4 (16 bytes a
 * frame: where it was drawn, its place from the top left corner, its width
 * in points and its height in lines) copied word by word to A0 + its place.
 * The registers are kept.
 */
void visual_copy_rectangle(v2r_ctx *r)
{
    const uint32_t frame = v2r_a(r, 4) + (uint32_t)(int32_t)(int16_t)(uint16_t)(v2r_d(r, 0) << 4);
    uint32_t from = v2r_rd32(r, frame);
    uint32_t to = v2r_a(r, 0) + v2r_rd32(r, frame + 4);
    const uint16_t width = (uint16_t)(v2r_rd32(r, frame + 8) - 1u);
    uint16_t lines = (uint16_t)(v2r_rd32(r, frame + 12) - 1u);

    do {
        for (uint32_t i = 0; i <= width; ++i) {
            v2r_wr16(r, to + 2u * i, v2r_rd16(r, from + 2u * i));
        }
        from += VISUAL_LINE;
        to += VISUAL_LINE;
    } while (lines-- != 0);
}

/* ---------------------------------------------------------------------------------------------
 * Inputs
 */

/*
 * Both joysticks and a few keys, a bit each when pressed: 0 up (keypad 8),
 * 1 down (2), 2 left (4), 3 right (6), 5 trigger A (RETURN, keypad ENTER),
 * 6 trigger B (SPACE). Out: D0; D1 kept.
 */
static void read_controls(v2r_ctx *r)
{
    const uint32_t d1 = v2r_d(r, 1);
    uint8_t keys;
    uint8_t bits;

    v2r_set_d(r, 1, 0);
    v2r_iocs(r, IOCS_JOYGET);
    bits = (uint8_t)~v2r_d(r, 0);
    v2r_set_d(r, 1, 1);
    v2r_iocs(r, IOCS_JOYGET);
    bits |= (uint8_t)~v2r_d(r, 0);

    v2r_set_d(r, 1, 3);
    v2r_iocs(r, IOCS_BITSNS);
    if (v2r_d(r, 0) & 0x20u) { /* RETURN */
        bits |= 0x20u;
    }
    v2r_set_d(r, 1, 6);
    v2r_iocs(r, IOCS_BITSNS);
    if (v2r_d(r, 0) & 0x20u) { /* SPACE */
        bits |= 0x40u;
    }
    v2r_set_d(r, 1, 8);
    v2r_iocs(r, IOCS_BITSNS);
    keys = (uint8_t)v2r_d(r, 0);
    if (keys & 0x10u) { /* keypad 8 */
        bits |= 0x01u;
    }
    if (keys & 0x80u) { /* keypad 4 */
        bits |= 0x04u;
    }
    v2r_set_d(r, 1, 9);
    v2r_iocs(r, IOCS_BITSNS);
    keys = (uint8_t)v2r_d(r, 0);
    if (keys & 0x02u) { /* keypad 6 */
        bits |= 0x08u;
    }
    if (keys & 0x10u) { /* keypad 2 */
        bits |= 0x02u;
    }
    if (keys & 0x40u) { /* keypad ENTER */
        bits |= 0x20u;
    }
    v2r_set_d(r, 0, bits);
    v2r_set_d(r, 1, d1);
}

/* What the player does about the inputs: D0 = -1 to leave (trigger A), 1 to go on now (B), 0. */
void visual_read_input(v2r_ctx *r)
{
    v2_phase_note(V2_PHASE_VISUAL);
    read_controls(r);
    if (v2r_d(r, 0) & 0x40u) {
        v2r_set_d(r, 0, 1);
    } else if (v2r_d(r, 0) & 0x20u) {
        v2r_set_d(r, 0, 0xFFFFFFFFu);
    } else {
        v2r_set_d(r, 0, 0);
    }
}

/* ---------------------------------------------------------------------------------------------
 * Pictures
 */

/*
 * Image D0.w of the set of images at A0 drawn in graphic VRAM. An image is a
 * header of 4 words (x, y of its place, width, height) and its points, a byte
 * each, line by line; a point goes to the low byte of a word of graphic VRAM.
 * The image is drawn at A2 + its place, or at A2 when D1.w is negative.
 * Out: D0 = its place in bytes from the top left corner ($400 a line, 2 a
 * point; the upper word of D0 on entry ends up shifted in it), D2 = its
 * width, D3 = its height; the other registers kept.
 */
void visual_decode_image(v2r_ctx *r)
{
    uint32_t image = v2r_a(r, 0);
    uint16_t skip = (uint16_t)v2r_d(r, 0);
    const uint32_t upper = v2r_d(r, 0) & 0xFFFF0000u;
    uint32_t place;
    uint32_t to;
    uint16_t width;
    uint16_t lines;

    while ((int16_t)(skip = (uint16_t)(skip - 1u)) >= 0) {
        const uint32_t w = v2r_rd8(r, image + 4) << 8 | v2r_rd8(r, image + 5);
        const uint32_t h = v2r_rd8(r, image + 6) << 8 | v2r_rd8(r, image + 7);

        image += 8 + w * h;
    }
    place = ((upper | (uint32_t)(v2r_rd8(r, image + 2) << 8 | v2r_rd8(r, image + 3))) << 10) +
            ((uint32_t)(v2r_rd8(r, image) << 8 | v2r_rd8(r, image + 1)) << 1);
    width = (uint16_t)(v2r_rd8(r, image + 4) << 8 | v2r_rd8(r, image + 5));
    lines = (uint16_t)(v2r_rd8(r, image + 6) << 8 | v2r_rd8(r, image + 7));
    image += 8;

    to = v2r_a(r, 2) + 1;
    if ((int16_t)v2r_d(r, 1) >= 0) {
        to += place;
    }
    for (uint16_t line = (uint16_t)(lines - 1u);; --line) {
        for (uint16_t x = 0; x < width; ++x) {
            v2r_wr8(r, to + 2u * x, v2r_rd8(r, image++));
        }
        to += VISUAL_LINE;
        if (line == 0) {
            break;
        }
    }
    v2r_set_d(r, 0, place);
    v2r_set_d(r, 2, width);
    v2r_set_d(r, 3, lines);
}

/* ---------------------------------------------------------------------------------------------
 * Palettes
 */

/*
 * 256 colours from A0 into the graphic palette. Out: A0 past them, A1 on
 * the palette, D0-D7 their low words back sign-extended (MOVEM.W).
 */
static void palette_show(v2r_ctx *r)
{
    uint32_t words[8];
    const uint32_t from = v2r_a(r, 0);

    for (unsigned n = 0; n < 8; ++n) {
        words[n] = (uint16_t)v2r_d(r, n);
    }
    for (unsigned i = 0; i < COLOURS; ++i) {
        v2r_wr16(r, VISUAL_PALETTE + 2u * i, v2r_rd16(r, from + 2u * i));
    }
    reload_words_extended(r, words);
    v2r_set_a(r, 0, from + 2u * COLOURS);
    v2r_set_a(r, 1, VISUAL_PALETTE);
}

/* Palette D0 of the scene's palette file shown, its colour 0 made black first. */
static void palette_set(v2r_ctx *r, const visual_player *p)
{
    const uint16_t offset = (uint16_t)(v2r_d(r, 0) << 9);
    const uint32_t palette = p->palettes + (uint32_t)(int32_t)(int16_t)offset;

    v2r_set_d16(r, 0, offset);
    v2r_wr16(r, palette, 0);
    v2r_set_a(r, 0, palette);
    palette_show(r);
}

void visual_palette(v2r_ctx *r, const visual_player *p, uint16_t number)
{
    v2r_set_d(r, 0, number);
    palette_set(r, p);
}

void visual_palette_set(v2r_ctx *r, const visual_player *p)
{
    palette_set(r, p);
}

/* The palette being faded shown at the start of the next blank. */
static void fade_show(v2r_ctx *r, const visual_player *p)
{

    v2r_set_a(r, 0, p->fade_out);
    visual_frame(r);
    palette_show(r);
}

/* All 256 colours of a set made D0.w (green), D1.w (red), D2.w (blue): A1 past them. */
static void fade_fill(v2r_ctx *r, uint32_t colours)
{
    for (unsigned i = 0; i < COLOURS; ++i) {
        v2r_wr16(r, colours + 6u * i, (uint16_t)v2r_d(r, 0));
        v2r_wr16(r, colours + 6u * i + 2, (uint16_t)v2r_d(r, 1));
        v2r_wr16(r, colours + 6u * i + 4, (uint16_t)v2r_d(r, 2));
    }
    v2r_set_d16(r, 3, 0xFFFF);
    v2r_set_a(r, 1, colours + 6u * COLOURS);
}

static void fade_fill_from(v2r_ctx *r, const visual_player *p)
{

    fade_fill(r, p->fade_from);
}

static void fade_fill_to(v2r_ctx *r, const visual_player *p)
{

    fade_fill(r, p->fade_to);
}

/*
 * The 256 colours at A0 (palette words: green 15-11, red 10-6, blue 5-1)
 * split into a set: D0-D2 left with the last one's, D3.w = $FFFF, A0 and A1
 * past them.
 */
static void fade_split(v2r_ctx *r, uint32_t colours)
{
    const uint32_t from = v2r_a(r, 0);

    for (unsigned i = 0; i < COLOURS; ++i) {
        const uint16_t c = v2r_rd16(r, from + 2u * i);

        v2r_set_d16(r, 0, (uint16_t)((c >> 11) & 0x1Fu));
        v2r_set_d16(r, 1, (uint16_t)((c >> 6) & 0x1Fu));
        v2r_set_d16(r, 2, (uint16_t)((c >> 1) & 0x1Fu));
        v2r_wr16(r, colours + 6u * i, (uint16_t)v2r_d(r, 0));
        v2r_wr16(r, colours + 6u * i + 2, (uint16_t)v2r_d(r, 1));
        v2r_wr16(r, colours + 6u * i + 4, (uint16_t)v2r_d(r, 2));
    }
    v2r_set_d16(r, 3, 0xFFFF);
    v2r_set_a(r, 0, from + 2u * COLOURS);
    v2r_set_a(r, 1, colours + 6u * COLOURS);
}

/* The colours shown now, the colours to fade from (faded to, with a step of 64). */
static void fade_split_shown(v2r_ctx *r, const visual_player *p)
{

    v2r_set_a(r, 0, VISUAL_PALETTE);
    fade_split(r, p->fade_to);
}

/* Palette D0 of the scene's palette file split into the colours faded from, or to. */
static void fade_split_palette(v2r_ctx *r, const visual_player *p, uint32_t colours)
{
    const uint16_t offset = (uint16_t)(v2r_d(r, 0) << 9);

    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, p->palettes + (uint32_t)(int32_t)(int16_t)offset);
    fade_split(r, colours);
}

static void fade_split_palette_from(v2r_ctx *r, const visual_player *p)
{

    fade_split_palette(r, p, p->fade_from);
}

static void fade_split_palette_to(v2r_ctx *r, const visual_player *p)
{

    fade_split_palette(r, p, p->fade_to);
}

/*
 * A step of a fade: each colour of the palette being faded made from + (to
 * - from) x D7 / 64 (D7 from 0 to 64), component by component, as the game
 * computes it: the difference taken as an unsigned word, the product's low
 * word shifted, the sum kept to 5 bits.
 * Out: D0 the last colour (and the last product's upper word), D2 and D3
 * its red and green in place (upper words kept), D4.w = $FFFF, D5 and D6.w
 * its blue from and to, A0, A1 and A2 past the colours.
 */
static void fade_mix(v2r_ctx *r, const visual_player *p)
{
    const uint16_t step = (uint16_t)v2r_d(r, 7);
    uint32_t product = v2r_d(r, 0);
    uint16_t c[3] = {0, 0, 0};
    /* A multiplication for each component: much work between accesses. */
    const unsigned cost = v2r_access_cost(r, 52);

    for (unsigned i = 0; i < COLOURS; ++i) {
        for (unsigned k = 0; k < 3; ++k) {
            const uint16_t from = v2r_rd16(r, p->fade_from + 6u * i + 2u * k);
            const uint16_t to = v2r_rd16(r, p->fade_to + 6u * i + 2u * k);

            product = (uint32_t)(uint16_t)(to - from) * step;
            c[k] = (uint16_t)(((uint16_t)product >> 6) + from) & 0x1Fu;
            v2r_set_d16(r, 5, from);
            v2r_set_d16(r, 6, to);
        }
        v2r_wr16(r, p->fade_out + 2u * i,
                 (uint16_t)(c[2] << 1 | c[1] << 6 | (uint16_t)(c[0] << 11)));
    }
    v2r_set_d(r, 0, (product & 0xFFFF0000u) | (uint16_t)(c[2] << 1 | c[1] << 6 | c[0] << 11));
    v2r_set_d16(r, 2, (uint16_t)(c[1] << 6));
    v2r_set_d16(r, 3, (uint16_t)(c[0] << 11));
    v2r_set_d16(r, 4, 0xFFFF);
    v2r_set_a(r, 0, p->fade_out + 2u * COLOURS);
    v2r_set_a(r, 1, p->fade_from + 6u * COLOURS);
    v2r_set_a(r, 2, p->fade_to + 6u * COLOURS);
    v2r_access_cost(r, cost);
}

/* ---------------------------------------------------------------------------------------------
 * Dialogue
 */

static bool g_language_dialogue; /* the scene's script is the language's, half-width */
static void language_reset(v2r_ctx *r);
static void language_window(v2r_ctx *r);

/* The text window back to the whole screen, the cursor at its corner, all sprites hidden. */
static void text_reset(v2r_ctx *r, const visual_player *p)
{
    if (g_language_dialogue) {
        language_reset(r);
        return;
    }
    v2r_wr16(r, cursor_word(p, CURSOR_X), 0);
    v2r_wr16(r, cursor_word(p, CURSOR_Y), 0);
    v2r_wr16(r, cursor_word(p, CURSOR_SPRITE), FIRST_TEXT_SPRITE);
    v2r_wr16(r, cursor_word(p, WINDOW_LEFT), 0);
    v2r_wr16(r, cursor_word(p, WINDOW_TOP), 0);
    v2r_wr16(r, cursor_word(p, WINDOW_WIDTH), 0x20);
    v2r_wr16(r, cursor_word(p, WINDOW_HEIGHT), 0x10);
    for (unsigned i = 0; i < 4u * SPRITE_COUNT; ++i) {
        v2r_wr16(r, VISUAL_SPRITES + 2u * i, 0);
    }
    or16(r, VISUAL_BG_CONTROL, 0x200); /* sprites shown */
}

void visual_text_reset(v2r_ctx *r, const visual_player *p)
{
    text_reset(r, p);
}

/* The text window: D0.w left, D1.w top, D2.w width, D3.w height; the cursor at its corner. */
static void text_window(v2r_ctx *r, const visual_player *p)
{
    if (g_language_dialogue) {
        language_window(r);
        return;
    }
    v2r_wr16(r, cursor_word(p, WINDOW_LEFT), (uint16_t)v2r_d(r, 0));
    v2r_wr16(r, cursor_word(p, WINDOW_TOP), (uint16_t)v2r_d(r, 1));
    v2r_wr16(r, cursor_word(p, WINDOW_WIDTH), (uint16_t)v2r_d(r, 2));
    v2r_wr16(r, cursor_word(p, WINDOW_HEIGHT), (uint16_t)v2r_d(r, 3));
    v2r_wr16(r, cursor_word(p, CURSOR_X), (uint16_t)v2r_d(r, 0));
    v2r_wr16(r, cursor_word(p, CURSOR_Y), (uint16_t)v2r_d(r, 1));
}

void visual_text_window(v2r_ctx *r, const visual_player *p, uint16_t left, uint16_t top,
                        uint16_t width, uint16_t height)
{
    (void)p;
    v2r_set_d16(r, 0, left);
    v2r_set_d16(r, 1, top);
    v2r_set_d16(r, 2, width);
    v2r_set_d16(r, 3, height);
    text_window(r, p);
}

/*
 * Four points of a glyph line, the first or second half of its byte, as a
 * word of a sprite pattern (a point a nibble): the colour where the glyph
 * has its point, else the shadow colour where the point on its left has one,
 * except for the first point of the four (the game tests the point itself
 * there, so the shadow is never put on points 0 and 4 of a byte).
 */
static uint16_t pattern_word(uint8_t bits, unsigned half, uint8_t colour, uint8_t shadow)
{
    uint8_t pair[2];

    for (unsigned k = 0; k < 2; ++k) {
        const unsigned point = 4u * half + 2u * k;
        const bool even_set = (bits >> (7u - point)) & 1u;
        const bool even_shadow = (point & 3u) != 0 && ((bits >> (8u - point)) & 1u);
        const bool odd_set = (bits >> (6u - point)) & 1u;
        const bool odd_shadow = (bits >> (7u - point)) & 1u;
        const uint8_t high =
            even_set ? (uint8_t)(colour << 4) : (even_shadow ? (uint8_t)(shadow << 4) : 0);
        const uint8_t low = odd_set ? colour : (odd_shadow ? shadow : 0);

        pair[k] = (uint8_t)(high | low);
    }
    return (uint16_t)(pair[0] << 8 | pair[1]);
}

/*
 * A character of the dialogue (D0.w, Shift-JIS) put at the cursor: its
 * glyph (IOCS _FNTADR, 16 dots) made a sprite pattern in colour D3 with a
 * shadow in colour D4, the next sprite (2 to 127, then 2 again) set on it at
 * priority 3. The cursor moves on; past the right of the window it goes to
 * the next line, unless the next character (at A5) is a punctuation mark
 * that may hang there; below the window, every sprite moves up a line and
 * those that reach the top line are taken away (an unsigned comparison:
 * hidden sprites, at 0, are moved to the bottom of the coordinates instead).
 * The registers are kept.
 */
static void character(v2r_ctx *r, const visual_player *p)
{
    const saved s = save_registers(r);
    const uint8_t colour = (uint8_t)v2r_d(r, 3);
    const uint8_t shadow = (uint8_t)v2r_d(r, 4);
    uint32_t glyph;
    uint16_t sprite;
    uint32_t pattern;
    uint32_t entry;
    uint16_t x;
    uint16_t y;

    v2r_set_d16(r, 1, (uint16_t)v2r_d(r, 0));
    v2r_set_d(r, 2, FONT_16);
    v2r_iocs(r, IOCS_FNTADR);
    glyph = v2r_d(r, 0);
    for (unsigned line = 0; line < 16; ++line) {
        const uint8_t left = v2r_rd8(r, glyph + 2u * line);
        const uint8_t right = v2r_rd8(r, glyph + 2u * line + 1u);

        v2r_wr16(r, p->glyph + 4u * line, pattern_word(left, 0, colour, shadow));
        v2r_wr16(r, p->glyph + 4u * line + 2u, pattern_word(left, 1, colour, shadow));
        v2r_wr16(r, p->glyph + 0x40u + 4u * line, pattern_word(right, 0, colour, shadow));
        v2r_wr16(r, p->glyph + 0x40u + 4u * line + 2u, pattern_word(right, 1, colour, shadow));
    }

    sprite = v2r_rd16(r, cursor_word(p, CURSOR_SPRITE));
    pattern = VISUAL_PCG + (uint32_t)(int32_t)(int16_t)(uint16_t)(sprite << 7);
    entry = VISUAL_SPRITES + (uint32_t)(int32_t)(int16_t)(uint16_t)(sprite << 3);
    x = v2r_rd16(r, cursor_word(p, CURSOR_X));
    y = v2r_rd16(r, cursor_word(p, CURSOR_Y));
    v2r_wr16(r, entry, (uint16_t)((x << 4) + 0x10));
    v2r_wr16(r, entry + 2, (uint16_t)((y << 4) + 0x10));
    v2r_wr16(r, entry + 4, sprite);
    v2r_wr16(r, entry + 6, 3);
    and16(r, VISUAL_BG_CONTROL, 0xFBFF);
    for (unsigned i = 0; i < 0x80; i += 2) {
        v2r_wr16(r, pattern + i, v2r_rd16(r, p->glyph + i));
    }

    if ((int16_t)(uint16_t)(x + 1u) < (int16_t)v2r_rd16(r, cursor_word(p, WINDOW_WIDTH))) {
        x = (uint16_t)(x + 1u);
    } else {
        const uint32_t a5 = v2r_a(r, 5);
        const uint16_t next = (uint16_t)(v2r_rd8(r, a5) << 8 | v2r_rd8(r, a5 + 1));

        if (next == 0x8148 || next == 0x8149 || next == 0x8142 || next == 0x8141) {
            x = (uint16_t)(x + 1u); /* ? ! . , may hang past the window */
        } else {
            x = v2r_rd16(r, cursor_word(p, WINDOW_LEFT));
            if ((int16_t)(uint16_t)(y + 1u) < (int16_t)v2r_rd16(r, cursor_word(p, WINDOW_HEIGHT))) {
                y = (uint16_t)(y + 1u);
            } else {
                const uint16_t top = (uint16_t)(v2r_rd16(r, cursor_word(p, WINDOW_TOP)) << 4);

                for (unsigned i = 0; i < SPRITE_COUNT; ++i) {
                    const uint32_t at = VISUAL_SPRITES + 8u * i;
                    const uint16_t moved = (uint16_t)(v2r_rd16(r, at + 2) - 0x10u);

                    if (moved > top) {
                        v2r_wr16(r, at + 2, moved);
                    } else {
                        for (unsigned w = 0; w < 4; ++w) {
                            v2r_wr16(r, at + 2u * w, 0);
                        }
                    }
                }
            }
        }
    }
    v2r_wr16(r, cursor_word(p, CURSOR_X), x);
    v2r_wr16(r, cursor_word(p, CURSOR_Y), y);
    sprite = (uint16_t)(sprite + 1u);
    v2r_wr16(r, cursor_word(p, CURSOR_SPRITE), sprite == SPRITE_COUNT ? FIRST_TEXT_SPRITE : sprite);
    restore_registers(r, &s, 0xFF, 0x07);
}

void visual_character(v2r_ctx *r, const visual_player *p)
{
    character(r, p);
}

/* ---------------------------------------------------------------------------------------------
 * The half-width dialogue of a language's script (lang/scripts.h)
 *
 * As the English translation draws it: an ASCII character a byte of the
 * script (its code + $80), its 8x16 glyph (bold, colour 1, no shadow) the left
 * or the right half of a 16x16 sprite, two characters a sprite; no line is
 * cut by itself (the script says where: \n); the cursor and the sprites are
 * the translation's own (V2_SCRIPT_WORK), the window that of the letters P, Q
 * and R and of the set pieces.
 */

enum {
    L_X = V2_SCRIPT_WORK,      /* word: the cursor, in sprites (16 dots) */
    L_Y = V2_SCRIPT_WORK + 2,  /* word */
    L_SPRITE = V2_SCRIPT_WORK + 4,  /* word: the sprite being filled (2-127) */
    L_LEFT = V2_SCRIPT_WORK + 6,    /* words: the window */
    L_TOP = V2_SCRIPT_WORK + 8,
    L_WIDTH = V2_SCRIPT_WORK + 10,
    L_BOTTOM = V2_SCRIPT_WORK + 12, /* the first line below it */
    L_RIGHT_HALF = V2_SCRIPT_WORK + 14, /* byte: set when the next character is a right half */
    L_PATTERN = V2_SCRIPT_WORK + 16     /* the sprite's pattern being made, $80 bytes */
};

/* The text window back to the whole screen, the cursor at its corner, all sprites hidden. */
static void language_reset(v2r_ctx *r)
{
    v2r_wr16(r, L_X, 0);
    v2r_wr16(r, L_Y, 0);
    v2r_wr16(r, L_SPRITE, FIRST_TEXT_SPRITE);
    v2r_wr16(r, L_LEFT, 0);
    v2r_wr16(r, L_TOP, 0);
    v2r_wr16(r, L_WIDTH, 0x20);
    v2r_wr16(r, L_BOTTOM, 0x10);
    for (unsigned i = 0; i < 4u * SPRITE_COUNT; ++i) {
        v2r_wr16(r, VISUAL_SPRITES + 2u * i, 0);
    }
    or16(r, VISUAL_BG_CONTROL, 0x200);
    v2r_wr8(r, L_RIGHT_HALF, 0);
}

/* The text window: D0.w left, D1.w top, D2.w width, D3.w height; the cursor at its corner. */
static void language_window(v2r_ctx *r)
{
    v2r_wr16(r, L_LEFT, (uint16_t)v2r_d(r, 0));
    v2r_wr16(r, L_TOP, (uint16_t)v2r_d(r, 1));
    v2r_wr16(r, L_WIDTH, (uint16_t)v2r_d(r, 2));
    v2r_wr16(r, L_BOTTOM, (uint16_t)v2r_d(r, 3));
    v2r_wr16(r, L_X, (uint16_t)v2r_d(r, 0));
    v2r_wr16(r, L_Y, (uint16_t)v2r_d(r, 1));
    v2r_wr16(r, L_BOTTOM, (uint16_t)(v2r_rd16(r, L_BOTTOM) + 1u));
}

/* The scene of an act starts: its dialogue the language's when its script is (visual.h). */
void visual_language_begin(v2r_ctx *r, unsigned act)
{
    const v2_script_id id = (v2_script_id)(V2_SCRIPT_VISUAL_3 + (act - 3u));

    g_language_dialogue = v2_script_half_width(id);
    if (g_language_dialogue) {
        v2r_wr16(r, L_SPRITE, FIRST_TEXT_SPRITE);
        v2r_wr8(r, L_RIGHT_HALF, 0);
    }
}

/* The script the scene plays: the language's, or the overlay's own. */
static uint32_t scene_script(const visual_program *g)
{
    const uint32_t language = v2_script_at((v2_script_id)(V2_SCRIPT_VISUAL_3 + (g->act - 3u)));

    return language != 0 ? language : g->script;
}

static void next_sprite(v2r_ctx *r)
{
    const uint16_t sprite = (uint16_t)(v2r_rd16(r, L_SPRITE) + 1u);

    v2r_wr16(r, L_SPRITE, sprite == SPRITE_COUNT ? FIRST_TEXT_SPRITE : sprite);
}

/* The window's lines move up one: a sprite that reaches its top line is taken away. */
static void language_scroll(v2r_ctx *r)
{
    const uint16_t top = (uint16_t)(v2r_rd16(r, L_TOP) << 4);

    for (unsigned i = 0; i < SPRITE_COUNT; ++i) {
        const uint32_t at = VISUAL_SPRITES + 8u * i;
        const uint16_t moved = (uint16_t)(v2r_rd16(r, at + 2) - 0x10u);

        if (moved > top) {
            v2r_wr16(r, at + 2, moved);
        } else {
            for (unsigned w = 0; w < 4; ++w) {
                v2r_wr16(r, at + 2u * w, 0);
            }
        }
    }
}

/* A new line: at the window's left; below its bottom, the lines move up. */
static void language_new_line(v2r_ctx *r)
{
    uint16_t y = (uint16_t)(v2r_rd16(r, L_Y) + 1u);
    const uint16_t bottom = v2r_rd16(r, L_BOTTOM);

    if (!(y < bottom)) {
        y = (uint16_t)(bottom - 1u);
        language_scroll(r);
    }
    v2r_wr16(r, L_Y, y);
    if (v2r_rd8(r, L_RIGHT_HALF) != 0) {
        v2r_wr8(r, L_RIGHT_HALF, 0);
        next_sprite(r);
    }
    v2r_wr16(r, L_X, v2r_rd16(r, L_LEFT));
}

/* The sprites of the dialogue up to the current one taken away; the cursor at the window's corner. */
static void language_clear(v2r_ctx *r)
{
    const uint16_t last = v2r_rd16(r, L_SPRITE);

    for (uint32_t i = 0; i <= last; ++i) {
        for (unsigned w = 0; w < 4; ++w) {
            v2r_wr16(r, VISUAL_SPRITES + 8u * i + 2u * w, 0);
        }
    }
    or16(r, VISUAL_BG_CONTROL, 0x200);
    v2r_wr16(r, L_SPRITE, FIRST_TEXT_SPRITE);
    v2r_wr8(r, L_RIGHT_HALF, 0);
    v2r_wr16(r, L_X, v2r_rd16(r, L_LEFT));
    v2r_wr16(r, L_Y, v2r_rd16(r, L_TOP));
}

/* A character drawn as half a sprite at the cursor, in colour D3. */
static void language_glyph(v2r_ctx *r, uint8_t c)
{
    const uint8_t colour = (uint8_t)v2r_d(r, 3);
    const bool right = v2r_rd8(r, L_RIGHT_HALF) != 0;
    const uint16_t sprite = v2r_rd16(r, L_SPRITE);
    const uint32_t pattern = VISUAL_PCG + ((uint32_t)sprite << 7);
    const uint32_t entry = VISUAL_SPRITES + ((uint32_t)sprite << 3);
    uint32_t glyph;
    uint32_t at = L_PATTERN + (right ? 0x40u : 0u);

    v2r_set_d16(r, 1, c);
    v2r_set_d(r, 2, FONT_16);
    v2r_iocs(r, IOCS_FNTADR);
    glyph = v2r_d(r, 0);
    if (!right) {
        for (unsigned i = 0; i < 16; ++i) {
            v2r_wr32(r, L_PATTERN + 0x40u + 4u * i, 0);
        }
    }
    for (unsigned line = 0; line < 16; ++line) {
        uint8_t bits = v2r_rd8(r, glyph + line);
        uint32_t points = 0;

        bits = (uint8_t)(bits | (bits >> 1));
        for (unsigned k = 0; k < 8; ++k) {
            points <<= 4;
            if (bits & (0x80u >> k)) {
                points |= colour;
            }
        }
        v2r_wr32(r, at, points);
        at += 4;
    }
    v2r_wr16(r, entry, (uint16_t)((v2r_rd16(r, L_X) << 4) + 0x10));
    v2r_wr16(r, entry + 2, (uint16_t)((v2r_rd16(r, L_Y) << 4) + 0x10));
    v2r_wr16(r, entry + 4, sprite);
    v2r_wr16(r, entry + 6, 3);
    and16(r, VISUAL_BG_CONTROL, 0xFBFF);
    for (unsigned i = 0; i < 0x80; i += 2) {
        v2r_wr16(r, pattern + i, v2r_rd16(r, L_PATTERN + i));
    }
    if (right) {
        v2r_wr16(r, L_X, (uint16_t)(v2r_rd16(r, L_X) + 1u));
        next_sprite(r);
    }
    v2r_wr8(r, L_RIGHT_HALF, (uint8_t)(right ? 0 : 1));
}

/*
 * A byte of the language's dialogue (+ $80 taken away): its codes ('=' a
 * pause drawn as nothing, '&' the next character in a new sprite, '%' the
 * window cleared, $0A a new line, $0B a comma, '_' a space, $01 the column
 * of the next byte), else its glyph.
 */
static void language_byte(v2r_ctx *r, uint8_t c)
{
    const saved s = save_registers(r);

    switch (c) {
    case '=':
    case 0x0D:
        break;
    case '&':
        if (v2r_rd8(r, L_RIGHT_HALF) != 0) {
            v2r_wr8(r, L_RIGHT_HALF, 0);
            next_sprite(r);
        }
        break;
    case 0x0A:
        language_new_line(r);
        break;
    case '%':
        language_clear(r);
        break;
    case 0x01: {
        const uint8_t column = visual_script_byte(r);

        v2r_wr16(r, L_LEFT, column);
        v2r_wr16(r, L_X, column);
        break;
    }
    case 0x0B:
        language_glyph(r, ',');
        break;
    case '_':
        language_glyph(r, ' ');
        break;
    default:
        language_glyph(r, c);
        break;
    }
    restore_registers(r, &s, 0xFF, 0x07); /* A5 left past the column's byte */
}

/* ---------------------------------------------------------------------------------------------
 * The same, for the ending (ending.c): its subtitles and its contest screen's ticker
 */

void visual_language_reset(v2r_ctx *r)
{
    language_reset(r);
}

void visual_language_clear(v2r_ctx *r)
{
    language_clear(r);
}

void visual_language_at(v2r_ctx *r, uint16_t left, uint16_t top)
{
    v2r_wr16(r, L_LEFT, left);
    v2r_wr16(r, L_TOP, top);
    v2r_wr16(r, L_X, left);
    v2r_wr16(r, L_Y, top);
}

void visual_language_draw(v2r_ctx *r, uint8_t c)
{
    language_byte(r, (uint8_t)(c & 0x7Fu));
}

/* A character of the ticker: half a sprite, the sprite put at the cursor when it starts. */
static void ticker_glyph(v2r_ctx *r, uint8_t c)
{
    const bool right = v2r_rd8(r, L_RIGHT_HALF) != 0;
    const uint16_t sprite = v2r_rd16(r, L_SPRITE);
    const uint32_t pattern = VISUAL_PCG + ((uint32_t)sprite << 7);
    uint32_t at = L_PATTERN + (right ? 0x40u : 0u);
    uint32_t glyph;

    v2r_set_d16(r, 1, (uint16_t)(c & 0x7Fu));
    v2r_set_d(r, 2, FONT_16);
    v2r_iocs(r, IOCS_FNTADR);
    glyph = v2r_d(r, 0);
    if (!right) {
        for (unsigned i = 0; i < 16; ++i) {
            v2r_wr32(r, L_PATTERN + 0x40u + 4u * i, 0);
        }
    }
    for (unsigned line = 0; line < 16; ++line) {
        uint8_t bits = v2r_rd8(r, glyph + line);
        uint32_t points = 0;

        bits = (uint8_t)(bits | (bits >> 1));
        for (unsigned k = 0; k < 8; ++k) {
            points = points << 4 | ((bits & (0x80u >> k)) != 0 ? 1u : 0u);
        }
        v2r_wr32(r, at, points);
        at += 4;
    }
    if (!right) {
        const uint32_t entry = VISUAL_SPRITES + ((uint32_t)sprite << 3);

        v2r_wr16(r, entry, (uint16_t)((v2r_rd16(r, L_X) << 4) + 0x10));
        v2r_wr16(r, entry + 2, (uint16_t)((v2r_rd16(r, L_Y) << 4) + 0x10));
        v2r_wr16(r, entry + 4, sprite);
        v2r_wr16(r, entry + 6, 3);
    }
    and16(r, VISUAL_BG_CONTROL, 0xFBFF);
    for (unsigned i = 0; i < 0x80; i += 2) {
        v2r_wr16(r, pattern + i, v2r_rd16(r, L_PATTERN + i));
    }
    if (right) {
        v2r_wr16(r, L_SPRITE, (uint16_t)(sprite + 1u));
    }
    v2r_wr8(r, L_RIGHT_HALF, (uint8_t)(right ? 0 : 1));
}

/*
 * The clear number of the original ticker (its full-width digits after the
 * first '＞') written from the last capital X of the language's; the
 * language's line breaks and other codes made spaces.
 */
static void clear_number(v2r_ctx *r, uint32_t text, uint32_t original)
{
    uint32_t number = 0;
    bool after = false;

    for (uint32_t at = text;; ++at) {
        const uint8_t c = v2r_rd8(r, at);

        if (c == 0) {
            break;
        }
        if (c == 'X') {
            number = at;
        }
        if (c < 0x20 && !v2_glyph_in_use(c)) {
            v2r_wr8(r, at, ' ');
        }
    }
    for (uint32_t at = original;; at += 2) {
        const uint16_t w = v2r_rd16(r, at);

        if (w == 0x8197) {
            break;
        }
        if (w == 0x8184) {
            after = true;
        } else if (after && w >= 0x824F && w < 0x8259 && number != 0) {
            v2r_wr8(r, number++, (uint8_t)(w - 0x821Fu));
        }
    }
}

/*
 * The contest screen's ticker of a language, half-width (the translation's):
 * a character every 8 frames at the right of a strip, the strip's sprites
 * moving left a point a frame between two blocks that hide its ends; '#' a
 * pause of 48 characters' time, the strip still; the text again from its
 * start at its end. step: the screen's animation, every 8 frames. For ever.
 */
void visual_language_ticker(v2r_ctx *r, uint32_t text, uint32_t original, uint32_t step)
{
    uint32_t at = text;
    int16_t pause = 0;

    clear_number(r, text, original);
    language_reset(r);
    for (unsigned i = 0; i < 40; ++i) {
        language_byte(r, ' ');
    }
    /* The blocks at both ends: sprites 0 and 1, pattern 0 all of colour 2. */
    v2r_wr16(r, VISUAL_SPRITES, 0x80);
    v2r_wr16(r, VISUAL_SPRITES + 2, 0x70);
    v2r_wr16(r, VISUAL_SPRITES + 4, 0);
    v2r_wr16(r, VISUAL_SPRITES + 6, 3);
    v2r_wr16(r, VISUAL_SPRITES + 8, 0x1B0);
    v2r_wr16(r, VISUAL_SPRITES + 10, 0x70);
    v2r_wr16(r, VISUAL_SPRITES + 12, 0);
    v2r_wr16(r, VISUAL_SPRITES + 14, 3);
    for (unsigned i = 0; i < 0x80; i += 2) {
        v2r_wr16(r, VISUAL_PCG + i, 0x2222);
    }
    v2r_wr16(r, L_X, 0x1A);
    v2r_wr16(r, L_Y, 6);
    v2r_wr16(r, 0xE82202, 0xFFFF);
    v2r_wr16(r, 0xE82204, 1);
    for (;;) {
        uint8_t c;

        for (unsigned frame = 0; frame < 8; ++frame) {
            visual_frame(r);
            if (pause == 0) {
                for (unsigned k = 2; k < 22; ++k) {
                    const uint32_t x = VISUAL_SPRITES + 8u * k;

                    v2r_wr16(r, x, (uint16_t)(v2r_rd16(r, x) - 1u));
                }
            }
        }
        v2r_call(r, step);
        if (--pause >= 0) {
            continue;
        }
        pause = 0;
        if (v2r_rd16(r, L_SPRITE) >= 0x15) {
            v2r_wr16(r, L_SPRITE, FIRST_TEXT_SPRITE);
        }
        c = v2r_rd8(r, at++);
        if (c == 0) {
            at = text;
            c = v2r_rd8(r, at++);
        }
        if (c == '#') {
            pause = 0x30;
            c = ' ';
        }
        ticker_glyph(r, c);
    }
}

/* True for the characters the translation reads as part of a word: no pause after them. */
static bool word_character(uint8_t c)
{
    return c == '\'' || c == '_' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') || v2_glyph_in_use(c); /* a letter with a code of its own */
}

/*
 * A character of the language's dialogue: the second byte read is given
 * back (a character is one byte); no pause after a space, a quote, a
 * parenthesis, a code, or a mark of punctuation that more follow; then drawn.
 */
static void language_character(v2r_ctx *r)
{
    const uint16_t c = (uint16_t)v2r_d(r, 0);
    const uint8_t first = (uint8_t)((c >> 8) & 0x7Fu);
    const uint8_t second = (uint8_t)(c & 0x7Fu);

    v2r_set_a(r, 5, v2r_a(r, 5) - 1u);
    if ((c & 0x80u) != 0) {
        static const uint16_t k_marks[] = {0x213F, 0x3F21, 0x2121, 0x3F3F,
                                           0x2E2E, 0x212E, 0x3F2E, 0x2921};
        const uint16_t pair = (uint16_t)(second << 8 | first);

        for (size_t i = 0; i < sizeof k_marks / sizeof k_marks[0]; ++i) {
            if (pair == k_marks[i]) {
                v2r_set_d16(r, 7, 0);
                language_byte(r, first);
                return;
            }
        }
    }
    if (first == ' ' || first == '\'' || first == '_' || first == '(' || first == ')' ||
        (first < 0x20 && !v2_glyph_in_use(first))) {
        v2r_set_d16(r, 7, 0);
    }
    language_byte(r, first);
}

/* ---------------------------------------------------------------------------------------------
 * Leaving: VAL1's screen and vectors
 */

/* The vectors an overlay takes from VAL1: NMI, TRAP #8 to #14. */
static const uint32_t k_vectors[8] = {0x7C, 0xA0, 0xA4, 0xA8, 0xAC, 0xB0, 0xB4, 0xB8};

/*
 * Text VRAM cleared (all four planes), the vectors and the video controller
 * of VAL1 put back, the frame interrupt taken away (IOCS _VDISPST, A1 = 0).
 * Out: A0 past text VRAM, A1 = 0, D0 what the call left.
 */
static void exit_scene(v2r_ctx *r, const visual_player *p)
{

    for (uint32_t at = VISUAL_TEXT_VRAM; at < TEXT_VRAM_END; at += 4) {
        v2r_wr32(r, at, 0);
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, TEXT_VRAM_END);
    for (unsigned i = 0; i < 8; ++i) {
        v2r_wr32(r, k_vectors[i], v2r_rd32(r, p->vectors_saved + 4u * i));
    }
    v2r_wr16(r, VISUAL_VC_R0, v2r_rd16(r, p->video_saved));
    v2r_wr16(r, VISUAL_VC_R1, v2r_rd16(r, p->video_saved + 2));
    v2r_wr16(r, VISUAL_VC_R2, v2r_rd16(r, p->video_saved + 4));
    v2r_set_a(r, 1, 0);
    v2r_iocs(r, IOCS_VDISPST);
}

void visual_exit(v2r_ctx *r, const visual_player *p)
{
    exit_scene(r, p);
}

/* ---------------------------------------------------------------------------------------------
 * Files (ACT3, ACT5)
 */

/* The directory entry of the file named at A0, in D0 (-1 when none); the other registers kept. */
static void entry_of(v2r_ctx *r, const visual_player *p)
{
    const saved s = save_registers(r);

    v2r_call(r, p->find_file);
    if ((int32_t)v2r_d(r, 0) >= 0) {
        v2r_set_d(r, 0, v2r_a(r, 2));
    }
    restore_registers(r, &s, 0xFE, 0x7F);
}

static void file_entry(v2r_ctx *r)
{
    entry_of(r, v2r_data(r));
}

/* The size of the file named at A0, in D0, from its directory entry; the disk asked for until
 * it has it. The other registers are kept. */
static void file_size(v2r_ctx *r, const visual_player *p)
{
    const saved s = save_registers(r);
    uint32_t entry;

    for (;;) {
        entry_of(r, p);
        if ((int32_t)v2r_d(r, 0) >= 0) {
            break;
        }
        v2r_call(r, p->eject_wait);
    }
    entry = v2r_d(r, 0);
    v2r_set_d(r, 0,
              (uint32_t)v2r_rd8(r, entry + 0x1F) << 24 | (uint32_t)v2r_rd8(r, entry + 0x1E) << 16 |
                  (uint32_t)v2r_rd8(r, entry + 0x1D) << 8 | v2r_rd8(r, entry + 0x1C));
    restore_registers(r, &s, 0xFE, 0x7F);
}

void visual_file_size(v2r_ctx *r, const visual_player *p)
{
    file_size(r, p);
}

/* The dialogue's cursor put at D0.w, D1.w (MMODE, ENDING). */
static void cursor_at(v2r_ctx *r, const visual_player *p)
{
    v2r_wr16(r, cursor_word(p, CURSOR_X), (uint16_t)v2r_d(r, 0));
    v2r_wr16(r, cursor_word(p, CURSOR_Y), (uint16_t)v2r_d(r, 1));
}

/* ---------------------------------------------------------------------------------------------
 * The players and their routines
 */

/*
 * The music mode (MMODE) and the ending (ENDING) carry copies of some of the
 * player's routines: the text in sprites, the controls (MMODE), the files.
 */
static const visual_player k_visual_mmode = {
    .video_saved = 0x0092EE,
    .vectors_saved = 0x0092F4,
    .glyph = 0x00F734,
    .cursor = 0x00F7B4,
    .find_file = 0x0087AA,
    .eject_wait = 0x0085CA,
};

static const visual_player k_visual_ending = {
    .glyph = 0x0219BA,
    .cursor = 0x021A3A,
    .find_file = 0x009DE0,
    .eject_wait = 0x009C00,
};

const visual_player v2_visual_act3 = {
    .video_saved = 0x00D50C,
    .vectors_saved = 0x00D512,
    .palettes = 0x013D8E,
    .fade_out = 0x019D8E,
    .fade_from = 0x019F8E,
    .fade_to = 0x01A58E,
    .glyph = 0x01AB8E,
    .cursor = 0x01AC0E,
    .find_file = 0x00B0E4,
    .eject_wait = 0x00AF04,
};

const visual_player v2_visual_act4 = {
    .video_saved = 0x00E038,
    .vectors_saved = 0x00E03E,
    .palettes = 0x0148D2,
    .fade_out = 0x01A8D2,
    .fade_from = 0x01AAD2,
    .fade_to = 0x01B0D2,
    .glyph = 0x01B6D2,
    .cursor = 0x01B752,
    .find_file = 0x00B92C,
    .eject_wait = 0x00B74C,
};

const visual_player v2_visual_act5 = {
    .video_saved = 0x017960,
    .vectors_saved = 0x017966,
    .palettes = 0x01E21E,
    .fade_out = 0x02421E,
    .fade_from = 0x02441E,
    .fade_to = 0x024A1E,
    .glyph = 0x02501E,
    .cursor = 0x02509E,
    .find_file = 0x010A36,
    .eject_wait = 0x010856,
};

/* ---------------------------------------------------------------------------------------------
 * What the set pieces and the effects are made of
 */

void visual_fade_split_palette_from(v2r_ctx *r, const visual_player *p)
{
    fade_split_palette_from(r, p);
}

void visual_fade_split_palette_to(v2r_ctx *r, const visual_player *p)
{
    fade_split_palette_to(r, p);
}

void visual_fade_split_shown(v2r_ctx *r, const visual_player *p)
{
    fade_split_shown(r, p);
}

void visual_fade_fill_from(v2r_ctx *r, const visual_player *p)
{
    fade_fill_from(r, p);
}

void visual_fade_fill_to(v2r_ctx *r, const visual_player *p)
{
    fade_fill_to(r, p);
}

void visual_fade_mix(v2r_ctx *r, const visual_player *p)
{
    fade_mix(r, p);
}

void visual_fade_show(v2r_ctx *r, const visual_player *p)
{
    fade_show(r, p);
}

static void decode_at(v2r_ctx *r, uint32_t set, uint16_t image, uint32_t to, uint32_t where)
{
    v2r_set_a(r, 0, v2r_rd32(r, set));
    v2r_set_a(r, 2, to);
    v2r_set_d(r, 0, image);
    v2r_set_d(r, 1, where);
    visual_decode_image(r);
}

void visual_decode(v2r_ctx *r, uint32_t set, uint16_t image, uint32_t to)
{
    decode_at(r, set, image, to, 0);
}

void visual_decode_frame(v2r_ctx *r, uint32_t set, uint16_t image, uint32_t to)
{
    const uint32_t frame = v2r_a(r, 6);

    decode_at(r, set, image, to, 0xFFFFFFFFu);
    v2r_wr32(r, frame, v2r_a(r, 2));
    v2r_wr32(r, frame + 4, v2r_d(r, 0));
    v2r_wr32(r, frame + 8, v2r_d(r, 2));
    v2r_wr32(r, frame + 12, v2r_d(r, 3));
    v2r_set_a(r, 6, frame + 16);
}

void visual_frames_table(v2r_ctx *r, const visual_scene *s)
{
    v2r_set_a(r, 6, s->frames);
}

void visual_scroll(v2r_ctx *r, uint32_t planes, uint16_t x, uint16_t y)
{
    v2r_wr16(r, planes, x);
    v2r_wr16(r, planes + 2, y);
    v2r_wr16(r, planes + 4, x);
    v2r_wr16(r, planes + 6, y);
}

void visual_bg_scroll(v2r_ctx *r, uint16_t x, uint16_t y)
{
    visual_scroll(r, VISUAL_BG0_X, x, y);
}

void visual_clear(v2r_ctx *r, uint32_t from, uint16_t count)
{
    uint32_t at = from;

    for (uint32_t i = 0; i <= count; ++i) {
        for (unsigned k = 0; k < 4; ++k) {
            v2r_wr32(r, at, 0);
            at += 4;
        }
    }
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_a(r, 0, at);
}

void visual_layers_off(v2r_ctx *r, uint16_t kept)
{
    and16(r, VISUAL_VC_R2, kept);
}

void visual_layers_on(v2r_ctx *r, uint16_t bits)
{
    or16(r, VISUAL_VC_R2, bits);
}

void visual_bg_off(v2r_ctx *r)
{
    and16(r, VISUAL_BG_CONTROL, 0xFDF6);
}

void visual_bg_on(v2r_ctx *r)
{
    or16(r, VISUAL_BG_CONTROL, 0x209);
}

void visual_animations_set(v2r_ctx *r, const visual_scene *s, const uint32_t lists[3],
                           const uint16_t periods[3])
{
    for (unsigned k = 0; k < 3; ++k) {
        v2r_wr32(r, s->list + 4u * k, lists[k]);
        v2r_wr16(r, s->wait + 2u * k, 0);
        v2r_wr16(r, s->period + 2u * k, periods[k]);
        v2r_wr16(r, s->index + 2u * k, 0);
        v2r_wr16(r, s->running + 2u * k, 0);
    }
}

void visual_animations(v2r_ctx *r, const visual_scene *s, const uint32_t lists[3],
                       const uint16_t periods[3], uint16_t voice)
{
    visual_animations_set(r, s, lists, periods);
    v2r_wr16(r, s->voice, voice);
}

/*
 * A file of pictures read (named at A0, to `base`), its unpacked form to
 * follow it: `set` is left pointing past the file, where the caller unpacks it.
 */
void visual_load(v2r_ctx *r, const visual_scene *s, uint32_t name, uint32_t base, uint32_t set)
{
    v2r_set_a(r, 0, name);
    v2r_set_a(r, 1, base);
    file_size(r, s->player);
    v2r_set_a(r, 2, base + v2r_d(r, 0));
    v2r_wr32(r, set, v2r_a(r, 2));
    v2r_call(r, s->load_file);
}

void visual_unpack(v2r_ctx *r, const visual_scene *s)
{
    lzss_unpack(r, s->packed);
}

void visual_vdisp(v2r_ctx *r, uint32_t handler, uint8_t frames)
{
    v2r_set_a(r, 1, handler);
    if (handler != 0) {
        v2r_set_d(r, 1, frames);
    }
    v2r_iocs(r, IOCS_VDISPST);
}

void visual_set_piece(v2r_ctx *r, const visual_scene *s, uint8_t number)
{
    const uint16_t offset = (uint16_t)(number << 2);
    const uint32_t entry = v2r_rd32(r, s->set_pieces + offset);

    v2r_set_d(r, 0, number);
    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, entry);
    for (size_t i = 0; i < s->set_piece_count; ++i) {
        if (s->set_piece_code[i].entry == entry) {
            s->set_piece_code[i].run(r);
            return;
        }
    }
    v2r_call(r, entry);
}

/* ---------------------------------------------------------------------------------------------
 * The script
 */

/* The next byte of the script (A5), not into a register. */
static uint8_t script_byte(v2r_ctx *r)
{
    const uint32_t a5 = v2r_a(r, 5);

    v2r_set_a(r, 5, a5 + 1);
    return v2r_rd8(r, a5);
}

uint8_t visual_script_byte(v2r_ctx *r)
{
    return script_byte(r);
}

uint8_t visual_next_byte(v2r_ctx *r)
{
    const uint8_t byte = script_byte(r);

    v2r_set_d8(r, 0, byte);
    return byte;
}

/* TRAP #0 (the sound driver) with D0.w and D1 as given (the upper word of D0 kept). */
static void sound_word(v2r_ctx *r, uint16_t d0, uint32_t d1)
{
    v2r_set_d16(r, 0, d0);
    v2r_set_d(r, 1, d1);
    v2r_trap(r, 0);
}

/*
 * The letters every player knows: W wait (the byte + 1 frames), M music, F
 * the music faded out, A and a the voice on and off, B and C animations B
 * and C started, P Q R the text window (whole width, from column 6 or 5),
 * S a sound effect, X a palette shown at the next blank.
 */
bool visual_common_letter(v2r_ctx *r, const visual_scene *s, uint8_t letter)
{
    switch (letter) {
    case 'W': {
        const uint8_t frames = script_byte(r);

        v2r_set_d(r, 1, frames);
        for (unsigned i = 0; i <= frames; ++i) {
            visual_frame(r);
        }
        v2r_set_d16(r, 1, 0xFFFF);
        return true;
    }
    case 'M':
        v2r_set_d(r, 0, script_byte(r));
        v2r_set_d(r, 1, 0);
        v2r_trap(r, 0);
        return true;
    case 'F':
        v2r_set_d(r, 0, 0xFFFFFFF5u); /* -11: fade out, D1 its speed */
        v2r_set_d(r, 1, 5);
        v2r_trap(r, 0);
        return true;
    case 'A':
        v2r_wr16(r, s->speaking, 0xFFFF);
        return true;
    case 'a':
        v2r_wr16(r, s->speaking, 0);
        return true;
    case 'B':
        v2r_wr16(r, s->running + 2, 0xFFFF);
        return true;
    case 'C':
        v2r_wr16(r, s->running + 4, 0xFFFF);
        return true;
    case 'P':
        text_reset(r, s->player);
        visual_text_window(r, s->player, 0, 12, 32, 14);
        return true;
    case 'Q':
        text_reset(r, s->player);
        visual_text_window(r, s->player, 6, 12, 26, 14);
        return true;
    case 'R':
        text_reset(r, s->player);
        visual_text_window(r, s->player, 5, 12, 27, 14);
        return true;
    case 'S': {
        const uint8_t effect = script_byte(r);

        sound_word(r, (uint16_t)(0x200u | effect), 2);
        return true;
    }
    case 'X':
        v2r_set_d(r, 0, script_byte(r));
        visual_frame(r);
        palette_set(r, s->player);
        return true;
    default:
        return false;
    }
}

/* A wait of the script: the word at `variable`, or `fixed` when the player has none. */
static uint16_t script_wait(v2r_ctx *r, uint32_t variable, uint16_t fixed)
{
    return variable != 0 ? v2r_rd16(r, variable) : fixed;
}

/*
 * A character of the dialogue (its first byte read, the second next): it
 * makes the next step wait 8 frames, 11 more after a middle dot, 21 more
 * after a punctuation mark or a space (ACT5: waits the script sets). With
 * the voice on, any other character is voiced (unless trigger B is held)
 * and starts animation A, the mouth; trigger A leaves the scene (false).
 */
bool visual_write_character(v2r_ctx *r, const visual_scene *s, uint8_t first)
{
    const uint16_t c = (uint16_t)(first << 8 | script_byte(r));
    /* The language's half-width dialogue: a pause after any byte that is no letter or digit. */
    const bool mark = g_language_dialogue ? !word_character((uint8_t)(first & 0x7Fu))
                                          : c == 0x8141 || c == 0x8140;

    v2r_set_d16(r, 0, c);
    v2r_wr16(r, s->character, c);
    if (c == 0x8145) {
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 0x0B));
    } else if (c == 0x8148 || c == 0x8149 || c == 0x8142 || mark) {
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + script_wait(r, s->pause_wait, 0x15)));
    } else if ((int16_t)v2r_rd16(r, s->speaking) < 0) {
        visual_read_input(r);
        if ((int32_t)v2r_d(r, 0) < 0) {
            return false;
        }
        if (v2r_d(r, 0) == 0) {
            v2r_set_d16(r, 0, (uint16_t)(0x200u + v2r_rd16(r, s->voice)));
            v2r_set_d16(r, 1, 1);
            v2r_trap(r, 0);
            v2r_wr16(r, s->running, 0xFFFF);
        }
    }
    v2r_set_d16(r, 0, v2r_rd16(r, s->character));
    v2r_set_d16(r, 3, 1);
    v2r_set_d16(r, 4, 2);
    if (g_language_dialogue) {
        /* Half the wait after a character (twice as many), unless the script sets it (ACT5). */
        language_character(r);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + script_wait(r, s->character_wait, 4)));
    } else {
        character(r, s->player);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + script_wait(r, s->character_wait, 8)));
    }
    v2r_set_d(r, 0, 0);
    return true;
}

/* ---------------------------------------------------------------------------------------------
 * The main program
 */

/*
 * Graphic VRAM cleared as one page of 1024 x 1024 (CRTC R20 set for it, then
 * put back), before the first pictures are drawn (the ending does it too).
 * The registers are kept.
 */
void visual_clear_graphics(v2r_ctx *r)
{
    const uint16_t mode = v2r_rd16(r, CRTC_R20);
    unsigned cost;

    v2r_wr16(r, CRTC_R20, 0x315);
    /* Four MOVE.L D1,(A0)+ a turn, 12 cycles each (6 a word), then the time of the DBRA. */
    cost = v2r_access_cost(r, 6);
    for (uint32_t at = VISUAL_GVRAM; at < GVRAM_END; at += 4) {
        v2r_wr32(r, at, 0);
    }
    v2r_access_cost(r, cost);
    v2r_delay(r, delay_dbra((GVRAM_END - VISUAL_GVRAM) / 16u - 1u));
    v2r_wr16(r, CRTC_R20, mode);
}

/* The routine that copies a frame of an animation, at the same place in the three players. */
enum { COPY_RECTANGLE = 0x0082CC };

/* The places a frame of $FF00 or more of ACT5's animations A and B is copied to at once. */
static const uint32_t k_spread_places[5] = {0xC00000, 0xC001A4, 0xC32000, 0xC321A4, 0xC80000};

/*
 * A frame of an animation shown: the word of its list in D0.w; its low byte
 * the frame (of the table at A4), its high byte where: graphic VRAM + that
 * byte x $1000 (D1 left with that offset; A0 with the place).
 */
static void show_frame(v2r_ctx *r, const visual_program *g, unsigned k)
{
    const uint16_t word = (uint16_t)v2r_d(r, 0);

    v2r_set_d16(r, 1, word);
    v2r_set_d16(r, 0, (uint16_t)(word & 0xFFu));
    if (g->spread_frames && k < 2 && word >= 0xFF00u) {
        for (unsigned i = 0; i < 5; ++i) {
            v2r_set_a(r, 0, k_spread_places[i]);
            v2r_call(r, COPY_RECTANGLE);
        }
        return;
    }
    v2r_set_d(r, 1, (uint32_t)(word >> 8) << 12);
    v2r_set_a(r, 0, VISUAL_GVRAM + v2r_d(r, 1));
    v2r_call(r, COPY_RECTANGLE);
}

/*
 * Animation k (A, B, C) at a frame: while it runs, when its wait has run
 * out, the next word of its list: $FFFF stops it, $FFFE starts the list
 * again ($FFFD, for two players: the list that follows it instead), any
 * other word is a frame shown; then it waits its period again. (Animation C
 * leaves its wait at 0 when it stops, and as it was when it starts again; A
 * and B the other way round: the period is put back anyway.)
 */
static void animate(v2r_ctx *r, const visual_program *g, unsigned k)
{
    const visual_scene *s = g->scene;
    const uint32_t running = s->running + 2u * k;
    const uint32_t wait = s->wait + 2u * k;
    const uint32_t index = s->index + 2u * k;
    const uint32_t list_at = s->list + 4u * k;
    uint32_t list;
    uint16_t word;

    if ((int16_t)v2r_rd16(r, running) >= 0) {
        return;
    }
    v2r_wr16(r, wait, (uint16_t)(v2r_rd16(r, wait) - 1u));
    if ((int16_t)v2r_rd16(r, wait) >= 0) {
        return;
    }
    list = v2r_rd32(r, list_at);
    v2r_set_a(r, 1, list);
    v2r_set_d16(r, 0, (uint16_t)(v2r_rd16(r, index) << 1));
    word = v2r_rd16(r, list + (uint32_t)(int32_t)(int16_t)(uint16_t)v2r_d(r, 0));
    v2r_set_d16(r, 0, word);
    if (word == 0xFFFF) {
        if (k == 2) {
            v2r_wr16(r, wait, 0);
        }
        v2r_wr16(r, index, 0);
        v2r_wr16(r, running, 0);
        return;
    }
    if (word == 0xFFFE || (word == 0xFFFD && g->next_lists)) {
        if (word == 0xFFFD) {
            v2r_set_d16(r, 0, (uint16_t)(v2r_rd16(r, index) << 1));
            list += (uint32_t)(int32_t)(int16_t)(uint16_t)v2r_d(r, 0) + 2u;
            v2r_set_a(r, 1, list);
            v2r_wr32(r, list_at, list);
        }
        if (k != 2) {
            v2r_wr16(r, wait, 0);
        }
        v2r_wr16(r, index, 0);
        v2r_set_d16(r, 0, v2r_rd16(r, list));
    }
    show_frame(r, g, k);
    v2r_wr16(r, index, (uint16_t)(v2r_rd16(r, index) + 1u));
    v2r_wr16(r, wait, v2r_rd16(r, s->period + 2u * k));
}

/* The delayed palette ('Z'), shown at the next blank once its frames have run out. */
static void delayed_palette(v2r_ctx *r, const visual_program *g)
{
    if (g->palette_on == 0 || (int16_t)v2r_rd16(r, g->palette_on) >= 0) {
        return;
    }
    v2r_wr16(r, g->palette_wait, (uint16_t)(v2r_rd16(r, g->palette_wait) - 1u));
    if ((int16_t)v2r_rd16(r, g->palette_wait) >= 0) {
        return;
    }
    visual_frame(r);
    v2r_set_d16(r, 0, v2r_rd16(r, g->palette_later));
    v2r_call(r, g->palette_set);
    v2r_wr16(r, g->palette_on, 0);
}

/* The end: the text cleared, the screen faded to black in 65 steps, VAL1's screen back. */
static void fade_out(v2r_ctx *r, const visual_player *p)
{
    text_reset(r, p);
    fade_split_shown(r, p);
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0);
    v2r_set_d(r, 2, 0);
    fade_fill_from(r, p);
    v2r_set_d(r, 7, 0x40);
    do {
        fade_mix(r, p);
        visual_frame(r);
        fade_show(r, p);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) - 1u));
    } while ((uint16_t)v2r_d(r, 7) != 0xFFFF);
    exit_scene(r, p);
}

/*
 * The scene played (see visual_program), its words cleared first. The
 * routines of each frame are called as the game calls them (v2r_call): while
 * the rewrites run compared with the translated code, each call still is, and
 * the calls take their time.
 */
void visual_play(v2r_ctx *r, const visual_program *g)
{
    const visual_scene *s = g->scene;

    v2_phase_note(V2_PHASE_VISUAL);
    v2r_wr16(r, s->delay, 0);
    v2r_wr16(r, s->speaking, 0);
    for (unsigned k = 0; k < 3; ++k) {
        v2r_wr16(r, s->wait + 2u * k, 0);
        v2r_wr16(r, s->period + 2u * k, 0);
        v2r_wr16(r, s->index + 2u * k, 0);
        v2r_wr16(r, s->running + 2u * k, 0);
    }
    if (g->palette_on != 0) {
        v2r_wr16(r, g->palette_wait, 0);
        v2r_wr16(r, g->palette_on, 0);
    }
    v2r_set_a(r, 4, s->frames);
    v2r_set_a(r, 5, scene_script(g));
    for (;;) {
        bool step = true;

        v2r_call(r, g->read_input);
        if ((int32_t)v2r_d(r, 0) < 0) {
            break;
        }
        if (v2r_d(r, 0) == 0) {
            v2r_wr16(r, s->delay, (uint16_t)(v2r_rd16(r, s->delay) - 1u));
            step = (int16_t)v2r_rd16(r, s->delay) < 0;
        }
        if (step) {
            v2r_call(r, g->step);
            if ((int32_t)v2r_d(r, 0) < 0) {
                break;
            }
            v2r_wr16(r, s->delay, (uint16_t)v2r_d(r, 7));
        }
        for (unsigned k = 0; k < 3; ++k) {
            animate(r, g, k);
        }
        delayed_palette(r, g);
        visual_frame(r);
    }
    fade_out(r, s->player);
}

/* The routines as the game calls them, their player as their data. */
#define WITH_PLAYER(name)                                                                          \
    static void name##_routine(v2r_ctx *r)                                                         \
    {                                                                                              \
        name(r, v2r_data(r));                                                                      \
    }

WITH_PLAYER(palette_set)
WITH_PLAYER(fade_show)
WITH_PLAYER(fade_fill_from)
WITH_PLAYER(fade_fill_to)
WITH_PLAYER(fade_split_shown)
WITH_PLAYER(fade_split_palette_from)
WITH_PLAYER(fade_split_palette_to)
WITH_PLAYER(fade_mix)
WITH_PLAYER(text_reset)
WITH_PLAYER(text_window)
WITH_PLAYER(character)
WITH_PLAYER(exit_scene)
WITH_PLAYER(file_size)
WITH_PLAYER(cursor_at)

/* The cell outside the text box: two copies of the BG fill, one for each. */
static const uint16_t k_outside_101 = 0x101;
static const uint16_t k_outside_104 = 0x104;

#define ROUTINE(module, entry, run, copy)                                                          \
    {module, entry, run, "visual_" #run, copy, 0, false, 0, false, false}
#define ROUTINE_P(module, entry, name, copy)                                                       \
    {module, entry, name##_routine, "visual_" #name, copy, 0, false, 0, false, false}
#define PUBLIC(module, entry, run) {module, entry, run, #run, NULL, 0, false, 0, false, false}

const v2r_routine v2_visual_player_table[] = {
    ROUTINE("ACT3", 0x008298, text_box, &k_outside_101),
    PUBLIC("ACT3", 0x0082CC, visual_copy_rectangle),
    ROUTINE_P("ACT3", 0x00820C, exit_scene, &v2_visual_act3),
    PUBLIC("ACT3", 0x00AE16, visual_read_input),
    ROUTINE("ACT3", 0x00AE30, read_controls, NULL),
    ROUTINE_P("ACT3", 0x00AED0, file_size, &v2_visual_act3),
    ROUTINE("ACT3", 0x00B022, file_entry, &v2_visual_act3),
    PUBLIC("ACT3", 0x00B836, visual_decode_image),
    ROUTINE_P("ACT3", 0x00C074, fade_fill_from, &v2_visual_act3),
    ROUTINE_P("ACT3", 0x00C092, fade_split_shown, &v2_visual_act3),
    ROUTINE_P("ACT3", 0x00C0D4, palette_set, &v2_visual_act3),
    ROUTINE_P("ACT3", 0x00C0E4, fade_mix, &v2_visual_act3),
    ROUTINE_P("ACT3", 0x00C146, fade_show, &v2_visual_act3),
    ROUTINE_P("ACT3", 0x00C2B4, text_reset, &v2_visual_act3),
    ROUTINE_P("ACT3", 0x00C30C, text_window, &v2_visual_act3),
    ROUTINE_P("ACT3", 0x00C340, character, &v2_visual_act3),

    ROUTINE("ACT4", 0x008298, text_box, &k_outside_101),
    ROUTINE("ACT4", 0x00B62A, text_box, &k_outside_104),
    PUBLIC("ACT4", 0x0082CC, visual_copy_rectangle),
    ROUTINE_P("ACT4", 0x00820C, exit_scene, &v2_visual_act4),
    PUBLIC("ACT4", 0x00B65E, visual_read_input),
    ROUTINE("ACT4", 0x00B678, read_controls, NULL),
    PUBLIC("ACT4", 0x00C07E, visual_decode_image),
    ROUTINE_P("ACT4", 0x00C8AC, fade_split_palette_from, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00C8B4, fade_split_palette_to, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00C8BC, fade_fill_from, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00C8C4, fade_fill_to, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00C8DA, fade_split_shown, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00C91C, palette_set, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00C92C, fade_mix, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00C98E, fade_show, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00CAFC, text_reset, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00CB54, text_window, &v2_visual_act4),
    ROUTINE_P("ACT4", 0x00CB88, character, &v2_visual_act4),

    ROUTINE("ACT5", 0x008298, text_box, &k_outside_101),
    ROUTINE("ACT5", 0x010734, text_box, &k_outside_104),
    PUBLIC("ACT5", 0x0082CC, visual_copy_rectangle),
    ROUTINE_P("ACT5", 0x00820C, exit_scene, &v2_visual_act5),
    PUBLIC("ACT5", 0x010768, visual_read_input),
    ROUTINE("ACT5", 0x010782, read_controls, NULL),
    ROUTINE_P("ACT5", 0x010822, file_size, &v2_visual_act5),
    ROUTINE("ACT5", 0x010974, file_entry, &v2_visual_act5),
    PUBLIC("ACT5", 0x015928, visual_decode_image),
    ROUTINE_P("ACT5", 0x016156, fade_split_palette_from, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x01615E, fade_split_palette_to, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x016166, fade_fill_from, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x01616E, fade_fill_to, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x016184, fade_split_shown, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x0161C6, palette_set, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x0161D6, fade_mix, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x016238, fade_show, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x0163A6, text_reset, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x0163FE, text_window, &v2_visual_act5),
    ROUTINE_P("ACT5", 0x016432, character, &v2_visual_act5),

    ROUTINE("MMODE", 0x0084F6, read_controls, NULL),
    ROUTINE_P("MMODE", 0x008596, file_size, &k_visual_mmode),
    ROUTINE("MMODE", 0x0086E8, file_entry, &k_visual_mmode),
    ROUTINE_P("MMODE", 0x008EFC, text_reset, &k_visual_mmode),
    ROUTINE_P("MMODE", 0x008F7A, cursor_at, &k_visual_mmode),
    ROUTINE_P("MMODE", 0x008F88, character, &k_visual_mmode),

    ROUTINE_P("ENDING", 0x009BCC, file_size, &k_visual_ending),
    ROUTINE("ENDING", 0x009D1E, file_entry, &k_visual_ending),
    ROUTINE_P("ENDING", 0x00FC3E, cursor_at, &k_visual_ending),
};

const size_t v2_visual_player_table_count =
    sizeof v2_visual_player_table / sizeof v2_visual_player_table[0];
