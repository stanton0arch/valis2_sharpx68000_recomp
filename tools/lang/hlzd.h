/*
 * The packed files of the English translation patch ("HLZD"), as its loader
 * (the patched VBOOT.X) unpacks them.
 *
 * A file is a 16-byte header ("HLZD", a long, the number of blocks minus one
 * at offset 8, a long) and its blocks, each a 6-byte header (kind, a byte,
 * its size in the file as a word, a word) and its bytes: kind 0 stored,
 * kind 1 packed. A packed block is a stream of flags (16-bit words, read
 * from the high bit, fetched when needed) and bytes:
 *   1                 a byte copied as it is;
 *   0 0 o             2 bytes copied from o - 256 back (o a byte);
 *   0 0 o 1 b3        2 bytes from an 11-bit distance, minus 256 (o and 3
 *                     more bits; o = 0 and b3 = 0 end the block);
 *   0 1 o b n...      3 to 272 bytes from a distance of 9 to 13 bits (o, a
 *                     bit, then up to 3 more), the length a prefix code.
 */
#ifndef V2_TOOLS_LANG_HLZD_H
#define V2_TOOLS_LANG_HLZD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* True when data starts with an HLZD header. */
bool hlzd_is_packed(const uint8_t *data, size_t size);

/*
 * Unpacks a file into a malloc'ed buffer. False (why explains) when it is not
 * one or is damaged.
 */
bool hlzd_unpack(const uint8_t *data, size_t size, uint8_t **out, size_t *out_size,
                 const char **why);

#endif
