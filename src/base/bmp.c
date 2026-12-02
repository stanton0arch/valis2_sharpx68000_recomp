/*
 * Minimal Windows bitmap reader and writer.
 */
#include "base/bmp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/fs.h"

enum {
    FILE_HEADER = 14,
    INFO_HEADER = 40, /* BITMAPINFOHEADER */
    PIXELS_AT = FILE_HEADER + INFO_HEADER,
    SIDE_MAX = 4096
};

/* Bytes of a row of 24-bit dots, padded to 4 bytes. */
static size_t row_bytes(int width, unsigned bits)
{
    return ((size_t)width * (bits / 8u) + 3u) & ~(size_t)3u;
}

bool v2_bmp_write(const char *path, const uint32_t *pixels, int width, int height)
{
    size_t row;
    size_t size;
    uint8_t *data;
    bool ok;

    if (width <= 0 || height <= 0 || width > SIDE_MAX || height > SIDE_MAX) {
        return false;
    }
    row = row_bytes(width, 24);
    size = PIXELS_AT + row * (size_t)height;
    data = calloc(1, size);
    if (data == NULL) {
        return false;
    }
    data[0] = 'B';
    data[1] = 'M';
    v2_write_le32(data + 2, (uint32_t)size);
    v2_write_le32(data + 10, PIXELS_AT);
    v2_write_le32(data + 14, INFO_HEADER);
    v2_write_le32(data + 18, (uint32_t)width);
    v2_write_le32(data + 22, (uint32_t)height); /* positive: the bottom row first */
    v2_write_le16(data + 26, 1);                /* planes */
    v2_write_le16(data + 28, 24);               /* bits per dot */
    v2_write_le32(data + 34, (uint32_t)(row * (size_t)height));
    v2_write_le32(data + 38, 2835); /* 72 dots per inch */
    v2_write_le32(data + 42, 2835);
    for (int y = 0; y < height; ++y) {
        uint8_t *out = data + PIXELS_AT + row * (size_t)(height - 1 - y);

        for (int x = 0; x < width; ++x) {
            const uint32_t p = pixels[(size_t)y * (size_t)width + (size_t)x];

            *out++ = (uint8_t)p; /* blue, green, red */
            *out++ = (uint8_t)(p >> 8);
            *out++ = (uint8_t)(p >> 16);
        }
    }
    ok = v2_fs_write_file(path, data, size);
    free(data);
    return ok;
}

bool v2_bmp_decode(const uint8_t *data, size_t size, uint32_t *pixels, int width, int height)
{
    uint32_t at;
    int32_t file_width;
    int32_t file_height;
    unsigned bits;
    size_t row;
    bool top_down;

    if (size < PIXELS_AT || data[0] != 'B' || data[1] != 'M' ||
        v2_read_le32(data + 14) < INFO_HEADER) {
        return false;
    }
    at = v2_read_le32(data + 10);
    file_width = (int32_t)v2_read_le32(data + 18);
    file_height = (int32_t)v2_read_le32(data + 22);
    bits = v2_read_le16(data + 28);
    top_down = file_height < 0;
    if (top_down) {
        file_height = -file_height;
    }
    if (file_width != width || file_height != height || v2_read_le16(data + 26) != 1 ||
        (bits != 24 && bits != 32) || v2_read_le32(data + 30) != 0 /* no compression */) {
        return false;
    }
    row = row_bytes(width, bits);
    if (at > size || (size - at) / row < (size_t)height) {
        return false;
    }
    for (int y = 0; y < height; ++y) {
        const uint8_t *in = data + at + row * (size_t)(top_down ? y : height - 1 - y);

        for (int x = 0; x < width; ++x) {
            pixels[(size_t)y * (size_t)width + (size_t)x] =
                (uint32_t)in[2] << 16 | (uint32_t)in[1] << 8 | (uint32_t)in[0];
            in += bits / 8u;
        }
    }
    return true;
}

bool v2_bmp_read(const char *path, uint32_t *pixels, int width, int height)
{
    uint8_t *data = NULL;
    size_t size = 0;
    bool ok;

    if (width <= 0 || height <= 0 || width > SIDE_MAX || height > SIDE_MAX) {
        return false;
    }
    if (!v2_fs_read_file(path, PIXELS_AT + 1024 + row_bytes(width, 32) * (size_t)height, &data,
                         &size)) {
        return false;
    }
    ok = v2_bmp_decode(data, size, pixels, width, height);
    free(data);
    return ok;
}
