/*
 * The visual scene of act 4 (overlay ACT4, visual.h): its main program, its
 * script steps, its effects ('*'), its set pieces ('@') and its frame
 * interrupts.
 *
 * Its picture files are read packed into a buffer of main memory and
 * unpacked one after the other in text VRAM; six pointers keep the sets in
 * use. The animation frames are added to the table where the last ones
 * ended (only one set piece starts the table again). Besides the three
 * animations, the main loop can show a palette after a delay ('z' sets the
 * delay and the palettes, 'Z' starts it).
 */
#include "valis2/visual.h"

enum {
    V_COUNTER = 0x00E034,       /* word: frames left of a counted wait */
    V_PACKED = 0x00E45E,        /* long: where the packed files are read */
    V_SCROLL_X = 0x00E466,      /* word: x of planes 0-1 while they are scrolled */
    V_SCROLL_Y = 0x00E468,      /* word: y of a scroll, of the frame interrupts */
    V_SCROLL_Y_23 = 0x00E46A,   /* word: y of planes 2-3 while they are scrolled */
    V_EFFECT = 0x00E472,        /* word: the sound effect of 'V' ('v' sets it) */
    V_PALETTE_DELAY = 0x00E474, /* words ('z'): frames to the delayed palette, */
    V_PALETTE_LATER = 0x00E476, /*   the palette then shown, */
    V_PALETTE_NOW = 0x00E478,   /*   the palette shown at once ('Z') */
    V_PALETTE_ON = 0x00E47A,    /* word: $FFFF while a palette waits to be shown */
    V_PALETTE_WAIT = 0x00E48A,  /* word: frames it still waits */
    V_IMAGES_1 = 0x00E4A4,      /* longs: the sets of pictures, unpacked */
    V_IMAGES_2 = 0x00E4A8,
    V_IMAGES_3 = 0x00E4AC,
    V_IMAGES_4 = 0x00E4B0,
    V_IMAGES_5 = 0x00E4B4,
    V_IMAGES_6 = 0x00E4B8,
    T_EFFECTS = 0x00CF42,
    T_SET_PIECES = 0x00CF5E,
    READER_DRIVE = 0x0124C0, /* word: the drive of the overlay's file reader (overlays.c) */
    OPEN = 0x00B6F8,         /* the drive's FAT and directory read, the disk asked for until
                                they are */
    LZSS_FILL = 0x00BAB8,    /* the LZSS decoder's window made (lzss.c) */
    BEGINS = 0x00801E,       /* what every overlay begins with: vectors, screen (overlays.c) */
    LOAD_FILE = 0x00B73C,    /* the file named at A0 read to A1, the disk asked for until it is */
    STEP = 0x008A4C,
    SCRIPT = 0x00D0F2,
    LEFT = 0xFFA0,      /* the x scroll of most pictures */
    LEFT_WIDE = 0xFFB0, /* that of the wider ones */
    TOP = 0xFFE8,       /* the y scroll that shows the first 256 lines of a page */
    BOTTOM = 0x00E8     /* the last 256 */
};

/* File names (11 bytes, 8.3 without the dot). */
enum {
    F_ACT4_PAL = 0x00CE70,
    F_ACT4_1 = 0x00CE7B,
    F_ACT4_2 = 0x00CE86,
    F_ACT4_3 = 0x00CE91,
    F_ACT4_4 = 0x00CE9C,
    F_ACT4_5 = 0x00CEA7,
    F_ACT4_6 = 0x00CEB2,
    F_ACT4_7 = 0x00CEBD,
    F_ACT1_2 = 0x00CF15,
    F_ACT1_3 = 0x00CF20,
    F_ACT2_2 = 0x00CF36,
    F_ACT4_8 = 0x00CEC8,
    F_ACT4_9 = 0x00CED3,
    F_ACT4_10 = 0x00CEDE,
    F_ACT4_11 = 0x00CEE9,
    F_ACT4_12 = 0x00CEF4,
    F_ACT4_13 = 0x00CEFF
};

static const visual_piece k_set_pieces[23];

static const visual_scene k_scene = {
    .player = &v2_visual_act4,
    .counter = V_COUNTER,
    .frames = 0x00E05E,
    .delay = 0x00E462,
    .character = 0x00E46C,
    .voice = 0x00E46E,
    .speaking = 0x00E47C,
    .running = 0x00E47E,
    .wait = 0x00E484,
    .period = 0x00E48C,
    .index = 0x00E492,
    .list = 0x00E498,
    .set_pieces = T_SET_PIECES,
    .effects = T_EFFECTS,
    .set_piece_code = k_set_pieces,
    .set_piece_count = sizeof k_set_pieces / sizeof k_set_pieces[0],
    .load_file = LOAD_FILE,
    .packed = &v2_lzss_act4,
};

static const visual_program k_program = {
    .scene = &k_scene,
    .step = STEP,
    .read_input = 0x00B65E,
    .palette_set = 0x00C91C,
    .script = SCRIPT,
    .act = 4,
    .palette_on = V_PALETTE_ON,
    .palette_wait = V_PALETTE_WAIT,
    .palette_later = V_PALETTE_LATER,
    .next_lists = true,
};

static const visual_player *const P = &v2_visual_act4;

static void frames(v2r_ctx *r, uint16_t count)
{
    visual_frames(r, V_COUNTER, count);
}

/* TRAP #0 to the sound driver: D0.w the sound, D1 as MOVEQ sets it. */
static void sound(v2r_ctx *r, uint16_t number, uint32_t d1)
{
    v2r_set_d16(r, 0, number);
    v2r_set_d(r, 1, d1);
    v2r_trap(r, 0);
}

static void text_window(v2r_ctx *r, uint16_t left, uint16_t width)
{
    visual_text_reset(r, P);
    visual_text_window(r, P, left, 12, width, 14);
}

static void box(v2r_ctx *r, uint16_t width)
{
    visual_bg_fill(r, width, 10, 0x101);
}

/* A palette, then the text window. */
static void palette_and_text(v2r_ctx *r, uint16_t palette, uint16_t left, uint16_t width)
{
    visual_palette(r, P, palette);
    text_window(r, left, width);
}

/* The three animations and the voice; the delayed palette forgotten. */
static void animations(v2r_ctx *r, uint32_t a, uint16_t pa, uint32_t b, uint16_t pb, uint32_t c,
                       uint16_t pc, uint16_t voice)
{
    const uint32_t lists[3] = {a, b, c};
    const uint16_t periods[3] = {pa, pb, pc};

    visual_animations(r, &k_scene, lists, periods, voice);
    v2r_wr16(r, V_PALETTE_WAIT, 0);
    v2r_wr16(r, V_PALETTE_ON, 0);
}

/* A file read into the buffer and unpacked where the set pointer says. */
static void load(v2r_ctx *r, uint32_t name, uint32_t set)
{
    v2r_set_a(r, 0, name);
    v2r_set_a(r, 1, v2r_rd32(r, V_PACKED));
    v2r_call(r, LOAD_FILE);
    v2r_set_a(r, 2, v2r_rd32(r, set));
    visual_unpack(r, &k_scene);
}

/* An image drawn at `to` itself (not at its place), no frame kept. */
static void decode_at(v2r_ctx *r, uint32_t set, uint32_t image, uint32_t to)
{
    v2r_set_a(r, 0, v2r_rd32(r, set));
    v2r_set_a(r, 2, to);
    v2r_set_d(r, 0, image);
    v2r_set_d(r, 1, 0xFFFFFFFFu);
    visual_decode_image(r);
}

/* Animation frames drawn one after the other (added to the table at A6). */
static void frames_of(v2r_ctx *r, uint32_t set, uint16_t first, const uint32_t *at, unsigned n)
{
    for (unsigned i = 0; i < n; ++i) {
        visual_decode_frame(r, set, (uint16_t)(first + i), at[i]);
    }
}

/* A step of a fade: the colours mixed (D7), shown at the next blank. */
static void fade_step(v2r_ctx *r)
{
    visual_fade_mix(r, P);
    visual_fade_show(r, P);
}

static void split_palettes(v2r_ctx *r, uint16_t from, uint16_t to)
{
    v2r_set_d(r, 0, from);
    visual_fade_split_palette_from(r, P);
    v2r_set_d(r, 0, to);
    visual_fade_split_palette_to(r, P);
}

/* The colours faded to all made white (green, red, blue 31). */
static void fade_to_white(v2r_ctx *r)
{
    v2r_set_d(r, 0, 0x1F);
    v2r_set_d(r, 1, 0x1F);
    v2r_set_d(r, 2, 0x1F);
    visual_fade_fill_to(r, P);
}

/* ---------------------------------------------------------------------------------------------
 * Frame interrupts (IOCS _VDISPST)
 */

/* Planes 0-1 scrolled up to y $FFE8, a line a frame. */
static void scroll_up(v2r_ctx *r)
{
    if (v2r_rd16(r, V_SCROLL_Y) != 0xFFE8) {
        v2r_wr16(r, V_SCROLL_Y, (uint16_t)(v2r_rd16(r, V_SCROLL_Y) - 1u));
    }
    visual_scroll(r, VISUAL_PLANES_01, LEFT, v2r_rd16(r, V_SCROLL_Y));
}

/* Planes 0-1 scrolled down to y $48, a line a frame. */
static void scroll_down(v2r_ctx *r)
{
    if (v2r_rd16(r, V_SCROLL_Y) != 0x48) {
        v2r_wr16(r, V_SCROLL_Y, (uint16_t)(v2r_rd16(r, V_SCROLL_Y) + 1u));
    }
    visual_scroll(r, VISUAL_PLANES_01, LEFT, v2r_rd16(r, V_SCROLL_Y));
}

/* Planes 2-3 shaken: y $FFE8 and $FFEA in turn. */
static void shake(v2r_ctx *r)
{
    v2r_wr16(r, V_SCROLL_Y, (uint16_t)(v2r_rd16(r, V_SCROLL_Y) + 2u));
    if (v2r_rd16(r, V_SCROLL_Y) != 0xFFEA) {
        v2r_wr16(r, V_SCROLL_Y, 0xFFE8);
    }
    visual_scroll(r, VISUAL_PLANES_23, LEFT, v2r_rd16(r, V_SCROLL_Y));
}

/* Planes 0-1 shown alone, their y moved by $A0 each time around three places. */
static void cycle(v2r_ctx *r)
{
    v2r_wr16(r, V_SCROLL_Y, (uint16_t)(v2r_rd16(r, V_SCROLL_Y) + 0xA0u));
    if (v2r_rd16(r, V_SCROLL_Y) == 0x1C8) {
        v2r_wr16(r, V_SCROLL_Y, 0xFFE8);
    }
    visual_layers_on(r, 0x3);
    visual_layers_off(r, 0xFFF3);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, v2r_rd16(r, V_SCROLL_Y));
}

/*
 * Likewise for planes 0-1 while planes 2-3 follow the scroll of set piece
 * 18, a line lower (5 lines higher when planes 0-1 come back to the first
 * place). The registers are kept.
 */
static void cycle_both(v2r_ctx *r)
{
    uint16_t y = v2r_rd16(r, V_SCROLL_Y_23);

    v2r_wr16(r, V_SCROLL_Y, (uint16_t)(v2r_rd16(r, V_SCROLL_Y) + 0xA0u));
    if (v2r_rd16(r, V_SCROLL_Y) == 0x1C8) {
        y = (uint16_t)(y - 4u);
        v2r_wr16(r, V_SCROLL_Y, 0xFFE8);
    }
    y = (uint16_t)(y + 1u);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, v2r_rd16(r, V_SCROLL_Y));
    visual_scroll(r, VISUAL_PLANES_23, LEFT, y);
}

enum {
    H_SCROLL_UP = 0x00B4EA,
    H_SCROLL_DOWN = 0x00B520,
    H_SHAKE = 0x00B556,
    H_CYCLE = 0x00B594,
    H_CYCLE_BOTH = 0x00AE3E
};

/* ---------------------------------------------------------------------------------------------
 * Effects ('*')
 */

/* 0: planes 0-1 scrolled down from y $48... up to $FFE8 (scroll_up). */
static void start_scroll_up(v2r_ctx *r)
{
    visual_vdisp(r, 0, 0);
    v2r_wr16(r, V_SCROLL_Y, 0x48);
    visual_vdisp(r, H_SCROLL_UP, 4);
}

static void frame_interrupt_off(v2r_ctx *r)
{
    visual_vdisp(r, 0, 0);
}

/* 2: from y $FFE8 down to $48. */
static void start_scroll_down(v2r_ctx *r)
{
    v2r_wr16(r, V_SCROLL_Y, 0xFFE8);
    visual_vdisp(r, H_SCROLL_DOWN, 3);
}

/* 4: the wider picture scrolled down from y $FFE8 to $48 here, a line a frame. */
static void scroll_down_now(v2r_ctx *r)
{
    v2r_wr16(r, V_SCROLL_Y, 0xFFE8);
    do {
        frames(r, 1);
        visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, v2r_rd16(r, V_SCROLL_Y));
        v2r_wr16(r, V_SCROLL_Y, (uint16_t)(v2r_rd16(r, V_SCROLL_Y) + 1u));
    } while (v2r_rd16(r, V_SCROLL_Y) != 0x49);
}

/* 5: planes 2-3 shaken. */
static void start_shake(v2r_ctx *r)
{
    v2r_wr16(r, V_SCROLL_Y, 0xFFE8);
    visual_vdisp(r, H_SHAKE, 2);
}

/* 6: planes 0-1 cycled from y $128. */
static void start_cycle(v2r_ctx *r)
{
    v2r_wr16(r, V_SCROLL_Y, 0x128);
    visual_vdisp(r, H_CYCLE, 8);
}

static const visual_piece k_effects[] = {
    {0x008D10, start_scroll_up},     {0x008D2E, frame_interrupt_off}, {0x008D38, start_scroll_down},
    {0x008D50, frame_interrupt_off}, {0x008D5A, scroll_down_now},     {0x008DBE, start_shake},
    {0x008DD6, start_cycle},
};

/* ---------------------------------------------------------------------------------------------
 * Set pieces ('@')
 */

/* What most set pieces end with: the layers shown at the next blank. */
static void show(v2r_ctx *r, uint16_t layers)
{
    visual_frame(r);
    visual_layers_on(r, layers);
    visual_bg_on(r);
}

/* 0: planes 0-1 from y $48, palette 0. */
static void piece_0(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, 0x48);
    box(r, 20);
    palette_and_text(r, 0, 6, 26);
    show(r, 0x3);
    animations(r, 0x00CFBA, 1, 0x00CFC0, 0, 0x00CFC2, 0, 0x0D);
}

/* Planes 2-3 at y, the BG box (or not), a palette and the text window from column 6. */
static void planes_23(v2r_ctx *r, uint16_t y, uint16_t palette, bool with_box)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, y);
    if (with_box) {
        box(r, 20);
    }
    palette_and_text(r, palette, 6, 26);
    show(r, 0xC);
}

static void piece_1(v2r_ctx *r)
{
    planes_23(r, TOP, 0x11, true);
    animations(r, 0x00CFC4, 1, 0x00CFCA, 8, 0x00CFE2, 8, 0x0E);
}

/* 2: the wider picture of planes 0-1, palette $12. */
static void piece_2(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT_WIDE, TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, BOTTOM);
    box(r, 22);
    palette_and_text(r, 0x12, 5, 27);
    show(r, 0x3);
    animations(r, 0x00CFFA, 2, 0x00D004, 0, 0x00D006, 0, 0x0F);
}

static void piece_3(v2r_ctx *r)
{
    planes_23(r, BOTTOM, 0x13, true);
    animations(r, 0x00D008, 1, 0x00D00A, 12, 0x00D022, 0, 0x11);
}

/* 4: part of page 0 cleared, the second set's images 0 and 1, both pages shown. */
static void piece_4(v2r_ctx *r)
{
    visual_clear(r, 0xC00000, 0x17FF);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_decode(r, V_IMAGES_2, 0, 0xCC0000);
    visual_decode(r, V_IMAGES_2, 1, 0xC18000);
    visual_bg_scroll(r, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, BOTTOM);
    palette_and_text(r, 1, 6, 26);
    show(r, 0xF);
    animations(r, 0x00D024, 0, 0x00D026, 0, 0x00D028, 0, 0x0E);
}

/* 5: the third set: its image 0 on page 0, five animation frames. */
static void piece_5(v2r_ctx *r)
{
    static const uint32_t k_at[5] = {0xC00280, 0xC08280, 0xC10280, 0xC28000, 0xC28140};

    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_decode(r, V_IMAGES_3, 0, 0xC00000);
    frames_of(r, V_IMAGES_3, 1, k_at, 5);
    visual_bg_scroll(r, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    palette_and_text(r, 3, 6, 26);
    show(r, 0x3);
    animations(r, 0x00D02A, 1, 0x00D032, 0, 0x00D036, 0, 0x0B);
}

/* 6: the fourth set: its image 0 on page 1, three animation frames. */
static void piece_6(v2r_ctx *r)
{
    static const uint32_t k_at[3] = {0xCC0280, 0xCC8280, 0xCD0280};

    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_decode(r, V_IMAGES_4, 0, 0xCC0000);
    frames_of(r, V_IMAGES_4, 1, k_at, 3);
    visual_bg_scroll(r, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, BOTTOM);
    palette_and_text(r, 3, 6, 26);
    show(r, 0xC);
    animations(r, 0x00D03A, 1, 0x00D042, 0, 0x00D044, 0, 0x0D);
}

/* 7: page 0 again, palette 3. */
static void piece_7(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    palette_and_text(r, 3, 6, 26);
    show(r, 0x3);
    animations(r, 0x00D046, 1, 0x00D04E, 0, 0x00D052, 0, 0x0B);
}

/* 8: the first set's image 0 on page 1, three animation frames, palette $13. */
static void piece_8(v2r_ctx *r)
{
    static const uint32_t k_at[3] = {0xCE8000, 0xCE8140, 0xCE8280};

    visual_decode(r, V_IMAGES_1, 0, 0xCC0000);
    frames_of(r, V_IMAGES_1, 1, k_at, 3);
    planes_23(r, BOTTOM, 0x13, false);
    animations(r, 0x00D008, 1, 0x00D00A, 12, 0x00D022, 0, 0x11);
}

/* The CRTC and sprite timings of a screen mode, as the game writes them. */
static void crtc(v2r_ctx *r, const uint16_t (*writes)[2], unsigned n, const uint16_t sprites[4])
{
    v2r_set_a(r, 0, 0xE80000);
    for (unsigned i = 0; i < n; ++i) {
        v2r_wr16(r, 0xE80000u + writes[i][0], writes[i][1]);
    }
    for (unsigned i = 0; i < 4; ++i) {
        v2r_wr16(r, 0xEB080Au + 2u * i, sprites[i]);
    }
}

/* Mix steps with the scroll of planes 2-3 moved a line up each 3 frames, D7 up by 2. */
static void fade_scrolling(v2r_ctx *r, uint16_t until)
{
    do {
        visual_fade_mix(r, P);
        frames(r, 3);
        visual_scroll(r, VISUAL_PLANES_23, LEFT, v2r_rd16(r, V_SCROLL_Y));
        visual_fade_show(r, P);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 2u));
        v2r_wr16(r, V_SCROLL_Y, (uint16_t)(v2r_rd16(r, V_SCROLL_Y) - 1u));
    } while (v2r_rd16(r, V_SCROLL_Y) != until);
}

/*
 * 9: the screen faded to black, a 256-dot wide mode (CRTC R20 $110) for the
 * fifth set's picture scrolled from x $FFD0 to $7E, the usual mode back for
 * the sixth set's picture rising on page 1 through three fades, the second
 * set unpacked again and its image flashing (images 2 and 3 eleven times,
 * then 4 to 7, then 1), and a fade to white.
 */
static void piece_9(v2r_ctx *r)
{
    static const uint16_t k_narrow[][2] = {{0x28, 0x110}, {0x02, 4},    {0x04, 6},    {0x06, 0x26},
                                           {0x08, 0x237}, {0x0A, 5},    {0x0C, 0x28}, {0x0E, 0x228},
                                           {0x00, 0x2D},  {0x10, 0x1B}, {0x12, 0x88}};
    static const uint16_t k_narrow_sprites[4] = {0xFF, 0x0A, 0x28, 0x10};
    static const uint16_t k_usual[][2] = {{0x00, 0x5B},  {0x02, 9},    {0x04, 0x11}, {0x06, 0x51},
                                          {0x08, 0x237}, {0x0A, 5},    {0x0C, 0x28}, {0x0E, 0x228},
                                          {0x28, 0x111}, {0x10, 0x1B}, {0x12, 0x88}};
    static const uint16_t k_usual_sprites[4] = {0xFF, 0x15, 0x28, 0x11};

    visual_text_reset(r, P);
    visual_fade_split_shown(r, P);
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0);
    v2r_set_d(r, 2, 0);
    visual_fade_fill_from(r, P);
    v2r_set_d(r, 7, 0x40);
    do {
        visual_fade_mix(r, P);
        visual_frame(r);
        visual_fade_show(r, P);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) - 1u));
    } while ((uint16_t)v2r_d(r, 7) != 0xFFFF);

    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_off(r);
    crtc(r, k_narrow, sizeof k_narrow / sizeof k_narrow[0], k_narrow_sprites);
    visual_decode(r, V_IMAGES_5, 0, 0xC00000);
    visual_scroll(r, VISUAL_PLANES_01, 0xFFD0, TOP);
    visual_bg_scroll(r, 0xFFD0, TOP);
    visual_bg_fill(r, 20, 20, 0x104);
    visual_palette(r, P, 4);
    show(r, 0x3);
    sound(r, 0x23B, 1);
    v2r_wr16(r, V_SCROLL_X, 0xFFD0);
    do {
        frames(r, 1);
        visual_scroll(r, VISUAL_PLANES_01, v2r_rd16(r, V_SCROLL_X), TOP);
        v2r_wr16(r, V_SCROLL_X, (uint16_t)(v2r_rd16(r, V_SCROLL_X) + 1u));
    } while (v2r_rd16(r, V_SCROLL_X) != 0x7F);

    visual_decode(r, V_IMAGES_6, 0, 0xCC0000);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    crtc(r, k_usual, sizeof k_usual / sizeof k_usual[0], k_usual_sprites);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, 0x148);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    split_palettes(r, 5, 6);
    v2r_set_d(r, 7, 0);
    visual_fade_mix(r, P);
    v2r_wr16(r, V_SCROLL_Y, 0x148);
    show(r, 0xC);
    visual_fade_show(r, P);
    sound(r, 0x23E, 1);
    fade_scrolling(r, 0x127);
    split_palettes(r, 6, 7);
    v2r_set_d16(r, 7, 0);
    fade_scrolling(r, 0x107);
    v2r_set_d(r, 0, 7);
    visual_fade_split_palette_from(r, P);
    fade_to_white(r);
    v2r_set_d(r, 7, 0);
    fade_scrolling(r, 0xE7);

    v2r_set_a(r, 1, v2r_rd32(r, V_PACKED));
    v2r_set_a(r, 2, v2r_rd32(r, V_IMAGES_2));
    visual_unpack(r, &k_scene);
    visual_decode(r, V_IMAGES_2, 0, 0xC00000);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_scroll(r, VISUAL_PLANES_01, 0, 0);
    visual_palette(r, P, 8);
    visual_frame(r);
    visual_layers_on(r, 0x3);
    visual_bg_off(r);
    sound(r, 0x23F, 1);
    v2r_set_d(r, 7, 0x0A);
    do {
        frames(r, 7);
        decode_at(r, V_IMAGES_2, 2, 0xC0CAA8);
        frames(r, 7);
        decode_at(r, V_IMAGES_2, 3, 0xC0CAA8);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) - 1u));
    } while ((uint16_t)v2r_d(r, 7) != 0xFFFF);
    v2r_set_d(r, 7, 4);
    do {
        frames(r, 7);
        decode_at(r, V_IMAGES_2, v2r_d(r, 7), 0xC0CAA8);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 1u));
    } while ((uint16_t)v2r_d(r, 7) != 8);
    visual_frame(r);
    visual_palette(r, P, 9);
    sound(r, 0x240, 1);
    frames(r, 7);
    decode_at(r, V_IMAGES_2, 1, 0xC0C800);
    v2r_set_d(r, 0, 9);
    visual_fade_split_palette_from(r, P);
    fade_to_white(r);
    v2r_set_d(r, 7, 0);
    do {
        visual_fade_mix(r, P);
        visual_frame(r);
        visual_fade_show(r, P);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 1u));
    } while ((uint16_t)v2r_d(r, 7) != 0x41);
}

/*
 * 10: the file ACT4_8 as the second set: its image 0 on page 0, sixteen
 * animation frames; the wider picture faded in from palette $A to $B.
 */
static void piece_10(v2r_ctx *r)
{
    static const uint32_t k_at_a[6] = {0xC002D0, 0xC0AAD0, 0xC152D0, 0xC1FAD0, 0xC2A2D0, 0xC34AD0};
    static const uint32_t k_at_b[10] = {0xC402D0, 0xC40334, 0xC40398, 0xC482D0, 0xC48368,
                                        0xC502D0, 0xC5C2D0, 0xC642D0, 0xC6C2D0, 0xC742D0};

    load(r, F_ACT4_8, V_IMAGES_2);
    visual_decode(r, V_IMAGES_2, 0, 0xC00000);
    frames_of(r, V_IMAGES_2, 1, k_at_a, 6);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    frames_of(r, V_IMAGES_2, 7, k_at_b, 10);
    visual_bg_scroll(r, LEFT_WIDE, TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, TOP);
    box(r, 22);
    split_palettes(r, 0x0A, 0x0B);
    v2r_set_d(r, 7, 0);
    fade_step(r);
    visual_text_reset(r, P);
    visual_text_window(r, P, 5, 12, 27, 14);
    sound(r, 0x24B, 2);
    show(r, 0x3);
    do {
        visual_fade_mix(r, P);
        frames(r, 2);
        visual_fade_show(r, P);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 1u));
    } while ((uint16_t)v2r_d(r, 7) != 0x41);
    animations(r, 0x00D056, 1, 0x00D05E, 4, 0x00D064, 0, 0x0B);
}

/* The wider picture of planes 0-1 shown at once, palette $B (11, 12, 16, 17). */
static void wide_now(v2r_ctx *r, uint16_t y, bool with_box)
{
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, y);
    visual_bg_scroll(r, LEFT_WIDE, TOP);
    visual_layers_on(r, 0x3);
    visual_bg_on(r);
    visual_layers_off(r, 0xFFF3);
    if (with_box) {
        box(r, 22);
    }
    palette_and_text(r, 0x0B, 5, 27);
}

static void piece_11(v2r_ctx *r)
{
    wide_now(r, 0x48, true);
    animations(r, 0x00D066, 1, 0x00D06E, 4, 0x00D074, 0, 0x0D);
}

static void piece_12(v2r_ctx *r)
{
    visual_frame(r);
    wide_now(r, TOP, false);
    animations(r, 0x00D056, 1, 0x00D05E, 4, 0x00D064, 0, 0x0B);
}

/* 14: the wider picture of planes 2-3, palette $C. */
static void piece_14(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT_WIDE, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, BOTTOM);
    box(r, 22);
    palette_and_text(r, 0x0C, 5, 27);
    show(r, 0xC);
    animations(r, 0x00D076, 1, 0x00D07E, 4, 0x00D086, 4, 0x0F);
}

/* 13: the file ACT4_9 as the second set: image 0 on page 1, six frames; then as 14. */
static void piece_13(v2r_ctx *r)
{
    static const uint32_t k_at[6] = {0xCD02D0, 0xCE02D0, 0xCF02D0, 0xCED000, 0xCED0F0, 0xCED1E0};

    load(r, F_ACT4_9, V_IMAGES_2);
    visual_decode(r, V_IMAGES_2, 0, 0xCC0000);
    frames_of(r, V_IMAGES_2, 1, k_at, 6);
    piece_14(r);
}

/* 15: the first set's image 0 on page 1, five animation frames, palette $13. */
static void piece_15(v2r_ctx *r)
{
    static const uint32_t k_at[5] = {0xCE8000, 0xCE8140, 0xCE8280, 0xCCF280, 0xCDBA80};

    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, BOTTOM);
    box(r, 20);
    palette_and_text(r, 0x13, 6, 26);
    visual_decode(r, V_IMAGES_1, 0, 0xCC0000);
    frames_of(r, V_IMAGES_1, 1, k_at, 5);
    show(r, 0xC);
    animations(r, 0x00D08E, 1, 0x00D094, 12, 0x00D0AC, 0, 0x0E);
}

static void piece_16(v2r_ctx *r)
{
    visual_frame(r);
    wide_now(r, TOP, false);
    animations(r, 0x00D0AE, 1, 0x00D0B2, 6, 0x00D0BC, 0, 0x0B);
}

static void piece_17(v2r_ctx *r)
{
    visual_frame(r);
    wide_now(r, TOP, false);
    animations(r, 0x00D0C2, 1, 0x00D0C8, 6, 0x00D0CE, 6, 0x0B);
}

/*
 * 18: the file ACT4_10 as the first set, its images 0-3 drawn at fixed
 * places on both pages; the planes cycled by a frame interrupt while planes
 * 2-3 rise from y $148 to $E8 at speeds read from a table (lines a step,
 * steps), then the interrupt taken away.
 */
static void piece_18(v2r_ctx *r)
{
    static const uint32_t k_at[4] = {0xCC0000, 0xC00000, 0xC28000, 0xC50000};
    uint32_t speeds = 0x00DFB2;

    load(r, F_ACT4_10, V_IMAGES_1);
    for (unsigned i = 0; i < 4; ++i) {
        decode_at(r, V_IMAGES_1, i, k_at[i]);
    }
    visual_clear(r, 0xC77C00, 0x27);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, 0x148);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 0x0D);
    show(r, 0xF);
    v2r_wr16(r, V_SCROLL_Y, 0xFFE8);
    visual_vdisp(r, H_CYCLE_BOTH, 8);
    sound(r, 0x246, 2);
    v2r_set_a(r, 1, speeds);
    v2r_set_d(r, 2, 0);
    v2r_set_d(r, 3, 0);
    v2r_wr16(r, V_SCROLL_Y_23, 0x148);
    do {
        frames(r, 2);
        visual_scroll(r, VISUAL_PLANES_23, LEFT, v2r_rd16(r, V_SCROLL_Y_23));
        v2r_set_d16(r, 2, (uint16_t)(v2r_d(r, 2) - 1u));
        if ((int16_t)v2r_d(r, 2) < 0) {
            v2r_set_d16(r, 3, v2r_rd16(r, speeds));
            v2r_set_d16(r, 2, v2r_rd16(r, speeds + 2));
            speeds += 4;
            v2r_set_a(r, 1, speeds);
        }
        v2r_wr16(r, V_SCROLL_Y_23, (uint16_t)(v2r_rd16(r, V_SCROLL_Y_23) - (uint16_t)v2r_d(r, 3)));
    } while (v2r_rd16(r, V_SCROLL_Y_23) > 0xE8);
    visual_vdisp(r, 0, 0);
}

/*
 * 19: parts of page 1 cleared, the picture faded to white, the file
 * ACT4_11 as the first set (images 0-3 at their places), the frame interrupt
 * taken away; page 1 shown, palette $E, sound $248.
 */
static void piece_19(v2r_ctx *r)
{
    uint32_t line = 0xC80280;
    uint32_t at = 0xC74000;
    uint16_t count = (uint16_t)v2r_d(r, 1);

    /*
     * The game's first clearing loop counts with D1 (DBRA D1), not with the
     * $BFF it puts in D0: it clears (D1.w + 1) x 16 bytes, D1 being what the
     * script left in it.
     */
    v2r_set_d16(r, 0, 0x0BFF);
    do {
        for (unsigned k = 0; k < 4; ++k, at += 4) {
            v2r_wr32(r, at, 0);
        }
    } while (count-- != 0);
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_a(r, 0, at);
    visual_clear(r, 0xCA8000, 0x11FF);
    at = line;
    for (unsigned y = 0; y < 0xA0; ++y, line += VISUAL_LINE) {
        at = line;
        for (unsigned i = 0; i < 0x18 * 16; i += 4, at += 4) {
            v2r_wr32(r, at, 0);
        }
    }
    v2r_set_a(r, 0, line);
    v2r_set_a(r, 1, at);
    v2r_set_d(r, 1, 0xFFFF);
    v2r_set_d16(r, 0, 0xFFFF);
    visual_frame(r);
    visual_layers_off(r, 0xFFFC);
    visual_layers_on(r, 0xC);
    visual_bg_on(r);
    v2r_set_d(r, 0, 0x11);
    visual_fade_split_palette_from(r, P);
    fade_to_white(r);
    v2r_set_d(r, 7, 0);
    do {
        visual_fade_mix(r, P);
        visual_frame(r);
        visual_fade_show(r, P);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 2u));
    } while ((uint16_t)v2r_d(r, 7) != 0x42);
    load(r, F_ACT4_11, V_IMAGES_1);
    visual_decode(r, V_IMAGES_1, 0, 0xCC0000);
    visual_decode(r, V_IMAGES_1, 1, 0xC00000);
    visual_decode(r, V_IMAGES_1, 2, 0xC28000);
    visual_decode(r, V_IMAGES_1, 3, 0xC50000);
    visual_vdisp(r, 0, 0);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, BOTTOM);
    box(r, 20);
    palette_and_text(r, 0x0E, 6, 26);
    show(r, 0xC);
    sound(r, 0x248, 1);
    frames(r, 9);
    animations(r, 0x00D0D4, 0, 0x00D0D6, 0, 0x00D0D8, 0, 0x0F);
}

/* 20: the files ACT4_12 and ACT4_13, three animation frames each (the table started again). */
static void piece_20(v2r_ctx *r)
{
    static const uint32_t k_at_a[3] = {0xC80280, 0xC88280, 0xC90280};
    static const uint32_t k_at_b[3] = {0xCC0280, 0xCC8280, 0xCD0280};

    load(r, F_ACT4_12, V_IMAGES_1);
    visual_frames_table(r, &k_scene);
    visual_decode(r, V_IMAGES_1, 0, 0xC80000);
    frames_of(r, V_IMAGES_1, 1, k_at_a, 3);
    load(r, F_ACT4_13, V_IMAGES_1);
    visual_decode(r, V_IMAGES_1, 0, 0xCC0000);
    frames_of(r, V_IMAGES_1, 1, k_at_b, 3);
    visual_vdisp(r, 0, 0);
    sound(r, 0x27F, 8);
}

/* 21, 22: planes 2-3, palette $F. */
static void planes_23_first(v2r_ctx *r, uint16_t y)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, y);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    palette_and_text(r, 0x0F, 6, 26);
    show(r, 0xC);
}

static void piece_21(v2r_ctx *r)
{
    planes_23_first(r, TOP);
    animations(r, 0x00D0DA, 1, 0x00D0E2, 0, 0x00D0E4, 0, 0x0D);
}

static void piece_22(v2r_ctx *r)
{
    planes_23_first(r, BOTTOM);
    animations(r, 0x00D0E6, 1, 0x00D0EE, 0, 0x00D0F0, 0, 0x0D);
}

static const visual_piece k_set_pieces[23] = {
    {0x008DEE, piece_0},  {0x008F1E, piece_1},  {0x00904E, piece_2},  {0x00917E, piece_3},
    {0x0092AE, piece_4},  {0x009436, piece_5},  {0x009608, piece_6},  {0x00979E, piece_7},
    {0x0098C4, piece_8},  {0x009A5A, piece_9},  {0x00A09E, piece_10}, {0x00A438, piece_11},
    {0x00A540, piece_12}, {0x00A652, piece_13}, {0x00A73A, piece_14}, {0x00A86A, piece_15},
    {0x00AA46, piece_16}, {0x00AB58, piece_17}, {0x00AC6A, piece_18}, {0x00AEA8, piece_19},
    {0x00B158, piece_20}, {0x00B28A, piece_21}, {0x00B3BA, piece_22},
};

/* ---------------------------------------------------------------------------------------------
 * The script
 */

/* '*': the effect of the next byte, from the game's table; false when the game finished the
 * step (an effect not known). */
static bool run_effect(v2r_ctx *r)
{
    const uint8_t number = visual_script_byte(r);
    const uint32_t entry = v2r_rd32(r, T_EFFECTS + 4u * number);

    v2r_set_d(r, 0, number);
    v2r_set_d16(r, 0, (uint16_t)(number << 2));
    v2r_set_a(r, 0, entry);
    for (size_t i = 0; i < sizeof k_effects / sizeof k_effects[0]; ++i) {
        if (k_effects[i].entry == entry) {
            k_effects[i].run(r);
            return true;
        }
    }
    v2r_call(r, entry);
    return false;
}

/*
 * A step of the script (A5): commands until a character is written (D0 = 0)
 * or the scene ends (D0 = -1). D7 is left with the frames to wait before the
 * next step. Besides the letters of all players: Y sound $27F, Z the palette
 * of 'z' shown now and its delayed palette started, V the sound effect of
 * 'v', z (3 bytes) the delay and the two palettes, v (a byte) the effect.
 */
static void step(v2r_ctx *r)
{
    v2r_set_d(r, 7, 0);
    for (;;) {
        const uint8_t letter = visual_next_byte(r);

        switch (letter) {
        case '@': {
            const uint8_t number = visual_script_byte(r);

            visual_set_piece(r, &k_scene, number);
            continue;
        }
        case 'Y':
            sound(r, 0x27F, 8);
            continue;
        case 'Z':
            visual_frame(r);
            v2r_set_d16(r, 0, v2r_rd16(r, V_PALETTE_NOW));
            visual_palette_set(r, P);
            v2r_wr16(r, V_PALETTE_WAIT, v2r_rd16(r, V_PALETTE_DELAY));
            v2r_wr16(r, V_PALETTE_ON, 0xFFFF);
            continue;
        case 'V':
            v2r_set_d16(r, 0, v2r_rd16(r, V_EFFECT));
            v2r_set_d16(r, 0, (uint16_t)(v2r_d(r, 0) + 0x200u));
            v2r_set_d(r, 1, 2);
            v2r_trap(r, 0);
            continue;
        case 'z':
            v2r_set_d(r, 0, 0);
            v2r_set_d8(r, 0, visual_script_byte(r));
            v2r_wr16(r, V_PALETTE_DELAY, (uint16_t)v2r_d(r, 0));
            v2r_set_d8(r, 0, visual_script_byte(r));
            v2r_wr16(r, V_PALETTE_LATER, (uint16_t)v2r_d(r, 0));
            v2r_set_d8(r, 0, visual_script_byte(r));
            v2r_wr16(r, V_PALETTE_NOW, (uint16_t)v2r_d(r, 0));
            continue;
        case 'v':
            v2r_set_d(r, 0, visual_script_byte(r));
            v2r_wr16(r, V_EFFECT, (uint16_t)v2r_d(r, 0));
            continue;
        case '!':
            v2r_set_d(r, 0, 0xFFFFFFFFu);
            return;
        case '*':
            if (!run_effect(r)) {
                return;
            }
            continue;
        default:
            if (visual_common_letter(r, &k_scene, letter)) {
                continue;
            }
            if (!visual_write_character(r, &k_scene, letter)) {
                v2r_set_d(r, 0, 0xFFFFFFFFu);
            }
            return;
        }
    }
}

/* ---------------------------------------------------------------------------------------------
 * The main program
 */

/* A file read packed into the read buffer and unpacked at `to`, kept as the set `set`. */
static void unpack_file(v2r_ctx *r, uint32_t name, uint32_t set, uint32_t to)
{
    v2r_set_a(r, 0, name);
    v2r_set_a(r, 1, v2r_rd32(r, V_PACKED));
    v2r_set_a(r, 2, to);
    v2r_wr32(r, set, to);
    v2r_call(r, LOAD_FILE);
    visual_unpack(r, &k_scene);
}

/* Likewise, A2 then moved past the unpacked file: where the next one goes. */
static uint32_t unpack_file_before(v2r_ctx *r, uint32_t name, uint32_t set, uint32_t to)
{
    unpack_file(r, name, set, to);
    v2r_set_a(r, 2, v2r_a(r, 2) + v2r_d(r, 0));
    return v2r_a(r, 2);
}

/*
 * The overlay's start ($8000): the scene prepared, then played (visual.h).
 * The palettes unpacked from ACT4_PAL; ACT4_1, ACT1_2, ACT1_3 and ACT2_2
 * unpacked in text VRAM in turn, each drawn: its first image at its place in
 * the pages, the next as animation frames out of sight; ACT4_2 to ACT4_6
 * unpacked after ACT2_2, one after the other (the sets 2 to 6); ACT4_7 read
 * into the buffer, kept packed.
 */
static void program(v2r_ctx *r)
{
    static const uint32_t k_frames_1[2] = {0xC00280, 0xC04280};
    static const uint32_t k_frames_2[10] = {0xCAA000, 0xCAA0CC, 0xCAA198, 0xC80280, 0xC8C280,
                                            0xC98280, 0xC802F0, 0xC942F0, 0xCA82F0, 0xCBC2F0};
    static const uint32_t k_frames_3[3] = {0xC6A800, 0xC6A950, 0xC6AAA0};
    static const uint32_t k_frames_4[5] = {0xCE8000, 0xCE8140, 0xCE8280, 0xCCF280, 0xCDBA80};
    uint32_t next;

    visual_language_begin(r, 4);
    v2r_wr32(r, V_PACKED, v2r_a(r, 0));
    v2r_wr16(r, READER_DRIVE, 0);
    v2r_call(r, OPEN);
    v2r_call(r, LZSS_FILL);
    v2r_call(r, BEGINS);
    visual_text_reset(r, P);
    v2r_set_a(r, 0, F_ACT4_PAL);
    v2r_set_a(r, 1, VISUAL_TEXT_VRAM);
    v2r_call(r, LOAD_FILE);
    v2r_set_a(r, 2, P->palettes);
    visual_unpack(r, &k_scene);
    unpack_file(r, F_ACT4_1, V_IMAGES_1, VISUAL_TEXT_VRAM);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_off(r);
    visual_clear_graphics(r);
    visual_decode(r, V_IMAGES_1, 0, 0xC00000);
    visual_frames_table(r, &k_scene);
    frames_of(r, V_IMAGES_1, 1, k_frames_1, 2);
    unpack_file(r, F_ACT1_2, V_IMAGES_1, VISUAL_TEXT_VRAM);
    visual_decode(r, V_IMAGES_1, 0, 0xC80000);
    frames_of(r, V_IMAGES_1, 1, k_frames_2, 10);
    unpack_file(r, F_ACT1_3, V_IMAGES_1, VISUAL_TEXT_VRAM);
    visual_decode(r, V_IMAGES_1, 0, 0xC40000);
    frames_of(r, V_IMAGES_1, 1, k_frames_3, 3);
    next = unpack_file_before(r, F_ACT2_2, V_IMAGES_1, VISUAL_TEXT_VRAM);
    visual_decode(r, V_IMAGES_1, 0, 0xCC0000);
    frames_of(r, V_IMAGES_1, 1, k_frames_4, 5);
    next = unpack_file_before(r, F_ACT4_2, V_IMAGES_2, next);
    next = unpack_file_before(r, F_ACT4_3, V_IMAGES_3, next);
    next = unpack_file_before(r, F_ACT4_4, V_IMAGES_4, next);
    next = unpack_file_before(r, F_ACT4_5, V_IMAGES_5, next);
    unpack_file(r, F_ACT4_6, V_IMAGES_6, next);
    v2r_set_a(r, 0, F_ACT4_7);
    v2r_set_a(r, 1, v2r_rd32(r, V_PACKED));
    v2r_call(r, LOAD_FILE);
    visual_play(r, &k_program);
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

enum { STEP_BUDGET = 100000000 }; /* a step may draw many pictures */

#define ROUTINE(entry, run) {"ACT4", entry, run, "act4_" #run, NULL, 0, false, 0, false, false}
#define BIG(entry, run)                                                                            \
    {"ACT4", entry, run, "act4_" #run, NULL, 0, false, STEP_BUDGET, false, false}
#define HANDLER(entry, run) {"ACT4", entry, run, "act4_" #run, NULL, 0, false, 0, true, false}

/*
 * The set pieces that start with a wait for the frame branch back to their
 * first instruction: they cannot be attached, and are compared within the
 * steps that run them. Set piece 9 sets a screen mode (CRTC R20): it is never
 * compared, nor the step that runs it. Neither is the main program (attached
 * with the usual budget, counted as skipped).
 */
const v2r_routine v2_visual_act4_table[] = {
    ROUTINE(0x008000, program),
    BIG(0x008A4C, step),     BIG(0x0092AE, piece_4),          BIG(0x0098C4, piece_8),
    BIG(0x009A5A, piece_9),  BIG(0x00A09E, piece_10),         ROUTINE(0x00A438, piece_11),
    BIG(0x00A652, piece_13), BIG(0x00AC6A, piece_18),         BIG(0x00AEA8, piece_19),
    BIG(0x00B158, piece_20), HANDLER(H_SCROLL_UP, scroll_up), HANDLER(H_SCROLL_DOWN, scroll_down),
    HANDLER(H_SHAKE, shake), HANDLER(H_CYCLE, cycle),         HANDLER(H_CYCLE_BOTH, cycle_both),
};

const size_t v2_visual_act4_table_count =
    sizeof v2_visual_act4_table / sizeof v2_visual_act4_table[0];

/* The set pieces that begin with a wait for the frame, compared by probes only. */
const v2r_routine v2_visual_act4_probes[] = {
    BIG(0x008DEE, piece_0),  BIG(0x008F1E, piece_1),  BIG(0x00904E, piece_2),
    BIG(0x00917E, piece_3),  BIG(0x009436, piece_5),  BIG(0x009608, piece_6),
    BIG(0x00979E, piece_7),  BIG(0x00A540, piece_12), BIG(0x00A73A, piece_14),
    BIG(0x00A86A, piece_15), BIG(0x00AA46, piece_16), BIG(0x00AB58, piece_17),
    BIG(0x00B28A, piece_21), BIG(0x00B3BA, piece_22),
};

const size_t v2_visual_act4_probes_count =
    sizeof v2_visual_act4_probes / sizeof v2_visual_act4_probes[0];
