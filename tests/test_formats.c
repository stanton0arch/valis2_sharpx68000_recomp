/*
 * Tests of src/formats: .A68 (LZSS) packed files and Human68k programs.
 */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "base/bytes.h"
#include "formats/a68.h"
#include "formats/human_exe.h"
#include "formats/ips.h"
#include "test.h"

static void test_lzss_window(void)
{
    uint8_t window[V2_LZSS_WINDOW_SIZE];

    v2_lzss_init_window(window);
    CHECK(window[0] == 0 && window[12] == 0 && window[13] == 1 && window[25] == 1);
    CHECK(window[13 * 255] == 255 && window[13 * 256 - 1] == 255);
    CHECK(window[0xD00] == 0x00 && window[0xD41] == 0x41 && window[0xDFF] == 0xFF);
    CHECK(window[0xE00] == 0xFF && window[0xEFF] == 0x00);
    CHECK(window[0xF00] == 0 && window[0xF7F] == 0);
    CHECK(window[0xF80] == 0x20 && window[0xFED] == 0x20);
    CHECK(window[0xFEE] == 0 && window[0xFFF] == 0);
}

/*
 * Items: literal 'A', literal 'B', reference to the dictionary's ascending run
 * at 0xD41 ("ABC"), then a reference overlapping its own output: 4 bytes from
 * 0xFF2, which holds the fifth output byte ('C').
 */
static const uint8_t k_stream[] = {0x03, 'A', 'B', 0x41, 0xD0, 0xF2, 0xF1};
static const char k_expected[] = "ABABCCCCC";

static void test_lzss_decode(void)
{
    uint8_t out[32];
    v2_a68_result r;
    static const uint8_t undefined[] = {0x00, 0xF0, 0xF0};  /* 3 bytes from 0xFF0 at the start */
    static const uint8_t dictionary[] = {0x00, 0x00, 0x0F}; /* 18 bytes from 0x000 */

    memset(out, 0xEE, sizeof out);
    r = v2_lzss_decode(k_stream, sizeof k_stream, out, 9);
    CHECK(r.status == V2_A68_OK && r.consumed == sizeof k_stream && r.produced == 9);
    CHECK(memcmp(out, k_expected, 9) == 0);
    CHECK(r.undefined_reads == 0);

    r = v2_lzss_decode(k_stream, sizeof k_stream, out, 12);
    CHECK(r.status == V2_A68_TRUNCATED && r.produced == 9);
    r = v2_lzss_decode(k_stream, sizeof k_stream, out, 7);
    CHECK(r.status == V2_A68_TRAILING_DATA && r.produced == 7);

    r = v2_lzss_decode(undefined, sizeof undefined, out, 3);
    CHECK(r.status == V2_A68_OK && r.undefined_reads == 3);

    r = v2_lzss_decode(dictionary, sizeof dictionary, out, 18);
    CHECK(r.status == V2_A68_OK && r.undefined_reads == 0);
    CHECK(out[0] == 0 && out[12] == 0 && out[13] == 1 && out[17] == 1);
}

static void test_a68(void)
{
    uint8_t file[V2_A68_HEADER_SIZE + sizeof k_stream];
    uint8_t out[16];
    v2_a68_header header;
    v2_a68_result r;

    v2_write_be32(file, sizeof k_stream);
    v2_write_be32(file + 4, 9);
    memcpy(file + V2_A68_HEADER_SIZE, k_stream, sizeof k_stream);
    CHECK(v2_a68_read_header(file, sizeof file, &header));
    CHECK(header.packed_size == sizeof k_stream && header.unpacked_size == 9);
    r = v2_a68_unpack(file, sizeof file, out, sizeof out);
    CHECK(r.status == V2_A68_OK && memcmp(out, k_expected, 9) == 0);

    CHECK(!v2_a68_read_header(file, sizeof file - 1, &header)); /* size mismatch */
    r = v2_a68_unpack(file, sizeof file, out, 4);               /* output too small */
    CHECK(r.status == V2_A68_BAD_HEADER);
    v2_write_be32(file + 4, 1000); /* more than a 7-byte stream can produce */
    CHECK(!v2_a68_read_header(file, sizeof file, &header));
}

enum { X_TEXT = 16, X_DATA = 8, X_BSS = 32 };

/* A small .X program: text and data, then the given relocation table. */
static size_t build_x(uint8_t *file, const uint8_t *table, size_t table_size)
{
    const size_t size = V2_EXE_X_HEADER_SIZE + X_TEXT + X_DATA + table_size;

    memset(file, 0, size);
    file[0] = 'H';
    file[1] = 'U';
    v2_write_be32(file + 0x04, 0);
    v2_write_be32(file + 0x08, 0);
    v2_write_be32(file + 0x0C, X_TEXT);
    v2_write_be32(file + 0x10, X_DATA);
    v2_write_be32(file + 0x14, X_BSS);
    v2_write_be32(file + 0x18, (uint32_t)table_size);
    v2_write_be32(file + V2_EXE_X_HEADER_SIZE + 2, 0x00000010u); /* address of the data */
    v2_write_be16(file + V2_EXE_X_HEADER_SIZE + 8, 0x0004);      /* 16-bit address */
    v2_write_be32(file + V2_EXE_X_HEADER_SIZE + 16, 0x00000000u);
    memcpy(file + V2_EXE_X_HEADER_SIZE + X_TEXT + X_DATA, table, table_size);
    return size;
}

typedef struct reloc_list {
    uint32_t offsets[8];
    unsigned widths[8];
    size_t count;
} reloc_list;

static void collect_reloc(void *context, uint32_t offset, unsigned width)
{
    reloc_list *list = context;

    if (list->count < 8) {
        list->offsets[list->count] = offset;
        list->widths[list->count] = width;
    }
    ++list->count;
}

static void test_x_program(void)
{
    /* Long at 2, word at 8 (odd distance 7), long at 16 (long form of distance 8). */
    static const uint8_t table[] = {0x00, 0x02, 0x00, 0x07, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08};
    static const uint8_t overlap[] = {0x00, 0x02, 0x00, 0x02};
    static const uint8_t outside[] = {0x00, 0x01, 0x00, 0x00, 0x00, 0x40};
    uint8_t file[128];
    uint8_t memory[X_TEXT + X_DATA + X_BSS];
    v2_exe_info info;
    size_t size = build_x(file, table, sizeof table);

    CHECK(v2_exe_detect(file, size) == V2_EXE_X);
    CHECK(v2_exe_parse(file, size, &info) == V2_EXE_OK);
    CHECK(info.format == V2_EXE_X && info.text_size == X_TEXT && info.data_size == X_DATA);
    CHECK(info.bss_size == X_BSS && info.reloc_count == 3 && info.reloc_word_count == 1);
    CHECK(info.trailing_bytes == 0 && info.image_offset == V2_EXE_X_HEADER_SIZE);

    memset(memory, 0xAA, sizeof memory);
    CHECK(v2_exe_load(file, size, &info, 0x12340, memory, sizeof memory) == V2_EXE_OK);
    CHECK(v2_read_be32(memory + 2) == 0x00012350u);
    CHECK(v2_read_be16(memory + 8) == 0x2344);
    CHECK(v2_read_be32(memory + 16) == 0x00012340u);
    CHECK(memory[X_TEXT + X_DATA] == 0 && memory[sizeof memory - 1] == 0);
    CHECK(v2_exe_load(file, size, &info, 0x12340, memory, sizeof memory - 1) ==
          V2_EXE_BUFFER_TOO_SMALL);
    {
        reloc_list list = {{0}, {0}, 0};

        CHECK(v2_exe_relocations(file, size, &info, collect_reloc, &list) == V2_EXE_OK);
        CHECK(list.count == 3);
        CHECK(list.offsets[0] == 2 && list.widths[0] == 4);
        CHECK(list.offsets[1] == 8 && list.widths[1] == 2);
        CHECK(list.offsets[2] == 16 && list.widths[2] == 4);
    }

    CHECK(v2_exe_parse(file, size - 1, &info) == V2_EXE_TRUNCATED);
    size = build_x(file, overlap, sizeof overlap);
    CHECK(v2_exe_parse(file, size, &info) == V2_EXE_BAD_RELOCATION);
    size = build_x(file, outside, sizeof outside);
    CHECK(v2_exe_parse(file, size, &info) == V2_EXE_BAD_RELOCATION);

    size = build_x(file, table, sizeof table);
    v2_write_be32(file + 0x08, X_TEXT); /* entry past the text */
    CHECK(v2_exe_parse(file, size, &info) == V2_EXE_BAD_HEADER);
    size = build_x(file, table, sizeof table);
    v2_write_be32(file + 0x3C, 0x100);
    CHECK(v2_exe_parse(file, size, &info) == V2_EXE_BOUND);
}

static void test_z_program(void)
{
    uint8_t file[V2_EXE_Z_HEADER_SIZE + 6];
    uint8_t memory[16];
    v2_exe_info info;

    memset(file, 0, sizeof file);
    file[0] = 0x60;
    file[1] = 0x1A;
    v2_write_be32(file + 0x02, 4);
    v2_write_be32(file + 0x06, 2);
    v2_write_be32(file + 0x0A, 10);
    v2_write_be32(file + 0x16, 0x8000);
    v2_write_be16(file + 0x1A, 0xFFFF);
    memcpy(file + V2_EXE_Z_HEADER_SIZE, "\x4E\x75\x4E\x71\xAB\xCD", 6);

    CHECK(v2_exe_parse(file, sizeof file, &info) == V2_EXE_OK);
    CHECK(info.format == V2_EXE_Z && info.base == 0x8000 && info.entry == 0x8000);
    CHECK(info.text_size == 4 && info.data_size == 2 && info.bss_size == 10);
    memset(memory, 0xAA, sizeof memory);
    CHECK(v2_exe_load(file, sizeof file, &info, 0x8000, memory, sizeof memory) == V2_EXE_OK);
    CHECK(memory[0] == 0x4E && memory[5] == 0xCD && memory[6] == 0 && memory[15] == 0);
    CHECK(v2_exe_load(file, sizeof file, &info, 0x9000, memory, sizeof memory) ==
          V2_EXE_NOT_RELOCATABLE);
    CHECK(v2_exe_parse(file, sizeof file - 1, &info) == V2_EXE_TRUNCATED);
    CHECK(v2_exe_parse((const uint8_t *)"plain data, not a program..", 28, &info) ==
          V2_EXE_NOT_EXECUTABLE);
}

static void test_ips(void)
{
    /* Two bytes at 2, a run of four $EE at 8, then a truncation size equal to the target. */
    static const uint8_t patch[] = {'P', 'A', 'T', 'C', 'H', 0x00, 0x00, 0x02, 0x00, 0x02,
                                    0xAA, 0xBB, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x04,
                                    0xEE, 'E',  'O',  'F',  0x00, 0x00, 0x10};
    static const uint8_t past_end[] = {'P', 'A', 'T', 'C', 'H', 0x00, 0x00, 0x0F,
                                       0x00, 0x02, 0x01, 0x02, 'E', 'O', 'F'};
    static const uint8_t cut[] = {'P', 'A', 'T', 'C', 'H', 0x00, 0x00, 0x02, 0x00, 0x04, 0x01};
    uint8_t target[16];
    uint8_t copy[16];
    v2_ips_report report;

    memset(target, 0x11, sizeof target);
    target[3] = 0xBB; /* already the patched value: written but not changed */
    CHECK(v2_ips_apply(patch, sizeof patch, target, sizeof target, &report) == V2_IPS_OK);
    CHECK(target[1] == 0x11 && target[2] == 0xAA && target[3] == 0xBB && target[4] == 0x11);
    CHECK(target[7] == 0x11 && target[8] == 0xEE && target[11] == 0xEE && target[12] == 0x11);
    CHECK(report.records == 2 && report.runs == 1);
    CHECK(report.bytes_written == 6 && report.bytes_changed == 5);
    CHECK(report.lowest == 2 && report.highest == 12);
    CHECK(report.has_truncation && report.truncation == 16);

    /* Failures leave the target untouched. */
    memcpy(copy, target, sizeof target);
    CHECK(v2_ips_apply(past_end, sizeof past_end, target, sizeof target, &report) ==
          V2_IPS_OUT_OF_RANGE);
    CHECK(v2_ips_apply(cut, sizeof cut, target, sizeof target, &report) == V2_IPS_TRUNCATED);
    CHECK(v2_ips_apply((const uint8_t *)"PATCX", 5, target, sizeof target, &report) ==
          V2_IPS_NOT_IPS);
    CHECK(v2_ips_apply(patch, sizeof patch, target, 15, &report) == V2_IPS_OUT_OF_RANGE);
    CHECK(memcmp(copy, target, sizeof target) == 0);
    CHECK(v2_ips_check(patch, sizeof patch, sizeof target, &report) == V2_IPS_OK);
}

void test_formats(void)
{
    test_lzss_window();
    test_lzss_decode();
    test_a68();
    test_x_program();
    test_z_program();
    test_ips();
}
