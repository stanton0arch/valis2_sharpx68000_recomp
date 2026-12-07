/*
 * Tests of the program's settings, games, savestates, menu, controls, blank
 * frames and start menu picture (frontend/settings.h, frontend/games.h,
 * frontend/savestates.h, frontend/menu.h, frontend/controls.h,
 * frontend/blank.h, frontend/artwork.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base/fs.h"
#include "font/cgrom.h"
#include "frontend/artwork.h"
#include "frontend/blank.h"
#include "frontend/controls.h"
#include "frontend/games.h"
#include "frontend/keymap.h"
#include "frontend/menu.h"
#include "frontend/savestates.h"
#include "frontend/settings.h"
#include "frontend/tutorial.h"
#include "input/input.h"
#include "test.h"

static void test_settings(void)
{
    v2_settings s;
    v2_settings back;
    char text[4096];
    size_t length;

    v2_settings_default(&s);
    CHECK_STR(s.language, "en");
    CHECK(!s.skip_opening && s.volume == 100 && !s.fullscreen);
    CHECK(s.enhanced_gameplay);
    CHECK(!s.savestates); /* "No" the very first time */

    /* Written and read back. */
    s.enhanced_gameplay = false;
    strcpy(s.language, "ja");
    s.skip_opening = true;
    s.savestates = true;
    s.volume = 40;
    s.fullscreen = true;
    v2_bindings_set_key(&s.controls, V2_ACTION_JUMP, 0, SDL_SCANCODE_K);
    v2_bindings_set_button(&s.controls, V2_ACTION_ATTACK, 1, V2_PAD_LB);
    v2_bindings_clear(&s.controls, V2_BINDING_KEYBOARD, V2_ACTION_MAGIC, 0);
    length = v2_settings_format(&s, text, sizeof text);
    CHECK(length > 0 && length < sizeof text);
    CHECK(strstr(text, "keys_jump = \"14 96\"") != NULL);
    CHECK(strstr(text, "keys_down = \"default\"") != NULL);
    CHECK(strstr(text, "keys_magic = \"0 0\"") != NULL);
    CHECK(strstr(text, "buttons_attack = \"b lb\"") != NULL);
    CHECK(strstr(text, "buttons_jump = \"default\"") != NULL);
    CHECK(strstr(text, "subtitles") == NULL && strstr(text, "pause_inactive") == NULL);
    CHECK(strstr(text, "full_equipment") == NULL); /* a cheat of each game now */
    CHECK(strstr(text, "gameplay = \"classic\"") != NULL);
    CHECK(strstr(text, "savestates = \"on\"") != NULL);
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
                                  "full_equipment = \"on\"\n"
                                  "skip_opening = \"on\"\n"
                                  "keys_jump = \"999 0\"\n"
                                  "keys_down = \"41 0\"\n" /* Esc */
                                  "keys_left = \"4\"\n"
                                  "buttons_magic = \"q\"\n"
                                  "buttons_attack = \"rt rt rt\"\n";
        v2_settings defaults;

        v2_settings_default(&back);
        v2_settings_parse(&back, bad, sizeof bad - 1);
        CHECK_STR(back.language, "en");
        CHECK(back.volume == 100 && !back.fullscreen && back.skip_opening);
        CHECK(back.enhanced_gameplay);
        v2_settings_default(&defaults);
        CHECK(v2_bindings_equal(&back.controls, &defaults.controls));
    }
    /* A key chosen twice: kept where it was chosen, the defaults give it up. */
    {
        static const char twice[] = "keys_jump = \"44 0\"\n"; /* Space */

        v2_settings_default(&back);
        v2_settings_parse(&back, twice, sizeof twice - 1);
        CHECK(back.controls.keys[V2_ACTION_JUMP][0] == SDL_SCANCODE_SPACE);
        CHECK(back.controls.keys[V2_ACTION_ATTACK][0] == 0 &&
              back.controls.keys[V2_ACTION_ATTACK][1] == SDL_SCANCODE_X);
    }
    /* A file of an earlier version, without the gameplay: the enhanced one. */
    {
        static const char earlier[] = "language = \"ja\"\n"
                                      "volume = \"50\"\n";

        v2_settings_default(&back);
        v2_settings_parse(&back, earlier, sizeof earlier - 1);
        CHECK(back.enhanced_gameplay && back.volume == 50 && !back.savestates);
    }
    /*
     * The lines RecompLauncher writes (recomplauncher.json, "settings"): the values of its
     * choices, in a new file with only them too, without a final line break; and the defaults it
     * shows, as the program writes them.
     */
    {
        static const char made[] = "fullscreen = \"on\"\r\nvolume = \"30\"";
        static const char window[] = "fullscreen = \"off\"\n";
        char line[32];

        v2_settings_default(&back);
        v2_settings_parse(&back, made, sizeof made - 1);
        CHECK(back.fullscreen && back.volume == 30 && back.enhanced_gameplay);
        for (unsigned volume = 0; volume <= 100; volume += V2_SETTINGS_VOLUME_STEP) {
            snprintf(line, sizeof line, "volume = \"%u\"\n", volume);
            v2_settings_default(&back);
            back.volume = 100 - volume / 2; /* any other value */
            v2_settings_parse(&back, line, strlen(line));
            CHECK(back.volume == volume);
        }
        v2_settings_default(&back);
        back.fullscreen = true;
        v2_settings_parse(&back, window, sizeof window - 1);
        CHECK(!back.fullscreen);
        v2_settings_default(&back);
        length = v2_settings_format(&back, text, sizeof text);
        CHECK(strstr(text, "\nfullscreen = \"off\"\n") != NULL);
        CHECK(strstr(text, "\nvolume = \"100\"\n") != NULL);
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

/* A file's text as a string (or "" when it cannot be read). */
static void read_text(const char *path, char *out, size_t capacity)
{
    uint8_t *data = NULL;
    size_t size = 0;

    out[0] = '\0';
    if (v2_fs_read_file(path, capacity - 1, &data, &size)) {
        memcpy(out, data, size);
        out[size] = '\0';
        free(data);
    }
}

static void test_game_file(void)
{
    v2_game g;
    v2_game back;
    char text[2048];
    size_t length;
    unsigned act = 0;
    unsigned scene = 0;

    v2_game_default(&g);
    CHECK(g.enhanced_gameplay && !g.skip_opening && !g.cheats && !g.full_equipment);
    CHECK(!g.savestates);
    CHECK_STR(g.language, "en");
    CHECK(g.start_act == 1 && g.stage == 0 && g.left == 0 && g.number == 0);

    /* A game made before the savestates: none. */
    {
        static const char earlier[] = "gameplay = \"enhanced\"\n"
                                      "cheats = \"off\"\n";

        g.savestates = true;
        v2_game_default(&back);
        v2_game_parse(&back, earlier, sizeof earlier - 1);
        CHECK(!back.savestates);
        g.savestates = false;
    }

    /* Written and read back. */
    g.enhanced_gameplay = false;
    strcpy(g.language, "ja");
    g.skip_opening = true;
    g.savestates = true;
    g.cheats = true;
    g.start_act = 4;
    g.full_equipment = true;
    g.created = 1764700000;
    g.left = 1764703000;
    g.play_seconds = 4380;
    g.stage = 8;
    length = v2_game_format(&g, text, sizeof text);
    CHECK(length > 0 && length < sizeof text);
    CHECK(strstr(text, "cheats = \"on\"") != NULL && strstr(text, "start_act = \"4\"") != NULL);
    CHECK(strstr(text, "savestates = \"on\"") != NULL);
    v2_game_default(&back);
    v2_game_parse(&back, text, length);
    CHECK(!back.enhanced_gameplay && back.skip_opening && back.cheats && back.full_equipment);
    CHECK(back.savestates);
    CHECK_STR(back.language, "ja");
    CHECK(back.start_act == 4 && back.created == 1764700000 && back.left == 1764703000);
    CHECK(back.play_seconds == 4380 && back.stage == 8);

    /* What cannot be used keeps its default. */
    {
        static const char bad[] = "start_act = \"7\"\n"
                                  "stage = \"22\"\n"
                                  "created = \"-5\"\n"
                                  "cheats = \"yes\"\n"
                                  "language = \"x y\"\n"
                                  "play_seconds = \"12abc\"\n";

        v2_game_default(&back);
        v2_game_parse(&back, bad, sizeof bad - 1);
        CHECK(back.start_act == 1 && back.stage == 0 && back.created == 0 && !back.cheats);
        CHECK_STR(back.language, "en");
        CHECK(back.play_seconds == 0);
    }

    /* The acts and their scenes. */
    CHECK(v2_game_act_stage(1) == 1 && v2_game_act_stage(3) == 7 && v2_game_act_stage(6) == 16);
    CHECK(v2_game_act_stage(0) == 1 && v2_game_act_stage(7) == 1);
    CHECK(v2_menu_act_stage(5) == 13);
    CHECK(v2_game_stage_act(1, &act, &scene) && act == 1 && scene == 1);
    CHECK(v2_game_stage_act(8, &act, &scene) && act == 3 && scene == 2);
    CHECK(v2_game_stage_act(12, &act, &scene) && act == 4 && scene == 4);
    CHECK(v2_game_stage_act(21, &act, &scene) && act == 6 && scene == 6);
    CHECK(!v2_game_stage_act(0, &act, &scene) && !v2_game_stage_act(22, &act, &scene));

    /* Durations. */
    v2_game_format_duration(59, text, sizeof text);
    CHECK_STR(text, "less than a minute");
    v2_game_format_duration(5 * 60 + 30, text, sizeof text);
    CHECK_STR(text, "5 min");
    v2_game_format_duration(72 * 60, text, sizeof text);
    CHECK_STR(text, "1 h 12 min");
    v2_game_format_duration(120 * 60 + 59, text, sizeof text);
    CHECK_STR(text, "2 h");
    v2_game_format_date(1764703000, text, sizeof text);
    CHECK(strlen(text) == 16 && text[4] == '-' && text[10] == ' ' && text[13] == ':');
}

static void test_games_kept(void)
{
    static const char root[] = "games_test";
    v2_game a;
    v2_game b;
    v2_game c;
    v2_game *list;
    size_t count = 0;
    char dir[256];
    char path[256];
    char text[2048];
    uint32_t *picture = calloc((size_t)512 * 256, sizeof *picture);
    uint32_t *thumbnail = calloc((size_t)V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT, sizeof *thumbnail);
    uint32_t *back = calloc((size_t)V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT, sizeof *back);

    CHECK(picture != NULL && thumbnail != NULL && back != NULL);
    if (picture == NULL || thumbnail == NULL || back == NULL) {
        free(picture);
        free(thumbnail);
        free(back);
        return;
    }
    /* Leftovers of an interrupted run. */
    for (unsigned n = 1; n <= 4; ++n) {
        v2_game_delete(root, n);
    }
    v2_path_join(path, sizeof path, root, "last.txt");
    v2_fs_remove_file(path);
    v2_fs_remove_dir(root);

    CHECK(v2_games_list(root, &count) == NULL && count == 0); /* no root yet */

    /* Three games: their directories, their files. */
    v2_game_default(&a);
    a.created = 100;
    CHECK(v2_game_create(root, &a) && a.number == 1);
    v2_game_default(&b);
    strcpy(b.language, "ja");
    b.cheats = true;
    b.start_act = 3;
    b.created = 200;
    CHECK(v2_game_create(root, &b) && b.number == 2);
    v2_game_dir(root, 2, dir, sizeof dir);
    CHECK(v2_fs_is_dir(dir));
    v2_path_join(path, sizeof path, dir, "game.txt");
    read_text(path, text, sizeof text);
    CHECK(strstr(text, "language = \"ja\"") != NULL && strstr(text, "start_act = \"3\"") != NULL);
    v2_game_default(&c);
    c.created = 0; /* made now */
    CHECK(v2_game_create(root, &c) && c.number == 3 && c.created > 1000000000);

    /* The one left last first, then the newest. */
    a.left = 5000000000LL; /* after "now" */
    a.stage = 9;
    a.play_seconds = 600;
    CHECK(v2_game_write(root, &a));
    list = v2_games_list(root, &count);
    CHECK(list != NULL && count == 3);
    if (list != NULL && count == 3) {
        CHECK(list[0].number == 1 && list[0].stage == 9 && list[0].play_seconds == 600);
        CHECK(list[1].number == 3 && list[2].number == 2);
        CHECK(list[2].cheats && list[2].start_act == 3);
    }
    free(list);
    CHECK(v2_game_read(root, 2, &b) && b.number == 2 && b.cheats);
    CHECK(!v2_game_read(root, 9, &b));

    /* Deleted: its directory and files; its number never given again. */
    CHECK(v2_game_delete(root, 3));
    v2_game_dir(root, 3, dir, sizeof dir);
    CHECK(!v2_fs_is_dir(dir));
    CHECK(!v2_game_delete(root, 3));
    v2_game_default(&c);
    CHECK(v2_game_create(root, &c) && c.number == 4);
    list = v2_games_list(root, &count);
    CHECK(count == 3);
    free(list);

    /* A thumbnail: each dot the average of those it covers (512 x 256 -> 256 x 192). */
    for (int y = 0; y < 256; ++y) {
        for (int x = 0; x < 512; ++x) {
            picture[y * 512 + x] = x < 256 ? 0x00FF0000u : ((x & 1) != 0 ? 0x000000FEu : 0);
        }
    }
    v2_thumbnail_from_picture(picture, 512, 256, 512, thumbnail);
    CHECK(thumbnail[0] == 0x00FF0000u && thumbnail[127] == 0x00FF0000u);
    CHECK(thumbnail[128] == 0x0000007Fu && thumbnail[191 * 256 + 255] == 0x0000007Fu);
    CHECK(v2_thumbnail_write(root, 1, thumbnail));
    CHECK(v2_thumbnail_read(root, 1, back));
    CHECK(memcmp(back, thumbnail, (size_t)V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT * 4) == 0);
    CHECK(!v2_thumbnail_read(root, 2, back)); /* none */

    for (unsigned n = 1; n <= 4; ++n) {
        v2_game_delete(root, n);
    }
    v2_path_join(path, sizeof path, root, "last.txt");
    CHECK(v2_fs_remove_file(path));
    CHECK(v2_fs_remove_dir(root));
    free(picture);
    free(thumbnail);
    free(back);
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
    char lines[16][V2_MENU_COLUMNS + 1];
    const size_t count = v2_menu_text(m, lines, 16);

    for (size_t i = 0; i < count; ++i) {
        if (strstr(lines[i], words) != NULL) {
            return true;
        }
    }
    return false;
}

/* Two games to continue, of no thumbnail but the first. */
static v2_menu_game g_games[4];
static uint32_t g_thumbnail[V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT];

static void make_games(unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        v2_game_default(&g_games[i].game);
        g_games[i].game.number = 10u + i;
        g_games[i].game.stage = i == 0 ? 8u : 0u;
        g_games[i].game.cheats = i == 1;
        g_games[i].thumbnail = i == 0 ? g_thumbnail : NULL;
    }
    strcpy(g_games[1].game.language, "ja");
}

static void test_menu_start(void)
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

    /* The start menu: no "Cheats"; without a game, "Continue" cannot be chosen. */
    v2_menu_open(&m, false, NULL);
    CHECK(menu_shows(&m, "> New game") && menu_shows(&m, "Continue (no game)"));
    CHECK(menu_shows(&m, "Music mode") && !menu_shows(&m, "Cheats"));
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Music mode")); /* over "Continue" */
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_MUSIC_MODE);
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(menu_shows(&m, "> New game"));
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_QUIT); /* no question */
    CHECK(v2_menu_press(&m, V2_MENU_BACK) == V2_MENU_EVENT_NONE);    /* nowhere to go back to */

    /* The program's settings: the volume, the display, the controls. */
    v2_menu_open(&m, false, NULL);
    press(&m, V2_MENU_DOWN, 2);
    CHECK(menu_shows(&m, "> Settings"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "SETTINGS") && menu_shows(&m, "> Volume") && menu_shows(&m, "Display"));
    CHECK(menu_shows(&m, "  Controls"));
    CHECK(!menu_shows(&m, "Gameplay") && !menu_shows(&m, "Language") && !menu_shows(&m, "Opening"));
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(s.volume == 100); /* no further */
    press(&m, V2_MENU_LEFT, 3);
    CHECK(s.volume == 70);
    press(&m, V2_MENU_LEFT, 10);
    CHECK(s.volume == 0);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_SETTINGS);
    CHECK(s.volume == 10);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_SETTINGS);
    CHECK(s.fullscreen);
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(m.cursor == 3); /* on "Settings" again */

    /* A new game: the choices of the last one, no cheats. */
    s.enhanced_gameplay = false;
    strcpy(s.language, "fr");
    s.skip_opening = true;
    s.savestates = true;
    m.new_game.cheats = true; /* of a page left before */
    v2_menu_open(&m, false, NULL);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "NEW GAME") && menu_shows(&m, "> Gameplay") &&
          menu_shows(&m, "< Classic >"));
    CHECK(menu_shows(&m, "Fran?ais") && menu_shows(&m, "< Skipped >") && menu_shows(&m, "< No >"));
    CHECK(!menu_shows(&m, "Start at act") && !menu_shows(&m, "Full equipment"));
    CHECK(v2_menu_press(&m, V2_MENU_RIGHT) == V2_MENU_EVENT_NONE); /* the page's own choice */
    CHECK(m.new_game.enhanced_gameplay && !s.enhanced_gameplay);
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK_STR(m.new_game.language, "ja");
    CHECK_STR(s.language, "fr");
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(!m.new_game.skip_opening);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Savestates") && menu_shows(&m, "< Yes >"));
    CHECK(m.new_game.savestates); /* the last new game's */
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(!m.new_game.savestates && s.savestates);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(m.new_game.savestates);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Cheats"));
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(m.new_game.cheats && menu_shows(&m, "< Yes >"));
    CHECK(menu_shows(&m, "  Start at act") && menu_shows(&m, "  Full equipment"));
    v2_menu_press(&m, V2_MENU_DOWN);
    press(&m, V2_MENU_RIGHT, 2);
    CHECK(m.new_game.start_act == 3);
    press(&m, V2_MENU_LEFT, 3);
    CHECK(m.new_game.start_act == 6); /* round */
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(m.new_game.full_equipment);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Launch the game"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NEW_GAME);
    /* The cheats off: their lines go. */
    press(&m, V2_MENU_UP, 3);
    CHECK(menu_shows(&m, "> Cheats"));
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(!m.new_game.cheats && !menu_shows(&m, "Start at act"));
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Launch the game"));
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE); /* back */
    CHECK(m.cursor == 0 && menu_shows(&m, "> New game"));
}

static void test_menu_continue(void)
{
    v2_settings s;
    v2_menu m;

    v2_settings_default(&s);
    v2_menu_init(&m, &s, "1.0");
    v2_menu_add_language(&m, "en", "English");
    make_games(4);
    v2_menu_set_games(&m, g_games, 4);
    v2_menu_open(&m, false, NULL);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Continue") && !menu_shows(&m, "(no game)"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "CONTINUE") && menu_shows(&m, "> 0010 ACT 3  SCENE 2  EN"));
    CHECK(menu_shows(&m, "  0011 NOT STARTED  JA  CHEATS"));
    CHECK(menu_shows(&m, "English - Enhanced - No cheats"));

    /* Through the grid: three a row. */
    CHECK(m.chosen == 0);
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(m.chosen == 0);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(m.chosen == 1);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(m.chosen == 3); /* the row below, shorter */
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(m.chosen == 3);
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(m.chosen == 0);
    press(&m, V2_MENU_RIGHT, 2);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(m.chosen == 3);
    v2_menu_press(&m, V2_MENU_UP);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(m.chosen == 1);
    CHECK(menu_shows(&m, "Cheats: act 1"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_CONTINUE && m.chosen == 1);

    /* Deleted after the question: "No" first, back to the grid. */
    CHECK(v2_menu_press(&m, V2_MENU_DELETE) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "DELETE THIS GAME") && menu_shows(&m, "> No"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "CONTINUE") && m.chosen == 1);
    v2_menu_press(&m, V2_MENU_DELETE);
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(menu_shows(&m, "CONTINUE"));
    v2_menu_press(&m, V2_MENU_DELETE);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_DELETE_GAME && m.chosen == 1);
    CHECK(menu_shows(&m, "CONTINUE"));
    /* The games given again: the one chosen kept in range; none left, the start menu. */
    v2_menu_set_games(&m, g_games, 1);
    CHECK(m.chosen == 0 && menu_shows(&m, "CONTINUE"));
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(menu_shows(&m, "> Continue"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_set_games(&m, NULL, 0);
    CHECK(menu_shows(&m, "> New game") && menu_shows(&m, "Continue (no game)"));
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Music mode"));
}

static void test_menu_over_game(void)
{
    v2_settings s;
    v2_menu m;
    v2_game game;

    v2_settings_default(&s);
    v2_menu_init(&m, &s, "1.0");
    v2_game_default(&game);

    /* Going on, the settings of the game and the program, no cheats, no questions. */
    v2_menu_open(&m, true, &game);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_RESUME);
    CHECK(v2_menu_press(&m, V2_MENU_BACK) == V2_MENU_EVENT_RESUME);
    CHECK(!menu_shows(&m, "Cheats") && menu_shows(&m, "Return to the main menu"));
    v2_menu_set_message(&m, "Only while Yuko is playing");
    CHECK(menu_shows(&m, "Only while Yuko is playing"));
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(m.message[0] == '\0'); /* until the next key */
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "SETTINGS") && menu_shows(&m, "> Gameplay"));
    CHECK(!menu_shows(&m, "Language") && !menu_shows(&m, "Opening"));
    CHECK(v2_menu_press(&m, V2_MENU_RIGHT) == V2_MENU_EVENT_GAMEPLAY);
    CHECK(!game.enhanced_gameplay && s.enhanced_gameplay); /* the game's, at once */
    CHECK(menu_shows(&m, "< Classic >"));
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(game.enhanced_gameplay);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_RIGHT) == V2_MENU_EVENT_SETTINGS);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Display"));
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Controls"));
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE); /* back */
    CHECK(m.cursor == 1);                                            /* on "Settings" again */
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Return to the main menu"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_END_GAME); /* no question */
    v2_menu_open(&m, true, &game);
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_QUIT);

    /* A game with its cheats: their page. */
    game.cheats = true;
    v2_menu_open(&m, true, &game);
    press(&m, V2_MENU_DOWN, 2);
    CHECK(menu_shows(&m, "> Cheats"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(menu_shows(&m, "CHEATS") && menu_shows(&m, "> Refill the health"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_REFILL_HEALTH);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_END_SCENE);
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(m.cursor == 2 && menu_shows(&m, "> Cheats"));

    /* The music mode: no game, no gameplay. */
    v2_menu_open(&m, true, NULL);
    press(&m, V2_MENU_DOWN, 1);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(menu_shows(&m, "> Volume") && !menu_shows(&m, "Gameplay"));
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
    v2_game game;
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
    v2_game_default(&game);
    v2_menu_open(&m, false, NULL);
    v2_menu_draw(&m, cgrom, pixels);
    CHECK(pixels[0] == 0xFF000000u); /* the start menu's background */
    /* Without a picture: the name's S, 3 times as large, and the subtitle's ("Sharp"). */
    CHECK(count_color(pixels, 0xFFFFD866u) == 24u * 48u + 8u * 16u);
    CHECK(count_color(pixels, 0xF0141C2Cu) > 10000); /* the panel */
    CHECK(count_color(pixels, 0xFF2C4A86u) > 1000);       /* the bar of the line chosen */

    /* The thumbnails: the first one's picture, framed in the colour of the one chosen. */
    for (size_t i = 0; i < V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT; ++i) {
        g_thumbnail[i] = 0x00336699u;
    }
    make_games(2);
    v2_menu_set_games(&m, g_games, 2);
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_draw(&m, cgrom, pixels);
    CHECK(count_color(pixels, 0xFF336699u) == 144u * 108u);
    CHECK(count_color(pixels, 0xFFFFD866u) > 4u * 146u); /* the frame of the one chosen */
    CHECK(count_color(pixels, 0xF0141C2Cu) == 144u * 108u); /* the other one, no picture */

    /* Over a game: see-through. */
    v2_menu_open(&m, true, &game);
    v2_menu_draw(&m, cgrom, pixels);
    CHECK(pixels[0] == 0xB0000000u);
    /* Without fonts: the background only, and the menu as text. */
    v2_menu_draw(&m, NULL, pixels);
    CHECK(count_color(pixels, 0xB0000000u) == (size_t)V2_MENU_WIDTH * V2_MENU_HEIGHT);
    count = v2_menu_text(&m, lines, 12);
    CHECK(count == 6); /* title, four lines, the keys */
    CHECK_STR(lines[0], "PAUSE");
    CHECK(strncmp(lines[1], "> Resume", 8) == 0);
    for (size_t i = 2; i < count; ++i) {
        chosen = chosen || lines[i][0] == '>';
    }
    CHECK(!chosen);
    free(cgrom);
    free(pixels);
}

/* The first and last rows holding a pixel of this colour in a column (-1: none). */
static void column_rows(const uint32_t *pixels, int x, uint32_t color, int *first, int *last)
{
    *first = -1;
    *last = -1;
    for (int y = 0; y < V2_MENU_HEIGHT; ++y) {
        if (pixels[(size_t)y * V2_MENU_WIDTH + (size_t)x] == color) {
            if (*first < 0) {
                *first = y;
            }
            *last = y;
        }
    }
}

/* The rows holding a pixel of this colour anywhere (-1: none). */
static void color_rows(const uint32_t *pixels, uint32_t color, int *first, int *last)
{
    *first = -1;
    *last = -1;
    for (int y = 0; y < V2_MENU_HEIGHT; ++y) {
        for (int x = 0; x < V2_MENU_WIDTH; ++x) {
            if (pixels[(size_t)y * V2_MENU_WIDTH + (size_t)x] == color) {
                if (*first < 0) {
                    *first = y;
                }
                *last = y;
                break;
            }
        }
    }
}

static void test_menu_artwork(void)
{
    enum { PANEL_X = (V2_MENU_WIDTH - 44 * 8) / 2, FOOT = V2_MENU_HEIGHT - 20 };
    v2_settings s;
    v2_menu m;
    v2_game game;
    v2_menu_place place;
    v2_menu_place start;
    uint8_t *cgrom = calloc(1, V2_CGROM_IMAGE_SIZE);
    uint32_t *pixels = calloc((size_t)V2_MENU_WIDTH * V2_MENU_HEIGHT, sizeof *pixels);
    int first;
    int last;

    CHECK(cgrom != NULL && pixels != NULL);
    if (cgrom == NULL || pixels == NULL) {
        free(cgrom);
        free(pixels);
        return;
    }
    /* Every dot of 'V' and 'S' set, the other glyphs empty. */
    memset(cgrom + V2_CGROM_HALF16 + 'V' * 16, 0xFF, 16);
    memset(cgrom + V2_CGROM_HALF16 + 'S' * 16, 0xFF, 16);
    v2_settings_default(&s);
    v2_menu_init(&m, &s, "1.0");
    v2_game_default(&game);
    v2_menu_open(&m, false, NULL);
    CHECK(!v2_menu_artwork_place(&m, &place)); /* no picture */
    v2_menu_set_artwork(&m, 907, 1068);

    /* The start menu: the picture at the top, centred, as tall as the page lets it be. */
    CHECK(v2_menu_artwork_place(&m, &start));
    CHECK(start.y == 4 && start.height > 200);
    CHECK(start.x == (V2_MENU_WIDTH - start.width) / 2);
    CHECK(abs(start.width * 1068 - start.height * 907) <= 1068); /* its proportions */
    v2_menu_draw(&m, cgrom, pixels);
    CHECK(pixels[0] == 0xFF000000u);
    /*
     * No name in large letters: only the subtitle, in yellow just under the picture,
     * "Valis 2 - Sharp X68000 - Native recompilation" centred (45 characters): its V
     * first, its S the 11th.
     */
    CHECK(count_color(pixels, 0xFFFFD866u) == 2u * 8u * 16u);
    color_rows(pixels, 0xFFFFD866u, &first, &last);
    CHECK(first == start.y + start.height + 2 && last == first + 15);
    {
        const int left = (V2_MENU_WIDTH - 45 * 8) / 2;
        const size_t row = (size_t)first * V2_MENU_WIDTH;

        CHECK(pixels[row + (size_t)left] == 0xFFFFD866u);
        CHECK(pixels[row + (size_t)left - 1] != 0xFFFFD866u);
        CHECK(pixels[row + (size_t)left + 8] != 0xFFFFD866u);
        CHECK(pixels[row + (size_t)left + 10 * 8] == 0xFFFFD866u);
        CHECK(pixels[row + (size_t)left + 11 * 8] != 0xFFFFD866u);
    }
    /* The panel just under the subtitle, above the foot. */
    column_rows(pixels, PANEL_X, 0xFF5A6A8Au, &first, &last);
    CHECK(first == start.y + start.height + 2 + 16 + 4);
    CHECK(pixels[(size_t)(first - 1) * V2_MENU_WIDTH + PANEL_X] == 0xFF000000u);
    CHECK(last > first && last < FOOT - 4);

    /* A new game: a smaller picture, for its longest form (its cheats shown). */
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(v2_menu_artwork_place(&m, &place));
    CHECK(place.height < start.height && place.y == 4);
    CHECK(place.x == (V2_MENU_WIDTH - place.width) / 2);
    press(&m, V2_MENU_DOWN, 4);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(m.new_game.cheats && menu_shows(&m, "Full equipment"));
    {
        v2_menu_place with_cheats;

        CHECK(v2_menu_artwork_place(&m, &with_cheats));
        CHECK(with_cheats.height == place.height); /* it does not move as they show */
    }
    v2_menu_draw(&m, cgrom, pixels);
    column_rows(pixels, PANEL_X, 0xFF5A6A8Au, &first, &last);
    CHECK(first == place.y + place.height + 2 + 16 + 4);
    CHECK(last < FOOT - 4); /* the longest form fits above the foot */

    /* The settings: the start menu's own place again (fewer lines). */
    v2_menu_open(&m, false, NULL);
    press(&m, V2_MENU_DOWN, 2);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(menu_shows(&m, "SETTINGS"));
    CHECK(v2_menu_artwork_place(&m, &place) && place.height >= start.height - 4 * 18);

    /* No picture over a game, nor on the page of the games to continue. */
    v2_menu_open(&m, true, &game);
    CHECK(!v2_menu_artwork_place(&m, &place));
    make_games(1);
    v2_menu_set_games(&m, g_games, 1);
    v2_menu_open(&m, false, NULL);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Continue"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(!v2_menu_artwork_place(&m, &place));
    /* A picture wider than tall: no wider than the page. */
    v2_menu_set_artwork(&m, 4000, 100);
    v2_menu_open(&m, false, NULL);
    CHECK(v2_menu_artwork_place(&m, &place));
    CHECK(place.width == V2_MENU_WIDTH && place.x == 0 && place.height == 13);
    free(cgrom);
    free(pixels);
}

static uint32_t gray(uint32_t alpha, uint32_t level)
{
    return alpha << 24 | level << 16 | level << 8 | level;
}

static void test_artwork_scale(void)
{
    uint32_t src[6 * 4];
    uint32_t dst[6 * 4];
    bool same = true;

    /* One colour stays that colour. */
    for (size_t i = 0; i < 6 * 4; ++i) {
        src[i] = 0xFF336699u;
    }
    CHECK(v2_artwork_scale(src, 6, 4, dst, 3, 2));
    for (size_t i = 0; i < 3 * 2; ++i) {
        same = same && dst[i] == 0xFF336699u;
    }
    CHECK(same);
    /* Half see-through: half the opacity, the colour of what is seen (no dark fringe). */
    src[0] = 0xFFFF0000u;
    src[1] = 0x00000000u;
    CHECK(v2_artwork_scale(src, 2, 1, dst, 1, 1));
    CHECK(dst[0] == 0x80FF0000u);
    src[0] = 0x00FFFFFFu;
    src[1] = 0x00000000u;
    CHECK(v2_artwork_scale(src, 2, 1, dst, 1, 1) && dst[0] == 0);
    /* A third of the way: each dot covers a pixel and a half. */
    src[0] = gray(0xFF, 0);
    src[1] = gray(0xFF, 90);
    src[2] = gray(0xFF, 180);
    CHECK(v2_artwork_scale(src, 3, 1, dst, 2, 1));
    CHECK(dst[0] == gray(0xFF, 30) && dst[1] == gray(0xFF, 150));
    /* Same size: unchanged. */
    CHECK(v2_artwork_scale(src, 3, 1, dst, 3, 1));
    CHECK(dst[0] == src[0] && dst[1] == src[1] && dst[2] == src[2]);
    /* Never larger, never empty. */
    CHECK(!v2_artwork_scale(src, 3, 1, dst, 4, 1));
    CHECK(!v2_artwork_scale(src, 3, 1, dst, 3, 2));
    CHECK(!v2_artwork_scale(src, 3, 1, dst, 0, 1));
    CHECK(!v2_artwork_scale(NULL, 3, 1, dst, 1, 1));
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

/* A gamepad's buttons (bits 1 << v2_pad_button), its directions none. */
static v2_host_controls pad(const v2_bindings *b, unsigned buttons)
{
    return v2_pad_controls(b, buttons, false, false, false, false);
}

#define BUTTON(p) (1u << (p))

/* The key Enter as the keyboard gives it by default: the equipment screen, and Enter itself. */
#define HOST_RETURN (V2_HOST_EQUIPMENT | V2_HOST_ENTER)

static void test_controls_by_phase(void)
{
    v2_bindings b;
    v2_game_inputs in;

    v2_bindings_default(&b);
    /* The action, on the keyboard: the keypad, attack, magic, Enter the equipment screen. */
    v2_controls_map(V2_PHASE_ACT, V2_HOST_KEYPAD(8) | V2_HOST_KEYPAD(4) | V2_HOST_ATTACK, &in);
    CHECK(in.keys[X68_KEYPAD_8] && in.keys[X68_KEYPAD_4] && in.keys[V2_X68_KEY_SPACE]);
    CHECK(keys_held(&in) == 3 && in.joystick == V2_JOY_IDLE);
    v2_controls_map(V2_PHASE_ACT, HOST_RETURN | V2_HOST_MAGIC | V2_HOST_ATTACK_2, &in);
    CHECK(in.keys[V2_X68_KEY_F1] && in.keys[V2_X68_KEY_Z] && in.keys[V2_X68_KEY_X]);
    CHECK(keys_held(&in) == 3); /* not RETURN, the magic key */
    v2_controls_map(V2_PHASE_ACT, V2_HOST_ENTER | V2_HOST_SPACE, &in);
    CHECK(keys_held(&in) == 0); /* the keys themselves: the scenes' */
    /* On a gamepad: A or LT jump (up), up too; B or RT attack, X or Y magic; Start F1. */
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_A)) | V2_HOST_PAD_RIGHT, &in);
    CHECK(in.joystick == pressed(V2_JOY_UP | V2_JOY_RIGHT) && keys_held(&in) == 0);
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_LT)), &in);
    CHECK(in.joystick == pressed(V2_JOY_UP));
    v2_controls_map(V2_PHASE_ACT, v2_pad_controls(&b, 0, true, false, false, false), &in);
    CHECK(in.joystick == pressed(V2_JOY_UP));
    v2_controls_map(V2_PHASE_ACT, v2_pad_controls(&b, BUTTON(V2_PAD_A), false, true, false, false),
                    &in);
    CHECK(in.joystick == V2_JOY_IDLE); /* up and down cancel each other */
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_B)), &in);
    CHECK(in.joystick == pressed(V2_JOY_A));
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_RT) | BUTTON(V2_PAD_Y)), &in);
    CHECK(in.joystick == pressed(V2_JOY_A | V2_JOY_B));
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_X)), &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_START)), &in);
    CHECK(in.keys[V2_X68_KEY_F1] && keys_held(&in) == 1 && in.joystick == V2_JOY_IDLE);
    v2_controls_map(
        V2_PHASE_ACT,
        pad(&b, BUTTON(V2_PAD_LB) | BUTTON(V2_PAD_RB) | BUTTON(V2_PAD_LS) | BUTTON(V2_PAD_RS)),
        &in);
    CHECK(keys_held(&in) == 0 && in.joystick == V2_JOY_IDLE); /* no action's by default */

    /* The game's menus: attack or A choose, magic, Enter, B or Start go back (the magic key). */
    v2_controls_map(V2_PHASE_MENU, HOST_RETURN | V2_HOST_KEYPAD(2), &in);
    CHECK(in.keys[V2_X68_KEY_RETURN] && in.keys[X68_KEYPAD_2] && keys_held(&in) == 2);
    v2_controls_map(V2_PHASE_MENU, pad(&b, BUTTON(V2_PAD_A)) | V2_HOST_PAD_UP, &in);
    CHECK(in.joystick == pressed(V2_JOY_A | V2_JOY_UP));
    v2_controls_map(V2_PHASE_MENU, pad(&b, BUTTON(V2_PAD_START)), &in);
    CHECK(in.joystick == pressed(V2_JOY_B) && keys_held(&in) == 0);
    v2_controls_map(V2_PHASE_NEW_GAME, pad(&b, BUTTON(V2_PAD_B)) | V2_HOST_ATTACK, &in);
    CHECK(in.joystick == pressed(V2_JOY_B) && in.keys[V2_X68_KEY_SPACE]);
    v2_controls_map(V2_PHASE_NONE, V2_HOST_MAGIC, &in);
    CHECK(in.keys[V2_X68_KEY_Z] && keys_held(&in) == 1);

    /* The opening: Enter, A or Start skip it; nothing else goes through. */
    v2_controls_map(V2_PHASE_OPENING,
                    HOST_RETURN | V2_HOST_SPACE | V2_HOST_ATTACK | V2_HOST_KEYPAD(8) |
                        pad(&b, BUTTON(V2_PAD_B)) | V2_HOST_PAD_UP,
                    &in);
    CHECK(in.keys[V2_X68_KEY_RETURN] && keys_held(&in) == 1 && in.joystick == V2_JOY_IDLE);
    v2_controls_map(V2_PHASE_OPENING, pad(&b, BUTTON(V2_PAD_A)), &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
    v2_controls_map(V2_PHASE_OPENING, pad(&b, BUTTON(V2_PAD_START)), &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
    /* A cutscene: Enter, B or Start skip it (the magic key); Z or A do nothing. */
    v2_controls_map(V2_PHASE_CUTSCENE, pad(&b, BUTTON(V2_PAD_A)) | V2_HOST_MAGIC, &in);
    CHECK(keys_held(&in) == 0 && in.joystick == V2_JOY_IDLE);
    v2_controls_map(V2_PHASE_CUTSCENE, pad(&b, BUTTON(V2_PAD_B)), &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
    v2_controls_map(V2_PHASE_CUTSCENE, HOST_RETURN | pad(&b, BUTTON(V2_PAD_START)), &in);
    CHECK(in.keys[V2_X68_KEY_RETURN] && in.joystick == pressed(V2_JOY_B));
    /* A visual scene: Enter, B or Start leave it (trigger A); Space or A go on (trigger B). */
    v2_controls_map(V2_PHASE_VISUAL, HOST_RETURN | V2_HOST_SPACE | V2_HOST_ATTACK_2, &in);
    CHECK(in.keys[V2_X68_KEY_RETURN] && in.keys[V2_X68_KEY_SPACE] && keys_held(&in) == 2);
    v2_controls_map(V2_PHASE_VISUAL, pad(&b, BUTTON(V2_PAD_B)), &in);
    CHECK(in.joystick == pressed(V2_JOY_A));
    v2_controls_map(V2_PHASE_VISUAL, pad(&b, BUTTON(V2_PAD_START)), &in);
    CHECK(in.joystick == pressed(V2_JOY_A));
    v2_controls_map(V2_PHASE_VISUAL, pad(&b, BUTTON(V2_PAD_A)) | V2_HOST_PAD_LEFT, &in);
    CHECK(in.joystick == pressed(V2_JOY_B));

    /*
     * Buttons chosen: the jump on B (A then free), magic on LB too; in the action only, the
     * game's menus and scenes keep the gamepad's own buttons.
     */
    v2_bindings_set_button(&b, V2_ACTION_JUMP, 0, V2_PAD_B);
    v2_bindings_set_button(&b, V2_ACTION_MAGIC, 1, V2_PAD_LB);
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_B)), &in);
    CHECK(in.joystick == pressed(V2_JOY_UP));
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_A) | BUTTON(V2_PAD_Y)), &in);
    CHECK(in.joystick == V2_JOY_IDLE); /* A: nothing; Y: magic no longer */
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_LB)), &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
    v2_controls_map(V2_PHASE_MENU, pad(&b, BUTTON(V2_PAD_B)), &in);
    CHECK(in.joystick == pressed(V2_JOY_B)); /* back */
    v2_controls_map(V2_PHASE_MENU, pad(&b, BUTTON(V2_PAD_A)), &in);
    CHECK(in.joystick == pressed(V2_JOY_A)); /* choose */
    v2_controls_map(V2_PHASE_MENU, pad(&b, BUTTON(V2_PAD_LB)), &in);
    CHECK(in.joystick == V2_JOY_IDLE);
    /* A direction on a button: never held back, as the D-pad. */
    v2_bindings_set_button(&b, V2_ACTION_LEFT, 0, V2_PAD_RB);
    v2_controls_map(V2_PHASE_ACT, pad(&b, BUTTON(V2_PAD_RB)), &in);
    CHECK(in.joystick == pressed(V2_JOY_LEFT));
    CHECK((pad(&b, BUTTON(V2_PAD_RB)) & ~(v2_host_controls)V2_HOST_DIRECTIONS) == 0);
}

static void test_controls_held_back(void)
{
    v2_bindings b;
    v2_game_inputs in;
    v2_controls c;

    v2_bindings_default(&b);
    v2_controls_init(&c);
    CHECK(!v2_controls_update(&c, V2_PHASE_NONE, 0, &in));
    /* A direction held as the phase changes keeps going. */
    CHECK(v2_controls_update(&c, V2_PHASE_ACT, V2_HOST_KEYPAD(6), &in));
    CHECK(in.keys[X68_KEYPAD_6]);
    v2_controls_update(&c, V2_PHASE_ACT, V2_HOST_KEYPAD(6) | HOST_RETURN, &in);
    CHECK(in.keys[V2_X68_KEY_F1]);
    /* Enter opened the equipment screen: held, it does not leave it. */
    CHECK(v2_controls_update(&c, V2_PHASE_MENU, V2_HOST_KEYPAD(6) | HOST_RETURN, &in));
    CHECK(!in.keys[V2_X68_KEY_RETURN] && in.keys[X68_KEYPAD_6]);
    CHECK(!v2_controls_update(&c, V2_PHASE_MENU, HOST_RETURN, &in));
    CHECK(!in.keys[V2_X68_KEY_RETURN]);
    v2_controls_update(&c, V2_PHASE_MENU, 0, &in);
    v2_controls_update(&c, V2_PHASE_MENU, HOST_RETURN, &in);
    CHECK(in.keys[V2_X68_KEY_RETURN]); /* pressed again */
    /* The program's menu closing: what the gamepad holds waits, but its directions. */
    v2_controls_hold_back(&c, pad(&b, BUTTON(V2_PAD_B)) | V2_HOST_PAD_LEFT);
    v2_controls_update(&c, V2_PHASE_MENU, pad(&b, BUTTON(V2_PAD_B)) | V2_HOST_PAD_LEFT, &in);
    CHECK(in.joystick == pressed(V2_JOY_LEFT));
    v2_controls_update(&c, V2_PHASE_MENU, 0, &in);
    v2_controls_update(&c, V2_PHASE_MENU, pad(&b, BUTTON(V2_PAD_B)), &in);
    CHECK(in.joystick == pressed(V2_JOY_B));
}

/*
 * The controls as version 0.44.0 gave them, before Yuko's keys and buttons
 * could be chosen: with the defaults, the game must be given the same.
 */
enum {
    OLD_ENTER = 1u << 9,
    OLD_SPACE = 1u << 10,
    OLD_KEY_X = 1u << 11,
    OLD_KEY_Z = 1u << 12,
    OLD_PAD_UP = 1u << 13,
    OLD_PAD_DOWN = 1u << 14,
    OLD_PAD_LEFT = 1u << 15,
    OLD_PAD_RIGHT = 1u << 16,
    OLD_PAD_A = 1u << 17,
    OLD_PAD_B = 1u << 18,
    OLD_PAD_X = 1u << 19,
    OLD_PAD_Y = 1u << 20,
    OLD_PAD_LT = 1u << 21,
    OLD_PAD_RT = 1u << 22,
    OLD_PAD_START = 1u << 23,
    OLD_DIRECTIONS = 0x1FFu | OLD_PAD_UP | OLD_PAD_DOWN | OLD_PAD_LEFT | OLD_PAD_RIGHT
};

/* A key as 0.44.0 read it: x and z, where the layout has the letters. */
static uint32_t old_key(unsigned scancode, unsigned x, unsigned z)
{
    if (scancode == x) {
        return OLD_KEY_X;
    }
    if (scancode == z) {
        return OLD_KEY_Z;
    }
    switch (scancode) {
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_KP_8:
        return 1u << 7;
    case SDL_SCANCODE_DOWN:
    case SDL_SCANCODE_KP_2:
        return 1u << 1;
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_KP_4:
        return 1u << 3;
    case SDL_SCANCODE_RIGHT:
    case SDL_SCANCODE_KP_6:
        return 1u << 5;
    case SDL_SCANCODE_KP_1:
        return 1u << 0;
    case SDL_SCANCODE_KP_3:
        return 1u << 2;
    case SDL_SCANCODE_KP_5:
        return 1u << 4;
    case SDL_SCANCODE_KP_7:
        return 1u << 6;
    case SDL_SCANCODE_KP_9:
        return 1u << 8;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        return OLD_ENTER;
    case SDL_SCANCODE_SPACE:
        return OLD_SPACE;
    default:
        return 0;
    }
}

/* A gamepad as 0.44.0 read it (the shoulder buttons and the sticks pressed: the program's or none).
 */
static uint32_t old_pad(unsigned buttons, unsigned directions)
{
    static const uint32_t k_old[V2_PAD_BUTTONS] = {
        [V2_PAD_A] = OLD_PAD_A,         [V2_PAD_B] = OLD_PAD_B,   [V2_PAD_X] = OLD_PAD_X,
        [V2_PAD_Y] = OLD_PAD_Y,         [V2_PAD_LT] = OLD_PAD_LT, [V2_PAD_RT] = OLD_PAD_RT,
        [V2_PAD_START] = OLD_PAD_START,
    };
    uint32_t held = 0;

    for (unsigned p = 0; p < V2_PAD_BUTTONS; ++p) {
        held |= (buttons & BUTTON(p)) != 0 ? k_old[p] : 0;
    }
    held |= (directions & 1u) != 0 ? OLD_PAD_UP : 0;
    held |= (directions & 2u) != 0 ? OLD_PAD_DOWN : 0;
    held |= (directions & 4u) != 0 ? OLD_PAD_LEFT : 0;
    held |= (directions & 8u) != 0 ? OLD_PAD_RIGHT : 0;
    return held;
}

static uint8_t old_joystick(uint32_t held, bool directions, bool up, bool trigger_a, bool trigger_b)
{
    if (!directions) {
        return v2_joy_port_byte(false, false, false, false, 0, 0, trigger_a, trigger_b);
    }
    return v2_joy_port_byte((held & OLD_PAD_UP) != 0 || up, (held & OLD_PAD_DOWN) != 0,
                            (held & OLD_PAD_LEFT) != 0, (held & OLD_PAD_RIGHT) != 0, 0, 0,
                            trigger_a, trigger_b);
}

static void old_map(v2_phase phase, uint32_t held, v2_game_inputs *out)
{
    static const uint8_t k_keypad[9] = {0x4B, 0x4C, 0x4D, 0x47, 0x48, 0x49, 0x43, 0x44, 0x45};
    const bool enter = (held & OLD_ENTER) != 0;
    const bool start = (held & OLD_PAD_START) != 0;
    const bool keyboard = phase == V2_PHASE_ACT || phase == V2_PHASE_NONE ||
                          phase == V2_PHASE_NEW_GAME || phase == V2_PHASE_MENU;

    memset(out->keys, 0, sizeof out->keys);
    if (keyboard) {
        for (unsigned d = 0; d < 9; ++d) {
            out->keys[k_keypad[d]] = (held & (1u << d)) != 0;
        }
        out->keys[V2_X68_KEY_SPACE] = (held & OLD_SPACE) != 0;
        out->keys[V2_X68_KEY_X] = (held & OLD_KEY_X) != 0;
        out->keys[V2_X68_KEY_Z] = (held & OLD_KEY_Z) != 0;
    }
    switch (phase) {
    case V2_PHASE_ACT:
        out->keys[V2_X68_KEY_F1] = enter || start;
        out->joystick = old_joystick(held, true, (held & (OLD_PAD_A | OLD_PAD_LT)) != 0,
                                     (held & (OLD_PAD_B | OLD_PAD_RT)) != 0,
                                     (held & (OLD_PAD_X | OLD_PAD_Y)) != 0);
        break;
    case V2_PHASE_OPENING:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->joystick = old_joystick(held, false, false, false, (held & OLD_PAD_A) != 0 || start);
        break;
    case V2_PHASE_CUTSCENE:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->joystick = old_joystick(held, false, false, false, (held & OLD_PAD_B) != 0 || start);
        break;
    case V2_PHASE_VISUAL:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->keys[V2_X68_KEY_SPACE] = (held & OLD_SPACE) != 0;
        out->joystick = old_joystick(held, false, false, (held & OLD_PAD_B) != 0 || start,
                                     (held & OLD_PAD_A) != 0);
        break;
    default:
        out->keys[V2_X68_KEY_RETURN] = enter;
        out->joystick = old_joystick(held, true, false, (held & (OLD_PAD_A | OLD_PAD_RT)) != 0,
                                     (held & (OLD_PAD_B | OLD_PAD_X | OLD_PAD_Y)) != 0 || start);
        break;
    }
}

static bool same_inputs(const v2_game_inputs *a, const v2_game_inputs *b)
{
    return memcmp(a->keys, b->keys, sizeof a->keys) == 0 && a->joystick == b->joystick;
}

/* The phases the controls are given for. */
static const v2_phase k_phases[] = {V2_PHASE_NONE,     V2_PHASE_OPENING, V2_PHASE_CUTSCENE,
                                    V2_PHASE_NEW_GAME, V2_PHASE_MENU,    V2_PHASE_ACT,
                                    V2_PHASE_VISUAL};

static void test_controls_as_before(void)
{
    /* QWERTY, AZERTY (Z where QWERTY has W), QWERTZ (Z where it has Y). */
    static const unsigned k_layouts[][2] = {{SDL_SCANCODE_X, SDL_SCANCODE_Z},
                                            {SDL_SCANCODE_X, SDL_SCANCODE_W},
                                            {SDL_SCANCODE_X, SDL_SCANCODE_Y}};
    unsigned differ = 0;
    unsigned compared = 0;
    v2_bindings b;
    v2_game_inputs now;
    v2_game_inputs before;

    for (size_t l = 0; l < SDL_arraysize(k_layouts); ++l) {
        const unsigned x = k_layouts[l][0];
        const unsigned z = k_layouts[l][1];
        const unsigned keys[6] = {
            SDL_SCANCODE_UP, SDL_SCANCODE_KP_7, SDL_SCANCODE_SPACE, SDL_SCANCODE_RETURN, x, z};

        v2_bindings_default(&b);
        v2_bindings_set_layout(&b, x, z);
        for (size_t p = 0; p < SDL_arraysize(k_phases); ++p) {
            /* Every key alone. */
            for (unsigned sc = 0; sc < SDL_SCANCODE_COUNT; ++sc) {
                v2_controls_map(k_phases[p], v2_keymap_control(&b, (SDL_Scancode)sc), &now);
                old_map(k_phases[p], old_key(sc, x, z), &before);
                differ += same_inputs(&now, &before) ? 0u : 1u;
                ++compared;
            }
            /* Keys together, held back when the phase changes or not. */
            for (unsigned first = 0; first < 64; ++first) {
                for (unsigned then = 0; then < 64; ++then) {
                    v2_host_controls held_first = 0;
                    v2_host_controls held_then = 0;
                    uint32_t old_first = 0;
                    uint32_t old_then = 0;
                    uint32_t old_waiting;
                    v2_controls c;

                    for (unsigned k = 0; k < 6; ++k) {
                        if (first & (1u << k)) {
                            held_first |= v2_keymap_control(&b, (SDL_Scancode)keys[k]);
                            old_first |= old_key(keys[k], x, z);
                        }
                        if (then & (1u << k)) {
                            held_then |= v2_keymap_control(&b, (SDL_Scancode)keys[k]);
                            old_then |= old_key(keys[k], x, z);
                        }
                    }
                    v2_controls_init(&c);
                    c.phase = k_phases[p];
                    v2_controls_hold_back(&c, held_first);
                    v2_controls_update(&c, k_phases[p], held_then, &now);
                    old_waiting = old_first & ~(uint32_t)OLD_DIRECTIONS & old_then;
                    old_map(k_phases[p], old_then & ~old_waiting, &before);
                    differ += same_inputs(&now, &before) ? 0u : 1u;
                    ++compared;
                }
            }
        }
    }
    /* The gamepads: every set of buttons with every set of directions, in every phase. */
    v2_bindings_default(&b);
    for (size_t p = 0; p < SDL_arraysize(k_phases); ++p) {
        for (unsigned buttons = 0; buttons < BUTTON(V2_PAD_BUTTONS); buttons += 2u) {
            for (unsigned directions = 0; directions < 16; ++directions) {
                v2_controls_map(k_phases[p],
                                v2_pad_controls(&b, buttons, (directions & 1u) != 0,
                                                (directions & 2u) != 0, (directions & 4u) != 0,
                                                (directions & 8u) != 0),
                                &now);
                old_map(k_phases[p], old_pad(buttons, directions), &before);
                differ += same_inputs(&now, &before) ? 0u : 1u;
                ++compared;
            }
        }
        /* Held back: A, B, Y, LT, Start, LB and up, at the menu's closing, then held or let go. */
        for (unsigned first = 0; first < 128; ++first) {
            for (unsigned then = 0; then < 128; ++then) {
                static const unsigned k_buttons[6] = {V2_PAD_A,  V2_PAD_B,     V2_PAD_Y,
                                                      V2_PAD_LT, V2_PAD_START, V2_PAD_LB};
                unsigned buttons_first = 0;
                unsigned buttons_then = 0;
                uint32_t old_waiting;
                v2_controls c;

                for (unsigned k = 0; k < 6; ++k) {
                    buttons_first |= (first & (1u << k)) != 0 ? BUTTON(k_buttons[k]) : 0u;
                    buttons_then |= (then & (1u << k)) != 0 ? BUTTON(k_buttons[k]) : 0u;
                }
                v2_controls_init(&c);
                c.phase = k_phases[p];
                v2_controls_hold_back(&c, v2_pad_controls(&b, buttons_first, (first & 64u) != 0,
                                                          false, false, false));
                v2_controls_update(
                    &c, k_phases[p],
                    v2_pad_controls(&b, buttons_then, (then & 64u) != 0, false, false, false),
                    &now);
                old_waiting = old_pad(buttons_first, first >> 6) & ~(uint32_t)OLD_DIRECTIONS &
                              old_pad(buttons_then, then >> 6);
                old_map(k_phases[p], old_pad(buttons_then, then >> 6) & ~old_waiting, &before);
                differ += same_inputs(&now, &before) ? 0u : 1u;
                ++compared;
            }
        }
    }
    CHECK(compared > 200000u);
    CHECK(differ == 0);
}

static void test_bindings(void)
{
    v2_bindings b;
    v2_bindings azerty;
    v2_binding_change change;
    v2_action action;
    unsigned slot;

    /* The defaults: today's keys and buttons. */
    v2_bindings_default(&b);
    CHECK(b.keys[V2_ACTION_JUMP][0] == SDL_SCANCODE_UP &&
          b.keys[V2_ACTION_JUMP][1] == SDL_SCANCODE_KP_8);
    CHECK(b.keys[V2_ACTION_ATTACK][0] == SDL_SCANCODE_SPACE &&
          b.keys[V2_ACTION_ATTACK][1] == SDL_SCANCODE_X);
    CHECK(b.keys[V2_ACTION_MAGIC][0] == SDL_SCANCODE_Z && b.keys[V2_ACTION_MAGIC][1] == 0);
    CHECK(b.keys[V2_ACTION_EQUIPMENT][0] == SDL_SCANCODE_RETURN &&
          b.keys[V2_ACTION_EQUIPMENT][1] == SDL_SCANCODE_KP_ENTER);
    CHECK(b.buttons[V2_ACTION_JUMP][0] == V2_PAD_A && b.buttons[V2_ACTION_JUMP][1] == V2_PAD_LT);
    CHECK(b.buttons[V2_ACTION_ATTACK][0] == V2_PAD_B &&
          b.buttons[V2_ACTION_ATTACK][1] == V2_PAD_RT);
    CHECK(b.buttons[V2_ACTION_MAGIC][0] == V2_PAD_X && b.buttons[V2_ACTION_MAGIC][1] == V2_PAD_Y);
    CHECK(b.buttons[V2_ACTION_EQUIPMENT][0] == V2_PAD_START);
    CHECK(v2_bindings_empty(&b, V2_BINDING_GAMEPAD, V2_ACTION_DOWN));
    CHECK_STR(v2_action_name(V2_ACTION_EQUIPMENT), "Equipment");
    CHECK_STR(v2_pad_button_name(V2_PAD_START), "Start");
    CHECK_STR(v2_pad_button_name(V2_PAD_NONE), "-");
    CHECK(v2_bindings_find_key(&b, SDL_SCANCODE_KP_ENTER, &action, &slot) &&
          action == V2_ACTION_EQUIPMENT && slot == 1);
    CHECK(!v2_bindings_find_key(&b, SDL_SCANCODE_W, &action, &slot));
    CHECK(v2_bindings_find_button(&b, V2_PAD_Y, &action, &slot) && action == V2_ACTION_MAGIC);
    CHECK(!v2_bindings_find_button(&b, V2_PAD_LB, &action, &slot));
    CHECK(v2_bindings_key_refused(SDL_SCANCODE_ESCAPE) &&
          v2_bindings_key_refused(SDL_SCANCODE_LGUI));
    CHECK(!v2_bindings_key_refused(SDL_SCANCODE_TAB));
    CHECK(v2_bindings_button_use(V2_PAD_RB) != NULL && v2_bindings_button_use(V2_PAD_A) == NULL);

    /* The layout moves the defaults of X and Z only. */
    v2_bindings_set_layout(&b, SDL_SCANCODE_X, SDL_SCANCODE_W);
    CHECK(b.keys[V2_ACTION_MAGIC][0] == SDL_SCANCODE_W);
    azerty = b;

    /* A key taken from another action; that one keeps the rest, chosen as it is now. */
    change = v2_bindings_set_key(&b, V2_ACTION_MAGIC, 1, SDL_SCANCODE_SPACE);
    CHECK(change.changed && change.taken && change.taken_from == V2_ACTION_ATTACK);
    CHECK(!change.left_empty);
    CHECK(b.keys[V2_ACTION_ATTACK][0] == 0 && b.keys[V2_ACTION_ATTACK][1] == SDL_SCANCODE_X);
    CHECK(b.keys_chosen[V2_ACTION_ATTACK] && b.keys_chosen[V2_ACTION_MAGIC]);
    CHECK(!v2_bindings_equal(&b, &azerty));
    /* Chosen keys do not follow the layout any more. */
    v2_bindings_set_layout(&b, SDL_SCANCODE_X, SDL_SCANCODE_Z);
    CHECK(b.keys[V2_ACTION_MAGIC][0] == SDL_SCANCODE_W);
    CHECK(b.keys[V2_ACTION_ATTACK][1] == SDL_SCANCODE_X);
    v2_bindings_set_layout(&b, SDL_SCANCODE_X, SDL_SCANCODE_W);
    /* Its last key taken: the action is left without one. */
    change = v2_bindings_set_key(&b, V2_ACTION_JUMP, 0, SDL_SCANCODE_X);
    CHECK(change.changed && change.taken_from == V2_ACTION_ATTACK && change.left_empty);
    CHECK(v2_bindings_empty(&b, V2_BINDING_KEYBOARD, V2_ACTION_ATTACK));
    /* Moved within an action: from one slot to the other. */
    change = v2_bindings_set_key(&b, V2_ACTION_JUMP, 1, SDL_SCANCODE_X);
    CHECK(change.changed && change.taken && change.taken_from == V2_ACTION_JUMP);
    CHECK(b.keys[V2_ACTION_JUMP][0] == 0 && b.keys[V2_ACTION_JUMP][1] == SDL_SCANCODE_X);
    /* Nothing for a key refused, or the one the slot has. */
    CHECK(!v2_bindings_set_key(&b, V2_ACTION_JUMP, 0, SDL_SCANCODE_ESCAPE).changed);
    CHECK(!v2_bindings_set_key(&b, V2_ACTION_JUMP, 1, SDL_SCANCODE_X).changed);
    CHECK(!v2_bindings_set_key(&b, V2_ACTIONS, 0, SDL_SCANCODE_K).changed);

    /* Buttons. */
    change = v2_bindings_set_button(&b, V2_ACTION_ATTACK, 0, V2_PAD_A);
    CHECK(change.changed && change.taken_from == V2_ACTION_JUMP && !change.left_empty);
    CHECK(b.buttons[V2_ACTION_JUMP][0] == V2_PAD_NONE && b.buttons[V2_ACTION_JUMP][1] == V2_PAD_LT);
    change = v2_bindings_set_button(&b, V2_ACTION_DOWN, 0, V2_PAD_LB);
    CHECK(change.changed && !change.taken);
    CHECK(!v2_bindings_set_button(&b, V2_ACTION_DOWN, 1, V2_PAD_NONE).changed);
    CHECK(v2_bindings_clear(&b, V2_BINDING_GAMEPAD, V2_ACTION_DOWN, 0));
    CHECK(!v2_bindings_clear(&b, V2_BINDING_GAMEPAD, V2_ACTION_DOWN, 0));
    CHECK(v2_bindings_clear(&b, V2_BINDING_KEYBOARD, V2_ACTION_EQUIPMENT, 1));
    CHECK(b.keys[V2_ACTION_EQUIPMENT][0] == SDL_SCANCODE_RETURN &&
          b.keys_chosen[V2_ACTION_EQUIPMENT]);

    /* All back to their defaults, the layout kept. */
    v2_bindings_reset(&b);
    CHECK(v2_bindings_equal(&b, &azerty));
    CHECK(b.keys[V2_ACTION_MAGIC][0] == SDL_SCANCODE_W);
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

static const char k_tutorial_text[] =
    "title = \"TUTORIAL\"\n"
    "unknown = \"Not found yet.\"\n"
    "contents.title = \"Contents\"\n"
    "contents.text = \"Choose a topic:\"\n"
    "bar.title = \"The status bar\"\n"
    "bar.text =\n"
    "    \"[bar]\"\n"
    "    \"[1]The weapon.\"\n"
    "    \"\"\n"
    "    \"[4]The gauges.\"\n"
    "gems.text =\n"
    "    \"[gem red]Worth 1.\"\n"
    "    \"[facts]You have {gems} jewels, {health} of {health_max} points.\"\n"
    "magic.text =\n"
    "    \"[magic 3]Evade : no new enemy comes while it lasts, those already there stay "
    "where they are ; they come back later !\"\n"
    "weapons.text =\n"
    "    \"[weapon 2]Laser.\"\n"
    "    \"[-]A dash.\"\n"
    "    \"[guard]The guard.\"\n"
    "    \"[unknown mark]As it is.\"\n"
    "items.text =\n"
    "    \"[item 4]Valia's.\"\n"
    "    \"[item 5]Out of range.\"\n";

/* The tutorial as text holds the words, its page laid out from the top (40 lines at most). */
static bool tutorial_shows(const v2_menu *m, const char *words)
{
    char lines[40][V2_MENU_COLUMNS + 1];
    const size_t count = v2_menu_text(m, lines, 40);

    for (size_t i = 0; i < count; ++i) {
        if (strstr(lines[i], words) != NULL) {
            return true;
        }
    }
    return false;
}

static void test_tutorial_layout(void)
{
    static v2_tutorial_row rows[V2_TUTORIAL_ROWS];
    static v2_facts facts;
    v2_tutorial t;
    size_t count;
    int height = 0;
    bool fits = true;
    bool punctuation_first = false;

    CHECK(!v2_tutorial_parse(&t, "t.txt", "unknown = \"x\"\n", strlen("unknown = \"x\"\n"), NULL,
                             NULL)); /* no title */
    CHECK(v2_tutorial_parse(&t, "t.txt", k_tutorial_text, sizeof k_tutorial_text - 1, NULL, NULL));
    CHECK(t.loaded);
    CHECK_STR(t.title, "TUTORIAL");
    CHECK_STR(v2_tutorial_page_title(&t, V2_TUTORIAL_BAR), "The status bar");
    CHECK_STR(v2_tutorial_page_title(&t, V2_TUTORIAL_GEMS), "gems"); /* no title: its name */
    CHECK(v2_tutorial_text_width("ab") == 16 && v2_tutorial_text_width("\xC3\xA9") == 8);
    CHECK(v2_tutorial_text_width("\xE3\x81\x82") == 16);

    /* The contents: its text, then a line for each other page. */
    count = v2_tutorial_layout(&t, V2_TUTORIAL_CONTENTS, NULL, 448, rows, V2_TUTORIAL_ROWS,
                               &height);
    CHECK(count == 1u + V2_TUTORIAL_PAGES - 1u);
    CHECK(rows[1].style == V2_TUTORIAL_TOPIC && rows[1].topic == V2_TUTORIAL_BAR);
    CHECK_STR(rows[1].text, "The status bar");
    CHECK(rows[count - 1].topic == V2_TUTORIAL_ITEMS);

    /* The status bar's picture, its numbered parts, a space. */
    count = v2_tutorial_layout(&t, V2_TUTORIAL_BAR, NULL, 448, rows, V2_TUTORIAL_ROWS, &height);
    CHECK(count == 3);
    CHECK(rows[0].style == V2_TUTORIAL_PICTURE && rows[0].y == 0);
    CHECK(rows[0].height == v2_tutorial_bar_height(448) && v2_tutorial_bar_height(448) == 20 + 84 + 6);
    CHECK(rows[1].mark == V2_TUTORIAL_MARK_NUMBER && rows[1].value == 1);
    CHECK(rows[1].x == V2_TUTORIAL_MARK_WIDTH && rows[1].y == rows[0].height + V2_TUTORIAL_GAP);
    CHECK_STR(rows[1].text, "The weapon.");
    CHECK(rows[2].value == 4 &&
          rows[2].y == rows[1].y + V2_TUTORIAL_ROW + V2_TUTORIAL_GAP + V2_TUTORIAL_SPACE);
    CHECK(height == rows[2].y + V2_TUTORIAL_ROW + V2_TUTORIAL_GAP);

    /* Facts: left out until the game's state is known, then its numbers. */
    count = v2_tutorial_layout(&t, V2_TUTORIAL_GEMS, NULL, 448, rows, V2_TUTORIAL_ROWS, &height);
    CHECK(count == 1 && rows[0].mark == V2_TUTORIAL_MARK_GEM && rows[0].value == 0);
    v2_facts_clear(&facts);
    facts.known = true;
    facts.gems = 42;
    facts.health = 7;
    facts.health_max = 12;
    count = v2_tutorial_layout(&t, V2_TUTORIAL_GEMS, &facts, 448, rows, V2_TUTORIAL_ROWS, &height);
    CHECK(count == 2 && rows[1].style == V2_TUTORIAL_FACTS && rows[1].x == 0);
    CHECK_STR(rows[1].text, "You have 42 jewels, 7 of 12 points.");

    /* Things not found yet: the unknown text; found: their mark. */
    count = v2_tutorial_layout(&t, V2_TUTORIAL_WEAPONS, &facts, 448, rows, V2_TUTORIAL_ROWS, NULL);
    CHECK(count == 4);
    CHECK(rows[0].mark == V2_TUTORIAL_MARK_UNKNOWN && rows[0].style == V2_TUTORIAL_HIDDEN);
    CHECK_STR(rows[0].text, "Not found yet.");
    CHECK(rows[1].mark == V2_TUTORIAL_MARK_DASH);
    CHECK(rows[2].mark == V2_TUTORIAL_MARK_UNKNOWN); /* the guard */
    CHECK(rows[3].mark == V2_TUTORIAL_MARK_NONE);
    CHECK_STR(rows[3].text, "[unknown mark]As it is.");
    facts.weapons[2] = true;
    facts.guard = true;
    count = v2_tutorial_layout(&t, V2_TUTORIAL_WEAPONS, &facts, 448, rows, V2_TUTORIAL_ROWS, NULL);
    CHECK(rows[0].mark == V2_TUTORIAL_MARK_WEAPON && rows[0].value == 2);
    CHECK_STR(rows[0].text, "Laser.");
    CHECK(rows[2].mark == V2_TUTORIAL_MARK_DASH && rows[2].style == V2_TUTORIAL_TEXT);

    /* Items: always shown, even before anything of the game is known. */
    count = v2_tutorial_layout(&t, V2_TUTORIAL_ITEMS, NULL, 448, rows, V2_TUTORIAL_ROWS, NULL);
    CHECK(count == 2);
    CHECK(rows[0].mark == V2_TUTORIAL_MARK_ITEM && rows[0].value == 4);
    CHECK(rows[0].style == V2_TUTORIAL_TEXT && rows[0].x == V2_TUTORIAL_MARK_WIDTH);
    CHECK_STR(rows[0].text, "Valia's.");
    CHECK(rows[1].mark == V2_TUTORIAL_MARK_NONE);
    CHECK_STR(rows[1].text, "[item 5]Out of range.");

    /* Wrapped to the width, never a row starting with French punctuation after a space. */
    facts.magics[3] = true;
    count = v2_tutorial_layout(&t, V2_TUTORIAL_MAGIC, &facts, 200, rows, V2_TUTORIAL_ROWS, NULL);
    CHECK(count >= 4);
    for (size_t i = 0; i < count; ++i) {
        fits = fits && V2_TUTORIAL_MARK_WIDTH + v2_tutorial_text_width(rows[i].text) <= 200;
        punctuation_first = punctuation_first || strchr(":;!", rows[i].text[0]) != NULL;
        fits = fits && rows[i].text[0] != ' ' && (i == 0 || rows[i].mark == V2_TUTORIAL_MARK_NONE);
    }
    CHECK(fits && !punctuation_first);
    CHECK(strncmp(rows[0].text, "Evade :", 7) == 0);
    v2_tutorial_free(&t);
    CHECK(!t.loaded);
}

static void test_menu_tutorial(void)
{
    static v2_facts facts;
    v2_settings s;
    v2_menu m;
    v2_game game;
    v2_tutorial t;
    uint8_t *cgrom = calloc(1, V2_CGROM_IMAGE_SIZE);
    uint32_t *pixels = calloc((size_t)V2_MENU_WIDTH * V2_MENU_HEIGHT, sizeof *pixels);

    CHECK(cgrom != NULL && pixels != NULL);
    CHECK(v2_tutorial_parse(&t, "t.txt", k_tutorial_text, sizeof k_tutorial_text - 1, NULL, NULL));
    v2_settings_default(&s);
    v2_menu_init(&m, &s, "1.0");
    v2_game_default(&game);
    v2_facts_clear(&facts);
    v2_menu_set_tutorial(&m, &t, &facts);

    /* Under "Resume", over a game only. */
    v2_menu_open(&m, true, &game);
    CHECK(menu_shows(&m, "Tutorial"));
    v2_menu_open(&m, true, NULL);
    CHECK(!menu_shows(&m, "Tutorial"));
    v2_menu_open(&m, false, NULL);
    CHECK(!menu_shows(&m, "Tutorial"));
    v2_menu_open(&m, true, &game);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Tutorial"));

    /* The contents, a topic chosen, read; the pages turned; back to the contents, the menu. */
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(tutorial_shows(&m, "Contents 1/7") && tutorial_shows(&m, "> The status bar"));
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(tutorial_shows(&m, "> items")); /* round to the last */
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(tutorial_shows(&m, "> gems"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(tutorial_shows(&m, "gems 3/7") && tutorial_shows(&m, "(r) Worth 1."));
    CHECK(!tutorial_shows(&m, "You have")); /* nothing known of the game yet */
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(tutorial_shows(&m, "The status bar 2/7") && tutorial_shows(&m, "[status bar]"));
    CHECK(tutorial_shows(&m, "[1] The weapon."));
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(tutorial_shows(&m, "Contents 1/7") && tutorial_shows(&m, "> The status bar"));
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(tutorial_shows(&m, "items 7/7") && tutorial_shows(&m, "[i] Valia's."));
    v2_menu_press(&m, V2_MENU_CONFIRM); /* on to the next page: the contents */
    CHECK(tutorial_shows(&m, "Contents 1/7") && tutorial_shows(&m, "> items"));
    v2_menu_press(&m, V2_MENU_RIGHT);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(tutorial_shows(&m, "gems 3/7"));
    v2_menu_press(&m, V2_MENU_DOWN); /* nothing to scroll */
    CHECK(m.tutorial_scroll == 0);
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(tutorial_shows(&m, "Contents 1/7") && tutorial_shows(&m, "> gems"));
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(menu_shows(&m, "PAUSE") && menu_shows(&m, "> Tutorial"));

    /* What is known of the game. */
    facts.known = true;
    facts.gems = 7;
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(tutorial_shows(&m, "You have 7 jewels"));

    /* Drawn: the panel, the page's title in yellow, a gem's colour without its picture. */
    if (cgrom != NULL && pixels != NULL) {
        memset(cgrom + V2_CGROM_HALF16 + 'g' * 16, 0xFF, 16);
        v2_menu_draw(&m, cgrom, pixels);
        CHECK(pixels[0] == 0xB0000000u);
        CHECK(count_color(pixels, 0xF0141C2Cu) > 100000);
        CHECK(count_color(pixels, 0xFFFFD866u) == 8u * 16u); /* the "g" of "gems" */
        CHECK(count_color(pixels, 0xFFE04040u) == 12u * 12u);
        /* The status bar's page: its numbers, its picture once taken. */
        v2_menu_press(&m, V2_MENU_LEFT);
        v2_menu_draw(&m, cgrom, pixels);
        CHECK(count_color(pixels, 0xFF000000u) > 448u * 80u); /* no bar seen yet: black */
        for (size_t i = 0; i < V2_FACTS_BAR_WIDTH * V2_FACTS_BAR_HEIGHT; ++i) {
            facts.bar_picture[i] = 0xFF336699u;
        }
        facts.bar = true;
        v2_menu_draw(&m, cgrom, pixels);
        CHECK(count_color(pixels, 0xFF336699u) > 448u * 70u);
        CHECK(count_color(pixels, 0xFF000000u) < 100u);
        /* A Latin-1 letter: drawn half-width once the fonts hold it, else a question mark. */
        press(&m, V2_MENU_BACK, 2);
        CHECK(menu_shows(&m, "PAUSE"));
        memset(cgrom + V2_CGROM_HALF16 + 0xE9 * 16, 0xFF, 16);
        v2_menu_set_message(&m, "\xC3\xA9");
        v2_menu_draw(&m, cgrom, pixels);
        CHECK(count_color(pixels, 0xFFFFC080u) == 0u);
        m.latin1 = true;
        v2_menu_draw(&m, cgrom, pixels);
        CHECK(count_color(pixels, 0xFFFFC080u) == 8u * 16u);
    }

    /* The tutorial taken away: back to the menu. */
    v2_menu_set_tutorial(&m, NULL, NULL);
    CHECK(menu_shows(&m, "PAUSE") && !menu_shows(&m, "Tutorial"));
    v2_tutorial_free(&t);
    free(cgrom);
    free(pixels);
}

static void test_savestate_files(void)
{
    static const char dir[] = "savestates_test";
    v2_savestate s;
    v2_savestate back;
    v2_savestate slots[V2_SAVESTATE_SLOTS];
    bool pictured[V2_SAVESTATE_SLOTS];
    char text[1024];
    char path[256];
    size_t length;
    const size_t thumbnail_size = (size_t)V2_THUMBNAIL_WIDTH * V2_THUMBNAIL_HEIGHT;
    uint32_t *thumbnails = calloc(V2_SAVESTATE_SLOTS * thumbnail_size, sizeof *thumbnails);
    uint32_t *picture = calloc(thumbnail_size, sizeof *picture);

    CHECK(thumbnails != NULL && picture != NULL);
    if (thumbnails == NULL || picture == NULL) {
        free(thumbnails);
        free(picture);
        return;
    }
    /* The names of a slot's files: 1 to 5 only. */
    CHECK(v2_savestate_path("g", 1, V2_SAVESTATE_STATE, path, sizeof path));
    CHECK(strstr(path, "savestate1.dat") != NULL && strncmp(path, "g", 1) == 0);
    CHECK(v2_savestate_path("g", 5, V2_SAVESTATE_PICTURE, path, sizeof path));
    CHECK(strstr(path, "savestate5.bmp") != NULL);
    CHECK(v2_savestate_path("g", 3, V2_SAVESTATE_INFO, path, sizeof path));
    CHECK(strstr(path, "savestate3.txt") != NULL);
    CHECK(!v2_savestate_path("g", 0, V2_SAVESTATE_STATE, path, sizeof path));
    CHECK(!v2_savestate_path("g", 6, V2_SAVESTATE_STATE, path, sizeof path));

    /* Its words, written and read back; what cannot be used is left as it was. */
    memset(&s, 0, sizeof s);
    s.made = 1764940000;
    s.stage = 13;
    s.play_seconds = 3725;
    strcpy(s.version, "0.44.0");
    s.format = 1;
    length = v2_savestate_format(&s, text, sizeof text);
    CHECK(length > 0 && length < sizeof text);
    CHECK(strstr(text, "stage = \"13\"") != NULL && strstr(text, "version = \"0.44.0\"") != NULL);
    memset(&back, 0, sizeof back);
    v2_savestate_parse(&back, text, length);
    CHECK(back.made == 1764940000 && back.stage == 13 && back.play_seconds == 3725);
    CHECK_STR(back.version, "0.44.0");
    CHECK(back.format == 1 && !back.used);
    {
        static const char bad[] = "stage = \"22\"\n"
                                  "made = \"-1\"\n"
                                  "format = \"x\"\n"
                                  "version = \"a version far too long to be kept as it is\"\n";

        memset(&back, 0, sizeof back);
        v2_savestate_parse(&back, bad, sizeof bad - 1);
        CHECK(back.stage == 0 && back.made == 0 && back.format == 0 && back.version[0] == '\0');
    }

    /* The slots of a directory: used when their state is there, their words and pictures read. */
    for (unsigned slot = 1; slot <= V2_SAVESTATE_SLOTS; ++slot) {
        v2_savestate_delete(dir, slot); /* leftovers of an interrupted run */
    }
    CHECK(v2_fs_make_dirs(dir));
    CHECK(v2_savestates_count(dir) == 0);
    v2_savestate_path(dir, 2, V2_SAVESTATE_STATE, path, sizeof path);
    CHECK(v2_fs_write_file(path, "state", 5));
    CHECK(v2_savestate_write_info(dir, 2, &s));
    for (size_t i = 0; i < thumbnail_size; ++i) {
        picture[i] = 0x00336699u;
    }
    v2_savestate_path(dir, 2, V2_SAVESTATE_PICTURE, path, sizeof path);
    CHECK(v2_thumbnail_write_file(path, picture));
    v2_savestate_path(dir, 4, V2_SAVESTATE_STATE, path, sizeof path);
    CHECK(v2_fs_write_file(path, "state", 5)); /* a state alone: its words are the defaults */
    v2_savestate_path(dir, 5, V2_SAVESTATE_INFO, path, sizeof path);
    CHECK(v2_fs_write_file(path, "stage = \"3\"\n", 12)); /* words without a state: empty */
    CHECK(v2_savestates_count(dir) == 2);
    v2_savestates_read(dir, slots, thumbnails, pictured);
    CHECK(!slots[0].used && slots[1].used && !slots[2].used && slots[3].used && !slots[4].used);
    CHECK(slots[1].stage == 13 && slots[1].play_seconds == 3725 && slots[1].format == 1);
    CHECK_STR(slots[1].version, "0.44.0");
    CHECK(slots[3].stage == 0 && slots[3].format == 0 && slots[3].made == 0);
    CHECK(pictured[1] && !pictured[0] && !pictured[3]);
    CHECK(thumbnails[thumbnail_size + 77] == 0x00336699u);
    v2_savestates_read(dir, slots, NULL, NULL); /* without the pictures */
    CHECK(slots[1].used && slots[1].stage == 13);

    /* Deleted: every file of the slot; an empty slot deletes nothing and fails nothing. */
    CHECK(v2_savestate_delete(dir, 2));
    CHECK(v2_savestates_count(dir) == 1);
    v2_savestate_path(dir, 2, V2_SAVESTATE_PICTURE, path, sizeof path);
    CHECK(!v2_fs_is_file(path));
    v2_savestate_path(dir, 2, V2_SAVESTATE_INFO, path, sizeof path);
    CHECK(!v2_fs_is_file(path));
    CHECK(v2_savestate_delete(dir, 1));
    CHECK(!v2_savestate_delete(dir, 7));
    CHECK(v2_savestate_delete(dir, 4) && v2_savestate_delete(dir, 5));
    CHECK(v2_savestates_count(dir) == 0);
    CHECK(v2_fs_remove_dir(dir));
    free(thumbnails);
    free(picture);
}

/* A game's five slots for the menu: 2 and 4 used (4 made last), 5 of another format. */
static v2_menu_slot g_slots[V2_SAVESTATE_SLOTS];

static void make_slots(void)
{
    memset(g_slots, 0, sizeof g_slots);
    g_slots[1].savestate.used = true;
    g_slots[1].savestate.made = 1000;
    g_slots[1].savestate.stage = 4;
    g_slots[1].savestate.play_seconds = 600;
    strcpy(g_slots[1].savestate.version, "0.44.0");
    g_slots[1].usable = true;
    g_slots[1].thumbnail = g_thumbnail;
    g_slots[3].savestate.used = true;
    g_slots[3].savestate.made = 3000;
    g_slots[3].savestate.stage = 16;
    g_slots[3].usable = true;
    g_slots[4].savestate.used = true;
    g_slots[4].savestate.made = 2000;
    g_slots[4].savestate.stage = 7;
    strcpy(g_slots[4].savestate.version, "9.0.0");
    g_slots[4].usable = false;
}

static void test_menu_savestates(void)
{
    v2_settings s;
    v2_menu m;
    v2_game game;
    uint8_t *cgrom = calloc(1, V2_CGROM_IMAGE_SIZE);
    uint32_t *pixels = calloc((size_t)V2_MENU_WIDTH * V2_MENU_HEIGHT, sizeof *pixels);

    v2_settings_default(&s);
    v2_menu_init(&m, &s, "1.0");
    v2_game_default(&game);
    make_slots();

    /* Over a game with them only, given its slots: under "Resume" (no tutorial here). */
    v2_menu_set_slots(&m, g_slots);
    v2_menu_open(&m, true, &game);
    CHECK(!v2_menu_has_slots(&m) && !menu_shows(&m, "Savestates"));
    CHECK(v2_menu_press(&m, V2_MENU_SAVE_MODE) == V2_MENU_EVENT_NONE); /* nothing */
    CHECK(menu_shows(&m, "PAUSE"));
    game.savestates = true;
    v2_menu_open(&m, true, &game);
    CHECK(v2_menu_has_slots(&m));
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(menu_shows(&m, "> Savestates"));
    v2_menu_open(&m, false, NULL);
    CHECK(!v2_menu_has_slots(&m) && !menu_shows(&m, "Savestates"));
    v2_menu_set_slots(&m, NULL);
    v2_menu_open(&m, true, &game);
    CHECK(!menu_shows(&m, "Savestates"));
    v2_menu_set_slots(&m, g_slots);

    /* Its page: Save, Load, Back; back to "Savestates". */
    v2_menu_open(&m, true, &game);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "SAVESTATES") && menu_shows(&m, "> Save") && menu_shows(&m, "  Load"));
    press(&m, V2_MENU_DOWN, 2);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE); /* Back */
    CHECK(menu_shows(&m, "PAUSE") && menu_shows(&m, "> Savestates"));

    /* To save: the first empty slot; an empty one saved at once. */
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(menu_shows(&m, "SAVESTATES: SAVE") && m.slots_save && !m.slots_quick);
    CHECK(m.slot == 0 && menu_shows(&m, ">  1  EMPTY"));
    CHECK(menu_shows(&m, "Savestate 1: empty"));
    CHECK(menu_shows(&m, " * 4  ACT 6  SCENE 1")); /* the one made last */
    CHECK(menu_shows(&m, "5  ACT 3  SCENE 1") && !menu_shows(&m, "cannot be loaded"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_SAVE_STATE && m.slot == 0);
    /* Through the grid: 1 to 3 above, 4 and 5 below. */
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(m.slot == 1 && menu_shows(&m, "Savestate 2 - act 2, scene 1 - played 10 min"));
    CHECK(menu_shows(&m, "by 0.44.0"));
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(m.slot == 3);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(m.slot == 4);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(m.slot == 4);
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(m.slot == 2);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(m.slot == 4);
    v2_menu_press(&m, V2_MENU_LEFT);
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(m.slot == 0);
    /* A used one replaced after a question, "No" first. */
    press(&m, V2_MENU_RIGHT, 1);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "REPLACE SAVESTATE 2") && menu_shows(&m, "> No"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "SAVESTATES: SAVE") && m.slot == 1);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_SAVE_STATE && m.slot == 1);
    CHECK(menu_shows(&m, "SAVESTATES: SAVE"));
    /* Deleted after a question; an empty one asks nothing. */
    CHECK(v2_menu_press(&m, V2_MENU_DELETE) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "DELETE SAVESTATE 2") && menu_shows(&m, "> No"));
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(menu_shows(&m, "SAVESTATES: SAVE"));
    v2_menu_press(&m, V2_MENU_DELETE);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_DELETE_STATE && m.slot == 1);
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(v2_menu_press(&m, V2_MENU_DELETE) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "SAVESTATES: SAVE"));

    /* To load: the one made last that can be; no question; the others say why not. */
    CHECK(v2_menu_press(&m, V2_MENU_LOAD_MODE) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "SAVESTATES: LOAD") && !m.slots_save && m.slot == 3);
    CHECK(menu_shows(&m, "5  ACT 3  SCENE 1 (cannot be loaded)"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_LOAD_STATE && m.slot == 3);
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(menu_shows(&m, "Made by 9.0.0: this version cannot load it"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "Made by another version: it cannot be loaded"));
    press(&m, V2_MENU_UP, 1);
    CHECK(m.slot == 2);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "This slot is empty"));
    /* Back: to the page of the savestates, on "Load"; then to the menu. */
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(menu_shows(&m, "SAVESTATES") && menu_shows(&m, "> Load"));
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(menu_shows(&m, "PAUSE") && menu_shows(&m, "> Savestates"));

    /* Their own keys: the grid at once, from the menu or the game; back returns to the game. */
    v2_menu_open(&m, true, &game);
    v2_menu_show_slots(&m, true, true);
    CHECK(menu_shows(&m, "SAVESTATES: SAVE") && m.slots_quick && m.slot == 0);
    v2_menu_press(&m, V2_MENU_LOAD_MODE);
    CHECK(menu_shows(&m, "SAVESTATES: LOAD") && m.slots_quick && m.slot == 3);
    CHECK(v2_menu_press(&m, V2_MENU_BACK) == V2_MENU_EVENT_RESUME);
    v2_menu_open(&m, true, &game);
    press(&m, V2_MENU_DOWN, 2);
    v2_menu_press(&m, V2_MENU_SAVE_MODE); /* from the menu: back to it */
    CHECK(menu_shows(&m, "SAVESTATES: SAVE") && !m.slots_quick);
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(menu_shows(&m, "SAVESTATES") && menu_shows(&m, "> Save"));
    /* All the slots used: to save, the one made first. */
    g_slots[0].savestate.used = g_slots[2].savestate.used = true;
    g_slots[0].savestate.made = 1500;
    g_slots[2].savestate.made = 2500;
    v2_menu_show_slots(&m, true, true);
    CHECK(m.slot == 1);
    /* The slots taken away (the game left): back to the menu. */
    v2_menu_set_slots(&m, NULL);
    CHECK(menu_shows(&m, "PAUSE") && !menu_shows(&m, "Savestates"));
    make_slots();

    /* The games to continue say how many savestates they have. */
    make_games(2);
    g_games[0].game.savestates = true;
    g_games[0].savestates = 2;
    v2_menu_set_games(&m, g_games, 2);
    v2_menu_open(&m, false, NULL);
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(menu_shows(&m, "CONTINUE") && menu_shows(&m, " - 2 savestates"));
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(menu_shows(&m, "Played ") && !menu_shows(&m, "savestate"));
    g_games[0].game.play_seconds = 10;
    g_games[0].game.left = 1764940000;
    g_games[0].savestates = 1;
    v2_menu_press(&m, V2_MENU_LEFT);
    CHECK(menu_shows(&m, "Played less than a minute - left ") &&
          menu_shows(&m, " - 1 savestate"));

    /* Drawn: the grid of five cells, the one made last tagged, the one chosen framed. */
    if (cgrom != NULL && pixels != NULL) {
        v2_menu_set_games(&m, NULL, 0);
        v2_menu_open(&m, true, &game);
        v2_menu_set_slots(&m, g_slots);
        v2_menu_show_slots(&m, false, true);
        memset(g_thumbnail, 0x40, sizeof g_thumbnail); /* 0x40404040: its colour 0x404040 */
        v2_menu_draw(&m, cgrom, pixels);
        CHECK(count_color(pixels, 0xFF404040u) == 144u * 108u); /* slot 2's picture */
        v2_menu_show_slots(&m, false, true);
        v2_menu_press(&m, V2_MENU_RIGHT); /* slot 5: of another format, darkened */
        v2_menu_draw(&m, cgrom, pixels);
        CHECK(count_color(pixels, 0xFFFFD866u) > 0u);
    }
    free(cgrom);
    free(pixels);
}

/* Names of a few keys, as the host would give them; none for the others. */
static void fake_key_name(unsigned scancode, char *out, size_t capacity)
{
    const char *name = "";

    switch (scancode) {
    case SDL_SCANCODE_UP:
        name = "Up";
        break;
    case SDL_SCANCODE_KP_8:
        name = "Keypad 8";
        break;
    case SDL_SCANCODE_SPACE:
        name = "Space";
        break;
    case SDL_SCANCODE_TAB:
        name = "Tab";
        break;
    case SDL_SCANCODE_ESCAPE:
        name = "Escape";
        break;
    case SDL_SCANCODE_RETURN:
        name = "Enter";
        break;
    default:
        break;
    }
    snprintf(out, capacity, "%s", name);
}

static const char *fake_key_use(unsigned scancode)
{
    return scancode == SDL_SCANCODE_TAB ? "no longer runs the game fast" : NULL;
}

static void test_menu_controls(void)
{
    v2_settings s;
    v2_menu m;
    v2_game game;
    v2_menu_place place;
    uint8_t *cgrom = calloc(1, V2_CGROM_IMAGE_SIZE);
    uint32_t *pixels = calloc((size_t)V2_MENU_WIDTH * V2_MENU_HEIGHT, sizeof *pixels);

    v2_settings_default(&s);
    v2_menu_init(&m, &s, "1.0");
    v2_menu_set_key_names(&m, fake_key_name, fake_key_use);
    v2_menu_set_artwork(&m, 907, 1068);
    v2_game_default(&game);

    /* From the start menu's settings: "Controls" under the display. */
    v2_menu_open(&m, false, NULL);
    press(&m, V2_MENU_DOWN, 2);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    press(&m, V2_MENU_DOWN, 2);
    CHECK(menu_shows(&m, "> Controls"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "CONTROLS") && menu_shows(&m, "KEYBOARD") && menu_shows(&m, "GAMEPAD"));
    CHECK(menu_shows(&m, "> Jump      [Up]           Keypad 8      A      LT"));
    CHECK(menu_shows(&m, "  Attack     Space         Key 27        B      RT"));
    CHECK(menu_shows(&m, "  Down       Key 81        Key 90        -      -"));
    CHECK(menu_shows(&m, "Reset to defaults") && menu_shows(&m, "Enter / A: change"));
    CHECK(!v2_menu_artwork_place(&m, &place));
    /* Through the cells: four columns, the lines round. */
    press(&m, V2_MENU_RIGHT, 5);
    CHECK(m.controls_column == 3 &&
          menu_shows(&m, "> Jump       Up            Keypad 8      A     [LT]"));
    press(&m, V2_MENU_LEFT, 5);
    CHECK(m.controls_column == 0);
    v2_menu_press(&m, V2_MENU_UP);
    CHECK(menu_shows(&m, "> Back") && menu_shows(&m, "Enter / A: choose"));
    v2_menu_press(&m, V2_MENU_DOWN);

    /* A key given: Space, taken from the attack. */
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(v2_menu_waiting(&m) == V2_MENU_WAIT_KEY && menu_shows(&m, "[...]"));
    CHECK(menu_shows(&m, "Esc: keep the key it has"));
    CHECK(v2_menu_take_key(&m, SDL_SCANCODE_SPACE) == V2_MENU_EVENT_CONTROLS);
    CHECK(v2_menu_waiting(&m) == V2_MENU_WAIT_NONE);
    CHECK(s.controls.keys[V2_ACTION_JUMP][0] == SDL_SCANCODE_SPACE);
    CHECK(s.controls.keys[V2_ACTION_ATTACK][0] == 0);
    CHECK(menu_shows(&m, "Space: taken from Attack"));
    /* The same key again: nothing; a key the program keeps: refused. */
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_take_key(&m, SDL_SCANCODE_SPACE) == V2_MENU_EVENT_NONE);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_take_key(&m, SDL_SCANCODE_ESCAPE) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "Escape cannot be given to Yuko"));
    /* A key of the program's: it loses its use. */
    v2_menu_press(&m, V2_MENU_RIGHT);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_take_key(&m, SDL_SCANCODE_TAB) == V2_MENU_EVENT_CONTROLS);
    CHECK(menu_shows(&m, "Tab no longer runs the game fast"));
    /* Given up: by the host, or by a key of the menu. */
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_stop_waiting(&m);
    CHECK(v2_menu_waiting(&m) == V2_MENU_WAIT_NONE &&
          s.controls.keys[V2_ACTION_JUMP][1] == SDL_SCANCODE_TAB);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_press(&m, V2_MENU_DOWN) == V2_MENU_EVENT_NONE && m.cursor == 0);
    CHECK(v2_menu_waiting(&m) == V2_MENU_WAIT_NONE);
    /* A button awaited takes no key. */
    press(&m, V2_MENU_RIGHT, 1);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_waiting(&m) == V2_MENU_WAIT_BUTTON && menu_shows(&m, "Back: keep the button"));
    CHECK(v2_menu_take_key(&m, SDL_SCANCODE_K) == V2_MENU_EVENT_NONE);
    CHECK(v2_menu_waiting(&m) == V2_MENU_WAIT_NONE);
    /* Buttons: the D-pad refused; LB taken from the savestates. */
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_take_button(&m, V2_PAD_NONE) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "The D-pad and the left stick always move Yuko"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_take_button(&m, V2_PAD_LB) == V2_MENU_EVENT_CONTROLS);
    CHECK(s.controls.buttons[V2_ACTION_JUMP][0] == V2_PAD_LB);
    CHECK(menu_shows(&m, "LB no longer opens the savestates"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_take_button(&m, V2_PAD_X) == V2_MENU_EVENT_CONTROLS);
    CHECK(menu_shows(&m, "X: taken from Magic") &&
          s.controls.buttons[V2_ACTION_MAGIC][0] == V2_PAD_NONE);

    /* Emptied cells: the keyboard tells when an action has no key left. */
    press(&m, V2_MENU_LEFT, 3);
    CHECK(v2_menu_press(&m, V2_MENU_DELETE) == V2_MENU_EVENT_CONTROLS);
    CHECK(!menu_shows(&m, "no key left"));
    v2_menu_press(&m, V2_MENU_RIGHT);
    CHECK(v2_menu_press(&m, V2_MENU_DELETE) == V2_MENU_EVENT_CONTROLS);
    CHECK(menu_shows(&m, "Jump: no key left on the keyboard"));
    CHECK(v2_menu_press(&m, V2_MENU_DELETE) == V2_MENU_EVENT_NONE); /* already empty */
    /* Magic's last button: told; a direction's: the D-pad moves Yuko anyway. */
    press(&m, V2_MENU_DOWN, 5);
    press(&m, V2_MENU_RIGHT, 2);
    CHECK(menu_shows(&m, "> Magic"));
    CHECK(v2_menu_press(&m, V2_MENU_DELETE) == V2_MENU_EVENT_CONTROLS);
    CHECK(menu_shows(&m, "Magic: no button left on the gamepad"));

    /* Drawn: the panel, the cell chosen framed, nothing of the artwork. */
    if (cgrom != NULL && pixels != NULL) {
        memset(cgrom + V2_CGROM_HALF16 + 'S' * 16, 0xFF, 16);
        v2_menu_draw(&m, cgrom, pixels);
        CHECK(pixels[0] == 0xFF000000u);
        CHECK(count_color(pixels, 0xF0141C2Cu) > 100000u);  /* the panel */
        CHECK(count_color(pixels, 0xFF2C4A86u) > 1000u);    /* the bar of the line chosen */
        CHECK(count_color(pixels, 0xFFFFD866u) > 2u * 56u); /* the cell's frame, the title */
        v2_menu_press(&m, V2_MENU_CONFIRM);
        v2_menu_draw(&m, cgrom, pixels); /* waiting */
        v2_menu_stop_waiting(&m);
    }

    /* Reset to defaults, after a question ("No" first). */
    press(&m, V2_MENU_DOWN, 2);
    CHECK(menu_shows(&m, "> Reset to defaults"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(menu_shows(&m, "RESET THE CONTROLS") && menu_shows(&m, "> No"));
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "> Reset to defaults"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_press(&m, V2_MENU_DOWN);
    CHECK(v2_menu_press(&m, V2_MENU_CONFIRM) == V2_MENU_EVENT_CONTROLS);
    CHECK(menu_shows(&m, "CONTROLS") && menu_shows(&m, "> Reset to defaults"));
    CHECK(menu_shows(&m, "The default keys and buttons are back"));
    {
        v2_bindings defaults;

        v2_bindings_default(&defaults);
        CHECK(v2_bindings_equal(&s.controls, &defaults));
    }
    /* Back: to "Controls" in the settings, then to "Settings". */
    CHECK(v2_menu_press(&m, V2_MENU_BACK) == V2_MENU_EVENT_NONE);
    CHECK(menu_shows(&m, "SETTINGS") && menu_shows(&m, "> Controls"));
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(m.cursor == 3 && menu_shows(&m, "> Settings"));

    /* Over a game: the same page, under the display; the menu opened again waits for nothing. */
    v2_menu_open(&m, true, &game);
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    press(&m, V2_MENU_DOWN, 3);
    CHECK(menu_shows(&m, "> Controls"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(menu_shows(&m, "CONTROLS"));
    v2_menu_press(&m, V2_MENU_CONFIRM);
    CHECK(v2_menu_waiting(&m) == V2_MENU_WAIT_KEY);
    v2_menu_open(&m, true, &game);
    CHECK(v2_menu_waiting(&m) == V2_MENU_WAIT_NONE && menu_shows(&m, "PAUSE"));
    v2_menu_press(&m, V2_MENU_DOWN);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    press(&m, V2_MENU_DOWN, 3);
    v2_menu_press(&m, V2_MENU_CONFIRM);
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(menu_shows(&m, "SETTINGS") && menu_shows(&m, "> Controls"));
    v2_menu_press(&m, V2_MENU_BACK);
    CHECK(menu_shows(&m, "PAUSE") && menu_shows(&m, "> Settings"));

    /* The savestates' keys an action takes are not shown on their grid. */
    make_slots();
    game.savestates = true;
    v2_menu_set_slots(&m, g_slots);
    v2_menu_open(&m, true, &game);
    v2_menu_show_slots(&m, true, true);
    CHECK(menu_shows(&m, "L / LB: load"));
    v2_menu_set_shortcuts(&m, "L", "");
    CHECK(menu_shows(&m, "L: load") && !menu_shows(&m, "LB"));
    v2_menu_press(&m, V2_MENU_LOAD_MODE);
    CHECK(menu_shows(&m, "SAVESTATES: LOAD") && !menu_shows(&m, ": save"));
    v2_menu_set_slots(&m, NULL);
    free(cgrom);
    free(pixels);
}

void test_app(void)
{
    test_settings();
    test_game_file();
    test_games_kept();
    test_savestate_files();
    test_menu_start();
    test_menu_continue();
    test_menu_over_game();
    test_menu_picture();
    test_menu_artwork();
    test_artwork_scale();
    test_tutorial_layout();
    test_menu_tutorial();
    test_menu_savestates();
    test_blank();
    test_controls_by_phase();
    test_controls_held_back();
    test_controls_as_before();
    test_bindings();
    test_menu_controls();
}
