/*
 * Minimal PNG writer.
 */
#include "base/png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "base/crc32.h"
#include "base/fs.h"

enum { STORED_BLOCK_MAX = 65535 };

static bool write_chunk(FILE *file, const char type[4], const uint8_t *data, size_t size)
{
    uint8_t header[8];
    uint8_t trailer[4];
    uint32_t crc;

    v2_write_be32(header, (uint32_t)size);
    memcpy(header + 4, type, 4);
    crc = v2_crc32_update(0, type, 4);
    crc = v2_crc32_update(crc, data, size);
    v2_write_be32(trailer, crc);
    return fwrite(header, 1, 8, file) == 8 && (size == 0 || fwrite(data, 1, size, file) == size) &&
           fwrite(trailer, 1, 4, file) == 4;
}

bool v2_png_write(const char *path, const uint32_t *pixels, int width, int height)
{
    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    const size_t row = (size_t)width * 3u + 1u;
    const size_t raw_size = row * (size_t)height;
    const size_t blocks = (raw_size + STORED_BLOCK_MAX - 1) / STORED_BLOCK_MAX;
    uint8_t *raw;
    uint8_t *zlib;
    size_t length = 0;
    uint32_t a = 1;
    uint32_t b = 0;
    uint8_t ihdr[13];
    FILE *file;
    bool ok;

    if (width <= 0 || height <= 0) {
        return false;
    }
    raw = malloc(raw_size);
    zlib = malloc(raw_size + blocks * 5u + 6u);
    if (raw == NULL || zlib == NULL) {
        free(raw);
        free(zlib);
        return false;
    }
    for (int y = 0; y < height; ++y) {
        uint8_t *out = raw + (size_t)y * row;

        *out++ = 0; /* filter: none */
        for (int x = 0; x < width; ++x) {
            const uint32_t p = pixels[(size_t)y * (size_t)width + (size_t)x];

            *out++ = (uint8_t)(p >> 16);
            *out++ = (uint8_t)(p >> 8);
            *out++ = (uint8_t)p;
        }
    }
    zlib[length++] = 0x78; /* deflate, 32 KiB window */
    zlib[length++] = 0x01;
    for (size_t offset = 0; offset < raw_size; offset += STORED_BLOCK_MAX) {
        const size_t size =
            raw_size - offset < STORED_BLOCK_MAX ? raw_size - offset : STORED_BLOCK_MAX;

        zlib[length++] = offset + size == raw_size ? 1 : 0;
        v2_write_le16(zlib + length, (uint16_t)size);
        v2_write_le16(zlib + length + 2, (uint16_t)~size);
        length += 4;
        memcpy(zlib + length, raw + offset, size);
        length += size;
    }
    for (size_t i = 0; i < raw_size; ++i) {
        a = (a + raw[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    v2_write_be32(zlib + length, b << 16 | a);
    length += 4;

    v2_write_be32(ihdr, (uint32_t)width);
    v2_write_be32(ihdr + 4, (uint32_t)height);
    ihdr[8] = 8;  /* bits per channel */
    ihdr[9] = 2;  /* RGB */
    ihdr[10] = 0; /* deflate */
    ihdr[11] = 0; /* adaptive filtering */
    ihdr[12] = 0; /* no interlace */

    file = v2_fs_open(path, "wb");
    ok = file != NULL && fwrite(signature, 1, sizeof signature, file) == sizeof signature &&
         write_chunk(file, "IHDR", ihdr, sizeof ihdr) && write_chunk(file, "IDAT", zlib, length) &&
         write_chunk(file, "IEND", NULL, 0);
    if (file != NULL && fclose(file) != 0) {
        ok = false;
    }
    free(raw);
    free(zlib);
    return ok;
}
