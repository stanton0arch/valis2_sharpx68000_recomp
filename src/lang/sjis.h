/*
 * Shift-JIS, as the game writes its texts, and UTF-8, as the language files
 * are written.
 *
 * Single bytes are ASCII (0x00-0x7F, kept as they are: 0x5C is the backslash)
 * or half-width katakana (0xA1-0xDF, U+FF61-U+FF9F). A lead byte (0x81-0x9F,
 * 0xE0-0xFC) and a trail byte form a double-byte character: the rows of JIS X
 * 0208 that the X68000 character ROM holds, mapped as code page 932 maps them,
 * from a table kept in the sources (sjis_table.inc), so the conversion is the
 * same on every system.
 */
#ifndef V2_LANG_SJIS_H
#define V2_LANG_SJIS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { V2_UNICODE_REPLACEMENT = 0xFFFD };

/* The code point of a double-byte character, 0 when the table has none. */
uint32_t v2_sjis_double_to_unicode(uint16_t code);

/* The double-byte character of a code point, 0 when the table has none. */
uint16_t v2_sjis_double_from_unicode(uint32_t cp);

/*
 * One character of Shift-JIS text at p (size bytes left, at least 1): its
 * length in bytes (1 or 2), its code point in *cp (U+FFFD for a byte or pair
 * that is no character of the table).
 */
size_t v2_sjis_decode(const uint8_t *p, size_t size, uint32_t *cp);

/* The Shift-JIS bytes of a code point (1 or 2), 0 when it has none. */
size_t v2_sjis_encode(uint32_t cp, uint8_t out[2]);

/*
 * One character of UTF-8 text at p (size bytes left, at least 1): its length
 * in bytes, its code point in *cp (U+FFFD and a length of 1 for a malformed
 * sequence).
 */
size_t v2_utf8_decode(const char *p, size_t size, uint32_t *cp);

/* The UTF-8 bytes of a code point (1 to 4). */
size_t v2_utf8_encode(uint32_t cp, char out[4]);

/*
 * The full-width form of a printable ASCII character, as the game's text
 * writer draws it: the space U+3000, the apostrophe and the double quote the
 * closing quotes U+2019 and U+201D (the character set has no full-width
 * forms of them), the others U+FF01-U+FF5E. Any other code point is returned
 * as it is.
 */
uint32_t v2_full_width(uint32_t cp);

/* The reverse of v2_full_width(): the ASCII character of a full-width form, else cp. */
uint32_t v2_half_width(uint32_t cp);

#endif
