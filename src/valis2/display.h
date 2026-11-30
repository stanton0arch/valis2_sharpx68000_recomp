/*
 * The display services of the cutscenes, shared by the files that rewrite them.
 *
 * Next to its script engine (script.h), the opening (GLANG) carries a library
 * of display routines that VAL1 carries too, the same code at other
 * addresses, used by its cutscenes and by its own screens (status bar,
 * windows, fades):
 *  - text drawn in text VRAM, 16x16 characters in Shift-JIS, from the font
 *    (IOCS _FNTADR) or from glyphs of the program (the corners and edges of
 *    the window frames), in windows that keep their cursor;
 *  - palettes: the graphic palette kept in memory, faded towards step by
 *    step, the text palette likewise, both written to the video controller
 *    at the start of a vertical blank;
 *  - graphic pages: shown or hidden (IOCS _VPAGE), scrolled (IOCS _HOME),
 *    rectangles of text VRAM filled, rectangles of a graphic page kept and
 *    put back (GET, PUT);
 * and the script commands that hand their arguments to them (MOJI, WMOJI,
 * SEIMOJI, ENDSEI, GET, PUT, APAGE, GJALL). VAL1 adds a few routines of its
 * own: copies to and from the sprite patterns (PCG).
 *
 * Text VRAM has four planes of 128 bytes per line, $20000 bytes apart, at
 * $E00000; a character cell is 2 bytes wide and 16 lines high. A text colour
 * picks the planes a glyph is drawn in: bits 0-2 for planes 0-2, bit 3 for
 * plane 3, drawn there as a box behind the glyph (or, for the glyphs of the
 * program, as their outline, cut out of plane 0); colour 0 draws the glyph
 * in all four planes.
 */
#ifndef V2_VALIS2_DISPLAY_H
#define V2_VALIS2_DISPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "native/rewrite.h"
#include "valis2/script.h"

/* The entries of the library's routines in one copy (0: not in that copy). */
typedef struct display_code {
    /* Palettes (palettes.c). */
    uint32_t wait_display, wait_blank, text_palette_init, clear_palette, clear_text_palette,
        palette_from_table, clear_graphic_palette, fade_step, text_fade, text_palette_back,
        text_palette_keep, command_gjall, text_palette_off, command_wait;
    /* Graphic pages, text VRAM rectangles (pages.c). */
    uint32_t command_apage, text_off, text_on, home, scroll, scroll_to, fill, fill_clear, fill_set;
    /* Rectangles of a graphic page (rectangles.c). */
    uint32_t command_get, rectangle_slot, command_put, put_rectangle, page_address;
    /* Text (text.c). */
    uint32_t command_moji, moji_character, command_wmoji, wmoji_character, wmoji_find_text,
        command_endsei, command_seimoji, write_text, text_glyph, text_pause, text_glyph_plane,
        text_glyph_box;
    /* Windows (windows.c). */
    uint32_t window_open, window_define, window[17], frame, frame_back, frame_line, frame_glyph,
        frame_glyph_plane, frame_glyph_box;
    /* Sprite patterns (pcg.c, VAL1 only). */
    uint32_t pcg_from_text, pcg_clear_pattern, pcg_block, pcg_block_quarter, pcg_copy, pcg_clear,
        pcg_save;

    /* What they call (not rewritten). */
    uint32_t read_input;   /* VAL1: reads the keys and the joystick, sets the skip flags */
    uint32_t scroll_clear; /* clears the part of a page a scroll brings in view */
    uint32_t text_scroll;  /* scrolls the current window up a line (text VRAM copies) */
    uint32_t wait_page;    /* waits for RETURN when a window is full, in page mode */
} display_code;

/*
 * A set of glyph variables: the text writer and the window frames each have
 * their own, and their own copies of the routines that use them.
 */
typedef struct glyph_set {
    uint32_t character;  /* word: the character, Shift-JIS */
    uint32_t glyph;      /* long: its 16 words */
    uint32_t target;     /* long: where it goes in text VRAM */
    uint32_t colour;     /* word: the planes (see above) */
    uint32_t x, y;       /* words: the cell, in characters */
    uint32_t specials;   /* the glyphs of $83E0-$83E7, 64 bytes each: the glyph, its outline */
    uint32_t fallback;   /* the glyph of any other character; 0: from the font */
    uint32_t half_width; /* word: $FF when the character is half-width (not drawn); 0: no check */
    bool pauses;         /* the writer's pause follows each glyph */
} glyph_set;

/* Where one copy of the library keeps its things (listing addresses). */
typedef struct display_library {
    display_code code;
    const script_engine *script; /* the script engine of the same program */

    /* Palettes. */
    uint32_t palette_table; /* a graphic palette of 256 words, first word unused */
    uint32_t text_palettes; /* the text palette kept in memory, 16 words */
    uint32_t palette_shown; /* the graphic palette as last shown (256 words), then the text
                               palette as last shown (16 words) */
    uint32_t fade_entry;    /* long: the entry of the palette in memory being faded to */
    uint32_t fade_target;   /* word: its colour */
    uint32_t fade_current;  /* long: the colour shown, being faded */

    /* Graphic pages. */
    uint32_t pages_shown; /* word: one bit per graphic page shown */
    uint32_t page_scroll; /* per graphic page: x, y (words) */
    uint32_t home_pages;  /* byte: the pages of _HOME (one bit each) */
    uint32_t home_xy;     /* words: x, y of _HOME */
    uint32_t fill_masks;  /* bytes: the bits of the first and last bytes left alone (2 words) */
    uint32_t fill_width;  /* word: whole bytes between them */
    uint32_t fill_height; /* word: lines */
    uint32_t fill_at;     /* long: the rectangle's first byte in the plane being filled */

    /* Rectangles of a graphic page. */
    uint32_t rectangle_count; /* word: the rectangles named so far */
    uint32_t rectangles;      /* their corners and page, 10 bytes each (from 1) */
    uint32_t put_from;        /* long: the rectangle put */
    uint32_t put_size;        /* words: its width and height */
    uint32_t put_phase;       /* word: which of the 8 orders of the dissolve comes next */
    uint32_t put_orders;      /* 8 pairs of words: the two columns of 8 each line pair starts at */
    uint32_t put_columns;     /* words: the pair of this time */
    uint32_t put_odd;         /* word: $FF when the height is odd */
    uint32_t put_edge;        /* word: the columns of the last group of 8 */
    uint32_t skip_flag;       /* VAL1: word, set when the player skips the cutscene */

    /* Text. */
    glyph_set text_glyphs;
    uint32_t text_from;      /* long: the text to write */
    uint32_t text_at;        /* long: where the writer reads */
    uint32_t text_window;    /* word: 0 at the cursor, else in the window (current window) */
    uint32_t saved_x;        /* words: the cursor before the text (x, y) */
    uint32_t window;         /* word: the current window (from 1) */
    uint32_t windows;        /* the windows: x1, y1, x2, y2, cursor x, y, width, height (words) */
    uint32_t window_at;      /* long: the current window's entry */
    uint32_t bounds;         /* words: left, top, right + 1, bottom + 1 of the current window */
    uint32_t page_mode;      /* word: $FF to wait for a key when the window is full, else scroll */
    uint32_t page_wait;      /* word: $FF once the key was waited for, in page mode */
    uint32_t page_lines;     /* word: lines left to scroll away, in page mode */
    uint32_t no_scroll;      /* word: set: a full window is not scrolled */
    uint32_t pause_on;       /* word: set: a pause after each character */
    uint32_t pause_keys;     /* word: set: the pause looks at the keys */
    uint32_t keys;           /* routine: reads the keys */
    uint32_t key;            /* word: the key read */
    uint32_t moji_x;         /* word: MOJI's cursor x */
    uint32_t moji_text;      /* MOJI's character: 2 bytes, then $8159 */
    uint32_t wmoji_text;     /* WMOJI's character: 2 bytes, then $8159 */
    uint32_t wmoji_done;     /* word: $FF when the script handled the character */
    uint32_t wmoji_at;       /* long: where WMOJI reads its text */
    uint32_t wmoji_search;   /* long: where it looks for the BUNS line */
    uint32_t wmoji_number;   /* word: the text block (BUNS number) */
    uint32_t wmoji_found;    /* word: the BUNS number read */
    uint32_t buns_line;      /* $FE and BUNS, as searched for */
    uint32_t text_line;      /* $FE and the label command, as searched for */
    uint32_t quote;          /* '"', as searched for */
    uint32_t seigyo_line;    /* $FE and SEIGYO, as searched for */
    uint32_t endsm_line;     /* $FE and ENDSM, as searched for */
    uint32_t endsei_pending; /* word: $FF while a SEIGYO block runs for a character */
    uint32_t wmoji_line;     /* long: the WMOJI line, to come back to */
    uint32_t seigyo_at;      /* long */
    uint32_t seigyo_number;  /* word: the SEIGYO block to run (WMOJI's second argument) */
    uint32_t seigyo_found;   /* word: the SEIGYO number read */
    uint32_t seimoji_count;  /* word: the characters of SEIMOJI's text, minus one */

    /* Windows. */
    uint32_t window_table;      /* the routines defining windows 1-17, a long each */
    uint32_t window_rectangles; /* the corners WINDOW gives windows 1-5, 4 words each */
    uint32_t back_when;         /* word: window 1 has a background drawn */
    glyph_set frame_glyphs;     /* the frame's cell is its x and y */
    uint32_t frame_flag;        /* word: cleared by the frames */
    uint32_t frame_text;        /* long: the line of frame glyphs to draw */
    uint32_t frame_at;          /* long: where it is read */
    uint32_t frame_start;       /* words: x, y of the line, restored after it */
    uint32_t frame_corner;      /* words: x, y of the frame's top left corner */
    uint32_t frame_size;        /* words: width, height */
    uint32_t frame_left;        /* words: glyphs left in the line, lines left */
    uint32_t frame_lines;       /* lines of a glyph each (4 bytes): $83E0-$83E7, then the inside */

    /* Sprite patterns (VAL1). */
    uint32_t pcg_left;    /* long: the bytes left after the end of the pattern memory */
    uint32_t pcg_saved;   /* the pattern memory saved in main memory */
    uint32_t pcg_pattern; /* word: the pattern a block goes to */
    uint32_t pcg_source;  /* long: the block's top left quarter */
} display_library;

/* A routine of the library: its entry (in display_code), its rewrite, name and budget. */
typedef struct display_routine {
    size_t entry;
    void (*run)(v2r_ctx *r);
    const char *name;
    uint32_t budget;
    bool run_only; /* v2r_routine.run_only */
} display_routine;

/* palettes.c, pages.c, rectangles.c, text.c, windows.c, pcg.c: the routines rewritten. */
extern const display_routine v2_display_palettes[];
extern const size_t v2_display_palette_count;
extern const display_routine v2_display_pages[];
extern const size_t v2_display_page_count;
extern const display_routine v2_display_rectangles[];
extern const size_t v2_display_rectangle_count;
extern const display_routine v2_display_texts[];
extern const size_t v2_display_text_count;
extern const display_routine v2_display_windows[];
extern const size_t v2_display_window_count;
extern const display_routine v2_display_pcg[];
extern const size_t v2_display_pcg_count;

/* display_libraries.c: the copies of the library. */
extern const display_library v2_display_glang;
extern const display_library v2_display_val1;

/* Video registers and memories. */
enum {
    MFP_GPIP = 0xE88001, /* MFP input port: bit 4 set during the display, clear in the blank */
    GPIP_VDISP = 0x10,
    GRAPHIC_PALETTE = 0xE82000, /* 256 words */
    TEXT_PALETTE = 0xE82200,    /* 16 words (text, and the sprites' first block) */
    VIDEO_CONTROL_R2 = 0xE82600,
    TEXT_VRAM = 0xE00000,
    TEXT_PLANE = 0x20000,
    TEXT_LINE = 0x80,
    GRAPHIC_VRAM = 0xC00000,
    GRAPHIC_PAGE = 0x80000,
    PCG = 0xEB8000
};

/* palettes.c: waits for the frame, used by the other files. */
void display_wait_frame(v2r_ctx *r);

/* What the script commands hand their arguments to (script_commands.c). */
void display_clear_palette(v2r_ctx *r, const display_library *d);         /* GHENCLS */
void display_clear_graphic_palette(v2r_ctx *r, const display_library *d); /* GPACLS */
void display_fade_step(v2r_ctx *r, const display_library *d);             /* GJIWA */
void display_home(v2r_ctx *r, const display_library *d);                  /* HOME */
void display_scroll(v2r_ctx *r, const display_library *d);                /* SCROLL */
void display_fill(v2r_ctx *r, const display_library *d);                  /* TFILL */
void display_window_open(v2r_ctx *r, const display_library *d);           /* WINDOW */
void display_window_define(v2r_ctx *r, const display_library *d);         /* WINDOW */

/* text.c: a glyph drawn, as the routines of a glyph set do (used by windows.c). */
void display_draw_glyph(v2r_ctx *r, const display_library *d, const glyph_set *g);
void display_glyph_plane(v2r_ctx *r, const glyph_set *g);
void display_glyph_box(v2r_ctx *r, const glyph_set *g);

/*
 * text.c: the writer of a language's script (lang/scripts.h), for the script
 * being run by a copy of the library: on while that script draws half-width
 * dialogue, as the English translation draws it. Then (VAL1) WMOJI draws an
 * ASCII character half-width (8x16), each quoted line of the text block a
 * line of the window, with the translation's codes: '#' a pause drawn as
 * nothing, ',' drawn after the hooks it is read again for ('@'), '@' a comma,
 * '_' a double quote; the block "SEIGYO n" found once per WMOJI; a WINDOW
 * whose fifth argument is 0 has no background. And (GLANG) a MOJI string
 * starting with an ASCII character is drawn half-width at (x, y) counted in
 * 8 dots, in a box of colour 8.
 */
void display_set_language_writer(const display_library *d, bool on);
bool display_language_writer(const display_library *d);

#endif
