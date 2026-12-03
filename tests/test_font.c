/*
 * Tests of the character ROM image: Shift-JIS and JIS codes, ROM layout, BDF
 * reading and glyph placement, font selection in a directory, ROM dumps, and
 * the IOCS text calls that use the image.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "font/bdf.h"
#include "font/cgrom.h"
#include "hle/hle_internal.h"
#include "machine/machine.h"
#include "test.h"

static void test_codes(void)
{
    unsigned index = 0;
    v2_font_location where;

    CHECK(v2_sjis_to_jis(0x8140) == 0x2121); /* full-width space */
    CHECK(v2_sjis_to_jis(0x829F) == 0x2421); /* small hiragana a */
    CHECK(v2_sjis_to_jis(0x8340) == 0x2521); /* small katakana a */
    CHECK(v2_sjis_to_jis(0x889F) == 0x3021); /* first level-1 kanji */
    CHECK(v2_sjis_to_jis(0x9F40) == 0x5D21);
    CHECK(v2_sjis_to_jis(0x9F9F) == 0x5E21);
    CHECK(v2_sjis_to_jis(0xE040) == 0x5F21);
    CHECK(v2_sjis_to_jis(0xEAA4) == 0x7426); /* last JIS X 0208 kanji */
    CHECK(v2_sjis_to_jis(0x8180) == 0x2160); /* the gap at $7F in the second byte */
    CHECK(v2_sjis_to_jis(0x817F) == 0);
    CHECK(v2_sjis_to_jis(0x8000) == 0);
    CHECK(v2_sjis_to_jis(0x0041) == 0);
    CHECK(v2_sjis_to_jis(0xF040) == 0);

    CHECK(v2_cgrom_full16_index(0x2121, &index) && index == 0);
    CHECK(v2_cgrom_full16_index(0x2421, &index) && index == 3 * 94);
    CHECK(v2_cgrom_full16_index(0x287E, &index) && index == 8 * 94 - 1);
    CHECK(v2_cgrom_full16_index(0x3021, &index) && index == 8 * 94);
    CHECK(v2_cgrom_full16_index(0x7426, &index) && index == 76 * 94 + 5);
    CHECK(!v2_cgrom_full16_index(0x2921, &index)); /* rows $29-$2F have no place */
    CHECK(!v2_cgrom_full16_index(0x7521, &index));
    CHECK(!v2_cgrom_full16_index(0x2120, &index));
    CHECK(76 * 94 + 93 < V2_CGROM_FULL16_GLYPHS);
    CHECK(V2_CGROM_FULL16 + V2_CGROM_FULL16_GLYPHS * 32 <= V2_CGROM_HALF8);

    where = v2_cgrom_locate16(0x41);
    CHECK(where.offset == 0x3A800 + 0x41 * 16 && where.bytes_per_row == 1 && where.rows == 16);
    where = v2_cgrom_locate16(0x8140);
    CHECK(where.offset == 0 && where.bytes_per_row == 2);
    where = v2_cgrom_locate16(0x889F);
    CHECK(where.offset == 8 * 94 * 32);
    where = v2_cgrom_locate16(0x83E0); /* JIS $2662, an unassigned cell of row 6: its place */
    CHECK(where.offset == (5 * 94 + (0x62 - 0x21)) * 32);
    where = v2_cgrom_locate16(0x8000);
    CHECK(where.offset == 0 && where.bytes_per_row == 2);
}

/* A 16-dot JIS X 0208 font with the glyph of hiragana small a (JIS $2421). */
static const char k_full_font[] =
    "STARTFONT 2.1\n"
    "COMMENT test font\n"
    "FONT -Test-Gothic-Medium-R-Normal--16-150-75-75-C-160-JISX0208.1983-0\n"
    "SIZE 16 75 75\n"
    "FONTBOUNDINGBOX 16 16 0 -2\n"
    "STARTPROPERTIES 6\n"
    "FAMILY_NAME \"Gothic\"\n"
    "WEIGHT_NAME \"Medium\"\n"
    "SLANT \"R\"\n"
    "PIXEL_SIZE 16\n"
    "CHARSET_REGISTRY \"JISX0208.1983\"\n"
    "CHARSET_ENCODING \"0\"\n"
    "FONT_ASCENT 14\n"
    "FONT_DESCENT 2\n"
    "ENDPROPERTIES\n"
    "CHARS 2\n"
    "STARTCHAR 2421\n"
    "ENCODING 9249\n"
    "SWIDTH 1000 0\n"
    "DWIDTH 16 0\n"
    "BBX 16 16 0 -2\n"
    "BITMAP\n"
    "8001\n0000\n0000\n0000\n0000\n0000\n0000\n0000\n"
    "0000\n0000\n0000\n0000\n0000\n0000\n0000\nFFFF\n"
    "ENDCHAR\n"
    "STARTCHAR 2921\n"
    "ENCODING 10529\n"
    "BBX 16 16 0 -2\n"
    "BITMAP\n"
    "FFFF\nFFFF\nFFFF\nFFFF\nFFFF\nFFFF\nFFFF\nFFFF\n"
    "FFFF\nFFFF\nFFFF\nFFFF\nFFFF\nFFFF\nFFFF\nFFFF\n"
    "ENDCHAR\n"
    "ENDFONT\n";

/* An 8x16 JIS X 0201 font: 'A' with a smaller box (12 rows from the baseline). */
static const char k_half_font[] =
    "STARTFONT 2.1\n"
    "FONTBOUNDINGBOX 8 16 0 -2\n"
    "STARTPROPERTIES 4\n"
    "PIXEL_SIZE 16\n"
    "CHARSET_REGISTRY \"JISX0201.1976\"\n"
    "CHARSET_ENCODING \"0\"\n"
    "FONT_ASCENT 14\n"
    "ENDPROPERTIES\n"
    "CHARS 2\n"
    "STARTCHAR A\n"
    "ENCODING 65\n"
    "BBX 6 12 1 0\n"
    "BITMAP\n"
    "FC\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n84\n"
    "ENDCHAR\n"
    "STARTCHAR kana\n"
    "ENCODING 177\n"
    "BBX 8 16 0 -2\n"
    "BITMAP\n"
    "FF\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n01\n"
    "ENDCHAR\n"
    "ENDFONT\n";

/* ISO 8859-1 font: only its ASCII part is used. */
static const char k_latin_font[] =
    "STARTFONT 2.1\n"
    "FONTBOUNDINGBOX 8 16 0 -2\n"
    "STARTPROPERTIES 3\n"
    "PIXEL_SIZE 16\n"
    "CHARSET_REGISTRY \"ISO8859\"\n"
    "CHARSET_ENCODING \"1\"\n"
    "ENDPROPERTIES\n"
    "CHARS 2\n"
    "STARTCHAR A\nENCODING 65\nBBX 8 16 0 -2\nBITMAP\n"
    "AA\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\nENDCHAR\n"
    "STARTCHAR eacute\nENCODING 233\nBBX 8 16 0 -2\nBITMAP\n"
    "FF\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\n00\nENDCHAR\n"
    "ENDFONT\n";

static char *with_replacement(const char *text, const char *from, const char *to)
{
    const char *at = strstr(text, from);
    const size_t length = strlen(text) - strlen(from) + strlen(to);
    char *out = malloc(length + 1);

    if (out == NULL || at == NULL) {
        free(out);
        return NULL;
    }
    memcpy(out, text, (size_t)(at - text));
    strcpy(out + (at - text), to);
    strcat(out, at + strlen(from));
    return out;
}

typedef struct glyph_count {
    unsigned glyphs;
    long last_encoding;
    int last_y;
} glyph_count;

static void count_glyph(void *context, const v2_bdf_font *font, const v2_bdf_glyph *glyph)
{
    glyph_count *c = context;

    (void)font;
    ++c->glyphs;
    c->last_encoding = glyph->encoding;
    c->last_y = glyph->y;
}

static void test_bdf(void)
{
    v2_bdf_font font;
    glyph_count count = {0, 0, 0};

    CHECK(v2_bdf_parse_header(k_full_font, sizeof k_full_font - 1, &font));
    CHECK_STR(font.registry, "JISX0208.1983");
    CHECK_STR(font.encoding, "0");
    CHECK_STR(font.family, "Gothic");
    CHECK_STR(font.weight, "Medium");
    CHECK_STR(font.slant, "R");
    CHECK(font.pixel_size == 16 && font.ascent == 14 && font.descent == 2);
    CHECK(font.box_width == 16 && font.box_height == 16 && font.box_x == 0 && font.box_y == -2);
    CHECK(font.glyphs == 2);
    CHECK(v2_bdf_parse(k_full_font, sizeof k_full_font - 1, &font, count_glyph, &count));
    CHECK(count.glyphs == 2 && count.last_encoding == 10529 && count.last_y == -2);
    /* The beginning of a file is enough for the header. */
    CHECK(v2_bdf_parse_header(k_full_font, 200, &font));
    CHECK(!v2_bdf_parse_header("not a font\n", 11, &font));
    /* Without FONT_ASCENT, the ascent comes from the bounding box. */
    CHECK(v2_bdf_parse_header(k_latin_font, sizeof k_latin_font - 1, &font));
    CHECK(font.ascent == 14 && font.descent == 2);
}

static void test_placement(void)
{
    uint8_t *image = calloc(1, V2_CGROM_IMAGE_SIZE);
    const uint8_t *g;
    char *bold;
    char *small;

    if (image == NULL) {
        CHECK(!"out of memory");
        return;
    }
    CHECK(v2_cgrom_add_bdf(image, k_full_font, sizeof k_full_font - 1) == 1); /* $2921: no place */
    g = image + 3 * 94 * 32;
    CHECK(g[0] == 0x80 && g[1] == 0x01 && g[2] == 0 && g[30] == 0xFF && g[31] == 0xFF);

    CHECK(v2_cgrom_add_bdf(image, k_half_font, sizeof k_half_font - 1) == 2);
    g = image + V2_CGROM_HALF16 + 65 * 16;
    /* 12 rows above the baseline: rows 2-13 of the cell, one dot to the right. */
    CHECK(g[0] == 0 && g[1] == 0 && g[2] == 0x7E && g[3] == 0 && g[13] == 0x42 && g[14] == 0);
    g = image + V2_CGROM_HALF16 + 177 * 16;
    CHECK(g[0] == 0xFF && g[15] == 0x01);

    memset(image + V2_CGROM_HALF16, 0, 256 * 16);
    CHECK(v2_cgrom_add_bdf(image, k_latin_font, sizeof k_latin_font - 1) == 1);
    CHECK(image[V2_CGROM_HALF16 + 65 * 16] == 0xAA);
    CHECK(image[V2_CGROM_HALF16 + 233 * 16] == 0);

    /* Bold, slanted and other sizes are not used. */
    bold = with_replacement(k_full_font, "\"Medium\"", "\"Bold\"");
    small = with_replacement(k_full_font, "PIXEL_SIZE 16\n", "PIXEL_SIZE 14\n");
    CHECK(bold != NULL && small != NULL);
    if (bold != NULL && small != NULL) {
        char *small2 = with_replacement(small, "FONT_DESCENT 2", "FONT_DESCENT 0");

        CHECK(v2_cgrom_add_bdf(image, bold, strlen(bold)) == 0);
        CHECK(small2 != NULL && v2_cgrom_add_bdf(image, small2, strlen(small2)) == 0);
        free(small2);
    }
    free(bold);
    free(small);
    free(image);
}

static void write_text(const char *path, const char *text)
{
    CHECK(v2_fs_write_file(path, text, strlen(text)));
}

static void test_font_directory(void)
{
    const char *dir = "font_test";
    uint8_t *image = calloc(1, V2_CGROM_IMAGE_SIZE);
    v2_cgrom_report report;
    char *other;
    char *bold;

    if (image == NULL) {
        CHECK(!"out of memory");
        return;
    }
    CHECK(v2_fs_make_dirs(dir));
    /* The preferred name wins over another regular font of the same kind. */
    other = with_replacement(k_full_font, "8001\n", "0001\n");
    bold = with_replacement(k_full_font, "\"Medium\"", "\"Bold\"");
    if (other != NULL && bold != NULL) {
        write_text("font_test/another16.bdf", other);
        write_text("font_test/shnmk16b.bdf", bold);
        write_text("font_test/shnmk16.bdf", k_full_font);
        write_text("font_test/half.bdf", k_half_font);
        write_text("font_test/latin.bdf", k_latin_font);
        write_text("font_test/readme.txt", "not a font");
        CHECK(v2_cgrom_build_from_bdf_dir(image, dir, &report));
        CHECK(!report.dump);
        CHECK(report.full16 == 1);
        CHECK(report.half16 == 2); /* 'A' and the kana from the JIS X 0201 font; no ASCII left */
        CHECK(strstr(report.source, "shnmk16.bdf") != NULL);
        CHECK(strstr(report.source, "half.bdf") != NULL);
        CHECK(strstr(report.source, "another16.bdf") == NULL);
        CHECK(image[3 * 94 * 32] == 0x80);
        CHECK(image[V2_CGROM_HALF16 + 65 * 16 + 2] == 0x7E); /* JIS X 0201 before ISO 8859-1 */
        /* Characters with no code: in a chosen 8x16 cell, or in the middle of a 16x16 one. */
        {
            const uint32_t eacute[2] = {0xE9, 0x2603};
            const uint8_t half_codes[2] = {0x0E, 0x0F};
            const uint16_t full_codes[2] = {0x8440, 0x8441};
            unsigned index = 0;

            CHECK(v2_cgrom_add_extra_half(image, dir, eacute, half_codes, 2) == 1);
            CHECK(image[V2_CGROM_HALF16 + 0x0E * 16] == 0xFF &&
                  image[V2_CGROM_HALF16 + 0x0F * 16] == 0);
            CHECK(v2_cgrom_full16_index(v2_sjis_to_jis(0x8440), &index) && index == 6 * 94);
            CHECK(v2_cgrom_add_extra_full(image, dir, eacute, full_codes, 2) == 1);
            CHECK(image[index * 32] == 0x0F && image[index * 32 + 1] == 0xF0 &&
                  image[index * 32 + 2] == 0 && image[index * 32 + 31] == 0);
        }
    }
    free(other);
    free(bold);
    v2_fs_remove_file("font_test/another16.bdf");
    v2_fs_remove_file("font_test/shnmk16b.bdf");
    v2_fs_remove_file("font_test/shnmk16.bdf");
    v2_fs_remove_file("font_test/half.bdf");
    v2_fs_remove_file("font_test/latin.bdf");
    v2_fs_remove_file("font_test/readme.txt");
    CHECK(!v2_cgrom_build_from_bdf_dir(image, dir, &report)); /* empty directory */

    /* ROM dumps: exactly 768 KiB. */
    memset(image, 0x5A, V2_CGROM_IMAGE_SIZE);
    CHECK(v2_fs_write_file("font_test/CGROM.DAT", image, V2_CGROM_IMAGE_SIZE));
    CHECK(v2_fs_write_file("font_test/short.dat", image, 1000));
    memset(image, 0, V2_CGROM_IMAGE_SIZE);
    CHECK(!v2_cgrom_load_dump(image, "font_test/short.dat", &report));
    CHECK(image[0] == 0);
    CHECK(v2_cgrom_load_dump(image, "font_test/CGROM.DAT", &report));
    CHECK(report.dump && image[0] == 0x5A && image[V2_CGROM_IMAGE_SIZE - 1] == 0x5A);
    v2_fs_remove_file("font_test/CGROM.DAT");
    v2_fs_remove_file("font_test/short.dat");
    v2_fs_remove_dir(dir);
    free(image);
}

/* IOCS _FNTADR and console output into the text VRAM. */
static void test_iocs_text(void)
{
    static v2_disk_set set;
    static v2_machine m;
    v2_hle *h;
    const uint32_t string = 0x1000;
    const char *text = "A\x82\x9F"; /* 'A', then hiragana small a */

    memset(&set, 0, sizeof set);
    if (!v2_machine_create(&m, 1024u * 1024u)) {
        CHECK(!"machine creation");
        return;
    }
    h = v2_hle_create(&m, &set, "font_test_save");
    CHECK(h != NULL);
    if (h == NULL) {
        v2_machine_destroy(&m);
        return;
    }
    iocs_init(h);
    v2_cgrom_add_bdf(m.cgrom, k_full_font, sizeof k_full_font - 1);
    v2_cgrom_add_bdf(m.cgrom, k_half_font, sizeof k_half_font - 1);
    m.cgrom_loaded = true;

    /* _FNTADR: address in the ROM area, bytes per row - 1, rows - 1. */
    m.cpu.d[1] = 0x829F;
    m.cpu.d[2] = 8;
    CHECK(iocs_call(h, 0x16));
    CHECK(m.cpu.d[0] == V2_CGROM_BASE + 3 * 94 * 32 && m.cpu.d[1] == 1 && m.cpu.d[2] == 15);
    CHECK(v2_bus_read16(&m, m.cpu.d[0]) == 0x8001);
    m.cpu.d[1] = 0x41;
    m.cpu.d[2] = 8;
    CHECK(iocs_call(h, 0x16));
    CHECK(m.cpu.d[0] == V2_CGROM_BASE + 0x3A800 + 0x41 * 16 && m.cpu.d[1] == 0);

    /* _B_LOCATE, _B_COLOR, _B_PRINT: colour 2 draws in plane 1 only. */
    m.cpu.d[1] = 2;
    m.cpu.d[2] = 3;
    CHECK(iocs_call(h, 0x23));
    m.cpu.d[1] = 2;
    CHECK(iocs_call(h, 0x22));
    memcpy(m.ram + string, text, strlen(text) + 1);
    m.cpu.a[1] = string;
    CHECK(iocs_call(h, 0x21));
    {
        const uint32_t cell = (3u * 16u) * 128u + 2u; /* row 3, column 2 */

        CHECK(m.tvram[0x20000 + cell + 2 * 128] == 0x7E); /* 'A' row 2, plane 1 */
        CHECK(m.tvram[cell + 2 * 128] == 0);              /* plane 0 cleared */
        CHECK(m.tvram[0x20000 + cell + 1] == 0x80 && m.tvram[0x20000 + cell + 2] == 0x01);
        CHECK(m.tvram[0x20000 + cell + 15 * 128 + 1] == 0xFF);
    }
    CHECK(m.cpu.d[0] == (5u << 16 | 3u)); /* cursor after one half and one full-width character */
    CHECK(m.cpu.a[1] == string + 4);

    /* Bold (attribute bit 2) and reverse (bit 3). */
    m.cpu.d[1] = 0;
    m.cpu.d[2] = 0;
    CHECK(iocs_call(h, 0x23));
    m.cpu.d[1] = 1 | 4;
    CHECK(iocs_call(h, 0x22));
    m.cpu.d[1] = 0x41;
    CHECK(iocs_call(h, 0x20));
    CHECK(m.tvram[2 * 128] == 0x7F); /* $7E | $3F */
    m.cpu.d[1] = 1 | 8;
    CHECK(iocs_call(h, 0x22));
    m.cpu.d[1] = 0x41;
    CHECK(iocs_call(h, 0x20));
    CHECK(m.tvram[1 + 2 * 128] == 0x81 && m.tvram[1] == 0xFF);

    v2_hle_destroy(h);
    v2_machine_destroy(&m);
}

void test_font(void)
{
    test_codes();
    test_bdf();
    test_placement();
    test_font_directory();
    test_iocs_text();
}
