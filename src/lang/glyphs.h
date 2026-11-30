/*
 * The characters of a language that the game's character set has no code
 * for (accented letters, for instance), in its half-width dialogue: each one
 * met gets a code of its own, among the control codes the dialogue never
 * uses ($0E-$1F, $0C, $7F: V2_GLYPH_CODES of them), as a byte of the script
 * or the subtitles; the character ROM then gets its glyph in that code's 8x16
 * cell, from the bitmap fonts (font/cgrom.h). The routines that read the
 * dialogue take such a code as a letter. A character met when all the codes
 * are taken, or out of the dialogue, is a question mark.
 */
#ifndef V2_LANG_GLYPHS_H
#define V2_LANG_GLYPHS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { V2_GLYPH_CODES = 20 };

/* No character has a code of its own any more. */
void v2_glyphs_reset(void);

/* The code of a character with no code in the game's set (given at its first use); 0: none left. */
uint8_t v2_glyph_code(uint32_t cp);

/* True when a byte is such a code given to a character. */
bool v2_glyph_in_use(uint8_t code);

/* The characters given a code and their codes (count returned, capacity at most). */
size_t v2_glyphs_used(uint32_t *code_points, uint8_t *codes, size_t capacity);

#endif
