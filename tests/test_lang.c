/*
 * Tests of the languages: Shift-JIS conversions, language files, the texts of
 * the main program a language replaces, and the packed files of the English
 * translation patch (HLZD, read by the tool that writes the language files).
 */
#include <stdlib.h>
#include <string.h>

#include "lang/ending.h"
#include "lang/glyphs.h"
#include "lang/hlzd.h"
#include "base/fs.h"
#include "lang/images.h"
#include "lang/lang.h"
#include "lang/lang_file.h"
#include "lang/scripts.h"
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

static void count_script_report(void *context, const char *file, unsigned line, const char *what)
{
    (void)file;
    (void)line;
    (void)what;
    ++*(unsigned *)context;
}

/* A text script: lines in Shift-JIS ended by CR LF; ASCII in quotes is half-width dialogue. */
static void test_scripts_text(void)
{
    const v2_script *s = &v2_scripts[V2_SCRIPT_CUTSCENE_1];
    static const char text[] = "BUNS 1\n* \"\xEF\xBC\xBA\"\r\n* \"Hello, world!\"";
    uint8_t *bytes = NULL;
    size_t size = 0;
    bool half = false;
    char *back = NULL;
    char why[160];

    CHECK(s->kind == V2_SCRIPT_TEXT && s->capacity == 0x8000);
    CHECK(v2_script_encode(s, text, sizeof text - 1, &bytes, &size, &half, NULL, NULL));
    CHECK(half);
    CHECK(size == 35 && memcmp(bytes, "BUNS 1\r\n* \"\x82\x79\"\r\n* \"Hello, world!\"\r\n", 35) == 0);
    /* Read back: CR LF become LF, and the same bytes come again. */
    CHECK(v2_script_decode(s, bytes, size, false, &back, why, sizeof why));
    CHECK(back != NULL && strcmp(back, "BUNS 1\n* \"\xEF\xBC\xBA\"\n* \"Hello, world!\"\n") == 0);
    free(back);
    free(bytes);
    /* A full-width script is not half-width; a lone LF in the bytes cannot be written back. */
    CHECK(v2_script_encode(s, "* \"\xEF\xBC\xBA\"\n", 9, &bytes, &size, &half, NULL, NULL));
    CHECK(!half);
    free(bytes);
    CHECK(!v2_script_decode(s, (const uint8_t *)"A\nB\r\n", 5, false, &back, why, sizeof why));
}

/* One script put in memory from its text, in place of the original; the others unchanged. */
static void test_scripts_install_text(void)
{
    const v2_script *s = &v2_scripts[V2_SCRIPT_OPENING];
    const size_t memory_size = (size_t)V2_SCRIPT_AREA + V2_SCRIPT_AREA_SIZE;
    static const char made[] = "TOKUSHU(8)\r\nMSTART(43,0)\r\nEND\r\n\x1A";
    uint8_t *memory = calloc(1, memory_size);
    char *long_text = malloc((size_t)s->capacity + 1);

    CHECK(memory != NULL && long_text != NULL);
    if (memory == NULL || long_text == NULL) {
        free(memory);
        free(long_text);
        return;
    }
    v2_scripts_reset();
    memset(memory + s->address, 0x55, s->capacity); /* what was there before */
    CHECK(v2_scripts_install_text(V2_SCRIPT_OPENING, "TOKUSHU(8)\nMSTART(43,0)\nEND\n", memory,
                                  memory_size));
    CHECK(v2_script_at(V2_SCRIPT_OPENING) == s->address);
    CHECK(!v2_script_half_width(V2_SCRIPT_OPENING));
    CHECK(memcmp(memory + s->address, made, sizeof made - 1) == 0);
    CHECK(memory[s->address + sizeof made - 1] == 0); /* the rest of its room cleared */
    CHECK(memory[s->address + s->capacity - 1] == 0);
    CHECK(v2_script_at(V2_SCRIPT_CUTSCENE_1) == 0); /* the others: the originals */
    /* Too long for the game's room, memory too short, no such script: nothing changes. */
    memset(long_text, 'A', s->capacity);
    long_text[s->capacity] = '\0';
    CHECK(!v2_scripts_install_text(V2_SCRIPT_OPENING, long_text, memory, memory_size));
    CHECK(memcmp(memory + s->address, made, sizeof made - 1) == 0);
    CHECK(!v2_scripts_install_text(V2_SCRIPT_CUTSCENE_1, "END\n", memory, memory_size - 1));
    CHECK(v2_script_at(V2_SCRIPT_CUTSCENE_1) == 0);
    CHECK(!v2_scripts_install_text(V2_SCRIPT_COUNT, "END\n", memory, memory_size));
    CHECK(v2_script_at(V2_SCRIPT_OPENING) == s->address);
    v2_scripts_reset();
    CHECK(v2_script_at(V2_SCRIPT_OPENING) == 0);
    free(memory);
    free(long_text);
}

/* A visual script: commands a line, the dialogue between quotes, half-width or full-width. */
static void test_scripts_visual(void)
{
    const v2_script *s = &v2_scripts[V2_SCRIPT_VISUAL_4];
    static const char text[] = "# a comment\nM 9\n@ 0\nA\n\"Hi,{,} you\\n\"\n\"{x 12}\\\"ok\\\"%\"\nz 1 2 3\n"
                               "a\n!\n";
    static const uint8_t expected[] = {'M',  9,    '@',  0,    'A',  0xC8, 0xE9, 0xAC, 0x8B,
                                       0xA0, 0xF9, 0xEF, 0xF5, 0x8A, 0x81, 12,   0xA2, 0xEF,
                                       0xEB, 0xA2, 0xA5, 'z',  1,    2,    3,    'a',  '!'};
    uint8_t *bytes = NULL;
    size_t size = 0;
    bool half = false;
    char *back = NULL;
    char why[160];
    unsigned reports = 0;

    CHECK(v2_script_encode(s, text, sizeof text - 1, &bytes, &size, &half, NULL, NULL));
    CHECK(half && size == sizeof expected && memcmp(bytes, expected, size) == 0);
    CHECK(v2_script_decode(s, bytes, size, true, &back, why, sizeof why));
    free(back);
    free(bytes);
    /* Full-width dialogue: two bytes a character, read back as such. */
    CHECK(v2_script_encode(s, "\"\xE3\x81\x82\"\n!\n", 7, &bytes, &size, &half, NULL, NULL));
    CHECK(!half && size == 3 && bytes[0] == 0x82 && bytes[1] == 0xA0 && bytes[2] == '!');
    CHECK(v2_script_decode(s, bytes, size, false, &back, why, sizeof why));
    CHECK(back != NULL && strcmp(back, "\"\xE3\x81\x82\"\n!\n") == 0);
    free(back);
    free(bytes);
    /* A letter of another player, a wrong count of arguments, no end: reported, made anyway. */
    CHECK(v2_script_encode(s, "m 3\nM\n", 6, &bytes, &size, &half, count_script_report,
                           &reports));
    CHECK(reports == 3 && size == 3 && bytes[0] == 'M' && bytes[1] == 0 && bytes[2] == '!');
    free(bytes);
}

/* The texts of the ending: subtitles and their tables, the cast in pages, the ticker. */
static void test_ending(void)
{
    static const char text[] = "subtitle.00 =\n    \"{at 6 12}Hi\"\n    \"there\"\n"
                               "subtitle.01 = \"Next {{\"\n"
                               "voices = 0 0\n   1 1\n"
                               "timing = 3968 1 10241 0\n"
                               "countdown = 178 88\nsteps = 7 37\n"
                               "credits =\n    \"Cast\"\n    \"\"\n"
                               "contest =\n    \"Win #\"\n    \"X\"\n";
    v2_lang_file f;
    v2_ending_data d;
    char **lines = NULL;
    size_t count = 0;

    CHECK(v2_lang_file_parse(&f, "ending.txt", text, sizeof text - 1, NULL, NULL));
    CHECK(v2_ending_encode(&f, &d, NULL, NULL));
    CHECK(d.subtitle_count == 2 && d.subtitle_at[1] == 11);
    CHECK(d.subtitles_size == 18 && memcmp(d.subtitles, "\x06\x0C" "Hi\nthere\0Next {\0", 18) == 0);
    CHECK(d.voice_count == 2 && d.voices[2] == 1 && d.voices[3] == 1);
    CHECK(d.timing_count == 2 && d.timing[0] == 3968 && d.timing[3] == 0);
    CHECK(d.have_timings && d.countdown[0] == 178 && d.steps[1] == 37);
    /* Two lines of the cast made a page of four, full-width, each ended by 0, then $FFFF. */
    CHECK(d.credits_size == 2 * (4 + 4) + 2 && d.credits[0] == 0x82 && d.credits[1] == 0x62);
    CHECK(d.credits[8] == 0 && d.credits[9] == 0 && d.credits[16] == 0xFF);
    CHECK(d.contest_half_width && d.contest_size == 9 &&
          memcmp(d.contest, "Win #\r\nX\0", 9) == 0);
    CHECK(v2_ending_subtitle_lines(d.subtitles, 12, &lines, &count));
    CHECK(count == 2 && strcmp(lines[0], "{at 6 12}Hi") == 0 && strcmp(lines[1], "there") == 0);
    v2_text_lines_free(lines, count);
    CHECK(v2_ending_contest_lines(d.contest, d.contest_size, true, &lines, &count));
    CHECK(count == 2 && strcmp(lines[1], "X") == 0);
    v2_text_lines_free(lines, count);
    v2_ending_data_free(&d);
    v2_lang_file_free(&f);
}

/* A picture to a bitmap and back; a dot drawn in another colour takes the closest of the 16. */
static void test_images(void)
{
    const v2_image *im = &v2_images[V2_IMAGE_STATUS_BAR];
    const size_t size = im->header + (size_t)im->width * im->height / 2;
    uint8_t *file = calloc(size, 1);
    uint8_t palette[32];
    uint8_t *bmp = NULL;
    size_t bmp_size = 0;
    uint8_t *back = NULL;
    char why[160];

    for (unsigned i = 0; i < 16; ++i) {
        const unsigned v = i * 2u; /* grey levels, colour 3 twice (as colour 2) */
        const unsigned c = i == 3 ? 4u : v;
        const unsigned word = c << 11 | c << 6 | c << 1;

        palette[2 * i] = (uint8_t)(word >> 8);
        palette[2 * i + 1] = (uint8_t)word;
    }
    CHECK(file != NULL);
    if (file == NULL) {
        return;
    }
    for (size_t i = im->header; i < size; ++i) {
        file[i] = (uint8_t)(i * 37u);
    }
    CHECK(v2_image_to_bmp(im, file, size, palette, &bmp, &bmp_size));
    CHECK(v2_image_from_bmp(im, bmp, bmp_size, file, size, palette, &back, why, sizeof why));
    CHECK(back != NULL && memcmp(back, file, size) == 0);
    free(back);
    /* The first dot made pure white: colour 15, the closest. */
    {
        uint8_t *dot = bmp + 54 + (size_t)(((im->width * 3u + 3u) & ~3u) * (im->height - 1u));

        dot[0] = dot[1] = dot[2] = 0xFF;
    }
    CHECK(v2_image_from_bmp(im, bmp, bmp_size, file, size, palette, &back, why, sizeof why));
    CHECK(back != NULL && (back[im->header] >> 4) == 15 && memcmp(back + 5, file + 5, size - 5) == 0);
    free(back);
    /* Not the picture's size. */
    CHECK(!v2_image_from_bmp(im, bmp, 60, file, size, palette, &back, why, sizeof why));
    free(bmp);
    free(file);
}

/* Characters with no code in the game's set get codes of their own, once each. */
static void test_glyphs(void)
{
    uint32_t cps[V2_GLYPH_CODES];
    uint8_t codes[V2_GLYPH_CODES];

    v2_glyphs_reset();
    CHECK(v2_glyph_code(0xE9) == 0x0E && v2_glyph_code(0xE8) == 0x0F && v2_glyph_code(0xE9) == 0x0E);
    CHECK(v2_glyph_in_use(0x0E) && !v2_glyph_in_use(0x10) && v2_glyph_code('A') == 0);
    CHECK(v2_glyphs_used(cps, codes, V2_GLYPH_CODES) == 2 && cps[1] == 0xE8 && codes[1] == 0x0F);
    for (uint32_t cp = 0x100; cp < 0x200; ++cp) {
        (void)v2_glyph_code(cp);
    }
    CHECK(v2_glyphs_used(cps, codes, V2_GLYPH_CODES) == V2_GLYPH_CODES &&
          codes[V2_GLYPH_CODES - 1] == 0x7F && v2_glyph_code(0x300) == 0);
    /* A script's dialogue takes such a code; out of quotes, a question mark. */
    v2_glyphs_reset();
    {
        uint8_t *bytes = NULL;
        size_t size = 0;
        bool half = false;

        CHECK(v2_script_encode(&v2_scripts[V2_SCRIPT_CUTSCENE_2], "\xC3\xA9\"\xC3\xA9\"\n", 7,
                               &bytes, &size, &half, NULL, NULL));
        CHECK(half && size == 6 && memcmp(bytes, "?\"\x0E\"\r\n", 6) == 0);
        free(bytes);
    }
    /* The console's codes and the full-width ones: sets of their own. */
    v2_glyphs_reset();
    {
        uint32_t points[V2_GLYPH_FULL_CODES];
        uint16_t full[V2_GLYPH_FULL_CODES];

        CHECK(v2_glyph_console_code(0xE9) == 0xF0 && v2_glyph_console_code(0xE0) == 0xF1);
        CHECK(v2_glyph_console_in_use(0xF1) && !v2_glyph_console_in_use(0xF2) &&
              v2_glyph_console_code('a') == 0 && !v2_glyph_in_use(0x0E));
        CHECK(v2_glyphs_console_used(points, codes, V2_GLYPH_CONSOLE_CODES) == 2 &&
              points[1] == 0xE0 && codes[1] == 0xF1);
        CHECK(v2_glyph_full_code(0xC9) == 0x8440 && v2_glyph_full_code(0xE9) == 0x8441);
        for (uint32_t cp = 0x100; cp < 0x200; ++cp) {
            (void)v2_glyph_full_code(cp);
            (void)v2_glyph_console_code(cp);
        }
        CHECK(v2_glyphs_full_used(points, full, V2_GLYPH_FULL_CODES) == V2_GLYPH_FULL_CODES &&
              full[32] == 0x8460 && full[33] == 0x8470 && full[47] == 0x847E &&
              full[48] == 0x8480 && full[65] == 0x8491 && v2_glyph_full_code(0x300) == 0);
        CHECK(v2_glyphs_console_used(points, codes, V2_GLYPH_CONSOLE_CODES) ==
                  V2_GLYPH_CONSOLE_CODES &&
              codes[15] == 0xFF && codes[16] == 0x80 && codes[17] == 0xA0);
    }
    /* Texts of the main program: full-width codes in windows, console codes when printed. */
    v2_glyphs_reset();
    {
        const v2_text *ask = &v2_texts[V2_TEXT_MENU_START];
        const v2_text *message = &v2_texts[V2_TEXT_MESSAGE_FIRST + 1];
        const v2_text *on = &v2_texts[V2_TEXT_DEVELOPER_ON];
        char *ask_lines[] = {"\xC3\xA9t\xC3\xA9"};
        char *message_lines[] = {"\xC3\xA0 l'\xC3\xA9"};
        char *on_lines[] = {"\xC3\xA9t\xC3\xA9!"};
        v2_lang_entry e;
        v2_text_bytes b;
        unsigned reports = 0;

        entry_of(&e, ask_lines, 1);
        CHECK(v2_text_encode(ask, &e, &b, report_text, &reports) && reports == 0);
        CHECK(b.size == 3 * 2 + 2 && memcmp(b.data, "\x84\x40\x82\x94\x84\x40", 6) == 0);
        v2_text_bytes_free(&b);
        entry_of(&e, message_lines, 1);
        CHECK(v2_text_encode(message, &e, &b, report_text, &reports) && reports == 0);
        CHECK(memcmp(b.data, "\xF0 l'\xF1 ", 6) == 0 && b.data[30] == 0);
        v2_text_bytes_free(&b);
        /* Cut to 3 characters, a console code counted as one. */
        entry_of(&e, on_lines, 1);
        CHECK(v2_text_encode(on, &e, &b, report_text, &reports) && reports == 1);
        CHECK(b.size == 4 && memcmp(b.data, "\xF1t\xF1", 4) == 0);
        v2_text_bytes_free(&b);
    }
    /* The cast: a full-width code of its own. */
    v2_glyphs_reset();
    {
        static const char text[] = "credits =\n    \"\xC3\x89t\xC3\xA9\"\n";
        v2_lang_file f;
        v2_ending_data d;

        CHECK(v2_lang_file_parse(&f, "ending.txt", text, sizeof text - 1, NULL, NULL));
        CHECK(v2_ending_encode(&f, &d, NULL, NULL));
        CHECK(d.credits_size >= 6 && memcmp(d.credits, "\x84\x40\x82\x94\x84\x41", 6) == 0);
        v2_ending_data_free(&d);
        v2_lang_file_free(&f);
    }
    v2_glyphs_reset();
}

/* The language a language takes its pictures from (pictures = "..." in its language.txt). */
static void test_language_pictures(void)
{
    static const char meta[] = "name = \"Test\"\npictures = \"en\"\n";
    v2_language l;

    CHECK(v2_fs_make_dirs("lang_test/xx"));
    CHECK(v2_fs_make_dirs("lang_test/en"));
    CHECK(v2_fs_write_file("lang_test/xx/language.txt", meta, sizeof meta - 1));
    CHECK(v2_language_open(&l, "lang_test", "xx", NULL, NULL));
    CHECK(strcmp(l.name, "Test") == 0);
    CHECK(strcmp(l.pictures_code, "en") == 0);
    CHECK(strstr(l.pictures, "en") != NULL && strcmp(l.pictures, l.dir) != 0);
    v2_language_close(&l);
    /* Its own pictures first. */
    CHECK(v2_fs_make_dirs("lang_test/xx/images"));
    CHECK(v2_language_open(&l, "lang_test", "xx", NULL, NULL));
    CHECK(strcmp(l.pictures_code, "xx") == 0 && strcmp(l.pictures, l.dir) == 0);
    v2_language_close(&l);
    v2_fs_remove_dir("lang_test/xx/images");
    /* A language that is not there: its own directory. */
    v2_fs_remove_dir("lang_test/en");
    CHECK(v2_language_open(&l, "lang_test", "xx", NULL, NULL));
    CHECK(strcmp(l.pictures_code, "xx") == 0 && strcmp(l.pictures, l.dir) == 0);
    v2_language_close(&l);
    v2_fs_remove_file("lang_test/xx/language.txt");
    v2_fs_remove_dir("lang_test/xx");
    v2_fs_remove_dir("lang_test");
}

void test_lang(void)
{
    test_sjis();
    test_lang_file();
    test_texts_encode();
    test_texts_install();
    test_hlzd();
    test_scripts_text();
    test_scripts_install_text();
    test_scripts_visual();
    test_ending();
    test_images();
    test_glyphs();
    test_language_pictures();
}
