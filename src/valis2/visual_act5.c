/*
 * The visual scene of act 5 (overlay ACT5, visual.h): its main program, its
 * script steps, its effects ('*'), its set pieces ('@'), its frame
 * interrupts and the routines they call.
 *
 * The longest of the three scenes: 61 set pieces and 19 effects. Its
 * picture files are read packed one after the other from the read buffer
 * VAL1 gives it (five pointers keep them), and unpacked in text VRAM when a
 * set piece needs them; a few are read only to be kept for later. Most set
 * pieces put a picture up (a pair of graphic planes scrolled to the part of
 * a page that holds it), the box of the text in BG1, a palette, the text
 * window and the animations; others are flip-books (images drawn into the
 * hidden half of a page, then that half shown), flashes between pictures,
 * fades and a dissolve, a point of each 4x4 cell at a time. Many effects and
 * set pieces hand the scrolls to a frame interrupt (IOCS _VDISPST) and wait
 * for it to bring them to their end. Three set pieces switch the screen
 * between the usual mode and a mode 256 dots wide (CRTC R20).
 *
 * Unlike the other two players, the waits after a character of the dialogue
 * are set by the script ('m' after each character, 'n' more after a
 * punctuation mark), and 'b' and 'c' stop animations B and C.
 */
#include "valis2/visual.h"

enum {
    V_COUNTER = 0x01795C, /* word: frames left of a counted wait */
    V_FILE_1 = 0x017D86,  /* longs: where the packed files are kept: the read buffer VAL1 */
    V_FILE_2 = 0x017E00,  /*   gives, then past each file read after it */
    V_FILE_3 = 0x017E04,
    V_FILE_4 = 0x017E08,
    V_FILE_5 = 0x017E0C,
    V_IMAGES = 0x017DD4,         /* long: the pictures in use, unpacked (always text VRAM) */
    V_PHASE = 0x017D8C,          /* word: the turn of a frame interrupt (which picture, flash) */
    V_STAGE = 0x017D8E,          /* word: a second turn, or the stage of a slide (negative: done) */
    V_SLIDE_X = 0x017D90,        /* word: x of planes 0-1 sliding to the left */
    V_SCROLL = 0x017D92,         /* word: the y (or count) a frame interrupt moves */
    V_SCROLL_2 = 0x017D94,       /* word: a second one */
    V_EFFECT = 0x017D9C,         /* word: the sound effect of 'V' ('v' sets it) */
    V_CHARACTER_WAIT = 0x017D9E, /* word: frames after a character ('m') */
    V_PAUSE_WAIT = 0x017DA0,     /* word: frames more after a punctuation mark ('n') */
    V_SPEED = 0x017DA2,          /* word: lines a frame interrupt scrolls by ('y'), x4 */
    V_PALETTE_DELAY = 0x017DA4,  /* words ('z'): frames to the delayed palette, */
    V_PALETTE_LATER = 0x017DA6,  /*   the palette then shown, */
    V_PALETTE_NOW = 0x017DA8,    /*   the palette shown at once ('Z') */
    V_PALETTE_ON = 0x017DAA,     /* word: $FFFF while a palette waits to be shown */
    V_PALETTE_WAIT = 0x017DBA,   /* word: frames it still waits */
    V_LIST = 0x017DEC,           /* long: the next entry of a frame interrupt's list */
    V_LIST_START = 0x017DF0,     /* long: where the list starts again */
    V_DISSOLVE_FROM = 0x017DF4,  /* longs: the pages a dissolve copies from and to */
    V_DISSOLVE_TO = 0x017DF8,
    T_EFFECTS = 0x0168C8,
    T_SET_PIECES = 0x016914,
    T_DISSOLVE = 0x0178E6, /* words: the 16 offsets of the points of a 4x4 cell, in turn */
    T_FLAPPING = 0x0178B2, /* the lists of two frame interrupts */
    T_SWAYING = 0x0178C6,
    READER_DRIVE = 0x01BE14, /* word: the drive of the overlay's file reader (overlays.c) */
    OPEN = 0x010802,         /* the drive's FAT and directory read, the disk asked for until
                                they are */
    LZSS_FILL = 0x010BC2,    /* the LZSS decoder's window made (lzss.c) */
    BEGINS = 0x00801E,       /* what every overlay begins with: vectors, screen (overlays.c) */
    LOAD_FILE = 0x010846,    /* the file named at A0 read to A1, the disk asked for until it is */
    STEP = 0x008CC8,
    SCRIPT = 0x016C30,
    LEFT = 0xFFA0,      /* the x scroll of most pictures */
    LEFT_WIDE = 0xFFB0, /* that of the wider ones */
    TOP = 0xFFE8,       /* the y scroll that shows the first 256 lines of a page */
    BOTTOM = 0x00E8     /* the last 256 */
};

/* File names (11 bytes, 8.3 without the dot). */
enum {
    F_ACT5_PAL = 0x01671A,
    F_ACT5_1 = 0x016725,
    F_ACT5_2 = 0x016730,
    F_ACT5_3 = 0x01673B,
    F_ACT5_4 = 0x016746,
    F_ACT5_5 = 0x016751,
    F_ACT5_6 = 0x01675C,
    F_ACT5_7 = 0x016767,
    F_ACT5_8 = 0x016772,
    F_ACT5_9 = 0x01677D,
    F_ACT5_10 = 0x016788,
    F_ACT5_11 = 0x016793,
    F_ACT5_12 = 0x01679E,
    F_ACT5_13 = 0x0167A9,
    F_ACT5_14 = 0x0167B4,
    F_ACT5_15 = 0x0167BF,
    F_ACT5_16 = 0x0167CA,
    F_ACT5_17 = 0x0167D5,
    F_ACT5_18 = 0x0167E0,
    F_ACT5_19 = 0x0167EB,
    F_ACT5_20 = 0x0167F6,
    F_ACT5_21 = 0x016801,
    F_ACT5_22 = 0x01680C,
    F_ACT5_23 = 0x016817,
    F_ACT5_24 = 0x016822,
    F_ACT5_25 = 0x01682D,
    F_ACT5_26 = 0x016838,
    F_ACT5_27 = 0x016843,
    F_ACT5_28 = 0x01684E,
    F_ACT5_29 = 0x016859,
    F_ACT5_30 = 0x016864,
    F_ACT5_31 = 0x01686F,
    F_ACT5_32 = 0x01687A,
    F_ACT5_33 = 0x016885,
    F_ACT5_34 = 0x016890,
    F_ACT5_35 = 0x01689B,
    F_ACT5_36 = 0x0168A6,
    F_ACT4_9 = 0x0168B1,
    F_ACT4_8 = 0x0168BC
};

/* The lists of the animations that end at once (no animation). */
enum { L_NONE_A = 0x016A08, L_NONE_B = 0x016A0A, L_NONE_C = 0x016A0C };

static const visual_piece k_set_pieces[61];

static const visual_scene k_scene = {
    .player = &v2_visual_act5,
    .counter = V_COUNTER,
    .frames = 0x017986,
    .delay = 0x017D8A,
    .character = 0x017D96,
    .voice = 0x017D98,
    .speaking = 0x017DAC,
    .character_wait = V_CHARACTER_WAIT,
    .pause_wait = V_PAUSE_WAIT,
    .running = 0x017DAE,
    .wait = 0x017DB4,
    .period = 0x017DBC,
    .index = 0x017DC2,
    .list = 0x017DC8,
    .set_pieces = T_SET_PIECES,
    .effects = T_EFFECTS,
    .set_piece_code = k_set_pieces,
    .set_piece_count = sizeof k_set_pieces / sizeof k_set_pieces[0],
    .load_file = LOAD_FILE,
    .packed = &v2_lzss_act5,
};

static const visual_program k_program = {
    .scene = &k_scene,
    .step = STEP,
    .read_input = 0x010768,
    .palette_set = 0x0161C6,
    .script = SCRIPT,
    .act = 5,
    .palette_on = V_PALETTE_ON,
    .palette_wait = V_PALETTE_WAIT,
    .palette_later = V_PALETTE_LATER,
    .next_lists = true,
    .spread_frames = true,
};

static const visual_player *const P = &v2_visual_act5;

/* ---------------------------------------------------------------------------------------------
 * What the scene is made of
 */

/* The registers a routine keeps (MOVEM to the stack and back): every one, here. */
typedef struct registers {
    uint32_t d[8], a[7];
} registers;

static registers keep_registers(const v2r_ctx *r)
{
    registers k;

    for (unsigned n = 0; n < 8; ++n) {
        k.d[n] = v2r_d(r, n);
    }
    for (unsigned n = 0; n < 7; ++n) {
        k.a[n] = v2r_a(r, n);
    }
    return k;
}

static void put_back_registers(v2r_ctx *r, const registers *k)
{
    for (unsigned n = 0; n < 8; ++n) {
        v2r_set_d(r, n, k->d[n]);
    }
    for (unsigned n = 0; n < 7; ++n) {
        v2r_set_a(r, n, k->a[n]);
    }
}

/* DBRA on Dn: its low word counted down, true while it has not gone past 0. */
static bool dbra(v2r_ctx *r, unsigned n)
{
    v2r_set_d16(r, n, (uint16_t)(v2r_d(r, n) - 1u));
    return (uint16_t)v2r_d(r, n) != 0xFFFF;
}

static void wait_frames(v2r_ctx *r, uint16_t count)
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

/* TRAP #0 with D0 and D1 as MOVEQ sets them (-11: the music faded out, D1 its speed). */
static void sound_command(v2r_ctx *r, uint32_t d0, uint32_t d1)
{
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    v2r_trap(r, 0);
}

/* What most set pieces start with: the graphics hidden at the next blank. */
static void begin(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
}

/* What they end with: the layers shown at the next blank, BG1 and the sprites with them. */
static void show(v2r_ctx *r, uint16_t layers)
{
    visual_frame(r);
    visual_layers_on(r, layers);
    visual_bg_on(r);
}

static void box(v2r_ctx *r, uint16_t width)
{
    visual_bg_fill(r, width, 10, 0x101);
}

/* The text window, from column `left` to the right of the screen, lines 12 to 25. */
static void text_window(v2r_ctx *r, uint16_t left)
{
    visual_text_reset(r, P);
    visual_text_window(r, P, left, 12, (uint16_t)(32u - left), 14);
}

static uint16_t layers_of(uint32_t planes)
{
    return planes == VISUAL_PLANES_01 ? 0x3 : 0xC;
}

/*
 * The usual way of putting a picture up: a pair of planes scrolled to (x,
 * y), BG1 to x, the box of the text (`box_width` cells wide, none for 0), a
 * palette, the text window from column `left`, the planes shown.
 */
static void picture(v2r_ctx *r, uint32_t planes, uint16_t x, uint16_t y, uint16_t box_width,
                    uint16_t palette, uint16_t left)
{
    begin(r);
    visual_scroll(r, planes, x, y);
    visual_bg_scroll(r, x, TOP);
    if (box_width != 0) {
        box(r, box_width);
    }
    visual_palette(r, P, palette);
    text_window(r, left);
    show(r, layers_of(planes));
}

/* A pair of planes shown alone (the other hidden), scrolled to (x, y). */
static void show_alone(v2r_ctx *r, uint32_t planes, uint16_t x, uint16_t y)
{
    if (planes == VISUAL_PLANES_01) {
        visual_layers_on(r, 0x3);
        visual_layers_off(r, 0xFFF3);
    } else {
        visual_layers_off(r, 0xFFFC);
        visual_layers_on(r, 0xC);
    }
    visual_scroll(r, planes, x, y);
}

/* The three animations (the voice left as it is); no palette waits to be shown. */
static void animations(v2r_ctx *r, uint32_t a, uint16_t pa, uint32_t b, uint16_t pb, uint32_t c,
                       uint16_t pc)
{
    const uint32_t lists[3] = {a, b, c};
    const uint16_t periods[3] = {pa, pb, pc};

    visual_animations_set(r, &k_scene, lists, periods);
    v2r_wr16(r, V_PALETTE_WAIT, 0);
    v2r_wr16(r, V_PALETTE_ON, 0);
}

static void no_animations(v2r_ctx *r)
{
    animations(r, L_NONE_A, 0, L_NONE_B, 0, L_NONE_C, 0);
}

static void voice(v2r_ctx *r, uint16_t number)
{
    v2r_wr16(r, k_scene.voice, number);
}

/* Images of the pictures in use: at their place in the page at `to`, or at `to` itself. */
static void draw(v2r_ctx *r, uint16_t image, uint32_t to)
{
    visual_decode(r, V_IMAGES, image, to);
}

static void draw_at(v2r_ctx *r, uint16_t image, uint32_t to)
{
    v2r_set_a(r, 0, v2r_rd32(r, V_IMAGES));
    v2r_set_a(r, 2, to);
    v2r_set_d(r, 0, image);
    v2r_set_d(r, 1, 0xFFFFFFFFu);
    visual_decode_image(r);
}

/* An animation frame drawn at `to`, added to the table at A6 (lines cut from its height). */
static void add_frame(v2r_ctx *r, uint16_t image, uint32_t to)
{
    visual_decode_frame(r, V_IMAGES, image, to);
}

static void add_frame_cut(v2r_ctx *r, uint16_t image, uint32_t to, uint16_t lines)
{
    const uint32_t frame = v2r_a(r, 6);

    draw_at(r, image, to);
    v2r_set_d16(r, 3, (uint16_t)(v2r_d(r, 3) - lines));
    v2r_wr32(r, frame, v2r_a(r, 2));
    v2r_wr32(r, frame + 4, v2r_d(r, 0));
    v2r_wr32(r, frame + 8, v2r_d(r, 2));
    v2r_wr32(r, frame + 12, v2r_d(r, 3));
    v2r_set_a(r, 6, frame + 16);
}

/* The animation frames added from frame `first` of the table on. */
static void frames_from(v2r_ctx *r, unsigned first)
{
    v2r_set_a(r, 6, k_scene.frames + 16u * first);
}

/* A file read to where `at` points (not unpacked). */
static void read_to(v2r_ctx *r, uint32_t name, uint32_t at)
{
    v2r_set_a(r, 0, name);
    v2r_set_a(r, 1, v2r_rd32(r, at));
    v2r_call(r, LOAD_FILE);
}

/* A file read into the read buffer, A2 on text VRAM (where it is unpacked, if it is). */
static void read_for_text_vram(v2r_ctx *r, uint32_t name, bool in_use)
{
    v2r_set_a(r, 0, name);
    v2r_set_a(r, 1, v2r_rd32(r, V_FILE_1));
    v2r_set_a(r, 2, VISUAL_TEXT_VRAM);
    if (in_use) {
        v2r_wr32(r, V_IMAGES, VISUAL_TEXT_VRAM);
    }
    v2r_call(r, LOAD_FILE);
}

/* A file read into the read buffer and unpacked in text VRAM (the pictures in use, `in_use`). */
static void load_pictures(v2r_ctx *r, uint32_t name, bool in_use)
{
    read_for_text_vram(r, name, in_use);
    visual_unpack(r, &k_scene);
}

/* A file read into the read buffer, then unpacked in text VRAM. */
static void read_and_unpack(v2r_ctx *r, uint32_t name)
{
    read_to(r, name, V_FILE_1);
    v2r_set_a(r, 2, VISUAL_TEXT_VRAM);
    visual_unpack(r, &k_scene);
}

/* A file kept packed (at the place `file` points to) unpacked in text VRAM. */
static void unpack_kept(v2r_ctx *r, uint32_t file, bool in_use)
{
    v2r_set_a(r, 1, v2r_rd32(r, file));
    v2r_set_a(r, 2, VISUAL_TEXT_VRAM);
    if (in_use) {
        v2r_wr32(r, V_IMAGES, VISUAL_TEXT_VRAM);
    }
    visual_unpack(r, &k_scene);
}

/* A file read where `file` points, `next` left pointing past it (where the next one goes). */
static void read_kept(v2r_ctx *r, uint32_t name, uint32_t file, uint32_t next)
{
    visual_load(r, &k_scene, name, v2r_rd32(r, file), next);
}

/* Waits for the frame interrupt to bring a word to `end`. */
static void wait_until(v2r_ctx *r, uint32_t word, uint16_t end)
{
    while (v2r_rd16(r, word) != end) {
        v2r_wait_for_frame_interrupt(r);
    }
}

/* A routine of the game's table at `table` (`offset` bytes in) called as the game calls it. */
static void call_from_table(v2r_ctx *r, uint32_t table, uint16_t offset, const visual_piece *code,
                            size_t count)
{
    const uint32_t entry = v2r_rd32(r, table + (uint32_t)(int32_t)(int16_t)offset);

    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, entry);
    for (size_t i = 0; i < count; ++i) {
        if (code[i].entry == entry) {
            code[i].run(r);
            return;
        }
    }
    v2r_call(r, entry);
}

/* The CRTC and sprite timings of a screen mode, as the game writes them (A0 on the CRTC). */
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

/* The mode 256 dots wide (CRTC R20 $110) and the usual one (R20 $111). */
static void narrow_mode(v2r_ctx *r)
{
    static const uint16_t k_writes[][2] = {{0x28, 0x110}, {0x02, 4},    {0x04, 6},    {0x06, 0x26},
                                           {0x08, 0x237}, {0x0A, 5},    {0x0C, 0x28}, {0x0E, 0x228},
                                           {0x00, 0x2D},  {0x10, 0x1B}, {0x12, 0x88}};
    static const uint16_t k_sprites[4] = {0xFF, 0x0A, 0x28, 0x10};

    crtc(r, k_writes, sizeof k_writes / sizeof k_writes[0], k_sprites);
}

static void usual_mode(v2r_ctx *r)
{
    static const uint16_t k_writes[][2] = {{0x00, 0x5B},  {0x02, 9},    {0x04, 0x11}, {0x06, 0x51},
                                           {0x08, 0x237}, {0x0A, 5},    {0x0C, 0x28}, {0x0E, 0x228},
                                           {0x28, 0x111}, {0x10, 0x1B}, {0x12, 0x88}};
    static const uint16_t k_sprites[4] = {0xFF, 0x15, 0x28, 0x11};

    crtc(r, k_writes, sizeof k_writes / sizeof k_writes[0], k_sprites);
}

/*
 * A rectangle of graphic VRAM filled with a long: `lines` lines from `at`,
 * `blocks` blocks of 16 bytes each. Out: A0 past the last line, A1 past the
 * last block, D0.w and D1.w $FFFF, D2 the long.
 */
static void fill_rectangle(v2r_ctx *r, uint32_t at, uint16_t lines, uint16_t blocks, uint32_t value)
{
    uint32_t end = at;

    v2r_set_d(r, 2, value);
    for (unsigned y = 0; y < lines; ++y, at += VISUAL_LINE) {
        end = at;
        for (unsigned i = 0; i < 4u * blocks; ++i, end += 4) {
            v2r_wr32(r, end, value);
        }
    }
    v2r_set_a(r, 0, at);
    v2r_set_a(r, 1, end);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, 0xFFFF);
}

/* Images first to last-1 drawn at `to`, one a frame (D7 counts them), as a quick animation. */
static void play(v2r_ctx *r, uint16_t first, uint16_t last, uint32_t to)
{
    v2r_set_d(r, 7, first);
    do {
        visual_frame(r);
        draw_at(r, (uint16_t)v2r_d(r, 7), to);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 1u));
    } while ((uint16_t)v2r_d(r, 7) != last);
}

/*
 * A step of a dissolve: the point at `offset` of each 4x4 cell of the
 * area (80 cells of 8 bytes a row, 56 rows of 4 lines) copied from the page
 * at `from` to the page at `to`, or (`fill`) made colour $4B there. Out: A3,
 * A4 past the rows, A5, A6 past the last row's cells, D1.w and D2.w $FFFF.
 */
static void dissolve_step(v2r_ctx *r, uint32_t from, uint32_t to, uint16_t offset, bool fill)
{
    const uint32_t at = (uint32_t)(int32_t)(int16_t)offset;
    uint32_t cell_from = from;
    uint32_t cell_to = to;

    for (unsigned row = 0; row < 56; ++row, from += 0x1000, to += 0x1000) {
        cell_from = from;
        cell_to = to;
        for (unsigned cell = 0; cell < 80; ++cell, cell_from += 8, cell_to += 8) {
            v2r_wr16(r, cell_to + at, fill ? 0x4B : v2r_rd16(r, cell_from + at));
        }
    }
    v2r_set_a(r, 3, from);
    v2r_set_a(r, 4, to);
    v2r_set_a(r, 5, cell_from);
    v2r_set_a(r, 6, cell_to);
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_d16(r, 2, 0xFFFF);
}

/*
 * The page at V_DISSOLVE_FROM dissolved into the one at V_DISSOLVE_TO in 16
 * steps of 3 frames, while the palette fades from palette D6 to palette D7
 * of the palette file (a step of 4/64 each time).
 */
static void dissolve(v2r_ctx *r)
{
    uint32_t offsets = T_DISSOLVE;

    v2r_set_d16(r, 0, (uint16_t)v2r_d(r, 6));
    visual_fade_split_palette_from(r, P);
    v2r_set_d16(r, 0, (uint16_t)v2r_d(r, 7));
    visual_fade_split_palette_to(r, P);
    v2r_set_d(r, 7, 0);
    do {
        uint16_t offset;

        visual_fade_mix(r, P);
        wait_frames(r, 3);
        visual_fade_show(r, P);
        offset = v2r_rd16(r, offsets);
        offsets += 2;
        v2r_set_d16(r, 0, offset);
        v2r_set_a(r, 0, offsets);
        dissolve_step(r, v2r_rd32(r, V_DISSOLVE_FROM), v2r_rd32(r, V_DISSOLVE_TO), offset, false);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 4u));
    } while ((uint16_t)v2r_d(r, 7) != 0x40);
}

/* ---------------------------------------------------------------------------------------------
 * Frame interrupts (IOCS _VDISPST) and the routines they call
 */

/* Planes 2-3 scrolled up to y $E8, a line each time. */
static void rise_23(v2r_ctx *r)
{
    if (v2r_rd16(r, V_SCROLL) != BOTTOM) {
        v2r_wr16(r, V_SCROLL, (uint16_t)(v2r_rd16(r, V_SCROLL) - 1u));
    }
    visual_scroll(r, VISUAL_PLANES_23, LEFT, v2r_rd16(r, V_SCROLL));
}

/* Planes 0-1 slid to the left by `points` to x $FFA0, then again from x $60 (the next stage). */
static void slide(v2r_ctx *r, uint16_t points, bool last)
{
    if (v2r_rd16(r, V_SLIDE_X) != LEFT) {
        v2r_wr16(r, V_SLIDE_X, (uint16_t)(v2r_rd16(r, V_SLIDE_X) - points));
    } else if (last) {
        v2r_wr16(r, V_STAGE, 0xFFFF);
    } else {
        v2r_wr16(r, V_SLIDE_X, 0x60);
        v2r_wr16(r, V_STAGE, (uint16_t)(v2r_rd16(r, V_STAGE) + 4u));
    }
}

static void slide_16(v2r_ctx *r)
{
    slide(r, 0x10, false);
}

static void slide_8(v2r_ctx *r)
{
    slide(r, 8, false);
}

static void slide_4(v2r_ctx *r)
{
    slide(r, 4, true);
}

static const visual_piece k_slides[] = {
    {0x00FC18, slide_16},
    {0x00FC3C, slide_8},
    {0x00FC5E, slide_4},
};

/*
 * Planes 2-3 flashing between y $FFE8 and $88 each time; planes 0-1 slid
 * three times across the screen, ever slower (16, 8, 4 points a time), the
 * stage negative at the end.
 */
static void flash_and_slide(v2r_ctx *r)
{
    const registers kept = keep_registers(r);
    int16_t stage;

    v2r_set_sr(r, (uint16_t)(v2r_sr(r) | 0x0700));
    v2r_wr16(r, V_PHASE, (uint16_t)~v2r_rd16(r, V_PHASE));
    visual_scroll(r, VISUAL_PLANES_23, LEFT, v2r_rd16(r, V_PHASE) != 0 ? TOP : 0x88);
    stage = (int16_t)v2r_rd16(r, V_STAGE);
    if (stage >= 0) {
        call_from_table(r, 0x00FC7A, (uint16_t)stage, k_slides,
                        sizeof k_slides / sizeof k_slides[0]);
        visual_scroll(r, VISUAL_PLANES_01, v2r_rd16(r, V_SLIDE_X), TOP);
    }
    put_back_registers(r, &kept);
}

/*
 * Planes 2-3 (the wider picture) rising a line every other time, to half of
 * $FFD0; the palette made palette 14 and 15 of the palette file in turn.
 */
static void rise_with_palettes(v2r_ctx *r)
{
    const registers kept = keep_registers(r);
    uint16_t y = v2r_rd16(r, V_SCROLL);
    uint32_t from;

    v2r_set_sr(r, (uint16_t)(v2r_sr(r) | 0x0700));
    if (y != 0xFFD0) {
        y = (uint16_t)(y - 1u);
    }
    v2r_wr16(r, V_SCROLL, y);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, (uint16_t)(y >> 1));
    v2r_wr16(r, V_PHASE, (uint16_t)((v2r_rd16(r, V_PHASE) + 1u) & 1u));
    from = P->palettes + 0x200u * (14u + v2r_rd16(r, V_PHASE));
    for (unsigned i = 0; i < 256; ++i) {
        v2r_wr16(r, VISUAL_PALETTE + 2u * i, v2r_rd16(r, from + 2u * i));
    }
    put_back_registers(r, &kept);
}

/*
 * Planes 2-3 scrolled down by V_SPEED/4 lines each time, to y $48; planes
 * 0-1 a quarter of the same y further, the four quarters of the pages shown
 * in turn.
 */
static void fall_and_cycle(v2r_ctx *r)
{
    const registers kept = keep_registers(r);
    uint16_t y = v2r_rd16(r, V_SCROLL);
    uint16_t phase;
    uint16_t shown;

    v2r_set_sr(r, (uint16_t)(v2r_sr(r) | 0x0700));
    if (y != 0x120) {
        y = (uint16_t)(y + v2r_rd16(r, V_SPEED));
        if ((int16_t)y > 0x120) {
            y = 0x120;
        }
    }
    v2r_wr16(r, V_SCROLL, y);
    shown = (uint16_t)((int16_t)y >> 2);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, shown);
    phase = (uint16_t)((v2r_rd16(r, V_PHASE) + 1u) & 3u);
    v2r_wr16(r, V_PHASE, phase);
    visual_scroll(r, VISUAL_PLANES_01, (uint16_t)(((phase << 7) & 0x100u) + 0x60u),
                  (uint16_t)(((phase << 8) & 0x100u) + shown));
    put_back_registers(r, &kept);
}

/* Planes 2-3 (the wider picture) flashing between y $FFE8 and $E8. */
static void flash_wide_23(v2r_ctx *r)
{
    v2r_wr16(r, V_PHASE, (uint16_t)~v2r_rd16(r, V_PHASE));
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, (int16_t)v2r_rd16(r, V_PHASE) < 0 ? BOTTOM : TOP);
}

/* A pair of planes shown alone, `base` - V_SCROLL (D0.w) its y. */
static void rising(v2r_ctx *r, uint32_t planes, uint16_t base)
{
    const uint16_t y = (uint16_t)(base - v2r_rd16(r, V_SCROLL));

    v2r_set_d16(r, 0, y);
    show_alone(r, planes, LEFT_WIDE, y);
}

static void rising_01_top(v2r_ctx *r)
{
    rising(r, VISUAL_PLANES_01, TOP);
}

static void rising_01_bottom(v2r_ctx *r)
{
    rising(r, VISUAL_PLANES_01, BOTTOM);
}

static void rising_23_top(v2r_ctx *r)
{
    rising(r, VISUAL_PLANES_23, TOP);
}

static void rising_23_bottom(v2r_ctx *r)
{
    rising(r, VISUAL_PLANES_23, BOTTOM);
}

static const visual_piece k_rising[] = {
    {0x00FF50, rising_01_top},
    {0x00FF88, rising_01_bottom},
    {0x00FFC0, rising_23_top},
    {0x00FFF8, rising_23_bottom},
};

/* Four pictures shown in turn every other time, all rising a line each time to V_SCROLL 0. */
static void four_rising(v2r_ctx *r)
{
    const registers kept = keep_registers(r);

    if (v2r_rd16(r, V_SCROLL) != 0) {
        v2r_wr16(r, V_SCROLL, (uint16_t)(v2r_rd16(r, V_SCROLL) - 1u));
    }
    v2r_wr16(r, V_STAGE, (uint16_t)~v2r_rd16(r, V_STAGE));
    if ((int16_t)v2r_rd16(r, V_STAGE) >= 0) {
        const uint16_t phase = (uint16_t)((v2r_rd16(r, V_PHASE) + 1u) & 3u);

        v2r_wr16(r, V_PHASE, phase);
        call_from_table(r, 0x00FF40, (uint16_t)(phase << 2), k_rising,
                        sizeof k_rising / sizeof k_rising[0]);
    }
    put_back_registers(r, &kept);
}

/* The pictures of the four halves of the two pairs of planes. */
static void show_01_top(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_01, LEFT, TOP);
}

static void show_01_bottom(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_01, LEFT, BOTTOM);
}

static void show_23_top(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_23, LEFT, TOP);
}

static void show_23_bottom(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_23, LEFT, BOTTOM);
}

static const visual_piece k_shows[] = {
    {0x010076, show_01_top},
    {0x0100A8, show_01_bottom},
    {0x0100DA, show_23_top},
    {0x01010C, show_23_bottom},
};

/* The picture of the next entry of a list (longs: 0-3, negative: the list again) shown. */
static void shows_from_list(v2r_ctx *r)
{
    const registers kept = keep_registers(r);
    uint32_t at;
    uint32_t entry;

    for (;;) {
        at = v2r_rd32(r, V_LIST);
        entry = v2r_rd32(r, at);
        if ((int16_t)entry >= 0) {
            break;
        }
        v2r_wr32(r, V_LIST, v2r_rd32(r, V_LIST_START));
    }
    v2r_wr32(r, V_LIST, at + 4);
    v2r_set_d(r, 0, entry);
    call_from_table(r, 0x010066, (uint16_t)(entry << 2), k_shows,
                    sizeof k_shows / sizeof k_shows[0]);
    put_back_registers(r, &kept);
}

/* A pair of planes shown alone, `base` + V_SCROLL (D0.w) its y. */
static void sinking(v2r_ctx *r, uint32_t planes, uint16_t base)
{
    const uint16_t y = (uint16_t)(base + v2r_rd16(r, V_SCROLL));

    v2r_set_d16(r, 0, y);
    show_alone(r, planes, LEFT, y);
}

static void sinking_01_top(v2r_ctx *r)
{
    sinking(r, VISUAL_PLANES_01, TOP);
}

static void sinking_01_bottom(v2r_ctx *r)
{
    sinking(r, VISUAL_PLANES_01, BOTTOM);
}

static void sinking_23_top(v2r_ctx *r)
{
    sinking(r, VISUAL_PLANES_23, TOP);
}

static const visual_piece k_sinking[] = {
    {0x01018E, sinking_01_top},
    {0x0101C6, sinking_01_bottom},
    {0x0101FE, sinking_23_top},
};

/* Three pictures shown in turn every other time, coming down a line each time to V_SCROLL 0. */
static void three_sinking(v2r_ctx *r)
{
    const registers kept = keep_registers(r);

    if (v2r_rd16(r, V_SCROLL) != 0) {
        v2r_wr16(r, V_SCROLL, (uint16_t)(v2r_rd16(r, V_SCROLL) - 1u));
    }
    v2r_wr16(r, V_STAGE, (uint16_t)~v2r_rd16(r, V_STAGE));
    if ((int16_t)v2r_rd16(r, V_STAGE) >= 0) {
        uint16_t phase = (uint16_t)(v2r_rd16(r, V_PHASE) + 1u);

        if (phase == 3) {
            phase = 0;
        }
        v2r_wr16(r, V_PHASE, phase);
        call_from_table(r, 0x010182, (uint16_t)(phase << 2), k_sinking,
                        sizeof k_sinking / sizeof k_sinking[0]);
    }
    put_back_registers(r, &kept);
}

/* Planes 0-1 moved by $A0 lines each time, around three places. */
static void cycle_01(v2r_ctx *r)
{
    v2r_wr16(r, V_SCROLL, (uint16_t)(v2r_rd16(r, V_SCROLL) + 0xA0u));
    if (v2r_rd16(r, V_SCROLL) == 0x1C8) {
        v2r_wr16(r, V_SCROLL, TOP);
    }
    visual_scroll(r, VISUAL_PLANES_01, LEFT, v2r_rd16(r, V_SCROLL));
}

/*
 * Planes 0-1 scrolled down a line each time to y $148, then up to $FFE8;
 * on the way up, planes 2-3 rise from y $49 to $FFE8, a line every other
 * time.
 */
static void down_then_up(v2r_ctx *r)
{
    if (v2r_rd16(r, V_PHASE) == 0) {
        if (v2r_rd16(r, V_SCROLL) != 0x148) {
            v2r_wr16(r, V_SCROLL, (uint16_t)(v2r_rd16(r, V_SCROLL) + 1u));
            visual_scroll(r, VISUAL_PLANES_01, LEFT, v2r_rd16(r, V_SCROLL));
            return;
        }
        v2r_wr16(r, V_SCROLL_2, 0x49);
        v2r_wr16(r, V_PHASE, 1);
        v2r_wr16(r, V_STAGE, 0);
    }
    if (v2r_rd16(r, V_SCROLL) != TOP) {
        v2r_wr16(r, V_SCROLL, (uint16_t)(v2r_rd16(r, V_SCROLL) - 1u));
        visual_scroll(r, VISUAL_PLANES_01, LEFT, v2r_rd16(r, V_SCROLL));
    }
    v2r_wr16(r, V_STAGE, (uint16_t)~v2r_rd16(r, V_STAGE));
    if ((int16_t)v2r_rd16(r, V_STAGE) < 0 || v2r_rd16(r, V_SCROLL_2) == TOP) {
        return;
    }
    v2r_wr16(r, V_SCROLL_2, (uint16_t)(v2r_rd16(r, V_SCROLL_2) - 1u));
    visual_scroll(r, VISUAL_PLANES_23, LEFT, v2r_rd16(r, V_SCROLL_2));
}

/* Planes 2-3 flashing between y $FFE8 and $E8. */
static void flash_23(v2r_ctx *r)
{
    v2r_wr16(r, V_PHASE, (uint16_t)~v2r_rd16(r, V_PHASE));
    visual_scroll(r, VISUAL_PLANES_23, LEFT, (int16_t)v2r_rd16(r, V_PHASE) >= 0 ? BOTTOM : TOP);
}

/* The six pictures of the mode 256 dots wide (four on planes 0-1, two on planes 2-3). */
static void six_0(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_01, 0xFFE8, 0xFFF0);
}

static void six_1(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_01, 0x00BA, 0xFFF0);
}

static void six_2(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_01, 0xFFE8, 0x00B8);
}

static void six_3(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_01, 0x00BA, 0x00B8);
}

static void six_4(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_23, 0xFFE8, 0xFFF0);
}

static void six_5(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_23, 0x00BA, 0xFFF0);
}

static const visual_piece k_six[] = {
    {0x0103D4, six_0}, {0x010406, six_1}, {0x010438, six_2},
    {0x01046A, six_3}, {0x01049C, six_4}, {0x0104CE, six_5},
};

/* The pictures shown in turn, one each time; V_PHASE counts them (a table of `count`). */
static void pictures_in_turn(v2r_ctx *r, uint32_t table, const visual_piece *code, size_t count)
{
    registers kept;
    uint16_t phase = (uint16_t)(v2r_rd16(r, V_PHASE) + 1u);

    if (phase == count) {
        phase = 0;
    }
    v2r_wr16(r, V_PHASE, phase);
    kept = keep_registers(r);
    call_from_table(r, table, (uint16_t)(phase << 2), code, count);
    put_back_registers(r, &kept);
}

static void six_pictures(v2r_ctx *r)
{
    pictures_in_turn(r, 0x0103BC, k_six, sizeof k_six / sizeof k_six[0]);
}

/* Planes 0-1 (the wider picture) scrolled to the y of the next word of a list ($FFFF: again). */
static void scroll_from_list(v2r_ctx *r)
{
    const registers kept = keep_registers(r);
    uint32_t at = v2r_rd32(r, V_LIST);
    uint16_t y;

    for (;;) {
        y = v2r_rd16(r, at);
        at += 2;
        if (y != 0xFFFF) {
            break;
        }
        at = v2r_rd32(r, V_LIST_START);
    }
    v2r_wr32(r, V_LIST, at);
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, y);
    put_back_registers(r, &kept);
}

/* Five pictures of the wider pages (three on planes 0-1, two on planes 2-3). */
static void five_0(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_01, LEFT_WIDE, TOP);
}

static void five_1(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_01, LEFT_WIDE, 0x88);
}

static void five_2(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_01, LEFT_WIDE, 0x128);
}

static void five_3(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_23, LEFT_WIDE, TOP);
}

static void five_4(v2r_ctx *r)
{
    show_alone(r, VISUAL_PLANES_23, LEFT_WIDE, 0x88);
}

static const visual_piece k_five[] = {
    {0x01058A, five_0}, {0x0105BC, five_1}, {0x0105EE, five_2},
    {0x010620, five_3}, {0x010652, five_4},
};

static void five_pictures(v2r_ctx *r)
{
    pictures_in_turn(r, 0x010576, k_five, sizeof k_five / sizeof k_five[0]);
}

/*
 * Both pairs of planes rising (y in 16ths of a line: planes 0-1 by 13,
 * planes 2-3 by 4 each time) until V_SCROLL_2 reaches $FE80.
 */
static void rise_both(v2r_ctx *r)
{
    if (v2r_rd16(r, V_SCROLL_2) == 0xFE80) {
        return;
    }
    v2r_wr16(r, V_SCROLL, (uint16_t)(v2r_rd16(r, V_SCROLL) - 0x0Du));
    v2r_wr16(r, V_SCROLL_2, (uint16_t)(v2r_rd16(r, V_SCROLL_2) - 4u));
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, (uint16_t)((int16_t)v2r_rd16(r, V_SCROLL) >> 4));
    visual_scroll(r, VISUAL_PLANES_23, 0xFF50, (uint16_t)((int16_t)v2r_rd16(r, V_SCROLL_2) >> 4));
}

enum {
    H_RISE_23 = 0x00FB52,
    H_FLASH_AND_SLIDE = 0x00FB88,
    H_RISE_WITH_PALETTES = 0x00FC86,
    H_FALL_AND_CYCLE = 0x00FE28,
    H_FLASH_WIDE_23 = 0x00FEB4,
    H_FOUR_RISING = 0x00FF00,
    H_SHOWS_FROM_LIST = 0x010030,
    H_THREE_SINKING = 0x01013E,
    H_CYCLE_01 = 0x010236,
    H_DOWN_THEN_UP = 0x010276,
    H_FLASH_23 = 0x01033C,
    H_SIX_PICTURES = 0x010388,
    H_SCROLL_FROM_LIST = 0x010500,
    H_FIVE_PICTURES = 0x010542,
    H_RISE_BOTH = 0x010684
};

/* ---------------------------------------------------------------------------------------------
 * Effects ('*')
 */

/* 0: the frame interrupt rising planes 2-3 from y $148; ACT5_3 unpacked, ACT5_9 kept. */
static void effect_0(v2r_ctx *r)
{
    visual_vdisp(r, 0, 0);
    v2r_wr16(r, V_SCROLL, 0x148);
    visual_vdisp(r, H_RISE_23, 4);
    load_pictures(r, F_ACT5_3, true);
    read_kept(r, F_ACT5_9, V_FILE_1, V_FILE_2);
}

/* 1: ACT5_10 to ACT5_13 kept, the end of the rise waited for meanwhile. */
static void effect_1(v2r_ctx *r)
{
    read_kept(r, F_ACT5_10, V_FILE_2, V_FILE_3);
    read_kept(r, F_ACT5_11, V_FILE_3, V_FILE_4);
    wait_until(r, V_SCROLL, BOTTOM);
    read_kept(r, F_ACT5_12, V_FILE_4, V_FILE_5);
    read_to(r, F_ACT5_13, V_FILE_5);
    visual_vdisp(r, 0, 0);
}

/* 2: the flash and the three slides started. */
static void effect_2(v2r_ctx *r)
{
    v2r_wr16(r, V_PHASE, 0);
    v2r_wr16(r, V_STAGE, 0);
    v2r_wr16(r, V_SLIDE_X, 0x60);
    visual_vdisp(r, H_FLASH_AND_SLIDE, 1);
}

/* 3: the end of the slides waited for, the frame interrupt taken away. */
static void effect_3(v2r_ctx *r)
{
    while ((int16_t)v2r_rd16(r, V_STAGE) >= 0) {
        v2r_wait_for_frame_interrupt(r);
    }
    visual_vdisp(r, 0, 0);
}

/* 4: the wider picture rising from y $90/2, the palettes flashing. */
static void effect_4(v2r_ctx *r)
{
    v2r_wr16(r, V_PHASE, 0);
    v2r_wr16(r, V_SCROLL, 0x90);
    visual_vdisp(r, H_RISE_WITH_PALETTES, 3);
}

/* 5: ACT5_16 unpacked, ACT5_17 to ACT5_20 kept, the end of the rise waited for. */
static void effect_5(v2r_ctx *r)
{
    load_pictures(r, F_ACT5_16, false);
    read_kept(r, F_ACT5_17, V_FILE_1, V_FILE_2);
    read_kept(r, F_ACT5_18, V_FILE_2, V_FILE_3);
    read_kept(r, F_ACT5_19, V_FILE_3, V_FILE_4);
    read_to(r, F_ACT5_20, V_FILE_4);
    wait_until(r, V_SCROLL, 0xFFD0);
    visual_vdisp(r, 0, 0);
}

/* 6: planes 2-3 coming down from y $FFA0/4, the quarters of planes 0-1 in turn. */
static void effect_6(v2r_ctx *r)
{
    v2r_wr16(r, V_PHASE, 0);
    v2r_wr16(r, V_SCROLL, 0xFFA0);
    visual_vdisp(r, H_FALL_AND_CYCLE, 2);
}

/* 7: the end of that waited for. */
static void effect_7(v2r_ctx *r)
{
    wait_until(r, V_SCROLL, 0x120);
    visual_vdisp(r, 0, 0);
}

/* 8: the wider picture of planes 2-3 flashing. */
static void effect_8(v2r_ctx *r)
{
    v2r_wr16(r, V_PHASE, 0);
    visual_vdisp(r, H_FLASH_WIDE_23, 2);
}

/* 9: the second kept file unpacked; palette $11 faded to white, then no frame interrupt. */
static void effect_9(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_2, true);
    v2r_set_d(r, 0, 0x11);
    visual_fade_split_palette_from(r, P);
    v2r_set_d(r, 0, 0x1F);
    v2r_set_d(r, 1, 0x1F);
    v2r_set_d(r, 2, 0x1F);
    visual_fade_fill_to(r, P);
    sound(r, 0x22C, 1);
    v2r_set_d(r, 7, 0);
    do {
        visual_fade_mix(r, P);
        visual_frame(r);
        visual_fade_show(r, P);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 2u));
    } while ((uint16_t)v2r_d(r, 7) != 0x42);
    visual_vdisp(r, 0, 0);
}

/* 10: four pictures rising in turn; the fourth kept file unpacked, ACT5_21 to 23 kept. */
static void effect_10(v2r_ctx *r)
{
    v2r_wr16(r, V_PHASE, 0);
    v2r_wr16(r, V_STAGE, 0);
    v2r_wr16(r, V_SCROLL, 0x56);
    visual_vdisp(r, H_FOUR_RISING, 4);
    unpack_kept(r, V_FILE_4, true);
    read_kept(r, F_ACT5_21, V_FILE_1, V_FILE_2);
    read_kept(r, F_ACT5_22, V_FILE_2, V_FILE_3);
    read_to(r, F_ACT5_23, V_FILE_3);
    wait_until(r, V_SCROLL, 0);
    wait_frames(r, 0x3B);
    visual_vdisp(r, 0, 0);
}

/* 11: the pictures of a list shown in turn, every 12 frames. */
static void effect_11(v2r_ctx *r)
{
    v2r_wr32(r, V_LIST, T_FLAPPING);
    v2r_wr32(r, V_LIST_START, T_FLAPPING);
    visual_vdisp(r, H_SHOWS_FROM_LIST, 12);
}

/* 12: the read buffer unpacked, 29 frames, the frame interrupt taken away. */
static void effect_12(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_1, false);
    wait_frames(r, 0x1D);
    visual_vdisp(r, 0, 0);
}

/* 13: three pictures coming down in turn; the second kept file unpacked meanwhile. */
static void effect_13(v2r_ctx *r)
{
    v2r_wr16(r, V_PHASE, 0);
    v2r_wr16(r, V_STAGE, 0);
    v2r_wr16(r, V_SCROLL, 0x60);
    visual_vdisp(r, H_THREE_SINKING, 4);
    unpack_kept(r, V_FILE_2, false);
    wait_until(r, V_SCROLL, 0);
    wait_frames(r, 0x77);
    visual_vdisp(r, 0, 0);
}

/*
 * 14: planes 0-1 cycled by the frame interrupt; ACT5_25 unpacked (its image
 * 0 on page 2, four animation frames), ACT5_26 unpacked, ACT5_27 to 30
 * kept, the music faded out meanwhile.
 */
static void effect_14(v2r_ctx *r)
{
    static const uint32_t k_at[4] = {0xC80280, 0xC86280, 0xC8C280, 0xC92280};

    v2r_wr16(r, V_SCROLL, TOP);
    visual_vdisp(r, H_CYCLE_01, 8);
    load_pictures(r, F_ACT5_25, true);
    draw(r, 0, 0xC80000);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 4; ++i) {
        add_frame(r, (uint16_t)(i + 1u), k_at[i]);
    }
    load_pictures(r, F_ACT5_26, false);
    read_kept(r, F_ACT5_27, V_FILE_1, V_FILE_2);
    read_kept(r, F_ACT5_28, V_FILE_2, V_FILE_3);
    sound_command(r, 0xFFFFFFF5u, 5);
    read_kept(r, F_ACT5_29, V_FILE_3, V_FILE_4);
    read_to(r, F_ACT5_30, V_FILE_4);
    visual_vdisp(r, 0, 0);
}

/* 15, 16: planes 2-3 scrolled a line a frame, up from y $48 to $FFE8 or down back to $48. */
static void scroll_23_by_frames(v2r_ctx *r, uint16_t from, int step, uint16_t end)
{
    v2r_set_d16(r, 0, from);
    do {
        wait_frames(r, 1);
        visual_scroll(r, VISUAL_PLANES_23, LEFT, (uint16_t)v2r_d(r, 0));
        v2r_set_d16(r, 0, (uint16_t)(v2r_d(r, 0) + (unsigned)step));
    } while ((uint16_t)v2r_d(r, 0) != end);
}

static void effect_15(v2r_ctx *r)
{
    scroll_23_by_frames(r, 0x48, -1, 0xFFE7);
}

static void effect_16(v2r_ctx *r)
{
    scroll_23_by_frames(r, TOP, 1, 0x49);
}

/* 17: planes 0-1 down, then up, planes 2-3 rising after them. */
static void effect_17(v2r_ctx *r)
{
    v2r_wr16(r, V_SCROLL, BOTTOM);
    v2r_wr16(r, V_PHASE, 0);
    visual_vdisp(r, H_DOWN_THEN_UP, 1);
}

static void frame_interrupt_off(v2r_ctx *r)
{
    visual_vdisp(r, 0, 0);
}

static const visual_piece k_effects[] = {
    {0x009004, effect_0},
    {0x009068, effect_1},
    {0x0090F4, effect_2},
    {0x009118, effect_3},
    {0x00912A, effect_4},
    {0x009148, effect_5},
    {0x0091F2, effect_6},
    {0x009210, effect_7},
    {0x009224, effect_8},
    {0x00923A, effect_9},
    {0x0092A2, effect_10},
    {0x009366, effect_11},
    {0x00938A, effect_12},
    {0x0093CA, effect_13},
    {0x009432, effect_14},
    {0x0095A4, effect_15},
    {0x0095F4, effect_16},
    {0x009644, effect_17},
    {0x009662, frame_interrupt_off},
};

/* ---------------------------------------------------------------------------------------------
 * Set pieces ('@'), by their number in the game's table
 */

static void piece_0(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, TOP, 20, 0, 6);
    animations(r, 0x016A0E, 1, 0x016A16, 2, 0x016A1E, 0);
    voice(r, 0x0D);
}

static void piece_1(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_23, LEFT_WIDE, TOP, 22, 0x23, 5);
    animations(r, 0x016A26, 1, 0x016A32, 5, 0x016A48, 2);
    voice(r, 0x0F);
}

static void piece_2(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, TOP, 20, 0, 6);
    animations(r, 0x016A70, 0, 0x016A72, 2, 0x016A7A, 0);
    voice(r, 0x0D);
}

/* 3: planes 2-3 from y $148, then scrolled up a line each 3 frames to $E8. */
static void piece_3(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_23, LEFT, 0x148, 0, 5, 6);
    animations(r, 0x016A7C, 1, 0x016A84, 5, 0x016A86, 2);
    sound(r, 0x223, 1);
    v2r_set_d16(r, 0, 0x148);
    do {
        wait_frames(r, 3);
        visual_scroll(r, VISUAL_PLANES_23, LEFT, (uint16_t)v2r_d(r, 0));
        v2r_set_d16(r, 0, (uint16_t)(v2r_d(r, 0) - 1u));
    } while ((uint16_t)v2r_d(r, 0) != 0xE7);
    wait_frames(r, 0x1D);
    voice(r, 0x0F);
}

static void piece_4(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, TOP, 0, 0, 6);
    animations(r, 0x016A88, 1, 0x016A90, 2, 0x016A96, 0);
    voice(r, 0x0D);
}

static void piece_5(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_23, LEFT, BOTTOM, 0, 5, 6);
    animations(r, 0x016A7C, 1, 0x016A84, 0, 0x016A86, 0);
    voice(r, 0x0F);
}

static void piece_6(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, TOP, 20, 0, 6);
    animations(r, 0x016A98, 0, 0x016AA4, 1, 0x016AAA, 0);
    voice(r, 0x0D);
}

static void piece_7(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, 0x108, 0, 5, 6);
    animations(r, 0x016AAC, 1, 0x016AB2, 0, 0x016AB4, 0);
    voice(r, 0x0B);
}

/* 8: image 0 on page 3, six animation frames from frame 38. */
static void piece_8(v2r_ctx *r)
{
    static const uint32_t k_at[6] = {0xCC0280, 0xCC8280, 0xCD0280, 0xCD8280, 0xCE0280, 0xCE8280};

    draw(r, 0, 0xCC0000);
    frames_from(r, 38);
    for (uint16_t i = 0; i < 6; ++i) {
        add_frame(r, (uint16_t)(i + 1u), k_at[i]);
    }
    picture(r, VISUAL_PLANES_23, LEFT, BOTTOM, 0, 6, 6);
    animations(r, 0x016AB6, 1, 0x016ABE, 0, 0x016AC2, 0);
    voice(r, 0x0B);
}

static void piece_9(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, TOP, 0, 0, 6);
    animations(r, 0x016AC6, 1, 0x016AD0, 2, 0x016AD6, 0);
    voice(r, 0x0D);
}

static void piece_10(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_23, LEFT_WIDE, TOP, 22, 0x23, 5);
    animations(r, 0x016A50, 1, 0x016A58, 5, 0x016A6E, 2);
    voice(r, 0x0F);
}

/* 11: the read buffer unpacked: image 0 on page 3, three animation frames from frame 44. */
static void piece_11(v2r_ctx *r)
{
    static const uint32_t k_at[3] = {0xCE8000, 0xCE80C8, 0xCE8190};

    unpack_kept(r, V_FILE_1, false);
    draw(r, 0, 0xCC0000);
    frames_from(r, 44);
    for (uint16_t i = 0; i < 3; ++i) {
        add_frame(r, (uint16_t)(i + 1u), k_at[i]);
    }
    picture(r, VISUAL_PLANES_23, LEFT, BOTTOM, 20, 6, 6);
    animations(r, 0x016AD8, 1, 0x016AE0, 0, 0x016AE2, 0);
    voice(r, 0x0B);
}

/*
 * 12: ACT5_7: image 0 on page 0, frames from frame 47 (four of them 12
 * lines shorter), image 7 on page 1 and six frames more.
 */
static void piece_12(v2r_ctx *r)
{
    static const uint32_t k_at_cut[4] = {0xCC02D0, 0xCC62D0, 0xCCC2D0, 0xCD22D0};
    static const uint32_t k_at[6] = {0xC70000, 0xC70140, 0xC34000, 0xC340EE, 0xC341DC, 0xCD82D0};

    load_pictures(r, F_ACT5_7, true);
    draw(r, 0, 0xC00000);
    frames_from(r, 47);
    add_frame(r, 1, 0xC6C2C8);
    add_frame(r, 2, 0xC782C8);
    for (uint16_t i = 0; i < 4; ++i) {
        add_frame_cut(r, (uint16_t)(i + 3u), k_at_cut[i], 12);
    }
    draw(r, 7, 0xC48000);
    for (uint16_t i = 0; i < 6; ++i) {
        add_frame(r, (uint16_t)(i + 8u), k_at[i]);
    }
    picture(r, VISUAL_PLANES_01, LEFT, TOP, 20, 0, 6);
    animations(r, 0x016A0E, 1, 0x016A16, 2, 0x016A1E, 0);
    voice(r, 0x0D);
}

static void piece_13(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, TOP, 20, 0, 6);
    animations(r, 0x016AE4, 1, 0x016AEC, 2, 0x016AF4, 0);
    voice(r, 0x0D);
}

static void piece_14(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, TOP, 20, 0, 6);
    animations(r, 0x016AF6, 1, 0x016AFE, 2, 0x016B02, 0);
    voice(r, 0x0D);
}

/* 15: ACT5_5 unpacked (twice: the read buffer unpacked again), image 0 on page 3. */
static void piece_15(v2r_ctx *r)
{
    load_pictures(r, F_ACT5_5, true);
    unpack_kept(r, V_FILE_1, false);
    draw(r, 0, 0xCC0000);
    picture(r, VISUAL_PLANES_23, LEFT, BOTTOM, 20, 6, 6);
    animations(r, 0x016AB6, 1, 0x016ABE, 0, 0x016AC2, 0);
    voice(r, 0x0B);
}

/* 16: ACT5_8: image 0 on page 3, planes 2-3 from y $148. */
static void piece_16(v2r_ctx *r)
{
    load_pictures(r, F_ACT5_8, true);
    begin(r);
    draw(r, 0, 0xCC0000);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, 0x148);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 7);
    text_window(r, 6);
    show(r, 0xC);
    no_animations(r);
    voice(r, 0x0D);
}

/* 17: image 0 on page 3, three animation frames from frame 33. */
static void piece_17(v2r_ctx *r)
{
    static const uint32_t k_at[3] = {0xCC0280, 0xCC8280, 0xCD0280};

    draw(r, 0, 0xCC0000);
    frames_from(r, 33);
    for (uint16_t i = 0; i < 3; ++i) {
        add_frame(r, (uint16_t)(i + 1u), k_at[i]);
    }
    picture(r, VISUAL_PLANES_23, LEFT, BOTTOM, 20, 5, 6);
    animations(r, 0x016A7C, 1, 0x016A84, 0, 0x016A86, 0);
    voice(r, 0x0F);
}

static void piece_18(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, 0x108, 20, 0, 6);
    animations(r, 0x016B04, 0, 0x016B10, 2, 0x016B16, 0);
    voice(r, 0x0D);
}

/*
 * 19: the read buffer unpacked: images 1 and 2 on page 2, image 0 on page 0
 * with its points of colour $EE cleared (the first 160 lines); all planes
 * shown, no animation.
 */
static void piece_19(v2r_ctx *r)
{
    uint32_t at = VISUAL_GVRAM;
    uint16_t word = 0;

    unpack_kept(r, V_FILE_1, false);
    draw(r, 1, 0xC80000);
    draw(r, 2, 0xCA8000);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, 0x60, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 8);
    text_window(r, 6);
    draw(r, 0, 0xC00000);
    for (unsigned i = 0; i < 0x14000; ++i, at += 2) {
        word = v2r_rd16(r, at);
        if ((word & 0xFFu) == 0xEE) {
            v2r_wr16(r, at, 0);
        }
    }
    v2r_set_a(r, 0, at);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, word);
    show(r, 0xF);
    no_animations(r);
}

/* After 4 frames, the three pictures of planes 2-3 shown 4 frames each; image 4 on page 0. */
static void flash_three_23(v2r_ctx *r)
{
    wait_frames(r, 4);
    visual_layers_off(r, 0xFFFC);
    visual_layers_on(r, 0xC);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    wait_frames(r, 4);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, 0x88);
    wait_frames(r, 4);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, 0x128);
    draw(r, 4, 0xC00000);
}

/* 20: the second kept file: a lightning, the pictures of planes 2-3 flashed twice over page 0. */
static void piece_20(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_2, false);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    draw(r, 0, 0xC00000);
    draw(r, 1, 0xC80000);
    draw(r, 2, 0xCA8000);
    draw(r, 3, 0xCD0000);
    sound(r, 0x226, 1);
    visual_frame(r);
    visual_layers_on(r, 0x3);
    flash_three_23(r);
    visual_frame(r);
    visual_layers_on(r, 0x3);
    visual_layers_off(r, 0xFFF3);
    sound(r, 0x226, 1);
    flash_three_23(r);
    wait_frames(r, 4);
    visual_layers_on(r, 0x3);
    visual_layers_off(r, 0xFFF3);
    no_animations(r);
}

/* 21: the third kept file: image 0 on page 0, all planes shown, then the text window. */
static void piece_21(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_3, false);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 0x0A);
    draw(r, 0, 0xC00000);
    show(r, 0xF);
    text_window(r, 6);
    no_animations(r);
    voice(r, 0x0B);
}

/* 22: the fourth kept file: image 0 on page 2, the wider picture of planes 2-3. */
static void piece_22(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_4, false);
    draw(r, 0, 0xC80000);
    picture(r, VISUAL_PLANES_23, LEFT_WIDE, TOP, 22, 0x0B, 5);
    no_animations(r);
    voice(r, 0x0D);
}

/* 23: the fifth kept file: image 0 on page 2, four frames; a bigger box, no text window. */
static void piece_23(v2r_ctx *r)
{
    static const uint32_t k_at[4] = {0xC00000, 0xC000D4, 0xC001A8, 0xC80320};

    unpack_kept(r, V_FILE_5, false);
    begin(r);
    draw(r, 0, 0xC80000);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 4; ++i) {
        add_frame(r, (uint16_t)(i + 1u), k_at[i]);
    }
    visual_scroll(r, VISUAL_PLANES_23, 0xFFC8, 0xFFF4);
    visual_bg_scroll(r, 0xFFC8, 0xFFF4);
    visual_bg_fill(r, 25, 12, 0x101);
    visual_palette(r, P, 0x0C);
    visual_text_reset(r, P);
    show(r, 0xC);
    animations(r, 0x016B1A, 0, 0x016B1C, 12, 0x016B26, 0);
    voice(r, 0x0F);
}

/* 24: ACT5_14: image 0 on page 2, twenty animation frames. */
static void piece_24(v2r_ctx *r)
{
    static const uint32_t k_at[20] = {
        0xCA8000, 0xCA8080, 0xCA8100, 0xCA8180, 0xCA8200, 0xCA8280, 0xCA8300,
        0xCC0000, 0xCC0080, 0xCC0100, 0xCC0180, 0xCC0200, 0xCC0280, 0xCA8300,
        0xC80380, 0xC92380, 0xCA4380, 0xCB6380, 0xC00380, 0xC12380,
    };

    read_and_unpack(r, F_ACT5_14);
    begin(r);
    draw(r, 0, 0xC80000);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 20; ++i) {
        add_frame(r, (uint16_t)(i + 1u), k_at[i]);
    }
    visual_scroll(r, VISUAL_PLANES_23, 0xFFDC, TOP);
    visual_bg_scroll(r, 0xFFDC, TOP);
    visual_bg_fill(r, 27, 10, 0x101);
    visual_palette(r, P, 0x0D);
    text_window(r, 6);
    show(r, 0xC);
    animations(r, 0x016B28, 0, 0x016B2A, 12, 0x016B48, 12);
    voice(r, 0x0F);
}

/* 25: ACT5_15: image 0 on page 2, the wider picture of planes 2-3 from y $48. */
static void piece_25(v2r_ctx *r)
{
    read_and_unpack(r, F_ACT5_15);
    draw(r, 0, 0xC80000);
    picture(r, VISUAL_PLANES_23, LEFT_WIDE, 0x48, 22, 0x0E, 5);
    animations(r, 0x016B28, 8, 0x016B2A, 0, 0x016B48, 0);
    voice(r, 0x0F);
}

/* 26: images 1-4 on pages 0 and 1, image 0 on page 2 and three frames; all planes shown. */
static void piece_26(v2r_ctx *r)
{
    static const uint32_t k_at[3] = {0xC80280, 0xCA8280, 0xCD0280};

    draw(r, 1, 0xC00000);
    draw(r, 2, 0xC00200);
    draw(r, 3, 0xC40000);
    draw(r, 4, 0xC40200);
    begin(r);
    text_window(r, 6);
    draw(r, 0, 0xC80000);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 3; ++i) {
        add_frame(r, (uint16_t)(i + 5u), k_at[i]);
    }
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 0x10);
    show(r, 0xF);
    animations(r, 0x016B56, 3, 0x016B60, 3, 0x016B6C, 0);
    voice(r, 0x0D);
}

/* 27: the read buffer unpacked: images 0 and 1 on pages 2 and 3, the wider picture. */
static void piece_27(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_1, true);
    begin(r);
    draw(r, 0, 0xC80000);
    draw(r, 1, 0xCC0000);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, TOP);
    visual_bg_scroll(r, LEFT_WIDE, TOP);
    box(r, 22);
    visual_palette(r, P, 0x11);
    text_window(r, 5);
    show(r, 0xC);
    sound(r, 0x22A, 1);
    no_animations(r);
    voice(r, 0x0F);
}

/* 28: a flip-book of images 0 to 8 on page 0, a half drawn while the other is shown. */
static void piece_28(v2r_ctx *r)
{
    static const struct {
        uint16_t shown; /* the y scroll shown first */
        uint16_t image;
        uint32_t to;
    } k_pages[7] = {
        {BOTTOM, 2, 0xC00000}, {TOP, 3, 0xC00000},    {TOP, 4, 0xC40000}, {BOTTOM, 5, 0xC00000},
        {TOP, 6, 0xC40000},    {BOTTOM, 7, 0xC00000}, {TOP, 8, 0xC40000},
    };

    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    visual_text_reset(r, P);
    box(r, 20);
    visual_palette(r, P, 0x12);
    sound(r, 0x22E, 1);
    draw(r, 0, 0xC00000);
    show(r, 0x3);
    draw(r, 1, 0xC40000);
    for (unsigned i = 0; i < 7; ++i) {
        visual_frame(r);
        visual_scroll(r, VISUAL_PLANES_01, LEFT, k_pages[i].shown);
        draw(r, k_pages[i].image, k_pages[i].to);
    }
    visual_frame(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, BOTTOM);
}

/* 29: the third kept file: images 0-3 on the four pages, bands of them cleared; wider. */
static void piece_29(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_3, true);
    draw(r, 0, 0xC00000);
    draw(r, 2, 0xC80000);
    draw(r, 3, 0xCC0000);
    begin(r);
    draw(r, 1, 0xC40000);
    visual_clear(r, 0xC2A800, 0x157F);
    visual_clear(r, 0xC6A800, 0x157F);
    visual_clear(r, 0xCAA800, 0x157F);
    visual_clear(r, 0xCEA800, 0x157F);
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, 0xFF92);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, 0xFF92);
    visual_bg_scroll(r, LEFT_WIDE, TOP);
    box(r, 22);
    visual_palette(r, P, 0x13);
    text_window(r, 5);
    show(r, 0x3);
    no_animations(r);
    voice(r, 0x0F);
}

/* 30: images 0-3 on the four pages, planes 0-1 shown. */
static void piece_30(v2r_ctx *r)
{
    begin(r);
    draw(r, 0, 0xC00000);
    draw(r, 1, 0xC40000);
    draw(r, 2, 0xC80000);
    draw(r, 3, 0xCC0000);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 0x14);
    text_window(r, 6);
    show(r, 0x3);
    sound(r, 0x232, 1);
    no_animations(r);
    voice(r, 0x0F);
}

/* 31: both pairs from y $48, images 0-2 on pages 0-2. */
static void piece_31(v2r_ctx *r)
{
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, 0x48);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, 0x48);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 0x15);
    text_window(r, 6);
    draw(r, 0, 0xC00000);
    draw(r, 1, 0xC40000);
    draw(r, 2, 0xC80000);
    show(r, 0x3);
    no_animations(r);
    voice(r, 0x0C);
}

/* 32: a slow flip-book of images 0 to 5 on page 0, 9 frames each. */
static void piece_32(v2r_ctx *r)
{
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 0x16);
    text_window(r, 6);
    sound(r, 0x22E, 1);
    draw(r, 0, 0xC00000);
    show(r, 0x3);
    for (uint16_t image = 1; image <= 5; ++image) {
        const bool bottom = (image & 1u) != 0;

        wait_frames(r, 9);
        draw(r, image, bottom ? 0xC40000 : 0xC00000);
        visual_scroll(r, VISUAL_PLANES_01, LEFT, bottom ? BOTTOM : TOP);
    }
    no_animations(r);
    voice(r, 0x0F);
}

/* 33: ACT5_24 read (kept), the third kept file unpacked: a quick flip-book of images 0-3. */
static void piece_33(v2r_ctx *r)
{
    read_to(r, F_ACT5_24, V_FILE_1);
    unpack_kept(r, V_FILE_3, false);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 0x17);
    text_window(r, 6);
    draw(r, 0, 0xC00000);
    sound(r, 0x22F, 1);
    show(r, 0x3);
    for (uint16_t image = 1; image <= 3; ++image) {
        const bool bottom = (image & 1u) != 0;

        visual_frame(r);
        draw(r, image, bottom ? 0xC40000 : 0xC00000);
        visual_scroll(r, VISUAL_PLANES_01, LEFT, bottom ? BOTTOM : TOP);
    }
    voice(r, 0x0F);
}

/* 34: the read buffer unpacked: image 0 on page 3, images 1-4 down pages 0 and 1. */
static void piece_34(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_1, false);
    draw(r, 0, 0xCC0000);
    begin(r);
    draw(r, 1, 0xC00000);
    draw(r, 2, 0xC28000);
    draw(r, 3, 0xC50000);
    draw(r, 4, 0xC78000);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, BOTTOM);
    visual_bg_scroll(r, LEFT, TOP);
    box(r, 20);
    visual_palette(r, P, 0x18);
    text_window(r, 6);
    show(r, 0xF);
    no_animations(r);
    voice(r, 0x0F);
}

/* 37, 36: the text window and the animations. */
static void piece_37(v2r_ctx *r)
{
    text_window(r, 6);
    animations(r, 0x016B72, 2, 0x016B78, 0, 0x016B7A, 0);
    voice(r, 0x0D);
}

static void piece_36(v2r_ctx *r)
{
    text_window(r, 6);
    animations(r, 0x016B7C, 2, 0x016B82, 0, 0x016B84, 0);
    voice(r, 0x0C);
}

/* 35: planes 2-3 alone from y $48, palette $19, then as 37 (the game runs on into it). */
static void piece_35(v2r_ctx *r)
{
    visual_frame(r);
    visual_layers_off(r, 0xFFFC);
    visual_layers_on(r, 0xC);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, 0x48);
    visual_palette(r, P, 0x19);
    piece_37(r);
}

/* 38: a flip-book of images 0 to 4 on page 0, one a frame. */
static void piece_38(v2r_ctx *r)
{
    begin(r);
    visual_palette(r, P, 0x1A);
    text_window(r, 6);
    draw(r, 0, 0xC00000);
    visual_frame(r);
    visual_layers_on(r, 0x3);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    draw(r, 1, 0xC40000);
    for (uint16_t image = 2; image <= 4; ++image) {
        const bool shown_bottom = (image & 1u) == 0;

        visual_frame(r);
        visual_scroll(r, VISUAL_PLANES_01, LEFT, shown_bottom ? BOTTOM : TOP);
        if (image == 2) {
            sound(r, 0x233, 1);
        }
        draw(r, image, shown_bottom ? 0xC00000 : 0xC40000);
    }
    visual_frame(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    no_animations(r);
    voice(r, 0x0C);
}

/* 51: planes 2-3 of the second half, palette $1B (no BG scroll). */
static void piece_51(v2r_ctx *r)
{
    begin(r);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, BOTTOM);
    visual_palette(r, P, 0x1B);
    text_window(r, 6);
    show(r, 0xC);
    animations(r, 0x016B86, 2, 0x016B92, 4, 0x016B9C, 8);
    voice(r, 0x0C);
}

/* 39: the read buffer unpacked: image 0 on page 3, eleven frames; then as 51. */
static void piece_39(v2r_ctx *r)
{
    static const uint32_t k_at[11] = {0xCC02F8, 0xCCC2F8, 0xCD82F8, 0xCE42F8, 0xCF02F8, 0xCE8000,
                                      0xCC0280, 0xCC8280, 0xCD0280, 0xCD8280, 0xCE8140};

    unpack_kept(r, V_FILE_1, false);
    draw(r, 0, 0xCC0000);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 11; ++i) {
        add_frame(r, (uint16_t)(i + 1u), k_at[i]);
    }
    piece_51(r);
}

/*
 * 40: the second kept file: page 0 cleared, images 0 and 1 on pages 2 and 1,
 * three frames added where the last ones ended (A6 not set again).
 */
static void piece_40(v2r_ctx *r)
{
    static const uint32_t k_at[3] = {0xC80280, 0xC90280, 0xCA0280};

    unpack_kept(r, V_FILE_2, false);
    visual_clear(r, 0xC00000, 0x3FFF);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, BOTTOM);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, 0x48);
    visual_palette(r, P, 0x1C);
    text_window(r, 6);
    draw(r, 0, 0xC80000);
    draw(r, 1, 0xC40000);
    for (uint16_t i = 0; i < 3; ++i) {
        add_frame(r, (uint16_t)(i + 2u), k_at[i]);
    }
    show(r, 0xF);
    no_animations(r);
    voice(r, 0x0C);
}

static void piece_41(v2r_ctx *r)
{
    begin(r);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    visual_palette(r, P, 0x1C);
    text_window(r, 6);
    show(r, 0xC);
    animations(r, 0x016BA8, 4, 0x016BB0, 0, 0x016BB2, 0);
    voice(r, 0x0D);
}

/* 42, 44, 45: a file of act 4 or 5 unpacked, its image 0 on page 2, no text window, no BG. */
static void picture_without_text(v2r_ctx *r, uint32_t name, uint16_t x, uint16_t box_width,
                                 uint16_t palette, bool image_3)
{
    load_pictures(r, name, false);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_23, x, 0xFFD8);
    visual_bg_scroll(r, x, 0xFFD8);
    box(r, box_width);
    visual_palette(r, P, palette);
    visual_text_reset(r, P);
    draw(r, 0, 0xC80000);
    if (image_3) {
        draw(r, 3, 0xC80000);
    }
    visual_frame(r);
    visual_layers_on(r, 0xC);
    no_animations(r);
}

static void piece_42(v2r_ctx *r)
{
    picture_without_text(r, F_ACT4_8, LEFT_WIDE, 23, 0x26, false);
    voice(r, 0x0B);
}

static void piece_44(v2r_ctx *r)
{
    picture_without_text(r, F_ACT5_6, LEFT, 20, 0x24, true);
    voice(r, 0x0B);
}

static void piece_45(v2r_ctx *r)
{
    picture_without_text(r, F_ACT4_9, LEFT_WIDE, 23, 0x25, false);
    voice(r, 0x0F);
}

/* 52: planes 0-1, palette $1D. */
static void piece_52(v2r_ctx *r)
{
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    visual_palette(r, P, 0x1D);
    box(r, 20);
    text_window(r, 6);
    show(r, 0x3);
    animations(r, 0x016BB4, 2, 0x016BC4, 1, 0x016BCA, 4);
    voice(r, 0x0D);
}

/*
 * 43: the third kept file: image 0 on page 0, eleven frames added where the
 * last ones ended (A6 not set again); then as 52 (the game runs on into it).
 */
static void piece_43(v2r_ctx *r)
{
    static const uint32_t k_at[11] = {0xC00280, 0xC10280, 0xC20280, 0xC30280, 0xC28000, 0xC28080,
                                      0xC28100, 0xC28180, 0xC28200, 0xC32000, 0xC32080};

    unpack_kept(r, V_FILE_3, false);
    visual_frame(r);
    visual_text_reset(r, P);
    visual_layers_off(r, 0xFFF0);
    draw(r, 0, 0xC00000);
    for (uint16_t i = 0; i < 11; ++i) {
        add_frame(r, (uint16_t)(i + 1u), k_at[i]);
    }
    piece_52(r);
}

static void piece_46(v2r_ctx *r)
{
    picture(r, VISUAL_PLANES_01, LEFT, TOP, 20, 0x1D, 6);
    animations(r, 0x016BD4, 2, 0x016BDE, 0, 0x016BE2, 0);
    voice(r, 0x0D);
}

/* 47: the fourth kept file: image 0 on page 3, planes 2-3 of the second half. */
static void piece_47(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_4, false);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, BOTTOM);
    visual_palette(r, P, 0x1B);
    text_window(r, 6);
    draw(r, 0, 0xCC0000);
    show(r, 0xC);
    animations(r, 0x016BE4, 2, 0x016BF0, 0, 0x016BF4, 0);
    voice(r, 0x0C);
}

/* 48, 49: as 51 with other animations. */
static void second_half_23(v2r_ctx *r, uint32_t a, uint32_t b, uint32_t c)
{
    begin(r);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, BOTTOM);
    visual_palette(r, P, 0x1B);
    text_window(r, 6);
    show(r, 0xC);
    animations(r, a, 2, b, 0, c, 0);
    voice(r, 0x0C);
}

static void piece_48(v2r_ctx *r)
{
    second_half_23(r, 0x016BF6, 0x016C02, 0x016C06);
}

static void piece_49(v2r_ctx *r)
{
    second_half_23(r, 0x016C08, 0x016C14, 0x016C18);
}

/*
 * 50: ACT5_31, the music faded out, the screen faded to black; images 0-4
 * flipped on page 0, images 5-7 on pages 1-3 dissolved one after the other
 * into page 0 (palettes 1 to 4), page 0 then dissolved into colour $4B. The
 * registers are kept.
 */
static void piece_50(v2r_ctx *r)
{
    static const uint32_t k_from[3] = {0xC40000, 0xC80000, 0xCC0000};
    const registers kept = keep_registers(r);
    uint32_t offsets = T_DISSOLVE;

    read_for_text_vram(r, F_ACT5_31, false);
    sound_command(r, 0xFFFFFFF5u, 12);
    visual_unpack(r, &k_scene);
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
    } while (dbra(r, 7));

    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, 0xFFF0);
    visual_bg_scroll(r, LEFT, 0xFFF0);
    visual_palette(r, P, 1);
    visual_bg_fill(r, 20, 14, 0x101);
    draw(r, 0, 0xC00000);
    draw(r, 0, 0xC40000);
    show(r, 0x3);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, 0xFFF0);
    draw(r, 1, 0xC40000);
    for (uint16_t image = 2; image <= 5; ++image) {
        const bool bottom = (image & 1u) != 0;

        wait_frames(r, 9);
        visual_scroll(r, VISUAL_PLANES_01, LEFT, bottom ? 0xFFF0 : 0x00F0);
        draw(r, image, bottom ? 0xC40000 : 0xC00000);
    }
    draw(r, 6, 0xC80000);
    draw(r, 7, 0xCC0000);
    for (unsigned i = 0; i < 3; ++i) {
        v2r_wr32(r, V_DISSOLVE_FROM, k_from[i]);
        v2r_wr32(r, V_DISSOLVE_TO, 0xC00000);
        v2r_set_d(r, 6, i + 1u);
        v2r_set_d(r, 7, i + 2u);
        dissolve(r);
    }
    for (unsigned step = 0; step < 16; ++step, offsets += 2) {
        wait_frames(r, 4);
        dissolve_step(r, v2r_rd32(r, V_DISSOLVE_FROM), v2r_rd32(r, V_DISSOLVE_TO),
                      v2r_rd16(r, offsets), true);
    }
    animations(r, L_NONE_A, 2, L_NONE_B, 0, L_NONE_C, 0);
    voice(r, 0x0D);
    put_back_registers(r, &kept);
}

/*
 * 53: ACT5_32: images 0 and 1 on pages 2 and 3, music $11, planes 2-3
 * flashing; ACT5_33 read (kept), images 2 to 11 played at the middle of the
 * screen.
 */
static void piece_53(v2r_ctx *r)
{
    load_pictures(r, F_ACT5_32, false);
    visual_vdisp(r, 0, 0);
    sound_command(r, 0x11, 0);
    draw(r, 0, 0xC80000);
    draw(r, 1, 0xCC0000);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, BOTTOM);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    visual_palette(r, P, 0x1E);
    box(r, 20);
    visual_clear(r, 0xC40000, 0x27FF);
    show(r, 0xF);
    v2r_wr16(r, V_PHASE, 0);
    visual_vdisp(r, H_FLASH_23, 2);
    read_for_text_vram(r, F_ACT5_33, false);
    sound(r, 0x231, 1);
    play(r, 2, 0x0C, 0xC478C8);
}

/*
 * 54: the read buffer (ACT5_33) unpacked, images 0-4 on the pages, a
 * rectangle of page 2 made colour $3F; the mode 256 dots wide, the six
 * pictures shown in turn by the frame interrupt.
 */
static void piece_54(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_1, false);
    visual_vdisp(r, 0, 0);
    begin(r);
    visual_bg_off(r);
    draw(r, 0, 0xC00000);
    draw(r, 1, 0xC001A4);
    draw(r, 2, 0xC32000);
    draw(r, 3, 0xC321A4);
    draw(r, 4, 0xC80000);
    fill_rectangle(r, 0xC801A4, 200, 30, 0x3F3F3F3F);
    narrow_mode(r);
    visual_scroll(r, VISUAL_PLANES_01, 0xFFE8, 0xFFF0);
    visual_scroll(r, VISUAL_PLANES_23, 0xFFE8, 0xFFF0);
    visual_bg_scroll(r, 0xFFE8, 0xFFF0);
    visual_bg_fill(r, 26, 25, 0x104);
    visual_palette(r, P, 0x1F);
    show(r, 0x3);
    v2r_wr16(r, V_PHASE, 0);
    visual_vdisp(r, H_SIX_PICTURES, 8);
}

/* 55: ACT5_32 again in the usual mode, planes 2-3 flashing, images 2 to 11 played. */
static void piece_55(v2r_ctx *r)
{
    load_pictures(r, F_ACT5_32, false);
    visual_vdisp(r, 0, 0);
    begin(r);
    usual_mode(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, BOTTOM);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    visual_palette(r, P, 0x1E);
    box(r, 20);
    draw(r, 0, 0xC80000);
    draw(r, 1, 0xCC0000);
    visual_clear(r, 0xC40000, 0x27FF);
    show(r, 0xF);
    v2r_wr16(r, V_PHASE, 0);
    visual_vdisp(r, H_FLASH_23, 2);
    wait_frames(r, 0x3B);
    sound(r, 0x231, 1);
    play(r, 2, 0x0C, 0xC478C8);
}

/* 56: ACT5_34: images 0-3 on the pages, the wider picture swaying (a list of y). */
static void piece_56(v2r_ctx *r)
{
    load_pictures(r, F_ACT5_34, false);
    visual_vdisp(r, 0, 0);
    begin(r);
    visual_bg_off(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, BOTTOM);
    visual_bg_scroll(r, LEFT_WIDE, TOP);
    visual_palette(r, P, 0x20);
    box(r, 22);
    draw(r, 0, 0xCC0000);
    draw(r, 1, 0xC00000);
    draw(r, 2, 0xC28000);
    draw(r, 3, 0xC50000);
    show(r, 0xF);
    v2r_wr32(r, V_LIST, T_SWAYING);
    v2r_wr32(r, V_LIST_START, T_SWAYING);
    visual_vdisp(r, H_SCROLL_FROM_LIST, 2);
    sound(r, 0x230, 1);
}

/* 57: as 53, ACT5_35 read (kept) instead of ACT5_33, without the music. */
static void piece_57(v2r_ctx *r)
{
    load_pictures(r, F_ACT5_32, false);
    visual_vdisp(r, 0, 0);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT, BOTTOM);
    visual_scroll(r, VISUAL_PLANES_23, LEFT, TOP);
    visual_bg_scroll(r, LEFT, TOP);
    visual_palette(r, P, 0x1E);
    box(r, 20);
    draw(r, 0, 0xC80000);
    draw(r, 1, 0xCC0000);
    visual_clear(r, 0xC40000, 0x27FF);
    show(r, 0xF);
    v2r_wr16(r, V_PHASE, 0);
    visual_vdisp(r, H_FLASH_23, 2);
    read_for_text_vram(r, F_ACT5_35, false);
    sound(r, 0x231, 1);
    play(r, 2, 0x0C, 0xC478C8);
}

/* 58: the read buffer (ACT5_35) unpacked, images 0-4 on the pages, five pictures in turn. */
static void piece_58(v2r_ctx *r)
{
    unpack_kept(r, V_FILE_1, false);
    visual_vdisp(r, 0, 0);
    begin(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, TOP);
    visual_scroll(r, VISUAL_PLANES_23, LEFT_WIDE, TOP);
    visual_bg_scroll(r, LEFT_WIDE, TOP);
    visual_palette(r, P, 0x21);
    box(r, 22);
    draw(r, 0, 0xC00000);
    draw(r, 1, 0xC28000);
    draw(r, 2, 0xC50000);
    draw(r, 3, 0xC80000);
    draw(r, 4, 0xCA8000);
    show(r, 0x3);
    v2r_wr16(r, V_PHASE, 0);
    visual_vdisp(r, H_FIVE_PICTURES, 8);
}

/*
 * 59: ACT5_36: page 0 cleared and page 2 made colour $41 (the low byte of
 * each word: MOVEP), images 11 and 12 at the top of page 0, its top half
 * copied upside down below, images 0 and 1 on page 2; both pairs rising
 * (frame interrupt), images 1-5 and 6-10 played meanwhile until they stop.
 */
static void piece_59(v2r_ctx *r)
{
    load_pictures(r, F_ACT5_36, false);
    visual_vdisp(r, 0, 0);
    begin(r);
    visual_bg_off(r);
    visual_scroll(r, VISUAL_PLANES_01, LEFT_WIDE, TOP);
    visual_scroll(r, VISUAL_PLANES_23, 0xFF50, 0xE0);
    visual_bg_scroll(r, LEFT_WIDE, TOP);
    box(r, 23);
    visual_palette(r, P, 0x22);

    v2r_set_d(r, 1, 0);
    v2r_set_d(r, 2, 0x41414141);
    for (uint32_t i = 1; i < 0x80000; i += 2) {
        v2r_wr8(r, VISUAL_GVRAM + i, 0);
        v2r_wr8(r, 0xC80000 + i, 0x41);
    }
    v2r_set_a(r, 0, 0xC80000);
    v2r_set_a(r, 1, 0xD00000);
    v2r_set_d16(r, 0, 0xFFFF);
    draw_at(r, 0x0B, 0xC00000);
    draw_at(r, 0x0C, 0xC00220);

    for (unsigned line = 0; line < 256; ++line) {
        const uint32_t from = 0xC40000 - (line + 1u) * VISUAL_LINE;
        const uint32_t to = 0xC40000 + line * VISUAL_LINE;

        for (unsigned i = 0; i < 0x61; ++i) {
            v2r_wr16(r, to + 0x220 + 2u * i, v2r_rd16(r, from + 0x220 + 2u * i));
            v2r_wr16(r, to + 2u * i, v2r_rd16(r, from + 2u * i));
        }
    }
    v2r_set_a(r, 0, 0xC00000);
    v2r_set_a(r, 1, 0xC80000);
    v2r_set_a(r, 2, 0xC00000 + 2u * 0x61);
    v2r_set_a(r, 3, 0xC40000 + 255u * VISUAL_LINE + 2u * 0x61);
    v2r_set_d16(r, 0, 0xFFFF);
    v2r_set_d16(r, 1, 0xFFFF);
    draw_at(r, 0, 0xCA0000);
    draw_at(r, 1, 0xC80020);

    show(r, 0xF);
    v2r_wr16(r, V_PHASE, 0);
    v2r_wr16(r, V_SCROLL, 0xFE80);
    v2r_wr16(r, V_SCROLL_2, 0x0E00);
    visual_vdisp(r, H_RISE_BOTH, 1);
    v2r_set_d(r, 7, 1);
    do {
        const uint16_t before = v2r_rd16(r, V_SCROLL_2);

        visual_frame(r);
        draw_at(r, (uint16_t)v2r_d(r, 7), 0xC80020);
        visual_frame(r);
        draw_at(r, (uint16_t)(v2r_d(r, 7) + 5u), 0xCAB400);
        v2r_set_d16(r, 7, (uint16_t)(v2r_d(r, 7) + 1u));
        if ((uint16_t)v2r_d(r, 7) == 6) {
            v2r_set_d(r, 7, 1);
        }
        if (v2r_rd16(r, V_SCROLL_2) == before) {
            v2r_wait_for_interrupt(r); /* two frames and no interrupt: running alone */
        }
    } while (v2r_rd16(r, V_SCROLL_2) != 0xFE80);
}

/*
 * 60: ACT5_33 again: as 54 with six animation frames, the text window in
 * the left half, and animations.
 */
static void piece_60(v2r_ctx *r)
{
    static const uint32_t k_at[6] = {0xC00348, 0xC19348, 0xC32348, 0xC4B348, 0xC64348, 0xC7D348};

    load_pictures(r, F_ACT5_33, false);
    visual_vdisp(r, 0, 0);
    begin(r);
    visual_bg_off(r);
    fill_rectangle(r, 0xC801A4, 200, 30, 0x3F3F3F3F);
    draw(r, 0, 0xC00000);
    draw(r, 1, 0xC001A4);
    draw(r, 2, 0xC32000);
    draw(r, 3, 0xC321A4);
    draw(r, 4, 0xC80000);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 6; ++i) {
        add_frame(r, (uint16_t)(i + 5u), k_at[i]);
    }
    narrow_mode(r);
    visual_scroll(r, VISUAL_PLANES_01, 0xFFE8, 0xFFF0);
    visual_scroll(r, VISUAL_PLANES_23, 0xFFE8, 0xFFF0);
    visual_bg_scroll(r, 0xFFE8, 0xFFF0);
    visual_bg_fill(r, 26, 25, 0x104);
    visual_palette(r, P, 0x1F);
    visual_text_reset(r, P);
    visual_text_window(r, P, 1, 14, 16, 15);
    show(r, 0x3);
    v2r_wr16(r, V_PHASE, 0);
    visual_vdisp(r, H_SIX_PICTURES, 8);
    animations(r, 0x016C1A, 2, 0x016C26, 6, 0x016C2E, 0);
    voice(r, 0x0D);
}

static const visual_piece k_set_pieces[61] = {
    {0x00966C, piece_0},  {0x00979C, piece_1},  {0x0099FC, piece_2},  {0x009B2C, piece_3},
    {0x009CCA, piece_4},  {0x009DF0, piece_5},  {0x009F16, piece_6},  {0x00A046, piece_7},
    {0x00A16C, piece_8},  {0x00A362, piece_9},  {0x0098CC, piece_10}, {0x00A488, piece_11},
    {0x00A640, piece_12}, {0x00A93E, piece_13}, {0x00AA6E, piece_14}, {0x00AB9E, piece_15},
    {0x00AD1A, piece_16}, {0x00AE84, piece_17}, {0x00B02A, piece_18}, {0x00B15A, piece_19},
    {0x00B31C, piece_20}, {0x00B6A4, piece_21}, {0x00B7FC, piece_22}, {0x00B954, piece_23},
    {0x00BB14, piece_24}, {0x00BED6, piece_25}, {0x00C03A, piece_26}, {0x00C258, piece_27},
    {0x00C3D4, piece_28}, {0x00C6DC, piece_29}, {0x00C8F4, piece_30}, {0x00CAA4, piece_31},
    {0x00CC36, piece_32}, {0x00CF66, piece_33}, {0x00D15E, piece_34}, {0x00D32E, piece_35},
    {0x00D418, piece_36}, {0x00D37A, piece_37}, {0x00D4B6, piece_38}, {0x00D6FA, piece_39},
    {0x00D978, piece_40}, {0x00DB4C, piece_41}, {0x00DC52, piece_42}, {0x00DD98, piece_43},
    {0x00E05C, piece_44}, {0x00E1B8, piece_45}, {0x00E2FE, piece_46}, {0x00E42E, piece_47},
    {0x00E55C, piece_48}, {0x00E662, piece_49}, {0x00E768, piece_50}, {0x00D872, piece_51},
    {0x00DF2C, piece_52}, {0x00EB9A, piece_53}, {0x00ED20, piece_54}, {0x00EF06, piece_55},
    {0x00F0FA, piece_56}, {0x00F25A, piece_57}, {0x00F3DA, piece_58}, {0x00F526, piece_59},
    {0x00F780, piece_60},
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

/* A byte of the script made a word of the scene's (MOVEQ #0, MOVE.B, MOVE.W). */
static void script_word(v2r_ctx *r, uint32_t word)
{
    v2r_set_d(r, 0, visual_script_byte(r));
    v2r_wr16(r, word, (uint16_t)v2r_d(r, 0));
}

/*
 * A step of the script (A5): commands until a character is written (D0 = 0)
 * or the scene ends (D0 = -1). D7 is left with the frames to wait before the
 * next step. Besides the letters of all players: b and c stop animations B
 * and C, Y sound $27F, m and n (a byte) the waits after a character and
 * after a punctuation mark, y (a byte) the speed of a frame interrupt's
 * scroll, Z the palette of 'z' shown now and its delayed palette started, V
 * the sound effect of 'v', z (3 bytes) the delay and the two palettes, v (a
 * byte) the effect.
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
        case 'b':
            v2r_wr16(r, k_scene.index + 2, 0);
            v2r_wr16(r, k_scene.running + 2, 0);
            continue;
        case 'c':
            v2r_wr16(r, k_scene.index + 4, 0);
            v2r_wr16(r, k_scene.running + 4, 0);
            continue;
        case 'Y':
            sound(r, 0x27F, 1);
            continue;
        case 'm':
            script_word(r, V_CHARACTER_WAIT);
            continue;
        case 'n':
            script_word(r, V_PAUSE_WAIT);
            continue;
        case 'y':
            script_word(r, V_SPEED);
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
            v2r_set_d(r, 1, 1);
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
            script_word(r, V_EFFECT);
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

/*
 * The overlay's start ($8000): the scene prepared, then played (visual.h).
 * The palettes unpacked from ACT5_PAL; ACT5_1, ACT4_9, ACT5_2, ACT5_3 and
 * ACT5_4 unpacked in text VRAM in turn, each drawn: its first image at its
 * place in the pages (but for ACT5_2), the next as animation frames out of
 * sight (five of ACT5_1's eight lines shorter than drawn); ACT5_5 unpacked,
 * the pictures of the first set piece; ACT5_6 read into the buffer, kept
 * packed; the waits after a character of the dialogue 8 and 21 frames.
 */
static void program(v2r_ctx *r)
{
    static const uint32_t k_frames_1[5] = {0xC002C8, 0xC0C2C8, 0xC182C8, 0xC242C8, 0xC302C8};
    static const uint32_t k_frames_1_cut[5] = {0xC00280, 0xC0A280, 0xC14280, 0xC1E280,
                                               0xC28280};
    static const uint32_t k_frames_1_end[14] = {0xC28000, 0xC28140, 0xC34000, 0xC340EE, 0xC341DC,
                                                0xC3C2C8, 0xC482C8, 0xC43A80, 0xC4DA80, 0xC57A80,
                                                0xC61A80, 0xC6BA80, 0xC542C8, 0xC602C8};
    static const uint32_t k_frames_act4_9[6] = {0xC802FA, 0xC8CEFA, 0xC99AFA,
                                                0xCAA800, 0xCAA8A2, 0xCAA944};
    static const uint32_t k_frames_2[3] = {0xCA66FA, 0xCB32FA, 0xCAA9E8};
    static const uint32_t k_frames_3[3] = {0xCC0280, 0xCC8280, 0xCD0280};
    static const uint32_t k_frames_4[2] = {0xC70000, 0xC70080};

    visual_language_begin(r, 5);
    v2r_wr32(r, V_FILE_1, v2r_a(r, 0));
    v2r_wr16(r, READER_DRIVE, 0);
    v2r_call(r, OPEN);
    v2r_call(r, LZSS_FILL);
    v2r_call(r, BEGINS);
    visual_text_reset(r, P);
    read_to(r, F_ACT5_PAL, V_FILE_1);
    v2r_set_a(r, 2, P->palettes);
    visual_unpack(r, &k_scene);
    load_pictures(r, F_ACT5_1, true);
    visual_frame(r);
    visual_layers_off(r, 0xFFF0);
    visual_bg_off(r);
    visual_clear_graphics(r);
    draw(r, 0, 0xC00000);
    visual_frames_table(r, &k_scene);
    for (uint16_t i = 0; i < 5; ++i) {
        add_frame(r, (uint16_t)(1 + i), k_frames_1[i]);
    }
    for (uint16_t i = 0; i < 5; ++i) {
        add_frame_cut(r, (uint16_t)(6 + i), k_frames_1_cut[i], 8);
    }
    for (uint16_t i = 0; i < 14; ++i) {
        add_frame(r, (uint16_t)(0xB + i), k_frames_1_end[i]);
    }
    load_pictures(r, F_ACT4_9, true);
    draw(r, 0, 0xC80000);
    for (uint16_t i = 0; i < 6; ++i) {
        add_frame(r, (uint16_t)(1 + i), k_frames_act4_9[i]);
    }
    load_pictures(r, F_ACT5_2, true);
    for (uint16_t i = 0; i < 3; ++i) {
        add_frame(r, i, k_frames_2[i]);
    }
    load_pictures(r, F_ACT5_3, true);
    draw(r, 0, 0xCC0000);
    for (uint16_t i = 0; i < 3; ++i) {
        add_frame(r, (uint16_t)(1 + i), k_frames_3[i]);
    }
    load_pictures(r, F_ACT5_4, true);
    draw(r, 0, 0xC48000);
    for (uint16_t i = 0; i < 2; ++i) {
        add_frame(r, (uint16_t)(1 + i), k_frames_4[i]);
    }
    load_pictures(r, F_ACT5_5, true);
    read_to(r, F_ACT5_6, V_FILE_1);
    v2r_wr16(r, V_CHARACTER_WAIT, 8);
    v2r_wr16(r, V_PAUSE_WAIT, 0x15);
    v2r_wr16(r, V_SPEED, 0);
    visual_play(r, &k_program);
}

/* ---------------------------------------------------------------------------------------------
 * The routines
 */

enum { STEP_BUDGET = 100000000 }; /* a step may read files and draw many pictures */

#define ROUTINE(entry, run) {"ACT5", entry, run, "act5_" #run, NULL, 0, false, 0, false, false}
#define BIG(entry, run)                                                                            \
    {"ACT5", entry, run, "act5_" #run, NULL, 0, false, STEP_BUDGET, false, false}
#define HANDLER(entry, run) {"ACT5", entry, run, "act5_" #run, NULL, 0, false, 0, true, false}

/*
 * The set pieces that start with a wait for the frame branch back to their
 * first instruction: they cannot be attached, and are compared within the
 * steps that run them; so are the effects (targets of a jump). Set pieces 54,
 * 55 and 60 set a screen mode (CRTC R20): they are never compared, nor the
 * steps that run them. The waits for the frame interrupt (effects 1, 3, 5, 7,
 * 10 and 13) get it in the comparisons; set piece 59 draws while it waits,
 * and is never compared.
 */
const v2r_routine v2_visual_act5_table[] = {
    ROUTINE(0x008000, program), /* never comparable (CRTC R20, the whole scene): skipped */
    BIG(0x008CC8, step),
    BIG(0x00A16C, piece_8),
    BIG(0x00A488, piece_11),
    BIG(0x00A640, piece_12),
    BIG(0x00AB9E, piece_15),
    BIG(0x00AD1A, piece_16),
    BIG(0x00AE84, piece_17),
    BIG(0x00B15A, piece_19),
    BIG(0x00B31C, piece_20),
    BIG(0x00B6A4, piece_21),
    BIG(0x00B7FC, piece_22),
    BIG(0x00B954, piece_23),
    BIG(0x00BB14, piece_24),
    BIG(0x00BED6, piece_25),
    BIG(0x00C03A, piece_26),
    BIG(0x00C258, piece_27),
    BIG(0x00C6DC, piece_29),
    BIG(0x00CF66, piece_33),
    BIG(0x00D15E, piece_34),
    ROUTINE(0x00D418, piece_36),
    ROUTINE(0x00D37A, piece_37),
    BIG(0x00D6FA, piece_39),
    BIG(0x00D978, piece_40),
    BIG(0x00DC52, piece_42),
    BIG(0x00DD98, piece_43),
    BIG(0x00E05C, piece_44),
    BIG(0x00E1B8, piece_45),
    BIG(0x00E42E, piece_47),
    BIG(0x00E768, piece_50),
    BIG(0x00EB9A, piece_53),
    BIG(0x00ED20, piece_54),
    BIG(0x00EF06, piece_55),
    BIG(0x00F0FA, piece_56),
    BIG(0x00F25A, piece_57),
    BIG(0x00F3DA, piece_58),
    BIG(0x00F526, piece_59),
    BIG(0x00F780, piece_60),
    BIG(0x00FAC8, dissolve),
    HANDLER(H_RISE_23, rise_23),
    HANDLER(H_FLASH_AND_SLIDE, flash_and_slide),
    ROUTINE(0x00FC18, slide_16),
    ROUTINE(0x00FC3C, slide_8),
    ROUTINE(0x00FC5E, slide_4),
    HANDLER(H_RISE_WITH_PALETTES, rise_with_palettes),
    HANDLER(H_FALL_AND_CYCLE, fall_and_cycle),
    HANDLER(H_FLASH_WIDE_23, flash_wide_23),
    HANDLER(H_FOUR_RISING, four_rising),
    ROUTINE(0x00FF50, rising_01_top),
    ROUTINE(0x00FF88, rising_01_bottom),
    ROUTINE(0x00FFC0, rising_23_top),
    ROUTINE(0x00FFF8, rising_23_bottom),
    HANDLER(H_SHOWS_FROM_LIST, shows_from_list),
    ROUTINE(0x010076, show_01_top),
    ROUTINE(0x0100A8, show_01_bottom),
    ROUTINE(0x0100DA, show_23_top),
    ROUTINE(0x01010C, show_23_bottom),
    HANDLER(H_THREE_SINKING, three_sinking),
    ROUTINE(0x01018E, sinking_01_top),
    ROUTINE(0x0101C6, sinking_01_bottom),
    ROUTINE(0x0101FE, sinking_23_top),
    HANDLER(H_CYCLE_01, cycle_01),
    HANDLER(H_DOWN_THEN_UP, down_then_up),
    HANDLER(H_FLASH_23, flash_23),
    HANDLER(H_SIX_PICTURES, six_pictures),
    ROUTINE(0x0103D4, six_0),
    ROUTINE(0x010406, six_1),
    ROUTINE(0x010438, six_2),
    ROUTINE(0x01046A, six_3),
    ROUTINE(0x01049C, six_4),
    ROUTINE(0x0104CE, six_5),
    HANDLER(H_SCROLL_FROM_LIST, scroll_from_list),
    HANDLER(H_FIVE_PICTURES, five_pictures),
    ROUTINE(0x01058A, five_0),
    ROUTINE(0x0105BC, five_1),
    ROUTINE(0x0105EE, five_2),
    ROUTINE(0x010620, five_3),
    ROUTINE(0x010652, five_4),
    HANDLER(H_RISE_BOTH, rise_both),
};

const size_t v2_visual_act5_table_count =
    sizeof v2_visual_act5_table / sizeof v2_visual_act5_table[0];

/* The set pieces that begin with a wait for the frame, compared by probes only. */
const v2r_routine v2_visual_act5_probes[] = {
    BIG(0x00966C, piece_0),  BIG(0x00979C, piece_1),  BIG(0x0099FC, piece_2),
    BIG(0x009B2C, piece_3),  BIG(0x009CCA, piece_4),  BIG(0x009DF0, piece_5),
    BIG(0x009F16, piece_6),  BIG(0x00A046, piece_7),  BIG(0x00A362, piece_9),
    BIG(0x0098CC, piece_10), BIG(0x00A93E, piece_13), BIG(0x00AA6E, piece_14),
    BIG(0x00B02A, piece_18), BIG(0x00C3D4, piece_28), BIG(0x00C8F4, piece_30),
    BIG(0x00CAA4, piece_31), BIG(0x00CC36, piece_32), BIG(0x00D32E, piece_35),
    BIG(0x00D4B6, piece_38), BIG(0x00DB4C, piece_41), BIG(0x00E2FE, piece_46),
    BIG(0x00E55C, piece_48), BIG(0x00E662, piece_49), BIG(0x00D872, piece_51),
    BIG(0x00DF2C, piece_52),
};

const size_t v2_visual_act5_probes_count =
    sizeof v2_visual_act5_probes / sizeof v2_visual_act5_probes[0];
