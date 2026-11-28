/*
 * Reader of BDF bitmap fonts (Glyph Bitmap Distribution Format 2.1), the
 * text format of the X Window System fonts.
 */
#ifndef V2_FONT_BDF_H
#define V2_FONT_BDF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { V2_BDF_MAX_GLYPH = 32 }; /* larger glyphs are skipped */

typedef struct v2_bdf_font {
    char registry[32]; /* CHARSET_REGISTRY, upper case ("JISX0208.1983") */
    char encoding[16]; /* CHARSET_ENCODING ("0") */
    char family[32];   /* FAMILY_NAME */
    char weight[32];   /* WEIGHT_NAME ("Medium", "Bold") */
    char slant[8];     /* SLANT ("R", "I", "O") */
    int pixel_size;    /* PIXEL_SIZE, or the bounding box height */
    int ascent;        /* FONT_ASCENT, or derived from the bounding box */
    int descent;
    int box_width; /* FONTBOUNDINGBOX */
    int box_height;
    int box_x;
    int box_y;
    unsigned glyphs; /* CHARS */
} v2_bdf_font;

typedef struct v2_bdf_glyph {
    long encoding; /* code in the font's character set */
    int width;     /* BBX */
    int height;
    int x;
    int y;
    unsigned row_bytes;
    const uint8_t *bitmap; /* height rows of row_bytes bytes, leftmost dot in bit 7 */
} v2_bdf_glyph;

typedef void (*v2_bdf_visitor)(void *context, const v2_bdf_font *font, const v2_bdf_glyph *glyph);

/*
 * Reads the font header (properties). Works on the beginning of a file as
 * long as it reaches the first glyph. Returns false if the text is not a BDF.
 */
bool v2_bdf_parse_header(const char *text, size_t size, v2_bdf_font *font);

/* Reads the whole font, calling visit for every glyph with a valid encoding. */
bool v2_bdf_parse(const char *text, size_t size, v2_bdf_font *font, v2_bdf_visitor visit,
                  void *context);

#endif
