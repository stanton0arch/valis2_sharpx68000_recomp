/*
 * Tests of the program's settings, menu, controls and blank frames
 * (frontend/settings.h, frontend/menu.h, frontend/controls.h,
 * frontend/blank.h).
 */
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "font/cgrom.h"
#include "frontend/blank.h"
#include "frontend/controls.h"
#include "frontend/menu.h"
#include "frontend/settings.h"
#include "input/input.h"
#include "test.h"

static void test_settings(void)
{
    v2_settings s;
    v2_settings back;
    char text[1024];
    size_t length;

    v2_settings_default(&s);
    CHECK_STR(s.language, "en");
    CHECK(!s.skip_opening && s.volume == 100 && !s.fullscreen && !s.full_equipment);
    CHECK(s.enhanced_gameplay);

    /* Written and read back. */
    s.enhanced_gameplay = false;
    strcpy(s.language, "ja");
    s.skip_opening = true;
    s.volume = 40;
    s.fullscreen = true;
    s.full_equipment = true;
    length = v2_settings_format(&s, text, sizeof text);
    CHECK(length > 0 && length < sizeof text);
    CHECK(strstr(text, "subtitles") == NULL && strstr(text, "pause_inactive") == NULL);
    CHECK(strstr(text, "gameplay = \"classic\"") != NULL);
    v2_settings_default(&back);
    v2_settings_parse(&back, text, length);
    CHECK(v2_settings_equal(&s, &back));

    /* What cannot be used keeps its default; unknown keys (those of earlier versions too) are left
       aside. */
    {
        static const char bad[] = "language = \"x y\"\n"
                                  "subtitles = \"off\"\n"
                                  "pause_inactive = \"off\"\n"
                                  "volume = \"55\"\n"
                                  "fullscreen = \"maybe\"\n"
                                  "colour = \"blue\"\n"
                                  "gameplay = \"fast\"\n"
                                  "skip_opening = \"on\"\n";

        v2_settings_default(&back);
        v2_settings_parse(&back, bad, sizeof bad - 1);
        CHECK_STR(back.language, "en");
        CHECK(back.volume == 100 && !back.fullscreen && back.skip_opening);
        CHECK(back.enhanced_gameplay);
    }
    /* A file of an earlier version, without the gameplay: the enhanced one. */
    {
        static const char earlier[] = "language = \"ja\"\n"
                                      "volume = \"50\"\n";

        v2_settings_default(&back);
        v2_settings_parse(&back, earlier, sizeof earlier - 1);
        CHECK(back.enhanced_gameplay && back.volume == 50);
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

/* True when a line of the menu as text holds the words. */
static bool menu_shows(const v2_menu *m, const char *words)
{
    char lines[12][V2_MENU_COLUMNS + 1];
    const size_t count = v2_menu_text(m, lines, 12);

    for (size_t i = 0; i < count; ++i) {
        if (strstr(lines[i], words) != NULL) {
            return true;
        }
    }
    return false;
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

    /* The settings: the gameplay, the language (of the texts and the subtitles), the opening, the
       volume, the display; back where the page was opened. */
    v2_menu_open(&m, false);
    press(&m, V2_MENU_DOWN, 2);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "SETTINGS") && menu_shows(&m, "Language"));
    CHECK(!menu_shows(&m, "Subtitles") && !menu_shows(&m, "background"));
    CHECK(menu_shows(&m, "> Gameplay") && menu_shows(&m, "< Enhanced >"));
    CHECK(v2_menu_press(&m, V2_MENU_RIGHT) == V2_MENU_EVENT_SETTINGS);
    CHECK(!s.enhanced_gameplay && menu_shows(&m, "< Classic >"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_SETTINGS);
    CHECK(s.enhanced_gameplay);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_RIGHT) == V2_MENU_EVENT_SETTINGS);
    CHECK_STR(s.language, "fr");
    v2_menu_press(&m, V2_MENU_LEFT);
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK_STR(s.language, "ja"); /* round */
    CHECK(!m.later);             /* not over a game */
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
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE); /* back */
    CHECK(m.cursor == 2);                                            /* on "Settings" again */

    /* The cheats: an act, the full equipment (no more the game's developer menu). */
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Cheats") && !menu_shows(&m, "Developer"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(menu_shows(&m, "CHEATS") && !menu_shows(&m, "developer menu"));
    press(&m, V2_MENU_RIGHT, 2);
    CHECK(m.act == 3);
    press(&m, V2_MENU_LEFT, 3);
    CHECK(m.act == 6); /* round */
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_ACT);
    CHECK(v2_menu_act_stage(6) == 16 && v2_menu_act_stage(3) == 7 && v2_menu_act_stage(1) == 1);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_RIGHT) == V2_MENU_EVENT_SETTINGS);
    CHECK(s.full_equipment);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_SETTINGS);
    CHECK(!s.full_equipment);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE); /* back */
    CHECK(m.cursor == 3);                                            /* on "Cheats" again */

    /* Over a game: going on, the cheats, the settings for the next game, the questions. */
    v2_menu_open(&m, true);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_RESUME);
    CHECK(v2_menu_press(&m, V2_MENU_BACK) == V2_MENU_EVENT_RESUME);
    press(&m, V2_MENU_DOWN, 2);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "CHEATS") && menu_shows(&m, "Refill the health"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_REFILL_HEALTH);
    v2_menu_set_message(&m, "Only while Yuko is playing");
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(m.message[0] == '\0'); /* until the next key */
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_END_SCENE);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_LEFT) == V2_MENU_EVENT_SETTINGS);
    CHECK(s.full_equipment);
    CHECK(!m.later); /* at the next window of a new game, maybe in this one */
    CHECK(v2_menu_press(&m, V2_MENU_BACK) == V2_MENU_EVENT_NONE);
    CHECK(m.cursor == 2);
    v2_menu_press(&m, V2_MENU_UP);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_press(&m, V2_MENU_RIGHT) == V2_MENU_EVENT_SETTINGS);
    CHECK(!s.enhanced_gameplay && !m.later); /* the gameplay: at once, over a game too */
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(s.enhanced_gameplay);
    v2_menu_press(&m, V2_MENU_DOWN);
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

/* How many X68000 keys the inputs hold. */
static unsigned keys_held(const v2_game_inputs *in)
{
    unsigned n = 0;

    for (unsigned code = 0; code < 128; ++code) {
        n += in->keys[code] ? 1u : 0u;
    }
    return n;
}

/* The joystick byte with these bits pressed (input/input.h: active low). */
static uint8_t pressed(unsigned bits)
{
    return (uint8_t)~bits;
}

enum { X68_KEYPAD_2 = 0x4C, X68_KEYPAD_4 = 0x47, X68_KEYPAD_6 = 0x49, X68_KEYPAD_8 = 0x44 };

static void test_controls_by_phase(void)
{
    v2_game_inputs in;

    /* The action, on the keyboard: the keypad, attack, magic, Enter the equipment screen. */
    v2_controls_map(V2_PHASE_ACT, V2_HOST_KEYPAD(8) | V2_HOST_KEYPAD(4) | V2_HOST_SPACE, &in);
    CHECK(in.keys[X68_KEYPAD_8] && in.keys[X68_KEYPAD_4] && in.keys[V2_X68_KEY_SPACE]);
    CHECK(keys_held(&in) == 3 && in.joystick == V2_JOY_IDLE);
    v2_controls_map(V2_PHASE_ACT, V2_HOST_ENTER | V2_HOST_KEY_Z | V2_HOST_KEY_X, &in);
    CHECK(in.keys[V2_X68_KEY_F1] && in.keys[V2_X68_KEY_Z] && in.keys[V2_X68_KEY_X]);
    CHECK(keys_held(&in) == 3); /* not RETURN, the magic key */
    /* On a gamepad: A or LT jump (up), up too; B or RT attack, X or Y magic; Start F1. */
    v2_controls_map(V2_PHASE_ACT, V2_HOST_PAD_A | V2_HOST_PAD_RIGHT, &in);
    CHECK(in.joystick == pressed(V2_JOY_UP | V2_JOY_RIGHT) && keys_held(&in) == 0);
    v2_controls_map(V2_PHASE_ACT, V2_HOST_PAD_LT, &in);
    CHECK(in.joystick == pressed(V2_JOY_UP));
    v2_controls_map(V2_PHASE_ACT, V2_HOST_PAD_UP, &in);
    CHECK(in.joystick == pressed(V2_JOY_UP));
    v2_controls_map(V2_PHASE_ACT, V2_HOST_PAD_A | V2_HOST_PAD_DOWN, &in);
    CHECK(in.joystick == V2_JOY_IDLE); /* up and down cancel each other */
    v2_controls_map(V2_PHASE_ACT, V2_HOST_PAD_B, &in);
    CHECK(in.joystick == pressed(V2_JOY_A));
    v2_controls_map(V2_PHASE_ACT, V2_HOST_PAD_RT | V2_HOST_PAD_Y, &in);
    CHECK(in.joystick == pressed(V2_JOY_A | V2_JOY_B));
    v2_controls_map(V2_PHASE_ACT, V2_HOST_PAD_X, &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
    v2_controls_map(V2_PHASE_ACT, V2_HOST_PAD_START, &in);
    CHECK(in.keys[V2_X68_KEY_F1] && keys_held(&in) == 1 && in.joystick == V2_JOY_IDLE);

    /* The game's menus: Space or A choose, Z, Enter, B or Start go back (the magic key). */
    v2_controls_map(V2_PHASE_MENU, V2_HOST_ENTER | V2_HOST_KEYPAD(2), &in);
    CHECK(in.keys[V2_X68_KEY_RETURN] && in.keys[X68_KEYPAD_2] && keys_held(&in) == 2);
    v2_controls_map(V2_PHASE_MENU, V2_HOST_PAD_A | V2_HOST_PAD_UP, &in);
    CHECK(in.joystick == pressed(V2_JOY_A | V2_JOY_UP));
    v2_controls_map(V2_PHASE_MENU, V2_HOST_PAD_START, &in);
    CHECK(in.joystick == pressed(V2_JOY_B) && keys_held(&in) == 0);
    v2_controls_map(V2_PHASE_NEW_GAME, V2_HOST_PAD_B | V2_HOST_SPACE, &in);
    CHECK(in.joystick == pressed(V2_JOY_B) && in.keys[V2_X68_KEY_SPACE]);
    v2_controls_map(V2_PHASE_NONE, V2_HOST_KEY_Z, &in);
    CHECK(in.keys[V2_X68_KEY_Z] && keys_held(&in) == 1);

    /* The opening: Enter, A or Start skip it; nothing else goes through. */
    v2_controls_map(
        V2_PHASE_OPENING,
        V2_HOST_ENTER | V2_HOST_SPACE | V2_HOST_KEYPAD(8) | V2_HOST_PAD_B | V2_HOST_PAD_UP, &in);
    CHECK(in.keys[V2_X68_KEY_RETURN] && keys_held(&in) == 1 && in.joystick == V2_JOY_IDLE);
    v2_controls_map(V2_PHASE_OPENING, V2_HOST_PAD_A, &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
    v2_controls_map(V2_PHASE_OPENING, V2_HOST_PAD_START, &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
    /* A cutscene: Enter, B or Start skip it (the magic key); Z or A do nothing. */
    v2_controls_map(V2_PHASE_CUTSCENE, V2_HOST_PAD_A | V2_HOST_KEY_Z, &in);
    CHECK(keys_held(&in) == 0 && in.joystick == V2_JOY_IDLE);
    v2_controls_map(V2_PHASE_CUTSCENE, V2_HOST_PAD_B, &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
    v2_controls_map(V2_PHASE_CUTSCENE, V2_HOST_ENTER | V2_HOST_PAD_START, &in);
    CHECK(in.keys[V2_X68_KEY_RETURN] && in.joystick == pressed(V2_JOY_B));
    /* A visual scene: Enter, B or Start leave it (trigger A); Space or A go on (trigger B). */
    v2_controls_map(V2_PHASE_VISUAL, V2_HOST_ENTER | V2_HOST_SPACE | V2_HOST_KEY_X, &in);
    CHECK(in.keys[V2_X68_KEY_RETURN] && in.keys[V2_X68_KEY_SPACE] && keys_held(&in) == 2);
    v2_controls_map(V2_PHASE_VISUAL, V2_HOST_PAD_B, &in);
    CHECK(in.joystick == pressed(V2_JOY_A));
    v2_controls_map(V2_PHASE_VISUAL, V2_HOST_PAD_START, &in);
    CHECK(in.joystick == pressed(V2_JOY_A));
    v2_controls_map(V2_PHASE_VISUAL, V2_HOST_PAD_A | V2_HOST_PAD_LEFT, &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
}

static void test_controls_held_back(void)
{
    v2_game_inputs in;
    v2_controls c;

    v2_controls_init(&c);
    CHECK(!v2_controls_update(&c, V2_PHASE_NONE, 0, &in));
    /* A direction held as the phase changes keeps going. */
    CHECK(v2_controls_update(&c, V2_PHASE_ACT, V2_HOST_KEYPAD(6), &in));
    CHECK(in.keys[X68_KEYPAD_6]);
    v2_controls_update(&c, V2_PHASE_ACT, V2_HOST_KEYPAD(6) | V2_HOST_ENTER, &in);
    CHECK(in.keys[V2_X68_KEY_F1]);
    /* Enter opened the equipment screen: held, it does not leave it. */
    CHECK(v2_controls_update(&c, V2_PHASE_MENU, V2_HOST_KEYPAD(6) | V2_HOST_ENTER, &in));
    CHECK(!in.keys[V2_X68_KEY_RETURN] && in.keys[X68_KEYPAD_6]);
    CHECK(!v2_controls_update(&c, V2_PHASE_MENU, V2_HOST_ENTER, &in));
    CHECK(!in.keys[V2_X68_KEY_RETURN]);
    v2_controls_update(&c, V2_PHASE_MENU, 0, &in);
    v2_controls_update(&c, V2_PHASE_MENU, V2_HOST_ENTER, &in);
    CHECK(in.keys[V2_X68_KEY_RETURN]); /* pressed again */
    /* The program's menu closing: what the gamepad holds waits, but its directions. */
    v2_controls_hold_back(&c, V2_HOST_PAD_B | V2_HOST_PAD_LEFT);
    v2_controls_update(&c, V2_PHASE_MENU, V2_HOST_PAD_B | V2_HOST_PAD_LEFT, &in);
    CHECK(in.joystick == pressed(V2_JOY_LEFT));
    v2_controls_update(&c, V2_PHASE_MENU, 0, &in);
    v2_controls_update(&c, V2_PHASE_MENU, V2_HOST_PAD_B, &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
}

static void test_blank(void)
{
    uint32_t pixels[4 * 3] = {0}; /* 3 x 3, a pitch of 4 */
    int16_t sound[8] = {0, 10, -64, 64, 0, 0, -3, 2};

    CHECK(v2_picture_black(pixels, 3, 3, 4));
    pixels[4 * 2 + 3] = 0x00FF0000u; /* past the width: not in the picture */
    CHECK(v2_picture_black(pixels, 3, 3, 4));
    pixels[4 * 2 + 2] = 0xFF000000u; /* the unused high byte alone */
    CHECK(v2_picture_black(pixels, 3, 3, 4));
    pixels[4 * 1 + 1] = 0x00000100u; /* the faintest green */
    CHECK(!v2_picture_black(pixels, 3, 3, 4));
    CHECK(v2_picture_black(NULL, 0, 0, 0)); /* no picture yet */

    CHECK(v2_sound_silent(sound, 8)); /* the filters' noise */
    sound[5] = V2_SILENCE_PEAK + 1;
    CHECK(!v2_sound_silent(sound, 8));
    sound[5] = -V2_SILENCE_PEAK - 1;
    CHECK(!v2_sound_silent(sound, 8));
    CHECK(v2_sound_silent(sound, 5));
    CHECK(v2_sound_silent(NULL, 0));
}

void test_app(void)
{
    test_settings();
    test_menu_keys();
    test_menu_picture();
    test_blank();
    test_controls_by_phase();
    test_controls_held_back();
}
