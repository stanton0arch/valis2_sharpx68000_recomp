/*
 * Tests of the languages: Shift-JIS conversions, language files, the texts of
 * the main program a language replaces, and the packed files of the English
 * translation patch (HLZD, read by the tool that writes the language files).
 */
#include <stdlib.h>
#include <string.h>

#include "lang/hlzd.h"
#include "lang/lang_file.h"
#include "lang/sjis.h"
#include "lang/texts.h"
#include "test.h"

static void test_sjis(void)
{
    uint8_t out[2];
    uint32_t cp;
    char utf8[4];

    /* ASCII stays as it is (0x5C is the backslash), half-width katakana are single bytes. */
    CHECK(v2_sjis_encode('A', out) == 1 && out[0] == 'A');
    CHECK(v2_sjis_encode('\\', out) == 1 && out[0] == 0x5C);
    CHECK(v2_sjis_encode(0xFF71, out) == 1 && out[0] == 0xB1); /* ｱ */
    /* Double-byte characters of JIS X 0208. */
    CHECK(v2_sjis_encode(0x3000, out) == 2 && out[0] == 0x81 && out[1] == 0x40);
    CHECK(v2_sjis_encode(0x3006, out) == 2 && out[0] == 0x81 && out[1] == 0x59);     /* 〆 */
    CHECK(v2_sjis_encode(0x30A2, out) == 2 && out[0] == 0x83 && out[1] == 0x41);     /* ア */
    CHECK(v2_sjis_encode(0x4E9C, out) == 2 && out[0] == 0x88 && out[1] == 0x9F);     /* 亜 */
    CHECK(v2_sjis_encode(0x00E9, out) == 0);                                         /* é: none */
    CHECK(v2_sjis_decode((const uint8_t *)"\x82\x60", 2, &cp) == 2 && cp == 0xFF21); /* Ａ */
    CHECK(v2_sjis_decode((const uint8_t *)"\xB1", 1, &cp) == 1 && cp == 0xFF71);
    CHECK(v2_sjis_decode((const uint8_t *)"\x82", 1, &cp) == 1 && cp == V2_UNICODE_REPLACEMENT);
    CHECK(v2_sjis_decode((const uint8_t *)"\x85\x40", 2, &cp) == 2 &&
          cp == V2_UNICODE_REPLACEMENT); /* a vendor row, not in the table */
    /* Every character of the table goes back to its own code. */
    {
        unsigned bad = 0;

        for (unsigned lead = 0x81; lead <= 0xEA; ++lead) {
            for (unsigned trail = 0x40; trail <= 0xFC; ++trail) {
                const uint32_t u = v2_sjis_double_to_unicode((uint16_t)(lead << 8 | trail));

                if (u != 0 && v2_sjis_double_from_unicode(u) != (lead << 8 | trail)) {
                    ++bad;
                }
            }
        }
        CHECK(bad == 0);
    }
    /* UTF-8. */
    CHECK(v2_utf8_decode("\xE3\x81\x82", 3, &cp) == 3 && cp == 0x3042);
    CHECK(v2_utf8_decode("\xC3\xA9", 2, &cp) == 2 && cp == 0xE9);
    CHECK(v2_utf8_decode("\xE3\x81", 2, &cp) == 1 && cp == V2_UNICODE_REPLACEMENT);
    CHECK(v2_utf8_decode("\xC0\xAF", 2, &cp) == 1 && cp == V2_UNICODE_REPLACEMENT);
    CHECK(v2_utf8_encode(0x3042, utf8) == 3 && memcmp(utf8, "\xE3\x81\x82", 3) == 0);
    CHECK(v2_utf8_encode(0x1F600, utf8) == 4);
    /* Full-width forms of the writer. */
    CHECK(v2_full_width('A') == 0xFF21 && v2_full_width(' ') == 0x3000);
    CHECK(v2_full_width('\'') == 0x2019 && v2_full_width('"') == 0x201D);
    CHECK(v2_full_width(0x3042) == 0x3042);
    CHECK(v2_half_width(0xFF21) == 'A' && v2_half_width(0x3000) == ' ');
    CHECK(v2_half_width(0x2019) == '\'' && v2_half_width(0x3042) == 0x3042);
    for (uint32_t c = 0x20; c < 0x7F; ++c) {
        CHECK(v2_half_width(v2_full_width(c)) == c);
        CHECK(v2_sjis_encode(v2_full_width(c), out) == 2);
    }
}

typedef struct reports {
    unsigned count;
    unsigned last_line;
} reports;

static void count_report(void *context, const char *path, unsigned line, const char *what)
{
    reports *r = context;

    (void)path;
    (void)what;
    ++r->count;
    r->last_line = line;
}

static void test_lang_file(void)
{
    static const char text[] = "\xEF\xBB\xBF# a comment\n"
                               "one = \"a line\"   # and a comment\n"
                               "two =\n"
                               "    \"first\"\n"
                               "\n"
                               "    \"second \\\"quoted\\\" \\\\\"\n"
                               "numbers = 3 6 0x0D -1\n"
                               "empty =\n"
                               "bad line\n"
                               "  \"orphan\"\n"
                               "broken = \"no end\n"
                               "one = \"again\"\r\n";
    v2_lang_file f;
    reports r = {0, 0};
    const v2_lang_entry *e;

    CHECK(v2_lang_file_parse(&f, "test.txt", text, sizeof text - 1, count_report, &r));
    e = v2_lang_file_find(&f, "one");
    CHECK(e != NULL && e->line_count == 1 && strcmp(e->lines[0], "again") == 0 && e->line == 12);
    e = v2_lang_file_find(&f, "two");
    CHECK(e != NULL && e->line_count == 2);
    if (e != NULL && e->line_count == 2) {
        CHECK_STR(e->lines[0], "first");
        CHECK_STR(e->lines[1], "second \"quoted\" \\");
    }
    e = v2_lang_file_find(&f, "numbers");
    CHECK(e != NULL && e->number_count == 4 && e->line_count == 0);
    if (e != NULL && e->number_count == 4) {
        CHECK(e->numbers[0] == 3 && e->numbers[1] == 6 && e->numbers[2] == 13 &&
              e->numbers[3] == -1);
    }
    e = v2_lang_file_find(&f, "empty");
    CHECK(e != NULL && e->line_count == 0 && e->number_count == 0);
    CHECK(v2_lang_file_find(&f, "broken") == NULL);
    /* The line without '=', the orphan line, the missing quote, "one" given twice. */
    CHECK(r.count == 4);
    CHECK(f.count == 4);
    v2_lang_file_free(&f);
}

/* A file of one text entry, for the tests of the texts. */
static void entry_of(v2_lang_entry *e, char **lines, size_t count)
{
    memset(e, 0, sizeof *e);
    e->lines = lines;
    e->line_count = count;
}

static void test_texts_encode(void)
{
    const v2_text *ask = &v2_texts[V2_TEXT_DISK_ASK];
    const v2_text *weapons = &v2_texts[V2_TEXT_EQUIPMENT_WEAPONS];
    const v2_text *message = &v2_texts[V2_TEXT_MESSAGE_FIRST + 1];
    const v2_text *on = &v2_texts[V2_TEXT_DEVELOPER_ON];
    char *ask_lines[] = {"", "Disk {disk}, drive {drive}."};
    char *weapon_lines[] = {"\xE2\x98\x86 Gun", "\xE2\x98\x86 Laser    L"};
    char *message_lines[] = {"  Go!"};
    char *on_lines[] = {"Yes!"};
    v2_lang_entry e;
    v2_text_bytes b;
    char **lines;
    size_t count;

    /* Written: full-width, CR LF between lines, fields recorded, the end mark. */
    entry_of(&e, ask_lines, 2);
    CHECK(v2_text_encode(ask, &e, &b, NULL, NULL));
    CHECK(b.size == 2 + 2 * 16 + 2);
    CHECK(b.data[0] == '\r' && b.data[1] == '\n');
    CHECK(b.data[2] == 0x82 && b.data[3] == 0x63); /* Ｄ */
    CHECK(b.field_offset[0] == 2 + 2 * 5 && b.field_offset[1] == 2 + 2 * 14);
    CHECK(b.data[b.size - 2] == 0x81 && b.data[b.size - 1] == 0x59);
    CHECK(v2_text_decode(ask, &b, &lines, &count));
    CHECK(count == 2 && strcmp(lines[1], ask_lines[1]) == 0 && lines[0][0] == '\0');
    v2_text_lines_free(lines, count);
    v2_text_bytes_free(&b);

    /* Records: 13 full-width characters each, padded with full-width spaces. */
    entry_of(&e, weapon_lines, 2);
    CHECK(v2_text_encode(weapons, &e, &b, NULL, NULL));
    CHECK(b.size == 6u * 26u);
    CHECK(b.data[0] == 0x81 && b.data[1] == 0x99);               /* ☆ */
    CHECK(b.data[24] == 0x81 && b.data[25] == 0x40);             /* padded */
    CHECK(b.data[26 + 22] == 0x82 && b.data[26 + 23] == 0x6B);   /* the L of the second, 12th */
    CHECK(b.data[5 * 26] == 0x81 && b.data[5 * 26 + 1] == 0x40); /* missing ones are blank */
    v2_text_bytes_free(&b);

    /* Lines: padded with spaces to 30 characters, then 0; six of them. */
    entry_of(&e, message_lines, 1);
    CHECK(v2_text_encode(message, &e, &b, NULL, NULL));
    CHECK(b.size == 6u * 31u);
    CHECK(memcmp(b.data, "  Go!   ", 8) == 0 && b.data[30] == 0 && b.data[31] == ' ');
    CHECK(v2_text_decode(message, &b, &lines, &count));
    CHECK(count == 1 && strcmp(lines[0], "  Go!") == 0);
    v2_text_lines_free(lines, count);
    v2_text_bytes_free(&b);

    /* Printed, with a limit: cut to 3 characters (reported). */
    {
        reports r = {0, 0};

        entry_of(&e, on_lines, 1);
        CHECK(v2_text_encode(on, &e, &b, NULL, &r) && b.size == 4 && b.data[3] == 0);
        CHECK(memcmp(b.data, "Yes", 3) == 0);
        v2_text_bytes_free(&b);
    }
}

static void report_text(void *context, const char *id, unsigned line, const char *what)
{
    (void)id;
    (void)line;
    (void)what;
    ++*(unsigned *)context;
}

/* A program image holding the original of the start menu, and nothing else of use. */
static void test_texts_install(void)
{
    static const char file_text[] = "menu.start = \"New Game\"\n"
                                    "menu.save.window = 3 6 13 7\n"
                                    "menu.start.window = 3 4 11 5\n"
                                    "disk.ask.window = 1 2 3\n"
                                    "developer.off = \"OFF\"\n";
    const size_t image_size = 0x30000;
    uint8_t *image = calloc(image_size, 1);
    uint8_t *memory = calloc(V2_TEXT_AREA + V2_TEXT_AREA_SIZE, 1);
    v2_lang_file f;
    v2_texts_report done;
    unsigned problems = 0;

    CHECK(image != NULL && memory != NULL);
    if (image == NULL || memory == NULL) {
        free(image);
        free(memory);
        return;
    }
    /* "OFF" as the original has it: given the same, it is not replaced. */
    memcpy(image + (v2_texts[V2_TEXT_DEVELOPER_OFF].address - V2_TEXTS_PROGRAM_BASE), "OFF", 4);
    CHECK(v2_lang_file_parse(&f, "val1.txt", file_text, sizeof file_text - 1, NULL, NULL));
    CHECK(v2_texts_install(&f, image, image_size, memory, V2_TEXT_AREA + V2_TEXT_AREA_SIZE,
                           report_text, &problems, &done));
    CHECK(done.replaced == 1 && done.layouts == 1 && problems == 1); /* 3 numbers for 4 */
    CHECK(v2_text_replaced(V2_TEXT_MENU_START) && !v2_text_replaced(V2_TEXT_DEVELOPER_OFF));
    CHECK(v2_text_at(V2_TEXT_MENU_START) == V2_TEXT_AREA);
    CHECK(memory[V2_TEXT_AREA] == 0x82 && memory[V2_TEXT_AREA + 1] == 0x6D); /* Ｎ */
    CHECK(v2_text_at(V2_TEXT_DEVELOPER_OFF) == v2_texts[V2_TEXT_DEVELOPER_OFF].address);
    CHECK(v2_text_at(V2_TEXT_MENU_SAVE) == v2_texts[V2_TEXT_MENU_SAVE].address);
    CHECK(v2_layout_value(V2_LAYOUT_MENU_SAVE_WINDOW, 1) == 6);
    CHECK(v2_layout_value(V2_LAYOUT_DISK_ASK_WINDOW, 0) == 8); /* the bad one left out */
    CHECK(v2_text_line_count(V2_TEXT_EQUIPMENT_LABELS) == 4);
    CHECK(v2_text_line_at(V2_TEXT_EQUIPMENT_LABELS, 1) == 0x09ADC6);
    /* Too little memory: nothing replaced. */
    CHECK(!v2_texts_install(&f, image, image_size, memory, 0x100000, NULL, NULL, &done));
    CHECK(v2_text_at(V2_TEXT_MENU_START) == v2_texts[V2_TEXT_MENU_START].address);
    v2_texts_reset();
    CHECK(v2_layout_value(V2_LAYOUT_MENU_SAVE_WINDOW, 1) == 1);
    v2_lang_file_free(&f);
    free(image);
    free(memory);
}

static void test_hlzd(void)
{
    /* A packed block "ABAB" + 4 back (ABABABAB), then a stored block "xyz". */
    static const uint8_t file[] = {
        'H',  'L',  'Z', 'D', 0,    0,    0,   11,  0,  0, 0, 1, 0, 0, 0, 0, /* header */
        1,    0,    0,   9,   0,    8,                                       /* packed, 9 bytes */
        0xC2, 0xA4, 'A', 'B', 0xFE, 0xFE, 0,   0,   0,                       /* flags and bytes */
        0,    0,    0,   3,   0,    3,    'x', 'y', 'z'};                    /* stored */
    static const uint8_t damaged[] = {'H', 'L', 'Z', 'D', 0, 0, 0, 0, 0, 0, 0, 0,
                                      0,   0,   0,   0,   7, 0, 0, 1, 0, 0, 0};
    uint8_t *out = NULL;
    size_t size = 0;
    const char *why = NULL;

    CHECK(hlzd_is_packed(file, sizeof file));
    CHECK(hlzd_unpack(file, sizeof file, &out, &size, &why));
    CHECK(size == 11 && out != NULL && memcmp(out, "ABABABABxyz", 11) == 0);
    free(out);
    CHECK(!hlzd_unpack(damaged, sizeof damaged, &out, &size, &why) && out == NULL);
    CHECK(!hlzd_unpack((const uint8_t *)"LZSS", 4, &out, &size, &why));
}

void test_lang(void)
{
    test_sjis();
    test_lang_file();
    test_texts_encode();
    test_texts_install();
    test_hlzd();
}
