/*
 * The characters of a language that the game's character set has no code
 * for (accented letters, for instance). Each one met gets a code of its own,
 * among codes the game never shows; the character ROM then gets its glyph in
 * that code's cell, from the bitmap fonts (font/cgrom.h). Three sets of codes,
 * each given in turn from its first use:
 *
 *  - the half-width dialogue (scripts, subtitles, the contest's ticker): the
 *    control codes the dialogue never uses ($0E-$1F, $0C, $7F: V2_GLYPH_CODES
 *    of them), as a byte of the script or the subtitles; the routines that read
 *    the dialogue take such a code as a letter;
 *  - the console's half-width texts (printed by the IOCS): printable bytes
 *    that are no Shift-JIS lead byte and that the game never prints ($80, $A0,
 *    $F0-$FF: V2_GLYPH_CONSOLE_CODES of them);
 *  - the full-width texts (the main program's windows and menus, the cast):
 *    the Shift-JIS codes of the Cyrillic letters (JIS X 0208 row 7:
 *    V2_GLYPH_FULL_CODES of them), whose cells get the half-width glyph in
 *    their middle.
 *
 * A character met when all the codes of its set are taken is a question mark.
 */
#ifndef V2_LANG_GLYPHS_H
#define V2_LANG_GLYPHS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { V2_GLYPH_CODES = 20, V2_GLYPH_CONSOLE_CODES = 18, V2_GLYPH_FULL_CODES = 66 };

/* No character has a code of its own any more, in any set. */
void v2_glyphs_reset(void);

/* The code of a character in the half-width dialogue (given at its first use); 0: none left. */
uint8_t v2_glyph_code(uint32_t cp);

/* True when a byte is such a code given to a character. */
bool v2_glyph_in_use(uint8_t code);

/* The characters given a code and their codes (count returned, capacity at most). */
size_t v2_glyphs_used(uint32_t *code_points, uint8_t *codes, size_t capacity);

/* The code of a character in the console's half-width texts; 0: none left. */
uint8_t v2_glyph_console_code(uint32_t cp);

/* True when a byte is such a code given to a character. */
bool v2_glyph_console_in_use(uint8_t code);

/* The characters given a console code and their codes (count returned, capacity at most). */
size_t v2_glyphs_console_used(uint32_t *code_points, uint8_t *codes, size_t capacity);

/* The Shift-JIS code of a character in full-width texts; 0: none left. */
uint16_t v2_glyph_full_code(uint32_t cp);

/* The characters given a full-width code and their codes (count returned, capacity at most). */
size_t v2_glyphs_full_used(uint32_t *code_points, uint16_t *codes, size_t capacity);

#endif
