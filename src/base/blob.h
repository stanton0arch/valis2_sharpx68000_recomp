/*
 * Binary blobs: what a part of the program writes of its state, and reads
 * back. Integers are little-endian whatever the host; a blob is made of
 * chunks (a tag of four characters, a 32-bit size, then the data), so that
 * each part reads its own and the reader can tell a blob cut short or of
 * another kind.
 *
 * The writer grows as it goes; once out of memory it writes nothing more and
 * says so (failed). The reader never reads past its data: what is missing
 * reads as zeros, and failed is set.
 */
#ifndef V2_BASE_BLOB_H
#define V2_BASE_BLOB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct v2_blob {
    uint8_t *data;
    size_t size;
    size_t capacity;
    bool failed;
} v2_blob;

void v2_blob_init(v2_blob *b);
void v2_blob_free(v2_blob *b);
/* Emptied, its memory kept for what is written next. */
void v2_blob_clear(v2_blob *b);

void v2_blob_u8(v2_blob *b, uint8_t value);
void v2_blob_u16(v2_blob *b, uint16_t value);
void v2_blob_u32(v2_blob *b, uint32_t value);
void v2_blob_u64(v2_blob *b, uint64_t value);
void v2_blob_bool(v2_blob *b, bool value);
void v2_blob_bytes(v2_blob *b, const void *data, size_t size);
/* A text: its length (16 bits) then its bytes. */
void v2_blob_string(v2_blob *b, const char *text);

/* A chunk: its tag and a size written when it ends (returns where, for v2_blob_end). */
size_t v2_blob_begin(v2_blob *b, const char tag[4]);
void v2_blob_end(v2_blob *b, size_t begun);

typedef struct v2_blob_reader {
    const uint8_t *data;
    size_t size;
    size_t at;
    bool failed;
} v2_blob_reader;

void v2_blob_reader_init(v2_blob_reader *r, const void *data, size_t size);

uint8_t v2_blob_get_u8(v2_blob_reader *r);
uint16_t v2_blob_get_u16(v2_blob_reader *r);
uint32_t v2_blob_get_u32(v2_blob_reader *r);
uint64_t v2_blob_get_u64(v2_blob_reader *r);
bool v2_blob_get_bool(v2_blob_reader *r);
void v2_blob_get_bytes(v2_blob_reader *r, void *out, size_t size);
/* A text into out (capacity bytes, terminated); a longer one fails. */
void v2_blob_get_string(v2_blob_reader *r, char *out, size_t capacity);

/*
 * The next chunk, which must have this tag: a reader of its data (and r moved
 * past it); false (r failed) when the next chunk is another or cut short.
 */
bool v2_blob_get_chunk(v2_blob_reader *r, const char tag[4], v2_blob_reader *chunk);
/* True when everything was read, and nothing failed. */
bool v2_blob_done(const v2_blob_reader *r);

#endif
