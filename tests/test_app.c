/*
 * Tests of the program's settings and menu (frontend/settings.h, frontend/menu.h).
 */
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "font/cgrom.h"
#include "frontend/menu.h"
#include "frontend/settings.h"
#include "test.h"

static void test_settings(void)
{
    v2_settings s;
    v2_settings back;
    char text[1024];
    size_t length;

    v2_settings_default(&s);
    CHECK_STR(s.language, "en");
    CHECK_STR(s.subtitles, V2_SUBTITLES_SAME);
    CHECK(!s.skip_opening && s.volume == 100 && !s.fullscreen && s.pause_inactive);

    /* Written and read back. */
    strcpy(s.language, "ja");
    strcpy(s.subtitles, "off");
    s.skip_opening = true;
    s.volume = 40;
    s.fullscreen = true;
    s.pause_inactive = false;
    length = v2_settings_format(&s, text, sizeof text);
    CHECK(length > 0 && length < sizeof text);
    v2_settings_default(&back);
    v2_settings_parse(&back, text, length);
    CHECK(v2_settings_equal(&s, &back));

    /* What cannot be used keeps its default; unknown keys are left aside. */
    {
        static const char bad[] = "language = \"x y\"\n"
                                  "subtitles = \"??\"\n"
                                  "volume = \"55\"\n"
                                  "fullscreen = \"maybe\"\n"
                                  "colour = \"blue\"\n"
                                  "skip_opening = \"on\"\n";

        v2_settings_default(&back);
        v2_settings_parse(&back, bad, sizeof bad - 1);
        CHECK_STR(back.language, "en");
        CHECK_STR(back.subtitles, V2_SUBTITLES_SAME);
        CHECK(back.volume == 100 && !back.fullscreen && back.skip_opening);
    }
    /* Not text at all. */
    v2_settings_default(&back);
    v2_settings_parse(&back, "\x01\x02\xFF", 3);
    CHECK_STR(back.language, "en");

    /* The file: made with its directory, read back; a missing one gives the defaults. */
    CHECK(v2_settings_save(&s, "settings_test/settings.dat"));
    CHECK(v2_settings_load(&back, "settings_test/settings.dat"));
    CHECK(v2_settings_equal(&s, &back));
    v2_fs_remove_file("settings_test/settings.dat");
    v2_fs_remove_dir("settings_test");
    CHECK(!v2_settings_load(&back, "settings_test/settings.dat"));
    v2_settings_default(&s);
    CHECK(v2_settings_equal(&s, &back));
}

static v2_menu_event press(v2_menu *m, v2_menu_key key, unsigned times)
{
    v2_menu_event e = V2_MENU_EVENT_NONE;

    for (unsigned i = 0; i < times; ++i) {
        e = v2_menu_press(m, key);
    }
    return e;
}

static void test_menu_keys(void)
{
    v2_settings s;
    v2_menu m;

    v2_settings_default(&s);
    v2_menu_init(&m, &s, "1.0");
    v2_menu_add_language(&m, "ja", "Japanese");
    v2_menu_add_language(&m, "fr",
                         "Fran\xC3\xA7"
                         "ais");
    v2_menu_add_language(&m, "en", "English");
    v2_menu_add_language(&m, "en", "English again"); /* kept once */
    CHECK(m.language_count == 3);
    CHECK_STR(m.languages[0].code, "en"); /* sorted by name */
    CHECK_STR(m.languages[1].code, "fr");
    CHECK_STR(m.languages[2].code, "ja");

    /* The start menu: a game, the music mode; up from the first line goes round to the last. */
    v2_menu_open(&m, false);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_START);
    CHECK(press(&m, V2_MENU_DOWN, 1) == V2_MENU_EVENT_NONE);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_MUSIC_MODE);
    v2_menu_press(&m, V2_MENU_UP);
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) ==
          V2_MENU_EVENT_QUIT);                                    /* from the start: no question */
    CHECK(v2_menu_press(&m, V2_MENU_BACK) == V2_MENU_EVENT_NONE); /* nowhere to go back to */

    /* The settings: the language, the subtitles, the volume; back where the page was opened. */
    v2_menu_open(&m, false);
    press(&m, V2_MENU_DOWN, 2);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(v2_menu_press(&m, V2_MENU_RIGHT) == V2_MENU_EVENT_SETTINGS);
    CHECK_STR(s.language, "fr");
    v2_menu_press(&m, V2_MENU_LEFT);
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK_STR(s.language, "ja"); /* round */
    CHECK(!m.later);             /* not over a game */
    v2_menu_press(&m, V2_MENU_DOWN);
    press(&m, V2_MENU_RIGHT, 1);
    CHECK_STR(s.subtitles, "en");
    press(&m, V2_MENU_RIGHT, 3);
    CHECK_STR(s.subtitles, V2_SUBTITLES_OFF);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK_STR(s.subtitles, V2_SUBTITLES_SAME);
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(s.skip_opening);
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(s.volume == 100); /* no further */
    press(&m, V2_MENU_LEFT, 3);
    CHECK(s.volume == 70);
    press(&m, V2_MENU_LEFT, 10);
    CHECK(s.volume == 0);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(s.volume == 10);
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(s.fullscreen);
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(!s.pause_inactive);
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(m.cursor == 2); /* on "Settings" again */

    /* The developer page: an act. */
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_DEVELOPER_MENU);
    v2_menu_press(&m, V2_MENU_DOWN);
    press(&m, V2_MENU_RIGHT, 2);
    CHECK(m.act == 3);
    press(&m, V2_MENU_LEFT, 3);
    CHECK(m.act == 6); /* round */
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_ACT);
    CHECK(v2_menu_act_stage(6) == 16 && v2_menu_act_stage(3) == 7 && v2_menu_act_stage(1) == 1);

    /* Over a game: going on, a picture, the settings for the next game, the questions. */
    v2_menu_open(&m, true);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_RESUME);
    CHECK(v2_menu_press(&m, V2_MENU_BACK) == V2_MENU_EVENT_RESUME);
    press(&m, V2_MENU_DOWN, 2);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_SCREENSHOT);
    v2_menu_set_message(&m, "Picture saved");
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(m.message[0] == '\0'); /* until the next key */
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(m.later); /* the language: at the next game */
    v2_menu_press(&m, V2_MENU_BACK);
    press(&m, V2_MENU_DOWN, 2);
    v2_menu_press(&m, V2_MENU_CONFIRM);                              /* end this game? */
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE); /* no */
    CHECK(m.cursor == 3);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_END_GAME);
    v2_menu_open(&m, true);
    v2_menu_press(&m, V2_MENU_UP);
    v2_menu_press(&m, V2_MENU_CONFIRM); /* quit? */
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(m.cursor == 4);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_QUIT);
}

static size_t count_color(const uint32_t *pixels, uint32_t color)
{
    size_t n = 0;

    for (size_t i = 0; i < (size_t)V2_MENU_WIDTH * V2_MENU_HEIGHT; ++i) {
        n += pixels[i] == color ? 1u : 0u;
    }
    return n;
}

static void test_menu_picture(void)
{
    v2_settings s;
    v2_menu m;
    uint8_t *cgrom = calloc(1, V2_CGROM_IMAGE_SIZE);
    uint32_t *pixels = calloc((size_t)V2_MENU_WIDTH * V2_MENU_HEIGHT, sizeof *pixels);
    char lines[12][V2_MENU_COLUMNS + 1];
    size_t count;
    bool chosen = false;

    CHECK(cgrom != NULL && pixels != NULL);
    if (cgrom == NULL || pixels == NULL) {
        free(cgrom);
        free(pixels);
        return;
    }
    /* Every dot of 'S' set, the other glyphs empty. */
    memset(cgrom + V2_CGROM_HALF16 + 'S' * 16, 0xFF, 16);
    v2_settings_default(&s);
    v2_menu_init(&m, &s, "1.0");
    v2_menu_open(&m, false);
    v2_menu_draw(&m, cgrom, pixels);
    CHECK(pixels[0] == 0xFF080A12u);                      /* the start menu's background */
    CHECK(count_color(pixels, 0xFFFFD866u) == 24u * 48u); /* the title's S, 3 times as large */
    CHECK(count_color(pixels, 0xF0141C2Cu) > 10000);      /* the panel */
    CHECK(count_color(pixels, 0xFF2C4A86u) > 1000);       /* the bar of the line chosen */

    /* Over a game: see-through. */
    v2_menu_open(&m, true);
    v2_menu_draw(&m, cgrom, pixels);
    CHECK(pixels[0] == 0xB0000000u);
    /* Without fonts: the background only, and the menu as text. */
    v2_menu_draw(&m, NULL, pixels);
    CHECK(count_color(pixels, 0xB0000000u) == (size_t)V2_MENU_WIDTH * V2_MENU_HEIGHT);
    count = v2_menu_text(&m, lines, 12);
    CHECK(count == 7); /* title, five lines, the keys */
    CHECK_STR(lines[0], "PAUSE");
    CHECK(strncmp(lines[1], "> Resume", 8) == 0);
    for (size_t i = 2; i < count; ++i) {
        chosen = chosen || lines[i][0] == '>';
    }
    CHECK(!chosen);
    free(cgrom);
    free(pixels);
}

void test_app(void)
{
    test_settings();
    test_menu_keys();
    test_menu_picture();
}
