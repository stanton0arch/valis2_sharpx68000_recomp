/*
 * Character ROM (CGROM) of the X68000: the fonts that the IOCS and programs
 * read at $F00000-$FBFFFF. The ROM itself is not part of the game; its image
 * is either a dump of a real machine's ROM (CGROM.DAT, 768 KiB) or built from
 * bitmap fonts in BDF format, laid out as the ROM is:
 *
 *   $F00000  16x16 full-width characters, 32 bytes each (2 bytes per row):
 *            JIS X 0208 rows $21-$28 (symbols, kana, Greek, Cyrillic, box
 *            drawing), then rows $30-$74 (kanji); rows $29-$2F have no place
 *   $F3A000  8x8 half-width characters, 8 bytes each, codes $00-$FF
 *   $F3A800  8x16 half-width characters, 16 bytes each, codes $00-$FF
 *
 * Only the 16-dot fonts are built from BDF files; the other sizes of the ROM
 * stay empty unless a dump is used.
 */
#ifndef V2_FONT_CGROM_H
#define V2_FONT_CGROM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    V2_CGROM_IMAGE_SIZE = 0xC0000,
    V2_CGROM_FULL16 = 0x00000, /* offsets in the image */
    V2_CGROM_HALF8 = 0x3A000,
    V2_CGROM_HALF16 = 0x3A800,
    V2_CGROM_FULL16_GLYPHS = 77 * 94
};

/* JIS X 0208 code of a Shift-JIS code, or 0 when it is not a double-byte Shift-JIS code. */
unsigned v2_sjis_to_jis(unsigned sjis);
/* Place of a JIS X 0208 character among the 16x16 glyphs; false when the ROM has none. */
bool v2_cgrom_full16_index(unsigned jis, unsigned *index);

typedef struct v2_font_location {
    uint32_t offset;        /* in the image; add $F00000 for the address */
    unsigned bytes_per_row; /* 1 (half-width) or 2 (full-width) */
    unsigned rows;
} v2_font_location;

/*
 * IOCS _FNTADR: glyph of a character code ($00-$FF half-width, otherwise
 * Shift-JIS) in the 16-dot font. Characters the ROM does not hold give the
 * full-width space.
 */
v2_font_location v2_cgrom_locate16(unsigned code);

typedef struct v2_cgrom_report {
    bool dump;               /* the image is a ROM dump */
    char source[512];        /* dump file, or the font files used, for the log */
    unsigned full16;         /* 16x16 glyphs placed */
    unsigned half16;         /* 8x16 glyphs placed */
} v2_cgrom_report;

/* Loads a ROM dump of exactly V2_CGROM_IMAGE_SIZE bytes. */
bool v2_cgrom_load_dump(uint8_t *image, const char *path, v2_cgrom_report *report);

/*
 * Builds the 16-dot fonts from the BDF files of a directory: the best regular
 * (not bold, not slanted) 16-dot JIS X 0208 font for full-width characters,
 * the best JIS X 0201 8x16 font for half-width ones, and an ISO 8859-1 or
 * ASCII 8x16 font for the ASCII characters still missing. Returns false when
 * no glyph could be placed.
 */
bool v2_cgrom_build_from_bdf_dir(uint8_t *image, const char *dir, v2_cgrom_report *report);

/* Places the glyphs of one BDF text; returns the number of glyphs placed (tests, tools). */
unsigned v2_cgrom_add_bdf(uint8_t *image, const char *text, size_t size);

/*
 * Glyphs of characters the ROM has no code for, put in the 8x16 cells of
 * chosen half-width codes (codes[i] for code_points[i], Unicode): from the
 * best 8x16 ISO 8859-1 or ISO 10646 font of a directory. Returns how many
 * were placed (a character that font lacks keeps an empty cell).
 */
unsigned v2_cgrom_add_extra_half(uint8_t *image, const char *dir, const uint32_t *code_points,
                                 const uint8_t *codes, size_t count);

/*
 * The same in the 16x16 cells of chosen full-width codes (codes[i], Shift-JIS,
 * for code_points[i]): the 8x16 glyph put in the middle of the cell, where the
 * ROM's full-width letters are drawn. A code with no 16x16 cell is left out.
 */
unsigned v2_cgrom_add_extra_full(uint8_t *image, const char *dir, const uint32_t *code_points,
                                 const uint16_t *codes, size_t count);

#endif
