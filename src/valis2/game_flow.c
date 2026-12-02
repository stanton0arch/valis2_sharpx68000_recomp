/*
 * The game's flow in VAL1 (game.h): the program's main loop, its start, the
 * sequence of the scenes, the save, the windows between the acts, the sound
 * effects loaded.
 *
 * The main loop ($080000) runs for the whole game: no comparison can follow
 * it (it is skipped, over its budget); it runs only in place of the
 * translated code (native/rewrite.h).
 *
 * The window of a new game, the save window, the end of an act and what
 * follows it note their phase (phase.h).
 */
#include "valis2/game.h"

#include "lang/scripts.h"
#include "lang/texts.h"
#include "valis2/act.h"
#include "valis2/language.h"
#include "valis2/phase.h"

enum {
    V_SCENE_SHOWN = 0x097B1C, /* word: the scene whose scenery is in memory */
    V_SCENE_ENDS = 0x098EDA,  /* word: set: a script ended the scene */
    V_ACT_ENDED = 0x097DB2,
    REPLAYED_SCENES = 0x097AEE, /* words by scene: set: replayed after a death */
    SCENES_AFTER = 0x097B8E,    /* words by scene: what follows it (V_SCENE_AFTER) */
    SCENE_DISKS = 0x097BD6,     /* by V_SCENE_AFTER: the disks of drives A and B (words) */
    EQUIPPED_SCENES = 0x097BF4, /* words by scene: set: Yuko's state is set at its start */
    GRAVITY_SCENES = 0x097C1E,  /* 2 words by scene: set, then the gravity kind */
    V_GRAVITY_KIND = 0x09A0E0,
    V_SUIT_SHOWN = 0x09A0E4,
    V_SUIT = 0x09763A,
    V_SUIT_LEVEL = 0x09763C,
    V_R21_KEPT = 0x097BD4,
    V_SCRIPT_RUN =
        0x09B79E, /* word: set: VAL1 runs a script (its runner does not end the program) */
    V_STATUS_MODE = 0x09B740,
    V_EFFECTS_SIZE = 0x0C9A5A,  /* long: the size of the file of the sound effects */
    V_EFFECTS_TABLE = 0x0FFFD0, /* long: the table of the effects, for the music mode */
    V_SAVE_SIGNATURE = READ_AREA,
    V_KYSMP = 0x0981E4, /* words: the developer's recording of the keys */
    V_KYSMP_2 = 0x0981E6,
    V_KYSMP_AT = 0x0981E8,
    TEXT_PALETTE_0 = 0xE82200,
    CRTC_R21 = 0xE8002A,
    VC_R2 = 0xE82600,
    BG_CONTROL = 0xEB0808,
    DATA_CHECK = 0x091F92, /* $DD bytes kept XORed with $FD */
    DATA_CHECK_SIZE = 0xDD
};

/* Routines of VAL1 called (rewritten elsewhere, or not yet). */
enum {
    DEVELOPER_KEYS = 0x0818BC,
    SHIFT_HELD = 0x0818D0,
    TEXT_PALETTE_INIT = 0x08DA40,
    CURSOR_OFF = 0x08C2A8,
    LAYER_PRIORITY = 0x081B40,
    PALETTE_CLEARED_BG_OFF = 0x08185C,
    PALETTE_CLEARED_FADED = 0x081848,
    SPRITES_AND_OBJECTS_HIDDEN = 0x080342,
    DELAY = 0x08032E,
    SHOW_MESSAGE = 0x085B92,
    V_MESSAGE = 0x099056,
    MUSIC_FADE = 0x08C0CA,
    PALETTES_FADE = 0x088D04,
    STATUS_PREPARE = 0x088C0A,
    STATUS_AFTER_1 = 0x088C72,
    STATUS_AFTER_2 = 0x088C54,
    YUKO_STATE_SET = 0x084968, /* the health and armour of the suit */
    WEAPON_SHOWN = 0x085C20,
    WINDOW_OPEN_ARGS = 0x08FA24, /* 4 words: x, y, width, height */
    V_WINDOW = 0x09035C,
    TEXT_FROM = 0x08DAC6,
    TEXT_WINDOW = 0x08CFD0,
    TEXT_X = 0x08DADA,
    TEXT_Y = 0x08DADC,
    TEXT_COLOUR = 0x08DAE2,
    PAUSE_ON = 0x08D838,
    NO_SCROLL = 0x08D1A6,
    MENU_SELECT = 0x08CCCE, /* a choice in a window (equipment.c) */
    MENU_X = 0x08CF12,
    MENU_Y = 0x08CF18,
    MENU_CHOICE = 0x08CF08,
    KYSMP_READ = 0x082ABE, /* reads C:\KYSMP.DAT (DOS calls, act_frame.c) */
    FILE_NAME_PLAY = 0x097BB8,
    FILE_NAME_EFFECTS = 0x097BC6,
    FS_FOUND = 0x08C838, /* word: $FFFF when the file was not found */
    FS_SIZE = 0x08C83C,
    FS_NAME = 0x08CA38,
    FS_TO = 0x08CC78,
    HANG = 0x080168, /* nop; bra: the program stops there */
    MODE_8_CLEARED = 0x08C26C,
    DRIVE_A = 0x08C1D6, /* a drive's directory and FAT read (file_system.c) */
    DRIVE_B = 0x08C210,
    NAMES_LOAD = 0x090D70, /* HNAME.TXT (file_loading.c) */
    STAGE_MUSIC = 0x080DA4,
    STAGE_MESSAGE = 0x081792,
    ACT_SETUP = 0x080DE4,
    ACT_LOOP = 0x080ED2, /* the act's frame loop, up to the scene's end (act_frame.c) */
    DEATH_SEQUENCE = 0x0801DE,
    V_YUKO_DEAD = 0x098F70,
    WATCH_KEY_TESTS = 0x0801A2, /* watched by the system: its start options (hle_watch.h) */
    WATCH_KEYS_READ = 0x0801AE
};

static uint16_t rd16(v2r_ctx *r, uint32_t address)
{
    return v2r_rd16(r, address);
}

static uint32_t rd32(v2r_ctx *r, uint32_t address)
{
    return v2r_rd32(r, address);
}

static void wr16(v2r_ctx *r, uint32_t address, uint16_t value)
{
    v2r_wr16(r, address, value);
}

static void wr32(v2r_ctx *r, uint32_t address, uint32_t value)
{
    v2r_wr32(r, address, value);
}

static void super_enter(v2r_ctx *r)
{
    v2r_call(r, SUPER_ENTER);
}

static void super_leave(v2r_ctx *r)
{
    v2r_call(r, SUPER_LEAVE);
}

/* The word of a table of the scenes (from 1), D0 left with the offset (scene - 1) << shift. */
static uint16_t of_scene(v2r_ctx *r, uint32_t table, unsigned shift)
{
    const uint16_t offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) << shift);

    v2r_set_d16(r, 0, offset);
    return rd16(r, game_indexed(table, offset));
}

/* ---------------------------------------------------------------------------------------------
 * The layers off and on around what the start loads (the text and sprites: VC R2 bit 5)
 */

void game_supervisor_layers_off(v2r_ctx *r)
{
    super_enter(r);
    v2r_wr16(r, VC_R2, (uint16_t)(v2r_rd16(r, VC_R2) & 0xFFDFu));
}

void game_supervisor_layers_on(v2r_ctx *r)
{
    v2r_wr16(r, VC_R2, (uint16_t)(v2r_rd16(r, VC_R2) | 0x20u));
    super_leave(r);
}

/* ---------------------------------------------------------------------------------------------
 * The sound effects: their file read, a table of pointers to them built
 */

/*
 * The table of the effects: $200 bytes (128 pointers) before A1, where the
 * file of V_EFFECTS_SIZE bytes lies; each effect is a word (its size), two
 * bytes, then its data. The pointers left over are cleared.
 */
static void effects_table(v2r_ctx *r)
{
    const uint32_t file = v2r_a(r, 1);
    const uint32_t end = file + rd32(r, V_EFFECTS_SIZE);
    uint32_t at = file - 0x200u;
    uint32_t effect = file;
    uint32_t d0 = file;

    while (at != file) {
        uint32_t next;

        v2r_set_a(r, 3, effect);
        wr32(r, at, effect);
        at += 4;
        next = (uint32_t)v2r_rd8(r, effect) << 8 | v2r_rd8(r, effect + 1u);
        d0 = next + effect + 4u;
        effect = d0;
        if (!(d0 < end)) {
            while (at != file) {
                wr32(r, at, 0);
                at += 4;
            }
            break;
        }
    }
    v2r_set_d(r, 0, d0);
    v2r_set_a(r, 0, at);
    v2r_set_a(r, 2, end);
}

/* A file of the start found (from drive A, read again until it is), read to A1; D0 its size. */
static void start_file(v2r_ctx *r, uint32_t name)
{
    const uint32_t to = v2r_a(r, 1);

    do {
        fs_drive_a(r);
        wr32(r, FS_NAME, name);
        fs_open(r);
    } while (rd16(r, FS_FOUND) == 0xFFFF);
    v2r_set_a(r, 1, to);
    wr32(r, FS_TO, to);
    fs_read_file(r);
    v2r_set_d(r, 0, rd32(r, FS_SIZE));
}

static void start_file_play(v2r_ctx *r)
{
    start_file(r, FILE_NAME_PLAY);
}

static void start_file_effects(v2r_ctx *r)
{
    start_file(r, FILE_NAME_EFFECTS);
}

/* The effects read into the sound driver's buffer (TRAP #0, function -4), their table before them.
 */
static void effects_to_driver(v2r_ctx *r)
{
    uint32_t buffer;

    v2r_set_d(r, 0, 0xFFFFFFFCu);
    v2r_trap(r, 0);
    buffer = v2r_d(r, 0);
    v2r_set_a(r, 1, buffer + 0x200u);
    start_file_play(r);
    wr32(r, V_EFFECTS_SIZE, v2r_d(r, 0));
    v2r_set_a(r, 1, buffer + 0x200u);
    effects_table(r);
    v2r_set_a(r, 1, buffer);
    v2r_set_d(r, 0, 0xFFFFFFFCu);
    v2r_trap(r, 0);
}

/*
 * The effects of the music mode: their archive read into text VRAM plane 3,
 * the entries marked 1 of its directory ($14 bytes each, 48 from $20) copied
 * one after the other (size word, two bytes, data) to READ_AREA + $200, the
 * table built before them, the archive cleared; the table's place left for
 * the music mode.
 */
static void effects_for_music_mode(v2r_ctx *r)
{
    const uint32_t archive = 0xE60000;
    const uint32_t start = READ_AREA + 0x200u;
    uint32_t entry = archive + 0x20u;
    uint32_t out = start;
    uint32_t d0;
    uint32_t d1;

    v2r_set_a(r, 1, archive);
    start_file_effects(r);
    d0 = v2r_d(r, 0);
    d1 = v2r_d(r, 1);
    for (int n = 0x2F; n >= 0; --n) {
        uint32_t from;
        uint16_t count;

        if (v2r_rd8(r, entry) != 1) {
            entry += 0x14u;
            continue;
        }
        v2r_wr8(r, out + 2u, v2r_rd8(r, entry + 2u));
        v2r_wr8(r, out + 3u, v2r_rd8(r, entry + 3u));
        d0 = (uint32_t)v2r_rd8(r, entry + 4u) << 24 | (uint32_t)v2r_rd8(r, entry + 5u) << 16 |
             (uint32_t)v2r_rd8(r, entry + 6u) << 8 | v2r_rd8(r, entry + 7u);
        count = (uint16_t)(v2r_rd8(r, entry + 10u) << 8 | v2r_rd8(r, entry + 11u));
        v2r_wr8(r, out, v2r_rd8(r, entry + 10u));
        v2r_wr8(r, out + 1u, v2r_rd8(r, entry + 11u));
        d1 = (d1 & 0xFFFF0000u) | count;
        out += 4u;
        entry += 0x14u;
        from = archive + d0;
        /* SUBQ.W then BMI: count bytes up to $8000, none above. */
        for (;;) {
            d1 = (d1 & 0xFFFF0000u) | (uint16_t)(d1 - 1u);
            if ((int16_t)d1 < 0) {
                break;
            }
            v2r_wr8(r, out++, v2r_rd8(r, from++));
        }
        v2r_set_a(r, 3, from);
    }
    v2r_set_d(r, 0, d0);
    v2r_set_d(r, 1, d1);
    v2r_set_a(r, 0, entry);
    v2r_set_a(r, 2, out);
    wr32(r, V_EFFECTS_SIZE, out - start);
    v2r_set_a(r, 1, start);
    effects_table(r);
    for (uint32_t i = 0; i < 0x8000u; ++i) {
        wr32(r, archive + 4u * i, 0);
    }
    v2r_set_a(r, 0, archive + 0x20000u);
    v2r_set_d(r, 7, 0xFFFF); /* MOVEQ #$2F, then two DBRA loops */
    wr32(r, V_EFFECTS_TABLE, READ_AREA);
}

/* ---------------------------------------------------------------------------------------------
 * A check of the program's data: $DD bytes XORed with $FD, twice (they come back as they were)
 */

static void data_xor(v2r_ctx *r)
{
    for (uint32_t i = 0; i < DATA_CHECK_SIZE; ++i) {
        v2r_wr8(r, DATA_CHECK + i, (uint8_t)(v2r_rd8(r, DATA_CHECK + i) ^ 0xFDu));
    }
}

static void data_check(v2r_ctx *r)
{
    data_xor(r);
    data_xor(r);
    v2r_set_d(r, 0, 0);
    v2r_set_flags(r, (v2r_sr(r) & V2R_X) | V2R_Z);
}

/* Nothing (a routine left empty). */
static void nothing(v2r_ctx *r)
{
    (void)r;
}

/* ---------------------------------------------------------------------------------------------
 * The start
 */

/* Drives A and B checked for disks 4 and 2 (the disks of the start). */
static void check_disk(v2r_ctx *r, uint16_t disk, uint16_t drive)
{
    const uint32_t d0 = v2r_d(r, 0);
    const uint32_t a0 = v2r_a(r, 0);

    wr16(r, 0x091184, disk);
    wr16(r, 0x091186, drive);
    fs_check_disk(r);
    v2r_set_d(r, 0, d0);
    v2r_set_a(r, 0, a0);
}

static void check_disk_routine(v2r_ctx *r)
{
    const uint32_t d0 = v2r_d(r, 0);
    const uint32_t a0 = v2r_a(r, 0);

    fs_check_disk(r);
    v2r_set_d(r, 0, d0);
    v2r_set_a(r, 0, a0);
}

static void start_disks(v2r_ctx *r)
{
    check_disk(r, 4, 0);
    check_disk(r, 2, 1);
}

/* The disks of what follows the act (SCENE_DISKS). */
static void scene_disks(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)(rd16(r, V_SCENE_AFTER) << 2);
    const uint32_t entry = game_indexed(SCENE_DISKS, offset);

    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, SCENE_DISKS);
    check_disk(r, rd16(r, entry), 0);
    check_disk(r, rd16(r, entry + 2u), 1);
}

static void scene_after(v2r_ctx *r);

/* Before the start of the game: the music mode asked for by the opening, the sound effects. */
static void game_start_checks(v2r_ctx *r)
{
    game_registers kept;

    if (rd16(r, V_DEVELOPER) != 0) {
        v2r_loading_begin(r);
        game_supervisor_layers_off(r);
        effects_for_music_mode(r);
        game_supervisor_layers_on(r);
        start_disks(r);
        game_supervisor_layers_off(r);
        effects_to_driver(r);
        game_supervisor_layers_on(r);
        v2r_loading_end(r);
        wr16(r, V_SCENE_AFTER, 0);
        scene_after(r); /* overlay 0: the music mode */
    }
    data_check(r);
    if ((uint16_t)v2r_d(r, 0) != 0) {
        v2r_call(r, HANG);
        return;
    }
    kept = game_keep(r);
    v2r_loading_begin(r);
    start_disks(r);
    game_supervisor_layers_off(r);
    effects_to_driver(r);
    game_supervisor_layers_on(r);
    v2r_loading_end(r);
    game_restore(r, &kept, GAME_ALL_D, GAME_ALL_A);
}

/* The first character of the command line (A2, the line's length byte first), if any. */
static void read_command_line(v2r_ctx *r)
{
    const uint32_t line = v2r_a(r, 2);

    if (line == 0) {
        return;
    }
    v2r_set_d16(r, 0, (uint16_t)(rd16(r, line) & 0xFFu));
    wr16(r, V_COMMAND_LINE, (uint16_t)v2r_d(r, 0));
}

/* The scene to start from: 1, or the command line's character (1-9, then A for 10...). */
static void stage_from_command_line(v2r_ctx *r)
{
    uint16_t d0;

    if (rd16(r, V_STAGE) != 0) {
        return;
    }
    wr16(r, V_STAGE, 1);
    d0 = rd16(r, V_COMMAND_LINE);
    v2r_set_d16(r, 0, d0);
    if (d0 == 0) {
        return;
    }
    d0 = (uint16_t)(d0 - 0x30u);
    if (!(d0 < 0xA)) {
        d0 = (uint16_t)(d0 + 0x30u - 0x40u + 9u);
    }
    v2r_set_d16(r, 0, d0);
    wr16(r, V_STAGE, d0);
}

/*
 * SHIFT and W held at the start: the developer menu (unless a scene was
 * given). The system software watches the routine's start and the place
 * after its key tests (it holds keys for the start options meanwhile).
 */
static void check_developer_menu(v2r_ctx *r)
{
    v2r_watch(r, WATCH_KEY_TESTS);
    v2r_call(r, SHIFT_HELD);
    if ((uint16_t)v2r_d(r, 0) == 0) {
        return;
    }
    developer_shift_w(r);
    v2r_watch(r, WATCH_KEYS_READ);
    if ((uint16_t)v2r_d(r, 0) == 0) {
        return;
    }
    wr16(r, V_GAME_SKIP, 0);
    wr16(r, V_GAME_SKIP, 0);
    if (rd16(r, V_COMMAND_LINE) != 0) {
        return;
    }
    super_enter(r);
    developer_menu(r);
    super_leave(r);
}

/* The screen of the start: its mode, the text palette, the cursor off, the layers' priorities. */
static void start_screen(v2r_ctx *r)
{
    cutscene_mode_256(r);
    v2r_call(r, TEXT_PALETTE_INIT);
    v2r_call(r, CURSOR_OFF);
    super_enter(r);
    v2r_call(r, LAYER_PRIORITY);
    super_leave(r);
}

/* The state saved, kept at the start of the game, and back after a death. */
static void copy_state(v2r_ctx *r, uint32_t from, uint32_t to)
{
    const uint16_t count = (uint16_t)(GAME_STATE_END - GAME_STATE);

    v2r_set_d16(r, 0, count);
    for (uint32_t i = 0; i <= count; ++i) {
        v2r_wr8(r, to + i, v2r_rd8(r, from + i));
    }
    v2r_set_a(r, 0, from + count + 1u);
    v2r_set_a(r, 1, to + count + 1u);
    v2r_set_d16(r, 0, 0xFFFF);
}

static void state_keep(v2r_ctx *r)
{
    copy_state(r, GAME_STATE, GAME_STATE_KEPT);
}

static void state_back(v2r_ctx *r)
{
    copy_state(r, GAME_STATE_KEPT, GAME_STATE);
}

/* The boot sector of disk B: the save, with its signature "ｳﾞｧﾘｽ2" (6 bytes). */
static void sector_access(v2r_ctx *r, uint32_t d0, uint32_t memory)
{
    v2r_set_d16(r, 1, 0x9170);
    v2r_set_d(r, 2, 0x03000001);
    v2r_set_d(r, 3, 0x400);
    v2r_set_a(r, 1, memory);
    v2r_iocs(r, d0);
}

/* "Continue": the save read back, when it carries the signature. */
static void save_read(v2r_ctx *r)
{
    static const uint8_t signature[6] = {0xB3, 0xDE, 0xA7, 0xD8, 0xBD, 0x32};

    sector_access(r, 0x46, READ_AREA); /* _B_READ */
    for (unsigned i = 0; i < 6; ++i) {
        if (v2r_rd8(r, V_SAVE_SIGNATURE + i) != signature[i]) {
            return;
        }
    }
    copy_state(r, READ_AREA, GAME_STATE);
}

/* The game saved, as at the start of the next scene. */
static void save_write(v2r_ctx *r)
{
    wr16(r, V_STAGE, (uint16_t)(rd16(r, V_STAGE) + 1u));
    sector_access(r, 0x45, GAME_STATE); /* _B_WRITE */
    wr16(r, V_STAGE, (uint16_t)(rd16(r, V_STAGE) - 1u));
}

/* ---------------------------------------------------------------------------------------------
 * The windows between the acts: a message, a choice
 */

static void text_cleared_top(v2r_ctx *r);
static void text_cleared_all(v2r_ctx *r);

static void text_screen(v2r_ctx *r)
{
    text_cleared_top(r);
    v2r_call(r, TEXT_PALETTE_INIT);
}

/* Window 4 opened at (x, y) of (width, height), the text written in it. */
static void window_message(v2r_ctx *r, uint16_t x, uint16_t y, uint16_t width, uint16_t height,
                           uint32_t text)
{
    wr16(r, WINDOW_OPEN_ARGS, x);
    wr16(r, WINDOW_OPEN_ARGS + 2u, y);
    wr16(r, WINDOW_OPEN_ARGS + 4u, width);
    wr16(r, WINDOW_OPEN_ARGS + 6u, height);
    wr16(r, V_WINDOW, 4);
    v2r_call(r, WINDOW_OPEN);
    v2r_call(r, WINDOW_DEFINE);
    wr32(r, TEXT_FROM, text);
    wr16(r, TEXT_WINDOW, 0xFF);
    wr16(r, TEXT_X, 0xFF);
    wr16(r, TEXT_Y, 0xFF);
    wr16(r, TEXT_COLOUR, 0xF);
    wr16(r, V_WINDOW, 4);
    wr16(r, PAUSE_ON, 0);
    wr16(r, NO_SCROLL, 0xFF);
    v2r_call(r, WRITE_TEXT);
}

static void window_closed(v2r_ctx *r)
{
    wr16(r, V_WINDOW, 4);
    v2r_call(r, FRAME_BACK);
}

/* A choice in window 4: flag set when the second line is chosen. */
static void window_choice(v2r_ctx *r, uint32_t flag)
{
    wr16(r, flag, 0);
    wr16(r, V_WINDOW, 4);
    wr16(r, MENU_X, 0);
    wr16(r, MENU_Y, 0);
    v2r_call(r, MENU_SELECT);
    if (rd16(r, MENU_CHOICE) != 0) {
        wr16(r, flag, 0xFF);
    }
}

/* The menus' windows and texts come from the language (lang/texts.h). */
static void start_message(v2r_ctx *r)
{
    window_message(r, v2_layout_value(V2_LAYOUT_MENU_START_WINDOW, 0),
                   v2_layout_value(V2_LAYOUT_MENU_START_WINDOW, 1),
                   v2_layout_value(V2_LAYOUT_MENU_START_WINDOW, 2),
                   v2_layout_value(V2_LAYOUT_MENU_START_WINDOW, 3), v2_text_at(V2_TEXT_MENU_START));
}

static void start_choice(v2r_ctx *r)
{
    window_choice(r, V_SAVE_MENU);
}

static void save_message(v2r_ctx *r)
{
    window_message(r, v2_layout_value(V2_LAYOUT_MENU_SAVE_WINDOW, 0),
                   v2_layout_value(V2_LAYOUT_MENU_SAVE_WINDOW, 1),
                   v2_layout_value(V2_LAYOUT_MENU_SAVE_WINDOW, 2),
                   v2_layout_value(V2_LAYOUT_MENU_SAVE_WINDOW, 3), v2_text_at(V2_TEXT_MENU_SAVE));
}

static void save_choice(v2r_ctx *r)
{
    window_choice(r, V_SAVE_SKIPPED);
}

/* A new game: "start" or "continue" (the save read), the developer equipment, Yuko's health. */
static void new_game(v2r_ctx *r)
{
    v2_phase_note(V2_PHASE_NEW_GAME);
    text_screen(r);
    start_message(r);
    start_choice(r);
    if (rd16(r, V_SAVE_MENU) != 0) {
        save_read(r);
    }
    window_closed(r);
    developer_equipment_asked(r);
    v2r_call(r, YUKO_STATE_SET);
    wr16(r, V_HEALTH, rd16(r, V_HEALTH_MAX));
}

/* After an act: "save" or not. */
static void save_menu(v2r_ctx *r)
{
    v2_phase_note(V2_PHASE_MENU);
    text_screen(r);
    save_message(r);
    save_choice(r);
    if (rd16(r, V_SAVE_SKIPPED) == 0) {
        save_write(r);
    }
    window_closed(r);
}

/* ---------------------------------------------------------------------------------------------
 * The sequence of the scenes
 */

/* A scene replayed after Yuko's death (unless the acts are skipped or a script ended it). */
static void stage_kept(v2r_ctx *r)
{
    uint16_t offset;

    if (rd16(r, V_GAME_SKIP) != 0) {
        return;
    }
    offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) * 2u);
    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, REPLAYED_SCENES);
    if (rd16(r, game_indexed(REPLAYED_SCENES, offset)) == 0 || rd16(r, V_SCENE_ENDS) != 0) {
        return;
    }
    wr16(r, V_STAGE, (uint16_t)(rd16(r, V_STAGE) - 1u));
}

/* The end of an act: its music faded, its message, the screen faded out. */
static void act_end(v2r_ctx *r)
{
    v2_phase_note(V2_PHASE_NONE);
    v2r_call(r, MUSIC_FADE);
    wr16(r, V_MUSIC, 6);
    v2r_call(r, MUSIC_START);
    v2r_call(r, SPRITES_AND_OBJECTS_HIDDEN);
    wr16(r, V_MESSAGE, 0xF);
    v2r_call(r, SHOW_MESSAGE);
    v2r_call(r, PALETTE_CLEARED_FADED);
    v2r_call(r, DELAY);
    wr16(r, V_MESSAGE, 0);
    v2r_call(r, SHOW_MESSAGE);
    super_enter(r);
    v2r_wr16(r, BG_CONTROL, (uint16_t)(v2r_rd16(r, BG_CONTROL) & 0xFDFFu));
    super_leave(r);
    v2r_call(r, PALETTE_CLEARED_FADED);
    v2r_call(r, MUSIC_FADE);
}

/*
 * The script of a cutscene (1, 2) read to text VRAM ($E08000): TXT $96 + its
 * number; the language's script copied there in its place when it has one
 * (lang/scripts.h), its writer then the language's (display.h).
 */
static void cutscene_script(v2r_ctx *r)
{
    const uint16_t after = rd16(r, V_SCENE_AFTER);
    const uint16_t number = (uint16_t)(after + 0x96u);
    const v2_script_id id = after == 2 ? V2_SCRIPT_CUTSCENE_2 : V2_SCRIPT_CUTSCENE_1;
    const uint32_t language = after == 1 || after == 2 ? v2_script_at(id) : 0;
    const uint32_t from = language != 0 ? language : READ_AREA;

    v2r_set_d16(r, 0, number);
    wr16(r, 0x090F24, number);
    wr32(r, 0x091072, 0x54585420);
    wr32(r, 0x09106E, READ_AREA);
    load_file(r);
    super_enter(r);
    language_writer_val1(language != 0 && v2_script_half_width(id));
    for (uint32_t i = 0; i < 0x8000u; ++i) {
        v2r_wr8(r, 0xE08000u + i, v2r_rd8(r, from + i));
    }
    v2r_set_a(r, 0, from + 0x8000u);
    v2r_set_a(r, 1, 0xE10000);
    v2r_set_d16(r, 0, 0);
    super_leave(r);
}

/*
 * What follows an act: the status bar put away, then (unless skipped) its
 * disks and its cutscene (a script of VAL1) or its overlay (a visual scene,
 * the ending, or the music mode for 0), the screen of the acts back.
 */
static void scene_after(v2r_ctx *r)
{
    v2_phase_note(V2_PHASE_NONE);
    v2r_call(r, MUSIC_FADE);
    v2r_call(r, PALETTES_FADE);
    wr16(r, V_STATUS_MODE, 2);
    v2r_call(r, STATUS_PREPARE);
    text_cleared_all(r);
    v2r_call(r, TEXT_PALETTE_INIT);
    v2r_call(r, DEVELOPER_KEYS);
    if (rd16(r, V_ACT_ENDED) == 0 && rd16(r, V_VISUAL_SKIP) == 0) {
        bool overlay = true;

        if (rd16(r, V_SCENE_AFTER) != 0) {
            v2r_loading_begin(r);
            scene_disks(r);
            v2r_loading_end(r);
            if (rd16(r, V_SCENE_AFTER) < 3) {
                v2r_loading_begin(r);
                cutscene_script(r);
                v2r_loading_end(r);
                wr16(r, V_SCRIPT_RUN, 0xFF);
                cutscene_run_val1(r);
                overlay = false;
            } else {
                wr16(r, V_SCENE_AFTER, (uint16_t)(rd16(r, V_SCENE_AFTER) - 2u));
            }
        }
        if (overlay) {
            game_supervisor_layers_off(r);
            v2r_set_d16(r, 0, rd16(r, V_SCENE_AFTER));
            overlay_load(r);
            super_leave(r);
        }
    }
    v2r_call(r, MUSIC_FADE);
    v2r_call(r, STATUS_AFTER_1);
    cutscene_mode_256(r);
    v2r_call(r, CURSOR_OFF);
    v2r_call(r, STATUS_AFTER_2);
    super_enter(r);
    game_supervisor_layers_on(r);
}

/* After a scene: what follows it (when it ends an act), the screen faded out. */
static void scene_over(v2r_ctx *r)
{
    const uint16_t offset = (uint16_t)((uint16_t)(rd16(r, V_STAGE) - 1u) * 2u);
    const uint16_t after = rd16(r, game_indexed(SCENES_AFTER, offset));

    v2r_set_d16(r, 0, offset);
    v2r_set_a(r, 0, SCENES_AFTER);
    wr16(r, V_SCENE_AFTER, after);
    if (after != 0) {
        act_end(r);
        scene_after(r);
        save_menu(r);
    }
    v2r_call(r, PALETTE_CLEARED_BG_OFF);
}

/* The first scene's screen: the status bar's things, the layers. */
static void first_scene(v2r_ctx *r)
{
    v2r_call(r, 0x085C2A);
    super_enter(r);
    v2r_call(r, 0x088D66);
    super_leave(r);
    v2r_call(r, 0x085CD4);
    v2r_call(r, 0x088A5C);
}

/* Yuko's suit at the start of scenes 4 and 16, or her state set when the scene says so. */
static void stage_suit(v2r_ctx *r)
{
    const uint16_t stage = rd16(r, V_STAGE);

    if (stage == 4) {
        wr16(r, V_SUIT, 3);
        wr16(r, V_SUIT_LEVEL, 1);
        wr16(r, 0x097644, 0xFF);
        wr16(r, 0x097654, 1);
    } else if (stage == 0x10) {
        wr16(r, V_SUIT, 7);
        wr16(r, V_SUIT_LEVEL, 1);
        wr16(r, 0x09764C, 0xFF);
        wr16(r, 0x09765C, 1);
    } else {
        v2r_set_a(r, 0, EQUIPPED_SCENES);
        if (of_scene(r, EQUIPPED_SCENES, 1) == 0) {
            return;
        }
    }
    v2r_call(r, YUKO_STATE_SET);
    wr16(r, V_HEALTH, rd16(r, V_HEALTH_MAX));
}

/* The gravity of the scene, if it says so. */
static void stage_gravity(v2r_ctx *r)
{
    uint32_t entry;

    v2r_set_a(r, 0, GRAVITY_SCENES);
    if (of_scene(r, GRAVITY_SCENES, 2) == 0) {
        return;
    }
    entry = game_indexed(GRAVITY_SCENES, v2r_d(r, 0));
    wr16(r, V_GRAVITY_KIND, rd16(r, entry + 2u));
    wr16(r, V_GRAVITY, 0);
    if (rd16(r, V_GRAVITY_KIND) != 2) {
        wr16(r, V_GRAVITY, 0xFF);
    }
    v2r_call(r, 0x086256);
}

/* Yuko's patterns (when the suit or the scene changed), the gravity, her status. */
static void stage_yuko(v2r_ctx *r)
{
    uint16_t d0 = rd16(r, V_SCENE_SHOWN);
    bool same;

    v2r_set_d16(r, 0, d0);
    if (d0 != rd16(r, V_STAGE)) {
        wr16(r, V_SCENE_SHOWN, 0);
        same = false;
    } else {
        d0 = rd16(r, V_SUIT_SHOWN);
        v2r_set_d16(r, 0, d0);
        same = d0 == rd16(r, V_SUIT);
    }
    if (!same) {
        wr16(r, V_SUIT_SHOWN, rd16(r, V_SUIT));
        v2r_call(r, 0x085C30);
    }
    stage_gravity(r);
    super_enter(r);
    v2r_call(r, 0x085DC0);
    super_leave(r);
    v2r_call(r, 0x085E64);
}

/* The status bar of the scene. */
static void stage_status(v2r_ctx *r)
{
    super_enter(r);
    v2r_call(r, 0x088D7C);
    v2r_call(r, LAYER_PRIORITY);
    v2r_call(r, 0x088D90);
    super_leave(r);
}

static void call_08604A(v2r_ctx *r)
{
    v2r_call(r, 0x08604A);
}

/* ---------------------------------------------------------------------------------------------
 * Text VRAM cleared, all planes at once (CRTC R21 kept)
 */

static void r21_simultaneous(v2r_ctx *r)
{
    wr16(r, V_R21_KEPT, v2r_rd16(r, CRTC_R21));
    v2r_wr16(r, CRTC_R21, 0x1F0);
}

static void r21_back(v2r_ctx *r)
{
    v2r_wr16(r, CRTC_R21, rd16(r, V_R21_KEPT));
}

static void text_clear(v2r_ctx *r, uint32_t longs)
{
    for (uint32_t i = 0; i < longs; ++i) {
        wr32(r, 0xE00000u + 4u * i, 0);
    }
    v2r_set_a(r, 0, 0xE00000u + 4u * longs);
    v2r_set_d(r, 0, 0);
    v2r_set_d(r, 1, 0);
}

static void text_clear_all(v2r_ctx *r)
{
    text_clear(r, 0x4000);
}

static void text_clear_top(v2r_ctx *r)
{
    text_clear(r, 0x2000);
}

static void text_cleared_top(v2r_ctx *r)
{
    super_enter(r);
    r21_simultaneous(r);
    text_clear_top(r);
    r21_back(r);
    super_leave(r);
}

static void text_cleared_all(v2r_ctx *r)
{
    super_enter(r);
    r21_simultaneous(r);
    text_clear_all(r);
    r21_back(r);
    super_leave(r);
}

/* ---------------------------------------------------------------------------------------------
 * The developer's recording of the keys (C:\KYSMP.DAT): its switches
 */

static void kysmp_switch(v2r_ctx *r, uint16_t on, uint16_t on_2, bool at_first)
{
    v2r_call(r, WAIT_DISPLAY);
    v2r_wr16(r, TEXT_PALETTE_0, 0xFFFF);
    wr16(r, V_KYSMP, on);
    wr16(r, V_KYSMP_2, on_2);
    if (at_first) {
        wr32(r, V_KYSMP_AT, 0xE68000);
        v2r_call(r, WAIT_BLANK);
    } else {
        v2r_call(r, WAIT_BLANK);
        wr32(r, V_KYSMP_AT, 0xE68000);
    }
    v2r_wr16(r, TEXT_PALETTE_0, 0);
}

static void kysmp_record(v2r_ctx *r)
{
    kysmp_switch(r, 0xFF, 0, false);
}

static void kysmp_play(v2r_ctx *r)
{
    if (rd16(r, V_KYSMP_2) != 0) {
        return;
    }
    kysmp_switch(r, 0, 0xFF, true);
    v2r_call(r, KYSMP_READ);
}

static void kysmp_stop(v2r_ctx *r)
{
    kysmp_switch(r, 0, 0, true);
}

/* ---------------------------------------------------------------------------------------------
 * The main loop
 */

/*
 * VAL1's entry point, for the whole game: the screen and the drives made
 * ready (the registers the system gave kept: A2 holds the command line), the
 * start (checks, music mode, command line, developer menu, start screen, the
 * first scene), then the scenes one after the other. A scene: Yuko's suit,
 * the status bar, the music, the message, Yuko herself, the act prepared and
 * played to its end; when she died, its death sequence and the game again
 * from the state kept at the scene's start; else what follows the scene (a
 * cutscene, a visual scene, the save menu), and the next scene.
 *
 * What only loads (the start's files, Yuko's patterns, the scene's files,
 * the scenery made ready) is a loading scope: instant when asked (native/
 * rewrite.h); its waits for the frame stay (the screen faded in, say).
 */
/*
 * The scenes one after the other, from a new game; resumed: from the end of
 * the act's frame loop of a scene (a state of the game taken up again: the
 * scene's preparation and its frames made before it was taken).
 */
static void val1_scenes(v2r_ctx *r, bool resumed)
{
    for (;;) {
        if (!resumed) {
            state_back(r);
            new_game(r);
        }
        for (;;) {
            if (!resumed) {
                v2r_loading_begin(r);
                stage_suit(r);
                stage_status(r);
                v2r_loading_end(r);
                v2r_call(r, STAGE_MUSIC);
                v2r_call(r, STAGE_MESSAGE);
                v2r_loading_begin(r);
                stage_yuko(r);
                v2r_call(r, ACT_SETUP);
                v2r_loading_end(r);
                v2r_call(r, ACT_LOOP);
            }
            resumed = false;
            if (rd16(r, V_YUKO_DEAD) != 0) {
                v2r_call(r, DEATH_SEQUENCE);
                break; /* the scene again, from the state kept */
            }
            scene_over(r);
            stage_kept(r);
            wr16(r, V_STAGE, (uint16_t)(rd16(r, V_STAGE) + 1u));
        }
    }
}

/* VAL1 taken up again from a state of the game, waiting for the act's frame loop of a scene. */
static void val1_main_resumed(v2r_ctx *r)
{
    val1_scenes(r, true);
}

static void val1_main(v2r_ctx *r)
{
    const game_registers kept = game_keep(r);

    v2r_loading_begin(r);
    v2r_call(r, MODE_8_CLEARED);
    v2r_call(r, TEXT_PALETTE_INIT);
    v2r_call(r, DRIVE_A);
    v2r_call(r, DRIVE_B);
    v2r_call(r, NAMES_LOAD);
    nothing(r);
    v2r_loading_end(r);
    game_restore(r, &kept, GAME_ALL_D, GAME_ALL_A);
    game_start_checks(r);
    read_command_line(r);
    check_developer_menu(r);
    v2r_loading_begin(r);
    start_screen(r);
    stage_from_command_line(r);
    first_scene(r);
    state_keep(r);
    v2r_loading_end(r);
    v2r_call(r, PALETTE_CLEARED_BG_OFF);
    val1_scenes(r, false);
}

const v2r_resume v2_game_flow_resumes[] = {
    {"VAL1", 0x080000, V2R_RESUME_CALL, ACT_LOOP, val1_main_resumed},
};

const size_t v2_game_flow_resumes_count =
    sizeof v2_game_flow_resumes / sizeof v2_game_flow_resumes[0];

#define S(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 0, false, false}
#define F(entry, run) {"VAL1", entry, run, #run, NULL, 0, true, 0, false, false}
/* Long busy loops, files read, a whole cutscene or overlay: a larger budget. */
#define LONG(entry, run) {"VAL1", entry, run, #run, NULL, 0, false, 300000000u, false, false}

const v2r_routine v2_game_flow_table[] = {
    S(0x080000, val1_main),
    S(0x08008E, stage_kept),
    LONG(0x0800BC, game_start_checks),
    S(0x080152, read_command_line),
    S(0x08016C, stage_from_command_line),
    S(0x0801A2, check_developer_menu),
    LONG(0x08028C, act_end),
    S(0x080474, state_keep),
    S(0x080498, state_back),
    S(0x0804BC, new_game),
    S(0x0804EE, save_read),
    S(0x08056C, save_write),
    S(0x080594, save_menu),
    LONG(0x0805DE, scene_over),
    S(0x080608, text_screen),
    S(0x080632, start_screen),
    S(0x080658, start_message),
    S(0x0806D6, window_closed),
    S(0x0806E6, start_choice),
    S(0x08071E, save_message),
    S(0x08079C, window_closed),
    S(0x0807AC, save_choice),
    LONG(0x0807E4, scene_after),
    S(0x0808A4, start_file_play),
    S(0x0808E0, start_file_effects),
    S(0x08091C, text_cleared_top),
    S(0x080930, text_cleared_all),
    S(0x080944, text_clear_all),
    S(0x08095A, text_clear_top),
    S(0x080970, r21_simultaneous),
    S(0x080984, r21_back),
    S(0x080990, start_disks),
    S(0x0809B6, scene_disks),
    S(0x0809EA, check_disk_routine),
    S(0x0809FA, cutscene_script),
    S(0x080A48, first_scene),
    S(0x080A6A, stage_suit),
    S(0x080AEC, stage_yuko),
    S(0x080B3E, stage_gravity),
    S(0x080B7E, stage_status),
    S(0x08156A, call_08604A),
    S(0x0829D2, kysmp_record),
    S(0x082A3A, kysmp_play),
    S(0x082A7C, kysmp_stop),
    S(0x08EF44, effects_to_driver),
    S(0x08EF6C, effects_for_music_mode),
    S(0x08EFF6, effects_table),
    S(0x090DB8, nothing),
    F(0x091F52, data_check),
    S(0x091F68, data_xor),
};

const size_t v2_game_flow_table_count = sizeof v2_game_flow_table / sizeof v2_game_flow_table[0];
