/*
 * Binary blobs (blob.h).
 */
#include "base/blob.h"

#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"

void v2_blob_init(v2_blob *b)
{
    memset(b, 0, sizeof *b);
}

void v2_blob_free(v2_blob *b)
{
    free(b->data);
    memset(b, 0, sizeof *b);
}

void v2_blob_clear(v2_blob *b)
{
    b->size = 0;
    b->failed = false;
}

/* Room for size more bytes; false (failed) when memory runs out. */
static bool room(v2_blob *b, size_t size)
{
    size_t capacity;
    uint8_t *bigger;

    if (b->failed) {
        return false;
    }
    if (size <= b->capacity - b->size) {
        return true;
    }
    capacity = b->capacity < 4096 ? 4096 : b->capacity;
    while (capacity - b->size < size) {
        if (capacity > SIZE_MAX / 2) {
            b->failed = true;
            return false;
        }
        capacity *= 2;
    }
    bigger = realloc(b->data, capacity);
    if (bigger == NULL) {
        b->failed = true;
        return false;
    }
    b->data = bigger;
    b->capacity = capacity;
    return true;
}

void v2_blob_bytes(v2_blob *b, const void *data, size_t size)
{
    if (size != 0 && room(b, size)) {
        memcpy(b->data + b->size, data, size);
        b->size += size;
    }
}

void v2_blob_u8(v2_blob *b, uint8_t value)
{
    v2_blob_bytes(b, &value, 1);
}

void v2_blob_u16(v2_blob *b, uint16_t value)
{
    uint8_t bytes[2];

    v2_write_le16(bytes, value);
    v2_blob_bytes(b, bytes, sizeof bytes);
}

void v2_blob_u32(v2_blob *b, uint32_t value)
{
    uint8_t bytes[4];

    v2_write_le32(bytes, value);
    v2_blob_bytes(b, bytes, sizeof bytes);
}

void v2_blob_u64(v2_blob *b, uint64_t value)
{
    v2_blob_u32(b, (uint32_t)value);
    v2_blob_u32(b, (uint32_t)(value >> 32));
}

void v2_blob_bool(v2_blob *b, bool value)
{
    v2_blob_u8(b, value ? 1u : 0u);
}

void v2_blob_string(v2_blob *b, const char *text)
{
    const size_t length = strlen(text);

    if (length > UINT16_MAX) {
        b->failed = true;
        return;
    }
    v2_blob_u16(b, (uint16_t)length);
    v2_blob_bytes(b, text, length);
}

size_t v2_blob_begin(v2_blob *b, const char tag[4])
{
    const size_t begun = b->size;

    v2_blob_bytes(b, tag, 4);
    v2_blob_u32(b, 0);
    return begun;
}

void v2_blob_end(v2_blob *b, size_t begun)
{
    const size_t size = b->size - begun - 8u;

    if (b->failed || b->size < begun + 8u || size > UINT32_MAX) {
        b->failed = true;
        return;
    }
    v2_write_le32(b->data + begun + 4u, (uint32_t)size);
}

void v2_blob_reader_init(v2_blob_reader *r, const void *data, size_t size)
{
    r->data = data;
    r->size = data != NULL ? size : 0;
    r->at = 0;
    r->failed = false;
}

void v2_blob_get_bytes(v2_blob_reader *r, void *out, size_t size)
{
    if (r->failed || size > r->size - r->at) {
        r->failed = true;
        memset(out, 0, size);
        return;
    }
    memcpy(out, r->data + r->at, size);
    r->at += size;
}

uint8_t v2_blob_get_u8(v2_blob_reader *r)
{
    uint8_t value;

    v2_blob_get_bytes(r, &value, 1);
    return value;
}

uint16_t v2_blob_get_u16(v2_blob_reader *r)
{
    uint8_t bytes[2];

    v2_blob_get_bytes(r, bytes, sizeof bytes);
    return v2_read_le16(bytes);
}

uint32_t v2_blob_get_u32(v2_blob_reader *r)
{
    uint8_t bytes[4];

    v2_blob_get_bytes(r, bytes, sizeof bytes);
    return v2_read_le32(bytes);
}

uint64_t v2_blob_get_u64(v2_blob_reader *r)
{
    const uint64_t low = v2_blob_get_u32(r);

    return low | (uint64_t)v2_blob_get_u32(r) << 32;
}

bool v2_blob_get_bool(v2_blob_reader *r)
{
    return v2_blob_get_u8(r) != 0;
}

void v2_blob_get_string(v2_blob_reader *r, char *out, size_t capacity)
{
    const uint16_t length = v2_blob_get_u16(r);

    if (capacity == 0) {
        r->failed = true;
        return;
    }
    if (r->failed || (size_t)length >= capacity || length > r->size - r->at) {
        r->failed = true;
        out[0] = '\0';
        return;
    }
    memcpy(out, r->data + r->at, length);
    out[length] = '\0';
    r->at += length;
}

bool v2_blob_get_chunk(v2_blob_reader *r, const char tag[4], v2_blob_reader *chunk)
{
    char found[4];
    uint32_t size;

    v2_blob_reader_init(chunk, NULL, 0);
    v2_blob_get_bytes(r, found, sizeof found);
    size = v2_blob_get_u32(r);
    if (r->failed || memcmp(found, tag, 4) != 0 || size > r->size - r->at) {
        r->failed = true;
        chunk->failed = true;
        return false;
    }
    v2_blob_reader_init(chunk, r->data + r->at, size);
    r->at += size;
    return true;
}

bool v2_blob_done(const v2_blob_reader *r)
{
    return !r->failed && r->at == r->size;
}
