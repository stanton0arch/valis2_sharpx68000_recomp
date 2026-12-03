/*
 * The music mode (MMODE, an overlay of VAL1 run at $8000, game.h): its main
 * program. The picture of the mode (MUSIC.A68, its palette then a byte per
 * dot) is read, unpacked into text VRAM and shown; then, song after song, its
 * title (given by the sound driver) is written in sprites, and the controls
 * choose: down and up the next and the previous song (34 of them), either
 * trigger plays it. There is no way out of it. Unlike the game, a direction
 * held goes to one song only, then to the next ones after a pause
 * (v2_music_mode_way, game.h).
 *
 * It never returns: no comparison can follow it (it is skipped, over its
 * budget); it runs only in place of the translated code (native/rewrite.h).
 * The routines it calls are those of MMODE (the overlays' beginning, its copy
 * of the file reader, of the LZSS decoder and of the visual scenes' text).
 * Its controls are those of a menu of the game (phase.h).
 */
#include "valis2/game.h"
#include "valis2/phase.h"

enum {
    V_EFFECTS_GAME = 0x0FFFD0,  /* long: VAL1's table of the sound effects (game_flow.c) */
    V_TABLE_GAME = 0x009318,    /* long: that table, kept */
    V_TABLE_DRIVER = 0x009314,  /* long: the driver's own table, kept */
    V_SONG = 0x00931C,          /* word: the song shown, 0-$21 */
    V_FRAMES = 0x0092EA,        /* word: frames to wait */
    V_D322 = 0x00D322,          /* word: cleared at the start */
    FILE_NAME = 0x009250,       /* "MUSIC   A68" */
    TITLE_PLACES = 0x00927C,    /* for each of the title's two lines: x, y, characters - 1 */
    TITLE_PLACES_15 = 0x009288, /* the same for song $15 */
    SONGS = 0x22,
    BEGINS = 0x008256,      /* the overlays' beginning: vectors, video, palettes, mode */
    FILE_OPEN = 0x008576,   /* the reader: until the file is found */
    FILE_SIZE = 0x008596,   /* the size of the file named at A0, in D0 */
    FILE_READ = 0x0085BA,   /* until the file is read (to A2) */
    LZSS_FILL = 0x008936,   /* the decoder's template */
    LZSS_UNPACK = 0x008972, /* A1 packed, A2 out */
    TEXT_RESET = 0x008EFC,  /* the sprites of the text cleared */
    CURSOR_AT = 0x008F7A,   /* D0, D1: the place of the next character */
    CHARACTER = 0x008F88,   /* D0: a character (Shift-JIS) written in sprites, D3 and D4 its look */
    READ_CONTROLS = 0x0084F6,
    TEXT_VRAM = 0xE00000,
    GRAPHIC_PALETTE = 0xE82000,
    GRAPHIC_VRAM = 0xC00000,
    VC_R2 = 0xE82600,
    CRTC_R12 = 0xE80018, /* R12-R15: the scroll of the graphic pages */
    MFP_GPIP = 0xE88001,
    GPIP_VDISP = 0x10,
    CONTROL_NEXT = 0x02,     /* the bits READ_CONTROLS leaves in D0: down */
    CONTROL_PREVIOUS = 0x01, /* up */
    CONTROL_PLAY = 0x60      /* either trigger */
};

uint32_t v2_music_mode_way(v2_music_mode_held *held, uint32_t way)
{
    if (way != held->way) {
        held->way = way;
        held->reads = 0;
        return way;
    }
    if (way == 0 || ++held->reads < V2_MUSIC_MODE_REPEAT_DELAY) {
        return 0;
    }
    held->reads -= V2_MUSIC_MODE_REPEAT_EVERY;
    return way;
}

/* The frame waited for: the display, then the blank. */
static void wait_frame(v2r_ctx *r)
{
    while ((v2r_rd8(r, MFP_GPIP) & GPIP_VDISP) == 0) {
    }
    while ((v2r_rd8(r, MFP_GPIP) & GPIP_VDISP) != 0) {
    }
}

/* A sound driver call (TRAP #0): D0.w the command, D1 its argument. */
static void driver(v2r_ctx *r, uint16_t command, uint32_t argument)
{
    v2r_set_d16(r, 0, command);
    v2r_set_d(r, 1, argument);
    v2r_trap(r, 0);
}

/* The next character of the title (at A0, moved on) written in sprites. */
static void title_character(v2r_ctx *r)
{
    const uint32_t at = v2r_a(r, 0);
    const uint16_t character = (uint16_t)(v2r_rd8(r, at) << 8 | v2r_rd8(r, at + 1u));

    v2r_set_a(r, 0, at + 2u);
    v2r_set_d16(r, 0, character);
    v2r_set_d(r, 3, 1);
    v2r_set_d(r, 4, 2);
    v2r_call(r, CHARACTER);
}

/* A fixed character written. */
static void fixed_character(v2r_ctx *r, uint16_t character)
{
    v2r_set_d16(r, 0, character);
    v2r_set_d(r, 3, 1);
    v2r_set_d(r, 4, 2);
    v2r_call(r, CHARACTER);
}

/* A line of the title from its place in the table (A1, moved on): x, y, count - 1. */
static void title_line(v2r_ctx *r)
{
    const uint32_t place = v2r_a(r, 1);
    uint16_t count;

    v2r_set_d16(r, 0, v2r_rd16(r, place));
    v2r_set_d16(r, 1, v2r_rd16(r, place + 2u));
    v2r_set_a(r, 1, place + 4u);
    v2r_call(r, CURSOR_AT);
    count = v2r_rd16(r, place + 4u);
    v2r_set_a(r, 1, place + 6u);
    v2r_set_d16(r, 7, count);
    do {
        title_character(r);
        count = (uint16_t)(count - 1u);
        v2r_set_d16(r, 7, count);
    } while (count != 0xFFFF);
}

/*
 * The song shown: the music stopped, the song asked of the driver (which
 * gives its title in A0), its title written in two lines, then "曲" and its
 * number (eight characters of the title more).
 */
static void show_song(v2r_ctx *r)
{
    driver(r, 0x7F00, 0xFFFFFFFFu);
    driver(r, v2r_rd16(r, V_SONG), 0);
    v2r_call(r, TEXT_RESET);
    v2r_set_a(r, 1, v2r_rd16(r, V_SONG) == 0x15 ? TITLE_PLACES_15 : TITLE_PLACES);
    title_line(r);
    title_line(r);
    v2r_set_d(r, 0, 8);
    v2r_set_d(r, 1, 4);
    v2r_call(r, CURSOR_AT);
    fixed_character(r, 0x8DEC);
    fixed_character(r, 0x8BC8);
    v2r_set_d(r, 0, 0xB);
    v2r_set_d(r, 1, 4);
    v2r_call(r, CURSOR_AT);
    v2r_set_d(r, 7, 7);
    for (uint16_t count = 7; count != 0xFFFF; --count) {
        v2r_set_d16(r, 7, count);
        title_character(r);
    }
    v2r_set_d16(r, 7, 0xFFFF);
}

/* The song played (with the effects of the game for song 1), until both triggers are let go. */
static void play_song(v2r_ctx *r)
{
    v2r_set_a(r, 1, v2r_rd32(r, v2r_rd16(r, V_SONG) == 1 ? V_TABLE_GAME : V_TABLE_DRIVER));
    v2r_set_d(r, 0, 0xFFFFFFFCu); /* the table of the sound effects (A1) */
    v2r_trap(r, 0);
    driver(r, 0x7F00, 0);
    driver(r, v2r_rd16(r, V_SONG), 0);
    do {
        v2r_call(r, READ_CONTROLS);
        v2r_set_d8(r, 0, (uint8_t)(v2r_d(r, 0) & CONTROL_PLAY));
    } while ((uint8_t)v2r_d(r, 0) != 0);
}

/* The picture of the mode: its palette (256 words, as byte pairs), 8 bytes, a byte per dot. */
static void show_picture(v2r_ctx *r)
{
    uint32_t from = v2r_a(r, 2);
    uint16_t d0 = (uint16_t)v2r_d(r, 0);

    for (unsigned i = 0; i < 256; ++i) {
        d0 = (uint16_t)(v2r_rd8(r, from) << 8 | v2r_rd8(r, from + 1u));
        from += 2u;
        v2r_wr16(r, GRAPHIC_PALETTE + 2u * i, d0);
    }
    from += 8u;
    /* (The high byte of each word written is the palette's last.) */
    for (uint32_t i = 0; i < 0x20000u; ++i) {
        d0 = (uint16_t)((d0 & 0xFF00u) | v2r_rd8(r, from++));
        v2r_wr16(r, GRAPHIC_VRAM + 2u * i, d0);
    }
    v2r_set_d16(r, 0, d0);
    v2r_set_d16(r, 1, 0xFFFF);
    v2r_set_a(r, 1, GRAPHIC_VRAM + 0x40000u);
    v2r_set_a(r, 2, from);
}

/* The program: see above. */
static void music_mode(v2r_ctx *r)
{
    v2_phase_note(V2_PHASE_MENU);
    v2r_wr32(r, V_TABLE_GAME, v2r_rd32(r, V_EFFECTS_GAME));
    v2r_set_d(r, 0, 0xFFFFFFFCu); /* the driver's table of the sound effects, in D0 */
    v2r_trap(r, 0);
    v2r_wr32(r, V_TABLE_DRIVER, v2r_d(r, 0));
    v2r_set_d(r, 0, 0xFFFFFFF5u);
    v2r_set_d(r, 1, 1);
    v2r_trap(r, 0);
    v2r_call(r, BEGINS);
    wait_frame(r);
    v2r_wr16(r, VC_R2, (uint16_t)(v2r_rd16(r, VC_R2) & 0xFFF0u));
    v2r_wr16(r, V_D322, 0);
    v2r_loading_begin(r); /* the picture loaded (native/rewrite.h) */
    v2r_call(r, FILE_OPEN);
    v2r_call(r, LZSS_FILL);
    v2r_set_a(r, 0, FILE_NAME);
    v2r_set_a(r, 1, TEXT_VRAM);
    v2r_call(r, FILE_SIZE);
    v2r_set_a(r, 2, v2r_a(r, 1) + v2r_d(r, 0));
    v2r_call(r, FILE_READ);
    v2r_call(r, LZSS_UNPACK);
    v2r_set_a(r, 1, GRAPHIC_PALETTE);
    show_picture(r);
    v2r_loading_end(r);
    wait_frame(r);
    for (unsigned n = 0; n < 4; ++n) {
        v2r_wr16(r, CRTC_R12 + 2u * n, 0);
    }
    v2r_wr16(r, VC_R2, (uint16_t)(v2r_rd16(r, VC_R2) | 3u));
    v2r_wr16(r, V_SONG, 0);
    for (v2_music_mode_held held = {0, 0};;) {
        bool other = false;

        show_song(r);
        while (!other) {
            uint32_t controls;

            v2r_wr16(r, V_FRAMES, 1);
            do {
                wait_frame(r);
                v2r_wr16(r, V_FRAMES, (uint16_t)(v2r_rd16(r, V_FRAMES) - 1u));
            } while (v2r_rd16(r, V_FRAMES) != 0);
            v2r_call(r, READ_CONTROLS);
            controls = v2r_d(r, 0);
            if ((controls & CONTROL_PLAY) != 0) {
                play_song(r);
                continue;
            }
            controls = v2_music_mode_way(&held, controls & (CONTROL_NEXT | CONTROL_PREVIOUS));
            if ((controls & CONTROL_NEXT) != 0) {
                const uint16_t song = (uint16_t)(v2r_rd16(r, V_SONG) + 1u);

                v2r_wr16(r, V_SONG, song == SONGS ? 0 : song);
                other = true;
            } else if ((controls & CONTROL_PREVIOUS) != 0) {
                const uint16_t song = (uint16_t)(v2r_rd16(r, V_SONG) - 1u);

                v2r_wr16(r, V_SONG, (int16_t)song < 0 ? SONGS - 1u : song);
                other = true;
            }
        }
    }
}

const v2r_routine v2_music_mode_table[] = {
    {"MMODE", 0x008000, music_mode, "music_mode", NULL, 0, false, 0, false, false},
};

const size_t v2_music_mode_table_count = sizeof v2_music_mode_table / sizeof v2_music_mode_table[0];
