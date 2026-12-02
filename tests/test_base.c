/*
 * Tests of src/base: byte order helpers, CRC-32, SHA-1, paths and files, bitmaps.
 */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "base/blob.h"
#include "base/bmp.h"
#include "base/bytes.h"
#include "base/crc32.h"
#include "base/fs.h"
#include "base/sha1.h"
#include "test.h"

static void test_bytes(void)
{
    uint8_t b[4] = {0x12, 0x34, 0x56, 0x78};

    CHECK(v2_read_be16(b) == 0x1234);
    CHECK(v2_read_be32(b) == 0x12345678u);
    CHECK(v2_read_le16(b) == 0x3412);
    CHECK(v2_read_le32(b) == 0x78563412u);
    v2_write_be32(b, 0xA1B2C3D4u);
    CHECK(b[0] == 0xA1 && b[1] == 0xB2 && b[2] == 0xC3 && b[3] == 0xD4);
    v2_write_le32(b, 0xA1B2C3D4u);
    CHECK(b[0] == 0xD4 && b[3] == 0xA1);
    v2_write_be16(b, 0xBEEF);
    CHECK(b[0] == 0xBE && b[1] == 0xEF);
    v2_write_le16(b, 0xBEEF);
    CHECK(b[0] == 0xEF && b[1] == 0xBE);
}

static void test_crc32(void)
{
    static const char text[] = "123456789";

    CHECK(v2_crc32(text, 9) == 0xCBF43926u);
    CHECK(v2_crc32("", 0) == 0);
    CHECK(v2_crc32_update(v2_crc32(text, 4), text + 4, 5) == 0xCBF43926u);
}

static void test_sha1(void)
{
    char hex[V2_SHA1_HEX_SIZE];
    uint8_t digest[V2_SHA1_DIGEST_SIZE];
    uint8_t *block = malloc(1000);
    v2_sha1_ctx ctx;
    size_t done = 0;
    size_t piece = 1;

    v2_sha1_hex("abc", 3, hex);
    CHECK_STR(hex, "a9993e364706816aba3e25717850c26c9cd0d89d");
    v2_sha1_hex("", 0, hex);
    CHECK_STR(hex, "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    v2_sha1_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, hex);
    CHECK_STR(hex, "84983e441c3bd26ebaae4aa1f95129e5e54670f1");

    /* One million 'a', fed in pieces of varying sizes. */
    CHECK(block != NULL);
    if (block == NULL) {
        return;
    }
    memset(block, 'a', 1000);
    v2_sha1_init(&ctx);
    while (done < 1000000) {
        const size_t take = (piece < 1000000 - done) ? piece : 1000000 - done;

        v2_sha1_update(&ctx, block, take);
        done += take;
        piece = piece % 997 + 1;
    }
    v2_sha1_final(&ctx, digest);
    v2_sha1_digest_to_hex(digest, hex);
    CHECK_STR(hex, "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    free(block);
}

static void test_paths(void)
{
    char out[64];

    CHECK(v2_path_join(out, sizeof out, "a/b", "c.txt"));
    CHECK_STR(out, "a/b/c.txt");
    CHECK(v2_path_join(out, sizeof out, "a/", "c"));
    CHECK_STR(out, "a/c");
    CHECK(v2_path_join(out, sizeof out, "", "c"));
    CHECK_STR(out, "c");
    CHECK(!v2_path_join(out, 4, "abc", "def"));
    CHECK_STR(v2_path_file_name("a/b/c.txt"), "c.txt");
    CHECK_STR(v2_path_file_name("c.txt"), "c.txt");
    CHECK(v2_path_parent(out, sizeof out, "a/b/c.txt"));
    CHECK_STR(out, "a/b");
    CHECK(v2_path_parent(out, sizeof out, "c.txt"));
    CHECK_STR(out, "");
    CHECK(v2_path_parent(out, sizeof out, "/c"));
    CHECK_STR(out, "/");
#if defined(_WIN32)
    CHECK(v2_path_parent(out, sizeof out, "C:\\dir\\file"));
    CHECK_STR(out, "C:\\dir");
    CHECK(v2_path_parent(out, sizeof out, "C:\\file"));
    CHECK_STR(out, "C:\\");
#endif
}

typedef struct listing {
    bool saw_dir;
    bool saw_unicode;
    int entries;
} listing;

#define UNICODE_NAME "caf\xC3\xA9_\xE3\x83\x90.bin" /* "café_バ.bin" in UTF-8 */

static bool list_visit(void *context, const char *name, bool is_dir)
{
    listing *l = context;

    ++l->entries;
    if (is_dir && strcmp(name, "deeper") == 0) {
        l->saw_dir = true;
    }
    if (!is_dir && strcmp(name, UNICODE_NAME) == 0) {
        l->saw_unicode = true;
    }
    return true;
}

static void test_files(void)
{
    static const char root[] = "v2_test_tmp";
    static const char sub[] = "v2_test_tmp/sub";
    static const char dir[] = "v2_test_tmp/sub/deeper";
    static const char file[] = "v2_test_tmp/sub/deeper/data.bin";
    static const char unicode[] = "v2_test_tmp/sub/" UNICODE_NAME;
    uint8_t payload[300];
    uint8_t *data = NULL;
    size_t size = 0;
    listing l = {false, false, 0};

    for (size_t i = 0; i < sizeof payload; ++i) {
        payload[i] = (uint8_t)(i * 7u);
    }
    /* Leftovers of an interrupted run. */
    v2_fs_remove_file(file);
    v2_fs_remove_file(unicode);
    v2_fs_remove_dir(dir);
    v2_fs_remove_dir(sub);
    v2_fs_remove_dir(root);

    CHECK(v2_fs_make_dirs(dir));
    CHECK(v2_fs_is_dir(dir));
    CHECK(v2_fs_make_dirs(dir));
    CHECK(v2_fs_write_file(file, payload, sizeof payload));
    CHECK(v2_fs_is_file(file));
    CHECK(!v2_fs_is_dir(file));
    CHECK(v2_fs_read_file(file, 1000, &data, &size));
    CHECK(data != NULL && size == sizeof payload && memcmp(data, payload, size) == 0);
    free(data);
    CHECK(!v2_fs_read_file(file, 100, &data, &size));
    CHECK(data == NULL);

    CHECK(v2_fs_write_file(unicode, payload, 10));
    CHECK(v2_fs_is_file(unicode));
    CHECK(v2_fs_list_dir(sub, list_visit, &l));
    CHECK(l.entries == 2 && l.saw_dir && l.saw_unicode);

    /* A file renamed over another: the other replaced. */
    CHECK(v2_fs_rename(unicode, file));
    CHECK(!v2_fs_is_file(unicode));
    CHECK(v2_fs_read_file(file, 1000, &data, &size));
    CHECK(data != NULL && size == 10 && memcmp(data, payload, 10) == 0);
    free(data);
    CHECK(!v2_fs_rename(unicode, file)); /* nothing to rename */

    CHECK(v2_fs_remove_file(file));
    CHECK(v2_fs_remove_dir(dir));
    CHECK(v2_fs_remove_dir(sub));
    CHECK(v2_fs_remove_dir(root));
    CHECK(!v2_fs_is_dir(root));
}

static void test_bmp(void)
{
    static const char path[] = "v2_test_bmp.bmp";
    uint32_t pixels[5 * 3]; /* rows of 15 bytes, padded to 16 */
    uint32_t back[5 * 3];
    uint8_t *data = NULL;
    size_t size = 0;

    for (unsigned i = 0; i < 15; ++i) {
        pixels[i] = (uint32_t)(i * 0x110000u + i * 0x000F00u + (255u - i * 9u));
    }
    CHECK(v2_bmp_write(path, pixels, 5, 3));
    CHECK(v2_fs_read_file(path, 4096, &data, &size));
    CHECK(data != NULL && size == 54 + 16 * 3 && data[0] == 'B' && data[1] == 'M');
    /* The bottom row first, blue green red. */
    CHECK(data != NULL && data[54] == (uint8_t)pixels[10] && data[56] == (uint8_t)(pixels[10] >> 16));
    memset(back, 0, sizeof back);
    CHECK(v2_bmp_read(path, back, 5, 3));
    CHECK(memcmp(back, pixels, sizeof back) == 0);
    CHECK(!v2_bmp_read(path, back, 5, 4)); /* not of that size */
    if (data != NULL) {
        /* Top-down, as some writers make them. */
        uint8_t *flipped = malloc(size);

        CHECK(flipped != NULL);
        if (flipped != NULL) {
            memcpy(flipped, data, 54);
            v2_write_le32(flipped + 22, (uint32_t)-3);
            for (int y = 0; y < 3; ++y) {
                memcpy(flipped + 54 + 16 * y, data + 54 + 16 * (2 - y), 16);
            }
            memset(back, 0, sizeof back);
            CHECK(v2_bmp_decode(flipped, size, back, 5, 3));
            CHECK(memcmp(back, pixels, sizeof back) == 0);
            CHECK(!v2_bmp_decode(flipped, 60, back, 5, 3)); /* cut short */
            flipped[0] = 'X';
            CHECK(!v2_bmp_decode(flipped, size, back, 5, 3));
            free(flipped);
        }
    }
    free(data);
    v2_fs_remove_file(path);
    CHECK(!v2_bmp_read(path, back, 5, 3));
}

static void test_blob(void)
{
    v2_blob b;
    v2_blob_reader r;
    v2_blob_reader chunk;
    size_t at;
    char text[8];
    uint8_t bytes[3];

    v2_blob_init(&b);
    v2_blob_u8(&b, 0xA5);
    at = v2_blob_begin(&b, "TEST");
    v2_blob_u16(&b, 0x1234);
    v2_blob_u32(&b, 0xDEADBEEFu);
    v2_blob_u64(&b, 0x0123456789ABCDEFull);
    v2_blob_bool(&b, true);
    v2_blob_string(&b, "abc");
    v2_blob_bytes(&b, "\x01\x02\x03", 3);
    v2_blob_end(&b, at);
    v2_blob_u8(&b, 0x5A);
    CHECK(!b.failed && b.size == 1 + 8 + 2 + 4 + 8 + 1 + 5 + 3 + 1);
    CHECK(b.data[1] == 'T' && b.data[5] == 23 && b.data[9] == 0x34); /* size, little-endian */

    v2_blob_reader_init(&r, b.data, b.size);
    CHECK(v2_blob_get_u8(&r) == 0xA5);
    CHECK(!v2_blob_get_chunk(&r, "OTHR", &chunk) && r.failed); /* another tag */
    v2_blob_reader_init(&r, b.data, b.size);
    v2_blob_get_u8(&r);
    CHECK(v2_blob_get_chunk(&r, "TEST", &chunk));
    CHECK(v2_blob_get_u16(&chunk) == 0x1234 && v2_blob_get_u32(&chunk) == 0xDEADBEEFu);
    CHECK(v2_blob_get_u64(&chunk) == 0x0123456789ABCDEFull && v2_blob_get_bool(&chunk));
    v2_blob_get_string(&chunk, text, sizeof text);
    CHECK_STR(text, "abc");
    v2_blob_get_bytes(&chunk, bytes, 3);
    CHECK(bytes[2] == 3 && v2_blob_done(&chunk));
    CHECK(v2_blob_get_u8(&chunk) == 0 && chunk.failed); /* past its end: zero, failed */
    CHECK(v2_blob_get_u8(&r) == 0x5A && v2_blob_done(&r));

    /* A string longer than the room for it; a blob cut short. */
    v2_blob_reader_init(&r, b.data + 9 + 15, 5);
    v2_blob_get_string(&r, text, 3);
    CHECK(r.failed && text[0] == '\0');
    v2_blob_reader_init(&r, b.data, 6);
    v2_blob_get_u8(&r);
    CHECK(!v2_blob_get_chunk(&r, "TEST", &chunk));

    /* Emptied, the memory kept. */
    v2_blob_clear(&b);
    CHECK(b.size == 0 && b.capacity >= 4096 && !b.failed);
    v2_blob_free(&b);
    CHECK(b.data == NULL && b.capacity == 0);
}

void test_base(void)
{
    test_bytes();
    test_crc32();
    test_sha1();
    test_paths();
    test_files();
    test_bmp();
    test_blob();
}
