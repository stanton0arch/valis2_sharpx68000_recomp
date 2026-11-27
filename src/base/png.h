/*
 * Minimal PNG writer: 8-bit RGB, no filtering, zlib stream of stored
 * (uncompressed) deflate blocks. Meant for screenshots and test output, where
 * simplicity matters more than file size.
 */
#ifndef V2_BASE_PNG_H
#define V2_BASE_PNG_H

#include <stdbool.h>
#include <stdint.h>

/* pixels: width * height entries in 0x00RRGGBB format, row-major. */
bool v2_png_write(const char *path, const uint32_t *pixels, int width, int height);

#endif
