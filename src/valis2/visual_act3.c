/*
 * The visual scene of act 3 (overlay ACT3, visual.h): its main program, its
 * script steps, its effects ('*'), its set pieces ('@') and its frame
 * interrupts.
 *
 * Its pictures come in sets, unpacked in text VRAM: the one in use and a
 * second one (both pointers kept in memory); several set pieces load
 * another file over them. The flip-books draw each image into the hidden
 * half of graphic page 0 (lines 0-255 or 256-511), wait, then scroll the page
 * to show it.
 */
#include "valis2/visual.h"

enum {
    V_COUNTER = 0x00D508,     /* word: frames left of a counted wait */
    V_PIECE = 0x00D938,       /* word: the last set piece run */
    V_PIECES_RUN = 0x00D93A,  /* word: set pieces run so far */
    V_FLASH = 0x00D93C,       /* word: which pair of planes the flashing shows; also the
                                 frames between two moves of the second scroll */
    V_SCROLL_X = 0x00D93E,    /* word: x of planes 0-1 moved by a frame interrupt */
    V_SCROLL_Y = 0x00D940,    /* word: y of planes 0-1 moved by a frame interrupt */
    V_SCROLL_Y_23 = 0x00D942, /* word: y of planes 2-3 */
    V_IMAGES = 0x00D970,      /* long: the pictures in use, unpacked */
    V_IMAGES_2 = 0x00D974,    /* long: a second set */
    T_EFFECTS = 0x00C6A2,
    T_SET_PIECES = 0x00C6DA,
    TOP = 0xC00000,    /* graphic page 0, its first 256 lines */
    BOTTOM = 0xC40000, /* its last 256 lines */
    SHOW_TOP = 0xFFE8, /* the y scroll that shows each */
    SHOW_BOTTOM = 0x00E8,
    LEFT = 0xFFA0,      /* the x scroll of most pictures */
    LEFT_WIDE = 0xFFB0, /* that of the wider ones */
    TEXT_VRAM_PLANE_3 = 0xE78000
};

/* The main program's things. */
enum {
    V_BUFFER = 0x00D932,     /* long: the read buffer VAL1 gives (kept, never used) */
    READER_DRIVE = 0x01197C, /* word: the drive of the overlay's file reader (overlays.c) */
    OPEN = 0x00AEB0,         /* the drive's FAT and directory read, the disk asked for until
                                they are */
    LZSS_FILL = 0x00B270,    /* the LZSS decoder's window made (lzss.c) */
    BEGINS = 0x00801E,       /* what every overlay begins with: vectors, screen (overlays.c) */
    LOAD_FILE = 0x00AEF4,    /* the file named at A0 read to A1, the disk asked for until it is */
    STEP = 0x008932,
    SCRIPT = 0x00C7DE
};

/* File names (11 bytes, 8.3 without the dot). */
enum {
    F_ACT3_PAL = 0x00C628,
    F_ACT3_1 = 0x00C633,
    F_ACT3_2 = 0x00C63E,
    F_ACT3_3 = 0x00C649,
    F_ACT3_4 = 0x00C654,
    F_ACT3_5 = 0x00C65F,
    F_ACT3_6 = 0x00C66A,
    F_ACT3_7 = 0x00C675,
    F_ACT3_8 = 0x00C680,
    F_ACT3_9 = 0x00C68B,
    F_ACT2_1 = 0x00C696
};

static const visual_piece k_set_pieces[18];

static const visual_scene k_scene = {
    .player = &v2_visual_act3,
    .counter = V_COUNTER,
    .frames = 0x00D532,
    .delay = 0x00D936,
    .character = 0x00D944,
    .voice = 0x00D946,
    .speaking = 0x00D94A,
    .running = 0x00D94C,
    .wait = 0x00D952,
    .period = 0x00D958,
    .index = 0x00D95E,
    .list = 0x00D964,
    .set_pieces = T_SET_PIECES,
    .effects = T_EFFECTS,
    .set_piece_code = k_set_pieces,
    .set_piece_count = sizeof k_set_pieces / sizeof k_set_pieces[0],
    .load_file = LOAD_FILE,
    .packed = &v2_lzss_act3,
};

static const visual_program k_program = {
    .scene = &k_scene,
    .step = STEP,
    .read_input = 0x00AE16,
    .palette_set = 0x00C0D4,
    .script = SCRIPT,
    .act = 3,
};

static const visual_player *const P = &v2_visual_act3;

static void frames(v2r_ctx *r, uint16_t count)
{
    visual_frames(r, V_COUNTER, count);
}

/* A flip-book page: an image drawn in a half of page 0, a wait, that half shown. */
static void flip(v2r_ctx *r, uint32_t set, uint16_t image, bool bottom, uint16_t wait)
{
    visual_decode(r, set, image, bottom ? BOTTOM : TOP);
    frames(r, wait);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, bottom ? SHOW_BOTTOM : SHOW_TOP);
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

/* The text box of a set piece: the BG box, a palette, the text window. */
static void text_box(v2r_ctx *r, uint16_t box_width, uint16_t palette, uint16_t left,
                     uint16_t width)
{
    visual_bg_fill(r, box_width, 10, 0x101);
    visual_palette(r, P, palette);
    text_window(r, left, width);
}

static void animations(v2r_ctx *r, uint32_t a, uint16_t pa, uint32_t b, uint16_t pb, uint32_t c,
                       uint16_t pc, uint16_t voice)
{
    const uint32_t lists[3] = {a, b, c};
    const uint16_t periods[3] = {pa, pb, pc};

    visual_animations(r, &k_scene, lists, periods, voice);
}

/* The status register's mask raised to 7 around a change of the frame interrupt. */
static uint16_t mask_interrupts(v2r_ctx *r)
{
    const uint16_t sr = v2r_sr(r);

    v2r_set_sr(r, (uint16_t)(sr | 0x0700));
    return sr;
}

/* ---------------------------------------------------------------------------------------------
 * Frame interrupts (IOCS _VDISPST)
 */

static void scroll_down(v2r_ctx *r, uint16_t end)
{
    if (v2r_rd16(r, V_SCROLL_Y) != end) {
        v2r_wr16(r, V_SCROLL_Y, (uint16_t)(v2r_rd16(r, V_SCROLL_Y) + 1u));
    }
    visual_scroll(r, VISUAL_PLANES_01, LEFT, v2r_rd16(r, V_SCROLL_Y));
}

/* Planes 0-1 scrolled down to y $48, a line a frame. */
static void scroll_down_48(v2r_ctx *r)
{
    scroll_down(r, 0x48);
}

/* Likewise down to y $100. */
static void scroll_down_100(v2r_ctx *r)
{
    scroll_down(r, 0x100);
}

/* Planes 0-1 scrolled to the right up to x $FFA0, 4 points a frame. */
static void scroll_right(v2r_ctx *r)
{
    if (v2r_rd16(r, V_SCROLL_X) != 0xFFA0) {
        v2r_wr16(r, V_SCROLL_X, (uint16_t)(v2r_rd16(r, V_SCROLL_X) + 4u));
    }
    visual_scroll(r, VISUAL_PLANES_01, v2r_rd16(r, V_SCROLL_X), SHOW_BOTTOM);
}

/* The two pairs of planes shown in turn, one each interrupt. */
static void flash_planes(v2r_ctx *r)
{
    v2r_wr16(r, V_FLASH, (uint16_t)((v2r_rd16(r, V_FLASH) + 1u) & 1u));
    if (v2r_rd16(r, V_FLASH) != 0) {
        visual_layers_on(r, 0x3);
        visual_layers_off(r, 0xFFF3);
    } else {
        visual_layers_off(r, 0xFFFC);
        visual_layers_on(r, 0xC);
    }
}

/*
 * Planes 0-1 scrolled up to y $88, a line a frame; planes 2-3 up to y $FFE8,
 * a line every other frame.
 */
static void scroll_up(v2r_ctx *r)
{
    if (v2r_rd16(r, V_SCROLL_Y) != 0x88) {
        v2r_wr16(r, V_SCROLL_Y, (uint16_t)(v2r_rd16(r, V_SCROLL_Y) - 1u));
    }
    if (v2r_rd16(r, V_SCROLL_Y_23) != 0xFFE8) {
        v2r_wr16(r, V_FLASH, (uint16_t)(v2r_rd16(r, V_FLASH) - 1u));
        if ((int16_t)v2r_rd16(r, V_FLASH) < 0) {
            v2r_wr16(r, V_FLASH, 1);
        } else {
            v2r_wr16(r, V_SCROLL_Y_23, (uint16_t)(v2r_rd16(r, V_SCROLL_Y_23) - 1u));
        }
    }
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, v2r_rd16(r, V_SCROLL_Y));
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, v2r_rd16(r, V_SCROLL_Y_23));
}

enum {
    H_SCROLL_DOWN_48 = 0x00AC7C,
    H_SCROLL_DOWN_100 = 0x00ACB2,
    H_SCROLL_RIGHT = 0x00ACE8,
    H_FLASH = 0x00AD1E,
    H_SCROLL_UP = 0x00AD52
};

/* ---------------------------------------------------------------------------------------------
 * Effects ('*'): false when trigger A leaves the scene
 */

static bool frame_interrupt_off(v2r_ctx *r)
{
    const uint16_t sr = mask_interrupts(r);

    visual_vdisp(r, 0, 0);
    v2r_set_sr(r, sr);
    return true;
}

/* 0: the picture scrolled down from y $FFE8 to $48. */
static bool start_scroll_down_48(v2r_ctx *r)
{
    const uint16_t sr = mask_interrupts(r);

    visual_vdisp(r, 0, 0);
    v2r_wr16(r, V_SCROLL_Y, 0xFFE8);
    visual_vdisp(r, H_SCROLL_DOWN_48, 3);
    v2r_set_sr(r, sr);
    return true;
}

/* 2: from y $88 to $100. */
static bool start_scroll_down_100(v2r_ctx *r)
{
    const uint16_t sr = mask_interrupts(r);

    v2r_wr16(r, V_SCROLL_Y, 0x88);
    visual_vdisp(r, H_SCROLL_DOWN_100, 3);
    v2r_set_sr(r, sr);
    return true;
}

/* Waits for a frame interrupt to bring a scroll to its end, the inputs read meanwhile. */
static bool wait_scroll(v2r_ctx *r, uint32_t scroll, uint16_t end)
{
    for (;;) {
        visual_read_input(r);
        if ((int32_t)v2r_d(r, 0) < 0) {
            return false;
        }
        if (v2r_rd16(r, scroll) == end) {
            return true;
        }
        v2r_wait_for_interrupt(r);
    }
}

/* 3: the end of the scroll down to $100 waited for, the interrupt taken away, 59 frames. */
static bool end_scroll_down_100(v2r_ctx *r)
{
    if (!wait_scroll(r, V_SCROLL_Y, 0x100)) {
        return false;
    }
    frame_interrupt_off(r);
    frames(r, 0x3B);
    return true;
}

/* 4: the picture scrolled to the right from x $FEE0 to $FFA0. */
static bool start_scroll_right(v2r_ctx *r)
{
    const uint16_t sr = mask_interrupts(r);

    v2r_wr16(r, V_SCROLL_X, 0xFEE0);
    visual_vdisp(r, H_SCROLL_RIGHT, 2);
    v2r_set_sr(r, sr);
    return true;
}

/* 5: the end of that scroll waited for, the interrupt taken away. */
static bool end_scroll_right(v2r_ctx *r)
{
    if (!wait_scroll(r, V_SCROLL_X, 0xFFA0)) {
        return false;
    }
    return frame_interrupt_off(r);
}

/* 6: a flip-book of the images 2 to 6, then the text window back. */
static bool flip_book(v2r_ctx *r)
{
    visual_decode(r, V_IMAGES, 2, TOP);
    frames(r, 15);
    visual_layers_off(r, 0xFFF3);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, SHOW_TOP);
    flip(r, V_IMAGES, 3, true, 15);
    flip(r, V_IMAGES, 4, false, 15);
    visual_decode(r, V_IMAGES, 4, BOTTOM);
    flip(r, V_IMAGES, 5, true, 3);
    flip(r, V_IMAGES, 6, false, 15);
    frames(r, 0x3B);
    text_window(r, 6, 26);
    return true;
}

/* The flip-book of the second set's images 0 to 4, with sound $23A, page 0 shown. */
static void flip_book_2(v2r_ctx *r)
{
    visual_decode(r, V_IMAGES_2, 0, BOTTOM);
    frames(r, 15);
    visual_layers_on(r, 0x3);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, SHOW_BOTTOM);
    sound(r, 0x23A, 1);
    flip(r, V_IMAGES_2, 1, false, 15);
    flip(r, V_IMAGES_2, 2, true, 15);
    flip(r, V_IMAGES_2, 3, false, 15);
    flip(r, V_IMAGES_2, 4, true, 15);
}

/* 7: page 0 cleared, palette 10, the second flip-book, 59 frames. */
static bool flip_book_2_cleared(v2r_ctx *r)
{
    uint32_t top = TOP;
    uint32_t bottom = BOTTOM;

    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    for (unsigned i = 0; i < 0x2800; ++i) {
        for (unsigned k = 0; k < 4; ++k, top += 4) {
            v2r_wr32(r, top, 0);
        }
        for (unsigned k = 0; k < 4; ++k, bottom += 4) {
            v2r_wr32(r, bottom, 0);
        }
    }
    v2r_set_a(r, 0, top);
    v2r_set_a(r, 1, bottom);
    v2r_set_d16(r, 0, 0xFFFF);
    visual_palette(r, P, 10);
    text_window(r, 6, 26);
    flip_book_2(r);
    frames(r, 0x3B);
    return true;
}

/* 8: palette 10, the second flip-book. */
static bool flip_book_2_again(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_palette(r, P, 10);
    text_window(r, 6, 26);
    flip_book_2(r);
    return true;
}

/* 9: the two pairs of planes flashing, every other frame. */
static bool start_flash(v2r_ctx *r)
{
    const uint16_t sr = mask_interrupts(r);

    v2r_wr16(r, V_FLASH, 0);
    visual_vdisp(r, H_FLASH, 2);
    v2r_set_sr(r, sr);
    return true;
}

/* 11: the pictures scrolled up, planes 0-1 from y $148, planes 2-3 from $48. */
static bool start_scroll_up(v2r_ctx *r)
{
    const uint16_t sr = mask_interrupts(r);

    v2r_wr16(r, V_SCROLL_Y, 0x148);
    v2r_wr16(r, V_SCROLL_Y_23, 0x48);
    v2r_wr16(r, V_FLASH, 0);
    visual_vdisp(r, H_SCROLL_UP, 6);
    v2r_set_sr(r, sr);
    return true;
}

/* 13: a quick flip-book of the images 1 to 5. */
static bool quick_flip_book(v2r_ctx *r)
{
    flip(r, V_IMAGES, 1, true, 3);
    flip(r, V_IMAGES, 2, false, 3);
    flip(r, V_IMAGES, 3, true, 3);
    flip(r, V_IMAGES, 4, false, 2);
    flip(r, V_IMAGES, 5, true, 2);
    return true;
}

typedef struct effect {
    uint32_t entry;
    bool (*run)(v2r_ctx *r);
} effect;

static const effect k_effects[] = {
    {0x008D62, start_scroll_down_48},
    {0x008D88, frame_interrupt_off},
    {0x008D9A, start_scroll_down_100},
    {0x008DBA, end_scroll_down_100},
    {0x008E06, start_scroll_right},
    {0x008E26, end_scroll_right},
    {0x008E4E, flip_book},
    {0x009072, flip_book_2_cleared},
    {0x0092D0, flip_book_2_again},
    {0x0094E6, start_flash},
    {0x009504, frame_interrupt_off},
    {0x009516, start_scroll_up},
    {0x009544, frame_interrupt_off},
    {0x009556, quick_flip_book},
};

/* ---------------------------------------------------------------------------------------------
 * Set pieces ('@')
 */

/* 0: palette 2, planes 0-1 shown. */
static void piece_0(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT, SHOW_TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, SHOW_TOP);
    text_box(r, 20, 2, 6, 26);
    visual_frame(r);
    visual_layers_on(r, 0x3);
    visual_bg_on(r);
    animations(r, 0x00C722, 1, 0x00C72A, 0, 0x00C72C, 0, 0x10);
}

/* The pieces that show planes 2-3 with palette 8 (1, 3, 5: the last without the BG box). */
static void planes_23(v2r_ctx *r, bool box)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT, SHOW_TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, SHOW_TOP);
    if (box) {
        visual_bg_fill(r, 20, 10, 0x101);
    }
    visual_palette(r, P, 8);
    text_window(r, 6, 26);
    visual_frame(r);
    visual_layers_on(r, 0xC);
    visual_bg_on(r);
}

static void piece_1(v2r_ctx *r)
{
    planes_23(r, true);
    animations(r, 0x00C72E, 1, 0x00C736, 5, 0x00C740, 3, 0x0D);
}

/* 2: a band of page 0 cleared, both pages shown, palette 9. */
static void piece_2(v2r_ctx *r)
{
    visual_clear(r, 0xC28000, 0x17FF);
    visual_frame(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, 0x88);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, SHOW_BOTTOM);
    visual_layers_off(r, 0xFFF0);
    visual_bg_off(r);
    visual_palette(r, P, 9);
    text_window(r, 6, 26);
    visual_frame(r);
    visual_layers_on(r, 0xF);
    visual_bg_on(r);
    animations(r, 0x00C74A, 0, 0x00C74C, 0, 0x00C74E, 0, 0x10);
}

static void piece_3(v2r_ctx *r)
{
    planes_23(r, true);
    animations(r, 0x00C750, 1, 0x00C758, 2, 0x00C75E, 0, 0x0D);
}

/* 4: images 0 and 1 drawn on the cleared pages, both shown, palette 9. */
static void piece_4(v2r_ctx *r)
{
    visual_frame(r);
    visual_scroll(r, VISUAL_PLANES_01, 0xFEE0, SHOW_BOTTOM);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, SHOW_BOTTOM);
    visual_layers_off(r, 0xFFF0);
    visual_bg_off(r);
    visual_palette(r, P, 9);
    text_window(r, 6, 26);
    visual_clear(r, BOTTOM, 0x27FF);
    visual_decode(r, V_IMAGES, 0, 0xCC0000);
    visual_decode(r, V_IMAGES, 1, BOTTOM);
    visual_frame(r);
    visual_layers_on(r, 0xF);
    visual_bg_on(r);
    animations(r, 0x00C760, 0, 0x00C762, 0, 0x00C764, 0, 0x0D);
}

static void piece_5(v2r_ctx *r)
{
    planes_23(r, false);
    animations(r, 0x00C766, 0, 0x00C768, 7, 0x00C770, 0, 0x0D);
}

/* A file loaded in text VRAM and unpacked after it, as the pictures in use. */
static void load(v2r_ctx *r, uint32_t name, uint32_t base, uint32_t set)
{
    visual_load(r, &k_scene, name, base, set);
    visual_unpack(r, &k_scene);
}

/* 6: the file ACT3_5: image 0 on page 0, image 1 on page 1, the graphics left hidden. */
static void piece_6(v2r_ctx *r)
{
    load(r, F_ACT3_5, VISUAL_TEXT_VRAM, V_IMAGES);
    visual_decode(r, V_IMAGES, 0, TOP);
    visual_clear(r, 0xC28000, 0x27F);
    visual_decode(r, V_IMAGES, 1, 0xCC0000);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, SHOW_TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, SHOW_BOTTOM);
    visual_bg_scroll(r, LEFT, SHOW_TOP);
    text_box(r, 20, 3, 6, 26);
    visual_frame(r);
    visual_bg_on(r);
    animations(r, 0x00C774, 0, 0x00C776, 7, 0x00C778, 0, 0x10);
}

/* 7: the file ACT3_6 loaded. */
static void piece_7(v2r_ctx *r)
{
    load(r, F_ACT3_6, VISUAL_TEXT_VRAM, V_IMAGES);
}

/*
 * 8: images 0 and 1 on cleared pages, images 2 and 3 as animation frames,
 * then the file ACT3_7 read (not unpacked), the frame interrupt taken away;
 * the wider pictures shown, palette 4.
 */
static void piece_8(v2r_ctx *r)
{
    visual_clear(r, BOTTOM, 0x3FFF);
    visual_decode(r, V_IMAGES, 0, 0xC80000);
    visual_decode(r, V_IMAGES, 1, BOTTOM);
    visual_frames_table(r, &k_scene);
    visual_decode_frame(r, V_IMAGES, 2, 0xC802F8);
    visual_decode_frame(r, V_IMAGES, 3, 0xC882F8);
    visual_load(r, &k_scene, F_ACT3_7, VISUAL_TEXT_VRAM, V_IMAGES);
    visual_vdisp(r, 0, 0);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, 0x148);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, 0x48);
    visual_bg_scroll(r, LEFT_WIDE, SHOW_TOP);
    text_box(r, 22, 4, 5, 27);
    visual_frame(r);
    visual_layers_on(r, 0xF);
    visual_bg_on(r);
    animations(r, 0x00C77A, 3, 0x00C780, 0, 0x00C782, 0, 0x10);
}

/* 9: the file read by the last piece unpacked, its image 0 on page 0, palette 6. */
static void piece_9(v2r_ctx *r)
{
    v2r_set_a(r, 1, VISUAL_TEXT_VRAM);
    v2r_set_a(r, 2, v2r_rd32(r, V_IMAGES));
    visual_unpack(r, &k_scene);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT, SHOW_TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, SHOW_TOP);
    text_box(r, 20, 6, 6, 26);
    visual_decode(r, V_IMAGES, 0, TOP);
    visual_frame(r);
    visual_layers_on(r, 0x3);
    visual_bg_on(r);
    animations(r, 0x00C784, 0, 0x00C786, 0, 0x00C788, 0, 0x0D);
}

/* 12: the wider pictures, both pages shown, palette 0. */
static void piece_12(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, SHOW_TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, SHOW_TOP);
    visual_bg_scroll(r, LEFT_WIDE, SHOW_TOP);
    text_box(r, 22, 0, 5, 27);
    visual_frame(r);
    visual_layers_on(r, 0xF);
    visual_bg_on(r);
    animations(r, 0x00C78A, 0, 0x00C78C, 0, 0x00C78E, 0, 0x0F);
}

/* 10: the file ACT3_8, its image 0 on page 0, page 1 cleared; then as 12. */
static void piece_10(v2r_ctx *r)
{
    load(r, F_ACT3_8, VISUAL_TEXT_VRAM, V_IMAGES);
    visual_decode(r, V_IMAGES, 0, TOP);
    visual_clear(r, 0xC80000, 0x27FF);
    piece_12(r);
}

/* Planes 0-1 shown from their second half, palette 6. */
static void lower_half(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, LEFT, SHOW_TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, SHOW_BOTTOM);
    text_box(r, 20, 6, 6, 26);
    visual_frame(r);
    visual_layers_on(r, 0x3);
    visual_bg_on(r);
}

/* 11: the file ACT3_9 in text VRAM plane 3, as the second set: 9 animation frames. */
static void piece_11(v2r_ctx *r)
{
    static const uint32_t k_at[9] = {0xC40280, 0xC48280, 0xC50280, 0xC58280, 0xC60280,
                                     0xC68280, 0xC402D0, 0xC502D0, 0xC602D0};

    load(r, F_ACT3_9, TEXT_VRAM_PLANE_3, V_IMAGES_2);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 9; ++i) {
        visual_decode_frame(r, V_IMAGES_2, i, k_at[i]);
    }
    lower_half(r);
    animations(r, 0x00C790, 2, 0x00C798, 3, 0x00C79C, 0, 0x0D);
}

static void piece_13(v2r_ctx *r)
{
    lower_half(r);
    animations(r, 0x00C79E, 2, 0x00C7A6, 3, 0x00C7AC, 0, 0x0D);
}

static void piece_15(v2r_ctx *r)
{
    animations(r, 0x00C7AE, 1, 0x00C7B6, 0, 0x00C7BA, 0, 0x0B);
}

/* 14: the file ACT2_1: its image 0 on page 1, 15 animation frames; page 1 shown; then 15. */
static void piece_14(v2r_ctx *r)
{
    static const uint32_t k_at[15] = {0xCA8000, 0xCB4000, 0xCC0000, 0xCCC000, 0xCD8000,
                                      0xCA8180, 0xCB4180, 0xCC0180, 0xCCC180, 0xCD8180,
                                      0xCA8300, 0xCB4300, 0xCC0300, 0xCCC300, 0xCD8300};

    load(r, F_ACT2_1, VISUAL_TEXT_VRAM, V_IMAGES);
    visual_decode(r, V_IMAGES, 0, 0xC80000);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 15; ++i) {
        visual_decode_frame(r, V_IMAGES, (uint16_t)(i + 1), k_at[i]);
    }
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_scroll(r, 0, SHOW_TOP);
    visual_scroll(r, VISUAL_PLANES_23, 0, SHOW_TOP);
    text_box(r, 32, 11, 0, 32);
    visual_frame(r);
    visual_layers_on(r, 0xC);
    visual_bg_on(r);
    piece_15(r);
}

static void piece_16(v2r_ctx *r)
{
    animations(r, 0x00C7BE, 1, 0x00C7C6, 0, 0x00C7CA, 0, 0x0D);
}

static void piece_17(v2r_ctx *r)
{
    animations(r, 0x00C7CE, 1, 0x00C7D6, 0, 0x00C7DA, 0, 0x0D);
}

static const visual_piece k_set_pieces[18] = {
    {0x00971C, piece_0},  {0x009840, piece_1},  {0x009964, piece_2},  {0x009A9C, piece_3},
    {0x009BC0, piece_4},  {0x009D24, piece_5},  {0x009E3E, piece_6},  {0x009FE4, piece_7},
    {0x00A00E, piece_8},  {0x00A1FE, piece_9},  {0x00A34A, piece_10}, {0x00A4E2, piece_11},
    {0x00A39E, piece_12}, {0x00A742, piece_13}, {0x00A866, piece_14}, {0x00AB1A, piece_15},
    {0x00AB90, piece_16}, {0x00AC06, piece_17},
};

/* ---------------------------------------------------------------------------------------------
 * The script
 */

/*
 * Z: a lightning flash: sound $239, images 1 to 5 flipped on page 1 between
 * palettes 1 and 0, the layer priorities changed meanwhile.
 */
static void lightning(v2r_ctx *r)
{
    uint16_t priorities;

    sound(r, 0x239, 2);
    visual_decode(r, V_IMAGES, 1, 0xCC0000);
    visual_frame(r);
    priorities = v2r_rd16(r, VISUAL_VC_R1);
    v2r_set_d16(r, 0, priorities);
    v2r_set_d8(r, 0, 0x4E);
    v2r_wr16(r, VISUAL_VC_R1, (uint16_t)v2r_d(r, 0));
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, SHOW_BOTTOM);
    visual_palette(r, P, 1);
    visual_decode(r, V_IMAGES, 2, 0xC80000);
    visual_frame(r);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, SHOW_TOP);
    visual_decode(r, V_IMAGES, 3, 0xCC0000);
    visual_frame(r);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, SHOW_BOTTOM);
    visual_palette(r, P, 0);
    visual_decode(r, V_IMAGES, 4, 0xC80000);
    visual_frame(r);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, SHOW_TOP);
    visual_palette(r, P, 1);
    visual_decode(r, V_IMAGES, 5, 0xCC0000);
    visual_frame(r);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, SHOW_BOTTOM);
    visual_clear(r, 0xC80000, 0x27FF);
    visual_frame(r);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, SHOW_TOP);
    v2r_wr16(r, VISUAL_VC_R1, priorities);
    visual_palette(r, P, 0);
}

/* '*': the effect of the next byte, from the game's table. False when the scene is left. */
static bool run_effect(v2r_ctx *r, bool *finished)
{
    const uint8_t number = visual_script_byte(r);
    const uint32_t entry = v2r_rd32(r, T_EFFECTS + 4u * number);

    v2r_set_d(r, 0, number);
    v2r_set_d16(r, 0, (uint16_t)(number << 2));
    v2r_set_a(r, 0, entry);
    for (size_t i = 0; i < sizeof k_effects / sizeof k_effects[0]; ++i) {
        if (k_effects[i].entry == entry) {
            return k_effects[i].run(r);
        }
    }
    v2r_call(r, entry); /* an effect not known: the rest of the step done by the game */
    *finished = true;
    return true;
}

/*
 * A step of the script (A5): commands until a character is written (D0 = 0)
 * or the scene ends (D0 = -1: the end of the script, or trigger A). D7 is
 * left with the frames to wait before the next step.
 */
static void step(v2r_ctx *r)
{
    v2r_set_d(r, 7, 0);
    for (;;) {
        const uint8_t letter = visual_next_byte(r);
        bool finished = false;

        switch (letter) {
        case '@': {
            const uint8_t number = visual_script_byte(r);

            v2r_wr16(r, V_PIECE, number);
            visual_set_piece(r, &k_scene, number);
            v2r_wr16(r, V_PIECES_RUN, (uint16_t)(v2r_rd16(r, V_PIECES_RUN) + 1u));
            continue;
        }
        case 'Z':
            lightning(r);
            continue;
        case '!':
            v2r_set_d(r, 0, 0xFFFFFFFFu);
            return;
        case '*':
            if (!run_effect(r, &finished)) {
                v2r_set_d(r, 0, 0xFFFFFFFFu);
                return;
            }
            if (finished) {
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

/* The set of pictures in use moved past its first two images: its animation frames follow. */
static void past_two_images(v2r_ctx *r)
{
    uint32_t at = v2r_rd32(r, V_IMAGES);

    for (unsigned i = 0; i < 2; ++i) {
        const uint16_t width = (uint16_t)(v2r_rd8(r, at + 4) << 8 | v2r_rd8(r, at + 5));
        const uint16_t height = (uint16_t)(v2r_rd8(r, at + 6) << 8 | v2r_rd8(r, at + 7));

        v2r_set_d16(r, 1, height);
        v2r_set_d(r, 0, (uint32_t)width * height); /* MULU */
        at += 8u + v2r_d(r, 0);
    }
    v2r_set_a(r, 0, at);
    v2r_wr32(r, V_IMAGES, at);
}

/*
 * The overlay's start ($8000): the scene prepared, then played (visual.h).
 * The palettes unpacked from ACT3_PAL; ACT3_1, ACT3_2 and ACT3_3 unpacked in
 * text VRAM one after the other, each drawn: their first images at their
 * places in the pages, the next as animation frames out of sight; past the
 * two first images of ACT3_3, the pictures the first set pieces use; the
 * box of the text, palette 2; ACT3_4 unpacked as the second set.
 */
static void program(v2r_ctx *r)
{
    static const uint32_t k_frames_1[3] = {0xC00280, 0xC08280, 0xC10280};
    static const uint32_t k_frames_2[13] = {0xC802D0, 0xC902D0, 0xCA02D0, 0xCB02D0, 0xCC02D0,
                                            0xCD02D0, 0xCE02D0, 0xCF02D0, 0xC80280, 0xC88280,
                                            0xC90280, 0xC98280, 0xCA0280};

    visual_language_begin(r, 3);
    v2r_wr32(r, V_BUFFER, v2r_a(r, 0));
    v2r_wr16(r, READER_DRIVE, 0);
    v2r_call(r, OPEN);
    v2r_call(r, LZSS_FILL);
    v2r_call(r, BEGINS);
    visual_text_reset(r, P);
    v2r_set_a(r, 0, F_ACT3_PAL);
    v2r_set_a(r, 1, VISUAL_TEXT_VRAM);
    v2r_call(r, LOAD_FILE);
    v2r_set_a(r, 2, P->palettes);
    visual_unpack(r, &k_scene);
    load(r, F_ACT3_1, VISUAL_TEXT_VRAM, V_IMAGES);
    visual_clear_graphics(r);
    frames(r, 1);
    visual_layers_off(r, 0xFFF0);
    visual_bg_off(r);
    visual_decode(r, V_IMAGES, 0, TOP);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 3; ++i) {
        visual_decode_frame(r, V_IMAGES, (uint16_t)(i + 1), k_frames_1[i]);
    }
    load(r, F_ACT3_2, VISUAL_TEXT_VRAM, V_IMAGES);
    visual_decode(r, V_IMAGES, 0, 0xC80000);
    for (uint16_t i = 0; i < 13; ++i) {
        visual_decode_frame(r, V_IMAGES, (uint16_t)(i + 1), k_frames_2[i]);
    }
    load(r, F_ACT3_3, VISUAL_TEXT_VRAM, V_IMAGES);
    visual_decode(r, V_IMAGES, 0, BOTTOM);
    visual_decode(r, V_IMAGES, 1, 0xCC0000);
    past_two_images(r);
    visual_bg_fill(r, 20, 10, 0x101);
    visual_bg_scroll(r, LEFT, SHOW_TOP);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, SHOW_TOP);
    visual_palette(r, P, 2);
    v2r_set_a(r, 0, F_ACT3_4);
    v2r_set_a(r, 1, TEXT_VRAM_PLANE_3);
    visual_file_size(r, P);
    v2r_set_a(r, 2, VISUAL_TEXT_VRAM);
    v2r_wr32(r, V_IMAGES_2, VISUAL_TEXT_VRAM);
    v2r_call(r, LOAD_FILE);
    visual_unpack(r, &k_scene);
    v2r_wr16(r, V_PIECES_RUN, 0);
    visual_play(r, &k_program);
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

enum { STEP_BUDGET = 100000000 }; /* a step may draw many pictures */

#define ROUTINE(entry, run) {"ACT3", entry, run, "act3_" #run, NULL, 0, false, 0, false, false}
#define BIG(entry, run)                                                                            \
    {"ACT3", entry, run, "act3_" #run, NULL, 0, false, STEP_BUDGET, false, false}
#define HANDLER(entry, run) {"ACT3", entry, run, "act3_" #run, NULL, 0, false, 0, true, false}

/*
 * The set pieces that start with a wait for the frame branch back to their
 * first instruction: they cannot be attached, and are compared within the
 * steps that run them (0, 1, 3, 4, 5, 12, 13). The main program is attached
 * with the usual budget: never comparable (it sets CRTC R20 and lasts the
 * whole scene), it is counted as skipped.
 */
const v2r_routine v2_visual_act3_table[] = {
    ROUTINE(0x008000, program),
    BIG(0x008932, step),
    BIG(0x009964, piece_2),
    BIG(0x009E3E, piece_6),
    BIG(0x009FE4, piece_7),
    BIG(0x00A00E, piece_8),
    BIG(0x00A1FE, piece_9),
    BIG(0x00A34A, piece_10),
    BIG(0x00A4E2, piece_11),
    BIG(0x00A866, piece_14),
    ROUTINE(0x00AB1A, piece_15),
    ROUTINE(0x00AB90, piece_16),
    ROUTINE(0x00AC06, piece_17),
    HANDLER(H_SCROLL_DOWN_48, scroll_down_48),
    HANDLER(H_SCROLL_DOWN_100, scroll_down_100),
    HANDLER(H_SCROLL_RIGHT, scroll_right),
    HANDLER(H_FLASH, flash_planes),
    HANDLER(H_SCROLL_UP, scroll_up),
};

const size_t v2_visual_act3_table_count =
    sizeof v2_visual_act3_table / sizeof v2_visual_act3_table[0];

/* The set pieces that begin with a wait for the frame, compared by probes only. */
const v2r_routine v2_visual_act3_probes[] = {
    BIG(0x00971C, piece_0),  BIG(0x009840, piece_1), BIG(0x009A9C, piece_3),
    BIG(0x009BC0, piece_4),  BIG(0x009D24, piece_5), BIG(0x00A39E, piece_12),
    BIG(0x00A742, piece_13),
};

const size_t v2_visual_act3_probes_count =
    sizeof v2_visual_act3_probes / sizeof v2_visual_act3_probes[0];
