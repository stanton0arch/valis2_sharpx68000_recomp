/*
 * Minimal Windows bitmap reader and writer: uncompressed 24-bit pictures
 * (the writer's), and 24-bit or 32-bit ones read back, bottom-up or top-down.
 * Meant for small pictures the program keeps for itself, readable by any
 * picture viewer.
 */
#ifndef V2_BASE_BMP_H
#define V2_BASE_BMP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* pixels: width * height entries in 0x00RRGGBB format, row-major, top row first. */
bool v2_bmp_write(const char *path, const uint32_t *pixels, int width, int height);

/*
 * Reads a bitmap of exactly width x height pixels into pixels (0x00RRGGBB,
 * top row first); false when it cannot be read, is not such a bitmap, or has
 * another size.
 */
bool v2_bmp_read(const char *path, uint32_t *pixels, int width, int height);

/* The same from the bytes of a file. */
bool v2_bmp_decode(const uint8_t *data, size_t size, uint32_t *pixels, int width, int height);

#endif
