/*
 * ".A68" packed files: LZSS with a pre-filled ring buffer.
 */
#include "formats/a68.h"

#include <string.h>

#include "base/bytes.h"

enum { WINDOW_MASK = V2_LZSS_WINDOW_SIZE - 1, MIN_MATCH = 3, MAX_MATCH = 18 };

bool v2_a68_read_header(const uint8_t *file, size_t size, v2_a68_header *header)
{
    uint64_t packed;
    uint64_t unpacked;

    if (size < V2_A68_HEADER_SIZE) {
        return false;
    }
    packed = v2_read_be32(file);
    unpacked = v2_read_be32(file + 4);
    if (packed + V2_A68_HEADER_SIZE != size || unpacked > V2_A68_MAX_UNPACKED) {
        return false;
    }
    /*
     * Each group of eight items costs one flag byte. Literals cost one byte
     * each, so the stream is at most 9/8 of the output (plus a partial group);
     * references produce at most 18 bytes for two stream bytes.
     */
    if (packed > (unpacked + 7) / 8 * 9 || unpacked > packed * MAX_MATCH) {
        return false;
    }
    header->packed_size = (uint32_t)packed;
    header->unpacked_size = (uint32_t)unpacked;
    return true;
}

void v2_lzss_init_window(uint8_t window[V2_LZSS_WINDOW_SIZE])
{
    size_t p = 0;

    /* Each byte value 13 times, an ascending run, a descending run, zeros, spaces. */
    for (unsigned value = 0; value < 256; ++value) {
        memset(window + p, (int)value, 13);
        p += 13;
    }
    for (unsigned value = 0; value < 256; ++value) {
        window[p++] = (uint8_t)value;
    }
    for (unsigned value = 0; value < 256; ++value) {
        window[p++] = (uint8_t)(255u - value);
    }
    memset(window + p, 0x00, 128);
    p += 128;
    memset(window + p, 0x20, 128 - MAX_MATCH);
    p += 128 - MAX_MATCH;
    /* p == V2_LZSS_START: the game leaves the remaining bytes untouched. */
    memset(window + p, 0x00, V2_LZSS_WINDOW_SIZE - p);
}

v2_a68_result v2_lzss_decode(const uint8_t *src, size_t src_size, uint8_t *dst, size_t dst_size)
{
    uint8_t window[V2_LZSS_WINDOW_SIZE];
    v2_a68_result result = {V2_A68_OK, 0, 0, 0};
    unsigned position = V2_LZSS_START;
    unsigned flags = 0;
    size_t in = 0;
    size_t out = 0;
    bool cut = false;

    v2_lzss_init_window(window);
    while (out < dst_size) {
        flags >>= 1;
        if ((flags & 0x100u) == 0) {
            if (in >= src_size) {
                break;
            }
            flags = src[in++] | 0xFF00u; /* the high byte counts the remaining bits */
        }
        if ((flags & 1u) != 0) {
            if (in >= src_size) {
                break;
            }
            dst[out++] = src[in];
            window[position] = src[in++];
            position = (position + 1) & WINDOW_MASK;
        } else {
            unsigned from;
            unsigned length;

            if (in + 2 > src_size) {
                in = src_size;
                break;
            }
            from = src[in] | (unsigned)(src[in + 1] & 0xF0u) << 4;
            length = (src[in + 1] & 0x0Fu) + MIN_MATCH;
            in += 2;
            for (unsigned i = 0; i < length; ++i) {
                const unsigned at = (from + i) & WINDOW_MASK;
                uint8_t value;

                if (out >= dst_size) {
                    cut = true; /* the reference runs past the announced size */
                    break;
                }
                /* The tail of the buffer is defined only once the output has reached it. */
                if (at >= V2_LZSS_START && at - V2_LZSS_START >= out) {
                    ++result.undefined_reads;
                }
                value = window[at];
                dst[out++] = value;
                window[position] = value;
                position = (position + 1) & WINDOW_MASK;
            }
        }
    }
    result.consumed = in;
    result.produced = out;
    if (out < dst_size) {
        result.status = V2_A68_TRUNCATED;
    } else if (in < src_size || cut) {
        result.status = V2_A68_TRAILING_DATA;
    }
    return result;
}

v2_a68_result v2_a68_unpack(const uint8_t *file, size_t size, uint8_t *dst, size_t dst_size)
{
    v2_a68_header header;
    v2_a68_result result = {V2_A68_BAD_HEADER, 0, 0, 0};

    if (!v2_a68_read_header(file, size, &header) || dst_size < header.unpacked_size) {
        return result;
    }
    return v2_lzss_decode(file + V2_A68_HEADER_SIZE, header.packed_size, dst, header.unpacked_size);
}

const char *v2_a68_status_text(v2_a68_status status)
{
    switch (status) {
    case V2_A68_OK:
        return "ok";
    case V2_A68_BAD_HEADER:
        return "header does not match the file";
    case V2_A68_TRUNCATED:
        return "stream ends before the unpacked size";
    case V2_A68_TRAILING_DATA:
        return "stream continues past the unpacked size";
    }
    return "unknown error";
}
