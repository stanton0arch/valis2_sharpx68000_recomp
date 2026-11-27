/*
 * ".A68" packed files.
 *
 * Layout:
 *   0x00  long  packed size (bytes after this 8-byte header), big-endian
 *   0x04  long  unpacked size, big-endian
 *   0x08        LZSS stream
 *
 * LZSS stream:
 *   - 4096-byte ring buffer, written from position 0xFEE onwards;
 *   - a flag byte announces the next eight items, least significant bit first;
 *     a set bit is a literal byte, a clear bit a two-byte reference;
 *   - reference bytes b0 b1: position = b0 | (b1 & 0xF0) << 4,
 *     length = (b1 & 0x0F) + 3; the bytes are copied one at a time, so a
 *     reference may overlap the bytes it produces.
 *
 * The ring buffer does not start empty. The game's decoder fills positions
 * 0x000-0xFED with a fixed dictionary (see v2_lzss_init_window()) and leaves
 * the last 18 bytes untouched; nearly every file refers to that dictionary, so
 * decoding with a zero-filled buffer produces wrong bytes. The last 18 bytes
 * are taken as zeros here and every read of them before they are written is
 * counted as undefined.
 */
#ifndef V2_FORMATS_A68_H
#define V2_FORMATS_A68_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    V2_A68_HEADER_SIZE = 8,
    V2_A68_MAX_UNPACKED = 16 * 1024 * 1024, /* the 68000 address space */
    V2_LZSS_WINDOW_SIZE = 4096,
    V2_LZSS_START = 0xFEE
};

typedef struct v2_a68_header {
    uint32_t packed_size;
    uint32_t unpacked_size;
} v2_a68_header;

typedef enum v2_a68_status {
    V2_A68_OK = 0,
    V2_A68_BAD_HEADER,   /* the sizes do not match the file */
    V2_A68_TRUNCATED,    /* the stream ends before the unpacked size is reached */
    V2_A68_TRAILING_DATA /* the unpacked size is reached before the stream ends */
} v2_a68_status;

typedef struct v2_a68_result {
    v2_a68_status status;
    size_t consumed;        /* stream bytes used */
    size_t produced;        /* bytes written to the output */
    size_t undefined_reads; /* bytes copied from the uninitialised end of the ring buffer */
} v2_a68_result;

/*
 * Reads the header and checks that it matches the file size and is plausible
 * for an LZSS stream. Used both to decode and to recognise packed files.
 */
bool v2_a68_read_header(const uint8_t *file, size_t size, v2_a68_header *header);

/* Initial ring buffer contents, as built by the game's decoder. */
void v2_lzss_init_window(uint8_t window[V2_LZSS_WINDOW_SIZE]);

/* Decodes a raw LZSS stream until dst_size bytes are produced or the stream ends. */
v2_a68_result v2_lzss_decode(const uint8_t *src, size_t src_size, uint8_t *dst, size_t dst_size);

/* Decodes a whole .A68 file. dst must hold header.unpacked_size bytes. */
v2_a68_result v2_a68_unpack(const uint8_t *file, size_t size, uint8_t *dst, size_t dst_size);

const char *v2_a68_status_text(v2_a68_status status);

#endif
