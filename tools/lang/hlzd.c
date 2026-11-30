/*
 * The packed files of the English translation patch (see hlzd.h).
 */
#include "hlzd.h"

#include <stdlib.h>
#include <string.h>

enum { HEADER = 16, BLOCK_HEADER = 6, MAX_OUTPUT = 4 * 1024 * 1024, END_DISTANCE = 0xF800 };

typedef struct reader {
    const uint8_t *data;
    size_t size, at;
    uint16_t flags;
    int left; /* flags not read yet in `flags` */
    bool overrun;
} reader;

typedef struct writer {
    uint8_t *data;
    size_t size, capacity;
    bool failed;
} writer;

static uint8_t next_byte(reader *r)
{
    if (r->at >= r->size) {
        r->overrun = true;
        return 0;
    }
    return r->data[r->at++];
}

static unsigned next_flag(reader *r)
{
    unsigned bit;

    if (r->left == 0) {
        const uint8_t high = next_byte(r);

        r->flags = (uint16_t)(high << 8 | next_byte(r));
        r->left = 16;
    }
    bit = r->flags >> 15;
    r->flags = (uint16_t)(r->flags << 1);
    --r->left;
    return bit;
}

static void put(writer *w, uint8_t value)
{
    if (w->failed) {
        return;
    }
    if (w->size == w->capacity) {
        const size_t capacity = w->capacity != 0 ? w->capacity * 2 : 0x10000;
        uint8_t *data = capacity <= MAX_OUTPUT ? realloc(w->data, capacity) : NULL;

        if (data == NULL) {
            w->failed = true;
            return;
        }
        w->data = data;
        w->capacity = capacity;
    }
    w->data[w->size++] = value;
}

/* Copies n bytes from `distance` back (a negative 16-bit value); false when before the output. */
static bool copy(writer *w, uint16_t distance, unsigned n)
{
    const size_t back = 0x10000u - distance;

    if (back > w->size) {
        return false;
    }
    for (unsigned i = 0; i < n; ++i) {
        put(w, w->data[w->size - back]);
    }
    return true;
}

/* One packed block into w. */
static bool unpack_block(reader *r, writer *w, const char **why)
{
    r->left = 0;
    for (;;) {
        uint16_t distance;
        unsigned length;

        if (r->overrun || w->failed) {
            *why = r->overrun ? "a packed block ends too early" : "out of memory";
            return false;
        }
        if (next_flag(r) != 0) {
            put(w, next_byte(r));
            continue;
        }
        if (next_flag(r) == 0) {
            /* Two bytes from close by. */
            distance = (uint16_t)(0xFF00u | next_byte(r));
            if (next_flag(r) != 0) {
                for (unsigned i = 0; i < 3; ++i) {
                    distance = (uint16_t)(distance << 1 | next_flag(r));
                }
                if (distance == END_DISTANCE) {
                    return true;
                }
                distance = (uint16_t)(distance - 0x100u);
            }
            if (!copy(w, distance, 2)) {
                *why = "a copy reaches before the start";
                return false;
            }
            continue;
        }
        /* Three bytes or more from further back. */
        {
            uint16_t base = 0;

            distance = (uint16_t)(0xFF00u | next_byte(r));
            distance = (uint16_t)(distance << 1 | next_flag(r));
            if (next_flag(r) == 0) {
                base = 0x200;
                for (unsigned extra = 0; extra < 3; ++extra) {
                    if (next_flag(r) != 0) {
                        break;
                    }
                    distance = (uint16_t)(distance << 1 | next_flag(r));
                    base = (uint16_t)(base << 1);
                    if (extra == 2) {
                        break;
                    }
                }
            }
            distance = (uint16_t)(distance - base);
        }
        length = 3;
        while (length < 7 && next_flag(r) == 0) {
            ++length;
        }
        if (length == 7) {
            if (next_flag(r) != 0) {
                length += next_flag(r);
            } else if (next_flag(r) != 0) {
                length = next_byte(r) + 0x11u;
            } else {
                length = 0;
                for (unsigned i = 0; i < 3; ++i) {
                    length = length << 1 | next_flag(r);
                }
                length += 9;
            }
        }
        if (!copy(w, distance, length)) {
            *why = "a copy reaches before the start";
            return false;
        }
    }
}

bool hlzd_is_packed(const uint8_t *data, size_t size)
{
    return size >= HEADER && memcmp(data, "HLZD", 4) == 0;
}

bool hlzd_unpack(const uint8_t *data, size_t size, uint8_t **out, size_t *out_size,
                 const char **why)
{
    writer w = {0};
    reader r;
    size_t at = HEADER;
    uint32_t blocks;

    *out = NULL;
    *out_size = 0;
    if (!hlzd_is_packed(data, size)) {
        *why = "not an HLZD file";
        return false;
    }
    blocks = (uint32_t)data[8] << 24 | (uint32_t)data[9] << 16 | (uint32_t)data[10] << 8 | data[11];
    for (uint64_t b = 0; b <= blocks; ++b) {
        unsigned kind;
        size_t block_size;

        if (at + BLOCK_HEADER > size) {
            *why = "the file ends inside a block header";
            free(w.data);
            return false;
        }
        kind = data[at];
        block_size = (size_t)data[at + 2] << 8 | data[at + 3];
        at += BLOCK_HEADER;
        if (block_size > size - at) {
            *why = "a block goes past the end of the file";
            free(w.data);
            return false;
        }
        if (kind == 0) {
            for (size_t i = 0; i < block_size; ++i) {
                put(&w, data[at + i]);
            }
        } else if (kind == 1) {
            memset(&r, 0, sizeof r);
            r.data = data + at;
            r.size = block_size;
            if (!unpack_block(&r, &w, why)) {
                free(w.data);
                return false;
            }
        } else {
            *why = "a block of an unknown kind";
            free(w.data);
            return false;
        }
        if (w.failed) {
            *why = "out of memory";
            free(w.data);
            return false;
        }
        at += block_size;
    }
    *out = w.data;
    *out_size = w.size;
    return true;
}
