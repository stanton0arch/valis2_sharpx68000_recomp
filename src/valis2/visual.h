/*
 * The visual scenes of the acts 3 to 5: the overlays ACT3, ACT4 and ACT5.
 *
 * After the boss of acts 3, 4 and 5, VAL1 loads one of these programs at
 * $8000 and calls it ("ENTER THE VISUAL SCENE !"): each is a player of its
 * own scene, with pictures in 256 colours, animations and dialogue, that
 * returns to VAL1 at the end (or when RETURN is pressed). The three are made
 * the same way, from much the same code at other addresses:
 *  - the pictures are files of the disk (packed with LZSS, unpacked in text
 *    VRAM or in main memory), each a set of images: an image is drawn in a
 *    graphic page byte by byte (one byte per point of the 256-colour mode,
 *    the low byte of each word of graphic VRAM), at the place its header
 *    gives or at a place of the caller's choosing;
 *  - the scene is a script read character by character: letters are
 *    commands (wait, music, sound, the text window, the animations), '@' runs
 *    one of the scene's set pieces (a picture put up, its animations chosen),
 *    '*' one of its effects (pictures flipped, scrolls, frame interrupts);
 *    any other pair of bytes is a Shift-JIS character of the dialogue;
 *  - the dialogue is drawn with sprites: each character's glyph (IOCS
 *    _FNTADR) becomes a 16x16 sprite pattern, colour 1 with a shadow of
 *    colour 2 on its right, put at the cursor of the text window; the lines
 *    move up a character when the window is full;
 *  - up to three animations run at once, each a list of frames shown one
 *    after the other every few frames: a frame is a rectangle of graphic VRAM
 *    (kept out of sight when the pictures were drawn) copied onto the scene;
 *  - the palettes are those of a palette file, put in the video controller
 *    at once or faded towards black at the end.
 * The main program of each player (visual_program) prepares the scene, its
 * files read and its first pictures drawn, then plays it a frame after the
 * other: one script step when its delay has run out, the animations, the
 * wait for the frame; at the end, the screen faded to black and VAL1's given
 * back.
 */
#ifndef V2_VALIS2_VISUAL_H
#define V2_VALIS2_VISUAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native/rewrite.h"
#include "valis2/routines.h"

/* Video registers and memories. */
enum {
    VISUAL_GVRAM = 0xC00000, /* graphic VRAM: 512 words a line, $400 bytes */
    VISUAL_LINE = 0x400,     /* a line of graphic VRAM, in bytes */
    VISUAL_TEXT_VRAM = 0xE00000,
    VISUAL_CRTC_R12 = 0xE80018, /* graphic scrolls: R12/R13 x, y of plane 0... */
    VISUAL_CRTC_R16 = 0xE80020, /* ...R16/R17 those of plane 2 */
    VISUAL_PALETTE = 0xE82000,  /* graphic palette, 256 words */
    VISUAL_VC_R0 = 0xE82400,
    VISUAL_VC_R1 = 0xE82500,
    VISUAL_VC_R2 = 0xE82600, /* layers shown: bits 0-3 the graphic planes */
    VISUAL_MFP_GPIP = 0xE88001,
    VISUAL_SPRITES = 0xEB0000, /* 128 sprites of 4 words: x, y, pattern, priority */
    VISUAL_BG0_X = 0xEB0800,   /* BG0 x, y, then BG1 x, y */
    VISUAL_BG_CONTROL = 0xEB0808,
    VISUAL_PCG = 0xEB8000, /* sprite patterns, $80 bytes each */
    VISUAL_BG_DATA_1 = 0xEBE000
};

/* Where one overlay keeps the things of its player (listing addresses). */
typedef struct visual_player {
    /* Video state. */
    uint32_t video_saved;   /* words: VC R0, R1 and R2 as VAL1 left them */
    uint32_t vectors_saved; /* longs: the NMI and TRAP #8-#14 vectors of VAL1 */

    /* Palettes. */
    uint32_t palettes;  /* the palettes of the scene's palette file, 256 words each */
    uint32_t fade_out;  /* the palette shown during a fade, 256 words */
    uint32_t fade_from; /* colours faded from: green, red, blue (words), 256 of them */
    uint32_t fade_to;   /* colours faded to, likewise */

    /* Dialogue. */
    uint32_t glyph;  /* the pattern being made: left half then right half, $40 bytes each */
    uint32_t cursor; /* words: x, y (characters), the next sprite, then the window:
                        left, top, width, height */

    /* Files: the reader's directory search (files.c) and what the size routine calls. */
    uint32_t find_file;  /* finds a file in the directory copy (A0: the name) */
    uint32_t eject_wait; /* asks for the disk again when a file is not found */
} visual_player;

/* The three players (visual_player.c). */
extern const visual_player v2_visual_act3;
extern const visual_player v2_visual_act4;
extern const visual_player v2_visual_act5;

/* A set piece ('@') or an effect ('*') of a scene, by its entry in the game's tables. */
typedef struct visual_piece {
    uint32_t entry;
    void (*run)(v2r_ctx *r);
} visual_piece;

/* The script and the animations of one overlay (listing addresses). */
typedef struct visual_scene {
    const visual_player *player;
    uint32_t counter; /* word: frames left of a counted wait */
    uint32_t frames;  /* the frames of the animations, 16 bytes each */

    /* The script. */
    uint32_t delay;          /* word: frames to the next step */
    uint32_t character;      /* word: the character being written */
    uint32_t voice;          /* word: the voice of the dialogue (sound $200 + it) */
    uint32_t speaking;       /* word: set ('A'): each character is voiced and starts animation A */
    uint32_t character_wait; /* word: frames after a character (0: the player waits 8) */
    uint32_t pause_wait;     /* word: frames more after a punctuation mark (0: 21) */

    /* The three animations A, B and C (words, longs for the lists). */
    uint32_t running; /* $FFFF while it runs */
    uint32_t wait;    /* frames to its next frame */
    uint32_t period;  /* frames between two of its frames */
    uint32_t index;   /* its next frame in its list */
    uint32_t list;    /* its list of frames: a word each (frame, high byte: where), $FFFF the
                         end, $FFFE back to the first */

    /* The tables of the set pieces ('@') and the effects ('*'), and their rewrites. */
    uint32_t set_pieces, effects;
    const visual_piece *set_piece_code;
    size_t set_piece_count;

    /* What is called translated (it reads the disk). */
    uint32_t load_file; /* the file named at A0 read to A1 */

    const lzss_copy *packed; /* the overlay's LZSS decoder (A1 packed, A2 out) */
} visual_scene;

void visual_unpack(v2r_ctx *r, const visual_scene *s);

/* The first scroll register of the graphic planes 0-1 and 2-3 (visual_scroll). */
enum { VISUAL_PLANES_01 = VISUAL_CRTC_R12, VISUAL_PLANES_23 = VISUAL_CRTC_R16 };

/* What the set pieces and the effects are made of (visual_player.c). */
void visual_decode(v2r_ctx *r, uint32_t set, uint16_t image, uint32_t to);       /* at its place */
void visual_decode_frame(v2r_ctx *r, uint32_t set, uint16_t image, uint32_t to); /* at `to`, its
                                                                    frame put at A6 (16 bytes) */
void visual_frames_table(v2r_ctx *r, const visual_scene *s);                     /* A6 on it */
void visual_scroll(v2r_ctx *r, uint32_t planes, uint16_t x, uint16_t y);
void visual_bg_scroll(v2r_ctx *r, uint16_t x, uint16_t y);
void visual_clear(v2r_ctx *r, uint32_t from, uint16_t count); /* (count + 1) x 16 bytes */
void visual_layers_off(v2r_ctx *r, uint16_t kept);            /* VC R2 AND kept */
void visual_layers_on(v2r_ctx *r, uint16_t bits);             /* VC R2 OR bits */
void visual_bg_off(v2r_ctx *r);                               /* BG and sprites hidden */
void visual_bg_on(v2r_ctx *r);                                /* BG1 and sprites shown */
void visual_animations(v2r_ctx *r, const visual_scene *s, const uint32_t lists[3],
                       const uint16_t periods[3], uint16_t voice);
void visual_animations_set(v2r_ctx *r, const visual_scene *s, const uint32_t lists[3],
                           const uint16_t periods[3]); /* the voice left as it is */
void visual_load(v2r_ctx *r, const visual_scene *s, uint32_t name, uint32_t base, uint32_t set);
void visual_vdisp(v2r_ctx *r, uint32_t handler, uint8_t frames); /* the frame interrupt set,
                                                                    0: taken away */
void visual_set_piece(v2r_ctx *r, const visual_scene *s, uint8_t number);

/* The script (visual_player.c). */
uint8_t visual_script_byte(v2r_ctx *r); /* (A5)+ */
uint8_t visual_next_byte(v2r_ctx *r);   /* MOVE.B (A5)+,D0 */
bool visual_common_letter(v2r_ctx *r, const visual_scene *s, uint8_t letter);
bool visual_write_character(v2r_ctx *r, const visual_scene *s, uint8_t first); /* false: leave */

/*
 * What the scenes are made of (visual_player.c). Each does what the game's
 * routine of the same use does, registers included; the arguments are put
 * in the registers the routine takes, as the game puts them.
 */
void visual_frame(v2r_ctx *r);                                    /* the start of the next blank */
void visual_frames(v2r_ctx *r, uint32_t counter, uint16_t count); /* count frames, counted down
                                                                   in a word of memory */
void visual_bg_fill(v2r_ctx *r, uint16_t width, uint16_t height, uint16_t outside);
void visual_copy_rectangle(v2r_ctx *r); /* a frame of an animation (D0, A0, A4) */
void visual_read_input(v2r_ctx *r);     /* D0: -1 RETURN, 1 SPACE, 0 neither */
void visual_decode_image(v2r_ctx *r);   /* image D0 of A0 into A2 (D1 < 0: at A2) */
void visual_palette(v2r_ctx *r, const visual_player *p, uint16_t number);
void visual_palette_set(v2r_ctx *r, const visual_player *p); /* palette D0 */
/* Fades: colours split into those faded from or to (a palette of the file, D0, or the one
 * shown), or all made D0, D1, D2; a step of D7 (64: the colours faded to); the result shown. */
void visual_fade_split_palette_from(v2r_ctx *r, const visual_player *p);
void visual_fade_split_palette_to(v2r_ctx *r, const visual_player *p);
void visual_fade_split_shown(v2r_ctx *r, const visual_player *p);
void visual_fade_fill_from(v2r_ctx *r, const visual_player *p);
void visual_fade_fill_to(v2r_ctx *r, const visual_player *p);
void visual_fade_mix(v2r_ctx *r, const visual_player *p);
void visual_fade_show(v2r_ctx *r, const visual_player *p);
void visual_text_reset(v2r_ctx *r, const visual_player *p);
void visual_text_window(v2r_ctx *r, const visual_player *p, uint16_t left, uint16_t top,
                        uint16_t width, uint16_t height);
void visual_character(v2r_ctx *r, const visual_player *p); /* D0: the character, D3, D4 colours */
void visual_exit(v2r_ctx *r, const visual_player *p);      /* the video and vectors of VAL1 */
void visual_file_size(v2r_ctx *r, const visual_player *p); /* D0: the size of the file at A0 */

/*
 * The main program of a player, from the overlay's start ($8000), called by
 * VAL1 with a read buffer in A0. Each overlay prepares its scene its own way
 * (the screen set up, the scene's files read, its first pictures and their
 * animation frames drawn); then all three play it the same way
 * (visual_play): at each frame, the inputs read (trigger B: the next step at
 * once, trigger A: the scene left), the next script step when its delay has
 * run out, the three animations, the delayed palette, the wait for the
 * frame; at the end of the script or on trigger A, the screen faded to
 * black, VAL1's screen and vectors given back, and back to VAL1.
 */
typedef struct visual_program {
    const visual_scene *scene;
    /* The routines of each frame (visual_play calls them as the game does: v2r_call). */
    uint32_t step;        /* a script step (D0 < 0: the end; D7 its delay) */
    uint32_t read_input;  /* visual_read_input */
    uint32_t palette_set; /* palette D0 of the scene's palette file shown */
    uint32_t script;      /* the script's first byte */
    /* The palette shown after a delay ('z', 'Z'; 0 for the player that has none): */
    uint32_t palette_on;    /* word: $FFFF while it waits */
    uint32_t palette_wait;  /* word: the frames it still waits */
    uint32_t palette_later; /* word: the palette then shown */
    bool next_lists;        /* $FFFD in a list of frames: the list that follows it (ACT4, ACT5) */
    bool spread_frames;     /* a frame $FF00 or more of animations A and B: its low byte copied
                               to five places at once (ACT5) */
    unsigned act;           /* the act it follows (3-5): its script may be a language's */
} visual_program;

/*
 * The scene of an act (3-5) starts: when the language has its script
 * (lang/scripts.h), the scene plays it and draws its dialogue half-width as
 * the translation does (two characters a sprite, its own cursor); called
 * first by each program.
 */
void visual_language_begin(v2r_ctx *r, unsigned act);

/*
 * That half-width dialogue in sprites, for the ending's subtitles and ticker
 * (ending.c): the window back to the whole screen and every sprite hidden;
 * the sprites of the dialogue taken away, the cursor at the window's corner;
 * the window's corner and the cursor put at (left, top); a byte drawn, with
 * its codes (D3 the colour); the contest screen's ticker, for ever (text:
 * ASCII ended by 0, original: the original ticker for its clear number, step:
 * the screen's animation).
 */
void visual_language_reset(v2r_ctx *r);
void visual_language_clear(v2r_ctx *r);
void visual_language_at(v2r_ctx *r, uint16_t left, uint16_t top);
void visual_language_draw(v2r_ctx *r, uint8_t c);
void visual_language_ticker(v2r_ctx *r, uint32_t text, uint32_t original, uint32_t step);

void visual_clear_graphics(v2r_ctx *r); /* graphic VRAM cleared as one 1024 x 1024 page */
void visual_play(v2r_ctx *r, const visual_program *g);

/* The routines rewritten in visual_player.c (all copies) and in each overlay's own file. */
extern const v2r_routine v2_visual_player_table[];
extern const size_t v2_visual_player_table_count;
extern const v2r_routine v2_visual_act3_table[];
extern const size_t v2_visual_act3_table_count;
extern const v2r_routine v2_visual_act4_table[];
extern const size_t v2_visual_act4_table_count;
extern const v2r_routine v2_visual_act5_table[];
extern const size_t v2_visual_act5_table_count;
/* Their set pieces that begin with a wait for the frame (not attachable): probes only. */
extern const v2r_routine v2_visual_act3_probes[];
extern const size_t v2_visual_act3_probes_count;
extern const v2r_routine v2_visual_act4_probes[];
extern const size_t v2_visual_act4_probes_count;
extern const v2r_routine v2_visual_act5_probes[];
extern const size_t v2_visual_act5_probes_count;

#endif
